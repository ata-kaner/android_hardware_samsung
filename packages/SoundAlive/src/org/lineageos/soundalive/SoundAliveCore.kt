/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.soundalive

import android.content.Context
import android.media.AudioDeviceCallback
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.media.audiofx.AudioEffect
import android.os.Handler
import android.os.Looper
import android.util.Log
import androidx.preference.PreferenceManager
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.UUID

object SoundAliveCore {
    private const val TAG = "SoundAliveCore"

    // Matches SemSoundAlive.EFFECT_TYPE_SOUNDALIVE and libaudiosaplus_sec.so / libaudioeffectoffload.so
    private val EFFECT_TYPE_SOUNDALIVE =
        UUID.fromString("c4da1d1f-7cdf-42e2-ba60-efc7eb3508a3")

    // SemSoundAlive parameter IDs
    private const val PARAM_BAND_LEVEL = 2
    private const val PARAM_PROPERTIES = 9
    private const val PARAM_UPSCALER = 17

    private const val UPSCALER_OFF = 0
    private const val UPSCALER_ON = 1

    // Stock OneUI SoundAlive preset IDs (from SoundAlive_B)
    const val PRESET_BALANCED = 0
    const val PRESET_BASS_BOOST = 1
    const val PRESET_SMOOTH = 2
    const val PRESET_DYNAMIC = 3
    const val PRESET_CLEAR = 4
    const val PRESET_CUSTOM = 5
    const val PRESET_TREBLE_BOOST = 6

    // Stock OneUI SoundAlive 9-band EQ preset curves (63Hz..16kHz, in dB)
    // Extracted from Samsung SoundAlive_B (b: headphones/BT/USB, f5805c: speaker)
    private val HEADPHONE_PRESETS =
        mapOf(
            PRESET_BALANCED to intArrayOf(0, 0, 0, 0, 0, 0, 0, 0, 0),
            PRESET_BASS_BOOST to intArrayOf(5, 5, 4, 1, 0, 0, 0, 0, 0),
            PRESET_SMOOTH to intArrayOf(1, 3, 4, 2, 0, 0, 0, -3, -5),
            PRESET_DYNAMIC to intArrayOf(2, 3, 3, 0, -1, 1, 3, 5, 5),
            PRESET_CLEAR to intArrayOf(-3, -1, 1, 1, 2, 5, 4, 2, 2),
            PRESET_TREBLE_BOOST to intArrayOf(-1, -1, 0, 0, 1, 1, 3, 5, 5),
        )

    private val SPEAKER_PRESETS =
        mapOf(
            PRESET_BALANCED to intArrayOf(0, 0, 0, 0, 0, 0, 0, 0, 0),
            PRESET_BASS_BOOST to intArrayOf(0, 0, 5, 4, 0, -1, -1, -1, -1),
            PRESET_SMOOTH to intArrayOf(0, 0, 2, 1, -1, -2, -2, -3, -5),
            PRESET_DYNAMIC to intArrayOf(0, 0, 5, 4, 1, -1, 1, 4, 5),
            PRESET_CLEAR to intArrayOf(0, 0, -1, 0, 1, 4, 2, 0, 2),
            PRESET_TREBLE_BOOST to intArrayOf(0, 0, -2, 0, 1, 0, 1, 4, 5),
        )

    const val NUM_BANDS = 9
    const val MIN_BAND_LEVEL_DB = -10
    const val MAX_BAND_LEVEL_DB = 10

    // Preference keys shared between SoundAliveFragment, EqualizerFragment, and BootCompletedReceiver
    const val PREF_EQ_SCREEN = "soundalive_eq_screen"
    const val PREF_PRESET = "soundalive_preset"
    const val PREF_CUSTOM_BAND_PREFIX = "soundalive_custom_band_"
    const val PREF_UHQ_UPSCALER = "soundalive_uhq_upscaler"

    private val lock = Any()
    private var saEffect: AudioEffect? = null
    private var temporarilyBypassed = false
    private var deviceCallbackRegistered = false

    private fun getOrCreateSaEffectLocked(): AudioEffect? {
        saEffect?.let { return it }
        return runCatching {
            AudioEffect(EFFECT_TYPE_SOUNDALIVE, AudioEffect.EFFECT_TYPE_NULL, 0, 0)
        }.onFailure { e ->
            Log.e(TAG, "Failed to create SoundAlive AudioEffect", e)
        }.getOrNull().also { saEffect = it }
    }

    private fun <T> withSaEffectLocked(block: (AudioEffect) -> T): T? {
        val effect = getOrCreateSaEffectLocked() ?: return null
        return runCatching { block(effect) }.getOrElse { e ->
            Log.w(TAG, "SoundAlive AudioEffect call failed, recreating handle", e)
            runCatching { effect.release() }
            saEffect = null
            val retry = getOrCreateSaEffectLocked() ?: return null
            runCatching { block(retry) }.onFailure { err ->
                Log.e(TAG, "SoundAlive AudioEffect retry failed", err)
            }.getOrNull()
        }
    }

