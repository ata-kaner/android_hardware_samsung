/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.biometricservice.optical;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import org.junit.Before;
import org.junit.Test;

import java.util.ArrayList;
import java.util.List;

public class DisplayColorSuppressorTest {
    private FakeBackend mBackend;
    private DisplayColorSuppressor mSuppressor;

    @Before
    public void setUp() {
        mBackend = new FakeBackend();
        mSuppressor = new DisplayColorSuppressor(mBackend, 50L);
    }

    @Test
    public void noOpWhenNeitherNightLightNorExtraDimActive() {
        mSuppressor.suppress();
        assertFalse(mSuppressor.isSuppressed());
        assertEquals(0, mBackend.sfClearCount);

        mSuppressor.reassertSuppressed();
        assertEquals(0, mBackend.sfClearCount);

        mSuppressor.restore();
        assertTrue(mBackend.nightTempWrites.isEmpty());
        assertTrue(mBackend.rbcStrengthWrites.isEmpty());
    }

    @Test
    public void nightLightSuppressAndRestoreNudgesAndSettlesBack() {
        mBackend.nightActive = true;
        mBackend.nightTemp = 2850;

        mSuppressor.suppress();
        assertTrue(mSuppressor.isSuppressed());
        assertEquals(1, mBackend.sfClearCount);

        mSuppressor.reassertSuppressed();
        assertEquals(2, mBackend.sfClearCount);

        mSuppressor.restore();
        assertFalse(mSuppressor.isSuppressed());
        assertEquals(List.of(2851), mBackend.nightTempWrites);
        assertEquals(2851, mBackend.nightTemp);
        assertNotNull(mBackend.scheduledAction);
        assertEquals(50L, mBackend.scheduledDelayMs);

        mBackend.runScheduled();
        assertEquals(List.of(2851, 2850), mBackend.nightTempWrites);
        assertEquals(2850, mBackend.nightTemp);
    }

    @Test
    public void nightLightAtMaxTempNudgesDownward() {
        mBackend.nightActive = true;
        mBackend.nightTemp = mBackend.maxNightTemp;

        mSuppressor.suppress();
        mSuppressor.restore();
        assertEquals(List.of(mBackend.maxNightTemp - 1), mBackend.nightTempWrites);

        mBackend.runScheduled();
        assertEquals(
                List.of(mBackend.maxNightTemp - 1, mBackend.maxNightTemp),
                mBackend.nightTempWrites);
    }

    @Test
    public void rapidSuppressDuringSettleWindowPreventsTemperatureDrift() {
        mBackend.nightActive = true;
        mBackend.nightTemp = 2850;

        // First cycle: suppress -> restore (nudges to 2851, schedules 50ms restore to 2850)
        mSuppressor.suppress();
        mSuppressor.restore();
        assertEquals(2851, mBackend.nightTemp);
        assertNotNull(mBackend.scheduledAction);

        // Second cycle starts before the 50ms settle timer runs
        mSuppressor.suppress();
        assertNull(mBackend.scheduledAction);
        assertTrue(mSuppressor.isSuppressed());

        // Second restore goes directly back to 2850 in a single write (no drift to 2852)
        mSuppressor.restore();
        assertEquals(2850, mBackend.nightTemp);
        assertEquals(List.of(2851, 2850), mBackend.nightTempWrites);
        assertNull(mBackend.scheduledAction);
    }

    @Test
    public void manualTemperatureChangeDuringSettleWindowIsPreserved() {
        mBackend.nightActive = true;
        mBackend.nightTemp = 2850;

        mSuppressor.suppress();
        mSuppressor.restore();
        assertEquals(2851, mBackend.nightTemp);

        // User drags slider to 3200K during the 50ms settle window
        mBackend.nightTemp = 3200;
        mBackend.runScheduled();

        assertEquals(3200, mBackend.nightTemp);
        assertEquals(List.of(2851), mBackend.nightTempWrites);
    }

