/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.mdnieservice

import android.content.pm.ApplicationInfo

/**
 * Supported Samsung mDNIe content scenarios.
 *
 * Each scenario binds directly to its compile-time resource IDs for the kernel
 * scenario value, explicit package override list, debounce delay, and optional
 * [ApplicationInfo.category] fallback.
 */
enum class Scenario(
    val modeResId: Int,
    val appsResId: Int,
    val debounceResId: Int,
    val appCategory: Int = ApplicationInfo.CATEGORY_UNDEFINED,
) {
    UI(
        modeResId = R.integer.config_scenario_ui_mode,
        appsResId = R.array.mdnie_ui_apps,
        debounceResId = R.integer.config_scenario_ui_debounce_ms,
    ),
    VIDEO(
        modeResId = R.integer.config_scenario_video_mode,
        appsResId = R.array.mdnie_video_apps,
        debounceResId = R.integer.config_scenario_video_debounce_ms,
        appCategory = ApplicationInfo.CATEGORY_VIDEO,
    ),
    CAMERA(
        modeResId = R.integer.config_scenario_camera_mode,
        appsResId = R.array.mdnie_camera_apps,
        debounceResId = R.integer.config_scenario_camera_debounce_ms,
    ),
    NAVIGATION(
        modeResId = R.integer.config_scenario_navigation_mode,
        appsResId = R.array.mdnie_navigation_apps,
        debounceResId = R.integer.config_scenario_generic_debounce_ms,
        appCategory = ApplicationInfo.CATEGORY_MAPS,
    ),
    GALLERY(
        modeResId = R.integer.config_scenario_gallery_mode,
        appsResId = R.array.mdnie_gallery_apps,
        debounceResId = R.integer.config_scenario_gallery_debounce_ms,
        appCategory = ApplicationInfo.CATEGORY_IMAGE,
    ),
    VCALL(
        modeResId = R.integer.config_scenario_videocall_mode,
        appsResId = R.array.mdnie_vcall_apps,
        debounceResId = R.integer.config_scenario_generic_debounce_ms,
    ),
    BROWSER(
        modeResId = R.integer.config_scenario_browser_mode,
        appsResId = R.array.mdnie_browser_apps,
        debounceResId = R.integer.config_scenario_generic_debounce_ms,
    ),
    EBOOK(
        modeResId = R.integer.config_scenario_ebook_mode,
        appsResId = R.array.mdnie_ebook_apps,
        debounceResId = R.integer.config_scenario_generic_debounce_ms,
    ),
    GAME(
        modeResId = R.integer.config_scenario_game_mode,
        appsResId = R.array.mdnie_game_apps,
        debounceResId = R.integer.config_scenario_generic_debounce_ms,
        appCategory = ApplicationInfo.CATEGORY_GAME,
    );

    companion object {
        fun fromAppCategory(category: Int): Scenario? {
            if (category == ApplicationInfo.CATEGORY_UNDEFINED) return null
            return entries.firstOrNull { it.appCategory == category }
        }
    }
}
