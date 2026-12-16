/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.soundalive

import android.os.Bundle
import androidx.preference.Preference
import androidx.preference.PreferenceManager
import com.android.settingslib.widget.LayoutPreference
import com.android.settingslib.widget.SelectorWithWidgetPreference
import com.android.settingslib.widget.SettingsBasePreferenceFragment

class EqualizerFragment :
    SettingsBasePreferenceFragment(),
    SelectorWithWidgetPreference.OnClickListener {

    private val presetPrefs = mutableMapOf<Int, SelectorWithWidgetPreference>()
    private lateinit var equalizerGraph: EqualizerGraphView
    private lateinit var resetPref: Preference

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        setPreferencesFromResource(R.xml.equalizer_settings, rootKey)

        val mappings =
            listOf(
                SoundAliveCore.PRESET_BALANCED to KEY_PRESET_BALANCED,
                SoundAliveCore.PRESET_BASS_BOOST to KEY_PRESET_BASS_BOOST,
                SoundAliveCore.PRESET_SMOOTH to KEY_PRESET_SMOOTH,
                SoundAliveCore.PRESET_DYNAMIC to KEY_PRESET_DYNAMIC,
                SoundAliveCore.PRESET_CLEAR to KEY_PRESET_CLEAR,
                SoundAliveCore.PRESET_TREBLE_BOOST to KEY_PRESET_TREBLE_BOOST,
                SoundAliveCore.PRESET_CUSTOM to KEY_PRESET_CUSTOM,
            )
        for ((presetId, key) in mappings) {
            val pref = findPreference<SelectorWithWidgetPreference>(key)!!
            pref.setOnClickListener(this)
            presetPrefs[presetId] = pref
        }

        val graphPref = findPreference<LayoutPreference>(KEY_EQ_GRAPH)!!
        equalizerGraph = graphPref.findViewById(R.id.equalizer_graph_view)
        equalizerGraph.onBandChangedListener = { band, levelDb ->
            val context = requireContext()
            val updated = equalizerGraph.getBandLevels()
            SoundAliveCore.saveCustomBands(context, updated)
            saveSelectedPreset(SoundAliveCore.PRESET_CUSTOM)
            updatePresetChecks(SoundAliveCore.PRESET_CUSTOM)
            SoundAliveCore.applyBandChange(context, band, levelDb)
        }

        resetPref = findPreference<Preference>(KEY_EQ_RESET)!!
        resetPref.setOnPreferenceClickListener {
            resetEqualizer()
            true
        }

        syncState()
    }

    override fun onResume() {
        super.onResume()
        syncState()
    }

    override fun onRadioButtonClicked(emiter: SelectorWithWidgetPreference) {
        val selectedPreset =
            presetPrefs.entries.firstOrNull { it.value === emiter }?.key ?: return
        val levels = SoundAliveCore.setPreset(requireContext(), selectedPreset)
        equalizerGraph.setBandLevels(levels)
        updatePresetChecks(selectedPreset)
    }

    private fun syncState() {
        val context = requireContext()
        val available = SoundAliveCore.isAvailable()
        val currentPreset = SoundAliveCore.getSavedPreset(context)
        val levels =
            if (currentPreset == SoundAliveCore.PRESET_CUSTOM) {
                SoundAliveCore.getCustomBands(context)
            } else {
                SoundAliveCore.getPresetBands(context, currentPreset)
            }

        for ((presetId, pref) in presetPrefs) {
            pref.isEnabled = available
            pref.isChecked = presetId == currentPreset
        }
        equalizerGraph.setGraphEnabled(available)
        equalizerGraph.setBandLevels(levels)
        resetPref.isEnabled = available
    }

    private fun updatePresetChecks(activePreset: Int) {
        for ((presetId, pref) in presetPrefs) {
            pref.isChecked = presetId == activePreset
        }
    }

    private fun saveSelectedPreset(preset: Int) {
        PreferenceManager.getDefaultSharedPreferences(requireContext())
            .edit()
            .putString(SoundAliveCore.PREF_PRESET, preset.toString())
            .apply()
    }

    private fun resetEqualizer() {
        val context = requireContext()
        val flat = IntArray(SoundAliveCore.NUM_BANDS)
        SoundAliveCore.saveCustomBands(context, flat)
        SoundAliveCore.setPreset(context, SoundAliveCore.PRESET_BALANCED)
        equalizerGraph.setBandLevels(flat)
        updatePresetChecks(SoundAliveCore.PRESET_BALANCED)
    }

    companion object {
        private const val KEY_PRESET_BALANCED = "soundalive_preset_balanced"
        private const val KEY_PRESET_BASS_BOOST = "soundalive_preset_bass_boost"
        private const val KEY_PRESET_SMOOTH = "soundalive_preset_smooth"
        private const val KEY_PRESET_DYNAMIC = "soundalive_preset_dynamic"
        private const val KEY_PRESET_CLEAR = "soundalive_preset_clear"
        private const val KEY_PRESET_TREBLE_BOOST = "soundalive_preset_treble_boost"
        private const val KEY_PRESET_CUSTOM = "soundalive_preset_custom"
        private const val KEY_EQ_GRAPH = "soundalive_eq_graph"
        private const val KEY_EQ_RESET = "soundalive_eq_reset"
    }
}
