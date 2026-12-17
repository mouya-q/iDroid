# Xiaomi Mi 10 (umi) host profile

This document records the Android-host adaptation for the Xiaomi Mi 10 family. It does not
add Xiaomi hardware as an iOS guest device: the guest firmware remains the selected Apple
model (iPhone14,7 for the phone path).

## Host hardware target

| Part | Target | Status |
| --- | --- | --- |
| Device identity | Android device codename `umi` | Used only to select the host display default |
| SoC | Qualcomm Snapdragon 865 / SM8250 | Confirm on the running ROM with the probe script |
| CPU | Kryo 585, arm64 | LSE and pointer-authentication capabilities must be read from the live kernel |
| GPU | Qualcomm Adreno 650 | Not listed as a tested GPU in the upstream compatibility notes; run the in-app Vulkan probe |
| Display | 1080 × 2340, up to 90 Hz | Default guest backing surface is set to 1080 × 2340 |
| Memory | 8 GB / 12 GB variants | iDroid's setup check still applies |
| Storage | 50 GB free for the phone firmware path | iDroid's setup check still applies |

## Display adaptation

On a fresh install, when Android reports `Build.DEVICE=umi`, the phone path now chooses
360 logical points at 3× scale (1080 × 2340 pixels). This avoids rendering the default
1170 × 2532 backing surface and then scaling it to the Mi 10 panel.

An explicit saved display preference or `--phone-display` argument still takes precedence.
Other Android devices retain the existing 390pt × 3 default.

## GPU adaptation

Hardware rendering is mandatory for this host profile. The CPU-only Core Animation path is
not an acceptable fallback for the Mi 10's interactive desktop.

Mesa documents Turnip as its Vulkan 1.3 driver for Adreno 6xx GPUs, which includes the Adreno
650. iDroid therefore tries the package's Mesa Turnip/KGSL driver first on `umi`, then the
Qualcomm system driver as a diagnostic fallback. This does not mean the whole iDroid Metal
workload is already verified on the Adreno 650: the runtime's full Vulkan feature-floor check
and the Metal regression suite still decide whether the driver is usable
([Mesa Freedreno/Turnip documentation](https://docs.mesa3d.org/drivers/freedreno.html)).

Build the complete target stack and require Turnip to be included in the APK:

```sh
scripts/gpu-sources.sh
scripts/build-gpu.sh umi
IDROID_REQUIRE_TURNIP=1 scripts/build-apk.sh
```

A fresh `umi` install starts Turnip with `TU_DEBUG=sysmem,noubwc`: sysmem is a conservative
bring-up choice given a reported sustained-workload hang on another Snapdragon 865 / Adreno
650 / Linux 4.19.157 target using upstream GMEM, while noubwc avoids compression-hint
disagreement with the system driver. Existing explicit Settings choices remain respected.
Do not enable UBWC until the display is checked for artifacts with the exact ROM's Qualcomm
driver.

The setup probe must pass the **full phone floor** (`Gpu.Probe.YES`); the watch-only
apps-rendering floor is not sufficient. On `umi`, Setup blocks on a failed GPU probe and the
boot path refuses to start iOS without a GPU host, rather than silently switching to CPU
rendering. Keep `files/gpu-probe.log` and `files/gpu-host.log` for every failed attempt.

A Linux 4.19 KGSL kernel may lack optional calibrated GPU timestamp support. iDroid's
metal2vulkan patch series already treats missing calibration as untimed rendering; it must
not be confused with a missing required Vulkan feature or a reason to accept CPU rendering.

## Android kernel gate

iDroid runs as an ordinary Android app and uses the Android host kernel. It does not replace
the Xiaomi kernel with XNU, nor can an app-level device profile make an old kernel compatible.

The tested baseline remains:

- Linux 5.10 or later when the CPU does not expose pointer authentication;
- Linux 5.13 or later on a pointer-authentication CPU, unless the kernel has the
  `PR_PAC_SET_ENABLED_KEYS` backport (as on some Android 5.10 GKI builds).

The current Mi 10 reports Linux `4.19.157` without `paca`. The setup gate now allows this
specific `umi` / no-PAuth combination through an **experimental** path, marked amber in the
UI, so the actual host and GPU checks can run. This is not general 4.19 support: syscalls,
seccomp behaviour, process management and KGSL still need device-side validation. The
runtime probe and boot result, not a spoofed release string, decide what works.

## Collecting a host report

From Termux on the phone, run:

```sh
bash scripts/probe-umi.sh
```

On-device mode automatically asks for Root (when available) and collects KGSL node
permissions, GPU sysfs values, system Vulkan information and recent KGSL kernel messages.
It does not require ADB.

From a computer with ADB enabled, the same script still works:

```sh
scripts/probe-umi.sh
ANDROID_SERIAL=YOUR_SERIAL scripts/probe-umi.sh
```

The report is read-only. It prints the ROM/device identity, live Linux release, CPU feature
flags, memory, display modes, KGSL device access and Android's exposed graphics information.
The `cmd gpu vkjson` subcommand is an optional Android GPU-service diagnostic: some vendor
ROMs do not expose it reliably, and a Binder transaction failure means this query endpoint
failed, not that Vulkan or KGSL is unavailable. A system `vulkaninfo` result is also only a
baseline: the app's own GPU probe remains authoritative because it loads the packaged Turnip
through the same app linker namespace as iDroid and checks the exact Vulkan features requested
by its Metal translator.

## Validation still required on physical hardware

- Confirm `Build.DEVICE`, live kernel release and CPU feature flags.
- Run the app's CPU/kernel/storage checks.
- Run the GPU probe with the system driver and Turnip fallback; retain `gpu-probe.log`
  and `gpu-host.log`.
- Boot to SpringBoard, then test Home/app switching, rotation, sustained rendering, audio,
  sleep/resume and thermal behaviour.
