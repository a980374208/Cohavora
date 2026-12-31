// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AiAgentProfile
import com.cohavora.core.model.AiProtocolDialect
import com.cohavora.core.model.AiReasoningEffort
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.CopilotImageAttachment
import com.cohavora.core.model.CopilotProbeResultUi
import com.cohavora.core.network.SafeLogRedactor
import com.cohavora.kernel.runCatchingLogged
import okhttp3.Call
import okhttp3.Callback
import okhttp3.HttpUrl
import okhttp3.HttpUrl.Companion.toHttpUrl
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import okhttp3.Response
import okio.BufferedSource
import org.json.JSONArray
import org.json.JSONObject
import java.io.IOException
import java.net.URI
import java.util.UUID
import java.util.concurrent.atomic.AtomicBoolean

enum class TurnRole {
    User,
    Assistant,
    Tool,
}

data class StreamToolCall(
    val id: String,
    val name: String,
    val argumentsJson: String,
    val thoughtSignature: String = "",
)

data class ThinkingBlockPayload(
    val type: String,
    val thinking: String,
    val signature: String = "",
)

data class TurnPayload(
    val role: TurnRole,
    val content: String = "",
    val images: List<CopilotImageAttachment> = emptyList(),
    val toolCalls: List<StreamToolCall> = emptyList(),
    val toolCallId: String = "",
    val toolName: String = "",
    val thinkingBlocks: List<ThinkingBlockPayload> = emptyList(),
)

data class StreamDelta(
    val contentDelta: String = "",
    val thinkingDelta: String = "",
    val toolCalls: List<StreamToolCall> = emptyList(),
    val thinkingBlocks: List<ThinkingBlockPayload> = emptyList(),
    val finishReason: String = "",
    val isDone: Boolean = false,
)

data class StreamCompletedMessage(
    val content: String = "",
    val thinking: String = "",
    val toolCalls: List<StreamToolCall> = emptyList(),
    val thinkingBlocks: List<ThinkingBlockPayload> = emptyList(),
    val finishReason: String = "",
    val followupFiltered: Boolean = false,
    val followupParseStatus: Int = 0,
    val followupRawJson: String = "",
)

object AiStreamingTransport {
    private const val TAG = "AiStreamingTransport"
    private const val MAX_MODEL_LEN = 160
    private const val MAX_ERROR_BODY_BYTES = 64L * 1024L
    private const val MAX_NON_STREAM_BODY_BYTES = 4L * 1024L * 1024L
    private const val MAX_SSE_EVENT_BYTES = 2 * 1024 * 1024
    private const val ANTHROPIC_API_VERSION = "2023-06-01"

    internal data class RequestTimeoutConfig(
        val connectTimeoutMs: Int,
        val idleTimeoutMs: Int,
    )

    fun isValidProfileConfig(profile: AiAgentProfile, apiKey: String): Boolean {
        val model = profile.model.trim()
        if (model.length !in 1..MAX_MODEL_LEN) return false
        val url = runCatchingLogged(TAG, "validate_endpoint_url") {
            resolveEndpointHttpUrl(profile, stream = true)
        }.getOrNull() ?: return false
        val isLoopback = AiModelCapabilitiesResolver.isLoopbackHost(url.host)
        return runCatchingLogged(TAG, "validate_api_key") {
            AiModelCatalogClient.validateApiKeyOrBlankOnLoopback(apiKey, isLoopback)
        }.isSuccess
    }

    internal fun buildGeminiHttpUrl(endpoint: String, model: String, stream: Boolean): HttpUrl {
        val trimmed = endpoint.trim()
        require(trimmed.length in 1..2048 && '\\' !in trimmed) {
            "Invalid endpoint URL."
        }
        val uri = try {
            URI(trimmed)
        } catch (_: Exception) {
            throw IllegalArgumentException("Invalid endpoint URL syntax.")
        }
        val rawPath = uri.rawPath.orEmpty()
        var trimmedRawPath = rawPath
        while (trimmedRawPath.length > 1 && trimmedRawPath.endsWith('/')) {
            trimmedRawPath = trimmedRawPath.dropLast(1)
        }
        val rawQuery = uri.rawQuery
        val allowedStreamQuery = stream &&
            trimmedRawPath.endsWith(":streamGenerateContent", ignoreCase = true) &&
            rawQuery == "alt=sse"
        val scheme = uri.scheme?.lowercase().orEmpty()
        val uriHost = uri.host.orEmpty()
        require(
            (scheme == "https" || (scheme == "http" && AiModelCapabilitiesResolver.isLoopbackHost(uriHost))) &&
                uriHost.isNotBlank() &&
                uri.rawUserInfo == null &&
                uri.rawFragment == null &&
                (rawQuery == null || allowedStreamQuery)
        ) {
            "HTTPS or loopback HTTP endpoint without embedded credentials, unexpected query, or fragment is required."
        }
        require(AiModelCatalogClient.hasSafePath(rawPath)) {
            "Endpoint URL contains an unsafe path."
        }
        val httpUrl = trimmed.toHttpUrl()
        require(
            httpUrl.scheme == "https" ||
                (httpUrl.scheme == "http" && AiModelCapabilitiesResolver.isLoopbackHost(httpUrl.host))
        ) {
            "HTTPS or loopback HTTP endpoint is required."
        }
        require(AiModelCatalogClient.hasSafePath(httpUrl.encodedPath)) {
            "Endpoint URL contains an unsafe path."
        }

        var cleanModel = model.trim()
        if (cleanModel.startsWith("models/", ignoreCase = true)) {
            cleanModel = cleanModel.substring(7).trim()
        }
        require(
            cleanModel.length in 1..MAX_MODEL_LEN &&
                cleanModel != "." &&
                cleanModel != ".." &&
                cleanModel.none {
                    it.isWhitespace() || it.isISOControl() || it in charArrayOf('/', '\\', '?', '#', '%')
                } &&
                AiModelCatalogClient.hasSafePath("/$cleanModel")
        ) {
            "Invalid Gemini model identifier."
        }

        var path = httpUrl.encodedPath.ifEmpty { "/" }
        while (path.length > 1 && path.endsWith('/')) {
            path = path.dropLast(1)
        }
        val action = if (stream) ":streamGenerateContent" else ":generateContent"
        val resolvedPath = when {
            path.endsWith(":streamGenerateContent", ignoreCase = true) ||
                path.endsWith(":generateContent", ignoreCase = true) -> {
                val lastSlash = path.lastIndexOf('/')
                val prefix = if (lastSlash > 0) path.substring(0, lastSlash) else "/v1beta/models"
                "$prefix/$cleanModel$action"
            }
            path.endsWith("/models", ignoreCase = true) -> "$path/$cleanModel$action"
            path == "/" -> "/v1beta/models/$cleanModel$action"
            else -> "$path/models/$cleanModel$action"
        }
        require(AiModelCatalogClient.hasSafePath(resolvedPath)) {
            "Endpoint URL contains an unsafe path."
        }

        val builder = httpUrl.newBuilder()
            .query(null)
            .fragment(null)
            .encodedPath(resolvedPath)
        if (stream) {
            builder.addQueryParameter("alt", "sse")
        }
        return builder.build()
    }

    private fun resolveEndpointHttpUrl(profile: AiAgentProfile, stream: Boolean): HttpUrl {
        return when (profile.protocol) {
            AiProtocolDialect.OpenAiChatSse ->
                AiModelCatalogClient.resolveChatCompletionsUrl(profile.endpoint).toHttpUrl()
            AiProtocolDialect.OpenAiResponsesSse ->
                AiModelCatalogClient.resolveResponsesUrl(profile.endpoint).toHttpUrl()
            AiProtocolDialect.AnthropicMessagesSse ->
                AiModelCatalogClient.resolveAnthropicMessagesUrl(profile.endpoint).toHttpUrl()
            AiProtocolDialect.GeminiSse ->
                buildGeminiHttpUrl(profile.endpoint, profile.model, stream = stream)
        }
    }

    fun buildChatStreamRequest(
        profile: AiAgentProfile,
        apiKey: String,
        systemPrompt: String,
        turns: List<TurnPayload>,
        toolsJson: JSONArray?,
        disableToolCalls: Boolean = false,
    ): Request = buildChatRequest(
        profile = profile,
        apiKey = apiKey,
        systemPrompt = systemPrompt,
        turns = turns,
        toolsJson = toolsJson,
        stream = true,
        disableToolCalls = disableToolCalls,
    )

    internal fun buildChatRequest(
        profile: AiAgentProfile,
        apiKey: String,
        systemPrompt: String,
        turns: List<TurnPayload>,
        toolsJson: JSONArray?,
        stream: Boolean,
        disableToolCalls: Boolean = false,
    ): Request {
        val cleanModel = profile.model.trim()
        require(cleanModel.length in 1..MAX_MODEL_LEN) { "Model name is required." }
        val url = resolveEndpointHttpUrl(profile, stream = stream)
        val isLoopback = AiModelCapabilitiesResolver.isLoopbackHost(url.host)
        val cleanKey = AiModelCatalogClient.validateApiKeyOrBlankOnLoopback(apiKey, isLoopback)
        val cleanSystem = systemPrompt.trim()

        val payloadJson = when (profile.protocol) {
            AiProtocolDialect.OpenAiChatSse ->
                buildOpenAiChatPayload(profile, cleanModel, cleanSystem, turns, toolsJson, stream)
            AiProtocolDialect.OpenAiResponsesSse ->
                buildOpenAiResponsesPayload(profile, cleanModel, cleanSystem, turns, toolsJson, stream)
            AiProtocolDialect.AnthropicMessagesSse ->
                buildAnthropicMessagesPayload(profile, cleanModel, cleanSystem, turns, toolsJson, stream, disableToolCalls)
            AiProtocolDialect.GeminiSse ->
                buildGeminiPayload(profile, cleanModel, cleanSystem, turns, toolsJson)
        }

        val builder = Request.Builder()
            .url(url)
            .header("Accept", if (stream) "text/event-stream, application/json" else "application/json, text/event-stream")
            .header("Cache-Control", "no-cache")
            .tag(RequestTimeoutConfig::class.java, RequestTimeoutConfig(profile.connectTimeoutMs, profile.idleTimeoutMs))
            .post(payloadJson.toString().toRequestBody("application/json; charset=utf-8".toMediaType()))

        val flags = AiModelCapabilitiesResolver.applyValidatedCustomHeaders(builder, profile.customHeaders)
        when (profile.protocol) {
            AiProtocolDialect.OpenAiChatSse,
            AiProtocolDialect.OpenAiResponsesSse -> {
                if (!flags.hasAuthorization && cleanKey.isNotEmpty()) {
                    builder.header("Authorization", "Bearer $cleanKey")
                }
            }
            AiProtocolDialect.AnthropicMessagesSse -> {
                if (!flags.hasAnthropicVersion) {
                    builder.header("anthropic-version", ANTHROPIC_API_VERSION)
                }
                if (!flags.hasXApiKey && !flags.hasAuthorization && cleanKey.isNotEmpty()) {
                    builder.header("x-api-key", cleanKey)
                }
            }
            AiProtocolDialect.GeminiSse -> {
                if (!flags.hasXGoogApiKey && !flags.hasAuthorization && cleanKey.isNotEmpty()) {
                    builder.header("x-goog-api-key", cleanKey)
                }
            }
        }
        return builder.build()
    }

