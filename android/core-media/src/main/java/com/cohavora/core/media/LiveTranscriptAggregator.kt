// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.ChatMessageUi
import com.cohavora.core.model.ChatMessageKind
import com.cohavora.core.model.CopilotActionItemUi
import com.cohavora.core.model.CopilotSummaryUi
import com.cohavora.core.model.MeetingCaptionEntry
import com.cohavora.core.network.SafeLogRedactor
import com.cohavora.kernel.KernelV1
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import org.json.JSONArray
import org.json.JSONObject

/**
 * LiveKit real-time caption stream and AI in-meeting minutes aggregator:
 * - Receives `lk.transcription` / `cohavora.caption` text streams or data packets (supports plain UTF-8 text and JSON single/batch segments);
 * - Deduplicates and updates incremental transcripts in place for the same `(speakerIdentity, segmentId)`, trimming the window to the latest 120 entries;
 * - Extracts key caption highlights and action items, and exports redacted Markdown meeting minutes with file rotation.
 */
class LiveTranscriptAggregator(
    private val maxEntries: Int = MAX_ENTRIES,
    private val maxRetainedMinutesFiles: Int = MAX_RETAINED_MINUTES_FILES,
) {
    private val items = ArrayList<MeetingCaptionEntry>()
    private var autoSegSeq: Long = 0L
    private var exportSeq: Long = 0L

    @Synchronized
    fun ingestTextStream(
        participantIdentity: String,
        streamId: String,
        utf8: ByteArray,
        speakerNameResolver: (String) -> String,
        isLocalSpeaker: Boolean = false,
        nowMs: Long = System.currentTimeMillis()
    ): Boolean = ingestRawPayload(
        participantIdentity = participantIdentity,
        defaultSegmentId = streamId,
        rawPayload = utf8.toString(Charsets.UTF_8),
        speakerNameResolver = speakerNameResolver,
        isLocalSpeaker = isLocalSpeaker,
        nowMs = nowMs
    )

    @Synchronized
    fun ingestPacket(
        participantIdentity: String,
        payload: ByteArray,
        speakerNameResolver: (String) -> String,
        isLocalSpeaker: Boolean = false,
        nowMs: Long = System.currentTimeMillis()
    ): Boolean = ingestRawPayload(
        participantIdentity = participantIdentity,
        defaultSegmentId = "",
        rawPayload = payload.toString(Charsets.UTF_8),
        speakerNameResolver = speakerNameResolver,
        isLocalSpeaker = isLocalSpeaker,
        nowMs = nowMs
    )

    @Synchronized
    fun entries(): List<MeetingCaptionEntry> = items.toList()

    @Synchronized
    fun ingestNativeSegment(
        speakerIdentity: String, segmentId: String, text: String, sourceText: String, language: String,
        timestampMs: Long, isFinal: Boolean, translated: Boolean, isLocalSpeaker: Boolean,
        speakerNameResolver: (String) -> String,
    ): Boolean = upsertEntry(
        segmentId.trim(), speakerIdentity.trim(), resolveSpeakerName(speakerIdentity, "", speakerNameResolver),
        if (translated) sourceText.ifBlank { text } else text,
        if (translated && sourceText.isNotBlank() && sourceText != text) text else "",
        language, isFinal, isLocalSpeaker, timestampMs.takeIf { it > 0 } ?: System.currentTimeMillis(),
    )

    @Synchronized
    fun clear() {
        items.clear()
        autoSegSeq = 0L
    }

    @Synchronized
    fun buildCopilotSummary(
        chatMessages: List<ChatMessageUi>,
        enabled: Boolean = true,
        captions: List<MeetingCaptionEntry> = items,
    ): CopilotSummaryUi? {
        if (!enabled) return null
        val publicText = chatMessages.filter { !it.isPrivate && it.kind == ChatMessageKind.Text }
        if (captions.isEmpty() && publicText.isEmpty()) return null
        return buildSharedSummary(captions, publicText)
    }

    private fun buildSharedSummary(captions: List<MeetingCaptionEntry>, chat: List<ChatMessageUi>): CopilotSummaryUi? {
        val lines = captions.takeLast(MAX_ENTRIES).asReversed().map {
            Triple(it.speakerName, it.text, if (it.isFinal) 2 else 1)
        } + chat.takeLast(MAX_ENTRIES).asReversed().map {
            Triple(SafeLogRedactor.redactText(it.senderName).trim(), SafeLogRedactor.redactText(it.content).trim(), 0)
        }
        val result = KernelV1.extractMeetingMinutes(
            lines.map { it.first.take(MAX_SEGMENT_CHARS) }.toTypedArray(),
            lines.map { it.second.take(MAX_SEGMENT_CHARS) }.toTypedArray(),
            lines.map { it.third }.toIntArray(),
        ) ?: return null
        var offset = 0
        fun section() = List(result[offset++]) { lines[result[offset++]] }
        fun format(speaker: String, text: String) = AppStrings.get(
            S.media_minutes_speaker_line,
            speaker.ifBlank { AppStrings.get(S.media_participant_fallback) },
            text
        )
        val points = section().map { format(it.first, it.second) }
        val decisions = section().map { format(it.first, it.second) }
        val tasks = section().map {
            CopilotActionItemUi(it.first.ifBlank { AppStrings.get(S.media_minutes_unassigned_owner) }, it.second)
        }
        if (points.isEmpty() && decisions.isEmpty() && tasks.isEmpty()) return null
        return CopilotSummaryUi(points, tasks, decisions)
    }

    @Synchronized
    fun buildRedactedMarkdown(
        meetingTitle: String,
        meetingCode: String,
        summary: CopilotSummaryUi?,
        chatMessages: List<ChatMessageUi>,
        generatedAtMs: Long = System.currentTimeMillis(),
        captions: List<MeetingCaptionEntry> = items,
    ): String {
        val timeText = SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).format(Date(generatedAtMs))
        val safeTitle = SafeLogRedactor.redactText(meetingTitle.ifBlank { AppStrings.get(S.media_meeting_default_title) })
        val safeCode = SafeLogRedactor.redactText(meetingCode.ifBlank { "-" })

        val sb = StringBuilder()
        sb.appendLine(AppStrings.get(S.media_minutes_md_title, safeTitle))
        sb.appendLine()
        sb.appendLine(AppStrings.get(S.media_minutes_md_meeting_code, safeCode))
        sb.appendLine(AppStrings.get(S.media_minutes_md_exported_at, timeText))
        sb.appendLine(
            AppStrings.get(
                if (summary?.isAiGenerated == true) S.media_minutes_md_source_ai else S.media_minutes_md_source_local
            )
        )
        sb.appendLine()
        if (!summary?.overview.isNullOrBlank()) {
            sb.appendLine(AppStrings.get(S.media_minutes_md_section_overview))
            sb.appendLine(SafeLogRedactor.redactText(summary!!.overview))
            sb.appendLine()
        }

        sb.appendLine(AppStrings.get(S.media_minutes_md_section_highlights))
        val highlights = summary?.highlights.orEmpty()
        if (highlights.isEmpty()) {
            sb.appendLine(AppStrings.get(S.media_minutes_md_empty_highlights))
        } else {
            highlights.forEach { item ->
                sb.appendLine("- ${SafeLogRedactor.redactText(item)}")
            }
        }
        sb.appendLine()

        if (!summary?.decisions.isNullOrEmpty()) {
            sb.appendLine(AppStrings.get(S.media_minutes_md_section_decisions))
            summary!!.decisions.forEach { sb.appendLine("- ${SafeLogRedactor.redactText(it)}") }
            sb.appendLine()
        }

        sb.appendLine(AppStrings.get(S.media_minutes_md_section_actions))
        val todos = summary?.actionItems.orEmpty()
        if (todos.isEmpty()) {
            sb.appendLine(AppStrings.get(S.media_minutes_md_empty_actions))
        } else {
            todos.forEach { todo ->
                val owner = SafeLogRedactor.redactText(todo.owner)
                val task = SafeLogRedactor.redactText(todo.task)
                sb.appendLine(AppStrings.get(S.media_minutes_md_action_line, owner, task))
            }
        }
        sb.appendLine()

        if (captions.isNotEmpty()) {
            val fmt = SimpleDateFormat("HH:mm:ss", Locale.US)
            sb.appendLine(AppStrings.get(S.media_minutes_md_section_captions, captions.size))
            captions.forEach { entry ->
                val ts = fmt.format(Date(if (entry.timestampMs > 0L) entry.timestampMs else generatedAtMs))
                val speaker = SafeLogRedactor.redactText(entry.speakerName)
                val body = SafeLogRedactor.redactText(entry.text)
                val suffix = if (entry.translatedText.isNotBlank()) {
                    " " + AppStrings.get(
                        S.media_minutes_md_translation_suffix,
                        SafeLogRedactor.redactText(entry.translatedText)
                    )
                } else {
                    ""
                }
                sb.appendLine(AppStrings.get(S.media_minutes_md_caption_line, ts, speaker, "$body$suffix"))
            }
            sb.appendLine()
        }

        val publicText = chatMessages.filter { !it.isPrivate && it.kind == ChatMessageKind.Text }
        if (publicText.isNotEmpty()) {
            sb.appendLine(AppStrings.get(S.media_minutes_md_section_chat, publicText.size))
            publicText.takeLast(30).forEach { msg ->
                val sender = SafeLogRedactor.redactText(msg.senderName)
                val time = SafeLogRedactor.redactText(msg.timeLabel)
                val content = SafeLogRedactor.redactText(msg.content)
                sb.appendLine(AppStrings.get(S.media_minutes_md_caption_line, time, sender, content))
            }
            sb.appendLine()
        }

        return SafeLogRedactor.redactText(sb.toString().trimEnd()) + "\n"
    }

    @Synchronized
    fun exportMinutesToDirectory(
        dir: File,
        meetingTitle: String,
        meetingCode: String,
        summary: CopilotSummaryUi?,
        chatMessages: List<ChatMessageUi>,
        generatedAtMs: Long = System.currentTimeMillis(),
        captions: List<MeetingCaptionEntry> = items,
    ): File {
        check(dir.isDirectory || dir.mkdirs())

        val stamp = SimpleDateFormat("yyyyMMdd-HHmmss-SSS", Locale.US).format(Date(generatedAtMs))
        var outFile = File(dir, "cohavora-minutes-$stamp.md")
        if (outFile.exists()) {
            outFile = File(dir, "cohavora-minutes-$stamp-${++exportSeq}.md")
        }
        val markdown = buildRedactedMarkdown(
            meetingTitle = meetingTitle,
            meetingCode = meetingCode,
            summary = summary,
            chatMessages = chatMessages,
            generatedAtMs = generatedAtMs,
            captions = captions,
        )
        val pending = File.createTempFile("cohavora-minutes-", ".tmp", dir)
        try {
            pending.writeText(markdown, Charsets.UTF_8)
            check(pending.renameTo(outFile))
        } finally {
            pending.delete()
        }
        dir.listFiles { f ->
            f != outFile && f.isFile && f.name.startsWith("cohavora-minutes-") && f.name.endsWith(".md")
        }?.sortedByDescending { it.lastModified() }
            ?.drop(maxOf(0, maxRetainedMinutesFiles - 1))?.forEach { it.delete() }
        return outFile
    }

    private fun ingestRawPayload(
        participantIdentity: String,
        defaultSegmentId: String,
        rawPayload: String,
        speakerNameResolver: (String) -> String,
        isLocalSpeaker: Boolean,
        nowMs: Long
    ): Boolean {
        if (rawPayload.length > 65536) return false
        val trimmed = rawPayload.trim()
        if (trimmed.isEmpty()) return false

        if (trimmed.startsWith("{")) {
            val obj = runCatching { JSONObject(trimmed) }.getOrNull()
            if (obj != null) {
                return ingestJsonObject(
                    obj = obj,
                    fallbackSpeakerId = participantIdentity,
                    defaultSegmentId = defaultSegmentId,
                    speakerNameResolver = speakerNameResolver,
                    fallbackIsLocal = isLocalSpeaker,
                    nowMs = nowMs
                )
            }
        } else if (trimmed.startsWith("[")) {
            val arr = runCatching { JSONArray(trimmed) }.getOrNull()
            if (arr != null) {
                var changed = false
                for (i in 0 until arr.length()) {
                    val segObj = arr.optJSONObject(i) ?: continue
                    if (ingestJsonObject(segObj, participantIdentity, defaultSegmentId, speakerNameResolver, isLocalSpeaker, nowMs)) {
                        changed = true
                    }
                }
                return changed
            }
        }

        val segId = defaultSegmentId.ifBlank { "seg-${++autoSegSeq}" }
        return upsertEntry(
            segmentId = segId,
            speakerIdentity = participantIdentity.trim(),
            speakerName = resolveSpeakerName(participantIdentity, "", speakerNameResolver),
            rawText = trimmed,
            rawTranslated = "",
            language = "",
            isFinal = true,
            isLocalSpeaker = isLocalSpeaker,
            timestampMs = nowMs
        )
    }

    private fun ingestJsonObject(
        obj: JSONObject,
        fallbackSpeakerId: String,
        defaultSegmentId: String,
        speakerNameResolver: (String) -> String,
        fallbackIsLocal: Boolean,
        nowMs: Long
    ): Boolean {
        val segments = obj.optJSONArray("segments")
        if (segments != null && segments.length() > 0) {
            val outerSpeakerId = obj.optString("transcribedParticipantIdentity")
                .ifBlank { obj.optString("speakerIdentity") }
                .ifBlank { obj.optString("participant") }
                .ifBlank { fallbackSpeakerId }
            val outerSpeakerName = obj.optString("speakerName").ifBlank { obj.optString("speaker") }
            var changed = false
            for (i in 0 until segments.length()) {
                val seg = segments.optJSONObject(i) ?: continue
                if (ingestSingleSegmentJson(seg, outerSpeakerId, outerSpeakerName, defaultSegmentId, speakerNameResolver, fallbackIsLocal, nowMs)) {
                    changed = true
                }
            }
            return changed
        }
        return ingestSingleSegmentJson(
            obj = obj,
            fallbackSpeakerId = fallbackSpeakerId,
            fallbackSpeakerName = "",
            defaultSegmentId = defaultSegmentId,
            speakerNameResolver = speakerNameResolver,
            fallbackIsLocal = fallbackIsLocal,
            nowMs = nowMs
        )
    }

    private fun ingestSingleSegmentJson(
        obj: JSONObject,
        fallbackSpeakerId: String,
        fallbackSpeakerName: String,
        defaultSegmentId: String,
        speakerNameResolver: (String) -> String,
        fallbackIsLocal: Boolean,
        nowMs: Long
    ): Boolean {
        val rawText = obj.optString("text").ifBlank { obj.optString("transcript") }
        val rawTranslated = obj.optString("translatedText")
            .ifBlank { obj.optString("translation") }
            .ifBlank { obj.optString("translated_text") }
        val speakerIdentity = obj.optString("speakerIdentity")
            .ifBlank { obj.optString("transcribedParticipantIdentity") }
            .ifBlank { obj.optString("participant") }
            .ifBlank { fallbackSpeakerId }
            .trim()
        val rawSpeakerName = obj.optString("speakerName")
            .ifBlank { obj.optString("speaker") }
            .ifBlank { fallbackSpeakerName }
        val segId = obj.optString("segmentId")
            .ifBlank { obj.optString("id") }
            .ifBlank { defaultSegmentId }
            .ifBlank { "seg-${++autoSegSeq}" }
        val lang = obj.optString("language").trim()
        val isFinal = obj.optBoolean("isFinal", obj.optBoolean("final", true))
        val isLocal = obj.optBoolean("isLocalSpeaker", fallbackIsLocal)
        val ts = obj.optLong("timestampMs", 0L).takeIf { it > 0L } ?: nowMs

        return upsertEntry(
            segmentId = segId,
            speakerIdentity = speakerIdentity,
            speakerName = resolveSpeakerName(speakerIdentity, rawSpeakerName, speakerNameResolver),
            rawText = rawText,
            rawTranslated = rawTranslated,
            language = lang,
            isFinal = isFinal,
            isLocalSpeaker = isLocal,
            timestampMs = ts
        )
    }

    private fun resolveSpeakerName(
        speakerIdentity: String,
        explicitName: String,
        speakerNameResolver: (String) -> String
    ): String {
        val cleanedExplicit = SafeLogRedactor.redactText(explicitName).trim()
        if (cleanedExplicit.isNotEmpty()) return cleanedExplicit
        if (speakerIdentity.isNotBlank()) {
            val resolved = SafeLogRedactor.redactText(speakerNameResolver(speakerIdentity)).trim()
            if (resolved.isNotEmpty()) return resolved
            return SafeLogRedactor.redactText(speakerIdentity).trim()
        }
        return AppStrings.get(S.media_participant_fallback)
    }

    private fun upsertEntry(
        segmentId: String,
        speakerIdentity: String,
        speakerName: String,
        rawText: String,
        rawTranslated: String,
        language: String,
        isFinal: Boolean,
        isLocalSpeaker: Boolean,
        timestampMs: Long
    ): Boolean {
        val cleanText = SafeLogRedactor.redactText(rawText).trim().take(MAX_SEGMENT_CHARS)
        if (cleanText.isEmpty()) return false
        val cleanTranslated = SafeLogRedactor.redactText(rawTranslated).trim().take(MAX_SEGMENT_CHARS)

        val nextEntry = MeetingCaptionEntry(
            segmentId = segmentId,
            speakerIdentity = speakerIdentity,
            speakerName = speakerName,
            text = cleanText,
            translatedText = cleanTranslated,
            language = language,
            isFinal = isFinal,
            isLocalSpeaker = isLocalSpeaker,
            timestampMs = timestampMs
        )

        var existingIdx = -1
        if (segmentId.isNotEmpty()) {
            for (idx in items.lastIndex downTo 0) {
                val cur = items[idx]
                if (cur.segmentId == segmentId && cur.speakerIdentity == speakerIdentity) {
                    existingIdx = idx
                    break
                }
            }
        }
        if (existingIdx >= 0) {
            val previous = items[existingIdx]
            if (previous.isFinal && !isFinal) return false
            val updated = nextEntry.copy(timestampMs = previous.timestampMs)
            if (previous == updated) return false
            items[existingIdx] = updated
        } else {
            items.add(nextEntry)
            while (items.size > maxEntries) {
                items.removeAt(0)
            }
        }
        return true
    }

    companion object {
        const val MAX_ENTRIES = 120
        const val MAX_RETAINED_MINUTES_FILES = 10
        private const val MAX_SEGMENT_CHARS = 4096

        val CAPTION_TOPICS = setOf("lk.transcription", "cohavora.caption", "om.transcription")
    }
}
