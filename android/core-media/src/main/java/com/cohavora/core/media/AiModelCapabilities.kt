// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AiCapabilitySupport
import com.cohavora.core.model.AiKeyEndpointMismatch
import com.cohavora.core.model.AiKeyEndpointMismatchKind
import com.cohavora.core.model.AiKeyEndpointMismatchSeverity
import com.cohavora.core.model.AiModelCapabilities
import okhttp3.HttpUrl.Companion.toHttpUrl
import okhttp3.Request
import org.json.JSONArray
import org.json.JSONObject
import java.net.InetAddress
import java.net.URI

internal data class AppliedCustomHeaderFlags(
    val hasAuthorization: Boolean = false,
    val hasXApiKey: Boolean = false,
    val hasAnthropicVersion: Boolean = false,
    val hasXGoogApiKey: Boolean = false,
)

object AiModelCapabilitiesResolver {
    private const val MAX_CUSTOM_HEADER_NAME_LEN = 128
    private const val MAX_CUSTOM_HEADER_VALUE_LEN = 4096
    private const val BAILIAN_CODING_ENDPOINT = "https://coding.dashscope.aliyuncs.com/v1"
    private const val BAILIAN_STANDARD_ENDPOINT = "https://dashscope.aliyuncs.com/compatible-mode/v1"
    private const val GROQ_OPENAI_ENDPOINT = "https://api.groq.com/openai/v1"

    private val FORBIDDEN_CUSTOM_HEADER_NAMES = setOf(
        "host",
        "content-length",
        "transfer-encoding",
        "connection",
        "proxy-authorization",
        "upgrade",
        "te",
        "trailer",
        "keep-alive",
    )

    private val RFC7230_TOKEN_SYMBOLS = setOf(
        '!', '#', '$', '%', '&', '\'', '*', '+', '-', '.', '^', '_', '`', '|', '~',
    )

    fun isLoopbackHost(host: String): Boolean {
        var clean = host.trim().lowercase()
        if (clean.isEmpty()) return false
        if (clean.startsWith('[') && clean.endsWith(']') && clean.length >= 2) {
            clean = clean.substring(1, clean.length - 1).trim()
        }
        if (clean.isEmpty()) return false
        if (clean == "localhost" || (clean.endsWith(".localhost") && !clean.startsWith("."))) {
            return true
        }
        if (isIpv4Loopback(clean)) {
            return true
        }
        // Only pass literal IPv6 candidates to InetAddress to avoid DNS lookups on hostnames.
        if (':' in clean && clean.all { it in '0'..'9' || it in 'a'..'f' || it == ':' || it == '.' }) {
            return runCatching { InetAddress.getByName(clean).isLoopbackAddress }.getOrDefault(false)
        }
        return false
    }

    fun isAllowedAiEndpointUri(rawUrl: String): Boolean {
        val trimmed = rawUrl.trim()
        if (trimmed.length !in 1..2048 || '\\' in trimmed) return false
        val uri = try {
            URI(trimmed)
        } catch (_: Exception) {
            return false
        }
        val scheme = uri.scheme?.lowercase().orEmpty()
        val uriHost = uri.host.orEmpty()
        if (uriHost.isBlank() ||
            uri.rawUserInfo != null ||
            uri.rawQuery != null ||
            uri.rawFragment != null
        ) {
            return false
        }
        if (scheme != "https" && !(scheme == "http" && isLoopbackHost(uriHost))) {
            return false
        }
        if (!AiModelCatalogClient.hasSafePath(uri.rawPath.orEmpty())) {
            return false
        }
        val httpUrl = runCatching { trimmed.toHttpUrl() }.getOrNull() ?: return false
        if (!AiModelCatalogClient.hasSafePath(httpUrl.encodedPath)) {
            return false
        }
        return httpUrl.scheme == "https" || (httpUrl.scheme == "http" && isLoopbackHost(httpUrl.host))
    }

    private val SENSITIVE_SPEECH_QUERY_PARAMS = setOf(
        "api_key",
        "apikey",
        "key",
        "token",
        "access_token",
        "auth",
        "authorization",
        "secret",
        "password",
        "sig",
        "signature",
        "x-goog-api-key",
        "x-api-key",
    )

