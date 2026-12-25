// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.graphics.PixelFormat
import android.hardware.display.DisplayManager
import android.hardware.display.VirtualDisplay
import android.media.Image
import android.media.ImageReader
import android.media.projection.MediaProjection
import android.os.Handler
import android.os.HandlerThread
import android.util.Log
import android.view.Surface
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.ScreenShareSessionState
import com.cohavora.core.model.ShareQualityMode
import com.cohavora.kernel.KernelV1
import com.cohavora.kernel.runCatchingLogged
import java.nio.ByteBuffer
import java.util.concurrent.Executors
import java.util.concurrent.ScheduledFuture
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update

/**
 * Screen-sharing media pipeline controller:
 * - Follows the Android 14 single-VirtualDisplay rule and registers MediaProjection.Callback first;
 * - Directly connects SurfaceVideoCodecEncoder (MediaCodec COLOR_FormatSurface zero-copy hardware encoding) when no uplink video source exists;
 * - When publishing to a remote room, pushes frames via single VirtualDisplay + ImageReader RGBA direct memory with zero row-stride padding into KernelV1.pushVideo;
 * - Pairs with Android 10+ AudioPlaybackCapture system audio capture pushed to the screen-share audio track.
 */
class ScreenShareManager : ScreenShareController {
    private val lock = Any()
    private val closed = AtomicBoolean(false)
    private val ticker = Executors.newSingleThreadScheduledExecutor { Thread(it, "cohavora-share-tick") }

    private val mutableState = MutableStateFlow(
        ScreenShareSessionState(
            encoderName = SurfaceVideoCodecEncoder.probeHardwareAvcName(),
            systemAudioSupported = AudioPlaybackCaptureCapturer.isSupported()
        )
    )
    override val state: StateFlow<ScreenShareSessionState> = mutableState.asStateFlow()

    private var pipelineState: ScreenShareCodecPipelineState = ScreenShareCodecPipelineState.Idle
    private var mediaProjection: MediaProjection? = null
    private var projectionCallback: MediaProjection.Callback? = null
    private var virtualDisplay: VirtualDisplay? = null
    private var surfaceEncoder: SurfaceVideoCodecEncoder? = null
    private var imageReader: ImageReader? = null
    private var readerThread: HandlerThread? = null
    private var readerHandler: Handler? = null
    private var sysAudioCapturer: AudioPlaybackCaptureCapturer? = null
    private var elapsedFuture: ScheduledFuture<*>? = null
    private var rawScreenWidth: Int = 0
    private var rawScreenHeight: Int = 0
    private var displayScreenWidth: Int = 0
    private var displayScreenHeight: Int = 0
    private var rawDensityDpi: Int = 160
    private var currentScreenVideoSource: Long = 0L

    @Volatile
    private var statusBarMaskEnabled: Boolean = false

    @Volatile
    private var statusBarHeightPx: Int = 0

    @Volatile
    private var activeCaptureWidth: Int = 0

    @Volatile
    private var activeCaptureHeight: Int = 0

    @Volatile
    private var lastFramePushNs: Long = 0L

    @Volatile
    private var targetMinIntervalNs: Long = 33_333_333L

    @Volatile
    private var pausedFlag: Boolean = false

    @Volatile
    private var pausedByCallFlag: Boolean = false
    @Volatile
    private var encodedVideoSourceMode: Boolean = false

    override fun setEncodedVideoSourceMode(enabled: Boolean) {
        encodedVideoSourceMode = enabled
    }

    @Volatile
    private var userAudioEnabled: Boolean = true

    private var currentScreenAudioSource: Long = 0L

    @Volatile
    private var activeGeneration: Long = 0L

    override fun currentState(): ScreenShareCodecPipelineState = synchronized(lock) { pipelineState }

