/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.biometricservice.optical;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import org.junit.Before;
import org.junit.Test;
import org.lineageos.biometricservice.optical.OpticalSessionStateMachine.SessionState;
import org.lineageos.biometricservice.optical.OpticalSessionStateMachine.TimerId;
import org.lineageos.biometricservice.sensor.FodModePolicy;

import java.util.EnumMap;
import java.util.Map;

public class OpticalSessionStateMachineTest {
    private FakeEnv mEnv;
    private FakeTimers mTimers;
    private FakeActions mActions;
    private OpticalSessionStateMachine mSm;

    @Before
    public void setUp() {
        mEnv = new FakeEnv();
        mTimers = new FakeTimers();
        mActions = new FakeActions();
        OpticalSessionStateMachine.TimingConfig timings =
                new OpticalSessionStateMachine.TimingConfig(
                        50L, 34L, 66L, 500L, 150L, 300L, 10_000L, 1_000L, 1_500L, 11_000L, 1_500L,
                        false);
        mSm = new OpticalSessionStateMachine(timings, mEnv, mTimers, mActions);
    }

    @Test
    public void keyguardAuthDebouncesAndSkipsIfUnlocked() {
        mEnv.screenOn = true;
        mEnv.interactive = true;
        mEnv.keyguardLocked = true;

        mSm.onBiometricStateChanged(OpticalSessionStateMachine.BIO_STATE_KEYGUARD_AUTH);
        assertEquals(SessionState.KEYGUARD_DEBOUNCING, mSm.getState());
        assertEquals(Long.valueOf(50L), mTimers.scheduled.get(TimerId.KEYGUARD_DEBOUNCE));
        assertFalse(mSm.isMaskShowing());

        // Keyguard unlocks before 50ms debounce fires -> no HBM flash
        mEnv.keyguardLocked = false;
        mSm.onTimerFired(TimerId.KEYGUARD_DEBOUNCE);
        assertEquals(SessionState.IDLE, mSm.getState());
        assertEquals(0, mActions.showMaskCount);
    }

    @Test
    public void keyguardDebounceFlushedImmediatelyOnFingerDown() {
        mEnv.screenOn = true;
        mEnv.interactive = true;
        mEnv.keyguardLocked = true;

        mSm.onBiometricStateChanged(OpticalSessionStateMachine.BIO_STATE_KEYGUARD_AUTH);
        assertEquals(SessionState.KEYGUARD_DEBOUNCING, mSm.getState());

        mSm.onFingerDown();
        assertNull(mTimers.scheduled.get(TimerId.KEYGUARD_DEBOUNCE));
        assertEquals(SessionState.AWAITING_HBM, mSm.getState());
        assertTrue(mSm.isMaskShowing());
        assertEquals(Long.valueOf(150L), mTimers.scheduled.get(TimerId.HBM_READY_FALLBACK));

        mSm.onHbmChanged(true);
        assertEquals(SessionState.ILLUMINATING, mSm.getState());
        assertTrue(mSm.isCircleShowing());
        assertEquals(Long.valueOf(34L), mTimers.scheduled.get(TimerId.TOUCH_DOWN_DELIVERY));

        mSm.onTimerFired(TimerId.TOUCH_DOWN_DELIVERY);
        assertEquals(1, mActions.touchDownCount);
    }

    @Test
    public void hbmReadyFallbackEnforcesFullSettleDelayWhenHbmArrivesLate() {
        mEnv.screenOn = false;
        mEnv.interactive = false;

        mSm.onBiometricStateChanged(OpticalSessionStateMachine.BIO_STATE_KEYGUARD_AUTH);
        assertEquals(SessionState.SCREEN_OFF_ARMED, mSm.getState());

        mSm.onFingerDown();
        assertEquals(SessionState.AWAITING_HBM, mSm.getState());
        assertEquals(Long.valueOf(10_000L), mTimers.scheduled.get(TimerId.SCREEN_OFF_HBM_TIMEOUT));

        // 150ms fallback fires while HW HBM is still off -> circle shown, 500ms fallback armed
        mEnv.hwHbmEnabled = false;
        mSm.onTimerFired(TimerId.HBM_READY_FALLBACK);
        assertEquals(SessionState.ILLUMINATING, mSm.getState());
        assertTrue(mSm.isCircleShowing());
        assertEquals(Long.valueOf(500L), mTimers.scheduled.get(TimerId.TOUCH_DOWN_DELIVERY));

        // HW HBM finally arrives -> reschedules 34ms settle delay instead of firing immediately
        mSm.onHbmChanged(true);
        assertEquals(0, mActions.touchDownCount);
        assertEquals(Long.valueOf(34L), mTimers.scheduled.get(TimerId.TOUCH_DOWN_DELIVERY));

        mSm.onTimerFired(TimerId.TOUCH_DOWN_DELIVERY);
        assertEquals(1, mActions.touchDownCount);
    }