    internal fun toHttpEquivalentUriString(rawUrl: String): String {
        val trimmed = rawUrl.trim()
        return when {
            trimmed.startsWith("wss://", ignoreCase = true) -> "https://" + trimmed.substring(6)
            trimmed.startsWith("ws://", ignoreCase = true) -> "http://" + trimmed.substring(5)
            else -> trimmed
        }
    }

    fun isAllowedSpeechEndpointUri(rawUrl: String): Boolean {
        val trimmed = rawUrl.trim()
        if (trimmed.length !in 1..2048 || '\\' in trimmed) return false
        val uri = try {
            URI(trimmed)
        } catch (_: Exception) {
            return false
        }
        val scheme = uri.scheme?.lowercase().orEmpty()
        val uriHost = uri.host.orEmpty()
        if (uriHost.isBlank() ||
            uri.rawUserInfo != null ||
            uri.rawFragment != null
        ) {
            return false
        }
        val isWs = scheme == "wss" || scheme == "ws"
        val isHttp = scheme == "https" || scheme == "http"
        if (!isWs && !isHttp) return false
        if ((scheme == "http" || scheme == "ws") && !isLoopbackHost(uriHost)) {
            return false
        }
        if (isHttp && uri.rawQuery != null) {
            return false
        }
        if (isWs && !uri.rawQuery.isNullOrEmpty()) {
            val pairs = uri.rawQuery.orEmpty().split('&')
            for (pair in pairs) {
                if (pair.isEmpty()) continue
                val key = pair.substringBefore('=').trim().lowercase()
                if (key in SENSITIVE_SPEECH_QUERY_PARAMS) {
                    return false
                }
            }
        }
        if (!AiModelCatalogClient.hasSafePath(uri.rawPath.orEmpty())) {
            return false
        }
        val httpEquiv = toHttpEquivalentUriString(trimmed)
        val httpUrl = runCatching { httpEquiv.toHttpUrl() }.getOrNull() ?: return false
        if (!AiModelCatalogClient.hasSafePath(httpUrl.encodedPath)) {
            return false
        }
        return httpUrl.scheme == "https" || (httpUrl.scheme == "http" && isLoopbackHost(httpUrl.host))
    }

    fun isValidCustomHeaderName(name: String): Boolean {
        val trimmed = name.trim()
        if (trimmed.length !in 1..MAX_CUSTOM_HEADER_NAME_LEN) return false
        if (!trimmed.all(::isRfc7230TokenChar)) return false
        val lower = trimmed.lowercase()
        if (lower in FORBIDDEN_CUSTOM_HEADER_NAMES) return false
        if (lower.startsWith("proxy-") || lower.startsWith("sec-")) return false
        return true
    }

    fun isValidCustomHeaderValue(value: String): Boolean {
        if (value.length > MAX_CUSTOM_HEADER_VALUE_LEN) return false
        return value.none { ch ->
            ch == '\r' || ch == '\n' || ch == '\u0000' || (ch.code < 0x20 && ch != '\t') || ch.code == 0x7f
        }
    }

    fun parseCustomHeaders(rawText: String): Map<String, String> {
        val trimmed = rawText.trim()
        if (trimmed.isEmpty()) return emptyMap()
        val out = LinkedHashMap<String, String>()
        if (trimmed.startsWith("{")) {
            val obj = runCatching { JSONObject(trimmed) }.getOrNull() ?: return emptyMap()
            val keys = obj.keys()
            while (keys.hasNext()) {
                val rawKey = keys.next()
                val rawVal = obj.opt(rawKey)
                val valStr = when (rawVal) {
                    is String -> rawVal
                    is Number, is Boolean -> rawVal.toString()
                    else -> null
                } ?: continue
                putValidatedHeader(out, rawKey, valStr)
            }
            return out
        }
        for (rawLine in rawText.split('\n')) {
            val line = rawLine.removeSuffix("\r")
            if (line.isBlank()) continue
            val colon = line.indexOf(':')
            if (colon <= 0) continue
            val key = line.substring(0, colon)
            val value = line.substring(colon + 1)
            putValidatedHeader(out, key, value)
        }
        return out
    }

