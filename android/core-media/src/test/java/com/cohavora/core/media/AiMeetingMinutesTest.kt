// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.MeetingCaptionEntry
import com.cohavora.core.model.RoomAgentTranslationConfig
import okhttp3.Call
import okhttp3.Callback
import okhttp3.Protocol
import okhttp3.Request
import okhttp3.Response
import okhttp3.ResponseBody.Companion.toResponseBody
import okio.Buffer
import okio.Timeout
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.IOException

class AiMeetingMinutesTest {
    @Test
    fun sendsOnlyFinalCaptionsAndParsesStructuredResult() {
        val endpoint = "https://ai.example.invalid/v1/chat/completions"
        val captions = listOf(
            MeetingCaptionEntry(segmentId = "one", speakerIdentity = "a", speakerName = "A",
                text = "INTERIM_ONLY", isFinal = false),
            MeetingCaptionEntry(segmentId = "two", speakerIdentity = "a", speakerName = "A",
                text = "Authorization: Bearer private-token", isFinal = true),
        )
        val request = AiMeetingMinutes.request(endpoint, "test-model", "opaque-key", captions).request()
        val buffer = Buffer()
        checkNotNull(request.body).writeTo(buffer)
        val body = buffer.readUtf8()
        assertFalse(body.contains("private-token"))
        assertFalse(body.contains("INTERIM_ONLY"))
        assertFalse(body.contains("opaque-key"))
        val content = """{"summary":"议题已确认","key_points":[],"decisions":["周五交付"],"action_items":[]}"""
        val payload = JSONObject().put("choices", JSONArray()
            .put(JSONObject().put("message", JSONObject().put("content", content))))
        val response = Response.Builder().request(request).protocol(Protocol.HTTP_1_1)
            .code(200).message("OK").body(payload.toString().toResponseBody()).build()
        val minutes = response.use(AiMeetingMinutes::parse)
        assertTrue(minutes.isAiGenerated)
        assertEquals(listOf("周五交付"), minutes.decisions)
    }

    @Test
    fun captionTranslatorRedactsAndValidatesHttpsTarget() {
        val cfg = RoomAgentTranslationConfig("https://ai.example.invalid/v1/chat/completions", "gpt-4o-mini", "sk-test", "en")
        assertTrue(MeetingCaptionTranslator.validateConfig(cfg))
        assertFalse(MeetingCaptionTranslator.validateConfig(cfg.copy(endpoint = "http://insecure.invalid/v1/chat/completions")))
        assertFalse(MeetingCaptionTranslator.validateConfig(cfg.copy(targetLanguage = "bad lang!")))

        val req = MeetingCaptionTranslator.request(cfg, "携带 Authorization: Bearer top-secret 确认上线").request()
        val buf = Buffer()
        checkNotNull(req.body).writeTo(buf)
        val body = buf.readUtf8()
        assertFalse(body.contains("top-secret"))
        assertTrue(body.contains("English"))
        assertTrue(body.contains("\"temperature\":0.1"))

        val payload = JSONObject().put("choices", JSONArray()
            .put(JSONObject().put("message", JSONObject().put("content", "Confirmed for release"))))
        val resp = Response.Builder().request(req).protocol(Protocol.HTTP_1_1)
            .code(200).message("OK").body(payload.toString().toResponseBody()).build()
        assertEquals("Confirmed for release", resp.use(MeetingCaptionTranslator::parse))
    }

