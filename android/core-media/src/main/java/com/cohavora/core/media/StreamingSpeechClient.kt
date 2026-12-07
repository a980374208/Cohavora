// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AiAgentProfile
import com.cohavora.core.model.AiSpeechProfile
import com.cohavora.core.model.AppStrings
import okhttp3.HttpUrl.Companion.toHttpUrl
import okhttp3.Request
import okhttp3.Response
import okhttp3.WebSocket
import okhttp3.WebSocketListener
import okio.ByteString.Companion.toByteString
import org.json.JSONArray
import org.json.JSONObject
import java.net.URI
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.UUID
import java.util.concurrent.Executors
import java.util.concurrent.ScheduledFuture
import java.util.concurrent.TimeUnit

enum class SpeechWireProtocol {
    MultipartTranscriptions,
    ChatCompletionsInputAudio,
    DashScopeMultimodalGeneration,
    DashScopeQwenRealtimeWs,
    DashScopeInferenceWs,
    OpenAiRealtimeWs,
    ;

    val isStreamingWs: Boolean
        get() = this == DashScopeQwenRealtimeWs ||
            this == DashScopeInferenceWs ||
            this == OpenAiRealtimeWs
}

enum class SpeechModelKind {
    Unknown,
    SyncMultipart,
    SyncChatInputAudio,
    RealtimeStream,
    AsyncFiletrans,
    TtsOnly,
    AudioUnderstanding,
}

data class SpeechModelClassification(
    val kind: SpeechModelKind,
    val dedicatedAsr: Boolean,
    val usableForSyncHttp: Boolean,
)

data class SpeechEndpointPlan(
    val protocol: SpeechWireProtocol,
    val resolvedUrl: String,
    val effectiveModel: String,
    val fallbackUrl: String? = null,
    val dedicatedAsr: Boolean = true,
    val unsupportedReason: String? = null,
)

data class StreamingSpeechResult(
    val segmentId: String,
    val text: String,
    val isFinal: Boolean,
)

interface StreamingSpeechCallbacks {
    fun onReady() {}
    fun onResult(result: StreamingSpeechResult) {}
    fun onError(safeError: String) {}
    fun onFinished() {}
}

data class StreamingSpeechConfig(
    val protocol: SpeechWireProtocol,
    val endpointUrl: String,
    val apiKey: String,
    val model: String,
    val language: String = "",
    val prompt: String = "",
    val customHeaders: Map<String, String> = emptyMap(),
    val enableServerVad: Boolean = true,
    val connectTimeoutMs: Int = AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS,
    val idleTimeoutMs: Int = AiSpeechProfile.DEFAULT_SPEECH_IDLE_TIMEOUT_MS,
)

internal object StreamingSpeechPlanner {
    private const val DEFAULT_DASHSCOPE_QWEN_REALTIME_URL = "wss://dashscope.aliyuncs.com/api-ws/v1/realtime"
    private const val DEFAULT_DASHSCOPE_INFERENCE_URL = "wss://dashscope.aliyuncs.com/api-ws/v1/inference"
    private const val DEFAULT_OPENAI_REALTIME_URL = "wss://api.openai.com/v1/realtime"

    private val EXPLICIT_STT_SUFFIXES = listOf(
        "/audio/transcriptions",
        "/transcriptions",
        "/speech-to-text",
        "/stt",
    )

    internal fun normalizeModelBasename(modelId: String): String {
        var norm = modelId.trim().lowercase()
        val slash = norm.lastIndexOf('/')
        if (slash >= 0 && slash + 1 < norm.length) {
            norm = norm.substring(slash + 1)
        }
        return norm
    }

    internal fun isDoubaoSeedAudioModel(norm: String): Boolean =
        norm == "doubao-seed-2-1-lite" ||
            norm.startsWith("doubao-seed-2-1-lite-") ||
            norm == "doubao-seed-2-0-lite" ||
            norm.startsWith("doubao-seed-2-0-lite-") ||
            norm == "doubao-seed-2-0-mini" ||
            norm.startsWith("doubao-seed-2-0-mini-")

    internal fun openAiRealtimeDisallowsServerVad(modelId: String): Boolean {
        val norm = normalizeModelBasename(modelId)
        return norm.isEmpty() ||
            norm == "gpt-4o-transcribe-latest" ||
            norm.startsWith("gpt-4o-transcribe-latest-") ||
            norm == "gpt-realtime-whisper" ||
            norm.startsWith("gpt-realtime-whisper-") ||
            norm == "gpt-live-transcribe" ||
            norm.startsWith("gpt-live-transcribe-")
    }

