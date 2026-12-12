// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

/** Host-GPU policy that can be tested without Android framework classes. */
final class GpuPolicy {
    private GpuPolicy() { }

    /** Xiaomi Mi 10 (umi) must not silently fall back to CPU-only rendering. */
    static boolean required(String buildDevice) {
        return "umi".equalsIgnoreCase(buildDevice);
    }

    /** Prefer bundled Turnip on umi, or the last proven Turnip driver elsewhere. */
    static boolean firstTurnip(String buildDevice, boolean carriesTurnip, boolean lastTurnip) {
        return carriesTurnip && (required(buildDevice) || lastTurnip);
    }

    /**
     * Start umi with Turnip's sysmem path: the same Snapdragon 865 / Adreno 650 / 4.19.157
     * generation has a documented GMEM hang on one upstream Turnip workload. Keep UBWC off
     * until the system driver and Turnip's compression hints have been verified together.
     */
    static String defaultTurnipMode(String buildDevice) {
        return required(buildDevice) ? "SYSMEM" : "SAFE";
    }
}
