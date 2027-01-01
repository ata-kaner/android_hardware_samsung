/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.biometricservice.sensor;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.lineageos.biometricservice.sensor.FodModePolicy.DISPLAY_STATE_DOZE;
import static org.lineageos.biometricservice.sensor.FodModePolicy.DISPLAY_STATE_DOZE_SUSPEND;
import static org.lineageos.biometricservice.sensor.FodModePolicy.DISPLAY_STATE_OFF;
import static org.lineageos.biometricservice.sensor.FodModePolicy.DISPLAY_STATE_ON;
import static org.lineageos.biometricservice.sensor.FodModePolicy.DISPLAY_STATE_UNKNOWN;
import static org.lineageos.biometricservice.sensor.FodModePolicy.DISPLAY_STATE_VR;

import org.junit.Test;
import org.lineageos.biometricservice.sensor.FodModePolicy.FodMode;

public class FodModePolicyTest {
    @Test
    public void idleBiometricStateAlwaysDisablesFodAndIcon() {
        for (int state : new int[] {
                DISPLAY_STATE_UNKNOWN, DISPLAY_STATE_OFF, DISPLAY_STATE_ON,
                DISPLAY_STATE_DOZE, DISPLAY_STATE_DOZE_SUSPEND, DISPLAY_STATE_VR}) {
            assertEquals(FodMode.DISABLED,
                    FodModePolicy.computeDesiredMode(state, true, false, true));
            assertFalse(FodModePolicy.computeIconVisible(state, false, FodMode.AOD_FAST));
        }
    }

    @Test
    public void activeBiometricStateMapsDisplayStatesCorrectly() {
        assertEquals(FodMode.SCREEN_ON_FAST,
                FodModePolicy.computeDesiredMode(DISPLAY_STATE_ON, true, true, false));
        assertEquals(FodMode.AOD_STRICT,
                FodModePolicy.computeDesiredMode(DISPLAY_STATE_ON, false, true, false));
        assertEquals(FodMode.AOD_STRICT,
                FodModePolicy.computeDesiredMode(DISPLAY_STATE_DOZE, false, true, false));
        assertEquals(FodMode.AOD_STRICT,
                FodModePolicy.computeDesiredMode(DISPLAY_STATE_DOZE_SUSPEND, false, true, false));
        assertEquals(FodMode.AOD_STRICT,
                FodModePolicy.computeDesiredMode(DISPLAY_STATE_OFF, false, true, true));
        assertEquals(FodMode.DISABLED,
                FodModePolicy.computeDesiredMode(DISPLAY_STATE_OFF, false, true, false));
        assertEquals(FodMode.DISABLED,
                FodModePolicy.computeDesiredMode(DISPLAY_STATE_UNKNOWN, false, true, true));
    }

    @Test
    public void aodFastHeldAcrossStrictReEvaluationsUntilTimeoutOrStateExit() {
        assertEquals(FodMode.AOD_FAST,
                FodModePolicy.resolveEvaluation(FodMode.AOD_FAST, FodMode.AOD_STRICT));
        assertEquals(FodMode.SCREEN_ON_FAST,
                FodModePolicy.resolveEvaluation(FodMode.AOD_FAST, FodMode.SCREEN_ON_FAST));
        assertEquals(FodMode.DISABLED,
                FodModePolicy.resolveEvaluation(FodMode.AOD_FAST, FodMode.DISABLED));
    }

    @Test
    public void iconVisibilityMatchesDisplayAndAodFastState() {
        assertTrue(FodModePolicy.computeIconVisible(DISPLAY_STATE_ON, true, FodMode.SCREEN_ON_FAST));
        assertTrue(FodModePolicy.computeIconVisible(DISPLAY_STATE_DOZE, true, FodMode.AOD_STRICT));
        assertTrue(FodModePolicy.computeIconVisible(
                DISPLAY_STATE_DOZE_SUSPEND, true, FodMode.AOD_STRICT));
        assertFalse(FodModePolicy.computeIconVisible(DISPLAY_STATE_OFF, true, FodMode.AOD_STRICT));
        assertTrue(FodModePolicy.computeIconVisible(DISPLAY_STATE_OFF, true, FodMode.AOD_FAST));
    }
}
