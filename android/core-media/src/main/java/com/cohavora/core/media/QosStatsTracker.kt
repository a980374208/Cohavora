// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.MeetingQosMetrics
import com.cohavora.core.model.NetworkQualityTier
import com.cohavora.core.model.QosHistorySample
import com.cohavora.core.model.PipelineLatencySample
import com.cohavora.core.model.PipelineStageMetric
import com.cohavora.kernel.CohavoraLog
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.roundToInt
import org.json.JSONArray
import org.json.JSONObject

/**
 * Projects the native QoS window without deriving rates from cumulative counters.
 * maintains up to 30 samples (~60s) for line trend charts in the in-meeting QoS panel.
 */
class QosStatsTracker {
    private val history = ArrayDeque<QosHistorySample>(MAX_HISTORY_POINTS)

    @Synchronized
    fun reset() {
        history.clear()
    }

    @Synchronized
    fun ingestDirectTelemetryV4(
        buf: ByteBuffer,
        existing: MeetingQosMetrics = MeetingQosMetrics()
    ): MeetingQosMetrics? {
        if (buf.capacity() < DIRECT_TELEMETRY_V4_BYTES) return null
        val view = buf.duplicate().order(ByteOrder.LITTLE_ENDIAN)
        val structSize = view.getInt(0)
        if (structSize < DIRECT_TELEMETRY_V4_BYTES) return null
        val flags = view.getInt(4)
        val connected = (flags and 1) != 0
        if (!connected) return null
        val windowReady = (flags and 2) != 0
        val monoMs = view.getLong(24)
        val rawRtt = view.getFloat(32).toDouble()
        val rawJitter = view.getFloat(36).toDouble()
        val rawTxKbps = view.getFloat(40).toDouble()
        val rawRxKbps = view.getFloat(44).toDouble()
        val lossPpm = view.getInt(48).toLong() and 0xFFFFFFFFL
        val fpsX100 = view.getInt(56).toLong() and 0xFFFFFFFFL
        val concealedPpm = view.getInt(60).toLong() and 0xFFFFFFFFL

        val rttMs = if (rawRtt.isFinite() && rawRtt >= 0.0) rawRtt else -1.0
        val jitterMs = if (rawJitter.isFinite() && rawJitter >= 0.0) rawJitter else -1.0
        val upKbps = if (windowReady && rawTxKbps.isFinite() && rawTxKbps >= 0.0) rawTxKbps.roundToInt() else -1
        val downKbps = if (windowReady && rawRxKbps.isFinite() && rawRxKbps >= 0.0) rawRxKbps.roundToInt() else -1
        val lossPct = if (windowReady && lossPpm in 0L..1_000_000L) {
            (lossPpm / 10_000.0).coerceIn(0.0, 100.0)
        } else {
            -1.0
        }
        val concealPct = if (windowReady && concealedPpm in 0L..1_000_000L) {
            (concealedPpm / 10_000.0).coerceIn(0.0, 100.0)
        } else {
            -1.0
        }
        val fps = if (fpsX100 in 0L until 0xFFFFFFFFL) fpsX100 / 100.0 else 0.0
        val historyTs = System.currentTimeMillis()
        @Suppress("UNUSED_VARIABLE")
        val unusedMonoMs = monoMs

        val sample = QosHistorySample(
            timestampMs = historyTs,
            rttMs = rttMs,
            uplinkKbps = upKbps,
            downlinkKbps = downKbps,
            lossPercent = lossPct
        )
        if (history.size >= MAX_HISTORY_POINTS) {
            history.removeFirst()
        }
        history.addLast(sample)

        val hasRtt = rttMs.isFinite() && rttMs >= 0.0
        val hasLoss = lossPct.isFinite() && lossPct >= 0.0
        val derivedTier = when {
            !windowReady -> NetworkQualityTier.Unknown
            !hasRtt && !hasLoss -> NetworkQualityTier.Unknown
            (hasRtt && rttMs > 600.0) || (hasLoss && lossPct >= 15.0) -> NetworkQualityTier.Critical
            (hasRtt && rttMs > 350.0) || (hasLoss && lossPct >= 8.0) -> NetworkQualityTier.Poor
            (hasRtt && rttMs > 180.0) || (hasLoss && lossPct >= 3.0) -> NetworkQualityTier.Fair
            (hasRtt && rttMs > 80.0) || (hasLoss && lossPct >= 1.0) -> NetworkQualityTier.Good
            hasRtt && hasLoss -> NetworkQualityTier.Excellent
            else -> NetworkQualityTier.Unknown
        }

        return existing.copy(
            available = true,
            windowReady = windowReady,
            qualityTier = derivedTier,
            rttMs = rttMs,
            jitterMs = jitterMs,
            packetLossPercent = lossPct,
            uplinkKbps = upKbps,
            downlinkKbps = downKbps,
            videoRecvFps = fps,
            audioConcealmentPercent = concealPct,
            history = history.toList()
        )
    }

