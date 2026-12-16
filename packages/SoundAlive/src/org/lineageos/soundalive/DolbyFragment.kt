/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.soundalive

import android.os.Bundle
import androidx.preference.Preference
import com.android.settingslib.widget.MainSwitchPreference
import com.android.settingslib.widget.SelectorWithWidgetPreference
import com.android.settingslib.widget.SettingsBasePreferenceFragment

class DolbyFragment :
    SettingsBasePreferenceFragment(),
    Preference.OnPreferenceChangeListener,
    SelectorWithWidgetPreference.OnClickListener {

    private lateinit var switchBar: MainSwitchPreference
    private val profilePrefs = mutableMapOf<Int, SelectorWithWidgetPreference>()

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        setPreferencesFromResource(R.xml.dolby_settings, rootKey)

        switchBar = findPreference<MainSwitchPreference>(DolbyCore.PREF_DOLBY_ENABLE)!!
        switchBar.onPreferenceChangeListener = this

        val mappings =
            listOf(
                DolbyCore.PROFILE_AUTO to KEY_PROFILE_AUTO,
                DolbyCore.PROFILE_MOVIE to KEY_PROFILE_MOVIE,
                DolbyCore.PROFILE_MUSIC to KEY_PROFILE_MUSIC,
                DolbyCore.PROFILE_VOICE to KEY_PROFILE_VOICE,
                DolbyCore.PROFILE_GAME to KEY_PROFILE_GAME,
            )
        for ((profileId, key) in mappings) {
            val pref = findPreference<SelectorWithWidgetPreference>(key)!!
            pref.setOnClickListener(this)
            profilePrefs[profileId] = pref
        }

        syncState()
    }

    override fun onResume() {
        super.onResume()
        syncState()
    }

    override fun onPreferenceChange(preference: Preference, newValue: Any?): Boolean {
        if (preference == switchBar) {
            val enabled = newValue as Boolean
            DolbyCore.setEnabled(requireContext(), enabled)
            updateRadioStates(enabled, DolbyCore.getSavedProfile(requireContext()))
        }
        return true
    }

    override fun onRadioButtonClicked(emiter: SelectorWithWidgetPreference) {
        val selectedProfile =
            profilePrefs.entries.firstOrNull { it.value === emiter }?.key ?: return
        DolbyCore.saveProfile(requireContext(), selectedProfile)
        if (DolbyCore.isAvailable() && DolbyCore.isEnabled()) {
            DolbyCore.setProfile(selectedProfile)
        }
        updateRadioStates(DolbyCore.isAvailable() && DolbyCore.isEnabled(), selectedProfile)
    }

    private fun syncState() {
        val available = DolbyCore.isAvailable()
        val enabled = available && DolbyCore.isEnabled()
        val profile = DolbyCore.getSavedProfile(requireContext())
        switchBar.isEnabled = available
        switchBar.isChecked = enabled
        updateRadioStates(enabled, profile)
    }

    private fun updateRadioStates(enabled: Boolean, activeProfile: Int) {
        for ((profileId, pref) in profilePrefs) {
            pref.isEnabled = enabled
            pref.isChecked = profileId == activeProfile
        }
    }

    companion object {
        private const val KEY_PROFILE_AUTO = "dolby_profile_auto"
        private const val KEY_PROFILE_MOVIE = "dolby_profile_movie"
        private const val KEY_PROFILE_MUSIC = "dolby_profile_music"
        private const val KEY_PROFILE_VOICE = "dolby_profile_voice"
        private const val KEY_PROFILE_GAME = "dolby_profile_game"
    }
}
