// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.view.Surface
import java.nio.ByteBuffer

/**
 * Native GLES2 rendering bridge (corresponding to libcohavora_surface_renderer.so).
 * Encapsulates EGL context management, AHardwareBuffer -> EGLImageKHR zero-copy rendering, and I420 GPU shader rendering.
 */
object NativeSurfaceRendererBridge {
    fun resourceCounts(): LongArray? {
        if (!isAvailable) return null
        return nativeResourceCounts() + longArrayOf(
            SurfaceLease.live.get().toLong(), SurfaceLease.acquired.get(),
            SurfaceVideoCodecEncoder.codecsLive.get(), SurfaceVideoCodecEncoder.codecsAcquired.get(),
            SurfaceVideoCodecEncoder.inputsLive.get(), SurfaceVideoCodecEncoder.inputsAcquired.get()
        )
    }

    @JvmStatic
    external fun nativeResourceCounts(): LongArray

    const val DRAW_FAILED: Int = Int.MIN_VALUE
    const val PIXEL_FORMAT_I420: Int = 1
    const val PIXEL_FORMAT_NATIVE: Int = 5
    const val NATIVE_FRAME_AHARDWAREBUFFER: Int = 6
    const val SYNC_NONE: Int = 0
    const val SYNC_POSIX_FD: Int = 3

    val isAvailable: Boolean = runCatching {
        System.loadLibrary("cohavora_surface_renderer")
        true
    }.getOrDefault(false)

    @JvmStatic
    external fun nativeCreateContext(): Long

    @JvmStatic
    external fun nativeDestroyContext(ctxHandle: Long)

    @JvmStatic
    external fun nativeAttachWindow(ctxHandle: Long, surface: Surface): Long

    @JvmStatic
    external fun nativeResizeWindow(windowHandle: Long, width: Int, height: Int)

    @JvmStatic
    external fun nativeDetachWindow(ctxHandle: Long, windowHandle: Long)

    @JvmStatic
    external fun nativeDrawHardwareBuffer(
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

    @JvmStatic
    external fun nativeDrawI420(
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

    @JvmStatic
    external fun nativeDrawI420Direct(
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
    ): Boolean

    @JvmStatic
    external fun nativeEnableWindowTimestamps(ctxHandle: Long, windowHandle: Long): Boolean

    @JvmStatic
    external fun nativeBeginFrameTimestamp(ctxHandle: Long, windowHandle: Long): Long

    @JvmStatic
    external fun nativePollFrameTimestamp(ctxHandle: Long, windowHandle: Long, eglFrameId: Long): Long

    @JvmStatic
    external fun nativeCloseFd(fd: Int)
}
