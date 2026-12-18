/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.soundalive

import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.media.audiofx.AudioEffect
import android.util.Log
import java.util.UUID
import kotlin.math.pow

object SoundBoosterCore {
    private const val TAG = "SoundBoosterCore"

    // Matches libsamsungSoundbooster_plus.so / libsoundbooster_wrapper.so
    private val EFFECT_TYPE_SOUNDBOOSTER =
        UUID.fromString("ee8aeac0-5d4b-11e5-a837-0800200c9a66")
    private val EFFECT_IMPL_SOUNDBOOSTER =
        UUID.fromString("50de45f0-5d4c-11e5-a837-0800200c9a66")

    private const val SB_PRIORITY = 100
    private const val SB_SESSION = 0

    // Vendor SB_command SET_PARAM IDs (Surface.ROTATION_0..ROTATION_270 -> 0..3)
    private const val PARAM_ROTATION = 1

    // Custom libsoundbooster_wrapper SET_PARAM ID for real speaker Q8.24 linear volume
    private const val PARAM_VOLUME_LINEAR = 0x100
    private const val UNITY_VOLUME_Q24 = 1 shl 24

    private val lock = Any()
    private var sbEffect: AudioEffect? = null
    private var lastRotation = -1
    private var lastVolumeQ24 = -1
    private var temporarilyBypassed = false

    fun isAvailable(): Boolean = synchronized(lock) {
        if (sbEffect != null) return@synchronized true
        runCatching {
            AudioEffect.queryEffects()?.any { it.type == EFFECT_TYPE_SOUNDBOOSTER } ?: false
        }.getOrDefault(false)
    }

    fun isActive(): Boolean = synchronized(lock) { sbEffect != null }

    fun setActive(active: Boolean, rotation: Int, volumeQ24: Int) = synchronized(lock) {
        if (!active || temporarilyBypassed) {
            releaseEffectLocked()
            return@synchronized
        }

        val existing = sbEffect
        if (existing != null) {
            val ok =
                runCatching {
                    pushVolumeLocked(existing, volumeQ24)
                    pushRotationLocked(existing, rotation)
                    if (!existing.enabled) {
                        existing.enabled = true
                    }
                }.isSuccess
            if (ok) {
                return@synchronized
            }
            Log.w(TAG, "SoundBooster AudioEffect call failed, recreating handle")
            releaseEffectLocked()
        }

        createAndEnableLocked(rotation, volumeQ24)
    }

    fun updateVolume(volumeQ24: Int) = synchronized(lock) {
        val effect = sbEffect ?: return@synchronized
        runCatching { pushVolumeLocked(effect, volumeQ24) }
            .onFailure { e -> Log.w(TAG, "Failed to update SoundBooster volume", e) }
    }

    fun updateRotation(rotation: Int) = synchronized(lock) {
        val effect = sbEffect ?: return@synchronized
        runCatching { pushRotationLocked(effect, rotation) }
            .onFailure { e -> Log.w(TAG, "Failed to update SoundBooster rotation", e) }
    }

    fun setTemporarilyBypassed(bypassed: Boolean) = synchronized(lock) {
        temporarilyBypassed = bypassed
        if (bypassed) {
            releaseEffectLocked()
        }
    }

    fun release() = synchronized(lock) {
        releaseEffectLocked()
    }

    fun computeSpeakerVolumeQ24(audioManager: AudioManager, streamType: Int): Int {
        val resolvedStream =
            if (streamType == AudioManager.USE_DEFAULT_STREAM_TYPE) {
                AudioManager.STREAM_MUSIC
            } else {
                streamType
            }
        val index = audioManager.getStreamVolume(resolvedStream)
        if (index <= 0) return 0

        val db =
            runCatching {
                audioManager.getStreamVolumeDb(
                    resolvedStream,
                    index,
                    AudioDeviceInfo.TYPE_BUILTIN_SPEAKER,
                )
            }.getOrDefault(Float.NaN)

        val linear =
            if (!db.isNaN() && db.isFinite() && db > -96f) {
                10.0.pow(db.toDouble() / 20.0).coerceIn(0.0, 1.0)
            } else {
                val maxIndex = audioManager.getStreamMaxVolume(resolvedStream).coerceAtLeast(1)
                (index.toDouble() / maxIndex.toDouble()).coerceIn(0.0, 1.0)
            }
        return (linear * UNITY_VOLUME_Q24).toInt().coerceIn(0, UNITY_VOLUME_Q24)
    }

    private fun createAndEnableLocked(rotation: Int, volumeQ24: Int) {
        if (!isAvailableLocked()) return
        val effect =
            runCatching {
                AudioEffect(
                    EFFECT_TYPE_SOUNDBOOSTER,
                    EFFECT_IMPL_SOUNDBOOSTER,
                    SB_PRIORITY,
                    SB_SESSION,
                )
            }.onFailure { e ->
                Log.e(TAG, "Failed to create SoundBooster AudioEffect", e)
            }.getOrNull() ?: return

        sbEffect = effect
        lastRotation = -1
        lastVolumeQ24 = -1

        val ok =
            runCatching {
                pushVolumeLocked(effect, volumeQ24)
                pushRotationLocked(effect, rotation)
                effect.enabled = true
                Log.i(TAG, "SoundBooster enabled (rotation=$rotation, volQ24=$volumeQ24)")
            }.onFailure { e ->
                Log.e(TAG, "Failed to enable SoundBooster AudioEffect", e)
            }.isSuccess

        if (!ok) {
            releaseEffectLocked()
        }
    }

    private fun isAvailableLocked(): Boolean {
        if (sbEffect != null) return true
        return runCatching {
            AudioEffect.queryEffects()?.any { it.type == EFFECT_TYPE_SOUNDBOOSTER } ?: false
        }.getOrDefault(false)
    }

    private fun pushVolumeLocked(effect: AudioEffect, volumeQ24: Int) {
        val clamped = volumeQ24.coerceIn(0, UNITY_VOLUME_Q24)
        if (clamped == lastVolumeQ24) return
        effect.setParameter(PARAM_VOLUME_LINEAR, clamped)
        lastVolumeQ24 = clamped
    }

    private fun pushRotationLocked(effect: AudioEffect, rotation: Int) {
        val normalized = rotation.coerceIn(0, 3)
        if (normalized == lastRotation) return
        effect.setParameter(PARAM_ROTATION, normalized)
        lastRotation = normalized
    }

    private fun releaseEffectLocked() {
        val effect = sbEffect ?: return
        Log.i(TAG, "Releasing SoundBooster AudioEffect")
        runCatching { effect.enabled = false }
        runCatching { effect.release() }
        sbEffect = null
        lastRotation = -1
        lastVolumeQ24 = -1
    }
}
