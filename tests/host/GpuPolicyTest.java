// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

public final class GpuPolicyTest {
    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        check(GpuPolicy.required("umi"), "umi must require hardware rendering");
        check(GpuPolicy.required("UMI"), "device matching must be case-insensitive");
        check(!GpuPolicy.required("cmi"), "other devices keep the general policy");
        check(!GpuPolicy.required(null), "unknown device must not match umi");

        check(GpuPolicy.firstTurnip("umi", true, false),
                "umi must prefer bundled Turnip before a previous system-driver choice");
        check(GpuPolicy.firstTurnip("umi", true, true),
                "umi must continue preferring Turnip after a successful Turnip boot");
        check(!GpuPolicy.firstTurnip("umi", false, true),
                "Turnip cannot be selected when it is not packaged");
        check(!GpuPolicy.firstTurnip("cmi", true, false),
                "other devices keep the system driver as their initial choice");
        check(GpuPolicy.firstTurnip("cmi", true, true),
                "other devices may reuse a previously successful Turnip choice");

        check("SYSMEM".equals(GpuPolicy.defaultTurnipMode("umi")),
                "umi must start Turnip in sysmem mode during Adreno 650 bring-up");
        check("SYSMEM".equals(GpuPolicy.defaultTurnipMode("UMI")),
                "Umi sysmem default must be case-insensitive");
        check("SAFE".equals(GpuPolicy.defaultTurnipMode("cmi")),
                "other devices keep the established safe no-UBWC default");
        check("SAFE".equals(GpuPolicy.defaultTurnipMode(null)),
                "unknown devices keep the established safe no-UBWC default");

        System.out.println("GpuPolicyTest: all checks passed");
    }
}
