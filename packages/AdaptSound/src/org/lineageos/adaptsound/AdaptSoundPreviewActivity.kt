/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.adaptsound

import android.content.res.ColorStateList
import android.os.Bundle
import android.widget.Button
import com.android.settingslib.collapsingtoolbar.CollapsingToolbarBaseActivity

class AdaptSoundPreviewActivity : CollapsingToolbarBaseActivity() {

    private var previewProfile: Int = AdaptSoundCore.PROFILE_UNDER_30
    private var previewSoundPref: Int = AdaptSoundCore.SOUND_PREF_CLEAR
    private var previewingPersonalized = true

    private lateinit var audiogramView: AdaptSoundAudiogramView
    private lateinit var personalizedButton: Button
    private lateinit var originalButton: Button

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setTitle(R.string.adapt_sound_title)
        setContentView(R.layout.activity_adapt_sound_preview)

        previewProfile =
            intent.getIntExtra(EXTRA_PROFILE, AdaptSoundCore.PROFILE_UNDER_30)
                .coerceIn(AdaptSoundCore.PROFILE_UNDER_30, AdaptSoundCore.PROFILE_CUSTOM)
        previewSoundPref =
            intent.getIntExtra(EXTRA_SOUND_PREF, AdaptSoundCore.SOUND_PREF_CLEAR)
                .coerceIn(AdaptSoundCore.SOUND_PREF_CLEAR, AdaptSoundCore.SOUND_PREF_SOFT)

        audiogramView = findViewById(R.id.preview_audiogram)
        personalizedButton = findViewById(R.id.preview_btn_personalized)
        originalButton = findViewById(R.id.preview_btn_original)

        personalizedButton.setOnClickListener {
            setPreviewMode(personalized = true)
        }
        originalButton.setOnClickListener {
            setPreviewMode(personalized = false)
        }

        val initialPersonalized =
            savedInstanceState?.getBoolean(STATE_PREVIEW_PERSONALIZED, true) ?: true
        val gains = AdaptSoundCore.getGainsForProfile(this, previewProfile, previewSoundPref)
        audiogramView.setAlwaysShowEnabledLegend(true)
        audiogramView.setGains(gains, showBoost = initialPersonalized)
        setPreviewMode(personalized = initialPersonalized)
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putBoolean(STATE_PREVIEW_PERSONALIZED, previewingPersonalized)
    }

    override fun onResume() {
        super.onResume()
        applyCurrentPreview()
    }

    override fun onPause() {
        super.onPause()
        AdaptSoundCore.applyPreferences(this)
    }

    override fun onDestroy() {
        AdaptSoundCore.applyPreferences(this)
        super.onDestroy()
    }

    private fun setPreviewMode(personalized: Boolean) {
        previewingPersonalized = personalized
        applyCurrentPreview()
        audiogramView.setShowEnabledBoost(personalized)
        updateButtonStyles()
    }

    private fun applyCurrentPreview() {
        if (previewingPersonalized) {
            AdaptSoundCore.applyProfile(this, previewProfile, previewSoundPref)
        } else {
            AdaptSoundCore.setTemporarilyBypassed(this, true)
        }
    }

    private fun updateButtonStyles() {
        val activeBg =
            getColor(com.android.settingslib.widget.theme.R.color.settingslib_materialColorPrimary)
        val activeFg =
            getColor(com.android.settingslib.widget.theme.R.color.settingslib_materialColorOnPrimary)
        val inactiveBg =
            getColor(
                com.android.settingslib.widget.theme.R.color.settingslib_materialColorSecondaryContainer
            )
        val inactiveFg =
            getColor(
                com.android.settingslib.widget.theme.R.color.settingslib_materialColorOnSecondaryContainer
            )

        styleToggleButton(
            personalizedButton,
            previewingPersonalized,
            activeBg,
            activeFg,
            inactiveBg,
            inactiveFg,
        )
        styleToggleButton(
            originalButton,
            !previewingPersonalized,
            activeBg,
            activeFg,
            inactiveBg,
            inactiveFg,
        )
    }

    private fun styleToggleButton(
        button: Button,
        selected: Boolean,
        activeBg: Int,
        activeFg: Int,
        inactiveBg: Int,
        inactiveFg: Int,
    ) {
        button.backgroundTintList = ColorStateList.valueOf(if (selected) activeBg else inactiveBg)
        button.setTextColor(if (selected) activeFg else inactiveFg)
    }

    companion object {
        const val EXTRA_PROFILE = "extra_profile"
        const val EXTRA_SOUND_PREF = "extra_sound_pref"
        private const val STATE_PREVIEW_PERSONALIZED = "state_preview_personalized"
    }
}
