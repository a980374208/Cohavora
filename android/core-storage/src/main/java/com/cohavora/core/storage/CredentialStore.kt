// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.storage

import android.content.Context
import android.content.SharedPreferences
import android.os.Build
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyPermanentlyInvalidatedException
import android.security.keystore.KeyProperties
import android.util.Base64
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.AuthUserSession
import com.cohavora.kernel.AccountScopeNative
import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.runCatchingLogged
import java.nio.charset.StandardCharsets
import java.security.KeyPairGenerator
import java.security.KeyStore
import java.security.PrivateKey
import java.security.SecureRandom
import java.security.spec.MGF1ParameterSpec
import java.util.UUID
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec
import javax.crypto.spec.OAEPParameterSpec
import javax.crypto.spec.PSource
import javax.crypto.spec.SecretKeySpec
import org.json.JSONObject

data class SavedSessionMetadata(
    val accountEmail: String,
    val displayName: String,
    val userId: String = "",
    val serverUrl: String,
    val registrationUrl: String,
    val rememberAccount: Boolean,
    val autoLogin: Boolean,
    val allowInsecureHttp: Boolean = false
)

interface TokenCipher {
    fun encrypt(plaintext: ByteArray): ByteArray
    fun decrypt(blob: ByteArray): ByteArray
    fun encrypt(plaintext: ByteArray, associatedData: ByteArray?): ByteArray = encrypt(plaintext)
    fun decrypt(blob: ByteArray, associatedData: ByteArray?): ByteArray = decrypt(blob)
}

internal object AesGcmTokenBlobCodec {
    private const val TRANSFORMATION = "AES/GCM/NoPadding"
    const val BLOB_VERSION_V2_AAD: Byte = 0xA1.toByte()

    fun encrypt(key: SecretKey, plaintext: ByteArray, associatedData: ByteArray?): ByteArray {
        val cipher = Cipher.getInstance(TRANSFORMATION)
        cipher.init(Cipher.ENCRYPT_MODE, key)
        if (associatedData != null && associatedData.isNotEmpty()) {
            cipher.updateAAD(associatedData)
        }
        val iv = cipher.iv
        val encrypted = cipher.doFinal(plaintext)
        return if (associatedData != null && associatedData.isNotEmpty()) {
            ByteArray(2 + iv.size + encrypted.size).apply {
                this[0] = BLOB_VERSION_V2_AAD
                this[1] = iv.size.toByte()
                System.arraycopy(iv, 0, this, 2, iv.size)
                System.arraycopy(encrypted, 0, this, 2 + iv.size, encrypted.size)
            }
        } else {
            ByteArray(1 + iv.size + encrypted.size).apply {
                this[0] = iv.size.toByte()
                System.arraycopy(iv, 0, this, 1, iv.size)
                System.arraycopy(encrypted, 0, this, 1 + iv.size, encrypted.size)
            }
        }
    }

    fun decrypt(key: SecretKey, blob: ByteArray, associatedData: ByteArray?): ByteArray {
        require(blob.size > 13) { "Ciphertext too short" }
        val isV2Aad = blob[0] == BLOB_VERSION_V2_AAD
        val ivLen: Int
        val ivStart: Int
        if (isV2Aad) {
            require(blob.size > 14) { "Ciphertext v2 too short" }
            ivLen = blob[1].toInt() and 0xFF
            ivStart = 2
        } else {
            ivLen = blob[0].toInt() and 0xFF
            ivStart = 1
        }
        require(ivLen in 12..16 && blob.size > ivStart + ivLen) { "Invalid IV length" }
        val iv = blob.copyOfRange(ivStart, ivStart + ivLen)
        val encrypted = blob.copyOfRange(ivStart + ivLen, blob.size)
        val cipher = Cipher.getInstance(TRANSFORMATION)
        cipher.init(Cipher.DECRYPT_MODE, key, GCMParameterSpec(128, iv))
        if (isV2Aad && associatedData != null && associatedData.isNotEmpty()) {
            cipher.updateAAD(associatedData)
        }
        return cipher.doFinal(encrypted)
    }
}

interface KeyValueBacking {
    fun getString(key: String, default: String): String
    fun getBoolean(key: String, default: Boolean): Boolean
    fun editStringsAndBooleans(
        strings: Map<String, String?> = emptyMap(),
        booleans: Map<String, Boolean> = emptyMap(),
        removeKeys: List<String> = emptyList()
    ): Boolean
}

internal class SharedPrefsBacking(private val prefs: SharedPreferences) : KeyValueBacking {
    override fun getString(key: String, default: String): String = prefs.getString(key, default) ?: default
    override fun getBoolean(key: String, default: Boolean): Boolean = prefs.getBoolean(key, default)
    override fun editStringsAndBooleans(
        strings: Map<String, String?>,
        booleans: Map<String, Boolean>,
        removeKeys: List<String>
    ): Boolean =
        prefs.edit().apply {
            strings.forEach { (k, v) -> if (v == null) remove(k) else putString(k, v) }
            booleans.forEach { (k, v) -> putBoolean(k, v) }
            removeKeys.forEach { remove(it) }
        }.commit()
}

/**
 * AndroidKeyStore AES-256-GCM credential cipher (12-byte random IV + 128-bit authentication tag).
 */
class AndroidKeystoreTokenCipher(
    private val keyAlias: String = DEFAULT_KEY_ALIAS
) : TokenCipher {

    override fun encrypt(plaintext: ByteArray): ByteArray = encrypt(plaintext, null)

    override fun encrypt(plaintext: ByteArray, associatedData: ByteArray?): ByteArray =
        AesGcmTokenBlobCodec.encrypt(getOrCreateSecretKey(), plaintext, associatedData)

    override fun decrypt(blob: ByteArray): ByteArray = decrypt(blob, null)

    override fun decrypt(blob: ByteArray, associatedData: ByteArray?): ByteArray =
        AesGcmTokenBlobCodec.decrypt(getOrCreateSecretKey(), blob, associatedData)

    private fun getOrCreateSecretKey(): SecretKey {
        val ks = KeyStore.getInstance(ANDROID_KEYSTORE).apply { load(null) }
        (ks.getKey(keyAlias, null) as? SecretKey)?.let { return it }
        val keyGen = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, ANDROID_KEYSTORE)
        keyGen.init(
            KeyGenParameterSpec.Builder(
                keyAlias,
                KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT
            )
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256)
                .build()
        )
        return keyGen.generateKey()
    }

    private companion object {
        const val ANDROID_KEYSTORE = "AndroidKeyStore"
        const val DEFAULT_KEY_ALIAS = "cohavora_session_token_key"
        const val TRANSFORMATION = "AES/GCM/NoPadding"
    }
}

