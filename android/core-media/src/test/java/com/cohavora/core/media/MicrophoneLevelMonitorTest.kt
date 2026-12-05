// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger
import kotlin.math.PI
import kotlin.math.roundToInt
import kotlin.math.sin
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class MicrophoneLevelMonitorTest {

    @Test
    fun computeNormalizedLevelHandlesSilenceAndCountBounds() {
        val silence = ShortArray(480) { 0 }
        assertEquals(0f, MicrophoneLevelMonitor.computeNormalizedLevel(silence), 0.0001f)
        assertEquals(0f, MicrophoneLevelMonitor.computeNormalizedLevel(silence, 0), 0.0001f)
        assertEquals(0f, MicrophoneLevelMonitor.computeNormalizedLevel(shortArrayOf(), 10), 0.0001f)
    }

    @Test
    fun computeNormalizedLevelIncreasesWithSignalAndClampsToOne() {
        val quiet = ShortArray(480) { i ->
            (sin(2.0 * PI * 440.0 * i / 48_000.0) * 600.0).roundToInt().toShort()
        }
        val loud = ShortArray(480) { i ->
            (sin(2.0 * PI * 440.0 * i / 48_000.0) * 16000.0).roundToInt().toShort()
        }
        val qLevel = MicrophoneLevelMonitor.computeNormalizedLevel(quiet, 480)
        val lLevel = MicrophoneLevelMonitor.computeNormalizedLevel(loud, 480)

        assertTrue("Expected quiet level in (0.02, 0.25), got $qLevel", qLevel in 0.02f..0.25f)
        assertEquals(1.0f, lLevel, 0.0001f)
        assertTrue(lLevel > qLevel)
    }

    @Test
    fun emptyReadDoesNotReportLevelButSilentSamplesDo() {
        val secondRead = CountDownLatch(1)
        val allowSamples = CountDownLatch(1)
        val received = CountDownLatch(1)
        val levels = mutableListOf<Float>()
        val recorder = object : LevelRecorder {
            private var reads = 0
            override fun startRecording() = true
            override fun read(buffer: ShortArray): Int = when (++reads) {
                1 -> 0
                2 -> {
                    secondRead.countDown()
                    if (allowSamples.await(2, TimeUnit.SECONDS)) buffer.size else -1
                }
                else -> -1
            }
            override fun stop() = allowSamples.countDown()
            override fun release() = Unit
        }

        MicrophoneLevelMonitor(recorder, onLevel = {
            levels.add(it)
            received.countDown()
        }, onError = {}).startWorker().use {
            assertTrue(secondRead.await(2, TimeUnit.SECONDS))
            assertEquals(1L, received.count)
            allowSamples.countDown()
            assertTrue(received.await(2, TimeUnit.SECONDS))
        }
        assertEquals(listOf(0f), levels)
    }

    @Test
    fun closeIsIdempotentAndReleasesRecorderOnceAfterReadExits() {
        val enteredRead = CountDownLatch(1)
        val allowReadReturn = CountDownLatch(1)
        val readExited = CountDownLatch(1)
        val releaseCount = AtomicInteger(0)
        val releasedAfterReadExit = AtomicInteger(0)

        val fakeRecorder = object : LevelRecorder {
            override fun startRecording(): Boolean = true

            override fun read(buffer: ShortArray): Int {
                enteredRead.countDown()
                try {
                    val deadline = System.nanoTime() + TimeUnit.SECONDS.toNanos(2)
                    while (allowReadReturn.count > 0L && System.nanoTime() < deadline) {
                        try {
                            allowReadReturn.await(50, TimeUnit.MILLISECONDS)
                        } catch (_: InterruptedException) {
                            // Simulate native AudioRecord.read ignoring Java interrupt and exiting only after stop()
                        }
                    }
                    val exitAt = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(25)
                    while (System.nanoTime() < exitAt) {
                        Thread.yield()
                    }
                } finally {
                    readExited.countDown()
                }
                return -1
            }

            override fun stop() {
                allowReadReturn.countDown()
            }

            override fun release() {
                if (readExited.count == 0L) {
                    releasedAfterReadExit.incrementAndGet()
                }
                releaseCount.incrementAndGet()
            }
        }

        val monitor = MicrophoneLevelMonitor(fakeRecorder, onLevel = {}, onError = {}).startWorker()
        assertTrue(enteredRead.await(2, TimeUnit.SECONDS))

        monitor.close()
        monitor.close()

        assertEquals(1, releaseCount.get())
        assertEquals(1, releasedAfterReadExit.get())
    }
}