    override fun startWithMediaProjection(
        projection: MediaProjection?,
        screenWidth: Int,
        screenHeight: Int,
        densityDpi: Int,
        screenVideoSource: Long,
        screenAudioSource: Long,
        shareSystemAudio: Boolean,
        qualityMode: ShareQualityMode,
        onFirstFrame: () -> Unit,
        onProjectionStopped: () -> Unit
    ) {
        if (closed.get() || projection == null) return
        stopInternal()

        val (encW, encH) = computeAlignedCaptureSize(screenWidth, screenHeight, qualityMode)
        val fps = targetFpsFor(qualityMode)
        val estKbps = targetBitrateKbpsFor(qualityMode)
        val normalizedDpi = densityDpi.coerceAtLeast(160)
        targetMinIntervalNs = 1_000_000_000L / fps
        pausedFlag = false
        pausedByCallFlag = false
        userAudioEnabled = shareSystemAudio
        currentScreenAudioSource = screenAudioSource

        val captureGen: Long
        synchronized(lock) {
            pipelineState = ScreenShareCodecPipelineState.StartingSurfaceCodec
            mediaProjection = projection
            displayScreenWidth = screenWidth
            displayScreenHeight = screenHeight
            rawScreenWidth = screenWidth
            rawScreenHeight = screenHeight
            rawDensityDpi = normalizedDpi
            currentScreenVideoSource = screenVideoSource
            activeCaptureWidth = encW
            activeCaptureHeight = encH
            captureGen = ++activeGeneration
            val initialCropActive = computeCropRowsLocked(encW, encH) > 0
            mutableState.update {
                it.copy(
                    starting = true,
                    qualityMode = qualityMode,
                    capturedContentVisible = true,
                    statusBarCropActive = initialCropActive
                )
            }
        }

        var firstFrameSeen = false
        fun activateIfReady() {
            synchronized(lock) {
                if (activeGeneration != captureGen || !firstFrameSeen || virtualDisplay == null ||
                    pipelineState != ScreenShareCodecPipelineState.StartingSurfaceCodec
                ) return
                pipelineState = ScreenShareCodecPipelineState.ActiveSurfaceStreaming
                mutableState.update { it.copy(active = true, starting = false) }
            }
            onFirstFrame()
        }
        fun reportFirstFrame() {
            synchronized(lock) { firstFrameSeen = true }
            activateIfReady()
        }

        val thread = HandlerThread("cohavora-share-io").apply { start() }
        val handler = Handler(thread.looper)

        val callback = object : MediaProjection.Callback() {
            override fun onCapturedContentResize(width: Int, height: Int) {
                if (width <= 0 || height <= 0) return
                synchronized(lock) {
                    if (activeGeneration != captureGen) return
                    rawScreenWidth = width
                    rawScreenHeight = height
                }
                applyCaptureConfiguration(captureGen, onFirstFrame = ::reportFirstFrame)
            }

            override fun onCapturedContentVisibilityChanged(isVisible: Boolean) {
                synchronized(lock) {
                    if (activeGeneration != captureGen) return
                    val hiddenMsg = AppStrings.get(S.media_share_content_hidden)
                    mutableState.update { st ->
                        st.copy(
                            capturedContentVisible = isVisible,
                            statusMessage = when {
                                !isVisible -> hiddenMsg
                                st.statusMessage == hiddenMsg -> null
                                else -> st.statusMessage
                            }
                        )
                    }
                }
            }

            override fun onStop() {
                synchronized(lock) {
                    if (activeGeneration != captureGen) return
                    // Block queued frame delivery while the engine retires this share on its owner thread.
                    ++activeGeneration
                }
                onProjectionStopped()
            }
        }
        synchronized(lock) {
            readerThread = thread
            readerHandler = handler
            projectionCallback = callback
        }
        projection.registerCallback(callback, handler)

        val targetSurface: Surface
        val hwName: String
        val pipelineLabel: String

        val useZeroCopyEncodedSurface =
            (screenVideoSource == 0L) || (encodedVideoSourceMode && !statusBarMaskEnabled)

        if (!useZeroCopyEncodedSurface) {
            hwName = SurfaceVideoCodecEncoder.probeHardwareAvcName()
            val reader = createScreenImageReader(captureGen, screenVideoSource, encW, encH, handler, ::reportFirstFrame)
            synchronized(lock) { imageReader = reader }
            targetSurface = reader.surface
            pipelineLabel = AppStrings.get(S.media_share_pipeline_kernel_rgba, hwName)
        } else {
            val encoder = createSurfaceEncoderForCapture(
                captureGen = captureGen,
                width = encW,
                height = encH,
                qualityMode = qualityMode,
                screenVideoSource = screenVideoSource,
                onFirstFrame = ::reportFirstFrame
            )
            if (encoder == null) {
                stopInternal()
                mutableState.update { it.copy(statusMessage = AppStrings.get(S.media_share_encoder_start_failed)) }
                return
            }
            synchronized(lock) { surfaceEncoder = encoder }
            hwName = encoder.codecName
            targetSurface = encoder.inputSurface
            pipelineLabel = AppStrings.get(S.media_share_pipeline_surface_hw, hwName)
        }

        val display = runCatchingLogged(TAG, "create_virtual_display") {
            projection.createVirtualDisplay(
                "cohavora-screen-share",
                encW,
                encH,
                densityDpi.coerceAtLeast(160),
                DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR,
                targetSurface,
                null,
                handler
            )
        }.getOrNull()

        if (display == null) {
            stopInternal()
            mutableState.update { it.copy(statusMessage = AppStrings.get(S.media_share_virtual_display_failed)) }
            return
        }

        val sysAudioSupported = AudioPlaybackCaptureCapturer.isSupported()
        val sysCap = if (shareSystemAudio && screenAudioSource != 0L && sysAudioSupported) {
            AudioPlaybackCaptureCapturer.start(projection, screenAudioSource) {
                mutableState.update {
                    it.copy(shareSystemAudio = false, statusMessage = AppStrings.get(S.media_share_sys_audio_stopped))
                }
            }
        } else {
            null
        }
        val sysAudioActive = if (screenAudioSource != 0L) sysCap != null else (shareSystemAudio && sysAudioSupported)
        userAudioEnabled = sysAudioActive

        synchronized(lock) {
            virtualDisplay = display
            sysAudioCapturer = sysCap
            elapsedFuture = ticker.scheduleWithFixedDelay({
                if (!pausedFlag) {
                    mutableState.update { st ->
                        if (st.active) st.copy(elapsedSeconds = st.elapsedSeconds + 1L) else st
                    }
                }
            }, 1, 1, TimeUnit.SECONDS)
            mutableState.update { state ->
                state.copy(
                    shareSystemAudio = sysAudioActive,
                    systemAudioSupported = sysAudioSupported,
                    qualityMode = qualityMode,
                    encoderName = hwName,
                    pipelineModeLabel = pipelineLabel,
                    width = encW,
                    height = encH,
                    targetFps = fps,
                    estimatedBitrateKbps = estKbps,
                    statusMessage = if (shareSystemAudio && screenAudioSource != 0L && sysCap == null) {
                        AppStrings.get(
                            if (sysAudioSupported) {
                                S.media_share_sys_audio_not_enabled_video_only
                            } else {
                                S.media_share_sys_audio_requires_android_10
                            }
                        )
                    } else null
                )
            }
        }
        // The platform may report the initial app bounds before createVirtualDisplay returns.
        handler.post { applyCaptureConfiguration(captureGen, onFirstFrame = ::reportFirstFrame) }
        activateIfReady()
        Log.i(
            "CohavoraE2E",
            "[ScreenShare] capture configured ${encW}x${encH}@${fps}fps mode=$pipelineLabel sysAudioActive=${sysCap != null}"
        )
    }

