// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaCodecList
import android.media.MediaFormat
import android.os.Bundle
import android.os.Handler
import android.os.HandlerThread
import android.view.Surface
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.ShareQualityMode
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicLong

/**
 * Zero-copy hardware encoder based on Android MediaCodec COLOR_FormatSurface,
 * aligned with the encoding parameter contract in C++ src/rtc/android/surface_video_codec.cpp.
 */
class SurfaceVideoCodecEncoder private constructor(
    private val codec: MediaCodec,
    val inputSurface: Surface,
    val codecName: String,
    private val thread: HandlerThread,
    private val handler: Handler,
    private val onStats: (frames: Long, bitrateKbps: Int) -> Unit,
    private val onError: (String) -> Unit
) : AutoCloseable {

    private val closed = AtomicBoolean(false)
    private val frameCounter = AtomicLong(0L)
    private val windowBytes = AtomicLong(0L)

    @Volatile
    private var windowStartNs: Long = System.nanoTime()

    private fun handleOutputBuffer(index: Int, info: MediaCodec.BufferInfo) {
        if (closed.get()) return
        runCatching {
            if (info.size > 0 && (info.flags and MediaCodec.BUFFER_FLAG_CODEC_CONFIG) == 0) {
                val count = frameCounter.incrementAndGet()
                val bytes = windowBytes.addAndGet(info.size.toLong())
                val now = System.nanoTime()
                val elapsedMs = (now - windowStartNs) / 1_000_000L
                val kbps = if (elapsedMs >= 500L) {
                    windowStartNs = now
                    windowBytes.set(0L)
                    ((bytes * 8L) / elapsedMs).toInt()
                } else {
                    0
                }
                onStats(count, kbps)
            }
            codec.releaseOutputBuffer(index, false)
        }
    }

    fun requestKeyFrame() {
        if (closed.get()) return
        runCatching {
            val bundle = Bundle().apply { putInt(MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME, 0) }
            codec.setParameters(bundle)
        }
    }

    fun updateBitrate(bitrateBps: Int) {
        if (closed.get() || bitrateBps <= 0) return
        runCatching {
            val bundle = Bundle().apply { putInt(MediaCodec.PARAMETER_KEY_VIDEO_BITRATE, bitrateBps) }
            codec.setParameters(bundle)
        }
    }

    override fun close() {
        if (!closed.compareAndSet(false, true)) return
        val teardownCodec = Runnable {
            runCatching { codec.signalEndOfInputStream() }
            runCatching { codec.stop() }
            runCatching { codec.release() }.onSuccess { codecsLive.decrementAndGet() }
            runCatching { inputSurface.release() }.onSuccess { inputsLive.decrementAndGet() }
            runCatching { thread.quitSafely() }
        }
        if (Thread.currentThread() === thread) {
            teardownCodec.run()
            return
        }
        val posted = runCatching { handler.post(teardownCodec) }.getOrDefault(false)
        if (!posted) {
            teardownCodec.run()
            return
        }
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

    companion object {
        internal val codecsLive = AtomicLong()
        internal val codecsAcquired = AtomicLong()
        internal val inputsLive = AtomicLong()
        internal val inputsAcquired = AtomicLong()
        private const val MIME_AVC = MediaFormat.MIMETYPE_VIDEO_AVC

        fun probeHardwareAvcName(): String {
            return runCatching {
                val list = MediaCodecList(MediaCodecList.REGULAR_CODECS)
                val hw = list.codecInfos.firstOrNull { info ->
                    info.isEncoder &&
                        info.supportedTypes.any { it.equals(MIME_AVC, ignoreCase = true) } &&
                        !info.name.startsWith("OMX.google.", ignoreCase = true) &&
                        !info.name.startsWith("c2.android.", ignoreCase = true)
                }
                hw?.name ?: "SurfaceVideoCodec H.264"
            }.getOrDefault("SurfaceVideoCodec H.264")
        }

        fun create(
            width: Int,
            height: Int,
            qualityMode: ShareQualityMode,
            onStats: (frames: Long, bitrateKbps: Int) -> Unit,
            onError: (String) -> Unit
        ): SurfaceVideoCodecEncoder? {
            val w = (width / 16) * 16
            val h = (height / 16) * 16
            if (w <= 0 || h <= 0) return null

            val fps = if (qualityMode == ShareQualityMode.Smooth) 30 else 20
            val bitrate = if (qualityMode == ShareQualityMode.Smooth) 4_000_000 else 5_000_000

            val thread = HandlerThread("cohavora-share-codec").apply { start() }
            val handler = Handler(thread.looper)

            var codec: MediaCodec? = null
            var surface: Surface? = null
            return try {
                val created = MediaCodec.createEncoderByType(MIME_AVC)
                codec = created
                codecsLive.incrementAndGet()
                codecsAcquired.incrementAndGet()
                val format = MediaFormat.createVideoFormat(MIME_AVC, w, h).apply {
                    setInteger(
                        MediaFormat.KEY_COLOR_FORMAT,
                        MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface
                    )
                    setInteger(MediaFormat.KEY_BIT_RATE, bitrate)
                    setInteger(MediaFormat.KEY_FRAME_RATE, fps)
                    setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 1)
                }

                var wrapper: SurfaceVideoCodecEncoder? = null
                created.setCallback(object : MediaCodec.Callback() {
                    override fun onInputBufferAvailable(mc: MediaCodec, index: Int) = Unit

                    override fun onOutputBufferAvailable(
                        mc: MediaCodec,
                        index: Int,
                        info: MediaCodec.BufferInfo
                    ) {
                        wrapper?.handleOutputBuffer(index, info)
                    }

                    override fun onError(mc: MediaCodec, e: MediaCodec.CodecException) {
                        onError(AppStrings.get(S.media_surface_codec_encode_error, e.diagnosticInfo))
                    }

                    override fun onOutputFormatChanged(mc: MediaCodec, format: MediaFormat) = Unit
                }, handler)

                created.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
                surface = created.createInputSurface()
                inputsLive.incrementAndGet()
                inputsAcquired.incrementAndGet()
                val hwName = runCatching { created.name }.getOrDefault("SurfaceVideoCodec H.264")
                wrapper = SurfaceVideoCodecEncoder(
                    codec = created,
                    inputSurface = surface,
                    codecName = hwName,
                    thread = thread,
                    handler = handler,
                    onStats = onStats,
                    onError = onError
                )
                created.start()
                wrapper
            } catch (ex: Throwable) {
                surface?.let { runCatching { it.release() }.onSuccess { inputsLive.decrementAndGet() } }
                codec?.let { runCatching { it.release() }.onSuccess { codecsLive.decrementAndGet() } }
                runCatching { thread.quitSafely() }
                onError(AppStrings.get(S.media_surface_codec_init_failed, ex.message ?: ex.javaClass.simpleName))
                null
            }
        }
    }
}
