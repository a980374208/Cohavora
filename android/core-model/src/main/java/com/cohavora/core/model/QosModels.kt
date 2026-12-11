// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

enum class NetworkQualityTier {
    Excellent,
    Good,
    Fair,
    Poor,
    Unknown;

    val labelRef: AppStringRef
        get() = when (this) {
            Excellent -> S.model_qos_excellent
            Good -> S.model_qos_good
            Fair -> S.model_qos_fair
            Poor -> S.model_qos_poor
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
)

data class MeetingQosMetrics(
    val available: Boolean = false,
    val qualityTier: NetworkQualityTier = NetworkQualityTier.Unknown,
    val rttMs: Double = -1.0,
    val jitterMs: Double = -1.0,
    val packetLossPercent: Double = -1.0,
    val uplinkKbps: Int = 0,
    val downlinkKbps: Int = 0,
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
    val pipelineLatency: List<PipelineLatencySample> = emptyList(),
    val audioPlayoutMs: Double = -1.0,
)