    @Test
    public void screenOffAuthSuccessShowsBlackMaskAndTurnsOffHbm() {
        mEnv.screenOn = false;
        mEnv.interactive = false;

        mSm.onBiometricStateChanged(OpticalSessionStateMachine.BIO_STATE_KEYGUARD_AUTH);
        mSm.onFingerDown();
        mSm.onHbmChanged(true);
        mSm.onTimerFired(TimerId.TOUCH_DOWN_DELIVERY);

        mSm.onAuthenticationSucceeded();
        assertEquals(SessionState.IDLE, mSm.getState());
        assertFalse(mSm.isMaskShowing());
        assertFalse(mSm.isCircleShowing());
        assertEquals(1, mActions.touchUpCount);
        assertEquals(1, mActions.showBlackMaskCount);
    }

    @Test
    public void enrollmentSkipsForcedTouchUpTimeoutAfterCaptureComplete() {
        mEnv.screenOn = true;
        mEnv.interactive = true;
        mEnv.hwHbmEnabled = true;

        mSm.onBiometricStateChanged(OpticalSessionStateMachine.BIO_STATE_ENROLLING);
        assertEquals(SessionState.HBM_ACTIVE, mSm.getState());

        mSm.onFingerDown();
        assertEquals(SessionState.ILLUMINATING, mSm.getState());

        mSm.onOpticalCaptureFinished();
        assertEquals(SessionState.CAPTURE_COMPLETE, mSm.getState());
        assertFalse(mSm.isCircleShowing());
        assertNull(mTimers.scheduled.get(TimerId.CAPTURE_FORCED_TOUCH_UP));
    }

    @Test
    public void nonEnrollmentSchedulesForcedTouchUpAfterCaptureComplete() {
        mEnv.screenOn = true;
        mEnv.interactive = true;
        mEnv.hwHbmEnabled = true;

        mSm.onBiometricStateChanged(OpticalSessionStateMachine.BIO_STATE_BP_AUTH);
        mSm.onFingerDown();
        mSm.onOpticalCaptureFinished();
        assertEquals(SessionState.CAPTURE_COMPLETE, mSm.getState());
        assertEquals(Long.valueOf(1_000L), mTimers.scheduled.get(TimerId.CAPTURE_FORCED_TOUCH_UP));

        mSm.onTimerFired(TimerId.CAPTURE_FORCED_TOUCH_UP);
        assertEquals(SessionState.HBM_ACTIVE, mSm.getState());
    }

    @Test
    public void hbmOffVerifyOnlyClearsStateWhenHardwareConfirmsOff() {
        mEnv.screenOn = true;
        mEnv.interactive = true;

        mSm.onBiometricStateChanged(OpticalSessionStateMachine.BIO_STATE_BP_AUTH);
        mSm.onHbmChanged(true);
        assertTrue(mSm.isHbmEnabled());

        mSm.onBiometricStateChanged(OpticalSessionStateMachine.BIO_STATE_IDLE);
        assertFalse(mSm.isMaskShowing());
        assertEquals(Long.valueOf(300L), mTimers.scheduled.get(TimerId.HBM_OFF_VERIFY));

        // Hardware still reports HBM active -> state stays true (does not falsely drop RR lock)
        mEnv.hwHbmEnabled = true;
        mSm.onTimerFired(TimerId.HBM_OFF_VERIFY);
        assertTrue(mSm.isHbmEnabled());
        assertEquals(0, mActions.hbmOffNotifications);

        // Hardware confirms off -> state clears and notifies MaskView
        mEnv.hwHbmEnabled = false;
        mSm.onTimerFired(TimerId.HBM_OFF_VERIFY);
        assertFalse(mSm.isHbmEnabled());
        assertEquals(1, mActions.hbmOffNotifications);
    }

