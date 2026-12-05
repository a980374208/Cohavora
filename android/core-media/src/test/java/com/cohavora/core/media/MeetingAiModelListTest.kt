// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import okhttp3.Call
import okhttp3.Callback
import okhttp3.Protocol
import okhttp3.Request
import okhttp3.Response
import okhttp3.ResponseBody.Companion.toResponseBody
import okio.Timeout
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.IOException

class MeetingAiModelListTest {

    @Test
    fun resolvesModelsUrlFromDiverseOpenAiCompatibleAndAnthropicEndpoints() {
        assertEquals(
            "https://api.openai.com/v1/models",
            AiModelCatalogClient.resolveModelsUrl("https://api.openai.com/v1/chat/completions")
        )
        assertEquals(
            "https://api.openai.com/v1/models",
            AiModelCatalogClient.resolveModelsUrl("https://api.openai.com/v1/responses")
        )
        assertEquals(
            "https://api.anthropic.com/v1/models",
            AiModelCatalogClient.resolveModelsUrl("https://api.anthropic.com/v1/messages")
        )
        assertEquals(
            "https://api.openai.com/v1/models",
            AiModelCatalogClient.resolveModelsUrl("https://api.openai.com/v1/audio/transcriptions")
        )
        assertEquals(
            "https://api.openai.com/v1/models",
            AiModelCatalogClient.resolveModelsUrl("https://api.openai.com/v1/transcriptions")
        )
        assertEquals(
            "https://api.openai.com/v1/models",
            AiModelCatalogClient.resolveModelsUrl("https://api.openai.com/v1/")
        )
        assertEquals(
            "https://api.openai.com/models",
            AiModelCatalogClient.resolveModelsUrl("https://api.openai.com")
        )
        assertEquals(
            "https://api.openai.com/v1/models",
            AiModelCatalogClient.resolveModelsUrl("https://api.openai.com/v1/models")
        )
        assertEquals(
            "https://api.groq.com/openai/v1/models",
            AiModelCatalogClient.resolveModelsUrl("https://api.groq.com")
        )
    }

    @Test
    fun rejectsNonHttpsOrQueryOrCredentialEndpoints() {
        assertThrows(IllegalArgumentException::class.java) {
            AiModelCatalogClient.resolveModelsUrl("http://api.openai.com/v1/chat/completions")
        }
        assertThrows(IllegalArgumentException::class.java) {
            AiModelCatalogClient.resolveModelsUrl("https://user:pass@api.openai.com/v1/chat/completions")
        }
        assertThrows(IllegalArgumentException::class.java) {
            AiModelCatalogClient.resolveModelsUrl("https://api.openai.com/v1/models?key=secret")
        }
        assertThrows(IllegalArgumentException::class.java) {
            AiModelCatalogClient.resolveModelsUrl("https://api.openai.com/v1/../models")
        }
        assertThrows(IllegalArgumentException::class.java) {
            AiModelCatalogClient.resolveModelsUrl("https://api.openai.com/v1/%2e%2e/models")
        }
    }

    @Test
    fun parsesDataAndModelsArraysDeduplicatesAndFiltersNonChatModels() {
        val openAiJson = """
            {
              "data": [
                {"id": "gpt-4o"},
                {"id": "gpt-4o"},
                {"id": "text-embedding-3-large"},
                {"id": "openai/cohere-embed-v3"},
                {"id": "tts-1-hd"},
                {"id": "whisper-1"},
                {"id": "gpt-4o-mini-transcribe"},
                {"id": "speech-01"},
                {"id": "omni-moderation-latest"},
                {"id": "dall-e-3"},
                {"id": "imagen-3.0-generate-002"},
                {"id": "bce-reranker-base"},
                {"id": "bge-m3"},
                {"id": "deepseek-chat"},
                {"id": "custom-tool", "capabilities": {"type": "embedding"}}
              ]
            }
        """.trimIndent()
        val parsedOpenAi = AiModelCatalogClient.parseModelsPayload(openAiJson)
        assertEquals(listOf("gpt-4o", "deepseek-chat"), parsedOpenAi.models)
        assertEquals(12, parsedOpenAi.filteredNonChatCount)

        val geminiJson = """
            {
              "models": [
                {"name": "models/gemini-2.5-pro", "supportedGenerationMethods": ["generateContent"]},
                {"name": "models/text-embedding-004", "supportedGenerationMethods": ["embedContent"]},
                "models/gemini-2.5-flash"
              ]
            }
        """.trimIndent()
        val parsedGemini = AiModelCatalogClient.parseModelsPayload(geminiJson)
        assertEquals(listOf("gemini-2.5-pro", "gemini-2.5-flash"), parsedGemini.models)
        assertEquals(1, parsedGemini.filteredNonChatCount)
    }

