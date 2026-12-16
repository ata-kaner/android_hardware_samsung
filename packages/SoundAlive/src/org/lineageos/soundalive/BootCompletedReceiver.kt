/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.soundalive

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.os.UserHandle

class BootCompletedReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        DolbyCore.applyPreferences(context)
        DolbyGamingService.sync(context)
        SoundAliveCore.applyPreferences(context)
        if (SoundBoosterCore.isAvailable()) {
            context.startServiceAsUser(
                Intent(context, SoundBoosterStageService::class.java),
                UserHandle.CURRENT,
            )
        }
    }
}