enum class BiometricProtectionMode {
    NONE,
    STRONG_CRYPTO,
    WEAK_GATE
}

class BiometricKeyPermanentlyInvalidatedException(
    message: String = "Biometric key permanently invalidated",
    cause: Throwable? = null
) : RuntimeException(message, cause)

interface BiometricEnvelopeCipher {
    fun ensureKeyPairExists()
    fun recreateKeyPair()
    fun sealWithPublicKey(plaintext: ByteArray): ByteArray
    fun initDecryptCipher(wrappedBlob: ByteArray): Cipher
    fun decryptWithAuthedCipher(authedCipher: Cipher, wrappedBlob: ByteArray): ByteArray
    fun deleteKey()
}

sealed class BiometricEnrollPrepareResult {
    data class StrongCipherReady(val cipher: Cipher, val pendingEnvelope: ByteArray) : BiometricEnrollPrepareResult()
    data object Unavailable : BiometricEnrollPrepareResult()
}

sealed class BiometricUnlockPrepareResult {
    data class StrongCipherReady(val cipher: Cipher) : BiometricUnlockPrepareResult()
    data object WeakGateReady : BiometricUnlockPrepareResult()
    data object KeyPermanentlyInvalidated : BiometricUnlockPrepareResult()
    data object UnavailableOrCorrupt : BiometricUnlockPrepareResult()
}

sealed class BiometricRestoreResult {
    data class Success(val session: AuthUserSession) : BiometricRestoreResult()
    data object KeyPermanentlyInvalidated : BiometricRestoreResult()
    data object InvalidOrMismatch : BiometricRestoreResult()
}

class AndroidKeystoreBiometricEnvelopeCipher(
    private val keyAlias: String = DEFAULT_BIOMETRIC_KEY_ALIAS
) : BiometricEnvelopeCipher {

    override fun ensureKeyPairExists() {
        val ks = KeyStore.getInstance(ANDROID_KEYSTORE).apply { load(null) }
        if (ks.containsAlias(keyAlias) && ks.getCertificate(keyAlias) != null) {
            return
        }
        generateKeyPair()
    }

    override fun recreateKeyPair() {
        deleteKey()
        generateKeyPair()
    }

    private fun generateKeyPair() {
        val kpg = KeyPairGenerator.getInstance(KeyProperties.KEY_ALGORITHM_RSA, ANDROID_KEYSTORE)
        val builder = KeyGenParameterSpec.Builder(
            keyAlias,
            KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT
        )
            .setKeySize(2048)
            .setDigests(KeyProperties.DIGEST_SHA256, KeyProperties.DIGEST_SHA1)
            .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_RSA_OAEP)
            .setUserAuthenticationRequired(true)
            .setInvalidatedByBiometricEnrollment(true)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            builder.setUserAuthenticationParameters(0, KeyProperties.AUTH_BIOMETRIC_STRONG)
        } else {
            @Suppress("DEPRECATION")
            builder.setUserAuthenticationValidityDurationSeconds(-1)
        }
        kpg.initialize(builder.build())
        kpg.generateKeyPair()
    }

    override fun sealWithPublicKey(plaintext: ByteArray): ByteArray {
        val ks = KeyStore.getInstance(ANDROID_KEYSTORE).apply { load(null) }
        val publicKey = ks.getCertificate(keyAlias)?.publicKey
            ?: throw IllegalStateException("Biometric public key missing")
        val dek = ByteArray(32).also { SecureRandom().nextBytes(it) }
        try {
            val aesCipher = Cipher.getInstance(AES_TRANSFORMATION)
            aesCipher.init(Cipher.ENCRYPT_MODE, SecretKeySpec(dek, "AES"))
            val iv = aesCipher.iv
            val ct = aesCipher.doFinal(plaintext)

            val rsaCipher = Cipher.getInstance(RSA_TRANSFORMATION)
            rsaCipher.init(Cipher.ENCRYPT_MODE, publicKey, OAEP_SPEC)
            val wrappedDek = rsaCipher.doFinal(dek)

            require(wrappedDek.size in 1..65535 && iv.size in 12..16) { "Invalid envelope sizes" }
            return ByteArray(1 + 2 + wrappedDek.size + 1 + iv.size + ct.size).apply {
                var pos = 0
                this[pos++] = ENVELOPE_VERSION
                this[pos++] = ((wrappedDek.size ushr 8) and 0xFF).toByte()
                this[pos++] = (wrappedDek.size and 0xFF).toByte()
                System.arraycopy(wrappedDek, 0, this, pos, wrappedDek.size)
                pos += wrappedDek.size
                this[pos++] = iv.size.toByte()
                System.arraycopy(iv, 0, this, pos, iv.size)
                pos += iv.size
                System.arraycopy(ct, 0, this, pos, ct.size)
            }
        } finally {
            dek.fill(0)
        }
    }

    override fun initDecryptCipher(wrappedBlob: ByteArray): Cipher {
        parseEnvelope(wrappedBlob)
        val ks = KeyStore.getInstance(ANDROID_KEYSTORE).apply { load(null) }
        val privateKey = try {
            ks.getKey(keyAlias, null) as? PrivateKey
        } catch (e: KeyPermanentlyInvalidatedException) {
            throw BiometricKeyPermanentlyInvalidatedException(e.message ?: "Biometric key invalidated", e)
        } ?: throw IllegalStateException("Biometric private key missing")
        val rsaCipher = Cipher.getInstance(RSA_TRANSFORMATION)
        try {
            rsaCipher.init(Cipher.DECRYPT_MODE, privateKey, OAEP_SPEC)
        } catch (e: KeyPermanentlyInvalidatedException) {
            throw BiometricKeyPermanentlyInvalidatedException(e.message ?: "Biometric key invalidated", e)
        }
        return rsaCipher
    }

    override fun decryptWithAuthedCipher(authedCipher: Cipher, wrappedBlob: ByteArray): ByteArray {
        val (wrappedDek, iv, ct) = parseEnvelope(wrappedBlob)
        val dek = try {
            authedCipher.doFinal(wrappedDek)
        } catch (e: KeyPermanentlyInvalidatedException) {
            throw BiometricKeyPermanentlyInvalidatedException(e.message ?: "Biometric key invalidated", e)
        }
        try {
            val aesCipher = Cipher.getInstance(AES_TRANSFORMATION)
            aesCipher.init(Cipher.DECRYPT_MODE, SecretKeySpec(dek, "AES"), GCMParameterSpec(128, iv))
            return aesCipher.doFinal(ct)
        } finally {
            dek.fill(0)
        }
    }

    override fun deleteKey() {
        runCatchingLogged(LOG_TAG, "deleteBiometricKey") {
            val ks = KeyStore.getInstance(ANDROID_KEYSTORE).apply { load(null) }
            if (ks.containsAlias(keyAlias)) {
                ks.deleteEntry(keyAlias)
            }
        }
    }

    private data class EnvelopeParts(
        val wrappedDek: ByteArray,
        val iv: ByteArray,
        val ct: ByteArray
    )

    private fun parseEnvelope(blob: ByteArray): EnvelopeParts {
        require(blob.size > 6) { "Envelope too short" }
        var pos = 0
        require(blob[pos++] == ENVELOPE_VERSION) { "Unsupported envelope version" }
        val dekLen = ((blob[pos++].toInt() and 0xFF) shl 8) or (blob[pos++].toInt() and 0xFF)
        require(dekLen > 0 && pos + dekLen + 1 < blob.size) { "Invalid wrapped DEK length" }
        val wrappedDek = blob.copyOfRange(pos, pos + dekLen)
        pos += dekLen
        val ivLen = blob[pos++].toInt() and 0xFF
        require(ivLen in 12..16 && pos + ivLen < blob.size) { "Invalid IV length" }
        val iv = blob.copyOfRange(pos, pos + ivLen)
        pos += ivLen
        val ct = blob.copyOfRange(pos, blob.size)
        return EnvelopeParts(wrappedDek, iv, ct)
    }

    private companion object {
        const val LOG_TAG = "CredentialStore"
        const val ANDROID_KEYSTORE = "AndroidKeyStore"
        const val DEFAULT_BIOMETRIC_KEY_ALIAS = "cohavora_biometric_envelope_key_v1"
        const val RSA_TRANSFORMATION = "RSA/ECB/OAEPWithSHA-256AndMGF1Padding"
        const val AES_TRANSFORMATION = "AES/GCM/NoPadding"
        const val ENVELOPE_VERSION: Byte = 1
        val OAEP_SPEC = OAEPParameterSpec(
            "SHA-256",
            "MGF1",
            MGF1ParameterSpec.SHA1,
            PSource.PSpecified.DEFAULT
        )
    }
}

