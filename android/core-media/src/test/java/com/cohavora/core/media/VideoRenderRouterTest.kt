// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.view.Surface
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class VideoRenderRouterTest {

    private class FakeFrameBackend : FrameAccessBackend {
        val frameInfos = HashMap<Long, LongArray>()
        val nativeInfos = HashMap<Long, LongArray>()
        val planes = HashMap<Long, Array<ByteArray>>()
        val released = mutableListOf<List<Long>>()
        private val lock = Any()

        var cpuCopy = 0L
        override fun copyAsI420(frameHandle: Long) = cpuCopy
        override fun frameInfo(frameHandle: Long): LongArray? = frameInfos[frameHandle]
        override fun nativeFrameInfo(frameHandle: Long): LongArray? = nativeInfos[frameHandle]
        override fun copyPlane(frameHandle: Long, index: Int): ByteArray? = planes[frameHandle]?.getOrNull(index)

        override fun releaseFrame(frameHandle: Long, syncKind: Int, value: Long, handle: Long, fd: Int) {
            synchronized(lock) {
                released.add(listOf(frameHandle, syncKind.toLong(), fd.toLong()))
            }
        }
    }

    private class FakeGlBackend : GlRendererBackend {
        override val isAvailable: Boolean = true
        var nextWindowId = 100L
        var nextRetireFd = 55
        var hwDraws = 0
        var i420Draws = 0
        val closedFds = mutableListOf<Int>()
        val detachedWindows = mutableListOf<Long>()

        override fun createContext(): Long = 1L
        override fun destroyContext(ctxHandle: Long) = Unit
        override fun attachWindow(ctxHandle: Long, surface: Surface): Long = nextWindowId++
        override fun attachTestWindow(ctxHandle: Long, bindingKey: String): Long = nextWindowId++
        override fun resizeWindow(windowHandle: Long, width: Int, height: Int) = Unit
        override fun detachWindow(ctxHandle: Long, windowHandle: Long) {
            detachedWindows.add(windowHandle)
        }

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
        ): Int {
            hwDraws++
            return nextRetireFd
        }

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
        ): Boolean {
            i420Draws++
            return true
        }

        override fun closeFd(fd: Int) {
            closedFds.add(fd)
        }
    }

    @Test
    fun hardwareZeroCopyExportsRetirementSyncFdAndClosesItAfterRelease() {
        val frames = FakeFrameBackend()
        val gl = FakeGlBackend()
        val router = VideoRenderRouter(frameBackend = frames, glBackend = gl)
        try {
            frames.frameInfos[10L] = longArrayOf(5L, 1280L, 720L, 0L, 1L, 1L, 1000L, 0L, 0L, 0L, 0L)
            frames.nativeInfos[10L] = longArrayOf(6L, 3L, 0xCAFEBABEL, 1L, 3L, 0L, 0L, 42L)

            router.bindEpoch(1L)
            router.attachTestSurface("u2:TR_cam", 1280, 720)
            router.flushForTesting()

            router.offerFrame(1L, "u2", "TR_cam", 10L)
            router.flushForTesting()

            assertEquals(1, gl.hwDraws)
            assertEquals(1, frames.released.size)
            assertEquals(listOf(10L, 3L, 55L), frames.released[0])
            assertEquals(listOf(55), gl.closedFds)
            assertEquals(1L, router.metrics.value.hwZeroCopyFrames)
        } finally {
            router.close()
        }
    }

    @Test
    fun failedNativeImportRendersOwnedCpuCopyAndReleasesBothHandles() {
        val frames = FakeFrameBackend().apply {
            cpuCopy = 11
            frameInfos[10] = longArrayOf(5, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0)
            nativeInfos[10] = longArrayOf(6, 3, 123, 1, 0, 0, 0, -1)
            frameInfos[11] = longArrayOf(1, 2, 2, 0, 0, 0, 0, 3, 2, 1, 1)
            planes[11] = arrayOf(ByteArray(4), ByteArray(1), ByteArray(1))
        }
        val gl = FakeGlBackend().apply { nextRetireFd = NativeSurfaceRendererBridge.DRAW_FAILED }
        VideoRenderRouter(frames, gl).use { router ->
            router.bindEpoch(1)
            router.attachTestSurface("u:t", 2, 2)
            router.offerFrame(1, "u", "t", 10)
            router.flushForTesting()
            assertEquals(1, gl.i420Draws)
            assertEquals(listOf(11L, 10L), frames.released.map { it.first() })
        }
    }

    @Test
    fun boundedLatestFrameSlotDropsSupersededFrameImmediately() {
        val frames = FakeFrameBackend()
        val gl = FakeGlBackend()
        // Use a manual single-slot executor so frames pile up before draining
        val queue = java.util.ArrayDeque<Runnable>()
        val router = VideoRenderRouter(
            frameBackend = frames,
            glBackend = gl,
            renderExecutor = object : java.util.concurrent.AbstractExecutorService() {
                override fun execute(command: Runnable) { queue.addLast(command) }
                override fun shutdown() {}
                override fun shutdownNow(): MutableList<Runnable> = mutableListOf()
                override fun isShutdown(): Boolean = false
                override fun isTerminated(): Boolean = false
                override fun awaitTermination(timeout: Long, unit: java.util.concurrent.TimeUnit): Boolean = true
            }
        )
        frames.frameInfos[1L] = longArrayOf(1L, 4L, 4L, 0L, 1L, 1L, 10L, 3L, 4L, 2L, 2L)
        frames.planes[1L] = arrayOf(ByteArray(16), ByteArray(4), ByteArray(4))
        frames.frameInfos[2L] = longArrayOf(1L, 4L, 4L, 0L, 1L, 1L, 20L, 3L, 4L, 2L, 2L)
        frames.planes[2L] = arrayOf(ByteArray(16), ByteArray(4), ByteArray(4))

        router.bindEpoch(7L)
        router.attachTestSurface("u3", 640, 360)
        // Drain attachSurface task only
        queue.removeFirst().run()

        router.offerFrame(7L, "u3", "sid1", 1L)
        router.offerFrame(7L, "u3", "sid1", 2L)

        // Frame 1 was dropped immediately on arrival of frame 2
        assertEquals(1, frames.released.size)
        assertEquals(listOf(1L, 0L, -1L), frames.released[0])
        assertEquals(1L, router.metrics.value.droppedFrames)

        while (queue.isNotEmpty()) {
            queue.removeFirst().run()
        }
        assertEquals(1, gl.i420Draws)
        assertEquals(2, frames.released.size)
        assertEquals(listOf(2L, 0L, -1L), frames.released[1])
    }

    @Test
    fun staleEpochAndDetachReleaseFramesWithoutDrawing() {
        val frames = FakeFrameBackend()
        val gl = FakeGlBackend()
        val router = VideoRenderRouter(frameBackend = frames, glBackend = gl)
        try {
            router.bindEpoch(2L)
            router.attachTestSurface("u9", 320, 180)
            router.flushForTesting()

            // Stale epoch rejected immediately
            router.offerFrame(1L, "u9", "sid9", 99L)
            assertEquals(listOf(99L, 0L, -1L), frames.released[0])

            router.detachSurface("u9")
            assertTrue(gl.detachedWindows.isNotEmpty())

            // Unattached track released immediately
            router.offerFrame(2L, "u9", "sid9", 100L)
            assertEquals(listOf(100L, 0L, -1L), frames.released[1])
            assertEquals(0, gl.hwDraws)
            assertEquals(0, gl.i420Draws)
        } finally {
            router.close()
        }
    }

    @Test
    fun staleOwnerTokenDoesNotDetachNewlyReplacedSurfaceSlot() {
        val frames = FakeFrameBackend()
        val gl = FakeGlBackend()
        val router = VideoRenderRouter(frameBackend = frames, glBackend = gl)
        val oldToken = Any()
        val newToken = Any()
        try {
            router.bindEpoch(3L)
            router.attachTestSurface("u1:TR_v1", 640, 360, ownerToken = oldToken)
            router.flushForTesting()
            assertEquals(1, router.metrics.value.activeSurfaces)

            router.attachTestSurface("u1:TR_v1", 1080, 720, ownerToken = newToken)
            router.flushForTesting()
            assertEquals(listOf(100L), gl.detachedWindows)
            assertEquals(1, router.metrics.value.activeSurfaces)

            // Late unbind of old token from stale view must not tear down the new binding slot
            router.detachSurfaceByToken("u1:TR_v1", expectedToken = oldToken)
            router.flushForTesting()
            assertEquals(listOf(100L), gl.detachedWindows)
            assertEquals(1, router.metrics.value.activeSurfaces)

            // Matching new token detaches normally
            router.detachSurfaceByToken("u1:TR_v1", expectedToken = newToken)
            router.flushForTesting()
            assertEquals(listOf(100L, 101L), gl.detachedWindows)
            assertEquals(0, router.metrics.value.activeSurfaces)
        } finally {
            router.close()
        }
    }

    @Test
    fun asyncDetachInvokesOnDetachedStrictlyAfterWindowDetachAndOnStaleToken() {
        val frames = FakeFrameBackend()
        val gl = FakeGlBackend()
        val queue = java.util.concurrent.ConcurrentLinkedQueue<Runnable>()
        val renderWorker = java.util.concurrent.Executors.newSingleThreadExecutor()
        val router = VideoRenderRouter(
            frameBackend = frames,
            glBackend = gl,
            renderExecutor = object : java.util.concurrent.AbstractExecutorService() {
                override fun execute(command: Runnable) { queue.add(command) }
                override fun shutdown() {}
                override fun shutdownNow(): MutableList<Runnable> = mutableListOf()
                override fun isShutdown(): Boolean = false
                override fun isTerminated(): Boolean = false
                override fun awaitTermination(timeout: Long, unit: java.util.concurrent.TimeUnit): Boolean = true
            }
        )
        fun drainQueue() {
            while (true) {
                val task = queue.poll() ?: break
                renderWorker.submit(task).get(2, java.util.concurrent.TimeUnit.SECONDS)
            }
        }
        try {
            val tokenA = Any()
            val tokenB = Any()
            router.bindEpoch(5L)
            router.attachTestSurface("u1:cam", 640, 360, ownerToken = tokenA)
            drainQueue()

            var detachedA = false
            router.detachSurfaceByToken("u1:cam", expectedToken = tokenA) { detachedA = true }
            // Caller thread must not block, and onDetached must not fire before the render thread actually executes detachWindow
            assertEquals(false, detachedA)
            assertEquals(emptyList<Long>(), gl.detachedWindows)

            drainQueue()
            assertEquals(true, detachedA)
            assertEquals(listOf(100L), gl.detachedWindows)

            // Stale token (e.g., same key already replaced by a new Surface) must wait for the renderExecutor FIFO barrier before triggering onDetached, preventing Surface release earlier than old window unbind
            router.attachTestSurface("u1:cam", 640, 360, ownerToken = tokenA)
            drainQueue()
            router.attachTestSurface("u1:cam", 640, 360, ownerToken = tokenB)
            var staleCallbackRan = false
            router.detachSurfaceByToken("u1:cam", expectedToken = tokenA) { staleCallbackRan = true }
            assertEquals(false, staleCallbackRan)

            drainQueue()
            assertTrue(staleCallbackRan)
            assertEquals(2, gl.detachedWindows.size)
            assertEquals(1, router.metrics.value.activeSurfaces)
        } finally {
            renderWorker.shutdownNow()
        }
    }

    @Test
    fun surfaceLeaseReleasesSurfaceAndTextureExactlyOnceAcrossOrderings() {
        // Ordering 1: Compose onDispose requests async detach first, then TextureView.onSurfaceTextureDestroyed arrives, and async detach finishes last
        val events1 = mutableListOf<String>()
        var done1: (() -> Unit)? = null
        val lease1 = SurfaceLease(
            releaseSurface = { events1.add("surface") },
            releaseTexture = { events1.add("texture") }
        )
        lease1.requestDetach { done ->
            events1.add("dispatch")
            done1 = done
        }
        assertEquals(listOf("dispatch"), events1)
        val destroyImmediately1 = lease1.onSurfaceTextureDestroyed { events1.add("dup_dispatch") }
        assertEquals(false, destroyImmediately1)
        assertEquals(listOf("dispatch"), events1)
        done1!!.invoke()
        assertEquals(listOf("dispatch", "surface", "texture"), events1)

        // Ordering 2: onDispose requests detach and async completion finishes before onSurfaceTextureDestroyed
        val events2 = mutableListOf<String>()
        val lease2 = SurfaceLease(
            releaseSurface = { events2.add("surface") },
            releaseTexture = { events2.add("texture") }
        )
        lease2.requestDetach { done ->
            events2.add("dispatch")
            done()
        }
        assertEquals(listOf("dispatch", "surface"), events2)
        val destroyImmediately2 = lease2.onSurfaceTextureDestroyed { events2.add("dup_dispatch") }
        assertEquals(true, destroyImmediately2)
        assertEquals(listOf("dispatch", "surface"), events2)

        // Ordering 3: onSurfaceTextureDestroyed occurs before onDispose
        val events3 = mutableListOf<String>()
        var done3: (() -> Unit)? = null
        val lease3 = SurfaceLease(
            releaseSurface = { events3.add("surface") },
            releaseTexture = { events3.add("texture") }
        )
        val destroyImmediately3 = lease3.onSurfaceTextureDestroyed { done ->
            events3.add("dispatch")
            done3 = done
        }
        assertEquals(false, destroyImmediately3)
        lease3.requestDetach { events3.add("dup_dispatch") }
        assertEquals(listOf("dispatch"), events3)
        done3!!.invoke()
        assertEquals(listOf("dispatch", "surface", "texture"), events3)
    }

    @Test
    fun trackSizeChangedListenerDeduplicatesAndSwapsRotatedDimensions() {
        val frames = FakeFrameBackend().apply {
            // Frame 1: 1920x1080 rot=0
            frameInfos[1L] = longArrayOf(5L, 1920L, 1080L, 0L, 1L, 1L, 1000L, 0L, 0L, 0L, 0L)
            nativeInfos[1L] = longArrayOf(6L, 3L, 0x1111L, 1L, 0L, 0L, 0L, -1L)
            // Frame 2: same 1920x1080 rot=0 (should deduplicate without callback)
            frameInfos[2L] = longArrayOf(5L, 1920L, 1080L, 0L, 1L, 1L, 2000L, 0L, 0L, 0L, 0L)
            nativeInfos[2L] = longArrayOf(6L, 3L, 0x2222L, 1L, 0L, 0L, 0L, -1L)
            // Frame 3: 1080x1920 rot=90 (effective rotated display size is still 1920x1080 -> no duplicate; then switch to 1280x720 rot=90 -> 720x1280)
            frameInfos[3L] = longArrayOf(5L, 1080L, 1920L, 90L, 1L, 1L, 3000L, 0L, 0L, 0L, 0L)
            nativeInfos[3L] = longArrayOf(6L, 3L, 0x3333L, 1L, 0L, 0L, 0L, -1L)
            frameInfos[4L] = longArrayOf(5L, 1280L, 720L, 90L, 1L, 1L, 4000L, 0L, 0L, 0L, 0L)
            nativeInfos[4L] = longArrayOf(6L, 3L, 0x4444L, 1L, 0L, 0L, 0L, -1L)
        }
        val gl = FakeGlBackend()
        val reported = mutableListOf<Triple<String, Int, Int>>()
        VideoRenderRouter(frames, gl).use { router ->
            router.setOnTrackSizeChangedListener { key, w, h ->
                reported.add(Triple(key, w, h))
            }
            router.bindEpoch(10L)
            router.attachTestSurface("u2:TR_screen", 1080, 1920)
            router.offerFrame(10L, "u2", "TR_screen", 1L)
            router.flushForTesting()
            router.offerFrame(10L, "u2", "TR_screen", 2L)
            router.flushForTesting()
            router.offerFrame(10L, "u2", "TR_screen", 3L)
            router.flushForTesting()
            router.offerFrame(10L, "u2", "TR_screen", 4L)
            router.flushForTesting()

            assertEquals(
                listOf(
                    Triple("u2:TR_screen", 1920, 1080),
                    Triple("u2:TR_screen", 720, 1280)
                ),
                reported
            )
        }
    }

    @Test
    fun i420DirectBufferPathReusesBuffersGrowsOnResolutionChangeAndFallsBackCleanly() {
        val directCopies = mutableListOf<Triple<Long, Int, Int>>()
        val bufIds = mutableListOf<Int>()
        val directDraws = mutableListOf<Triple<Int, Int, Int>>()
        val fallbackFrames = FakeFrameBackend().apply {
            frameInfos[1L] = longArrayOf(1L, 4L, 4L, 0L, 1L, 1L, 100L, 3L, 4L, 2L, 2L)
            planes[1L] = arrayOf(ByteArray(16) { 1 }, ByteArray(4) { 2 }, ByteArray(4) { 3 })
            frameInfos[2L] = longArrayOf(1L, 4L, 4L, 0L, 1L, 1L, 200L, 3L, 4L, 2L, 2L)
            planes[2L] = arrayOf(ByteArray(16) { 4 }, ByteArray(4) { 5 }, ByteArray(4) { 6 })
            frameInfos[3L] = longArrayOf(1L, 8L, 6L, 0L, 1L, 1L, 300L, 3L, 8L, 4L, 4L)
            planes[3L] = arrayOf(ByteArray(48) { 7 }, ByteArray(12) { 8 }, ByteArray(12) { 9 })
        }
        val directFrameBackend = object : FrameAccessBackend {
            override fun frameInfo(frameHandle: Long): LongArray? = fallbackFrames.frameInfo(frameHandle)
            override fun nativeFrameInfo(frameHandle: Long): LongArray? = null
            override fun copyPlane(frameHandle: Long, index: Int): ByteArray? = fallbackFrames.copyPlane(frameHandle, index)
            override fun copyPlaneInto(frameHandle: Long, index: Int, destination: java.nio.ByteBuffer): Int {
                assertTrue(destination.isDirect)
                val src = fallbackFrames.planes[frameHandle]?.getOrNull(index) ?: return -1
                if (destination.capacity() < src.size) return -1
                destination.clear()
                destination.put(src)
                directCopies.add(Triple(frameHandle, index, src.size))
                bufIds.add(System.identityHashCode(destination))
                return src.size
            }
            override fun releaseFrame(frameHandle: Long, syncKind: Int, value: Long, handle: Long, fd: Int) {
                fallbackFrames.releaseFrame(frameHandle, syncKind, value, handle, fd)
            }
        }
        val baseGl = FakeGlBackend()
        val directGlBackend = object : GlRendererBackend by baseGl {
            override fun drawI420Direct(
                ctxHandle: Long,
                windowHandle: Long,
                yBuf: java.nio.ByteBuffer,
                yBytes: Int,
                yStride: Int,
                uBuf: java.nio.ByteBuffer,
                uBytes: Int,
                uStride: Int,
                vBuf: java.nio.ByteBuffer,
                vBytes: Int,
                vStride: Int,
                srcWidth: Int,
                srcHeight: Int,
                rotationDeg: Int,
                colorMatrix: Int,
                colorRange: Int,
                mirrorX: Boolean
            ): Boolean {
                assertTrue(yBuf.isDirect && uBuf.isDirect && vBuf.isDirect)
                directDraws.add(Triple(srcWidth, srcHeight, yBytes))
                return true
            }
        }

        val router = VideoRenderRouter(directFrameBackend, directGlBackend)
        try {
            router.bindEpoch(21L)
            router.attachTestSurface("u1:TR_cam", 640, 360)
            router.offerFrame(21L, "u1", "TR_cam", 1L)
            router.flushForTesting()
            router.offerFrame(21L, "u1", "TR_cam", 2L)
            router.flushForTesting()
            router.offerFrame(21L, "u1", "TR_cam", 3L)
            router.flushForTesting()

            assertEquals(0, baseGl.i420Draws)
            assertEquals(
                listOf(Triple(4, 4, 16), Triple(4, 4, 16), Triple(8, 6, 48)),
                directDraws
            )
            assertEquals(3L, router.metrics.value.i420GpuFrames)
            assertEquals(bufIds.subList(0, 3), bufIds.subList(3, 6))
            assertTrue(bufIds[6] != bufIds[0])
            assertEquals(3, fallbackFrames.released.size)
        } finally {
            router.close()
        }

        val legacyFrames = FakeFrameBackend().apply {
            frameInfos[10L] = longArrayOf(1L, 4L, 4L, 0L, 1L, 1L, 100L, 3L, 4L, 2L, 2L)
            planes[10L] = arrayOf(ByteArray(16), ByteArray(4), ByteArray(4))
        }
        val legacyGl = FakeGlBackend()
        VideoRenderRouter(legacyFrames, legacyGl).use { fallbackRouter ->
            fallbackRouter.bindEpoch(22L)
            fallbackRouter.attachTestSurface("u2:TR_cam", 640, 360)
            fallbackRouter.offerFrame(22L, "u2", "TR_cam", 10L)
            fallbackRouter.flushForTesting()
            assertEquals(1, legacyGl.i420Draws)
            assertEquals(1L, fallbackRouter.metrics.value.i420GpuFrames)
        }
    }
}
