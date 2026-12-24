// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>

#if !defined(SYS_sched_getattr) && defined(__NR_sched_getattr)
#define SYS_sched_getattr __NR_sched_getattr
#endif
#if !defined(SYS_sched_setattr) && defined(__NR_sched_setattr)
#define SYS_sched_setattr __NR_sched_setattr
#endif

#define ROOTPERF_NICE (-8)
#define ROOTPERF_SCAN_MS 1000
#define ROOTPERF_MAX_PROCESSES 4096
#define ROOTPERF_MAX_TASKS 4096
#define ROOTPERF_MAX_PARENT_DEPTH 48
#define ROOTPERF_UCLAMP_MIN 384U
#define ROOTPERF_UCLAMP_DEFAULT UINT32_MAX
#define ROOTPERF_SCHED_FLAG_UTIL_CLAMP_MIN (1ULL << 5)

typedef struct {
    uint32_t size;
    uint32_t sched_policy;
    uint64_t sched_flags;
    int32_t sched_nice;
    uint32_t sched_priority;
    uint64_t sched_runtime;
    uint64_t sched_deadline;
    uint64_t sched_period;
    uint32_t sched_util_min;
    uint32_t sched_util_max;
} RootPerfSchedAttr;

typedef struct {
    pid_t pid;
    pid_t ppid;
    unsigned long long start_time;
    uid_t uid;
    bool ikernel;
    bool gpu_host;
    char comm[64];
} ProcessEntry;

typedef struct {
    pid_t tid;
    unsigned long long start_time;
    int original_nice;
    bool seen;
} BoostedTask;

static BoostedTask boosted[ROOTPERF_MAX_TASKS];
static size_t boosted_count;

typedef struct {
    pid_t tid;
    unsigned long long start_time;
    uint32_t original_min;
    bool seen;
} BoostedUclampTask;

static BoostedUclampTask boosted_uclamp[ROOTPERF_MAX_TASKS];
static size_t boosted_uclamp_count;
static bool uclamp_probed;
static bool uclamp_supported;

static bool starts_with(const char *value, const char *prefix) {
    return value != NULL && prefix != NULL
            && strncmp(value, prefix, strlen(prefix)) == 0;
}

static bool matches_worker(const char *name, const char *prefix) {
    size_t length = strlen(prefix);
    return strncmp(name, prefix, length) == 0
            && (name[length] == '-' || name[length] == '\0');
}

static bool matches_indexed(const char *name, const char *prefix) {
    size_t length = strlen(prefix);
    if (strncmp(name, prefix, length) != 0 || !isdigit((unsigned char) name[length]))
        return false;
    const char *p = name + length;
    while (isdigit((unsigned char) *p)) ++p;
    return *p == '\0';
}

static bool is_gpu_frame_thread_name(const char *name) {
    if (!name || !*name) return false;
    return strcmp(name, "reims-vgpu.wind") == 0
            || strcmp(name, "m2v-submit") == 0
            || strcmp(name, "m2v-complete") == 0
            || strcmp(name, "gpu-service") == 0
            || strcmp(name, "display-link") == 0
            || strncmp(name, "rvg-control", 11) == 0
            || strncmp(name, "rvg-refresh", 11) == 0
            || starts_with(name, "rvg-ring0-")
            || matches_worker(name, "rvg-lane")
            || matches_worker(name, "rvg-queue")
            || matches_worker(name, "rvg-helper")
            || starts_with(name, "rvg-surfaces-")
            || matches_indexed(name, "rvg-views-")
            || starts_with(name, "rvg-into-pages-")
            || strcmp(name, "reims-vgpu.rt-h") == 0
            || strcmp(name, "reims-vgpu.page") == 0
            || starts_with(name, "ImageReader-")
            || strcmp(name, "mali-event-hand") == 0
            || starts_with(name, "gpu-client-");
}

static bool is_guest_ui_process_name(const char *name) {
    return name && (strcmp(name, "backboardd") == 0
            || strcmp(name, "SpringBoard") == 0);
}

static int read_small_file(const char *path, char *out, size_t capacity) {
    if (!path || !out || capacity < 2) return -1;
    FILE *file = fopen(path, "r");
    if (!file) return -1;
    size_t count = fread(out, 1, capacity - 1, file);
    int failed = ferror(file);
    fclose(file);
    if (failed) return -1;
    out[count] = '\0';
    return (int) count;
}