    internal fun buildNonStreamingCall(
        endpoint: String,
        model: String,
        apiKey: String,
        protocol: AiProtocolDialect,
        systemPrompt: String,
        userText: String,
        temperature: Double? = null,
        customHeaders: Map<String, String> = emptyMap(),
        connectTimeoutMs: Int = AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS,
        idleTimeoutMs: Int = AiAgentProfile.DEFAULT_IDLE_TIMEOUT_MS,
    ): Call {
        val profile = AiAgentProfile(
            protocol = protocol,
            endpoint = endpoint.trim(),
            model = model.trim(),
            temperature = temperature ?: AiAgentProfile.DEFAULT_TEMPERATURE,
            reasoningEffort = AiReasoningEffort.Default,
            enableSemanticFollowups = false,
            customHeaders = customHeaders,
            connectTimeoutMs = connectTimeoutMs,
            idleTimeoutMs = idleTimeoutMs,
        )
        val req = buildChatRequest(
            profile = profile,
            apiKey = apiKey,
            systemPrompt = systemPrompt,
            turns = listOf(TurnPayload(role = TurnRole.User, content = userText)),
            toolsJson = null,
            stream = false,
        )
        return MeetingAiTransport.clientForTimeouts(connectTimeoutMs, idleTimeoutMs).newCall(req)
    }

    internal fun extractNonStreamingResponseText(rawJson: String, cleanKey: String = ""): String {
        var resolvedText = ""
        var failure: Throwable? = null
        parseNonStreamingJsonPayload(
            payload = rawJson,
            cleanKey = cleanKey.trim(),
            enableFollowupExtraction = false,
            onDelta = {},
            onSuccess = { msg -> resolvedText = msg.content },
            onFailure = { err -> failure = err },
        )
        failure?.let { throw it }
        return resolvedText.trim()
    }

    internal fun requestTimeouts(request: Request): RequestTimeoutConfig =
        request.tag(RequestTimeoutConfig::class.java) ?: RequestTimeoutConfig(
            AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS, AiAgentProfile.DEFAULT_IDLE_TIMEOUT_MS
        )

    fun executeStream(
        request: Request,
        protocol: AiProtocolDialect,
        apiKey: String,
        callFactory: ((Request) -> Call)? = null,
        enableFollowupExtraction: Boolean = false,
        onDelta: (StreamDelta) -> Unit,
        onComplete: (Result<StreamCompletedMessage>) -> Unit,
    ): () -> Unit {
        val timeoutCfg = requestTimeouts(request)
        return executeStream(
            request = request,
            protocol = protocol,
            apiKey = apiKey,
            connectTimeoutMs = timeoutCfg.connectTimeoutMs,
            idleTimeoutMs = timeoutCfg.idleTimeoutMs,
            callFactory = callFactory,
            enableFollowupExtraction = enableFollowupExtraction,
            onDelta = onDelta,
            onComplete = onComplete,
        )
    }

    fun executeStream(
        request: Request,
        protocol: AiProtocolDialect,
        apiKey: String,
        connectTimeoutMs: Int,
        idleTimeoutMs: Int,
        callFactory: ((Request) -> Call)? = null,
        enableFollowupExtraction: Boolean = false,
        onDelta: (StreamDelta) -> Unit,
        onComplete: (Result<StreamCompletedMessage>) -> Unit,
    ): () -> Unit {
        val cleanKey = apiKey.trim()
        val effectiveCallFactory = callFactory
            ?: MeetingAiTransport.clientForTimeouts(connectTimeoutMs, idleTimeoutMs)::newCall
        val call = try {
            effectiveCallFactory(request)
        } catch (ex: Exception) {
            onComplete(
                Result.failure(
                    IllegalStateException(
                        AiModelCatalogClient.sanitizeErrorMessage(
                            ex.message ?: "Failed to create network request.",
                            apiKey = cleanKey,
                        )
                    )
                )
            )
            return {}
        }

        val completed = AtomicBoolean(false)
        val cancelledByCaller = AtomicBoolean(false)

        fun finishSuccess(msg: StreamCompletedMessage) {
            if (completed.compareAndSet(false, true)) {
                onComplete(Result.success(msg))
            }
        }

        fun finishFailure(error: Throwable) {
            if (completed.compareAndSet(false, true)) {
                onComplete(Result.failure(error))
            }
        }

        call.enqueue(object : Callback {
            override fun onFailure(call: Call, e: IOException) {
                val msg = if (call.isCanceled() || cancelledByCaller.get()) {
                    "Request cancelled."
                } else {
                    AiModelCatalogClient.sanitizeErrorMessage(
                        e.message ?: "Network request failed.",
                        apiKey = cleanKey,
                    )
                }
                finishFailure(IOException(msg))
            }

            override fun onResponse(call: Call, response: Response) {
                response.use { resp ->
                    if (resp.code in 300..399) {
                        finishFailure(
                            AssistantHttpException(
                                "HTTP redirects are blocked for security (HTTP ${resp.code})."
                            )
                        )
                        return
                    }
                    if (!resp.isSuccessful) {
                        val bodyText = readBoundedBody(resp.body?.source(), MAX_ERROR_BODY_BYTES)
                        val jsonErr = runCatchingLogged(TAG, "parse_stream_error_json") {
                            AiModelCatalogClient.extractErrorText(JSONObject(bodyText))
                        }.getOrNull().orEmpty()
                        val rawDetail = when {
                            jsonErr.isNotBlank() -> jsonErr
                            bodyText.isNotBlank() -> bodyText.trim().take(256)
                            else -> resp.message
                        }
                        finishFailure(
                            AssistantHttpException(
                                AiModelCatalogClient.sanitizeErrorMessage(
                                    rawDetail,
                                    httpStatus = resp.code,
                                    apiKey = cleanKey,
                                )
                            )
                        )
                        return
                    }

                    val body = resp.body
                    if (body == null) {
                        finishFailure(AssistantHttpException("Empty response body from agent endpoint."))
                        return
                    }

                    val contentType = resp.header("Content-Type").orEmpty().lowercase()
                    val isExplicitJson = contentType.contains("application/json") &&
                        !contentType.contains("text/event-stream")
                    if (isExplicitJson) {
                        handleJsonBody(
                            source = body.source(),
                            cleanKey = cleanKey,
                            enableFollowupExtraction = enableFollowupExtraction,
                            onDelta = onDelta,
                            onSuccess = ::finishSuccess,
                            onFailure = ::finishFailure,
                        )
                        return
                    }

                    handleSseOrFallbackBody(
                        source = body.source(),
                        protocol = protocol,
                        cleanKey = cleanKey,
                        enableFollowupExtraction = enableFollowupExtraction,
                        isCancelled = { call.isCanceled() || cancelledByCaller.get() },
                        onDelta = onDelta,
                        onSuccess = ::finishSuccess,
                        onFailure = ::finishFailure,
                    )
                }
            }
        })

        return {
            cancelledByCaller.set(true)
            call.cancel()
        }
    }

    fun probeConnection(
        profile: AiAgentProfile,
        apiKey: String,
        callFactory: ((Request) -> Call)? = null,
        onComplete: (CopilotProbeResultUi) -> Unit,
    ): () -> Unit {
        val cleanKey = apiKey.trim()
        val request = try {
            require(isValidProfileConfig(profile, cleanKey)) {
                AppStrings.get(S.media_assistant_check_config)
            }
            buildChatRequest(
                profile = profile,
                apiKey = cleanKey,
                systemPrompt = "",
                turns = listOf(TurnPayload(role = TurnRole.User, content = "Reply with OK.")),
                toolsJson = null,
                stream = false,
            )
        } catch (ex: Exception) {
            onComplete(
                CopilotProbeResultUi(
                    probing = false,
                    success = false,
                    latencyMs = 0L,
                    message = AiModelCatalogClient.sanitizeErrorMessage(
                        ex.message ?: AppStrings.get(S.media_assistant_check_config),
                        apiKey = cleanKey,
                    ),
                )
            )
            return {}
        }

        val startNs = System.nanoTime()
        val completed = AtomicBoolean(false)
        val cancelledByCaller = AtomicBoolean(false)
        val effectiveCallFactory = callFactory
            ?: MeetingAiTransport.clientForTimeouts(profile.connectTimeoutMs, profile.idleTimeoutMs)::newCall
        val call = try {
            effectiveCallFactory(request)
        } catch (ex: Exception) {
            onComplete(
                CopilotProbeResultUi(
                    probing = false,
                    success = false,
                    latencyMs = 0L,
                    message = AiModelCatalogClient.sanitizeErrorMessage(
                        ex.message ?: "Failed to create probe request.",
                        apiKey = cleanKey,
                    ),
                )
            )
            return {}
        }

        fun deliver(result: CopilotProbeResultUi) {
            if (completed.compareAndSet(false, true)) {
                onComplete(result)
            }
        }

        fun elapsedMs(): Long = maxOf(1L, (System.nanoTime() - startNs) / 1_000_000L)

        call.enqueue(object : Callback {
            override fun onFailure(call: Call, e: IOException) {
                val msg = if (call.isCanceled() || cancelledByCaller.get()) {
                    "Request cancelled."
                } else {
                    AiModelCatalogClient.sanitizeErrorMessage(
                        e.message ?: "Network request failed.",
                        apiKey = cleanKey,
                    )
                }
                deliver(
                    CopilotProbeResultUi(
                        probing = false,
                        success = false,
                        latencyMs = elapsedMs(),
                        message = msg,
                    )
                )
            }

            override fun onResponse(call: Call, response: Response) {
                response.use { resp ->
                    val latency = elapsedMs()
                    if (resp.code in 300..399) {
                        deliver(
                            CopilotProbeResultUi(
                                probing = false,
                                success = false,
                                latencyMs = latency,
                                message = "HTTP redirects are blocked for security (HTTP ${resp.code}).",
                            )
                        )
                        return
                    }
                    if (!resp.isSuccessful) {
                        val bodyText = readBoundedBody(resp.body?.source(), MAX_ERROR_BODY_BYTES)
                        val jsonErr = runCatchingLogged(TAG, "parse_probe_error_json") {
                            AiModelCatalogClient.extractErrorText(JSONObject(bodyText))
                        }.getOrNull().orEmpty()
                        val rawDetail = when {
                            jsonErr.isNotBlank() -> jsonErr
                            bodyText.isNotBlank() -> bodyText.trim().take(256)
                            else -> resp.message
                        }
                        deliver(
                            CopilotProbeResultUi(
                                probing = false,
                                success = false,
                                latencyMs = latency,
                                message = AiModelCatalogClient.sanitizeErrorMessage(
                                    rawDetail,
                                    httpStatus = resp.code,
                                    apiKey = cleanKey,
                                ),
                            )
                        )
                        return
                    }
                    val body = resp.body
                    val bodyText = if (body != null) {
                        val src = body.source()
                        if (src.request(MAX_NON_STREAM_BODY_BYTES + 1L)) {
                            deliver(
                                CopilotProbeResultUi(
                                    probing = false,
                                    success = false,
                                    latencyMs = latency,
                                    message = "Agent response exceeded maximum allowed size.",
                                )
                            )
                            return
                        }
                        src.readUtf8()
                    } else ""
                    val trimmed = bodyText.trim()
                    if (trimmed.startsWith("{")) {
                        val root = runCatchingLogged(TAG, "parse_probe_json") { JSONObject(trimmed) }.getOrNull()
                        if (root == null) {
                            deliver(
                                CopilotProbeResultUi(
                                    probing = false,
                                    success = false,
                                    latencyMs = latency,
                                    message = "Invalid JSON response from agent endpoint.",
                                )
                            )
                            return
                        }
                        val errVal = if (root.has("error") && !root.isNull("error")) root.opt("error") else null
                        if (errVal != null && errVal != false) {
                            deliver(
                                CopilotProbeResultUi(
                                    probing = false,
                                    success = false,
                                    latencyMs = latency,
                                    message = AiModelCatalogClient.sanitizeErrorMessage(
                                        AiModelCatalogClient.extractErrorText(root),
                                        apiKey = cleanKey,
                                    ),
                                )
                            )
                            return
                        }
                    }
                    deliver(
                        CopilotProbeResultUi(
                            probing = false,
                            success = true,
                            latencyMs = latency,
                            message = AppStrings.get(S.media_assistant_probe_ok, profile.model.trim(), latency),
                        )
                    )
                }
            }
        })

        return {
            cancelledByCaller.set(true)
            call.cancel()
        }
    }

