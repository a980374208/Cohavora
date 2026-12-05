// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.content.ContextWrapper
import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AppUpdateStage
import com.cohavora.core.model.AssistantAppUpdateSnapshot
import com.cohavora.kernel.CohavoraKernelBridge
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import org.json.JSONArray
import org.json.JSONObject
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.ByteArrayInputStream
import java.io.File
import java.security.KeyPairGenerator
import java.security.MessageDigest
import java.security.Signature
import java.util.Base64
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

class AndroidUpdateControllerTest {

    @Rule
    @JvmField
    val tempFolder = TemporaryFolder()

    @Before
    fun ensureKernelLoaded() {
        assertTrue(CohavoraKernelBridge.nativeAbiTag().isNotBlank())
    }

    @After
    fun resetLocale() {
        AppLocale.resetForTest()
    }

    private fun testContext(): ContextWrapper = object : ContextWrapper(null) {
        override fun getApplicationContext() = this
        override fun getPackageName() = "com.cohavora.android"
        override fun getFilesDir() = tempFolder.root
    }

    private fun newKeyMaterial(): Triple<java.security.PrivateKey, String, String> {
        val kp = KeyPairGenerator.getInstance("Ed25519").generateKeyPair()
        val spki = kp.public.encoded
        val raw = spki.copyOfRange(spki.size - 32, spki.size)
        val hex = raw.updateHex()
        val signerSha = "c".repeat(64)
        return Triple(kp.private, hex, signerSha)
    }

    private fun signedEnvelope(
        priv: java.security.PrivateKey,
        version: String,
        versionCode: Long,
        signerSha: String,
        apkBytes: ByteArray,
        apkUrl: String = "https://updates.example.com/cohavora.apk",
    ): ByteArray {
        val sha256 = MessageDigest.getInstance("SHA-256").digest(apkBytes).updateHex()
        val apkObj = JSONObject()
            .put("package", "com.cohavora.android")
            .put("version_code", versionCode)
            .put("signer_sha256", signerSha)
            .put("size", apkBytes.size.toLong())
            .put("sha256", sha256)
            .put("urls", JSONArray(listOf(apkUrl)))
        val payload = JSONObject()
            .put("schema", 3)
            .put("product", "Cohavora")
            .put("channel", "stable")
            .put("version", version)
            .put("notes", "Release $version")
            .put("force_update", false)
            .put("published_at", "2026-12-05T00:00:00Z")
            .put("android-arm64", apkObj)
            .toString()
            .toByteArray(Charsets.UTF_8)
        val sig = Signature.getInstance("Ed25519").apply {
            initSign(priv)
            update(payload)
        }.sign()
        val enc = Base64.getEncoder()
        return JSONObject()
            .put("payload", enc.encodeToString(payload))
            .put("signature", enc.encodeToString(sig))
            .toString()
            .toByteArray(Charsets.UTF_8)
    }

    private fun awaitCondition(timeoutMs: Long = 5_000L, predicate: () -> Boolean) {
        val deadline = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(timeoutMs)
        while (System.nanoTime() < deadline) {
            if (predicate()) return
            Thread.sleep(10)
        }
        assertTrue("Timed out waiting for condition", predicate())
    }

    @Test
    fun disabledChannelReportsUnsupportedForAssistantActions() {
        val scope = CoroutineScope(SupervisorJob() + Dispatchers.Unconfined)
        try {
            val controller = AndroidUpdateController(
                context = testContext(),
                scope = scope,
                canInstall = { true },
                primaryUrl = "",
                fallbackUrl = "",
                publicKeyHex = "",
            )
            assertFalse(controller.enabled)
            AppLocale.withLanguageForTest(AppLanguage.Chinese) {
                val (ok, msg) = controller.performAssistantAction("download")
                assertFalse(ok)
                assertTrue(msg.contains("directRelease"))
                assertTrue(msg.contains("不支持"))
            }
            AppLocale.withLanguageForTest(AppLanguage.English) {
                val (ok, msg) = controller.performAssistantAction("download")
                assertFalse(ok)
                assertTrue(msg.contains("directRelease"))
                assertTrue(msg.contains("not supported"))
            }

            var completed: AssistantAppUpdateSnapshot? = null
            controller.checkForAssistant("1.0.0") { completed = it }
            assertFalse(completed!!.supported)
            assertEquals("1.0.0", completed!!.currentVersion)
        } finally {
            scope.cancel()
        }
    }