/**
 * Credentials and session restoration store:
 * - Stores JWT tokens encrypted with AndroidKeyStore AES-256-GCM or RSA-OAEP+AES-GCM biometric envelope;
 * - Passwords are never persisted to disk;
 * - Calls clearSessionToken() on logout or kicked session to wipe the encrypted ciphertext immediately.
 */
class CredentialStore internal constructor(
    private val backing: KeyValueBacking,
    private val cipher: TokenCipher,
    private val base64Encode: (ByteArray) -> String,
    private val base64Decode: (String) -> ByteArray,
    private val deriveScope: (String, String) -> String?,
    private val evaluateSavedSession: (Boolean, Boolean, Boolean, Boolean) -> Int,
    private val biometricCipher: BiometricEnvelopeCipher = AndroidKeystoreBiometricEnvelopeCipher()
) {
    private var restoreBlocked = false

    constructor(context: Context) : this(
        backing = SharedPrefsBacking(
            context.applicationContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
        ),
        cipher = AndroidKeystoreTokenCipher(),
        base64Encode = { Base64.encodeToString(it, Base64.NO_WRAP) },
        base64Decode = { Base64.decode(it, Base64.NO_WRAP) },
        deriveScope = ::accountScope,
        evaluateSavedSession = AccountScopeNative::evaluateSavedSession,
        biometricCipher = AndroidKeystoreBiometricEnvelopeCipher()
    )

    fun loadSavedMetadata(): SavedSessionMetadata = SavedSessionMetadata(
        accountEmail = backing.getString(KEY_ACCOUNT, "linchen@cohavora.io"),
        displayName = backing.getString(KEY_DISPLAY_NAME, AppStrings.get(S.storage_default_user_name)),
        userId = backing.getString(KEY_USER_ID, ""),
        serverUrl = backing.getString(KEY_SERVER_URL, DEFAULT_SERVER_URL),
        registrationUrl = backing.getString(KEY_REG_URL, DEFAULT_SERVER_URL),
        rememberAccount = backing.getBoolean(KEY_REMEMBER, true),
        autoLogin = backing.getBoolean(KEY_AUTO_LOGIN, true),
        allowInsecureHttp = backing.getBoolean(KEY_ALLOW_INSECURE, false)
    )

    @Synchronized
    fun getOrCreateDeviceId(): String {
        val existing = backing.getString(KEY_DEVICE_ID, "").trim()
        if (existing.isNotEmpty()) return existing
        val generated = UUID.randomUUID().toString()
        backing.editStringsAndBooleans(strings = mapOf(KEY_DEVICE_ID to generated))
        return generated
    }

    private fun readStoredTokenVersion(scope: String, sessionId: String): Long {
        if (sessionId.isBlank()) return 0L
        val storedScope = backing.getString(KEY_STORED_SCOPE, "")
        val storedSid = backing.getString(KEY_SESSION_ID, "")
        if (storedScope == scope && storedSid == sessionId) {
            backing.getString(KEY_TOKEN_VERSION, "").toLongOrNull()?.let { return it }
        }
        val scoped = backing.getString(KEY_SCOPED_SESSION, "")
        if (scoped.isEmpty()) return 0L
        val record = runCatchingLogged(LOG_TAG, "readStoredTokenVersion") {
            JSONObject(String(cipher.decrypt(base64Decode(scoped), slotAad(KEY_SCOPED_SESSION)), StandardCharsets.UTF_8))
        }.getOrNull() ?: return 0L
        if (record.optString("scope") != scope) return 0L
        if (record.optString("sessionId") != sessionId) return 0L
        return record.optLong("tokenVersion", 0L)
    }

    private fun buildSessionPayload(meta: SavedSessionMetadata, session: AuthUserSession, deviceId: String): ByteArray? {
        val scope = deriveScope(meta.serverUrl, meta.userId) ?: return null
        if (meta.accountEmail.isBlank() || session.token.isBlank()) return null
        return JSONObject()
            .put("version", 3)
            .put("scope", scope)
            .put("account", meta.accountEmail)
            .put("autoLogin", meta.autoLogin)
            .put("token", session.token)
            .put("refreshToken", session.refreshToken)
            .put("sessionId", session.sessionId)
            .put("deviceId", deviceId)
            .put("tokenVersion", session.tokenVersion)
            .put("accessIssuedAtMs", session.accessIssuedAtMs)
            .put("accessTokenExpiresAtMs", session.accessTokenExpiresAtMs)
            .put("refreshTokenExpiresAtMs", session.refreshTokenExpiresAtMs)
            .put("serverClockOffsetMs", session.serverClockOffsetMs)
            .toString()
            .toByteArray(StandardCharsets.UTF_8)
    }

    fun saveAuthenticatedSession(
        session: AuthUserSession,
        rememberAccount: Boolean,
        autoLogin: Boolean
    ) {
        val prevMeta = loadSavedMetadata()
        val prevScope = deriveScope(prevMeta.serverUrl, prevMeta.userId)
        val meta = SavedSessionMetadata(
            accountEmail = session.account,
            displayName = session.displayName,
            userId = session.userId,
            serverUrl = session.serverBaseUrl,
            registrationUrl = session.registrationBaseUrl,
            rememberAccount = rememberAccount,
            autoLogin = rememberAccount && autoLogin,
            allowInsecureHttp = session.allowInsecureHttp
        )
        val scope = deriveScope(meta.serverUrl, meta.userId)
        if (rememberAccount && scope != null && session.sessionId.isNotEmpty() && session.tokenVersion > 0L) {
            val storedVer = readStoredTokenVersion(scope, session.sessionId)
            if (storedVer > session.tokenVersion) {
                return
            }
        }
        val sameAccount = scope != null && prevScope == scope && prevMeta.accountEmail == meta.accountEmail
        val keepBiometric = rememberAccount && sameAccount && isBiometricProtected()
        val deviceId = getOrCreateDeviceId()

        if (!rememberAccount) {
            biometricCipher.deleteKey()
            restoreBlocked = !backing.editStringsAndBooleans(
                strings = mapOf(
                    KEY_ACCOUNT to meta.accountEmail,
                    KEY_DISPLAY_NAME to meta.displayName,
                    KEY_USER_ID to meta.userId,
                    KEY_SERVER_URL to meta.serverUrl,
                    KEY_REG_URL to meta.registrationUrl,
                    KEY_SCOPED_SESSION to null
                ),
                booleans = mapOf(
                    KEY_REMEMBER to false,
                    KEY_AUTO_LOGIN to false,
                    KEY_ALLOW_INSECURE to meta.allowInsecureHttp,
                    KEY_BIOMETRIC_PROTECTED to false,
                    KEY_LOCKED_BY_USER to false
                ),
                removeKeys = listOf(
                    KEY_ENCRYPTED_TOKEN,
                    KEY_LEGACY_SCOPED_SESSION_V2,
                    KEY_BIO_SCOPED_SESSION,
                    KEY_BIOMETRIC_MODE,
                    KEY_TOKEN_VERSION,
                    KEY_SESSION_ID,
                    KEY_STORED_SCOPE
                )
            )
            if (restoreBlocked) clearSessionToken()
            return
        }

        val payloadBytes = buildSessionPayload(meta, session, deviceId)
        if (keepBiometric && payloadBytes != null) {
            val mode = biometricMode()
            if (mode == BiometricProtectionMode.STRONG_CRYPTO) {
                val sealedBio = runCatchingLogged(LOG_TAG, "sealStrongBiometricSession") {
                    base64Encode(biometricCipher.sealWithPublicKey(payloadBytes))
                }.getOrNull()
                if (sealedBio != null) {
                    val ok = backing.editStringsAndBooleans(
                        strings = mapOf(
                            KEY_ACCOUNT to meta.accountEmail,
                            KEY_DISPLAY_NAME to meta.displayName,
                            KEY_USER_ID to meta.userId,
                            KEY_SERVER_URL to meta.serverUrl,
                            KEY_REG_URL to meta.registrationUrl,
                            KEY_BIO_SCOPED_SESSION to sealedBio,
                            KEY_BIOMETRIC_MODE to BiometricProtectionMode.STRONG_CRYPTO.name,
                            KEY_TOKEN_VERSION to session.tokenVersion.toString(),
                            KEY_SESSION_ID to session.sessionId,
                            KEY_STORED_SCOPE to (scope ?: "")
                        ),
                        booleans = mapOf(
                            KEY_REMEMBER to true,
                            KEY_AUTO_LOGIN to meta.autoLogin,
                            KEY_ALLOW_INSECURE to meta.allowInsecureHttp,
                            KEY_BIOMETRIC_PROTECTED to true,
                            KEY_LOCKED_BY_USER to false
                        ),
                        removeKeys = listOf(KEY_SCOPED_SESSION, KEY_LEGACY_SCOPED_SESSION_V2, KEY_ENCRYPTED_TOKEN)
                    )
                    restoreBlocked = !ok
                    if (restoreBlocked) clearSessionToken()
                    return
                }
                // Biometric key missing/corrupt during re-seal: fail closed and wipe sealed secrets
                biometricCipher.deleteKey()
                val ok = backing.editStringsAndBooleans(
                    strings = mapOf(
                        KEY_ACCOUNT to meta.accountEmail,
                        KEY_DISPLAY_NAME to meta.displayName,
                        KEY_USER_ID to meta.userId,
                        KEY_SERVER_URL to meta.serverUrl,
                        KEY_REG_URL to meta.registrationUrl,
                        KEY_BIOMETRIC_MODE to BiometricProtectionMode.NONE.name,
                        KEY_STORED_SCOPE to (scope ?: "")
                    ),
                    booleans = mapOf(
                        KEY_REMEMBER to meta.rememberAccount,
                        KEY_AUTO_LOGIN to meta.autoLogin,
                        KEY_ALLOW_INSECURE to meta.allowInsecureHttp,
                        KEY_BIOMETRIC_PROTECTED to false,
                        KEY_LOCKED_BY_USER to false
                    ),
                    removeKeys = listOf(
                        KEY_SCOPED_SESSION,
                        KEY_LEGACY_SCOPED_SESSION_V2,
                        KEY_BIO_SCOPED_SESSION,
                        KEY_ENCRYPTED_TOKEN,
                        KEY_TOKEN_VERSION,
                        KEY_SESSION_ID
                    )
                )
                restoreBlocked = true
                if (!ok) clearSessionToken()
                return
            } else if (mode == BiometricProtectionMode.WEAK_GATE) {
                val sealedWeak = runCatchingLogged(LOG_TAG, "sealWeakBiometricSession") {
                    base64Encode(cipher.encrypt(payloadBytes, slotAad(KEY_BIO_SCOPED_SESSION)))
                }.getOrNull()
                val ok = backing.editStringsAndBooleans(
                    strings = mapOf(
                        KEY_ACCOUNT to meta.accountEmail,
                        KEY_DISPLAY_NAME to meta.displayName,
                        KEY_USER_ID to meta.userId,
                        KEY_SERVER_URL to meta.serverUrl,
                        KEY_REG_URL to meta.registrationUrl,
                        KEY_BIO_SCOPED_SESSION to sealedWeak,
                        KEY_BIOMETRIC_MODE to BiometricProtectionMode.WEAK_GATE.name,
                        KEY_TOKEN_VERSION to session.tokenVersion.toString(),
                        KEY_SESSION_ID to session.sessionId,
                        KEY_STORED_SCOPE to (scope ?: "")
                    ),
                    booleans = mapOf(
                        KEY_REMEMBER to true,
                        KEY_AUTO_LOGIN to meta.autoLogin,
                        KEY_ALLOW_INSECURE to meta.allowInsecureHttp,
                        KEY_BIOMETRIC_PROTECTED to (sealedWeak != null),
                        KEY_LOCKED_BY_USER to false
                    ),
                    removeKeys = listOf(KEY_SCOPED_SESSION, KEY_LEGACY_SCOPED_SESSION_V2, KEY_ENCRYPTED_TOKEN)
                )
                restoreBlocked = !ok || sealedWeak == null
                if (restoreBlocked) clearSessionToken()
                return
            }
        }

        if (isBiometricProtected() || backing.getString(KEY_BIO_SCOPED_SESSION, "").isNotEmpty()) {
            biometricCipher.deleteKey()
        }
        val sealed = payloadBytes?.let { bytes ->
            runCatchingLogged(LOG_TAG, "sealSession") {
                base64Encode(cipher.encrypt(bytes, slotAad(KEY_SCOPED_SESSION)))
            }.getOrNull()
        }
        val ok = backing.editStringsAndBooleans(
            strings = mapOf(
                KEY_ACCOUNT to meta.accountEmail,
                KEY_DISPLAY_NAME to meta.displayName,
                KEY_USER_ID to meta.userId,
                KEY_SERVER_URL to meta.serverUrl,
                KEY_REG_URL to meta.registrationUrl,
                KEY_SCOPED_SESSION to sealed,
                KEY_BIOMETRIC_MODE to BiometricProtectionMode.NONE.name,
                KEY_TOKEN_VERSION to session.tokenVersion.toString(),
                KEY_SESSION_ID to session.sessionId,
                KEY_STORED_SCOPE to (scope ?: "")
            ),
            booleans = mapOf(
                KEY_REMEMBER to meta.rememberAccount,
                KEY_AUTO_LOGIN to meta.autoLogin,
                KEY_ALLOW_INSECURE to meta.allowInsecureHttp,
                KEY_BIOMETRIC_PROTECTED to false,
                KEY_LOCKED_BY_USER to false
            ),
            removeKeys = listOf(KEY_ENCRYPTED_TOKEN, KEY_LEGACY_SCOPED_SESSION_V2, KEY_BIO_SCOPED_SESSION)
        )
        restoreBlocked = !ok
        if (restoreBlocked) {
            clearSessionToken()
        }
    }

    fun hasSavedToken(): Boolean = !restoreBlocked && backing.getBoolean(KEY_REMEMBER, true) &&
        (backing.getString(KEY_SCOPED_SESSION, "").isNotEmpty() ||
            backing.getString(KEY_BIO_SCOPED_SESSION, "").isNotEmpty())

    fun isBiometricProtected(): Boolean =
        hasSavedToken() && backing.getBoolean(KEY_BIOMETRIC_PROTECTED, false)

    fun biometricMode(): BiometricProtectionMode {
        if (!isBiometricProtected()) return BiometricProtectionMode.NONE
        val raw = backing.getString(KEY_BIOMETRIC_MODE, "")
        return when (raw) {
            BiometricProtectionMode.STRONG_CRYPTO.name -> BiometricProtectionMode.STRONG_CRYPTO
            BiometricProtectionMode.WEAK_GATE.name -> BiometricProtectionMode.WEAK_GATE
            else -> if (backing.getString(KEY_BIO_SCOPED_SESSION, "").isNotEmpty()) {
                BiometricProtectionMode.STRONG_CRYPTO
            } else {
                BiometricProtectionMode.WEAK_GATE
            }
        }
    }

    fun setBiometricProtected(enabled: Boolean) {
        backing.editStringsAndBooleans(
            booleans = mapOf(KEY_BIOMETRIC_PROTECTED to (enabled && hasSavedToken()))
        )
    }

    fun isEnrollPromptDismissed(serverUrl: String, userId: String): Boolean {
        val scope = deriveScope(serverUrl, userId) ?: return false
        return backing.getBoolean(KEY_ENROLL_PROMPT_DISMISSED_PREFIX + scope, false)
    }

    fun setEnrollPromptDismissed(serverUrl: String, userId: String, dismissed: Boolean) {
        val scope = deriveScope(serverUrl, userId) ?: return
        backing.editStringsAndBooleans(
            booleans = mapOf(KEY_ENROLL_PROMPT_DISMISSED_PREFIX + scope to dismissed)
        )
    }

    fun isLockedByUser(): Boolean = backing.getBoolean(KEY_LOCKED_BY_USER, false)

    fun setLockedByUser(locked: Boolean) {
        backing.editStringsAndBooleans(
            booleans = mapOf(KEY_LOCKED_BY_USER to locked)
        )
    }

    fun prepareStrongBiometricEnrollment(
        session: AuthUserSession,
        rememberAccount: Boolean,
        autoLogin: Boolean
    ): BiometricEnrollPrepareResult {
        if (!rememberAccount || session.token.isBlank()) return BiometricEnrollPrepareResult.Unavailable
        val meta = SavedSessionMetadata(
            accountEmail = session.account,
            displayName = session.displayName,
            userId = session.userId,
            serverUrl = session.serverBaseUrl,
            registrationUrl = session.registrationBaseUrl,
            rememberAccount = true,
            autoLogin = autoLogin,
            allowInsecureHttp = session.allowInsecureHttp
        )
        val deviceId = getOrCreateDeviceId()
        val payloadBytes = buildSessionPayload(meta, session, deviceId) ?: return BiometricEnrollPrepareResult.Unavailable
        return try {
            biometricCipher.recreateKeyPair()
            val envelope = biometricCipher.sealWithPublicKey(payloadBytes)
            val decryptCipher = biometricCipher.initDecryptCipher(envelope)
            BiometricEnrollPrepareResult.StrongCipherReady(decryptCipher, envelope)
        } catch (t: Throwable) {
            CohavoraLog.w(LOG_TAG, "prepareStrongBiometricEnrollment", t)
            biometricCipher.deleteKey()
            BiometricEnrollPrepareResult.Unavailable
        }
    }

    fun commitStrongBiometricEnrollment(
        session: AuthUserSession,
        rememberAccount: Boolean,
        autoLogin: Boolean,
        pending: BiometricEnrollPrepareResult.StrongCipherReady,
        authedCipher: Cipher
    ): Boolean {
        if (!rememberAccount || session.token.isBlank()) return false
        val verified = runCatchingLogged(LOG_TAG, "verifyStrongBiometricCipher") {
            biometricCipher.decryptWithAuthedCipher(authedCipher, pending.pendingEnvelope)
        }.isSuccess
        if (!verified) {
            biometricCipher.deleteKey()
            return false
        }
        val meta = SavedSessionMetadata(
            accountEmail = session.account,
            displayName = session.displayName,
            userId = session.userId,
            serverUrl = session.serverBaseUrl,
            registrationUrl = session.registrationBaseUrl,
            rememberAccount = true,
            autoLogin = autoLogin,
            allowInsecureHttp = session.allowInsecureHttp
        )
        val scope = deriveScope(meta.serverUrl, meta.userId) ?: return false
        val deviceId = getOrCreateDeviceId()
        val payloadBytes = buildSessionPayload(meta, session, deviceId) ?: return false
        val sealedBio = runCatchingLogged(LOG_TAG, "commitStrongBiometricSession") {
            base64Encode(biometricCipher.sealWithPublicKey(payloadBytes))
        }.getOrNull() ?: run {
            biometricCipher.deleteKey()
            return false
        }
        val ok = backing.editStringsAndBooleans(
            strings = mapOf(
                KEY_ACCOUNT to meta.accountEmail,
                KEY_DISPLAY_NAME to meta.displayName,
                KEY_USER_ID to meta.userId,
                KEY_SERVER_URL to meta.serverUrl,
                KEY_REG_URL to meta.registrationUrl,
                KEY_BIO_SCOPED_SESSION to sealedBio,
                KEY_BIOMETRIC_MODE to BiometricProtectionMode.STRONG_CRYPTO.name,
                KEY_TOKEN_VERSION to session.tokenVersion.toString(),
                KEY_SESSION_ID to session.sessionId,
                KEY_STORED_SCOPE to scope
            ),
            booleans = mapOf(
                KEY_REMEMBER to true,
                KEY_AUTO_LOGIN to meta.autoLogin,
                KEY_ALLOW_INSECURE to meta.allowInsecureHttp,
                KEY_BIOMETRIC_PROTECTED to true,
                KEY_LOCKED_BY_USER to false
            ),
            removeKeys = listOf(KEY_SCOPED_SESSION, KEY_LEGACY_SCOPED_SESSION_V2, KEY_ENCRYPTED_TOKEN)
        )
        if (!ok) {
            biometricCipher.deleteKey()
            return false
        }
        restoreBlocked = false
        return true
    }

    fun enableWeakBiometricProtection(
        session: AuthUserSession,
        rememberAccount: Boolean,
        autoLogin: Boolean
    ): Boolean {
        if (!rememberAccount || session.token.isBlank()) return false
        val meta = SavedSessionMetadata(
            accountEmail = session.account,
            displayName = session.displayName,
            userId = session.userId,
            serverUrl = session.serverBaseUrl,
            registrationUrl = session.registrationBaseUrl,
            rememberAccount = true,
            autoLogin = autoLogin,
            allowInsecureHttp = session.allowInsecureHttp
        )
        val scope = deriveScope(meta.serverUrl, meta.userId) ?: return false
        val deviceId = getOrCreateDeviceId()
        val payloadBytes = buildSessionPayload(meta, session, deviceId) ?: return false
        val sealedWeak = runCatchingLogged(LOG_TAG, "enableWeakBiometricProtection") {
            base64Encode(cipher.encrypt(payloadBytes, slotAad(KEY_BIO_SCOPED_SESSION)))
        }.getOrNull() ?: return false
        biometricCipher.deleteKey()
        val ok = backing.editStringsAndBooleans(
            strings = mapOf(
                KEY_ACCOUNT to meta.accountEmail,
                KEY_DISPLAY_NAME to meta.displayName,
                KEY_USER_ID to meta.userId,
                KEY_SERVER_URL to meta.serverUrl,
                KEY_REG_URL to meta.registrationUrl,
                KEY_BIO_SCOPED_SESSION to sealedWeak,
                KEY_BIOMETRIC_MODE to BiometricProtectionMode.WEAK_GATE.name,
                KEY_TOKEN_VERSION to session.tokenVersion.toString(),
                KEY_SESSION_ID to session.sessionId,
                KEY_STORED_SCOPE to scope
            ),
            booleans = mapOf(
                KEY_REMEMBER to true,
                KEY_AUTO_LOGIN to meta.autoLogin,
                KEY_ALLOW_INSECURE to meta.allowInsecureHttp,
                KEY_BIOMETRIC_PROTECTED to true,
                KEY_LOCKED_BY_USER to false
            ),
            removeKeys = listOf(KEY_SCOPED_SESSION, KEY_LEGACY_SCOPED_SESSION_V2, KEY_ENCRYPTED_TOKEN)
        )
        if (!ok) return false
        restoreBlocked = false
        return true
    }

    fun disableBiometricProtection(currentSession: AuthUserSession? = null) {
        val prevMode = biometricMode()
        val existingBio = backing.getString(KEY_BIO_SCOPED_SESSION, "")
        biometricCipher.deleteKey()
        val meta = loadSavedMetadata()
        val regularSealed: String? = when {
            currentSession != null && meta.rememberAccount -> {
                val updatedMeta = meta.copy(
                    accountEmail = currentSession.account,
                    displayName = currentSession.displayName,
                    userId = currentSession.userId,
                    serverUrl = currentSession.serverBaseUrl,
                    registrationUrl = currentSession.registrationBaseUrl,
                    allowInsecureHttp = currentSession.allowInsecureHttp
                )
                buildSessionPayload(updatedMeta, currentSession, getOrCreateDeviceId())?.let { bytes ->
                    runCatchingLogged(LOG_TAG, "disableBiometricReseal") {
                        base64Encode(cipher.encrypt(bytes, slotAad(KEY_SCOPED_SESSION)))
                    }.getOrNull()
                }
            }
            prevMode == BiometricProtectionMode.WEAK_GATE && meta.rememberAccount && existingBio.isNotEmpty() -> {
                runCatchingLogged(LOG_TAG, "disableWeakBiometricRebindSlot") {
                    val plain = cipher.decrypt(base64Decode(existingBio), slotAad(KEY_BIO_SCOPED_SESSION))
                    base64Encode(cipher.encrypt(plain, slotAad(KEY_SCOPED_SESSION)))
                }.getOrNull()
            }
            else -> backing.getString(KEY_SCOPED_SESSION, "").takeIf { it.isNotEmpty() }
        }
        backing.editStringsAndBooleans(
            strings = mapOf(
                KEY_SCOPED_SESSION to regularSealed,
                KEY_BIOMETRIC_MODE to BiometricProtectionMode.NONE.name
            ),
            booleans = mapOf(
                KEY_BIOMETRIC_PROTECTED to false,
                KEY_LOCKED_BY_USER to false
            ),
            removeKeys = listOf(KEY_BIO_SCOPED_SESSION)
        )
    }

    fun prepareBiometricUnlock(): BiometricUnlockPrepareResult {
        if (!hasSavedToken() || !isBiometricProtected()) {
            return BiometricUnlockPrepareResult.UnavailableOrCorrupt
        }
        return when (biometricMode()) {
            BiometricProtectionMode.STRONG_CRYPTO -> {
                val raw = backing.getString(KEY_BIO_SCOPED_SESSION, "")
                if (raw.isEmpty()) {
                    invalidateBiometricBinding()
                    return BiometricUnlockPrepareResult.UnavailableOrCorrupt
                }
                val blob = runCatchingLogged(LOG_TAG, "decodeBiometricEnvelope") { base64Decode(raw) }.getOrNull()
                if (blob == null) {
                    invalidateBiometricBinding()
                    return BiometricUnlockPrepareResult.UnavailableOrCorrupt
                }
                try {
                    val decryptCipher = biometricCipher.initDecryptCipher(blob)
                    BiometricUnlockPrepareResult.StrongCipherReady(decryptCipher)
                } catch (t: Throwable) {
                    CohavoraLog.w(LOG_TAG, "prepareBiometricUnlock", t)
                    invalidateBiometricBinding()
                    if (isKeyInvalidated(t)) {
                        BiometricUnlockPrepareResult.KeyPermanentlyInvalidated
                    } else {
                        BiometricUnlockPrepareResult.UnavailableOrCorrupt
                    }
                }
            }
            BiometricProtectionMode.WEAK_GATE -> {
                val hasBlob = backing.getString(KEY_BIO_SCOPED_SESSION, "").isNotEmpty() ||
                    backing.getString(KEY_SCOPED_SESSION, "").isNotEmpty()
                if (!hasBlob) {
                    invalidateBiometricBinding()
                    BiometricUnlockPrepareResult.UnavailableOrCorrupt
                } else {
                    BiometricUnlockPrepareResult.WeakGateReady
                }
            }
            BiometricProtectionMode.NONE -> BiometricUnlockPrepareResult.UnavailableOrCorrupt
        }
    }

    fun restoreSessionWithBiometricCipher(
        expected: SavedSessionMetadata = loadSavedMetadata(),
        authedCipher: Cipher
    ): BiometricRestoreResult {
        if (!hasSavedToken() || !isBiometricProtected() || biometricMode() != BiometricProtectionMode.STRONG_CRYPTO) {
            return BiometricRestoreResult.InvalidOrMismatch
        }
        val raw = backing.getString(KEY_BIO_SCOPED_SESSION, "")
        if (raw.isEmpty()) {
            invalidateBiometricBinding()
            return BiometricRestoreResult.InvalidOrMismatch
        }
        val meta = loadSavedMetadata()
        val scope = deriveScope(meta.serverUrl, meta.userId)
        if (scope == null ||
            meta.accountEmail != expected.accountEmail ||
            scope != deriveScope(expected.serverUrl, expected.userId) ||
            !expected.rememberAccount
        ) {
            return BiometricRestoreResult.InvalidOrMismatch
        }
        val plainBytes = try {
            biometricCipher.decryptWithAuthedCipher(authedCipher, base64Decode(raw))
        } catch (t: Throwable) {
            CohavoraLog.w(LOG_TAG, "decryptBiometricSession", t)
            invalidateBiometricBinding()
            return if (isKeyInvalidated(t)) {
                BiometricRestoreResult.KeyPermanentlyInvalidated
            } else {
                BiometricRestoreResult.InvalidOrMismatch
            }
        }
        val record = runCatchingLogged(LOG_TAG, "parseBiometricSession") {
            JSONObject(String(plainBytes, StandardCharsets.UTF_8))
        }.getOrNull() ?: run {
            invalidateBiometricBinding()
            return BiometricRestoreResult.InvalidOrMismatch
        }
        val session = parseAndValidateSessionRecord(record, meta, scope, automatic = false) ?: run {
            invalidateBiometricBinding()
            return BiometricRestoreResult.InvalidOrMismatch
        }
        setLockedByUser(false)
        return BiometricRestoreResult.Success(session)
    }

    fun restoreSessionAfterWeakBiometricGate(
        expected: SavedSessionMetadata = loadSavedMetadata()
    ): AuthUserSession? {
        if (!hasSavedToken() || !isBiometricProtected() || biometricMode() != BiometricProtectionMode.WEAK_GATE) {
            return null
        }
        val raw = backing.getString(KEY_BIO_SCOPED_SESSION, "")
            .ifEmpty { backing.getString(KEY_SCOPED_SESSION, "") }
        if (raw.isEmpty()) {
            invalidateBiometricBinding()
            return null
        }
        val meta = loadSavedMetadata()
        val scope = deriveScope(meta.serverUrl, meta.userId) ?: return invalidate()
        if (meta.accountEmail != expected.accountEmail ||
            scope != deriveScope(expected.serverUrl, expected.userId) ||
            !expected.rememberAccount
        ) {
            return null
        }
        val record = runCatchingLogged(LOG_TAG, "restoreWeakBiometricSession") {
            JSONObject(String(cipher.decrypt(base64Decode(raw), slotAad(KEY_BIO_SCOPED_SESSION)), StandardCharsets.UTF_8))
        }.getOrNull() ?: return invalidate()
        val session = parseAndValidateSessionRecord(record, meta, scope, automatic = false) ?: return invalidate()
        setLockedByUser(false)
        return session
    }

    fun restoreSession(
        expected: SavedSessionMetadata = loadSavedMetadata(),
        automatic: Boolean = false
    ): AuthUserSession? {
        if (backing.getString(KEY_LEGACY_SCOPED_SESSION_V2, "").isNotEmpty() ||
            backing.getString(KEY_ENCRYPTED_TOKEN, "").isNotEmpty()
        ) {
            backing.editStringsAndBooleans(
                removeKeys = listOf(KEY_LEGACY_SCOPED_SESSION_V2, KEY_ENCRYPTED_TOKEN)
            )
        }
        if (!hasSavedToken()) return null
        if (isBiometricProtected()) return null
        val scoped = backing.getString(KEY_SCOPED_SESSION, "")
        if (scoped.isEmpty()) return invalidate()
        val meta = loadSavedMetadata()
        val scope = deriveScope(meta.serverUrl, meta.userId) ?: return invalidate()
        if (meta.accountEmail != expected.accountEmail ||
            scope != deriveScope(expected.serverUrl, expected.userId) ||
            !expected.rememberAccount || (automatic && (!meta.autoLogin || !expected.autoLogin))) return null
        val record = runCatchingLogged(LOG_TAG, "restoreSession") {
            JSONObject(String(cipher.decrypt(base64Decode(scoped), slotAad(KEY_SCOPED_SESSION)), StandardCharsets.UTF_8))
        }.getOrNull() ?: return invalidate()
        return parseAndValidateSessionRecord(record, meta, scope, automatic)
    }

    private fun slotAad(slotKey: String): ByteArray =
        "cohavora.cred.v2:$slotKey".toByteArray(StandardCharsets.UTF_8)

    private fun parseAndValidateSessionRecord(
        record: JSONObject,
        meta: SavedSessionMetadata,
        scope: String,
        automatic: Boolean
    ): AuthUserSession? {
        val version = record.optInt("version", 0)
        if (version != 3) return invalidate()
        val autoLogin = record.opt("autoLogin") as? Boolean ?: return invalidate()
        val token = record.opt("token") as? String ?: return invalidate()
        val decision = evaluateSavedSession(
            record.optString("scope") == scope && record.optString("account") == meta.accountEmail,
            token.isNotBlank(), automatic, autoLogin
        )
        when (decision) {
            AccountScopeNative.SAVED_SESSION_INVALID -> return invalidate()
            AccountScopeNative.SAVED_SESSION_RESTORE -> Unit
            else -> return null
        }
        return AuthUserSession(
            userId = meta.userId,
            account = meta.accountEmail,
            nickname = meta.displayName,
            faceUrl = "",
            token = token,
            serverBaseUrl = meta.serverUrl,
            registrationBaseUrl = meta.registrationUrl,
            allowInsecureHttp = meta.allowInsecureHttp,
            refreshToken = record.optString("refreshToken", ""),
            sessionId = record.optString("sessionId", ""),
            tokenVersion = record.optLong("tokenVersion", 0L),
            accessIssuedAtMs = record.optLong("accessIssuedAtMs", 0L),
            accessTokenExpiresAtMs = record.optLong("accessTokenExpiresAtMs", 0L),
            refreshTokenExpiresAtMs = record.optLong("refreshTokenExpiresAtMs", 0L),
            serverClockOffsetMs = record.optLong("serverClockOffsetMs", 0L)
        )
    }

    fun invalidateBiometricBinding() {
        clearSessionToken()
    }

    fun clearSessionToken() {
        restoreBlocked = true
        biometricCipher.deleteKey()
        backing.editStringsAndBooleans(
            removeKeys = listOf(
                KEY_SCOPED_SESSION,
                KEY_LEGACY_SCOPED_SESSION_V2,
                KEY_BIO_SCOPED_SESSION,
                KEY_ENCRYPTED_TOKEN,
                KEY_BIOMETRIC_PROTECTED,
                KEY_BIOMETRIC_MODE,
                KEY_LOCKED_BY_USER,
                KEY_TOKEN_VERSION,
                KEY_SESSION_ID,
                KEY_STORED_SCOPE
            )
        )
    }

    private fun invalidate(): AuthUserSession? {
        clearSessionToken()
        return null
    }

    private fun isKeyInvalidated(t: Throwable): Boolean {
        var cur: Throwable? = t
        while (cur != null) {
            if (cur is BiometricKeyPermanentlyInvalidatedException ||
                cur is KeyPermanentlyInvalidatedException
            ) {
                return true
            }
            cur = cur.cause
        }
        return false
    }

    fun updateDisplayName(displayName: String) {
        val clean = displayName.trim()
        if (clean.isNotEmpty()) {
            backing.editStringsAndBooleans(strings = mapOf(KEY_DISPLAY_NAME to clean))
        }
    }

    companion object {
        const val DEFAULT_SERVER_URL = "https://cohavora.com"
        private const val LOG_TAG = "CredentialStore"
        private const val PREFS_NAME = "cohavora_session_meta"
        private const val KEY_ACCOUNT = "account_email"
        private const val KEY_DISPLAY_NAME = "display_name"
        private const val KEY_USER_ID = "user_id"
        private const val KEY_SERVER_URL = "server_url"
        private const val KEY_REG_URL = "reg_url"
        private const val KEY_REMEMBER = "remember_account"
        private const val KEY_AUTO_LOGIN = "auto_login"
        private const val KEY_ALLOW_INSECURE = "allow_insecure_http"
        private const val KEY_ENCRYPTED_TOKEN = "encrypted_jwt_token"
        private const val KEY_LEGACY_SCOPED_SESSION_V2 = "encrypted_session_v2"
        private const val KEY_SCOPED_SESSION = "encrypted_session_v3"
        private const val KEY_BIO_SCOPED_SESSION = "encrypted_bio_session_v3"
        private const val KEY_BIOMETRIC_PROTECTED = "biometric_protected"
        private const val KEY_BIOMETRIC_MODE = "biometric_mode"
        private const val KEY_LOCKED_BY_USER = "biometric_locked_by_user"
        private const val KEY_ENROLL_PROMPT_DISMISSED_PREFIX = "biometric_enroll_dismissed_"
        private const val KEY_TOKEN_VERSION = "stored_token_version"
        private const val KEY_SESSION_ID = "stored_session_id"
        private const val KEY_STORED_SCOPE = "stored_scope"
        private const val KEY_DEVICE_ID = "device_id"
    }
}
