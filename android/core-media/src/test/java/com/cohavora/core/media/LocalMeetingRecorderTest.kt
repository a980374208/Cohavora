// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.kernel.LocalMeetingRecorderNative
import java.io.IOException
import java.nio.ByteBuffer
import java.nio.ByteOrder
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class LocalMeetingRecorderTest {

    @Rule
    @JvmField
    val tempFolder = TemporaryFolder()

    @Test
    fun startAndStopWritesValidRiffWaveHeaderAndMixesResampledAudio() {
        var nowMs = 1_700_000_000_000L
        val recorder = LocalMeetingRecorder(maxRetainedFiles = 5, clockMs = { nowMs })
        assertTrue(recorder.isUsingNativeBackend())
        val recDir = tempFolder.newFolder("recordings")

        val file = recorder.startForTesting(
            recordingsDir = recDir,
            meetingCode = "842 910?token=eyJabc.def.ghi",
            enableTimer = false
        )
        assertTrue(recorder.isActive())
        assertTrue(file.name.endsWith(".wav"))
        assertFalse(file.name.contains("eyJabc"))

        // Local 48kHz Mono 10ms = 480 samples (amplitude +10_000)
        val localFrame = ShortArray(480) { 10_000 }
        // Remote 16kHz Stereo 10ms = 160 * 2 = 320 samples (amplitude +25_000; after resampling to 48kHz and mixing, should clamp to 32_767)
        val remoteFrame = ShortArray(320) { 25_000 }

        recorder.feedLocalPcm(localFrame, 48_000, 1)
        recorder.feedRemotePcm("TR_audio_2", remoteFrame, 16_000, 2)
        val flushedFrames = recorder.flushPendingFrameForTesting()
        assertEquals(1, flushedFrames)

        nowMs += 3_200L
        assertEquals(3L, recorder.elapsedSeconds())

        val result = recorder.stop()
        assertNotNull(result)
        assertFalse(recorder.isActive())
        assertEquals(480L * 2L, result!!.bytesWritten)
        assertEquals(44L + result.bytesWritten, result.file.length())

        val bytes = result.file.readBytes()
        assertEquals("RIFF", String(bytes, 0, 4, Charsets.US_ASCII))
        assertEquals("WAVE", String(bytes, 8, 4, Charsets.US_ASCII))
        assertEquals("fmt ", String(bytes, 12, 4, Charsets.US_ASCII))
        assertEquals("data", String(bytes, 36, 4, Charsets.US_ASCII))

        val bb = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
        assertEquals(36 + result.bytesWritten.toInt(), bb.getInt(4))
        assertEquals(16, bb.getInt(16)) // PCM subchunk size
        assertEquals(1.toShort(), bb.getShort(20)) // AudioFormat = PCM
        assertEquals(1.toShort(), bb.getShort(22)) // Mono
        assertEquals(48_000, bb.getInt(24)) // SampleRate
        assertEquals(96_000, bb.getInt(28)) // ByteRate
        assertEquals(2.toShort(), bb.getShort(32)) // BlockAlign
        assertEquals(16.toShort(), bb.getShort(34)) // BitsPerSample
        assertEquals(result.bytesWritten.toInt(), bb.getInt(40))

        // Verify the first mixed frame clamps to Short.MAX_VALUE without integer wrap-around overflow
        val firstSample = bb.getShort(44).toInt()
        assertEquals(Short.MAX_VALUE.toInt(), firstSample)
    }

    @Test
    fun maxRetainedFilesPrunesOldestRecordings() {
        var nowMs = 1_700_000_000_000L
        val recorder = LocalMeetingRecorder(maxRetainedFiles = 3, clockMs = { nowMs })
        assertTrue(recorder.isUsingNativeBackend())
        val recDir = tempFolder.newFolder("rec-rotate")

        val created = mutableListOf<java.io.File>()
        repeat(5) { idx ->
            nowMs += 2_000L
            val f = recorder.startForTesting(recDir, "code-$idx", enableTimer = false)
            recorder.feedLocalPcm(ShortArray(480) { 1000 }, 48_000, 1)
            recorder.stop()
            f.setLastModified(nowMs)
            created.add(f)
        }

        val remaining = recDir.listFiles { f -> f.isFile && f.name.endsWith(".wav") }?.toList().orEmpty()
        assertEquals(3, remaining.size)
        assertFalse(created[0].exists())
        assertFalse(created[1].exists())
        assertTrue(created[2].exists())
        assertTrue(created[3].exists())
        assertTrue(created[4].exists())
    }

    @Test
    fun pauseAndResumeSkipsPausedAudioAndFreezesElapsedTime() {
        var nowMs = 1_700_000_000_000L
        val recorder = LocalMeetingRecorder(maxRetainedFiles = 5, clockMs = { nowMs })
        assertTrue(recorder.isUsingNativeBackend())
        val recDir = tempFolder.newFolder("rec-pause")

        recorder.startForTesting(recDir, "room-pause", enableTimer = false)
        recorder.feedLocalPcm(ShortArray(480) { 4_000 }, 48_000, 1)
        assertEquals(1, recorder.flushPendingFrameForTesting())

        nowMs += 2_000L
        assertEquals(2L, recorder.elapsedSeconds())
        assertTrue(recorder.pause())
        assertTrue(recorder.isPaused())
        assertFalse(recorder.pause())

        // Audio and wall-clock time fed while paused must not be counted
        nowMs += 5_000L
        recorder.feedLocalPcm(ShortArray(480) { 9_000 }, 48_000, 1)
        assertEquals(0, recorder.flushPendingFrameForTesting())
        assertEquals(2L, recorder.elapsedSeconds())

        assertTrue(recorder.resume())
        assertFalse(recorder.isPaused())
        nowMs += 1_000L
        assertEquals(3L, recorder.elapsedSeconds())

        recorder.feedLocalPcm(ShortArray(480) { 6_000 }, 48_000, 1)
        assertEquals(1, recorder.flushPendingFrameForTesting())

        val result = recorder.stop()
        assertNotNull(result)
        assertEquals(2L * 480L * 2L, result!!.bytesWritten)
        assertEquals(44L + result.bytesWritten, result.file.length())
        assertEquals(3_000L, result.durationMs)
    }

    @Test
    fun nativeBridgeRoutesLifecycleFeedsAndReleasesHandleOnStop() {
        var nowMs = 1_700_000_000_000L
        val events = mutableListOf<String>()
        var nextHandle = 100L
        var activeHandles = 0
        var writtenBytes = 0L
        var state = LocalMeetingRecorderNative.STATE_IDLE

        val fakeBridge = object : LocalMeetingRecorder.NativeBridge {
            override fun create(): Long {
                activeHandles++
                return ++nextHandle
            }

            override fun destroy(handle: Long) {
                activeHandles--
                events.add("destroy:$handle")
            }

            override fun start(
                handle: Long,
                filePath: String,
                enableBackgroundThread: Boolean,
                frameMs: Int
            ): String? {
                state = LocalMeetingRecorderNative.STATE_RECORDING
                writtenBytes = 0L
                events.add("start:$enableBackgroundThread:$frameMs")
                return null
            }

            override fun pause(handle: Long): Boolean {
                state = LocalMeetingRecorderNative.STATE_PAUSED
                events.add("pause")
                return true
            }

            override fun resume(handle: Long): Boolean {
                state = LocalMeetingRecorderNative.STATE_RECORDING
                events.add("resume")
                return true
            }

            override fun feedLocalPcm(handle: Long, pcm: ShortArray, length: Int, sampleRate: Int, channels: Int) {
                events.add("local:$length:$sampleRate:$channels")
            }

            override fun feedRemotePcm(
                handle: Long,
                sourceKey: String,
                pcm: ShortArray,
                length: Int,
                sampleRate: Int,
                channels: Int
            ) {
                events.add("remote:$sourceKey:$length:$sampleRate:$channels")
            }

            override fun flushPendingFrames(handle: Long, maxFrames: Int): Int {
                writtenBytes += 960L
                events.add("flush:$maxFrames")
                return 1
            }

            override fun snapshot(handle: Long): Array<Any?> = arrayOf(
                longArrayOf(state.toLong(), 10L, writtenBytes, 0L),
                ""
            )

            override fun stop(handle: Long): Array<Any?> {
                state = LocalMeetingRecorderNative.STATE_COMPLETED
                events.add("stop")
                return arrayOf(
                    longArrayOf(state.toLong(), 10L, writtenBytes, 0L),
                    ""
                )
            }
        }

        val recorder = LocalMeetingRecorder.createForTesting(
            maxRetainedFiles = 5,
            clockMs = { nowMs },
            nativeBridge = fakeBridge
        )
        assertTrue(recorder.isUsingNativeBackend())
        assertEquals(0, activeHandles)

        val recDir = tempFolder.newFolder("rec-native")
        recorder.startForTesting(recDir, "room-native", enableTimer = false)
        assertEquals(1, activeHandles)
        recorder.feedLocalPcm(ShortArray(480) { 1000 }, 48_000, 1)
        recorder.feedRemotePcm("peer-1", ShortArray(320) { 2000 }, 16_000, 2)
        assertEquals(1, recorder.flushPendingFrameForTesting())
        assertTrue(recorder.pause())
        // NativeRecorderBackend must not keep feeding PCM to JNI while paused
        recorder.feedLocalPcm(ShortArray(480) { 3000 }, 48_000, 1)
        assertTrue(recorder.resume())

        nowMs += 1_500L
        val result = recorder.stop()
        assertNotNull(result)
        assertEquals(960L, result!!.bytesWritten)
        assertEquals(0, activeHandles)
        assertTrue(events.contains("start:false:10"))
        assertTrue(events.contains("local:480:48000:1"))
        assertTrue(events.contains("remote:peer-1:320:16000:2"))
        assertTrue(events.contains("pause"))
        assertTrue(events.contains("resume"))
        assertTrue(events.contains("stop"))
        assertEquals(1, events.count { it.startsWith("local:") })
    }

    @Test
    fun nativeBridgePropagatesStartErrorAndReleasesHandle() {
        var activeHandles = 0
        var nextHandle = 200L
        val failingBridge = object : LocalMeetingRecorder.NativeBridge {
            override fun create(): Long {
                activeHandles++
                return ++nextHandle
            }

            override fun destroy(handle: Long) {
                activeHandles--
            }

            override fun start(
                handle: Long,
                filePath: String,
                enableBackgroundThread: Boolean,
                frameMs: Int
            ): String = "No space left on device"

            override fun pause(handle: Long): Boolean = false
            override fun resume(handle: Long): Boolean = false
            override fun feedLocalPcm(handle: Long, pcm: ShortArray, length: Int, sampleRate: Int, channels: Int) {}
            override fun feedRemotePcm(
                handle: Long,
                sourceKey: String,
                pcm: ShortArray,
                length: Int,
                sampleRate: Int,
                channels: Int
            ) {}
            override fun flushPendingFrames(handle: Long, maxFrames: Int): Int = 0
            override fun snapshot(handle: Long): Array<Any?>? = null
            override fun stop(handle: Long): Array<Any?>? = null
        }

        val recorder = LocalMeetingRecorder.createForTesting(
            nativeBridge = failingBridge
        )
        assertTrue(recorder.isUsingNativeBackend())
        val recDir = tempFolder.newFolder("rec-native-err")
        try {
            recorder.startForTesting(recDir, "room-err", enableTimer = false)
            fail("Expected IOException when nativeStart reports an error")
        } catch (ex: IOException) {
            assertTrue(ex.message?.contains("No space left on device") == true)
        }
        assertFalse(recorder.isActive())
        assertEquals(0, activeHandles)
        assertEquals("No space left on device", recorder.lastError())
    }

    @Test
    fun failsFastWhenNativeLibraryUnavailable() {
        val unavailableBridge = object : LocalMeetingRecorder.NativeBridge {
            override fun create(): Long = throw UnsatisfiedLinkError("libcohavora_kernel_jni.so not loaded")
            override fun destroy(handle: Long) {}
            override fun start(handle: Long, filePath: String, enableBackgroundThread: Boolean, frameMs: Int): String? = null
            override fun pause(handle: Long): Boolean = false
            override fun resume(handle: Long): Boolean = false
            override fun feedLocalPcm(handle: Long, pcm: ShortArray, length: Int, sampleRate: Int, channels: Int) {}
            override fun feedRemotePcm(handle: Long, sourceKey: String, pcm: ShortArray, length: Int, sampleRate: Int, channels: Int) {}
            override fun flushPendingFrames(handle: Long, maxFrames: Int): Int = 0
            override fun snapshot(handle: Long): Array<Any?>? = null
            override fun stop(handle: Long): Array<Any?>? = null
        }

        try {
            LocalMeetingRecorder.createForTesting(nativeBridge = unavailableBridge)
            fail("Expected UnsatisfiedLinkError when native library is unavailable")
        } catch (err: UnsatisfiedLinkError) {
            assertTrue(err.message?.contains("not loaded") == true)
        }
    }
}
