/*
 * SPDX-FileCopyrightText: 2022-2026 The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.soundalive

import android.content.Context
import android.media.audiofx.AudioEffect
import android.util.Log
import androidx.preference.PreferenceManager
import java.util.UUID

object DolbyCore {
    private const val TAG = "DolbyCore"

    private const val EFFECT_PARAM_PROFILE = 0
    private const val EFFECT_PARAM_EFF_ENAB = 19

    private val EFFECT_TYPE_DAP = UUID.fromString("46d279d9-9be7-453d-9d7c-ef937f675587")

    const val PROFILE_AUTO = 0
    const val PROFILE_MOVIE = 1
    const val PROFILE_MUSIC = 2
    const val PROFILE_VOICE = 3
    const val PROFILE_GAME = 4

    const val PREF_DOLBY_ENABLE = "dolby_enable"
    const val PREF_DOLBY_GAMING = "dolby_gaming"
    const val PREF_DOLBY_PROFILE = "dolby_profile"
    const val PREF_DOLBY_SCREEN = "dolby_screen"

    private val lock = Any()
    private var dapEffect: AudioEffect? = null
    private var temporarilyBypassed = false
    private var gamingActive = false

    private fun getOrCreateDapEffectLocked(): AudioEffect? {
        dapEffect?.let { return it }
        return runCatching {
            AudioEffect(EFFECT_TYPE_DAP, AudioEffect.EFFECT_TYPE_NULL, 0, 0)
        }.onFailure { e ->
            Log.e(TAG, "Failed to create Dolby Atmos AudioEffect", e)
        }.getOrNull().also { dapEffect = it }
    }

    private fun <T> withDapEffectLocked(block: (AudioEffect) -> T): T? {
        val effect = getOrCreateDapEffectLocked() ?: return null
        return runCatching { block(effect) }.getOrElse { e ->
            Log.w(TAG, "Dolby Atmos AudioEffect call failed, recreating handle", e)
            runCatching { effect.release() }
            dapEffect = null
            val retry = getOrCreateDapEffectLocked() ?: return null
            runCatching { block(retry) }.onFailure { err ->
                Log.e(TAG, "Dolby Atmos AudioEffect retry failed", err)
            }.getOrNull()
        }
    }

    private fun applyEffectiveStateLocked(context: Context) {
        if (temporarilyBypassed) {
            withDapEffectLocked {
                it.setParameter(EFFECT_PARAM_EFF_ENAB, 0)
                it.enabled = false
            }
            return
        }

        if (gamingActive && isGamingEnabled(context)) {
            withDapEffectLocked {
                it.setParameter(EFFECT_PARAM_EFF_ENAB, 1)
                it.setParameter(EFFECT_PARAM_PROFILE, PROFILE_GAME)
                it.enabled = true
            }
            return
        }

        if (isSavedEnabled(context)) {
            val profile = getSavedProfile(context)
            withDapEffectLocked {
                it.setParameter(EFFECT_PARAM_EFF_ENAB, 1)
                it.setParameter(EFFECT_PARAM_PROFILE, profile)
                it.enabled = true
            }
        } else {
            withDapEffectLocked {
                it.setParameter(EFFECT_PARAM_EFF_ENAB, 0)
                it.enabled = false
            }
        }
    }

    fun isAvailable(): Boolean = synchronized(lock) {
        if (dapEffect != null) return@synchronized true
        runCatching {
            AudioEffect.queryEffects()?.any { it.type == EFFECT_TYPE_DAP } ?: false
        }.getOrDefault(false)
    }

    fun isEnabled(): Boolean = synchronized(lock) {
        withDapEffectLocked { it.enabled } ?: false
    }

    fun isSavedEnabled(context: Context): Boolean =
        PreferenceManager.getDefaultSharedPreferences(context)
            .getBoolean(PREF_DOLBY_ENABLE, false)

    fun isGamingEnabled(context: Context): Boolean =
        PreferenceManager.getDefaultSharedPreferences(context)
            .getBoolean(PREF_DOLBY_GAMING, false)

    fun isGamingActive(): Boolean = synchronized(lock) { gamingActive }

    fun getSavedProfile(context: Context): Int {
        val prefs = PreferenceManager.getDefaultSharedPreferences(context)
        val raw = prefs.getString(PREF_DOLBY_PROFILE, PROFILE_AUTO.toString())?.toIntOrNull()
        return if (raw != null && raw in PROFILE_AUTO..PROFILE_VOICE) raw else PROFILE_AUTO
    }

    fun saveProfile(context: Context, profile: Int) {
        val clamped = profile.coerceIn(PROFILE_AUTO, PROFILE_VOICE)
        PreferenceManager.getDefaultSharedPreferences(context)
            .edit()
            .putString(PREF_DOLBY_PROFILE, clamped.toString())
            .apply()
    }

    fun getProfileName(context: Context): String {
        val profile = getSavedProfile(context)
        val resId =
            when (profile) {
                PROFILE_AUTO -> R.string.dolby_profile_auto
                PROFILE_MOVIE -> R.string.dolby_profile_movie
                PROFILE_MUSIC -> R.string.dolby_profile_music
                PROFILE_VOICE -> R.string.dolby_profile_voice
                else -> R.string.dolby_profile_auto
            }
        return context.getString(resId)
    }

    fun getMainSummary(context: Context): String =
        if (isAvailable() && isSavedEnabled(context)) {
            getProfileName(context)
        } else {
            context.getString(R.string.dolby_summary)
        }

    fun setProfile(context: Context, profile: Int) {
        saveProfile(context, profile)
        synchronized(lock) { applyEffectiveStateLocked(context) }
    }

    fun setEnabled(context: Context, enabled: Boolean) {
        PreferenceManager.getDefaultSharedPreferences(context)
            .edit()
            .putBoolean(PREF_DOLBY_ENABLE, enabled)
            .apply()
        synchronized(lock) { applyEffectiveStateLocked(context) }
    }

    fun setGamingEnabled(context: Context, enabled: Boolean) {
        PreferenceManager.getDefaultSharedPreferences(context)
            .edit()
            .putBoolean(PREF_DOLBY_GAMING, enabled)
            .apply()
        if (!enabled) {
            synchronized(lock) {
                gamingActive = false
                applyEffectiveStateLocked(context)
            }
        }
    }

    fun setGamingActive(context: Context, active: Boolean) {
        synchronized(lock) {
            if (gamingActive == active) return
            gamingActive = active
            Log.i(TAG, "Dolby Atmos for gaming active=$active")
            applyEffectiveStateLocked(context)
        }
    }

    fun setTemporarilyBypassed(context: Context, bypassed: Boolean) {
        synchronized(lock) {
            temporarilyBypassed = bypassed
            applyEffectiveStateLocked(context)
        }
    }

    fun applyPreferences(context: Context) {
        synchronized(lock) { applyEffectiveStateLocked(context) }
    }
}
