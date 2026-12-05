// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.storage

import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AuthUserSession
import com.cohavora.kernel.AccountScopeNative
import java.security.SecureRandom
import java.util.Base64
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class CredentialStoreTest {

    private class InMemoryBacking : KeyValueBacking {
        val data = mutableMapOf<String, Any>()
        override fun getString(key: String, default: String): String = (data[key] as? String) ?: default
        override fun getBoolean(key: String, default: Boolean): Boolean = (data[key] as? Boolean) ?: default
        override fun editStringsAndBooleans(
            strings: Map<String, String?>,
            booleans: Map<String, Boolean>,
            removeKeys: List<String>
        ): Boolean {
            strings.forEach { (k, v) -> if (v == null) data.remove(k) else data[k] = v }
            booleans.forEach { (k, v) -> data[k] = v }
            removeKeys.forEach { data.remove(it) }
            return true
        }
    }

    private class TestAesGcmCipher : TokenCipher {
        var failEncryption = false
        private val key: SecretKey = KeyGenerator.getInstance("AES").apply { init(256) }.generateKey()
        private val rng = SecureRandom()

        override fun encrypt(plaintext: ByteArray): ByteArray {
            check(!failEncryption)
            val iv = ByteArray(12).also { rng.nextBytes(it) }
            val cipher = Cipher.getInstance("AES/GCM/NoPadding")
            cipher.init(Cipher.ENCRYPT_MODE, key, GCMParameterSpec(128, iv))
            val out = cipher.doFinal(plaintext)
            return ByteArray(1 + iv.size + out.size).apply {
                this[0] = iv.size.toByte()
                System.arraycopy(iv, 0, this, 1, iv.size)
                System.arraycopy(out, 0, this, 1 + iv.size, out.size)
            }
        }

        override fun decrypt(blob: ByteArray): ByteArray {
            val ivLen = blob[0].toInt() and 0xFF
            val iv = blob.copyOfRange(1, 1 + ivLen)
            val enc = blob.copyOfRange(1 + ivLen, blob.size)
            val cipher = Cipher.getInstance("AES/GCM/NoPadding")
            cipher.init(Cipher.DECRYPT_MODE, key, GCMParameterSpec(128, iv))
            return cipher.doFinal(enc)
        }
    }

    @Test
    fun encryptsRestoresAndClearsTokenSafely() {
        val backing = InMemoryBacking()
        val store = newStore(backing)
        val session = AuthUserSession(
            userId = "u-100",
            account = "linchen@cohavora.io",
            nickname = "林晨",
            faceUrl = "",
            token = "eyJ.secret.jwt.token",
            serverBaseUrl = "https://meet.cohavora.io"
        )
        store.saveAuthenticatedSession(session, rememberAccount = true, autoLogin = true)

        assertTrue(store.hasSavedToken())
        // Verify persisted content is not plaintext JWT
        val rawStored = backing.getString("encrypted_session_v2", "")
        assertFalse(rawStored.contains("eyJ.secret.jwt.token"))

        val restored = store.restoreSession()!!
        assertEquals("u-100", restored.userId)
        assertEquals("eyJ.secret.jwt.token", restored.token)

        // Return null when tampered ciphertext fails GCM authentication
        backing.data["encrypted_session_v2"] = rawStored.dropLast(4) + "AAAA"
        assertNull(store.restoreSession())

        // Re-save and verify cleanup
        store.saveAuthenticatedSession(session, rememberAccount = true, autoLogin = true)
        assertTrue(store.hasSavedToken())
        store.clearSessionToken()
        assertFalse(store.hasSavedToken())
        assertNull(store.restoreSession())
    }

    @Test
    fun encryptionFailureRetiresPreviousAccountAndRememberOffPreventsRestore() {
        val backing = InMemoryBacking()
        val cipher = TestAesGcmCipher()
        val store = newStore(backing, cipher)
        store.saveAuthenticatedSession(session, rememberAccount = true, autoLogin = true)
        cipher.failEncryption = true
        store.saveAuthenticatedSession(
            session.copy(userId = "user-b", account = "user-b", serverBaseUrl = "https://other.example"),
            rememberAccount = true,
            autoLogin = true
        )
        assertNull(newStore(backing, cipher).restoreSession())
        cipher.failEncryption = false
        store.saveAuthenticatedSession(session, rememberAccount = true, autoLogin = true)
        store.saveAuthenticatedSession(session, rememberAccount = false, autoLogin = true)
        assertFalse(store.hasSavedToken())
        assertFalse(store.loadSavedMetadata().autoLogin)
    }

    @Test
    fun restoresOnlyMatchingServiceAccountAndConsent() {
        val backing = InMemoryBacking()
        val cipher = TestAesGcmCipher()
        val store = newStore(backing, cipher)
        store.saveAuthenticatedSession(session, rememberAccount = true, autoLogin = false)
        assertNull(store.restoreSession(automatic = true))
        assertNull(store.restoreSession(store.loadSavedMetadata().copy(accountEmail = "user-b")))
        assertNull(store.restoreSession(store.loadSavedMetadata().copy(userId = "user-b")))
        assertNull(store.restoreSession(store.loadSavedMetadata().copy(rememberAccount = false)))
        assertEquals(session.token, store.restoreSession()?.token)
        backing.data["auto_login"] = true
        assertNull(store.restoreSession(automatic = true))
        backing.data["server_url"] = "https://other.example"
        assertNull(store.restoreSession())
        assertFalse(store.hasSavedToken())
    }

    @Test
    fun retiresLegacyTokenEvenWhenTheUserIdMatches() {
        val backing = InMemoryBacking()
        val cipher = TestAesGcmCipher()
        val store = newStore(backing, cipher)
        store.saveAuthenticatedSession(session, rememberAccount = true, autoLogin = true)
        backing.data.remove("encrypted_session_v2")
        val claim = Base64.getUrlEncoder().withoutPadding()
            .encodeToString("""{"UserID":"user-a"}""".toByteArray())
        val legacy = "header.$claim.signature"
        backing.data["encrypted_jwt_token"] = Base64.getEncoder()
            .encodeToString(cipher.encrypt(legacy.toByteArray()))
        backing.data["server_url"] = "https://other.example"
        assertNull(store.restoreSession(automatic = true))
        assertFalse(backing.data.containsKey("encrypted_jwt_token"))
        assertEquals(session.account, store.loadSavedMetadata().accountEmail)
        assertNull(newStore(backing, cipher).restoreSession())
    }

    @Test
    fun refusesInvalidatedKeyAndDoesNotRestoreOldAccountAfterRelogin() {
        val backing = InMemoryBacking()
        val cipher = TestAesGcmCipher()
        val store = newStore(backing, cipher)
        store.saveAuthenticatedSession(session, rememberAccount = true, autoLogin = true)
        val previousIdentity = store.loadSavedMetadata()
        assertNull(newStore(backing, TestAesGcmCipher()).restoreSession())
        assertFalse(store.hasSavedToken())

        store.saveAuthenticatedSession(session, rememberAccount = true, autoLogin = true)
        store.clearSessionToken()
        assertNull(newStore(backing, cipher).restoreSession())
        val next = session.copy(account = "user-b", userId = "user-b", token = "token-b")
        store.saveAuthenticatedSession(next, rememberAccount = true, autoLogin = true)
        val restarted = newStore(backing, cipher)
        assertNull(restarted.restoreSession(previousIdentity))
        assertEquals(next.token, restarted.restoreSession(automatic = true)?.token)
    }

    @Test
    fun loadsLocalizedDefaultDisplayNameWhenUnset() {
        val backing = InMemoryBacking()
        val store = newStore(backing)
        AppLocale.withLanguageForTest(AppLanguage.English) {
            assertEquals("User", store.loadSavedMetadata().displayName)
        }
        AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            assertEquals("用户", store.loadSavedMetadata().displayName)
        }
        store.updateDisplayName("Lin Chen")
        AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            assertEquals("Lin Chen", store.loadSavedMetadata().displayName)
        }
    }

    private val session = AuthUserSession(
        userId = "user-a", account = "user-a", nickname = "A", faceUrl = "",
        token = "token-a", serverBaseUrl = "https://first.example"
    )

    private fun newStore(backing: KeyValueBacking, cipher: TokenCipher = TestAesGcmCipher()) = CredentialStore(
        backing = backing,
        cipher = cipher,
        base64Encode = { Base64.getEncoder().encodeToString(it) },
        base64Decode = { Base64.getDecoder().decode(it) },
        deriveScope = { endpoint, user -> "$endpoint|$user" },
        evaluateSavedSession = { bindingMatches, hasToken, automatic, autoLogin ->
            when {
                !bindingMatches || !hasToken -> AccountScopeNative.SAVED_SESSION_INVALID
                automatic && !autoLogin -> AccountScopeNative.SAVED_SESSION_MANUAL_ONLY
                else -> AccountScopeNative.SAVED_SESSION_RESTORE
            }
        }
    )
}
