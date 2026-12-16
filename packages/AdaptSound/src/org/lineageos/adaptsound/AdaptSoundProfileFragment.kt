/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.adaptsound

import android.content.Intent
import android.os.Bundle
import android.view.Gravity
import android.view.View
import androidx.preference.ListPreference
import androidx.preference.Preference
import com.android.settingslib.widget.ButtonPreference
import com.android.settingslib.widget.LayoutPreference
import com.android.settingslib.widget.SettingsBasePreferenceFragment

class AdaptSoundProfileFragment :
    SettingsBasePreferenceFragment(),
    Preference.OnPreferenceChangeListener {

    private var profileId: Int = AdaptSoundCore.PROFILE_UNDER_30
    private lateinit var graphPref: LayoutPreference
    private var audiogramView: AdaptSoundAudiogramView? = null
    private lateinit var previewButton: ButtonPreference
    private lateinit var soundPref: ListPreference
    private lateinit var deletePref: Preference

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        setPreferencesFromResource(R.xml.adapt_sound_profile_settings, rootKey)

        profileId =
            arguments?.getInt(ARG_PROFILE, AdaptSoundCore.PROFILE_UNDER_30)
                ?: AdaptSoundCore.PROFILE_UNDER_30

        graphPref = findPreference<LayoutPreference>(AdaptSoundCore.PREF_GRAPH)!!

        previewButton = findPreference<ButtonPreference>(KEY_PREVIEW)!!
        previewButton.setButtonStyle(ButtonPreference.TYPE_TONAL, ButtonPreference.SIZE_LARGE)
        previewButton.setGravity(Gravity.CENTER_HORIZONTAL)
        previewButton.setOnClickListener {
            val intent =
                Intent(requireContext(), AdaptSoundPreviewActivity::class.java).apply {
                    putExtra(AdaptSoundPreviewActivity.EXTRA_PROFILE, profileId)
                    putExtra(
                        AdaptSoundPreviewActivity.EXTRA_SOUND_PREF,
                        AdaptSoundCore.getSavedSoundPreference(requireContext()),
                    )
                }
            startActivity(intent)
        }

        soundPref = findPreference<ListPreference>(AdaptSoundCore.PREF_SOUND_PREF)!!
        soundPref.onPreferenceChangeListener = this

        deletePref = findPreference<Preference>(AdaptSoundCore.PREF_RESET)!!
        deletePref.setOnPreferenceClickListener {
            AdaptSoundCore.clearPersonalizedProfile(requireContext())
            activity?.finish()
            true
        }

        syncState()
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        super.onViewCreated(view, savedInstanceState)
        val landAudiogram =
            activity?.findViewById<AdaptSoundAudiogramView>(R.id.profile_audiogram_land)
        if (landAudiogram != null) {
            graphPref.isVisible = false
            audiogramView = landAudiogram
        } else {
            graphPref.isVisible = true
            audiogramView = graphPref.findViewById(R.id.adapt_sound_audiogram)
        }
        updateAudiogram(AdaptSoundCore.getSavedSoundPreference(requireContext()))
    }

    override fun onDestroyView() {
        audiogramView = null
        super.onDestroyView()
    }

    override fun onResume() {
        super.onResume()
        syncState()
    }

    override fun onPreferenceChange(preference: Preference, newValue: Any?): Boolean {
        if (preference == soundPref) {
            val tonePref = (newValue as String).toIntOrNull() ?: AdaptSoundCore.SOUND_PREF_CLEAR
            val context = requireContext()
            AdaptSoundCore.saveSoundPreference(context, tonePref)
            if (AdaptSoundCore.getSavedProfile(context) == profileId) {
                AdaptSoundCore.applyProfile(context, profileId, tonePref)
            }
            updateAudiogram(tonePref)
        }
        return true
    }

    private fun syncState() {
        val context = requireContext()
        val available = AdaptSoundCore.isAvailable()
        val isCustom = profileId == AdaptSoundCore.PROFILE_CUSTOM
        val tonePref = AdaptSoundCore.getSavedSoundPreference(context)

        previewButton.isEnabled = available
        soundPref.isVisible = !isCustom
        soundPref.isEnabled = available && !isCustom
        soundPref.value = tonePref.toString()

        deletePref.isVisible = isCustom
        deletePref.isEnabled = available && isCustom

        updateAudiogram(tonePref)
    }

    private fun updateAudiogram(tonePref: Int) {
        val gains = AdaptSoundCore.getGainsForProfile(requireContext(), profileId, tonePref)
        audiogramView?.setGains(gains, showBoost = true)
    }

    companion object {
        private const val ARG_PROFILE = "arg_profile"
        private const val KEY_PREVIEW = "adapt_sound_preview_button"

        fun newInstance(profileId: Int): AdaptSoundProfileFragment =
            AdaptSoundProfileFragment().apply {
                arguments = Bundle().apply { putInt(ARG_PROFILE, profileId) }
            }
    }
}