    @Test
    fun checkRejectsSameVersionAndSignerMismatchAndAcceptsHigherVersion() {
        val scope = CoroutineScope(SupervisorJob() + Dispatchers.Unconfined)
        val (priv, pubHex, signerSha) = newKeyMaterial()
        val apkBytes = "apk-binary-payload".toByteArray()
        val manifestUrl = "https://updates.example.com/manifest.json"
        var currentEnvelope = signedEnvelope(priv, "1.0.0", 10L, signerSha, apkBytes)
        var installedSigner = signerSha
        try {
            val controller = AndroidUpdateController(
                context = testContext(),
                scope = scope,
                canInstall = { true },
                primaryUrl = manifestUrl,
                fallbackUrl = "",
                publicKeyHex = pubHex,
                updateDirProvider = { tempFolder.newFolder("upd_${System.nanoTime()}") },
                installedProvider = { InstalledPackageSnapshot("com.cohavora.android", 10L, installedSigner) },
                archiveVerifier = { _, _ -> },
                canRequestInstallsProvider = { true },
                openInstallerAction = {},
                streamFetcher = { ByteArrayInputStream(currentEnvelope).let { currentEnvelope.size.toLong() to it } },
            )

            controller.check()
            awaitCondition { controller.ui.value.stage == AppUpdateStage.UpToDate }

            installedSigner = "d".repeat(64)
            currentEnvelope = signedEnvelope(priv, "1.1.0", 11L, signerSha, apkBytes)
            controller.check()
            awaitCondition { controller.ui.value.stage == AppUpdateStage.Failed }

            installedSigner = signerSha
            controller.check()
            awaitCondition { controller.ui.value.stage == AppUpdateStage.Available }
            assertEquals("1.1.0", controller.ui.value.version)
        } finally {
            scope.cancel()
        }
    }

    @Test
    fun downloadRejectsCorruptPayloadCleansTempAndCancelsStaleGeneration() {
        val scope = CoroutineScope(SupervisorJob() + Dispatchers.Unconfined)
        val (priv, pubHex, signerSha) = newKeyMaterial()
        val apkBytes = ByteArray(1024) { (it and 0xff).toByte() }
        val apkUrl = "https://updates.example.com/cohavora-1.2.0.apk"
        val manifestUrl = "https://updates.example.com/manifest.json"
        val envBytes = signedEnvelope(priv, "1.2.0", 20L, signerSha, apkBytes, apkUrl)
        val updateDir = File(tempFolder.root, "verified_update_test")

        var serveCorruptApk = true
        var gateDownload = false
        val fetchEntered = CountDownLatch(1)
        val releaseDownload = CountDownLatch(1)

        try {
            val controller = AndroidUpdateController(
                context = testContext(),
                scope = scope,
                canInstall = { true },
                primaryUrl = manifestUrl,
                fallbackUrl = "",
                publicKeyHex = pubHex,
                updateDirProvider = { updateDir },
                installedProvider = { InstalledPackageSnapshot("com.cohavora.android", 10L, signerSha) },
                archiveVerifier = { _, _ -> },
                canRequestInstallsProvider = { true },
                openInstallerAction = {},
                streamFetcher = { url ->
                    if (url.toString() == manifestUrl) {
                        envBytes.size.toLong() to ByteArrayInputStream(envBytes)
                    } else {
                        if (gateDownload) {
                            fetchEntered.countDown()
                            releaseDownload.await(5, TimeUnit.SECONDS)
                        }
                        val payload = if (serveCorruptApk) ByteArray(apkBytes.size) { 0x5A } else apkBytes
                        payload.size.toLong() to ByteArrayInputStream(payload)
                    }
                },
            )

            controller.check()
            awaitCondition { controller.ui.value.stage == AppUpdateStage.Available }

            // 1. Corrupt bytes must fail SHA-256 verification and leave no temp or final APK files.
            controller.download()
            awaitCondition {
                controller.ui.value.stage == AppUpdateStage.Available &&
                    !controller.ui.value.message.isNullOrBlank()
            }
            assertFalse(File(updateDir, "cohavora-update.apk").exists())
            assertTrue(updateDir.listFiles().orEmpty().none { it.name.startsWith("cohavora-update-part-") })

            // Re-acquire Available candidate
            controller.check()
            awaitCondition { controller.ui.value.stage == AppUpdateStage.Available }

            // 2. Cancel while blocked in streamFetcher: generation bumps and stale completion must not rename APK.
            serveCorruptApk = false
            gateDownload = true
            controller.download()
            assertTrue(fetchEntered.await(5, TimeUnit.SECONDS))
            controller.cancel()
            assertEquals(AppUpdateStage.Available, controller.ui.value.stage)
            releaseDownload.countDown()
            Thread.sleep(100)
            assertEquals(AppUpdateStage.Available, controller.ui.value.stage)
            assertFalse(File(updateDir, "cohavora-update.apk").exists())
        } finally {
            releaseDownload.countDown()
            scope.cancel()
        }
    }

