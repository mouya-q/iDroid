// SPDX-License-Identifier: GPL-3.0-or-later

package dev.idroid.panel;

/** Host-side regression tests for phone display defaults. */
public final class PhoneDisplayTest {
    private PhoneDisplayTest() { }

    private static void expect(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        expect(PhoneDisplay.recommendedWidth("umi") == 360, "umi should use 360 logical points");
        expect(PhoneDisplay.recommendedWidth("UMI") == 360, "device matching should ignore case");
        expect(PhoneDisplay.recommendedWidth("unknown") == 390, "other devices keep 390pt");
        expect(PhoneDisplay.recommendedWidth(null) == 390, "unknown device keeps 390pt");

        PhoneDisplay umi = new PhoneDisplay(PhoneDisplay.recommendedWidth("umi"), 3);
        expect(umi.width == 1080, "umi backing width should match 1080px panel");
        expect(umi.height == 2340, "umi backing height should match 2340px panel");
        expect(!umi.standard(), "umi's device default must be passed to ikernel");

        PhoneDisplay standard = new PhoneDisplay(PhoneDisplay.recommendedWidth("other"), 3);
        expect(standard.width == 1170 && standard.height == 2532,
                "non-umi default must remain unchanged");
        expect(standard.standard(), "non-umi default should remain the standard mode");
        System.out.println("PhoneDisplayTest: done");
    }
}