static bool read_process_uid(pid_t pid, uid_t *uid) {
    char path[64], line[256];
    snprintf(path, sizeof(path), "/proc/%d/status", pid);
    FILE *file = fopen(path, "r");
    if (!file) return false;
    bool found = false;
    while (fgets(line, sizeof(line), file)) {
        if (strncmp(line, "Uid:", 4) != 0) continue;
        unsigned long real_uid = 0;
        if (sscanf(line + 4, "%lu", &real_uid) == 1) {
            *uid = (uid_t) real_uid;
            found = true;
        }
        break;
    }
    fclose(file);
    return found;
}

static bool read_process_stat(pid_t pid, pid_t *ppid, unsigned long long *start_time) {
    char path[64], data[4096];
    snprintf(path, sizeof(path), "/proc/%d/stat", pid);
    if (read_small_file(path, data, sizeof(data)) <= 0) return false;

    // comm is parenthesized and may itself contain spaces or closing parentheses.
    char *right = strrchr(data, ')');
    if (!right || right[1] != ' ') return false;
    char *save = NULL;
    char *token = strtok_r(right + 2, " ", &save);
    int field = 3;
    bool got_ppid = ppid == NULL;
    bool got_start = start_time == NULL;
    while (token) {
        if (field == 4 && ppid) {
            *ppid = (pid_t) strtol(token, NULL, 10);
            got_ppid = true;
        } else if (field == 22 && start_time) {
            *start_time = strtoull(token, NULL, 10);
            got_start = true;
        }
        if (got_ppid && got_start) return true;
        token = strtok_r(NULL, " ", &save);
        ++field;
    }
    return false;
}

static bool read_task_start_time(pid_t tid, unsigned long long *start_time) {
    return read_process_stat(tid, NULL, start_time);
}

static bool read_comm(pid_t pid, char *out, size_t capacity) {
    char path[96];
    snprintf(path, sizeof(path), "/proc/%d/comm", pid);
    if (read_small_file(path, out, capacity) <= 0) return false;
    size_t n = strlen(out);
    while (n && (out[n - 1] == '\n' || out[n - 1] == '\r')) out[--n] = '\0';
    return n > 0;
}

static bool executable_matches(pid_t pid, const char *expected, const char *cmdline) {
    if (!expected || !*expected) return false;
    if (cmdline && strstr(cmdline, expected) != NULL) return true;

    // argv can be rewritten by setproctitle; /proc/<pid>/exe remains tied to the image.
    char proc_path[64], executable[4096];
    snprintf(proc_path, sizeof(proc_path), "/proc/%d/exe", pid);
    ssize_t length = readlink(proc_path, executable, sizeof(executable) - 1);
    if (length <= 0) return false;
    executable[length] = '\0';
    return strstr(executable, expected) != NULL;
}

static int compare_process_entry(const void *left, const void *right) {
    const ProcessEntry *a = (const ProcessEntry *) left;
    const ProcessEntry *b = (const ProcessEntry *) right;
    return a->pid < b->pid ? -1 : a->pid > b->pid ? 1 : 0;
}

static ProcessEntry *find_process(ProcessEntry *entries, size_t count, pid_t pid) {
    size_t low = 0, high = count;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (entries[middle].pid == pid) return &entries[middle];
        if (entries[middle].pid < pid) low = middle + 1;
        else high = middle;
    }
    return NULL;
}

