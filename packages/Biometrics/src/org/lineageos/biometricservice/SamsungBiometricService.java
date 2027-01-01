/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.biometricservice;

import android.app.Service;
import android.content.Intent;
import android.content.res.Configuration;
import android.graphics.Point;
import android.hardware.display.DisplayManager;
import android.hardware.fingerprint.FingerprintSensorProperties;
import android.hardware.fingerprint.FingerprintSensorPropertiesInternal;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.util.Log;
import android.view.Display;

/**
 * Single entry point for both optical and ultrasonic under-display sensors.
 *
 * <p>The sensor type reported by the framework decides what runs:
 * <ul>
 *   <li>Ultrasonic: {@link FodController} only (TSP FoD enable + rect).</li>
 *   <li>Optical: {@link FodController} plus {@link SamsungOpticalUdfpsService}
 *       (dim layer, light circle, black mask, finger detection).</li>
 * </ul>
 */
public class SamsungBiometricService
        extends Service implements BioStateListener.OnBiometricStateChangedListener,
                                   BioStateListener.OnSensorPropertiesListener,
                                   SehFingerprintClient.Listener {
    private static final String TAG = "SB_Service";

    private final Handler mMain = new Handler(Looper.getMainLooper());

    private BiometricsConfig mConfig;
    private SehFingerprintClient mClient;
    private DisplayStateListener mDisplayStateListener;
    private BioStateListener mBioStateListener;
    private FodController mFod;
    private SamsungOpticalUdfpsService mOptical;

    private int mBioState;
    private boolean mSensorHandled;
    private boolean mDestroyed;
    private Point mLastDisplaySize;
    private float mLastXDpi;

    // ---- Service lifecycle ----

    @Override
    public void onCreate() {
        super.onCreate();
        Log.i(TAG, "SamsungBiometricService is alive");
        mConfig = BiometricsConfig.fromContext(this);
        DisplayBrightnessMonitor.getInstance().init(this, mConfig);
        mDisplayStateListener = new DisplayStateListener(this);
        mDisplayStateListener.register();
        mClient = new SehFingerprintClient(mMain);
        mClient.setListener(this);
        mClient.connect();
        mBioStateListener = new BioStateListener(this, this, this);
        mBioStateListener.register();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        return START_STICKY;
    }

    @Override
    public void onDestroy() {
        Log.i(TAG, "SamsungBiometricService is killed");
        mDestroyed = true;
        mMain.removeCallbacksAndMessages(null);
        if (mBioStateListener != null) {
            mBioStateListener.unregister();
            mBioStateListener = null;
        }
        if (mOptical != null) {
            mOptical.destroy();
            mOptical = null;
        }
        if (mFod != null) {
            mFod.stop();
            mFod = null;
        }
        if (mDisplayStateListener != null) {
            mDisplayStateListener.unregister();
            mDisplayStateListener = null;
        }
        if (mClient != null) {
            mClient.setListener(null);
            mClient.disconnect();
        }
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public void onConfigurationChanged(Configuration newConfig) {
        super.onConfigurationChanged(newConfig);
        if (mDestroyed || !mSensorHandled || mFod == null)
            return;
        DisplayManager dm = getSystemService(DisplayManager.class);
        Display display = dm != null ? dm.getDisplay(Display.DEFAULT_DISPLAY) : null;
        Point screen = Utils.getNaturalDisplaySize(display);
        float xdpi = Utils.getNaturalXDpi(display, getResources().getDisplayMetrics());
        if (mLastDisplaySize != null && mLastDisplaySize.equals(screen)
                && Math.abs(mLastXDpi - xdpi) < 0.01f) {
            return;
        }
        Log.i(TAG, "Display geometry changed: " + screen.x + "x" + screen.y + " xdpi=" + xdpi);
        syncHalDisplayAndSensorInfo();
    }

    // ---- BioStateListener callbacks (binder threads) ----

    @Override
    public void onBiometricStateChanged(int newState) {
        mMain.post(() -> {
            if (mDestroyed)
                return;
            mBioState = newState;
            dispatchBioState();
        });
    }

    @Override
    public void onAuthenticationAcquired(int acquiredInfo) {
        mMain.post(() -> {
            if (mDestroyed)
                return;
            if (mOptical != null)
                mOptical.onAuthenticationAcquired(acquiredInfo);
        });
    }

    @Override
    public void onAuthenticationFailed() {
        mMain.post(() -> {
            if (mDestroyed)
                return;
            if (mOptical != null)
                mOptical.onAuthenticationFailed();
        });
    }

    @Override
    public void onAuthenticationError(int errorCode, String errString) {
        mMain.post(() -> {
            if (mDestroyed)
                return;
            if (mOptical != null)
                mOptical.onAuthenticationError(errorCode, errString);
        });
    }

    @Override
    public void onAuthenticationSucceeded() {
        mMain.post(() -> {
            if (mDestroyed)
                return;
            if (mFod != null)
                mFod.onAuthenticationSucceeded();
            if (mOptical != null)
                mOptical.onAuthenticationSucceeded();
        });
    }

    @Override
    public void onSensorPropertiesAvailable(FingerprintSensorPropertiesInternal props) {
        mMain.post(() -> setupForSensor(props));
    }

    // ---- SehFingerprintClient.Listener (main thread) ----

    @Override
    public void onConnected() {
        if (mDestroyed)
            return;
        syncHalDisplayAndSensorInfo();
        if (mFod != null) {
            mFod.onConnected();
        }
    }

    @Override
    public void onDisconnected() {
        if (mDestroyed)
            return;
        if (mFod != null) {
            mFod.onDisconnected();
        }
    }

    @Override
    public void onFingerDown(int x, int y) {
        if (mDestroyed)
            return;
        if (mFod != null) {
            mFod.onFingerDown(x, y);
        }
    }

    @Override
    public void onFingerUp() {
        if (mDestroyed)
            return;
        if (mFod != null) {
            mFod.onFingerUp();
        }
    }

    @Override
    public void onOpticalCaptureStarted() {
        if (mDestroyed)
            return;
        if (mFod != null) {
            mFod.onOpticalCaptureStarted();
        }
    }

    @Override
    public void onOpticalCaptureFinished() {
        if (mDestroyed)
            return;
        if (mFod != null) {
            mFod.onOpticalCaptureFinished();
        }
    }

    @Override
    public void onHbmChanged(boolean enabled) {
        if (mDestroyed)
            return;
        if (mFod != null) {
            mFod.onHbmChanged(enabled);
        }
    }

    // ---- Sensor initialization (main thread) ----

    private void dispatchBioState() {
        if (mFod != null)
            mFod.onBiometricStateChanged(mBioState);
        if (mOptical != null)
            mOptical.onBiometricStateChanged(mBioState);
    }

    private void setupForSensor(FingerprintSensorPropertiesInternal props) {
        if (mDestroyed || mSensorHandled)
            return;
        mSensorHandled = true;

        int type = props.sensorType;
        Log.i(TAG, "Sensor id=" + props.sensorId + " type=" + type);

        mFod = new FodController(this, mClient, mMain, mDisplayStateListener, mConfig);

        DisplayManager dm = getSystemService(DisplayManager.class);
        Display display = dm != null ? dm.getDisplay(Display.DEFAULT_DISPLAY) : null;
        // Sensor geometry is in natural orientation, which the light source rotates from.
        Point screen = Utils.getNaturalDisplaySize(display);
        float xdpi = Utils.getNaturalXDpi(display, getResources().getDisplayMetrics());
        mLastDisplaySize = screen;
        mLastXDpi = xdpi;

        if (mClient.isConnected()) {
            mClient.updateDisplayInfo(screen.x, screen.y, xdpi);
        }

        if (type == FingerprintSensorProperties.TYPE_UDFPS_OPTICAL) {
            FingerprintSensorInfo info = mClient.isConnected() ? mClient.getSensorInfo() : null;
            if (info == null || info.sensorRadius <= 0) {
                Log.w(TAG, "Sensor info unavailable from HAL, using fallback until HAL connects");
                info = FingerprintSensorInfo.createDefault(screen.x, screen.y, xdpi);
            }
            mOptical = new SamsungOpticalUdfpsService(
                    this, mFod, mDisplayStateListener, info, mConfig);
        } else if (type != FingerprintSensorProperties.TYPE_UDFPS_ULTRASONIC) {
            Log.i(TAG, "Not an under-display sensor, nothing to do");
            mFod = null;
            mClient.setListener(null);
            mClient.disconnect();
            return;
        }

        mFod.start();
        // The state listener is registered right after this callback; replay anything we have.
        dispatchBioState();
    }

    /**
     * Pushes natural display metrics to the HAL (which recomputes and writes {@code set_fod_rect})
     * and refreshes optical sensor geometry, light-source mode, and target mask brightness.
     * Invoked on every HAL connect/reconnect and whenever display size or DPI changes.
     */
    private void syncHalDisplayAndSensorInfo() {
        if (mDestroyed || !mSensorHandled || mFod == null || !mClient.isConnected())
            return;

        DisplayManager dm = getSystemService(DisplayManager.class);
        Display display = dm != null ? dm.getDisplay(Display.DEFAULT_DISPLAY) : null;
        Point screen = Utils.getNaturalDisplaySize(display);
        float xdpi = Utils.getNaturalXDpi(display, getResources().getDisplayMetrics());
        mLastDisplaySize = screen;
        mLastXDpi = xdpi;

        mClient.updateDisplayInfo(screen.x, screen.y, xdpi);

        if (mOptical != null) {
            FingerprintSensorInfo info = mClient.getSensorInfo();
            if (info != null && info.sensorRadius > 0) {
                mOptical.updateSensorInfo(info);
            }
            mOptical.onHalConnected();
        }
    }
}
