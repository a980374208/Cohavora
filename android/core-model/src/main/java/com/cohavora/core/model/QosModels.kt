// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

enum class NetworkQualityTier {
    Excellent,
    Good,
    Fair,
    Poor,
    Critical,
    Unknown;

    val labelRef: AppStringRef
        get() = when (this) {
            Excellent -> S.model_qos_excellent
            Good -> S.model_qos_good
            Fair -> S.model_qos_fair
            Poor -> S.model_qos_poor
            Critical -> S.model_qos_critical
            Unknown -> S.model_qos_unknown
        }

    val label: String
        get() = AppStrings.get(labelRef)
}

data class QosHistorySample(
    val timestampMs: Long,
    val rttMs: Double,
    val uplinkKbps: Int,
    val downlinkKbps: Int,
    val lossPercent: Double
)

data class PipelineStageMetric(
    val ms: Double = -1.0,
    val availability: String = "unknown",
    val reason: String = "not_reported",
    val sampleCount: Long? = null,
    val resolutionUs: Long? = null,
)

data class PipelineLatencySample(
    val trackSid: String,
    val local: Boolean,
    val captureMs: Double,
    val encodeMs: Double,
    val sendQueueMs: Double,
    val linkRttMs: Double,
    val networkRttEstimateMs: Double,
    val assemblyMs: Double,
    val jitterBufferMs: Double,
    val decodeMs: Double,
    val renderMs: Double,
    val renderDrawMs: Double,
    val audioPlayoutMs: Double,
    val trackIndex: Long = 0L,
    val captureOverwrittenTotal: Long = 0L,
    val remoteAgeMs: Long? = null,
    val stages: Map<String, PipelineStageMetric> = emptyMap(),
    val trackRef: String = "",
)

data class MeetingQosMetrics(
    val available: Boolean = false,
    val qualityTier: NetworkQualityTier = NetworkQualityTier.Unknown,
    val rttMs: Double = -1.0,
    val jitterMs: Double = -1.0,
    val packetLossPercent: Double = -1.0,
    val uplinkKbps: Int = -1,
    val downlinkKbps: Int = -1,
    val availableOutgoingKbps: Int = -1,
    val videoSendResolution: String = "",
    val videoSendFps: Double = 0.0,
    val videoSendCodec: String = "",
    val videoEncoderImpl: String = "",
    val hardwareEncoder: Boolean = false,
    val videoRecvResolution: String = "",
    val videoRecvFps: Double = 0.0,
    val videoRecvCodec: String = "",
    val videoDecoderImpl: String = "",
    val hardwareDecoder: Boolean = false,
    val videoFreezeCount: Int = 0,
    val videoDroppedFrames: Int = 0,
    val qualityLimitationReason: String = "",
    val audioCodec: String = "",
    val audioJitterBufferMs: Double = -1.0,
    val audioConcealmentPercent: Double = -1.0,
    val transportProtocol: String = "",
    val retransmittedPacketsSent: Long = 0L,
    val peerConnectionCount: Int = 0,
    val history: List<QosHistorySample> = emptyList(),
    val pipelineLatencyV2: List<PipelineLatencySample> = emptyList(),
    val audioPlayoutMs: Double = -1.0,
    val audioPlayoutStage: PipelineStageMetric? = null,
    val windowReady: Boolean = false,
    val statsCachedReport: Boolean = false,
    val audioConcealedSamples: Long = 0L,
    val audioTotalSamples: Long = 0L,
)

fun formatAudioConcealmentSummary(concealedSamples: Long, totalSamples: Long): String {
    val concealed = concealedSamples.coerceAtLeast(0L)
    val total = totalSamples.coerceAtLeast(0L)
    if (total <= 0L) {
        return "$concealed / 0"
    }
    val pct = ((concealed.toDouble() * 100.0) / total.toDouble()).coerceIn(0.0, 100.0)
    return "$concealed / $total (${String.format(java.util.Locale.US, "%.2f", pct)}%)"
}

