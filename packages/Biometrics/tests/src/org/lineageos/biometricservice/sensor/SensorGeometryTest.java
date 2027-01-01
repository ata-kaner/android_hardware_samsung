/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.biometricservice.sensor;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class SensorGeometryTest {
    @Test
    public void rotationTransformsComputeExpectedTopLeft() {
        // Natural portrait display 1080x2400, sensor centered at (540, 2100), imageSize=200 (half=100)
        SensorGeometry g = new SensorGeometry(540, 2100, 100, 200, "00FF00");

        // ROTATION_0 (1080x2400): (540-100, 2100-100) = (440, 2000)
        assertArrayEquals(new int[] {440, 2000},
                g.getImageTopLeft(1080, 2400, SensorGeometry.ROTATION_0));

        // ROTATION_90 (2400x1080): (2100-100, 1080-540-100) = (2000, 440)
        assertArrayEquals(new int[] {2000, 440},
                g.getImageTopLeft(2400, 1080, SensorGeometry.ROTATION_90));

        // ROTATION_180 (1080x2400): (1080-540-100, 2400-2100-100) = (440, 200)
        assertArrayEquals(new int[] {440, 200},
                g.getImageTopLeft(1080, 2400, SensorGeometry.ROTATION_180));

        // ROTATION_270 (2400x1080): (2400-2100-100, 540-100) = (200, 440)
        assertArrayEquals(new int[] {200, 440},
                g.getImageTopLeft(2400, 1080, SensorGeometry.ROTATION_270));
    }

    @Test
    public void defaultsHandleMissingImageSizeAndLightColor() {
        SensorGeometry g = new SensorGeometry(540, 2100, 95, 0, "  ");
        assertEquals(190, g.sensorImageSize);
        assertEquals("FFFFFF", g.lightColor);

        SensorGeometry fallback = SensorGeometry.createDefault(1080, 2400, 405.0f, null);
        assertEquals(540, fallback.sensorX);
        assertTrue(fallback.sensorY > 1800 && fallback.sensorY < 2400);
        assertTrue(fallback.sensorRadius > 0);
        assertEquals("FFFFFF", fallback.lightColor);
    }

    @Test
    public void parseLightColorHandlesFormatsAndFallbacks() {
        assertEquals(0xFF00FF00, SensorGeometry.parseLightColorArgb("00FF00"));
        assertEquals(0xFF00FF00, SensorGeometry.parseLightColorArgb("#00ff00"));
        assertEquals(0xFF123456, SensorGeometry.parseLightColorArgb("0x123456"));
        assertEquals(0x80ABCDEF, SensorGeometry.parseLightColorArgb("80ABCDEF"));
        assertEquals(SensorGeometry.COLOR_WHITE, SensorGeometry.parseLightColorArgb("not-hex"));
        assertEquals(SensorGeometry.COLOR_WHITE, SensorGeometry.parseLightColorArgb(null));
        assertEquals(SensorGeometry.COLOR_WHITE, SensorGeometry.parseLightColorArgb("1234"));
    }
}
