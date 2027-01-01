/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.biometricservice.optical;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class AlphaCalculatorTest {
    private static final float EPS = 1e-4f;

    private static AlphaCalculator createLutCalculator(int[] aodBuckets) {
        float[] bl = {0f, 10f, 50f, 100f, 255f, 350f};
        float[] nits = {2f, 10f, 30f, 60f, 400f, 600f};
        return new AlphaCalculator(bl, nits, 2.2f, aodBuckets, 0.93f, 1.85f, 319.0f, 525.0f);
    }

    @Test
    public void nitsLookupInterpolatesAndClampsBounds() {
        AlphaCalculator calc = createLutCalculator(null);
        assertEquals(2f, calc.getNitsForBacklight(-5f), EPS);
        assertEquals(2f, calc.getNitsForBacklight(0f), EPS);
        assertEquals(6f, calc.getNitsForBacklight(5f), EPS);
        assertEquals(30f, calc.getNitsForBacklight(50f), EPS);
        assertEquals(600f, calc.getNitsForBacklight(350f), EPS);
        assertEquals(600f, calc.getNitsForBacklight(500f), EPS);
        assertEquals(350f, calc.getMaxBacklight(), EPS);
    }

    @Test
    public void alphaUsesGammaFormulaAndClampsAtMaxAlpha() {
        AlphaCalculator calc = createLutCalculator(null);
        // current=60 nits (bl=100), target=600 nits (bl=350), gamma=2.2
        float expected = (float) (1.0d - Math.pow(60.0d / 600.0d, 1.0d / 2.2d));
        assertEquals(expected, calc.getAlphaMaskLevel(100f, 350f, 1.0f), EPS);

        // current >= target -> 0 alpha
        assertEquals(0f, calc.getAlphaMaskLevel(350f, 350f, 1.0f), EPS);
        assertEquals(0f, calc.getAlphaMaskLevel(400f, 350f, 1.0f), EPS);

        // Very low nits -> clamped at maxAlpha (0.93f)
        AlphaCalculator lowMin = new AlphaCalculator(
                new float[] {0f, 350f}, new float[] {0.1f, 600f},
                2.2f, null, 0.93f, 1.85f, 319.0f, 525.0f);
        assertEquals(0.93f, lowMin.getAlphaMaskLevel(0f, 350f, 1.0f), EPS);
    }

    @Test
    public void fallbackFormulaAppliesWithoutLut() {
        AlphaCalculator calc = new AlphaCalculator(
                null, null, 2.2f, null, 0.93f, 1.85f, 319.0f, 525.0f);
        assertEquals(-1.0f, calc.getNitsForBacklight(100f), EPS);
        assertEquals(255.0f, calc.getMaxBacklight(), EPS);

        float lowAlpha = calc.getAlphaMaskLevel(20f, 319f, 1.0f);
        float highAlpha = calc.getAlphaMaskLevel(200f, 319f, 1.0f);
        assertTrue(lowAlpha > highAlpha);
        assertTrue(lowAlpha <= 0.93f && highAlpha >= 0.0f);
    }

    @Test
    public void aodBucketQuantizationUsesDeviceThresholdsAndFallback() {
        // Matches SM-G780G (r8q) config_aodBrightnessValues: {1, 14, 33, 56}
        AlphaCalculator calc = createLutCalculator(new int[] {1, 14, 33, 56});
        assertEquals(0f, calc.getAodBacklightValue(0f), EPS);    // 2 nits -> bl 0
        assertEquals(0f, calc.getAodBacklightValue(13f), EPS);   // 2 nits -> bl 0
        assertEquals(10f, calc.getAodBacklightValue(14f), EPS);  // 10 nits -> bl 10
        assertEquals(50f, calc.getAodBacklightValue(33f), EPS);  // 30 nits -> bl 50
        assertEquals(100f, calc.getAodBacklightValue(56f), EPS); // 60 nits -> bl 100

        AlphaCalculator noBuckets = createLutCalculator(null);
        assertEquals(0f, noBuckets.getAodBacklightValue(90f), EPS);   // <= 90 -> 2 nits
        assertEquals(100f, noBuckets.getAodBacklightValue(91f), EPS); // > 90 -> 60 nits
    }

    @Test
    public void resolveUdfpsBrightnessPrefersHalNitsThenDefaultNitsThenFallback() {
        AlphaCalculator calc = createLutCalculator(null);
        // HAL nits=400 -> exact bl=255
        assertEquals(255f, calc.resolveUdfpsBrightness(400), EPS);
        // HAL nits unavailable (-1) -> defaultOpticalNits=525 -> first LUT entry >= 525 is 600 (bl=350)
        assertEquals(350f, calc.resolveUdfpsBrightness(-1), EPS);

        // No LUT -> fallback defaultUdfpsBrightness=319
        AlphaCalculator noLut = new AlphaCalculator(
                null, null, 2.2f, null, 0.93f, 1.85f, 319.0f, 525.0f);
        assertEquals(319.0f, noLut.resolveUdfpsBrightness(500), EPS);
    }
}
