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

The existing GPU host already tries the device's Vulkan driver first and the packaged Mesa
Turnip driver second. Do not force Turnip merely because the device is an Adreno: the
runtime's feature-floor check is authoritative, and a driver can expose different Vulkan
extensions from another release on the same GPU.

For this device, capture the setup screen's **Graphics** result and its copied probe detail.
The Turnip safe mode (`TU_DEBUG=noubwc`) remains the conservative default. Only change the
UBWC mode after checking rendered output and the GPU host log for artifacts.

The Adreno 650 is a target to validate, not a claimed pass: the upstream compatibility notes
do not list it among the GPUs already tested.

## Android kernel gate

iDroid runs as an ordinary Android app and uses the Android host kernel. It does not replace
the Xiaomi kernel with XNU, nor can an app-level device profile make an old kernel compatible.

The current setup gate requires:

- Linux 5.10 or later when the CPU does not expose pointer authentication;
- Linux 5.13 or later on a pointer-authentication CPU, unless the kernel has the
  `PR_PAC_SET_ENABLED_KEYS` backport (as on some Android 5.10 GKI builds).

A previously supplied boot image was identified as Linux `4.19.157`. If that image is the
one currently booted, it is below either supported kernel floor and iDroid will reject the
device at setup. Verify the live value with `uname -r`; do not bypass this check. A real fix
requires a supported Android kernel for `umi` and its matching vendor modules/device tree,
not a spoofed version string.

## Collecting a host report

From a computer with ADB enabled and the phone connected:

```sh
scripts/probe-umi.sh
```

Or select a particular device:

```sh
ANDROID_SERIAL=YOUR_SERIAL scripts/probe-umi.sh
```

The report is read-only. It prints the ROM/device identity, live Linux release, CPU feature
flags, memory/storage, display modes and Android's exposed graphics information. The app's
own GPU probe is still required because it checks the exact Vulkan features requested by
iDroid's translator.

## Validation still required on physical hardware

- Confirm `Build.DEVICE`, live kernel release and CPU feature flags.
- Run the app's CPU/kernel/storage checks.
- Run the GPU probe with the system driver and Turnip fallback; retain `gpu-probe.log`
  and `gpu-host.log`.
- Boot to SpringBoard, then test Home/app switching, rotation, sustained rendering, audio,
  sleep/resume and thermal behaviour.
