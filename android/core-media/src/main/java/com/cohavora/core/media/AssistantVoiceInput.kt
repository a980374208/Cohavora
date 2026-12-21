// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.annotation.SuppressLint
import android.content.Context
import android.content.Intent
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.MediaRecorder
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.speech.RecognitionListener
import android.speech.RecognizerIntent
import android.speech.SpeechRecognizer
import com.cohavora.core.model.AiAgentProfile
import com.cohavora.core.model.AiSpeechProfile
import com.cohavora.core.model.AiVoiceInputMode
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.CopilotProbeResultUi
import com.cohavora.core.model.VoiceInputPhase
import com.cohavora.core.model.VoiceInputUiState
import com.cohavora.core.network.SafeLogRedactor
import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.runCatchingLogged
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import okhttp3.Call
import okhttp3.Callback
import okhttp3.HttpUrl.Companion.toHttpUrl
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.MultipartBody
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import okhttp3.Response
import okhttp3.WebSocket
import okhttp3.WebSocketListener
import okio.ByteString.Companion.toByteString
import org.json.JSONArray
import org.json.JSONObject
import java.io.IOException
import java.net.URI
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.ArrayDeque
import java.util.concurrent.Executors
import java.util.concurrent.ScheduledFuture
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicReference
import kotlin.math.log10
import kotlin.math.sqrt

enum class SystemSpeechCapability {
    Standard,
    OnDevice,
    Unavailable,
}

class DictationVadSegmenter(
    private val config: Config = Config(),
) {
    data class Config(
        val sampleRate: Int = VoiceInputSupport.SAMPLE_RATE_HZ,
        val thresholdDb: Float = -42f,
        val preRollMs: Int = 200,
        val silenceCommitMs: Int = 600,
        val minSpeechMs: Int = 220,
        val maxUtteranceMs: Int = 15_000,
    )

    data class FrameOutcome(
        val audioLevel: Float,
        val isSpeaking: Boolean,
        val completedWav: ByteArray? = null,
    ) {
        override fun equals(other: Any?): Boolean {
            if (this === other) return true
            if (other !is FrameOutcome) return false
            return audioLevel == other.audioLevel &&
                isSpeaking == other.isSpeaking &&
                completedWav.contentEquals(other.completedWav)
        }

        override fun hashCode(): Int {
            var result = audioLevel.hashCode()
            result = 31 * result + isSpeaking.hashCode()
            result = 31 * result + (completedWav?.contentHashCode() ?: 0)
            return result
        }
    }

    private val preRollMaxSamples: Int
    private val preRollRing: ShortArray
    private var preRollWriteIdx = 0
    private var preRollFilled = 0

    private val silenceCommitSamples: Int
    private val minSpeechSamples: Int
    private val maxUtteranceSamples: Int
    private val frameStepSamples: Int

    private var utteranceBuffer: ShortArray
    private var utteranceCount = 0
    private var speechSamplesCount = 0
    private var trailingSilenceSamples = 0
    private var inSpeech = false
    private var lastLevel = 0f

    init {
        require(config.sampleRate in 8000..48000) { "Unsupported sampleRate: ${config.sampleRate}" }
        require(config.preRollMs >= 0) { "preRollMs must be >= 0" }
        require(config.silenceCommitMs > 0) { "silenceCommitMs must be > 0" }
        require(config.minSpeechMs > 0) { "minSpeechMs must be > 0" }
        require(config.maxUtteranceMs >= config.minSpeechMs) { "maxUtteranceMs must be >= minSpeechMs" }

        preRollMaxSamples = ((config.preRollMs.toLong() * config.sampleRate) / 1000L).toInt().coerceAtLeast(0)
        preRollRing = ShortArray(preRollMaxSamples)
        silenceCommitSamples = ((config.silenceCommitMs.toLong() * config.sampleRate) / 1000L).toInt().coerceAtLeast(1)
        minSpeechSamples = ((config.minSpeechMs.toLong() * config.sampleRate) / 1000L).toInt().coerceAtLeast(1)
        maxUtteranceSamples = ((config.maxUtteranceMs.toLong() * config.sampleRate) / 1000L).toInt()
            .coerceAtLeast(minSpeechSamples)
        frameStepSamples = (config.sampleRate / 20).coerceAtLeast(160) // 50ms slices for large input blocks
        utteranceBuffer = ShortArray(minOf(maxUtteranceSamples, config.sampleRate * 4))
    }

    fun pushPcm16(samples: ShortArray, count: Int = samples.size): FrameOutcome {
        val total = minOf(count, samples.size)
        if (total <= 0) {
            return FrameOutcome(audioLevel = lastLevel, isSpeaking = inSpeech, completedWav = null)
        }
        var emittedWav: ByteArray? = null
        var offset = 0
        while (offset < total) {
            val end = minOf(offset + frameStepSamples, total)
            val wav = processSubFrame(samples, offset, end)
            if (wav != null) {
                emittedWav = wav
            }
            offset = end
        }
        return FrameOutcome(
            audioLevel = lastLevel,
            isSpeaking = inSpeech,
            completedWav = emittedWav,
        )
    }

    fun flushPendingWav(): ByteArray? {
        val wav = if (inSpeech && speechSamplesCount >= minSpeechSamples && utteranceCount > 0) {
            VoiceInputSupport.encodePcm16ToWav(
                samples = utteranceBuffer.copyOf(utteranceCount),
                sampleRate = config.sampleRate,
                channels = 1,
            )
        } else {
            null
        }
        reset()
        return wav
    }

    fun reset() {
        inSpeech = false
        utteranceCount = 0
        speechSamplesCount = 0
        trailingSilenceSamples = 0
        preRollWriteIdx = 0
        preRollFilled = 0
        lastLevel = 0f
    }

    private fun processSubFrame(samples: ShortArray, start: Int, end: Int): ByteArray? {
        val len = end - start
        if (len <= 0) return null
        var sumSq = 0.0
        for (i in start until end) {
            val v = samples[i].toDouble() / 32768.0
            sumSq += v * v
        }
        val rms = sqrt(sumSq / len)
        val db = if (rms <= 1e-9) -120.0 else 20.0 * log10(rms)
        val hasSpeech = db >= config.thresholdDb.toDouble()
        lastLevel = (rms * 3.5).toFloat().coerceIn(0f, 1f)

        if (!inSpeech) {
            if (hasSpeech) {
                inSpeech = true
                speechSamplesCount = len
                trailingSilenceSamples = 0
                drainPreRollIntoUtterance()
                appendToUtterance(samples, start, len)
                if (utteranceCount >= maxUtteranceSamples) {
                    return finalizeUtteranceIfEligible()
                }
            } else {
                appendToPreRoll(samples, start, len)
            }
            return null
        }

        val accepted = appendToUtterance(samples, start, len)
        if (hasSpeech) {
            speechSamplesCount += accepted
            trailingSilenceSamples = 0
        } else {
            trailingSilenceSamples += accepted
        }

        if (utteranceCount >= maxUtteranceSamples) {
            val wav = finalizeUtteranceIfEligible()
            val leftover = len - accepted
            if (leftover > 0) {
                val remStart = start + accepted
                if (hasSpeech) {
                    inSpeech = true
                    speechSamplesCount = leftover
                    trailingSilenceSamples = 0
                    appendToUtterance(samples, remStart, leftover)
                } else {
                    appendToPreRoll(samples, remStart, leftover)
                }
            }
            return wav
        }

        if (trailingSilenceSamples >= silenceCommitSamples) {
            return finalizeUtteranceIfEligible()
        }
        return null
    }

    private fun finalizeUtteranceIfEligible(): ByteArray? {
        val wav = if (speechSamplesCount >= minSpeechSamples && utteranceCount > 0) {
            VoiceInputSupport.encodePcm16ToWav(
                samples = utteranceBuffer.copyOf(utteranceCount),
                sampleRate = config.sampleRate,
                channels = 1,
            )
        } else {
            null
        }
        inSpeech = false
        utteranceCount = 0
        speechSamplesCount = 0
        trailingSilenceSamples = 0
        preRollWriteIdx = 0
        preRollFilled = 0
        return wav
    }

    private fun appendToPreRoll(samples: ShortArray, start: Int, len: Int) {
        if (preRollMaxSamples <= 0 || len <= 0) return
        if (len >= preRollMaxSamples) {
            System.arraycopy(samples, start + (len - preRollMaxSamples), preRollRing, 0, preRollMaxSamples)
            preRollWriteIdx = 0
            preRollFilled = preRollMaxSamples
            return
        }
        val firstPart = minOf(len, preRollMaxSamples - preRollWriteIdx)
        System.arraycopy(samples, start, preRollRing, preRollWriteIdx, firstPart)
        val remaining = len - firstPart
        if (remaining > 0) {
            System.arraycopy(samples, start + firstPart, preRollRing, 0, remaining)
        }
        preRollWriteIdx = (preRollWriteIdx + len) % preRollMaxSamples
        preRollFilled = minOf(preRollMaxSamples, preRollFilled + len)
    }

    private fun drainPreRollIntoUtterance() {
        if (preRollFilled <= 0) return
        val startIdx = if (preRollFilled < preRollMaxSamples) 0 else preRollWriteIdx
        val firstPart = minOf(preRollFilled, preRollMaxSamples - startIdx)
        appendToUtterance(preRollRing, startIdx, firstPart)
        val remaining = preRollFilled - firstPart
        if (remaining > 0) {
            appendToUtterance(preRollRing, 0, remaining)
        }
        preRollWriteIdx = 0
        preRollFilled = 0
    }

    private fun appendToUtterance(samples: ShortArray, start: Int, len: Int): Int {
        val available = maxUtteranceSamples - utteranceCount
        val toCopy = minOf(len, available)
        if (toCopy <= 0) return 0
        val needed = utteranceCount + toCopy
        if (needed > utteranceBuffer.size) {
            val nextCap = maxOf(needed, minOf(utteranceBuffer.size * 2, maxUtteranceSamples))
            utteranceBuffer = utteranceBuffer.copyOf(nextCap)
        }
        System.arraycopy(samples, start, utteranceBuffer, utteranceCount, toCopy)
        utteranceCount += toCopy
        return toCopy
    }
}

object VoiceInputSupport {
    private const val TAG = "VoiceInputSupport"
    const val SAMPLE_RATE_HZ = 16_000
    const val MAX_RECORD_SECONDS = 60
    const val MAX_PCM_SAMPLES = SAMPLE_RATE_HZ * MAX_RECORD_SECONDS
    const val MIN_SPEECH_SAMPLES = SAMPLE_RATE_HZ / 4 // 0.25s
    private const val MAX_TRANSCRIPTION_WAV_BYTES = 4 * 1024 * 1024
    internal const val MAX_TRANSCRIPTION_BODY_BYTES = 256L * 1024L

