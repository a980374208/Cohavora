// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.storage

import android.content.Context
import android.content.SharedPreferences
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.AuthUserSession
import com.cohavora.kernel.AccountScopeNative
import java.nio.charset.StandardCharsets
import java.security.KeyStore
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec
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

    override fun encrypt(plaintext: ByteArray): ByteArray {
        val cipher = Cipher.getInstance(TRANSFORMATION)
        cipher.init(Cipher.ENCRYPT_MODE, getOrCreateSecretKey())
        val iv = cipher.iv
        val encrypted = cipher.doFinal(plaintext)
        return ByteArray(1 + iv.size + encrypted.size).apply {
            this[0] = iv.size.toByte()
            System.arraycopy(iv, 0, this, 1, iv.size)
            System.arraycopy(encrypted, 0, this, 1 + iv.size, encrypted.size)
        }
    }

    override fun decrypt(blob: ByteArray): ByteArray {
        require(blob.size > 13) { "Ciphertext too short" }
        val ivLen = blob[0].toInt() and 0xFF
        require(ivLen in 12..16 && blob.size > 1 + ivLen) { "Invalid IV length" }
        val iv = blob.copyOfRange(1, 1 + ivLen)
        val encrypted = blob.copyOfRange(1 + ivLen, blob.size)
        val cipher = Cipher.getInstance(TRANSFORMATION)
        cipher.init(Cipher.DECRYPT_MODE, getOrCreateSecretKey(), GCMParameterSpec(128, iv))
        return cipher.doFinal(encrypted)
    }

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

/**
 * Credentials and session restoration store:
 * - Stores JWT tokens encrypted with AndroidKeyStore AES-256-GCM; passwords are never persisted to disk;
 * - Calls clearSessionToken() on logout or kicked session to wipe the encrypted ciphertext immediately.
 */
class CredentialStore internal constructor(
    private val backing: KeyValueBacking,
    private val cipher: TokenCipher,
    private val base64Encode: (ByteArray) -> String,
    private val base64Decode: (String) -> ByteArray,
    private val deriveScope: (String, String) -> String?,
    private val evaluateSavedSession: (Boolean, Boolean, Boolean, Boolean) -> Int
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
        evaluateSavedSession = AccountScopeNative::evaluateSavedSession
    )

    fun loadSavedMetadata(): SavedSessionMetadata = SavedSessionMetadata(
        accountEmail = backing.getString(KEY_ACCOUNT, "linchen@cohavora.io"),
        displayName = backing.getString(KEY_DISPLAY_NAME, AppStrings.get(S.storage_default_user_name)),
        userId = backing.getString(KEY_USER_ID, ""),
        serverUrl = backing.getString(KEY_SERVER_URL, "https://meet.cohavora.io"),
        registrationUrl = backing.getString(KEY_REG_URL, "https://auth.cohavora.io"),
        rememberAccount = backing.getBoolean(KEY_REMEMBER, true),
        autoLogin = backing.getBoolean(KEY_AUTO_LOGIN, true),
        allowInsecureHttp = backing.getBoolean(KEY_ALLOW_INSECURE, false)
    )

    private fun persistSession(meta: SavedSessionMetadata, sealed: String?): Boolean =
        backing.editStringsAndBooleans(
            strings = mapOf(
                KEY_ACCOUNT to meta.accountEmail,
                KEY_DISPLAY_NAME to meta.displayName,
                KEY_USER_ID to meta.userId,
                KEY_SERVER_URL to meta.serverUrl,
                KEY_REG_URL to meta.registrationUrl,
                KEY_SCOPED_SESSION to sealed
            ),
            booleans = mapOf(
                KEY_REMEMBER to meta.rememberAccount,
                KEY_AUTO_LOGIN to meta.autoLogin,
                KEY_ALLOW_INSECURE to meta.allowInsecureHttp
            ),
            removeKeys = listOf(KEY_ENCRYPTED_TOKEN)
        )

    fun saveAuthenticatedSession(
        session: AuthUserSession,
        rememberAccount: Boolean,
        autoLogin: Boolean
    ) {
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
        val sealed = if (rememberAccount) seal(meta, session.token) else null
        restoreBlocked = !persistSession(meta, sealed)
        if (restoreBlocked) clearSessionToken()
    }

    private fun seal(meta: SavedSessionMetadata, token: String): String? {
        val scope = deriveScope(meta.serverUrl, meta.userId) ?: return null
        if (meta.accountEmail.isBlank() || token.isBlank()) return null
        return runCatching {
            val payload = JSONObject()
                .put("scope", scope)
                .put("account", meta.accountEmail)
                .put("autoLogin", meta.autoLogin)
                .put("token", token).toString()
            base64Encode(cipher.encrypt(payload.toByteArray(StandardCharsets.UTF_8)))
        }.getOrNull()
    }

    fun hasSavedToken(): Boolean = !restoreBlocked && backing.getBoolean(KEY_REMEMBER, true) &&
        (backing.getString(KEY_SCOPED_SESSION, "").isNotEmpty() ||
            backing.getString(KEY_ENCRYPTED_TOKEN, "").isNotEmpty())

    fun restoreSession(
        expected: SavedSessionMetadata = loadSavedMetadata(),
        automatic: Boolean = false
    ): AuthUserSession? {
        if (!hasSavedToken()) return null
        val scoped = backing.getString(KEY_SCOPED_SESSION, "")
        // The old ciphertext contains no authenticated service identity.
        if (scoped.isEmpty()) return invalidate()
        val meta = loadSavedMetadata()
        val scope = deriveScope(meta.serverUrl, meta.userId) ?: return invalidate()
        if (meta.accountEmail != expected.accountEmail ||
            scope != deriveScope(expected.serverUrl, expected.userId) ||
            !expected.rememberAccount || (automatic && (!meta.autoLogin || !expected.autoLogin))) return null
        val record = runCatching {
            JSONObject(String(cipher.decrypt(base64Decode(scoped)), StandardCharsets.UTF_8))
        }.getOrNull() ?: return invalidate()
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
            allowInsecureHttp = meta.allowInsecureHttp
        )
    }

    fun clearSessionToken() {
        restoreBlocked = true
        backing.editStringsAndBooleans(removeKeys = listOf(KEY_SCOPED_SESSION, KEY_ENCRYPTED_TOKEN))
    }

    private fun invalidate(): AuthUserSession? {
        clearSessionToken()
        return null
    }

    fun updateDisplayName(displayName: String) {
        val clean = displayName.trim()
        if (clean.isNotEmpty()) {
            backing.editStringsAndBooleans(strings = mapOf(KEY_DISPLAY_NAME to clean))
        }
    }

    private companion object {
        const val PREFS_NAME = "cohavora_session_meta"
        const val KEY_ACCOUNT = "account_email"
        const val KEY_DISPLAY_NAME = "display_name"
        const val KEY_USER_ID = "user_id"
        const val KEY_SERVER_URL = "server_url"
        const val KEY_REG_URL = "reg_url"
        const val KEY_REMEMBER = "remember_account"
        const val KEY_AUTO_LOGIN = "auto_login"
        const val KEY_ALLOW_INSECURE = "allow_insecure_http"
        const val KEY_ENCRYPTED_TOKEN = "encrypted_jwt_token"
        const val KEY_SCOPED_SESSION = "encrypted_session_v2"
    }
}
