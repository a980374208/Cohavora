// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.ImageFormat
import android.graphics.SurfaceTexture
import android.hardware.camera2.CameraCaptureSession
import android.hardware.camera2.CameraCharacteristics
import android.hardware.camera2.CameraDevice
import android.hardware.camera2.CameraManager
import android.hardware.camera2.CaptureRequest
import android.hardware.camera2.TotalCaptureResult
import android.hardware.display.DisplayManager
import android.media.Image
import android.media.ImageReader
import android.os.Handler
import android.os.HandlerThread
import android.util.Size
import android.view.Display
import android.view.Surface
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.CameraPreviewGeometry
import com.cohavora.core.model.CameraVideoPreset
import com.cohavora.kernel.KernelV1
import java.nio.ByteBuffer
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.math.abs

/**
 * Production Camera2 video capturer:
 * - Dedicated HandlerThread drives CameraDevice + CameraCaptureSession;
 * - Local preview Surface attaches directly to the CaptureSession output for zero-copy hardware preview;
 * - ImageReader extracts packed I420 from YUV_420_888 into a direct ByteBuffer and pushes it to KernelV1.pushVideo.
 */
class Camera2VideoCapturer(
    context: Context,
    private val videoSourceHandle: Long,
    initialFrontCamera: Boolean = true,
    private val onFailure: (String) -> Unit = {},
    onPreviewAspectChanged: (Float) -> Unit = {},
    onAvailabilityChanged: ((available: Boolean, reason: String?) -> Unit)? = null,
    private val preset: CameraVideoPreset = CameraVideoPreset.Hd,
    private val onCameraOpened: ((cameraId: String, front: Boolean, width: Int, height: Int) -> Unit)? = null,
) : AutoCloseable {
    private val appContext = context.applicationContext
    private val cameraManager = appContext.getSystemService(Context.CAMERA_SERVICE) as CameraManager
    private val displayManager = appContext.getSystemService(Context.DISPLAY_SERVICE) as? DisplayManager
    private val closed = AtomicBoolean(false)

    @Volatile
    private var previewAspectListener: ((Float) -> Unit)? = onPreviewAspectChanged

    @Volatile
    private var previewGeometryListener: ((CameraPreviewGeometry) -> Unit)? = null

    @Volatile
    private var availabilityListener: ((Boolean, String?) -> Unit)? = onAvailabilityChanged

    private val thread = HandlerThread("cohavora-cam2").apply { start() }
    private val handler = Handler(thread.looper)

    @Volatile
    private var frontCamera: Boolean = initialFrontCamera

    private var cameraDevice: CameraDevice? = null
    private var activeCameraId: String? = null
    private var openGeneration = 0L
    private var facingRequest = 0L
    internal var acceptProfile: ((Long, Boolean, Boolean, Pair<Int, Int>) -> Boolean)? = null
    private var awaitingCameraRecovery: Boolean = false
    private var availabilityCallback: CameraManager.AvailabilityCallback? = null
    private var displayListener: DisplayManager.DisplayListener? = null
    private var lastDisplayRotationDeg: Int = -1
    private var captureSession: CameraCaptureSession? = null
    private var captureSessionGeneration: Long = 0L
    private var firstCapture: (() -> Unit)? = null
    private var imageReader: ImageReader? = null
    private var nativeSessionHandle: Long = 0L
    private var nativeReaderSurface: Surface? = null
    private var nativeWidth: Int = 0
    private var nativeHeight: Int = 0
    private var previewSurface: Surface? = null
    @Volatile
    private var captureWidth: Int = 1280
    @Volatile
    private var captureHeight: Int = 720
    @Volatile
    private var sensorOrientationDeg: Int = 270
    private var rowScratch = ByteArray(0)
    private var yBuffer: ByteBuffer? = null
    private var uBuffer: ByteBuffer? = null
    private var vBuffer: ByteBuffer? = null

    fun setOnPreviewAspectChanged(listener: ((Float) -> Unit)?) {
        previewAspectListener = listener
        notifyPreviewAspect()
    }

    fun setOnPreviewGeometryChanged(listener: ((CameraPreviewGeometry) -> Unit)?) {
        previewGeometryListener = listener
        notifyPreviewGeometry()
    }

    fun setOnAvailabilityChanged(listener: ((available: Boolean, reason: String?) -> Unit)?) {
        availabilityListener = listener
    }

    fun start() = start(null)

    internal fun start(onFirstCapture: (() -> Unit)?) {
        check(handler.post {
            if (closed.get()) return@post
            firstCapture = onFirstCapture
            registerAvailabilityCallbackOnHandler()
            registerDisplayListenerOnHandler()
            openSelectedCamera()
        })
    }

    private fun registerDisplayListenerOnHandler() {
        if (displayListener != null || closed.get()) return
        val dm = displayManager ?: return
        lastDisplayRotationDeg = CameraPreviewTransformMath.resolveDisplayRotationDegrees(appContext)
        val listener = object : DisplayManager.DisplayListener {
            override fun onDisplayAdded(displayId: Int) = Unit
            override fun onDisplayRemoved(displayId: Int) = Unit
            override fun onDisplayChanged(displayId: Int) {
                if (closed.get() || displayId != Display.DEFAULT_DISPLAY) return
                val rot = CameraPreviewTransformMath.resolveDisplayRotationDegrees(appContext)
                if (rot != lastDisplayRotationDeg) {
                    lastDisplayRotationDeg = rot
                    notifyPreviewAspect()
                    notifyPreviewGeometry()
                    if (nativeSessionHandle != 0L) {
                        nativeSetFrameTransform(
                            nativeSessionHandle,
                            sensorOrientationDeg,
                            computeFrameRotationDegrees(),
                            frontCamera
                        )
                    }
                }
            }
        }
        val registered = runCatching {
            dm.registerDisplayListener(listener, handler)
            true
        }.getOrDefault(false)
        if (registered) {
            displayListener = listener
        }
    }

    private fun registerAvailabilityCallbackOnHandler() {
        if (availabilityCallback != null || closed.get()) return
        val cb = object : CameraManager.AvailabilityCallback() {
            override fun onCameraAvailable(cameraId: String) {
                if (closed.get() || cameraDevice != null || !awaitingCameraRecovery) return
                val externalListener = availabilityListener
                if (externalListener != null) {
                    awaitingCameraRecovery = false
                    externalListener.invoke(true, null)
                } else {
                    awaitingCameraRecovery = false
                    openSelectedCamera()
                }
            }

            override fun onCameraUnavailable(cameraId: String) = Unit
        }
        val registered = runCatching {
            cameraManager.registerAvailabilityCallback(cb, handler)
            true
        }.getOrDefault(false)
        if (registered) {
            availabilityCallback = cb
        }
    }

    fun switchCamera(front: Boolean) = switchCamera(front, 0L)

    internal fun switchCamera(front: Boolean, request: Long) {
        if (closed.get()) return
        handler.post {
            if (closed.get()) return@post
            facingRequest = request
            frontCamera = front
            closeCameraOnly()
            openSelectedCamera()
        }
    }

    fun setPreviewSurface(surface: Surface?, onCompleted: (() -> Unit)? = null) {
        if (closed.get()) {
            onCompleted?.invoke()
            return
        }
        val validSurface = surface?.takeIf { it.isValid }
        val posted = runCatching {
            handler.post {
                try {
                    if (previewSurface !== validSurface) {
                        previewSurface = validSurface
                        if (nativeSessionHandle != 0L && !closed.get()) {
                            nativeSetPreviewSurface(nativeSessionHandle, validSurface)
                        } else if (cameraDevice != null && !closed.get()) {
                            createSessionOnHandler()
                        }
                    }
                } finally {
                    onCompleted?.invoke()
                }
            }
        }.getOrDefault(false)
        if (!posted) {
            onCompleted?.invoke()
        }
    }

    @SuppressLint("MissingPermission")
    private fun openSelectedCamera(requestedFront: Boolean = frontCamera) {
        if (closed.get()) return
        val opening = ++openGeneration
        val cameraId = selectCameraId(cameraManager, frontCamera) ?: run {
            onFailure(AppStrings.get(S.media_cam_no_camera_found))
            return
        }
        val chars = runCatching {
            cameraManager.getCameraCharacteristics(cameraId)
        }.getOrElse { ex ->
            onFailure(
                AppStrings.get(
                    S.media_cam_read_characteristics_failed,
                    ex.message ?: AppStrings.get(S.media_cam_device_error_fallback)
                )
            )
            return
        }
        sensorOrientationDeg = chars.get(CameraCharacteristics.SENSOR_ORIENTATION) ?: 270
        val chosen = chooseCaptureSize(chars, preset)
        // A disconnect can pick a different lens without an explicit user switch.
        // Hand off before allocating a native session or emitting any frame.
        if (acceptProfile?.invoke(facingRequest, requestedFront, frontCamera, chosen.width to chosen.height) == false) return
        captureWidth = chosen.width
        captureHeight = chosen.height
        notifyPreviewAspect()
        notifyPreviewGeometry()

        if (!ensureNativeSessionOnHandler(captureWidth, captureHeight)) {
            ensureDirectI420Buffers(captureWidth, captureHeight)
            imageReader?.close()
            imageReader = ImageReader.newInstance(captureWidth, captureHeight, ImageFormat.YUV_420_888, 3).apply {
                setOnImageAvailableListener({ reader ->
                    val img = runCatching { reader.acquireLatestImage() }.getOrNull() ?: return@setOnImageAvailableListener
                    try {
                        if (!closed.get()) pushImageToKernel(img)
                    } finally {
                        img.close()
                    }
                }, handler)
            }
        } else {
            runCatching { imageReader?.close() }
            imageReader = null
        }

        runCatching {
            cameraManager.openCamera(
                cameraId,
                object : CameraDevice.StateCallback() {
                    override fun onOpened(camera: CameraDevice) {
                        if (closed.get() || openGeneration != opening) {
                            camera.close()
                            return
                        }
                        cameraDevice = camera
                        activeCameraId = camera.id
                        awaitingCameraRecovery = false
                        onCameraOpened?.invoke(camera.id, frontCamera, captureWidth, captureHeight)
                        createSessionOnHandler()
                    }

                    override fun onDisconnected(camera: CameraDevice) {
                        if (closed.get() || openGeneration != opening) {
                            camera.close()
                            return
                        }
                        val disconnectedId = camera.id
                        if (cameraDevice === camera) {
                            closeCameraOnly()
                        } else {
                            runCatching { camera.close() }
                        }
                        if (closed.get()) return
                        awaitingCameraRecovery = true
                        val fallbackId = selectCameraId(cameraManager, !frontCamera)
                        if (fallbackId != null && fallbackId != disconnectedId) {
                            frontCamera = !frontCamera
                            awaitingCameraRecovery = false
                            openSelectedCamera(requestedFront = !frontCamera)
                        } else {
                            val reason = AppStrings.get(S.media_cam_disconnected_waiting)
                            val externalListener = availabilityListener
                            if (externalListener != null) {
                                externalListener.invoke(false, reason)
                            } else {
                                onFailure(reason)
                            }
                        }
                    }

                    override fun onError(camera: CameraDevice, error: Int) {
                        if (closed.get() || openGeneration != opening) {
                            camera.close()
                            return
                        }
                        if (cameraDevice === camera) {
                            closeCameraOnly()
                        } else {
                            runCatching { camera.close() }
                        }
                        if (closed.get()) return
                        if (error == ERROR_CAMERA_IN_USE || error == ERROR_MAX_CAMERAS_IN_USE) {
                            awaitingCameraRecovery = true
                        }
                        onFailure(AppStrings.get(S.media_cam_open_failed, error))
                    }
                },
                handler
            )
        }.onFailure {
            onFailure(
                AppStrings.get(
                    S.media_cam_start_failed,
                    it.message ?: AppStrings.get(S.media_cam_permission_or_device_error)
                )
            )
        }
    }

    @Suppress("DEPRECATION")
    private fun createSessionOnHandler(allowPreviewRetry: Boolean = true) {
        if (closed.get()) return
        val device = cameraDevice ?: return
        val usingNativeReader = nativeSessionHandle != 0L
        val readerSurface = if (usingNativeReader) {
            nativeReaderSurface?.takeIf { it.isValid }
        } else {
            imageReader?.surface
        } ?: return
        val sessionGen = ++captureSessionGeneration
        runCatching { captureSession?.close() }
        captureSession = null

        val outputs = if (usingNativeReader) {
            listOf(readerSurface)
        } else {
            buildList {
                add(readerSurface)
                previewSurface?.takeIf { it.isValid }?.let { add(it) }
            }
        }

        runCatching {
            device.createCaptureSession(
                outputs,
                object : CameraCaptureSession.StateCallback() {
                    override fun onConfigured(session: CameraCaptureSession) {
                        if (closed.get() || cameraDevice !== device || sessionGen != captureSessionGeneration) {
                            runCatching { session.close() }
                            return
                        }
                        captureSession = session
                        runCatching {
                            val req = device.createCaptureRequest(CameraDevice.TEMPLATE_PREVIEW).apply {
                                outputs.forEach { addTarget(it) }
                                set(CaptureRequest.CONTROL_AF_MODE, CaptureRequest.CONTROL_AF_MODE_CONTINUOUS_VIDEO)
                                set(CaptureRequest.CONTROL_AE_MODE, CaptureRequest.CONTROL_AE_MODE_ON)
                            }
                            // Both native and ImageReader paths share this hardware completion.
                            val callback = if (firstCapture == null) null else object : CameraCaptureSession.CaptureCallback() {
                                override fun onCaptureCompleted(
                                    session: CameraCaptureSession,
                                    request: CaptureRequest,
                                    result: TotalCaptureResult
                                ) {
                                    val ready = firstCapture ?: return
                                    if (closed.get() || captureSession !== session || sessionGen != captureSessionGeneration) return
                                    firstCapture = null
                                    ready()
                                }
                            }
                            session.setRepeatingRequest(req.build(), callback, handler)
                        }.onFailure { ex ->
                            if (closed.get() || cameraDevice !== device || sessionGen != captureSessionGeneration) {
                                return
                            }
                            if (allowPreviewRetry && previewSurface != null && previewSurface?.isValid != true) {
                                previewSurface = null
                                createSessionOnHandler(allowPreviewRetry = false)
                                return
                            }
                            onFailure(
                                AppStrings.get(
                                    S.media_cam_preview_start_failed,
                                    ex.message ?: AppStrings.get(S.media_cam_device_error_fallback)
                                )
                            )
                        }
                    }

                    override fun onConfigureFailed(session: CameraCaptureSession) {
                        runCatching { session.close() }
                        if (captureSession === session) {
                            captureSession = null
                        }
                        if (closed.get() || cameraDevice !== device || sessionGen != captureSessionGeneration) return
                        if (allowPreviewRetry && previewSurface != null) {
                            previewSurface = null
                            createSessionOnHandler(allowPreviewRetry = false)
                        } else {
                            onFailure(AppStrings.get(S.media_cam_session_config_failed))
                        }
                    }

                    override fun onClosed(session: CameraCaptureSession) {
                        if (captureSession === session) {
                            captureSession = null
                        }
                    }
                },
                handler
            )
        }.onFailure { ex ->
            if (!closed.get() && cameraDevice === device && sessionGen == captureSessionGeneration) {
                onFailure(
                    AppStrings.get(
                        S.media_cam_create_session_failed,
                        ex.message ?: AppStrings.get(S.media_cam_device_error_fallback)
                    )
                )
            }
        }
    }

    private fun pushImageToKernel(image: Image) {
        if (image.format != ImageFormat.YUV_420_888 || image.planes.size < 3) return
        val w = image.width
        val h = image.height
        if (w <= 0 || h <= 0) return
        if (w != captureWidth || h != captureHeight) {
            captureWidth = w
            captureHeight = h
            notifyPreviewAspect()
            notifyPreviewGeometry()
            ensureDirectI420Buffers(w, h)
        }
        val dstY = yBuffer ?: return
        val dstU = uBuffer ?: return
        val dstV = vBuffer ?: return

        val cw = (w + 1) / 2
        val ch = (h + 1) / 2

        copyPlane(image.planes[0], w, h, dstY)
        copyPlane(image.planes[1], cw, ch, dstU)
        copyPlane(image.planes[2], cw, ch, dstV)

        val rotation = computeFrameRotationDegrees()
        val timestampUs = image.timestamp / 1_000L
        KernelV1.pushVideo(
            videoSourceHandle,
            NativeSurfaceRendererBridge.PIXEL_FORMAT_I420,
            w,
            h,
            rotation,
            timestampUs,
            arrayOf(dstY, dstU, dstV),
            intArrayOf(w, cw, cw)
        )
    }

    private fun copyPlane(plane: Image.Plane, width: Int, height: Int, dst: ByteBuffer) {
        val src = plane.buffer.duplicate()
        val base = src.position()
        val rowStride = plane.rowStride
        val pixelStride = plane.pixelStride
        dst.clear()
        if (pixelStride == 1 && rowStride == width) {
            src.limit(base + width * height)
            dst.put(src)
        } else if (pixelStride == 1) {
            for (row in 0 until height) {
                val start = base + row * rowStride
                src.limit(start + width)
                src.position(start)
                dst.put(src)
            }
        } else {
            if (rowScratch.size < width) rowScratch = ByteArray(width)
            for (row in 0 until height) {
                var index = base + row * rowStride
                for (col in 0 until width) {
                    rowScratch[col] = src.get(index)
                    index += pixelStride
                }
                dst.put(rowScratch, 0, width)
            }
        }
        dst.flip()
    }

    private fun notifyPreviewAspect() {
        val displayRot = CameraPreviewTransformMath.resolveDisplayRotationDegrees(appContext)
        val portraitDisplay = displayRot == 0 || displayRot == 180
        val sensorSwaps = sensorOrientationDeg == 90 || sensorOrientationDeg == 270
        val w = captureWidth
        val h = captureHeight
        val uprightW = if (portraitDisplay && sensorSwaps) h else w
        val uprightH = if (portraitDisplay && sensorSwaps) w else h
        if (uprightW > 0 && uprightH > 0) {
            previewAspectListener?.invoke(uprightW.toFloat() / uprightH.toFloat())
        }
    }

    private fun notifyPreviewGeometry() {
        val w = captureWidth
        val h = captureHeight
        if (w > 0 && h > 0) {
            previewGeometryListener?.invoke(
                CameraPreviewGeometry(
                    bufferWidth = w,
                    bufferHeight = h,
                    sensorOrientationDeg = sensorOrientationDeg,
                    frontCamera = frontCamera
                )
            )
        }
    }

    private fun computeFrameRotationDegrees(): Int {
        val displayRot = CameraPreviewTransformMath.resolveDisplayRotationDegrees(appContext)
        val raw = if (frontCamera) {
            (sensorOrientationDeg + displayRot) % 360
        } else {
            (sensorOrientationDeg - displayRot + 360) % 360
        }
        return when (raw) {
            90, 180, 270 -> raw
            else -> 0
        }
    }

    private fun ensureDirectI420Buffers(w: Int, h: Int) {
        val ySize = w * h
        val cSize = ((w + 1) / 2) * ((h + 1) / 2)
        if (yBuffer == null || yBuffer!!.capacity() < ySize) {
            yBuffer = ByteBuffer.allocateDirect(ySize)
        }
        if (uBuffer == null || uBuffer!!.capacity() < cSize) {
            uBuffer = ByteBuffer.allocateDirect(cSize)
        }
        if (vBuffer == null || vBuffer!!.capacity() < cSize) {
            vBuffer = ByteBuffer.allocateDirect(cSize)
        }
    }

    private fun ensureNativeSessionOnHandler(w: Int, h: Int): Boolean {
        if (videoSourceHandle == 0L || w <= 0 || h <= 0) return false
        if (nativeSessionHandle != 0L && (nativeWidth != w || nativeHeight != h)) {
            destroyNativeSessionOnHandler()
        }
        if (nativeSessionHandle == 0L) {
            val handle = nativeCreateSession(videoSourceHandle, w, h)
            if (handle == 0L) return false
            val surface = nativeGetInputSurface(handle)?.takeIf { it.isValid }
            if (surface == null) {
                nativeDestroySession(handle)
                return false
            }
            nativeSessionHandle = handle
            nativeReaderSurface = surface
            nativeWidth = w
            nativeHeight = h
        }
        nativeSetFrameTransform(
            nativeSessionHandle,
            sensorOrientationDeg,
            computeFrameRotationDegrees(),
            frontCamera
        )
        nativeSetPreviewSurface(nativeSessionHandle, previewSurface?.takeIf { it.isValid })
        return true
    }

    private fun destroyNativeSessionOnHandler() {
        val handle = nativeSessionHandle
        nativeSessionHandle = 0L
        nativeWidth = 0
        nativeHeight = 0
        if (handle != 0L) {
            nativeDestroySession(handle)
        }
        runCatching { nativeReaderSurface?.release() }
        nativeReaderSurface = null
    }

    private fun closeCameraOnly() {
        ++openGeneration
        captureSessionGeneration += 1L
        runCatching { captureSession?.close() }
        captureSession = null
        runCatching { cameraDevice?.close() }
        cameraDevice = null
        activeCameraId = null
        destroyNativeSessionOnHandler()
        runCatching { imageReader?.close() }
        imageReader = null
    }

    override fun close() {
        if (!closed.compareAndSet(false, true)) return
        handler.post {
            firstCapture = null
            availabilityCallback?.let { cb ->
                runCatching { cameraManager.unregisterAvailabilityCallback(cb) }
            }
            availabilityCallback = null
            displayListener?.let { dl ->
                runCatching { displayManager?.unregisterDisplayListener(dl) }
            }
            displayListener = null
            previewSurface = null
            closeCameraOnly()
            thread.quitSafely()
        }
        var interrupted = false
        while (thread.isAlive) {
            try { thread.join() } catch (_: InterruptedException) { interrupted = true }
        }
        if (interrupted) Thread.currentThread().interrupt()
    }

    companion object {
        // Use the same lens and stream choice at publish and capture time.
        // A device without a usable camera is reported by the normal opener.
        internal fun plannedSize(context: Context, front: Boolean, preset: CameraVideoPreset): Pair<Int, Int>? {
            val manager = context.applicationContext.getSystemService(Context.CAMERA_SERVICE) as? CameraManager
                ?: return null
            val id = selectCameraId(manager, front) ?: return null
            val size = chooseCaptureSize(manager.getCameraCharacteristics(id), preset)
            return size.width to size.height
        }

        private fun selectCameraId(cameraManager: CameraManager, preferFront: Boolean): String? {
            val targetFacing = if (preferFront) CameraCharacteristics.LENS_FACING_FRONT else CameraCharacteristics.LENS_FACING_BACK
            val ids = runCatching { cameraManager.cameraIdList }.getOrDefault(emptyArray())
            ids.forEach { id ->
                val facing = runCatching {
                    cameraManager.getCameraCharacteristics(id).get(CameraCharacteristics.LENS_FACING)
                }.getOrNull()
                if (facing == targetFacing) return id
            }
            ids.forEach { id ->
                val facing = runCatching {
                    cameraManager.getCameraCharacteristics(id).get(CameraCharacteristics.LENS_FACING)
                }.getOrNull()
                if (facing == CameraCharacteristics.LENS_FACING_EXTERNAL) return id
            }
            return ids.firstOrNull()
        }

        private fun chooseCaptureSize(chars: CameraCharacteristics, preset: CameraVideoPreset): Size {
            val streamMap = chars.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP)
            val yuvSizes = streamMap?.getOutputSizes(ImageFormat.YUV_420_888)?.toList().orEmpty()
            val previewSizes = streamMap?.getOutputSizes(SurfaceTexture::class.java)?.toList().orEmpty()
            val previewDims = previewSizes.mapTo(HashSet()) { it.width to it.height }
            val intersection = if (previewDims.isNotEmpty()) {
                yuvSizes.filter { (it.width to it.height) in previewDims }
            } else {
                emptyList()
            }
            val candidates = intersection.ifEmpty { yuvSizes }
            if (candidates.isEmpty()) return Size(1280, 720)
            return candidates.minByOrNull { size ->
                val areaPenalty = abs(size.width * size.height - preset.width * preset.height)
                val aspectPenalty = if (abs(size.width * 9 - size.height * 16) <= 16) 0 else 500_000
                areaPenalty + aspectPenalty
            } ?: Size(1280, 720)
        }

        @JvmStatic
        private external fun nativeCreateSession(videoSourceHandle: Long, width: Int, height: Int): Long

        @JvmStatic
        private external fun nativeGetInputSurface(sessionHandle: Long): Surface?

        @JvmStatic
        private external fun nativeSetPreviewSurface(sessionHandle: Long, surface: Surface?)

        @JvmStatic
        private external fun nativeSetFrameTransform(
            sessionHandle: Long,
            sensorOrientationDeg: Int,
            expectedFrameRotationDeg: Int,
            frontCamera: Boolean
        )

        @JvmStatic
        private external fun nativeDestroySession(sessionHandle: Long)

        @JvmStatic
        private external fun nativeGetReaderHeldCount(sessionHandle: Long): Int
    }
}
