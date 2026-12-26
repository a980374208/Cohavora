// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.os.Build
import com.cohavora.kernel.MediaEffectPluginNative
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.net.URL
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicLong
import java.util.concurrent.atomic.AtomicReference
import javax.net.ssl.HttpsURLConnection

enum class VirtualBackgroundModeUi(val wireName: String) {
    Off("off"),
    Blur("blur"),
    Image("image"),
    Plugin("plugin");

    companion object {
        fun fromWire(raw: String?): VirtualBackgroundModeUi = when (raw?.trim()?.lowercase()) {
            "blur", "1" -> Blur
            "image", "img", "2" -> Image
            "plugin", "external", "3" -> Plugin
            else -> Off
        }
    }
}

data class VirtualBackgroundConfigUi(
    val mode: VirtualBackgroundModeUi = VirtualBackgroundModeUi.Off,
    val blurStrength: Float = 0.65f,
    val imagePath: String = "",
    val edgeFeather: Float = 0.50f
) {
    fun normalized(): VirtualBackgroundConfigUi = copy(
        blurStrength = blurStrength.coerceIn(0f, 1f),
        imagePath = imagePath.trim(),
        edgeFeather = edgeFeather.coerceIn(0f, 1f)
    )
}

data class SkinBeautyConfigUi(
    val enabled: Boolean = false,
    val smooth: Float = 0f,
    val whiten: Float = 0f,
    val rosiness: Float = 0f,
    val sharpen: Float = 0f,
    val lutStrength: Float = 0f,
    val lutId: String = "",
    val backlight: Float = 0f,
    val underEye: Float = 0f,
    val teethWhiten: Float = 0f,
    val eyeBrighten: Float = 0f,
    val nasolabial: Float = 0f
) {
    val isIdentity: Boolean
        get() = !enabled || (
            smooth <= 1e-4f &&
                whiten <= 1e-4f &&
                rosiness <= 1e-4f &&
                sharpen <= 1e-4f &&
                lutStrength <= 1e-4f &&
                backlight <= 1e-4f &&
                underEye <= 1e-4f &&
                teethWhiten <= 1e-4f &&
                eyeBrighten <= 1e-4f &&
                nasolabial <= 1e-4f
            )

    fun normalized(): SkinBeautyConfigUi = copy(
        smooth = smooth.coerceIn(0f, 1f),
        whiten = whiten.coerceIn(0f, 1f),
        rosiness = rosiness.coerceIn(0f, 1f),
        sharpen = sharpen.coerceIn(0f, 1f),
        lutStrength = lutStrength.coerceIn(0f, 1f),
        lutId = lutId.trim(),
        backlight = backlight.coerceIn(0f, 1f),
        underEye = underEye.coerceIn(0f, 1f),
        teethWhiten = teethWhiten.coerceIn(0f, 1f),
        eyeBrighten = eyeBrighten.coerceIn(0f, 1f),
        nasolabial = nasolabial.coerceIn(0f, 1f)
    )
}

data class FaceReshapeConfigUi(
    val enabled: Boolean = false,
    val maxFaces: Int = 1,
    val slimFace: Float = 0f,
    val jawSlim: Float = 0f,
    val chinLength: Float = 0f,
    val eyeEnlarge: Float = 0f,
    val noseSlim: Float = 0f,
    val mouthWidth: Float = 0f,
    val forehead: Float = 0f,
    val browLift: Float = 0f
) {
    val isIdentity: Boolean
        get() = !enabled || (
            kotlin.math.abs(slimFace) <= 1e-4f &&
                kotlin.math.abs(jawSlim) <= 1e-4f &&
                kotlin.math.abs(chinLength) <= 1e-4f &&
                kotlin.math.abs(eyeEnlarge) <= 1e-4f &&
                kotlin.math.abs(noseSlim) <= 1e-4f &&
                kotlin.math.abs(mouthWidth) <= 1e-4f &&
                kotlin.math.abs(forehead) <= 1e-4f &&
                kotlin.math.abs(browLift) <= 1e-4f
            )

    fun normalized(): FaceReshapeConfigUi = copy(
        maxFaces = maxFaces.coerceIn(1, 2),
        slimFace = slimFace.coerceIn(0f, 1f),
        jawSlim = jawSlim.coerceIn(0f, 1f),
        chinLength = chinLength.coerceIn(-1f, 1f),
        eyeEnlarge = eyeEnlarge.coerceIn(0f, 1f),
        noseSlim = noseSlim.coerceIn(0f, 1f),
        mouthWidth = mouthWidth.coerceIn(-1f, 1f),
        forehead = forehead.coerceIn(-1f, 1f),
        browLift = browLift.coerceIn(-1f, 1f)
    )
}

data class ExternalPluginSelectionUi(
    val activePluginId: String = "",
    val active: Boolean = false,
    val pluginParamsJson: String = "{}"
)

data class VideoEffectConfigUi(
    val schemaVersion: Int = 1,
    val virtualBackground: VirtualBackgroundConfigUi = VirtualBackgroundConfigUi(),
    val beauty: SkinBeautyConfigUi = SkinBeautyConfigUi(),
    val reshape: FaceReshapeConfigUi = FaceReshapeConfigUi(),
    val externalPlugin: ExternalPluginSelectionUi = ExternalPluginSelectionUi()
) {
    val hasAnyActiveEffect: Boolean
        get() = virtualBackground.mode != VirtualBackgroundModeUi.Off ||
            !beauty.isIdentity ||
            !reshape.isIdentity ||
            (externalPlugin.active && externalPlugin.activePluginId.isNotBlank())

    fun normalized(): VideoEffectConfigUi = copy(
        schemaVersion = 1,
        virtualBackground = virtualBackground.normalized(),
        beauty = beauty.normalized(),
        reshape = reshape.normalized(),
        externalPlugin = externalPlugin.copy(
            activePluginId = externalPlugin.activePluginId.trim(),
            active = externalPlugin.active && externalPlugin.activePluginId.isNotBlank(),
            pluginParamsJson = externalPlugin.pluginParamsJson.ifBlank { "{}" }
        )
    )

    fun toJsonString(): String {
        val norm = normalized()
        val paramsObj = runCatching { JSONObject(norm.externalPlugin.pluginParamsJson) }
            .getOrElse { JSONObject() }
        return JSONObject().apply {
            put("schema_version", norm.schemaVersion)
            put("virtual_background", JSONObject().apply {
                put("mode", norm.virtualBackground.mode.wireName)
                put("blur_strength", norm.virtualBackground.blurStrength.toDouble())
                put("image_path", norm.virtualBackground.imagePath)
                put("edge_feather", norm.virtualBackground.edgeFeather.toDouble())
            })
            put("beauty", JSONObject().apply {
                put("enabled", norm.beauty.enabled)
                put("smooth", norm.beauty.smooth.toDouble())
                put("whiten", norm.beauty.whiten.toDouble())
                put("rosiness", norm.beauty.rosiness.toDouble())
                put("sharpen", norm.beauty.sharpen.toDouble())
                put("lut_strength", norm.beauty.lutStrength.toDouble())
                put("lut_id", norm.beauty.lutId)
                put("backlight", norm.beauty.backlight.toDouble())
                put("under_eye", norm.beauty.underEye.toDouble())
                put("teeth_whiten", norm.beauty.teethWhiten.toDouble())
                put("eye_brighten", norm.beauty.eyeBrighten.toDouble())
                put("nasolabial", norm.beauty.nasolabial.toDouble())
            })
            put("reshape", JSONObject().apply {
                put("enabled", norm.reshape.enabled)
                put("max_faces", norm.reshape.maxFaces)
                put("slim_face", norm.reshape.slimFace.toDouble())
                put("jaw_slim", norm.reshape.jawSlim.toDouble())
                put("chin_length", norm.reshape.chinLength.toDouble())
                put("eye_enlarge", norm.reshape.eyeEnlarge.toDouble())
                put("nose_slim", norm.reshape.noseSlim.toDouble())
                put("mouth_width", norm.reshape.mouthWidth.toDouble())
                put("forehead", norm.reshape.forehead.toDouble())
                put("brow_lift", norm.reshape.browLift.toDouble())
            })
            put("external_plugin", JSONObject().apply {
                put("active_plugin_id", norm.externalPlugin.activePluginId)
                put("active", norm.externalPlugin.active)
                put("plugin_params", paramsObj)
            })
        }.toString()
    }
}