    @Test
    public void screenOffTimeoutCleansUpLimitState() {
        mEnv.screenOn = false;
        mEnv.interactive = false;

        mSm.onBiometricStateChanged(OpticalSessionStateMachine.BIO_STATE_KEYGUARD_AUTH);
        mSm.onFingerDown();
        mSm.onHbmChanged(true);
        mSm.onTimerFired(TimerId.TOUCH_DOWN_DELIVERY);

        mSm.onTimerFired(TimerId.SCREEN_OFF_HBM_TIMEOUT);
        assertEquals(SessionState.SCREEN_OFF_ARMED, mSm.getState());
        assertFalse(mSm.isMaskShowing());
        assertFalse(mSm.isCircleShowing());
        assertEquals(1, mActions.touchUpCount);
        assertEquals(1, mActions.releaseWakeLockCount);
    }

    @Test
    public void displayOffTransitionsHbmActiveToScreenOffArmed() {
        mEnv.screenOn = true;
        mEnv.interactive = true;

        mSm.onBiometricStateChanged(OpticalSessionStateMachine.BIO_STATE_BP_AUTH);
        assertEquals(SessionState.HBM_ACTIVE, mSm.getState());

        mEnv.screenOn = false;
        mEnv.interactive = false;
        mSm.onDisplayStateChanged(FodModePolicy.DISPLAY_STATE_DOZE);
        assertEquals(SessionState.SCREEN_OFF_ARMED, mSm.getState());
        assertFalse(mSm.isMaskShowing());
    }

    @Test
    public void aodWithDisplayStateOnAndNonInteractiveTurnsOffHbm() {
        mEnv.screenOn = true;
        mEnv.interactive = true;
        mEnv.keyguardLocked = true;

        mSm.onBiometricStateChanged(OpticalSessionStateMachine.BIO_STATE_KEYGUARD_AUTH);
        mSm.onTimerFired(TimerId.KEYGUARD_DEBOUNCE);
        assertEquals(SessionState.HBM_ACTIVE, mSm.getState());
        assertTrue(mSm.isMaskShowing());

        // AOSP DozeService keeps Display.STATE_ON while interactive becomes false on AoD.
        mEnv.interactive = false;
        mSm.onDisplayStateChanged(FodModePolicy.DISPLAY_STATE_ON);
        assertEquals(SessionState.SCREEN_OFF_ARMED, mSm.getState());
        assertFalse(mSm.isMaskShowing());
    }

    @Test
    public void aodFailedScanKeepsHbmOnUntilTimeoutOrDozeSuspend() {
        mEnv.screenOn = true;
        mEnv.interactive = false;

        mSm.onBiometricStateChanged(OpticalSessionStateMachine.BIO_STATE_KEYGUARD_AUTH);
        assertEquals(SessionState.SCREEN_OFF_ARMED, mSm.getState());

        // First touch on AoD turns HBM on and illuminates circle.
        mSm.onFingerDown();
        mSm.onHbmChanged(true);
        assertEquals(SessionState.ILLUMINATING, mSm.getState());
        assertTrue(mSm.isMaskShowing());
        assertTrue(mSm.isCircleShowing());

        // Scan fails and finger lifts -> circle turns off, HBM stays ON in SCREEN_OFF_HBM_HOLD.
        mSm.onAuthenticationFailed();
        mSm.onFingerUp();
        assertEquals(SessionState.SCREEN_OFF_HBM_HOLD, mSm.getState());
        assertFalse(mSm.isCircleShowing());
        assertTrue(mSm.isMaskShowing());
        assertEquals(Long.valueOf(10_000L), mTimers.scheduled.get(TimerId.SCREEN_OFF_HBM_TIMEOUT));

        // Non-interactive STATE_ON / STATE_DOZE display callbacks keep HBM held.
        mSm.onDisplayStateChanged(FodModePolicy.DISPLAY_STATE_ON);
        assertEquals(SessionState.SCREEN_OFF_HBM_HOLD, mSm.getState());
        assertTrue(mSm.isMaskShowing());

        // Immediate retry on AoD illuminates directly without waiting for HBM.
        mSm.onFingerDown();
        assertEquals(SessionState.ILLUMINATING, mSm.getState());
        assertTrue(mSm.isCircleShowing());
        mSm.onFingerUp();
        assertEquals(SessionState.SCREEN_OFF_HBM_HOLD, mSm.getState());

        // Dropping to DOZE_SUSPEND tears down HBM cleanly.
        mEnv.screenOn = false;
        mSm.onDisplayStateChanged(FodModePolicy.DISPLAY_STATE_DOZE_SUSPEND);
        assertEquals(SessionState.SCREEN_OFF_ARMED, mSm.getState());
        assertFalse(mSm.isMaskShowing());
    }