    fun findInvalidCustomHeaderLines(rawText: String): List<String> {
        val trimmed = rawText.trim()
        if (trimmed.isEmpty()) return emptyList()
        if (trimmed.startsWith("{")) {
            val obj = runCatching { JSONObject(trimmed) }.getOrNull()
                ?: return listOf(trimmed)
            val invalid = ArrayList<String>()
            val keys = obj.keys()
            while (keys.hasNext()) {
                val rawKey = keys.next()
                val rawVal = obj.opt(rawKey)
                val valStr = when (rawVal) {
                    is String -> rawVal
                    is Number, is Boolean -> rawVal.toString()
                    else -> null
                }
                if (valStr == null ||
                    !isValidCustomHeaderName(rawKey) ||
                    !isValidCustomHeaderValue(valStr.trim())
                ) {
                    invalid.add("$rawKey: $rawVal")
                }
            }
            return invalid
        }
        val invalid = ArrayList<String>()
        for (rawLine in rawText.split('\n')) {
            val line = rawLine.removeSuffix("\r")
            if (line.isBlank()) continue
            val colon = line.indexOf(':')
            if (colon <= 0) {
                invalid.add(line.trim())
                continue
            }
            val key = line.substring(0, colon).trim()
            val value = line.substring(colon + 1).trim()
            if (!isValidCustomHeaderName(key) || !isValidCustomHeaderValue(value)) {
                invalid.add(line.trim())
            }
        }
        return invalid
    }

    fun formatCustomHeaders(headers: Map<String, String>): String {
        if (headers.isEmpty()) return ""
        return headers.entries.mapNotNull { (rawKey, rawVal) ->
            val cleanKey = rawKey.trim()
            val cleanVal = rawVal.trim()
            if (isValidCustomHeaderName(cleanKey) && isValidCustomHeaderValue(cleanVal)) {
                "$cleanKey: $cleanVal"
            } else {
                null
            }
        }.joinToString("\n")
    }

    fun detectKeyEndpointMismatch(endpoint: String, apiKey: String): AiKeyEndpointMismatch {
        val cleanKey = apiKey.trim()
        val rawEndpoint = endpoint.trim()
        if (cleanKey.isEmpty() || rawEndpoint.isEmpty()) return AiKeyEndpointMismatch()

        val host = extractNormalizedHost(rawEndpoint)
        if (host.isEmpty()) return AiKeyEndpointMismatch()

        if (cleanKey.startsWith("gsk_", ignoreCase = true) &&
            !isGroqHost(host) &&
            !isLoopbackHost(host)
        ) {
            return AiKeyEndpointMismatch(
                severity = AiKeyEndpointMismatchSeverity.Warning,
                kind = AiKeyEndpointMismatchKind.GroqKeyWithNonGroqEndpoint,
                suggestedEndpoint = GROQ_OPENAI_ENDPOINT,
            )
        }

        if (!isDashScopeHost(host)) {
            return AiKeyEndpointMismatch()
        }

        val isPlanKey = cleanKey.startsWith("sk-sp-", ignoreCase = true)
        val isPlanHost = isBailianPlanHost(host)
        if (isPlanKey && !isPlanHost) {
            return AiKeyEndpointMismatch(
                severity = AiKeyEndpointMismatchSeverity.Critical,
                kind = AiKeyEndpointMismatchKind.BailianCodingKeyWithStandardEndpoint,
                suggestedEndpoint = BAILIAN_CODING_ENDPOINT,
            )
        }
        if (!isPlanKey && cleanKey.startsWith("sk-", ignoreCase = true) && isPlanHost) {
            return AiKeyEndpointMismatch(
                severity = AiKeyEndpointMismatchSeverity.Critical,
                kind = AiKeyEndpointMismatchKind.BailianStandardKeyWithCodingEndpoint,
                suggestedEndpoint = BAILIAN_STANDARD_ENDPOINT,
            )
        }
        return AiKeyEndpointMismatch()
    }

    fun isSameSpeechOrigin(urlA: String, urlB: String): Boolean {
        if (!isAllowedSpeechEndpointUri(urlA) || !isAllowedSpeechEndpointUri(urlB)) return false
        val a = runCatching { toHttpEquivalentUriString(urlA).toHttpUrl() }.getOrNull() ?: return false
        val b = runCatching { toHttpEquivalentUriString(urlB).toHttpUrl() }.getOrNull() ?: return false
        return a.scheme.equals(b.scheme, ignoreCase = true) &&
            a.host.equals(b.host, ignoreCase = true) &&
            a.port == b.port
    }

