// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AppSettingsState
import com.cohavora.core.model.MeetingQosMetrics
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.core.model.NetworkQualityTier
import com.cohavora.core.model.ScreenShareSessionState
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class DiagnosticsSupportTest {

    @Test
    fun ringBufferRedactsSecretsAndRespectsCapacity() {
        val buf = DiagnosticEventBuffer(maxEvents = 3)
        buf.record("Room", "INFO", "join https://lk.example.com/rtc?access_token=topsecret1", 100L)
        buf.record("Auth", "WARN", "Authorization: Bearer eyJhbGci.eyJwYXlsb2Fk.c2lnbg", 200L)
        buf.record("Net", "INFO", """{"sharedKey":"superKey123","ice":"a=ice-pwd:verysecretpwd"}""", 300L)
        buf.record("Share", "INFO", "started 1280x720", 400L)

        val snap = buf.snapshot()
        assertEquals(3, snap.size)
        assertEquals("Auth", snap[0].category)
        assertFalse(snap[0].message.contains("eyJhbGci"))
        assertFalse(snap[1].message.contains("superKey123"))
        assertFalse(snap[1].message.contains("verysecretpwd"))
        assertTrue(buf.formatLines(2).first().contains("[INFO/Share]"))
    }

    @Test
    fun exporterBuildsStructuredAndRedactedReportAndSummary() {
        val buf = DiagnosticEventBuffer(maxEvents = 10)
        buf.record("Room", "INFO", "wss://meet.example.com/ws?token=leakMe", 1000L)

        val roomState = MeetingRoomUiState(
            meetingId = "mtg-101",
            e2eeEnabled = true,
            activeAudioDeviceLabel = "蓝牙耳机 (Buds)",
            qosMetrics = MeetingQosMetrics(
                available = true,
                qualityTier = NetworkQualityTier.Good,
                rttMs = 64.0,
                jitterMs = 5.5,
                packetLossPercent = 0.2,
                uplinkKbps = 950,
                downlinkKbps = 1600,
                videoSendResolution = "1280x720",
                videoSendFps = 30.0,
                videoSendCodec = "H264"
            )
        )
        val jsonText = AndroidDiagnosticsExporter.buildRedactedJsonReport(
            appVersion = "1.2.3",
            abiInfo = "v1-rc",
            kernelLoaded = true,
            e2eeAvailable = true,
            encoderPreference = "auto",
            settings = AppSettingsState(),
            roomState = roomState,
            shareState = ScreenShareSessionState(active = true, width = 1280, height = 720),
            events = buf.snapshot(),
            deviceInfo = "Pixel Test / Android 15",
            generatedAtMs = 123456L
        ).text
        assertFalse(jsonText.contains("leakMe"))
        val root = JSONObject(jsonText)
        assertEquals(1, root.getInt("schemaVersion"))
        assertTrue(root.getJSONObject("qos").getBoolean("available"))
        assertEquals("Good", root.getJSONObject("qos").getString("qualityTier"))
        assertEquals(1, root.getJSONArray("events").length())

        val summary = AndroidDiagnosticsExporter.buildShareableSummary(
            appVersion = "1.2.3",
            abiInfo = "v1-rc",
            kernelLoaded = true,
            roomState = roomState,
            events = buf.snapshot(),
            deviceInfo = "Pixel Test / Android 15"
        )
        assertFalse(summary.contains("leakMe"))
        assertTrue(summary.contains("QoS: tier=Good"))
        assertTrue(summary.contains("蓝牙耳机 (Buds)"))
    }

    @Test
    fun exporterPreservesJsonSyntaxWhileFilteringUnsafeEventsAndQos() {
        val events = listOf(
            DiagnosticEvent(10, "Room", "WARN", "Authorization: Bearer private-secret"),
            DiagnosticEvent(20, "Room", "WARN", "candidate:1 1 udp 123 192.0.2.10 5000 typ host"),
            DiagnosticEvent(30, "Room", "INFO", "connected", MeetingDiagnosticFact(
                MeetingDiagnosticEvent.ConnectTerminal, 5, 0, MeetingDiagnosticStage.ConnectingRoom,
                MeetingDiagnosticOutcome.Success, roomGeneration = 3
            ))
        )
        val room = MeetingRoomUiState(qosMetrics = MeetingQosMetrics(
            available = true, videoSendResolution = "access_token=resolution-secret"
        ))
        val report = AndroidDiagnosticsExporter.buildRedactedJsonReport(
            appVersion = "1.2.3", abiInfo = "v1-rc", kernelLoaded = true, e2eeAvailable = true,
            encoderPreference = "auto", settings = AppSettingsState(), roomState = room,
            shareState = ScreenShareSessionState(), events = events, deviceInfo = "test", generatedAtMs = 40
        )
        val parsed = JSONObject(report.text)
        val output = parsed.getJSONArray("events")
        assertEquals("Authorization: <redacted>", output.getJSONObject(0).getString("message"))
        assertEquals("<signaling-redacted>", output.getJSONObject(1).getString("message"))
        assertEquals("connected", output.getJSONObject(2).getString("message"))
        assertEquals("room.connect.terminal", output.getJSONObject(2).getString("event_name"))
        assertEquals("connect.5.0", output.getJSONObject(2).getString("operation_id"))
        assertEquals(5L, output.getJSONObject(2).getLong("session_generation"))
        assertEquals(3L, output.getJSONObject(2).getLong("room_generation"))
        assertEquals("connecting_room", output.getJSONObject(2).getString("stage"))
        assertEquals("success", output.getJSONObject(2).getString("outcome"))
        val summary = parsed.getJSONArray("operation_summary")
        assertEquals(1, summary.length())
        assertEquals("connect.5.0", summary.getJSONObject(0).getString("operation_id"))
        assertFalse(summary.getJSONObject(0).has("message"))
        assertFalse(report.text.contains("resolution-secret"))
        assertFalse(report.text.contains("private-secret"))
        assertFalse(report.text.contains("192.0.2.10"))
    }

    @Test
    fun newerSessionWithoutTerminalDoesNotSummarizeOlderFailure() {
        val events = listOf(
            DiagnosticEvent(1, "Room", "WARN", "previous", MeetingDiagnosticFact(
                MeetingDiagnosticEvent.ConnectTerminal, 1, 0, MeetingDiagnosticStage.ConnectingRoom,
                MeetingDiagnosticOutcome.Failure, MeetingDiagnosticError.ConnectFailed
            )),
            DiagnosticEvent(2, "Room", "INFO", "started", MeetingDiagnosticFact(
                MeetingDiagnosticEvent.ConnectStarted, 2, 0, MeetingDiagnosticStage.ConnectingRoom
            ))
        )
        val report = AndroidDiagnosticsExporter.buildRedactedJsonReport(
            appVersion = "test", abiInfo = "v1-rc", kernelLoaded = true, e2eeAvailable = true,
            encoderPreference = "auto", settings = AppSettingsState(), roomState = MeetingRoomUiState(),
            shareState = ScreenShareSessionState(), events = events, deviceInfo = "test"
        )
        assertEquals(0, JSONObject(report.text).getJSONArray("operation_summary").length())
    }

    @Test
    fun exporterIncludesRedactedCrashEvidenceInJsonAndShareableSummary() {
        val rawCrashRecords = listOf(
            CrashEvidenceRecord(
                source = CrashEvidenceStorage.SOURCE_UNCAUGHT_EXCEPTION,
                reason = CrashEvidenceStorage.REASON_JAVA_EXCEPTION,
                timestampMs = 1_735_000_000_000L,
                appVersion = "1.2.3",
                processName = "com.cohavora.android",
                threadName = "main",
                exceptionClass = "java.lang.IllegalStateException",
                summary = "join failed https://lk.example.com/rtc?access_token=crashUrlSecret1 password=crashPw2",
                stackPreview = """Authorization: Bearer crashBearer3 {"sharedKey":"crashKey4"}"""
            ),
            CrashEvidenceRecord(
                source = CrashEvidenceStorage.SOURCE_PROCESS_EXIT,
                reason = CrashEvidenceStorage.REASON_CRASH_NATIVE,
                timestampMs = 1_735_000_060_000L,
                appVersion = "1.2.3",
                processName = "com.cohavora.android",
                exceptionClass = "SIGSEGV",
                summary = "SIGSEGV(11): Native crash token=crashNativeSecret5",
                stackPreview = "native_tombstone_binary_omitted(bytes_sampled=128)",
                exitStatus = 11
            )
        )

        val report = AndroidDiagnosticsExporter.buildRedactedJsonReport(
            appVersion = "1.2.3",
            abiInfo = "v1-rc",
            kernelLoaded = true,
            e2eeAvailable = true,
            encoderPreference = "auto",
            settings = AppSettingsState(),
            roomState = MeetingRoomUiState(),
            shareState = ScreenShareSessionState(),
            events = emptyList(),
            deviceInfo = "Pixel Test / Android 15",
            generatedAtMs = 1_735_000_100_000L,
            crashEvidence = rawCrashRecords
        )

        val parsed = JSONObject(report.text)
        assertEquals(2, parsed.getInt("crash_evidence_count"))
        val arr = parsed.getJSONArray("crash_evidence")
        assertEquals(2, arr.length())
        assertEquals("uncaught_exception", arr.getJSONObject(0).getString("source"))
        assertEquals("JAVA_EXCEPTION", arr.getJSONObject(0).getString("reason"))
        assertEquals("CRASH_NATIVE", arr.getJSONObject(1).getString("reason"))
        assertEquals(11, arr.getJSONObject(1).getInt("exit_status"))

        val summary = AndroidDiagnosticsExporter.buildShareableSummary(
            appVersion = "1.2.3",
            abiInfo = "v1-rc",
            kernelLoaded = true,
            roomState = MeetingRoomUiState(),
            events = emptyList(),
            deviceInfo = "Pixel Test / Android 15",
            crashEvidence = rawCrashRecords
        )
        assertTrue(summary.contains("LastCrash: source=process_exit reason=CRASH_NATIVE"))
        assertTrue(summary.contains("status=11"))
        assertTrue(summary.contains("count=2"))
        assertTrue(summary.contains("SIGSEGV"))

        for (secret in listOf("crashUrlSecret1", "crashPw2", "crashBearer3", "crashKey4", "crashNativeSecret5")) {
            assertFalse("report leaked $secret", report.text.contains(secret))
            assertFalse("summary leaked $secret", summary.contains(secret))
        }
    }

    @Test
    fun exporterKeepsDefaultBackwardCompatibleSignaturesWithoutCrashEvidence() {
        val report = AndroidDiagnosticsExporter.buildRedactedJsonReport(
            appVersion = "1.2.3",
            abiInfo = "v1-rc",
            kernelLoaded = true,
            e2eeAvailable = true,
            encoderPreference = "auto",
            settings = AppSettingsState(),
            roomState = MeetingRoomUiState(),
            shareState = ScreenShareSessionState(),
            events = emptyList(),
            deviceInfo = "test",
            generatedAtMs = 100L
        )
        val parsed = JSONObject(report.text)
        assertEquals(0, parsed.getInt("crash_evidence_count"))
        assertEquals(0, parsed.getJSONArray("crash_evidence").length())

        val summary = AndroidDiagnosticsExporter.buildShareableSummary(
            appVersion = "1.2.3",
            abiInfo = "v1-rc",
            kernelLoaded = true,
            roomState = MeetingRoomUiState(),
            events = emptyList(),
            deviceInfo = "test"
        )
        assertFalse(summary.contains("LastCrash:"))
    }
}
