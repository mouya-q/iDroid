# Xiaomi Mi 10 (umi)

This note covers the physical Xiaomi Mi 10 with Snapdragon 865 (SM8250), Adreno 650 and its 1080 × 2340, up-to-90-Hz panel. It describes the device-specific defaults and the checks that must still run on the handset; it is not a claim that every MIUI or HyperOS kernel and GPU driver is already verified.

Hardware references: [Xiaomi Mi 10 specifications](https://www.mi.com/global/mi-10/specs/) · [LineageOS device information for umi](https://wiki.lineageos.org/devices/umi/).

## Display

The app previously used 390 points at 3× as the unconfigured default. That produces a 1170 × 2538 guest surface, which is larger than the Mi 10's 1080 × 2340 panel and must be scaled down.

The unconfigured default now selects Auto only when the current physical display has an exact native fit. On a Mi 10 reporting 1080 × 2340, this resolves to **360 pt × 780 pt at 3× = 1080 × 2340**, avoiding the extra render pixels and final downscale. Devices without an exact native fit retain the previous 390-point default. A width already saved by the user is never overwritten.

Refresh remains automatic: the guest rate is derived from the active physical display mode and Android's allowed peak refresh rate. With the panel and system configured for 90 Hz, iDroid can request 90 Hz; it does not force a hidden or unsupported mode. Battery saver and the ROM's refresh-rate policy remain authoritative.

## CPU and kernel

The Snapdragon 865 has a 1 + 3 + 4 Kryo 585 CPU arrangement. The GPU host already reads cpufreq policies and the app's live allowed CPU set instead of pinning fixed CPU numbers. A new host regression fixture covers the SM8250 three-policy topology: it checks that all four performance/prime cores are selected, that an efficiency-only background cpuset is not pinned, and that a narrowed set of three live performance cores remains usable.

The first-run guide remains the source of truth for CPU features and kernel support. It checks LSE atomics, reads the exposed PAuth flags, and probes PAC key-control support where required. A reported kernel version alone is not enough: custom ROMs and vendor kernels differ, so use the result from the running phone rather than assuming that every 4.19-based Mi 10 kernel passes.

## Adreno 650

The package includes Mesa Turnip builds for Adreno 6xx/7xx, but this repository does not yet record a physical Mi 10 / Adreno 650 Vulkan validation. Driver selection therefore stays conservative:

1. Auto probes the ROM's system Vulkan driver first.
2. If that driver refuses the required runtime capabilities, Auto can fall back to the bundled Turnip driver.
3. Keep Turnip's default SAFE mode for initial validation. Do not force UBWC or enable RenderBox GPU acceleration based only on the GPU name.

Record the actual result from the setup GPU probe and the exported `gpu-probe.log` / `gpu-host.log` before changing the default driver order. The vendor driver and Vulkan version can change with MIUI/HyperOS releases and custom ROM ports.

## Haptics

The app already checks Android's public vibrator primitives and, where those are unavailable, probes Xiaomi's MiHaptic/RichTap HE 1 player. Transient taps can use the vendor player; sustained vibration remains on Android's public vibrator API so it can be cancelled cleanly. The reflection-based vendor path is version-dependent and falls back when the expected service or API is absent.

Do not add a fixed Xiaomi amplitude multiplier based only on the model name. Validate light taps, keyboard clicks, short impacts and sustained vibration on the exact MIUI/HyperOS build; the motor, framework service and RichTap engine can differ between regional firmware and ports.

## Root-assisted frame scheduling

On the phone, Settings exposes an opt-in **Root scheduler boost** switch. Turning it on requests a one-time `su` authorization and starts a small helper beside the existing iDroid app process. It does not relaunch `ikernel` as root and does not change the UID or sandbox of iOS guest processes.

The helper raises only the existing GPU host's identified frame-critical threads and the guest's `backboardd` workers / `SpringBoard` main thread to Linux nice -8. Where the running kernel supports per-task utilization clamping, it also requests `uclamp.min=384/1024`; unsupported kernels fall back to nice alone. A stronger clamp already set by Android or another manager is left untouched. The helper reports matched GPU/UI thread counts, active nice/uclamp counts and uclamp support state under the Android logcat tag `iDroidRootPerf` (`ROOTPERF STATUS`). The original nice and utilization-clamp values are tracked by TID and task start time, then restored when the switch is turned off, the guest stops, or the app exits normally. It also handles normal termination signals from the root manager. A forced kill (SIGKILL) cannot run cleanup; reboot the phone if a root manager forcibly kills the helper, because the old thread priorities cannot be safely distinguished from an external nice change after the helper's in-memory record is lost.

`uclamp.min` is a scheduler utilization request, not a fixed MHz setting. On kernels using `schedutil`, it can influence CPU frequency selection while the task runs, but the scheduler and kernel constraints still decide the result. See [Android common's utilization-clamping documentation](https://android.googlesource.com/kernel/common/+/refs/heads/android-mainline/Documentation/scheduler/sched-util-clamp.rst).

This supplements, rather than replaces, the app's existing frame-timing / ADPF hints and big.LITTLE CPU placement. It does not write CPU or GPU frequency nodes, change governors, override cpusets, alter scheduler classes, disable thermal controls or raise thermal limits. Keep it off when diagnosing baseline performance; compare the same scene, resolution, refresh mode and GPU driver with the switch off and on.

Root scheduling cannot repair a Vulkan driver that is below iDroid's required capability floor. If frame rate remains low, compare the GPU probe and GPU-host logs first, then inspect sustained CPU/GPU frequencies and thermal status. A short initial boost that disappears after heating is not a sustained frame-rate improvement.

## MIUI / HyperOS background limits

The existing setup guide checks Android's phantom-process restriction and battery-optimization exemption. On MIUI or HyperOS, also set iDroid's battery policy to **No restrictions**, allow background activity and autostart where those controls exist, and keep it in Recents during long sessions. Menu names vary by ROM version.

The app's thermal diagnostic snapshot records Android thermal status, readable CPU cpufreq policies, GPU/devfreq frequency and thermal-zone readings when logs are exported. Compare those readings before and after a sustained session; do not treat a short burst benchmark as sustained Snapdragon 865 performance.

## Validation still required on hardware

- Confirm the reported panel mode is 1080 × 2340 and that Auto resolves to 1080 × 2340 @ 3×.
- Confirm Android is actually allowing the 90-Hz mode, then compare motion and frame pacing with iDroid's refresh setting on Auto.
- Run the setup GPU probe on the ROM's system driver and, only if needed, on Turnip SAFE. Share both probe logs if either attempt fails.
- Run a sustained session and export diagnostics to capture thermal status and frequency changes.
- Check background survival after screen-off and after switching between iDroid and other memory-heavy apps.

No device-side build, Vulkan probe or thermal run was available while preparing this change. Those results are required before marking the Mi 10's Adreno 650 path as verified.
