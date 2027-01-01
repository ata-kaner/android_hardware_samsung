/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.biometricservice.sensor;

import android.content.Context;
import android.graphics.Point;
import android.os.Handler;

import org.lineageos.biometricservice.config.BiometricsConfig;
import org.lineageos.biometricservice.framework.DisplayStateListener;
import org.lineageos.biometricservice.hal.SehFingerprintClient;

/**
 * Controller for ultrasonic under-display fingerprint sensors.
 *
 * <p>Drives touchscreen FoD enable modes, icon visibility, and display geometry updates without
 * any optical overlay or HBM machinery.
 */
public final class UltrasonicUdfpsController implements UdfpsModeController {
    private final SehFingerprintClient mClient;
    private final FodController mFod;
    private Point mDisplaySize;
    private float mXDpi;

    public UltrasonicUdfpsController(Context context, SehFingerprintClient client, Handler main,
            DisplayStateListener displayStateListener, BiometricsConfig config,
            Point initialDisplaySize, float initialXDpi) {
        mClient = client;
        mFod = new FodController(context, client, main, displayStateListener, config);
        mDisplaySize = initialDisplaySize;
        mXDpi = initialXDpi;
    }

    @Override
    public void start() {
        syncDisplayInfo();
        mFod.start();
    }

    @Override
    public void stop() {
        mFod.stop();
    }

    @Override
    public void onDisplayGeometryChanged(Point naturalSize, float naturalXDpi) {
        mDisplaySize = naturalSize;
        mXDpi = naturalXDpi;
        syncDisplayInfo();
    }

    @Override
    public void onBiometricStateChanged(int newState) {
        mFod.onBiometricStateChanged(newState);
    }

    @Override
    public void onAuthenticationAcquired(int acquiredInfo) {}

    @Override
    public void onAuthenticationFailed() {}

    @Override
    public void onAuthenticationError(int errorCode, String errString) {}

    @Override
    public void onAuthenticationSucceeded() {
        mFod.onAuthenticationSucceeded();
    }

    @Override
    public void onConnected() {
        syncDisplayInfo();
        mFod.onConnected();
    }

    @Override
    public void onDisconnected() {
        mFod.onDisconnected();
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
    public void onOpticalCaptureStarted() {}

    @Override
    public void onOpticalCaptureFinished() {}

    @Override
    public void onHbmChanged(boolean enabled) {}

    private void syncDisplayInfo() {
        if (mClient.isConnected() && mDisplaySize != null) {
            mClient.updateDisplayInfo(mDisplaySize.x, mDisplaySize.y, mXDpi);
        }
    }
}