    private fun handleJsonBody(
        source: BufferedSource,
        cleanKey: String,
        enableFollowupExtraction: Boolean,
        onDelta: (StreamDelta) -> Unit,
        onSuccess: (StreamCompletedMessage) -> Unit,
        onFailure: (Throwable) -> Unit,
    ) {
        if (source.request(MAX_NON_STREAM_BODY_BYTES + 1L)) {
            onFailure(AssistantHttpException("Agent response exceeded maximum allowed size."))
            return
        }
        val payload = source.readUtf8()
        parseNonStreamingJsonPayload(payload, cleanKey, enableFollowupExtraction, onDelta, onSuccess, onFailure)
    }

    private fun handleSseOrFallbackBody(
        source: BufferedSource,
        protocol: AiProtocolDialect,
        cleanKey: String,
        enableFollowupExtraction: Boolean,
        isCancelled: () -> Boolean,
        onDelta: (StreamDelta) -> Unit,
        onSuccess: (StreamCompletedMessage) -> Unit,
        onFailure: (Throwable) -> Unit,
    ) {
        val state = SseParseState()
        val thinkFilter = ThinkTagStreamFilter()
        val followupFilterHandle = if (enableFollowupExtraction) {
            com.cohavora.kernel.ProtocolNative.followupFilterCreate()
        } else {
            0L
        }
        var followupFlushed = false
        var followupStatus = 0
        var followupRawJson = ""
        val contentOut = StringBuilder()
        val thinkingOut = StringBuilder()
        val thinkingBlocksOut = ArrayList<ThinkingBlockPayload>()
        var finishReason = ""
        var currentEvent = ""
        val dataBuf = StringBuilder()
        var hasData = false
        var firstLineChecked = false
        val jsonFallbackBuf = StringBuilder()
        var readingJsonFallback = false

        fun flushFollowupFilterOnce(): String {
            if (followupFilterHandle == 0L || followupFlushed) return ""
            followupFlushed = true
            val flushStr = com.cohavora.kernel.ProtocolNative.followupFilterFlushJson(followupFilterHandle)
            val flushObj = runCatching { JSONObject(flushStr) }.getOrNull()
            followupStatus = flushObj?.optInt("status", 0) ?: 0
            followupRawJson = flushObj?.optString("rawJson", "").orEmpty()
            return flushObj?.optString("cleanTail", "").orEmpty()
        }

        fun emitFiltered(rawContent: String, rawThinking: String, tools: List<StreamToolCall>, blocks: List<ThinkingBlockPayload>, reason: String, isDone: Boolean) {
            var cDelta = rawContent
            var tDelta = rawThinking
            if (tDelta.isEmpty() && cDelta.isNotEmpty()) {
                val (fc, ft) = thinkFilter.feed(cDelta)
                cDelta = fc
                tDelta = ft
            }
            if (isDone) {
                val (tc, tt) = thinkFilter.flush()
                if (tc.isNotEmpty()) cDelta += tc
                if (tt.isNotEmpty()) tDelta += tt
            }
            if (followupFilterHandle != 0L) {
                if (cDelta.isNotEmpty()) {
                    cDelta = com.cohavora.kernel.ProtocolNative.followupFilterFeed(followupFilterHandle, cDelta)
                }
                if (isDone) {
                    val tail = flushFollowupFilterOnce()
                    if (tail.isNotEmpty()) cDelta += tail
                }
            }
            if (cDelta.isNotEmpty()) contentOut.append(cDelta)
            if (tDelta.isNotEmpty()) thinkingOut.append(tDelta)
            if (blocks.isNotEmpty()) thinkingBlocksOut.addAll(blocks)
            if (reason.isNotEmpty()) finishReason = reason
            if (cDelta.isNotEmpty() || tDelta.isNotEmpty() || tools.isNotEmpty() || blocks.isNotEmpty() || reason.isNotEmpty() || isDone) {
                onDelta(
                    StreamDelta(
                        contentDelta = cDelta,
                        thinkingDelta = tDelta,
                        toolCalls = tools,
                        thinkingBlocks = blocks,
                        finishReason = reason,
                        isDone = isDone,
                    )
                )
            }
        }

        fun dispatchBufferedEvent(): Boolean {
            if (!hasData) {
                currentEvent = ""
                dataBuf.setLength(0)
                return true
            }
            val evName = currentEvent
            val evData = dataBuf.toString()
            currentEvent = ""
            dataBuf.setLength(0)
            hasData = false

            val trimmed = evData.trim()
            if (trimmed.isEmpty()) return true
            if (trimmed == "[DONE]") {
                val finalTools = state.snapshotToolCalls()
                emitFiltered("", "", finalTools, emptyList(), finishReason, isDone = true)
                return false // stop stream cleanly
            }
            val obj = runCatchingLogged(TAG, "parse_sse_event_json") { JSONObject(trimmed) }.getOrNull() ?: return true
            val errVal = if (obj.has("error") && !obj.isNull("error")) obj.opt("error") else null
            if (errVal != null && errVal != false) {
                val rawErr = AiModelCatalogClient.extractErrorText(obj)
                onFailure(
                    AssistantHttpException(
                        AiModelCatalogClient.sanitizeErrorMessage(rawErr, apiKey = cleanKey)
                    )
                )
                return false
            }

            val effectiveProtocol = if (
                protocol != AiProtocolDialect.OpenAiResponsesSse &&
                (evName.startsWith("response.") || (obj.opt("type") as? String).orEmpty().startsWith("response."))
            ) {
                AiProtocolDialect.OpenAiResponsesSse
            } else {
                protocol
            }

            val parsed = when (effectiveProtocol) {
                AiProtocolDialect.OpenAiChatSse -> parseOpenAiChatDelta(obj, state)
                AiProtocolDialect.OpenAiResponsesSse -> parseOpenAiResponsesDelta(evName, obj, state, cleanKey)
                AiProtocolDialect.AnthropicMessagesSse -> parseAnthropicDelta(evName, obj, state, cleanKey)
                AiProtocolDialect.GeminiSse -> parseGeminiDelta(obj, state, cleanKey)
            }
            if (parsed.error != null) {
                onFailure(AssistantHttpException(parsed.error))
                return false
            }
            val toolsSnapshot = if (parsed.toolCallsUpdated || parsed.isDone ||
                parsed.finishReason == "tool_calls" || parsed.finishReason == "tool_use"
            ) {
                state.snapshotToolCalls()
            } else {
                emptyList()
            }
            emitFiltered(
                rawContent = parsed.contentDelta,
                rawThinking = parsed.thinkingDelta,
                tools = toolsSnapshot,
                blocks = parsed.thinkingBlocks,
                reason = parsed.finishReason,
                isDone = parsed.isDone,
            )
            return !parsed.isDone
        }

        try {
            try {
                while (!isCancelled()) {
                    val rawLine = source.readUtf8Line() ?: break
                    var line = rawLine
                    if (!firstLineChecked) {
                        firstLineChecked = true
                        if (line.startsWith("\uFEFF")) {
                            line = line.substring(1)
                        }
                        val trimmedLead = line.trimStart()
                        if (trimmedLead.startsWith("{")) {
                            readingJsonFallback = true
                        }
                    }
                    if (readingJsonFallback) {
                        if (jsonFallbackBuf.length + line.length + 1 > MAX_NON_STREAM_BODY_BYTES) {
                            onFailure(AssistantHttpException("Agent response exceeded maximum allowed size."))
                            return
                        }
                        jsonFallbackBuf.append(line).append('\n')
                        continue
                    }
                    if (line.isEmpty()) {
                        if (!dispatchBufferedEvent()) break
                        continue
                    }
                    if (line.startsWith(":")) continue

                    val colon = line.indexOf(':')
                    val field = if (colon >= 0) line.substring(0, colon) else line
                    var value = if (colon >= 0) line.substring(colon + 1) else ""
                    if (value.startsWith(" ")) {
                        value = value.substring(1)
                    }
                    when (field) {
                        "data" -> {
                            if (dataBuf.length + value.length + 1 > MAX_SSE_EVENT_BYTES) {
                                onFailure(AssistantHttpException("SSE event payload exceeded maximum allowed size."))
                                return
                            }
                            if (hasData) dataBuf.append('\n')
                            dataBuf.append(value)
                            hasData = true
                        }
                        "event" -> currentEvent = value
                    }
                }
            } catch (ex: IOException) {
                val msg = if (isCancelled()) {
                    "Request cancelled."
                } else {
                    AiModelCatalogClient.sanitizeErrorMessage(
                        ex.message ?: "Stream read failed.",
                        apiKey = cleanKey,
                    )
                }
                onFailure(IOException(msg))
                return
            }

            if (isCancelled()) {
                onFailure(IOException("Request cancelled."))
                return
            }

            if (readingJsonFallback) {
                parseNonStreamingJsonPayload(
                    jsonFallbackBuf.toString(),
                    cleanKey,
                    enableFollowupExtraction,
                    onDelta,
                    onSuccess,
                    onFailure,
                )
                return
            }

            if (hasData) {
                dispatchBufferedEvent()
            } else {
                var (tailC, tailT) = thinkFilter.flush()
                if (followupFilterHandle != 0L) {
                    if (tailC.isNotEmpty()) {
                        tailC = com.cohavora.kernel.ProtocolNative.followupFilterFeed(followupFilterHandle, tailC)
                    }
                    val fTail = flushFollowupFilterOnce()
                    if (fTail.isNotEmpty()) tailC += fTail
                }
                if (tailC.isNotEmpty() || tailT.isNotEmpty()) {
                    if (tailC.isNotEmpty()) contentOut.append(tailC)
                    if (tailT.isNotEmpty()) thinkingOut.append(tailT)
                    onDelta(
                        StreamDelta(
                            contentDelta = tailC,
                            thinkingDelta = tailT,
                            toolCalls = state.snapshotToolCalls(),
                            finishReason = finishReason,
                            isDone = true,
                        )
                    )
                }
            }
            if (followupFilterHandle != 0L && !followupFlushed) {
                val fTail = flushFollowupFilterOnce()
                if (fTail.isNotEmpty()) {
                    contentOut.append(fTail)
                    onDelta(
                        StreamDelta(
                            contentDelta = fTail,
                            toolCalls = state.snapshotToolCalls(),
                            finishReason = finishReason,
                            isDone = true,
                        )
                    )
                }
            }

            val finalTools = state.finalizeToolCalls()
            onSuccess(
                StreamCompletedMessage(
                    content = contentOut.toString(),
                    thinking = thinkingOut.toString(),
                    toolCalls = finalTools,
                    thinkingBlocks = thinkingBlocksOut.toList(),
                    finishReason = finishReason,
                    followupFiltered = followupFilterHandle != 0L,
                    followupParseStatus = followupStatus,
                    followupRawJson = followupRawJson,
                )
            )
        } finally {
            if (followupFilterHandle != 0L) {
                com.cohavora.kernel.ProtocolNative.followupFilterDestroy(followupFilterHandle)
            }
        }
    }

