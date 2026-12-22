/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.soundalive

import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.util.Log
import androidx.preference.Preference
import androidx.preference.PreferenceCategory
import androidx.preference.SwitchPreferenceCompat
import com.android.settingslib.PrimarySwitchPreference
import com.android.settingslib.widget.SettingsBasePreferenceFragment

class SoundAliveFragment : SettingsBasePreferenceFragment(), Preference.OnPreferenceChangeListener {

    private lateinit var dolbyPref: PrimarySwitchPreference
    private lateinit var dolbyGamingPref: SwitchPreferenceCompat
    private lateinit var adaptSoundCategory: PreferenceCategory
    private lateinit var adaptSoundPref: Preference
    private lateinit var equalizerPref: Preference

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        setPreferencesFromResource(R.xml.soundalive_settings, rootKey)

        dolbyPref = findPreference<PrimarySwitchPreference>(DolbyCore.PREF_DOLBY_ENABLE)!!
        dolbyPref.onPreferenceChangeListener = this
        dolbyPref.setOnPreferenceClickListener {
            startActivity(Intent(requireContext(), DolbyActivity::class.java))
            true
        }

        dolbyGamingPref = findPreference<SwitchPreferenceCompat>(DolbyCore.PREF_DOLBY_GAMING)!!
        dolbyGamingPref.onPreferenceChangeListener = this

        adaptSoundCategory = findPreference<PreferenceCategory>(KEY_ADAPT_SOUND_CATEGORY)!!
        adaptSoundPref = findPreference<Preference>(KEY_ADAPT_SOUND_SCREEN)!!
        adaptSoundPref.setOnPreferenceClickListener {
            runCatching {
                startActivity(Intent(ACTION_ADAPT_SOUND))
            }.onFailure { e ->
                Log.w(TAG, "Unable to launch Adapt Sound activity", e)
            }
            true
        }

        equalizerPref = findPreference<Preference>(SoundAliveCore.PREF_EQ_SCREEN)!!
        equalizerPref.setOnPreferenceClickListener {
            startActivity(Intent(requireContext(), EqualizerActivity::class.java))
            true
        }

        syncSummaries()
    }

    override fun onResume() {
        super.onResume()
        syncSummaries()
    }

    override fun onPreferenceChange(preference: Preference, newValue: Any?): Boolean {
        val context = requireContext()
        when (preference) {
            dolbyPref -> {
                val enabled = newValue as Boolean
                DolbyCore.setEnabled(context, enabled)
                dolbyPref.summary =
                    if (enabled) {
                        DolbyCore.getProfileName(context)
                    } else {
                        getString(R.string.dolby_summary)
                    }
            }
            dolbyGamingPref -> {
                val enabled = newValue as Boolean
                DolbyCore.setGamingEnabled(context, enabled)
                DolbyGamingService.sync(context)
            }
        }
        return true
    }

    private fun syncSummaries() {
        val context = requireContext()

        val dolbyAvailable = DolbyCore.isAvailable()
        val dolbyEnabled = dolbyAvailable && DolbyCore.isSavedEnabled(context)
        dolbyPref.isEnabled = dolbyAvailable
        dolbyPref.setSwitchEnabled(dolbyAvailable)
        dolbyPref.isChecked = dolbyEnabled
        dolbyPref.summary = DolbyCore.getMainSummary(context)

        dolbyGamingPref.isVisible = dolbyAvailable
        dolbyGamingPref.isEnabled = dolbyAvailable
        dolbyGamingPref.isChecked = dolbyAvailable && DolbyCore.isGamingEnabled(context)

        val saAvailable = SoundAliveCore.isAvailable()
        equalizerPref.isEnabled = saAvailable
        equalizerPref.summary = SoundAliveCore.getPresetName(context)

        val adaptIntent = Intent(ACTION_ADAPT_SOUND)
        val adaptInstalled = context.packageManager.resolveActivity(adaptIntent, 0) != null
        adaptSoundCategory.isVisible = adaptInstalled
        if (adaptInstalled) {
            val status =
                runCatching {
                    context.contentResolver.call(
                        ADAPT_SOUND_PROVIDER_URI,
                        METHOD_GET_STATUS,
                        null,
                        null,
                    )
                }.getOrNull()
            adaptSoundPref.isEnabled = status?.getBoolean(KEY_AVAILABLE, true) ?: true
            adaptSoundPref.summary =
                status?.getString(KEY_SUMMARY) ?: getString(R.string.adapt_sound_main_summary)
        }
    }

    companion object {
        private const val TAG = "SoundAliveFragment"
        private const val KEY_ADAPT_SOUND_CATEGORY = "adapt_sound_category"
        private const val KEY_ADAPT_SOUND_SCREEN = "adapt_sound_screen"
        private const val ACTION_ADAPT_SOUND = "org.lineageos.adaptsound.ACTION_ADAPT_SOUND"
        private val ADAPT_SOUND_PROVIDER_URI =
            Uri.parse("content://org.lineageos.adaptsound.provider")
        private const val METHOD_GET_STATUS = "get_status"
        private const val KEY_AVAILABLE = "available"
        private const val KEY_SUMMARY = "summary"
    }
}