    fun inferModelCapabilities(modelId: String): AiModelCapabilities {
        val cleanId = modelId.trim()
        if (cleanId.isEmpty() || AiModelCatalogClient.isNonChatModel(cleanId, null)) {
            return AiModelCapabilities(
                modelId = cleanId,
                reasoningSupport = AiCapabilitySupport.Unknown,
                visionSupport = AiCapabilitySupport.Unknown,
                source = if (cleanId.isEmpty()) "" else "heuristic",
            )
        }
        val normalized = normalizeModelBasename(cleanId)
        val reasoning = if (matchesReasoningHeuristic(normalized)) {
            AiCapabilitySupport.Supported
        } else {
            AiCapabilitySupport.Unknown
        }
        val vision = if (matchesVisionHeuristic(normalized)) {
            AiCapabilitySupport.Supported
        } else {
            AiCapabilitySupport.Unknown
        }
        return AiModelCapabilities(
            modelId = cleanId,
            reasoningSupport = reasoning,
            visionSupport = vision,
            source = "heuristic",
        )
    }

    fun parseServerModelCapabilities(modelId: String, obj: JSONObject?): AiModelCapabilities {
        val inferred = inferModelCapabilities(modelId)
        if (obj == null) return inferred

        var serverReasoning = AiCapabilitySupport.Unknown
        var serverVision = AiCapabilitySupport.Unknown

        fun recordReasoning(supported: Boolean) {
            serverReasoning = when {
                supported -> AiCapabilitySupport.Supported
                serverReasoning == AiCapabilitySupport.Unknown -> AiCapabilitySupport.Unsupported
                else -> serverReasoning
            }
        }

        fun recordVision(supported: Boolean) {
            serverVision = when {
                supported -> AiCapabilitySupport.Supported
                serverVision == AiCapabilitySupport.Unknown -> AiCapabilitySupport.Unsupported
                else -> serverVision
            }
        }

        fun inspectReasoningValue(value: Any?) {
            when (value) {
                is Boolean -> recordReasoning(value)
                is JSONObject -> {
                    val explicitSupported = if (value.has("supported") && !value.isNull("supported")) {
                        value.opt("supported") as? Boolean
                    } else null
                    val explicitEnabled = if (value.has("enabled") && !value.isNull("enabled")) {
                        value.opt("enabled") as? Boolean
                    } else null
                    recordReasoning(explicitSupported ?: explicitEnabled ?: true)
                }
            }
        }

        fun inspectVisionValue(value: Any?) {
            when (value) {
                is Boolean -> recordVision(value)
                is JSONObject -> {
                    val explicitSupported = if (value.has("supported") && !value.isNull("supported")) {
                        value.opt("supported") as? Boolean
                    } else null
                    recordVision(explicitSupported ?: true)
                }
            }
        }

        fun inspectModalitiesArray(arr: JSONArray?) {
            if (arr == null || arr.length() == 0) return
            var hasVision = false
            for (i in 0 until arr.length()) {
                val m = (arr.opt(i) as? String)?.trim()?.lowercase().orEmpty()
                if (m == "image" || m == "vision") {
                    hasVision = true
                    break
                }
            }
            recordVision(hasVision)
        }

        fun inspectEffortArray(arr: JSONArray?) {
            if (arr == null) return
            var hasValid = false
            for (i in 0 until arr.length()) {
                val e = (arr.opt(i) as? String)?.trim()?.lowercase().orEmpty()
                if (e in setOf("low", "medium", "high", "xhigh", "extra", "max")) {
                    hasValid = true
                    break
                }
            }
            recordReasoning(hasValid)
        }

        val capObj = obj.optJSONObject("capabilities")
        if (capObj != null) {
            val supportsObj = capObj.optJSONObject("supports")
            if (supportsObj != null) {
                for (key in listOf("thinking", "reasoning", "reasoning_effort", "supports_reasoning")) {
                    if (supportsObj.has(key) && !supportsObj.isNull(key)) {
                        inspectReasoningValue(supportsObj.opt(key))
                    }
                }
                if (supportsObj.optJSONArray("reasoning_efforts") != null) {
                    inspectEffortArray(supportsObj.optJSONArray("reasoning_efforts"))
                }
                for (key in listOf("vision", "image_input", "multimodal", "supports_vision")) {
                    if (supportsObj.has(key) && !supportsObj.isNull(key)) {
                        inspectVisionValue(supportsObj.opt(key))
                    }
                }
            }
            for (key in listOf("thinking", "reasoning", "reasoning_effort", "supports_reasoning")) {
                if (capObj.has(key) && !capObj.isNull(key)) {
                    inspectReasoningValue(capObj.opt(key))
                }
            }
            for (key in listOf("reasoning_efforts", "supported_reasoning_efforts")) {
                if (capObj.optJSONArray(key) != null) {
                    inspectEffortArray(capObj.optJSONArray(key))
                }
            }
            for (key in listOf("vision", "supports_vision", "image_input", "multimodal")) {
                if (capObj.has(key) && !capObj.isNull(key)) {
                    inspectVisionValue(capObj.opt(key))
                }
            }
            for (key in listOf("input_modalities", "modalities")) {
                inspectModalitiesArray(capObj.optJSONArray(key))
            }
        }

        val archObj = obj.optJSONObject("architecture")
        if (archObj != null) {
            val archInputs = archObj.optJSONArray("input_modalities")
            if (archInputs != null) {
                inspectModalitiesArray(archInputs)
            } else {
                val mod = (archObj.opt("modality") as? String)?.trim()?.lowercase().orEmpty()
                if (mod.isNotEmpty()) {
                    recordVision("image" in mod || "vision" in mod || "multimodal" in mod)
                }
            }
        }

        for (key in listOf("input_modalities", "modalities")) {
            inspectModalitiesArray(obj.optJSONArray(key))
        }

        for (key in listOf("vision", "supports_vision", "multimodal")) {
            if (obj.has(key) && !obj.isNull(key)) {
                inspectVisionValue(obj.opt(key))
            }
        }

        val supportedParams = obj.optJSONArray("supported_parameters")
        if (supportedParams != null && supportedParams.length() > 0) {
            var hasReasoningParam = false
            for (i in 0 until supportedParams.length()) {
                val param = (supportedParams.opt(i) as? String)?.trim()?.lowercase().orEmpty()
                if (param == "reasoning" || param == "reasoning_effort" || param == "include_reasoning") {
                    hasReasoningParam = true
                    break
                }
            }
            recordReasoning(hasReasoningParam)
        }

        for (key in listOf("supported_reasoning_efforts", "reasoning_efforts")) {
            if (obj.optJSONArray(key) != null) {
                inspectEffortArray(obj.optJSONArray(key))
            }
        }

        for (key in listOf("supports_reasoning", "reasoning", "thinking")) {
            if (obj.has(key) && !obj.isNull(key)) {
                inspectReasoningValue(obj.opt(key))
            }
        }

        val hasServerInfo = serverReasoning != AiCapabilitySupport.Unknown ||
            serverVision != AiCapabilitySupport.Unknown
        return AiModelCapabilities(
            modelId = modelId.trim(),
            reasoningSupport = if (serverReasoning != AiCapabilitySupport.Unknown) {
                serverReasoning
            } else {
                inferred.reasoningSupport
            },
            visionSupport = if (serverVision != AiCapabilitySupport.Unknown) {
                serverVision
            } else {
                inferred.visionSupport
            },
            source = if (hasServerInfo) "server" else "heuristic",
        )
    }