static size_t load_processes(uid_t app_uid, const char *ikernel_path,
        const char *gpu_host_path, ProcessEntry *entries, size_t capacity) {
    DIR *proc = opendir("/proc");
    if (!proc) return 0;
    size_t count = 0;
    struct dirent *item;
    while ((item = readdir(proc)) != NULL && count < capacity) {
        char *end = NULL;
        long value = strtol(item->d_name, &end, 10);
        if (!end || *end || value <= 0 || value > INT_MAX) continue;
        pid_t pid = (pid_t) value;
        uid_t uid;
        if (!read_process_uid(pid, &uid) || uid != app_uid) continue;

        ProcessEntry entry;
        memset(&entry, 0, sizeof(entry));
        entry.pid = pid;
        entry.uid = uid;
        if (!read_process_stat(pid, &entry.ppid, &entry.start_time)) continue;
        read_comm(pid, entry.comm, sizeof(entry.comm));

        char cmdline[4096] = "";
        char path[64];
        snprintf(path, sizeof(path), "/proc/%d/cmdline", pid);
        int length = read_small_file(path, cmdline, sizeof(cmdline));
        if (length > 0) {
            for (int i = 0; i < length; ++i)
                if (cmdline[i] == '\0') cmdline[i] = ' ';
        }
        entry.ikernel = executable_matches(pid, ikernel_path, cmdline);
        entry.gpu_host = executable_matches(pid, gpu_host_path, cmdline);
        entries[count++] = entry;
    }
    closedir(proc);
    qsort(entries, count, sizeof(entries[0]), compare_process_entry);
    return count;
}

static bool is_descendant(ProcessEntry *entries, size_t count, pid_t pid, pid_t ancestor) {
    for (int depth = 0; depth < ROOTPERF_MAX_PARENT_DEPTH && pid > 1; ++depth) {
        ProcessEntry *entry = find_process(entries, count, pid);
        if (!entry || entry->ppid <= 1) return false;
        if (entry->ppid == ancestor) return true;
        pid = entry->ppid;
    }
    return false;
}

static int get_nice_value(pid_t tid, bool *ok) {
    errno = 0;
    int value = getpriority(PRIO_PROCESS, (id_t) tid);
    *ok = errno == 0;
    return value;
}

static bool get_sched_attr(pid_t tid, RootPerfSchedAttr *attr) {
#if defined(SYS_sched_getattr) && defined(SYS_sched_setattr)
    memset(attr, 0, sizeof(*attr));
    attr->size = sizeof(*attr);
    if (syscall(SYS_sched_getattr, tid, attr, sizeof(*attr), 0) == 0) {
        uclamp_probed = true;
        // Kernels without CONFIG_UCLAMP_TASK return zeroed utilization fields.
        if (attr->sched_util_min == 0 && attr->sched_util_max == 0) {
            uclamp_supported = false;
            return false;
        }
        uclamp_supported = true;
        return true;
    }
    if (errno == ENOSYS || errno == EINVAL || errno == EOPNOTSUPP || errno == E2BIG || errno == EPERM || errno == EACCES) {
        uclamp_probed = true;
        uclamp_supported = false;
    }
#else
    (void) tid;
    (void) attr;
    uclamp_probed = true;
    uclamp_supported = false;
#endif
    return false;
}

static bool set_sched_attr(pid_t tid, RootPerfSchedAttr *attr) {
#if defined(SYS_sched_getattr) && defined(SYS_sched_setattr)
    attr->size = sizeof(*attr);
    if (syscall(SYS_sched_setattr, tid, attr, 0) == 0) return true;
    if (errno == ENOSYS || errno == EINVAL || errno == EOPNOTSUPP || errno == E2BIG || errno == EPERM || errno == EACCES) {
        uclamp_probed = true;
        uclamp_supported = false;
    }
#else
    (void) tid;
    (void) attr;
#endif
    return false;
}

static BoostedUclampTask *find_boosted_uclamp(pid_t tid, unsigned long long start_time) {
    for (size_t i = 0; i < boosted_uclamp_count; ++i)
        if (boosted_uclamp[i].tid == tid && boosted_uclamp[i].start_time == start_time)
            return &boosted_uclamp[i];
    return NULL;
}

static void erase_boosted_uclamp(size_t index) {
    if (index >= boosted_uclamp_count) return;
    boosted_uclamp[index] = boosted_uclamp[boosted_uclamp_count - 1];
    --boosted_uclamp_count;
}

static void restore_uclamp_task(const BoostedUclampTask *task) {
    unsigned long long current_start = 0;
    if (!read_task_start_time(task->tid, &current_start)
            || current_start != task->start_time) return;
    RootPerfSchedAttr attr;
    if (!get_sched_attr(task->tid, &attr)) return;
    // Restore only while this helper's floor is still present.
    if (attr.sched_util_min != ROOTPERF_UCLAMP_MIN) return;
    attr.sched_flags |= ROOTPERF_SCHED_FLAG_UTIL_CLAMP_MIN;
    attr.sched_util_min = task->original_min;
    set_sched_attr(task->tid, &attr);
}

