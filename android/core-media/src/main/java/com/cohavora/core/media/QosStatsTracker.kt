// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.MeetingQosMetrics
import com.cohavora.core.model.NetworkQualityTier
import com.cohavora.core.model.QosHistorySample
import com.cohavora.core.model.PipelineLatencySample
import org.json.JSONObject

/**
 * Incremental bitrate, packet loss, and audio concealment rate calculator based on cumulative C++ Kernel `roomStatsJson` metrics;
 * maintains up to 30 samples (~60s) for line trend charts in the in-meeting QoS panel.
 */
class QosStatsTracker {
    private var prevTimestampMs: Long = 0L
    private var prevBytesSent: Long = 0L
    private var prevBytesReceived: Long = 0L
    private var prevPacketsReceived: Long = 0L
    private var prevPacketsLost: Long = 0L
    private var prevAudioConcealed: Long = 0L
    private var prevAudioTotal: Long = 0L
    private val history = ArrayDeque<QosHistorySample>(MAX_HISTORY_POINTS)

    @Synchronized
    fun reset() {
        prevTimestampMs = 0L
        prevBytesSent = 0L
        prevBytesReceived = 0L
        prevPacketsReceived = 0L
        prevPacketsLost = 0L
        prevAudioConcealed = 0L
        prevAudioTotal = 0L
        history.clear()
    }

