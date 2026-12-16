// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.content.Context
import android.os.Build
import com.cohavora.core.model.AppSettingsState
import com.cohavora.core.model.MeetingLiveTickerUi
import com.cohavora.core.model.MeetingQosMetrics
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.core.model.ScreenShareSessionState
import com.cohavora.core.model.VideoRendererMetrics
import com.cohavora.core.network.SafeLogRedactor
import com.cohavora.kernel.CohavoraLog
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone
import org.json.JSONArray
import org.json.JSONObject

data class DiagnosticEvent(
    val timestampMs: Long,
    val category: String,
    val level: String,
    val message: String,
    val meeting: MeetingDiagnosticFact? = null
)

enum class MeetingDiagnosticEvent(val wireName: String, val operation: String) {
    ConnectStarted("room.connect.started", "connect"),
    ConnectTerminal("room.connect.terminal", "connect"),
    StartupTerminal("startup.terminal", "startup"),
    ReconnectStarted("reconnect.episode.started", "reconnect"),
    ReconnectTerminal("reconnect.episode.terminal", "reconnect"),
    ShareStarted("screen_share.startup.started", "share"),
    ShareTerminal("screen_share.startup.terminal", "share"),
    LeaveRequested("meeting.leave.requested", "leave"),
    SessionStopped("session.stopped", "leave")
}

enum class MeetingDiagnosticStage(val wireName: String) {
    StartingRoom("starting_room"), ConnectingRoom("connecting_room"),
    StartingMedia("starting_media"), StartingShareCapture("starting_share_capture"),
    InMeeting("in_meeting"), Reconnecting("reconnecting"), Leaving("leaving")
}

enum class MeetingDiagnosticOutcome(val wireName: String) {
    Success("success"), Degraded("degraded_success"), Failure("failure"),
    Timeout("timeout"), Cancelled("cancelled")
}

enum class MeetingDiagnosticError(val wireName: String) {
    MissingCredentials("missing_credentials"), RuntimeUnavailable("runtime_unavailable"),
    CreateRoomFailed("create_room_failed"), EncryptionSetupFailed("encryption_setup_failed"),
    ConnectFailed("signal_connect_failed"), LocalMediaFailed("local_media_failed"),
    InvalidState("invalid_state"), MediaPublishFailed("media_publish_failed"),
    CaptureStartFailed("capture_start_failed"), FirstFrameTimeout("first_frame_timeout"),
    OperationTimeout("operation_timeout"), Disconnected("disconnected")
}

data class MeetingDiagnosticFact(
    val event: MeetingDiagnosticEvent,
    val sessionGeneration: Long,
    val operationRevision: Long,
    val stage: MeetingDiagnosticStage,
    val outcome: MeetingDiagnosticOutcome? = null,
    val error: MeetingDiagnosticError? = null,
    val roomGeneration: Long = 0L
)

/**
 * Thread-safe bounded ring buffer for runtime diagnostic events: enforces redaction before enqueuing.
 */
class DiagnosticEventBuffer(private val maxEvents: Int = 200) {
    private val events = ArrayDeque<DiagnosticEvent>(maxEvents)

    @Synchronized
    fun record(
        category: String,
        level: String,
        message: String,
        timestampMs: Long = System.currentTimeMillis(),
        meeting: MeetingDiagnosticFact? = null
    ) {
        if (maxEvents <= 0) return
        if (events.size >= maxEvents) {
            events.removeFirst()
        }
        events.addLast(
            DiagnosticEvent(
                timestampMs = timestampMs,
                category = SafeLogRedactor.redactText(category.trim().ifBlank { "General" }),
                level = SafeLogRedactor.redactText(level.trim().ifBlank { "INFO" }),
                message = SafeLogRedactor.redactText(message),
                meeting = meeting
            )
        )
    }

    @Synchronized
    fun snapshot(limit: Int = maxEvents): List<DiagnosticEvent> {
        if (limit <= 0 || events.isEmpty()) return emptyList()
        val takeCount = minOf(limit, events.size)
        return events.toList().takeLast(takeCount)
    }

    @Synchronized
    fun formatLines(limit: Int = 20): List<String> {
        val fmt = SimpleDateFormat("HH:mm:ss", Locale.US)
        return snapshot(limit).asReversed().map { ev ->
            val timeStr = fmt.format(Date(ev.timestampMs))
            "[$timeStr][${ev.level}/${ev.category}] ${ev.message}"
        }
    }

    @Synchronized
    fun clear() {
        events.clear()
    }
}

object DiagnosticEventRingBuffer {
    private val defaultBuffer = DiagnosticEventBuffer(maxEvents = 200)