static bool needs_uclamp_boost(uint32_t current_min) {
    return current_min == ROOTPERF_UCLAMP_DEFAULT || current_min < ROOTPERF_UCLAMP_MIN;
}

static void apply_uclamp(pid_t tid) {
    if (uclamp_probed && !uclamp_supported) return;
    unsigned long long start_time = 0;
    if (!read_task_start_time(tid, &start_time)) return;
    RootPerfSchedAttr attr;
    if (!get_sched_attr(tid, &attr)) return;

    BoostedUclampTask *existing = find_boosted_uclamp(tid, start_time);
    if (existing) existing->seen = true;
    uint32_t current_min = attr.sched_util_min;
    if (existing && current_min == ROOTPERF_UCLAMP_MIN) return;
    // A system or task-specific maximum below our floor wins; leave this task untouched.
    if (attr.sched_util_max != ROOTPERF_UCLAMP_DEFAULT
            && attr.sched_util_max < ROOTPERF_UCLAMP_MIN) return;

    // Respect a stronger clamp already requested by Android or another manager.
    if (!needs_uclamp_boost(current_min)) {
        if (existing) erase_boosted_uclamp((size_t) (existing - boosted_uclamp));
        return;
    }

    if (!existing) {
        if (boosted_uclamp_count >= ROOTPERF_MAX_TASKS) return;
        existing = &boosted_uclamp[boosted_uclamp_count++];
        existing->tid = tid;
        existing->start_time = start_time;
        existing->original_min = current_min;
    } else {
        existing->original_min = current_min;
    }
    existing->seen = true;

    attr.sched_flags |= ROOTPERF_SCHED_FLAG_UTIL_CLAMP_MIN;
    attr.sched_util_min = ROOTPERF_UCLAMP_MIN;
    if (!set_sched_attr(tid, &attr))
        erase_boosted_uclamp((size_t) (existing - boosted_uclamp));
}

static BoostedTask *find_boosted(pid_t tid, unsigned long long start_time) {
    for (size_t i = 0; i < boosted_count; ++i)
        if (boosted[i].tid == tid && boosted[i].start_time == start_time)
            return &boosted[i];
    return NULL;
}

static void erase_boosted(size_t index) {
    if (index >= boosted_count) return;
    boosted[index] = boosted[boosted_count - 1];
    --boosted_count;
}

static void restore_task(const BoostedTask *task) {
    unsigned long long current_start = 0;
    if (!read_task_start_time(task->tid, &current_start)
            || current_start != task->start_time) return;
    bool ok = false;
    int current = get_nice_value(task->tid, &ok);
    // Restore only while the value is still ours. A later system/user change wins.
    if (ok && current == ROOTPERF_NICE)
        setpriority(PRIO_PROCESS, (id_t) task->tid, task->original_nice);
}

static bool apply_boost(pid_t tid, int *newly_boosted) {
    unsigned long long start_time = 0;
    if (!read_task_start_time(tid, &start_time)) return false;
    bool ok = false;
    int current = get_nice_value(tid, &ok);
    if (!ok) return false;

    BoostedTask *existing = find_boosted(tid, start_time);
    if (existing) {
        existing->seen = true;
        if (current == ROOTPERF_NICE) return true;
        if (current < ROOTPERF_NICE) {
            // Another manager now gives this thread a higher priority: leave it alone.
            existing->original_nice = current;
            return true;
        }
        existing->original_nice = current;
        if (setpriority(PRIO_PROCESS, (id_t) tid, ROOTPERF_NICE) == 0) {
            ++*newly_boosted;
            return true;
        }
        return false;
    }

    // Do not lower a priority that is already better than the profile's target.
    if (current <= ROOTPERF_NICE) return true;
    if (boosted_count >= ROOTPERF_MAX_TASKS) return false;
    if (setpriority(PRIO_PROCESS, (id_t) tid, ROOTPERF_NICE) != 0) return false;

    BoostedTask *entry = &boosted[boosted_count++];
    entry->tid = tid;
    entry->start_time = start_time;
    entry->original_nice = current;
    entry->seen = true;
    ++*newly_boosted;
    return true;
}