    private fun createSurfaceEncoderForCapture(
        captureGen: Long,
        width: Int,
        height: Int,
        qualityMode: ShareQualityMode,
        screenVideoSource: Long,
        onFirstFrame: (() -> Unit)?
    ): SurfaceVideoCodecEncoder? {
        var firstFrameCb = onFirstFrame
        val packetHandler: ((ByteArray, Long, Boolean, Int, Int) -> Unit)? = if (screenVideoSource != 0L) {
            { data, ptsUs, isKeyFrame, encW, encH ->
                if (!pausedFlag && synchronized(lock) { activeGeneration == captureGen }) {
                    val rtpTs = ((ptsUs * 9L) / 100L).toInt()
                    val status = KernelV1.pushEncodedVideo(
                        screenVideoSource,
                        data,
                        ptsUs,
                        rtpTs,
                        isKeyFrame,
                        encW,
                        encH,
                        0,
                        false,
                        0L,
                        false,
                        0,
                        null
                    )
                    if (status == 0) {
                        mutableState.update { st -> st.copy(uplinkFrames = st.uplinkFrames + 1L) }
                        firstFrameCb?.invoke()
                        firstFrameCb = null
                    }
                    pollEncodedFeedbackLocked(captureGen, screenVideoSource)
                }
            }
        } else {
            null
        }
        return SurfaceVideoCodecEncoder.create(
            width = width,
            height = height,
            qualityMode = qualityMode,
            onStats = { count, kbps ->
                if (activeGeneration == captureGen) {
                    mutableState.update { st ->
                        st.copy(
                            encodedFrames = count,
                            estimatedBitrateKbps = if (kbps > 0) kbps else st.estimatedBitrateKbps
                        )
                    }
                    if (count == 1L) {
                        firstFrameCb?.invoke()
                        firstFrameCb = null
                    }
                }
            },
            onError = { err ->
                mutableState.update { it.copy(statusMessage = err) }
            },
            onEncodedPacket = packetHandler
        )
    }

