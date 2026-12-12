# Adreno 650: Xiaomi Mi 10 GPU path

The Xiaomi Mi 10's Snapdragon 865 uses an Adreno 650. This target uses the same Android
KGSL kernel interface that Mesa's Turnip uses for Adreno Vulkan devices.

## Driver strategy

The app tries the bundled Mesa Turnip driver first on Android device codename `umi`, then
the Qualcomm system driver. Turnip is built from the Mesa revision pinned in
`gpu/sources.lock`; this keeps the driver reproducible with the iDroid source tree instead
of depending on an arbitrary third-party binary package.

Mesa documents Turnip as a Vulkan 1.3 driver for Adreno 6xx GPUs:
https://docs.mesa3d.org/drivers/freedreno.html

The driver is loaded through the existing `libadrenotools` / Vulkan shim path, not by
replacing Android's system Vulkan loader. It remains inside the app's process and uses the
KGSL device exposed by the running ROM.

## Required build

```sh
scripts/gpu-sources.sh
scripts/build-gpu.sh umi
IDROID_REQUIRE_TURNIP=1 scripts/build-apk.sh
```

The `umi` build target compiles the reims-vgpu library, iOS Metal bundle, gpu-host and
Turnip. `IDROID_REQUIRE_TURNIP=1` makes APK packaging fail when any required GPU component
is missing, rather than silently producing a CPU-only build.

## Runtime policy

- Turnip is attempted first on `umi`; the system driver is attempted second.
- The standard full phone Vulkan floor is required. The watch-only small floor is not used
  to qualify the Mi 10 phone path.
- Turnip's safe mode, `TU_DEBUG=noubwc`, is the default. The system driver and Turnip may
  disagree about UBWC's flag hint; keep Turnip uncompressed until the exact ROM has been
  tested for clean composition.
- If neither driver can create a device above the full runtime floor, Setup blocks and the
  boot path refuses to launch iOS. It never silently accepts CPU-only rendering on `umi`.

## Physical-device validation

A driver name or Vulkan API version alone is not a pass. Preserve the following evidence:

1. Setup's Graphics probe reports that the full phone floor is passed.
2. `gpu-probe.log` identifies the selected driver and does not report a missing floor
   requirement.
3. `gpu-host.log` shows the host listening and the device remaining available.
4. `scripts/test-gpu.sh /usr/local/bin/metaltri` draws and reads back the test triangle.
5. The guest regressions and attachment-read cases pass, including `metalfetch`.
6. A full iOS boot reaches SpringBoard, then survives repeated Home/app switches, scrolling,
   rotation, sleep/resume and sustained rendering without GPU loss or visual corruption.

The Snapdragon 865 generation and Adreno 650 support in Turnip make this a technically
credible target; they do not replace these iDroid-specific tests.