    @Test
    fun retainsOriginalListWhenAllModelsAreFilteredAsNonChat() {
        val allNonChatJson = """
            {
              "data": [
                {"id": "text-embedding-3-small"},
                {"id": "bge-large-zh"},
                {"id": "tts-1"},
                {"id": "whisper-1"}
              ]
            }
        """.trimIndent()
        val result = AiModelCatalogClient.parseModelsPayload(allNonChatJson)
        assertEquals(
            listOf("text-embedding-3-small", "bge-large-zh", "tts-1", "whisper-1"),
            result.models
        )
        assertEquals(0, result.filteredNonChatCount)
    }

    @Test
    fun redactsSecretsInJsonErrorAndBlocksRedirectsAndSupportsCancelClosure() {
        val errJson = """
            {
              "error": {
                "message": "Invalid key sk-secret1234567890abcdef at https://api.example.invalid/v1/models?token=leakMe Bearer eyJhbGci.eyJwYXlsb2Fk.c2lnbg"
              }
            }
        """.trimIndent()
        val err = assertThrows(IllegalStateException::class.java) {
            AiModelCatalogClient.parseModelsPayload(errJson)
        }
        val msg = err.message.orEmpty()
        assertFalse(msg.contains("sk-secret1234567890abcdef"))
        assertFalse(msg.contains("leakMe"))
        assertFalse(msg.contains("eyJhbGci"))
        assertTrue(msg.contains("[redacted-key]"))

        // Verify fetchModels blocks 3xx redirects, sanitizes 401 JSON errors, and cancels via returned closure
        val pending = ArrayList<Pair<Call, Callback>>()
        val factory: (Request) -> Call = { req ->
            object : Call {
                private var canceled = false
                override fun request(): Request = req
                override fun execute(): Response = error("unused")
                override fun enqueue(responseCallback: Callback) {
                    pending.add(this to responseCallback)
                }
                override fun cancel() { canceled = true }
                override fun isExecuted(): Boolean = false
                override fun isCanceled(): Boolean = canceled
                override fun timeout(): Timeout = Timeout.NONE
                override fun clone(): Call = this
            }
        }

        var redirectResult: Result<AiModelListResult>? = null
        AiModelCatalogClient.fetchModels("https://ai.example.invalid/v1/chat/completions", "sk-caller987654321", factory) {
            redirectResult = it
        }
        val (redirectCall, redirectCb) = pending.removeAt(0)
        assertEquals("https://ai.example.invalid/v1/models", redirectCall.request().url.toString())
        assertEquals("Bearer sk-caller987654321", redirectCall.request().header("Authorization"))
        redirectCb.onResponse(
            redirectCall,
            Response.Builder()
                .request(redirectCall.request())
                .protocol(Protocol.HTTP_1_1)
                .code(302)
                .message("Found")
                .body("".toResponseBody())
                .build()
        )
        assertTrue(redirectResult!!.isFailure)
        assertTrue(redirectResult!!.exceptionOrNull()?.message?.contains("redirects are blocked") == true)

        var http401Result: Result<AiModelListResult>? = null
        AiModelCatalogClient.fetchModels("https://ai.example.invalid/v1", "sk-caller987654321", factory) {
            http401Result = it
        }
        val (errCall, errCb) = pending.removeAt(0)
        errCb.onResponse(
            errCall,
            Response.Builder()
                .request(errCall.request())
                .protocol(Protocol.HTTP_1_1)
                .code(401)
                .message("Unauthorized")
                .body("""{"error":{"message":"Rejected key sk-caller987654321 for api_key=myTopSecret"}}""".toResponseBody())
                .build()
        )
        val sanitized401 = http401Result!!.exceptionOrNull()?.message.orEmpty()
        assertTrue(sanitized401.startsWith("HTTP 401:"))
        assertFalse(sanitized401.contains("sk-caller987654321"))
        assertFalse(sanitized401.contains("myTopSecret"))

        var cancelResult: Result<AiModelListResult>? = null
        val cancel = AiModelCatalogClient.fetchModels("https://ai.example.invalid/v1", "sk-caller987654321", factory) {
            cancelResult = it
        }
        val (cancelCall, cancelCb) = pending.removeAt(0)
        cancel()
        assertTrue(cancelCall.isCanceled())
        cancelCb.onFailure(cancelCall, IOException("canceled"))
        assertTrue(cancelResult!!.isFailure)
    }
}