    private fun writeAllBandLevels(effect: AudioEffect, levels: IntArray) {
        if (levels.size != NUM_BANDS) return
        // Bulk PARAM_PROPERTIES layout: short curPreset (-1 for custom), short numBands (9), short[9]
        val buf = ByteBuffer.allocate(4 + NUM_BANDS * 2).order(ByteOrder.LITTLE_ENDIAN)
        buf.putShort((-1).toShort())
        buf.putShort(NUM_BANDS.toShort())
        for (i in 0 until NUM_BANDS) {
            buf.putShort(levels[i].coerceIn(MIN_BAND_LEVEL_DB, MAX_BAND_LEVEL_DB).toShort())
        }
        effect.setParameter(PARAM_PROPERTIES, buf.array())
    }

    private fun disableSaEffectLocked() {
        val effect = saEffect ?: return
        // Offload_SoundAliveSec ignores EFFECT_CMD_DISABLE without resetting
        // ADSP "SA data", so push neutral flat parameters before disabling.
        runCatching {
            writeAllBandLevels(effect, IntArray(NUM_BANDS))
            effect.setParameter(PARAM_UPSCALER, UPSCALER_OFF)
            effect.enabled = false
        }.onFailure { e ->
            Log.w(TAG, "Failed to reset/disable SoundAlive AudioEffect", e)
        }
    }

    fun ensureDeviceMonitorRegistered(context: Context) {
        val appContext = context.applicationContext
        synchronized(lock) {
            if (deviceCallbackRegistered) return
            val audioManager = appContext.getSystemService(AudioManager::class.java) ?: return
            val callback =
                object : AudioDeviceCallback() {
                    override fun onAudioDevicesAdded(addedDevices: Array<out AudioDeviceInfo>) {
                        applyPreferences(appContext)
                    }

                    override fun onAudioDevicesRemoved(removedDevices: Array<out AudioDeviceInfo>) {
                        applyPreferences(appContext)
                    }
                }
            runCatching {
                audioManager.registerAudioDeviceCallback(callback, Handler(Looper.getMainLooper()))
                deviceCallbackRegistered = true
            }.onFailure { e ->
                Log.w(TAG, "Failed to register AudioDeviceCallback", e)
            }
        }
    }

    fun isAvailable(): Boolean = synchronized(lock) {
        if (saEffect != null) return@synchronized true
        runCatching {
            AudioEffect.queryEffects()?.any { it.type == EFFECT_TYPE_SOUNDALIVE } ?: false
        }.getOrDefault(false)
    }

