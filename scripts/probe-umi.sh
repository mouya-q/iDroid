#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later

# Read-only host diagnostics for Xiaomi Mi 10 (umi) and other Android devices.
set -eu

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