    @Synchronized
    fun ingestRawJson(rawJson: String): MeetingQosMetrics? {
        val obj = runCatching { JSONObject(rawJson) }.getOrNull() ?: return null
        val wallTs = obj.optLong("timestampMs", 0L)
        val historyTs = if (wallTs > 0L) wallTs else System.currentTimeMillis()

        val rttMs = obj.optDouble("rttMs", -1.0).let { if (it.isFinite() && it >= 0.0) it else -1.0 }
        val jitterMs = obj.optDouble("jitterMs", -1.0).let { if (it.isFinite() && it >= 0.0) it else -1.0 }
        val availBps = obj.optDouble("availableOutgoingBitrateBps", -1.0)
        val retransSent = obj.optLong("retransmittedPacketsSent", 0L).coerceAtLeast(0L)

        val sendW = obj.optInt("videoSendWidth", 0)
        val sendH = obj.optInt("videoSendHeight", 0)
        val sendFps = obj.optDouble("videoSendFps", 0.0).let { if (it.isFinite() && it >= 0.0) it else 0.0 }
        val recvW = obj.optInt("videoRecvWidth", 0)
        val recvH = obj.optInt("videoRecvHeight", 0)
        val recvFps = obj.optDouble("videoRecvFps", 0.0).let { if (it.isFinite() && it >= 0.0) it else 0.0 }
        val freezeCount = obj.optInt("videoFreezeCount", 0).coerceAtLeast(0)
        val droppedFrames = obj.optInt("videoFramesDropped", 0).coerceAtLeast(0)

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

        val statsCachedReport = obj.optBoolean("statsCachedReport", false)
        val windowReady = obj.opt("windowReady") == true
        fun windowValue(key: String): Double {
            if (!windowReady) return -1.0
            val value = (obj.opt(key) as? Number)?.toDouble() ?: return -1.0
            return if (value.isFinite() && value >= 0.0) value else -1.0
        }
        val upKbps = windowValue("uplinkKbps").roundToInt()
        val downKbps = windowValue("downlinkKbps").roundToInt()
        val windowLossPct = windowValue("windowPacketLossPercent").coerceAtMost(100.0)
        val audioJbMs = windowValue("windowAudioJitterBufferDelayMs")
        val concealmentPct = windowValue("windowAudioConcealmentPercent").coerceAtMost(100.0)
        val tier = mapNativeQualityTier(if (windowReady) obj.optInt("qualityTier", -1) else -1)

        val sample = QosHistorySample(
            timestampMs = historyTs,
            rttMs = rttMs,
            uplinkKbps = upKbps,
            downlinkKbps = downKbps,
            lossPercent = windowLossPct
        )
        if (history.size >= MAX_HISTORY_POINTS) {
            history.removeFirst()
        }
        history.addLast(sample)

        val availKbps = if (availBps.isFinite() && availBps > 0.0) (availBps / 1000.0).toInt() else -1
        val parsedPipeline = parsePipelineLatency(obj)
        return MeetingQosMetrics(
            available = true,
            pipelineLatencyV2 = parsedPipeline.rows,
            audioPlayoutMs = parsedPipeline.audioPlayoutMs,
            audioPlayoutStage = parsedPipeline.audioPlayoutStage,
            windowReady = windowReady,
            statsCachedReport = statsCachedReport,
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
            audioConcealedSamples = audioConcealed,
            audioTotalSamples = audioTotal,
            transportProtocol = transportProto,
            retransmittedPacketsSent = retransSent,
            peerConnectionCount = pcCount,
            history = history.toList()
        )
    }

    private data class ParsedPipeline(
        val rows: List<PipelineLatencySample>,
        val audioPlayoutMs: Double,
        val audioPlayoutStage: PipelineStageMetric?
    )

    private fun parsePipelineLatency(obj: JSONObject): ParsedPipeline {
        val v2Entries = obj.optJSONArray("pipelineLatencyV2")
        if (v2Entries != null) {
            return parsePipelineV2(v2Entries)
        }
        return ParsedPipeline(emptyList(), -1.0, null)
    }

