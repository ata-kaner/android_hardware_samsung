/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.biometricservice.optical;

import android.app.KeyguardManager;
import android.content.Context;
import android.hardware.biometrics.BiometricFingerprintConstants;
import android.hardware.biometrics.BiometricStateListener;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;
import android.util.Log;
import android.view.Display;

import org.lineageos.biometricservice.config.BiometricsConfig;
import org.lineageos.biometricservice.framework.DisplayStateListener;
import org.lineageos.biometricservice.sensor.FingerprintSensorInfo;
import org.lineageos.biometricservice.sensor.FodController;

/**
 * Coordinates the optical UDFPS pipeline: dim layer and atomic HBM ({@link HbmController} /
 * {@link MaskView}), illumination circle ({@link LightSourceView}), post-unlock anti-flash mask
 * ({@link BlackMaskView}), and delayed touch-down delivery to the vendor HAL.
 *
 * <p>All entry points must be invoked on the main looper.
 */
public class SamsungOpticalUdfpsService
        implements DisplayStateListener.OnDisplayStateChangedListener, FodController.FodListener,
                   HbmController.Callback {
    private static final String TAG = "SB_OpticalUdfpsService";

    private final Handler mMain = new Handler(Looper.getMainLooper());
    private final BiometricsConfig mConfig;
    private final DisplayStateListener mDisplayStateListener;
    private final MaskView mMaskView;
    private final BlackMaskView mBlackMaskView;
    private final HbmController mHbmController;
    private final FodController mFod;
    private final KeyguardManager mKeyguardManager;
    private final PowerManager mPowerManager;
    private final PowerManager.WakeLock mWakeLock;
    private final boolean mIsTablet;

    private float mUdfpsBrightness;
    private volatile boolean mUseHwLightSource;

    private int mDisplayState = Display.STATE_UNKNOWN;
    private int mBiometricState = BiometricStateListener.STATE_IDLE;
    private volatile boolean mFingerDown;
    private volatile boolean mTouchDownDelivered;
    private volatile boolean mSessionStartedFromScreenOff;
    private boolean mTouchDownAwaitingHbm;
    private boolean mDestroyed;

    private final Runnable mReleaseWakeLockRunnable = this::releaseWakeLockNow;
    private final Runnable mCircleTimeoutRunnable = this::stopCircleIllumination;
    private final Runnable mForcedTouchUpRunnable = this::onForcedTouchUpTimeout;
    private final Runnable mDeliverTouchDownRunnable = this::deliverTouchDown;
    private final Runnable mDeferredKeyguardStartRunnable = this::startDeferredKeyguardSession;

    public SamsungOpticalUdfpsService(
            Context context, FodController fod, DisplayStateListener displayStateListener,
            FingerprintSensorInfo sensorInfo, BiometricsConfig config) {
        Log.i(TAG, "SamsungOpticalUdfpsService is starting");

        mConfig = config;
        mFod = fod;
        mDisplayStateListener = displayStateListener;
        mIsTablet = context.getResources().getConfiguration().smallestScreenWidthDp >= 600;
        mKeyguardManager = context.getSystemService(KeyguardManager.class);
        mPowerManager = context.getSystemService(PowerManager.class);
        if (mPowerManager != null) {
            mWakeLock =
                    mPowerManager.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, TAG + ":OpticalAuth");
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
                        + " hwLightSource=" + mUseHwLightSource + " tablet=" + mIsTablet);

        mMaskView.setUdfpsBrightness(mUdfpsBrightness);
        mMaskView.setSensorInfo(sensorInfo);

        mFod.getClient().setMaskBrightness(Math.round(mUdfpsBrightness));

        mMaskView.setDisplayStateListener(mDisplayStateListener);
        mBlackMaskView.setDisplayStateListener(mDisplayStateListener);
        mDisplayStateListener.addListener(this);

        mHbmController = new HbmController(
                mMain, mMaskView, mDisplayStateListener, mFod.getClient(), this, config);

        mFod.setFodListener(this);
    }

    // ---- Deferred tasks ----

    private void onForcedTouchUpTimeout() {
        if (mFingerDown) {
            Log.d(TAG, "Capture-completed touch-up timeout expired; forcing finger-up cleanup");
            onFingerUp();
        }
    }

    private void deliverTouchDown() {
        mTouchDownAwaitingHbm = false;
        if (mDestroyed || !mFingerDown)
            return;
        mTouchDownDelivered = true;
        int alpha = mMaskView.getCurrentAlpha();
        boolean screenOn =
                mDisplayStateListener.isScreenOn() && mDisplayStateListener.isInteractive();
        Log.d(TAG,
                "Delivering touch-down to HAL (alpha=" + alpha + ", screenOn=" + screenOn + ")");
        mFod.getClient().notifyTouchEvent(true, alpha, screenOn);
    }

    private void startDeferredKeyguardSession() {
        if (mDestroyed)
            return;
        if (mBiometricState != BiometricStateListener.STATE_KEYGUARD_AUTH) {
            return;
        }
        if (mKeyguardManager != null && !mKeyguardManager.isKeyguardLocked()) {
            Log.d(TAG, "Skipping deferred keyguard HBM start: keyguard already unlocked");
            return;
        }
        mHbmController.startSession();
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

        mUdfpsBrightness = mMaskView.getDisplaySolution().getUdfpsBrightness(
                mFod.getClient().getSensorTargetNits());
        mMaskView.setUdfpsBrightness(mUdfpsBrightness);
        mFod.getClient().setMaskBrightness(Math.round(mUdfpsBrightness));
        Log.i(TAG,
                "Refreshed optical HAL config: brightness=" + mUdfpsBrightness
                        + " hwLightSource=" + mUseHwLightSource);
    }

    // ---- FodController.FodListener ----

    @Override
    public void onHbmChanged(boolean enabled) {
        if (mDestroyed)
            return;
        mHbmController.onHbmChanged(enabled);
        if (enabled && mTouchDownAwaitingHbm && mFingerDown) {
            mMain.removeCallbacks(mDeliverTouchDownRunnable);
            mMain.post(mDeliverTouchDownRunnable);
        }
    }

    @Override
    public void onFingerDown(int x, int y) {
        if (mDestroyed)
            return;
        if (mBiometricState == BiometricStateListener.STATE_IDLE) {
            Log.d(TAG, "onFingerDown ignored while biometric state is IDLE");
            return;
        }
        if (mFingerDown) {
            Log.d(TAG, "Ignoring duplicate onFingerDown while finger already down");
            return;
        }
        Log.i(TAG,
                "onFingerDown: (" + x + ", " + y
                        + ") [screenOn=" + mDisplayStateListener.isScreenOn()
                        + ", doze=" + mDisplayStateListener.isDoze()
                        + ", interactive=" + mDisplayStateListener.isInteractive()
                        + ", hbmState=" + mHbmController.getState() + "]");

        mMain.removeCallbacks(mForcedTouchUpRunnable);
        mMain.removeCallbacks(mDeferredKeyguardStartRunnable);
        mFingerDown = true;

        acquireWakeLock(mConfig.wakeLockTimeoutMs);

        if (!mDisplayStateListener.isScreenOn() || mDisplayStateListener.isDoze()
                || !mDisplayStateListener.isInteractive()) {
            // Do NOT call PowerManager.wakeUp() here: AOSP SystemUI (DozeService) already moves
            // the panel to doze screen state ON while keeping the device in AoD/Screen-Off UI.
            // Calling PowerManager.wakeUp() forces Keyguard to exit Doze into the Lockscreen.
            mSessionStartedFromScreenOff = true;
        }

        mHbmController.onFingerDown();
        mHbmController.runWhenHbmReady(this::illuminateAndScheduleTouchDown);
    }

    @Override
    public void onFingerUp() {
        if (mDestroyed)
            return;
        Log.d(TAG, "onFingerUp");
        mFingerDown = false;
        mMain.removeCallbacks(mForcedTouchUpRunnable);
        mMain.removeCallbacks(mDeliverTouchDownRunnable);
        mHbmController.clearPendingTouchAction();

        stopCircleIllumination();
        deliverTouchUpIfNeeded();

        if (mBiometricState == BiometricStateListener.STATE_IDLE) {
            mHbmController.stopSession();
        } else if (mHbmController.getState() == HbmController.State.DISPLAY_LIMIT) {
            mHbmController.onScreenOffFingerUp();
        }
        scheduleReleaseWakeLock(mConfig.wakeLockReleaseDebounceMs);
    }

    @Override
    public void onWokeFromAod() {
        if (mDestroyed)
            return;
        Log.i(TAG, "Woke from AoD, bio=" + mBiometricState);
        if (mBiometricState != BiometricStateListener.STATE_IDLE) {
            mHbmController.onDisplayStateChanged(Display.STATE_ON);
        }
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
        Log.d(TAG, "onOpticalCaptureStarted");
        if (!mFingerDown && mBiometricState != BiometricStateListener.STATE_IDLE) {
            mFingerDown = true;
            acquireWakeLock(mConfig.wakeLockTimeoutMs);
            mHbmController.onFingerDown();
            mHbmController.runWhenHbmReady(this::startCircleIllumination);
        }
    }

    @Override
    public void onOpticalCaptureFinished() {
        if (mDestroyed)
            return;
        Log.i(TAG, "onOpticalCaptureFinished: stopping illumination");
        mMain.removeCallbacks(mDeliverTouchDownRunnable);
        mHbmController.clearPendingTouchAction();
        stopCircleIllumination();

        if (mFingerDown && mBiometricState != BiometricStateListener.STATE_ENROLLING) {
            mMain.removeCallbacks(mForcedTouchUpRunnable);
            mMain.postDelayed(
                    mForcedTouchUpRunnable, mConfig.captureCompleteTouchUpTimeoutMs);
        }
        if (mBiometricState == BiometricStateListener.STATE_IDLE) {
            mHbmController.stopSession();
        }
    }

    // ---- HbmController.Callback ----

    @Override
    public void onScreenOffHbmTimeout() {
        if (mDestroyed)
            return;
        mFingerDown = false;
        mMain.removeCallbacks(mDeliverTouchDownRunnable);
        mMain.removeCallbacks(mForcedTouchUpRunnable);
        stopCircleIllumination();
        deliverTouchUpIfNeeded();
        releaseWakeLockNow();
    }

    // ---- Authentication events ----

    public void onAuthenticationAcquired(int acquiredInfo) {
        if (BiometricFingerprintConstants.shouldDisableUdfpsDisplayMode(acquiredInfo)) {
            Log.d(TAG, "Fingerprint image acquired (" + acquiredInfo + "); stopping illumination");
            onOpticalCaptureFinished();
        }
    }

    public void onAuthenticationFailed() {
        Log.i(TAG, "Fingerprint scan failed; stopping illumination");
        mMain.removeCallbacks(mDeliverTouchDownRunnable);
        mHbmController.clearPendingTouchAction();
        stopCircleIllumination();
        mBlackMaskView.hide();
        if (mBiometricState == BiometricStateListener.STATE_IDLE) {
            mHbmController.stopSession();
        }
    }

    public void onAuthenticationError(int errorCode, String errString) {
        Log.i(TAG, "Fingerprint error (" + errorCode + ": " + errString + "); stopping session");
        mFingerDown = false;
        mMain.removeCallbacks(mDeferredKeyguardStartRunnable);
        mMain.removeCallbacks(mDeliverTouchDownRunnable);
        mMain.removeCallbacks(mForcedTouchUpRunnable);
        stopCircleIllumination();
        deliverTouchUpIfNeeded();
        mHbmController.stopSession();
        mBlackMaskView.hide();
        releaseWakeLockNow();
    }

    public void onAuthenticationSucceeded() {
        Log.i(TAG, "Fingerprint scan succeeded; stopping illumination and HBM");
        mFingerDown = false;
        mMain.removeCallbacks(mDeferredKeyguardStartRunnable);
        mMain.removeCallbacks(mDeliverTouchDownRunnable);
        mMain.removeCallbacks(mForcedTouchUpRunnable);
        stopCircleIllumination();
        deliverTouchUpIfNeeded();

        boolean fromScreenOff = mSessionStartedFromScreenOff || !mDisplayStateListener.isScreenOn()
                || !mDisplayStateListener.isInteractive();
        mHbmController.stopSession();

        if (fromScreenOff) {
            Log.i(TAG, "Authentication succeeded from Screen-Off/AOD; showing black mask");
            mBlackMaskView.show();
        }
    }

    // ---- DisplayStateListener ----

    @Override
    public void onDisplayStateChanged(int displayState) {
        mMain.post(() -> {
            if (mDestroyed)
                return;
            mDisplayState = displayState;
            Log.d(TAG,
                    "onDisplayStateChanged: " + DisplayStateListener.stateToString(displayState)
                            + " (bio=" + mBiometricState + ", hbmState="
                            + mHbmController.getState() + ", fingerDown=" + mFingerDown + ")");

            if (!mFingerDown
                    && (displayState == Display.STATE_DOZE
                            || displayState == Display.STATE_DOZE_SUSPEND
                            || displayState == Display.STATE_OFF)) {
                mHbmController.onDisplayStateChanged(displayState);
            } else if (displayState == Display.STATE_ON) {
                mHbmController.onDisplayStateChanged(displayState);
            }
        });
    }

    // ---- Biometric state ----

    public void onBiometricStateChanged(int newState) {
        if (Looper.myLooper() != Looper.getMainLooper()) {
            mMain.post(() -> onBiometricStateChanged(newState));
            return;
        }
        if (mDestroyed)
            return;
        Log.i(TAG, "onBiometricStateChanged: " + mBiometricState + " -> " + newState);
        mBiometricState = newState;

        if (newState != BiometricStateListener.STATE_IDLE) {
            boolean screenOff = !mDisplayStateListener.isScreenOn()
                    || mDisplayStateListener.isDoze() || !mDisplayStateListener.isInteractive();
            mSessionStartedFromScreenOff = screenOff;
            mMain.removeCallbacks(mDeferredKeyguardStartRunnable);

            if (newState == BiometricStateListener.STATE_KEYGUARD_AUTH && !screenOff) {
                if (mKeyguardManager != null && !mKeyguardManager.isKeyguardLocked()) {
                    Log.d(TAG, "Ignoring KEYGUARD_AUTH while keyguard is already unlocked");
                    return;
                }
                mMain.postDelayed(
                        mDeferredKeyguardStartRunnable, mConfig.keyguardSessionStartDebounceMs);
            } else {
                mHbmController.startSession();
            }
        } else {
            mFingerDown = false;
            mSessionStartedFromScreenOff = false;
            mMain.removeCallbacks(mDeferredKeyguardStartRunnable);
            mMain.removeCallbacks(mDeliverTouchDownRunnable);
            mMain.removeCallbacks(mForcedTouchUpRunnable);
            stopCircleIllumination();
            deliverTouchUpIfNeeded();
            mHbmController.stopSession();
            releaseWakeLockNow();
        }
    }

    // ---- Illumination & touch delivery ----

    private void illuminateAndScheduleTouchDown() {
        if (mDestroyed || !mFingerDown)
            return;
        startCircleIllumination();
        long delayMs = (mIsTablet && mUseHwLightSource)
                ? mConfig.touchDownDeliveryDelayTabletHwLsMs
                : mConfig.touchDownDeliveryDelayMs;
        // The illumination is what enables HBM, so the HBM ready fallback may have run this
        // before it is on. Capturing before then gives a dark image, so wait for it.
        mTouchDownAwaitingHbm = !mHbmController.isHbmEnabled();
        if (mTouchDownAwaitingHbm) {
            delayMs = mConfig.touchDownHbmFallbackMs;
        }
        mMain.removeCallbacks(mDeliverTouchDownRunnable);
        mMain.postDelayed(mDeliverTouchDownRunnable, delayMs);
    }

    private void startCircleIllumination() {
        mMain.removeCallbacks(mCircleTimeoutRunnable);
        if (mUseHwLightSource) {
            mFod.getClient().setHwLightSource(true);
        } else {
            mMaskView.showCircle();
        }
        mMain.postDelayed(mCircleTimeoutRunnable, mConfig.maxCircleTimeoutMs);
    }

    private void stopCircleIllumination() {
        mMain.removeCallbacks(mCircleTimeoutRunnable);
        if (mUseHwLightSource) {
            mFod.getClient().setHwLightSource(false);
        } else {
            mMaskView.hideCircle();
        }
    }

    private void deliverTouchUpIfNeeded() {
        if (mTouchDownDelivered) {
            mTouchDownDelivered = false;
            mFod.getClient().notifyTouchEvent(false, 0, mDisplayStateListener.isScreenOn());
        }
    }

    // ---- WakeLock management ----

    private void acquireWakeLock(long timeoutMs) {
        if (mWakeLock == null)
            return;
        try {
            mMain.removeCallbacks(mReleaseWakeLockRunnable);
            mWakeLock.acquire(timeoutMs);
        } catch (Exception e) {
            Log.w(TAG, "acquireWakeLock failed", e);
        }
    }

    private void scheduleReleaseWakeLock(long delayMs) {
        if (mWakeLock == null)
            return;
        mMain.removeCallbacks(mReleaseWakeLockRunnable);
        mMain.postDelayed(mReleaseWakeLockRunnable, delayMs);
    }

    private void releaseWakeLockNow() {
        if (mWakeLock == null)
            return;
        try {
            mMain.removeCallbacks(mReleaseWakeLockRunnable);
            if (mWakeLock.isHeld()) {
                mWakeLock.release();
                Log.d(TAG, "Auth wake lock released");
            }
        } catch (Exception e) {
            Log.w(TAG, "releaseWakeLockNow failed", e);
        }
    }

    // ---- Lifecycle ----

    public void destroy() {
        Log.i(TAG, "Destroying SamsungOpticalUdfpsService");
        mDestroyed = true;
        mMain.removeCallbacksAndMessages(null);
        stopCircleIllumination();
        deliverTouchUpIfNeeded();
        releaseWakeLockNow();
        mFod.setFodListener(null);
        mDisplayStateListener.removeListener(this);
        mBlackMaskView.hide();
        mHbmController.destroy();
    }
}
