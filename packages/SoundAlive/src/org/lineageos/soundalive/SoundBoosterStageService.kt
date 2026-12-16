/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.soundalive

import android.app.Service
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.hardware.display.DisplayManager
import android.media.AudioDeviceCallback
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.media.AudioPlaybackConfiguration
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.util.Log
import android.view.Display
import android.view.Surface

/**
 * Manages Samsung SoundBooster on session 0 automatically like OneUI's EffectStage:
 * - Enabled only during active built-in speaker playback
 * - Released immediately (0 ms) on external devices (wired/BT/USB/HDMI) or calls/VoIP
 * - Released after a short idle timeout when speaker playback stops
 * - Feeds real speaker stream volume and display rotation to SoundBooster
 */
class SoundBoosterStageService : Service() {

    private lateinit var handler: Handler
    private lateinit var audioManager: AudioManager
    private lateinit var displayManager: DisplayManager

    private var activeStreamType = AudioManager.STREAM_MUSIC
    private var lastStateReason = ""
    private var listenersRegistered = false

    private val evaluateRunnable = Runnable { evaluateStage() }
    private val idleReleaseRunnable = Runnable {
        Log.d(TAG, "Speaker playback idle, releasing SoundBooster")
        SoundBoosterCore.release()
    }

    private val modeChangedListener = AudioManager.OnModeChangedListener {
        handler.post(evaluateRunnable)
    }

    private val playbackCallback =
        object : AudioManager.AudioPlaybackCallback() {
            override fun onPlaybackConfigChanged(configs: List<AudioPlaybackConfiguration>) {
                handler.post(evaluateRunnable)
            }
        }

    private val audioDeviceCallback =
        object : AudioDeviceCallback() {
            override fun onAudioDevicesAdded(addedDevices: Array<out AudioDeviceInfo>) {
                handler.post(evaluateRunnable)
            }

            override fun onAudioDevicesRemoved(removedDevices: Array<out AudioDeviceInfo>) {
                handler.post(evaluateRunnable)
            }
        }

    private val displayListener =
        object : DisplayManager.DisplayListener {
            override fun onDisplayAdded(displayId: Int) = Unit

            override fun onDisplayRemoved(displayId: Int) = Unit

            override fun onDisplayChanged(displayId: Int) {
                if (displayId == Display.DEFAULT_DISPLAY) {
                    SoundBoosterCore.updateRotation(getDisplayRotation())
                }
            }
        }

    private val volumeReceiver =
        object : BroadcastReceiver() {
            override fun onReceive(context: Context, intent: Intent) {
                if (intent.action != ACTION_VOLUME_CHANGED) return
                val streamType =
                    intent.getIntExtra(EXTRA_VOLUME_STREAM_TYPE, AudioManager.STREAM_MUSIC)
                if (streamType == activeStreamType && SoundBoosterCore.isActive()) {
                    SoundBoosterCore.updateVolume(
                        SoundBoosterCore.computeSpeakerVolumeQ24(audioManager, activeStreamType)
                    )
                }
            }
        }

    override fun onCreate() {
        super.onCreate()
        if (!SoundBoosterCore.isAvailable()) {
            Log.i(TAG, "SoundBooster effect unavailable on this device, stopping service")
            stopSelf()
            return
        }

        handler = Handler(Looper.getMainLooper())
        audioManager = getSystemService(AudioManager::class.java)!!
        displayManager = getSystemService(DisplayManager::class.java)!!

        registerListeners()
        handler.post(evaluateRunnable)
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (!listenersRegistered) {
            return START_NOT_STICKY
        }
        handler.post(evaluateRunnable)
        return START_STICKY
    }

