// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.SurfaceTexture
import android.hardware.camera2.CameraCaptureSession
import android.hardware.camera2.CameraCharacteristics
import android.hardware.camera2.CameraDevice
import android.hardware.camera2.CameraManager
import android.hardware.camera2.CaptureRequest
import android.hardware.camera2.TotalCaptureResult
import android.hardware.display.DisplayManager
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.util.Log
import android.util.Size
import android.view.Display
import android.view.Surface
import android.view.TextureView
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.viewinterop.AndroidView
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.CameraPreviewGeometry
import com.cohavora.core.model.CameraVideoPreset
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicLong
import kotlin.math.abs

private interface SettingsPreviewDriver {
    fun setMirror(mirror: Boolean, view: TextureView? = null)
    fun setCapturePreferences(front: Boolean, preset: CameraVideoPreset)
    fun bindSurface(view: TextureView, surfaceTexture: SurfaceTexture, width: Int, height: Int)
    fun updateTransform(view: TextureView, viewWidth: Int, viewHeight: Int)
    fun onSurfaceTextureUpdated(surfaceTexture: SurfaceTexture) = Unit
    fun unbindSurface(surface: SurfaceTexture): Boolean
    fun release()
}

/**
 * Real Camera2 front/back camera live preview widget for the settings page.
 * When `acquireVideoSource` and `releaseVideoSource` are supplied, frames route through the native
 * VideoSource + beauty/effect pipeline; otherwise falls back to direct Camera2 preview.
 */
@Composable
fun SettingsCameraPreviewView(
    mirror: Boolean,
    frontCamera: Boolean = true,
    modifier: Modifier = Modifier,
    onCapturedDevice: (String, Boolean) -> Unit = { _, _ -> },
    preset: CameraVideoPreset = CameraVideoPreset.Hd,
    acquireVideoSource: ((width: Int, height: Int) -> Long)? = null,
    releaseVideoSource: ((Long) -> Unit)? = null,
    onStateChanged: (active: Boolean, resolutionLabel: String?, error: String?) -> Unit = { _, _, _ -> }
) {
    val context = LocalContext.current.applicationContext
    val latestCallback = rememberUpdatedState(onStateChanged)
    val latestDevice = rememberUpdatedState(onCapturedDevice)
    val latestAcquire = rememberUpdatedState(acquireVideoSource)
    val latestRelease = rememberUpdatedState(releaseVideoSource)
    val useEffectPipeline = acquireVideoSource != null && releaseVideoSource != null
    val controller: SettingsPreviewDriver = remember(context, useEffectPipeline) {
        if (useEffectPipeline) {
            EffectPreviewController(
                appContext = context,
                frontCamera = frontCamera,
                preset = preset,
                acquireVideoSource = { w, h -> latestAcquire.value?.invoke(w, h) ?: 0L },
                releaseVideoSource = { handle -> latestRelease.value?.invoke(handle) },
                onCapturedDevice = { id, front -> latestDevice.value(id, front) },
                onStateChanged = { active, res, err -> latestCallback.value(active, res, err) }
            )
        } else {
            SettingsCameraController(context, frontCamera, preset, { id, front -> latestDevice.value(id, front) }) { active, res, err ->
                latestCallback.value(active, res, err)
            }
        }
    }

    val latestController by rememberUpdatedState(controller)
    val latestMirror by rememberUpdatedState(mirror)
    val surfaceHost = remember {
        object {
            var view: TextureView? = null
            var boundController: SettingsPreviewDriver? = null
            var boundSurface: SurfaceTexture? = null
        }
    }

    fun bindIfNeeded(
        targetController: SettingsPreviewDriver,
        view: TextureView,
        surface: SurfaceTexture,
        width: Int,
        height: Int
    ) {
        if (surfaceHost.boundController === targetController && surfaceHost.boundSurface === surface) {
            return
        }
        surfaceHost.boundController = targetController
        surfaceHost.boundSurface = surface
        targetController.bindSurface(view, surface, width, height)
        targetController.setMirror(latestMirror, view)
    }

    LaunchedEffect(controller, frontCamera, preset) {
        controller.setCapturePreferences(frontCamera, preset)
    }

    DisposableEffect(controller) {
        val view = surfaceHost.view
        val st = view?.surfaceTexture
        if (view != null && view.isAvailable && st != null) {
            bindIfNeeded(controller, view, st, view.width, view.height)
        }
        onDispose {
            if (surfaceHost.boundController === controller) {
                surfaceHost.boundController = null
                surfaceHost.boundSurface = null
            }
            controller.release()
        }
    }

    AndroidView(
        modifier = modifier,
        factory = { ctx ->
            TextureView(ctx).apply {
                isOpaque = false
                surfaceHost.view = this
                surfaceTextureListener = object : TextureView.SurfaceTextureListener {
                    override fun onSurfaceTextureAvailable(surface: SurfaceTexture, width: Int, height: Int) {
                        bindIfNeeded(latestController, this@apply, surface, width, height)
                    }

                    override fun onSurfaceTextureSizeChanged(surface: SurfaceTexture, width: Int, height: Int) {
                        latestController.updateTransform(this@apply, width, height)
                    }

                    override fun onSurfaceTextureDestroyed(surface: SurfaceTexture): Boolean {
                        if (surfaceHost.boundSurface === surface) {
                            surfaceHost.boundController = null
                            surfaceHost.boundSurface = null
                        }
                        return !latestController.unbindSurface(surface)
                    }

                    override fun onSurfaceTextureUpdated(surface: SurfaceTexture) {
                        latestController.onSurfaceTextureUpdated(surface)
                    }
                }
            }
        },
        update = { view ->
            surfaceHost.view = view
            controller.setMirror(mirror, view)
        }
    )
}

