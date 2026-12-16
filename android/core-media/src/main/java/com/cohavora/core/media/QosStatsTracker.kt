// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.MeetingQosMetrics
import com.cohavora.core.model.NetworkQualityTier
import com.cohavora.core.model.QosHistorySample
import com.cohavora.core.model.PipelineLatencySample
import com.cohavora.core.model.PipelineStageMetric
import com.cohavora.kernel.CohavoraLog
import java.util.concurrent.TimeUnit
import kotlin.math.roundToInt
import org.json.JSONArray
import org.json.JSONObject

/**
 * Incremental bitrate, packet loss, and audio concealment rate calculator based on cumulative C++ Kernel `roomStatsJson` metrics;
 * maintains up to 30 samples (~60s) for line trend charts in the in-meeting QoS panel.
 */
class QosStatsTracker {
    private var prevTimestampMs: Long = 0L
    private var prevBytesSent: Long = 0L
    private var prevBytesReceived: Long = 0L
    private var prevHasInboundPackets: Boolean = false
    private var prevPacketsReceived: Long = 0L
    private var prevPacketsLost: Long = 0L
    private var prevHasAudioSamples: Boolean = false
    private var prevAudioConcealed: Long = 0L
    private var prevAudioTotal: Long = 0L
    private var lastValidUpKbps: Int = -1
    private var lastValidDownKbps: Int = -1
    private var lastValidLossPct: Double = -1.0
    private var lastValidConcealmentPct: Double = -1.0
    private val history = ArrayDeque<QosHistorySample>(MAX_HISTORY_POINTS)

    @Synchronized
    fun reset() {
        prevTimestampMs = 0L
        prevBytesSent = 0L
        prevBytesReceived = 0L
        prevHasInboundPackets = false
        prevPacketsReceived = 0L
        prevPacketsLost = 0L
        prevHasAudioSamples = false
        prevAudioConcealed = 0L
        prevAudioTotal = 0L
        lastValidUpKbps = -1
        lastValidDownKbps = -1
        lastValidLossPct = -1.0
        lastValidConcealmentPct = -1.0
        history.clear()
    }