    private fun pollEncodedFeedbackLocked(captureGen: Long, screenVideoSource: Long) {
        if (screenVideoSource == 0L) return
        val enc = synchronized(lock) {
            if (activeGeneration == captureGen) surfaceEncoder else null
        } ?: return
        var drained = 0
        while (drained < 4) {
            val fb = runCatching { KernelV1.takeEncodedVideoFeedback(screenVideoSource) }
                .onFailure { if (it is Error) throw it }
                .getOrNull() ?: break
            if (fb.requestKeyFrame) {
                enc.requestKeyFrame()
            }
            if (fb.hasTargetBitrateBps && fb.targetBitrateBps > 0) {
                enc.updateBitrate(fb.targetBitrateBps)
            }
            drained++
        }
    }

    private fun targetFpsFor(mode: ShareQualityMode): Int =
        if (mode == ShareQualityMode.Smooth) 30 else 20

    private fun targetBitrateKbpsFor(mode: ShareQualityMode): Int =
        if (mode == ShareQualityMode.Smooth) 4000 else 5000

    private fun createScreenImageReader(
        captureGen: Long,
        videoSourceHandle: Long,
        encW: Int,
        encH: Int,
        handler: Handler,
        onFirstFrame: (() -> Unit)? = null
    ): ImageReader {
        val fallback = lazy(LazyThreadSafetyMode.NONE) { ByteBuffer.allocateDirect(encW * encH * 4) }
        val reader = ImageReader.newInstance(encW, encH, PixelFormat.RGBA_8888, 3)
        var firstFrame = onFirstFrame
        reader.setOnImageAvailableListener({ r ->
            val img = runCatchingLogged(TAG, "acquire_latest_image") { r.acquireLatestImage() }.getOrNull()
                ?: return@setOnImageAvailableListener
            try {
                if (!pausedFlag && synchronized(lock) { activeGeneration == captureGen && imageReader === r }) {
                    if (pushScreenImage(img, videoSourceHandle, fallback, encW, encH)) {
                        firstFrame?.invoke()
                        firstFrame = null
                    }
                }
            } finally {
                img.close()
            }
        }, handler)
        return reader
    }

    private fun pushScreenImage(
        image: Image,
        videoSourceHandle: Long,
        fallback: Lazy<ByteBuffer>,
        encW: Int,
        encH: Int
    ): Boolean {
        val nowNs = System.nanoTime()
        if (nowNs - lastFramePushNs < targetMinIntervalNs) return false
        lastFramePushNs = nowNs

        val plane = image.planes.firstOrNull() ?: return false
        val w = image.width
        val h = image.height
        if (w != encW || h != encH) return false
        val rowStride = plane.rowStride
        val rowBytes = w * 4
        val srcBuf = plane.buffer
        val requiredBytes = (h - 1).toLong() * rowStride + rowBytes
        if (rowStride < rowBytes || srcBuf.remaining().toLong() < requiredBytes) return false

        val cropRows = synchronized(lock) { computeCropRowsLocked(w, h) }
        val croppedH = h - cropRows
        val cropActive = cropRows > 0

        val pushBuf: ByteBuffer
        val pushStride: Int
        val sliced = if (cropRows > 0 && srcBuf.isDirect && srcBuf.position() == 0) {
            ScreenSharePrivacyFrames.sliceTopRowsZeroCopy(srcBuf, rowStride, cropRows, croppedH, rowBytes)
        } else {
            null
        }
        if (cropRows == 0 && srcBuf.isDirect && srcBuf.position() == 0) {
            pushBuf = srcBuf
            pushStride = rowStride
        } else if (sliced != null) {
            pushBuf = sliced
            pushStride = rowStride
        } else {
            val direct = fallback.value
            val src = srcBuf.duplicate()
            val base = src.position()
            direct.clear()
            if (rowStride == rowBytes) {
                src.limit(base + rowBytes * h)
                src.position(base + cropRows * rowBytes)
                direct.put(src)
            } else {
                for (row in cropRows until h) {
                    val start = base + row * rowStride
                    src.limit(start + rowBytes)
                    src.position(start)
                    direct.put(src)
                }
            }
            direct.flip()
            pushBuf = direct
            pushStride = rowBytes
        }

        val status = KernelV1.pushVideo(
            videoSourceHandle,
            PIXEL_FORMAT_RGBA,
            w,
            croppedH,
            0,
            nowNs / 1_000L,
            arrayOf(pushBuf),
            intArrayOf(pushStride)
        )
        if (status == 0) {
            mutableState.update { st ->
                val nextFrames = st.uplinkFrames + 1L
                if (nextFrames == 1L || nextFrames % 30L == 0L) {
                    Log.i("CohavoraE2E", "[ScreenShare] uplinkFrames=$nextFrames ${w}x${croppedH} cropRows=$cropRows")
                }
                st.copy(uplinkFrames = nextFrames, statusBarCropActive = cropActive)
            }
        }
        return status == 0
    }