    fun inferDefaultSpeechModel(resolvedUrl: String): String {
        val trimmed = resolvedUrl.trim()
        if (trimmed.isEmpty()) return "whisper-1"
        val uri = runCatchingLogged(TAG, "parse_speech_uri") { URI(trimmed) }.getOrNull()
        val scheme = uri?.scheme?.lowercase().orEmpty()
        val host = uri?.host?.lowercase().orEmpty()
        val path = uri?.rawPath?.lowercase().orEmpty()
        return when {
            host == "bigmodel.cn" || host.endsWith(".bigmodel.cn") -> "glm-asr-2512"
            host == "groq.com" || host.endsWith(".groq.com") -> "whisper-large-v3-turbo"
            host == "siliconflow.cn" || host.endsWith(".siliconflow.cn") ||
                host == "siliconflow.com" || host.endsWith(".siliconflow.com") -> "FunAudioLLM/SenseVoiceSmall"
            AiModelCapabilitiesResolver.isDashScopeHost(host) -> when {
                (scheme == "ws" || scheme == "wss") && "/inference" in path -> "paraformer-realtime-v2"
                (scheme == "ws" || scheme == "wss") && "/realtime" in path -> "qwen3-asr-flash-realtime"
                else -> "qwen3-asr-flash"
            }
            AiModelCapabilitiesResolver.isVolcengineArkHost(host) -> "doubao-seed-2-1-lite-260915"
            else -> "whisper-1"
        }
    }

    fun resolveSpeechEndpointPlan(
        endpoint: String,
        model: String,
        usedCustomEndpoint: Boolean = false,
    ): SpeechEndpointPlan = StreamingSpeechPlanner.resolve(
        endpoint = endpoint,
        model = model,
        usedCustomEndpoint = usedCustomEndpoint,
    )

    internal fun sanitizeRecognizedText(rawText: String): String {
        val noTags = SENSEVOICE_TAG_REGEX.replace(rawText, " ")
        return SafeLogRedactor.redactText(noTags).trim().take(2000)
    }

    private val SENSEVOICE_TAG_REGEX = Regex("""<\|[^|>]{1,32}\|>""")

    fun normalizeSpeechLanguage(languageTag: String): String {
        val lower = languageTag.trim().lowercase()
        if (lower.isEmpty() || lower == "auto") return ""
        val splitIdx = minOf(
            lower.indexOf('-').let { if (it < 0) Int.MAX_VALUE else it },
            lower.indexOf('_').let { if (it < 0) Int.MAX_VALUE else it },
        )
        val primary = if (splitIdx < Int.MAX_VALUE) lower.substring(0, splitIdx).trim() else lower
        return if (primary == "auto") "" else primary
    }

    fun downsampleTo16kMono(pcm: ShortArray, sourceRate: Int, sourceChannels: Int): ShortArray {
        if (pcm.isEmpty() || sourceRate <= 0 || sourceChannels <= 0) return ShortArray(0)
        val mono: ShortArray = if (sourceChannels == 1) {
            pcm
        } else {
            val frames = pcm.size / sourceChannels
            if (frames <= 0) return ShortArray(0)
            ShortArray(frames) { idx ->
                var acc = 0
                val base = idx * sourceChannels
                for (ch in 0 until sourceChannels) {
                    acc += pcm[base + ch].toInt()
                }
                (acc / sourceChannels).toShort()
            }
        }
        if (mono.isEmpty() || sourceRate == SAMPLE_RATE_HZ) return mono
        val targetCount = ((mono.size.toLong() * SAMPLE_RATE_HZ) / sourceRate).toInt().coerceAtLeast(1)
        if (sourceRate % SAMPLE_RATE_HZ == 0) {
            val step = sourceRate / SAMPLE_RATE_HZ
            return ShortArray(targetCount) { i ->
                val srcIdx = (i * step).coerceAtMost(mono.lastIndex)
                mono[srcIdx]
            }
        }
        return ShortArray(targetCount) { i ->
            val pos = i.toLong() * sourceRate
            val left = (pos / SAMPLE_RATE_HZ).toInt().coerceAtMost(mono.lastIndex)
            val frac = (pos % SAMPLE_RATE_HZ).toInt()
            val right = (left + 1).coerceAtMost(mono.lastIndex)
            ((mono[left] * (SAMPLE_RATE_HZ - frac) + mono[right] * frac) / SAMPLE_RATE_HZ).toShort()
        }
    }

    fun encodePcm16ToWav(
        samples: ShortArray,
        sampleRate: Int = SAMPLE_RATE_HZ,
        channels: Int = 1,
    ): ByteArray {
        require(sampleRate in 8000..48000 && channels in 1..2)
        val dataBytes = samples.size * 2
        val byteRate = sampleRate * channels * 2
        val blockAlign = channels * 2
        val buf = ByteBuffer.allocate(44 + dataBytes).order(ByteOrder.LITTLE_ENDIAN)
        buf.put('R'.code.toByte())
        buf.put('I'.code.toByte())
        buf.put('F'.code.toByte())
        buf.put('F'.code.toByte())
        buf.putInt(36 + dataBytes)
        buf.put('W'.code.toByte())
        buf.put('A'.code.toByte())
        buf.put('V'.code.toByte())
        buf.put('E'.code.toByte())
        buf.put('f'.code.toByte())
        buf.put('m'.code.toByte())
        buf.put('t'.code.toByte())
        buf.put(' '.code.toByte())
        buf.putInt(16) // PCM fmt chunk size
        buf.putShort(1.toShort()) // PCM audio format
        buf.putShort(channels.toShort())
        buf.putInt(sampleRate)
        buf.putInt(byteRate)
        buf.putShort(blockAlign.toShort())
        buf.putShort(16.toShort()) // bits per sample
        buf.put('d'.code.toByte())
        buf.put('a'.code.toByte())
        buf.put('t'.code.toByte())
        buf.put('a'.code.toByte())
        buf.putInt(dataBytes)
        for (sample in samples) {
            buf.putShort(sample)
        }
        return buf.array()
    }

    fun buildTranscriptionRequest(
        endpoint: String,
        apiKey: String,
        model: String,
        languageTag: String,
        wavBytes: ByteArray,
        prompt: String = "",
        customHeaders: Map<String, String> = emptyMap(),
    ): Request {
        val plan = resolveSpeechEndpointPlan(endpoint, model, usedCustomEndpoint = false)
        if (plan.unsupportedReason != null) {
            throw IllegalArgumentException(plan.unsupportedReason)
        }
        require(!plan.protocol.isStreamingWs) {
            "Streaming WebSocket model requires WebSocket transport."
        }
        if (plan.protocol == SpeechWireProtocol.DashScopeMultimodalGeneration) {
            return buildDashScopeMultimodalRequest(
                targetUrl = plan.resolvedUrl,
                apiKey = apiKey,
                model = plan.effectiveModel,
                languageTag = languageTag,
                wavBytes = wavBytes,
                customHeaders = customHeaders,
            )
        }
        if (plan.protocol == SpeechWireProtocol.ChatCompletionsInputAudio) {
            return buildChatCompletionsInputAudioRequest(
                targetUrl = plan.resolvedUrl,
                apiKey = apiKey,
                model = plan.effectiveModel,
                dedicatedAsr = plan.dedicatedAsr,
                languageTag = languageTag,
                wavBytes = wavBytes,
                prompt = prompt,
                customHeaders = customHeaders,
            )
        }
        val httpUrl = plan.resolvedUrl.toHttpUrl()
        val isLoopback = AiModelCapabilitiesResolver.isLoopbackHost(httpUrl.host)
        val cleanKey = AiModelCatalogClient.validateApiKeyOrBlankOnLoopback(apiKey, isLoopback)
        require(wavBytes.size in 45..MAX_TRANSCRIPTION_WAV_BYTES) {
            "Invalid WAV audio payload size."
        }
        val effectiveModel = plan.effectiveModel
        val lang = normalizeSpeechLanguage(languageTag)
        val cleanPrompt = prompt.trim().take(1024)
        val bodyBuilder = MultipartBody.Builder()
            .setType(MultipartBody.FORM)
            .addFormDataPart(
                "file",
                "dictation.wav",
                wavBytes.toRequestBody("audio/wav".toMediaType())
            )
            .addFormDataPart("model", effectiveModel)
            .addFormDataPart("response_format", "json")
        if (lang.isNotEmpty()) {
            bodyBuilder.addFormDataPart("language", lang)
        }
        if (cleanPrompt.isNotEmpty()) {
            bodyBuilder.addFormDataPart("prompt", cleanPrompt)
        }
        val reqBuilder = Request.Builder()
            .url(httpUrl)
            .header("Accept", "application/json")
            .post(bodyBuilder.build())
        val flags = AiModelCapabilitiesResolver.applyValidatedCustomHeaders(reqBuilder, customHeaders)
        if (!flags.hasAuthorization && cleanKey.isNotEmpty()) {
            reqBuilder.header("Authorization", "Bearer $cleanKey")
        }
        return reqBuilder.build()
    }

