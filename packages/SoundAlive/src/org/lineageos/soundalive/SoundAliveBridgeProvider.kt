/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.soundalive

import android.content.ContentProvider
import android.content.ContentValues
import android.content.Intent
import android.database.Cursor
import android.net.Uri
import android.os.Binder
import android.os.Bundle
import android.os.Process
import android.os.UserHandle

/**
 * Same-UID ContentProvider allowing SamsungAdaptSound's hearing test to temporarily
 * bypass Dolby Atmos, SoundAlive, and SoundBooster post-processing so L/R calibration
 * tones stay flat and channel-isolated.
 */
class SoundAliveBridgeProvider : ContentProvider() {

    override fun onCreate(): Boolean = true

    override fun call(method: String, arg: String?, extras: Bundle?): Bundle? {
        if (Binder.getCallingUid() != Process.SYSTEM_UID) {
            throw SecurityException("Only system UID may call SoundAliveBridgeProvider")
        }
        val ctx = context ?: return null
        return when (method) {
            METHOD_SET_TEST_BYPASS -> {
                val bypass = arg.toBoolean()
                DolbyCore.setTemporarilyBypassed(ctx, bypass)
                SoundAliveCore.setTemporarilyBypassed(ctx, bypass)
                SoundBoosterCore.setTemporarilyBypassed(bypass)
                if (!bypass && SoundBoosterCore.isAvailable()) {
                    ctx.startServiceAsUser(
                        Intent(ctx, SoundBoosterStageService::class.java),
                        UserHandle.CURRENT,
                    )
                }
                Bundle()
            }
            else -> null
        }
    }

    override fun query(
        uri: Uri,
        projection: Array<out String>?,
        selection: String?,
        selectionArgs: Array<out String>?,
        sortOrder: String?,
    ): Cursor? = null

    override fun getType(uri: Uri): String? = null

    override fun insert(uri: Uri, values: ContentValues?): Uri? = null

    override fun delete(uri: Uri, selection: String?, selectionArgs: Array<out String>?): Int = 0

    override fun update(
        uri: Uri,
        values: ContentValues?,
        selection: String?,
        selectionArgs: Array<out String>?,
    ): Int = 0

    companion object {
        const val METHOD_SET_TEST_BYPASS = "set_test_bypass"
    }
}