    private fun parseNonStreamingJsonPayload(
        payload: String,
        cleanKey: String,
        enableFollowupExtraction: Boolean,
        onDelta: (StreamDelta) -> Unit,
        onSuccess: (StreamCompletedMessage) -> Unit,
        onFailure: (Throwable) -> Unit,
    ) {
        val root = try {
            JSONObject(payload)
        } catch (_: Exception) {
            onFailure(AssistantHttpException("Invalid JSON response from agent endpoint."))
            return
        }
        val errVal = if (root.has("error") && !root.isNull("error")) root.opt("error") else null
        if (errVal != null && errVal != false) {
            onFailure(
                AssistantHttpException(
                    AiModelCatalogClient.sanitizeErrorMessage(
                        AiModelCatalogClient.extractErrorText(root),
                        apiKey = cleanKey,
                    )
                )
            )
            return
        }

        var rawText = ""
        var rawThinking = ""
        val toolCalls = ArrayList<StreamToolCall>()
        val thinkingBlocks = ArrayList<ThinkingBlockPayload>()
        var finishReason = ""

        val choices = root.optJSONArray("choices")
        if (choices != null && choices.length() > 0) {
            val first = choices.optJSONObject(0) ?: JSONObject()
            finishReason = (first.opt("finish_reason") as? String).orEmpty()
            val msgObj = first.optJSONObject("message")
            if (msgObj != null) {
                rawThinking = (msgObj.opt("reasoning_content") as? String)
                    ?: (msgObj.opt("reasoning") as? String)
                    ?: ""
                rawText = extractTextFromContentValue(msgObj.opt("content"))
                val tcArr = msgObj.optJSONArray("tool_calls")
                if (tcArr != null) {
                    val state = SseParseState()
                    accumulateOpenAiChatToolCalls(tcArr, state)
                    toolCalls.addAll(state.finalizeToolCalls())
                }
            }
            if (rawText.isEmpty()) {
                rawText = (first.opt("text") as? String).orEmpty()
            }
        } else if (root.has("output_text") && !root.isNull("output_text")) {
            rawText = (root.opt("output_text") as? String).orEmpty()
        } else if (root.optJSONArray("output") != null) {
            val outArr = root.getJSONArray("output")
            val textBuf = StringBuilder()
            val reasonBuf = StringBuilder()
            for (i in 0 until outArr.length()) {
                val outObj = outArr.optJSONObject(i) ?: continue
                val type = (outObj.opt("type") as? String).orEmpty()
                if (type == "function_call") {
                    val name = (outObj.opt("name") as? String).orEmpty()
                    if (name.isNotEmpty()) {
                        val id = (outObj.opt("call_id") as? String)?.takeIf { it.isNotBlank() }
                            ?: (outObj.opt("id") as? String)?.takeIf { it.isNotBlank() }
                            ?: nextFallbackCallId(toolCalls.size)
                        val args = (outObj.opt("arguments") as? String)?.takeIf { it.isNotBlank() } ?: "{}"
                        toolCalls.add(StreamToolCall(id = id, name = name, argumentsJson = args))
                    }
                    continue
                }
                if (type == "reasoning") {
                    val summaryArr = outObj.optJSONArray("summary")
                    if (summaryArr != null) {
                        for (sIdx in 0 until summaryArr.length()) {
                            val t = (summaryArr.optJSONObject(sIdx)?.opt("text") as? String).orEmpty()
                            if (t.isNotEmpty()) reasonBuf.append(t)
                        }
                    }
                }
                val contentArr = outObj.optJSONArray("content")
                if (contentArr != null) {
                    for (j in 0 until contentArr.length()) {
                        val t = (contentArr.optJSONObject(j)?.opt("text") as? String).orEmpty()
                        if (t.isNotEmpty()) textBuf.append(t)
                    }
                }
            }
            rawText = textBuf.toString()
            rawThinking = reasonBuf.toString()
        } else if (root.optJSONArray("content") != null &&
            ((root.opt("type") as? String) == "message" || (root.opt("role") as? String) == "assistant")
        ) {
            val contentArr = root.getJSONArray("content")
            finishReason = (root.opt("stop_reason") as? String).orEmpty()
            val textBuf = StringBuilder()
            val reasonBuf = StringBuilder()
            for (i in 0 until contentArr.length()) {
                val block = contentArr.optJSONObject(i) ?: continue
                when (block.opt("type") as? String) {
                    "text" -> textBuf.append((block.opt("text") as? String).orEmpty())
                    "thinking" -> {
                        val t = (block.opt("thinking") as? String).orEmpty()
                        val sig = (block.opt("signature") as? String).orEmpty()
                        if (t.isNotEmpty()) {
                            if (reasonBuf.isNotEmpty()) reasonBuf.append('\n')
                            reasonBuf.append(t)
                        }
                        if (t.isNotEmpty() && sig.isNotEmpty()) {
                            thinkingBlocks.add(ThinkingBlockPayload("thinking", t, sig))
                        }
                    }
                    "redacted_thinking" -> {
                        val data = (block.opt("data") as? String).orEmpty()
                        if (data.isNotEmpty()) {
                            thinkingBlocks.add(ThinkingBlockPayload("redacted_thinking", data, ""))
                        }
                    }
                    "tool_use" -> {
                        val name = (block.opt("name") as? String).orEmpty()
                        if (name.isNotEmpty()) {
                            val id = (block.opt("id") as? String)?.takeIf { it.isNotBlank() }
                                ?: nextFallbackCallId(toolCalls.size)
                            val inputObj = block.optJSONObject("input")
                            val args = inputObj?.toString() ?: "{}"
                            toolCalls.add(StreamToolCall(id = id, name = name, argumentsJson = args))
                        }
                    }
                }
            }
            rawText = textBuf.toString()
            rawThinking = reasonBuf.toString()
        } else if (root.has("candidates") || root.has("promptFeedback")) {
            val state = SseParseState()
            val gem = parseGeminiDelta(root, state, cleanKey)
            if (gem.error != null) {
                onFailure(AssistantHttpException(gem.error))
                return
            }
            rawText = gem.contentDelta
            rawThinking = gem.thinkingDelta
            finishReason = gem.finishReason
            thinkingBlocks.addAll(gem.thinkingBlocks)
            toolCalls.addAll(state.finalizeToolCalls())
        } else if (root.optJSONObject("message") != null) {
            rawText = (root.getJSONObject("message").opt("content") as? String).orEmpty()
        } else {
            for (key in listOf("reply", "response", "content", "text")) {
                val v = root.opt(key) as? String
                if (!v.isNullOrEmpty()) {
                    rawText = v
                    break
                }
            }
        }

        var finalContent: String
        val finalThinking: String
        if (rawThinking.isEmpty() && rawText.isNotEmpty()) {
            val filter = ThinkTagStreamFilter()
            val (c1, t1) = filter.feed(rawText)
            val (c2, t2) = filter.flush()
            finalContent = c1 + c2
            finalThinking = t1 + t2
        } else {
            finalContent = rawText
            finalThinking = rawThinking
        }

        var followupStatus = 0
        var followupRawJson = ""
        if (enableFollowupExtraction) {
            val fh = com.cohavora.kernel.ProtocolNative.followupFilterCreate()
            if (fh != 0L) {
                try {
                    val c1 = com.cohavora.kernel.ProtocolNative.followupFilterFeed(fh, finalContent)
                    val flushedJson = com.cohavora.kernel.ProtocolNative.followupFilterFlushJson(fh)
                    val flushObj = runCatching { JSONObject(flushedJson) }.getOrNull()
                    finalContent = c1 + flushObj?.optString("cleanTail", "").orEmpty()
                    followupStatus = flushObj?.optInt("status", 0) ?: 0
                    followupRawJson = flushObj?.optString("rawJson", "").orEmpty()
                } finally {
                    com.cohavora.kernel.ProtocolNative.followupFilterDestroy(fh)
                }
            }
        }

        if (finalContent.isNotEmpty() || finalThinking.isNotEmpty() || toolCalls.isNotEmpty()) {
            onDelta(
                StreamDelta(
                    contentDelta = finalContent,
                    thinkingDelta = finalThinking,
                    toolCalls = toolCalls.toList(),
                    thinkingBlocks = thinkingBlocks.toList(),
                    finishReason = finishReason,
                    isDone = true,
                )
            )
        }
        onSuccess(
            StreamCompletedMessage(
                content = finalContent,
                thinking = finalThinking,
                toolCalls = toolCalls.toList(),
                thinkingBlocks = thinkingBlocks.toList(),
                finishReason = finishReason,
                followupFiltered = enableFollowupExtraction,
                followupParseStatus = followupStatus,
                followupRawJson = followupRawJson,
            )
        )
    }

