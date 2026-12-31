// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.kernel.CohavoraLog
import android.view.Surface
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.VideoRendererMetrics
import com.cohavora.kernel.KernelV1
import java.nio.ByteBuffer
import java.util.ArrayDeque
import java.util.concurrent.CountDownLatch
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors
import java.util.concurrent.ScheduledExecutorService
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicLong
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow

interface FrameAccessBackend {
    fun notifyRendered(frameHandle: Long, drawUs: Long) {}
    fun frameTraceId(frameHandle: Long): Long = 0L
    fun copyAsI420(frameHandle: Long): Long = 0L
    fun frameInfo(frameHandle: Long): LongArray?
    fun nativeFrameInfo(frameHandle: Long): LongArray?
    fun copyPlane(frameHandle: Long, index: Int): ByteArray?
    fun copyPlaneInto(frameHandle: Long, index: Int, destination: ByteBuffer): Int = -1
    fun releaseFrame(frameHandle: Long, syncKind: Int, value: Long, handle: Long, fd: Int)
}

interface GlRendererBackend {
    val isAvailable: Boolean
    fun createContext(): Long
    fun destroyContext(ctxHandle: Long)
    fun attachWindow(ctxHandle: Long, surface: Surface): Long
    fun attachTestWindow(ctxHandle: Long, bindingKey: String): Long = 0L
    fun resizeWindow(windowHandle: Long, width: Int, height: Int)
    fun detachWindow(ctxHandle: Long, windowHandle: Long)
    fun drawHardwareBuffer(
        ctxHandle: Long,
        windowHandle: Long,
        ahbHandle: Long,
        readySyncKind: Int,
        readySyncFd: Int,
        srcWidth: Int,
        srcHeight: Int,
        rotationDeg: Int,
        mirrorX: Boolean
    ): Int

    fun drawI420(
        ctxHandle: Long,
        windowHandle: Long,
        yArr: ByteArray,
        yStride: Int,
        uArr: ByteArray,
        uStride: Int,
        vArr: ByteArray,
        vStride: Int,
        srcWidth: Int,
        srcHeight: Int,
        rotationDeg: Int,
        colorMatrix: Int,
        colorRange: Int,
        mirrorX: Boolean
    ): Boolean

    fun drawI420Direct(
        ctxHandle: Long,
        windowHandle: Long,
        yBuf: ByteBuffer,
        yBytes: Int,
        yStride: Int,
        uBuf: ByteBuffer,
        uBytes: Int,
        uStride: Int,
        vBuf: ByteBuffer,
        vBytes: Int,
        vStride: Int,
        srcWidth: Int,
        srcHeight: Int,
        rotationDeg: Int,
        colorMatrix: Int,
        colorRange: Int,
        mirrorX: Boolean
    ): Boolean = false

    fun closeFd(fd: Int)

    fun enableWindowTimestamps(ctxHandle: Long, windowHandle: Long): Boolean = false

    fun beginFrameTimestamp(ctxHandle: Long, windowHandle: Long): Long = -1L

    fun pollFrameTimestamp(ctxHandle: Long, windowHandle: Long, eglFrameId: Long): Long = Long.MIN_VALUE
}

data class FramePresentationEvent(
    val trackKey: String,
    val frameId: Long,
    val status: Int,
    val source: Int,
    val presentId: Long,
    val presentRefreshCount: Int,
    val syncRefreshCount: Int,
    val presentedAtSteadyUs: Long
)

object KernelFrameAccessBackend : FrameAccessBackend {
    override fun notifyRendered(frameHandle: Long, drawUs: Long) =
        KernelV1.videoFrameNotifyRendered(frameHandle, drawUs)

    override fun frameTraceId(frameHandle: Long): Long = KernelV1.videoFrameTraceId(frameHandle)

    override fun copyAsI420(frameHandle: Long): Long = KernelV1.copyAsI420(frameHandle)
    override fun frameInfo(frameHandle: Long): LongArray? = KernelV1.frameInfo(frameHandle)
    override fun nativeFrameInfo(frameHandle: Long): LongArray? = KernelV1.nativeFrameInfo(frameHandle)
    override fun copyPlane(frameHandle: Long, index: Int): ByteArray? = KernelV1.copyPlane(frameHandle, index)
    override fun copyPlaneInto(frameHandle: Long, index: Int, destination: ByteBuffer): Int =
        KernelV1.copyPlaneInto(frameHandle, index, destination)
    override fun releaseFrame(frameHandle: Long, syncKind: Int, value: Long, handle: Long, fd: Int) {
        KernelV1.releaseFrame(frameHandle, syncKind, value, handle, fd)
    }
}

object NativeGlRendererBackend : GlRendererBackend {
    override val isAvailable: Boolean
        get() = NativeSurfaceRendererBridge.isAvailable

    override fun createContext(): Long = NativeSurfaceRendererBridge.nativeCreateContext()
    override fun destroyContext(ctxHandle: Long) = NativeSurfaceRendererBridge.nativeDestroyContext(ctxHandle)
    override fun attachWindow(ctxHandle: Long, surface: Surface): Long =
        NativeSurfaceRendererBridge.nativeAttachWindow(ctxHandle, surface)

    override fun resizeWindow(windowHandle: Long, width: Int, height: Int) =
        NativeSurfaceRendererBridge.nativeResizeWindow(windowHandle, width, height)

    override fun detachWindow(ctxHandle: Long, windowHandle: Long) =
        NativeSurfaceRendererBridge.nativeDetachWindow(ctxHandle, windowHandle)