private class EffectPreviewController(
    private val appContext: Context,
    frontCamera: Boolean,
    preset: CameraVideoPreset,
    private val acquireVideoSource: (Int, Int) -> Long,
    private val releaseVideoSource: (Long) -> Unit,
    private val onCapturedDevice: (String, Boolean) -> Unit,
    private val onStateChanged: (Boolean, String?, String?) -> Unit
) : SettingsPreviewDriver {
    companion object {
        private val sharedThread = HandlerThread("cohavora-settings-fx-cam").apply {
            isDaemon = true
            start()
        }
        private val sharedHandler = Handler(sharedThread.looper)
    }

    private val displayManager = appContext.getSystemService(Context.DISPLAY_SERVICE) as? DisplayManager
    private val handler = sharedHandler
    private val uiHandler = Handler(Looper.getMainLooper())

    @Volatile private var released = false
    private var desiredFrontCamera = frontCamera
    private var desiredPreset = preset
    @Volatile private var mirrorHorizontal: Boolean = true
    @Volatile private var openGeneration: Long = 0L
    private val reportedFirstFrameGen = AtomicLong(0L)
    @Volatile private var currentGeometry: CameraPreviewGeometry? = null
    @Volatile private var boundSurfaceTexture: SurfaceTexture? = null
    @Volatile private var textureViewRef: TextureView? = null
    private var activeSurface: Surface? = null
    private var videoSourceHandle: Long = 0L
    private var capturer: Camera2VideoCapturer? = null
    private var timeoutRunnable: Runnable? = null
    private var displayListener: DisplayManager.DisplayListener? = null

    init {
        val dm = displayManager
        if (dm != null) {
            val listener = object : DisplayManager.DisplayListener {
                override fun onDisplayAdded(displayId: Int) = Unit
                override fun onDisplayRemoved(displayId: Int) = Unit
                override fun onDisplayChanged(displayId: Int) {
                    if (released || displayId != Display.DEFAULT_DISPLAY) return
                    val view = textureViewRef ?: return
                    if (view.width > 0 && view.height > 0) {
                        applyTransformOnUi(view, view.width, view.height)
                    }
                }
            }
            if (runCatching { dm.registerDisplayListener(listener, uiHandler); true }.getOrDefault(false)) {
                displayListener = listener
            }
        }
    }

    private fun report(gen: Long, active: Boolean, resolution: String? = null, error: String? = null) {
        uiHandler.post {
            if (!released && gen == openGeneration) onStateChanged(active, resolution, error)
        }
    }

    private fun cancelTimeoutLocked() {
        timeoutRunnable?.let { handler.removeCallbacks(it) }
        timeoutRunnable = null
    }

    private fun scheduleFirstFrameTimeoutLocked(gen: Long) {
        cancelTimeoutLocked()
        val runnable = Runnable {
            if (released || gen != openGeneration || reportedFirstFrameGen.get() == gen) return@Runnable
            teardownPipelineLocked(releaseTexture = null)
            report(gen, false, error = AppStrings.get(S.media_settings_cam_first_frame_timeout))
        }
        timeoutRunnable = runnable
        handler.postDelayed(runnable, 5_000L)
    }

    override fun setMirror(mirror: Boolean, view: TextureView?) {
        if (released) return
        val changed = mirrorHorizontal != mirror
        mirrorHorizontal = mirror
        val targetView = view ?: textureViewRef ?: return
        if (changed || (targetView.width > 0 && targetView.height > 0)) {
            applyTransformOnUi(targetView, targetView.width, targetView.height)
        }
    }

    override fun setCapturePreferences(front: Boolean, preset: CameraVideoPreset) {
        if (released) return
        handler.post {
            if (released) return@post
            val frontChanged = desiredFrontCamera != front
            val presetChanged = desiredPreset != preset
            if (!frontChanged && !presetChanged) return@post
            desiredFrontCamera = front
            desiredPreset = preset
            val st = boundSurfaceTexture ?: return@post
            if (!presetChanged && capturer != null) {
                val gen = ++openGeneration
                report(gen, false)
                scheduleFirstFrameTimeoutLocked(gen)
                capturer?.switchCamera(front)
                return@post
            }
            val gen = ++openGeneration
            teardownPipelineLocked(releaseTexture = null)
            startPipelineLocked(st, front, preset, gen)
        }
    }

    override fun bindSurface(view: TextureView, surfaceTexture: SurfaceTexture, width: Int, height: Int) {
        if (released) return
        textureViewRef = view
        handler.post {
            if (released) return@post
            val gen = ++openGeneration
            teardownPipelineLocked(releaseTexture = null)
            boundSurfaceTexture = surfaceTexture
            if (width > 0 && height > 0) {
                surfaceTexture.setDefaultBufferSize(width, height)
            }
            startPipelineLocked(surfaceTexture, desiredFrontCamera, desiredPreset, gen)
        }
    }

    override fun updateTransform(view: TextureView, viewWidth: Int, viewHeight: Int) {
        if (viewWidth <= 0 || viewHeight <= 0 || released) return
        textureViewRef = view
        view.post {
            if (!released) {
                applyTransformOnUi(view, viewWidth, viewHeight)
            }
        }
    }

    override fun onSurfaceTextureUpdated(surfaceTexture: SurfaceTexture) {
        if (released || boundSurfaceTexture !== surfaceTexture) return
        val gen = openGeneration
        val prev = reportedFirstFrameGen.get()
        if (gen == 0L || prev == gen) return
        if (reportedFirstFrameGen.compareAndSet(prev, gen)) {
            handler.post { cancelTimeoutLocked() }
            val geom = currentGeometry
            val label = if (geom != null && geom.bufferWidth > 0 && geom.bufferHeight > 0) {
                "${geom.bufferWidth}x${geom.bufferHeight}"
            } else {
                "${desiredPreset.width}x${desiredPreset.height}"
            }
            Log.i("CohavoraE2E", "[SettingsFxCam] first-frame front=$desiredFrontCamera $label")
            report(gen, true, label)
        }
    }

    private fun applyTransformOnUi(view: TextureView, fallbackWidth: Int, fallbackHeight: Int) {
        if (released) return
        val w = if (view.width > 0) view.width else fallbackWidth
        val h = if (view.height > 0) view.height else fallbackHeight
        if (w <= 0 || h <= 0) return
        val geom = currentGeometry ?: return
        val displayRot = CameraPreviewTransformMath.resolveDisplayRotationDegrees(appContext, view)
        val matrix = CameraPreviewTransformMath.computeTransformMatrix(
            viewWidth = w,
            viewHeight = h,
            geometry = geom,
            displayRotationDeg = displayRot,
            mirrorHorizontal = mirrorHorizontal
        )
        view.setTransform(matrix)
    }

    override fun unbindSurface(surface: SurfaceTexture): Boolean {
        if (released) return false
        return handler.post {
            openGeneration++
            val shouldReleaseTex = boundSurfaceTexture === surface
            if (shouldReleaseTex) {
                boundSurfaceTexture = null
            }
            teardownPipelineLocked(releaseTexture = if (shouldReleaseTex) surface else null)
        }
    }

    override fun release() {
        if (released) return
        released = true
        textureViewRef = null
        displayListener?.let { dl ->
            runCatching { displayManager?.unregisterDisplayListener(dl) }
        }
        displayListener = null
        uiHandler.removeCallbacksAndMessages(null)
        handler.post {
            openGeneration++
            boundSurfaceTexture = null
            teardownPipelineLocked(releaseTexture = null)
        }
    }

    private fun startPipelineLocked(
        surfaceTexture: SurfaceTexture,
        front: Boolean,
        preset: CameraVideoPreset,
        gen: Long
    ) {
        if (released || gen != openGeneration) return
        report(gen, false)
        val srcHandle = runCatching { acquireVideoSource(preset.width, preset.height) }.getOrDefault(0L)
        if (released || gen != openGeneration) {
            if (srcHandle != 0L) {
                runCatching { releaseVideoSource(srcHandle) }
            }
            return
        }
        if (srcHandle == 0L) {
            report(gen, false, error = AppStrings.get(S.media_settings_cam_open_failed))
            return
        }
        videoSourceHandle = srcHandle
        val surface = Surface(surfaceTexture)
        activeSurface = surface
        val cap = Camera2VideoCapturer(
            context = appContext,
            videoSourceHandle = srcHandle,
            initialFrontCamera = front,
            onFailure = { reason ->
                if (!released && gen == openGeneration) {
                    report(gen, false, error = reason)
                }
            },
            preset = preset,
            onCameraOpened = { camId, openedFront, _, _ ->
                uiHandler.post {
                    if (!released && gen == openGeneration) {
                        onCapturedDevice(camId, openedFront)
                    }
                }
            }
        )
        cap.setOnPreviewGeometryChanged { geom ->
            if (released || gen != openGeneration) return@setOnPreviewGeometryChanged
            currentGeometry = geom
            uiHandler.post {
                if (released || gen != openGeneration) return@post
                if (geom.bufferWidth > 0 && geom.bufferHeight > 0) {
                    runCatching { surfaceTexture.setDefaultBufferSize(geom.bufferWidth, geom.bufferHeight) }
                }
                val view = textureViewRef ?: return@post
                if (view.width > 0 && view.height > 0) {
                    applyTransformOnUi(view, view.width, view.height)
                }
            }
        }
        capturer = cap
        scheduleFirstFrameTimeoutLocked(gen)
        cap.setPreviewSurface(surface)
        cap.start()
    }

    private fun teardownPipelineLocked(releaseTexture: SurfaceTexture?) {
        cancelTimeoutLocked()
        val cap = capturer
        capturer = null
        val surface = activeSurface
        activeSurface = null
        val srcHandle = videoSourceHandle
        videoSourceHandle = 0L
        currentGeometry = null

        if (cap != null) {
            val detachLatch = CountDownLatch(1)
            cap.setPreviewSurface(null) { detachLatch.countDown() }
            runCatching { detachLatch.await(2_000L, TimeUnit.MILLISECONDS) }
        }
        if (surface != null) {
            runCatching { surface.release() }
        }
        if (releaseTexture != null) {
            runCatching { releaseTexture.release() }
        }
        if (cap != null) {
            runCatching { cap.close() }
        }
        if (srcHandle != 0L) {
            runCatching { releaseVideoSource(srcHandle) }
        }
    }
}