    fun record(
        category: String,
        level: String,
        message: String,
        timestampMs: Long = System.currentTimeMillis()
    ) = defaultBuffer.record(category, level, message, timestampMs)

    fun recordMeeting(fact: MeetingDiagnosticFact) = defaultBuffer.record(
        category = "Room",
        level = if (fact.error != null) "WARN" else "INFO",
        message = fact.event.wireName,
        meeting = fact
    )

    fun snapshot(limit: Int = 200): List<DiagnosticEvent> = defaultBuffer.snapshot(limit)

    fun formatLines(limit: Int = 20): List<String> = defaultBuffer.formatLines(limit)

    fun clear() = defaultBuffer.clear()
}

/**
 * Redacted diagnostic report builder and cache exporter: never includes token, sharedKey, password, or raw URL query strings.
 */
object AndroidDiagnosticsExporter {
    @JvmInline
    value class RedactedReport internal constructor(val text: String)

    private fun terminalOperations(events: List<DiagnosticEvent>): List<DiagnosticEvent> {
        val facts = events.filter { it.meeting != null }
        val generation = facts.maxOfOrNull { requireNotNull(it.meeting).sessionGeneration }
        return facts.asReversed()
            .filter { it.meeting?.sessionGeneration == generation && it.meeting?.outcome != null }
            .distinctBy { it.meeting?.event?.operation }
            .asReversed()
    }

    private fun operationId(fact: MeetingDiagnosticFact) =
        "${fact.event.operation}.${fact.sessionGeneration}.${fact.operationRevision}"

    private fun JSONObject.putOperation(event: DiagnosticEvent, fact: MeetingDiagnosticFact) = apply {
        put("schema_version", 1)
        put("occurred_at_utc_ms", event.timestampMs)
        put("event_name", fact.event.wireName)
        put("session_generation", fact.sessionGeneration)
        put("operation_id", operationId(fact))
        put("stage", fact.stage.wireName)
        fact.outcome?.let { put("outcome", it.wireName) }
        fact.error?.let { put("error_code", it.wireName) }
        if (fact.roomGeneration > 0L) put("room_generation", fact.roomGeneration)
    }

