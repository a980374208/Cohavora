// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.storage

import android.content.Context
import java.nio.charset.StandardCharsets
import java.security.MessageDigest
import java.util.UUID

/**
 * Persistent device push registration state:
 * - Generates and retains a stable installation-scoped deviceId;
 * - Stores local transport token and synced account/endpoint fingerprint to prevent redundant uploads;
 * - Clears synced fingerprint on logout / kick so subsequent logins re-bind the device to the new account.
 */
class PushRegistrationStore internal constructor(
    private val backing: KeyValueBacking,
    private val uuidGenerator: () -> String = { UUID.randomUUID().toString() }
) {
    constructor(context: Context) : this(
        backing = SharedPrefsBacking(
            context.applicationContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
        )
    )

    @Synchronized
    fun getOrCreateDeviceId(): String {
        val existing = backing.getString(KEY_DEVICE_ID, "").trim()
        if (existing.isNotEmpty()) return existing
        val created = "and_${uuidGenerator()}"
        backing.editStringsAndBooleans(strings = mapOf(KEY_DEVICE_ID to created))
        return created
    }

    @Synchronized
    fun saveLocalToken(provider: String, token: String) {
        val cleanProvider = provider.trim().lowercase()
        val cleanToken = token.trim()
        if (cleanProvider.isEmpty() || cleanToken.isEmpty()) return
        backing.editStringsAndBooleans(
            strings = mapOf(
                KEY_LOCAL_PROVIDER to cleanProvider,
                KEY_LOCAL_TOKEN to cleanToken
            )
        )
    }

    @Synchronized
    fun loadLocalToken(): Pair<String, String>? {
        val provider = backing.getString(KEY_LOCAL_PROVIDER, "").trim().lowercase()
        val token = backing.getString(KEY_LOCAL_TOKEN, "").trim()
        return if (provider.isNotEmpty() && token.isNotEmpty()) provider to token else null
    }

    @Synchronized
    fun needsServerSync(
        userId: String,
        serverBaseUrl: String,
        provider: String,
        token: String
    ): Boolean {
        val fp = buildFingerprint(userId, serverBaseUrl, provider, token) ?: return false
        return backing.getString(KEY_SYNC_FINGERPRINT, "") != fp
    }

    @Synchronized
    fun markServerSynced(
        userId: String,
        serverBaseUrl: String,
        provider: String,
        token: String
    ) {
        val fp = buildFingerprint(userId, serverBaseUrl, provider, token) ?: return
        backing.editStringsAndBooleans(strings = mapOf(KEY_SYNC_FINGERPRINT to fp))
    }

    @Synchronized
    fun clearSyncedFingerprint() {
        backing.editStringsAndBooleans(removeKeys = listOf(KEY_SYNC_FINGERPRINT))
    }

    private fun buildFingerprint(
        userId: String,
        serverBaseUrl: String,
        provider: String,
        token: String
    ): String? {
        val uid = userId.trim()
        val base = serverBaseUrl.trim().trimEnd('/')
        val prov = provider.trim().lowercase()
        val tok = token.trim()
        if (uid.isEmpty() || base.isEmpty() || prov.isEmpty() || tok.isEmpty()) return null
        return "$uid|$base|$prov|${sha256Hex(tok)}"
    }

    private fun sha256Hex(input: String): String {
        val bytes = MessageDigest.getInstance("SHA-256").digest(input.toByteArray(StandardCharsets.UTF_8))
        val sb = StringBuilder(bytes.size * 2)
        for (b in bytes) {
            val v = b.toInt() and 0xFF
            if (v < 0x10) sb.append('0')
            sb.append(Integer.toHexString(v))
        }
        return sb.toString()
    }

    private companion object {
        const val PREFS_NAME = "cohavora_push_registration"
        const val KEY_DEVICE_ID = "device_id"
        const val KEY_LOCAL_PROVIDER = "local_provider"
        const val KEY_LOCAL_TOKEN = "local_token"
        const val KEY_SYNC_FINGERPRINT = "sync_fingerprint"
    }
}