    @Test
    fun installGuardsInMeetingTamperedApkAndSuccessLaunch() {
        verifyInstallLifecycleForLanguage(AppLanguage.Chinese, "会议结束后", "会议进行中")
        verifyInstallLifecycleForLanguage(AppLanguage.English, "after the meeting ends", "during a meeting")
    }

    private fun verifyInstallLifecycleForLanguage(
        language: AppLanguage,
        expectedInstallGuardMsg: String,
        expectedAssistantGuardMsg: String,
    ) = AppLocale.withLanguageForTest(language) {
        val scope = CoroutineScope(SupervisorJob() + Dispatchers.Unconfined)
        val (priv, pubHex, signerSha) = newKeyMaterial()
        val apkBytes = "valid-apk-archive-content".toByteArray()
        val apkUrl = "https://updates.example.com/cohavora-1.3.0.apk"
        val manifestUrl = "https://updates.example.com/manifest.json"
        val envBytes = signedEnvelope(priv, "1.3.0", 30L, signerSha, apkBytes, apkUrl)
        val updateDir = tempFolder.newFolder("verified_install_${language.name}_${System.nanoTime()}")
        var meetingEnded = false
        var launchedFile: File? = null

        try {
            val controller = AndroidUpdateController(
                context = testContext(),
                scope = scope,
                canInstall = { meetingEnded },
                primaryUrl = manifestUrl,
                fallbackUrl = "",
                publicKeyHex = pubHex,
                updateDirProvider = { updateDir },
                installedProvider = { InstalledPackageSnapshot("com.cohavora.android", 10L, signerSha) },
                archiveVerifier = { _, _ -> },
                canRequestInstallsProvider = { true },
                openInstallerAction = { launchedFile = it },
                streamFetcher = { url ->
                    if (url.toString() == manifestUrl) {
                        envBytes.size.toLong() to ByteArrayInputStream(envBytes)
                    } else {
                        apkBytes.size.toLong() to ByteArrayInputStream(apkBytes)
                    }
                },
            )

            controller.check()
            awaitCondition { controller.ui.value.stage == AppUpdateStage.Available }
            controller.download()
            awaitCondition { controller.ui.value.stage == AppUpdateStage.Ready }

            // Blocked while in meeting
            controller.install()
            assertEquals(AppUpdateStage.Ready, controller.ui.value.stage)
            assertTrue(controller.ui.value.message.orEmpty().contains(expectedInstallGuardMsg))
            assertEquals(null, launchedFile)

            val (assistantOk, assistantMsg) = controller.performAssistantAction("install")
            assertFalse(assistantOk)
            assertTrue(assistantMsg.contains(expectedAssistantGuardMsg))

            // Leave meeting and tamper APK on disk -> install must fail
            meetingEnded = true
            val stagedApk = File(updateDir, "cohavora-update.apk")
            stagedApk.writeBytes("tampered-apk-archive-byte".toByteArray())
            controller.install()
            awaitCondition { controller.ui.value.stage == AppUpdateStage.Available }
            assertEquals(null, launchedFile)

            // Restore intact APK bytes and verify happy path
            stagedApk.writeBytes(apkBytes)
            controller.check()
            awaitCondition { controller.ui.value.stage == AppUpdateStage.Available }
            controller.download()
            awaitCondition { controller.ui.value.stage == AppUpdateStage.Ready }
            controller.install()
            awaitCondition { controller.ui.value.stage == AppUpdateStage.InstallerOpened }
            assertEquals(stagedApk.absolutePath, launchedFile?.absolutePath)
        } finally {
            scope.cancel()
        }
    }
}