    fun buildRedactedJsonReport(
        appVersion: String,
        abiInfo: String,
        kernelLoaded: Boolean,
        e2eeAvailable: Boolean,
        encoderPreference: String,
        settings: AppSettingsState,
        roomState: MeetingRoomUiState,
        shareState: ScreenShareSessionState,
        events: List<DiagnosticEvent> = DiagnosticEventRingBuffer.snapshot(80),
        deviceInfo: String = "${Build.MANUFACTURER} ${Build.MODEL} / Android ${Build.VERSION.RELEASE}",
        generatedAtMs: Long = System.currentTimeMillis(),
        crashEvidence: List<CrashEvidenceRecord> = CrashEvidenceStore.snapshot(),
        liveTicker: MeetingLiveTickerUi? = null,
        rendererMetrics: VideoRendererMetrics = roomState.rendererMetrics,
        frameTraceSnapshotJson: String? = null
    ): RedactedReport {
        val root = JSONObject()
        root.put("schemaVersion", 1)
        root.put("generatedAtMs", generatedAtMs)
        root.put("appVersion", SafeLogRedactor.redactText(appVersion))
        root.put("device", SafeLogRedactor.redactText(deviceInfo))

        root.put(
            "kernel",
            JSONObject().apply {
                put("loaded", kernelLoaded)
                put("abiTag", SafeLogRedactor.redactText(abiInfo))
                put("e2eeAvailable", e2eeAvailable)
                put("encoderPreference", SafeLogRedactor.redactText(encoderPreference))
            }
        )

        root.put(
            "settings",
            JSONObject().apply {
                put("appearance", settings.appearanceMode.key)
                put("autoMicOnJoin", settings.autoMicOnJoin)
                put("autoCamOnJoin", settings.autoCamOnJoin)
                put("preferFrontCamera", settings.preferFrontCamera)
                put("camMirror", settings.camMirror)
                put("codecPreference", settings.codecPreference.name)
                put("audioRoute", settings.audioRoute.name)
                put("e2eeDefault", settings.e2eeDefault)
                put("sharePrivacyShield", settings.sharePrivacyShield)
                put("shareQualityMode", settings.shareQualityMode.name)
            }
        )

        root.put(
            "meeting",
            JSONObject().apply {
                put("meetingId", roomState.meetingId.takeIf { it.isNotEmpty() }?.let(CohavoraLog::ref).orEmpty())
                put("startupPhase", roomState.startupPhase.name)
                put("startupOutcome", roomState.startupOutcome.name)
                put("audioStartupState", roomState.audioStartupState.name)
                put("videoStartupState", roomState.videoStartupState.name)
                put("startupCommitted", roomState.startupCommitted)
                put("operationalReady", roomState.operationalReady)
                put("connectionState", roomState.connectionState.name)
                put("elapsedSeconds", liveTicker?.elapsedSeconds ?: roomState.elapsedSeconds)
                put("participantCount", roomState.participants.size)
                put("micEnabled", roomState.micEnabled)
                put("camEnabled", roomState.camEnabled)
                put("frontCamera", roomState.frontCamera)
                put("e2eeEnabled", roomState.e2eeEnabled)
                put("audioRoute", roomState.audioRoute.name)
                put(
                    "activeAudioDeviceLabel",
                    SafeLogRedactor.redactText(roomState.activeAudioDeviceLabel.ifBlank { roomState.audioRoute.label })
                )
            }
        )

        val q = liveTicker?.qosMetrics ?: roomState.qosMetrics
        root.put(
            "qos",
            JSONObject().apply {
                put("available", q.available)
                put("qualityTier", q.qualityTier.name)
                put("rttMs", q.rttMs)
                put("jitterMs", q.jitterMs)
                put("packetLossPercent", q.packetLossPercent)
                put("uplinkKbps", q.uplinkKbps)
                put("downlinkKbps", q.downlinkKbps)
                put("availableOutgoingKbps", q.availableOutgoingKbps)
                put("videoSendResolution", SafeLogRedactor.redactText(q.videoSendResolution))
                put("videoSendFps", q.videoSendFps)
                put("videoSendCodec", SafeLogRedactor.redactText(q.videoSendCodec))
                put("videoEncoderImpl", SafeLogRedactor.redactText(q.videoEncoderImpl))
                put("hardwareEncoder", q.hardwareEncoder)
                put("videoRecvResolution", SafeLogRedactor.redactText(q.videoRecvResolution))
                put("videoRecvFps", q.videoRecvFps)
                put("videoRecvCodec", SafeLogRedactor.redactText(q.videoRecvCodec))
                put("videoDecoderImpl", SafeLogRedactor.redactText(q.videoDecoderImpl))
                put("hardwareDecoder", q.hardwareDecoder)
                put("videoFreezeCount", q.videoFreezeCount)
                put("videoDroppedFrames", q.videoDroppedFrames)
                put("qualityLimitationReason", SafeLogRedactor.redactText(q.qualityLimitationReason))
                put("audioCodec", SafeLogRedactor.redactText(q.audioCodec))
                put("audioJitterBufferMs", q.audioJitterBufferMs)
                put("audioConcealmentPercent", q.audioConcealmentPercent)
                put("audioConcealedSamples", q.audioConcealedSamples)
                put("audioTotalSamples", q.audioTotalSamples)
                put("transportProtocol", SafeLogRedactor.redactText(q.transportProtocol))
                put("peerConnectionCount", q.peerConnectionCount)
                put("windowReady", q.windowReady)
                put("statsCachedReport", q.statsCachedReport)
                if (q.audioPlayoutMs.isFinite() && q.audioPlayoutMs >= 0.0) {
                    put("audioPlayoutMs", q.audioPlayoutMs)
                }
                q.audioPlayoutStage?.let { stage ->
                    put("audioPlayoutStage", JSONObject().apply {
                        if (stage.ms.isFinite() && stage.ms >= 0.0) put("value", stage.ms)
                        put("availability", SafeLogRedactor.redactText(stage.availability))
                        put("reason", SafeLogRedactor.redactText(stage.reason))
                        stage.sampleCount?.let { put("sampleCount", it) }
                    })
                }
                put("pipelineLatency", JSONArray().apply {
                    for (row in q.pipelineLatency) {
                        put(JSONObject().apply {
                            if (row.trackIndex > 0L) {
                                put("trackIndex", row.trackIndex)
                            } else if (row.trackRef.isNotBlank()) {
                                put("trackRef", row.trackRef)
                            } else if (row.trackSid.isNotBlank()) {
                                put("trackRef", CohavoraLog.ref(row.trackSid))
                            }
                            put("local", row.local)
                            if (row.local) {
                                put("captureOverwrittenTotal", row.captureOverwrittenTotal)
                            } else {
                                row.remoteAgeMs?.let { put("remoteAgeMs", it) }
                            }
                            if (row.stages.isNotEmpty()) {
                                val stagesJson = JSONObject()
                                row.stages.forEach { (k, st) ->
                                    stagesJson.put(k, JSONObject().apply {
                                        if (st.ms.isFinite() && st.ms >= 0.0) put("value", st.ms)
                                        put("availability", SafeLogRedactor.redactText(st.availability))
                                        put("reason", SafeLogRedactor.redactText(st.reason))
                                        st.sampleCount?.let { put("sampleCount", it) }
                                        st.resolutionUs?.let { put("resolutionUs", it) }
                                    })
                                }
                                put("metrics", stagesJson)
                            } else {
                                fun putStageVal(k: String, v: Double) {
                                    if (v.isFinite() && v >= 0.0) put(k, v)
                                }
                                putStageVal("captureMs", row.captureMs)
                                putStageVal("encodeMs", row.encodeMs)
                                putStageVal("sendQueueMs", row.sendQueueMs)
                                putStageVal("linkRttMs", row.linkRttMs)
                                putStageVal("networkRttEstimateMs", row.networkRttEstimateMs)
                                putStageVal("assemblyMs", row.assemblyMs)
                                putStageVal("jitterBufferMs", row.jitterBufferMs)
                                putStageVal("decodeMs", row.decodeMs)
                                putStageVal("renderMs", row.renderMs)
                                putStageVal("renderDrawMs", row.renderDrawMs)
                            }
                        })
                    }
                })
            }
        )

        val rm = rendererMetrics
        root.put(
            "renderer",
            JSONObject().apply {
                put("mode", SafeLogRedactor.redactText(rm.rendererModeLabel))
                put("activeSurfaces", rm.activeSurfaces)
                put("hwZeroCopyFrames", rm.hwZeroCopyFrames)
                put("i420GpuFrames", rm.i420GpuFrames)
                put("droppedFrames", rm.droppedFrames)
                put("cpuSyncFallbacks", rm.cpuSyncFallbacks)
            }
        )

        root.put(
            "screenShare",
            JSONObject().apply {
                put("active", shareState.active)
                put("starting", shareState.starting)
                put("paused", shareState.paused)
                put("qualityMode", shareState.qualityMode.name)
                put("encoderName", SafeLogRedactor.redactText(shareState.encoderName))
                put("width", shareState.width)
                put("height", shareState.height)
                put("targetFps", shareState.targetFps)
                put("encodedFrames", shareState.encodedFrames)
                put("uplinkFrames", shareState.uplinkFrames)
                put("estimatedBitrateKbps", shareState.estimatedBitrateKbps)
            }
        )

        val eventsArray = JSONArray()
        for (ev in events) {
            eventsArray.put(
                JSONObject().apply {
                    put("ts", ev.timestampMs)
                    put("category", SafeLogRedactor.redactText(ev.category))
                    put("level", SafeLogRedactor.redactText(ev.level))
                    put("message", SafeLogRedactor.redactText(ev.message))
                    ev.meeting?.let { putOperation(ev, it) }
                }
            )
        }
        root.put("events", eventsArray)
        root.put("operation_summary", JSONArray().apply {
            for (event in terminalOperations(events)) put(JSONObject().putOperation(event, requireNotNull(event.meeting)))
        })
        val crashEvidenceArray = JSONArray()
        for (record in crashEvidence) {
            crashEvidenceArray.put(record.toRedactedJsonObject())
        }
        root.put("crash_evidence_count", crashEvidenceArray.length())
        root.put("crash_evidence", crashEvidenceArray)
        FrameTraceSnapshotParser.sanitizeRawJson(frameTraceSnapshotJson)?.let {
            root.put("frameTrace", it)
        }
        return RedactedReport(root.toString(2))
    }