    override fun drawHardwareBuffer(
        ctxHandle: Long,
        windowHandle: Long,
        ahbHandle: Long,
        readySyncKind: Int,
        readySyncFd: Int,
        srcWidth: Int,
        srcHeight: Int,
        rotationDeg: Int,
        mirrorX: Boolean
    ): Int = NativeSurfaceRendererBridge.nativeDrawHardwareBuffer(
        ctxHandle,
        windowHandle,
        ahbHandle,
        readySyncKind,
        readySyncFd,
        srcWidth,
        srcHeight,
        rotationDeg,
        mirrorX
    )

    override fun drawI420(
        ctxHandle: Long,
        windowHandle: Long,
        yArr: ByteArray,
        yStride: Int,
        uArr: ByteArray,
        uStride: Int,
        vArr: ByteArray,
        vStride: Int,
        srcWidth: Int,
        srcHeight: Int,
        rotationDeg: Int,
        colorMatrix: Int,
        colorRange: Int,
        mirrorX: Boolean
    ): Boolean = NativeSurfaceRendererBridge.nativeDrawI420(
        ctxHandle,
        windowHandle,
        yArr,
        yStride,
        uArr,
        uStride,
        vArr,
        vStride,
        srcWidth,
        srcHeight,
        rotationDeg,
        colorMatrix,
        colorRange,
        mirrorX
    )

    override fun drawI420Direct(
        ctxHandle: Long,
        windowHandle: Long,
        yBuf: ByteBuffer,
        yBytes: Int,
        yStride: Int,
        uBuf: ByteBuffer,
        uBytes: Int,
        uStride: Int,
        vBuf: ByteBuffer,
        vBytes: Int,
        vStride: Int,
        srcWidth: Int,
        srcHeight: Int,
        rotationDeg: Int,
        colorMatrix: Int,
        colorRange: Int,
        mirrorX: Boolean
    ): Boolean = NativeSurfaceRendererBridge.nativeDrawI420Direct(
        ctxHandle,
        windowHandle,
        yBuf,
        yBytes,
        yStride,
        uBuf,
        uBytes,
        uStride,
        vBuf,
        vBytes,
        vStride,
        srcWidth,
        srcHeight,
        rotationDeg,
        colorMatrix,
        colorRange,
        mirrorX
    )

    override fun closeFd(fd: Int) = NativeSurfaceRendererBridge.nativeCloseFd(fd)

    override fun enableWindowTimestamps(ctxHandle: Long, windowHandle: Long): Boolean =
        NativeSurfaceRendererBridge.nativeEnableWindowTimestamps(ctxHandle, windowHandle)

    override fun beginFrameTimestamp(ctxHandle: Long, windowHandle: Long): Long =
        NativeSurfaceRendererBridge.nativeBeginFrameTimestamp(ctxHandle, windowHandle)

    override fun pollFrameTimestamp(ctxHandle: Long, windowHandle: Long, eglFrameId: Long): Long =
        NativeSurfaceRendererBridge.nativePollFrameTimestamp(ctxHandle, windowHandle, eglFrameId)
}

/**
 * Bounded latest-frame zero-copy video router (Bounded Latest-Frame Router):
 * - WebRTC/Kernel callback threads only perform O(1) swap and stale-frame drop under lock without touching GL / Surface;
 * - A dedicated single-threaded EGL/GLES2 render loop binds the latest ANativeWindow for each binding key;
 * - Prefers AHardwareBuffer -> EGLImageKHR zero-copy rendering with sync_fd passthrough, falling back to I420 -> GLES2 GPU rendering.
 */