    internal fun applyValidatedCustomHeaders(
        builder: Request.Builder,
        customHeaders: Map<String, String>,
    ): AppliedCustomHeaderFlags {
        if (customHeaders.isEmpty()) return AppliedCustomHeaderFlags()
        var hasAuth = false
        var hasXApiKey = false
        var hasAnthropicVersion = false
        var hasXGoogApiKey = false

        for ((rawName, rawValue) in customHeaders) {
            val cleanName = rawName.trim()
            val cleanValue = rawValue.trim()
            if (!isValidCustomHeaderName(cleanName) || !isValidCustomHeaderValue(cleanValue)) continue
            val lower = cleanName.lowercase()
            if (lower == "content-type") continue
            // OkHttp Headers strictly requires ASCII (0x20..0x7E or \t) in header values.
            if (!cleanValue.all { it == '\t' || it in '\u0020'..'\u007e' }) continue

            when (lower) {
                "authorization" -> hasAuth = true
                "x-api-key" -> hasXApiKey = true
                "anthropic-version" -> hasAnthropicVersion = true
                "x-goog-api-key" -> hasXGoogApiKey = true
            }
            builder.header(cleanName, cleanValue)
        }
        return AppliedCustomHeaderFlags(
            hasAuthorization = hasAuth,
            hasXApiKey = hasXApiKey,
            hasAnthropicVersion = hasAnthropicVersion,
            hasXGoogApiKey = hasXGoogApiKey,
        )
    }

