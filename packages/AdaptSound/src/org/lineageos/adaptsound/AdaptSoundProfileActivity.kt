/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.adaptsound

import android.os.Bundle
import com.android.settingslib.collapsingtoolbar.CollapsingToolbarBaseActivity

class AdaptSoundProfileActivity : CollapsingToolbarBaseActivity() {

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val profile =
            intent.getIntExtra(EXTRA_PROFILE, AdaptSoundCore.PROFILE_UNDER_30)
                .coerceIn(AdaptSoundCore.PROFILE_UNDER_30, AdaptSoundCore.PROFILE_CUSTOM)
        title = AdaptSoundCore.getProfileTitle(this, profile)
        setContentView(R.layout.activity_adapt_sound_profile)
        if (savedInstanceState == null) {
            supportFragmentManager
                .beginTransaction()
                .replace(
                    R.id.profile_fragment_container,
                    AdaptSoundProfileFragment.newInstance(profile),
                )
                .commit()
        }
    }

    companion object {
        const val EXTRA_PROFILE = "extra_profile"
    }
}
