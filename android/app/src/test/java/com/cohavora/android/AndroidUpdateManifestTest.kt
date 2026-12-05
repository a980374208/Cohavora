// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import com.cohavora.kernel.CohavoraKernelBridge
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import java.security.KeyPairGenerator
import java.security.Signature
import java.util.Base64

class AndroidUpdateManifestTest {

    @Before
    fun ensureKernelLoaded() {
        assertTrue("Host JNI bridge must load", CohavoraKernelBridge.nativeAbiTag().isNotBlank())
    }

    private fun generateEd25519KeyPairAndRawPub(): Pair<java.security.PrivateKey, ByteArray> {
        val kpg = KeyPairGenerator.getInstance("Ed25519")
        val kp = kpg.generateKeyPair()
        val spki = kp.public.encoded
        val rawPub = spki.copyOfRange(spki.size - 32, spki.size)
        return kp.private to rawPub
    }

    private fun signEnvelope(payloadJson: String, privateKey: java.security.PrivateKey): ByteArray {
        val payloadBytes = payloadJson.toByteArray(Charsets.UTF_8)
        val sig = Signature.getInstance("Ed25519")
        sig.initSign(privateKey)
        sig.update(payloadBytes)
        val sigBytes = sig.sign()
        val enc = Base64.getEncoder()
        return JSONObject()
            .put("payload", enc.encodeToString(payloadBytes))
            .put("signature", enc.encodeToString(sigBytes))
            .toString()
            .toByteArray(Charsets.UTF_8)
    }

    private fun validPayloadJson(
        packageName: String = "com.cohavora.android",
        version: String = "1.2.3",
        versionCode: Long = 2L,
        notes: String = "Stability fixes\nPerformance improvements",
        publishedAt: String = "2026-12-05T00:00:00Z",
        signerSha: String = "a".repeat(64),
        apkSha: String = "b".repeat(64),
        urls: List<String> = listOf("https://cdn.example.com/cohavora-v1.2.3.apk"),
    ): String {
        val apk = JSONObject()
            .put("package", packageName)
            .put("version_code", versionCode)
            .put("signer_sha256", signerSha)
            .put("size", 2048L)
            .put("sha256", apkSha)
            .put("urls", org.json.JSONArray(urls))
        return JSONObject()
            .put("schema", 3)
            .put("product", "Cohavora")
            .put("channel", "stable")
            .put("version", version)
            .put("notes", notes)
            .put("force_update", false)
            .put("published_at", publishedAt)
            .put("android-arm64", apk)
            .toString()
    }

    @Test
    fun authenticatesValidSignedSchema3ManifestViaHostJni() {
        val (priv, rawPub) = generateEd25519KeyPairAndRawPub()
        val envelope = signEnvelope(validPayloadJson(), priv)
        val manifest = AndroidUpdateManifest.authenticate(envelope, rawPub, "com.cohavora.android")
        assertEquals("1.2.3", manifest.version)
        assertEquals(2L, manifest.versionCode)
        assertEquals("a".repeat(64), manifest.signer)
        assertEquals("b".repeat(64), manifest.sha256)
        assertEquals(2048L, manifest.size)
        assertEquals(1, manifest.urls.size)
    }

    @Test(expected = IllegalArgumentException::class)
    fun rejectsTamperedPayloadOrWrongKeyViaNativeEd25519() {
        val (priv, _) = generateEd25519KeyPairAndRawPub()
        val (_, otherPub) = generateEd25519KeyPairAndRawPub()
        val envelope = signEnvelope(validPayloadJson(), priv)
        AndroidUpdateManifest.authenticate(envelope, otherPub, "com.cohavora.android")
    }

    @Test(expected = IllegalArgumentException::class)
    fun rejectsDuplicateJsonKeysInSignedPayload() {
        val (priv, rawPub) = generateEd25519KeyPairAndRawPub()
        val base = validPayloadJson()
        val duplicated = """{"schema":3,${base.removePrefix("{")}"""
        val envelope = signEnvelope(duplicated, priv)
        AndroidUpdateManifest.authenticate(envelope, rawPub, "com.cohavora.android")
    }

    @Test(expected = IllegalArgumentException::class)
    fun rejectsNonCanonicalBase64Envelope() {
        val (priv, rawPub) = generateEd25519KeyPairAndRawPub()
        val payloadBytes = validPayloadJson().toByteArray(Charsets.UTF_8)
        val sig = Signature.getInstance("Ed25519").apply {
            initSign(priv)
            update(payloadBytes)
        }.sign()
        val nonCanonical = JSONObject()
            .put("payload", Base64.getEncoder().withoutPadding().encodeToString(payloadBytes))
            .put("signature", Base64.getEncoder().encodeToString(sig))
            .toString()
            .toByteArray(Charsets.UTF_8)
        AndroidUpdateManifest.authenticate(nonCanonical, rawPub, "com.cohavora.android")
    }

    @Test
    fun rejectsMalformedFieldsUrlsAndPackageMismatch() {
        val (priv, rawPub) = generateEd25519KeyPairAndRawPub()
        val badPayloads = listOf(
            validPayloadJson(packageName = "com.cohavora.android.other"),
            validPayloadJson(version = "01.2.3"),
            validPayloadJson(versionCode = 0L),
            validPayloadJson(notes = "bad\u0007control"),
            validPayloadJson(publishedAt = "2026-02-31T00:00:00Z"),
            validPayloadJson(urls = listOf("http://cdn.example.com/a.apk")),
            validPayloadJson(urls = listOf("https://cdn.example.com:8443/a.apk")),
            validPayloadJson(urls = listOf("https://user@cdn.example.com/a.apk")),
            validPayloadJson(urls = listOf("https://cdn.example.com/a.apk#frag")),
            validPayloadJson(urls = listOf("https://cdn.example.com/a.apk", "https://cdn.example.com/a.apk")),
            JSONObject(validPayloadJson()).put("extra", true).toString(),
        )
        for (bad in badPayloads) {
            val envelope = signEnvelope(bad, priv)
            val failed = runCatching {
                AndroidUpdateManifest.authenticate(envelope, rawPub, "com.cohavora.android")
            }.isFailure
            assertTrue("Expected rejection for payload: $bad", failed)
        }
    }
}