    internal fun isGeminiXHighThinkingModelId(modelId: String): Boolean {
        val norm = normalizeModelBasename(modelId)
        return norm == "gemini-4-neon" ||
            norm.startsWith("gemini-4-neon-") ||
            norm == "gemini-4-hydrogen" ||
            norm.startsWith("gemini-4-hydrogen-")
    }

    private fun putValidatedHeader(out: LinkedHashMap<String, String>, rawKey: String, rawValue: String) {
        val key = rawKey.trim()
        val value = rawValue.trim()
        if (!isValidCustomHeaderName(key) || !isValidCustomHeaderValue(value)) return
        val existingKey = out.keys.firstOrNull { it.equals(key, ignoreCase = true) }
        if (existingKey != null) {
            out.remove(existingKey)
        }
        out[key] = value
    }

    private fun isRfc7230TokenChar(ch: Char): Boolean =
        ch in '0'..'9' || ch in 'a'..'z' || ch in 'A'..'Z' || ch in RFC7230_TOKEN_SYMBOLS

    private fun isIpv4Loopback(host: String): Boolean {
        val parts = host.split('.')
        if (parts.size != 4) return false
        for (idx in 0 until 4) {
            val part = parts[idx]
            if (part.isEmpty() || !part.all { it in '0'..'9' }) return false
            val octet = part.toIntOrNull() ?: return false
            if (octet !in 0..255) return false
            if (idx == 0 && octet != 127) return false
        }
        return true
    }

    private fun extractNormalizedHost(endpoint: String): String {
        val raw = endpoint.trim()
        if (raw.isEmpty()) return ""
        val host = if ("://" in raw) {
            runCatching { URI(raw).host.orEmpty() }.getOrDefault("")
        } else {
            val beforePath = raw.substringBefore('/').substringBefore('?').substringBefore('#')
            if (beforePath.startsWith('[')) {
                beforePath.substringBefore(']') + "]"
            } else {
                beforePath.substringBefore(':')
            }
        }
        return host.trim().lowercase()
    }

    fun isDashScopeHost(host: String): Boolean {
        val clean = host.trim().lowercase()
        return clean == "dashscope.aliyuncs.com" ||
            clean == "dashscope-intl.aliyuncs.com" ||
            clean == "qianwenaiapi.com" ||
            clean.endsWith(".dashscope.aliyuncs.com") ||
            clean.endsWith(".dashscope-intl.aliyuncs.com") ||
            clean.endsWith(".maas.aliyuncs.com") ||
            clean.endsWith(".qianwenaiapi.com")
    }

    fun isBailianPlanHost(host: String): Boolean {
        val clean = host.trim().lowercase()
        return isDashScopeHost(clean) && (
            clean.startsWith("token-plan.") ||
                ".token-plan." in clean ||
                clean.startsWith("coding.") ||
                clean.startsWith("coding-intl.") ||
                ".coding." in clean
            )
    }

    fun isStandardDashScopeHost(host: String): Boolean =
        isDashScopeHost(host) && !isBailianPlanHost(host)

    fun isVolcengineArkHost(host: String): Boolean {
        val clean = host.trim().lowercase()
        return clean == "volces.com" ||
            clean.endsWith(".volces.com") ||
            clean.endsWith(".volcengine.com") ||
            clean.endsWith(".bytedance.com")
    }

    private fun isGroqHost(host: String): Boolean =
        host == "groq.com" || host.endsWith(".groq.com")

    private fun normalizeModelBasename(modelId: String): String {
        var norm = modelId.trim().lowercase()
        val slash = norm.lastIndexOf('/')
        if (slash >= 0 && slash + 1 < norm.length) {
            norm = norm.substring(slash + 1)
        }
        if (norm.startsWith("cmaas-")) {
            norm = norm.substring(6)
        }
        return norm
    }

