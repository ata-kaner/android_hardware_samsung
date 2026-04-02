/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.mdnieservice

import android.app.Service
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Handler
import android.os.HandlerThread
import android.os.IBinder
import android.os.Looper
import android.os.Message
import android.util.Log
import java.io.FileDescriptor
import java.io.PrintWriter

/**
 * Background system service that dynamically switches Samsung mDNIe content
 * scenarios based on the active foreground application and display state.
 */
class MdnieService : Service(), ForegroundMonitor.Listener {

    private lateinit var controller: MdnieController
    private var resolver: ScenarioResolver? = null
    private var monitor: ForegroundMonitor? = null
    private var workerThread: HandlerThread? = null
    private var workerHandler: WorkerHandler? = null

    private var supported = false

    @Volatile
    private var pendingScenario: Scenario? = null

    @Volatile
    private var lastState: ForegroundMonitor.ForegroundState? = null

    private val packageReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            val pkg = intent.data?.schemeSpecificPart
            val res = resolver ?: return
            if (pkg != null) {
                res.invalidatePackage(pkg)
            } else {
                res.clearCache()
            }
        }
    }

    override fun onCreate() {
        super.onCreate()

        controller = MdnieController(this)
        if (!controller.isSupported()) {
            Log.i(TAG, "mDNIe scenario sysfs not available – stopping service")
            supported = false
            stopSelf()
            return
        }
        supported = true

        val thread = HandlerThread("MdnieWorker").also { it.start() }
        val handler = WorkerHandler(thread.looper)
        workerThread = thread
        workerHandler = handler

        resolver = ScenarioResolver(this, controller)
        val fgMonitor = ForegroundMonitor(this, handler, this)
        monitor = fgMonitor

        val pkgFilter = IntentFilter().apply {
            addAction(Intent.ACTION_PACKAGE_ADDED)
            addAction(Intent.ACTION_PACKAGE_REMOVED)
            addAction(Intent.ACTION_PACKAGE_REPLACED)
            addDataScheme("package")
        }
        registerReceiver(
            packageReceiver,
            pkgFilter,
            null,
            handler,
            Context.RECEIVER_NOT_EXPORTED,
        )

        handler.post {
            controller.applyScenario(Scenario.UI, force = true)
            fgMonitor.start()
        }

        Log.i(TAG, "MdnieService started")
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int =
        if (supported) START_STICKY else START_NOT_STICKY

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onDestroy() {
        if (supported) {
            try {
                unregisterReceiver(packageReceiver)
            } catch (_: IllegalArgumentException) {
            }

            monitor?.stop()

            workerHandler?.apply {
                removeCallbacksAndMessages(null)
                post { controller.applyScenario(Scenario.UI, force = false) }
            }

            workerThread?.quitSafely()
        }
        super.onDestroy()
    }

    override fun onForegroundStateChanged(
        state: ForegroundMonitor.ForegroundState,
        immediate: Boolean,
    ) {
        val handler = workerHandler ?: return
        lastState = state

        val target = if (!state.displayOn || state.keyguardLocked || state.multiWindow ||
            state.topPackage == null
        ) {
            Scenario.UI
        } else {
            resolver?.resolve(state.topPackage) ?: Scenario.UI
        }

        if (target == pendingScenario && handler.hasMessages(MSG_APPLY_SCENARIO) && !immediate) {
            return
        }

        // Always cancel any stale pending scenario transition whenever the target changes.
        handler.removeMessages(MSG_APPLY_SCENARIO)
        pendingScenario = null

        if (!state.displayOn) {
            // Reset driver state cleanly when display turns off/dozes.
            controller.applyScenario(Scenario.UI, force = false)
            return
        }

        if (target == controller.lastApplied) {
            return
        }

        val delayMs = if (immediate) 0 else controller.getDebounceMs(target)
        if (delayMs <= 0) {
            controller.applyScenario(target, force = false)
        } else {
            pendingScenario = target
            val msg = handler.obtainMessage(MSG_APPLY_SCENARIO, target)
            handler.sendMessageDelayed(msg, delayMs.toLong())
            Log.v(TAG, "Scheduled scenario $target in ${delayMs}ms (state=$state)")
        }
    }

    override fun dump(fd: FileDescriptor, pw: PrintWriter, args: Array<out String>?) {
        pw.println("MdnieService:")
        pw.println("  supported=$supported")
        pw.println("  lastState=$lastState")
        pw.println("  pendingScenario=$pendingScenario")
        if (::controller.isInitialized) {
            controller.dump(pw)
        }
        resolver?.dump(pw)
    }

    private inner class WorkerHandler(looper: Looper) : Handler(looper) {
        override fun handleMessage(msg: Message) {
            if (msg.what == MSG_APPLY_SCENARIO) {
                val target = msg.obj as? Scenario ?: return
                pendingScenario = null
                controller.applyScenario(target, force = false)
            }
        }
    }

    companion object {
        private const val TAG = "MdnieService"
        private const val MSG_APPLY_SCENARIO = 1
    }
}