    @Test
    fun translationQueueDegradesOnAuthErrorAndDropsStaleAfterCancel() {
        val cfg = RoomAgentTranslationConfig("https://ai.example.invalid/v1/chat/completions", "m", "k", "en")
        val pending = ArrayList<Pair<Call, Callback>>()
        val queue = RoomAgentTranslationQueue(post = { it() }) { _, _ ->
            object : Call {
                private var canceled = false
                private val req = Request.Builder().url(cfg.endpoint).build()
                override fun request(): Request = req
                override fun execute(): Response = error("unused")
                override fun enqueue(responseCallback: Callback) { pending.add(this to responseCallback) }
                override fun cancel() { canceled = true }
                override fun isExecuted(): Boolean = false
                override fun isCanceled(): Boolean = canceled
                override fun timeout(): Timeout = Timeout.NONE
                override fun clone(): Call = this
            }
        }
        val delivered = ArrayList<Triple<String, String?, Boolean>>()
        queue.configure(cfg) { job, text, degraded -> delivered.add(Triple(job.segmentId, text, degraded)) }
        fun job(id: String) = RoomAgentTranslationQueue.Job(1L, 1L, "u1", "t1", id, "原文$id", "zh", true, "en")

        queue.enqueue(job("s1"))
        queue.enqueue(job("s2"))
        assertEquals(2, pending.size)

        val (c1, cb1) = pending[0]
        val okPayload = JSONObject().put("choices", JSONArray()
            .put(JSONObject().put("message", JSONObject().put("content", "Hello 1"))))
        cb1.onResponse(c1, Response.Builder().request(c1.request()).protocol(Protocol.HTTP_1_1)
            .code(200).message("OK").body(okPayload.toString().toResponseBody()).build())
        assertEquals(listOf(Triple("s1", "Hello 1", false)), delivered)

        // 401 auth failure degrades translation immediately and delivers fallback original
        val (c2, cb2) = pending[1]
        cb2.onResponse(c2, Response.Builder().request(c2.request()).protocol(Protocol.HTTP_1_1)
            .code(401).message("Unauthorized").body("{}".toResponseBody()).build())
        assertEquals(Triple("s2", null, true), delivered.last())
        assertFalse(queue.isActive())

        // Stale callbacks after cancelAll are ignored
        delivered.clear()
        pending.clear()
        queue.configure(cfg) { j, t, d -> delivered.add(Triple(j.segmentId, t, d)) }
        queue.enqueue(job("s3"))
        val (c3, cb3) = pending.single()
        queue.cancelAll()
        assertTrue(c3.isCanceled())
        cb3.onFailure(c3, IOException("cancelled"))
        assertTrue(delivered.isEmpty())
    }

    @Test
    fun moderationCodecRoundTripsOptionalMicAndCameraFields() {
        val micMute = MeetingModerationCodec.encodeStreamOperate("host1", listOf("u1", "u2"), microphoneOnEntry = false)
        val decoded1 = MeetingModerationCodec.decodeStreamOperateForLocal(micMute, "u2")
        assertNotNull(decoded1)
        assertEquals("host1", decoded1!!.operatorUserId)
        assertEquals(false, decoded1.microphoneOnEntry)
        assertNull(decoded1.cameraOnEntry)
        assertNull(MeetingModerationCodec.decodeStreamOperateForLocal(micMute, "u3"))

        val camOff = MeetingModerationCodec.encodeStreamOperate("host1", listOf("u2"), cameraOnEntry = false)
        val decoded2 = MeetingModerationCodec.decodeStreamOperateForLocal(camOff, "u2")
        assertNotNull(decoded2)
        assertEquals(false, decoded2!!.cameraOnEntry)
        assertNull(decoded2.microphoneOnEntry)
        assertNull(MeetingModerationCodec.decodeStreamOperateForLocal(byteArrayOf(0xFF.toByte(), 0xFF.toByte()), "u2"))
    }

    @Test
    fun blankActionOwnerFallsBackPerLocale() {
        val req = AiMeetingMinutes.request(
            "https://ai.example.invalid/v1/chat/completions",
            "test-model",
            "opaque-key",
            listOf(MeetingCaptionEntry("s1", "u1", "A", "Finalize build verification", isFinal = true)),
        ).request()
        val content = """{"summary":"OK","key_points":[],"decisions":[],"action_items":[{"owner":"","task":"Ship release"}]}"""
        val payload = JSONObject().put("choices", JSONArray()
            .put(JSONObject().put("message", JSONObject().put("content", content))))
        fun parseFor(lang: AppLanguage) = AppLocale.withLanguageForTest(lang) {
            Response.Builder().request(req).protocol(Protocol.HTTP_1_1)
                .code(200).message("OK").body(payload.toString().toResponseBody()).build()
                .use(AiMeetingMinutes::parse)
        }
        assertEquals("未指定负责人", parseFor(AppLanguage.Chinese).actionItems.single().owner)
        assertEquals("Unassigned", parseFor(AppLanguage.English).actionItems.single().owner)
        assertEquals("Ship release", parseFor(AppLanguage.English).actionItems.single().task)
    }
}