    fun classifySpeechModel(
        modelId: String,
        endpointHost: String,
    ): SpeechModelClassification {
        val norm = normalizeModelBasename(modelId)
        if (norm.isEmpty()) {
            return SpeechModelClassification(
                kind = SpeechModelKind.Unknown,
                dedicatedAsr = false,
                usableForSyncHttp = false,
            )
        }

        val dashscope = AiModelCapabilitiesResolver.isDashScopeHost(endpointHost)
        val volcengineArk = AiModelCapabilitiesResolver.isVolcengineArkHost(endpointHost)

        if ("tts" in norm ||
            norm.startsWith("cosyvoice") ||
            norm.startsWith("speech-") ||
            "-speech" in norm ||
            norm.startsWith("eleven_")
        ) {
            return SpeechModelClassification(
                kind = SpeechModelKind.TtsOnly,
                dedicatedAsr = false,
                usableForSyncHttp = false,
            )
        }

        val openAiTranscribe = norm.startsWith("whisper") ||
            "-whisper" in norm ||
            "-transcribe" in norm
        val qwenAsr = norm.startsWith("qwen3-asr") ||
            ("qwen" in norm && "asr" in norm)
        val genericAsr = norm.endsWith("-asr") ||
            "-asr-" in norm ||
            norm.startsWith("asr-")
        // fun-asr / paraformer / sensevoice are async file-URL tasks on DashScope hosts,
        // whereas on compatible servers like SiliconFlow / FunASR they are sync multipart ASR.
        val sharedAsrFamily = norm.startsWith("fun-asr") ||
            norm.startsWith("paraformer") ||
            norm.startsWith("sensevoice")
        val teleSpeechAsr = norm == "telespeechasr" ||
            norm.startsWith("telespeechasr-") ||
            norm.startsWith("telespeech-asr")
        val gummyRealtime = norm.startsWith("gummy") &&
            ("-realtime" in norm || "_realtime" in norm)
        val dedicatedAsr = openAiTranscribe ||
            qwenAsr ||
            genericAsr ||
            sharedAsrFamily ||
            teleSpeechAsr ||
            gummyRealtime

        if ("-realtime" in norm ||
            "_realtime" in norm ||
            "-live-transcribe" in norm ||
            "-stream" in norm ||
            norm.startsWith("stream-") ||
            (qwenAsr && norm.endsWith("-message")) ||
            "-s2s-" in norm ||
            "-livetranslate" in norm
        ) {
            return SpeechModelClassification(
                kind = SpeechModelKind.RealtimeStream,
                dedicatedAsr = dedicatedAsr,
                usableForSyncHttp = false,
            )
        }

        val dashScopeAsyncOnly = dashscope && sharedAsrFamily
        if ("-filetrans" in norm ||
            "-async" in norm ||
            dashScopeAsyncOnly
        ) {
            return SpeechModelClassification(
                kind = SpeechModelKind.AsyncFiletrans,
                dedicatedAsr = true,
                usableForSyncHttp = false,
            )
        }

        val qwenAudioOrOmni = !qwenAsr && (
            norm == "qwen-audio" ||
                norm.startsWith("qwen-audio-") ||
                norm == "qwen2-audio" ||
                norm.startsWith("qwen2-audio-") ||
                "-omni" in norm ||
                norm.startsWith("omni-")
            )
        if (qwenAudioOrOmni) {
            return SpeechModelClassification(
                kind = SpeechModelKind.AudioUnderstanding,
                dedicatedAsr = false,
                usableForSyncHttp = false,
            )
        }

        val doubaoSeedAudio = isDoubaoSeedAudioModel(norm)
        val kind = when {
            openAiTranscribe || sharedAsrFamily || teleSpeechAsr -> SpeechModelKind.SyncMultipart
            qwenAsr || doubaoSeedAudio || (dashscope || volcengineArk) -> SpeechModelKind.SyncChatInputAudio
            else -> SpeechModelKind.SyncMultipart
        }
        return SpeechModelClassification(
            kind = kind,
            dedicatedAsr = dedicatedAsr,
            usableForSyncHttp = true,
        )
    }

    internal fun toWebSocketScheme(rawUrl: String): String {
        val trimmed = rawUrl.trim()
        return when {
            trimmed.startsWith("https://", ignoreCase = true) -> "wss://" + trimmed.substring(8)
            trimmed.startsWith("http://", ignoreCase = true) -> "ws://" + trimmed.substring(7)
            else -> trimmed
        }
    }

    internal fun resolveStreamingSpeechEndpointUrl(
        protocol: SpeechWireProtocol,
        configuredUrl: String,
        model: String,
    ): String {
        val fallbackDefault = when (protocol) {
            SpeechWireProtocol.DashScopeQwenRealtimeWs -> DEFAULT_DASHSCOPE_QWEN_REALTIME_URL
            SpeechWireProtocol.DashScopeInferenceWs -> DEFAULT_DASHSCOPE_INFERENCE_URL
            SpeechWireProtocol.OpenAiRealtimeWs -> DEFAULT_OPENAI_REALTIME_URL
            else -> ""
        }
        val rawInput = configuredUrl.trim().ifEmpty { fallbackDefault }
        require(AiModelCapabilitiesResolver.isAllowedSpeechEndpointUri(rawInput)) {
            "HTTPS, WSS, or loopback endpoint without embedded credentials or fragment is required."
        }
        val httpEquiv = AiModelCapabilitiesResolver.toHttpEquivalentUriString(rawInput).toHttpUrl()
        val isSecure = httpEquiv.scheme.equals("https", ignoreCase = true)
        val wsScheme = if (isSecure) "wss" else "ws"
        val origPath = httpEquiv.encodedPath.ifEmpty { "/" }

        val urlBuilder = httpEquiv.newBuilder()
        when (protocol) {
            SpeechWireProtocol.OpenAiRealtimeWs -> {
                val resolvedPath = if ("/realtime" in origPath.lowercase()) {
                    origPath
                } else {
                    var basePath = origPath
                    while (basePath.length > 1 && basePath.endsWith('/')) {
                        basePath = basePath.dropLast(1)
                    }
                    when {
                        basePath == "/" ||
                            basePath == "/v1" ||
                            basePath.endsWith("/audio/transcriptions", ignoreCase = true) ||
                            basePath.endsWith("/chat/completions", ignoreCase = true) -> "/v1/realtime"
                        else -> "$basePath/realtime"
                    }
                }
                urlBuilder.encodedPath(resolvedPath)
                if (httpEquiv.queryParameter("intent") == null) {
                    urlBuilder.addQueryParameter("intent", "transcription")
                }
            }

            SpeechWireProtocol.DashScopeQwenRealtimeWs -> {
                val resolvedPath = if ("/realtime" in origPath.lowercase()) {
                    origPath
                } else {
                    "/api-ws/v1/realtime"
                }
                urlBuilder.encodedPath(resolvedPath)
                val effectiveModel = model.trim().take(160).ifBlank { "qwen3-asr-flash-realtime" }
                if (httpEquiv.queryParameter("model") == null) {
                    urlBuilder.addQueryParameter("model", effectiveModel)
                }
            }

            SpeechWireProtocol.DashScopeInferenceWs -> {
                val lowerPath = origPath.lowercase()
                val resolvedPath = if ("/api-ws/" in lowerPath || "/inference" in lowerPath) {
                    origPath
                } else {
                    "/api-ws/v1/inference"
                }
                urlBuilder.encodedPath(resolvedPath)
            }

            else -> Unit
        }

        val normalizedHttp = urlBuilder.fragment(null).build().toString()
        val wsUrl = toWebSocketScheme(normalizedHttp)
        check(wsUrl.startsWith("$wsScheme://", ignoreCase = true))
        return wsUrl
    }

