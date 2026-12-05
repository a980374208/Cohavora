// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.ChatMessageUi
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class LiveTranscriptAggregatorTest {

    @Rule
    @JvmField
    val tempFolder = TemporaryFolder()

    @Test
    fun structuredCaptionsKeepSpeakerTranslationAndFinalState() {
        val captions = LiveTranscriptAggregator()
        fun ingest(speaker: String, text: String, final: Boolean, now: Long) =
            captions.ingestNativeSegment(speaker, "same-segment", text, "已经确认", "en", now,
                final, translated = true, isLocalSpeaker = false, speakerNameResolver = { it })
        assertTrue(ingest("u1", "confirm", false, 10L))
        assertTrue(ingest("u2", "confirmed", true, 20L))
        assertTrue(ingest("u1", "already confirmed", true, 30L))
        assertFalse(ingest("u1", "late interim", false, 40L))
        assertEquals(listOf("u1", "u2"), captions.entries().map { it.speakerIdentity })
        assertEquals(10L, captions.entries().first().timestampMs)
        assertEquals("已经确认", captions.entries().first().text)
        assertEquals("already confirmed", captions.entries().first().translatedText)
    }

    @Test
    fun ingestTextStreamUpsertsSegmentsAndRedactsSecrets() {
        val aggregator = LiveTranscriptAggregator()
        val resolver: (String) -> String = { id ->
            when (id) {
                "u1" -> "林晨"
                "u2" -> "周明"
                else -> id
            }
        }

        // 1. Receive non-final incremental transcript
        assertTrue(
            aggregator.ingestTextStream(
                participantIdentity = "u2",
                streamId = "seg-1",
                utf8 = """{"segmentId":"seg-1","text":"正在排查","isFinal":false}""".toByteArray(),
                speakerNameResolver = resolver,
                nowMs = 1000L
            )
        )
        assertEquals(1, aggregator.entries().size)
        assertFalse(aggregator.entries()[0].isFinal)
        assertEquals("周明", aggregator.entries()[0].speakerName)

        // 2. Final transcript with matching segmentId + speakerIdentity replaces the previous entry and redacts sensitive token/URL
        assertTrue(
            aggregator.ingestTextStream(
                participantIdentity = "u2",
                streamId = "seg-1",
                utf8 = """{"segmentId":"seg-1","text":"请访问 https://lk.example.com/room?token=secret999 携带 eyJhbGci.eyJzdWIi.c2lnbg 确认接口","translatedText":"Please verify API","isFinal":true}""".toByteArray(),
                speakerNameResolver = resolver,
                nowMs = 2000L
            )
        )
        assertEquals(1, aggregator.entries().size)
        val updated = aggregator.entries()[0]
        assertTrue(updated.isFinal)
        assertFalse(updated.text.contains("secret999"))
        assertFalse(updated.text.contains("eyJhbGci"))
        assertTrue(updated.text.contains("<redacted>"))
        assertTrue(updated.text.contains("<jwt-redacted>"))
        assertEquals("Please verify API", updated.translatedText)

        // 3. Standard plain UTF-8 text stream is appended as a standalone entry
        assertTrue(
            aggregator.ingestTextStream(
                participantIdentity = "u1",
                streamId = "seg-2",
                utf8 = "待办：我今天下午完成远控信令联调".toByteArray(),
                speakerNameResolver = resolver,
                isLocalSpeaker = true,
                nowMs = 3000L
            )
        )
        assertEquals(2, aggregator.entries().size)
        assertTrue(aggregator.entries()[1].isLocalSpeaker)
        assertEquals("林晨", aggregator.entries()[1].speakerName)
    }

    @Test
    fun buildSummaryExtractsActionsAndExportsRedactedMarkdownWithRotation() {
        val aggregator = LiveTranscriptAggregator(maxRetainedMinutesFiles = 2)
        val resolver: (String) -> String = { if (it == "u2") "周明" else "林晨" }

        aggregator.ingestPacket(
            participantIdentity = "u2",
            payload = """{"segments":[{"id":"s1","text":"硬编帧率已经稳定在 30fps","isFinal":true},{"id":"s2","text":"需要林晨明天提交 Android 构建测试报告","isFinal":true}]}""".toByteArray(),
            speakerNameResolver = resolver,
            nowMs = 10_000L
        )
        val chats = listOf(
            ChatMessageUi("c1", "周明", "10:02", "Authorization: Bearer super_secret_token TODO 跟进弱网重连", false),
            ChatMessageUi("c2", "周明", "10:02", "待办 PRIVATE_CHAT_SENTINEL", false, isPrivate = true),
        )

        assertNull(aggregator.buildCopilotSummary(chats, enabled = false))
        val summary = aggregator.buildCopilotSummary(chats, enabled = true)
        assertNotNull(summary)
        assertTrue(summary!!.highlights.isNotEmpty())
        assertTrue(summary.actionItems.any { it.owner == "周明" && it.task.contains("提交 Android 构建测试报告") })
        assertTrue(summary.actionItems.none { it.task.contains("super_secret_token") })

        val dir = tempFolder.newFolder("minutes")
        AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            val f1 = aggregator.exportMinutesToDirectory(dir, "架构评审", "842 910", summary, chats, 10_000L)
            f1.setLastModified(10_000L)
            val f2 = aggregator.exportMinutesToDirectory(dir, "架构评审", "842 910", summary, chats, 20_000L)
            f2.setLastModified(20_000L)
            val f3 = aggregator.exportMinutesToDirectory(dir, "架构评审", "842 910", summary, chats, 30_000L)
            f3.setLastModified(30_000L)

            val remaining = dir.listFiles { f -> f.isFile && f.name.endsWith(".md") }?.toList().orEmpty()
            assertEquals(2, remaining.size)
            assertFalse(f1.exists())

            val md = f3.readText(Charsets.UTF_8)
            assertTrue(md.contains("# 架构评审 - 会议纪要"))
            assertTrue(md.contains("- 来源：本地提炼"))
            assertTrue(md.contains("## 行动项待办"))
            assertTrue(md.contains("## 实时字幕实录"))
            assertFalse(md.contains("super_secret_token"))
            assertFalse(md.contains("PRIVATE_CHAT_SENTINEL"))
        }
        AppLocale.withLanguageForTest(AppLanguage.English) {
            val fEn = aggregator.exportMinutesToDirectory(dir, "架构评审", "842 910", summary, chats, 40_000L)
            fEn.setLastModified(40_000L)
            val mdEn = fEn.readText(Charsets.UTF_8)
            assertTrue(mdEn.contains("# 架构评审 - Meeting Minutes"))
            assertTrue(mdEn.contains("- Source: Local summary"))
            assertTrue(mdEn.contains("## Action Items"))
            assertTrue(mdEn.contains("## Live Captions"))
            assertFalse(mdEn.contains("super_secret_token"))
            assertFalse(mdEn.contains("PRIVATE_CHAT_SENTINEL"))
        }
    }

    @Test
    fun windowCapsAtConfiguredMaxEntries() {
        val aggregator = LiveTranscriptAggregator(maxEntries = 120)
        repeat(130) { idx ->
            val n = idx + 1
            aggregator.ingestTextStream(
                participantIdentity = "u2",
                streamId = "s$n",
                utf8 = "第 $n 条字幕内容".toByteArray(),
                speakerNameResolver = { "周明" },
                nowMs = n * 1000L
            )
        }
        val list = aggregator.entries()
        assertEquals(120, list.size)
        assertEquals("s11", list.first().segmentId)
        assertEquals("s130", list.last().segmentId)
    }
}