    private fun parsePipelineV2(entries: JSONArray): ParsedPipeline {
        var roomAudioPlayoutMs = -1.0
        var roomAudioStage: PipelineStageMetric? = null
        val rows = buildList {
            for (index in 0 until minOf(entries.length(), 32)) {
                val row = entries.optJSONObject(index) ?: continue
                if (row.has("version") && row.opt("version") != 1) continue
                val metricsObj = row.optJSONObject("metrics") ?: continue
                val stages = parseStagesMap(metricsObj)
                val rowAudioStage = stages["audioPlayoutMs"]
                val rowAudioMs = rowAudioStage?.ms?.takeIf { it >= 0.0 }
                    ?: -1.0
                if (roomAudioStage == null && rowAudioStage != null) {
                    roomAudioStage = rowAudioStage
                }
                if (roomAudioPlayoutMs < 0.0 && rowAudioMs >= 0.0) {
                    roomAudioPlayoutMs = rowAudioMs
                }
                if (row.optString("kind") == "room_audio") {
                    continue
                }
                val trackIndex = row.optLong("trackIndex", 0L).coerceAtLeast(0L)
                if (trackIndex <= 0L) continue
                fun stageMs(name: String): Double = stages[name]?.ms ?: -1.0
                val remoteAgeMs = if (!row.has("remoteAgeMs") || row.isNull("remoteAgeMs")) null else row.optLong("remoteAgeMs")
                val sid = row.optString("trackSid", "")
                add(PipelineLatencySample(
                    trackSid = sid,
                    local = row.optBoolean("local"),
                    captureMs = stageMs("captureMs"),
                    encodeMs = stageMs("encodeMs"),
                    sendQueueMs = stageMs("sendQueueMs"),
                    linkRttMs = stageMs("linkRttMs"),
                    networkRttEstimateMs = stageMs("networkRttEstimateMs"),
                    assemblyMs = stageMs("assemblyMs"),
                    jitterBufferMs = stageMs("jitterBufferMs"),
                    decodeMs = stageMs("decodeMs"),
                    renderMs = stageMs("renderMs"),
                    renderDrawMs = stageMs("renderDrawMs"),
                    audioPlayoutMs = rowAudioMs,
                    trackIndex = trackIndex,
                    captureOverwrittenTotal = row.optLong("captureOverwrittenTotal", 0L).coerceAtLeast(0L),
                    remoteAgeMs = remoteAgeMs,
                    stages = stages,
                    trackRef = if (sid.isNotBlank()) CohavoraLog.ref(sid) else "",
                ))
            }
        }
        return ParsedPipeline(rows, roomAudioPlayoutMs, roomAudioStage)
    }

    private fun parseStagesMap(metricsObj: JSONObject?): Map<String, PipelineStageMetric> {
        if (metricsObj == null) return emptyMap()
        val result = LinkedHashMap<String, PipelineStageMetric>(PIPELINE_STAGE_KEYS.size)
        for (key in PIPELINE_STAGE_KEYS) {
            val m = metricsObj.optJSONObject(key) ?: continue
            val availability = m.optString("availability", "unknown")
            val validValue = !m.isNull("value") && m.has("value")
            val rawVal = if (validValue) m.optDouble("value", -1.0) else -1.0
            val ms = if (availability == "valid" && rawVal.isFinite() && rawVal >= 0.0) rawVal else -1.0
            val count = if (m.isNull("sampleCount") || !m.has("sampleCount")) null else m.optLong("sampleCount")
            val resUs = if (m.isNull("resolutionUs") || !m.has("resolutionUs")) null else m.optLong("resolutionUs")
            result[key] = PipelineStageMetric(
                ms = ms,
                availability = availability,
                reason = m.optString("reason", "not_reported"),
                sampleCount = count,
                resolutionUs = resUs,
            )
        }
        return result
    }

    private fun mapNativeQualityTier(rawTier: Int): NetworkQualityTier =
        when (rawTier) {
            0 -> NetworkQualityTier.Excellent
            1 -> NetworkQualityTier.Good
            2 -> NetworkQualityTier.Fair
            3 -> NetworkQualityTier.Poor
            4 -> NetworkQualityTier.Critical
            else -> NetworkQualityTier.Unknown
        }

    internal companion object {
        const val MAX_HISTORY_POINTS = 30
        const val DIRECT_TELEMETRY_V4_BYTES = 64
        const val DIRECT_AUDIO_LEVEL_SLOT_BYTES = 16
        val PIPELINE_STAGE_KEYS = arrayOf(
            "captureMs", "encodeMs", "sendQueueMs", "linkRttMs", "networkRttEstimateMs",
            "assemblyMs", "jitterBufferMs", "decodeMs", "renderMs", "renderDrawMs", "audioPlayoutMs"
        )
    }
}