    fun resolve(
        endpoint: String,
        model: String,
        usedCustomEndpoint: Boolean = false,
    ): SpeechEndpointPlan {
        val trimmed = endpoint.trim()
        require(AiModelCapabilitiesResolver.isAllowedSpeechEndpointUri(trimmed)) {
            "HTTPS, WSS, or loopback endpoint without embedded credentials or fragment is required."
        }
        val uri = URI(trimmed)
        val scheme = uri.scheme?.lowercase().orEmpty()
        val httpUrl = AiModelCapabilitiesResolver.toHttpEquivalentUriString(trimmed).toHttpUrl()
        val hostLower = httpUrl.host.lowercase()
        val rawPath = httpUrl.encodedPath.ifEmpty { "/" }
        val lowerPath = rawPath.lowercase()
        val isWsScheme = scheme == "ws" || scheme == "wss"
        val isDashScope = AiModelCapabilitiesResolver.isDashScopeHost(hostLower)
        val isStandardDashScope = AiModelCapabilitiesResolver.isStandardDashScopeHost(hostLower)
        val isArk = AiModelCapabilitiesResolver.isVolcengineArkHost(hostLower)

        val effectiveModel = model.trim().take(160).ifBlank {
            VoiceInputSupport.inferDefaultSpeechModel(trimmed)
        }
        val normModel = normalizeModelBasename(effectiveModel)
        val classification = classifySpeechModel(effectiveModel, hostLower)

        if (classification.kind == SpeechModelKind.TtsOnly) {
            return SpeechEndpointPlan(
                protocol = SpeechWireProtocol.MultipartTranscriptions,
                resolvedUrl = trimmed,
                effectiveModel = effectiveModel,
                dedicatedAsr = false,
                unsupportedReason = AppStrings.get(S.media_voice_err_tts_model_unsupported, effectiveModel),
            )
        }
        if (classification.kind == SpeechModelKind.AsyncFiletrans) {
            return SpeechEndpointPlan(
                protocol = SpeechWireProtocol.ChatCompletionsInputAudio,
                resolvedUrl = trimmed,
                effectiveModel = effectiveModel,
                dedicatedAsr = true,
                unsupportedReason = AppStrings.get(S.media_voice_err_async_model_unsupported, effectiveModel),
            )
        }

        val isQwenRealtimeModel = "qwen" in normModel &&
            "asr" in normModel &&
            ("-realtime" in normModel || "_realtime" in normModel)
        val isDashScopeInferenceModel = normModel.startsWith("paraformer") ||
            normModel.startsWith("fun-asr") ||
            normModel.startsWith("gummy") ||
            ("qwen" in normModel && "asr" in normModel && normModel.endsWith("-message"))

        if (isQwenRealtimeModel || "/api-ws/v1/realtime" in lowerPath) {
            val baseForWs = if (usedCustomEndpoint || isStandardDashScope || AiModelCapabilitiesResolver.isLoopbackHost(hostLower) || !isDashScope) {
                trimmed
            } else {
                DEFAULT_DASHSCOPE_QWEN_REALTIME_URL
            }
            val wsUrl = resolveStreamingSpeechEndpointUrl(
                protocol = SpeechWireProtocol.DashScopeQwenRealtimeWs,
                configuredUrl = baseForWs,
                model = effectiveModel,
            )
            return SpeechEndpointPlan(
                protocol = SpeechWireProtocol.DashScopeQwenRealtimeWs,
                resolvedUrl = wsUrl,
                effectiveModel = effectiveModel,
                dedicatedAsr = true,
            )
        }

        if ((isDashScope && isDashScopeInferenceModel && classification.kind == SpeechModelKind.RealtimeStream) ||
            "/api-ws/v1/inference" in lowerPath
        ) {
            val baseForWs = if (usedCustomEndpoint || isStandardDashScope || AiModelCapabilitiesResolver.isLoopbackHost(hostLower) || !isDashScope) {
                trimmed
            } else {
                DEFAULT_DASHSCOPE_INFERENCE_URL
            }
            val wsUrl = resolveStreamingSpeechEndpointUrl(
                protocol = SpeechWireProtocol.DashScopeInferenceWs,
                configuredUrl = baseForWs,
                model = effectiveModel,
            )
            return SpeechEndpointPlan(
                protocol = SpeechWireProtocol.DashScopeInferenceWs,
                resolvedUrl = wsUrl,
                effectiveModel = effectiveModel,
                dedicatedAsr = true,
            )
        }

        if ((isWsScheme && "/realtime" in lowerPath) ||
            (!isDashScope && ("-realtime" in normModel || "_realtime" in normModel || "-live-transcribe" in normModel))
        ) {
            if (!isWsScheme &&
                !AiModelCapabilitiesResolver.isLoopbackHost(hostLower) &&
                "gpt-" !in normModel &&
                !isDashScope
            ) {
                return SpeechEndpointPlan(
                    protocol = SpeechWireProtocol.OpenAiRealtimeWs,
                    resolvedUrl = trimmed,
                    effectiveModel = effectiveModel,
                    dedicatedAsr = classification.dedicatedAsr,
                    unsupportedReason = AppStrings.get(S.media_voice_err_realtime_model_unsupported, effectiveModel),
                )
            }
            val wsProto = if (isDashScope) {
                SpeechWireProtocol.DashScopeInferenceWs
            } else {
                SpeechWireProtocol.OpenAiRealtimeWs
            }
            val wsUrl = resolveStreamingSpeechEndpointUrl(
                protocol = wsProto,
                configuredUrl = trimmed,
                model = effectiveModel,
            )
            return SpeechEndpointPlan(
                protocol = wsProto,
                resolvedUrl = wsUrl,
                effectiveModel = effectiveModel,
                dedicatedAsr = classification.dedicatedAsr,
            )
        }

        if (classification.kind == SpeechModelKind.RealtimeStream) {
            return SpeechEndpointPlan(
                protocol = SpeechWireProtocol.DashScopeQwenRealtimeWs,
                resolvedUrl = trimmed,
                effectiveModel = effectiveModel,
                dedicatedAsr = classification.dedicatedAsr,
                unsupportedReason = AppStrings.get(S.media_voice_err_realtime_model_unsupported, effectiveModel),
            )
        }

        if (isWsScheme) {
            val wsProto = when {
                isDashScope && "/realtime" in lowerPath -> SpeechWireProtocol.DashScopeQwenRealtimeWs
                isDashScope -> SpeechWireProtocol.DashScopeInferenceWs
                else -> SpeechWireProtocol.OpenAiRealtimeWs
            }
            val wsUrl = resolveStreamingSpeechEndpointUrl(
                protocol = wsProto,
                configuredUrl = trimmed,
                model = effectiveModel,
            )
            return SpeechEndpointPlan(
                protocol = wsProto,
                resolvedUrl = wsUrl,
                effectiveModel = effectiveModel,
                dedicatedAsr = classification.dedicatedAsr,
            )
        }

        if ("/multimodal-generation/generation" in lowerPath) {
            val nativeUrl = AiModelCatalogClient.resolveDashScopeMultimodalGenerationUrl(trimmed)
            return SpeechEndpointPlan(
                protocol = SpeechWireProtocol.DashScopeMultimodalGeneration,
                resolvedUrl = nativeUrl,
                effectiveModel = effectiveModel,
                dedicatedAsr = true,
            )
        }

        val cleanPathNoTrailing = lowerPath.trimEnd('/').ifEmpty { "/" }
        if (EXPLICIT_STT_SUFFIXES.any { cleanPathNoTrailing.endsWith(it) }) {
            val sttUrl = AiModelCatalogClient.resolveAudioTranscriptionsUrl(trimmed)
            return SpeechEndpointPlan(
                protocol = SpeechWireProtocol.MultipartTranscriptions,
                resolvedUrl = sttUrl,
                effectiveModel = effectiveModel,
                dedicatedAsr = classification.dedicatedAsr,
            )
        }

        val explicitChatPath = cleanPathNoTrailing.endsWith("/chat/completions")
        val useChatInputAudio = explicitChatPath ||
            classification.kind == SpeechModelKind.SyncChatInputAudio ||
            (classification.kind == SpeechModelKind.AudioUnderstanding && !EXPLICIT_STT_SUFFIXES.any { cleanPathNoTrailing.endsWith(it) }) ||
            (isArk && classification.kind != SpeechModelKind.SyncMultipart)

        if (useChatInputAudio) {
            val chatUrl = AiModelCatalogClient.resolveSpeechChatCompletionsUrl(trimmed)
            val fallbackUrl = if (classification.dedicatedAsr && (isDashScope || "/compatible-mode/" in lowerPath)) {
                AiModelCatalogClient.resolveDashScopeMultimodalGenerationUrl(trimmed)
            } else {
                null
            }
            return SpeechEndpointPlan(
                protocol = SpeechWireProtocol.ChatCompletionsInputAudio,
                resolvedUrl = chatUrl,
                effectiveModel = effectiveModel,
                fallbackUrl = fallbackUrl,
                dedicatedAsr = classification.dedicatedAsr,
            )
        }

        val multipartUrl = AiModelCatalogClient.resolveAudioTranscriptionsUrl(trimmed)
        return SpeechEndpointPlan(
            protocol = SpeechWireProtocol.MultipartTranscriptions,
            resolvedUrl = multipartUrl,
            effectiveModel = effectiveModel,
            dedicatedAsr = classification.dedicatedAsr,
        )
    }
}