    internal fun buildChatCompletionsInputAudioRequest(
        targetUrl: String,
        apiKey: String,
        model: String,
        dedicatedAsr: Boolean,
        languageTag: String,
        wavBytes: ByteArray,
        prompt: String = "",
        customHeaders: Map<String, String> = emptyMap(),
    ): Request {
        val httpUrl = targetUrl.toHttpUrl()
        val isLoopback = AiModelCapabilitiesResolver.isLoopbackHost(httpUrl.host)
        val cleanKey = AiModelCatalogClient.validateApiKeyOrBlankOnLoopback(apiKey, isLoopback)
        require(wavBytes.size in 45..MAX_TRANSCRIPTION_WAV_BYTES) {
            "Invalid WAV audio payload size."
        }
        val effectiveModel = model.trim().take(160).ifBlank { "qwen3-asr-flash" }
        val modelLower = effectiveModel.lowercase()
        val isDashScope = AiModelCapabilitiesResolver.isDashScopeHost(httpUrl.host)
        val dashScopeCompatible = isDashScope || "/compatible-mode/" in httpUrl.encodedPath.lowercase()
        val useDashScopeDataUri = dashScopeCompatible || ("qwen" in modelLower && "asr" in modelLower)
        val rawBase64 = wavBytes.toByteString().base64()
        val wavDataUri = "data:audio/wav;base64,$rawBase64"
        val dashScopeDedicatedAsr = dedicatedAsr && isDashScope

        val audioObj = JSONObject()
            .put("data", if (useDashScopeDataUri) wavDataUri else rawBase64)
        if (!dashScopeDedicatedAsr) {
            audioObj.put("format", "wav")
        }
        val audioPart = JSONObject()
            .put("type", "input_audio")
            .put("input_audio", audioObj)

        val cleanLang = normalizeSpeechLanguage(languageTag)
        val cleanPrompt = prompt.trim().take(1024)
        val messagesArr = JSONArray()
        if (!dedicatedAsr) {
            messagesArr.put(
                JSONObject()
                    .put("role", "system")
                    .put(
                        "content",
                        "You are a strict speech-to-text transcriber. Transcribe the user's audio verbatim " +
                            "and output ONLY the recognized speech text. Do not reply conversationally, do not add " +
                            "explanations, prefixes, or commentary. If the audio contains no intelligible speech, " +
                            "output an empty string."
                    )
            )
        }
        val contentArr = JSONArray().put(audioPart)
        if (!dedicatedAsr) {
            val instruction = buildString {
                append("Transcribe this audio verbatim.")
                if (cleanLang.isNotEmpty()) {
                    append(" Primary language: ").append(cleanLang).append('.')
                }
                if (cleanPrompt.isNotEmpty()) {
                    append(" Context / vocabulary hint: ").append(cleanPrompt)
                }
            }
            contentArr.put(
                JSONObject()
                    .put("type", "text")
                    .put("text", instruction)
            )
        }
        messagesArr.put(
            JSONObject()
                .put("role", "user")
                .put("content", contentArr)
        )

        val payload = JSONObject()
            .put("model", effectiveModel)
            .put("messages", messagesArr)
            .put("stream", false)

        if (AiModelCapabilitiesResolver.isVolcengineArkHost(httpUrl.host) ||
            modelLower.startsWith("doubao-seed-")
        ) {
            payload.put("thinking", JSONObject().put("type", "disabled"))
            payload.put("temperature", 0)
        }
        if (useDashScopeDataUri && dedicatedAsr) {
            val asrOptions = JSONObject().put("enable_itn", true)
            if (cleanLang.isNotEmpty()) {
                asrOptions.put("language", cleanLang)
            }
            payload.put("asr_options", asrOptions)
        }

        val reqBuilder = Request.Builder()
            .url(httpUrl)
            .header("Accept", "application/json")
            .post(payload.toString().toRequestBody("application/json".toMediaType()))
        val flags = AiModelCapabilitiesResolver.applyValidatedCustomHeaders(reqBuilder, customHeaders)
        if (!flags.hasAuthorization && cleanKey.isNotEmpty()) {
            reqBuilder.header("Authorization", "Bearer $cleanKey")
        }
        return reqBuilder.build()
    }

    internal fun buildDashScopeMultimodalRequest(
        targetUrl: String,
        apiKey: String,
        model: String,
        languageTag: String,
        wavBytes: ByteArray,
        customHeaders: Map<String, String> = emptyMap(),
    ): Request {
        val httpUrl = targetUrl.toHttpUrl()
        val isLoopback = AiModelCapabilitiesResolver.isLoopbackHost(httpUrl.host)
        val cleanKey = AiModelCatalogClient.validateApiKeyOrBlankOnLoopback(apiKey, isLoopback)
        require(wavBytes.size in 45..MAX_TRANSCRIPTION_WAV_BYTES) {
            "Invalid WAV audio payload size."
        }
        val effectiveModel = model.trim().take(160).ifBlank { "qwen3-asr-flash" }
        val wavDataUri = "data:audio/wav;base64,${wavBytes.toByteString().base64()}"
        val cleanLang = normalizeSpeechLanguage(languageTag)

        val audioPart = JSONObject()
            .put("type", "input_audio")
            .put("input_audio", JSONObject().put("data", wavDataUri))
        val userMsg = JSONObject()
            .put("role", "user")
            .put("content", JSONArray().put(audioPart))
        val params = JSONObject()
            .put("format", "wav")
            .put("sample_rate", "16000")
        if (cleanLang.isNotEmpty()) {
            params.put("language", cleanLang)
        }
        val payload = JSONObject()
            .put("model", effectiveModel)
            .put("input", JSONObject().put("messages", JSONArray().put(userMsg)))
            .put("parameters", params)

        val reqBuilder = Request.Builder()
            .url(httpUrl)
            .header("Accept", "application/json")
            .header("X-DashScope-SSE", "disable")
            .post(payload.toString().toRequestBody("application/json".toMediaType()))
        val flags = AiModelCapabilitiesResolver.applyValidatedCustomHeaders(reqBuilder, customHeaders)
        if (!flags.hasAuthorization && cleanKey.isNotEmpty()) {
            reqBuilder.header("Authorization", "Bearer $cleanKey")
        }
        return reqBuilder.build()
    }

    private fun extractContentValue(content: Any?): String {
        when (content) {
            is String -> return content
            is JSONArray -> {
                val sb = StringBuilder()
                for (i in 0 until content.length()) {
                    val item = content.opt(i)
                    val piece = when (item) {
                        is String -> item
                        is JSONObject -> (item.opt("text") as? String)
                            ?: (item.opt("transcript") as? String)
                            ?: ""
                        else -> ""
                    }
                    if (piece.isNotBlank()) {
                        if (sb.isNotEmpty()) sb.append(' ')
                        sb.append(piece.trim())
                    }
                }
                return sb.toString()
            }
        }
        return ""
    }

    fun parseTranscriptionPayload(bodyText: String): String {
        val trimmed = bodyText.trim()
        if (trimmed.isEmpty()) return ""
        val extracted = runCatchingLogged(TAG, "parse_transcription_payload") {
            val root = JSONObject(trimmed)
            val errVal = if (root.has("error") && !root.isNull("error")) root.opt("error") else null
            if (errVal != null && errVal != false) {
                throw IllegalStateException(AiModelCatalogClient.extractErrorText(root))
            }
            val codeVal = (root.opt("code") as? String)?.trim().orEmpty()
            if (codeVal.isNotEmpty() && !root.has("output") && !root.has("choices") && !root.has("text")) {
                val msg = AiModelCatalogClient.extractErrorText(root).ifBlank { codeVal }
                throw IllegalStateException(msg)
            }
            val direct = (root.opt("text") as? String)?.takeIf { it.isNotBlank() }
                ?: (root.opt("transcript") as? String)?.takeIf { it.isNotBlank() }
                ?: (root.opt("transcription") as? String)?.takeIf { it.isNotBlank() }
                ?: (root.opt("output_text") as? String)?.takeIf { it.isNotBlank() }
                ?: (root.optJSONObject("data")?.opt("text") as? String)?.takeIf { it.isNotBlank() }
            if (direct != null) {
                direct
            } else {
                val choicesFirst = root.optJSONArray("choices")?.optJSONObject(0)
                val choiceText = extractContentValue(choicesFirst?.optJSONObject("message")?.opt("content"))
                    .takeIf { it.isNotBlank() }
                    ?: (choicesFirst?.opt("text") as? String)?.takeIf { it.isNotBlank() }
                if (choiceText != null) {
                    choiceText
                } else {
                    val outputObj = root.optJSONObject("output")
                    val outputFirst = outputObj?.optJSONArray("choices")?.optJSONObject(0)
                    extractContentValue(outputFirst?.optJSONObject("message")?.opt("content"))
                        .takeIf { it.isNotBlank() }
                        ?: (outputObj?.opt("text") as? String)?.takeIf { it.isNotBlank() }
                        ?: ""
                }
            }
        }.getOrElse { ex ->
            if (ex is IllegalStateException) throw ex
            trimmed
        }
        return sanitizeRecognizedText(extracted)
    }

    fun probeSystemSpeechCapability(context: Context): SystemSpeechCapability {
        val app = context.applicationContext ?: context
        if (runCatchingLogged(TAG, "probe_speech_recognition") { SpeechRecognizer.isRecognitionAvailable(app) }.getOrDefault(false)) {
            return SystemSpeechCapability.Standard
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S &&
            runCatchingLogged(TAG, "probe_on_device_speech") { SpeechRecognizer.isOnDeviceRecognitionAvailable(app) }.getOrDefault(false)
        ) {
            return SystemSpeechCapability.OnDevice
        }
        return SystemSpeechCapability.Unavailable
    }

    fun formatTranscriptionHttpError(
        httpStatus: Int,
        rawDetail: String,
        usedCustomEndpoint: Boolean,
        apiKey: String = "",
    ): String {
        val sanitized = AiModelCatalogClient.sanitizeErrorMessage(
            raw = rawDetail,
            httpStatus = httpStatus,
            apiKey = apiKey,
        )
        return when (httpStatus) {
            404, 405 -> if (usedCustomEndpoint) {
                AppStrings.get(S.media_voice_err_custom_not_found, httpStatus)
            } else {
                AppStrings.get(S.media_voice_err_endpoint_unsupported, httpStatus)
            }
            401, 403 -> AppStrings.get(S.media_voice_err_auth_failed, httpStatus)
            400 -> AppStrings.get(S.media_voice_err_bad_request, sanitized)
            else -> AppStrings.get(S.media_voice_transcribe_failed, sanitized)
        }
    }

