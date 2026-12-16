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
        if (savedInstanceState == null) {
            supportFragmentManager
                .beginTransaction()
                .replace(
                    com.android.settingslib.collapsingtoolbar.R.id.content_frame,
                    AdaptSoundProfileFragment.newInstance(profile),
                )
                .commit()
        }
    }

    companion object {
        const val EXTRA_PROFILE = "extra_profile"
    }
}