enum class VirtualBackgroundPresetKind {
    Off,
    Blur,
    Image,
    Plugin
}

data class VirtualBackgroundPresetUi(
    val id: String,
    val title: String,
    val kind: VirtualBackgroundPresetKind,
    val imagePath: String = "",
    val pluginId: String = "",
    val swatchStartArgb: Long = 0xFF1E2634L,
    val swatchEndArgb: Long = 0xFF2B394FL,
    val isCustom: Boolean = false,
    val available: Boolean = true
)

data class PluginCatalogItemUi(
    val pluginId: String,
    val version: String,
    val moduleLabel: String,
    val capabilitiesMask: Int,
    val isBuiltin: Boolean,
    val isSignedVerified: Boolean,
    val active: Boolean,
    val e2eeBlocked: Boolean
) {
    val supportsAudio: Boolean get() = (capabilitiesMask and 1) != 0
    val supportsVideo: Boolean get() = (capabilitiesMask and 2) != 0
    val supportsInference: Boolean get() = (capabilitiesMask and 4) != 0
    val isTrustedForE2ee: Boolean get() = isBuiltin || isSignedVerified
}

enum class AudioDenoiseModeUi {
    Off,
    Rnnoise,
    Gtcrn,
    Plugin
}

enum class AudioNsBackendUi(val code: Int) {
    Disabled(MediaEffectPluginNative.AUDIO_NS_BACKEND_DISABLED),
    WebRtcHigh(MediaEffectPluginNative.AUDIO_NS_BACKEND_WEBRTC_HIGH),
    WebRtcFallback(MediaEffectPluginNative.AUDIO_NS_BACKEND_WEBRTC_FALLBACK),
    AiPlugin(MediaEffectPluginNative.AUDIO_NS_BACKEND_AI_PLUGIN);

    companion object {
        fun fromCode(code: Int): AudioNsBackendUi =
            entries.firstOrNull { it.code == code } ?: Disabled
    }
}

data class AudioUplinkDiagnosticsUi(
    val activeNsBackend: AudioNsBackendUi = AudioNsBackendUi.Disabled,
    val framesProcessed: Long = 0L,
    val framesFailed: Long = 0L,
    val framesBypassed: Long = 0L,
    val lockWaitP50Us: Long = 0L,
    val lockWaitP99Us: Long = 0L,
    val lockWaitMaxUs: Long = 0L,
    val frameTimeP50Us: Long = 0L,
    val frameTimeP99Us: Long = 0L,
    val frameTimeMaxUs: Long = 0L,
    val auxSinkP50Us: Long = 0L,
    val auxSinkP99Us: Long = 0L,
    val auxSinkMaxUs: Long = 0L,
    val pluginErrors: Long = 0L,
    val pluginFaulted: Boolean = false
)

data class VideoEffectDiagnosticsUi(
    val activationMode: String = "inactive",
    val backendKind: String = "unknown",
    val hardwareAccelerated: Boolean = false,
    val packDownloading: Boolean = false,
    val realModelActive: Boolean = false,
    val circuitBroken: Boolean = false
) {
    companion object {
        fun fromJson(raw: String?): VideoEffectDiagnosticsUi? {
            val text = raw?.trim().orEmpty()
            if (text.isEmpty()) return null
            val obj = runCatching { JSONObject(text) }.getOrNull() ?: return null
            return VideoEffectDiagnosticsUi(
                activationMode = obj.optString("activation_mode", "inactive"),
                backendKind = obj.optString("backend_kind", "unknown"),
                hardwareAccelerated = obj.optBoolean("hardware_accelerated", false),
                packDownloading = obj.optBoolean("pack_downloading", false),
                realModelActive = obj.optBoolean("real_model_active", false),
                circuitBroken = obj.optBoolean("circuit_broken", false)
            )
        }
    }
}

data class MediaEffectsUiState(
    val runtimeBound: Boolean = false,
    val videoSourceAttached: Boolean = false,
    val audioSourceBound: Boolean = false,
    val e2eeRequired: Boolean = false,
    val videoConfig: VideoEffectConfigUi = VideoEffectConfigUi(),
    val virtualBgPresets: List<VirtualBackgroundPresetUi> = MediaEffectsController.defaultVirtualBgPresets(),
    val catalog: List<PluginCatalogItemUi> = emptyList(),
    val selectedSchemaPluginId: String? = null,
    val selectedSchemaJson: String? = null,
    val audioDenoiseMode: AudioDenoiseModeUi = AudioDenoiseModeUi.Gtcrn,
    val activeAudioPluginId: String = MediaEffectsController.BUILTIN_AUDIO_DENOISE_PLUGIN_ID,
    val last3aDirective: MicrophoneCapturer.Platform3aDirective = MicrophoneCapturer.Platform3aDirective(),
    val audioDiagnostics: AudioUplinkDiagnosticsUi? = null,
    val lastImportedPackId: String? = null,
    val e2eeBlockedPluginId: String? = null,
    val lastActionStatus: Int = MediaEffectsController.COHAVORA_STATUS_OK,
    val lastActionMessage: String? = null,
    val lastActionError: Boolean = false,
    val videoDiagnosticsJson: String? = null,
    val videoDiagnostics: VideoEffectDiagnosticsUi? = null
)

/**
 * Single-source-of-truth controller driving `MediaEffectPluginNative` (C++ `cohavora_kernel_c` /
 * `cohavora_business_core` / `PluginHost` / `VideoEffectController` / `AudioSource`) into
 * reactive `StateFlow` streams. Zero Kotlin fallback denoise/effect state machines.
 */