    private fun buildOpenAiChatPayload(
        profile: AiAgentProfile,
        model: String,
        systemPrompt: String,
        turns: List<TurnPayload>,
        toolsJson: JSONArray?,
        stream: Boolean,
    ): JSONObject {
        val messages = JSONArray()
        if (systemPrompt.isNotEmpty()) {
            messages.put(JSONObject().put("role", "system").put("content", systemPrompt))
        }
        for (turn in turns) {
            when (turn.role) {
                TurnRole.Tool -> {
                    if (turn.toolCallId.isBlank()) continue
                    messages.put(
                        JSONObject()
                            .put("role", "tool")
                            .put("tool_call_id", turn.toolCallId)
                            .put("content", turn.content)
                    )
                }
                TurnRole.Assistant -> {
                    if (turn.toolCalls.isNotEmpty()) {
                        val tcArr = JSONArray()
                        for (tc in turn.toolCalls) {
                            tcArr.put(
                                JSONObject()
                                    .put("id", tc.id)
                                    .put("type", "function")
                                    .put(
                                        "function",
                                        JSONObject()
                                            .put("name", tc.name)
                                            .put("arguments", tc.argumentsJson.ifBlank { "{}" })
                                    )
                            )
                        }
                        messages.put(
                            JSONObject()
                                .put("role", "assistant")
                                .put("content", if (turn.content.isBlank()) JSONObject.NULL else turn.content)
                                .put("tool_calls", tcArr)
                        )
                    } else if (turn.content.isNotBlank()) {
                        messages.put(JSONObject().put("role", "assistant").put("content", turn.content))
                    }
                }
                TurnRole.User -> {
                    val validImages = turn.images.filter { it.isValid }
                    if (validImages.isEmpty()) {
                        if (turn.content.isNotBlank()) {
                            messages.put(JSONObject().put("role", "user").put("content", turn.content))
                        }
                    } else {
                        val parts = JSONArray()
                        if (turn.content.isNotBlank()) {
                            parts.put(JSONObject().put("type", "text").put("text", turn.content))
                        }
                        for (img in validImages) {
                            parts.put(
                                JSONObject()
                                    .put("type", "image_url")
                                    .put(
                                        "image_url",
                                        JSONObject()
                                            .put("url", img.toDataUrl())
                                            .put("detail", "auto")
                                    )
                            )
                        }
                        messages.put(JSONObject().put("role", "user").put("content", parts))
                    }
                }
            }
        }

        val body = JSONObject()
            .put("model", model)
            .put("stream", stream)
            .put("temperature", profile.temperature.coerceIn(0.0, 2.0))
            .put("messages", messages)
        if (profile.reasoningEffort != AiReasoningEffort.Default) {
            body.put("reasoning_effort", profile.reasoningEffort.wireValue)
        }
        if (toolsJson != null && toolsJson.length() > 0) {
            body.put("tools", toolsJson)
            body.put("tool_choice", "auto")
        }
        return body
    }

    private fun buildOpenAiResponsesPayload(
        profile: AiAgentProfile,
        model: String,
        systemPrompt: String,
        turns: List<TurnPayload>,
        toolsJson: JSONArray?,
        stream: Boolean,
    ): JSONObject {
        val input = JSONArray()
        for (turn in turns) {
            when (turn.role) {
                TurnRole.Tool -> {
                    if (turn.toolCallId.isBlank()) continue
                    input.put(
                        JSONObject()
                            .put("type", "function_call_output")
                            .put("call_id", turn.toolCallId)
                            .put("output", turn.content)
                    )
                }
                TurnRole.Assistant -> {
                    if (turn.content.isNotBlank()) {
                        input.put(JSONObject().put("role", "assistant").put("content", turn.content))
                    }
                    for (tc in turn.toolCalls) {
                        if (tc.id.isBlank() || tc.name.isBlank()) continue
                        input.put(
                            JSONObject()
                                .put("type", "function_call")
                                .put("call_id", tc.id)
                                .put("name", tc.name)
                                .put("arguments", tc.argumentsJson.ifBlank { "{}" })
                        )
                    }
                }
                TurnRole.User -> {
                    val validImages = turn.images.filter { it.isValid }
                    if (validImages.isEmpty()) {
                        if (turn.content.isNotBlank()) {
                            input.put(JSONObject().put("role", "user").put("content", turn.content))
                        }
                    } else {
                        val parts = JSONArray()
                        if (turn.content.isNotBlank()) {
                            parts.put(JSONObject().put("type", "input_text").put("text", turn.content))
                        }
                        for (img in validImages) {
                            parts.put(
                                JSONObject()
                                    .put("type", "input_image")
                                    .put("image_url", img.toDataUrl())
                                    .put("detail", "auto")
                            )
                        }
                        input.put(JSONObject().put("role", "user").put("content", parts))
                    }
                }
            }
        }

        val body = JSONObject()
            .put("model", model)
            .put("stream", stream)
            .put("input", input)
        if (systemPrompt.isNotEmpty()) {
            body.put("instructions", systemPrompt)
        }
        if (profile.reasoningEffort != AiReasoningEffort.Default) {
            body.put("reasoning", JSONObject().put("effort", profile.reasoningEffort.wireValue))
        }
        if (toolsJson != null && toolsJson.length() > 0) {
            val flatTools = JSONArray()
            for (i in 0 until toolsJson.length()) {
                val entry = toolsJson.optJSONObject(i) ?: continue
                val fn = entry.optJSONObject("function") ?: entry
                val name = (fn.opt("name") as? String).orEmpty()
                if (name.isEmpty()) continue
                flatTools.put(
                    JSONObject()
                        .put("type", "function")
                        .put("name", name)
                        .put("description", (fn.opt("description") as? String).orEmpty())
                        .put("parameters", fn.optJSONObject("parameters") ?: JSONObject())
                )
            }
            if (flatTools.length() > 0) {
                body.put("tools", flatTools)
                body.put("tool_choice", "auto")
            }
        }
        return body
    }

    private fun buildAnthropicMessagesPayload(
        profile: AiAgentProfile,
        model: String,
        systemPrompt: String,
        turns: List<TurnPayload>,
        toolsJson: JSONArray?,
        stream: Boolean,
        disableToolCalls: Boolean = false,
    ): JSONObject {
        val body = JSONObject()
            .put("model", model)
            .put("stream", stream)
        if (systemPrompt.isNotEmpty()) {
            body.put("system", systemPrompt)
        }

        var canEnableThinking = profile.reasoningEffort != AiReasoningEffort.Default
        if (canEnableThinking) {
            for (turn in turns) {
                if (turn.role == TurnRole.Assistant && turn.toolCalls.isNotEmpty()) {
                    if (turn.thinkingBlocks.none(::isValidSignedAnthropicBlock)) {
                        canEnableThinking = false
                        break
                    }
                }
            }
        }

        if (canEnableThinking) {
            val (budget, maxTokens) = when (profile.reasoningEffort) {
                AiReasoningEffort.Low -> 2048 to 8192
                AiReasoningEffort.Medium -> 4096 to 12288
                AiReasoningEffort.High -> 8192 to 16384
                AiReasoningEffort.Extra -> 16384 to 24576
                AiReasoningEffort.Default -> 4096 to 12288
            }
            body.put("thinking", JSONObject().put("type", "enabled").put("budget_tokens", budget))
            body.put("max_tokens", maxTokens)
        } else {
            body.put("max_tokens", if (isLegacyClaude3ModelId(model)) 4096 else 8192)
            body.put("temperature", profile.temperature.coerceIn(0.0, 1.0))
        }

        val messages = JSONArray()
        fun appendRoleBlocks(role: String, blocks: JSONArray) {
            if (blocks.length() == 0) return
            if (messages.length() > 0) {
                val last = messages.getJSONObject(messages.length() - 1)
                if (last.opt("role") == role) {
                    val existing = last.getJSONArray("content")
                    for (i in 0 until blocks.length()) {
                        existing.put(blocks.get(i))
                    }
                    return
                }
            }
            messages.put(JSONObject().put("role", role).put("content", blocks))
        }

        for (turn in turns) {
            when (turn.role) {
                TurnRole.Tool -> {
                    if (turn.toolCallId.isBlank()) continue
                    val blocks = JSONArray().put(
                        JSONObject()
                            .put("type", "tool_result")
                            .put("tool_use_id", turn.toolCallId)
                            .put("content", turn.content)
                    )
                    appendRoleBlocks("user", blocks)
                }
                TurnRole.Assistant -> {
                    val blocks = JSONArray()
                    for (tb in turn.thinkingBlocks) {
                        if (!isValidSignedAnthropicBlock(tb)) continue
                        if (tb.type == "redacted_thinking") {
                            blocks.put(JSONObject().put("type", "redacted_thinking").put("data", tb.thinking))
                        } else {
                            blocks.put(
                                JSONObject()
                                    .put("type", "thinking")
                                    .put("thinking", tb.thinking)
                                    .put("signature", tb.signature)
                            )
                        }
                    }
                    if (turn.content.isNotBlank()) {
                        blocks.put(JSONObject().put("type", "text").put("text", turn.content))
                    }
                    for (tc in turn.toolCalls) {
                        if (tc.id.isBlank() || tc.name.isBlank()) continue
                        val inputObj = runCatchingLogged(TAG, "parse_anthropic_tool_args") {
                            JSONObject(tc.argumentsJson.ifBlank { "{}" })
                        }.getOrElse { JSONObject() }
                        blocks.put(
                            JSONObject()
                                .put("type", "tool_use")
                                .put("id", tc.id)
                                .put("name", tc.name)
                                .put("input", inputObj)
                        )
                    }
                    appendRoleBlocks("assistant", blocks)
                }
                TurnRole.User -> {
                    val blocks = JSONArray()
                    if (turn.content.isNotBlank()) {
                        blocks.put(JSONObject().put("type", "text").put("text", turn.content))
                    }
                    for (img in turn.images) {
                        if (!img.isValid) continue
                        blocks.put(
                            JSONObject()
                                .put("type", "image")
                                .put(
                                    "source",
                                    JSONObject()
                                        .put("type", "base64")
                                        .put("media_type", img.mimeType)
                                        .put("data", img.base64Data)
                                )
                        )
                    }
                    appendRoleBlocks("user", blocks)
                }
            }
        }
        while (messages.length() > 0 && messages.getJSONObject(0).opt("role") != "user") {
            messages.remove(0)
        }
        body.put("messages", messages)

        if (toolsJson != null && toolsJson.length() > 0) {
            val anthropicTools = JSONArray()
            for (i in 0 until toolsJson.length()) {
                val entry = toolsJson.optJSONObject(i) ?: continue
                val fn = entry.optJSONObject("function") ?: entry
                val name = (fn.opt("name") as? String).orEmpty()
                if (name.isEmpty()) continue
                val schema = fn.optJSONObject("parameters") ?: JSONObject()
                    .put("type", "object")
                    .put("properties", JSONObject())
                anthropicTools.put(
                    JSONObject()
                        .put("name", name)
                        .put("description", (fn.opt("description") as? String).orEmpty())
                        .put("input_schema", schema)
                )
            }
            if (anthropicTools.length() > 0) {
                body.put("tools", anthropicTools)
                body.put("tool_choice", JSONObject().put("type", if (disableToolCalls) "none" else "auto"))
            }
        }
        return body
    }