    override fun onDestroy() {
        if (listenersRegistered) {
            handler.removeCallbacks(evaluateRunnable)
            handler.removeCallbacks(idleReleaseRunnable)
            unregisterListeners()
        }
        SoundBoosterCore.release()
        super.onDestroy()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    private fun registerListeners() {
        runCatching { audioManager.addOnModeChangedListener(mainExecutor, modeChangedListener) }
            .onFailure { e -> Log.w(TAG, "addOnModeChangedListener failed", e) }
        runCatching { audioManager.registerAudioPlaybackCallback(playbackCallback, handler) }
            .onFailure { e -> Log.w(TAG, "registerAudioPlaybackCallback failed", e) }
        runCatching { audioManager.registerAudioDeviceCallback(audioDeviceCallback, handler) }
            .onFailure { e -> Log.w(TAG, "registerAudioDeviceCallback failed", e) }
        runCatching { displayManager.registerDisplayListener(displayListener, handler) }
            .onFailure { e -> Log.w(TAG, "registerDisplayListener failed", e) }
        runCatching {
            registerReceiver(
                volumeReceiver,
                IntentFilter(ACTION_VOLUME_CHANGED),
                Context.RECEIVER_NOT_EXPORTED,
            )
        }.onFailure { e -> Log.w(TAG, "registerReceiver(VOLUME_CHANGED) failed", e) }
        listenersRegistered = true
    }

    private fun unregisterListeners() {
        runCatching { audioManager.removeOnModeChangedListener(modeChangedListener) }
        runCatching { audioManager.unregisterAudioPlaybackCallback(playbackCallback) }
        runCatching { audioManager.unregisterAudioDeviceCallback(audioDeviceCallback) }
        runCatching { displayManager.unregisterDisplayListener(displayListener) }
        runCatching { unregisterReceiver(volumeReceiver) }
        listenersRegistered = false
    }

    private fun evaluateStage() {
        val blockReason = getImmediateReleaseReason()
        if (blockReason != null) {
            handler.removeCallbacks(idleReleaseRunnable)
            logStateChange("off ($blockReason)")
            SoundBoosterCore.release()
            return
        }

        val speakerStream = findActiveSpeakerStream()
        if (speakerStream != null) {
            handler.removeCallbacks(idleReleaseRunnable)
            activeStreamType = speakerStream
            logStateChange("on (speaker stream=$speakerStream)")
            val rotation = getDisplayRotation()
            val volumeQ24 = SoundBoosterCore.computeSpeakerVolumeQ24(audioManager, activeStreamType)
            SoundBoosterCore.setActive(
                active = true,
                rotation = rotation,
                volumeQ24 = volumeQ24,
            )
        } else if (SoundBoosterCore.isActive()) {
            logStateChange("idle (scheduled release)")
            handler.removeCallbacks(idleReleaseRunnable)
            handler.postDelayed(idleReleaseRunnable, IDLE_RELEASE_DELAY_MS)
        }
    }

    private fun getImmediateReleaseReason(): String? {
        when (audioManager.mode) {
            AudioManager.MODE_IN_CALL -> return "in-call"
            AudioManager.MODE_IN_COMMUNICATION -> return "voip"
            AudioManager.MODE_CALL_SCREENING -> return "call-screening"
        }

        val outputs = audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS)
        for (device in outputs) {
            if (isExternalOutputDevice(device.type)) {
                return "external-device(${device.type})"
            }
        }

        val configs = audioManager.activePlaybackConfigurations
        for (cfg in configs) {
            if (!cfg.isActive) continue
            val outDevice = cfg.audioDeviceInfo
            if (outDevice != null && isExternalOutputDevice(outDevice.type)) {
                return "active-external-device(${outDevice.type})"
            }
        }
        return null
    }

    private fun findActiveSpeakerStream(): Int? {
        val configs = audioManager.activePlaybackConfigurations
        var matchedStream: Int? = null
        for (cfg in configs) {
            if (!cfg.isActive) continue
            val outDevice = cfg.audioDeviceInfo
            val isSpeakerRoute =
                outDevice == null ||
                    outDevice.type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER ||
                    outDevice.type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER_SAFE
            if (!isSpeakerRoute) continue

            val stream = cfg.audioAttributes.volumeControlStream
            val resolved =
                if (stream == AudioManager.USE_DEFAULT_STREAM_TYPE) {
                    AudioManager.STREAM_MUSIC
                } else {
                    stream
                }
            if (resolved == AudioManager.STREAM_MUSIC) {
                return AudioManager.STREAM_MUSIC
            }
            if (matchedStream == null) {
                matchedStream = resolved
            }
        }
        return matchedStream
    }

    private fun getDisplayRotation(): Int {
        val display = displayManager.getDisplay(Display.DEFAULT_DISPLAY) ?: return Surface.ROTATION_0
        return when (display.rotation) {
            Surface.ROTATION_90 -> Surface.ROTATION_90
            Surface.ROTATION_180 -> Surface.ROTATION_180
            Surface.ROTATION_270 -> Surface.ROTATION_270
            else -> Surface.ROTATION_0
        }
    }

    private fun logStateChange(reason: String) {
        if (reason != lastStateReason) {
            Log.i(TAG, "Stage state -> $reason")
            lastStateReason = reason
        }
    }

    companion object {
        private const val TAG = "SoundBoosterStage"
        private const val IDLE_RELEASE_DELAY_MS = 2500L
        private const val ACTION_VOLUME_CHANGED = "android.media.VOLUME_CHANGED_ACTION"
        private const val EXTRA_VOLUME_STREAM_TYPE = "android.media.EXTRA_VOLUME_STREAM_TYPE"

        private fun isExternalOutputDevice(type: Int): Boolean =
            when (type) {
                AudioDeviceInfo.TYPE_BUILTIN_SPEAKER,
                AudioDeviceInfo.TYPE_BUILTIN_SPEAKER_SAFE,
                AudioDeviceInfo.TYPE_BUILTIN_EARPIECE,
                AudioDeviceInfo.TYPE_TELEPHONY -> false
                else -> true
            }
    }
}