    fun buildShareableSummary(
        appVersion: String,
        abiInfo: String,
        kernelLoaded: Boolean,
        roomState: MeetingRoomUiState,
        qos: MeetingQosMetrics = roomState.qosMetrics,
        events: List<DiagnosticEvent> = DiagnosticEventRingBuffer.snapshot(80),
        deviceInfo: String = "${Build.MANUFACTURER} ${Build.MODEL} / Android ${Build.VERSION.RELEASE}",
        crashEvidence: List<CrashEvidenceRecord> = CrashEvidenceStore.snapshot(),
        rendererMetrics: VideoRendererMetrics = roomState.rendererMetrics
    ): String {
        val sb = StringBuilder()
        sb.appendLine("Cohavora Android Diagnostics (v${SafeLogRedactor.redactText(appVersion)})")
        sb.appendLine("Device: ${SafeLogRedactor.redactText(deviceInfo)}")
        sb.appendLine("Kernel: loaded=$kernelLoaded abi=${SafeLogRedactor.redactText(abiInfo)}")
        sb.appendLine(
            "Meeting: state=${roomState.connectionState.name} participants=${roomState.participants.size} " +
                "e2ee=${roomState.e2eeEnabled} audio=${SafeLogRedactor.redactText(roomState.activeAudioDeviceLabel.ifBlank { roomState.audioRoute.label })}"
        )
        if (qos.available) {
            val upText = if (qos.uplinkKbps >= 0) "${qos.uplinkKbps}kbps" else "-"
            val downText = if (qos.downlinkKbps >= 0) "${qos.downlinkKbps}kbps" else "-"
            sb.appendLine(
                "QoS: tier=${qos.qualityTier.name} rtt=${formatNum(qos.rttMs)}ms jitter=${formatNum(qos.jitterMs)}ms " +
                    "loss=${formatNum(qos.packetLossPercent)}% up=$upText down=$downText " +
                    "send=${SafeLogRedactor.redactText(qos.videoSendResolution)}@${qos.videoSendFps.toInt()}(${SafeLogRedactor.redactText(qos.videoSendCodec)})"
            )
        } else {
            sb.appendLine("QoS: unavailable")
        }
        val rm = rendererMetrics
        sb.appendLine(
            "Renderer: ${SafeLogRedactor.redactText(rm.rendererModeLabel)} surfaces=${rm.activeSurfaces} " +
                "hwZeroCopy=${rm.hwZeroCopyFrames} gpuI420=${rm.i420GpuFrames} dropped=${rm.droppedFrames}"
        )
        crashEvidence.maxByOrNull { it.timestampMs }?.sanitized()?.let { crash ->
            val timeStr = formatUtcTimestamp(crash.timestampMs)
            val statusPart = if (crash.exitStatus != 0) " status=${crash.exitStatus}" else ""
            val detail = CrashEvidenceStorage.formatBriefDetail(crash).ifBlank { "-" }
            sb.appendLine(
                "LastCrash: source=${crash.source} reason=${crash.reason} time=$timeStr$statusPart " +
                    "count=${crashEvidence.size} detail=$detail"
            )
        }
        if (events.isNotEmpty()) {
            for (event in terminalOperations(events)) {
                val fact = requireNotNull(event.meeting)
                sb.appendLine("Operation: ${fact.event.wireName} " +
                    "operation_id=${operationId(fact)} stage=${fact.stage.wireName} " +
                    "outcome=${fact.outcome?.wireName} error_code=${fact.error?.wireName ?: "-"}")
            }
            sb.appendLine("RecentEvents:")
            events.takeLast(5).forEach { ev ->
                sb.appendLine("- [${SafeLogRedactor.redactText(ev.level)}/${SafeLogRedactor.redactText(ev.category)}] ${SafeLogRedactor.redactText(ev.message)}")
            }
        }
        return sb.toString().trimEnd()
    }