    override fun updateStatusBarMask(enabled: Boolean, statusBarHeightPx: Int) {
        val normalizedHeight = statusBarHeightPx.coerceAtLeast(0)
        synchronized(lock) {
            statusBarMaskEnabled = enabled
            this.statusBarHeightPx = normalizedHeight
            if (pipelineState != ScreenShareCodecPipelineState.Idle) {
                val cropActive = computeCropRowsLocked(activeCaptureWidth, activeCaptureHeight) > 0
                mutableState.update { it.copy(statusBarCropActive = cropActive) }
            }
        }
    }

    private fun computeCropRowsLocked(encW: Int, encH: Int): Int =
        ScreenSharePrivacyFrames.computeStatusBarCropRows(
            maskEnabled = statusBarMaskEnabled,
            statusBarHeightPx = statusBarHeightPx,
            displayWidth = displayScreenWidth,
            displayHeight = displayScreenHeight,
            capturedWidth = rawScreenWidth,
            capturedHeight = rawScreenHeight,
            encWidth = encW,
            encHeight = encH
        )

    override fun setPaused(paused: Boolean, bySystemCall: Boolean) {
        val videoSrc: Long
        val w: Int
        val pubH: Int
        val gen: Long
        val handler: Handler?
        synchronized(lock) {
            if (!mutableState.value.active) return
            pausedFlag = paused
            pausedByCallFlag = paused && bySystemCall
            pipelineState = if (paused) {
                ScreenShareCodecPipelineState.Paused
            } else {
                ScreenShareCodecPipelineState.ActiveSurfaceStreaming
            }
            sysAudioCapturer?.setPaused(paused || !userAudioEnabled)
            val vd = virtualDisplay
            val surf = surfaceEncoder?.inputSurface ?: imageReader?.surface
            if (vd != null) {
                runCatchingLogged(TAG, "set_paused_surface") { vd.surface = if (paused) null else surf }
            }
            if (!paused || encodedVideoSourceMode) {
                if (!paused) {
                    surfaceEncoder?.requestKeyFrame()
                }
                videoSrc = 0L
                w = 0
                pubH = 0
                gen = 0L
                handler = null
            } else {
                videoSrc = currentScreenVideoSource
                w = activeCaptureWidth
                val h = activeCaptureHeight
                val cropRows = computeCropRowsLocked(w, h)
                pubH = if (w > 0 && h > 0) (h - cropRows).coerceAtLeast(16) else 0
                gen = activeGeneration
                handler = readerHandler
            }
        }
        mutableState.update {
            it.copy(
                paused = paused,
                pausedBySystemCall = pausedByCallFlag,
                statusMessage = when {
                    paused && bySystemCall -> AppStrings.get(S.media_share_paused_by_call_privacy)
                    !paused && it.pausedBySystemCall ->
                        if (it.capturedContentVisible) null else AppStrings.get(S.media_share_content_hidden)
                    else -> it.statusMessage
                }
            )
        }
        if (paused && videoSrc != 0L && w > 0 && pubH > 0) {
            val title = AppStrings.get(S.media_share_paused_frame_title)
            val subtitle = AppStrings.get(
                if (bySystemCall) S.media_share_paused_frame_call_sub else S.media_share_paused_frame_manual_sub
            )
            val pushPausedFrame = {
                val stillPaused = synchronized(lock) { activeGeneration == gen && pausedFlag }
                if (stillPaused) {
                    val buf = ScreenSharePrivacyFrames.buildPausedPrivacyFrameRgba(w, pubH, title, subtitle)
                    KernelV1.pushVideo(
                        videoSrc,
                        PIXEL_FORMAT_RGBA,
                        w,
                        pubH,
                        0,
                        System.nanoTime() / 1_000L,
                        arrayOf(buf),
                        intArrayOf(w * 4)
                    )
                }
            }
            if (handler != null) {
                handler.post(pushPausedFrame)
            } else {
                pushPausedFrame()
            }
        }
        Log.i("CohavoraE2E", "[ScreenShare] paused=$paused bySystemCall=$bySystemCall")
    }