class MediaEffectsController(
    private val ioDispatcher: CoroutineDispatcher = Dispatchers.IO
) {
    companion object {
        const val COHAVORA_STATUS_OK = 0
        const val COHAVORA_STATUS_INVALID_ARGUMENT = 1
        const val COHAVORA_STATUS_INVALID_STATE = 2
        const val COHAVORA_STATUS_INIT_FAILED = 3
        const val COHAVORA_STATUS_E2EE_FAILED = 11
        const val COHAVORA_STATUS_UNSUPPORTED = 13
        const val COHAVORA_STATUS_QUEUE_FULL = 14
        const val COHAVORA_STATUS_NOT_FOUND = 15

        const val BUILTIN_AUDIO_DENOISE_PLUGIN_ID = "cohavora.builtin.audio_denoise"
        const val BUILTIN_VIDEO_EFFECT_SCHEMA_ID = "builtin.video_effect"
        const val BUILTIN_VISION_EFFECT_PACK_ID = "cohavora.vision.effects.v1"

        private const val MAX_CUSTOM_BG_WIDTH = 1280
        private const val MAX_CUSTOM_BG_HEIGHT = 720
        private const val MAX_PACK_DOWNLOAD_BYTES = 32L * 1024L * 1024L
        private const val MAX_PACK_REDIRECTS = 5
        private const val PACK_DOWNLOAD_CONNECT_TIMEOUT_MS = 15_000
        private const val PACK_DOWNLOAD_READ_TIMEOUT_MS = 30_000
        private const val PACK_CANCEL_POLL_INTERVAL_MS = 100L
        private const val PACK_DOWNLOAD_BUFFER_BYTES = 16 * 1024

        private val packDownloadHandlerRegistered = AtomicBoolean(false)
        private val packDownloadHandler = MediaEffectPluginNative.PackDownloadHandler { downloadUrl, destPath, cancelToken ->
            val pollCancel = cancelToken > 0L
            downloadPackWithHttps(
                downloadUrl = downloadUrl.orEmpty(),
                destPath = destPath.orEmpty(),
                isCancelled = if (pollCancel) {
                    { MediaEffectPluginNative.isPackDownloadCancelled(cancelToken) }
                } else {
                    { false }
                },
                enableCancelWatcher = pollCancel,
            )
        }

        private fun ensurePackDownloadHandlerRegistered() {
            if (!packDownloadHandlerRegistered.compareAndSet(false, true)) return
            val st = runCatching {
                MediaEffectPluginNative.setPackDownloadHandler(packDownloadHandler)
            }.onFailure { if (it is Error) throw it }.getOrDefault(COHAVORA_STATUS_INIT_FAILED)
            if (st != COHAVORA_STATUS_OK) {
                packDownloadHandlerRegistered.set(false)
            }
        }

        private fun safeIsCancelled(check: () -> Boolean): Boolean =
            runCatching { check() }.getOrDefault(true)

        private fun moveFileAtomically(tempFile: File, destFile: File): Boolean {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                try {
                    java.nio.file.Files.move(
                        tempFile.toPath(),
                        destFile.toPath(),
                        java.nio.file.StandardCopyOption.REPLACE_EXISTING,
                        java.nio.file.StandardCopyOption.ATOMIC_MOVE,
                    )
                    return true
                } catch (_: Exception) {
                    // Fall through to POSIX renameTo / non-atomic replace.
                }
            }
            if (tempFile.renameTo(destFile)) {
                return true
            }
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                return try {
                    java.nio.file.Files.move(
                        tempFile.toPath(),
                        destFile.toPath(),
                        java.nio.file.StandardCopyOption.REPLACE_EXISTING,
                    )
                    true
                } catch (_: Exception) {
                    false
                }
            }
            return false
        }

        internal fun downloadPackWithHttps(
            downloadUrl: String,
            destPath: String,
            isCancelled: () -> Boolean,
            enableCancelWatcher: Boolean = true,
        ): String? {
            val trimmedUrl = downloadUrl.trim()
            val trimmedDest = destPath.trim()
            if (trimmedUrl.isEmpty()) return "invalid_url"
            if (trimmedDest.isEmpty()) return "invalid_dest"

            var currentUrl = runCatching { URL(trimmedUrl) }.getOrNull() ?: return "invalid_url"
            if (!currentUrl.protocol.equals("https", ignoreCase = true) || currentUrl.host.isNullOrBlank()) {
                return "insecure_url"
            }

            val destFile = File(trimmedDest)
            val parentDir = destFile.parentFile ?: return "invalid_dest"
            if (!parentDir.exists() && !parentDir.mkdirs()) {
                return "io_error"
            }

            val activeConn = AtomicReference<HttpsURLConnection?>(null)
            val cancelled = AtomicBoolean(false)
            val watcherDone = AtomicBoolean(false)
            val waitObj = Object()
            var tempFile: File? = null
            var moved = false

            val watcher = if (enableCancelWatcher) {
                Thread({
                    while (!watcherDone.get()) {
                        if (safeIsCancelled(isCancelled)) {
                            cancelled.set(true)
                            runCatching { activeConn.get()?.disconnect() }
                            break
                        }
                        synchronized(waitObj) {
                            if (!watcherDone.get()) {
                                runCatching { waitObj.wait(PACK_CANCEL_POLL_INTERVAL_MS) }
                            }
                        }
                    }
                }, "chv-pack-dl-cancel").apply {
                    isDaemon = true
                    start()
                }
            } else {
                null
            }

            try {
                var hops = 0
                var conn: HttpsURLConnection? = null
                while (true) {
                    if (cancelled.get() || safeIsCancelled(isCancelled)) {
                        return "cancelled"
                    }
                    if (!currentUrl.protocol.equals("https", ignoreCase = true) || currentUrl.host.isNullOrBlank()) {
                        return if (hops == 0) "insecure_url" else "insecure_redirect"
                    }
                    val opened = runCatching { currentUrl.openConnection() as? HttpsURLConnection }.getOrNull()
                        ?: return "insecure_url"
                    opened.instanceFollowRedirects = false
                    opened.useCaches = false
                    opened.connectTimeout = PACK_DOWNLOAD_CONNECT_TIMEOUT_MS
                    opened.readTimeout = PACK_DOWNLOAD_READ_TIMEOUT_MS
                    opened.requestMethod = "GET"
                    activeConn.set(opened)
                    if (cancelled.get() || safeIsCancelled(isCancelled)) {
                        opened.disconnect()
                        return "cancelled"
                    }
                    val statusCode = opened.responseCode
                    if (cancelled.get() || safeIsCancelled(isCancelled)) {
                        opened.disconnect()
                        return "cancelled"
                    }
                    if (statusCode == 301 || statusCode == 302 || statusCode == 303 ||
                        statusCode == 307 || statusCode == 308
                    ) {
                        val location = opened.getHeaderField("Location")?.trim().orEmpty()
                        activeConn.compareAndSet(opened, null)
                        opened.disconnect()
                        if (location.isEmpty()) return "invalid_redirect"
                        if (hops >= MAX_PACK_REDIRECTS) return "too_many_redirects"
                        val nextUrl = runCatching { URL(currentUrl, location) }.getOrNull()
                            ?: return "invalid_redirect"
                        if (!nextUrl.protocol.equals("https", ignoreCase = true) || nextUrl.host.isNullOrBlank()) {
                            return "insecure_redirect"
                        }
                        currentUrl = nextUrl
                        hops += 1
                        continue
                    }
                    if (statusCode != HttpsURLConnection.HTTP_OK) {
                        activeConn.compareAndSet(opened, null)
                        opened.disconnect()
                        return "http_error_$statusCode"
                    }
                    conn = opened
                    break
                }

                val finalConn = conn ?: return "network_error"
                val contentLength = finalConn.contentLengthLong
                if (contentLength > MAX_PACK_DOWNLOAD_BYTES) {
                    return "pack_too_large"
                }

                val outTemp = File(parentDir, "${destFile.name}.${System.nanoTime()}.tmp")
                tempFile = outTemp
                var totalBytes = 0L
                val buffer = ByteArray(PACK_DOWNLOAD_BUFFER_BYTES)
                finalConn.inputStream.use { input ->
                    FileOutputStream(outTemp).use { output ->
                        while (true) {
                            if (cancelled.get() || safeIsCancelled(isCancelled)) {
                                return "cancelled"
                            }
                            val read = input.read(buffer)
                            if (read < 0) break
                            if (read == 0) continue
                            totalBytes += read.toLong()
                            if (totalBytes > MAX_PACK_DOWNLOAD_BYTES) {
                                return "pack_too_large"
                            }
                            output.write(buffer, 0, read)
                        }
                        output.flush()
                        runCatching { output.fd.sync() }
                    }
                }
                if (cancelled.get() || safeIsCancelled(isCancelled)) {
                    return "cancelled"
                }
                if (!moveFileAtomically(outTemp, destFile)) {
                    return "rename_failed"
                }
                moved = true
                return null
            } catch (_: IOException) {
                return if (cancelled.get() || safeIsCancelled(isCancelled)) "cancelled" else "network_error"
            } catch (_: SecurityException) {
                return "network_error"
            } catch (_: Exception) {
                return if (cancelled.get() || safeIsCancelled(isCancelled)) "cancelled" else "io_error"
            } finally {
                watcherDone.set(true)
                synchronized(waitObj) { waitObj.notifyAll() }
                watcher?.let { runCatching { it.join(500L) } }
                activeConn.getAndSet(null)?.let { runCatching { it.disconnect() } }
                if (!moved) {
                    tempFile?.let { runCatching { it.delete() } }
                }
            }
        }

        fun defaultVirtualBgPresets(): List<VirtualBackgroundPresetUi> = listOf(
            VirtualBackgroundPresetUi(
                id = "vb:off",
                title = "None",
                kind = VirtualBackgroundPresetKind.Off,
                swatchStartArgb = 0xFF1E2634L,
                swatchEndArgb = 0xFF283447L
            ),
            VirtualBackgroundPresetUi(
                id = "vb:blur",
                title = "Blur",
                kind = VirtualBackgroundPresetKind.Blur,
                swatchStartArgb = 0xFF24455EL,
                swatchEndArgb = 0xFF3E6F8EL
            ),
            VirtualBackgroundPresetUi(
                id = "preset:studio_blue",
                title = "Soft Studio",
                kind = VirtualBackgroundPresetKind.Image,
                imagePath = "preset://studio_blue",
                swatchStartArgb = 0xFF234E70L,
                swatchEndArgb = 0xFF4C86B5L
            ),
            VirtualBackgroundPresetUi(
                id = "preset:warm_office",
                title = "Warm Office",
                kind = VirtualBackgroundPresetKind.Image,
                imagePath = "preset://warm_office",
                swatchStartArgb = 0xFF6A4C3BL,
                swatchEndArgb = 0xFFC28E6BL
            ),
            VirtualBackgroundPresetUi(
                id = "preset:mint_glass",
                title = "Mint Glass",
                kind = VirtualBackgroundPresetKind.Image,
                imagePath = "preset://mint_glass",
                swatchStartArgb = 0xFF1D5B4FL,
                swatchEndArgb = 0xFF56AB91L
            )
        )
    }

    private val lock = Any()
    private val scope = CoroutineScope(SupervisorJob() + ioDispatcher)
    private val bindGen = AtomicLong(0L)

    @Volatile
    private var boundRuntimeHandle: Long = 0L

    private val attachedVideoSourceHandles = LinkedHashSet<Long>()

    @Volatile
    private var boundAudioSourceHandle: Long = 0L

    private val _state = MutableStateFlow(MediaEffectsUiState())
    val state: StateFlow<MediaEffectsUiState> = _state.asStateFlow()

    fun bindRuntime(
        runtimeHandle: Long,
        e2eeRequired: Boolean = false,
        packDirPath: String? = null,
        inferenceRuntimeDirs: String? = null
    ): Boolean {
        if (runtimeHandle == 0L) return false
        bindGen.incrementAndGet()
        synchronized(lock) {
            boundRuntimeHandle = runtimeHandle
        }
        ensurePackDownloadHandlerRegistered()
        if (!inferenceRuntimeDirs.isNullOrBlank()) {
            MediaEffectPluginNative.setInferenceRuntimeDirs(runtimeHandle, inferenceRuntimeDirs)
        }
        MediaEffectPluginNative.setE2eeRequired(runtimeHandle, e2eeRequired)
        _state.update {
            it.copy(
                runtimeBound = true,
                e2eeRequired = e2eeRequired,
                e2eeBlockedPluginId = null,
                lastActionError = false,
                lastActionMessage = null
            )
        }
        if (!packDirPath.isNullOrBlank()) {
            registerPackDir(packDirPath)
        }
        syncVideoConfigFromNative()
        refreshCatalog()
        return true
    }

    fun setE2eeRequired(required: Boolean) {
        val runtime = boundRuntimeHandle
        _state.update { cur ->
            val updatedCatalog = cur.catalog.map { entry ->
                entry.copy(e2eeBlocked = required && !entry.isTrustedForE2ee)
            }
            cur.copy(
                e2eeRequired = required,
                catalog = updatedCatalog,
                e2eeBlockedPluginId = if (required) cur.e2eeBlockedPluginId else null
            )
        }
        if (runtime != 0L) {
            MediaEffectPluginNative.setE2eeRequired(runtime, required)
        }
        if (runtime != 0L && required) {
            val activeExternal = _state.value.catalog.firstOrNull {
                it.active && !it.isTrustedForE2ee
            }
            if (activeExternal != null) {
                MediaEffectPluginNative.setPluginActive(runtime, activeExternal.pluginId, false, true)
                _state.update { it.copy(e2eeBlockedPluginId = activeExternal.pluginId) }
                refreshCatalog()
                syncVideoConfigFromNative()
            }
            val audioHandle = boundAudioSourceHandle
            if (audioHandle != 0L) {
                refresh3aDirective(audioHandle)
                refreshAudioDiagnostics(audioHandle)
            }
        }
    }

    fun attachVideoSource(videoSourceHandle: Long): Boolean {
        val runtime = boundRuntimeHandle
        if (runtime == 0L || videoSourceHandle == 0L) return false
        synchronized(lock) {
            if (videoSourceHandle in attachedVideoSourceHandles) {
                return true
            }
        }
        val st = MediaEffectPluginNative.attachVideoEffectSource(runtime, videoSourceHandle)
        if (st == COHAVORA_STATUS_OK) {
            synchronized(lock) {
                attachedVideoSourceHandles.add(videoSourceHandle)
            }
            _state.update { it.copy(videoSourceAttached = true, lastActionStatus = st, lastActionError = false) }
            return true
        }
        _state.update { it.copy(lastActionStatus = st, lastActionError = true) }
        return false
    }

    fun detachVideoSource(videoSourceHandle: Long = 0L): Boolean {
        val runtime = boundRuntimeHandle
        val target = synchronized(lock) {
            if (videoSourceHandle != 0L) videoSourceHandle else attachedVideoSourceHandles.lastOrNull() ?: 0L
        }
        if (runtime == 0L || target == 0L) return false
        val st = MediaEffectPluginNative.detachVideoEffectSource(runtime, target)
        val stillAttached = synchronized(lock) {
            attachedVideoSourceHandles.remove(target)
            attachedVideoSourceHandles.isNotEmpty()
        }
        _state.update { it.copy(videoSourceAttached = stillAttached, lastActionStatus = st) }
        return st == COHAVORA_STATUS_OK
    }

    fun bindAudioSource(
        audioSourceHandle: Long,
        applyCurrentMode: Boolean = true
    ): Boolean {
        if (audioSourceHandle == 0L) return false
        synchronized(lock) {
            boundAudioSourceHandle = audioSourceHandle
        }
        _state.update { it.copy(audioSourceBound = true) }
        if (applyCurrentMode) {
            val cur = _state.value
            setAudioDenoiseMode(cur.audioDenoiseMode, cur.activeAudioPluginId)
        } else {
            refresh3aDirective(audioSourceHandle)
            refreshAudioDiagnostics(audioSourceHandle)
        }
        return true
    }

    fun unbindAudioSource() {
        synchronized(lock) {
            boundAudioSourceHandle = 0L
        }
        _state.update {
            it.copy(
                audioSourceBound = false,
                audioDiagnostics = null,
                last3aDirective = MicrophoneCapturer.Platform3aDirective()
            )
        }
    }

    fun registerPackDir(dirPath: String): Boolean {
        val runtime = boundRuntimeHandle
        if (runtime == 0L || dirPath.isBlank()) return false
        val st = MediaEffectPluginNative.registerPackDir(runtime, dirPath)
        _state.update {
            it.copy(
                lastActionStatus = st,
                lastActionError = st != COHAVORA_STATUS_OK
            )
        }
        if (st == COHAVORA_STATUS_OK) {
            refreshCatalog()
        }
        return st == COHAVORA_STATUS_OK
    }

    fun importChvpack(
        chvpackPath: String,
        requireE2eeSignature: Boolean = _state.value.e2eeRequired
    ): String? {
        val runtime = boundRuntimeHandle
        if (runtime == 0L || chvpackPath.isBlank()) {
            _state.update {
                it.copy(
                    lastActionStatus = COHAVORA_STATUS_INVALID_STATE,
                    lastActionError = true,
                    lastActionMessage = "Runtime not bound or invalid pack path"
                )
            }
            return null
        }
        val packId = MediaEffectPluginNative.importChvpack(runtime, chvpackPath, requireE2eeSignature)
        if (!packId.isNullOrBlank()) {
            _state.update {
                it.copy(
                    lastImportedPackId = packId,
                    lastActionStatus = COHAVORA_STATUS_OK,
                    lastActionError = false,
                    lastActionMessage = packId
                )
            }
            refreshCatalog()
            return packId
        }
        _state.update {
            it.copy(
                lastActionStatus = if (requireE2eeSignature) COHAVORA_STATUS_E2EE_FAILED else COHAVORA_STATUS_INVALID_ARGUMENT,
                lastActionError = true,
                lastActionMessage = if (requireE2eeSignature) {
                    "Pack signature verification failed for E2EE meeting"
                } else {
                    "Failed to import .chvpack"
                }
            )
        }
        return null
    }

    fun importChvpackAsync(
        chvpackPath: String,
        requireE2eeSignature: Boolean = _state.value.e2eeRequired,
        onComplete: ((String?) -> Unit)? = null
    ) {
        val gen = bindGen.get()
        scope.launch {
            val packId = importChvpack(chvpackPath, requireE2eeSignature)
            if (bindGen.get() == gen) {
                withContext(Dispatchers.Main.immediate) {
                    onComplete?.invoke(packId)
                }
            }
        }
    }

    fun refreshCatalog(): List<PluginCatalogItemUi> {
        val runtime = boundRuntimeHandle
        if (runtime == 0L) return emptyList()
        val raw = MediaEffectPluginNative.listCatalogJson(runtime).orEmpty()
        val e2eeReq = _state.value.e2eeRequired
        val parsed = parseCatalogJson(raw, e2eeReq)
        _state.update { cur ->
            val activeVideo = parsed.firstOrNull { it.active && it.supportsVideo }
            val nextPresets = syncPluginPreset(cur.virtualBgPresets, activeVideo)
            cur.copy(
                catalog = parsed,
                virtualBgPresets = nextPresets
            )
        }
        return parsed
    }

    fun loadSchema(pluginId: String = BUILTIN_VIDEO_EFFECT_SCHEMA_ID): String? {
        val runtime = boundRuntimeHandle
        if (runtime == 0L || pluginId.isBlank()) return null
        val schema = MediaEffectPluginNative.getSchemaJson(runtime, pluginId)
        _state.update { cur ->
            cur.copy(
                selectedSchemaPluginId = pluginId,
                selectedSchemaJson = schema
            )
        }
        return schema
    }

    fun setPluginActive(pluginId: String, active: Boolean): Int {
        val runtime = boundRuntimeHandle
        if (runtime == 0L || pluginId.isBlank()) return COHAVORA_STATUS_INVALID_STATE
        val e2eeReq = _state.value.e2eeRequired
        val st = MediaEffectPluginNative.setPluginActive(runtime, pluginId, active, e2eeReq)
        if (st == COHAVORA_STATUS_E2EE_FAILED) {
            _state.update {
                it.copy(
                    e2eeBlockedPluginId = pluginId,
                    lastActionStatus = st,
                    lastActionError = true,
                    lastActionMessage = "Unsigned plugin blocked in E2EE-required meeting: $pluginId"
                )
            }
            refreshCatalog()
            return st
        }
        if (st == COHAVORA_STATUS_OK) {
            _state.update {
                it.copy(
                    e2eeBlockedPluginId = null,
                    lastActionStatus = st,
                    lastActionError = false,
                    lastActionMessage = null
                )
            }
            refreshCatalog()
            syncVideoConfigFromNative()
            if (active) {
                loadSchema(pluginId)
            }
        } else {
            _state.update {
                it.copy(
                    lastActionStatus = st,
                    lastActionError = true,
                    lastActionMessage = "Plugin operation failed ($st)"
                )
            }
        }
        return st
    }

    fun syncVideoConfigFromNative(): VideoEffectConfigUi? {
        val runtime = boundRuntimeHandle
        if (runtime == 0L) return null
        val jsonStr = MediaEffectPluginNative.getVideoEffectConfigJson(runtime) ?: return null
        val parsed = parseVideoEffectConfigJson(jsonStr) ?: return null
        _state.update { it.copy(videoConfig = parsed) }
        return parsed
    }

    fun setVideoEffectConfig(config: VideoEffectConfigUi): Boolean {
        val normalized = config.normalized()
        val runtime = boundRuntimeHandle
        if (runtime == 0L) {
            _state.update { it.copy(videoConfig = normalized) }
            return false
        }
        val st = MediaEffectPluginNative.setVideoEffectConfigJson(runtime, normalized.toJsonString())
        if (st == COHAVORA_STATUS_OK) {
            val synced = syncVideoConfigFromNative() ?: normalized
            _state.update {
                it.copy(
                    videoConfig = synced,
                    lastActionStatus = st,
                    lastActionError = false
                )
            }
            return true
        }
        _state.update {
            it.copy(
                lastActionStatus = st,
                lastActionError = true
            )
        }
        return false
    }

    inline fun updateVideoEffectConfig(transform: (VideoEffectConfigUi) -> VideoEffectConfigUi): Boolean {
        val next = transform(state.value.videoConfig)
        return setVideoEffectConfig(next)
    }

    fun configureVisionPackDownload(
        packId: String = BUILTIN_VISION_EFFECT_PACK_ID,
        downloadUrl: String = "",
        destChvpackPath: String
    ): Boolean {
        val runtime = boundRuntimeHandle
        if (runtime == 0L || destChvpackPath.isBlank()) return false
        val st = MediaEffectPluginNative.configurePackDownload(
            runtime,
            packId.trim().ifBlank { BUILTIN_VISION_EFFECT_PACK_ID },
            downloadUrl.trim(),
            destChvpackPath.trim()
        )
        _state.update {
            it.copy(
                lastActionStatus = st,
                lastActionError = st != COHAVORA_STATUS_OK
            )
        }
        return st == COHAVORA_STATUS_OK
    }

    fun triggerVisionPackDownload(packId: String = BUILTIN_VISION_EFFECT_PACK_ID): Boolean {
        val runtime = boundRuntimeHandle
        if (runtime == 0L) return false
        val st = MediaEffectPluginNative.triggerPackDownload(
            runtime,
            packId.trim().ifBlank { BUILTIN_VISION_EFFECT_PACK_ID }
        )
        _state.update {
            it.copy(
                lastActionStatus = st,
                lastActionError = st != COHAVORA_STATUS_OK
            )
        }
        return st == COHAVORA_STATUS_OK
    }

    fun setCustomBackgroundRgba(
        rgba: ByteArray?,
        width: Int,
        height: Int,
        strideBytes: Int = if (width > 0) width * 4 else 0,
        sourceKey: String = ""
    ): Boolean {
        val runtime = boundRuntimeHandle
        if (runtime == 0L) return false
        val st = MediaEffectPluginNative.setVideoEffectBackgroundRgba(
            runtime,
            rgba,
            if (rgba == null) 0 else width,
            if (rgba == null) 0 else height,
            if (rgba == null) 0 else strideBytes,
            sourceKey
        )
        return st == COHAVORA_STATUS_OK
    }

    fun setCustomLutRgba(
        rgba: ByteArray?,
        width: Int,
        height: Int,
        strideBytes: Int = if (width > 0) width * 4 else 0
    ): Boolean {
        val runtime = boundRuntimeHandle
        if (runtime == 0L) return false
        val st = MediaEffectPluginNative.setVideoEffectLutRgba(
            runtime,
            rgba,
            if (rgba == null) 0 else width,
            if (rgba == null) 0 else height,
            if (rgba == null) 0 else strideBytes
        )
        return st == COHAVORA_STATUS_OK
    }

    fun getVideoEffectDiagnosticsJson(): String? {
        val runtime = boundRuntimeHandle
        if (runtime == 0L) return null
        val json = MediaEffectPluginNative.getVideoEffectDiagnosticsJson(runtime)
        val parsed = VideoEffectDiagnosticsUi.fromJson(json)
        _state.update { it.copy(videoDiagnosticsJson = json, videoDiagnostics = parsed) }
        return json
    }

    fun selectVirtualBackgroundPreset(preset: VirtualBackgroundPresetUi): Boolean {
        return when (preset.kind) {
            VirtualBackgroundPresetKind.Off -> {
                setCustomBackgroundRgba(null, 0, 0, 0, "")
                updateVideoEffectConfig { cfg ->
                    cfg.copy(virtualBackground = cfg.virtualBackground.copy(mode = VirtualBackgroundModeUi.Off))
                }
            }
            VirtualBackgroundPresetKind.Blur -> {
                setCustomBackgroundRgba(null, 0, 0, 0, "")
                updateVideoEffectConfig { cfg ->
                    cfg.copy(virtualBackground = cfg.virtualBackground.copy(mode = VirtualBackgroundModeUi.Blur))
                }
            }
            VirtualBackgroundPresetKind.Image -> {
                val path = preset.imagePath.trim()
                val updated = updateVideoEffectConfig { cfg ->
                    cfg.copy(
                        virtualBackground = cfg.virtualBackground.copy(
                            mode = VirtualBackgroundModeUi.Image,
                            imagePath = path
                        )
                    )
                }
                if (path.isEmpty() || path.startsWith("preset://")) {
                    setCustomBackgroundRgba(null, 0, 0, 0, "")
                } else {
                    decodeAndUploadCustomBackgroundAsync(path)
                }
                updated
            }
            VirtualBackgroundPresetKind.Plugin -> {
                setCustomBackgroundRgba(null, 0, 0, 0, "")
                val targetPlugin = preset.pluginId.ifBlank { _state.value.videoConfig.externalPlugin.activePluginId }
                if (targetPlugin.isNotBlank()) {
                    val actSt = setPluginActive(targetPlugin, true)
                    if (actSt != COHAVORA_STATUS_OK) return false
                }
                updateVideoEffectConfig { cfg ->
                    cfg.copy(
                        virtualBackground = cfg.virtualBackground.copy(mode = VirtualBackgroundModeUi.Plugin),
                        externalPlugin = cfg.externalPlugin.copy(
                            activePluginId = targetPlugin,
                            active = targetPlugin.isNotBlank()
                        )
                    )
                }
            }
        }
    }

    fun addCustomVirtualBackground(imagePath: String, title: String? = null): VirtualBackgroundPresetUi? {
        val cleanPath = imagePath.trim()
        if (cleanPath.isEmpty()) return null
        val id = "custom:$cleanPath"
        val displayTitle = title?.takeIf { it.isNotBlank() }
            ?: cleanPath.substringAfterLast('/').substringAfterLast('\\').ifBlank { "Custom" }
        val preset = VirtualBackgroundPresetUi(
            id = id,
            title = displayTitle,
            kind = VirtualBackgroundPresetKind.Image,
            imagePath = cleanPath,
            swatchStartArgb = 0xFF28415CL,
            swatchEndArgb = 0xFF426A94L,
            isCustom = true,
            available = true
        )
        _state.update { cur ->
            val withoutDup = cur.virtualBgPresets.filterNot { it.id == id }
            cur.copy(virtualBgPresets = withoutDup + preset)
        }
        selectVirtualBackgroundPreset(preset)
        return preset
    }

    fun removeCustomVirtualBackground(presetId: String) {
        val current = _state.value
        val target = current.virtualBgPresets.firstOrNull { it.id == presetId && it.isCustom } ?: return
        _state.update { cur ->
            cur.copy(virtualBgPresets = cur.virtualBgPresets.filterNot { it.id == presetId })
        }
        if (current.videoConfig.virtualBackground.mode == VirtualBackgroundModeUi.Image &&
            current.videoConfig.virtualBackground.imagePath == target.imagePath
        ) {
            setCustomBackgroundRgba(null, 0, 0, 0, "")
            updateVideoEffectConfig { cfg ->
                cfg.copy(
                    virtualBackground = cfg.virtualBackground.copy(
                        mode = VirtualBackgroundModeUi.Off,
                        imagePath = ""
                    )
                )
            }
        }
    }

    fun resetBeauty(): Boolean {
        setCustomLutRgba(null, 0, 0, 0)
        return updateVideoEffectConfig { cfg ->
            cfg.copy(beauty = SkinBeautyConfigUi())
        }
    }

    fun resetReshape(): Boolean = updateVideoEffectConfig { cfg ->
        cfg.copy(reshape = FaceReshapeConfigUi())
    }

    fun resetAllVideoEffects(): Boolean {
        setCustomBackgroundRgba(null, 0, 0, 0, "")
        setCustomLutRgba(null, 0, 0, 0)
        return setVideoEffectConfig(VideoEffectConfigUi())
    }

    fun updateExternalPluginParamsJson(pluginId: String, paramsJson: String): Boolean {
        val cleanObj = runCatching { JSONObject(paramsJson) }.getOrNull() ?: return false
        val targetPlugin = pluginId.trim().ifBlank { _state.value.videoConfig.externalPlugin.activePluginId }
        if (targetPlugin == BUILTIN_VIDEO_EFFECT_SCHEMA_ID) {
            val runtime = boundRuntimeHandle
            if (runtime == 0L) return false
            val st = MediaEffectPluginNative.setVideoEffectConfigJson(runtime, cleanObj.toString())
            if (st == COHAVORA_STATUS_OK) {
                syncVideoConfigFromNative()
                return true
            }
            return false
        }
        if (targetPlugin == _state.value.activeAudioPluginId ||
            _state.value.catalog.any { it.pluginId == targetPlugin && it.supportsAudio && !it.supportsVideo }
        ) {
            return setAudioDenoiseMode(AudioDenoiseModeUi.Plugin, targetPlugin, cleanObj.toString())
        }
        return updateVideoEffectConfig { cfg ->
            cfg.copy(
                externalPlugin = cfg.externalPlugin.copy(
                    activePluginId = targetPlugin.ifBlank { cfg.externalPlugin.activePluginId },
                    pluginParamsJson = cleanObj.toString()
                )
            )
        }
    }

    fun setAudioDenoiseMode(
        mode: AudioDenoiseModeUi,
        pluginId: String? = null,
        optionsJson: String? = null
    ): Boolean {
        val audioHandle = boundAudioSourceHandle
        val resolvedPluginId = when (mode) {
            AudioDenoiseModeUi.Off -> ""
            AudioDenoiseModeUi.Rnnoise, AudioDenoiseModeUi.Gtcrn -> BUILTIN_AUDIO_DENOISE_PLUGIN_ID
            AudioDenoiseModeUi.Plugin -> pluginId?.trim().takeUnless { it.isNullOrEmpty() }
                ?: _state.value.catalog.firstOrNull { it.supportsAudio && !it.isBuiltin }?.pluginId
                ?: BUILTIN_AUDIO_DENOISE_PLUGIN_ID
        }
        val resolvedOptions = when (mode) {
            AudioDenoiseModeUi.Off -> "{}"
            AudioDenoiseModeUi.Rnnoise -> mergeAudioOptions(optionsJson, "rnnoise")
            AudioDenoiseModeUi.Gtcrn -> mergeAudioOptions(optionsJson, "gtcrn")
            AudioDenoiseModeUi.Plugin -> optionsJson?.takeIf { it.isNotBlank() } ?: "{}"
        }
        val nativeMode = when (mode) {
            AudioDenoiseModeUi.Off -> MediaEffectPluginNative.AUDIO_NS_OFF
            AudioDenoiseModeUi.Rnnoise,
            AudioDenoiseModeUi.Gtcrn,
            AudioDenoiseModeUi.Plugin -> MediaEffectPluginNative.AUDIO_NS_AI_ENHANCED
        }

        _state.update {
            it.copy(
                audioDenoiseMode = mode,
                activeAudioPluginId = resolvedPluginId
            )
        }

        if (audioHandle == 0L) {
            return true
        }
        val st = MediaEffectPluginNative.setAudioDenoiseMode(
            audioHandle,
            nativeMode,
            resolvedPluginId,
            resolvedOptions
        )
        refresh3aDirective(audioHandle)
        refreshAudioDiagnostics(audioHandle)
        _state.update {
            it.copy(
                lastActionStatus = st,
                lastActionError = st != COHAVORA_STATUS_OK,
                lastActionMessage = if (st == COHAVORA_STATUS_OK) null else "Audio denoise update failed ($st)"
            )
        }
        return st == COHAVORA_STATUS_OK
    }

    fun refresh3aDirective(audioSourceHandle: Long = boundAudioSourceHandle): MicrophoneCapturer.Platform3aDirective? {
        if (audioSourceHandle == 0L) return null
        val dir = MediaEffectPluginNative.getAudio3aDirective(audioSourceHandle) ?: return null
        val mapped = MicrophoneCapturer.Platform3aDirective(
            keepPlatformAec = dir.keepPlatformAec,
            disablePlatformNs = dir.disablePlatformNs,
            keepPlatformAgc = dir.keepPlatformAgc
        )
        _state.update { it.copy(last3aDirective = mapped) }
        return mapped
    }

    fun get3aDirectiveForCapturer(audioSourceHandle: Long = boundAudioSourceHandle): MicrophoneCapturer.Platform3aDirective? {
        val target = if (audioSourceHandle != 0L) audioSourceHandle else boundAudioSourceHandle
        if (target == 0L) return null
        val dir = MediaEffectPluginNative.getAudio3aDirective(target) ?: return null
        return MicrophoneCapturer.Platform3aDirective(
            keepPlatformAec = dir.keepPlatformAec,
            disablePlatformNs = dir.disablePlatformNs,
            keepPlatformAgc = dir.keepPlatformAgc
        )
    }

    fun create3aDirectiveProvider(): (Long) -> MicrophoneCapturer.Platform3aDirective? = { handle ->
        get3aDirectiveForCapturer(handle)
    }

    fun refreshAudioDiagnostics(audioSourceHandle: Long = boundAudioSourceHandle): AudioUplinkDiagnosticsUi? {
        val target = if (audioSourceHandle != 0L) audioSourceHandle else boundAudioSourceHandle
        if (target == 0L) return null
        val diag = MediaEffectPluginNative.getAudioDiagnostics(target) ?: return null
        val ui = AudioUplinkDiagnosticsUi(
            activeNsBackend = AudioNsBackendUi.fromCode(diag.activeNsBackend),
            framesProcessed = diag.framesProcessed,
            framesFailed = diag.framesFailed,
            framesBypassed = diag.framesBypassed,
            lockWaitP50Us = diag.lockWaitP50Us,
            lockWaitP99Us = diag.lockWaitP99Us,
            lockWaitMaxUs = diag.lockWaitMaxUs,
            frameTimeP50Us = diag.frameTimeP50Us,
            frameTimeP99Us = diag.frameTimeP99Us,
            frameTimeMaxUs = diag.frameTimeMaxUs,
            auxSinkP50Us = diag.auxSinkP50Us,
            auxSinkP99Us = diag.auxSinkP99Us,
            auxSinkMaxUs = diag.auxSinkMaxUs,
            pluginErrors = diag.pluginErrors,
            pluginFaulted = diag.pluginFaulted
        )
        _state.update { it.copy(audioDiagnostics = ui) }
        return ui
    }

    fun clearActionMessage() {
        _state.update {
            it.copy(
                lastActionMessage = null,
                lastActionError = false,
                e2eeBlockedPluginId = null
            )
        }
    }

    fun retire() {
        bindGen.incrementAndGet()
        val runtime: Long
        val videoSources: List<Long>
        synchronized(lock) {
            runtime = boundRuntimeHandle
            videoSources = attachedVideoSourceHandles.toList()
            boundRuntimeHandle = 0L
            attachedVideoSourceHandles.clear()
            boundAudioSourceHandle = 0L
        }
        if (runtime != 0L) {
            for (videoSrc in videoSources) {
                if (videoSrc != 0L) {
                    MediaEffectPluginNative.detachVideoEffectSource(runtime, videoSrc)
                }
            }
        }
        _state.update { cur ->
            MediaEffectsUiState(
                videoConfig = cur.videoConfig,
                virtualBgPresets = cur.virtualBgPresets,
                audioDenoiseMode = cur.audioDenoiseMode,
                activeAudioPluginId = cur.activeAudioPluginId
            )
        }
    }

    fun close() {
        retire()
        scope.cancel()
    }

    private fun decodeAndUploadCustomBackgroundAsync(imagePath: String) {
        val gen = bindGen.get()
        if (boundRuntimeHandle == 0L || imagePath.isBlank()) return
        scope.launch {
            val decoded = decodeLocalImageToRgba(imagePath)
            if (bindGen.get() != gen) return@launch
            val curBg = _state.value.videoConfig.virtualBackground
            if (curBg.mode != VirtualBackgroundModeUi.Image || curBg.imagePath != imagePath) {
                return@launch
            }
            if (decoded != null) {
                setCustomBackgroundRgba(
                    rgba = decoded.rgba,
                    width = decoded.width,
                    height = decoded.height,
                    strideBytes = decoded.width * 4,
                    sourceKey = decoded.sourceKey
                )
            }
        }
    }

    private data class DecodedRgbaBitmap(
        val rgba: ByteArray,
        val width: Int,
        val height: Int,
        val sourceKey: String
    )

    private fun decodeLocalImageToRgba(imagePath: String): DecodedRgbaBitmap? {
        return runCatching {
            val file = File(imagePath)
            if (!file.exists() || !file.isFile) return null
            val boundsOpts = BitmapFactory.Options().apply { inJustDecodeBounds = true }
            BitmapFactory.decodeFile(imagePath, boundsOpts)
            val srcW = boundsOpts.outWidth
            val srcH = boundsOpts.outHeight
            if (srcW <= 0 || srcH <= 0) return null

            var sampleSize = 1
            while ((srcW / (sampleSize * 2)) >= MAX_CUSTOM_BG_WIDTH &&
                (srcH / (sampleSize * 2)) >= MAX_CUSTOM_BG_HEIGHT
            ) {
                sampleSize *= 2
            }

            val decodeOpts = BitmapFactory.Options().apply {
                inSampleSize = sampleSize
                inPreferredConfig = Bitmap.Config.ARGB_8888
            }
            val rawBitmap = BitmapFactory.decodeFile(imagePath, decodeOpts) ?: return null
            var scaledBitmap = rawBitmap
            try {
                if (rawBitmap.width > MAX_CUSTOM_BG_WIDTH || rawBitmap.height > MAX_CUSTOM_BG_HEIGHT) {
                    val scale = minOf(
                        MAX_CUSTOM_BG_WIDTH.toFloat() / rawBitmap.width.toFloat(),
                        MAX_CUSTOM_BG_HEIGHT.toFloat() / rawBitmap.height.toFloat()
                    )
                    val dstW = (rawBitmap.width * scale).toInt().coerceAtLeast(1)
                    val dstH = (rawBitmap.height * scale).toInt().coerceAtLeast(1)
                    scaledBitmap = Bitmap.createScaledBitmap(rawBitmap, dstW, dstH, true)
                }
                val argbBitmap = if (scaledBitmap.config == Bitmap.Config.ARGB_8888) {
                    scaledBitmap
                } else {
                    scaledBitmap.copy(Bitmap.Config.ARGB_8888, false)
                }
                try {
                    val w = argbBitmap.width
                    val h = argbBitmap.height
                    if (w <= 0 || h <= 0) return null
                    val pixels = IntArray(w * h)
                    argbBitmap.getPixels(pixels, 0, w, 0, 0, w, h)
                    val rgba = ByteArray(w * h * 4)
                    var outIdx = 0
                    for (argb in pixels) {
                        rgba[outIdx++] = ((argb shr 16) and 0xFF).toByte()
                        rgba[outIdx++] = ((argb shr 8) and 0xFF).toByte()
                        rgba[outIdx++] = (argb and 0xFF).toByte()
                        rgba[outIdx++] = ((argb ushr 24) and 0xFF).toByte()
                    }
                    val sourceKey = "$imagePath|${file.length()}|${file.lastModified()}"
                    DecodedRgbaBitmap(rgba = rgba, width = w, height = h, sourceKey = sourceKey)
                } finally {
                    if (argbBitmap !== scaledBitmap) {
                        argbBitmap.recycle()
                    }
                }
            } finally {
                if (scaledBitmap !== rawBitmap) {
                    scaledBitmap.recycle()
                }
                rawBitmap.recycle()
            }
        }.getOrNull()
    }

    private fun mergeAudioOptions(rawJson: String?, engineName: String): String {
        val obj = runCatching {
            if (rawJson.isNullOrBlank()) JSONObject() else JSONObject(rawJson)
        }.getOrElse { JSONObject() }
        obj.put("engine", engineName)
        return obj.toString()
    }

    private fun syncPluginPreset(
        current: List<VirtualBackgroundPresetUi>,
        activeVideoPlugin: PluginCatalogItemUi?
    ): List<VirtualBackgroundPresetUi> {
        val base = current.filterNot { it.kind == VirtualBackgroundPresetKind.Plugin }
        if (activeVideoPlugin == null) {
            return base
        }
        return base + VirtualBackgroundPresetUi(
            id = "plugin:${activeVideoPlugin.pluginId}",
            title = activeVideoPlugin.moduleLabel.ifBlank { activeVideoPlugin.pluginId },
            kind = VirtualBackgroundPresetKind.Plugin,
            pluginId = activeVideoPlugin.pluginId,
            swatchStartArgb = 0xFF312E81L,
            swatchEndArgb = 0xFF6366F1L,
            isCustom = false,
            available = !activeVideoPlugin.e2eeBlocked
        )
    }

    private fun parseCatalogJson(raw: String, e2eeRequired: Boolean): List<PluginCatalogItemUi> {
        if (raw.isBlank()) return emptyList()
        val arr = runCatching { JSONArray(raw) }.getOrNull() ?: return emptyList()
        val out = ArrayList<PluginCatalogItemUi>(arr.length())
        for (i in 0 until arr.length()) {
            val obj = arr.optJSONObject(i) ?: continue
            val pluginId = obj.optString("plugin_id", "").trim()
            if (pluginId.isEmpty()) continue
            val isBuiltin = obj.optBoolean("is_builtin", false)
            val isSigned = obj.optBoolean("is_signed_verified", false)
            val trusted = isBuiltin || isSigned
            out += PluginCatalogItemUi(
                pluginId = pluginId,
                version = obj.optString("version", "1.0.0"),
                moduleLabel = obj.optString("module_label", ""),
                capabilitiesMask = obj.optInt("capabilities_mask", 0),
                isBuiltin = isBuiltin,
                isSignedVerified = isSigned,
                active = obj.optBoolean("active", false),
                e2eeBlocked = e2eeRequired && !trusted
            )
        }
        return out
    }

    private fun parseVideoEffectConfigJson(raw: String): VideoEffectConfigUi? {
        if (raw.isBlank()) return null
        val root = runCatching { JSONObject(raw) }.getOrNull() ?: return null
        val vbObj = root.optJSONObject("virtual_background")
        val beautyObj = root.optJSONObject("beauty")
        val reshapeObj = root.optJSONObject("reshape")
        val extObj = root.optJSONObject("external_plugin")

        val vb = VirtualBackgroundConfigUi(
            mode = VirtualBackgroundModeUi.fromWire(vbObj?.optString("mode", "off")),
            blurStrength = (vbObj?.optDouble("blur_strength", 0.65) ?: 0.65).toFloat(),
            imagePath = vbObj?.optString("image_path", "").orEmpty(),
            edgeFeather = (vbObj?.optDouble("edge_feather", 0.50) ?: 0.50).toFloat()
        )
        val beauty = SkinBeautyConfigUi(
            enabled = beautyObj?.optBoolean("enabled", false) ?: false,
            smooth = (beautyObj?.optDouble("smooth", 0.0) ?: 0.0).toFloat(),
            whiten = (beautyObj?.optDouble("whiten", 0.0) ?: 0.0).toFloat(),
            rosiness = (beautyObj?.optDouble("rosiness", 0.0) ?: 0.0).toFloat(),
            sharpen = (beautyObj?.optDouble("sharpen", 0.0) ?: 0.0).toFloat(),
            lutStrength = (beautyObj?.optDouble("lut_strength", 0.0) ?: 0.0).toFloat(),
            lutId = beautyObj?.optString("lut_id", "").orEmpty(),
            backlight = (beautyObj?.optDouble("backlight", 0.0) ?: 0.0).toFloat(),
            underEye = (beautyObj?.optDouble("under_eye", 0.0) ?: 0.0).toFloat(),
            teethWhiten = (beautyObj?.optDouble("teeth_whiten", 0.0) ?: 0.0).toFloat(),
            eyeBrighten = (beautyObj?.optDouble("eye_brighten", 0.0) ?: 0.0).toFloat(),
            nasolabial = (beautyObj?.optDouble("nasolabial", 0.0) ?: 0.0).toFloat()
        )
        val reshape = FaceReshapeConfigUi(
            enabled = reshapeObj?.optBoolean("enabled", false) ?: false,
            maxFaces = reshapeObj?.optInt("max_faces", 1) ?: 1,
            slimFace = (reshapeObj?.optDouble("slim_face", 0.0) ?: 0.0).toFloat(),
            jawSlim = (reshapeObj?.optDouble("jaw_slim", 0.0) ?: 0.0).toFloat(),
            chinLength = (reshapeObj?.optDouble("chin_length", 0.0) ?: 0.0).toFloat(),
            eyeEnlarge = (reshapeObj?.optDouble("eye_enlarge", 0.0) ?: 0.0).toFloat(),
            noseSlim = (reshapeObj?.optDouble("nose_slim", 0.0) ?: 0.0).toFloat(),
            mouthWidth = (reshapeObj?.optDouble("mouth_width", 0.0) ?: 0.0).toFloat(),
            forehead = (reshapeObj?.optDouble("forehead", 0.0) ?: 0.0).toFloat(),
            browLift = (reshapeObj?.optDouble("brow_lift", 0.0) ?: 0.0).toFloat()
        )
        val paramsJson = extObj?.optJSONObject("plugin_params")?.toString()
            ?: extObj?.optString("plugin_params_json", "{}")?.ifBlank { "{}" }
            ?: "{}"
        val ext = ExternalPluginSelectionUi(
            activePluginId = extObj?.optString("active_plugin_id", "").orEmpty(),
            active = extObj?.optBoolean("active", false) ?: false,
            pluginParamsJson = paramsJson
        )
        return VideoEffectConfigUi(
            schemaVersion = root.optInt("schema_version", 1),
            virtualBackground = vb,
            beauty = beauty,
            reshape = reshape,
            externalPlugin = ext
        ).normalized()
    }
}