    @Test
    public void halDisconnectDuringIlluminationCancelsTouchCleanly() {
        mEnv.screenOn = true;
        mEnv.interactive = true;
        mEnv.hwHbmEnabled = true;

        mSm.onBiometricStateChanged(OpticalSessionStateMachine.BIO_STATE_BP_AUTH);
        mSm.onFingerDown();
        assertEquals(SessionState.ILLUMINATING, mSm.getState());

        mSm.onHalDisconnected();
        assertEquals(SessionState.HBM_ACTIVE, mSm.getState());
        assertFalse(mSm.isCircleShowing());
        assertNull(mTimers.scheduled.get(TimerId.TOUCH_DOWN_DELIVERY));
    }

    private static final class FakeEnv implements OpticalSessionStateMachine.Environment {
        boolean screenOn;
        boolean interactive;
        boolean keyguardLocked;
        boolean hwHbmEnabled;

        @Override public boolean isScreenOnAndInteractive() { return screenOn && interactive; }
        @Override public boolean isScreenOn() { return screenOn; }
        @Override public boolean isKeyguardLocked() { return keyguardLocked; }
        @Override public boolean queryHwHbmEnabled() { return hwHbmEnabled; }
    }

    private static final class FakeTimers implements OpticalSessionStateMachine.TimerScheduler {
        final Map<TimerId, Long> scheduled = new EnumMap<>(TimerId.class);

        @Override public void schedule(TimerId id, long delayMs) { scheduled.put(id, delayMs); }
        @Override public void cancel(TimerId id) { scheduled.remove(id); }
        @Override public void cancelAll() { scheduled.clear(); }
    }

    private static final class FakeActions implements OpticalSessionStateMachine.ActionSink {
        int showMaskCount;
        int hideMaskCount;
        int showCircleCount;
        int hideCircleCount;
        int touchDownCount;
        int touchUpCount;
        int showBlackMaskCount;
        int hideBlackMaskCount;
        int releaseWakeLockCount;
        int hbmOffNotifications;

        @Override public void showMask() { showMaskCount++; }
        @Override public void hideMask(boolean deferRr) { hideMaskCount++; }
        @Override public void onHbmStateChanged(boolean enabled) {
            if (!enabled) hbmOffNotifications++;
        }
        @Override public void showCircle() { showCircleCount++; }
        @Override public void hideCircle() { hideCircleCount++; }
        @Override public void notifyTouchDown(boolean screenOnInteractive) { touchDownCount++; }
        @Override public void notifyTouchUp(boolean screenOn) { touchUpCount++; }
        @Override public void showBlackMask() { showBlackMaskCount++; }
        @Override public void hideBlackMask() { hideBlackMaskCount++; }
        @Override public void acquireWakeLock(long timeoutMs) {}
        @Override public void releaseWakeLockNow() { releaseWakeLockCount++; }
        @Override public void logDebug(String message) {}
        @Override public void logInfo(String message) {}
        @Override public void logWarn(String message) {}
    }
}