    override fun setSystemAudioEnabled(enabled: Boolean, screenAudioSource: Long): Boolean {
        val snapshotProj: MediaProjection?
        val snapshotGen: Long
        val targetAudioSource: Long
        synchronized(lock) {
            if (!mutableState.value.active) return false
            if (!enabled) {
                userAudioEnabled = false
                sysAudioCapturer?.setPaused(true)
                mutableState.update { it.copy(shareSystemAudio = false, statusMessage = null) }
                Log.i("CohavoraE2E", "[ScreenShare] systemAudio=false")
                return true
            }
            if (!AudioPlaybackCaptureCapturer.isSupported()) {
                mutableState.update {
                    it.copy(
                        shareSystemAudio = false,
                        statusMessage = AppStrings.get(S.media_share_sys_audio_requires_android_10)
                    )
                }
                return false
            }
            if (screenAudioSource != 0L) {
                currentScreenAudioSource = screenAudioSource
            }
            targetAudioSource = currentScreenAudioSource
            val alreadyActiveCapturer = sysAudioCapturer
            snapshotProj = mediaProjection
            snapshotGen = activeGeneration
            if (alreadyActiveCapturer != null || targetAudioSource == 0L) {
                userAudioEnabled = true
                alreadyActiveCapturer?.setPaused(pausedFlag)
                mutableState.update { it.copy(shareSystemAudio = true, statusMessage = null) }
                Log.i("CohavoraE2E", "[ScreenShare] systemAudio=true reused=${alreadyActiveCapturer != null}")
                return true
            }
        }

        val proj = snapshotProj ?: return false
        val started = AudioPlaybackCaptureCapturer.start(proj, targetAudioSource) {
            mutableState.update {
                it.copy(shareSystemAudio = false, statusMessage = AppStrings.get(S.media_share_sys_audio_stopped))
            }
        }
        if (started == null) {
            userAudioEnabled = false
            mutableState.update {
                it.copy(
                    shareSystemAudio = false,
                    statusMessage = AppStrings.get(S.media_share_sys_audio_enable_failed_retry)
                )
            }
            return false
        }

        var accepted = false
        synchronized(lock) {
            if (mutableState.value.active && activeGeneration == snapshotGen && mediaProjection === proj) {
                userAudioEnabled = true
                started.setPaused(pausedFlag)
                sysAudioCapturer = started
                accepted = true
            }
        }
        if (!accepted) {
            runCatchingLogged(TAG, "close_stale_sys_audio") { started.close() }
            return false
        }
        mutableState.update { it.copy(shareSystemAudio = true, statusMessage = null) }
        Log.i("CohavoraE2E", "[ScreenShare] systemAudio=true started")
        return true
    }

    override fun updateQualityMode(mode: ShareQualityMode, onComplete: (ShareQualityMode) -> Unit) {
        val posted = synchronized(lock) {
            if (!mutableState.value.active || virtualDisplay == null) return@synchronized false
            val generation = activeGeneration
            readerHandler?.post {
                applyCaptureConfiguration(generation, mode)
                val actual = synchronized(lock) {
                    mutableState.value.qualityMode.takeIf { generation == activeGeneration }
                }
                if (actual != null) onComplete(actual)
            } == true
        }
        if (!posted) onComplete(mutableState.value.qualityMode)
    }

