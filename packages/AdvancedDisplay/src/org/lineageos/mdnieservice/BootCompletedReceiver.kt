/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.mdnieservice

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.os.UserHandle
import android.util.Log

class BootCompletedReceiver : BroadcastReceiver() {

    override fun onReceive(context: Context, intent: Intent) {
        if (intent.action != Intent.ACTION_BOOT_COMPLETED) return

        if (!MdnieController.isSupported(context)) {
            Log.i(TAG, "mDNIe scenario sysfs not writable – not starting MdnieService")
            return
        }

        Log.d(TAG, "Boot completed – starting MdnieService")
        context.startServiceAsUser(Intent(context, MdnieService::class.java), UserHandle.CURRENT)
    }

    companion object {
        private const val TAG = "SamsungMdnie:Boot"
    }
}