    fun probeTranscriptionEndpoint(
        endpoint: String,
        apiKey: String,
        model: String,
        languageTag: String = "zh-CN",
        usedCustomEndpoint: Boolean = false,
        callFactory: ((Request) -> Call)? = null,
        prompt: String = "",
        customHeaders: Map<String, String> = emptyMap(),
        connectTimeoutMs: Int = AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS,
        idleTimeoutMs: Int = AiSpeechProfile.DEFAULT_SPEECH_IDLE_TIMEOUT_MS,
        webSocketFactory: ((Request, WebSocketListener) -> WebSocket)? = null,
        onComplete: (CopilotProbeResultUi) -> Unit,
    ): () -> Unit {
        val cleanKey = apiKey.trim()
        val plan: SpeechEndpointPlan
        try {
            plan = resolveSpeechEndpointPlan(
                endpoint = endpoint,
                model = model,
                usedCustomEndpoint = usedCustomEndpoint,
            )
            if (plan.unsupportedReason != null) {
                onComplete(
                    CopilotProbeResultUi(
                        probing = false,
                        success = false,
                        latencyMs = 0L,
                        message = plan.unsupportedReason,
                    )
                )
                return {}
            }
        } catch (ex: Exception) {
            onComplete(
                CopilotProbeResultUi(
                    probing = false,
                    success = false,
                    latencyMs = 0L,
                    message = AiModelCatalogClient.sanitizeErrorMessage(
                        ex.message ?: AppStrings.get(S.media_voice_cloud_not_configured),
                        apiKey = cleanKey,
                    ),
                )
            )
            return {}
        }

        val startNs = System.nanoTime()
        val completed = AtomicBoolean(false)
        val cancelledByCaller = AtomicBoolean(false)
        fun deliver(result: CopilotProbeResultUi) {
            if (completed.compareAndSet(false, true)) {
                onComplete(result)
            }
        }
        fun elapsedMs(): Long = maxOf(1L, (System.nanoTime() - startNs) / 1_000_000L)

        if (plan.protocol.isStreamingWs) {
            val httpEquiv = AiModelCapabilitiesResolver.toHttpEquivalentUriString(plan.resolvedUrl).toHttpUrl()
            val isLoopback = AiModelCapabilitiesResolver.isLoopbackHost(httpEquiv.host)
            val validatedKey = try {
                AiModelCatalogClient.validateApiKeyOrBlankOnLoopback(cleanKey, isLoopback)
            } catch (ex: Exception) {
                deliver(
                    CopilotProbeResultUi(
                        probing = false,
                        success = false,
                        latencyMs = 0L,
                        message = AiModelCatalogClient.sanitizeErrorMessage(
                            ex.message ?: AppStrings.get(S.media_voice_cloud_not_configured),
                            apiKey = cleanKey,
                        ),
                    )
                )
                return {}
            }

            val sawReady = AtomicBoolean(false)
            val recognizedRef = AtomicReference("")
            val timeoutExecutor = Executors.newSingleThreadScheduledExecutor { runnable ->
                Thread(runnable, "cohavora-ws-probe-timeout").apply { isDaemon = true }
            }
            var timeoutFuture: ScheduledFuture<*>? = null
            var session: StreamingSpeechSession? = null

            fun finishWithCleanup(result: CopilotProbeResultUi) {
                timeoutFuture?.cancel(false)
                runCatchingLogged(TAG, "shutdown_ws_probe_timeout") { timeoutExecutor.shutdownNow() }
                if (completed.compareAndSet(false, true)) {
                    onComplete(result)
                }
            }

            val cfg = StreamingSpeechConfig(
                protocol = plan.protocol,
                endpointUrl = plan.resolvedUrl,
                apiKey = validatedKey,
                model = plan.effectiveModel,
                language = normalizeSpeechLanguage(languageTag),
                prompt = prompt.trim().take(1024),
                customHeaders = customHeaders,
                enableServerVad = false,
                connectTimeoutMs = connectTimeoutMs,
                idleTimeoutMs = idleTimeoutMs,
            )
            val wsSession = StreamingSpeechSession(
                config = cfg,
                callbacks = object : StreamingSpeechCallbacks {
                    override fun onReady() {
                        sawReady.set(true)
                    }

                    override fun onResult(result: StreamingSpeechResult) {
                        sawReady.set(true)
                        val clean = result.text.trim()
                        if (clean.isNotEmpty()) {
                            recognizedRef.set(clean)
                        }
                    }

                    override fun onError(safeError: String) {
                        val msg = if (cancelledByCaller.get()) "Request cancelled." else safeError
                        finishWithCleanup(
                            CopilotProbeResultUi(
                                probing = false,
                                success = false,
                                latencyMs = elapsedMs(),
                                message = msg,
                            )
                        )
                    }

                    override fun onFinished() {
                        val latency = elapsedMs()
                        if (cancelledByCaller.get()) {
                            finishWithCleanup(
                                CopilotProbeResultUi(
                                    probing = false,
                                    success = false,
                                    latencyMs = latency,
                                    message = "Request cancelled.",
                                )
                            )
                            return
                        }
                        if (!sawReady.get()) {
                            finishWithCleanup(
                                CopilotProbeResultUi(
                                    probing = false,
                                    success = false,
                                    latencyMs = latency,
                                    message = AppStrings.get(S.media_voice_probe_ws_closed_before_ready),
                                )
                            )
                            return
                        }
                        val rec = recognizedRef.get().trim()
                        val okMsg = if (rec.isEmpty()) {
                            AppStrings.get(S.media_voice_probe_ws_success, plan.effectiveModel, latency)
                        } else {
                            AppStrings.get(S.media_voice_probe_ws_success_text, plan.effectiveModel, rec.take(32), latency)
                        }
                        finishWithCleanup(
                            CopilotProbeResultUi(
                                probing = false,
                                success = true,
                                latencyMs = latency,
                                message = okMsg,
                            )
                        )
                    }
                },
                webSocketFactory = webSocketFactory,
            )
            session = wsSession

            val timeoutMs = (connectTimeoutMs + 4_000).coerceIn(5_000, 64_000).toLong()
            runCatchingLogged(TAG, "schedule_ws_probe_timeout") {
                timeoutFuture = timeoutExecutor.schedule({
                    if (!completed.get()) {
                        wsSession.abort()
                        finishWithCleanup(
                            CopilotProbeResultUi(
                                probing = false,
                                success = false,
                                latencyMs = elapsedMs(),
                                message = "WebSocket connection timed out.",
                            )
                        )
                    }
                }, timeoutMs, TimeUnit.MILLISECONDS)
            }

            wsSession.start()
            val probePcm = SpeechProbeAudio.decodeSpeechProbePcm16k()
            var offset = 0
            while (offset < probePcm.size) {
                val n = minOf(1600, probePcm.size - offset)
                val slice = if (offset == 0 && n == probePcm.size) {
                    probePcm
                } else {
                    probePcm.copyOfRange(offset, offset + n)
                }
                wsSession.pushPcm16(slice, slice.size, SAMPLE_RATE_HZ)
                offset += n
            }
            wsSession.finish()

            return {
                cancelledByCaller.set(true)
                session.abort()
                finishWithCleanup(
                    CopilotProbeResultUi(
                        probing = false,
                        success = false,
                        latencyMs = elapsedMs(),
                        message = "Request cancelled.",
                    )
                )
            }
        }

        val wavBytes: ByteArray
        val request: Request
        try {
            wavBytes = SpeechProbeAudio.buildSpeechProbeWav()
            request = buildTranscriptionRequest(
                endpoint = endpoint,
                apiKey = cleanKey,
                model = model,
                languageTag = languageTag,
                wavBytes = wavBytes,
                prompt = prompt,
                customHeaders = customHeaders,
            )
        } catch (ex: Exception) {
            deliver(
                CopilotProbeResultUi(
                    probing = false,
                    success = false,
                    latencyMs = 0L,
                    message = AiModelCatalogClient.sanitizeErrorMessage(
                        ex.message ?: AppStrings.get(S.media_voice_cloud_not_configured),
                        apiKey = cleanKey,
                    ),
                )
            )
            return {}
        }

        val effectiveModel = plan.effectiveModel
        val effectiveFactory = callFactory
            ?: MeetingAiTransport.clientForTimeouts(connectTimeoutMs, idleTimeoutMs)::newCall
        val activeCallRef = AtomicReference<Call?>(null)

        fun enqueueProbeCall(req: Request, allowNativeFallback: Boolean) {
            val call = try {
                effectiveFactory(req)
            } catch (ex: Exception) {
                deliver(
                    CopilotProbeResultUi(
                        probing = false,
                        success = false,
                        latencyMs = elapsedMs(),
                        message = AiModelCatalogClient.sanitizeErrorMessage(
                            ex.message ?: "Failed to create transcription probe request.",
                            apiKey = cleanKey,
                        ),
                    )
                )
                return
            }
            activeCallRef.set(call)
            if (cancelledByCaller.get()) {
                call.cancel()
                return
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
                        val fallbackUrl = plan.fallbackUrl
                        if (allowNativeFallback &&
                            fallbackUrl != null &&
                            !cancelledByCaller.get() &&
                            resp.code in intArrayOf(400, 404, 405, 422)
                        ) {
                            val fallbackReq = runCatchingLogged(TAG, "build_probe_fallback_request") {
                                buildDashScopeMultimodalRequest(
                                    targetUrl = fallbackUrl,
                                    apiKey = cleanKey,
                                    model = effectiveModel,
                                    languageTag = languageTag,
                                    wavBytes = wavBytes,
                                    customHeaders = customHeaders,
                                )
                            }.getOrNull()
                            if (fallbackReq != null) {
                                enqueueProbeCall(fallbackReq, allowNativeFallback = false)
                                return
                            }
                        }
                        val bodyText = runCatchingLogged(TAG, "read_probe_response_body") {
                            val body = resp.body ?: return@runCatchingLogged ""
                            val src = body.source()
                            src.request(MAX_TRANSCRIPTION_BODY_BYTES)
                            src.buffer.clone().readUtf8()
                        }.getOrDefault("")
                        if (!resp.isSuccessful) {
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
                                    message = formatTranscriptionHttpError(
                                        httpStatus = resp.code,
                                        rawDetail = rawDetail,
                                        usedCustomEndpoint = usedCustomEndpoint,
                                        apiKey = cleanKey,
                                    ),
                                )
                            )
                            return
                        }
                        val trimmed = bodyText.trim()
                        if (trimmed.startsWith("{")) {
                            val root = runCatchingLogged(TAG, "parse_probe_response_json") { JSONObject(trimmed) }.getOrNull()
                            val errVal = if (root != null && root.has("error") && !root.isNull("error")) root.opt("error") else null
                            if (errVal != null && errVal != false) {
                                deliver(
                                    CopilotProbeResultUi(
                                        probing = false,
                                        success = false,
                                        latencyMs = latency,
                                        message = AiModelCatalogClient.sanitizeErrorMessage(
                                            AiModelCatalogClient.extractErrorText(root!!),
                                            apiKey = cleanKey,
                                        ),
                                    )
                                )
                                return
                            }
                            val codeVal = (root?.opt("code") as? String)?.trim().orEmpty()
                            if (root != null && codeVal.isNotEmpty() && !root.has("output") && !root.has("choices") && !root.has("text")) {
                                deliver(
                                    CopilotProbeResultUi(
                                        probing = false,
                                        success = false,
                                        latencyMs = latency,
                                        message = AiModelCatalogClient.sanitizeErrorMessage(
                                            AiModelCatalogClient.extractErrorText(root).ifBlank { codeVal },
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
                                message = AppStrings.get(S.media_voice_probe_success_detail, effectiveModel, latency),
                            )
                        )
                    }
                }
            })
        }

        enqueueProbeCall(
            request,
            allowNativeFallback = plan.protocol == SpeechWireProtocol.ChatCompletionsInputAudio && plan.fallbackUrl != null,
        )

        return {
            cancelledByCaller.set(true)
            activeCallRef.get()?.cancel()
        }
    }
}