    @Synchronized
    fun ingestRawJson(rawJson: String): MeetingQosMetrics? {
        val obj = runCatching { JSONObject(rawJson) }.getOrNull() ?: return null
        val wallTs = obj.optLong("timestampMs", 0L)
        val nativeTs = obj.optLong("nativeTimestampMs", 0L)
        val ts = when {
            nativeTs > 0L -> nativeTs
            wallTs > 0L -> wallTs
            else -> TimeUnit.NANOSECONDS.toMillis(System.nanoTime())
        }
        val historyTs = if (wallTs > 0L) wallTs else ts

        val rttMs = obj.optDouble("rttMs", -1.0).let { if (it.isFinite() && it >= 0.0) it else -1.0 }
        val jitterMs = obj.optDouble("jitterMs", -1.0).let { if (it.isFinite() && it >= 0.0) it else -1.0 }
        val snapshotLossPct = obj.optDouble("packetLossPercent", -1.0).let {
            if (it.isFinite() && it >= 0.0) it.coerceIn(0.0, 100.0) else -1.0
        }
        val bytesSent = obj.optLong("totalBytesSent", 0L).coerceAtLeast(0L)
        val bytesRecv = obj.optLong("totalBytesReceived", 0L).coerceAtLeast(0L)
        val availBps = obj.optDouble("availableOutgoingBitrateBps", -1.0)
        val packetsRecv = obj.optLong("inboundPacketsReceived", 0L).coerceAtLeast(0L)
        val packetsLost = obj.optLong("inboundPacketsLost", 0L).coerceAtLeast(0L)
        val retransSent = obj.optLong("retransmittedPacketsSent", 0L).coerceAtLeast(0L)

        val sendW = obj.optInt("videoSendWidth", 0)
        val sendH = obj.optInt("videoSendHeight", 0)
        val sendFps = obj.optDouble("videoSendFps", 0.0).let { if (it.isFinite() && it >= 0.0) it else 0.0 }
        val recvW = obj.optInt("videoRecvWidth", 0)
        val recvH = obj.optInt("videoRecvHeight", 0)
        val recvFps = obj.optDouble("videoRecvFps", 0.0).let { if (it.isFinite() && it >= 0.0) it else 0.0 }
        val freezeCount = obj.optInt("videoFreezeCount", 0).coerceAtLeast(0)
        val droppedFrames = obj.optInt("videoFramesDropped", 0).coerceAtLeast(0)

        val rawAudioJbMs = obj.optDouble("audioJitterBufferDelayMs", -1.0).let {
            if (it.isFinite() && it >= 0.0) it else -1.0
        }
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

        val hasNativeV2 = obj.has("windowReady") || obj.has("uplinkKbps") || obj.has("qualityTier")
        val upKbps: Int
        val downKbps: Int
        val windowLossPct: Double
        val audioJbMs: Double
        val concealmentPct: Double
        val windowReady: Boolean
        val statsCachedReport: Boolean
        val tier: NetworkQualityTier

        if (hasNativeV2) {
            statsCachedReport = obj.optBoolean("statsCachedReport", false)
            windowReady = obj.optBoolean("windowReady", false)
            val v2Up = obj.optDouble("uplinkKbps", -1.0)
            val v2Down = obj.optDouble("downlinkKbps", -1.0)
            val v2Loss = obj.optDouble("windowPacketLossPercent", -1.0)
            val v2Jb = obj.optDouble("windowAudioJitterBufferDelayMs", -1.0)
            val v2Conceal = obj.optDouble("windowAudioConcealmentPercent", -1.0)
            upKbps = if (v2Up.isFinite() && v2Up >= 0.0) v2Up.roundToInt() else -1
            downKbps = if (v2Down.isFinite() && v2Down >= 0.0) v2Down.roundToInt() else -1
            windowLossPct = if (v2Loss.isFinite() && v2Loss >= 0.0) v2Loss.coerceIn(0.0, 100.0) else -1.0
            audioJbMs = if (obj.has("windowAudioJitterBufferDelayMs")) {
                if (v2Jb.isFinite() && v2Jb >= 0.0) v2Jb else -1.0
            } else {
                rawAudioJbMs
            }
            concealmentPct = if (v2Conceal.isFinite() && v2Conceal >= 0.0) v2Conceal.coerceIn(0.0, 100.0) else -1.0
            tier = if (obj.has("qualityTier")) {
                mapNativeQualityTier(obj.optInt("qualityTier", -1), rttMs, windowLossPct)
            } else {
                classifyQuality(rttMs, windowLossPct)
            }
        } else {
            val hasInboundPacketFields = obj.has("inboundPacketsReceived") || obj.has("inboundPacketsLost")
            val hasAudioSampleFields = obj.has("audioConcealedSamples") || obj.has("audioTotalSamples")
            val cached = prevTimestampMs > 0L && ts == prevTimestampMs
            statsCachedReport = cached
            audioJbMs = rawAudioJbMs

            if (cached) {
                windowReady = lastValidUpKbps >= 0 || lastValidDownKbps >= 0 ||
                    lastValidLossPct >= 0.0 || lastValidConcealmentPct >= 0.0
                upKbps = lastValidUpKbps
                downKbps = lastValidDownKbps
                windowLossPct = if (hasInboundPacketFields) lastValidLossPct else snapshotLossPct
                concealmentPct = lastValidConcealmentPct
            } else {
                var nextUp = -1
                var nextDown = -1
                var nextLoss = if (hasInboundPacketFields) -1.0 else snapshotLossPct
                var nextConceal = -1.0
                var ready = false

                val deltaMs = ts - prevTimestampMs
                if (prevTimestampMs > 0L && deltaMs in 1L..MAX_WINDOW_MS) {
                    ready = true
                    val deltaSec = deltaMs / 1000.0
                    if (deltaSec > 0.05) {
                        if (bytesSent >= prevBytesSent) {
                            nextUp = (((bytesSent - prevBytesSent) * 8.0) / deltaSec / 1000.0).toInt().coerceAtLeast(0)
                        }
                        if (bytesRecv >= prevBytesReceived) {
                            nextDown = (((bytesRecv - prevBytesReceived) * 8.0) / deltaSec / 1000.0).toInt().coerceAtLeast(0)
                        }
                    }
                    if (hasInboundPacketFields && prevHasInboundPackets &&
                        packetsRecv >= prevPacketsReceived && packetsLost >= prevPacketsLost
                    ) {
                        val dRecv = packetsRecv - prevPacketsReceived
                        val dLost = packetsLost - prevPacketsLost
                        val dTotal = dRecv + dLost
                        if (dTotal > 0L) {
                            nextLoss = ((dLost.toDouble() * 100.0) / dTotal.toDouble()).coerceIn(0.0, 100.0)
                        }
                    }
                    if (hasAudioSampleFields && prevHasAudioSamples &&
                        audioTotal > prevAudioTotal && audioConcealed >= prevAudioConcealed
                    ) {
                        val dAudioTotal = audioTotal - prevAudioTotal
                        val dAudioConcealed = audioConcealed - prevAudioConcealed
                        nextConceal = ((dAudioConcealed.toDouble() * 100.0) / dAudioTotal.toDouble()).coerceIn(0.0, 100.0)
                    }
                }

                prevTimestampMs = ts
                prevBytesSent = bytesSent
                prevBytesReceived = bytesRecv
                prevHasInboundPackets = hasInboundPacketFields
                prevPacketsReceived = packetsRecv
                prevPacketsLost = packetsLost
                prevHasAudioSamples = hasAudioSampleFields
                prevAudioConcealed = audioConcealed
                prevAudioTotal = audioTotal
                lastValidUpKbps = nextUp
                lastValidDownKbps = nextDown
                lastValidLossPct = nextLoss
                lastValidConcealmentPct = nextConceal

                upKbps = nextUp
                downKbps = nextDown
                windowLossPct = nextLoss
                concealmentPct = nextConceal
                windowReady = ready
            }
            tier = classifyQuality(rttMs, windowLossPct)
        }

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
            pipelineLatency = parsedPipeline.rows,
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
                        trackRef = CohavoraLog.ref(sid),
                    ))
                }
            }
        }
        val audioPlayout = entries?.optJSONObject(0)?.optDouble("audioPlayoutMs", -1.0)
            ?.takeIf { it.isFinite() && it >= 0.0 } ?: -1.0
        return ParsedPipeline(pipeline, audioPlayout, null)
    }

    private fun parsePipelineV2(entries: JSONArray): ParsedPipeline {
        var roomAudioPlayoutMs = -1.0
        var roomAudioStage: PipelineStageMetric? = null
        val rows = buildList {
            for (index in 0 until minOf(entries.length(), 32)) {
                val row = entries.optJSONObject(index) ?: continue
                val metricsObj = row.optJSONObject("metrics")
                val stages = parseStagesMap(metricsObj)
                val rowAudioStage = stages["audioPlayoutMs"]
                val rowAudioMs = rowAudioStage?.ms?.takeIf { it >= 0.0 }
                    ?: row.optDouble("audioPlayoutMs", -1.0).takeIf { it.isFinite() && it >= 0.0 }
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
                if (trackIndex <= 0L && !row.has("local")) continue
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

    private fun mapNativeQualityTier(rawTier: Int, rttMs: Double, lossPct: Double): NetworkQualityTier =
        when (rawTier) {
            0 -> NetworkQualityTier.Excellent
            1 -> NetworkQualityTier.Good
            2 -> NetworkQualityTier.Fair
            3, 4 -> NetworkQualityTier.Poor
            -1, 255 -> NetworkQualityTier.Unknown
            else -> classifyQuality(rttMs, lossPct)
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
        const val MAX_WINDOW_MS = 6_000L
        val PIPELINE_STAGE_KEYS = arrayOf(
            "captureMs", "encodeMs", "sendQueueMs", "linkRttMs", "networkRttEstimateMs",
            "assemblyMs", "jitterBufferMs", "decodeMs", "renderMs", "renderDrawMs", "audioPlayoutMs"
        )
    }
}