static void sweep_boosted(void) {
    for (size_t i = 0; i < boosted_count;) {
        if (boosted[i].seen) {
            boosted[i].seen = false;
            ++i;
            continue;
        }
        restore_task(&boosted[i]);
        erase_boosted(i);
    }
}

static void sweep_uclamp(void) {
    for (size_t i = 0; i < boosted_uclamp_count;) {
        if (boosted_uclamp[i].seen) {
            boosted_uclamp[i].seen = false;
            ++i;
            continue;
        }
        restore_uclamp_task(&boosted_uclamp[i]);
        erase_boosted_uclamp(i);
    }
}

static void restore_all(void) {
    for (size_t i = 0; i < boosted_count; ++i) restore_task(&boosted[i]);
    boosted_count = 0;
    for (size_t i = 0; i < boosted_uclamp_count; ++i)
        restore_uclamp_task(&boosted_uclamp[i]);
    boosted_uclamp_count = 0;
}

static int scan_process_threads(pid_t pid, bool gpu_host, bool all_threads, int *newly_boosted) {
    char path[96];
    snprintf(path, sizeof(path), "/proc/%d/task", pid);
    DIR *tasks = opendir(path);
    if (!tasks) return 0;
    int matched = 0;
    struct dirent *item;
    while ((item = readdir(tasks)) != NULL) {
        char *end = NULL;
        long value = strtol(item->d_name, &end, 10);
        if (!end || *end || value <= 0 || value > INT_MAX) continue;
        pid_t tid = (pid_t) value;
        char comm[64];
        if (!read_comm(tid, comm, sizeof(comm))) continue;
        // The compositor keeps all its workers; SpringBoard only needs its main UI thread.
        bool target = gpu_host ? is_gpu_frame_thread_name(comm)
                : (all_threads || tid == pid);
        if (!target) continue;
        ++matched;
        apply_boost(tid, newly_boosted);
        apply_uclamp(tid);
    }
    closedir(tasks);
    return matched;
}

static bool app_process_alive(pid_t app_pid, uid_t app_uid,
        unsigned long long expected_start, unsigned long long *observed_start) {
    char path[64];
    struct stat info;
    unsigned long long current_start = 0;
    snprintf(path, sizeof(path), "/proc/%d", app_pid);
    if (stat(path, &info) != 0 || info.st_uid != app_uid
            || !read_process_stat(app_pid, NULL, &current_start)) return false;
    if (expected_start && current_start != expected_start) return false;
    if (observed_start) *observed_start = current_start;
    return kill(app_pid, 0) == 0 || errno == EPERM;
}

static bool scan_once(uid_t app_uid, const char *ikernel_path, const char *gpu_host_path,
        int *gpu_threads, int *ui_threads, int *newly_boosted) {
    ProcessEntry *entries = (ProcessEntry *) calloc(ROOTPERF_MAX_PROCESSES, sizeof(ProcessEntry));
    if (!entries) return false;
    size_t count = load_processes(app_uid, ikernel_path, gpu_host_path,
            entries, ROOTPERF_MAX_PROCESSES);
    pid_t kernel_pid = -1, gpu_host_pid = -1;
    unsigned long long kernel_start = ULLONG_MAX, gpu_host_start = ULLONG_MAX;
    *gpu_threads = 0;
    *ui_threads = 0;
    *newly_boosted = 0;

    // iOS processes are forked from ikernel and may inherit its original cmdline.
    // Select the oldest matching process as the boot's root, not the last guest child.
    for (size_t i = 0; i < count; ++i) {
        if (entries[i].ikernel && entries[i].start_time < kernel_start) {
            kernel_start = entries[i].start_time;
            kernel_pid = entries[i].pid;
        }
        if (entries[i].gpu_host && entries[i].start_time < gpu_host_start) {
            gpu_host_start = entries[i].start_time;
            gpu_host_pid = entries[i].pid;
        }
    }
    if (gpu_host_pid > 0)
        *gpu_threads += scan_process_threads(gpu_host_pid, true, false, newly_boosted);

    if (kernel_pid > 0) {
        for (size_t i = 0; i < count; ++i) {
            ProcessEntry *entry = &entries[i];
            if (!is_guest_ui_process_name(entry->comm)
                    || !is_descendant(entries, count, entry->pid, kernel_pid)) continue;
            bool all_compositor_threads = strcmp(entry->comm, "backboardd") == 0;
            *ui_threads += scan_process_threads(entry->pid, false,
                    all_compositor_threads, newly_boosted);
        }
    }

    free(entries);
    sweep_boosted();
    sweep_uclamp();
    return true;
}