    private fun matchesReasoningHeuristic(norm: String): Boolean {
        if (norm == "o1" || norm.startsWith("o1-") ||
            norm == "o3" || norm.startsWith("o3-") ||
            norm == "o4" || norm.startsWith("o4-") ||
            norm.startsWith("codex-") ||
            norm.startsWith("gpt-5") ||
            norm.startsWith("gpt-6")
        ) {
            return true
        }
        if ("deepseek-r1" in norm ||
            "deepseek-reasoner" in norm ||
            "deepseek-v3.2-think" in norm ||
            norm.startsWith("deepseek-v4")
        ) {
            return true
        }
        if (norm.startsWith("qwen3") ||
            norm.startsWith("qwq") ||
            norm.startsWith("qvq")
        ) {
            return true
        }
        if (norm.startsWith("gemini-") && (
                "gemini-2.5" in norm ||
                    "gemini-3" in norm ||
                    "gemini-4" in norm ||
                    "thinking" in norm
                )
        ) {
            return true
        }
        if (norm.startsWith("claude-") && (
                "thinking" in norm ||
                    "3-7" in norm ||
                    "3.7" in norm ||
                    "-4" in norm ||
                    "4-" in norm ||
                    "4." in norm ||
                    "-5" in norm ||
                    "5." in norm
                )
        ) {
            return true
        }
        return norm.startsWith("grok-3") ||
            norm.startsWith("grok-4") ||
            "thinking" in norm ||
            "reasoner" in norm ||
            "glm-z1" in norm ||
            norm.startsWith("glm-4.5") ||
            norm.startsWith("glm-4.6") ||
            norm.startsWith("glm-4.7") ||
            norm.startsWith("glm-5") ||
            norm.startsWith("kimi-k2.5") ||
            norm.startsWith("kimi-k2.6") ||
            norm.startsWith("kimi-k2.7") ||
            norm.startsWith("kimi-k2.8") ||
            norm.startsWith("kimi-k3") ||
            norm.startsWith("doubao-seed-") ||
            norm.startsWith("minimax-m2.") ||
            norm.startsWith("minimax-m3") ||
            norm.startsWith("step-3.") ||
            norm.startsWith("step-5") ||
            norm.startsWith("mimo-v2.") ||
            norm.startsWith("ling-3.")
    }

    private fun matchesVisionHeuristic(norm: String): Boolean {
        if ("-vl" in norm ||
            "_vl" in norm ||
            norm.startsWith("vl-") ||
            "vision" in norm ||
            "omni" in norm ||
            "multimodal" in norm ||
            "pixtral" in norm ||
            "llava" in norm ||
            "minicpm-v" in norm ||
            "internvl" in norm ||
            "molmo" in norm ||
            norm.startsWith("qvq")
        ) {
            return true
        }
        if (norm.startsWith("gpt-4o") ||
            norm.startsWith("chatgpt-4o") ||
            norm.startsWith("gpt-4-turbo") ||
            norm.startsWith("gpt-4.1") ||
            norm.startsWith("gpt-4.5") ||
            norm.startsWith("gpt-5") ||
            norm.startsWith("gpt-6") ||
            norm == "o1" ||
            (norm.startsWith("o1-") && !norm.startsWith("o1-mini") && !norm.startsWith("o1-preview")) ||
            norm == "o3" ||
            (norm.startsWith("o3-") && !norm.startsWith("o3-mini")) ||
            norm == "o4" ||
            norm.startsWith("o4-")
        ) {
            return true
        }
        if (norm.startsWith("gemini")) {
            return true
        }
        if (norm.startsWith("claude-3") ||
            norm.startsWith("claude-4") ||
            norm.startsWith("claude-5") ||
            norm.startsWith("claude-sonnet-4") ||
            norm.startsWith("claude-opus-4") ||
            norm.startsWith("claude-haiku-4")
        ) {
            return true
        }
        return norm.startsWith("glm-4v") ||
            norm.startsWith("glm-4.1v") ||
            norm.startsWith("glm-4.5v") ||
            norm.startsWith("glm-4.6v") ||
            norm.startsWith("glm-5v") ||
            norm.startsWith("qwen-vl") ||
            norm.startsWith("qwen2-vl") ||
            norm.startsWith("qwen2.5-vl") ||
            norm.startsWith("qwen3-vl") ||
            norm.startsWith("kimi-vl") ||
            norm.startsWith("kimi-latest") ||
            norm.startsWith("kimi-k2.5") ||
            norm.startsWith("kimi-k3") ||
            norm.startsWith("step-1v") ||
            norm.startsWith("step-1o") ||
            norm.startsWith("step-3") ||
            norm.startsWith("doubao-seed-") ||
            norm.startsWith("grok-4")
    }
}