internal class StreamingSpeechSession(
    private val config: StreamingSpeechConfig,
    private val callbacks: StreamingSpeechCallbacks,
    private val webSocketFactory: ((Request, WebSocketListener) -> WebSocket)? = null,
) {
    private val stateLock = Any()
    private val taskId: String = UUID.randomUUID().toString().replace("-", "")
    private val preReadyQueue = ArrayDeque<ByteArray>()
    private val partialByItemId = LinkedHashMap<String, String>()
    private val finishScheduler = Executors.newSingleThreadScheduledExecutor { runnable ->
        Thread(runnable, "cohavora-ws-asr-timer").apply { isDaemon = true }
    }

    private var activeWebSocket: WebSocket? = null
    private var finishTimerFuture: ScheduledFuture<*>? = null
    private var sessionUpdateFallbackFuture: ScheduledFuture<*>? = null
    private var started = false
    private var ready = false
    private var finishRequested = false
    private var finishSent = false
    private var aborted = false
    private var terminalNotified = false
    private var sessionUpdateSent = false

    private var hasUncommittedAudio = false
    private var uncommittedAudioMs = 0L
    private var speechDetectedSinceCommit = false
    private var speechAudioMs = 0L
    private var trailingSilenceMs = 0L
    private var pendingCommits = 0
    private var inferenceSegmentSeq = 0
    private var preReadyBufferedBytes = 0

    val requiredSampleRate: Int
        get() = when (config.protocol) {
            SpeechWireProtocol.DashScopeQwenRealtimeWs -> 16_000
            SpeechWireProtocol.DashScopeInferenceWs -> if ("8k" in config.model.lowercase()) 8_000 else 16_000
            SpeechWireProtocol.OpenAiRealtimeWs -> 24_000
            else -> 16_000
        }

    fun start() {
        val request: Request
        synchronized(stateLock) {
            if (started || aborted || terminalNotified) return
            started = true
            try {
                val resolvedUrl = StreamingSpeechPlanner.resolveStreamingSpeechEndpointUrl(
                    protocol = config.protocol,
                    configuredUrl = config.endpointUrl,
                    model = config.model,
                )
                val httpEquiv = AiModelCapabilitiesResolver.toHttpEquivalentUriString(resolvedUrl).toHttpUrl()
                val isLoopback = AiModelCapabilitiesResolver.isLoopbackHost(httpEquiv.host)
                val cleanKey = AiModelCatalogClient.validateApiKeyOrBlankOnLoopback(config.apiKey, isLoopback)

                val reqBuilder = Request.Builder().url(resolvedUrl)
                val flags = AiModelCapabilitiesResolver.applyValidatedCustomHeaders(reqBuilder, config.customHeaders)
                if (!flags.hasAuthorization && cleanKey.isNotEmpty()) {
                    reqBuilder.header("Authorization", "Bearer $cleanKey")
                }
                request = reqBuilder.build()
            } catch (ex: Exception) {
                failLocked(
                    AiModelCatalogClient.sanitizeErrorMessage(
                        raw = ex.message ?: "Invalid streaming speech configuration.",
                        apiKey = config.apiKey,
                    )
                )
                return
            }
        }

        val factory = webSocketFactory ?: MeetingAiTransport.webSocketClientForTimeouts(
            connectTimeoutMs = config.connectTimeoutMs,
            idleTimeoutMs = config.idleTimeoutMs,
        )::newWebSocket

        val listener = object : WebSocketListener() {
            private fun acceptCallbackLocked(webSocket: WebSocket): Boolean {
                if (aborted || terminalNotified) return false
                if (activeWebSocket == null) {
                    activeWebSocket = webSocket
                } else if (activeWebSocket !== webSocket) {
                    return false
                }
                return true
            }

            override fun onOpen(webSocket: WebSocket, response: Response) {
                synchronized(stateLock) {
                    if (!acceptCallbackLocked(webSocket)) return
                    when (config.protocol) {
                        SpeechWireProtocol.DashScopeInferenceWs -> sendInferenceRunTaskLocked(webSocket)
                        SpeechWireProtocol.DashScopeQwenRealtimeWs,
                        SpeechWireProtocol.OpenAiRealtimeWs -> Unit // wait for session.created
                        else -> Unit
                    }
                }
            }

            override fun onMessage(webSocket: WebSocket, text: String) {
                synchronized(stateLock) {
                    if (!acceptCallbackLocked(webSocket)) return
                    handleTextMessageLocked(webSocket, text)
                }
            }

            override fun onClosing(webSocket: WebSocket, code: Int, reason: String) {
                webSocket.close(code, reason)
            }

            override fun onClosed(webSocket: WebSocket, code: Int, reason: String) {
                synchronized(stateLock) {
                    if (!acceptCallbackLocked(webSocket)) return
                    if (ready && (finishSent || finishRequested || code == 1000)) {
                        finishCleanlyLocked(webSocket)
                    } else if (!ready) {
                        val detail = reason.trim().ifBlank { "WebSocket closed before speech session became ready ($code)." }
                        failLocked(AiModelCatalogClient.sanitizeErrorMessage(detail, apiKey = config.apiKey))
                    } else {
                        val detail = reason.trim().ifBlank { "WebSocket closed unexpectedly ($code)." }
                        failLocked(AiModelCatalogClient.sanitizeErrorMessage(detail, apiKey = config.apiKey))
                    }
                }
            }

            override fun onFailure(webSocket: WebSocket, t: Throwable, response: Response?) {
                synchronized(stateLock) {
                    if (!acceptCallbackLocked(webSocket)) return
                    val httpCode = response?.code ?: 0
                    val rawDetail = when {
                        httpCode > 0 -> "HTTP $httpCode ${response?.message.orEmpty()}".trim()
                        !t.message.isNullOrBlank() -> t.message!!
                        else -> "WebSocket connection failed."
                    }
                    failLocked(
                        AiModelCatalogClient.sanitizeErrorMessage(
                            raw = rawDetail,
                            httpStatus = httpCode,
                            apiKey = config.apiKey,
                        )
                    )
                }
            }
        }

        try {
            val ws = factory(request, listener)
            synchronized(stateLock) {
                if (aborted || terminalNotified) {
                    ws.cancel()
                    return
                }
                if (activeWebSocket == null) {
                    activeWebSocket = ws
                }
            }
        } catch (ex: Exception) {
            synchronized(stateLock) {
                failLocked(
                    AiModelCatalogClient.sanitizeErrorMessage(
                        raw = ex.message ?: "Failed to open streaming speech connection.",
                        apiKey = config.apiKey,
                    )
                )
            }
        }
    }

    fun pushPcm16(samples: ShortArray, count: Int, sourceSampleRate: Int) {
        if (count <= 0 || sourceSampleRate <= 0) return
        val resampled = resampleMonoPcm16(samples, count, sourceSampleRate, requiredSampleRate)
        if (resampled.isEmpty()) return
        val leBytes = pcm16ToLeBytes(resampled)
        synchronized(stateLock) {
            if (aborted || terminalNotified || finishRequested) return
            if (!ready) {
                val maxQueueBytes = requiredSampleRate * 2 * 5
                while (preReadyBufferedBytes + leBytes.size > maxQueueBytes && preReadyQueue.isNotEmpty()) {
                    val dropped = preReadyQueue.removeFirst()
                    preReadyBufferedBytes -= dropped.size
                }
                preReadyQueue.addLast(leBytes)
                preReadyBufferedBytes += leBytes.size
                return
            }
            val ws = activeWebSocket ?: return
            dispatchAudioChunkLocked(ws, leBytes)
        }
    }

    fun finish() {
        synchronized(stateLock) {
            if (aborted || terminalNotified || finishRequested) return
            finishRequested = true
            if (ready) {
                val ws = activeWebSocket ?: return
                beginFinishLocked(ws)
            } else if (started) {
                armTimeoutLocked(WAIT_READY_FINISH_TIMEOUT_MS) {
                    synchronized(stateLock) {
                        if (!aborted && !terminalNotified && !ready) {
                            failLocked(AppStrings.get(S.media_voice_probe_ws_closed_before_ready))
                        }
                    }
                }
            }
        }
    }

    fun abort() {
        val wsToCancel: WebSocket?
        synchronized(stateLock) {
            if (aborted) return
            aborted = true
            terminalNotified = true
            preReadyQueue.clear()
            preReadyBufferedBytes = 0
            cancelTimeoutLocked()
            cancelSessionUpdateFallbackLocked()
            wsToCancel = activeWebSocket
            activeWebSocket = null
        }
        runCatching { wsToCancel?.cancel() }
        runCatching { finishScheduler.shutdownNow() }
    }

    private fun markReadyLocked(ws: WebSocket) {
        if (ready || aborted || terminalNotified) return
        ready = true
        cancelTimeoutLocked()
        cancelSessionUpdateFallbackLocked()
        runCatching { callbacks.onReady() }
        while (preReadyQueue.isNotEmpty() && !aborted && !terminalNotified) {
            val chunk = preReadyQueue.removeFirst()
            preReadyBufferedBytes -= chunk.size
            dispatchAudioChunkLocked(ws, chunk)
        }
        preReadyBufferedBytes = 0
        if (finishRequested && !finishSent && !aborted && !terminalNotified) {
            beginFinishLocked(ws)
        }
    }

    private fun beginFinishLocked(ws: WebSocket) {
        if (aborted || terminalNotified || finishSent) return
        finishSent = true
        val timeoutMs = when (config.protocol) {
            SpeechWireProtocol.DashScopeQwenRealtimeWs -> 4_500L
            SpeechWireProtocol.DashScopeInferenceWs -> 4_500L
            SpeechWireProtocol.OpenAiRealtimeWs -> 4_000L
            else -> 3_500L
        }
        armTimeoutLocked(timeoutMs) {
            synchronized(stateLock) {
                if (!aborted && !terminalNotified) {
                    finishCleanlyLocked(activeWebSocket)
                }
            }
        }

        when (config.protocol) {
            SpeechWireProtocol.DashScopeQwenRealtimeWs -> {
                // In server_vad mode, DashScope owns buffer commits; sending commit manually triggers
                // "Error committing input audio buffer, maybe no invalid audio stream."
                if (!config.enableServerVad && hasUncommittedAudio) {
                    ws.send(JSONObject().put("type", "input_audio_buffer.commit").toString())
                    hasUncommittedAudio = false
                }
                ws.send(JSONObject().put("type", "session.finish").toString())
            }

            SpeechWireProtocol.DashScopeInferenceWs -> {
                val root = JSONObject()
                    .put(
                        "header",
                        JSONObject()
                            .put("action", "finish-task")
                            .put("task_id", taskId)
                            .put("streaming", "duplex")
                    )
                    .put("payload", JSONObject().put("input", JSONObject()))
                ws.send(root.toString())
            }

            SpeechWireProtocol.OpenAiRealtimeWs -> {
                if (hasUncommittedAudio && uncommittedAudioMs >= 100L) {
                    sendOpenAiCommitLocked(ws)
                } else if (pendingCommits == 0) {
                    finishCleanlyLocked(ws)
                }
            }

            else -> Unit
        }
    }

    private fun dispatchAudioChunkLocked(ws: WebSocket, pcmBytes: ByteArray) {
        if (pcmBytes.isEmpty()) return
        when (config.protocol) {
            SpeechWireProtocol.DashScopeQwenRealtimeWs -> {
                hasUncommittedAudio = true
                val b64 = pcmBytes.toByteString().base64()
                val msg = JSONObject()
                    .put("type", "input_audio_buffer.append")
                    .put("audio", b64)
                ws.send(msg.toString())
            }

            SpeechWireProtocol.DashScopeInferenceWs -> {
                ws.send(pcmBytes.toByteString())
            }

            SpeechWireProtocol.OpenAiRealtimeWs -> {
                hasUncommittedAudio = true
                val chunkSamples = pcmBytes.size / 2
                val chunkMs = ((chunkSamples * 1000L + 12_000L) / 24_000L).coerceAtLeast(1L)
                uncommittedAudioMs += chunkMs
                val msg = JSONObject()
                    .put("type", "input_audio_buffer.append")
                    .put("audio", pcmBytes.toByteString().base64())
                ws.send(msg.toString())

                if (StreamingSpeechPlanner.openAiRealtimeDisallowsServerVad(config.model) || !config.enableServerVad) {
                    val rms = computeLePcm16Rms(pcmBytes)
                    if (rms >= 0.007943f) {
                        speechDetectedSinceCommit = true
                        speechAudioMs += chunkMs
                        trailingSilenceMs = 0L
                    } else if (speechDetectedSinceCommit) {
                        trailingSilenceMs += chunkMs
                    }
                    if (speechDetectedSinceCommit && speechAudioMs >= 200L && uncommittedAudioMs >= 150L && trailingSilenceMs >= 700L) {
                        sendOpenAiCommitLocked(ws)
                    } else if (speechDetectedSinceCommit && uncommittedAudioMs >= 12_000L) {
                        sendOpenAiCommitLocked(ws)
                    } else if (!speechDetectedSinceCommit && uncommittedAudioMs >= 15_000L) {
                        ws.send(JSONObject().put("type", "input_audio_buffer.clear").toString())
                        hasUncommittedAudio = false
                        uncommittedAudioMs = 0L
                        speechAudioMs = 0L
                        trailingSilenceMs = 0L
                    }
                }
            }

            else -> Unit
        }
    }

    private fun sendOpenAiCommitLocked(ws: WebSocket) {
        ws.send(JSONObject().put("type", "input_audio_buffer.commit").toString())
        hasUncommittedAudio = false
        speechDetectedSinceCommit = false
        uncommittedAudioMs = 0L
        speechAudioMs = 0L
        trailingSilenceMs = 0L
        pendingCommits++
    }

    private fun sendInferenceRunTaskLocked(ws: WebSocket) {
        val effectiveModel = config.model.trim().ifBlank { "paraformer-realtime-v2" }
        val lowerModel = effectiveModel.lowercase()
        val isLegacyV1 = lowerModel.endsWith("-v1") || lowerModel == "paraformer-realtime-v1"
        val is8k = "8k" in lowerModel
        val cleanLang = VoiceInputSupport.normalizeSpeechLanguage(config.language)

        val params = JSONObject()
            .put("format", "pcm")
            .put("sample_rate", requiredSampleRate)
        if (!isLegacyV1) {
            params.put("heartbeat", true)
            if (cleanLang.isNotEmpty() && !is8k) {
                params.put("language_hints", JSONArray().put(cleanLang))
            }
        }

        val root = JSONObject()
            .put(
                "header",
                JSONObject()
                    .put("action", "run-task")
                    .put("task_id", taskId)
                    .put("streaming", "duplex")
            )
            .put(
                "payload",
                JSONObject()
                    .put("task_group", "audio")
                    .put("task", "asr")
                    .put("function", "recognition")
                    .put("model", effectiveModel)
                    .put("parameters", params)
                    .put("input", JSONObject())
            )
        ws.send(root.toString())
    }

    private fun sendRealtimeSessionUpdateLocked(ws: WebSocket) {
        if (sessionUpdateSent) return
        sessionUpdateSent = true
        val cleanLang = VoiceInputSupport.normalizeSpeechLanguage(config.language)

        if (config.protocol == SpeechWireProtocol.DashScopeQwenRealtimeWs) {
            val trObj = JSONObject()
            if (cleanLang.isNotEmpty()) {
                trObj.put("language", cleanLang)
            }
            val sessionObj = JSONObject()
                .put("modalities", JSONArray().put("text"))
                .put("input_audio_format", "pcm")
                .put("sample_rate", 16_000)
                .put("input_audio_transcription", trObj)
            if (config.enableServerVad) {
                sessionObj.put(
                    "turn_detection",
                    JSONObject()
                        .put("type", "server_vad")
                        .put("threshold", 0.2)
                        .put("silence_duration_ms", 500)
                )
            } else {
                sessionObj.put("turn_detection", JSONObject.NULL)
            }
            ws.send(
                JSONObject()
                    .put("event_id", "evt_${UUID.randomUUID().toString().replace("-", "").take(16)}")
                    .put("type", "session.update")
                    .put("session", sessionObj)
                    .toString()
            )
            return
        }

        val effectiveModel = config.model.trim().ifBlank { "gpt-live-transcribe" }
        val useServerVad = config.enableServerVad &&
            !StreamingSpeechPlanner.openAiRealtimeDisallowsServerVad(effectiveModel)
        val trObj = JSONObject().put("model", effectiveModel)
        if (cleanLang.isNotEmpty()) {
            trObj.put("language", cleanLang)
        }
        val cleanPrompt = config.prompt.trim().take(1024)
        if (cleanPrompt.isNotEmpty()) {
            trObj.put("prompt", cleanPrompt)
        }
        val inputObj = JSONObject()
            .put(
                "format",
                JSONObject()
                    .put("type", "audio/pcm")
                    .put("rate", requiredSampleRate)
            )
            .put("noise_reduction", JSONObject().put("type", "near_field"))
            .put("transcription", trObj)
        if (useServerVad) {
            inputObj.put(
                "turn_detection",
                JSONObject()
                    .put("type", "server_vad")
                    .put("threshold", 0.5)
                    .put("prefix_padding_ms", 300)
                    .put("silence_duration_ms", 500)
            )
        } else {
            inputObj.put("turn_detection", JSONObject.NULL)
        }
        val sessionObj = JSONObject()
            .put("type", "transcription")
            .put("audio", JSONObject().put("input", inputObj))
        ws.send(
            JSONObject()
                .put("type", "session.update")
                .put("session", sessionObj)
                .toString()
        )
    }

    private fun handleTextMessageLocked(ws: WebSocket, text: String) {
        val root = runCatching { JSONObject(text) }.getOrNull() ?: return
        if (config.protocol == SpeechWireProtocol.DashScopeInferenceWs) {
            handleInferenceMessageLocked(ws, root)
            return
        }
        val type = root.optString("type").trim()
        when (type) {
            "session.created", "transcription_session.created" -> {
                sendRealtimeSessionUpdateLocked(ws)
                if (config.protocol == SpeechWireProtocol.DashScopeQwenRealtimeWs) {
                    armSessionUpdateFallbackLocked {
                        synchronized(stateLock) {
                            if (!aborted && !terminalNotified && !ready && activeWebSocket === ws) {
                                markReadyLocked(ws)
                            }
                        }
                    }
                }
            }

            "session.updated", "transcription_session.updated" -> {
                markReadyLocked(ws)
            }

            "input_audio_buffer.committed" -> {
                if (config.enableServerVad) {
                    hasUncommittedAudio = false
                    uncommittedAudioMs = 0L
                }
            }

            "conversation.item.input_audio_transcription.delta" -> {
                val itemId = root.optString("item_id").ifEmpty { "oai-cur" }
                val delta = root.optString("delta")
                val combined = ((partialByItemId[itemId] ?: "") + delta)
                partialByItemId[itemId] = combined
                val clean = VoiceInputSupport.sanitizeRecognizedText(combined)
                if (clean.isNotEmpty()) {
                    runCatching { callbacks.onResult(StreamingSpeechResult(itemId, clean, isFinal = false)) }
                }
            }

            "conversation.item.input_audio_transcription.text" -> {
                val itemId = root.optString("item_id").ifEmpty { "qwen-cur" }
                val combined = root.optString("text") + root.optString("stash")
                val clean = VoiceInputSupport.sanitizeRecognizedText(combined)
                if (clean.isNotEmpty()) {
                    runCatching { callbacks.onResult(StreamingSpeechResult(itemId, clean, isFinal = false)) }
                }
            }

            "conversation.item.input_audio_transcription.completed" -> {
                if (pendingCommits > 0) pendingCommits--
                if (config.enableServerVad) {
                    hasUncommittedAudio = false
                    uncommittedAudioMs = 0L
                }
                val itemId = root.optString("item_id").ifEmpty { "oai-cur" }
                val acc = partialByItemId.remove(itemId).orEmpty()
                val rawTranscript = root.optString("transcript").ifBlank { acc }
                val clean = VoiceInputSupport.sanitizeRecognizedText(rawTranscript)
                if (clean.isNotEmpty()) {
                    runCatching { callbacks.onResult(StreamingSpeechResult(itemId, clean, isFinal = true)) }
                }
                if (finishSent && config.protocol != SpeechWireProtocol.DashScopeQwenRealtimeWs && pendingCommits == 0) {
                    finishCleanlyLocked(ws)
                }
            }

            "conversation.item.input_audio_transcription.failed" -> {
                if (pendingCommits > 0) pendingCommits--
                val errObj = root.optJSONObject("error")
                val code = errObj?.optString("code").orEmpty().trim()
                val detail = AiModelCatalogClient.extractErrorText(root)
                if (finishSent && isCommitEmptyError(code, detail)) {
                    if (config.protocol == SpeechWireProtocol.DashScopeQwenRealtimeWs || pendingCommits == 0) {
                        finishCleanlyLocked(ws)
                    }
                    return
                }
                val msg = detail.ifBlank { "Realtime transcription failed." }
                failLocked(AiModelCatalogClient.sanitizeErrorMessage(msg, apiKey = config.apiKey))
            }

            "session.finished" -> {
                finishCleanlyLocked(ws)
            }

            "error" -> {
                val errObj = root.optJSONObject("error")
                val code = errObj?.optString("code").orEmpty().trim()
                val detail = AiModelCatalogClient.extractErrorText(root)
                if (finishSent && isCommitEmptyError(code, detail)) {
                    if (pendingCommits > 0) pendingCommits--
                    if (config.protocol == SpeechWireProtocol.DashScopeQwenRealtimeWs || pendingCommits == 0) {
                        finishCleanlyLocked(ws)
                    }
                    return
                }
                val msg = detail.ifBlank { "Realtime ASR error." }
                failLocked(AiModelCatalogClient.sanitizeErrorMessage(msg, apiKey = config.apiKey))
            }
        }
    }

    private fun handleInferenceMessageLocked(ws: WebSocket, root: JSONObject) {
        val header = root.optJSONObject("header") ?: return
        when (header.optString("event").trim()) {
            "task-started" -> {
                markReadyLocked(ws)
            }

            "result-generated" -> {
                val sentence = root.optJSONObject("payload")
                    ?.optJSONObject("output")
                    ?.optJSONObject("sentence") ?: return
                if (sentence.optBoolean("heartbeat", false)) return
                val rawText = sentence.optString("text")
                val clean = VoiceInputSupport.sanitizeRecognizedText(rawText)
                val sentenceEnd = if (sentence.has("sentence_end")) {
                    sentence.optBoolean("sentence_end", false)
                } else {
                    sentence.has("end_time") && !sentence.isNull("end_time")
                }
                val sid = if (sentence.has("sentence_id") && !sentence.isNull("sentence_id")) {
                    sentence.opt("sentence_id")?.toString()?.trim().orEmpty()
                } else {
                    ""
                }
                val segId = if (sid.isNotEmpty()) "ds-$sid" else "ds-$inferenceSegmentSeq"
                if (clean.isNotEmpty()) {
                    runCatching { callbacks.onResult(StreamingSpeechResult(segId, clean, isFinal = sentenceEnd)) }
                }
                if (sentenceEnd) {
                    inferenceSegmentSeq++
                }
            }

            "task-finished" -> {
                finishCleanlyLocked(ws)
            }

            "task-failed" -> {
                val msg = header.optString("error_message").trim()
                val code = header.optString("error_code").trim()
                val detail = when {
                    msg.isNotEmpty() -> msg
                    code.isNotEmpty() -> code
                    else -> "DashScope ASR task failed."
                }
                failLocked(AiModelCatalogClient.sanitizeErrorMessage(detail, apiKey = config.apiKey))
            }
        }
    }

    private fun isCommitEmptyError(code: String, detail: String): Boolean {
        val lowerDetail = detail.lowercase()
        return code == "input_audio_buffer_commit_empty" ||
            ("commit" in lowerDetail && "empty" in lowerDetail) ||
            "buffer too small" in lowerDetail
    }

    private fun finishCleanlyLocked(ws: WebSocket?) {
        if (aborted || terminalNotified) return
        terminalNotified = true
        cancelTimeoutLocked()
        cancelSessionUpdateFallbackLocked()
        preReadyQueue.clear()
        preReadyBufferedBytes = 0
        runCatching { ws?.close(1000, "finished") }
        runCatching { callbacks.onFinished() }
        runCatching { finishScheduler.shutdownNow() }
    }

    private fun failLocked(safeError: String) {
        if (aborted || terminalNotified) return
        terminalNotified = true
        cancelTimeoutLocked()
        cancelSessionUpdateFallbackLocked()
        preReadyQueue.clear()
        preReadyBufferedBytes = 0
        val wsToCancel = activeWebSocket
        activeWebSocket = null
        runCatching { wsToCancel?.cancel() }
        runCatching { callbacks.onError(safeError) }
        runCatching { finishScheduler.shutdownNow() }
    }

    private fun armSessionUpdateFallbackLocked(action: () -> Unit) {
        cancelSessionUpdateFallbackLocked()
        runCatching {
            sessionUpdateFallbackFuture = finishScheduler.schedule(
                action,
                SESSION_UPDATE_FALLBACK_MS,
                TimeUnit.MILLISECONDS,
            )
        }
    }

    private fun cancelSessionUpdateFallbackLocked() {
        sessionUpdateFallbackFuture?.cancel(false)
        sessionUpdateFallbackFuture = null
    }

    private fun armTimeoutLocked(delayMs: Long, action: () -> Unit) {
        cancelTimeoutLocked()
        runCatching {
            finishTimerFuture = finishScheduler.schedule(
                action,
                delayMs.coerceAtLeast(300L),
                TimeUnit.MILLISECONDS,
            )
        }
    }

    private fun cancelTimeoutLocked() {
        finishTimerFuture?.cancel(false)
        finishTimerFuture = null
    }

    private companion object {
        const val WAIT_READY_FINISH_TIMEOUT_MS = 4_000L
        const val SESSION_UPDATE_FALLBACK_MS = 1_200L

        fun resampleMonoPcm16(samples: ShortArray, count: Int, fromRate: Int, toRate: Int): ShortArray {
            val safeCount = count.coerceAtMost(samples.size)
            if (safeCount <= 0 || fromRate <= 0 || toRate <= 0) return ShortArray(0)
            if (fromRate == toRate) {
                return if (safeCount == samples.size) samples else samples.copyOf(safeCount)
            }
            val targetCount = ((safeCount.toLong() * toRate) / fromRate).toInt().coerceAtLeast(1)
            return ShortArray(targetCount) { i ->
                val pos = i.toLong() * fromRate
                val left = (pos / toRate).toInt().coerceAtMost(safeCount - 1)
                val frac = (pos % toRate).toInt()
                val right = (left + 1).coerceAtMost(safeCount - 1)
                ((samples[left] * (toRate - frac) + samples[right] * frac) / toRate).toShort()
            }
        }

        fun pcm16ToLeBytes(samples: ShortArray): ByteArray {
            val buf = ByteBuffer.allocate(samples.size * 2).order(ByteOrder.LITTLE_ENDIAN)
            for (s in samples) {
                buf.putShort(s)
            }
            return buf.array()
        }

        fun computeLePcm16Rms(pcmBytes: ByteArray): Float {
            val sampleCount = pcmBytes.size / 2
            if (sampleCount <= 0) return 0f
            var sumSq = 0.0
            for (i in 0 until sampleCount) {
                val lo = pcmBytes[i * 2].toInt() and 0xFF
                val hi = pcmBytes[i * 2 + 1].toInt()
                val s = ((hi shl 8) or lo).toShort().toDouble() / 32768.0
                sumSq += s * s
            }
            return kotlin.math.sqrt(sumSq / sampleCount).toFloat()
        }
    }
}
