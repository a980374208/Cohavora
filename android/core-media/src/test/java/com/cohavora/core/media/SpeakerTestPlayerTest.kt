// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.media.AudioDeviceInfo
import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AudioRoute
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicInteger
import java.util.concurrent.atomic.AtomicReference
import kotlin.math.abs
import kotlin.math.sqrt
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class SpeakerTestPlayerTest {

    @Test
    fun synthesizeTestTonePcmProducesExpectedLengthAndBoundedNoClipSamples() {
        val pcm = SpeakerTestPlayer.synthesizeTestTonePcm()
        val expectedSamples = SpeakerTestPlayer.SAMPLE_RATE * SpeakerTestPlayer.TOTAL_DURATION_MS / 1000
        assertEquals(expectedSamples, pcm.size)

        val maxAbs = pcm.maxOf { abs(it.toInt()) }
        val expectedPeak = (SpeakerTestPlayer.DEFAULT_AMPLITUDE * Short.MAX_VALUE).toInt()
        assertTrue("Expected audible peak near $expectedPeak, got $maxAbs", maxAbs in (expectedPeak - 200)..(expectedPeak + 50))

        val clamped = SpeakerTestPlayer.synthesizeTestTonePcm(amplitude = 5.0)
        val clampedPeak = clamped.maxOf { abs(it.toInt()) }
        assertTrue("Amplitude must be clamped below full-scale clipping, got $clampedPeak", clampedPeak <= (0.95 * Short.MAX_VALUE).toInt() + 1)

        assertEquals(0, SpeakerTestPlayer.synthesizeTestTonePcm(sampleRate = 0).size)
        val silent = SpeakerTestPlayer.synthesizeTestTonePcm(amplitude = 0.0)
        assertEquals(expectedSamples, silent.size)
        assertTrue(silent.all { it == 0.toShort() })
    }

    @Test
    fun synthesizeTestTonePcmAppliesSmoothFadeEdgesAndSilentGap() {
        val rate = SpeakerTestPlayer.SAMPLE_RATE
        val pcm = SpeakerTestPlayer.synthesizeTestTonePcm(sampleRate = rate)
        val firstLen = rate * SpeakerTestPlayer.FIRST_TONE_MS / 1000
        val gapLen = rate * SpeakerTestPlayer.GAP_MS / 1000
        val secondStart = firstLen + gapLen

        // Both head/tail and segment boundaries smoothly return to zero to prevent pops
        assertEquals(0.toShort(), pcm.first())
        assertEquals(0.toShort(), pcm[firstLen - 1])
        assertEquals(0.toShort(), pcm[secondStart])
        assertEquals(0.toShort(), pcm.last())

        // Middle gap segment is strictly silent
        for (i in firstLen until secondStart) {
            assertEquals("Gap sample at $i should be 0", 0.toShort(), pcm[i])
        }

        // First/last 5ms fade-in/fade-out edge peak is far smaller than the steady mid-section peak
        val edgeCount = rate * 5 / 1000
        val fadeInEdgePeak = pcm.slice(0 until edgeCount).maxOf { abs(it.toInt()) }
        val fadeOutEdgePeak = pcm.slice((pcm.size - edgeCount) until pcm.size).maxOf { abs(it.toInt()) }
        val firstMidPeak = pcm.slice((firstLen / 3) until (firstLen * 2 / 3)).maxOf { abs(it.toInt()) }
        val secondMidPeak = pcm.slice((secondStart + firstLen / 3) until (pcm.size - firstLen / 3)).maxOf { abs(it.toInt()) }
        assertTrue("Fade-in edge peak ($fadeInEdgePeak) should be < 20% of steady peak ($firstMidPeak)", fadeInEdgePeak < firstMidPeak / 5)
        assertTrue("Fade-out edge peak ($fadeOutEdgePeak) should be < 20% of steady peak ($secondMidPeak)", fadeOutEdgePeak < secondMidPeak / 5)

        // Both main tone sections have clear non-silent energy
        assertTrue("First tone RMS should be audible", rmsNormalized(pcm, firstLen / 4, firstLen / 2) > 0.12)
        assertTrue("Second tone RMS should be audible", rmsNormalized(pcm, secondStart + firstLen / 4, firstLen / 2) > 0.12)
    }

    @Test
    fun routeMatcherSelectsMatchingOutputsAndRejectsUnavailableRoutes() {
        val speaker = AudioOutputEndpoint(1, AudioDeviceInfo.TYPE_BUILTIN_SPEAKER, "Speaker")
        val earpiece = AudioOutputEndpoint(2, AudioDeviceInfo.TYPE_BUILTIN_EARPIECE, "Earpiece")
        val wired = AudioOutputEndpoint(3, AudioDeviceInfo.TYPE_USB_HEADSET, "USB Headset")
        val a2dp = AudioOutputEndpoint(4, AudioDeviceInfo.TYPE_BLUETOOTH_A2DP, "BT Media")
        val sco = AudioOutputEndpoint(5, AudioDeviceInfo.TYPE_BLUETOOTH_SCO, "BT Handsfree")
        val ble = AudioOutputEndpoint(6, AudioDeviceInfo.TYPE_BLE_HEADSET, "BLE Headset")
        val telephony = AudioOutputEndpoint(7, AudioDeviceInfo.TYPE_TELEPHONY, "Modem")

        assertEquals(speaker, SpeakerRouteMatcher.selectEndpoint(AudioRoute.Speaker, listOf(earpiece, speaker)))
        assertNull(SpeakerRouteMatcher.selectEndpoint(AudioRoute.Speaker, listOf(earpiece, wired)))

        // Media-only Bluetooth A2DP must not impersonate the call Bluetooth SCO route
        assertNull(SpeakerRouteMatcher.selectEndpoint(AudioRoute.BluetoothSco, listOf(speaker, a2dp)))
        assertEquals(sco, SpeakerRouteMatcher.selectEndpoint(AudioRoute.BluetoothSco, listOf(speaker, a2dp, sco)))
        assertEquals(ble, SpeakerRouteMatcher.selectEndpoint(AudioRoute.BluetoothSco, listOf(speaker, ble)))

        // Earpiece prefers built-in earpiece, falls back to wired/USB headset if absent, and is unavailable if neither exists
        assertEquals(earpiece, SpeakerRouteMatcher.selectEndpoint(AudioRoute.Earpiece, listOf(wired, earpiece)))
        assertEquals(wired, SpeakerRouteMatcher.selectEndpoint(AudioRoute.Earpiece, listOf(speaker, wired)))
        assertNull(SpeakerRouteMatcher.selectEndpoint(AudioRoute.Earpiece, listOf(speaker)))

        // SystemDefault excludes TELEPHONY
        assertNull(SpeakerRouteMatcher.selectEndpoint(AudioRoute.SystemDefault, listOf(telephony)))
        assertEquals(speaker, SpeakerRouteMatcher.selectEndpoint(AudioRoute.SystemDefault, listOf(telephony, speaker)))

        AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            assertTrue(SpeakerRouteMatcher.unavailableReason(AudioRoute.BluetoothSco, listOf(speaker)).contains("蓝牙"))
            assertTrue(SpeakerRouteMatcher.unavailableReason(AudioRoute.SystemDefault, emptyList()).contains("输出设备"))
        }
        AppLocale.withLanguageForTest(AppLanguage.English) {
            assertTrue(SpeakerRouteMatcher.unavailableReason(AudioRoute.BluetoothSco, listOf(speaker)).contains("Bluetooth"))
            assertTrue(SpeakerRouteMatcher.unavailableReason(AudioRoute.SystemDefault, emptyList()).contains("output device"))
        }
    }

    @Test
    fun playbackCompletesAutomaticallyReleasesOnceAndRestoresBeforeCallback() {
        val completed = CountDownLatch(1)
        val endpointRef = AtomicReference<Int?>()
        val errorRef = AtomicReference<String?>()
        val releaseCount = AtomicInteger(0)
        val restoreCount = AtomicInteger(0)
        val restoredBeforeCallback = AtomicBoolean(false)
        val pcm = ShortArray(2048) { 1000 }

        val backend = object : SpeakerPlaybackBackend {
            override fun precheck(route: AudioRoute): String? = null
            override fun prepare(
                route: AudioRoute,
                cancelled: AtomicBoolean,
                cancelSignal: CountDownLatch
            ): SpeakerSessionPrep {
                var writtenFrames = 0L
                val sink = object : SpeakerToneSink {
                    override fun play(): Boolean = true
                    override fun write(samples: ShortArray, offset: Int, count: Int): Int {
                        writtenFrames += count
                        return count
                    }
                    override fun routedDeviceId(): Int = 42
                    override fun playbackHeadFrames(): Long = writtenFrames
                    override fun stop() = Unit
                    override fun release() { releaseCount.incrementAndGet() }
                }
                return SpeakerSessionPrep.Ready(
                    sink = sink,
                    fallbackEndpointId = 7,
                    drainTimeoutMs = 100L,
                    restore = { restoreCount.incrementAndGet() }
                )
            }
        }

        val player = SpeakerTestPlayer(backend) { pcm }
        val started = player.start(
            route = AudioRoute.Speaker,
            onCompleted = { ep ->
                endpointRef.set(ep)
                restoredBeforeCallback.set(releaseCount.get() == 1 && restoreCount.get() == 1)
                completed.countDown()
            },
            onError = { err ->
                errorRef.set(err)
                completed.countDown()
            }
        )

        assertTrue(started)
        assertTrue(completed.await(2, TimeUnit.SECONDS))
        assertNull(errorRef.get())
        assertEquals(42, endpointRef.get())
        assertTrue("Release and restore should finish before completion callback", restoredBeforeCallback.get())
        assertEquals(1, releaseCount.get())
        assertEquals(1, restoreCount.get())
        assertFalse(player.isPlaying)
    }

    @Test
    fun stopIsIdempotentInterruptsBlockedWriteAndSuppressesCallbacks() {
        val enteredWrite = CountDownLatch(1)
        val unblockWrite = CountDownLatch(1)
        val releaseCount = AtomicInteger(0)
        val restoreCount = AtomicInteger(0)
        val callbackCount = AtomicInteger(0)

        val backend = object : SpeakerPlaybackBackend {
            override fun precheck(route: AudioRoute): String? = null
            override fun prepare(
                route: AudioRoute,
                cancelled: AtomicBoolean,
                cancelSignal: CountDownLatch
            ): SpeakerSessionPrep {
                val sink = object : SpeakerToneSink {
                    override fun play(): Boolean = true
                    override fun write(samples: ShortArray, offset: Int, count: Int): Int {
                        enteredWrite.countDown()
                        unblockWrite.await(2, TimeUnit.SECONDS)
                        return -1
                    }
                    override fun routedDeviceId(): Int = 11
                    override fun playbackHeadFrames(): Long = 0L
                    override fun stop() { unblockWrite.countDown() }
                    override fun release() { releaseCount.incrementAndGet() }
                }
                return SpeakerSessionPrep.Ready(
                    sink = sink,
                    fallbackEndpointId = 11,
                    drainTimeoutMs = 100L,
                    restore = { restoreCount.incrementAndGet() }
                )
            }
        }

        val player = SpeakerTestPlayer(backend) { ShortArray(4096) { 500 } }
        assertTrue(
            player.start(
                route = AudioRoute.Speaker,
                onCompleted = { callbackCount.incrementAndGet() },
                onError = { callbackCount.incrementAndGet() }
            )
        )
        assertTrue(enteredWrite.await(2, TimeUnit.SECONDS))

        player.stop()
        player.stop()

        assertFalse(player.isPlaying)
        assertEquals(1, releaseCount.get())
        assertEquals(1, restoreCount.get())
        assertEquals(0, callbackCount.get())
    }

    @Test
    fun precheckAndWriteErrorsReportFailureWithoutFakingSuccess() {
        val precheckErr = AtomicReference<String?>()
        val precheckDone = AtomicBoolean(false)
        val failingPrecheckBackend = object : SpeakerPlaybackBackend {
            override fun precheck(route: AudioRoute): String = "未检测到已连接的蓝牙通话耳机"
            override fun prepare(route: AudioRoute, cancelled: AtomicBoolean, cancelSignal: CountDownLatch): SpeakerSessionPrep =
                error("prepare should not be invoked when precheck fails")
        }
        val player1 = SpeakerTestPlayer(failingPrecheckBackend)
        assertFalse(
            player1.start(
                route = AudioRoute.BluetoothSco,
                onCompleted = { precheckDone.set(true) },
                onError = { precheckErr.set(it) }
            )
        )
        assertFalse(precheckDone.get())
        assertNotNull(precheckErr.get())
        assertTrue(precheckErr.get()!!.contains("蓝牙"))

        val errLatch = CountDownLatch(1)
        val writeErr = AtomicReference<String?>()
        val completedCalled = AtomicBoolean(false)
        val releaseCount = AtomicInteger(0)
        val restoreCount = AtomicInteger(0)
        val failingWriteBackend = object : SpeakerPlaybackBackend {
            override fun precheck(route: AudioRoute): String? = null
            override fun prepare(route: AudioRoute, cancelled: AtomicBoolean, cancelSignal: CountDownLatch): SpeakerSessionPrep {
                val sink = object : SpeakerToneSink {
                    override fun play(): Boolean = true
                    override fun write(samples: ShortArray, offset: Int, count: Int): Int = -3
                    override fun routedDeviceId(): Int? = null
                    override fun playbackHeadFrames(): Long = 0L
                    override fun stop() = Unit
                    override fun release() { releaseCount.incrementAndGet() }
                }
                return SpeakerSessionPrep.Ready(sink, 1, 50L) { restoreCount.incrementAndGet() }
            }
        }
        val player2 = SpeakerTestPlayer(failingWriteBackend) { ShortArray(1024) { 100 } }
        assertTrue(
            player2.start(
                route = AudioRoute.Speaker,
                onCompleted = { completedCalled.set(true); errLatch.countDown() },
                onError = { writeErr.set(it); errLatch.countDown() }
            )
        )
        assertTrue(errLatch.await(2, TimeUnit.SECONDS))
        assertFalse(completedCalled.get())
        assertTrue(writeErr.get().orEmpty().contains("-3"))
        assertEquals(1, releaseCount.get())
        assertEquals(1, restoreCount.get())
    }

    @Test
    fun prejoinSpeakerStatusTransitionsCoverUncheckedVerifiedStaleUnavailableAndFailed() {
        val speaker = AudioOutputEndpoint(10, AudioDeviceInfo.TYPE_BUILTIN_SPEAKER, "Speaker")
        val earpiece = AudioOutputEndpoint(20, AudioDeviceInfo.TYPE_BUILTIN_EARPIECE, "Earpiece")
        val btSco = AudioOutputEndpoint(30, AudioDeviceInfo.TYPE_BLUETOOTH_SCO, "BT")
        val baseOutputs = listOf(speaker, earpiece)
        val t0 = 10_000L

        // Not tested yet: stays Unchecked when devices exist, or Unavailable if no matching device
        assertEquals(
            PrejoinDeviceChecks.Status.Unchecked,
            PrejoinDeviceChecks.evaluateSpeakerForTest(null, t0, baseOutputs, AudioRoute.Speaker)
        )
        assertEquals(
            PrejoinDeviceChecks.Status.Unavailable,
            PrejoinDeviceChecks.evaluateSpeakerForTest(null, t0, baseOutputs, AudioRoute.BluetoothSco)
        )

        // Test succeeded: same route and device within validity window -> Verified
        val verifiedObs = PrejoinDeviceChecks.SpeakerObservation(
            endpoint = speaker.id,
            outputs = baseOutputs.map { it.id }.toSet(),
            route = AudioRoute.Speaker,
            atMs = t0
        )
        assertEquals(
            PrejoinDeviceChecks.Status.Verified,
            PrejoinDeviceChecks.evaluateSpeakerForTest(verifiedObs, t0 + 1_000L, baseOutputs, AudioRoute.Speaker)
        )
        assertEquals(
            PrejoinDeviceChecks.Status.Verified,
            PrejoinDeviceChecks.evaluateSpeakerForTest(
                verifiedObs,
                t0 + PrejoinDeviceChecks.VALIDITY_WINDOW_MS - 1L,
                baseOutputs,
                AudioRoute.Speaker
            )
        )

        // Beyond 5-minute validity window -> Stale
        assertEquals(
            PrejoinDeviceChecks.Status.Stale,
            PrejoinDeviceChecks.evaluateSpeakerForTest(
                verifiedObs,
                t0 + PrejoinDeviceChecks.VALIDITY_WINDOW_MS,
                baseOutputs,
                AudioRoute.Speaker
            )
        )

        // Switching audio route -> Stale (or Unavailable if target route has no device)
        assertEquals(
            PrejoinDeviceChecks.Status.Stale,
            PrejoinDeviceChecks.evaluateSpeakerForTest(verifiedObs, t0 + 1_000L, baseOutputs, AudioRoute.Earpiece)
        )
        assertEquals(
            PrejoinDeviceChecks.Status.Unavailable,
            PrejoinDeviceChecks.evaluateSpeakerForTest(verifiedObs, t0 + 1_000L, baseOutputs, AudioRoute.BluetoothSco)
        )

        // Peripheral hot-plug changing output set -> Stale; unplugging Bluetooth leaving no matching endpoint -> Unavailable
        val btOutputs = listOf(speaker, earpiece, btSco)
        val btVerifiedObs = PrejoinDeviceChecks.SpeakerObservation(
            endpoint = btSco.id,
            outputs = btOutputs.map { it.id }.toSet(),
            route = AudioRoute.BluetoothSco,
            atMs = t0
        )
        assertEquals(
            PrejoinDeviceChecks.Status.Verified,
            PrejoinDeviceChecks.evaluateSpeakerForTest(btVerifiedObs, t0 + 500L, btOutputs, AudioRoute.BluetoothSco)
        )
        assertEquals(
            PrejoinDeviceChecks.Status.Unavailable,
            PrejoinDeviceChecks.evaluateSpeakerForTest(btVerifiedObs, t0 + 1_000L, baseOutputs, AudioRoute.BluetoothSco)
        )
        assertEquals(
            PrejoinDeviceChecks.Status.Stale,
            PrejoinDeviceChecks.evaluateSpeakerForTest(verifiedObs, t0 + 1_000L, btOutputs, AudioRoute.Speaker)
        )

        // Test failed (endpoint = null): stays Failed within validity window on same device, becomes Stale when switching route
        val failedObs = PrejoinDeviceChecks.SpeakerObservation(
            endpoint = null,
            outputs = baseOutputs.map { it.id }.toSet(),
            route = AudioRoute.Speaker,
            atMs = t0
        )
        assertEquals(
            PrejoinDeviceChecks.Status.Failed,
            PrejoinDeviceChecks.evaluateSpeakerForTest(failedObs, t0 + 1_000L, baseOutputs, AudioRoute.Speaker)
        )
        assertEquals(
            PrejoinDeviceChecks.Status.Stale,
            PrejoinDeviceChecks.evaluateSpeakerForTest(failedObs, t0 + 1_000L, baseOutputs, AudioRoute.Earpiece)
        )
    }

    private fun rmsNormalized(samples: ShortArray, start: Int, count: Int): Double {
        var sumSq = 0.0
        for (i in start until (start + count)) {
            val v = samples[i].toDouble() / 32768.0
            sumSq += v * v
        }
        return sqrt(sumSq / count)
    }
}
