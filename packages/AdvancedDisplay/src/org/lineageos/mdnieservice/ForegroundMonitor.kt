/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.mdnieservice

import android.app.ActivityManager
import android.app.ActivityTaskManager
import android.app.KeyguardManager
import android.app.TaskStackListener
import android.app.WindowConfiguration.ACTIVITY_TYPE_STANDARD
import android.app.WindowConfiguration.WINDOWING_MODE_FREEFORM
import android.app.WindowConfiguration.WINDOWING_MODE_MULTI_WINDOW
import android.app.WindowConfiguration.WINDOWING_MODE_PINNED
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.hardware.display.DisplayManager
import android.os.Handler
import android.os.RemoteException
import android.util.Log
import android.view.Display

/**
 * Observes foreground task, multi-window, keyguard, and display-power state
 * using platform [TaskStackListener] and [DisplayManager] APIs instead of an
 * AccessibilityService.
 */
class ForegroundMonitor(
    context: Context,
    private val workerHandler: Handler,
    private val listener: Listener,
) {
    data class ForegroundState(
        val displayOn: Boolean,
        val keyguardLocked: Boolean,
        val multiWindow: Boolean,
        val topPackage: String?,
    )

    fun interface Listener {
        fun onForegroundStateChanged(state: ForegroundState, immediate: Boolean)
    }

    private val appContext = context.applicationContext
    private val displayManager = appContext.getSystemService(DisplayManager::class.java)
    private val keyguardManager = appContext.getSystemService(KeyguardManager::class.java)

    private var started = false
    private var lastDisplayOn = true
    private var lastDispatched: ForegroundState? = null

    private val coalescedRefresh = Runnable { refreshState(immediate = false) }
    private val immediateRefresh = Runnable { refreshState(immediate = true) }

    private val taskStackListener = object : TaskStackListener() {
        override fun onTaskStackChanged() {
            scheduleRefresh(immediate = false)
        }

        override fun onTaskMovedToFront(taskInfo: ActivityManager.RunningTaskInfo) {
            scheduleRefresh(immediate = false)
        }

        override fun onTaskFocusChanged(taskId: Int, focused: Boolean) {
            if (focused) {
                scheduleRefresh(immediate = false)
            }
        }

        override fun onActivityPinned(
            packageName: String?,
            userId: Int,
            taskId: Int,
            rootTaskId: Int,
        ) {
            scheduleRefresh(immediate = false)
        }

        override fun onActivityUnpinned() {
            scheduleRefresh(immediate = false)
        }
    }

    private val displayListener = object : DisplayManager.DisplayListener {
        override fun onDisplayAdded(displayId: Int) = Unit
        override fun onDisplayRemoved(displayId: Int) = Unit

        override fun onDisplayChanged(displayId: Int) {
            if (displayId != Display.DEFAULT_DISPLAY) return
            val displayOn = isDefaultDisplayOn()
            if (displayOn != lastDisplayOn) {
                lastDisplayOn = displayOn
                scheduleRefresh(immediate = true)
            }
        }
    }

    private val stateReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            when (intent.action) {
                Intent.ACTION_USER_PRESENT,
                Intent.ACTION_SCREEN_ON,
                Intent.ACTION_SCREEN_OFF -> scheduleRefresh(immediate = true)
            }
        }
    }

    fun start() {
        if (started) return
        started = true
        lastDisplayOn = isDefaultDisplayOn()

        try {
            ActivityTaskManager.getService().registerTaskStackListener(taskStackListener)
        } catch (e: Exception) {
            when (e) {
                is RemoteException, is SecurityException ->
                    Log.e(TAG, "Failed to register TaskStackListener", e)
                else -> throw e
            }
        }

        displayManager?.registerDisplayListener(displayListener, workerHandler)

        val filter = IntentFilter().apply {
            addAction(Intent.ACTION_USER_PRESENT)
            addAction(Intent.ACTION_SCREEN_ON)
            addAction(Intent.ACTION_SCREEN_OFF)
        }
        appContext.registerReceiver(
            stateReceiver,
            filter,
            null,
            workerHandler,
            Context.RECEIVER_NOT_EXPORTED,
        )

        scheduleRefresh(immediate = true)
    }

    fun stop() {
        if (!started) return
        started = false

        workerHandler.removeCallbacks(coalescedRefresh)
        workerHandler.removeCallbacks(immediateRefresh)

        try {
            ActivityTaskManager.getService().unregisterTaskStackListener(taskStackListener)
        } catch (e: Exception) {
            when (e) {
                is RemoteException, is SecurityException ->
                    Log.w(TAG, "Failed to unregister TaskStackListener", e)
                else -> throw e
            }
        }

        displayManager?.unregisterDisplayListener(displayListener)

        try {
            appContext.unregisterReceiver(stateReceiver)
        } catch (_: IllegalArgumentException) {
        }
    }

    fun scheduleRefresh(immediate: Boolean) {
        if (!started) return
        if (immediate) {
            workerHandler.removeCallbacks(coalescedRefresh)
            workerHandler.removeCallbacks(immediateRefresh)
            workerHandler.post(immediateRefresh)
        } else {
            workerHandler.removeCallbacks(coalescedRefresh)
            workerHandler.postDelayed(coalescedRefresh, TASK_COALESCE_DELAY_MS)
        }
    }

    private fun isDefaultDisplayOn(): Boolean {
        val display = displayManager?.getDisplay(Display.DEFAULT_DISPLAY) ?: return true
        return display.state == Display.STATE_ON
    }

    private fun refreshState(immediate: Boolean) {
        if (!started) return

        val state = queryCurrentState()
        if (!immediate && state == lastDispatched) return
        lastDispatched = state
        listener.onForegroundStateChanged(state, immediate)
    }

    private fun queryCurrentState(): ForegroundState {
        val displayOn = isDefaultDisplayOn()
        val keyguardLocked = keyguardManager?.isKeyguardLocked == true

        if (!displayOn || keyguardLocked) {
            return ForegroundState(
                displayOn = displayOn,
                keyguardLocked = keyguardLocked,
                multiWindow = false,
                topPackage = null,
            )
        }

        val tasks = try {
            ActivityTaskManager.getService().getAllRootTaskInfosOnDisplay(Display.DEFAULT_DISPLAY)
        } catch (e: Exception) {
            when (e) {
                is RemoteException, is SecurityException -> {
                    Log.w(TAG, "Failed to query root task infos", e)
                    return ForegroundState(
                        displayOn = true,
                        keyguardLocked = false,
                        multiWindow = false,
                        topPackage = null,
                    )
                }
                else -> throw e
            }
        }

        if (tasks.isNullOrEmpty()) {
            return ForegroundState(
                displayOn = true,
                keyguardLocked = false,
                multiWindow = false,
                topPackage = null,
            )
        }

        var multiWindow = false
        var visibleStandardTasks = 0
        var topPackage: String? = null
        var foundTopNonPinned = false

        for (task in tasks) {
            if (task == null || !task.visible) continue

            val windowingMode = task.windowingMode
            // Ignore Picture-in-Picture overlays so they do not override the main app.
            if (windowingMode == WINDOWING_MODE_PINNED) continue

            val activityType = task.activityType
            val pkg = task.topActivity?.packageName

            if (windowingMode == WINDOWING_MODE_MULTI_WINDOW ||
                windowingMode == WINDOWING_MODE_FREEFORM
            ) {
                if (pkg != null || task.childTaskIds?.isNotEmpty() == true) {
                    multiWindow = true
                }
            }

            if (activityType == ACTIVITY_TYPE_STANDARD && pkg != null) {
                visibleStandardTasks++
            }

            if (!foundTopNonPinned && pkg != null) {
                foundTopNonPinned = true
                if (activityType == ACTIVITY_TYPE_STANDARD) {
                    topPackage = pkg
                }
                // Home, Recents, Dream, and Assistant resolve to UI mode (topPackage = null).
            }
        }

        if (visibleStandardTasks > 1) {
            multiWindow = true
        }

        return ForegroundState(
            displayOn = true,
            keyguardLocked = false,
            multiWindow = multiWindow,
            topPackage = if (multiWindow) null else topPackage,
        )
    }

    companion object {
        private const val TAG = "ForegroundMonitor"
        private const val TASK_COALESCE_DELAY_MS = 50L
    }
}
