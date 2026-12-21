// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.content.ClipData
import android.content.Context
import android.content.Intent
import android.content.pm.PackageInfo
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.provider.Settings
import androidx.core.content.FileProvider
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.AppUpdateStage
import com.cohavora.core.model.AppUpdateUi
import com.cohavora.core.model.AssistantAppUpdateSnapshot
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import okhttp3.Call
import okhttp3.Callback
import okhttp3.HttpUrl
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.Response
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.net.URI
import java.security.MessageDigest
import java.util.concurrent.TimeUnit

class DirectUpdateFileProvider : FileProvider()

internal data class InstalledPackageSnapshot(
    val packageName: String,
    val versionCode: Long,
    val signerSha256: String?,
)

@Suppress("DEPRECATION")
internal class AndroidUpdateController(
    private val context: Context,
    private val scope: CoroutineScope,
    private val primaryUrl: String,
    private val fallbackUrl: String = "",
    private val publicKeyHex: String = "",
    private val updateDirProvider: () -> File = { File(context.filesDir, "verified_update") },
    private val installedProvider: (() -> InstalledPackageSnapshot)? = null,
    private val archiveVerifier: ((File, AndroidUpdateManifest) -> Unit)? = null,
    private val canRequestInstallsProvider: (() -> Boolean)? = null,
    private val openInstallerAction: ((File) -> Unit)? = null,
    private val streamFetcher: (suspend (HttpUrl) -> Pair<Long, InputStream>)? = null,
    private val canInstall: () -> Boolean,
) {
    constructor(
        context: Context,
        scope: CoroutineScope,
        canInstall: () -> Boolean,
    ) : this(
        context = context,
        scope = scope,
        primaryUrl = BuildConfig.UPDATE_PRIMARY_URL,
        fallbackUrl = BuildConfig.UPDATE_FALLBACK_URL,
        publicKeyHex = BuildConfig.UPDATE_PUBLIC_KEY_HEX,
        canInstall = canInstall,
    )
    val enabled = primaryUrl.isNotEmpty()
    private val client by lazy {
        OkHttpClient.Builder().followRedirects(false).followSslRedirects(false)
            .retryOnConnectionFailure(false).readTimeout(30, TimeUnit.SECONDS).build()
    }
    private val state = MutableStateFlow(AppUpdateUi())
    val ui = state.asStateFlow()
    private val directory get() = updateDirProvider()
    private val apk get() = File(directory, "cohavora-update.apk")
    private var candidate: AndroidUpdateManifest? = null
    private var operation: Job? = null
    @Volatile
    private var generation = 0L
    private var resumeAfterCancel = AppUpdateUi()

    fun check() = run(AppUpdateStage.Checking, AppUpdateUi(AppUpdateStage.Failed)) { id ->
        val key = publicKeyHex.let { hex ->
            require(hex.matches(Regex("[0-9a-fA-F]{64}")))
            ByteArray(32) { hex.substring(it * 2, it * 2 + 2).toInt(16).toByte() }
        }
        val sources = listOf(primaryUrl, fallbackUrl)
            .filter(String::isNotEmpty).map(::updateUrl).distinct()
        val (release, installedCode) = withContext(Dispatchers.IO) {
            val current = installedSnapshot()
            val expectedSigner = current.signerSha256
            val fetched = selectFreshestManifest(sources, current.versionCode) { url ->
                fetchStream(url) { contentLength, stream ->
                    require(contentLength in -1L..MAX_UPDATE_ENVELOPE.toLong())
                    val bytes = ByteArrayOutputStream()
                    readBounded(stream, MAX_UPDATE_ENVELOPE.toLong()) { buffer, count ->
                        bytes.write(buffer, 0, count)
                    }
                    AndroidUpdateManifest.authenticate(bytes.toByteArray(), key, current.packageName).also {
                        require(it.signer == expectedSigner)
                    }
                }
            }
            fetched to current.versionCode
        }
        if (generation != id) return@run
        candidate = release.takeIf { it.versionCode > installedCode }
        state.value = candidate?.let {
            AppUpdateUi(AppUpdateStage.Available, it.version, it.notes, it.forceUpdate)
        } ?: AppUpdateUi(AppUpdateStage.UpToDate)
    }

    fun download() {
        val release = candidate ?: return
        val available = state.value
        if (available.stage != AppUpdateStage.Available) return
        run(AppUpdateStage.Downloading, available) { id ->
            withContext(Dispatchers.IO) {
                kotlin.check(directory.isDirectory || directory.mkdirs())
                firstUsable(release.urls) { url ->
                    val temporary = File.createTempFile("cohavora-update-part-", ".apk", directory)
                    try {
                        fetchStream(url) { contentLength, stream ->
                            require(contentLength == -1L || contentLength == release.size)
                            val digest = MessageDigest.getInstance("SHA-256")
                            var received = 0L
                            var lastProgress = -1
                            temporary.outputStream().buffered().use { output ->
                                readBounded(stream, release.size) { buffer, count ->
                                    output.write(buffer, 0, count)
                                    digest.update(buffer, 0, count)
                                    received += count
                                    val percent = (100 * received / release.size).toInt()
                                    if (percent != lastProgress) {
                                        lastProgress = percent
                                        scope.launch {
                                            if (generation == id && state.value.stage == AppUpdateStage.Downloading) {
                                                state.value = state.value.copy(progress = percent)
                                            }
                                        }
                                    }
                                }
                            }
                            require(received == release.size && digest.digest().updateHex() == release.sha256)
                            runArchiveVerification(temporary, release)
                        }
                        if (generation != id) throw CancellationException()
                        if (apk.exists()) apk.delete()
                        kotlin.check(temporary.renameTo(apk))
                    } finally {
                        temporary.delete()
                    }
                }
            }
            if (generation != id) return@run
            state.value = available.copy(stage = AppUpdateStage.Ready, message = null)
        }
    }

    fun install() {
        val release = candidate ?: return
        val ready = state.value.copy(stage = AppUpdateStage.Ready, message = null)
        if (state.value.stage !in listOf(AppUpdateStage.Ready, AppUpdateStage.InstallerOpened)) return
        if (!canInstall()) {
            state.value = ready.copy(message = AppStrings.get(S.app_update_wait_meeting_end))
            return
        }
        run(AppUpdateStage.Verifying, ready.copy(stage = AppUpdateStage.Available)) {
            val canRequestInstalls = canRequestInstallsProvider?.invoke()
                ?: (Build.VERSION.SDK_INT < 26 || context.packageManager.canRequestPackageInstalls())
            if (!canRequestInstalls) {
                open(Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:${context.packageName}")))
                state.value = ready.copy(message = AppStrings.get(S.app_update_allow_unknown_sources))
                return@run
            }
            withContext(Dispatchers.IO) {
                val digest = MessageDigest.getInstance("SHA-256")
                require(apk.length() == release.size)
                apk.inputStream().use { stream ->
                    readBounded(stream, release.size) { buffer, count -> digest.update(buffer, 0, count) }
                }
                require(digest.digest().updateHex() == release.sha256)
                runArchiveVerification(apk, release)
            }
            if (!canInstall()) {
                state.value = ready.copy(message = AppStrings.get(S.app_update_wait_meeting_end))
                return@run
            }
            if (openInstallerAction != null) {
                openInstallerAction.invoke(apk)
            } else {
                val uri = FileProvider.getUriForFile(context, "${context.packageName}.updates", apk)
                open(Intent(Intent.ACTION_VIEW).apply {
                    setDataAndType(uri, "application/vnd.android.package-archive")
                    addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                    clipData = ClipData.newRawUri("Cohavora", uri)
                })
            }
            state.value = ready.copy(stage = AppUpdateStage.InstallerOpened)
        }
    }

    fun cancel() {
        if (operation?.isActive != true) return
        ++generation
        operation?.cancel()
        operation = null
        state.value = resumeAfterCancel
    }

    fun snapshot(currentVersion: String, timedOut: Boolean = false): AssistantAppUpdateSnapshot {
        val cur = state.value
        return AssistantAppUpdateSnapshot(
            appName = "Cohavora",
            currentVersion = currentVersion,
            supported = enabled,
            stage = cur.stage,
            availableVersion = cur.version,
            releaseNotes = cur.notes,
            forceUpdate = cur.forceUpdate,
            progress = cur.progress,
            message = cur.message,
            timedOut = timedOut,
        )
    }

    fun checkForAssistant(
        currentVersion: String,
        timeoutMs: Long = 15_000L,
        onComplete: (AssistantAppUpdateSnapshot) -> Unit,
    ): () -> Unit {
        if (!enabled) {
            onComplete(snapshot(currentVersion))
            return {}
        }
        val waitJob = scope.launch {
            if (operation?.isActive == true && state.value.stage != AppUpdateStage.Checking) {
                onComplete(snapshot(currentVersion))
                return@launch
            }
            val startedHere = state.value.stage != AppUpdateStage.Checking
            if (startedHere) check()
            try {
                val settled = withTimeoutOrNull(timeoutMs) {
                    ui.first { it.stage != AppUpdateStage.Checking }
                }
                onComplete(snapshot(currentVersion, timedOut = settled == null))
            } catch (e: CancellationException) {
                if (startedHere && state.value.stage == AppUpdateStage.Checking) {
                    cancel()
                }
                throw e
            }
        }
        return { waitJob.cancel() }
    }

    fun performAssistantAction(action: String): Pair<Boolean, String> {
        if (!enabled) {
            return false to AppStrings.get(S.app_update_channel_unsupported)
        }
        return when (action) {
            "download" -> {
                val release = candidate
                if (release == null || state.value.stage != AppUpdateStage.Available) {
                    false to AppStrings.get(S.app_update_no_download)
                } else if (operation?.isActive == true) {
                    false to AppStrings.get(S.app_update_task_running)
                } else {
                    download()
                    true to AppStrings.get(S.app_update_download_started, release.version)
                }
            }
            "install" -> {
                if (!canInstall()) {
                    false to AppStrings.get(S.app_update_blocked_in_meeting)
                } else if (candidate == null || state.value.stage !in listOf(AppUpdateStage.Ready, AppUpdateStage.InstallerOpened)) {
                    false to AppStrings.get(S.app_update_not_downloaded)
                } else if (operation?.isActive == true) {
                    false to AppStrings.get(S.app_update_processing)
                } else {
                    install()
                    true to AppStrings.get(S.app_update_verifying_and_installing)
                }
            }
            "cancel" -> {
                if (operation?.isActive != true) {
                    false to AppStrings.get(S.app_update_nothing_to_cancel)
                } else {
                    cancel()
                    true to AppStrings.get(S.app_update_cancelled)
                }
            }
            else -> false to AppStrings.get(S.app_update_unsupported_action)
        }
    }

    private fun run(stage: AppUpdateStage, failed: AppUpdateUi, action: suspend (Long) -> Unit) {
        if (!enabled || operation?.isActive == true) return
        resumeAfterCancel = state.value
        val id = ++generation
        state.value = state.value.copy(stage = stage, message = null, progress = null)
        operation = scope.launch {
            try {
                action(id)
            } catch (e: CancellationException) {
                throw e
            } catch (_: Exception) {
                if (generation != id) return@launch
                val message = AppStrings.get(
                    when (stage) {
                        AppUpdateStage.Checking -> S.app_update_err_manifest
                        AppUpdateStage.Downloading -> S.app_update_err_download
                        else -> S.app_update_err_install
                    }
                )
                state.value = failed.copy(message = message)
            } catch (_: LinkageError) {
                if (generation != id) return@launch
                state.value = failed.copy(message = AppStrings.get(S.app_update_err_verifier_unavailable))
            }
        }
    }

    private fun open(intent: Intent) = context.startActivity(intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))

    private fun installed(): PackageInfo = context.packageManager.getPackageInfo(context.packageName, signingFlags())

    private fun signingFlags(): Int =
        if (Build.VERSION.SDK_INT >= 28) PackageManager.GET_SIGNING_CERTIFICATES else PackageManager.GET_SIGNATURES

    private fun versionCode(info: PackageInfo): Long =
        if (Build.VERSION.SDK_INT >= 28) info.longVersionCode else info.versionCode.toLong()

    private fun signer(info: PackageInfo): String? {
        val signatures = if (Build.VERSION.SDK_INT >= 28) info.signingInfo?.apkContentsSigners else info.signatures
        return signatures?.singleOrNull()?.let {
            MessageDigest.getInstance("SHA-256").digest(it.toByteArray()).updateHex()
        }
    }

    private fun installedSnapshot(): InstalledPackageSnapshot {
        installedProvider?.let { return it() }
        val current = installed()
        return InstalledPackageSnapshot(context.packageName, versionCode(current), signer(current))
    }

    private fun runArchiveVerification(file: File, release: AndroidUpdateManifest) {
        if (archiveVerifier != null) {
            archiveVerifier.invoke(file, release)
        } else {
            verifyPackage(file, release)
        }
    }

    private fun verifyPackage(file: File, release: AndroidUpdateManifest) {
        val current = installed()
        val archive = requireNotNull(context.packageManager.getPackageArchiveInfo(file.absolutePath, signingFlags()))
        require(archive.packageName == context.packageName && versionCode(archive) == release.versionCode &&
            archive.versionName == release.version && release.versionCode > versionCode(current) &&
            release.signer == signer(current) && release.signer == signer(archive))
    }

    private suspend fun <T> fetchStream(initial: HttpUrl, read: (Long, InputStream) -> T): T {
        val custom = streamFetcher
        if (custom != null) {
            val (contentLength, stream) = custom(initial)
            return stream.use { read(contentLength, it) }
        }
        return fetch(initial) { body ->
            read(body.contentLength(), body.byteStream())
        }
    }

    private suspend fun selectFreshestManifest(
        urls: List<HttpUrl>,
        installedCode: Long,
        fetchOne: suspend (HttpUrl) -> AndroidUpdateManifest,
    ): AndroidUpdateManifest {
        var best: AndroidUpdateManifest? = null
        for (url in urls) {
            try {
                val manifest = fetchOne(url)
                if (best == null || manifest.versionCode > best.versionCode ||
                    (manifest.versionCode == best.versionCode && manifest.publishedAtEpochSec > best.publishedAtEpochSec)
                ) {
                    best = manifest
                }
                if (manifest.versionCode > installedCode) {
                    return manifest
                }
            } catch (e: CancellationException) {
                throw e
            } catch (_: Exception) {
                // Product diagnostics must not contain response content, URLs, or filesystem paths.
            }
        }
        return best ?: throw IOException("No valid update source")
    }

    private suspend fun <T> firstUsable(urls: List<HttpUrl>, use: suspend (HttpUrl) -> T): T {
        for (url in urls) {
            try {
                return use(url)
            } catch (e: CancellationException) {
                throw e
            } catch (_: Exception) {
                // Product diagnostics must not contain response content, URLs, or filesystem paths.
            }
        }
        throw IOException("No valid update source")
    }

    private sealed interface Hop<out T> {
        data class Redirect(val target: HttpUrl) : Hop<Nothing>
        data class Content<T>(val value: T) : Hop<T>
    }

    private suspend fun <T> fetch(initial: HttpUrl, read: (okhttp3.ResponseBody) -> T): T {
        var url = initial
        repeat(5) {
            val request = Request.Builder().url(url).header("Accept-Encoding", "identity").build()
            when (val hop = exchange(request) { response ->
                when (response.code) {
                    301, 302, 303, 307, 308 -> {
                        val location = requireNotNull(response.header("Location"))
                        require(location.all { it in '!'..'~' && it != '\\' })
                        Hop.Redirect(updateUrl(URI(request.url.toString()).resolve(location).toString()))
                    }
                    200 -> Hop.Content(read(requireNotNull(response.body)))
                    else -> throw IOException("Update request failed")
                }
            }) {
                is Hop.Redirect -> url = hop.target
                is Hop.Content -> return hop.value
            }
        }
        throw IOException("Too many update redirects")
    }

    private suspend fun <T> exchange(request: Request, read: (Response) -> T): T =
        suspendCancellableCoroutine { continuation ->
            val call = client.newCall(request)
            continuation.invokeOnCancellation { call.cancel() }
            call.enqueue(object : Callback {
                override fun onFailure(call: Call, e: IOException) {
                    continuation.resumeWith(Result.failure(e))
                }

                override fun onResponse(call: Call, response: Response) {
                    continuation.resumeWith(runCatching { response.use(read) })
                }
            })
        }

    private fun readBounded(stream: InputStream, limit: Long, consume: (ByteArray, Int) -> Unit) {
        val buffer = ByteArray(64 * 1024)
        var bytes = 0L
        while (true) {
            val count = stream.read(buffer)
            if (count < 0) return
            bytes += count
            require(bytes <= limit)
            consume(buffer, count)
        }
    }
}
