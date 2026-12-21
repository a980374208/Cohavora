// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.annotation.SuppressLint
import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioPlaybackCaptureConfiguration
import android.media.AudioRecord
import android.media.projection.MediaProjection
import android.os.Build
import com.cohavora.kernel.KernelV1
import java.util.concurrent.atomic.AtomicBoolean

/**
 * Android 10+ (API 29+) internal system audio capturer (AudioPlaybackCapture),
 * capturing device playback audio and pushing it directly into the screen-share audio source via KernelV1.pushAudio.
 */
class AudioPlaybackCaptureCapturer private constructor(
    private val recorder: AudioRecord,
    private val audioSourceHandle: Long,
    private val onFailure: () -> Unit
) : AutoCloseable {
    private var paused = false

    @Synchronized
    fun setPaused(value: Boolean) { paused = value }

    private val running = AtomicBoolean(true)
    private val thread = Thread(::captureLoop, "cohavora-sys-audio")

    private fun captureLoop() {
        val frameSamples = SAMPLE_RATE / 100
        val samples = ShortArray(frameSamples)
        var offset = 0
        try {
            while (running.get()) {
                val n = recorder.read(samples, offset, samples.size - offset, AudioRecord.READ_BLOCKING)
                if (n < 0) break
                offset += n
                if (offset == samples.size) {
                    if (!running.get()) break
                    val status = synchronized(this) {
                        if (paused) 0 else KernelV1.pushAudio(audioSourceHandle, samples, SAMPLE_RATE, CHANNELS, 0)
                    }
                    if (status != 0 && status != 12 && status != 14) break
                    offset = 0
                }
            }
        } finally {
            if (running.get()) onFailure()
        }
    }

    override fun close() {
        if (!running.getAndSet(false)) return
        runCatching { recorder.stop() }
        thread.interrupt()
        if (Thread.currentThread() !== thread) {
            var interrupted = false
            while (thread.isAlive) {
                try {
                    thread.join()
                } catch (_: InterruptedException) {
                    interrupted = true
                }
            }
            if (interrupted) Thread.currentThread().interrupt()
        }
        runCatching { recorder.release() }
    }

    companion object {
        const val SAMPLE_RATE = 48_000
        const val CHANNELS = 1

        fun isSupported(): Boolean = Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q

        @SuppressLint("MissingPermission")
        fun start(
            projection: MediaProjection,
            audioSourceHandle: Long,
            onFailure: () -> Unit = {}
        ): AudioPlaybackCaptureCapturer? {
            if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q || audioSourceHandle == 0L) {
                return null
            }
            var recorder: AudioRecord? = null
            return try {
                val config = AudioPlaybackCaptureConfiguration.Builder(projection)
                    .addMatchingUsage(AudioAttributes.USAGE_MEDIA)
                    .addMatchingUsage(AudioAttributes.USAGE_GAME)
                    .addMatchingUsage(AudioAttributes.USAGE_UNKNOWN)
                    .excludeUid(android.os.Process.myUid())
                    .excludeUsage(AudioAttributes.USAGE_VOICE_COMMUNICATION)
                    .excludeUsage(AudioAttributes.USAGE_VOICE_COMMUNICATION_SIGNALLING)
                    .excludeUsage(AudioAttributes.USAGE_NOTIFICATION)
                    .excludeUsage(AudioAttributes.USAGE_NOTIFICATION_RINGTONE)
                    .build()

                val minBuf = AudioRecord.getMinBufferSize(
                    SAMPLE_RATE,
                    AudioFormat.CHANNEL_IN_MONO,
                    AudioFormat.ENCODING_PCM_16BIT
                )
                check(minBuf > 0)

                val created = AudioRecord.Builder()
                    .setAudioPlaybackCaptureConfig(config)
                    .setAudioFormat(
                        AudioFormat.Builder()
                            .setSampleRate(SAMPLE_RATE)
                            .setChannelMask(AudioFormat.CHANNEL_IN_MONO)
                            .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                            .build()
                    )
                    .setBufferSizeInBytes(maxOf(minBuf, SAMPLE_RATE / 10 * 2))
                    .build()
                recorder = created
                check(created.state == AudioRecord.STATE_INITIALIZED)
                created.startRecording()
                check(created.recordingState == AudioRecord.RECORDSTATE_RECORDING)
                AudioPlaybackCaptureCapturer(created, audioSourceHandle, onFailure).also {
                    it.thread.start()
                }
            } catch (_: Throwable) {
                runCatching { recorder?.release() }
                null
            }
        }
    }
}