    private fun buildGeminiPayload(
        profile: AiAgentProfile,
        model: String,
        systemPrompt: String,
        turns: List<TurnPayload>,
        toolsJson: JSONArray?,
    ): JSONObject {
        val body = JSONObject()
        if (systemPrompt.isNotEmpty()) {
            body.put(
                "systemInstruction",
                JSONObject().put("parts", JSONArray().put(JSONObject().put("text", systemPrompt)))
            )
        }

        val slash = model.lastIndexOf('/')
        val normModel = (if (slash >= 0 && slash + 1 < model.length) model.substring(slash + 1) else model).lowercase()
        val isGemini4 = normModel.startsWith("gemini-4")
        val genConfig = JSONObject()
        if (!isGemini4) {
            genConfig.put("temperature", profile.temperature.coerceIn(0.0, 2.0))
        }
        if (profile.reasoningEffort != AiReasoningEffort.Default) {
            val useLevel = normModel.startsWith("gemini-3") || isGemini4
            val thinkingCfg = JSONObject().put("includeThoughts", true)
            if (useLevel) {
                val level = when (profile.reasoningEffort) {
                    AiReasoningEffort.Low -> "LOW"
                    AiReasoningEffort.Medium -> "MEDIUM"
                    AiReasoningEffort.High -> "HIGH"
                    AiReasoningEffort.Extra ->
                        if (AiModelCapabilitiesResolver.isGeminiXHighThinkingModelId(normModel)) "XHIGH" else "HIGH"
                    AiReasoningEffort.Default -> "MEDIUM"
                }
                thinkingCfg.put("thinkingLevel", level)
            } else {
                val budget = when (profile.reasoningEffort) {
                    AiReasoningEffort.Low -> 2048
                    AiReasoningEffort.Medium -> 6144
                    AiReasoningEffort.High -> 16384
                    AiReasoningEffort.Extra -> 24576
                    AiReasoningEffort.Default -> 6144
                }
                thinkingCfg.put("thinkingBudget", budget)
            }
            genConfig.put("thinkingConfig", thinkingCfg)
        }
        if (genConfig.length() > 0) {
            body.put("generationConfig", genConfig)
        }

        val callById = HashMap<String, StreamToolCall>()
        for (turn in turns) {
            if (turn.role == TurnRole.Assistant) {
                for (tc in turn.toolCalls) {
                    if (tc.id.isNotBlank()) callById[tc.id] = tc
                }
            }
        }

        val contents = JSONArray()
        fun appendParts(role: String, parts: JSONArray) {
            if (parts.length() == 0) return
            if (contents.length() > 0) {
                val last = contents.getJSONObject(contents.length() - 1)
                if (last.opt("role") == role) {
                    val existing = last.getJSONArray("parts")
                    for (i in 0 until parts.length()) {
                        existing.put(parts.get(i))
                    }
                    return
                }
            }
            contents.put(JSONObject().put("role", role).put("parts", parts))
        }

        for (turn in turns) {
            when (turn.role) {
                TurnRole.Tool -> {
                    val matched = callById[turn.toolCallId]
                    val fnName = turn.toolName.ifBlank { matched?.name.orEmpty() }
                    if (fnName.isBlank()) continue
                    val respObj = runCatchingLogged(TAG, "parse_gemini_tool_result_obj") { JSONObject(turn.content) }.getOrElse {
                        val arr = runCatchingLogged(TAG, "parse_gemini_tool_result_arr") { JSONArray(turn.content) }.getOrNull()
                        if (arr != null) JSONObject().put("result", arr) else JSONObject().put("result", turn.content)
                    }
                    val frObj = JSONObject().put("name", fnName).put("response", respObj)
                    appendParts("user", JSONArray().put(JSONObject().put("functionResponse", frObj)))
                }
                TurnRole.Assistant -> {
                    val parts = JSONArray()
                    val geminiSig = turn.thinkingBlocks.lastOrNull { it.type == "gemini_thought" && it.signature.isNotBlank() }?.signature.orEmpty()
                    if (turn.content.isNotBlank()) {
                        val textPart = JSONObject().put("text", turn.content)
                        if (turn.toolCalls.isEmpty() && geminiSig.isNotEmpty()) {
                            textPart.put("thoughtSignature", geminiSig)
                        }
                        parts.put(textPart)
                    } else if (turn.toolCalls.isEmpty() && geminiSig.isNotEmpty()) {
                        parts.put(JSONObject().put("thoughtSignature", geminiSig))
                    }
                    val anyToolHasSig = turn.toolCalls.any { it.name.isNotBlank() && it.thoughtSignature.isNotBlank() }
                    var attachedFallback = false
                    for (tc in turn.toolCalls) {
                        if (tc.name.isBlank()) continue
                        val argsObj = runCatchingLogged(TAG, "parse_gemini_tool_args") { JSONObject(tc.argumentsJson.ifBlank { "{}" }) }.getOrElse { JSONObject() }
                        val fcObj = JSONObject().put("name", tc.name).put("args", argsObj)
                        val partObj = JSONObject().put("functionCall", fcObj)
                        if (tc.thoughtSignature.isNotBlank()) {
                            partObj.put("thoughtSignature", tc.thoughtSignature)
                        } else if (!anyToolHasSig && !attachedFallback && geminiSig.isNotEmpty()) {
                            partObj.put("thoughtSignature", geminiSig)
                            attachedFallback = true
                        }
                        parts.put(partObj)
                    }
                    appendParts("model", parts)
                }
                TurnRole.User -> {
                    val parts = JSONArray()
                    if (turn.content.isNotBlank()) {
                        parts.put(JSONObject().put("text", turn.content))
                    }
                    for (img in turn.images) {
                        if (!img.isValid) continue
                        parts.put(
                            JSONObject().put(
                                "inlineData",
                                JSONObject()
                                    .put("mimeType", img.mimeType)
                                    .put("data", img.base64Data)
                            )
                        )
                    }
                    appendParts("user", parts)
                }
            }
        }
        while (contents.length() > 0 && contents.getJSONObject(0).opt("role") != "user") {
            contents.remove(0)
        }
        body.put("contents", contents)

        if (toolsJson != null && toolsJson.length() > 0) {
            val decls = JSONArray()
            for (i in 0 until toolsJson.length()) {
                val entry = toolsJson.optJSONObject(i) ?: continue
                val fn = entry.optJSONObject("function") ?: entry
                val name = (fn.opt("name") as? String).orEmpty()
                if (name.isEmpty()) continue
                val decl = JSONObject()
                    .put("name", name)
                    .put("description", (fn.opt("description") as? String).orEmpty())
                val rawSchema = fn.optJSONObject("parameters")
                if (rawSchema != null) {
                    val cleaned = sanitizeGeminiSchema(rawSchema, isRoot = true)
                    if (cleaned.length() > 0) {
                        decl.put("parameters", cleaned)
                    }
                }
                decls.put(decl)
            }
            if (decls.length() > 0) {
                body.put("tools", JSONArray().put(JSONObject().put("functionDeclarations", decls)))
                body.put("toolConfig", JSONObject().put("functionCallingConfig", JSONObject().put("mode", "AUTO")))
            }
        }
        return body
    }

    private fun sanitizeGeminiSchema(schema: JSONObject, isRoot: Boolean): JSONObject {
        if (schema.length() == 0) return JSONObject()
        val out = JSONObject()
        var upperType = ""
        val keys = schema.keys()
        while (keys.hasNext()) {
            val k = keys.next()
            if (k == "additionalProperties" || k == "\$schema" || k == "\$id" || k == "default") continue
            val v = schema.opt(k)
            when {
                k == "type" && v is String -> {
                    upperType = v.trim().uppercase()
                    out.put(k, upperType)
                }
                k == "properties" && v is JSONObject -> {
                    val cleanProps = JSONObject()
                    val propKeys = v.keys()
                    while (propKeys.hasNext()) {
                        val pk = propKeys.next()
                        val pv = v.opt(pk)
                        if (pv is JSONObject) {
                            cleanProps.put(pk, sanitizeGeminiSchema(pv, isRoot = false))
                        } else {
                            cleanProps.put(pk, pv)
                        }
                    }
                    out.put(k, cleanProps)
                }
                k == "items" && v is JSONObject -> {
                    out.put(k, sanitizeGeminiSchema(v, isRoot = false))
                }
                else -> out.put(k, v)
            }
        }
        if (isRoot && upperType == "OBJECT" && (out.optJSONObject("properties")?.length() ?: 0) == 0) {
            return JSONObject()
        }
        return out
    }