class AssistantVoiceInputController internal constructor(
    context: Context,
    private val meetingEngine: MeetingRoomEngine,
    private val callFactory: ((Request) -> Call)? = null,
    private val webSocketFactory: ((Request, WebSocketListener) -> WebSocket)? = null,
) {
    constructor(context: Context, meetingEngine: MeetingRoomEngine) : this(
        context = context,
        meetingEngine = meetingEngine,
        callFactory = null,
        webSocketFactory = null,
    )
    private val appContext = context.applicationContext
    private val mainHandler = Handler(Looper.getMainLooper())
    private val mutableState = MutableStateFlow(VoiceInputUiState())
    val state: StateFlow<VoiceInputUiState> = mutableState.asStateFlow()

    private var sessionGen = 0L
    private var activeTarget = ""
    private var usingCloudBackend = false
    private var usingOfflineVoskBackend = false
    private var offlineVoskSpeech: OfflineMeetingSpeech? = null
    private var offlineCommittedAny = false
    private var activeEndpoint = ""
    private var activeApiKey = ""
    private var activeSpeechModel = ""
    private var activeLanguageTag = "zh-CN"
    private var activeSpeechLanguage = "auto"
    private var activeSpeechPrompt = ""
    private var activeVadThresholdDb = -42
    private var activeVadSilenceCommitMs = 600
    private var activeCustomHeaders: Map<String, String> = emptyMap()
    private var activeConnectTimeoutMs = AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS
    private var activeIdleTimeoutMs = AiSpeechProfile.DEFAULT_SPEECH_IDLE_TIMEOUT_MS
    private var activeUsedCustomEndpoint = false
    private var activeSpeechPlan: SpeechEndpointPlan? = null
    private var activeStreamingSession: StreamingSpeechSession? = null
    private var streamingCommittedAny = false
    private var streamingFinishRequested = false
    private var streamingHadPcm = false

    private var speechRecognizer: SpeechRecognizer? = null
    private var stopTimeoutRunnable: Runnable? = null

    private var recordThread: Thread? = null
    private var activeRecorder: AudioRecord? = null
    private val recordingActive = AtomicBoolean(false)
    private var activeTapAttached = false
    private val pcmLock = Any()
    private var pcmBuffer = ShortArray(VoiceInputSupport.SAMPLE_RATE_HZ * 8)
    private var pcmCount = 0
    private var activeVadAutoSegment = true
    private var vadSegmenter: DictationVadSegmenter? = null
    private val queuedVadWavs = ArrayDeque<ByteArray>()
    private var vadStopPending = false
    private var vadCommittedAny = false

    private var inFlightCall: Call? = null

    private val systemSpeechCapability: SystemSpeechCapability
        get() = VoiceInputSupport.probeSystemSpeechCapability(appContext)

    private val systemRecognitionAvailable: Boolean
        get() = systemSpeechCapability != SystemSpeechCapability.Unavailable

    fun start(
        target: String,
        mode: AiVoiceInputMode,
        endpoint: String,
        customSpeechEndpoint: String,
        apiKey: String,
        customSpeechModel: String,
        inMeeting: Boolean,
        meetingMicActive: Boolean,
        e2eeEnabled: Boolean,
        languageTag: String,
        vadAutoSegment: Boolean = true,
        customSpeechApiKey: String = "",
        vadThresholdDb: Int = -42,
        vadSilenceCommitMs: Int = 600,
        language: String = "auto",
        prompt: String = "",
        customHeaders: Map<String, String> = emptyMap(),
        connectTimeoutMs: Int = AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS,
        idleTimeoutMs: Int = AiSpeechProfile.DEFAULT_SPEECH_IDLE_TIMEOUT_MS,
    ) {
        runOnMain {
            cancelLocked(clearError = true)
            val gen = ++sessionGen
            activeTarget = target
            activeLanguageTag = languageTag.ifBlank { "zh-CN" }
            activeSpeechLanguage = language.trim().ifBlank { "auto" }
            activeSpeechPrompt = prompt.trim().take(1024)
            activeVadThresholdDb = vadThresholdDb.coerceIn(-80, -5)
            activeVadSilenceCommitMs = vadSilenceCommitMs.coerceIn(50, 10_000)
            activeCustomHeaders = customHeaders.toMap()
            activeConnectTimeoutMs = connectTimeoutMs
            activeIdleTimeoutMs = idleTimeoutMs
            val usedCustomEndpoint = customSpeechEndpoint.trim().isNotEmpty()
            val effectiveEndpoint = customSpeechEndpoint.trim().ifBlank { endpoint.trim() }
            val cleanKey = customSpeechApiKey.trim().ifBlank { apiKey.trim() }
            val speechPlan = runCatchingLogged(TAG, "resolve_speech_endpoint") {
                VoiceInputSupport.resolveSpeechEndpointPlan(
                    endpoint = effectiveEndpoint,
                    model = customSpeechModel,
                    usedCustomEndpoint = usedCustomEndpoint,
                )
            }.getOrNull()
            val cloudLoopback = speechPlan != null &&
                runCatchingLogged(TAG, "check_speech_loopback") {
                    AiModelCapabilitiesResolver.isLoopbackHost(
                        AiModelCapabilitiesResolver.toHttpEquivalentUriString(speechPlan.resolvedUrl).toHttpUrl().host
                    )
                }.getOrDefault(false)
            val cloudKeyValid = !e2eeEnabled &&
                speechPlan != null &&
                runCatchingLogged(TAG, "validate_speech_api_key") {
                    AiModelCatalogClient.validateApiKeyOrBlankOnLoopback(cleanKey, cloudLoopback)
                }.isSuccess
            val sysAvailable = systemRecognitionAvailable

            when (mode) {
                AiVoiceInputMode.System -> {
                    if (!sysAvailable) {
                        setErrorLocked(target, AppStrings.get(S.media_voice_system_unavailable))
                        return@runOnMain
                    }
                    if (inMeeting && meetingMicActive) {
                        setErrorLocked(target, AppStrings.get(S.media_voice_mic_busy_in_meeting))
                        return@runOnMain
                    }
                    startSystemRecognizerLocked(gen, target)
                }

                AiVoiceInputMode.Cloud -> {
                    if (inMeeting && e2eeEnabled) {
                        setErrorLocked(target, AppStrings.get(S.media_voice_e2ee_cloud_blocked))
                        return@runOnMain
                    }
                    if (speechPlan?.unsupportedReason != null) {
                        setErrorLocked(target, speechPlan.unsupportedReason)
                        return@runOnMain
                    }
                    if (!cloudKeyValid || speechPlan == null) {
                        setErrorLocked(target, AppStrings.get(S.media_voice_cloud_not_configured))
                        return@runOnMain
                    }
                    startCloudRecordingLocked(
                        gen = gen,
                        target = target,
                        endpoint = effectiveEndpoint,
                        apiKey = cleanKey,
                        plan = speechPlan,
                        useMeetingMicTap = inMeeting && meetingMicActive,
                        vadAutoSegment = vadAutoSegment,
                        usedCustomEndpoint = usedCustomEndpoint,
                    )
                }

                AiVoiceInputMode.Auto -> {
                    val allowCloud = !(inMeeting && e2eeEnabled) && cloudKeyValid && speechPlan != null && speechPlan.unsupportedReason == null
                    if (sysAvailable && !(inMeeting && meetingMicActive)) {
                        startSystemRecognizerLocked(gen, target)
                    } else if (allowCloud) {
                        startCloudRecordingLocked(
                            gen = gen,
                            target = target,
                            endpoint = effectiveEndpoint,
                            apiKey = cleanKey,
                            plan = speechPlan!!,
                            useMeetingMicTap = inMeeting && meetingMicActive,
                            vadAutoSegment = vadAutoSegment,
                            usedCustomEndpoint = usedCustomEndpoint,
                        )
                    } else if (inMeeting && meetingMicActive && OfflineMeetingSpeech.available(appContext)) {
                        startOfflineVoskMeetingTapLocked(gen, target)
                    } else if (speechPlan?.unsupportedReason != null) {
                        setErrorLocked(target, speechPlan.unsupportedReason)
                    } else if (sysAvailable) {
                        setErrorLocked(target, AppStrings.get(S.media_voice_mic_busy_in_meeting))
                    } else {
                        setErrorLocked(target, AppStrings.get(S.media_voice_no_engine_available))
                    }
                }
            }
        }
    }

    fun stop() {
        runOnMain {
            val current = mutableState.value
            if (current.phase != VoiceInputPhase.Listening) return@runOnMain
            val gen = sessionGen
            if (usingOfflineVoskBackend) {
                finishOfflineVoskLocked(gen)
            } else if (!usingCloudBackend) {
                val recognizer = speechRecognizer
                if (recognizer != null) {
                    runCatchingLogged(TAG, "stop_system_recognizer") { recognizer.stopListening() }
                    scheduleStopTimeoutLocked(gen)
                } else {
                    resetToIdleLocked()
                }
            } else {
                finishCloudRecordingLocked(gen)
            }
        }
    }

    fun cancel() {
        runOnMain {
            cancelLocked(clearError = true)
        }
    }

    fun reportPermissionDenied(target: String) {
        runOnMain {
            cancelLocked(clearError = false)
            setErrorLocked(target, AppStrings.get(S.media_voice_permission_denied))
        }
    }

    fun clearError() {
        runOnMain {
            val cur = mutableState.value
            if (cur.errorMessage != null) {
                mutableState.value = cur.copy(errorMessage = null)
            }
        }
    }

    fun release() {
        cancel()
    }

    private fun startSystemRecognizerLocked(gen: Long, target: String) {
        usingCloudBackend = false
        val cap = systemSpeechCapability
        val recognizer = runCatchingLogged(TAG, "create_system_recognizer") {
            if (cap == SystemSpeechCapability.OnDevice && Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                SpeechRecognizer.createOnDeviceSpeechRecognizer(appContext)
            } else {
                SpeechRecognizer.createSpeechRecognizer(appContext)
            }
        }.getOrNull()
        if (recognizer == null) {
            setErrorLocked(target, AppStrings.get(S.media_voice_system_unavailable))
            return
        }
        speechRecognizer = recognizer
        val normalized = VoiceInputSupport.normalizeSpeechLanguage(
            activeSpeechLanguage.takeIf { it.isNotBlank() && !it.equals("auto", ignoreCase = true) }
                ?: activeLanguageTag
        )
        val bcp47 = when (normalized) {
            "en" -> "en-US"
            "ja" -> "ja-JP"
            "ko" -> "ko-KR"
            "fr" -> "fr-FR"
            "de" -> "de-DE"
            "es" -> "es-ES"
            else -> "zh-CN"
        }
        mutableState.value = mutableState.value.copy(
            phase = VoiceInputPhase.Listening,
            target = target,
            partialText = "",
            audioLevel = 0f,
            backendLabel = AppStrings.get(S.media_voice_backend_system),
            errorMessage = null,
        )

        recognizer.setRecognitionListener(object : RecognitionListener {
            override fun onReadyForSpeech(params: Bundle?) {}
            override fun onBeginningOfSpeech() {}
            override fun onRmsChanged(rmsdB: Float) {
                if (sessionGen != gen) return
                val norm = ((rmsdB + 2f) / 12f).coerceIn(0f, 1f)
                mutableState.value = mutableState.value.copy(audioLevel = norm)
            }

            override fun onBufferReceived(buffer: ByteArray?) {}
            override fun onEndOfSpeech() {}

            override fun onError(error: Int) {
                runOnMain {
                    if (sessionGen != gen) return@runOnMain
                    clearStopTimeoutLocked()
                    destroySystemRecognizerLocked()
                    val curPartial = mutableState.value.partialText.trim()
                    if (error == SpeechRecognizer.ERROR_NO_MATCH || error == SpeechRecognizer.ERROR_SPEECH_TIMEOUT) {
                        if (curPartial.isNotEmpty()) {
                            commitResultLocked(target, curPartial)
                        } else {
                            setErrorLocked(target, AppStrings.get(S.media_voice_no_speech))
                        }
                    } else if (error == SpeechRecognizer.ERROR_INSUFFICIENT_PERMISSIONS) {
                        setErrorLocked(target, AppStrings.get(S.media_voice_permission_denied))
                    } else if (error == SpeechRecognizer.ERROR_RECOGNIZER_BUSY || error == SpeechRecognizer.ERROR_AUDIO) {
                        setErrorLocked(target, AppStrings.get(S.media_voice_record_failed))
                    } else {
                        setErrorLocked(target, AppStrings.get(S.media_voice_system_error, error))
                    }
                }
            }

            override fun onResults(results: Bundle?) {
                runOnMain {
                    if (sessionGen != gen) return@runOnMain
                    clearStopTimeoutLocked()
                    val text = results?.getStringArrayList(SpeechRecognizer.RESULTS_RECOGNITION)
                        ?.firstOrNull().orEmpty().trim()
                    val final = text.ifBlank { mutableState.value.partialText.trim() }
                    destroySystemRecognizerLocked()
                    if (final.isNotEmpty()) {
                        commitResultLocked(target, final)
                    } else {
                        setErrorLocked(target, AppStrings.get(S.media_voice_no_speech))
                    }
                }
            }

            override fun onPartialResults(partialResults: Bundle?) {
                runOnMain {
                    if (sessionGen != gen) return@runOnMain
                    val text = partialResults?.getStringArrayList(SpeechRecognizer.RESULTS_RECOGNITION)
                        ?.firstOrNull().orEmpty().trim()
                    if (text.isNotEmpty()) {
                        mutableState.value = mutableState.value.copy(partialText = text.take(2000))
                    }
                }
            }

            override fun onEvent(eventType: Int, params: Bundle?) {}
        })

        val intent = Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH).apply {
            putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL, RecognizerIntent.LANGUAGE_MODEL_FREE_FORM)
            putExtra(RecognizerIntent.EXTRA_LANGUAGE, bcp47)
            putExtra(RecognizerIntent.EXTRA_PARTIAL_RESULTS, true)
            putExtra(RecognizerIntent.EXTRA_MAX_RESULTS, 1)
        }
        val launched = runCatchingLogged(TAG, "start_system_recognizer") { recognizer.startListening(intent) }.isSuccess
        if (!launched) {
            destroySystemRecognizerLocked()
            setErrorLocked(target, AppStrings.get(S.media_voice_system_unavailable))
        }
    }

    private fun scheduleStopTimeoutLocked(gen: Long) {
        clearStopTimeoutLocked()
        val runnable = Runnable {
            if (sessionGen != gen) return@Runnable
            val fallback = mutableState.value.partialText.trim()
            destroySystemRecognizerLocked()
            if (fallback.isNotEmpty()) {
                commitResultLocked(activeTarget, fallback)
            } else {
                resetToIdleLocked()
            }
        }
        stopTimeoutRunnable = runnable
        mainHandler.postDelayed(runnable, 2_500L)
    }

    private fun clearStopTimeoutLocked() {
        stopTimeoutRunnable?.let { mainHandler.removeCallbacks(it) }
        stopTimeoutRunnable = null
    }

    private fun destroySystemRecognizerLocked() {
        clearStopTimeoutLocked()
        val rec = speechRecognizer
        speechRecognizer = null
        if (rec != null) {
            runCatchingLogged(TAG, "cancel_system_recognizer") { rec.cancel() }
            runCatchingLogged(TAG, "destroy_system_recognizer") { rec.destroy() }
        }
    }

    @SuppressLint("MissingPermission")
    private fun startCloudRecordingLocked(
        gen: Long,
        target: String,
        endpoint: String,
        apiKey: String,
        plan: SpeechEndpointPlan,
        useMeetingMicTap: Boolean,
        vadAutoSegment: Boolean,
        usedCustomEndpoint: Boolean,
    ) {
        usingCloudBackend = true
        activeEndpoint = endpoint
        activeApiKey = apiKey
        activeSpeechPlan = plan
        activeSpeechModel = plan.effectiveModel
        val isStreamingWs = plan.protocol.isStreamingWs
        activeVadAutoSegment = !isStreamingWs && vadAutoSegment
        activeUsedCustomEndpoint = usedCustomEndpoint
        vadStopPending = false
        vadCommittedAny = false
        streamingCommittedAny = false
        streamingFinishRequested = false
        streamingHadPcm = false
        queuedVadWavs.clear()

        if (isStreamingWs) {
            val streamSession = StreamingSpeechSession(
                config = StreamingSpeechConfig(
                    protocol = plan.protocol,
                    endpointUrl = plan.resolvedUrl,
                    apiKey = apiKey,
                    model = plan.effectiveModel,
                    language = VoiceInputSupport.normalizeSpeechLanguage(activeSpeechLanguage),
                    prompt = activeSpeechPrompt,
                    customHeaders = activeCustomHeaders,
                    enableServerVad = vadAutoSegment,
                    connectTimeoutMs = activeConnectTimeoutMs,
                    idleTimeoutMs = activeIdleTimeoutMs,
                ),
                callbacks = object : StreamingSpeechCallbacks {
                    override fun onResult(result: StreamingSpeechResult) {
                        runOnMain {
                            if (sessionGen != gen) return@runOnMain
                            val clean = result.text.trim().take(2000)
                            if (clean.isEmpty()) return@runOnMain
                            if (result.isFinal) {
                                streamingCommittedAny = true
                                commitSegmentKeepPhaseLocked(activeTarget, clean)
                            } else {
                                mutableState.value = mutableState.value.copy(partialText = clean)
                            }
                        }
                    }

                    override fun onError(safeError: String) {
                        runOnMain {
                            if (sessionGen != gen) return@runOnMain
                            activeStreamingSession = null
                            stopCloudCaptureLocked()
                            setErrorLocked(activeTarget, AppStrings.get(S.media_voice_transcribe_failed, safeError))
                        }
                    }

                    override fun onFinished() {
                        runOnMain {
                            if (sessionGen != gen) return@runOnMain
                            activeStreamingSession = null
                            stopCloudCaptureLocked()
                            val leftover = mutableState.value.partialText.trim()
                            when {
                                leftover.isNotEmpty() -> commitResultLocked(activeTarget, leftover)
                                streamingCommittedAny -> resetToIdleLocked()
                                !streamingHadPcm -> setErrorLocked(activeTarget, AppStrings.get(S.media_voice_too_short))
                                else -> setErrorLocked(activeTarget, AppStrings.get(S.media_voice_transcribe_empty))
                            }
                        }
                    }
                },
                webSocketFactory = webSocketFactory,
            )
            activeStreamingSession = streamSession
            streamSession.start()
        } else {
            activeStreamingSession = null
        }

        synchronized(pcmLock) {
            pcmCount = 0
            vadSegmenter = if (activeVadAutoSegment) {
                DictationVadSegmenter(
                    DictationVadSegmenter.Config(
                        thresholdDb = activeVadThresholdDb.toFloat(),
                        silenceCommitMs = activeVadSilenceCommitMs,
                    )
                )
            } else {
                null
            }
        }

        if (useMeetingMicTap) {
            activeTapAttached = true
            recordingActive.set(true)
            meetingEngine.setVoiceInputPcmTap { pcm, rate, channels ->
                if (!recordingActive.get() || sessionGen != gen) return@setVoiceInputPcmTap
                val resampled = VoiceInputSupport.downsampleTo16kMono(pcm, rate, channels)
                if (resampled.isNotEmpty()) {
                    val reachedCap = appendPcmChunk(gen, resampled, resampled.size)
                    if (reachedCap) {
                        runOnMain {
                            if (sessionGen == gen && mutableState.value.phase == VoiceInputPhase.Listening) {
                                finishCloudRecordingLocked(gen)
                            }
                        }
                    }
                }
            }
        } else {
            val minBuf = AudioRecord.getMinBufferSize(
                VoiceInputSupport.SAMPLE_RATE_HZ,
                AudioFormat.CHANNEL_IN_MONO,
                AudioFormat.ENCODING_PCM_16BIT
            )
            if (minBuf <= 0) {
                activeStreamingSession?.abort()
                activeStreamingSession = null
                setErrorLocked(target, AppStrings.get(S.media_voice_record_failed))
                return
            }
            val recorder = createRecorder(minBuf)
            if (recorder == null) {
                activeStreamingSession?.abort()
                activeStreamingSession = null
                setErrorLocked(target, AppStrings.get(S.media_voice_record_failed))
                return
            }
            activeRecorder = recorder
            recordingActive.set(true)
            val thread = Thread({
                val frame = ShortArray(VoiceInputSupport.SAMPLE_RATE_HZ / 20) // 50ms
                var smoothedLevel = 0f
                try {
                    while (recordingActive.get() && sessionGen == gen) {
                        val read = recorder.read(frame, 0, frame.size, AudioRecord.READ_BLOCKING)
                        if (read < 0) break
                        if (read == 0 || !recordingActive.get()) continue
                        val rawLevel = MicrophoneLevelMonitor.computeNormalizedLevel(frame, read)
                        smoothedLevel = smoothedLevel * 0.45f + rawLevel * 0.55f
                        val reachedCap = appendPcmChunk(gen, frame, read, smoothedLevel)
                        if (reachedCap) {
                            runOnMain {
                                if (sessionGen == gen && mutableState.value.phase == VoiceInputPhase.Listening) {
                                    finishCloudRecordingLocked(gen)
                                }
                            }
                            break
                        }
                    }
                } catch (t: Throwable) {
                    CohavoraLog.w(TAG, "voice_record_loop", t)
                }
            }, "cohavora-ai-voice-rec")
            recordThread = thread
            thread.start()
        }

        mutableState.value = mutableState.value.copy(
            phase = VoiceInputPhase.Listening,
            target = target,
            partialText = "",
            audioLevel = 0f,
            backendLabel = AppStrings.get(S.media_voice_backend_cloud, plan.effectiveModel),
            errorMessage = null,
        )
    }

    @SuppressLint("MissingPermission")
    private fun createRecorder(minBuf: Int): AudioRecord? {
        val sources = intArrayOf(MediaRecorder.AudioSource.VOICE_RECOGNITION, MediaRecorder.AudioSource.MIC)
        val bufferBytes = maxOf(minBuf, VoiceInputSupport.SAMPLE_RATE_HZ / 5 * 2)
        for (source in sources) {
            val rec = runCatchingLogged(TAG, "create_audio_record") {
                AudioRecord.Builder()
                    .setAudioSource(source)
                    .setAudioFormat(
                        AudioFormat.Builder()
                            .setSampleRate(VoiceInputSupport.SAMPLE_RATE_HZ)
                            .setChannelMask(AudioFormat.CHANNEL_IN_MONO)
                            .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                            .build()
                    )
                    .setBufferSizeInBytes(bufferBytes)
                    .build()
            }.getOrNull() ?: continue
            val started = runCatchingLogged(TAG, "start_audio_record") {
                rec.state == AudioRecord.STATE_INITIALIZED && run {
                    rec.startRecording()
                    rec.recordingState == AudioRecord.RECORDSTATE_RECORDING
                }
            }.getOrDefault(false)
            if (started) return rec
            runCatchingLogged(TAG, "release_unused_audio_record") { rec.release() }
        }
        return null
    }

    private fun appendPcmChunk(
        gen: Long,
        chunk: ShortArray,
        count: Int,
        precomputedLevel: Float? = null,
    ): Boolean {
        var reachedCap = false
        var vadWav: ByteArray? = null
        var vadLevel: Float? = null
        val streamSession = activeStreamingSession
        if (streamSession != null) {
            if (!recordingActive.get() || sessionGen != gen) return false
            streamingHadPcm = true
            streamSession.pushPcm16(chunk, count, VoiceInputSupport.SAMPLE_RATE_HZ)
        } else {
            synchronized(pcmLock) {
                if (!recordingActive.get() || sessionGen != gen) return false
                val seg = vadSegmenter
                if (activeVadAutoSegment && seg != null) {
                    val outcome = seg.pushPcm16(chunk, count)
                    vadLevel = outcome.audioLevel
                    vadWav = outcome.completedWav
                } else {
                    val available = VoiceInputSupport.MAX_PCM_SAMPLES - pcmCount
                    val toCopy = minOf(count, available)
                    if (toCopy > 0) {
                        val needed = pcmCount + toCopy
                        if (needed > pcmBuffer.size) {
                            val newCap = maxOf(needed, minOf(pcmBuffer.size * 2, VoiceInputSupport.MAX_PCM_SAMPLES))
                            pcmBuffer = pcmBuffer.copyOf(newCap)
                        }
                        System.arraycopy(chunk, 0, pcmBuffer, pcmCount, toCopy)
                        pcmCount += toCopy
                    }
                    if (pcmCount >= VoiceInputSupport.MAX_PCM_SAMPLES) {
                        reachedCap = true
                    }
                }
            }
        }
        val level = precomputedLevel ?: vadLevel ?: MicrophoneLevelMonitor.computeNormalizedLevel(chunk, count)
        val emittedWav = vadWav
        runOnMain {
            if (sessionGen == gen && mutableState.value.phase == VoiceInputPhase.Listening) {
                mutableState.value = mutableState.value.copy(audioLevel = level)
                if (emittedWav != null && recordingActive.get()) {
                    enqueueVadWavLocked(gen, emittedWav)
                }
            }
        }
        return reachedCap
    }

    private fun stopCloudCaptureLocked() {
        recordingActive.set(false)
        if (activeTapAttached) {
            activeTapAttached = false
            meetingEngine.setVoiceInputPcmTap(null)
        }
        val rec = activeRecorder
        activeRecorder = null
        if (rec != null) {
            runCatchingLogged(TAG, "stop_audio_record") { rec.stop() }
        }
        val thr = recordThread
        recordThread = null
        if (thr != null && Thread.currentThread() !== thr) {
            thr.interrupt()
            runCatchingLogged(TAG, "join_record_thread") { thr.join(400L) }
        }
        if (rec != null) {
            runCatchingLogged(TAG, "release_audio_record") { rec.release() }
        }
    }

    private fun finishCloudRecordingLocked(gen: Long) {
        stopCloudCaptureLocked()
        val streamSession = activeStreamingSession
        if (streamSession != null) {
            streamingFinishRequested = true
            mutableState.value = mutableState.value.copy(
                phase = VoiceInputPhase.Transcribing,
                audioLevel = 0f,
                errorMessage = null,
            )
            streamSession.finish()
            return
        }
        if (activeVadAutoSegment) {
            val tailWav = synchronized(pcmLock) {
                vadSegmenter?.flushPendingWav()
            }
            vadStopPending = true
            if (tailWav != null) {
                if (queuedVadWavs.size >= MAX_QUEUED_VAD_SEGMENTS) {
                    queuedVadWavs.removeFirst()
                }
                queuedVadWavs.addLast(tailWav)
            }
            if (inFlightCall != null || queuedVadWavs.isNotEmpty()) {
                mutableState.value = mutableState.value.copy(
                    phase = VoiceInputPhase.Transcribing,
                    audioLevel = 0f,
                    errorMessage = null,
                )
                pumpVadUploadsLocked(gen)
            } else if (vadCommittedAny) {
                vadStopPending = false
                resetToIdleLocked()
            } else {
                vadStopPending = false
                setErrorLocked(activeTarget, AppStrings.get(S.media_voice_too_short))
            }
            return
        }
        val samples = synchronized(pcmLock) {
            val copy = pcmBuffer.copyOf(pcmCount)
            pcmCount = 0
            copy
        }
        if (samples.size < VoiceInputSupport.MIN_SPEECH_SAMPLES) {
            setErrorLocked(activeTarget, AppStrings.get(S.media_voice_too_short))
            return
        }
        val wavBytes = VoiceInputSupport.encodePcm16ToWav(samples)
        uploadSingleWavLocked(gen = gen, wavBytes = wavBytes, continuousVad = false)
    }

    private fun enqueueVadWavLocked(gen: Long, wavBytes: ByteArray) {
        if (sessionGen != gen || !activeVadAutoSegment) return
        if (queuedVadWavs.size >= MAX_QUEUED_VAD_SEGMENTS) {
            queuedVadWavs.removeFirst()
        }
        queuedVadWavs.addLast(wavBytes)
        pumpVadUploadsLocked(gen)
    }

    private fun pumpVadUploadsLocked(gen: Long) {
        if (sessionGen != gen || inFlightCall != null) return
        if (queuedVadWavs.isEmpty()) {
            if (vadStopPending) {
                vadStopPending = false
                if (vadCommittedAny) {
                    resetToIdleLocked()
                } else {
                    setErrorLocked(activeTarget, AppStrings.get(S.media_voice_transcribe_empty))
                }
            }
            return
        }
        val nextWav = queuedVadWavs.removeFirst()
        uploadSingleWavLocked(gen = gen, wavBytes = nextWav, continuousVad = true)
    }

    private fun uploadSingleWavLocked(gen: Long, wavBytes: ByteArray, continuousVad: Boolean) {
        val request = runCatchingLogged(TAG, "build_transcription_request") {
            VoiceInputSupport.buildTranscriptionRequest(
                endpoint = activeEndpoint,
                apiKey = activeApiKey,
                model = activeSpeechModel,
                languageTag = activeSpeechLanguage,
                wavBytes = wavBytes,
                prompt = activeSpeechPrompt,
                customHeaders = activeCustomHeaders,
            )
        }.getOrElse {
            stopCloudCaptureLocked()
            queuedVadWavs.clear()
            vadStopPending = false
            setErrorLocked(activeTarget, AppStrings.get(S.media_voice_cloud_not_configured))
            return
        }

        if (!continuousVad) {
            mutableState.value = mutableState.value.copy(
                phase = VoiceInputPhase.Transcribing,
                audioLevel = 0f,
                errorMessage = null,
            )
        }

        val keyForSanitize = activeApiKey
        val targetForCommit = activeTarget
        val usedCustomEndpointForCall = activeUsedCustomEndpoint
        val planSnapshot = activeSpeechPlan
        val effectiveCallFactory = callFactory
            ?: MeetingAiTransport.clientForTimeouts(activeConnectTimeoutMs, activeIdleTimeoutMs)::newCall

        fun enqueueUploadCall(req: Request, allowNativeFallback: Boolean) {
            val call = effectiveCallFactory(req)
            inFlightCall = call
            call.enqueue(object : Callback {
                override fun onFailure(call: Call, e: IOException) {
                    runOnMain {
                        if (sessionGen != gen || inFlightCall !== call) return@runOnMain
                        inFlightCall = null
                        stopCloudCaptureLocked()
                        queuedVadWavs.clear()
                        vadStopPending = false
                        val safe = AiModelCatalogClient.sanitizeErrorMessage(
                            e.message ?: "Network request failed.",
                            apiKey = keyForSanitize
                        )
                        setErrorLocked(targetForCommit, AppStrings.get(S.media_voice_transcribe_failed, safe))
                    }
                }

                override fun onResponse(call: Call, response: Response) {
                    var text: String? = null
                    var errMsg: String? = null
                    var preformattedError = false
                    var fallbackReq: Request? = null
                    response.use { resp ->
                        if (resp.code in 300..399) {
                            errMsg = "HTTP redirects are blocked for security (HTTP ${resp.code})."
                        } else if (allowNativeFallback &&
                            planSnapshot?.protocol == SpeechWireProtocol.ChatCompletionsInputAudio &&
                            planSnapshot.fallbackUrl != null &&
                            resp.code in intArrayOf(400, 404, 405, 422)
                        ) {
                            fallbackReq = runCatchingLogged(TAG, "build_upload_fallback_request") {
                                VoiceInputSupport.buildDashScopeMultimodalRequest(
                                    targetUrl = planSnapshot.fallbackUrl,
                                    apiKey = keyForSanitize,
                                    model = planSnapshot.effectiveModel,
                                    languageTag = activeSpeechLanguage,
                                    wavBytes = wavBytes,
                                    customHeaders = activeCustomHeaders,
                                )
                            }.getOrNull()
                        }
                        if (fallbackReq == null && errMsg == null) {
                            val body = resp.body
                            val bodyText = if (body != null) {
                                val source = body.source()
                                if (source.request(VoiceInputSupport.MAX_TRANSCRIPTION_BODY_BYTES + 1L)) {
                                    errMsg = "Transcription response exceeded maximum allowed size."
                                    ""
                                } else {
                                    source.readUtf8()
                                }
                            } else {
                                ""
                            }
                            if (errMsg == null && !resp.isSuccessful) {
                                val jsonErr = runCatchingLogged(TAG, "parse_upload_error_json") {
                                    AiModelCatalogClient.extractErrorText(JSONObject(bodyText))
                                }.getOrNull().orEmpty()
                                val rawDetail = when {
                                    jsonErr.isNotBlank() -> jsonErr
                                    bodyText.isNotBlank() -> bodyText.trim().take(256)
                                    else -> resp.message
                                }
                                preformattedError = true
                                errMsg = VoiceInputSupport.formatTranscriptionHttpError(
                                    httpStatus = resp.code,
                                    rawDetail = rawDetail,
                                    usedCustomEndpoint = usedCustomEndpointForCall,
                                    apiKey = keyForSanitize
                                )
                            } else if (errMsg == null) {
                                val parsed = runCatchingLogged(TAG, "parse_upload_transcription") {
                                    VoiceInputSupport.parseTranscriptionPayload(bodyText)
                                }
                                if (parsed.isSuccess) {
                                    text = parsed.getOrNull().orEmpty()
                                } else {
                                    val raw = parsed.exceptionOrNull()?.message ?: "Transcription failed."
                                    errMsg = AiModelCatalogClient.sanitizeErrorMessage(raw, apiKey = keyForSanitize)
                                }
                            }
                        }
                    }
                    val nextFallback = fallbackReq
                    if (nextFallback != null) {
                        runOnMain {
                            if (sessionGen != gen || inFlightCall !== call) return@runOnMain
                            enqueueUploadCall(nextFallback, allowNativeFallback = false)
                        }
                        return
                    }
                    runOnMain {
                        if (sessionGen != gen || inFlightCall !== call) return@runOnMain
                        inFlightCall = null
                        val clean = text.orEmpty().trim()
                        if (errMsg != null) {
                            stopCloudCaptureLocked()
                            queuedVadWavs.clear()
                            vadStopPending = false
                            val displayError = if (preformattedError) {
                                errMsg.orEmpty()
                            } else {
                                AppStrings.get(S.media_voice_transcribe_failed, errMsg.orEmpty())
                            }
                            setErrorLocked(targetForCommit, displayError)
                        } else if (continuousVad) {
                            if (clean.isNotEmpty()) {
                                vadCommittedAny = true
                                commitSegmentKeepPhaseLocked(targetForCommit, clean)
                            }
                            if (recordingActive.get()) {
                                pumpVadUploadsLocked(gen)
                            } else if (queuedVadWavs.isNotEmpty()) {
                                pumpVadUploadsLocked(gen)
                            } else {
                                vadStopPending = false
                                if (vadCommittedAny) {
                                    resetToIdleLocked()
                                } else {
                                    setErrorLocked(targetForCommit, AppStrings.get(S.media_voice_transcribe_empty))
                                }
                            }
                        } else if (clean.isEmpty()) {
                            setErrorLocked(targetForCommit, AppStrings.get(S.media_voice_transcribe_empty))
                        } else {
                            commitResultLocked(targetForCommit, clean)
                        }
                    }
                }
            })
        }

        enqueueUploadCall(
            request,
            allowNativeFallback = planSnapshot?.protocol == SpeechWireProtocol.ChatCompletionsInputAudio &&
                planSnapshot.fallbackUrl != null,
        )
    }

    private fun startOfflineVoskMeetingTapLocked(gen: Long, target: String) {
        usingCloudBackend = false
        usingOfflineVoskBackend = true
        offlineCommittedAny = false
        activeTarget = target
        val speech = OfflineMeetingSpeech(
            context = appContext,
            onReady = {
                runOnMain {
                    if (sessionGen != gen || !usingOfflineVoskBackend) return@runOnMain
                    mutableState.value = mutableState.value.copy(
                        phase = VoiceInputPhase.Listening,
                        target = target,
                        backendLabel = "Offline Vosk",
                        errorMessage = null,
                    )
                }
            },
            onCaption = { cap ->
                runOnMain {
                    if (sessionGen != gen || !usingOfflineVoskBackend) return@runOnMain
                    val clean = cap.text.trim()
                    if (clean.isEmpty()) return@runOnMain
                    if (cap.final) {
                        offlineCommittedAny = true
                        commitSegmentKeepPhaseLocked(target, clean)
                    } else {
                        mutableState.value = mutableState.value.copy(partialText = clean)
                    }
                }
            },
            onFailure = {
                runOnMain {
                    if (sessionGen != gen || !usingOfflineVoskBackend) return@runOnMain
                    stopOfflineVoskLocked()
                    setErrorLocked(target, AppStrings.get(S.media_voice_no_engine_available))
                }
            },
        )
        offlineVoskSpeech = speech
        activeTapAttached = true
        recordingActive.set(true)
        mutableState.value = mutableState.value.copy(
            phase = VoiceInputPhase.Listening,
            target = target,
            partialText = "",
            audioLevel = 0f,
            backendLabel = "Offline Vosk",
            errorMessage = null,
        )
        meetingEngine.setVoiceInputPcmTap { pcm, rate, channels ->
            if (!recordingActive.get() || sessionGen != gen || !usingOfflineVoskBackend) return@setVoiceInputPcmTap
            val level = MicrophoneLevelMonitor.computeNormalizedLevel(pcm, pcm.size)
            speech.offer("local", "voice_input", pcm, rate, channels)
            runOnMain {
                if (sessionGen == gen && usingOfflineVoskBackend && mutableState.value.phase == VoiceInputPhase.Listening) {
                    mutableState.value = mutableState.value.copy(audioLevel = level)
                }
            }
        }
        speech.start()
    }

    private fun finishOfflineVoskLocked(gen: Long) {
        if (sessionGen != gen || !usingOfflineVoskBackend) return
        val leftover = mutableState.value.partialText.trim()
        val hadCommit = offlineCommittedAny
        val target = activeTarget
        stopOfflineVoskLocked()
        when {
            leftover.isNotEmpty() -> commitResultLocked(target, leftover)
            hadCommit -> resetToIdleLocked()
            else -> setErrorLocked(target, AppStrings.get(S.media_voice_transcribe_empty))
        }
    }

    private fun stopOfflineVoskLocked() {
        usingOfflineVoskBackend = false
        offlineCommittedAny = false
        recordingActive.set(false)
        if (activeTapAttached) {
            activeTapAttached = false
            meetingEngine.setVoiceInputPcmTap(null)
        }
        offlineVoskSpeech?.close()
        offlineVoskSpeech = null
    }

    private fun cancelLocked(clearError: Boolean) {
        ++sessionGen
        stopOfflineVoskLocked()
        destroySystemRecognizerLocked()
        stopCloudCaptureLocked()
        activeStreamingSession?.abort()
        activeStreamingSession = null
        activeSpeechPlan = null
        streamingCommittedAny = false
        streamingFinishRequested = false
        streamingHadPcm = false
        inFlightCall?.cancel()
        inFlightCall = null
        queuedVadWavs.clear()
        vadStopPending = false
        vadCommittedAny = false
        synchronized(pcmLock) {
            pcmCount = 0
            vadSegmenter?.reset()
            vadSegmenter = null
        }
        val cur = mutableState.value
        mutableState.value = cur.copy(
            phase = VoiceInputPhase.Idle,
            partialText = "",
            audioLevel = 0f,
            backendLabel = "",
            errorMessage = if (clearError) null else cur.errorMessage,
        )
    }

    private fun resetToIdleLocked() {
        val cur = mutableState.value
        mutableState.value = cur.copy(
            phase = VoiceInputPhase.Idle,
            partialText = "",
            audioLevel = 0f,
            backendLabel = "",
        )
    }

    private fun commitSegmentKeepPhaseLocked(target: String, text: String) {
        val cur = mutableState.value
        mutableState.value = cur.copy(
            target = target,
            partialText = "",
            errorMessage = null,
            committedSeq = cur.committedSeq + 1L,
            committedText = text.take(2000),
            committedTarget = target,
        )
    }

    private fun commitResultLocked(target: String, text: String) {
        val cur = mutableState.value
        mutableState.value = cur.copy(
            phase = VoiceInputPhase.Idle,
            target = target,
            partialText = "",
            audioLevel = 0f,
            backendLabel = "",
            errorMessage = null,
            committedSeq = cur.committedSeq + 1L,
            committedText = text.take(2000),
            committedTarget = target,
        )
    }

    private fun setErrorLocked(target: String, message: String) {
        val cur = mutableState.value
        mutableState.value = cur.copy(
            phase = VoiceInputPhase.Idle,
            target = target,
            partialText = "",
            audioLevel = 0f,
            backendLabel = "",
            errorMessage = message,
        )
    }

    private fun runOnMain(block: () -> Unit) {
        if (Looper.myLooper() == Looper.getMainLooper()) {
            block()
        } else {
            mainHandler.post(block)
        }
    }

    private companion object {
        const val TAG = "AssistantVoiceInput"
        const val MAX_QUEUED_VAD_SEGMENTS = 16
    }
}