static volatile sig_atomic_t stop_signal;

static void handle_stop_signal(int signal_number) {
    (void) signal_number;
    stop_signal = 1;
}

static void run_daemon(uid_t app_uid, pid_t app_pid,
        const char *ikernel_path, const char *gpu_host_path) {
    if (geteuid() != 0) {
        fprintf(stderr, "ROOTPERF ERROR: su did not grant root\n");
        fflush(stderr);
        _exit(2);
    }
    unsigned long long app_start_time = 0;
    if (!app_process_alive(app_pid, app_uid, 0, &app_start_time)) {
        fprintf(stderr, "ROOTPERF ERROR: app process is no longer available\n");
        fflush(stderr);
        _exit(3);
    }

    printf("ROOTPERF READY: nice %d; uclamp.min %u/1024 when supported; no frequency or thermal overrides\n",
            ROOTPERF_NICE, ROOTPERF_UCLAMP_MIN);
    fflush(stdout);

    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = handle_stop_signal;
    sigemptyset(&action.sa_mask);
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);

    struct pollfd input;
    input.fd = STDIN_FILENO;
    input.events = POLLIN | POLLHUP | POLLERR;
    char last_status[128] = "";
    bool running = true;
    while (running && !stop_signal
            && app_process_alive(app_pid, app_uid, app_start_time, NULL)) {
        int gpu_threads = 0, ui_threads = 0, newly_boosted = 0;
        if (!scan_once(app_uid, ikernel_path, gpu_host_path,
                &gpu_threads, &ui_threads, &newly_boosted)) {
            fprintf(stderr, "ROOTPERF ERROR: cannot allocate process scan\n");
            break;
        }
        char status[128];
        const char *uclamp_state = !uclamp_probed ? "unknown"
                : uclamp_supported ? "available" : "unsupported";
        snprintf(status, sizeof(status),
                "gpu=%d ui=%d nice=%zu uclamp=%zu uclamp_state=%s",
                gpu_threads, ui_threads, boosted_count, boosted_uclamp_count, uclamp_state);
        if (strcmp(status, last_status) != 0 || newly_boosted > 0) {
            printf("ROOTPERF STATUS: %s\n", status);
            fflush(stdout);
            snprintf(last_status, sizeof(last_status), "%s", status);
        }

        int ready = poll(&input, 1, ROOTPERF_SCAN_MS);
        if (ready < 0 && errno == EINTR) {
            if (stop_signal) break;
            continue;
        }
        if (ready < 0) break;
        if (ready > 0) {
            if (input.revents & (POLLHUP | POLLERR | POLLNVAL)) {
                running = false;
            } else if (input.revents & POLLIN) {
                char command[64];
                ssize_t n = read(STDIN_FILENO, command, sizeof(command) - 1);
                if (n <= 0) running = false;
                else {
                    command[n] = '\0';
                    if (strstr(command, "STOP") != NULL) running = false;
                }
            }
        }
    }

    restore_all();
    printf("ROOTPERF STOPPED: original thread priorities restored\n");
    fflush(stdout);
}

#ifndef ROOTPERF_TEST
int main(int argc, char **argv) {
    if (argc != 6 || strcmp(argv[1], "--run") != 0) {
        fprintf(stderr, "usage: %s --run APP_UID APP_PID IKERNEL_PATH GPU_HOST_PATH\n", argv[0]);
        return 64;
    }
    char *end = NULL;
    long uid = strtol(argv[2], &end, 10);
    if (!end || *end || uid < 0) return 64;
    long pid = strtol(argv[3], &end, 10);
    if (!end || *end || pid <= 0 || pid > INT_MAX) return 64;
    run_daemon((uid_t) uid, (pid_t) pid, argv[4], argv[5]);
    return 0;
}
#endif
