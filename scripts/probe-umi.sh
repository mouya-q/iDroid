#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later

# Read-only host diagnostics for Xiaomi Mi 10 (umi) and other Android devices.
set -eu

# Prefer an on-device Termux run when possible: no ADB connection is needed.
if [ -x /system/bin/getprop ] && [ -r /proc/cpuinfo ] && [ -n "$(/system/bin/getprop ro.product.device 2>/dev/null)" ]; then
    ROOTED=0
    [ "${1:-}" = --as-root ] && ROOTED=1
    if [ "$(id -u)" -ne 0 ] && [ "$ROOTED" -eq 0 ] && command -v su >/dev/null 2>&1; then
        BASH_BIN=$(command -v bash)
        exec su -c "exec \"$BASH_BIN\" \"$0\" --as-root"
    fi

    section() {
        echo
        echo "===== $1 ====="
    }

    echo "iDroid Android host report (local Termux)"
    echo "uid: $(id -u)  device: $(/system/bin/getprop ro.product.device)"
    echo
    section "Device and ROM"
    for key in \
        ro.product.manufacturer ro.product.brand ro.product.model \
        ro.product.device ro.product.board ro.board.platform \
        ro.soc.model ro.build.version.release ro.build.version.sdk \
        ro.build.fingerprint ro.hardware.egl ro.hardware.vulkan
    do
        printf '%-28s %s\n' "$key" "$(/system/bin/getprop "$key")"
    done

    section "Linux kernel"
    uname -a
    printf 'kernel release: '
    uname -r

    section "CPU"
    grep -m1 -E '^(Processor|CPU architecture|CPU implementer|CPU part|Features)' /proc/cpuinfo
    grep -m1 '^Features' /proc/cpuinfo

    section "KGSL device"
    ls -lZ /dev/kgsl-3d0 /dev/kgsl-3d1 2>&1 || true
    for f in \
        /sys/class/kgsl/kgsl-3d0/gpu_model \
        /sys/class/kgsl/kgsl-3d0/gpu_busy_percentage \
        /sys/class/kgsl/kgsl-3d0/max_gpuclk \
        /sys/class/kgsl/kgsl-3d0/devfreq/cur_freq \
        /sys/class/kgsl/kgsl-3d0/devfreq/max_freq \
        /sys/class/kgsl/kgsl-3d0/devfreq/min_freq
    do
        [ -r "$f" ] && printf '%s: %s\n' "$f" "$(cat "$f" 2>/dev/null)"
    done

    section "Memory"
    grep -E '^(MemTotal|MemAvailable|SwapTotal|SwapFree):' /proc/meminfo
    cat /proc/swaps 2>/dev/null

    section "Display"
    wm size
    wm density
    settings get system peak_refresh_rate
    settings get system min_refresh_rate
    dumpsys display 2>/dev/null | grep -E 'mCurrentDisplayMode|supportedModes|refreshRate|modeId' | head -40

    section "GPU service"
    if command -v service >/dev/null 2>&1; then
        service check gpu 2>&1 || true
        service list 2>&1 | grep -i -E 'gpu|graphics' | head -40 || true
    fi
    dumpsys gpu 2>&1 | head -80 || true

    section "System graphics driver"
    pm list features 2>/dev/null | grep -i -E 'vulkan|opengl|gpu' | head -80
    dumpsys SurfaceFlinger 2>/dev/null | grep -i -E 'GLES|Vulkan|Adreno|renderer' | head -40
    if command -v cmd >/dev/null 2>&1; then
        echo "cmd gpu vkjson:"
        cmd gpu vkjson 2>&1 | head -120 || true
    fi

    section "Vulkan tooling"
    if command -v vulkaninfo >/dev/null 2>&1; then
        vulkaninfo --summary 2>&1 | head -120
    else
        echo "vulkaninfo is not installed; iDroid's in-app GPU probe remains authoritative"
    fi

    section "KGSL kernel messages"
    dmesg 2>/dev/null | grep -i -E 'kgsl|adreno|gpu hang|gpu fault|iommu' | tail -80
    exit 0
fi

ADB=${ADB:-adb}
SERIAL=${1:-${ANDROID_SERIAL:-}}

if ! command -v "$ADB" >/dev/null 2>&1; then
    echo "probe-umi.sh: adb not found; install Android platform-tools" >&2
    exit 1
fi

ADB_ARGS=()
if [ -n "$SERIAL" ]; then
    ADB_ARGS=(-s "$SERIAL")
fi

STATE=$("$ADB" "${ADB_ARGS[@]}" get-state 2>/dev/null || true)
if [ "$STATE" != "device" ]; then
    echo "probe-umi.sh: no authorised ADB device (state: ${STATE:-none})" >&2
    exit 1
fi

echo "iDroid Android host report"
echo "ADB serial: ${SERIAL:-default}"
echo
"$ADB" "${ADB_ARGS[@]}" shell sh <<'DEVICE'
set +e

section() {
    echo
    echo "===== $1 ====="
}

section "Device and ROM"
for key in \
    ro.product.manufacturer ro.product.brand ro.product.model \
    ro.product.device ro.product.board ro.board.platform \
    ro.soc.model ro.build.version.release ro.build.version.sdk \
    ro.build.fingerprint ro.hardware.egl ro.hardware.vulkan
do
    printf '%-28s %s\n' "$key" "$(getprop "$key")"
done

section "Linux kernel"
uname -a
printf 'kernel release: '
uname -r

section "CPU"
grep -m1 -E '^(Processor|CPU architecture|CPU implementer|CPU part|Features)' /proc/cpuinfo
grep -m1 '^Features' /proc/cpuinfo

section "Memory"
grep -E '^(MemTotal|MemAvailable|SwapTotal|SwapFree):' /proc/meminfo
cat /proc/swaps 2>/dev/null

section "Storage"
df -h /data 2>/dev/null
df -h /sdcard 2>/dev/null

section "Display"
wm size
wm density
settings get system peak_refresh_rate
settings get system min_refresh_rate
dumpsys display 2>/dev/null | grep -E 'mCurrentDisplayMode|supportedModes|refreshRate|modeId' | head -40

section "Graphics feature declarations"
pm list features 2>/dev/null | grep -i -E 'vulkan|opengl|gpu' | head -80
printf 'ro.hardware.egl: %s\n' "$(getprop ro.hardware.egl)"
printf 'ro.hardware.vulkan: %s\n' "$(getprop ro.hardware.vulkan)"
dumpsys SurfaceFlinger 2>/dev/null | grep -i -E 'GLES|Vulkan|Adreno|renderer' | head -40

section "Vulkan tooling"
if command -v vulkaninfo >/dev/null 2>&1; then
    vulkaninfo --summary 2>&1 | head -120
else
    echo "vulkaninfo is not installed; use iDroid's in-app GPU probe for the runtime feature check"
fi
DEVICE
