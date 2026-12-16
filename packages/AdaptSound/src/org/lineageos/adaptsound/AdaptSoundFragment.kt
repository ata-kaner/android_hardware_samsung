/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.adaptsound

import android.content.Intent
import android.os.Bundle
import android.view.Gravity
import com.android.settingslib.widget.ButtonPreference
import com.android.settingslib.widget.SelectorWithWidgetPreference
import com.android.settingslib.widget.SettingsBasePreferenceFragment

class AdaptSoundFragment :
    SettingsBasePreferenceFragment(),
    SelectorWithWidgetPreference.OnClickListener {

    private val profilePrefs = mutableMapOf<Int, SelectorWithWidgetPreference>()
    private lateinit var customPref: SelectorWithWidgetPreference
    private lateinit var hearingTestButton: ButtonPreference

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        setPreferencesFromResource(R.xml.adapt_sound_settings, rootKey)

        val mappings =
            listOf(
                AdaptSoundCore.PROFILE_OFF to KEY_RADIO_OFF,
                AdaptSoundCore.PROFILE_UNDER_30 to KEY_RADIO_UNDER_30,
                AdaptSoundCore.PROFILE_30_TO_60 to KEY_RADIO_30_TO_60,
                AdaptSoundCore.PROFILE_OVER_60 to KEY_RADIO_OVER_60,
                AdaptSoundCore.PROFILE_CUSTOM to KEY_RADIO_CUSTOM,
            )
        for ((profileId, key) in mappings) {
            val pref = findPreference<SelectorWithWidgetPreference>(key)!!
            pref.setOnClickListener(this)
            if (profileId != AdaptSoundCore.PROFILE_OFF) {
                pref.setExtraWidgetOnClickListener {
                    openProfileDetail(profileId)
                }
                pref.setExtraWidgetContentDescription(
                    getString(
                        R.string.adapt_sound_profile_details_cd,
                        AdaptSoundCore.getProfileTitle(requireContext(), profileId),
                    )
                )
            } else {
                pref.setExtraWidgetOnClickListener(null)
            }
            profilePrefs[profileId] = pref
        }
        customPref = profilePrefs.getValue(AdaptSoundCore.PROFILE_CUSTOM)

        hearingTestButton = findPreference<ButtonPreference>(AdaptSoundCore.PREF_HEARING_TEST)!!
        hearingTestButton.setButtonStyle(ButtonPreference.TYPE_FILLED, ButtonPreference.SIZE_LARGE)
        hearingTestButton.setGravity(Gravity.CENTER_HORIZONTAL)
        hearingTestButton.setOnClickListener {
            startActivity(Intent(requireContext(), HearingTestActivity::class.java))
        }

        syncUiFromPreferences()
    }

    override fun onResume() {
        super.onResume()
        syncUiFromPreferences()
    }

    override fun onRadioButtonClicked(emiter: SelectorWithWidgetPreference) {
        val selectedProfile =
            profilePrefs.entries.firstOrNull { it.value === emiter }?.key ?: return
        val context = requireContext()
        AdaptSoundCore.saveProfile(context, selectedProfile)
        val tonePref = AdaptSoundCore.getSavedSoundPreference(context)
        AdaptSoundCore.applyProfile(context, selectedProfile, tonePref)
        updateCheckedState(selectedProfile)
    }

    private fun openProfileDetail(profileId: Int) {
        val intent =
            Intent(requireContext(), AdaptSoundProfileActivity::class.java).apply {
                putExtra(AdaptSoundProfileActivity.EXTRA_PROFILE, profileId)
            }
        startActivity(intent)
    }

    private fun syncUiFromPreferences() {
        val context = requireContext()
        val available = AdaptSoundCore.isAvailable()
        val hasPersonalized = AdaptSoundCore.hasPersonalizedProfile(context)
        val activeProfile = AdaptSoundCore.getSavedProfile(context)

        customPref.isVisible = hasPersonalized
        for ((profileId, pref) in profilePrefs) {
            pref.isEnabled = available
            pref.isChecked = profileId == activeProfile
        }
        hearingTestButton.isEnabled = available
    }

    private fun updateCheckedState(activeProfile: Int) {
        for ((profileId, pref) in profilePrefs) {
            pref.isChecked = profileId == activeProfile
        }
    }

    companion object {
        private const val KEY_RADIO_OFF = "adapt_sound_radio_off"
        private const val KEY_RADIO_UNDER_30 = "adapt_sound_radio_under_30"
        private const val KEY_RADIO_30_TO_60 = "adapt_sound_radio_30_to_60"
        private const val KEY_RADIO_OVER_60 = "adapt_sound_radio_over_60"
        private const val KEY_RADIO_CUSTOM = "adapt_sound_radio_custom"
    }
}
