/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.mdnieservice

import android.content.Context
import android.content.pm.ApplicationInfo
import android.content.pm.PackageManager
import android.content.res.Resources
import android.util.Log
import java.io.PrintWriter

/**
 * Resolves a foreground package name to its target [Scenario].
 *
 * Resolution order:
 * 1. Explicit overlay arrays (including `mdnie_ui_apps` exclusions).
 * 2. Cached [ApplicationInfo.category] fallback (when enabled).
 * 3. [Scenario.UI].
 */
class ScenarioResolver(
    context: Context,
    private val controller: MdnieController,
) {
    private val packageManager: PackageManager = context.packageManager
    private val categoryFallbackEnabled: Boolean
    private val explicitMap: Map<String, Scenario>
    private val categoryCache = object : LinkedHashMap<String, Scenario>(32, 0.75f, true) {
        override fun removeEldestEntry(eldest: MutableMap.MutableEntry<String, Scenario>?): Boolean =
            size > MAX_CACHE_ENTRIES
    }

    init {
        val res = context.resources
        categoryFallbackEnabled = res.getBoolean(R.bool.config_enable_category_fallback)
        explicitMap = buildExplicitMap(res, controller)
    }

    fun resolve(packageName: String?): Scenario {
        if (packageName.isNullOrEmpty()) return Scenario.UI

        explicitMap[packageName]?.let { return it }

        if (!categoryFallbackEnabled) return Scenario.UI

        synchronized(categoryCache) {
            categoryCache[packageName]?.let { return it }
        }

        val resolved = resolveFromPackageInfo(packageName)
        synchronized(categoryCache) {
            categoryCache[packageName] = resolved
        }
        return resolved
    }

    @Suppress("DEPRECATION")
    private fun resolveFromPackageInfo(packageName: String): Scenario {
        return try {
            val info = packageManager.getApplicationInfo(packageName, 0)
            val byCategory = Scenario.fromAppCategory(info.category)
                ?: if ((info.flags and ApplicationInfo.FLAG_IS_GAME) != 0) Scenario.GAME else null
            if (byCategory != null && controller.isScenarioEnabled(byCategory)) {
                byCategory
            } else {
                Scenario.UI
            }
        } catch (_: PackageManager.NameNotFoundException) {
            // Package may belong to another profile or be transiently unavailable.
            Scenario.UI
        }
    }

    fun invalidatePackage(packageName: String?) {
        if (packageName == null) return
        synchronized(categoryCache) {
            categoryCache.remove(packageName)
        }
    }

    fun clearCache() {
        synchronized(categoryCache) {
            categoryCache.clear()
        }
    }

    fun dump(pw: PrintWriter) {
        pw.println("ScenarioResolver:")
        pw.println("  categoryFallbackEnabled=$categoryFallbackEnabled")
        pw.println("  explicitMappings=${explicitMap.size}")
        synchronized(categoryCache) {
            pw.println("  cachedCategoryLookups=${categoryCache.size}")
            for ((pkg, scenario) in categoryCache) {
                pw.println("    $pkg -> $scenario")
            }
        }
    }

    companion object {
        private const val TAG = "ScenarioResolver"
        private const val MAX_CACHE_ENTRIES = 256

        private fun buildExplicitMap(
            res: Resources,
            controller: MdnieController,
        ): Map<String, Scenario> {
            val map = HashMap<String, Scenario>()

            for (scenario in Scenario.entries) {
                if (!controller.isScenarioEnabled(scenario)) continue

                for (rawPkg in res.getStringArray(scenario.appsResId)) {
                    val pkg = rawPkg.trim()
                    if (pkg.isEmpty()) continue

                    val previous = map.put(pkg, scenario)
                    if (previous != null && previous != scenario) {
                        Log.w(
                            TAG,
                            "Package $pkg mapped to $previous and overridden to $scenario" +
                                " – check overlay arrays for duplicates",
                        )
                    }
                }
            }

            Log.i(TAG, "Loaded ${map.size} explicit package-to-scenario mappings")
            return map
        }
    }
}
