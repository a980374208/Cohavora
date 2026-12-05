// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.host

import android.annotation.SuppressLint
import android.graphics.Bitmap
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.MediaRecorder
import android.os.SystemClock
import com.cohavora.kernel.KernelV1
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow

internal data class VideoPreview(val participant: String, val bitmap: Bitmap)

/** Owns transferred JNI frames. Only the newest frame for one track waits for conversion. */
internal class SessionVideoRenderer : AutoCloseable {
    private data class Frame(val revision: Long, val participant: String, val handle: Long) {
        fun release() = KernelV1.releaseFrame(handle, 0, 0, 0, -1)
    }

    private val lock = Any()
    private val worker = Executors.newSingleThreadExecutor { Thread(it, "cohavora-preview") }
    private val mutablePreview = MutableStateFlow<VideoPreview?>(null)
    val preview = mutablePreview.asStateFlow()
    private var generation: Long? = null
    private var selectedTrack: String? = null
    private var selectionRevision = 0L
    private var pending: Frame? = null
    private var drainScheduled = false
    private var lastAcceptedAt = Long.MIN_VALUE / 2
    private var closed = false

    fun bind(next: Long?) {
        val discarded = synchronized(lock) {
            generation = next
            selectedTrack = null
            ++selectionRevision
            lastAcceptedAt = Long.MIN_VALUE / 2
            mutablePreview.value = null
            pending.also { pending = null }
        }
        discarded?.release()
    }

    fun offer(epoch: Long, participant: String, track: String, handle: Long) {
        val now = SystemClock.elapsedRealtime()
        val discarded = synchronized(lock) {
            val frame = Frame(selectionRevision, participant, handle)
            if (closed || generation != epoch || (selectedTrack != null && selectedTrack != track) ||
                now - lastAcceptedAt < 100L) {
                frame
            } else {
                selectedTrack = track
                lastAcceptedAt = now
                pending.also {
                    pending = frame
                    if (!drainScheduled) {
                        drainScheduled = true
                        worker.execute(::drain)
                    }
                }
            }
        }
        discarded?.release()
    }

    fun removeTrack(epoch: Long, track: String) {
        val discarded = synchronized(lock) {
            if (generation != epoch || selectedTrack != track) return
            selectedTrack = null
            ++selectionRevision
            lastAcceptedAt = Long.MIN_VALUE / 2
            mutablePreview.value = null
            pending.also { pending = null }
        }
        discarded?.release()
    }

    private fun drain() {
        while (true) {
            val frame = synchronized(lock) {
                val next = pending
                pending = null
                if (next == null) drainScheduled = false
                next
            } ?: return
            val bitmap = try { convert(frame.handle) } catch (_: Exception) { null } finally { frame.release() }
            if (bitmap != null) synchronized(lock) {
                if (selectionRevision == frame.revision && !closed) {
                    mutablePreview.value = VideoPreview(frame.participant, bitmap)
                } else {
                    bitmap.recycle()
                }
            }
        }
    }

    private fun convert(handle: Long): Bitmap? {
        val info = KernelV1.frameInfo(handle) ?: return null
        if (info[0] == KernelV1.PIXEL_FORMAT_NATIVE.toLong()) {
            val copy = KernelV1.copyAsI420(handle)
            if (copy == 0L) return null
            return try { convert(copy) } finally { KernelV1.releaseFrame(copy, 0, 0, 0, -1) }
        }
        if (info[0] != 1L || info[7] != 3L) return null
        val width = info[1].toInt()
        val height = info[2].toInt()
        val strides = IntArray(3) { info[8 + it].toInt() }
        if (width !in 1..4096 || height !in 1..4096 || strides.any { it <= 0 }) return null
        val y = KernelV1.copyPlane(handle, 0) ?: return null
        val u = KernelV1.copyPlane(handle, 1) ?: return null
        val v = KernelV1.copyPlane(handle, 2) ?: return null
        val step = maxOf(1, (maxOf(width, height) + 639) / 640)
        val outWidth = (width + step - 1) / step
        val outHeight = (height + step - 1) / step
        val pixels = IntArray(outWidth * outHeight)
        for (row in 0 until outHeight) {
            val sourceY = row * step
            for (column in 0 until outWidth) {
                val sourceX = column * step
                val yy = 298 * maxOf(0, (y[sourceY * strides[0] + sourceX].toInt() and 255) - 16)
                val uu = (u[sourceY / 2 * strides[1] + sourceX / 2].toInt() and 255) - 128
                val vv = (v[sourceY / 2 * strides[2] + sourceX / 2].toInt() and 255) - 128
                val red = ((yy + 409 * vv + 128) shr 8).coerceIn(0, 255)
                val green = ((yy - 100 * uu - 208 * vv + 128) shr 8).coerceIn(0, 255)
                val blue = ((yy + 516 * uu + 128) shr 8).coerceIn(0, 255)
                pixels[row * outWidth + column] = -0x1000000 or (red shl 16) or (green shl 8) or blue
            }
        }
        val bitmap = Bitmap.createBitmap(pixels, outWidth, outHeight, Bitmap.Config.ARGB_8888)
        val rotation = info[3].toFloat()
        if (rotation == 0f) return bitmap
        return Bitmap.createBitmap(bitmap, 0, 0, outWidth, outHeight,
            android.graphics.Matrix().apply { postRotate(rotation) }, true).also {
            if (it !== bitmap) bitmap.recycle()
        }
    }

    override fun close() {
        synchronized(lock) { closed = true }
        bind(null)
        worker.shutdown()
    }
}

/** The capture thread owns its PCM buffer. The source outlives the capture thread. */
internal class MicrophoneCapture private constructor(
    private val recorder: AudioRecord,
    private val source: Long,
    private val onFailure: () -> Unit,
) : AutoCloseable {
    private val running = AtomicBoolean(true)
    private val thread = Thread(::record, "cohavora-mic")

    private fun record() {
        val samples = ShortArray(RATE / 100)
        var offset = 0
        try {
            while (running.get()) {
                val count = recorder.read(samples, offset, samples.size - offset, AudioRecord.READ_BLOCKING)
                if (count < 0) break
                offset += count
                if (offset == samples.size) {
                    if (!running.get()) break
                    val status = KernelV1.pushAudio(source, samples, RATE, 1, 0)
                    if (status != 0 && status != 14 && status != 12) break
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
        thread.join()
        recorder.release()
    }

    companion object {
        const val RATE = 48_000

        @SuppressLint("MissingPermission")
        fun start(source: Long, onFailure: () -> Unit): MicrophoneCapture {
            val minimum = AudioRecord.getMinBufferSize(RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT)
            check(minimum > 0)
            val recorder = AudioRecord.Builder()
                .setAudioSource(MediaRecorder.AudioSource.VOICE_COMMUNICATION)
                .setAudioFormat(AudioFormat.Builder().setSampleRate(RATE)
                    .setChannelMask(AudioFormat.CHANNEL_IN_MONO)
                    .setEncoding(AudioFormat.ENCODING_PCM_16BIT).build())
                .setBufferSizeInBytes(maxOf(minimum, RATE / 10 * 2)).build()
            try {
                check(recorder.state == AudioRecord.STATE_INITIALIZED)
                recorder.startRecording()
                check(recorder.recordingState == AudioRecord.RECORDSTATE_RECORDING)
                return MicrophoneCapture(recorder, source, onFailure).also { it.thread.start() }
            } catch (error: Exception) {
                recorder.release()
                throw error
            }
        }
    }
}
