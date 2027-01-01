/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.biometricservice.optical;

import android.content.Context;
import android.hardware.biometrics.BiometricFingerprintConstants;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;
import android.util.Log;

import org.lineageos.biometricservice.config.BiometricsConfig;
import org.lineageos.biometricservice.framework.DisplayStateListener;
import org.lineageos.biometricservice.optical.OpticalSessionStateMachine.TimerId;
import org.lineageos.biometricservice.sensor.FingerprintSensorInfo;
import org.lineageos.biometricservice.sensor.FodController;

import java.util.EnumMap;
import java.util.Map;

/**
 * Coordinates the optical UDFPS pipeline by wiring {@link OpticalSessionStateMachine} to
 * {@link MaskView}, {@link BlackMaskView}, {@link FodController}, {@link DisplayStateListener},
 * and WakeLock management.
 *
 * <p>All entry points must be invoked on the main looper.
 */
public class SamsungOpticalUdfpsService
        implements DisplayStateListener.OnDisplayStateChangedListener, FodController.FodListener,
                   OpticalSessionStateMachine.Environment,
                   OpticalSessionStateMachine.TimerScheduler,
                   OpticalSessionStateMachine.ActionSink {
    private static final String TAG = "SB_OpticalUdfpsService";

    private final Handler mMain = new Handler(Looper.getMainLooper());
    private final DisplayStateListener mDisplayStateListener;
    private final MaskView mMaskView;
    private final BlackMaskView mBlackMaskView;
    private final FodController mFod;
    private final PowerManager.WakeLock mWakeLock;
    private final OpticalSessionStateMachine mStateMachine;
    private final Map<TimerId, Runnable> mTimerRunnables = new EnumMap<>(TimerId.class);

    private float mUdfpsBrightness;
    private volatile boolean mUseHwLightSource;
    private boolean mDestroyed;

    public SamsungOpticalUdfpsService(
            Context context, FodController fod, DisplayStateListener displayStateListener,
            FingerprintSensorInfo sensorInfo, BiometricsConfig config) {
        Log.i(TAG, "SamsungOpticalUdfpsService is starting");

        mFod = fod;
        mDisplayStateListener = displayStateListener;
        boolean isTablet = context.getResources().getConfiguration().smallestScreenWidthDp >= 600;
        PowerManager pm = context.getSystemService(PowerManager.class);
        if (pm != null) {
            mWakeLock = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, TAG + ":OpticalAuth");
            mWakeLock.setReferenceCounted(false);
        } else {
            mWakeLock = null;
        }

        mMaskView = new MaskView(context, config);
        mBlackMaskView = new BlackMaskView(context, config);

        mUseHwLightSource = mFod.getClient().isHwLightSourceSupported();
        mMaskView.setUseHwLightSource(mUseHwLightSource);

        mUdfpsBrightness = mMaskView.getDisplaySolution().getUdfpsBrightness(
                mFod.getClient().getSensorTargetNits());
        Log.i(TAG,
                "UDFPS target brightness: " + mUdfpsBrightness
                        + " hwLightSource=" + mUseHwLightSource + " tablet=" + isTablet);

        mMaskView.setUdfpsBrightness(mUdfpsBrightness);
        mMaskView.setSensorInfo(sensorInfo);
        mFod.getClient().setMaskBrightness(Math.round(mUdfpsBrightness));

        mMaskView.setDisplayStateListener(mDisplayStateListener);
        mBlackMaskView.setDisplayStateListener(mDisplayStateListener);

        OpticalSessionStateMachine.TimingConfig timings =
                new OpticalSessionStateMachine.TimingConfig(
                        config.keyguardSessionStartDebounceMs,
                        config.touchDownDeliveryDelayMs,
                        config.touchDownDeliveryDelayTabletHwLsMs,
                        config.touchDownHbmFallbackMs,
                        config.hbmReadyFallbackMs,
                        config.hbmOffVerifyDelayMs,
                        config.screenOffHbmTimeoutMs,
                        config.captureCompleteTouchUpTimeoutMs,
                        config.maxCircleTimeoutMs,
                        config.wakeLockTimeoutMs,
                        config.wakeLockReleaseDebounceMs,
                        isTablet);

        mStateMachine = new OpticalSessionStateMachine(timings, this, this, this);
        mStateMachine.setUseHwLightSource(mUseHwLightSource);

        for (TimerId id : TimerId.values()) {
            mTimerRunnables.put(id, () -> mStateMachine.onTimerFired(id));
        }

        mDisplayStateListener.addListener(this);
        mFod.setFodListener(this);
    }

    // ---- HAL & sensor updates ----

    public void updateSensorInfo(FingerprintSensorInfo sensorInfo) {
        if (mDestroyed || sensorInfo == null)
            return;
        mMaskView.setSensorInfo(sensorInfo);
    }

    public void onHalConnected() {
        if (mDestroyed)
            return;
        mUseHwLightSource = mFod.getClient().isHwLightSourceSupported();
        mMaskView.setUseHwLightSource(mUseHwLightSource);
        mStateMachine.setUseHwLightSource(mUseHwLightSource);

        mUdfpsBrightness = mMaskView.getDisplaySolution().getUdfpsBrightness(
                mFod.getClient().getSensorTargetNits());
        mMaskView.setUdfpsBrightness(mUdfpsBrightness);
        mFod.getClient().setMaskBrightness(Math.round(mUdfpsBrightness));
        Log.i(TAG,
                "Refreshed optical HAL config: brightness=" + mUdfpsBrightness
                        + " hwLightSource=" + mUseHwLightSource);
    }

    public void onHalDisconnected() {
        if (mDestroyed)
            return;
        mStateMachine.onHalDisconnected();
    }

    // ---- FodController.FodListener ----

    @Override
    public void onHbmChanged(boolean enabled) {
        if (mDestroyed)
            return;
        mStateMachine.onHbmChanged(enabled);
    }

    @Override
    public void onFingerDown(int x, int y) {
        if (mDestroyed)
            return;
        Log.i(TAG,
                "onFingerDown: (" + x + ", " + y
                        + ") [screenOn=" + mDisplayStateListener.isScreenOn()
                        + ", doze=" + mDisplayStateListener.isDoze()
                        + ", interactive=" + mDisplayStateListener.isInteractive()
                        + ", session=" + mStateMachine.getState() + "]");
        mStateMachine.onFingerDown();
    }

    @Override
    public void onFingerUp() {
        if (mDestroyed)
            return;
        mStateMachine.onFingerUp();
    }

    @Override
    public void onWokeFromAod() {
        if (mDestroyed)
            return;
        Log.i(TAG, "Woke from AoD, bio=" + mStateMachine.getBiometricState());
        mStateMachine.onWokeFromAod();
    }

    @Override
    public void onAodStateChanged(boolean armed, boolean fast) {
        if (mDestroyed)
            return;
        Log.d(TAG, "onAodStateChanged: armed=" + armed + ", fast=" + fast);
    }

    @Override
    public void onOpticalCaptureStarted() {
        if (mDestroyed)
            return;
        mStateMachine.onOpticalCaptureStarted();
    }

    @Override
    public void onOpticalCaptureFinished() {
        if (mDestroyed)
            return;
        mStateMachine.onOpticalCaptureFinished();
    }

    // ---- Authentication & biometric events ----

    public void onAuthenticationAcquired(int acquiredInfo) {
        if (mDestroyed)
            return;
        boolean shouldDisable =
                BiometricFingerprintConstants.shouldDisableUdfpsDisplayMode(acquiredInfo);
        if (shouldDisable) {
            Log.d(TAG, "Fingerprint image acquired (" + acquiredInfo + "); stopping illumination");
        }
        mStateMachine.onAuthenticationAcquired(shouldDisable);
    }

    public void onAuthenticationFailed() {
        if (mDestroyed)
            return;
        mStateMachine.onAuthenticationFailed();
    }

    public void onAuthenticationError(int errorCode, String errString) {
        if (mDestroyed)
            return;
        mStateMachine.onAuthenticationError(errorCode, errString);
    }

    public void onAuthenticationSucceeded() {
        if (mDestroyed)
            return;
        mStateMachine.onAuthenticationSucceeded();
    }

    public void onBiometricStateChanged(int newState) {
        if (Looper.myLooper() != Looper.getMainLooper()) {
            mMain.post(() -> onBiometricStateChanged(newState));
            return;
        }
        if (mDestroyed)
            return;
        mStateMachine.onBiometricStateChanged(newState);
    }

    // ---- DisplayStateListener ----

    @Override
    public void onDisplayStateChanged(int displayState) {
        mMain.post(() -> {
            if (mDestroyed)
                return;
            Log.d(TAG,
                    "onDisplayStateChanged: " + DisplayStateListener.stateToString(displayState)
                            + " (bio=" + mStateMachine.getBiometricState() + ", session="
                            + mStateMachine.getState() + ")");
            mStateMachine.onDisplayStateChanged(displayState);
        });
    }

    // ---- OpticalSessionStateMachine.Environment ----

    @Override
    public boolean isScreenOnAndInteractive() {
        return mDisplayStateListener.isScreenOn() && mDisplayStateListener.isInteractive();
    }

    @Override
    public boolean isScreenOn() {
        return mDisplayStateListener.isScreenOn();
    }

    @Override
    public boolean isKeyguardLocked() {
        return mDisplayStateListener.isKeyguardLocked();
    }

    @Override
    public boolean queryHwHbmEnabled() {
        return mFod.getClient().isHbmEnabled();
    }

    // ---- OpticalSessionStateMachine.TimerScheduler ----

    @Override
    public void schedule(TimerId id, long delayMs) {
        Runnable r = mTimerRunnables.get(id);
        if (r != null) {
            mMain.removeCallbacks(r);
            mMain.postDelayed(r, delayMs);
        }
    }

    @Override
    public void cancel(TimerId id) {
        Runnable r = mTimerRunnables.get(id);
        if (r != null) {
            mMain.removeCallbacks(r);
        }
    }

    @Override
    public void cancelAll() {
        for (Runnable r : mTimerRunnables.values()) {
            mMain.removeCallbacks(r);
        }
    }

    // ---- OpticalSessionStateMachine.ActionSink ----

    @Override
    public void showMask() {
        mMaskView.show();
        mMaskView.start();
    }

    @Override
    public void hideMask(boolean deferRefreshRateRelease) {
        mMaskView.hide(deferRefreshRateRelease);
        mMaskView.stop();
    }

    @Override
    public void onHbmStateChanged(boolean enabled) {
        mMaskView.onHbmStateChanged(enabled);
    }

    @Override
    public void showCircle() {
        if (mUseHwLightSource) {
            mFod.getClient().setHwLightSource(true);
        } else {
            mMaskView.showCircle();
        }
    }

    @Override
    public void hideCircle() {
        if (mUseHwLightSource) {
            mFod.getClient().setHwLightSource(false);
        } else {
            mMaskView.hideCircle();
        }
    }

    @Override
    public void notifyTouchDown(boolean screenOnInteractive) {
        int alpha = mMaskView.getCurrentAlpha();
        Log.d(TAG,
                "Delivering touch-down to HAL (alpha=" + alpha + ", screenOn="
                        + screenOnInteractive + ")");
        mFod.getClient().notifyTouchEvent(true, alpha, screenOnInteractive);
    }

    @Override
    public void notifyTouchUp(boolean screenOn) {
        mFod.getClient().notifyTouchEvent(false, 0, screenOn);
    }

    @Override
    public void showBlackMask() {
        Log.i(TAG, "Authentication succeeded from Screen-Off/AOD; showing black mask");
        mBlackMaskView.show();
    }

    @Override
    public void hideBlackMask() {
        mBlackMaskView.hide();
    }

    @Override
    public void acquireWakeLock(long timeoutMs) {
        if (mWakeLock == null)
            return;
        try {
            mWakeLock.acquire(timeoutMs);
        } catch (Exception e) {
            Log.w(TAG, "acquireWakeLock failed", e);
        }
    }

    @Override
    public void releaseWakeLockNow() {
        if (mWakeLock == null)
            return;
        try {
            if (mWakeLock.isHeld()) {
                mWakeLock.release();
                Log.d(TAG, "Auth wake lock released");
            }
        } catch (Exception e) {
            Log.w(TAG, "releaseWakeLockNow failed", e);
        }
    }

    @Override
    public void logDebug(String message) {
        Log.d(TAG, message);
    }

    @Override
    public void logInfo(String message) {
        Log.i(TAG, message);
    }

    @Override
    public void logWarn(String message) {
        Log.w(TAG, message);
    }

    // ---- Lifecycle ----

    public void destroy() {
        Log.i(TAG, "Destroying SamsungOpticalUdfpsService");
        mDestroyed = true;
        mStateMachine.destroy();
        mMain.removeCallbacksAndMessages(null);
        mFod.setFodListener(null);
        mDisplayStateListener.removeListener(this);
    }
}
