// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.annotation.SuppressLint
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.MediaRecorder
import android.util.Log
import com.cohavora.core.model.AppStrings
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.math.sqrt

internal interface LevelRecorder {
    fun startRecording(): Boolean
    fun read(buffer: ShortArray): Int
    fun stop()
    fun release()
}

private class AndroidAudioLevelRecorder(
    private val recorder: AudioRecord
) : LevelRecorder {
    override fun startRecording(): Boolean {
        recorder.startRecording()
        return recorder.recordingState == AudioRecord.RECORDSTATE_RECORDING
    }

    override fun read(buffer: ShortArray): Int =
        recorder.read(buffer, 0, buffer.size, AudioRecord.READ_BLOCKING)

    override fun stop() {
        recorder.stop()
    }

    override fun release() {
        recorder.release()
    }
}

/**
 * Real microphone hardware self-test capturer for the settings page (AudioRecord 48kHz / Mono / PCM16).
 */
class MicrophoneLevelMonitor internal constructor(
    private val recorder: LevelRecorder,
    private val onLevel: (Float) -> Unit,
    private val onError: (String) -> Unit
) : AutoCloseable {

    private constructor(
        audioRecord: AudioRecord,
        onLevel: (Float) -> Unit,
        onError: (String) -> Unit
    ) : this(AndroidAudioLevelRecorder(audioRecord), onLevel, onError)

    private val running = AtomicBoolean(true)
    private val released = AtomicBoolean(false)
    private val worker = Thread(::captureLoop, "cohavora-mic-probe")

    internal fun startWorker(): MicrophoneLevelMonitor = also { worker.start() }

    private fun releaseRecorderOnce() {
        if (released.compareAndSet(false, true)) {
            runCatching { recorder.release() }
        }
    }

    private fun captureLoop() {
        val frameSamples = SAMPLE_RATE / 20 // 50ms
        val buf = ShortArray(frameSamples)
        var smoothed = 0f
        try {
            if (!recorder.startRecording()) {
                if (running.get()) onError(AppStrings.get(S.media_mic_test_start_failed))
                return
            }
            Log.i(TAG, "[SettingsMic] started rate=$SAMPLE_RATE")
            while (running.get()) {
                val read = recorder.read(buf)
                if (read < 0) {
                    if (running.get()) onError(AppStrings.get(S.media_mic_test_read_failed, read))
                    break
                }
                if (read == 0 || !running.get()) continue
                val raw = computeNormalizedLevel(buf, read)
                smoothed = smoothed * 0.45f + raw * 0.55f
                onLevel(smoothed.coerceIn(0f, 1f))
            }
        } catch (t: Throwable) {
            if (running.get()) {
                onError(AppStrings.get(S.media_mic_test_capture_error, t.message ?: t.javaClass.simpleName))
            }
        } finally {
            runCatching { recorder.stop() }
            releaseRecorderOnce()
            Log.i(TAG, "[SettingsMic] stopped")
        }
    }

    override fun close() {
        if (!running.compareAndSet(true, false)) return
        runCatching { recorder.stop() }
        worker.interrupt()
        if (Thread.currentThread() !== worker) {
            var interrupted = false
            while (worker.isAlive) {
                try {
                    worker.join()
                } catch (_: InterruptedException) {
                    interrupted = true
                }
            }
            if (interrupted) Thread.currentThread().interrupt()
        }
        releaseRecorderOnce()
    }

    companion object {
        private const val TAG = "CohavoraE2E"
        const val SAMPLE_RATE = 48_000

        /**
         * Maps the RMS energy of a PCM16 sample block to a normalized level in 0f..1f.
         */
        fun computeNormalizedLevel(samples: ShortArray, count: Int = samples.size): Float {
            val n = minOf(count, samples.size)
            if (n <= 0) return 0f
            var sumSq = 0.0
            for (i in 0 until n) {
                val v = samples[i].toDouble() / 32768.0
                sumSq += v * v
            }
            val rms = sqrt(sumSq / n)
            // Amplify typical voice RMS (~0.005..0.35) into an easily observable range while preserving the noise floor
            return (rms * 3.5).toFloat().coerceIn(0f, 1f)
        }

        @SuppressLint("MissingPermission")
        fun start(
            onLevel: (Float) -> Unit,
            onError: (String) -> Unit,
            onCaptureRoute: (Int) -> Unit = {}
        ): MicrophoneLevelMonitor? {
            val minBuf = AudioRecord.getMinBufferSize(
                SAMPLE_RATE,
                AudioFormat.CHANNEL_IN_MONO,
                AudioFormat.ENCODING_PCM_16BIT
            )
            if (minBuf <= 0) {
                onError(AppStrings.get(S.media_mic_test_unsupported_format))
                return null
            }
            val recorder = runCatching {
                AudioRecord.Builder()
                    .setAudioSource(MediaRecorder.AudioSource.VOICE_COMMUNICATION)
                    .setAudioFormat(
                        AudioFormat.Builder()
                            .setSampleRate(SAMPLE_RATE)
                            .setChannelMask(AudioFormat.CHANNEL_IN_MONO)
                            .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                            .build()
                    )
                    .setBufferSizeInBytes(maxOf(minBuf, SAMPLE_RATE / 10 * 2))
                    .build()
            }.getOrElse {
                onError(AppStrings.get(S.media_mic_test_init_failed, it.message ?: it.javaClass.simpleName))
                return null
            }
            if (recorder.state != AudioRecord.STATE_INITIALIZED) {
                runCatching { recorder.release() }
                onError(AppStrings.get(S.media_mic_test_hardware_not_ready))
                return null
            }
            var reportedRoute: Int? = null
            return MicrophoneLevelMonitor(recorder, { level ->
                val route = runCatching { recorder.routedDevice?.id }.getOrNull()
                if (route != null && route != reportedRoute) onCaptureRoute(route)
                reportedRoute = route
                onLevel(level)
            }, onError).startWorker()
        }
    }
}
