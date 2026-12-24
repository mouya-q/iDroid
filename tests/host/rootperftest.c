// SPDX-License-Identifier: GPL-3.0-or-later
#define ROOTPERF_TEST
#include "../../app/jni/rootperf.c"

#include <assert.h>
#include <stdio.h>

int main(void) {
    assert(ROOTPERF_UCLAMP_MIN == 384U);
    assert(needs_uclamp_boost(0));
    assert(needs_uclamp_boost(128));
    assert(needs_uclamp_boost(ROOTPERF_UCLAMP_DEFAULT));
    assert(!needs_uclamp_boost(ROOTPERF_UCLAMP_MIN));
    assert(!needs_uclamp_boost(512));
    assert(ROOTPERF_UCLAMP_MIN <= 512U);
    assert(256U < ROOTPERF_UCLAMP_MIN);
    assert(is_gpu_frame_thread_name("reims-vgpu.wind"));
    assert(is_gpu_frame_thread_name("m2v-submit"));
    assert(is_gpu_frame_thread_name("rvg-lane-0"));
    assert(is_gpu_frame_thread_name("rvg-lane"));
    assert(is_gpu_frame_thread_name("rvg-queue"));
    assert(is_gpu_frame_thread_name("rvg-helper"));
    assert(is_gpu_frame_thread_name("rvg-views-0"));
    assert(is_gpu_frame_thread_name("rvg-ring0-1"));
    assert(is_gpu_frame_thread_name("gpu-client-2"));
    assert(is_gpu_frame_thread_name("mali-event-hand"));

    assert(!is_gpu_frame_thread_name("rvg-compile-0"));
    assert(!is_gpu_frame_thread_name("rvg-helpers"));
    assert(!is_gpu_frame_thread_name("rvg-views-age"));
    assert(!is_gpu_frame_thread_name("rvg-views-0x"));
    assert(!is_gpu_frame_thread_name("rvg-into-pages"));
    assert(!is_gpu_frame_thread_name("reims-vgpu.grap"));
    assert(!is_gpu_frame_thread_name("gpu-host"));
    assert(!is_gpu_frame_thread_name(""));

    assert(is_guest_ui_process_name("backboardd"));
    assert(is_guest_ui_process_name("SpringBoard"));
    assert(!is_guest_ui_process_name("MobileSafari"));
    assert(!is_guest_ui_process_name("launchd"));
    assert(!is_guest_ui_process_name(""));

    puts("RootPerformance policy OK");
    return 0;
}