    // The resize callback and the quality control use the same capture handler.
    private fun applyCaptureConfiguration(
        generation: Long,
        requestedMode: ShareQualityMode? = null,
        onFirstFrame: (() -> Unit)? = null
    ) {
        synchronized(lock) {
            if (generation != activeGeneration) return
            val display = virtualDisplay ?: return
            val handler = readerHandler ?: return
            val state = mutableState.value
            val mode = requestedMode ?: state.qualityMode
            val oldReader = imageReader
            val oldEncoder = surfaceEncoder
            val (width, height) = computeAlignedCaptureSize(rawScreenWidth, rawScreenHeight, mode)
            if (oldEncoder != null && oldReader == null && (width != activeCaptureWidth || height != activeCaptureHeight)) {
                val nextEncoder = createSurfaceEncoderForCapture(
                    captureGen = generation,
                    width = width,
                    height = height,
                    qualityMode = mode,
                    screenVideoSource = currentScreenVideoSource,
                    onFirstFrame = onFirstFrame
                )
                val applied = nextEncoder != null && runCatchingLogged(TAG, "resize_surface_encoder_display") {
                    display.resize(width, height, rawDensityDpi)
                    display.surface = nextEncoder.inputSurface
                }.isSuccess
                if (!applied) {
                    if (nextEncoder != null) {
                        runCatchingLogged(TAG, "rollback_surface_encoder_display") {
                            display.resize(activeCaptureWidth, activeCaptureHeight, rawDensityDpi)
                            display.surface = oldEncoder.inputSurface
                        }
                        runCatchingLogged(TAG, "close_failed_surface_encoder") { nextEncoder.close() }
                    }
                    mutableState.update { it.copy(statusMessage = AppStrings.get(S.media_share_resize_failed)) }
                    return
                }
                surfaceEncoder = nextEncoder
                activeCaptureWidth = width
                activeCaptureHeight = height
                runCatchingLogged(TAG, "close_old_surface_encoder") { oldEncoder.close() }
                Log.i("CohavoraE2E", "[ScreenShare] resized surface encoder ${width}x${height} source=${rawScreenWidth}x${rawScreenHeight}")
            } else if (oldReader != null && (width != activeCaptureWidth || height != activeCaptureHeight)) {
                val nextReader = runCatchingLogged(TAG, "create_resized_reader") {
                    createScreenImageReader(generation, currentScreenVideoSource, width, height, handler, onFirstFrame)
                }.getOrNull()
                val applied = nextReader != null && runCatchingLogged(TAG, "resize_virtual_display") {
                    display.resize(width, height, rawDensityDpi)
                    display.surface = nextReader.surface
                }.isSuccess
                if (!applied) {
                    if (nextReader != null) {
                        runCatchingLogged(TAG, "rollback_virtual_display") {
                            display.resize(activeCaptureWidth, activeCaptureHeight, rawDensityDpi)
                            display.surface = oldReader.surface
                        }
                        runCatchingLogged(TAG, "close_failed_reader") { nextReader.close() }
                    }
                    mutableState.update { it.copy(statusMessage = AppStrings.get(S.media_share_resize_failed)) }
                    return
                }
                imageReader = nextReader
                activeCaptureWidth = width
                activeCaptureHeight = height
                runCatchingLogged(TAG, "close_old_reader") { oldReader.close() }
                Log.i("CohavoraE2E", "[ScreenShare] resized ${width}x${height} source=${rawScreenWidth}x${rawScreenHeight}")
            }
            if (requestedMode != null && mode != state.qualityMode) {
                targetMinIntervalNs = 1_000_000_000L / targetFpsFor(mode)
                surfaceEncoder?.updateBitrate(targetBitrateKbpsFor(mode) * 1000)
            }
            val cropActive = computeCropRowsLocked(activeCaptureWidth, activeCaptureHeight) > 0
            mutableState.update {
                it.copy(
                    qualityMode = mode,
                    width = activeCaptureWidth,
                    height = activeCaptureHeight,
                    targetFps = targetFpsFor(mode),
                    estimatedBitrateKbps = if (mode != state.qualityMode) targetBitrateKbpsFor(mode)
                        else it.estimatedBitrateKbps,
                    statusBarCropActive = cropActive
                )
            }
        }
    }