    @Synchronized
    fun ingestRawJson(rawJson: String): MeetingQosMetrics? {
        val obj = runCatching { JSONObject(rawJson) }.getOrNull() ?: return null
        val ts = obj.optLong("timestampMs", 0L).let { if (it > 0L) it else System.currentTimeMillis() }
        val rttMs = obj.optDouble("rttMs", -1.0)
        val jitterMs = obj.optDouble("jitterMs", -1.0)
        val snapshotLossPct = obj.optDouble("packetLossPercent", -1.0)
        val bytesSent = obj.optLong("totalBytesSent", 0L).coerceAtLeast(0L)
        val bytesRecv = obj.optLong("totalBytesReceived", 0L).coerceAtLeast(0L)
        val availBps = obj.optDouble("availableOutgoingBitrateBps", -1.0)
        val packetsRecv = obj.optLong("inboundPacketsReceived", 0L).coerceAtLeast(0L)
        val packetsLost = obj.optLong("inboundPacketsLost", 0L).coerceAtLeast(0L)
        val retransSent = obj.optLong("retransmittedPacketsSent", 0L).coerceAtLeast(0L)

        val sendW = obj.optInt("videoSendWidth", 0)
        val sendH = obj.optInt("videoSendHeight", 0)
        val sendFps = obj.optDouble("videoSendFps", 0.0).coerceAtLeast(0.0)
        val recvW = obj.optInt("videoRecvWidth", 0)
        val recvH = obj.optInt("videoRecvHeight", 0)
        val recvFps = obj.optDouble("videoRecvFps", 0.0).coerceAtLeast(0.0)
        val freezeCount = obj.optInt("videoFreezeCount", 0).coerceAtLeast(0)
        val droppedFrames = obj.optInt("videoFramesDropped", 0).coerceAtLeast(0)

        val audioJbMs = obj.optDouble("audioJitterBufferDelayMs", -1.0)
        val audioConcealed = obj.optLong("audioConcealedSamples", 0L).coerceAtLeast(0L)
        val audioTotal = obj.optLong("audioTotalSamples", 0L).coerceAtLeast(0L)

        val hwEncoder = obj.optBoolean("powerEfficientEncoder", false)
        val hwDecoder = obj.optBoolean("powerEfficientDecoder", false)
        val pcCount = obj.optInt("peerConnectionCount", 0).coerceAtLeast(0)

        val encoderImpl = obj.optString("videoEncoderImpl", "").trim()
        val decoderImpl = obj.optString("videoDecoderImpl", "").trim()
        val sendCodec = obj.optString("videoSendCodec", "").trim()
        val recvCodec = obj.optString("videoRecvCodec", "").trim()
        val audioCodec = obj.optString("audioCodec", "").trim()
        val limitReason = obj.optString("qualityLimitationReason", "").trim()
        val transportProto = obj.optString("transportProtocol", "").trim()

        var upKbps = 0
        var downKbps = 0
        var windowLossPct = snapshotLossPct
        var concealmentPct = if (audioTotal > 0L) {
            ((audioConcealed.toDouble() * 100.0) / audioTotal.toDouble()).coerceIn(0.0, 100.0)
        } else {
            -1.0
        }

        if (prevTimestampMs > 0L && ts > prevTimestampMs) {
            val deltaSec = (ts - prevTimestampMs) / 1000.0
            if (deltaSec > 0.05) {
                if (bytesSent >= prevBytesSent) {
                    upKbps = (((bytesSent - prevBytesSent) * 8.0) / deltaSec / 1000.0).toInt().coerceAtLeast(0)
                }
                if (bytesRecv >= prevBytesReceived) {
                    downKbps = (((bytesRecv - prevBytesReceived) * 8.0) / deltaSec / 1000.0).toInt().coerceAtLeast(0)
                }
            }
            if (packetsRecv >= prevPacketsReceived && packetsLost >= prevPacketsLost) {
                val dRecv = packetsRecv - prevPacketsReceived
                val dLost = packetsLost - prevPacketsLost
                val dTotal = dRecv + dLost
                if (dTotal > 0L) {
                    windowLossPct = ((dLost.toDouble() * 100.0) / dTotal.toDouble()).coerceIn(0.0, 100.0)
                }
            }
            if (audioTotal > prevAudioTotal && audioConcealed >= prevAudioConcealed) {
                val dAudioTotal = audioTotal - prevAudioTotal
                val dAudioConcealed = audioConcealed - prevAudioConcealed
                concealmentPct = ((dAudioConcealed.toDouble() * 100.0) / dAudioTotal.toDouble()).coerceIn(0.0, 100.0)
            }
        }

        prevTimestampMs = ts
        prevBytesSent = bytesSent
        prevBytesReceived = bytesRecv
        prevPacketsReceived = packetsRecv
        prevPacketsLost = packetsLost
        prevAudioConcealed = audioConcealed
        prevAudioTotal = audioTotal

        val sample = QosHistorySample(
            timestampMs = ts,
            rttMs = rttMs,
            uplinkKbps = upKbps,
            downlinkKbps = downKbps,
            lossPercent = windowLossPct
        )
        if (history.size >= MAX_HISTORY_POINTS) {
            history.removeFirst()
        }
        history.addLast(sample)

        val tier = classifyQuality(rttMs, windowLossPct)
        val availKbps = if (availBps > 0.0) (availBps / 1000.0).toInt() else -1
        val entries = obj.optJSONArray("pipelineLatency")
        val pipeline = buildList {
            if (entries != null) {
                for (index in 0 until minOf(entries.length(), 32)) {
                    val row = entries.optJSONObject(index) ?: continue
                    val sid = row.optString("trackSid")
                    if (sid.isBlank()) continue
                    add(PipelineLatencySample(
                        trackSid = sid,
                        local = row.optBoolean("local"),
                        captureMs = row.optDouble("captureMs", -1.0),
                        encodeMs = row.optDouble("encodeMs", -1.0),
                        sendQueueMs = row.optDouble("sendQueueMs", -1.0),
                        linkRttMs = row.optDouble("linkRttMs", -1.0),
                        networkRttEstimateMs = row.optDouble("networkRttEstimateMs", -1.0),
                        assemblyMs = row.optDouble("assemblyMs", -1.0),
                        jitterBufferMs = row.optDouble("jitterBufferMs", -1.0),
                        decodeMs = row.optDouble("decodeMs", -1.0),
                        renderMs = row.optDouble("renderMs", -1.0),
                        renderDrawMs = row.optDouble("renderDrawMs", -1.0),
                        audioPlayoutMs = row.optDouble("audioPlayoutMs", -1.0),
                    ))
                }
            }
        }
        return MeetingQosMetrics(
            available = true,
            pipelineLatency = pipeline,
            audioPlayoutMs = entries?.optJSONObject(0)?.optDouble("audioPlayoutMs", -1.0) ?: -1.0,
            qualityTier = tier,
            rttMs = rttMs,
            jitterMs = jitterMs,
            packetLossPercent = windowLossPct,
            uplinkKbps = upKbps,
            downlinkKbps = downKbps,
            availableOutgoingKbps = availKbps,
            videoSendResolution = if (sendW > 0 && sendH > 0) "${sendW}x${sendH}" else "",
            videoSendFps = sendFps,
            videoSendCodec = sendCodec,
            videoEncoderImpl = encoderImpl,
            hardwareEncoder = hwEncoder,
            videoRecvResolution = if (recvW > 0 && recvH > 0) "${recvW}x${recvH}" else "",
            videoRecvFps = recvFps,
            videoRecvCodec = recvCodec,
            videoDecoderImpl = decoderImpl,
            hardwareDecoder = hwDecoder,
            videoFreezeCount = freezeCount,
            videoDroppedFrames = droppedFrames,
            qualityLimitationReason = limitReason,
            audioCodec = audioCodec,
            audioJitterBufferMs = audioJbMs,
            audioConcealmentPercent = concealmentPct,
            transportProtocol = transportProto,
            retransmittedPacketsSent = retransSent,
            peerConnectionCount = pcCount,
            history = history.toList()
        )
    }

    private fun classifyQuality(rttMs: Double, lossPct: Double): NetworkQualityTier {
        if (rttMs < 0.0 && lossPct < 0.0) return NetworkQualityTier.Unknown
        val effRtt = if (rttMs >= 0.0) rttMs else 0.0
        val effLoss = if (lossPct >= 0.0) lossPct else 0.0
        return when {
            effRtt <= 80.0 && effLoss < 1.0 -> NetworkQualityTier.Excellent
            effRtt <= 180.0 && effLoss < 3.0 -> NetworkQualityTier.Good
            effRtt <= 350.0 && effLoss < 8.0 -> NetworkQualityTier.Fair
            else -> NetworkQualityTier.Poor
        }
    }

    private companion object {
        const val MAX_HISTORY_POINTS = 30
    }
}