private class SettingsCameraController(
    private val appContext: Context,
    frontCamera: Boolean,
    preset: CameraVideoPreset,
    private val onCapturedDevice: (String, Boolean) -> Unit,
    private val onStateChanged: (Boolean, String?, String?) -> Unit
) : SettingsPreviewDriver {
    private val cameraManager = appContext.getSystemService(Context.CAMERA_SERVICE) as CameraManager
    private val displayManager = appContext.getSystemService(Context.DISPLAY_SERVICE) as? DisplayManager
    private val thread = HandlerThread("cohavora-settings-cam").apply { start() }
    private val handler = Handler(thread.looper)
    private val uiHandler = Handler(Looper.getMainLooper())

    @Volatile
    private var released = false
    private var desiredFrontCamera = frontCamera
    private var desiredPreset = preset
    @Volatile private var activeFrontCamera: Boolean = true
    @Volatile private var mirrorHorizontal: Boolean = true
    @Volatile private var openGeneration: Long = 0L
    private var boundSurfaceTexture: SurfaceTexture? = null
    private var boundWidth: Int = 0
    private var boundHeight: Int = 0
    private var cameraDevice: CameraDevice? = null
    private var captureSession: CameraCaptureSession? = null
    private var activeSurface: Surface? = null
    @Volatile private var previewSize: Size = Size(1280, 720)
    @Volatile private var sensorOrientation: Int = 270
    @Volatile private var textureViewRef: TextureView? = null
    private var displayListener: DisplayManager.DisplayListener? = null

    init {
        val dm = displayManager
        if (dm != null) {
            val listener = object : DisplayManager.DisplayListener {
                override fun onDisplayAdded(displayId: Int) = Unit
                override fun onDisplayRemoved(displayId: Int) = Unit
                override fun onDisplayChanged(displayId: Int) {
                    if (released || displayId != Display.DEFAULT_DISPLAY) return
                    val view = textureViewRef ?: return
                    if (view.width > 0 && view.height > 0) {
                        applyTransformOnUi(view, view.width, view.height)
                    }
                }
            }
            if (runCatching { dm.registerDisplayListener(listener, uiHandler); true }.getOrDefault(false)) {
                displayListener = listener
            }
        }
    }

    private fun report(gen: Long, active: Boolean, resolution: String? = null, error: String? = null) {
        uiHandler.post {
            if (!released && gen == openGeneration) onStateChanged(active, resolution, error)
        }
    }

    override fun setMirror(mirror: Boolean, view: TextureView?) {
        if (released) return
        val changed = mirrorHorizontal != mirror
        mirrorHorizontal = mirror
        val targetView = view ?: textureViewRef ?: return
        if (changed || (targetView.width > 0 && targetView.height > 0)) {
            applyTransformOnUi(targetView, targetView.width, targetView.height)
        }
    }

    override fun setCapturePreferences(front: Boolean, preset: CameraVideoPreset) {
        if (released) return
        handler.post {
            if (released) return@post
            if (desiredFrontCamera == front && desiredPreset == preset) return@post
            desiredFrontCamera = front
            desiredPreset = preset
            val st = boundSurfaceTexture ?: return@post
            val gen = ++openGeneration
            closeCameraOnly()
            openSelectedCameraLocked(st, boundWidth, boundHeight, front, gen)
        }
    }

    override fun bindSurface(view: TextureView, surfaceTexture: SurfaceTexture, width: Int, height: Int) {
        if (released) return
        textureViewRef = view
        handler.post {
            if (released) return@post
            boundSurfaceTexture = surfaceTexture
            boundWidth = width
            boundHeight = height
            val gen = ++openGeneration
            closeCameraOnly()
            openSelectedCameraLocked(surfaceTexture, width, height, desiredFrontCamera, gen)
        }
    }

    override fun updateTransform(view: TextureView, viewWidth: Int, viewHeight: Int) {
        if (viewWidth <= 0 || viewHeight <= 0 || released) return
        textureViewRef = view
        handler.post {
            if (!released) {
                boundWidth = viewWidth
                boundHeight = viewHeight
            }
        }
        view.post {
            if (!released) {
                applyTransformOnUi(view, viewWidth, viewHeight)
            }
        }
    }

    private fun applyTransformOnUi(view: TextureView, fallbackWidth: Int, fallbackHeight: Int) {
        if (released) return
        val w = if (view.width > 0) view.width else fallbackWidth
        val h = if (view.height > 0) view.height else fallbackHeight
        if (w <= 0 || h <= 0) return
        val size = previewSize
        val displayRot = CameraPreviewTransformMath.resolveDisplayRotationDegrees(appContext, view)
        val matrix = CameraPreviewTransformMath.computeTransformMatrix(
            viewWidth = w,
            viewHeight = h,
            bufferWidth = size.width,
            bufferHeight = size.height,
            displayRotationDeg = displayRot,
            sensorOrientationDeg = sensorOrientation,
            frontCamera = activeFrontCamera,
            mirrorHorizontal = mirrorHorizontal
        )
        view.setTransform(matrix)
    }

    override fun unbindSurface(surface: SurfaceTexture): Boolean {
        if (released) return false
        return handler.post {
            openGeneration++
            if (boundSurfaceTexture === surface) {
                boundSurfaceTexture = null
                boundWidth = 0
                boundHeight = 0
            }
            closeCameraOnly()
            activeSurface?.release()
            activeSurface = null
            runCatching { surface.release() }
        }
    }

    override fun release() {
        if (released) return
        released = true
        textureViewRef = null
        displayListener?.let { dl ->
            runCatching { displayManager?.unregisterDisplayListener(dl) }
        }
        displayListener = null
        uiHandler.removeCallbacksAndMessages(null)
        handler.post {
            openGeneration++
            boundSurfaceTexture = null
            closeCameraOnly()
            activeSurface?.release()
            activeSurface = null
            thread.quitSafely()
        }
    }

    @SuppressLint("MissingPermission")
    @Suppress("DEPRECATION")
    private fun openSelectedCameraLocked(
        surfaceTexture: SurfaceTexture,
        width: Int,
        height: Int,
        front: Boolean,
        gen: Long
    ) {
        if (released || gen != openGeneration) return
        report(gen, false)
        val targetFacing = if (front) {
            CameraCharacteristics.LENS_FACING_FRONT
        } else {
            CameraCharacteristics.LENS_FACING_BACK
        }
        val ids = runCatching { cameraManager.cameraIdList }.getOrDefault(emptyArray())
        val camId = ids.firstOrNull { id ->
            runCatching {
                cameraManager.getCameraCharacteristics(id).get(CameraCharacteristics.LENS_FACING) == targetFacing
            }.getOrDefault(false)
        }

        if (camId == null) {
            report(
                gen,
                false,
                error = AppStrings.get(if (front) S.media_settings_cam_front_missing else S.media_settings_cam_back_missing)
            )
            return
        }

        val chars = runCatching { cameraManager.getCameraCharacteristics(camId) }.getOrNull()
        activeFrontCamera = front
        sensorOrientation = chars?.get(CameraCharacteristics.SENSOR_ORIENTATION) ?: if (front) 270 else 90
        val map = chars?.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP)
        val sizes = map?.getOutputSizes(SurfaceTexture::class.java)?.toList().orEmpty()
        previewSize = sizes.minByOrNull { s ->
            abs(s.width * s.height - desiredPreset.width * desiredPreset.height) +
                if (abs(s.width * 9 - s.height * 16) <= 16) 0 else 400_000
        } ?: Size(1280, 720)

        surfaceTexture.setDefaultBufferSize(previewSize.width, previewSize.height)
        textureViewRef?.let { updateTransform(it, width, height) }
        activeSurface?.release()
        val targetSurface = Surface(surfaceTexture)
        activeSurface = targetSurface

        runCatching {
            cameraManager.openCamera(
                camId,
                object : CameraDevice.StateCallback() {
                    override fun onOpened(camera: CameraDevice) {
                        if (released || gen != openGeneration) {
                            camera.close()
                            return
                        }
                        cameraDevice = camera
                        runCatching {
                            camera.createCaptureSession(
                                listOf(targetSurface),
                                object : CameraCaptureSession.StateCallback() {
                                    override fun onConfigured(session: CameraCaptureSession) {
                                        if (released || gen != openGeneration || cameraDevice !== camera) {
                                            session.close()
                                            return
                                        }
                                        captureSession = session
                                        runCatching {
                                            val req = camera.createCaptureRequest(CameraDevice.TEMPLATE_PREVIEW).apply {
                                                addTarget(targetSurface)
                                                set(CaptureRequest.CONTROL_AF_MODE, CaptureRequest.CONTROL_AF_MODE_CONTINUOUS_VIDEO)
                                                set(CaptureRequest.CONTROL_AE_MODE, CaptureRequest.CONTROL_AE_MODE_ON)
                                            }
                                            val label = "${previewSize.width}x${previewSize.height}"
                                            var firstFrame = false
                                            session.setRepeatingRequest(req.build(), object : CameraCaptureSession.CaptureCallback() {
                                                override fun onCaptureCompleted(
                                                    session: CameraCaptureSession,
                                                    request: CaptureRequest,
                                                    result: TotalCaptureResult
                                                ) {
                                                    if (firstFrame || released || gen != openGeneration ||
                                                        captureSession !== session
                                                    ) return
                                                    firstFrame = true
                                                    Log.i("CohavoraE2E", "[SettingsCam] first-frame front=$front $label")
                                                    uiHandler.post {
                                                        if (!released && gen == openGeneration) onCapturedDevice(camId, front)
                                                    }
                                                    report(gen, true, label)
                                                }
                                            }, handler)
                                            handler.postDelayed({
                                                if (!firstFrame && !released && gen == openGeneration &&
                                                    captureSession === session
                                                ) {
                                                    closeCameraOnly()
                                                    report(
                                                        gen,
                                                        false,
                                                        error = AppStrings.get(S.media_settings_cam_first_frame_timeout)
                                                    )
                                                }
                                            }, 5_000L)
                                        }.onFailure {
                                            if (!released && gen == openGeneration) {
                                                report(
                                                    gen,
                                                    false,
                                                    error = AppStrings.get(S.media_settings_cam_preview_request_failed)
                                                )
                                            }
                                        }
                                    }

                                    override fun onConfigureFailed(session: CameraCaptureSession) {
                                        session.close()
                                        if (!released && gen == openGeneration) {
                                            report(
                                                gen,
                                                false,
                                                error = AppStrings.get(S.media_settings_cam_preview_config_failed)
                                            )
                                        }
                                    }
                                },
                                handler
                            )
                        }.onFailure {
                            if (!released && gen == openGeneration) {
                                report(
                                    gen,
                                    false,
                                    error = AppStrings.get(S.media_settings_cam_create_session_failed)
                                )
                            }
                        }
                    }

                    override fun onDisconnected(camera: CameraDevice) {
                        camera.close()
                        if (cameraDevice === camera) cameraDevice = null
                        if (!released && gen == openGeneration) {
                            report(gen, false, error = AppStrings.get(S.media_cam_disconnected))
                        }
                    }

                    override fun onError(camera: CameraDevice, error: Int) {
                        camera.close()
                        if (cameraDevice === camera) cameraDevice = null
                        if (!released && gen == openGeneration) {
                            report(
                                gen,
                                false,
                                error = AppStrings.get(S.media_settings_cam_hardware_error, error)
                            )
                        }
                    }
                },
                handler
            )
        }.onFailure {
            if (!released && gen == openGeneration) {
                report(
                    gen,
                    false,
                    error = AppStrings.get(
                        if (it is SecurityException) S.media_cam_permission_not_granted else S.media_settings_cam_open_failed
                    )
                )
            }
        }
    }

    private fun closeCameraOnly() {
        val hadCamera = cameraDevice != null
        runCatching { captureSession?.close() }
        captureSession = null
        runCatching { cameraDevice?.close() }
        cameraDevice = null
        if (hadCamera) {
            Log.i("CohavoraE2E", "[SettingsCam] closed")
        }
    }
}
