/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.biometricservice.sensor;

import android.content.Context;
import android.graphics.Point;
import android.os.Handler;
import android.util.Log;

import org.lineageos.biometricservice.config.BiometricsConfig;
import org.lineageos.biometricservice.framework.DisplayStateListener;
import org.lineageos.biometricservice.hal.SehFingerprintClient;
import org.lineageos.biometricservice.optical.SamsungOpticalUdfpsService;

/**
 * Controller for optical under-display fingerprint sensors.
 *
 * <p>Coordinates {@link FodController} with the optical overlay/HBM/illumination pipeline
 * ({@link SamsungOpticalUdfpsService}) and refreshes HAL display geometry and sensor info on
 * every HAL connect or display configuration change.
 */
public final class OpticalUdfpsController implements UdfpsModeController {
    private static final String TAG = "SB_OpticalController";

    private final SehFingerprintClient mClient;
    private final FodController mFod;
    private final SamsungOpticalUdfpsService mOptical;
    private Point mDisplaySize;
    private float mXDpi;

    public OpticalUdfpsController(Context context, SehFingerprintClient client, Handler main,
            DisplayStateListener displayStateListener, BiometricsConfig config,
            Point initialDisplaySize, float initialXDpi) {
        mClient = client;
        mDisplaySize = initialDisplaySize;
        mXDpi = initialXDpi;

        mFod = new FodController(context, client, main, displayStateListener, config);

        if (mClient.isConnected()) {
            mClient.updateDisplayInfo(mDisplaySize.x, mDisplaySize.y, mXDpi);
        }
        FingerprintSensorInfo info = mClient.isConnected() ? mClient.getSensorInfo() : null;
        if (info == null || info.sensorRadius <= 0) {
            Log.w(TAG, "Sensor info unavailable from HAL, using fallback until HAL connects");
            info = FingerprintSensorInfo.createDefault(mDisplaySize.x, mDisplaySize.y, mXDpi);
        }

        mOptical = new SamsungOpticalUdfpsService(
                context, mFod, displayStateListener, info, config);
    }

    @Override
    public void start() {
        mFod.start();
    }

    @Override
    public void stop() {
        mOptical.destroy();
        mFod.stop();
    }

    @Override
    public void onDisplayGeometryChanged(Point naturalSize, float naturalXDpi) {
        mDisplaySize = naturalSize;
        mXDpi = naturalXDpi;
        syncHalDisplayAndSensorInfo();
    }

    @Override
    public void onBiometricStateChanged(int newState) {
        mFod.onBiometricStateChanged(newState);
        mOptical.onBiometricStateChanged(newState);
    }

    @Override
    public void onAuthenticationAcquired(int acquiredInfo) {
        mOptical.onAuthenticationAcquired(acquiredInfo);
    }

    @Override
    public void onAuthenticationFailed() {
        mOptical.onAuthenticationFailed();
    }

    @Override
    public void onAuthenticationError(int errorCode, String errString) {
        mOptical.onAuthenticationError(errorCode, errString);
    }

    @Override
    public void onAuthenticationSucceeded() {
        mFod.onAuthenticationSucceeded();
        mOptical.onAuthenticationSucceeded();
    }

    @Override
    public void onConnected() {
        syncHalDisplayAndSensorInfo();
        mFod.onConnected();
    }

    @Override
    public void onDisconnected() {
        mFod.onDisconnected();
        mOptical.onHalDisconnected();
    }

    @Override
    public void onFingerDown(int x, int y) {
        mFod.onFingerDown(x, y);
    }

    @Override
    public void onFingerUp() {
        mFod.onFingerUp();
    }

    @Override
    public void onOpticalCaptureStarted() {
        mFod.onOpticalCaptureStarted();
    }

    @Override
    public void onOpticalCaptureFinished() {
        mFod.onOpticalCaptureFinished();
    }

    @Override
    public void onHbmChanged(boolean enabled) {
        mFod.onHbmChanged(enabled);
    }

    private void syncHalDisplayAndSensorInfo() {
        if (!mClient.isConnected() || mDisplaySize == null)
            return;

        mClient.updateDisplayInfo(mDisplaySize.x, mDisplaySize.y, mXDpi);
        FingerprintSensorInfo info = mClient.getSensorInfo();
        if (info != null && info.sensorRadius > 0) {
            mOptical.updateSensorInfo(info);
        }
        mOptical.onHalConnected();
    }
}
