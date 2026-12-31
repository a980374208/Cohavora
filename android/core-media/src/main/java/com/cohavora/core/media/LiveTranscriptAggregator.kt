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
import com.cohavora.kernel.ProtocolNative
import com.cohavora.kernel.runCatchingLogged
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.UUID
import org.json.JSONArray

/**
 * LiveKit real-time caption stream and AI in-meeting minutes aggregator:
 * - Receives `lk.transcription` / `cohavora.caption` text streams or data packets (supports plain UTF-8 text and JSON single/batch segments);
 * - Deduplicates and updates incremental transcripts in place for the same `(speakerIdentity, segmentId)`, trimming the window to the latest 120 entries;
 * - Extracts key caption highlights and action items, and exports redacted Markdown meeting minutes with file rotation.
 */
class LiveTranscriptAggregator(
    private val maxEntries: Int = MAX_ENTRIES,
    private val maxRetainedMinutesFiles: Int = MAX_RETAINED_MINUTES_FILES,
) : AutoCloseable {
    private data class RedactedChatCacheEntry(
        val rawSender: String,
        val rawContent: String,
        val safeSender: String,
        val safeContent: String,
    )

    private var nativeHandle: Long = ProtocolNative.transcriptCreate(maxEntries)
    // Core merges by (speaker identity, segment ID). Scope the in-memory key
    // only, keeping the public ID and outgoing caption packets unchanged.
    private val instanceSeparator = "/${UUID.randomUUID()}/"

    internal fun segmentKey(segmentId: String, speakerSid: String?): String =
        if (speakerSid == null || segmentId.isBlank()) segmentId
        else segmentId.trim() + instanceSeparator + speakerSid

    private var exportSeq: Long = 0L
    private var cachedEntries: List<MeetingCaptionEntry> = emptyList()
    private var cacheDirty: Boolean = true
    private val redactedChatCache = LinkedHashMap<String, RedactedChatCacheEntry>()

    @Synchronized
    override fun close() {
        if (nativeHandle != 0L) {
            ProtocolNative.transcriptDestroy(nativeHandle)
            nativeHandle = 0L
        }
        cachedEntries = emptyList()
        cacheDirty = true
        redactedChatCache.clear()
    }

    protected fun finalize() {
        close()
    }

    @Synchronized
    fun ingestTextStream(
        participantIdentity: String,
        streamId: String,
        utf8: ByteArray,
        speakerNameResolver: (String) -> String,
        isLocalSpeaker: Boolean = false,
        nowMs: Long = System.currentTimeMillis()
    ): Boolean {
        if (nativeHandle == 0L || utf8.isEmpty()) return false
        val changed = ProtocolNative.transcriptIngestRaw(
            nativeHandle,
            participantIdentity,
            streamId,
            utf8,
            isLocalSpeaker,
            nowMs,
            resolveFallbackName(participantIdentity, speakerNameResolver)
        )
        if (changed) cacheDirty = true
        return changed
    }

    @Synchronized
    fun ingestPacket(
        participantIdentity: String,
        payload: ByteArray,
        speakerNameResolver: (String) -> String,
        isLocalSpeaker: Boolean = false,
        nowMs: Long = System.currentTimeMillis()
    ): Boolean {
        if (nativeHandle == 0L || payload.isEmpty()) return false
        val changed = ProtocolNative.transcriptIngestRaw(
            nativeHandle,
            participantIdentity,
            "",
            payload,
            isLocalSpeaker,
            nowMs,
            resolveFallbackName(participantIdentity, speakerNameResolver)
        )
        if (changed) cacheDirty = true
        return changed
    }

    @Synchronized
    fun entries(): List<MeetingCaptionEntry> {
        val handle = nativeHandle
        if (handle == 0L) return emptyList()
        if (!cacheDirty) return cachedEntries
        val raw = ProtocolNative.transcriptEntriesJson(handle)
        val arr = runCatchingLogged(TAG, "parse_entries_json") { JSONArray(raw) }.getOrNull() ?: return emptyList()
        val out = ArrayList<MeetingCaptionEntry>(arr.length())
        for (i in 0 until arr.length()) {
            val obj = arr.optJSONObject(i) ?: continue
            val speakerId = obj.optString("speakerIdentity", "")
            val rawName = obj.optString("speakerName", "")
            val displayName = if (rawName == "Participant" && speakerId.isBlank()) {
                AppStrings.get(S.media_participant_fallback)
            } else {
                rawName
            }
            out.add(
                MeetingCaptionEntry(
                    segmentId = obj.optString("segmentId", "").substringBefore(instanceSeparator),
                    speakerIdentity = speakerId,
                    speakerName = displayName,
                    text = obj.optString("text", ""),
                    translatedText = obj.optString("translatedText", ""),
                    language = obj.optString("language", ""),
                    isFinal = obj.optBoolean("isFinal", true),
                    isLocalSpeaker = obj.optBoolean("isLocalSpeaker", false),
                    timestampMs = obj.optLong("timestampMs", 0L),
                )
            )
        }
        cachedEntries = out
        cacheDirty = false
        return out
    }

    @Synchronized
    fun ingestNativeSegment(
        speakerIdentity: String, segmentId: String, text: String, sourceText: String, language: String,
        timestampMs: Long, isFinal: Boolean, translated: Boolean, isLocalSpeaker: Boolean,
        speakerNameResolver: (String) -> String,
    ): Boolean {
        if (nativeHandle == 0L) return false
        val changed = ProtocolNative.transcriptIngestNative(
            nativeHandle,
            speakerIdentity,
            segmentId,
            text,
            sourceText,
            "",
            language,
            "",
            timestampMs.takeIf { it > 0L } ?: System.currentTimeMillis(),
            0L,
            isFinal,
            translated,
            isLocalSpeaker,
            false,
            resolveFallbackName(speakerIdentity, speakerNameResolver)
        )
        if (changed) cacheDirty = true
        return changed
    }

    @Synchronized
    fun clear() {
        if (nativeHandle != 0L) {
            ProtocolNative.transcriptClear(nativeHandle)
        }
        cachedEntries = emptyList()
        cacheDirty = true
        redactedChatCache.clear()
    }

    @Synchronized
    fun buildCopilotSummary(
        chatMessages: List<ChatMessageUi>,
        enabled: Boolean = true,
        captions: List<MeetingCaptionEntry> = entries(),
    ): CopilotSummaryUi? {
        if (!enabled) return null
        val publicText = chatMessages.filter { !it.isPrivate && it.kind == ChatMessageKind.Text }
        if (captions.isEmpty() && publicText.isEmpty()) return null
        return buildSharedSummary(captions, publicText)
    }

    private fun redactChatForSummary(msg: ChatMessageUi): Pair<String, String> {
        val messageId = msg.id
        if (messageId.isNotBlank()) {
            val cached = redactedChatCache[messageId]
            if (cached != null && cached.rawSender == msg.senderName && cached.rawContent == msg.content) {
                return cached.safeSender to cached.safeContent
            }
        }
        val safeSender = SafeLogRedactor.redactText(msg.senderName).trim()
        val safeContent = SafeLogRedactor.redactText(msg.content).trim()
        if (messageId.isNotBlank()) {
            if (redactedChatCache.size >= MAX_REDACTED_CHAT_CACHE) {
                val eldestKey = redactedChatCache.keys.firstOrNull()
                if (eldestKey != null) redactedChatCache.remove(eldestKey)
            }
            redactedChatCache[messageId] = RedactedChatCacheEntry(
                rawSender = msg.senderName,
                rawContent = msg.content,
                safeSender = safeSender,
                safeContent = safeContent,
            )
        }
        return safeSender to safeContent
    }

    private fun buildSharedSummary(captions: List<MeetingCaptionEntry>, chat: List<ChatMessageUi>): CopilotSummaryUi? {
        val lines = captions.takeLast(MAX_ENTRIES).asReversed().map {
            Triple(it.speakerName, it.text, if (it.isFinal) 2 else 1)
        } + chat.takeLast(MAX_ENTRIES).asReversed().map {
            val (safeSender, safeContent) = redactChatForSummary(it)
            Triple(safeSender, safeContent, 0)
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
        captions: List<MeetingCaptionEntry> = entries(),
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
        captions: List<MeetingCaptionEntry> = entries(),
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

    private fun resolveFallbackName(
        speakerIdentity: String,
        speakerNameResolver: (String) -> String
    ): String {
        val cleanId = speakerIdentity.trim()
        if (cleanId.isEmpty()) return ""
        return speakerNameResolver(cleanId).trim()
    }

    companion object {
        private const val TAG = "LiveTranscriptAggregator"
        const val MAX_ENTRIES = 120
        const val MAX_RETAINED_MINUTES_FILES = 10
        private const val MAX_SEGMENT_CHARS = 4096
        private const val MAX_REDACTED_CHAT_CACHE = 256

        val CAPTION_TOPICS = setOf("lk.transcription", "cohavora.caption", "om.transcription")
    }
}
