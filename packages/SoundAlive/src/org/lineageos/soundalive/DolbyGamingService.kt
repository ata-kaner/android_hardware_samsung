/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.soundalive

import android.app.ActivityManager
import android.app.ActivityTaskManager
import android.app.Service
import android.app.TaskStackListener
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.ApplicationInfo
import android.media.AudioAttributes
import android.media.AudioManager
import android.media.AudioPlaybackConfiguration
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.PowerManager
import android.os.UserHandle
import android.util.Log

/**
 * Automatically switches Dolby Atmos to PROFILE_GAME while a game is active
 * and restores the user's normal Dolby Atmos state/profile afterward.
 *
 * Detection combines:
 * - Foreground app category check (ApplicationInfo.CATEGORY_GAME / FLAG_IS_GAME)
 *   via TaskStackListener
 * - Fallback AudioPlaybackCallback check for active AudioAttributes.USAGE_GAME tracks
 */
class DolbyGamingService : Service() {

    private lateinit var handler: Handler
    private lateinit var audioManager: AudioManager
    private lateinit var powerManager: PowerManager

    private var listenersRegistered = false
    private var lastReason = ""

    private val evaluateRunnable = Runnable { evaluate() }

    private val taskStackListener =
        object : TaskStackListener() {
            override fun onTaskStackChanged() {
                scheduleEvaluate()
            }

            override fun onTaskMovedToFront(taskInfo: ActivityManager.RunningTaskInfo) {
                scheduleEvaluate()
            }

            override fun onTaskFocusChanged(taskId: Int, focused: Boolean) {
                scheduleEvaluate()
            }
        }

    private val playbackCallback =
        object : AudioManager.AudioPlaybackCallback() {
            override fun onPlaybackConfigChanged(configs: List<AudioPlaybackConfiguration>) {
                scheduleEvaluate()
            }
        }

    private val screenReceiver =
        object : BroadcastReceiver() {
            override fun onReceive(context: Context, intent: Intent) {
                scheduleEvaluate()
            }
        }

    override fun onCreate() {
        super.onCreate()
        if (!DolbyCore.isAvailable() || !DolbyCore.isGamingEnabled(this)) {
            Log.d(TAG, "Dolby Atmos for gaming disabled or unavailable, stopping service")
            stopSelf()
            return
        }

        handler = Handler(Looper.getMainLooper())
        audioManager = getSystemService(AudioManager::class.java)!!
        powerManager = getSystemService(PowerManager::class.java)!!

        registerListeners()
        scheduleEvaluate()
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (!listenersRegistered || !DolbyCore.isGamingEnabled(this)) {
            stopSelf()
            return START_NOT_STICKY
        }
        scheduleEvaluate()
        return START_STICKY
    }

    override fun onDestroy() {
        if (listenersRegistered) {
            handler.removeCallbacks(evaluateRunnable)
            unregisterListeners()
        }
        DolbyCore.setGamingActive(this, false)
        super.onDestroy()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    private fun scheduleEvaluate() {
        if (!listenersRegistered) return
        handler.removeCallbacks(evaluateRunnable)
        handler.post(evaluateRunnable)
    }

    private fun registerListeners() {
        runCatching {
            ActivityTaskManager.getInstance().registerTaskStackListener(taskStackListener)
        }.onFailure { e -> Log.w(TAG, "registerTaskStackListener failed", e) }

        runCatching { audioManager.registerAudioPlaybackCallback(playbackCallback, handler) }
            .onFailure { e -> Log.w(TAG, "registerAudioPlaybackCallback failed", e) }

        runCatching {
            val filter =
                IntentFilter().apply {
                    addAction(Intent.ACTION_SCREEN_ON)
                    addAction(Intent.ACTION_SCREEN_OFF)
                }
            registerReceiver(screenReceiver, filter, Context.RECEIVER_NOT_EXPORTED)
        }.onFailure { e -> Log.w(TAG, "registerReceiver(screen) failed", e) }

        listenersRegistered = true
    }

    private fun unregisterListeners() {
        runCatching {
            ActivityTaskManager.getInstance().unregisterTaskStackListener(taskStackListener)
        }
        runCatching { audioManager.unregisterAudioPlaybackCallback(playbackCallback) }
        runCatching { unregisterReceiver(screenReceiver) }
        listenersRegistered = false
    }

    private fun evaluate() {
        if (!DolbyCore.isGamingEnabled(this)) {
            DolbyCore.setGamingActive(this, false)
            stopSelf()
            return
        }

        val foregroundPkg = if (powerManager.isInteractive) getForegroundPackageName() else null
        val foregroundGame = foregroundPkg != null && isGamePackage(foregroundPkg)
        val audioUsageGame = !foregroundGame && hasActiveGameAudio()

        val active = foregroundGame || audioUsageGame
        val reason =
            when {
                foregroundGame -> "on (foreground=$foregroundPkg)"
                audioUsageGame -> "on (USAGE_GAME playback)"
                else -> "off (foreground=${foregroundPkg ?: "none"})"
            }

        if (reason != lastReason) {
            Log.d(TAG, "Gaming state -> $reason")
            lastReason = reason
        }
        DolbyCore.setGamingActive(this, active)
    }

    private fun getForegroundPackageName(): String? =
        runCatching {
            ActivityTaskManager.getService().focusedRootTaskInfo?.topActivity?.packageName
        }.onFailure { e ->
            Log.w(TAG, "Failed to query focused root task", e)
        }.getOrNull()

    @Suppress("DEPRECATION")
    private fun isGamePackage(packageName: String): Boolean {
        val info =
            runCatching { packageManager.getApplicationInfo(packageName, 0) }.getOrNull()
                ?: return false
        return info.category == ApplicationInfo.CATEGORY_GAME ||
            (info.flags and ApplicationInfo.FLAG_IS_GAME) != 0
    }

    private fun hasActiveGameAudio(): Boolean {
        val configs = audioManager.activePlaybackConfigurations
        for (cfg in configs) {
            if (cfg.isActive && cfg.audioAttributes.usage == AudioAttributes.USAGE_GAME) {
                return true
            }
        }
        return false
    }

    companion object {
        private const val TAG = "DolbyGamingService"

        fun sync(context: Context) {
            val appContext = context.applicationContext
            val intent = Intent(appContext, DolbyGamingService::class.java)
            if (DolbyCore.isAvailable() && DolbyCore.isGamingEnabled(appContext)) {
                appContext.startServiceAsUser(intent, UserHandle.CURRENT)
            } else {
                appContext.stopServiceAsUser(intent, UserHandle.CURRENT)
                DolbyCore.setGamingActive(appContext, false)
            }
        }
    }
}