    fun isSpeakerOutput(context: Context): Boolean {
        val audioManager = context.getSystemService(AudioManager::class.java) ?: return true
        val outputs = audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS)
        for (device in outputs) {
            when (device.type) {
                AudioDeviceInfo.TYPE_WIRED_HEADSET,
                AudioDeviceInfo.TYPE_WIRED_HEADPHONES,
                AudioDeviceInfo.TYPE_BLUETOOTH_A2DP,
                AudioDeviceInfo.TYPE_USB_DEVICE,
                AudioDeviceInfo.TYPE_USB_HEADSET,
                AudioDeviceInfo.TYPE_HDMI,
                AudioDeviceInfo.TYPE_HDMI_ARC,
                AudioDeviceInfo.TYPE_HDMI_EARC,
                AudioDeviceInfo.TYPE_BLE_HEADSET,
                AudioDeviceInfo.TYPE_BLE_SPEAKER,
                AudioDeviceInfo.TYPE_HEARING_AID,
                AudioDeviceInfo.TYPE_LINE_ANALOG,
                AudioDeviceInfo.TYPE_LINE_DIGITAL -> return false
            }
        }
        return true
    }

    fun getPresetBands(context: Context, preset: Int): IntArray {
        val table = if (isSpeakerOutput(context)) SPEAKER_PRESETS else HEADPHONE_PRESETS
        return (table[preset] ?: table.getValue(PRESET_BALANCED)).copyOf()
    }

    fun getCustomBands(context: Context): IntArray {
        val prefs = PreferenceManager.getDefaultSharedPreferences(context)
        return IntArray(NUM_BANDS) { i ->
            prefs.getInt("$PREF_CUSTOM_BAND_PREFIX$i", 0)
                .coerceIn(MIN_BAND_LEVEL_DB, MAX_BAND_LEVEL_DB)
        }
    }

    fun saveCustomBands(context: Context, levels: IntArray) {
        if (levels.size != NUM_BANDS) return
        val editor = PreferenceManager.getDefaultSharedPreferences(context).edit()
        for (i in 0 until NUM_BANDS) {
            editor.putInt(
                "$PREF_CUSTOM_BAND_PREFIX$i",
                levels[i].coerceIn(MIN_BAND_LEVEL_DB, MAX_BAND_LEVEL_DB),
            )
        }
        editor.apply()
    }

    fun getSavedPreset(context: Context): Int {
        val prefs = PreferenceManager.getDefaultSharedPreferences(context)
        return prefs.getString(PREF_PRESET, PRESET_BALANCED.toString())?.toIntOrNull()
            ?.coerceIn(PRESET_BALANCED, PRESET_TREBLE_BOOST) ?: PRESET_BALANCED
    }

    fun getPresetName(context: Context): String {
        val resId =
            when (getSavedPreset(context)) {
                PRESET_BASS_BOOST -> R.string.soundalive_preset_bass_boost
                PRESET_SMOOTH -> R.string.soundalive_preset_smooth
                PRESET_DYNAMIC -> R.string.soundalive_preset_dynamic
                PRESET_CLEAR -> R.string.soundalive_preset_clear
                PRESET_TREBLE_BOOST -> R.string.soundalive_preset_treble_boost
                PRESET_CUSTOM -> R.string.soundalive_preset_custom
                else -> R.string.soundalive_preset_balanced
            }
        return context.getString(resId)
    }

    fun isUhqSupportedOutput(context: Context): Boolean {
        val audioManager = context.getSystemService(AudioManager::class.java) ?: return false
        val outputs = audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS)
        for (device in outputs) {
            when (device.type) {
                AudioDeviceInfo.TYPE_WIRED_HEADSET,
                AudioDeviceInfo.TYPE_WIRED_HEADPHONES,
                AudioDeviceInfo.TYPE_USB_DEVICE,
                AudioDeviceInfo.TYPE_USB_HEADSET,
                AudioDeviceInfo.TYPE_HDMI,
                AudioDeviceInfo.TYPE_HDMI_ARC,
                AudioDeviceInfo.TYPE_HDMI_EARC -> return true
            }
        }
        return false
    }

    fun isUhqUpscalerEnabled(context: Context): Boolean =
        PreferenceManager.getDefaultSharedPreferences(context)
            .getBoolean(PREF_UHQ_UPSCALER, false)

    fun setUhqUpscalerEnabled(context: Context, enabled: Boolean) {
        PreferenceManager.getDefaultSharedPreferences(context)
            .edit()
            .putBoolean(PREF_UHQ_UPSCALER, enabled)
            .apply()
        ensureDeviceMonitorRegistered(context)
        applyPreferences(context)
    }

    private fun resolveUhqUpscalerMode(context: Context): Int =
        if (isUhqSupportedOutput(context) && isUhqUpscalerEnabled(context)) {
            UPSCALER_ON
        } else {
            UPSCALER_OFF
        }

    private fun readLevels(context: Context): IntArray {
        val preset = getSavedPreset(context)
        return if (preset == PRESET_CUSTOM) {
            getCustomBands(context)
        } else {
            getPresetBands(context, preset)
        }
    }

    private fun applyStateLocked(levels: IntArray, upscalerMode: Int) {
        if (temporarilyBypassed) return
        // Keep SoundAlive enabled even when all 9 bands are flat (0 dB), matching
        // OneUI, so Offload_SoundAliveSec initializes ADSP "SA data" on compress
        // offload streams (required for MP3 offload volume control).
        withSaEffectLocked { effect ->
            writeAllBandLevels(effect, levels)
            effect.setParameter(PARAM_UPSCALER, upscalerMode)
            if (!effect.enabled) {
                effect.enabled = true
            }
        }
    }

    fun setPreset(context: Context, preset: Int): IntArray {
        val clamped = preset.coerceIn(PRESET_BALANCED, PRESET_TREBLE_BOOST)
        PreferenceManager.getDefaultSharedPreferences(context)
            .edit()
            .putString(PREF_PRESET, clamped.toString())
            .apply()
        ensureDeviceMonitorRegistered(context)
        val levels = readLevels(context)
        val upscalerMode = resolveUhqUpscalerMode(context)
        synchronized(lock) { applyStateLocked(levels, upscalerMode) }
        return levels.copyOf()
    }

    fun applyBandChange(context: Context, band: Int, levelDb: Int) {
        if (band !in 0 until NUM_BANDS) return
        val levels = readLevels(context)
        val upscalerMode = resolveUhqUpscalerMode(context)
        synchronized(lock) {
            if (temporarilyBypassed) return
            val existing = saEffect
            if (existing == null) {
                applyStateLocked(levels, upscalerMode)
                return
            }
            val clamped = levelDb.coerceIn(MIN_BAND_LEVEL_DB, MAX_BAND_LEVEL_DB).toShort()
            val ok =
                runCatching {
                    existing.setParameter(intArrayOf(PARAM_BAND_LEVEL, band), shortArrayOf(clamped))
                    if (!existing.enabled) {
                        existing.enabled = true
                    }
                }.isSuccess
            if (!ok) {
                Log.w(TAG, "SoundAlive AudioEffect band update failed, recreating handle")
                runCatching { existing.release() }
                saEffect = null
                applyStateLocked(levels, upscalerMode)
            }
        }
    }

    fun setTemporarilyBypassed(context: Context, bypassed: Boolean) {
        synchronized(lock) {
            temporarilyBypassed = bypassed
            if (bypassed) {
                disableSaEffectLocked()
                return
            }
        }
        applyPreferences(context)
    }

    fun applyPreferences(context: Context) {
        ensureDeviceMonitorRegistered(context)
        val levels = readLevels(context)
        val upscalerMode = resolveUhqUpscalerMode(context)
        synchronized(lock) { applyStateLocked(levels, upscalerMode) }
    }
}