class VideoRenderRouter(
    private val frameBackend: FrameAccessBackend = KernelFrameAccessBackend,
    private val glBackend: GlRendererBackend = NativeGlRendererBackend,
    private val renderExecutor: ExecutorService = Executors.newSingleThreadExecutor { r ->
        Thread(r, "cohavora-gl-render")
    },
    private val steadyClockNanos: () -> Long = { System.nanoTime() }
) : AutoCloseable {

    companion object {
        const val PRESENTATION_PENDING = 0
        const val PRESENTATION_CONFIRMED = 1
        const val PRESENTATION_SUPERSEDED = 2
        const val PRESENTATION_DISJOINT = 3
        const val PRESENTATION_TIMEOUT = 5
        const val PRESENTATION_UNSUPPORTED = 6
        const val PRESENTATION_RESET = 7
        const val PRESENTATION_SRC_EXTERNAL_NATIVE = 4

        private const val MAX_PENDING_PRESENTATIONS = 8
        private const val PRESENTATION_TIMEOUT_US = 200_000L
        private const val PRESENTATION_POLL_INTERVAL_MS = 25L
        private const val EGL_TIMESTAMP_PENDING = -2L
    }

    private data class PendingPresentation(
        val frameId: Long,
        val eglFrameId: Long,
        val presentId: Long,
        val submittedSteadyNs: Long
    )

    private class SurfaceSlot(
        val key: String,
        @Volatile var mirrorX: Boolean,
        @Volatile var width: Int,
        @Volatile var height: Int,
        val ownerToken: Any? = null
    ) {
        @Volatile
        var active: Boolean = true
        val renderBlocked = AtomicBoolean(false)
        var windowHandle: Long = 0L
        var pendingFrame: Long = 0L
        var lastAppliedWidth: Int = 0
        var lastAppliedHeight: Int = 0
        @Volatile
        var lastContentWidth: Int = 0
        @Volatile
        var lastContentHeight: Int = 0
        var firstFrameNotified: Boolean = false
        var timestampsAttempted: Boolean = false
        var timestampsSupported: Boolean = false
        var nextPresentId: Long = 1L
        val pendingPresentations = ArrayDeque<PendingPresentation>(MAX_PENDING_PRESENTATIONS)
    }

    private val lock = Any()
    private val presentationLock = Any()
    private val slots = LinkedHashMap<String, SurfaceSlot>()
    private val closed = AtomicBoolean(false)
    private val hwZeroCopyFrames = AtomicLong(0L)
    private val i420GpuFrames = AtomicLong(0L)
    private val droppedFrames = AtomicLong(0L)
    private val cpuSyncFallbacks = AtomicLong(0L)

    @Volatile
    private var activeEpoch: Long? = null

    @Volatile
    private var onTrackSizeChangedListener: ((bindingKey: String, width: Int, height: Int) -> Unit)? = null

    @Volatile
    private var onFirstFrameRenderedListener: ((bindingKey: String) -> Unit)? = null

    @Volatile
    private var presentationReporter: ((FramePresentationEvent) -> Unit)? = null

    fun setOnTrackSizeChangedListener(listener: ((bindingKey: String, width: Int, height: Int) -> Unit)?) {
        onTrackSizeChangedListener = listener
    }

    fun setOnFirstFrameRenderedListener(listener: ((bindingKey: String) -> Unit)?) {
        onFirstFrameRenderedListener = listener
    }

    fun setPresentationReporter(reporter: ((FramePresentationEvent) -> Unit)?) {
        val prev = presentationReporter
        presentationReporter = reporter
        if (reporter == null) {
            synchronized(presentationLock) {
                presentationPollScheduled = false
            }
            drainAllPendingAsReset(prev)
        }
    }

    private var drainScheduled = false
    private var presentationPollScheduled = false
    @Volatile
    private var presentationScheduler: ScheduledExecutorService? = null
    private var glContextHandle: Long = 0L
    private var renderThreadId: Long = -1L
    private var i420YBuf: ByteBuffer? = null
    private var i420UBuf: ByteBuffer? = null
    private var i420VBuf: ByteBuffer? = null

    private fun ensureDirectBuffer(current: ByteBuffer?, requiredBytes: Int): ByteBuffer? {
        if (requiredBytes <= 0) return null
        return if (current != null && current.isDirect && current.capacity() >= requiredBytes) {
            current
        } else {
            ByteBuffer.allocateDirect(requiredBytes)
        }
    }

    private val mutableMetrics = MutableStateFlow(
        VideoRendererMetrics(
            rendererModeLabel = AppStrings.get(
                if (glBackend.isAvailable) S.media_renderer_gles2_ready else S.media_renderer_native_not_loaded
            )
        )
    )
    val metrics: StateFlow<VideoRendererMetrics> = mutableMetrics.asStateFlow()

    fun bindEpoch(epoch: Long?) {
        val toRelease = mutableListOf<Long>()
        val activeSlots = synchronized(lock) {
            activeEpoch = epoch
            slots.values.forEach { slot ->
                if (slot.pendingFrame != 0L) {
                    toRelease.add(slot.pendingFrame)
                    slot.pendingFrame = 0L
                }
            }
            slots.values.toList()
        }
        toRelease.forEach { releaseCpuSync(it) }
        val reporter = presentationReporter
        activeSlots.forEach { drainSlotPendingAsReset(it, reporter) }
    }

    fun attachSurface(
        bindingKey: String,
        surface: Surface,
        width: Int,
        height: Int,
        mirrorX: Boolean = false
    ) {
        if (closed.get() || bindingKey.isBlank() || !surface.isValid) return
        CohavoraLog.i("CohavoraE2E", "VideoRenderRouter", "attachSurface surfaceRef=${CohavoraLog.ref(bindingKey)} ${width}x${height}")
        attachTargetInternal(
            bindingKey = bindingKey,
            width = width,
            height = height,
            mirrorX = mirrorX,
            ownerToken = surface,
            isStillValid = { surface.isValid },
            openWindow = { ctx -> glBackend.attachWindow(ctx, surface) }
        )
    }

    internal fun attachTestSurface(
        bindingKey: String,
        width: Int,
        height: Int,
        mirrorX: Boolean = false,
        ownerToken: Any? = null
    ) {
        if (closed.get() || bindingKey.isBlank()) return
        attachTargetInternal(
            bindingKey = bindingKey,
            width = width,
            height = height,
            mirrorX = mirrorX,
            ownerToken = ownerToken,
            isStillValid = { true },
            openWindow = { ctx -> glBackend.attachTestWindow(ctx, bindingKey) }
        )
    }

    private fun attachTargetInternal(
        bindingKey: String,
        width: Int,
        height: Int,
        mirrorX: Boolean,
        ownerToken: Any?,
        isStillValid: () -> Boolean,
        openWindow: (ctx: Long) -> Long
    ) {
        val replaced = synchronized(lock) {
            val prev = slots.remove(bindingKey)
            val newSlot = SurfaceSlot(bindingKey, mirrorX, width, height, ownerToken)
            slots[bindingKey] = newSlot
            newSlot to prev
        }
        val newSlot = replaced.first
        val oldSlot = replaced.second
        if (oldSlot != null) {
            oldSlot.renderBlocked.set(true)
            val stalePending = synchronized(lock) {
                oldSlot.active = false
                oldSlot.pendingFrame.also { oldSlot.pendingFrame = 0L }
            }
            if (stalePending != 0L) releaseCpuSync(stalePending)
            drainSlotPendingAsReset(oldSlot, presentationReporter)
            runCatching {
                renderExecutor.execute {
                    if (oldSlot.windowHandle != 0L && glContextHandle != 0L) {
                        glBackend.detachWindow(glContextHandle, oldSlot.windowHandle)
                        oldSlot.windowHandle = 0L
                    }
                }
            }
        }

        publishMetrics()
        runCatching {
            renderExecutor.execute {
                renderThreadId = Thread.currentThread().id
                val stillActive = synchronized(lock) { newSlot.active && !closed.get() }
                if (!stillActive || !isStillValid()) return@execute
                val ctx = ensureGlContextOnRenderThread()
                if (ctx != 0L) {
                    val win = openWindow(ctx)
                    synchronized(lock) {
                        if (newSlot.active && !closed.get()) {
                            newSlot.windowHandle = win
                            if (win != 0L && presentationReporter != null && !newSlot.timestampsAttempted) {
                                newSlot.timestampsAttempted = true
                                newSlot.timestampsSupported = glBackend.enableWindowTimestamps(ctx, win)
                            }
                            val targetW = newSlot.width
                            val targetH = newSlot.height
                            if (targetW > 0 && targetH > 0 && win != 0L) {
                                glBackend.resizeWindow(win, targetW, targetH)
                                newSlot.lastAppliedWidth = targetW
                                newSlot.lastAppliedHeight = targetH
                            }
                        } else if (win != 0L) {
                            glBackend.detachWindow(ctx, win)
                        }
                    }
                }
                publishMetrics()
            }
        }
    }

    fun resizeSurface(bindingKey: String, width: Int, height: Int) {
        if (closed.get() || width <= 0 || height <= 0) return
        val slot = synchronized(lock) { slots[bindingKey] } ?: return
        slot.width = width
        slot.height = height
        runCatching {
            renderExecutor.execute {
                val win = slot.windowHandle
                if (slot.active && win != 0L) {
                    glBackend.resizeWindow(win, width, height)
                    slot.lastAppliedWidth = width
                    slot.lastAppliedHeight = height
                }
            }
        }
    }

    fun detachSurface(
        bindingKey: String,
        expectedSurface: Surface? = null,
        onDetached: (() -> Unit)? = null
    ) {
        detachSurfaceByToken(bindingKey, expectedSurface, onDetached)
    }

    internal fun detachSurfaceByToken(
        bindingKey: String,
        expectedToken: Any? = null,
        onDetached: (() -> Unit)? = null
    ) {
        CohavoraLog.i("CohavoraE2E", "VideoRenderRouter", "detachSurface surfaceRef=${CohavoraLog.ref(bindingKey)}")
        var earlyExit = false
        var slot: SurfaceSlot? = null
        var stalePending = 0L
        synchronized(lock) {
            val existing = slots[bindingKey]
            if (existing == null || (expectedToken != null && existing.ownerToken !== expectedToken)) {
                earlyExit = true
            } else {
                val removedSlot = slots.remove(bindingKey)
                if (removedSlot == null) {
                    earlyExit = true
                } else {
                    removedSlot.renderBlocked.set(true)
                    removedSlot.active = false
                    stalePending = removedSlot.pendingFrame
                    removedSlot.pendingFrame = 0L
                    slot = removedSlot
                }
            }
        }
        if (earlyExit || slot == null) {
            if (onDetached != null) {
                if (Thread.currentThread().id == renderThreadId || closed.get()) {
                    onDetached.invoke()
                } else if (runCatching { renderExecutor.execute { onDetached.invoke() } }.isFailure) {
                    onDetached.invoke()
                }
            }
            return
        }
        if (stalePending != 0L) {
            releaseCpuSync(stalePending)
        }
        drainSlotPendingAsReset(slot!!, presentationReporter)
        publishMetrics()

        val activeSlot = slot!!
        if (Thread.currentThread().id == renderThreadId) {
            val win = activeSlot.windowHandle
            activeSlot.windowHandle = 0L
            if (win != 0L && glContextHandle != 0L) {
                glBackend.detachWindow(glContextHandle, win)
            }
            onDetached?.invoke()
            return
        }

        val latch = CountDownLatch(1)
        val submitted = runCatching {
            renderExecutor.execute {
                try {
                    val win = activeSlot.windowHandle
                    activeSlot.windowHandle = 0L
                    if (win != 0L && glContextHandle != 0L) {
                        glBackend.detachWindow(glContextHandle, win)
                    }
                } finally {
                    latch.countDown()
                    onDetached?.invoke()
                }
            }
            true
        }.getOrDefault(false)
        if (!submitted) {
            onDetached?.invoke()
        } else if (onDetached == null) {
            runCatching { latch.await(500L, TimeUnit.MILLISECONDS) }
        }
    }

    fun offerFrame(
        epoch: Long,
        participantIdentity: String,
        trackSid: String,
        frameHandle: Long
    ) {
        if (frameHandle == 0L) return
        val fullKey = "$participantIdentity:$trackSid"
        var displacedFrame = 0L
        var accepted = false
        var shouldSchedule = false

        synchronized(lock) {
            if (!closed.get() && activeEpoch == epoch) {
                val slot = slots[fullKey] ?: slots[participantIdentity]
                if (slot != null && slot.active) {
                    displacedFrame = slot.pendingFrame
                    slot.pendingFrame = frameHandle
                    accepted = true
                    if (!drainScheduled) {
                        drainScheduled = true
                        shouldSchedule = true
                    }
                }
            }
        }

        if (!accepted) {
            releaseCpuSync(frameHandle)
            return
        }
        if (displacedFrame != 0L) {
            droppedFrames.incrementAndGet()
            releaseCpuSync(displacedFrame)
            publishMetrics()
        }
        if (shouldSchedule) {
            val ok = runCatching {
                renderExecutor.execute(::drainLoop)
                true
            }.getOrDefault(false)
            if (!ok) {
                val leftover = synchronized(lock) {
                    drainScheduled = false
                    slots[fullKey]?.pendingFrame?.also { slots[fullKey]?.pendingFrame = 0L }
                        ?: slots[participantIdentity]?.pendingFrame?.also { slots[participantIdentity]?.pendingFrame = 0L }
                        ?: 0L
                }
                if (leftover != 0L) releaseCpuSync(leftover)
            }
        }
    }

    internal fun flushForTesting(timeoutMs: Long = 2_000L): Boolean {
        val latch = CountDownLatch(1)
        val submitted = runCatching {
            renderExecutor.execute { latch.countDown() }
            true
        }.getOrDefault(false)
        if (!submitted) return false
        return latch.await(timeoutMs, TimeUnit.MILLISECONDS)
    }

    internal fun pollPresentationsForTesting(timeoutMs: Long = 2_000L): Boolean {
        val latch = CountDownLatch(1)
        val submitted = runCatching {
            renderExecutor.execute {
                try {
                    pollPresentationsOnRenderThread()
                } finally {
                    latch.countDown()
                }
            }
            true
        }.getOrDefault(false)
        if (!submitted) return false
        return latch.await(timeoutMs, TimeUnit.MILLISECONDS)
    }

    private fun drainLoop() {
        renderThreadId = Thread.currentThread().id
        val readySlots = synchronized(lock) {
            drainScheduled = false
            slots.values.filter { it.active && it.pendingFrame != 0L }
        }
        for (slot in readySlots) {
            val frame = synchronized(lock) {
                slot.pendingFrame.also { slot.pendingFrame = 0L }
            }
            if (frame != 0L) renderOneFrame(slot, frame)
        }
    }

    private fun renderOneFrame(
        slot: SurfaceSlot,
        frameHandle: Long,
        inheritedDrawStartNanos: Long = 0L,
        inheritedTraceFrameId: Long = 0L
    ) {
        var released = false
        try {
            val ctx = ensureGlContextOnRenderThread()
            val win = slot.windowHandle
            if (ctx == 0L || win == 0L || !slot.active || slot.renderBlocked.get()) {
                return
            }
            val targetW = slot.width
            val targetH = slot.height
            if (targetW > 0 && targetH > 0 &&
                (slot.lastAppliedWidth != targetW || slot.lastAppliedHeight != targetH)
            ) {
                glBackend.resizeWindow(win, targetW, targetH)
                slot.lastAppliedWidth = targetW
                slot.lastAppliedHeight = targetH
            }

            val info = frameBackend.frameInfo(frameHandle) ?: return
            if (info.size < 11) return
            val pixelFormat = info[0].toInt()
            val width = info[1].toInt()
            val height = info[2].toInt()
            val rotation = info[3].toInt()
            val matrix = info[4].toInt()
            val range = info[5].toInt()
            val planeCount = info[7].toInt()
            val stride0 = info[8].toInt()
            val stride1 = info[9].toInt()
            val stride2 = info[10].toInt()
            if (width <= 0 || height <= 0) return
            val normalizedRot = ((rotation % 360) + 360) % 360
            val effectiveW = if (normalizedRot == 90 || normalizedRot == 270) height else width
            val effectiveH = if (normalizedRot == 90 || normalizedRot == 270) width else height
            if (slot.lastContentWidth != effectiveW || slot.lastContentHeight != effectiveH) {
                slot.lastContentWidth = effectiveW
                slot.lastContentHeight = effectiveH
                runCatching { onTrackSizeChangedListener?.invoke(slot.key, effectiveW, effectiveH) }
            }

            val reporter = presentationReporter
            if (reporter != null && !slot.timestampsAttempted) {
                slot.timestampsAttempted = true
                slot.timestampsSupported = glBackend.enableWindowTimestamps(ctx, win)
            }
            val traceFrameId = if (inheritedTraceFrameId > 0L) {
                inheritedTraceFrameId
            } else if (reporter != null) {
                frameBackend.frameTraceId(frameHandle)
            } else {
                0L
            }

            val nativeInfo = if (pixelFormat == NativeSurfaceRendererBridge.PIXEL_FORMAT_NATIVE) {
                frameBackend.nativeFrameInfo(frameHandle)
            } else null
            val drawStart = if (inheritedDrawStartNanos != 0L) inheritedDrawStartNanos else System.nanoTime()
            if (nativeInfo != null && nativeInfo.size >= 8 &&
                nativeInfo[0].toInt() == NativeSurfaceRendererBridge.NATIVE_FRAME_AHARDWAREBUFFER &&
                nativeInfo[2] != 0L
            ) {
                val ahbHandle = nativeInfo[2]
                val readySyncKind = nativeInfo[4].toInt()
                val readySyncFd = nativeInfo[7].toInt()
                if (!slot.active || slot.renderBlocked.get()) return
                val eglFrameId = if (reporter != null && traceFrameId > 0L && slot.timestampsSupported) {
                    glBackend.beginFrameTimestamp(ctx, win)
                } else {
                    -1L
                }
                val drawResult = glBackend.drawHardwareBuffer(
                    ctxHandle = ctx,
                    windowHandle = win,
                    ahbHandle = ahbHandle,
                    readySyncKind = readySyncKind,
                    readySyncFd = readySyncFd,
                    srcWidth = width,
                    srcHeight = height,
                    rotationDeg = rotation,
                    mirrorX = slot.mirrorX
                )
                if (drawResult != NativeSurfaceRendererBridge.DRAW_FAILED) {
                    frameBackend.notifyRendered(frameHandle, (System.nanoTime() - drawStart) / 1_000L)
                    notifySlotRendered(slot, traceFrameId, eglFrameId, reporter)
                    if (drawResult >= 0) {
                        frameBackend.releaseFrame(
                            frameHandle,
                            NativeSurfaceRendererBridge.SYNC_POSIX_FD,
                            0L,
                            0L,
                            drawResult
                        )
                        glBackend.closeFd(drawResult)
                    } else {
                        cpuSyncFallbacks.incrementAndGet()
                        frameBackend.releaseFrame(frameHandle, 0, 0L, 0L, -1)
                    }
                    released = true
                    val hw = hwZeroCopyFrames.incrementAndGet()
                    if (hw == 1L || hw % 60L == 0L) {
                        CohavoraLog.i(
                            "CohavoraE2E",
                            "VideoRenderRouter", "path=AHardwareBufferZeroCopy surfaceRef=${CohavoraLog.ref(slot.key)} ${width}x${height} hw=$hw i420=${i420GpuFrames.get()} dropped=${droppedFrames.get()} syncFallback=${cpuSyncFallbacks.get()} activeSurfaces=${metrics.value.activeSurfaces}"
                        )
                    }
                    publishMetrics()
                    return
                }
            }
            if (pixelFormat == NativeSurfaceRendererBridge.PIXEL_FORMAT_NATIVE) {
                val copy = frameBackend.copyAsI420(frameHandle)
                if (copy != 0L) renderOneFrame(slot, copy, drawStart, traceFrameId)
                else droppedFrames.incrementAndGet()
                return
            }

            if (pixelFormat == NativeSurfaceRendererBridge.PIXEL_FORMAT_I420 && planeCount == 3) {
                var ok = false
                var directAttempted = false
                var eglFrameId = -1L
                val cw = (width + 1) / 2
                val ch = (height + 1) / 2
                val yReq = if (stride0 >= width && height > 0) stride0.toLong() * height.toLong() else -1L
                val uReq = if (stride1 >= cw && ch > 0) stride1.toLong() * ch.toLong() else -1L
                val vReq = if (stride2 >= cw && ch > 0) stride2.toLong() * ch.toLong() else -1L
                if (yReq in 1L..Int.MAX_VALUE.toLong() &&
                    uReq in 1L..Int.MAX_VALUE.toLong() &&
                    vReq in 1L..Int.MAX_VALUE.toLong()
                ) {
                    val yBuf = ensureDirectBuffer(i420YBuf, yReq.toInt())?.also { i420YBuf = it }
                    val uBuf = ensureDirectBuffer(i420UBuf, uReq.toInt())?.also { i420UBuf = it }
                    val vBuf = ensureDirectBuffer(i420VBuf, vReq.toInt())?.also { i420VBuf = it }
                    if (yBuf != null && uBuf != null && vBuf != null) {
                        val yBytes = frameBackend.copyPlaneInto(frameHandle, 0, yBuf)
                        val uBytes = if (yBytes > 0) frameBackend.copyPlaneInto(frameHandle, 1, uBuf) else -1
                        val vBytes = if (uBytes > 0) frameBackend.copyPlaneInto(frameHandle, 2, vBuf) else -1
                        if (yBytes > 0 && uBytes > 0 && vBytes > 0) {
                            if (!slot.active || slot.renderBlocked.get()) return
                            if (reporter != null && traceFrameId > 0L && slot.timestampsSupported) {
                                eglFrameId = glBackend.beginFrameTimestamp(ctx, win)
                            }
                            ok = glBackend.drawI420Direct(
                                ctxHandle = ctx,
                                windowHandle = win,
                                yBuf = yBuf,
                                yBytes = yBytes,
                                yStride = stride0,
                                uBuf = uBuf,
                                uBytes = uBytes,
                                uStride = stride1,
                                vBuf = vBuf,
                                vBytes = vBytes,
                                vStride = stride2,
                                srcWidth = width,
                                srcHeight = height,
                                rotationDeg = rotation,
                                colorMatrix = matrix,
                                colorRange = range,
                                mirrorX = slot.mirrorX
                            )
                            directAttempted = ok || !glBackend.isAvailable
                        }
                    }
                }
                if (!directAttempted) {
                    val y = frameBackend.copyPlane(frameHandle, 0) ?: return
                    val u = frameBackend.copyPlane(frameHandle, 1) ?: return
                    val v = frameBackend.copyPlane(frameHandle, 2) ?: return
                    if (!slot.active || slot.renderBlocked.get()) return
                    if (eglFrameId < 0L && reporter != null && traceFrameId > 0L && slot.timestampsSupported) {
                        eglFrameId = glBackend.beginFrameTimestamp(ctx, win)
                    }
                    ok = glBackend.drawI420(
                        ctxHandle = ctx,
                        windowHandle = win,
                        yArr = y,
                        yStride = stride0,
                        uArr = u,
                        uStride = stride1,
                        vArr = v,
                        vStride = stride2,
                        srcWidth = width,
                        srcHeight = height,
                        rotationDeg = rotation,
                        colorMatrix = matrix,
                        colorRange = range,
                        mirrorX = slot.mirrorX
                    )
                }
                if (ok) {
                    frameBackend.notifyRendered(frameHandle, (System.nanoTime() - drawStart) / 1_000L)
                    notifySlotRendered(slot, traceFrameId, eglFrameId, reporter)
                    val i420 = i420GpuFrames.incrementAndGet()
                    if (i420 == 1L || i420 % 60L == 0L) {
                        CohavoraLog.i(
                            "CohavoraE2E",
                            "VideoRenderRouter", "path=I420Gles2 surfaceRef=${CohavoraLog.ref(slot.key)} ${width}x${height} rot=$rotation hw=${hwZeroCopyFrames.get()} i420=$i420 dropped=${droppedFrames.get()} activeSurfaces=${metrics.value.activeSurfaces}"
                        )
                    }
                    publishMetrics()
                }
            }
        } finally {
            if (!released) {
                releaseCpuSync(frameHandle)
            }
        }
    }

    private fun notifySlotRendered(
        slot: SurfaceSlot,
        traceFrameId: Long,
        eglFrameId: Long,
        reporter: ((FramePresentationEvent) -> Unit)?
    ) {
        if (!slot.firstFrameNotified) {
            slot.firstFrameNotified = true
            runCatching { onFirstFrameRenderedListener?.invoke(slot.key) }
        }
        if (reporter == null || traceFrameId <= 0L) return
        if (!slot.timestampsSupported || eglFrameId < 0L) {
            runCatching {
                reporter.invoke(
                    FramePresentationEvent(
                        trackKey = slot.key,
                        frameId = traceFrameId,
                        status = PRESENTATION_UNSUPPORTED,
                        source = PRESENTATION_SRC_EXTERNAL_NATIVE,
                        presentId = 0L,
                        presentRefreshCount = 0,
                        syncRefreshCount = 0,
                        presentedAtSteadyUs = 0L
                    )
                )
            }
            return
        }
        val nowNs = steadyClockNanos()
        var evicted: PendingPresentation? = null
        synchronized(presentationLock) {
            if (slot.pendingPresentations.size >= MAX_PENDING_PRESENTATIONS) {
                evicted = slot.pendingPresentations.removeFirst()
            }
            slot.pendingPresentations.addLast(
                PendingPresentation(
                    frameId = traceFrameId,
                    eglFrameId = eglFrameId,
                    presentId = slot.nextPresentId++,
                    submittedSteadyNs = nowNs
                )
            )
        }
        evicted?.let { old ->
            runCatching {
                reporter.invoke(
                    FramePresentationEvent(
                        trackKey = slot.key,
                        frameId = old.frameId,
                        status = PRESENTATION_SUPERSEDED,
                        source = PRESENTATION_SRC_EXTERNAL_NATIVE,
                        presentId = old.presentId,
                        presentRefreshCount = 0,
                        syncRefreshCount = 0,
                        presentedAtSteadyUs = 0L
                    )
                )
            }
        }
        schedulePresentationPollIfNeeded()
    }

    private fun schedulePresentationPollIfNeeded() {
        if (closed.get() || presentationReporter == null) return
        val shouldSchedule = synchronized(presentationLock) {
            if (presentationPollScheduled) {
                false
            } else {
                presentationPollScheduled = true
                true
            }
        }
        if (!shouldSchedule) return
        val scheduler = ensurePresentationScheduler()
        if (scheduler == null) {
            synchronized(presentationLock) { presentationPollScheduled = false }
            return
        }
        val scheduled = runCatching {
            scheduler.schedule(
                {
                    synchronized(presentationLock) { presentationPollScheduled = false }
                    if (!closed.get() && presentationReporter != null) {
                        runCatching { renderExecutor.execute(::pollPresentationsOnRenderThread) }
                    }
                },
                PRESENTATION_POLL_INTERVAL_MS,
                TimeUnit.MILLISECONDS
            )
            true
        }.getOrDefault(false)
        if (!scheduled) {
            synchronized(presentationLock) { presentationPollScheduled = false }
        }
    }

    private fun ensurePresentationScheduler(): ScheduledExecutorService? {
        if (closed.get()) return null
        presentationScheduler?.let { return it }
        synchronized(presentationLock) {
            if (closed.get()) return null
            presentationScheduler?.let { return it }
            val exec = Executors.newSingleThreadScheduledExecutor { r ->
                Thread(r, "cohavora-pres-poll").apply { isDaemon = true }
            }
            presentationScheduler = exec
            return exec
        }
    }

    private fun pollPresentationsOnRenderThread() {
        if (closed.get()) return
        val reporter = presentationReporter ?: return
        val ctx = glContextHandle
        val activeEntries = synchronized(lock) {
            slots.values.map { it to (it.active && it.windowHandle != 0L && ctx != 0L) }
        }
        val toEmit = mutableListOf<FramePresentationEvent>()
        var anyPending = false
        val nowNs = steadyClockNanos()

        for ((slot, alive) in activeEntries) {
            val pendingCopy = synchronized(presentationLock) {
                if (slot.pendingPresentations.isEmpty()) null else slot.pendingPresentations.toList()
            } ?: continue

            val completed = HashSet<PendingPresentation>()
            for (entry in pendingCopy) {
                if (!alive) {
                    completed.add(entry)
                    toEmit.add(
                        FramePresentationEvent(
                            trackKey = slot.key,
                            frameId = entry.frameId,
                            status = PRESENTATION_RESET,
                            source = PRESENTATION_SRC_EXTERNAL_NATIVE,
                            presentId = entry.presentId,
                            presentRefreshCount = 0,
                            syncRefreshCount = 0,
                            presentedAtSteadyUs = 0L
                        )
                    )
                    continue
                }
                val rawTs = glBackend.pollFrameTimestamp(ctx, slot.windowHandle, entry.eglFrameId)
                when {
                    rawTs >= 0L -> {
                        completed.add(entry)
                        toEmit.add(
                            FramePresentationEvent(
                                trackKey = slot.key,
                                frameId = entry.frameId,
                                status = PRESENTATION_CONFIRMED,
                                source = PRESENTATION_SRC_EXTERNAL_NATIVE,
                                presentId = entry.presentId,
                                presentRefreshCount = 0,
                                syncRefreshCount = 0,
                                presentedAtSteadyUs = rawTs / 1_000L
                            )
                        )
                    }
                    rawTs == EGL_TIMESTAMP_PENDING -> {
                        val elapsedUs = (nowNs - entry.submittedSteadyNs) / 1_000L
                        if (elapsedUs >= PRESENTATION_TIMEOUT_US) {
                            completed.add(entry)
                            toEmit.add(
                                FramePresentationEvent(
                                    trackKey = slot.key,
                                    frameId = entry.frameId,
                                    status = PRESENTATION_TIMEOUT,
                                    source = PRESENTATION_SRC_EXTERNAL_NATIVE,
                                    presentId = entry.presentId,
                                    presentRefreshCount = 0,
                                    syncRefreshCount = 0,
                                    presentedAtSteadyUs = 0L
                                )
                            )
                        }
                    }
                    else -> {
                        completed.add(entry)
                        toEmit.add(
                            FramePresentationEvent(
                                trackKey = slot.key,
                                frameId = entry.frameId,
                                status = if (rawTs == Long.MIN_VALUE) PRESENTATION_UNSUPPORTED else PRESENTATION_DISJOINT,
                                source = PRESENTATION_SRC_EXTERNAL_NATIVE,
                                presentId = entry.presentId,
                                presentRefreshCount = 0,
                                syncRefreshCount = 0,
                                presentedAtSteadyUs = 0L
                            )
                        )
                    }
                }
            }
            synchronized(presentationLock) {
                if (completed.isNotEmpty()) {
                    slot.pendingPresentations.removeAll(completed)
                }
                if (slot.pendingPresentations.isNotEmpty()) {
                    anyPending = true
                }
            }
        }

        toEmit.forEach { ev -> runCatching { reporter.invoke(ev) } }
        if (anyPending && !closed.get() && presentationReporter != null) {
            schedulePresentationPollIfNeeded()
        }
    }

    private fun drainSlotPendingAsReset(
        slot: SurfaceSlot,
        reporter: ((FramePresentationEvent) -> Unit)?
    ) {
        val drained = synchronized(presentationLock) {
            if (slot.pendingPresentations.isEmpty()) emptyList()
            else slot.pendingPresentations.toList().also { slot.pendingPresentations.clear() }
        }
        if (reporter == null || drained.isEmpty()) return
        drained.forEach { entry ->
            runCatching {
                reporter.invoke(
                    FramePresentationEvent(
                        trackKey = slot.key,
                        frameId = entry.frameId,
                        status = PRESENTATION_RESET,
                        source = PRESENTATION_SRC_EXTERNAL_NATIVE,
                        presentId = entry.presentId,
                        presentRefreshCount = 0,
                        syncRefreshCount = 0,
                        presentedAtSteadyUs = 0L
                    )
                )
            }
        }
    }

    private fun drainAllPendingAsReset(reporter: ((FramePresentationEvent) -> Unit)?) {
        val allSlots = synchronized(lock) { slots.values.toList() }
        allSlots.forEach { drainSlotPendingAsReset(it, reporter) }
    }

    private fun ensureGlContextOnRenderThread(): Long {
        if (glContextHandle != 0L) return glContextHandle
        if (!glBackend.isAvailable) return 0L
        glContextHandle = glBackend.createContext()
        publishMetrics()
        return glContextHandle
    }

    internal fun discardFrame(frameHandle: Long) = releaseCpuSync(frameHandle)

    private fun releaseCpuSync(frameHandle: Long) {
        if (frameHandle != 0L) {
            frameBackend.releaseFrame(frameHandle, 0, 0L, 0L, -1)
        }
    }

    fun refreshLocaleLabels() {
        publishMetrics()
    }

    private fun publishMetrics() {
        val activeCount = synchronized(lock) { slots.count { it.value.active } }
        val hwCount = hwZeroCopyFrames.get()
        val i420Count = i420GpuFrames.get()
        val label = AppStrings.get(
            when {
                !glBackend.isAvailable -> S.media_renderer_native_not_loaded
                hwCount > 0L -> S.media_renderer_ahb_zerocopy_gles2
                i420Count > 0L -> S.media_renderer_i420_gles2_gpu
                else -> S.media_renderer_gles2_ready
            }
        )
        mutableMetrics.value = VideoRendererMetrics(
            activeSurfaces = activeCount,
            hwZeroCopyFrames = hwCount,
            i420GpuFrames = i420Count,
            droppedFrames = droppedFrames.get(),
            cpuSyncFallbacks = cpuSyncFallbacks.get(),
            rendererModeLabel = label
        )
    }

    override fun close() {
        if (!closed.compareAndSet(false, true)) return
        val prevReporter = presentationReporter
        presentationReporter = null
        synchronized(presentationLock) {
            presentationPollScheduled = false
        }
        val pendingAll = mutableListOf<Long>()
        val allSlots: List<SurfaceSlot>
        synchronized(lock) {
            activeEpoch = null
            allSlots = slots.values.toList()
            slots.clear()
            allSlots.forEach { slot ->
                slot.active = false
                if (slot.pendingFrame != 0L) {
                    pendingAll.add(slot.pendingFrame)
                    slot.pendingFrame = 0L
                }
            }
        }
        allSlots.forEach { drainSlotPendingAsReset(it, prevReporter) }
        pendingAll.forEach { releaseCpuSync(it) }

        val latch = CountDownLatch(1)
        val submitted = runCatching {
            renderExecutor.execute {
                try {
                    allSlots.forEach { slot ->
                        if (slot.windowHandle != 0L && glContextHandle != 0L) {
                            glBackend.detachWindow(glContextHandle, slot.windowHandle)
                            slot.windowHandle = 0L
                        }
                    }
                    if (glContextHandle != 0L) {
                        glBackend.destroyContext(glContextHandle)
                        glContextHandle = 0L
                    }
                    i420YBuf = null
                    i420UBuf = null
                    i420VBuf = null
                } finally {
                    latch.countDown()
                }
            }
            true
        }.getOrDefault(false)
        if (submitted) {
            runCatching { latch.await(800L, TimeUnit.MILLISECONDS) }
        }
        presentationScheduler?.shutdownNow()
        presentationScheduler = null
        renderExecutor.shutdown()
    }
}