    private fun isLegacyClaude3ModelId(modelId: String): Boolean {
        val lower = modelId.trim().lowercase()
        return lower.startsWith("claude-3-") &&
            "3-5" !in lower && "3.5" !in lower &&
            "3-7" !in lower && "3.7" !in lower
    }

    private fun isValidSignedAnthropicBlock(tb: ThinkingBlockPayload): Boolean =
        when (tb.type) {
            "redacted_thinking" -> tb.thinking.isNotEmpty()
            "thinking" -> tb.thinking.isNotEmpty() && tb.signature.isNotEmpty()
            else -> false
        }

    private class MutableToolCall(
        var id: String = "",
        var name: String = "",
        val arguments: StringBuilder = StringBuilder(),
        var thoughtSignature: String = "",
    )

    private class MutableThinkingAcc(
        var type: String = "thinking",
        val thinking: StringBuilder = StringBuilder(),
        val signature: StringBuilder = StringBuilder(),
    )

    private class SseParseState {
        val toolCalls = LinkedHashMap<Int, MutableToolCall>()
        val thinkingAcc = HashMap<Int, MutableThinkingAcc>()
        val toolCallHasDelta = HashSet<Int>()

        fun entry(index: Int): MutableToolCall = toolCalls.getOrPut(index) { MutableToolCall() }

        fun snapshotToolCalls(): List<StreamToolCall> {
            if (toolCalls.isEmpty()) return emptyList()
            val out = ArrayList<StreamToolCall>(toolCalls.size)
            for ((idx, entry) in toolCalls) {
                if (entry.name.isBlank()) continue
                out.add(
                    StreamToolCall(
                        id = entry.id.ifBlank { "call_$idx" },
                        name = entry.name,
                        argumentsJson = entry.arguments.toString(),
                        thoughtSignature = entry.thoughtSignature,
                    )
                )
            }
            return out
        }

        fun finalizeToolCalls(): List<StreamToolCall> {
            if (toolCalls.isEmpty()) return emptyList()
            val out = ArrayList<StreamToolCall>(toolCalls.size)
            for ((idx, entry) in toolCalls) {
                if (entry.name.isBlank()) continue
                val id = entry.id.trim().ifBlank { nextFallbackCallId(idx) }
                val args = entry.arguments.toString().ifBlank { "{}" }
                out.add(
                    StreamToolCall(
                        id = id,
                        name = entry.name,
                        argumentsJson = args,
                        thoughtSignature = entry.thoughtSignature,
                    )
                )
            }
            return out
        }
    }

    private data class ParsedSseDelta(
        val contentDelta: String = "",
        val thinkingDelta: String = "",
        val toolCallsUpdated: Boolean = false,
        val thinkingBlocks: List<ThinkingBlockPayload> = emptyList(),
        val finishReason: String = "",
        val isDone: Boolean = false,
        val error: String? = null,
    )

    private fun accumulateOpenAiChatToolCalls(arr: JSONArray, state: SseParseState): Boolean {
        var updated = false
        for (i in 0 until arr.length()) {
            val tcObj = arr.optJSONObject(i) ?: continue
            val index = if (tcObj.has("index") && !tcObj.isNull("index")) tcObj.optInt("index", i) else i
            val entry = state.entry(index)
            val id = (tcObj.opt("id") as? String).orEmpty()
            if (id.isNotEmpty()) {
                entry.id = id
                updated = true
            }
            val fn = tcObj.optJSONObject("function")
            if (fn != null) {
                val name = (fn.opt("name") as? String).orEmpty()
                if (name.isNotEmpty()) {
                    entry.name = name
                    updated = true
                }
                val args = (fn.opt("arguments") as? String).orEmpty()
                if (args.isNotEmpty()) {
                    entry.arguments.append(args)
                    updated = true
                }
            }
        }
        return updated
    }

    private fun parseOpenAiChatDelta(obj: JSONObject, state: SseParseState): ParsedSseDelta {
        val choices = obj.optJSONArray("choices")
        if (choices != null && choices.length() > 0) {
            val first = choices.optJSONObject(0) ?: return ParsedSseDelta()
            val deltaObj = first.optJSONObject("delta")
            var reasoning = (deltaObj?.opt("reasoning_content") as? String)
                ?: (deltaObj?.opt("reasoning") as? String)
                ?: ""
            var text = deltaObj?.let { extractTextFromContentValue(it.opt("content")) }.orEmpty()
            if (text.isEmpty()) text = (deltaObj?.opt("text") as? String).orEmpty()
            if (text.isEmpty()) text = (first.opt("text") as? String).orEmpty()

            var tcUpdated = false
            val deltaTools = deltaObj?.optJSONArray("tool_calls")
            if (deltaTools != null) {
                tcUpdated = accumulateOpenAiChatToolCalls(deltaTools, state)
            }
            val msgObj = first.optJSONObject("message")
            if (msgObj != null) {
                if (reasoning.isEmpty()) {
                    reasoning = (msgObj.opt("reasoning_content") as? String)
                        ?: (msgObj.opt("reasoning") as? String)
                        ?: ""
                }
                if (text.isEmpty()) text = extractTextFromContentValue(msgObj.opt("content"))
                val msgTools = msgObj.optJSONArray("tool_calls")
                if (msgTools != null) {
                    tcUpdated = accumulateOpenAiChatToolCalls(msgTools, state) || tcUpdated
                }
            }
            val finishReason = (first.opt("finish_reason") as? String).orEmpty()
            return ParsedSseDelta(
                contentDelta = text,
                thinkingDelta = reasoning,
                toolCallsUpdated = tcUpdated,
                finishReason = finishReason,
            )
        }
        for (key in listOf("delta", "content", "text", "reply")) {
            val v = obj.opt(key) as? String
            if (!v.isNullOrEmpty()) return ParsedSseDelta(contentDelta = v)
        }
        if (obj.optBoolean("done", false)) {
            return ParsedSseDelta(isDone = true)
        }
        return ParsedSseDelta()
    }

    private fun parseOpenAiResponsesDelta(
        eventName: String,
        obj: JSONObject,
        state: SseParseState,
        cleanKey: String,
    ): ParsedSseDelta {
        val eventType = eventName.ifEmpty { (obj.opt("type") as? String).orEmpty() }
        fun resolveOutputIndex(): Int =
            if (obj.has("output_index") && !obj.isNull("output_index")) {
                obj.optInt("output_index", 0)
            } else {
                state.toolCalls.keys.lastOrNull() ?: 0
            }

        fun applyFunctionCallItem(index: Int, item: JSONObject?, overwriteArgs: Boolean): Boolean {
            if (item == null || (item.opt("type") as? String) != "function_call") return false
            val entry = state.entry(index)
            val callId = (item.opt("call_id") as? String).orEmpty()
            val itemId = (item.opt("id") as? String).orEmpty()
            if (callId.isNotEmpty()) entry.id = callId
            else if (entry.id.isEmpty() && itemId.isNotEmpty()) entry.id = itemId
            val name = (item.opt("name") as? String).orEmpty()
            if (name.isNotEmpty()) entry.name = name
            val args = (item.opt("arguments") as? String).orEmpty()
            if (args.isNotEmpty() && (overwriteArgs || entry.arguments.isEmpty())) {
                entry.arguments.setLength(0)
                entry.arguments.append(args)
            }
            return true
        }

        return when (eventType) {
            "response.output_text.delta" ->
                ParsedSseDelta(contentDelta = (obj.opt("delta") as? String).orEmpty())
            "response.reasoning_summary_text.delta",
            "response.reasoning_text.delta",
            "response.reasoning.delta" ->
                ParsedSseDelta(thinkingDelta = (obj.opt("delta") as? String).orEmpty())
            "response.output_item.added" -> {
                val index = if (obj.has("output_index") && !obj.isNull("output_index")) {
                    obj.optInt("output_index", state.toolCalls.size)
                } else state.toolCalls.size
                val updated = applyFunctionCallItem(index, obj.optJSONObject("item"), overwriteArgs = false)
                ParsedSseDelta(toolCallsUpdated = updated)
            }
            "response.function_call_arguments.delta" -> {
                val entry = state.entry(resolveOutputIndex())
                val delta = (obj.opt("delta") as? String).orEmpty()
                if (delta.isNotEmpty()) entry.arguments.append(delta)
                ParsedSseDelta(toolCallsUpdated = delta.isNotEmpty())
            }
            "response.function_call_arguments.done" -> {
                val entry = state.entry(resolveOutputIndex())
                val fullArgs = (obj.opt("arguments") as? String).orEmpty()
                if (fullArgs.isNotEmpty()) {
                    entry.arguments.setLength(0)
                    entry.arguments.append(fullArgs)
                }
                val name = (obj.opt("name") as? String).orEmpty()
                if (name.isNotEmpty()) entry.name = name
                val callId = (obj.opt("call_id") as? String).orEmpty()
                if (callId.isNotEmpty()) entry.id = callId
                ParsedSseDelta(toolCallsUpdated = true)
            }
            "response.output_item.done" -> {
                val updated = applyFunctionCallItem(resolveOutputIndex(), obj.optJSONObject("item"), overwriteArgs = true)
                ParsedSseDelta(toolCallsUpdated = updated)
            }
            "response.completed", "response.done" -> {
                if (state.toolCalls.isEmpty()) {
                    val respObj = obj.optJSONObject("response")
                    val outputArr = respObj?.optJSONArray("output") ?: obj.optJSONArray("output")
                    if (outputArr != null) {
                        for (i in 0 until outputArr.length()) {
                            applyFunctionCallItem(i, outputArr.optJSONObject(i), overwriteArgs = true)
                        }
                    }
                }
                ParsedSseDelta(toolCallsUpdated = state.toolCalls.isNotEmpty(), isDone = true)
            }
            "response.failed", "error" -> {
                val rawErr = (obj.opt("message") as? String)?.takeIf { it.isNotBlank() }
                    ?: (obj.optJSONObject("response")?.optJSONObject("error")?.opt("message") as? String)
                    ?: AiModelCatalogClient.extractErrorText(obj)
                ParsedSseDelta(error = AiModelCatalogClient.sanitizeErrorMessage(rawErr, apiKey = cleanKey))
            }
            else -> ParsedSseDelta()
        }
    }

