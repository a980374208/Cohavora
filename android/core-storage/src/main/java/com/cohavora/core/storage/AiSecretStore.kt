// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.storage

import android.content.Context
import android.util.Base64
import com.cohavora.core.model.AiAgentProfile
import com.cohavora.core.model.AiKeyStoragePolicy
import com.cohavora.core.model.AiSpeechProfile
import com.cohavora.kernel.runCatchingLogged
import java.nio.charset.StandardCharsets
import org.json.JSONObject

/**
 * Isolated API key store for AI assistant profiles:
 * - Uses dedicated SharedPreferences (`cohavora_ai_agent_secrets`) and a separate AndroidKeyStore
 *   alias (`cohavora_ai_agent_secret_key`), so account logout / `CredentialStore.clearSessionToken()`
 *   never clears the user's configured AI keys;
 * - Supports hot policy migration between `EncryptedStore` and `MemoryOnly`.
 */
class AiSecretStore internal constructor(
    private val backing: KeyValueBacking,
    private val cipher: TokenCipher,
    private val base64Encode: (ByteArray) -> String,
    private val base64Decode: (String) -> ByteArray,
) {
    private val lock = Any()
    private val _memoryKeys = LinkedHashMap<String, String>()
    @Volatile
    private var activeScopeKey: String = ""
    @Volatile
    private var allowLegacyMigration: Boolean = false

    @JvmOverloads
    fun setActiveAccountScope(scopeKey: String, allowLegacyMigration: Boolean = false) {
        val cleanScope = normalizeScopeKey(scopeKey)
        synchronized(lock) {
            val legacyDisabled = backing.getBoolean(LEGACY_MIGRATION_DISABLED_KEY, false)
            val nextAllow = allowLegacyMigration && cleanScope.isNotEmpty() && !legacyDisabled
            if (activeScopeKey != cleanScope) {
                activeScopeKey = cleanScope
                _memoryKeys.clear()
            }
            this.allowLegacyMigration = nextAllow
        }
    }

    fun disableLegacyMigration() {
        synchronized(lock) {
            allowLegacyMigration = false
            backing.editStringsAndBooleans(booleans = mapOf(LEGACY_MIGRATION_DISABLED_KEY to true))
        }
    }

    fun currentAccountScope(): String = activeScopeKey

    constructor(context: Context) : this(
        backing = SharedPrefsBacking(
            context.applicationContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
        ),
        cipher = AndroidKeystoreTokenCipher(keyAlias = KEYSTORE_ALIAS),
        base64Encode = { Base64.encodeToString(it, Base64.NO_WRAP) },
        base64Decode = { Base64.decode(it, Base64.NO_WRAP) },
    )

    fun loadApiKey(profileId: String, policy: AiKeyStoragePolicy): String {
        synchronized(lock) {
            val (id, legacyId) = resolveScopedIdsLocked(profileId, isSpeech = false)
            return loadApiKeyLocked(id, legacyId, policy)
        }
    }

    fun saveApiKey(profileId: String, apiKey: String, policy: AiKeyStoragePolicy): Boolean {
        synchronized(lock) {
            val (id, legacyId) = resolveScopedIdsLocked(profileId, isSpeech = false)
            return saveApiKeyLocked(id, legacyId, apiKey, policy)
        }
    }

    fun migratePolicy(profileId: String, oldPolicy: AiKeyStoragePolicy, newPolicy: AiKeyStoragePolicy) {
        synchronized(lock) {
            val (id, legacyId) = resolveScopedIdsLocked(profileId, isSpeech = false)
            migratePolicyLocked(id, legacyId, oldPolicy, newPolicy)
        }
    }

    fun clearApiKey(profileId: String) {
        synchronized(lock) {
            val (id, legacyId) = resolveScopedIdsLocked(profileId, isSpeech = false)
            clearApiKeyLocked(id, legacyId)
        }
    }

    fun copyKey(fromProfileId: String, toProfileId: String, targetPolicy: AiKeyStoragePolicy): Boolean {
        synchronized(lock) {
            val (fromId, fromLegacyId) = resolveScopedIdsLocked(fromProfileId, isSpeech = false)
            val (toId, toLegacyId) = resolveScopedIdsLocked(toProfileId, isSpeech = false)
            val sourceKey = readKeyWithoutSideEffectsLocked(fromId, fromLegacyId)
            if (sourceKey.isEmpty()) return false
            return saveApiKeyLocked(toId, toLegacyId, sourceKey, targetPolicy)
        }
    }

    fun clearMemorySecrets() {
        synchronized(lock) {
            _memoryKeys.clear()
        }
    }

    fun hasApiKey(profileId: String, policy: AiKeyStoragePolicy): Boolean {
        synchronized(lock) {
            val (id, legacyId) = resolveScopedIdsLocked(profileId, isSpeech = false)
            return hasApiKeyLocked(id, legacyId, policy)
        }
    }

    fun isPersistedOnDisk(profileId: String): Boolean {
        synchronized(lock) {
            val (id, legacyId) = resolveScopedIdsLocked(profileId, isSpeech = false)
            return isPersistedOnDiskLocked(id, legacyId)
        }
    }

    fun saveSpeechKey(speechProfileId: String, key: String, policy: AiKeyStoragePolicy): Boolean {
        val clean = key.trim()
        synchronized(lock) {
            val (storageId, legacyId) = resolveScopedIdsLocked(speechProfileId, isSpeech = true)
            if (clean.isEmpty()) {
                return clearApiKeyLocked(storageId, legacyId)
            }
            return saveApiKeyLocked(storageId, legacyId, clean, policy)
        }
    }

    @JvmOverloads
    fun readSpeechKey(
        speechProfileId: String,
        policy: AiKeyStoragePolicy = AiKeyStoragePolicy.EncryptedStore,
    ): String {
        synchronized(lock) {
            val (storageId, legacyId) = resolveScopedIdsLocked(speechProfileId, isSpeech = true)
            return loadApiKeyLocked(storageId, legacyId, policy)
        }
    }

    fun clearSpeechKey(speechProfileId: String) {
        synchronized(lock) {
            val (storageId, legacyId) = resolveScopedIdsLocked(speechProfileId, isSpeech = true)
            clearApiKeyLocked(storageId, legacyId)
        }
    }

    @JvmOverloads
    fun hasSpeechKey(
        speechProfileId: String,
        policy: AiKeyStoragePolicy = AiKeyStoragePolicy.EncryptedStore,
    ): Boolean {
        synchronized(lock) {
            val (storageId, legacyId) = resolveScopedIdsLocked(speechProfileId, isSpeech = true)
            return hasApiKeyLocked(storageId, legacyId, policy)
        }
    }

    fun copySpeechKey(
        fromProfileId: String,
        toProfileId: String,
        targetPolicy: AiKeyStoragePolicy,
    ): Boolean {
        synchronized(lock) {
            val (fromStorageId, fromLegacyId) = resolveScopedIdsLocked(fromProfileId, isSpeech = true)
            val (toStorageId, toLegacyId) = resolveScopedIdsLocked(toProfileId, isSpeech = true)
            val sourceKey = readKeyWithoutSideEffectsLocked(fromStorageId, fromLegacyId)
            if (sourceKey.isEmpty()) return false
            return saveApiKeyLocked(toStorageId, toLegacyId, sourceKey, targetPolicy)
        }
    }

    fun migrateSpeechPolicy(
        speechProfileId: String,
        oldPolicy: AiKeyStoragePolicy,
        newPolicy: AiKeyStoragePolicy,
    ) {
        synchronized(lock) {
            val (storageId, legacyId) = resolveScopedIdsLocked(speechProfileId, isSpeech = true)
            migratePolicyLocked(storageId, legacyId, oldPolicy, newPolicy)
        }
    }

    fun isSpeechPersistedOnDisk(speechProfileId: String): Boolean {
        synchronized(lock) {
            val (storageId, legacyId) = resolveScopedIdsLocked(speechProfileId, isSpeech = true)
            return isPersistedOnDiskLocked(storageId, legacyId)
        }
    }

    private fun resolveScopedIdsLocked(rawId: String, isSpeech: Boolean): Pair<String, String?> {
        val scope = activeScopeKey
        if (scope.isEmpty()) {
            val base = if (isSpeech) {
                speechStorageId(normalizeSpeechProfileId(rawId))
            } else {
                normalizeProfileId(rawId)
            }
            return base to null
        }
        val prefix = "${scope}_"
        val stripped = if (rawId.startsWith(prefix)) rawId.substring(prefix.length) else rawId
        return if (isSpeech) {
            val normSpeech = normalizeSpeechProfileId(stripped)
            speechStorageId("${scope}_$normSpeech") to speechStorageId(normSpeech)
        } else {
            val normProfile = normalizeProfileId(stripped)
            "${scope}_$normProfile" to normProfile
        }
    }

    private fun isPersistedOnDiskLocked(id: String, legacyId: String?): Boolean {
        if (backing.getString(prefKey(id), "").isNotEmpty()) return true
        return allowLegacyMigration && legacyId != null && backing.getString(prefKey(legacyId), "").isNotEmpty()
    }

    private fun saveApiKeyLocked(
        id: String,
        legacyId: String?,
        apiKey: String,
        policy: AiKeyStoragePolicy,
    ): Boolean {
        val clean = apiKey.trim()
        if (clean.isEmpty()) {
            return clearApiKeyLocked(id, legacyId)
        }
        if (policy == AiKeyStoragePolicy.MemoryOnly) {
            _memoryKeys[id] = clean
            return removeDiskKeyIfPresentLocked(id, legacyId)
        }
        val sealed = sealRecord(id, clean) ?: return false
        val persisted = backing.editStringsAndBooleans(
            strings = mapOf(prefKey(id) to sealed),
            removeKeys = legacyRemoveKeysLocked(id, legacyId),
        )
        if (persisted) {
            _memoryKeys[id] = clean
        }
        return persisted
    }

    private fun migratePolicyLocked(
        id: String,
        legacyId: String?,
        oldPolicy: AiKeyStoragePolicy,
        newPolicy: AiKeyStoragePolicy,
    ) {
        val current = loadApiKeyLocked(id, legacyId, oldPolicy)
        if (newPolicy == AiKeyStoragePolicy.MemoryOnly) {
            removeDiskKeyIfPresentLocked(id, legacyId)
            if (current.isNotEmpty()) {
                _memoryKeys[id] = current
            } else {
                _memoryKeys.remove(id)
            }
            return
        }
        if (current.isEmpty()) return
        val sealed = sealRecord(id, current) ?: return
        if (backing.editStringsAndBooleans(
                strings = mapOf(prefKey(id) to sealed),
                removeKeys = legacyRemoveKeysLocked(id, legacyId),
            )
        ) {
            _memoryKeys[id] = current
        }
    }

    private fun hasApiKeyLocked(id: String, legacyId: String?, policy: AiKeyStoragePolicy): Boolean {
        if (_memoryKeys[id]?.isNotEmpty() == true) return true
        if (policy == AiKeyStoragePolicy.MemoryOnly) return false
        return isPersistedOnDiskLocked(id, legacyId)
    }

    private fun readKeyWithoutSideEffectsLocked(id: String, legacyId: String?): String {
        _memoryKeys[id]?.takeIf { it.isNotEmpty() }?.let { return it }
        val encoded = backing.getString(prefKey(id), "")
        if (encoded.isNotEmpty()) {
            val decrypted = decryptRecord(id, encoded)
            if (decrypted != null) {
                _memoryKeys[id] = decrypted
                return decrypted
            }
        }
        if (legacyId != null && allowLegacyMigration) {
            val legacyEncoded = backing.getString(prefKey(legacyId), "")
            if (legacyEncoded.isNotEmpty()) {
                val legacyDecrypted = decryptRecord(legacyId, legacyEncoded)
                if (legacyDecrypted != null) {
                    _memoryKeys[id] = legacyDecrypted
                    return legacyDecrypted
                }
            }
        }
        return ""
    }

    private fun speechStorageId(normalizedSpeechId: String): String =
        "$SPEECH_KEY_PREFIX$normalizedSpeechId"

    private fun loadApiKeyLocked(id: String, legacyId: String?, policy: AiKeyStoragePolicy): String {
        if (policy == AiKeyStoragePolicy.MemoryOnly) {
            removeDiskKeyIfPresentLocked(id)
            return _memoryKeys[id].orEmpty()
        }
        _memoryKeys[id]?.takeIf { it.isNotEmpty() }?.let { return it }
        val encoded = backing.getString(prefKey(id), "")
        if (encoded.isNotEmpty()) {
            val decrypted = decryptRecord(id, encoded)
            if (decrypted != null) {
                _memoryKeys[id] = decrypted
                return decrypted
            }
            backing.editStringsAndBooleans(removeKeys = listOf(prefKey(id)))
        }
        if (legacyId != null && allowLegacyMigration) {
            val legacyKey = prefKey(legacyId)
            val legacyEncoded = backing.getString(legacyKey, "")
            if (legacyEncoded.isNotEmpty()) {
                val legacyDecrypted = decryptRecord(legacyId, legacyEncoded)
                if (legacyDecrypted != null) {
                    val sealed = sealRecord(id, legacyDecrypted)
                    if (sealed != null && legacyKey != prefKey(id)) {
                        backing.editStringsAndBooleans(
                            strings = mapOf(prefKey(id) to sealed),
                            removeKeys = listOf(legacyKey),
                        )
                    }
                    _memoryKeys[id] = legacyDecrypted
                    return legacyDecrypted
                }
            }
        }
        return ""
    }

    private fun clearApiKeyLocked(id: String, legacyId: String? = null): Boolean {
        _memoryKeys.remove(id)
        return removeDiskKeyIfPresentLocked(id, legacyId)
    }

    private fun legacyRemoveKeysLocked(id: String, legacyId: String?): List<String> {
        if (legacyId == null) return emptyList()
        val key = prefKey(id)
        val legacyKey = prefKey(legacyId)
        return if (legacyKey != key && backing.getString(legacyKey, "").isNotEmpty()) {
            listOf(legacyKey)
        } else {
            emptyList()
        }
    }

    private fun removeDiskKeyIfPresentLocked(id: String, legacyId: String? = null): Boolean {
        val key = prefKey(id)
        val keysToRemove = buildList(2) {
            if (backing.getString(key, "").isNotEmpty()) add(key)
            if (legacyId != null) {
                val legacyKey = prefKey(legacyId)
                if (legacyKey != key && backing.getString(legacyKey, "").isNotEmpty()) {
                    add(legacyKey)
                }
            }
        }
        if (keysToRemove.isEmpty()) return true
        return backing.editStringsAndBooleans(removeKeys = keysToRemove)
    }

    private fun sealRecord(normalizedId: String, apiKey: String): String? =
        runCatchingLogged(LOG_TAG, "sealRecord") {
            val payload = JSONObject()
                .put("version", RECORD_VERSION)
                .put("profileId", normalizedId)
                .put("apiKey", apiKey)
                .toString()
            base64Encode(cipher.encrypt(payload.toByteArray(StandardCharsets.UTF_8)))
        }.getOrNull()

    private fun decryptRecord(expectedId: String, encoded: String): String? =
        runCatchingLogged(LOG_TAG, "decryptRecord") {
            val plain = String(cipher.decrypt(base64Decode(encoded)), StandardCharsets.UTF_8)
            val obj = JSONObject(plain)
            val storedId = if (obj.isNull("profileId")) "" else obj.optString("profileId", "")
            if (storedId != expectedId) return@runCatchingLogged null
            val key = if (obj.isNull("apiKey")) "" else obj.optString("apiKey", "").trim()
            key.ifEmpty { null }
        }.getOrNull()

    private fun prefKey(normalizedId: String): String = "$KEY_PREFIX$normalizedId"

    companion object {
        private const val LOG_TAG = "AiSecretStore"
        private const val PREFS_NAME = "cohavora_ai_agent_secrets"
        private const val KEYSTORE_ALIAS = "cohavora_ai_agent_secret_key"
        private const val KEY_PREFIX = "ai_secret_v1_"
        private const val SPEECH_KEY_PREFIX = "speech__"
        private const val LEGACY_MIGRATION_DISABLED_KEY = "ai_secret_legacy_migration_disabled_v1"
        private const val RECORD_VERSION = 1
        private const val MAX_PROFILE_ID_LENGTH = 64

        fun createWithCipherForTest(
            context: Context,
            cipher: TokenCipher,
            base64Encode: (ByteArray) -> String,
            base64Decode: (String) -> ByteArray,
        ): AiSecretStore = AiSecretStore(
            backing = SharedPrefsBacking(
                context.applicationContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
            ),
            cipher = cipher,
            base64Encode = base64Encode,
            base64Decode = base64Decode,
        )

        fun normalizeProfileId(raw: String): String =
            normalizeId(raw, fallback = AiAgentProfile.DEFAULT_PROFILE_ID)

        fun normalizeSpeechProfileId(raw: String): String =
            normalizeId(raw, fallback = AiSpeechProfile.DEFAULT_SPEECH_PROFILE_ID)

        private fun normalizeScopeKey(raw: String): String {
            val clean = buildString(raw.length.coerceAtMost(MAX_PROFILE_ID_LENGTH)) {
                for (ch in raw) {
                    if (ch in 'A'..'Z' || ch in 'a'..'z' || ch in '0'..'9' || ch == '_' || ch == '-') {
                        append(ch)
                        if (length >= MAX_PROFILE_ID_LENGTH) break
                    }
                }
            }
            return clean
        }

        private fun normalizeId(raw: String, fallback: String): String {
            val clean = buildString(raw.length.coerceAtMost(MAX_PROFILE_ID_LENGTH)) {
                for (ch in raw) {
                    if (ch in 'A'..'Z' || ch in 'a'..'z' || ch in '0'..'9' || ch == '_' || ch == '-') {
                        append(ch)
                        if (length >= MAX_PROFILE_ID_LENGTH) break
                    }
                }
            }
            return clean.ifEmpty { fallback }
        }
    }
}
