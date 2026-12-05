// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.annotation.SuppressLint
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.MediaRecorder
import android.media.audiofx.AcousticEchoCanceler
import android.media.audiofx.AutomaticGainControl
import android.media.audiofx.NoiseSuppressor
import com.cohavora.kernel.KernelV1
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.math.abs

/**
 * Production local microphone capturer:
 * - 48kHz / Mono / PCM16 VOICE_COMMUNICATION capture (10ms = 480 samples);
 * - Automatically attaches hardware AEC / NS / AGC audio preprocessing;
 * - Pushes frames to KernelV1.pushAudio and reports smoothed voice activity state for top-bar/avatar waveform indicators.
 */
class MicrophoneCapturer private constructor(
    private val recorder: AudioRecord,
    private val audioSourceHandle: Long,
    private val aec: AcousticEchoCanceler?,
    private val ns: NoiseSuppressor?,
    private val agc: AutomaticGainControl?,
    private val onFailure: () -> Unit,
    private val onSpeakingChanged: (Boolean) -> Unit,
    private val onPcmFrame: ((ShortArray, Int, Int) -> Unit)? = null
) : AutoCloseable {
    private val running = AtomicBoolean(true)
    private val thread = Thread(::captureLoop, "cohavora-mic-cap")

    private fun captureLoop() {
        val frameSamples = SAMPLE_RATE / 100
        val samples = ShortArray(frameSamples)
        var offset = 0
        var lastSpeaking = false
        var speakingHoldFrames = 0
        try {
            while (running.get()) {
                val readCount = recorder.read(
                    samples,
                    offset,
                    samples.size - offset,
                    AudioRecord.READ_BLOCKING
                )
                if (readCount < 0) break
                offset += readCount
                if (offset == samples.size) {
                    if (!running.get()) break
                    val status = KernelV1.pushAudio(audioSourceHandle, samples, SAMPLE_RATE, CHANNELS, 0)
                    if (status != 0 && status != 12 && status != 14) break
                    onPcmFrame?.let { cb ->
                        runCatching { cb(samples, SAMPLE_RATE, CHANNELS) }
                    }

                    var peak = 0
                    for (s in samples) {
                        val v = abs(s.toInt())
                        if (v > peak) peak = v
                    }
                    if (peak > 900) {
                        speakingHoldFrames = 25
                    } else if (speakingHoldFrames > 0) {
                        speakingHoldFrames--
                    }
                    val nowSpeaking = speakingHoldFrames > 0
                    if (nowSpeaking != lastSpeaking) {
                        lastSpeaking = nowSpeaking
                        onSpeakingChanged(nowSpeaking)
                    }
                    offset = 0
                }
            }
        } finally {
            if (lastSpeaking) {
                runCatching { onSpeakingChanged(false) }
            }
            if (running.get()) {
                onFailure()
            }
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
        runCatching { aec?.release() }
        runCatching { ns?.release() }
        runCatching { agc?.release() }
        runCatching { recorder.release() }
    }

    companion object {
        const val SAMPLE_RATE = 48_000
        const val CHANNELS = 1

        @SuppressLint("MissingPermission")
        fun start(
            audioSourceHandle: Long,
            onSpeakingChanged: (Boolean) -> Unit = {},
            onFailure: () -> Unit,
            onPcmFrame: ((ShortArray, Int, Int) -> Unit)? = null
        ): MicrophoneCapturer {
            val minBuf = AudioRecord.getMinBufferSize(
                SAMPLE_RATE,
                AudioFormat.CHANNEL_IN_MONO,
                AudioFormat.ENCODING_PCM_16BIT
            )
            check(minBuf > 0) { "Unsupported AudioRecord format" }
            val recorder = AudioRecord.Builder()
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

            var aec: AcousticEchoCanceler? = null
            var ns: NoiseSuppressor? = null
            var agc: AutomaticGainControl? = null
            try {
                check(recorder.state == AudioRecord.STATE_INITIALIZED) { "AudioRecord init failed" }
                val sessionId = recorder.audioSessionId
                if (AcousticEchoCanceler.isAvailable()) {
                    aec = AcousticEchoCanceler.create(sessionId)?.apply { enabled = true }
                }
                if (NoiseSuppressor.isAvailable()) {
                    ns = NoiseSuppressor.create(sessionId)?.apply { enabled = true }
                }
                if (AutomaticGainControl.isAvailable()) {
                    agc = AutomaticGainControl.create(sessionId)?.apply { enabled = true }
                }
                recorder.startRecording()
                check(recorder.recordingState == AudioRecord.RECORDSTATE_RECORDING) { "AudioRecord failed to start" }
                return MicrophoneCapturer(
                    recorder = recorder,
                    audioSourceHandle = audioSourceHandle,
                    aec = aec,
                    ns = ns,
                    agc = agc,
                    onFailure = onFailure,
                    onSpeakingChanged = onSpeakingChanged,
                    onPcmFrame = onPcmFrame
                ).also { it.thread.start() }
            } catch (err: Throwable) {
                runCatching { aec?.release() }
                runCatching { ns?.release() }
                runCatching { agc?.release() }
                runCatching { recorder.release() }
                throw err
            }
        }
    }
}