    override fun stop() {
        stopInternal()
    }

    private fun stopInternal() {
        val prevCallback: MediaProjection.Callback?
        val prevProj: MediaProjection?
        val prevVd: VirtualDisplay?
        val prevEncoder: SurfaceVideoCodecEncoder?
        val prevReader: ImageReader?
        val prevSysAudio: AudioPlaybackCaptureCapturer?
        val prevThread: HandlerThread?
        val prevTicker: ScheduledFuture<*>?
        val wasActive: Boolean

        synchronized(lock) {
            wasActive = pipelineState != ScreenShareCodecPipelineState.Idle || mediaProjection != null
            ++activeGeneration
            pipelineState = ScreenShareCodecPipelineState.Idle
            pausedFlag = false
            pausedByCallFlag = false
            userAudioEnabled = true
            currentScreenAudioSource = 0L
            prevCallback = projectionCallback.also { projectionCallback = null }
            prevProj = mediaProjection.also { mediaProjection = null }
            prevVd = virtualDisplay.also { virtualDisplay = null }
            prevEncoder = surfaceEncoder.also { surfaceEncoder = null }
            prevReader = imageReader.also { imageReader = null }
            prevSysAudio = sysAudioCapturer.also { sysAudioCapturer = null }
            prevThread = readerThread.also { readerThread = null }
            readerHandler = null
            prevTicker = elapsedFuture.also { elapsedFuture = null }
            displayScreenWidth = 0
            displayScreenHeight = 0
            rawScreenWidth = 0
            rawScreenHeight = 0
            rawDensityDpi = 160
            currentScreenVideoSource = 0L
            activeCaptureWidth = 0
            activeCaptureHeight = 0
        }

        runCatchingLogged(TAG, "cancel_elapsed_ticker") { prevTicker?.cancel(false) }
        runCatchingLogged(TAG, "close_sys_audio") { prevSysAudio?.close() }
        runCatchingLogged(TAG, "release_virtual_display") { prevVd?.release() }
        runCatchingLogged(TAG, "close_image_reader") { prevReader?.close() }
        runCatchingLogged(TAG, "close_surface_encoder") { prevEncoder?.close() }
        runCatchingLogged(TAG, "stop_media_projection") {
            if (prevProj != null && prevCallback != null) {
                prevProj.unregisterCallback(prevCallback)
            }
            prevProj?.stop()
        }
        if (prevThread != null) {
            runCatchingLogged(TAG, "quit_reader_thread") { prevThread.quitSafely() }
            if (Thread.currentThread() !== prevThread) {
                var interrupted = false
                while (prevThread.isAlive) {
                    try {
                        prevThread.join()
                    } catch (_: InterruptedException) {
                        interrupted = true
                    }
                }
                if (interrupted) Thread.currentThread().interrupt()
            }
        }

        mutableState.value = ScreenShareSessionState(
            encoderName = SurfaceVideoCodecEncoder.probeHardwareAvcName(),
            systemAudioSupported = AudioPlaybackCaptureCapturer.isSupported()
        )
        if (wasActive) {
            Log.i("CohavoraE2E", "[ScreenShare] stopped")
        }
    }

    override fun close() {
        if (!closed.compareAndSet(false, true)) return
        stopInternal()
        ticker.shutdown()
    }

    companion object {
        private const val TAG = "ScreenShareManager"
        private const val PIXEL_FORMAT_RGBA = 3

        fun computeAlignedCaptureSize(
            rawWidth: Int,
            rawHeight: Int,
            qualityMode: ShareQualityMode
        ): Pair<Int, Int> {
            val safeW = rawWidth.coerceAtLeast(1)
            val safeH = rawHeight.coerceAtLeast(1)
            val maxLongEdge = if (qualityMode == ShareQualityMode.Clarity) 2560 else 1920
            val minimumScale = maxOf(1.0, 320.0 / minOf(safeW, safeH))
            val scale = minOf(minimumScale, maxLongEdge.toDouble() / maxOf(safeW, safeH))
            val w = ((safeW * scale).toInt() / 16 * 16).coerceAtLeast(16)
            val h = ((safeH * scale).toInt() / 16 * 16).coerceAtLeast(16)
            return w to h
        }
    }
}
