// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.storage

import android.content.Context
import android.util.Base64
import com.cohavora.core.model.AiAgentProfile
import com.cohavora.core.model.AiKeyStoragePolicy
import com.cohavora.core.model.AiSpeechProfile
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

    constructor(context: Context) : this(
        backing = SharedPrefsBacking(
            context.applicationContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
        ),
        cipher = AndroidKeystoreTokenCipher(keyAlias = KEYSTORE_ALIAS),
        base64Encode = { Base64.encodeToString(it, Base64.NO_WRAP) },
        base64Decode = { Base64.decode(it, Base64.NO_WRAP) },
    )

    fun loadApiKey(profileId: String, policy: AiKeyStoragePolicy): String {
        val id = normalizeProfileId(profileId)
        synchronized(lock) {
            return loadApiKeyLocked(id, policy)
        }
    }

    fun saveApiKey(profileId: String, apiKey: String, policy: AiKeyStoragePolicy): Boolean {
        val id = normalizeProfileId(profileId)
        synchronized(lock) {
            return saveApiKeyLocked(id, apiKey, policy)
        }
    }

    fun migratePolicy(profileId: String, oldPolicy: AiKeyStoragePolicy, newPolicy: AiKeyStoragePolicy) {
        val id = normalizeProfileId(profileId)
        synchronized(lock) {
            migratePolicyLocked(id, oldPolicy, newPolicy)
        }
    }

    fun clearApiKey(profileId: String) {
        val id = normalizeProfileId(profileId)
        synchronized(lock) {
            clearApiKeyLocked(id)
        }
    }

    fun copyKey(fromProfileId: String, toProfileId: String, targetPolicy: AiKeyStoragePolicy): Boolean {
        val fromId = normalizeProfileId(fromProfileId)
        val toId = normalizeProfileId(toProfileId)
        synchronized(lock) {
            val sourceKey = readKeyWithoutSideEffectsLocked(fromId)
            if (sourceKey.isEmpty()) return false
            return saveApiKeyLocked(toId, sourceKey, targetPolicy)
        }
    }

    fun clearMemorySecrets() {
        synchronized(lock) {
            _memoryKeys.clear()
        }
    }

    fun hasApiKey(profileId: String, policy: AiKeyStoragePolicy): Boolean {
        val id = normalizeProfileId(profileId)
        synchronized(lock) {
            return hasApiKeyLocked(id, policy)
        }
    }

    fun isPersistedOnDisk(profileId: String): Boolean {
        val id = normalizeProfileId(profileId)
        synchronized(lock) {
            return backing.getString(prefKey(id), "").isNotEmpty()
        }
    }

    fun saveSpeechKey(speechProfileId: String, key: String, policy: AiKeyStoragePolicy): Boolean {
        val norm = normalizeSpeechProfileId(speechProfileId)
        val storageId = speechStorageId(norm)
        val clean = key.trim()
        synchronized(lock) {
            if (clean.isEmpty()) {
                val cleared = clearApiKeyLocked(storageId)
                clearLegacySpeechFallbacksLocked(norm)
                return cleared
            }
            return saveApiKeyLocked(storageId, clean, policy)
        }
    }

    @JvmOverloads
    fun readSpeechKey(
        speechProfileId: String,
        policy: AiKeyStoragePolicy = AiKeyStoragePolicy.EncryptedStore,
    ): String {
        val norm = normalizeSpeechProfileId(speechProfileId)
        val storageId = speechStorageId(norm)
        synchronized(lock) {
            val direct = loadApiKeyLocked(storageId, policy)
            if (direct.isNotEmpty()) return direct
            for (legacyId in legacySpeechFallbackKeys(norm)) {
                val legacyVal = if (policy == AiKeyStoragePolicy.MemoryOnly) {
                    _memoryKeys[legacyId].orEmpty()
                } else {
                    readKeyWithoutSideEffectsLocked(legacyId)
                }
                if (legacyVal.isNotEmpty()) return legacyVal
            }
            return ""
        }
    }

    fun clearSpeechKey(speechProfileId: String) {
        val norm = normalizeSpeechProfileId(speechProfileId)
        val storageId = speechStorageId(norm)
        synchronized(lock) {
            clearApiKeyLocked(storageId)
            clearLegacySpeechFallbacksLocked(norm)
        }
    }

    @JvmOverloads
    fun hasSpeechKey(
        speechProfileId: String,
        policy: AiKeyStoragePolicy = AiKeyStoragePolicy.EncryptedStore,
    ): Boolean {
        val norm = normalizeSpeechProfileId(speechProfileId)
        val storageId = speechStorageId(norm)
        synchronized(lock) {
            if (hasApiKeyLocked(storageId, policy)) return true
            return legacySpeechFallbackKeys(norm).any { hasApiKeyLocked(it, policy) }
        }
    }

    fun copySpeechKey(
        fromProfileId: String,
        toProfileId: String,
        targetPolicy: AiKeyStoragePolicy,
    ): Boolean {
        val fromNorm = normalizeSpeechProfileId(fromProfileId)
        val toNorm = normalizeSpeechProfileId(toProfileId)
        val toStorageId = speechStorageId(toNorm)
        synchronized(lock) {
            var sourceKey = readKeyWithoutSideEffectsLocked(speechStorageId(fromNorm))
            if (sourceKey.isEmpty()) {
                for (legacyId in legacySpeechFallbackKeys(fromNorm)) {
                    sourceKey = readKeyWithoutSideEffectsLocked(legacyId)
                    if (sourceKey.isNotEmpty()) break
                }
            }
            if (sourceKey.isEmpty()) return false
            return saveApiKeyLocked(toStorageId, sourceKey, targetPolicy)
        }
    }

    fun migrateSpeechPolicy(
        speechProfileId: String,
        oldPolicy: AiKeyStoragePolicy,
        newPolicy: AiKeyStoragePolicy,
    ) {
        val norm = normalizeSpeechProfileId(speechProfileId)
        val storageId = speechStorageId(norm)
        synchronized(lock) {
            migratePolicyLocked(storageId, oldPolicy, newPolicy)
        }
    }

    fun isSpeechPersistedOnDisk(speechProfileId: String): Boolean {
        val storageId = speechStorageId(normalizeSpeechProfileId(speechProfileId))
        synchronized(lock) {
            return backing.getString(prefKey(storageId), "").isNotEmpty()
        }
    }

    private fun saveApiKeyLocked(id: String, apiKey: String, policy: AiKeyStoragePolicy): Boolean {
        val clean = apiKey.trim()
        if (clean.isEmpty()) {
            return clearApiKeyLocked(id)
        }
        if (policy == AiKeyStoragePolicy.MemoryOnly) {
            _memoryKeys[id] = clean
            return removeDiskKeyIfPresentLocked(id)
        }
        val sealed = sealRecord(id, clean) ?: return false
        val persisted = backing.editStringsAndBooleans(strings = mapOf(prefKey(id) to sealed))
        if (persisted) {
            _memoryKeys[id] = clean
        }
        return persisted
    }

    private fun migratePolicyLocked(
        id: String,
        oldPolicy: AiKeyStoragePolicy,
        newPolicy: AiKeyStoragePolicy,
    ) {
        val current = loadApiKeyLocked(id, oldPolicy)
        if (newPolicy == AiKeyStoragePolicy.MemoryOnly) {
            removeDiskKeyIfPresentLocked(id)
            if (current.isNotEmpty()) {
                _memoryKeys[id] = current
            } else {
                _memoryKeys.remove(id)
            }
            return
        }
        if (current.isEmpty()) return
        val sealed = sealRecord(id, current) ?: return
        if (backing.editStringsAndBooleans(strings = mapOf(prefKey(id) to sealed))) {
            _memoryKeys[id] = current
        }
    }

    private fun hasApiKeyLocked(id: String, policy: AiKeyStoragePolicy): Boolean {
        if (_memoryKeys[id]?.isNotEmpty() == true) return true
        if (policy == AiKeyStoragePolicy.MemoryOnly) return false
        return backing.getString(prefKey(id), "").isNotEmpty()
    }

    private fun readKeyWithoutSideEffectsLocked(id: String): String {
        _memoryKeys[id]?.takeIf { it.isNotEmpty() }?.let { return it }
        val encoded = backing.getString(prefKey(id), "")
        if (encoded.isEmpty()) return ""
        val decrypted = decryptRecord(id, encoded)
        if (decrypted != null) {
            _memoryKeys[id] = decrypted
            return decrypted
        }
        return ""
    }

    private fun legacySpeechFallbackKeys(normalizedSpeechId: String): List<String> {
        if (normalizedSpeechId == AiSpeechProfile.DEFAULT_SPEECH_PROFILE_ID) {
            return listOf(LEGACY_VOICE_INPUT_KEY)
        }
        val suffix = "_${AiSpeechProfile.DEFAULT_SPEECH_PROFILE_ID}"
        if (normalizedSpeechId.endsWith(suffix)) {
            val scopePrefix = normalizedSpeechId.removeSuffix(suffix)
            if (scopePrefix.isNotEmpty()) {
                return listOf("${scopePrefix}__voice_stt", LEGACY_VOICE_INPUT_KEY)
            }
        }
        return emptyList()
    }

    private fun clearLegacySpeechFallbacksLocked(normalizedSpeechId: String) {
        for (legacyId in legacySpeechFallbackKeys(normalizedSpeechId)) {
            clearApiKeyLocked(legacyId)
        }
    }

    private fun speechStorageId(normalizedSpeechId: String): String =
        "$SPEECH_KEY_PREFIX$normalizedSpeechId"

    private fun loadApiKeyLocked(id: String, policy: AiKeyStoragePolicy): String {
        if (policy == AiKeyStoragePolicy.MemoryOnly) {
            removeDiskKeyIfPresentLocked(id)
            return _memoryKeys[id].orEmpty()
        }
        _memoryKeys[id]?.takeIf { it.isNotEmpty() }?.let { return it }
        val encoded = backing.getString(prefKey(id), "")
        if (encoded.isEmpty()) return ""
        val decrypted = decryptRecord(id, encoded)
        if (decrypted != null) {
            _memoryKeys[id] = decrypted
            return decrypted
        }
        backing.editStringsAndBooleans(removeKeys = listOf(prefKey(id)))
        return ""
    }

    private fun clearApiKeyLocked(id: String): Boolean {
        _memoryKeys.remove(id)
        return removeDiskKeyIfPresentLocked(id)
    }

    private fun removeDiskKeyIfPresentLocked(id: String): Boolean {
        val key = prefKey(id)
        if (backing.getString(key, "").isEmpty()) return true
        return backing.editStringsAndBooleans(removeKeys = listOf(key))
    }

    private fun sealRecord(normalizedId: String, apiKey: String): String? = runCatching {
        val payload = JSONObject()
            .put("version", RECORD_VERSION)
            .put("profileId", normalizedId)
            .put("apiKey", apiKey)
            .toString()
        base64Encode(cipher.encrypt(payload.toByteArray(StandardCharsets.UTF_8)))
    }.getOrNull()

    private fun decryptRecord(expectedId: String, encoded: String): String? = runCatching {
        val plain = String(cipher.decrypt(base64Decode(encoded)), StandardCharsets.UTF_8)
        val obj = JSONObject(plain)
        val storedId = if (obj.isNull("profileId")) "" else obj.optString("profileId", "")
        if (storedId != expectedId) return null
        val key = if (obj.isNull("apiKey")) "" else obj.optString("apiKey", "").trim()
        key.ifEmpty { null }
    }.getOrNull()

    private fun prefKey(normalizedId: String): String = "$KEY_PREFIX$normalizedId"

    companion object {
        private const val PREFS_NAME = "cohavora_ai_agent_secrets"
        private const val KEYSTORE_ALIAS = "cohavora_ai_agent_secret_key"
        private const val KEY_PREFIX = "ai_secret_v1_"
        private const val SPEECH_KEY_PREFIX = "speech__"
        private const val LEGACY_VOICE_INPUT_KEY = "voice_input"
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
