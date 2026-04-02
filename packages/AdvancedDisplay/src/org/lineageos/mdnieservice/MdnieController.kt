/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.mdnieservice

import android.content.Context
import android.util.Log
import org.lineageos.internal.util.FileUtils
import java.io.PrintWriter
import java.util.EnumMap

/**
 * Owns sysfs I/O and configuration for the mDNIe scenario nodes.
 *
 * All write methods are intended to be called from the worker thread.
 */
class MdnieController(context: Context) {

    private val primaryPath: String
    private val subPath: String
    private val scenarioIds = EnumMap<Scenario, Int>(Scenario::class.java)
    private val debounceMs = EnumMap<Scenario, Int>(Scenario::class.java)

    @Volatile
    var lastApplied: Scenario? = null
        private set

    init {
        val res = context.resources
        primaryPath = res.getString(R.string.mdnie_scenario_sysfs_file)
        subPath = res.getString(R.string.mdnie_scenario_sub_sysfs_file)

        for (scenario in Scenario.entries) {
            val id = res.getInteger(scenario.modeResId)
            if (id >= 0) {
                scenarioIds[scenario] = id
            }
            debounceMs[scenario] = res.getInteger(scenario.debounceResId).coerceAtLeast(0)
        }

        if (Scenario.UI !in scenarioIds) {
            Log.w(TAG, "UI scenario ID was disabled in overlay – defaulting to 0")
            scenarioIds[Scenario.UI] = 0
        }
    }

    fun isSupported(): Boolean = primaryPath.isNotEmpty() && FileUtils.isFileWritable(primaryPath)

    fun isScenarioEnabled(scenario: Scenario?): Boolean =
        scenario != null && scenario in scenarioIds

    fun getDebounceMs(scenario: Scenario): Int = debounceMs[scenario] ?: 0

    fun applyScenario(requested: Scenario, force: Boolean = false) {
        val target = if (isScenarioEnabled(requested)) requested else Scenario.UI
        if (!force && target == lastApplied) {
            Log.v(TAG, "Scenario $target already active – skipping write")
            return
        }

        val valueStr = (scenarioIds[target] ?: return).toString()

        if (!FileUtils.isFileWritable(primaryPath)) {
            Log.w(TAG, "Primary mDNIe sysfs node not writable: $primaryPath")
            return
        }

        Log.d(TAG, "Applying scenario $target ($valueStr) to $primaryPath")
        if (!FileUtils.writeLine(primaryPath, valueStr)) {
            Log.w(TAG, "Failed writing scenario $valueStr to $primaryPath")
            return
        }

        // Also update secondary panel mDNIe node on dual-display (foldable) devices.
        if (subPath.isNotEmpty() && FileUtils.isFileWritable(subPath)) {
            if (!FileUtils.writeLine(subPath, valueStr)) {
                Log.w(TAG, "Failed writing scenario $valueStr to $subPath")
            }
        }

        lastApplied = target
    }

    fun dump(pw: PrintWriter) {
        pw.println("MdnieController:")
        pw.println("  primaryPath=$primaryPath writable=${primaryPath.isNotEmpty() && FileUtils.isFileWritable(primaryPath)}")
        pw.println("  subPath=$subPath writable=${subPath.isNotEmpty() && FileUtils.isFileWritable(subPath)}")
        pw.println("  lastApplied=$lastApplied")
        pw.println("  configuredScenarios=$scenarioIds")
    }

    companion object {
        private const val TAG = "MdnieController"

        fun isSupported(context: Context): Boolean {
            val path = context.resources.getString(R.string.mdnie_scenario_sysfs_file)
            return path.isNotEmpty() && FileUtils.isFileWritable(path)
        }
    }
}
