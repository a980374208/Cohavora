// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.storage

import android.content.Context
import java.nio.charset.StandardCharsets
import java.security.MessageDigest
import java.util.Locale
import java.util.UUID

/**
 * Persistent device push registration state:
 * - Generates and retains a stable installation-scoped deviceId;
 * - Isolates local transport tokens and synced account/endpoint fingerprints per normalized provider
 *   so inactive background channel callbacks (e.g. FCM onNewToken while MiPush is selected) cannot
 *   clobber the active channel slot or synced record;
 * - Tracks all server-synced providers so logout / kick unregisters every `(deviceId, provider)` entry.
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
        val cleanProvider = normalizeProvider(provider)
        val cleanToken = token.trim()
        if (cleanProvider.isEmpty() || cleanToken.isEmpty()) return
        val known = LinkedHashSet(readProviderList(KEY_KNOWN_PROVIDERS)).apply { add(cleanProvider) }
        backing.editStringsAndBooleans(
            strings = mapOf(
                localTokenKey(cleanProvider) to cleanToken,
                KEY_LAST_LOCAL_PROVIDER to cleanProvider,
                KEY_KNOWN_PROVIDERS to encodeProviderList(known)
            )
        )
    }

    @Synchronized
    fun loadLocalToken(provider: String): String? {
        val cleanProvider = normalizeProvider(provider)
        if (cleanProvider.isEmpty()) return null
        return backing.getString(localTokenKey(cleanProvider), "").trim().ifEmpty { null }
    }

    @Synchronized
    fun loadLocalToken(): Pair<String, String>? {
        val lastProvider = normalizeProvider(backing.getString(KEY_LAST_LOCAL_PROVIDER, ""))
        if (lastProvider.isNotEmpty()) {
            val token = backing.getString(localTokenKey(lastProvider), "").trim()
            if (token.isNotEmpty()) return lastProvider to token
        }
        for (candidate in candidateProviders()) {
            val token = backing.getString(localTokenKey(candidate), "").trim()
            if (token.isNotEmpty()) return candidate to token
        }
        return null
    }

    @Synchronized
    fun needsServerSync(
        userId: String,
        serverBaseUrl: String,
        provider: String,
        token: String
    ): Boolean {
        val cleanProvider = normalizeProvider(provider)
        val fp = buildFingerprint(userId, serverBaseUrl, cleanProvider, token) ?: return false
        return backing.getString(syncFingerprintKey(cleanProvider), "") != fp
    }

    @Synchronized
    fun markServerSynced(
        userId: String,
        serverBaseUrl: String,
        provider: String,
        token: String
    ) {
        val cleanProvider = normalizeProvider(provider)
        val fp = buildFingerprint(userId, serverBaseUrl, cleanProvider, token) ?: return
        val synced = LinkedHashSet(readProviderList(KEY_SYNCED_PROVIDERS)).apply { add(cleanProvider) }
        val known = LinkedHashSet(readProviderList(KEY_KNOWN_PROVIDERS)).apply { add(cleanProvider) }
        backing.editStringsAndBooleans(
            strings = mapOf(
                syncFingerprintKey(cleanProvider) to fp,
                KEY_SYNCED_PROVIDERS to encodeProviderList(synced),
                KEY_KNOWN_PROVIDERS to encodeProviderList(known)
            )
        )
    }

    @Synchronized
    fun loadSyncedProviders(): List<String> {
        val candidates = LinkedHashSet<String>().apply {
            addAll(readProviderList(KEY_SYNCED_PROVIDERS))
            addAll(candidateProviders())
        }
        return candidates.filter { backing.getString(syncFingerprintKey(it), "").isNotBlank() }
    }

    @Synchronized
    fun clearSyncedFingerprints() {
        val candidates = LinkedHashSet<String>().apply {
            addAll(readProviderList(KEY_SYNCED_PROVIDERS))
            addAll(candidateProviders())
        }
        val keysToRemove = ArrayList<String>(candidates.size + 1).apply {
            add(KEY_SYNCED_PROVIDERS)
            candidates.forEach { add(syncFingerprintKey(it)) }
        }
        backing.editStringsAndBooleans(removeKeys = keysToRemove)
    }

    @Synchronized
    fun clearSyncedFingerprint() {
        clearSyncedFingerprints()
    }

    private fun candidateProviders(): Set<String> = LinkedHashSet<String>().apply {
        addAll(readProviderList(KEY_KNOWN_PROVIDERS))
        addAll(WELL_KNOWN_PROVIDERS)
    }

    private fun readProviderList(key: String): List<String> {
        val raw = backing.getString(key, "").trim()
        if (raw.isEmpty()) return emptyList()
        return raw.split(',')
            .map(::normalizeProvider)
            .filter { it.isNotEmpty() }
    }

    private fun encodeProviderList(providers: Iterable<String>): String =
        providers.map(::normalizeProvider)
            .filter { it.isNotEmpty() }
            .distinct()
            .joinToString(",")

    private fun normalizeProvider(provider: String): String =
        provider.trim().lowercase(Locale.ROOT)

    private fun localTokenKey(cleanProvider: String): String =
        "$PREFIX_LOCAL_TOKEN$cleanProvider"

    private fun syncFingerprintKey(cleanProvider: String): String =
        "$PREFIX_SYNC_FINGERPRINT$cleanProvider"

    private fun buildFingerprint(
        userId: String,
        serverBaseUrl: String,
        provider: String,
        token: String
    ): String? {
        val uid = userId.trim()
        val base = serverBaseUrl.trim().trimEnd('/')
        val prov = normalizeProvider(provider)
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
        const val KEY_LAST_LOCAL_PROVIDER = "last_local_provider"
        const val KEY_KNOWN_PROVIDERS = "known_providers"
        const val KEY_SYNCED_PROVIDERS = "synced_providers"
        const val PREFIX_LOCAL_TOKEN = "local_token_"
        const val PREFIX_SYNC_FINGERPRINT = "sync_fingerprint_"
        val WELL_KNOWN_PROVIDERS = listOf(
            "mipush",
            "fcm",
            "hms",
            "oppo",
            "vivo",
            "honor",
            "webhook"
        )
    }
}
