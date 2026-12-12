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
}