    @Test
    public void extraDimOnlySuppressAndRestoreNudgesByTwoAndSettlesBack() {
        mBackend.rbcActive = true;
        mBackend.rbcLevel = 50;

        mSuppressor.suppress();
        assertTrue(mSuppressor.isSuppressed());
        assertEquals(1, mBackend.sfClearCount);

        mSuppressor.restore();
        assertFalse(mSuppressor.isSuppressed());
        assertEquals(List.of(52), mBackend.rbcStrengthWrites);
        assertEquals(52, mBackend.rbcLevel);
        assertNotNull(mBackend.scheduledAction);

        mBackend.runScheduled();
        assertEquals(List.of(52, 50), mBackend.rbcStrengthWrites);
        assertEquals(50, mBackend.rbcLevel);
    }

    @Test
    public void extraDimAtMaxBoundaryNudgesDownward() {
        mBackend.rbcActive = true;
        mBackend.rbcLevel = 99;

        mSuppressor.suppress();
        mSuppressor.restore();
        assertEquals(List.of(97), mBackend.rbcStrengthWrites);

        mBackend.runScheduled();
        assertEquals(List.of(97, 99), mBackend.rbcStrengthWrites);
    }

    @Test
    public void nightLightTurnedOffMidSessionSkipsRestore() {
        mBackend.nightActive = true;
        mBackend.nightTemp = 2850;

        mSuppressor.suppress();
        assertTrue(mSuppressor.isSuppressed());

        mBackend.nightActive = false;
        mSuppressor.restore();
        assertFalse(mSuppressor.isSuppressed());
        assertTrue(mBackend.nightTempWrites.isEmpty());
        assertNull(mBackend.scheduledAction);
    }

    @Test
    public void surfaceFlingerFailureDoesNotMarkSuppressed() {
        mBackend.nightActive = true;
        mBackend.sfClearResult = false;

        mSuppressor.suppress();
        assertFalse(mSuppressor.isSuppressed());

        mSuppressor.restore();
        assertTrue(mBackend.nightTempWrites.isEmpty());
    }

    private static final class FakeBackend implements DisplayColorSuppressor.Backend {
        boolean nightActive;
        int nightTemp = 2850;
        int minNightTemp = 2596;
        int maxNightTemp = 4082;
        final List<Integer> nightTempWrites = new ArrayList<>();

        boolean rbcActive;
        int rbcLevel = 50;
        final List<Integer> rbcStrengthWrites = new ArrayList<>();

        boolean sfClearResult = true;
        int sfClearCount;
        Runnable scheduledAction;
        long scheduledDelayMs;

        void runScheduled() {
            Runnable action = scheduledAction;
            scheduledAction = null;
            if (action != null) {
                action.run();
            }
        }

        @Override
        public boolean isNightDisplayActivated() {
            return nightActive;
        }

        @Override
        public int getNightDisplayColorTemperature() {
            return nightTemp;
        }

        @Override
        public int getMinNightDisplayColorTemperature() {
            return minNightTemp;
        }

        @Override
        public int getMaxNightDisplayColorTemperature() {
            return maxNightTemp;
        }

        @Override
        public void setNightDisplayColorTemperature(int temperature) {
            nightTemp = temperature;
            nightTempWrites.add(temperature);
        }

        @Override
        public boolean isReduceBrightColorsActivated() {
            return rbcActive;
        }

        @Override
        public int getReduceBrightColorsLevel() {
            return rbcLevel;
        }

        @Override
        public void setReduceBrightColorsStrength(int strength) {
            rbcLevel = strength;
            rbcStrengthWrites.add(strength);
        }

        @Override
        public boolean clearSurfaceFlingerColorMatrix() {
            sfClearCount++;
            return sfClearResult;
        }

        @Override
        public void scheduleRestoreStep(Runnable action, long delayMs) {
            scheduledAction = action;
            scheduledDelayMs = delayMs;
        }

        @Override
        public void cancelScheduledRestore() {
            scheduledAction = null;
        }

        @Override
        public void logDebug(String message) {}

        @Override
        public void logWarn(String message) {}
    }
}