    private fun parseAnthropicDelta(
        eventName: String,
        obj: JSONObject,
        state: SseParseState,
        cleanKey: String,
    ): ParsedSseDelta {
        val eventType = eventName.ifEmpty { (obj.opt("type") as? String).orEmpty() }
        return when (eventType) {
            "ping", "message_start" -> ParsedSseDelta()
            "content_block_start" -> {
                val index = obj.optInt("index", 0)
                val block = obj.optJSONObject("content_block") ?: return ParsedSseDelta()
                when (block.opt("type") as? String) {
                    "text" -> ParsedSseDelta(contentDelta = (block.opt("text") as? String).orEmpty())
                    "thinking" -> {
                        val acc = MutableThinkingAcc("thinking")
                        val initThinking = (block.opt("thinking") as? String).orEmpty()
                        val initSig = (block.opt("signature") as? String).orEmpty()
                        acc.thinking.append(initThinking)
                        acc.signature.append(initSig)
                        state.thinkingAcc[index] = acc
                        ParsedSseDelta(thinkingDelta = initThinking)
                    }
                    "redacted_thinking" -> {
                        val acc = MutableThinkingAcc("redacted_thinking")
                        acc.thinking.append((block.opt("data") as? String).orEmpty())
                        state.thinkingAcc[index] = acc
                        ParsedSseDelta()
                    }
                    "tool_use" -> {
                        val entry = state.entry(index)
                        entry.id = (block.opt("id") as? String).orEmpty()
                        entry.name = (block.opt("name") as? String).orEmpty()
                        state.toolCallHasDelta.remove(index)
                        entry.arguments.setLength(0)
                        val inputObj = block.optJSONObject("input")
                        if (inputObj != null && inputObj.length() > 0) {
                            entry.arguments.append(inputObj.toString())
                        }
                        ParsedSseDelta(toolCallsUpdated = true)
                    }
                    else -> ParsedSseDelta()
                }
            }
            "content_block_delta" -> {
                val index = obj.optInt("index", 0)
                val deltaObj = obj.optJSONObject("delta") ?: return ParsedSseDelta()
                when (deltaObj.opt("type") as? String) {
                    "text_delta" -> ParsedSseDelta(contentDelta = (deltaObj.opt("text") as? String).orEmpty())
                    "thinking_delta" -> {
                        val chunk = (deltaObj.opt("thinking") as? String).orEmpty()
                        val acc = state.thinkingAcc.getOrPut(index) { MutableThinkingAcc("thinking") }
                        acc.thinking.append(chunk)
                        ParsedSseDelta(thinkingDelta = chunk)
                    }
                    "signature_delta" -> {
                        val acc = state.thinkingAcc.getOrPut(index) { MutableThinkingAcc("thinking") }
                        acc.signature.append((deltaObj.opt("signature") as? String).orEmpty())
                        ParsedSseDelta()
                    }
                    "input_json_delta" -> {
                        val partial = (deltaObj.opt("partial_json") as? String).orEmpty()
                        val entry = state.entry(index)
                        if (state.toolCallHasDelta.add(index)) {
                            entry.arguments.setLength(0)
                        }
                        entry.arguments.append(partial)
                        ParsedSseDelta(toolCallsUpdated = partial.isNotEmpty())
                    }
                    else -> ParsedSseDelta()
                }
            }
            "content_block_stop" -> {
                val index = obj.optInt("index", 0)
                val blocks = ArrayList<ThinkingBlockPayload>()
                val tbAcc = state.thinkingAcc.remove(index)
                if (tbAcc != null) {
                    val tb = ThinkingBlockPayload(
                        type = tbAcc.type,
                        thinking = tbAcc.thinking.toString(),
                        signature = tbAcc.signature.toString(),
                    )
                    if (isValidSignedAnthropicBlock(tb)) {
                        blocks.add(tb)
                    }
                }
                val entry = state.toolCalls[index]
                var tcUpdated = false
                if (entry != null) {
                    if (entry.arguments.isEmpty()) {
                        entry.arguments.append("{}")
                    }
                    state.toolCallHasDelta.remove(index)
                    tcUpdated = true
                }
                ParsedSseDelta(toolCallsUpdated = tcUpdated, thinkingBlocks = blocks)
            }
            "message_delta" -> {
                val stopReason = (obj.optJSONObject("delta")?.opt("stop_reason") as? String).orEmpty()
                ParsedSseDelta(finishReason = stopReason)
            }
            "message_stop" -> ParsedSseDelta(isDone = true)
            "error" -> {
                val rawErr = AiModelCatalogClient.extractErrorText(obj).ifBlank {
                    (obj.opt("message") as? String).orEmpty()
                }
                ParsedSseDelta(error = AiModelCatalogClient.sanitizeErrorMessage(rawErr, apiKey = cleanKey))
            }
            else -> ParsedSseDelta()
        }
    }

    private fun parseGeminiDelta(
        obj: JSONObject,
        state: SseParseState,
        cleanKey: String,
    ): ParsedSseDelta {
        val candidates = obj.optJSONArray("candidates")
        if (candidates == null || candidates.length() == 0) {
            val blockReason = (obj.optJSONObject("promptFeedback")?.opt("blockReason") as? String)?.trim().orEmpty()
            if (blockReason.isNotEmpty()) {
                return ParsedSseDelta(
                    error = AiModelCatalogClient.sanitizeErrorMessage(
                        "Gemini request blocked by policy: $blockReason",
                        apiKey = cleanKey,
                    )
                )
            }
            return ParsedSseDelta()
        }
        val first = candidates.optJSONObject(0) ?: return ParsedSseDelta()
        val finishReason = (first.opt("finishReason") as? String)?.trim().orEmpty()
        val parts = first.optJSONObject("content")?.optJSONArray("parts") ?: JSONArray()

        val textBuf = StringBuilder()
        val reasonBuf = StringBuilder()
        val blocks = ArrayList<ThinkingBlockPayload>()
        var emittedTextOrTool = false
        var addedTool = false

        for (i in 0 until parts.length()) {
            val part = parts.optJSONObject(i) ?: continue
            val thoughtSig = (part.opt("thoughtSignature") as? String)
                ?: (part.opt("thought_signature") as? String)
                ?: ""

            val fc = part.optJSONObject("functionCall")
            if (fc != null) {
                val name = (fc.opt("name") as? String).orEmpty()
                if (name.isNotEmpty()) {
                    val idx = state.toolCalls.size
                    val entry = state.entry(idx)
                    entry.id = (fc.opt("id") as? String)?.takeIf { it.isNotBlank() } ?: nextFallbackCallId(idx)
                    entry.name = name
                    val argsObj = fc.optJSONObject("args")
                    entry.arguments.setLength(0)
                    entry.arguments.append(argsObj?.toString() ?: "{}")
                    entry.thoughtSignature = thoughtSig
                    emittedTextOrTool = true
                    addedTool = true
                }
                continue
            }

            if (part.has("text") && !part.isNull("text")) {
                val text = (part.opt("text") as? String).orEmpty()
                val isThought = part.optBoolean("thought", false)
                if (isThought) {
                    if (text.isNotEmpty()) reasonBuf.append(text)
                } else if (text.isNotEmpty()) {
                    emittedTextOrTool = true
                    textBuf.append(text)
                }
                if (thoughtSig.isNotEmpty()) {
                    blocks.add(ThinkingBlockPayload("gemini_thought", "", thoughtSig))
                }
                continue
            }

            if (thoughtSig.isNotEmpty()) {
                blocks.add(ThinkingBlockPayload("gemini_thought", "", thoughtSig))
            }
        }

        if (!emittedTextOrTool && finishReason in setOf(
                "SAFETY", "PROHIBITED_CONTENT", "BLOCKLIST", "SPII", "MALFORMED_FUNCTION_CALL"
            )
        ) {
            return ParsedSseDelta(
                error = AiModelCatalogClient.sanitizeErrorMessage(
                    "Gemini stopped generation ($finishReason).",
                    apiKey = cleanKey,
                )
            )
        }

        return ParsedSseDelta(
            contentDelta = textBuf.toString(),
            thinkingDelta = reasonBuf.toString(),
            toolCallsUpdated = addedTool,
            thinkingBlocks = blocks,
            finishReason = finishReason,
        )
    }

    private fun extractTextFromContentValue(value: Any?): String {
        if (value is String) return value
        if (value !is JSONArray) return ""
        val sb = StringBuilder()
        for (i in 0 until value.length()) {
            val part = value.opt(i)
            when (part) {
                is String -> sb.append(part)
                is JSONObject -> {
                    val t = part.opt("text") as? String
                    if (!t.isNullOrEmpty()) {
                        sb.append(t)
                    } else {
                        val c = part.opt("content") as? String
                        if (!c.isNullOrEmpty()) sb.append(c)
                    }
                }
            }
        }
        return sb.toString()
    }

    private fun readBoundedBody(source: BufferedSource?, maxBytes: Long): String {
        if (source == null) return ""
        return runCatchingLogged(TAG, "read_bounded_body") {
            source.request(maxBytes)
            val buffer = source.buffer
            val take = minOf(buffer.size, maxBytes)
            buffer.clone().readString(take, Charsets.UTF_8)
        }.getOrDefault("")
    }

    private fun nextFallbackCallId(index: Int): String =
        "call_${index + 1}_${UUID.randomUUID().toString().replace("-", "").take(8)}"

    private class ThinkTagStreamFilter {
        private val buf = StringBuilder()
        private var inThink = false

        fun feed(input: String): Pair<String, String> {
            if (input.isEmpty()) return "" to ""
            if (buf.isEmpty() && !inThink && '<' !in input) {
                return input to ""
            }
            buf.append(input)
            val contentOut = StringBuilder()
            val thinkingOut = StringBuilder()
            while (buf.isNotEmpty()) {
                val tag = if (inThink) "</think>" else "<think>"
                val pos = buf.indexOf(tag)
                if (pos >= 0) {
                    val dest = if (inThink) thinkingOut else contentOut
                    dest.append(buf, 0, pos)
                    buf.delete(0, pos + tag.length)
                    inThink = !inThink
                    continue
                }
                val maxPrefix = minOf(tag.length - 1, buf.length)
                var keepSuffix = 0
                for (len in maxPrefix downTo 1) {
                    val start = buf.length - len
                    var matches = true
                    for (k in 0 until len) {
                        if (buf[start + k] != tag[k]) {
                            matches = false
                            break
                        }
                    }
                    if (matches) {
                        keepSuffix = len
                        break
                    }
                }
                val emitLen = buf.length - keepSuffix
                if (emitLen > 0) {
                    val dest = if (inThink) thinkingOut else contentOut
                    dest.append(buf, 0, emitLen)
                    buf.delete(0, emitLen)
                }
                break
            }
            return contentOut.toString() to thinkingOut.toString()
        }

        fun flush(): Pair<String, String> {
            if (buf.isEmpty()) return "" to ""
            val leftover = buf.toString()
            buf.setLength(0)
            return if (inThink) "" to leftover else leftover to ""
        }
    }
}
