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

/** Mutated under the manager lock. The capture handler can preflight a queued resume without taking it. */
internal class ScreenSharePauseGate {
    @Volatile var paused = false
        private set
    @Volatile private var resume: Any? = null

    fun pause(detach: () -> Unit) {
        paused = true
        resume = null
        detach()
    }

    fun requestResume(): Any? {
        if (!paused || resume != null) return null
        return Any().also { resume = it }
    }

    fun isCurrent(ticket: Any): Boolean = resume === ticket

    fun reject(ticket: Any): Boolean {
        if (!isCurrent(ticket)) return false
        resume = null
        return true
    }

    fun complete(ticket: Any, install: () -> Boolean): Boolean {
        if (!isCurrent(ticket) || !install()) return false
        reset()
        return true
    }

    fun reset() {
        resume = null
        paused = false
    }

    fun accepts(current: Any?, producer: Any?): Boolean =
        !paused && producer != null && current === producer
}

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
    @Volatile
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

    private val output = ScreenSharePauseGate()
    private val pausedFlag: Boolean get() = output.paused
    private var usesEncoder = false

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
        if (projection == null) return
        if (closed.get()) {
            runCatchingLogged(TAG, "stop_unused_media_projection") { projection.stop() }
            return
        }
        stopInternal()

        val (encW, encH) = computeAlignedCaptureSize(screenWidth, screenHeight, qualityMode)
        val fps = targetFpsFor(qualityMode)
        val estKbps = targetBitrateKbpsFor(qualityMode)
        val normalizedDpi = densityDpi.coerceAtLeast(160)
        targetMinIntervalNs = 1_000_000_000L / fps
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
        synchronized(lock) { readerThread = thread }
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
            readerHandler = handler
            projectionCallback = callback
        }
        projection.registerCallback(callback, handler)

        val targetSurface: Surface
        val hwName: String
        val pipelineLabel: String

        val useZeroCopyEncodedSurface =
            (screenVideoSource == 0L) || (encodedVideoSourceMode && !statusBarMaskEnabled)
        synchronized(lock) { usesEncoder = useZeroCopyEncodedSurface }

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

        synchronized(lock) { virtualDisplay = display }
        val sysAudioSupported = AudioPlaybackCaptureCapturer.isSupported()
        val sysCap = if (shareSystemAudio && screenAudioSource != 0L && sysAudioSupported) {
            AudioPlaybackCaptureCapturer.start(projection, screenAudioSource) {
                synchronized(lock) {
                    if (activeGeneration == captureGen && currentScreenAudioSource == screenAudioSource) {
                        mutableState.update {
                            it.copy(shareSystemAudio = false, statusMessage = AppStrings.get(S.media_share_sys_audio_stopped))
                        }
                    }
                }
            }
        } else {
            null
        }
        val sysAudioActive = if (screenAudioSource != 0L) sysCap != null else (shareSystemAudio && sysAudioSupported)
        userAudioEnabled = sysAudioActive

        synchronized(lock) {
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
        var instance: SurfaceVideoCodecEncoder? = null
        fun attached() = synchronized(lock) {
            activeGeneration == captureGen && output.accepts(surfaceEncoder, instance)
        }
        val packetHandler: ((ByteArray, Long, Boolean, Int, Int) -> Unit)? = if (screenVideoSource != 0L) {
            { data, ptsUs, isKeyFrame, encW, encH ->
                if (attached()) {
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
                    if (status == 0 && attached()) {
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
                if (attached()) {
                    mutableState.update { st ->
                        st.copy(
                            encodedFrames = count,
                            estimatedBitrateKbps = if (kbps > 0) kbps else st.estimatedBitrateKbps
                        )
                    }
                    // With a published source, only a successful kernel push confirms readiness.
                    if (screenVideoSource == 0L && count == 1L) {
                        firstFrameCb?.invoke()
                        firstFrameCb = null
                    }
                }
            },
            onError = { err ->
                if (attached()) mutableState.update { it.copy(statusMessage = err) }
            },
            onEncodedPacket = packetHandler
        ).also { encoder -> synchronized(lock) { instance = encoder } }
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
                if (synchronized(lock) { activeGeneration == captureGen && output.accepts(imageReader, r) }) {
                    if (pushScreenImage(img, videoSourceHandle, fallback, encW, encH, captureGen, r)) {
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
        encH: Int,
        captureGen: Long,
        producer: ImageReader,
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

        // The copy may have overlapped a pause or teardown.
        if (synchronized(lock) { activeGeneration != captureGen || !output.accepts(imageReader, producer) }) return false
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
        val generation: Long
        val handler: Handler
        synchronized(lock) {
            if (!mutableState.value.active) return
            handler = readerHandler ?: return
            generation = activeGeneration
            if (!paused) {
                val ticket = output.requestResume() ?: return
                val posted = handler.post {
                    runCatchingLogged(TAG, "resume_share_capture") {
                        applyCaptureConfiguration(generation, resume = ticket)
                    }
                    synchronized(lock) { failResumeLocked(ticket) }
                }
                if (!posted) failResumeLocked(ticket)
                return
            }
            // Never defer the privacy boundary behind a blocked capture handler.
            output.pause {
                runCatchingLogged(TAG, "detach_paused_surface") { virtualDisplay?.surface = null }
            }
            pausedByCallFlag = bySystemCall
            pipelineState = ScreenShareCodecPipelineState.Paused
            sysAudioCapturer?.setPaused(true)
            mutableState.update {
                it.copy(
                    paused = true,
                    pausedBySystemCall = bySystemCall,
                    statusMessage = if (bySystemCall) AppStrings.get(S.media_share_paused_by_call_privacy) else it.statusMessage
                )
            }
        }
        handler.post { sendPrivacyFrame(generation, bySystemCall) }
    }

    private fun failResumeLocked(ticket: Any) {
        if (!output.reject(ticket)) return
        mutableState.update {
            it.copy(paused = true, statusMessage = AppStrings.get(S.media_share_capture_start_failed))
        }
    }

    private fun sendPrivacyFrame(generation: Long, bySystemCall: Boolean) {
        val videoSource: Long
        val width: Int
        val height: Int
        synchronized(lock) {
            if (generation != activeGeneration || !pausedFlag || pausedByCallFlag != bySystemCall || usesEncoder) return
            videoSource = currentScreenVideoSource
            width = activeCaptureWidth
            val h = activeCaptureHeight
            if (videoSource == 0L || width <= 0 || h <= 0) return
            height = (h - computeCropRowsLocked(width, h)).coerceAtLeast(16)
        }
        val title = AppStrings.get(S.media_share_paused_frame_title)
        val subtitle = AppStrings.get(
            if (bySystemCall) S.media_share_paused_frame_call_sub else S.media_share_paused_frame_manual_sub
        )
        val buf = ScreenSharePrivacyFrames.buildPausedPrivacyFrameRgba(width, height, title, subtitle)
        if (generation != activeGeneration || !pausedFlag || pausedByCallFlag != bySystemCall) return
        KernelV1.pushVideo(
            videoSource,
            PIXEL_FORMAT_RGBA,
            width,
            height,
            0,
            System.nanoTime() / 1_000L,
            arrayOf(buf),
            intArrayOf(width * 4)
        )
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
            synchronized(lock) {
                if (activeGeneration == snapshotGen && currentScreenAudioSource == targetAudioSource) {
                    mutableState.update {
                        it.copy(shareSystemAudio = false, statusMessage = AppStrings.get(S.media_share_sys_audio_stopped))
                    }
                }
            }
        }
        if (started == null) {
            userAudioEnabled = false
            currentScreenAudioSource = 0L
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

    override fun detachSystemAudioSource(source: Long) {
        val retired = synchronized(lock) {
            if (source == 0L || source != currentScreenAudioSource) return
            currentScreenAudioSource = 0L
            userAudioEnabled = false
            mutableState.update { it.copy(shareSystemAudio = false) }
            sysAudioCapturer.also { sysAudioCapturer = null }
        }
        // The capture thread can be delivering its last failure under lock.
        // Join it after detaching, before the caller destroys its kernel source.
        runCatchingLogged(TAG, "close_retired_share_audio") { retired?.close() }
    }

    override fun submitQualityMode(mode: ShareQualityMode, applyIfCurrent: (() -> ShareQualityMode) -> Unit) =
        submitQualityMode(mode, { true }, applyIfCurrent)

    override fun submitQualityMode(
        mode: ShareQualityMode,
        isCurrent: () -> Boolean,
        applyIfCurrent: (() -> ShareQualityMode) -> Unit,
    ) {
        val generation = activeGeneration
        val handler = readerHandler
        val posted = mutableState.value.active && handler?.post {
            if (generation != activeGeneration || !isCurrent()) return@post
            applyCaptureConfiguration(generation, mode, isCurrent = isCurrent, applyIfCurrent = applyIfCurrent)
        } == true
        if (!posted) applyIfCurrent { mutableState.value.qualityMode }
    }

    // Resize callbacks and quality changes are serialized by the capture handler.
    // Only the resource exchange is locked. Codec setup and joining the retired
    // codec thread must not block a callback that needs the same lock.
    private fun applyCaptureConfiguration(
        generation: Long,
        requestedMode: ShareQualityMode? = null,
        onFirstFrame: (() -> Unit)? = null,
        isCurrent: () -> Boolean = { true },
        applyIfCurrent: (() -> ShareQualityMode) -> Unit = { apply -> apply() },
        resume: Any? = null,
    ) {
        val display: VirtualDisplay
        val handler: Handler
        val oldReader: ImageReader?
        val oldEncoder: SurfaceVideoCodecEncoder?
        val oldWidth: Int
        val oldHeight: Int
        val width: Int
        val height: Int
        val source: Long
        val density: Int
        val previous: ShareQualityMode
        val mode: ShareQualityMode
        val useEncoder: Boolean
        synchronized(lock) {
            if (generation != activeGeneration || (resume != null && !output.isCurrent(resume))) return
            display = virtualDisplay ?: return
            handler = readerHandler ?: return
            oldReader = imageReader
            oldEncoder = surfaceEncoder
            useEncoder = usesEncoder
            if (resume != null) {
                imageReader = null
                surfaceEncoder = null
            }
            oldWidth = activeCaptureWidth
            oldHeight = activeCaptureHeight
            source = currentScreenVideoSource
            density = rawDensityDpi
            previous = mutableState.value.qualityMode
            mode = requestedMode ?: previous
            val size = computeAlignedCaptureSize(rawScreenWidth, rawScreenHeight, mode)
            width = size.first
            height = size.second
        }

        val rebuilding = resume != null
        if (resume != null) {
            // Drain and retire the old producer before creating a new one, even
            // when dimensions match. An old codec packet or queued image must
            // never be accepted as the first output after a privacy pause.
            closeCaptureSink(oldEncoder, oldReader)
            if (generation != activeGeneration || !output.isCurrent(resume)) return
        }
        val resize = width != oldWidth || height != oldHeight
        val replace = resize || rebuilding
        var nextEncoder: SurfaceVideoCodecEncoder? = null
        var nextReader: ImageReader? = null
        var displayChanged = false
        var committed = false
        try {
            if (replace && isCurrent()) {
                if (useEncoder) {
                    nextEncoder = runCatchingLogged(TAG, "create_resized_encoder") {
                        createSurfaceEncoderForCapture(generation, width, height, mode, source, onFirstFrame)
                    }.getOrNull()
                } else {
                    nextReader = runCatchingLogged(TAG, "create_resized_reader") {
                        createScreenImageReader(generation, source, width, height, handler, onFirstFrame)
                    }.getOrNull()
                }
            }
            if (generation != activeGeneration || !isCurrent() || (resume != null && !output.isCurrent(resume))) return
            val surface = nextEncoder?.inputSurface ?: nextReader?.surface
            val prepared = !replace || (surface != null && (!resize || runCatchingLogged(TAG, "resize_virtual_display") {
                displayChanged = true
                display.resize(width, height, density)
            }.isSuccess))
            applyIfCurrent {
                synchronized(lock) {
                    if (generation != activeGeneration || virtualDisplay !== display ||
                        (resume != null && !output.isCurrent(resume))) return@synchronized previous
                    if (replace) {
                        // Serialize the actual Surface switch with synchronous pause.
                        // No encoder construction, close or join occurs in this section.
                        fun install(): Boolean {
                            if (!prepared || runCatchingLogged(TAG, "install_share_surface") {
                                    display.surface = if (pausedFlag && !rebuilding) null else surface
                                }.isFailure) return false
                            surfaceEncoder = nextEncoder
                            imageReader = nextReader
                            activeCaptureWidth = width
                            activeCaptureHeight = height
                            return true
                        }
                        val installed = if (resume != null) output.complete(resume, ::install) else install()
                        if (!installed) {
                            if (!rebuilding) {
                                mutableState.update { it.copy(statusMessage = AppStrings.get(S.media_share_resize_failed)) }
                            }
                            return@synchronized previous
                        }
                    }
                    committed = true
                    if (resume != null) {
                        pausedByCallFlag = false
                        pipelineState = ScreenShareCodecPipelineState.ActiveSurfaceStreaming
                        sysAudioCapturer?.setPaused(!userAudioEnabled)
                    }
                    targetMinIntervalNs = 1_000_000_000L / targetFpsFor(mode)
                    val cropActive = computeCropRowsLocked(width, height) > 0
                    mutableState.update {
                        it.copy(
                            qualityMode = mode,
                            width = width,
                            height = height,
                            targetFps = targetFpsFor(mode),
                            estimatedBitrateKbps = if (mode != previous) targetBitrateKbpsFor(mode)
                                else it.estimatedBitrateKbps,
                            statusBarCropActive = cropActive,
                            paused = pausedFlag,
                            pausedBySystemCall = pausedByCallFlag,
                            statusMessage = when {
                                !rebuilding -> it.statusMessage
                                it.capturedContentVisible -> null
                                else -> AppStrings.get(S.media_share_content_hidden)
                            }
                        )
                    }
                    mode
                }
            }
            if (committed && generation == activeGeneration && !replace && mode != previous) {
                oldEncoder?.updateBitrate(targetBitrateKbpsFor(mode) * 1000)
            }
        } finally {
            if (replace) {
                if (!committed && displayChanged && generation == activeGeneration) {
                    runCatchingLogged(TAG, "rollback_virtual_display") { display.resize(oldWidth, oldHeight, density) }
                }
                if (!committed) closeCaptureSink(nextEncoder, nextReader)
                else if (!rebuilding) closeCaptureSink(oldEncoder, oldReader)
            }
        }
    }

    private fun closeCaptureSink(encoder: SurfaceVideoCodecEncoder?, reader: ImageReader?) {
        runCatchingLogged(TAG, "close_retired_encoder") { encoder?.close() }
        runCatchingLogged(TAG, "close_retired_reader") { reader?.close() }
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
            output.reset()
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
        if (prevProj != null && prevCallback != null) {
            runCatchingLogged(TAG, "unregister_media_projection") { prevProj.unregisterCallback(prevCallback) }
        }
        runCatchingLogged(TAG, "stop_media_projection") { prevProj?.stop() }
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
