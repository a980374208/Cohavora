// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.NetworkQualityTier
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class QosStatsTrackerTest {

    @Test
    fun computesWindowedBitratesLossConcealmentAndCapsHistoryAt30() {
        val tracker = QosStatsTracker()
        assertNull(tracker.ingestRawJson("{broken-json"))

        val firstJson = """
            {
              "timestampMs": 1000,
              "rttMs": 28.5,
              "jitterMs": 3.4,
              "packetLossPercent": 0.5,
              "totalBytesSent": 100000,
              "totalBytesReceived": 200000,
              "availableOutgoingBitrateBps": 3500000.0,
              "inboundPacketsReceived": 1000,
              "inboundPacketsLost": 5,
              "outboundPacketsSent": 800,
              "retransmittedPacketsSent": 2,
              "videoSendWidth": 1280,
              "videoSendHeight": 720,
              "videoSendFps": 30.0,
              "videoRecvWidth": 1920,
              "videoRecvHeight": 1080,
              "videoRecvFps": 29.8,
              "videoFreezeCount": 0,
              "videoFramesDropped": 1,
              "audioJitterBufferDelayMs": 16.5,
              "audioConcealedSamples": 200,
              "audioTotalSamples": 48000,
              "powerEfficientEncoder": true,
              "powerEfficientDecoder": true,
              "peerConnectionCount": 2,
              "videoEncoderImpl": "AMediaCodec",
              "videoDecoderImpl": "AMediaCodec",
              "videoSendCodec": "H264",
              "videoRecvCodec": "H264",
              "audioCodec": "opus",
              "qualityLimitationReason": "none",
              "transportProtocol": "udp"
            }
        """.trimIndent()
        val m1 = tracker.ingestRawJson(firstJson)!!
        assertTrue(m1.available)
        assertEquals(NetworkQualityTier.Excellent, m1.qualityTier)
        assertEquals(28.5, m1.rttMs, 0.01)
        assertEquals(3500, m1.availableOutgoingKbps)
        assertEquals("1280x720", m1.videoSendResolution)
        assertEquals("1920x1080", m1.videoRecvResolution)
        assertTrue(m1.hardwareEncoder)
        assertTrue(m1.hardwareDecoder)
        assertEquals("udp", m1.transportProtocol)
        assertEquals(1, m1.history.size)

        // Second sample +2000ms: +250,000B sent (=1000 kbps), +500,000B recv (=2000 kbps), loss delta = 5 / (95 + 5) = 5.0% -> Fair
        val secondJson = """
            {
              "timestampMs": 3000,
              "rttMs": 140.0,
              "jitterMs": 9.1,
              "packetLossPercent": 1.0,
              "totalBytesSent": 350000,
              "totalBytesReceived": 700000,
              "availableOutgoingBitrateBps": 2800000.0,
              "inboundPacketsReceived": 1095,
              "inboundPacketsLost": 10,
              "audioJitterBufferDelayMs": 22.0,
              "audioConcealedSamples": 680,
              "audioTotalSamples": 96000
            }
        """.trimIndent()
        val m2 = tracker.ingestRawJson(secondJson)!!
        assertEquals(1000, m2.uplinkKbps)
        assertEquals(2000, m2.downlinkKbps)
        assertEquals(5.0, m2.packetLossPercent, 0.05)
        assertEquals(1.0, m2.audioConcealmentPercent, 0.05)
        assertEquals(NetworkQualityTier.Fair, m2.qualityTier)
        assertEquals(2, m2.history.size)

        for (i in 3..35) {
            val ts = 1000L + i * 2000L
            tracker.ingestRawJson(
                """{"timestampMs":$ts,"rttMs":400.0,"packetLossPercent":12.0,"totalBytesSent":${350000 + i * 1000},"totalBytesReceived":${700000 + i * 2000}}"""
            )
        }
        val mLast = tracker.ingestRawJson(
            """{"timestampMs":80000,"rttMs":420.0,"packetLossPercent":12.0,"totalBytesSent":400000,"totalBytesReceived":800000}"""
        )!!
        assertEquals(NetworkQualityTier.Poor, mLast.qualityTier)
        assertEquals(30, mLast.history.size)

        tracker.reset()
        val afterReset = tracker.ingestRawJson("""{"timestampMs":90000,"rttMs":-1.0,"packetLossPercent":-1.0}""")!!
        assertEquals(NetworkQualityTier.Unknown, afterReset.qualityTier)
        assertEquals(1, afterReset.history.size)
    }
}
