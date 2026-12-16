/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lineageos.adaptsound

import android.content.ContentProvider
import android.content.ContentValues
import android.database.Cursor
import android.net.Uri
import android.os.Binder
import android.os.Bundle
import android.os.Process

/**
 * Same-UID ContentProvider exposing Adapt Sound availability and summary to SoundAlive.
 */
class AdaptSoundProvider : ContentProvider() {

    override fun onCreate(): Boolean = true

    override fun call(method: String, arg: String?, extras: Bundle?): Bundle? {
        if (Binder.getCallingUid() != Process.SYSTEM_UID) {
            throw SecurityException("Only system UID may query AdaptSoundProvider")
        }
        val ctx = context ?: return null
        return when (method) {
            METHOD_GET_STATUS ->
                Bundle().apply {
                    putBoolean(KEY_AVAILABLE, AdaptSoundCore.isAvailable())
                    putString(KEY_SUMMARY, AdaptSoundCore.getSummary(ctx))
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
        const val METHOD_GET_STATUS = "get_status"
        const val KEY_AVAILABLE = "available"
        const val KEY_SUMMARY = "summary"
    }
}