enum class FrameTraceModeUi(val wireValue: Int, val wireName: String) {
    Off(0, "off"),
    Normal(1, "normal"),
    Diagnostic(2, "diagnostic");

    companion object {
        fun fromWire(value: Int): FrameTraceModeUi = when (value) {
            1 -> Normal
            2 -> Diagnostic
            else -> Off
        }

        fun fromName(name: String): FrameTraceModeUi? = when (name) {
            "off" -> Off
            "normal" -> Normal
            "diagnostic" -> Diagnostic
            else -> null
        }
    }
}

data class FrameTraceStageUi(
    val key: String,
    val kind: String,
    val n: Long = 0L,
    val p50Us: Long? = null,
    val p95Us: Long? = null,
    val p99Us: Long? = null,
)

data class FrameTraceLatestFrameUi(
    val frameId: Long = 0L,
    val clockState: String = "invalid",
    val clockUncertaintyUs: Long = 0L,
    val e2eUncertaintyUs: Long = 0L,
    val networkUncertaintyUs: Long = 0L,
    val presentationStatus: String = "unsupported",
    val presentationSource: String = "none",
    val presentId: Long = 0L,
    val rxPkts: Long = 0L,
    val txPkts: Long = 0L,
    val e2eCaptureToSubmitUs: Long? = null,
    val e2eCaptureToDisplayUs: Long? = null,
    val submitToDisplayUs: Long? = null,
    val networkOneWayUs: Long? = null,
)

data class FrameTracePeerUi(
    val participantSid: String,
    val capKnown: Boolean = false,
    val ft: Boolean = false,
    val rx: Boolean = false,
    val clk: Boolean = false,
    val pres: Boolean = false,
    val clockState: String = "invalid",
    val clockUncertaintyUs: Long = 0L,
    val acceptedClockSamples: Long = 0L,
)

data class FrameTracePresentationCountsUi(
    val pending: Long = 0L,
    val confirmed: Long = 0L,
    val superseded: Long = 0L,
    val disjoint: Long = 0L,
    val occluded: Long = 0L,
    val timeout: Long = 0L,
    val unsupported: Long = 0L,
    val reset: Long = 0L,
)

data class FrameTraceTrackUi(
    val trackSid: String,
    val participantSid: String = "",
    val tracked: Boolean = false,
    val trailerStripped: Boolean = false,
    val rxTrailersMatched: Long = 0L,
    val completedCount: Long = 0L,
    val presentationCounts: FrameTracePresentationCountsUi = FrameTracePresentationCountsUi(),
    val stages: Map<String, FrameTraceStageUi> = emptyMap(),
    val latestFrame: FrameTraceLatestFrameUi? = null,
)

data class FrameTraceCountersUi(
    val txSentBatches: Long = 0L,
    val txSentFrames: Long = 0L,
    val txDroppedCaptureOverwrite: Long = 0L,
    val txDroppedCapacity: Long = 0L,
    val txBudgetDropped: Long = 0L,
    val rxTrailersSeen: Long = 0L,
    val rxMatched: Long = 0L,
    val rxMissingTrailer: Long = 0L,
    val rxMissingTx: Long = 0L,
    val rxExpired: Long = 0L,
    val recorderDropped: Long = 0L,
)

data class FrameTraceSnapshotUi(
    val version: Int = 1,
    val mode: FrameTraceModeUi = FrameTraceModeUi.Off,
    val diagnosticRemainingMs: Long = 0L,
    val trailerGate: String = "disabled",
    val counters: FrameTraceCountersUi = FrameTraceCountersUi(),
    val peers: Map<String, FrameTracePeerUi> = emptyMap(),
    val tracks: Map<String, FrameTraceTrackUi> = emptyMap(),
    val unavailableStages: List<String> = emptyList(),
    val hasData: Boolean = false,
)