    fun exportToCache(
        context: Context,
        report: RedactedReport,
        maxFilesToKeep: Int = 10
    ): File {
        val dir = File(context.cacheDir, "diagnostics").apply { mkdirs() }
        val stamp = SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(Date())
        var outFile = File(dir, "cohavora-diag-$stamp.json")
        if (outFile.exists()) {
            for (copy in 2..16) {
                val candidate = File(dir, "cohavora-diag-$stamp-$copy.json")
                if (!candidate.exists()) {
                    outFile = candidate
                    break
                }
            }
        }
        val tmpFile = File(dir, ".cohavora-diag-$stamp-${System.nanoTime()}.tmp")
        tmpFile.writeText(report.text, Charsets.UTF_8)
        if (!tmpFile.renameTo(outFile)) {
            outFile.writeText(report.text, Charsets.UTF_8)
            runCatching { tmpFile.delete() }
        }

        val existing = dir.listFiles { f -> f.isFile && f.name.endsWith(".json") }
            ?.sortedByDescending { it.lastModified() }
            ?: emptyList()
        if (existing.size > maxFilesToKeep) {
            existing.drop(maxFilesToKeep).forEach { runCatching { it.delete() } }
        }
        return outFile
    }

    private fun formatNum(value: Double): String =
        if (value >= 0.0) String.format(Locale.US, "%.1f", value) else "-"

    private fun formatUtcTimestamp(timestampMs: Long): String =
        SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss'Z'", Locale.US)
            .apply { timeZone = TimeZone.getTimeZone("UTC") }
            .format(Date(timestampMs.coerceAtLeast(0L)))
}
