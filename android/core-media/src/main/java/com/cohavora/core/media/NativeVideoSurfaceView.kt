// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.content.Context
import android.graphics.Matrix
import android.graphics.Outline
import android.graphics.SurfaceTexture
import android.hardware.display.DisplayManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.view.Display
import android.view.Surface
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.TextureView
import android.view.View
import android.view.ViewOutlineProvider
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.compositionLocalOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import com.cohavora.core.model.CameraPreviewGeometry
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean

val LocalPreferDirectVideoSurface = compositionLocalOf { false }
val LocalDirectSurfaceRenderedKeys = compositionLocalOf { emptySet<String>() }

/**
 * Lifecycle lease coordinating asynchronous unbinding of Surface and SurfaceTexture:
 * ensures Surface and SurfaceTexture are released only after the GL thread or Camera2 Handler thread completes the unbind callback,
 * eliminating UI-thread blocking and native UAF caused by premature release().
 */
internal class SurfaceLease(
    private val releaseSurface: () -> Unit,
    private val releaseTexture: () -> Unit
) {
    companion object {
        val live = java.util.concurrent.atomic.AtomicInteger()
        val acquired = java.util.concurrent.atomic.AtomicLong()
    }
    init {
        live.incrementAndGet()
        acquired.incrementAndGet()
    }
    private val detachRequested = AtomicBoolean(false)
    private val detached = AtomicBoolean(false)
    private val textureDestroyed = AtomicBoolean(false)
    private val surfaceReleased = AtomicBoolean(false)
    private val textureReleased = AtomicBoolean(false)

    fun requestDetach(dispatchDetach: (onDetached: () -> Unit) -> Unit) {
        if (detachRequested.compareAndSet(false, true)) {
            dispatchDetach(::onDetachCompleted)
        }
    }

    fun onSurfaceTextureDestroyed(dispatchDetach: (onDetached: () -> Unit) -> Unit): Boolean {
        requestDetach(dispatchDetach)
        textureDestroyed.set(true)
        if (detached.get() && textureReleased.compareAndSet(false, true)) {
            return true
        }
        return false
    }

    private fun onDetachCompleted() {
        if (surfaceReleased.compareAndSet(false, true)) {
            runCatching { releaseSurface() }.onSuccess { live.decrementAndGet() }
        }
        detached.set(true)
        if (textureDestroyed.get() && textureReleased.compareAndSet(false, true)) {
            runCatching { releaseTexture() }
        }
    }
}

private class SurfaceLeaseState {
    var activeSurface: Surface? = null
    var activeDirectSurface: Surface? = null
    var activeLease: SurfaceLease? = null
    var activeTextureView: TextureView? = null
    var hadCameraGeometry: Boolean = false
    val directSurfaceBlocked = AtomicBoolean(false)
    val disposed = AtomicBoolean(false)
    val textureLeases = HashMap<SurfaceTexture, Pair<Surface, SurfaceLease>>()
}

/**
 * Aspect-fit video rendering host view with transparent letterbox regions:
 * - Built on a transparent TextureView (isOpaque = false), naturally blending with Compose rounded clipping and multi-stream overlays (PiP);
 * - Remote video and screen-share feeds are drawn by NativeSurfaceRenderer (GLES2) with transparent clear + aspect-fit scaling,
 *   keeping unfilled regions transparent so the underlying card background shows through;
 * - Local Camera2 preview applies a four-orientation anti-stretch Transform Matrix via cameraPreviewGeometry to avoid cropping distortion.
 */
@Composable
fun NativeVideoSurfaceView(
    trackKey: String,
    isZOrderMediaOverlay: Boolean = false,
    cameraPreviewAspectRatio: Float? = null,
    cameraPreviewGeometry: CameraPreviewGeometry? = null,
    mirrorHorizontal: Boolean = false,
    onSurfaceAvailable: (trackKey: String, surface: Surface, width: Int, height: Int) -> Unit = { _, _, _, _ -> },
    onSurfaceResized: (trackKey: String, width: Int, height: Int) -> Unit = { _, _, _ -> },
    onSurfaceDestroyed: (trackKey: String, surface: Surface?, onDetached: () -> Unit) -> Unit = { _, _, done -> done() },
    onFirstFrameRendered: (trackKey: String) -> Unit = {},
    modifier: Modifier = Modifier
) {
    val appContext = LocalContext.current.applicationContext
    val latestAvailable by rememberUpdatedState(onSurfaceAvailable)
    val latestResized by rememberUpdatedState(onSurfaceResized)
    val latestDestroyed by rememberUpdatedState(onSurfaceDestroyed)
    val latestFirstFrame by rememberUpdatedState(onFirstFrameRendered)
    val latestAspect by rememberUpdatedState(cameraPreviewAspectRatio)
    val latestGeometry by rememberUpdatedState(cameraPreviewGeometry)
    val latestMirror by rememberUpdatedState(mirrorHorizontal)
    val preferDirect = LocalPreferDirectVideoSurface.current &&
        !isZOrderMediaOverlay &&
        cameraPreviewGeometry == null &&
        cameraPreviewAspectRatio == null &&
        trackKey != MeetingRoomEngine.LOCAL_CAMERA_KEY
    val directRenderedKeys = if (preferDirect) LocalDirectSurfaceRenderedKeys.current else emptySet()

    key(trackKey, isZOrderMediaOverlay, preferDirect) {
        val state = remember(trackKey, isZOrderMediaOverlay, preferDirect) { SurfaceLeaseState() }
        val detachActiveSurface: () -> Unit = {
            val owned = state.activeSurface
            val lease = state.activeLease
            state.activeSurface = null
            state.activeLease = null
            if (lease != null) {
                lease.requestDetach { done -> latestDestroyed(trackKey, owned, done) }
            }
        }
        val detachDirectSurfaceSync: (Surface?) -> Unit = { targetSurface ->
            val owned = state.activeDirectSurface
            val toDetach = when {
                owned == null -> null
                targetSurface == null || targetSurface === owned -> {
                    state.directSurfaceBlocked.set(true)
                    state.activeDirectSurface = null
                    state.activeSurface = null
                    owned
                }
                else -> null
            }
            if (toDetach != null) {
                state.directSurfaceBlocked.set(true)
                val latch = CountDownLatch(1)
                latestDestroyed(trackKey, toDetach) { latch.countDown() }
                runCatching { latch.await(500L, TimeUnit.MILLISECONDS) }
            }
        }

        DisposableEffect(trackKey, isZOrderMediaOverlay, preferDirect) {
            state.disposed.set(false)
            onDispose {
                state.disposed.set(true)
                state.directSurfaceBlocked.set(true)
                state.activeTextureView = null
                if (preferDirect) {
                    detachDirectSurfaceSync(null)
                } else {
                    detachActiveSurface()
                }
            }
        }

        if (preferDirect) {
            LaunchedEffect(trackKey, trackKey in directRenderedKeys) {
                if (trackKey in directRenderedKeys) {
                    latestFirstFrame(trackKey)
                }
            }
            val density = LocalDensity.current
            val cornerRadiusPx = with(density) { 18.dp.toPx() }
            AndroidView(
                modifier = modifier,
                factory = { context ->
                    SurfaceView(context).apply {
                        setZOrderOnTop(false)
                        setZOrderMediaOverlay(false)
                        if (Build.VERSION.SDK_INT >= 33) {
                            outlineProvider = object : ViewOutlineProvider() {
                                override fun getOutline(view: View, outline: Outline) {
                                    if (view.width > 0 && view.height > 0) {
                                        outline.setRoundRect(0, 0, view.width, view.height, cornerRadiusPx)
                                    }
                                }
                            }
                            clipToOutline = true
                        }
                        holder.addCallback(object : SurfaceHolder.Callback {
                            override fun surfaceCreated(holder: SurfaceHolder) {
                                if (state.disposed.get()) return
                                val surface = holder.surface
                                if (surface == null || !surface.isValid) return
                                val rect = holder.surfaceFrame
                                val w = if (rect != null && rect.width() > 0) rect.width() else this@apply.width
                                val h = if (rect != null && rect.height() > 0) rect.height() else this@apply.height
                                if (w > 0 && h > 0) {
                                    detachDirectSurfaceSync(null)
                                    if (state.disposed.get() || !surface.isValid) return
                                    state.directSurfaceBlocked.set(false)
                                    state.activeDirectSurface = surface
                                    state.activeSurface = surface
                                    latestAvailable(trackKey, surface, w, h)
                                }
                            }

                            override fun surfaceChanged(
                                holder: SurfaceHolder,
                                format: Int,
                                width: Int,
                                height: Int
                            ) {
                                if (state.disposed.get() || width <= 0 || height <= 0) return
                                val surface = holder.surface
                                if (surface == null || !surface.isValid) return
                                if (state.activeDirectSurface !== surface) {
                                    detachDirectSurfaceSync(null)
                                    if (state.disposed.get() || !surface.isValid) return
                                    state.directSurfaceBlocked.set(false)
                                    state.activeDirectSurface = surface
                                    state.activeSurface = surface
                                    latestAvailable(trackKey, surface, width, height)
                                } else if (!state.directSurfaceBlocked.get()) {
                                    latestResized(trackKey, width, height)
                                }
                            }

                            override fun surfaceDestroyed(holder: SurfaceHolder) {
                                state.directSurfaceBlocked.set(true)
                                detachDirectSurfaceSync(holder.surface)
                            }
                        })
                    }
                }
            )
        } else {

        DisposableEffect(trackKey, isZOrderMediaOverlay, cameraPreviewGeometry != null) {
            if (cameraPreviewGeometry == null) {
                onDispose { }
            } else {
                val dm = appContext.getSystemService(Context.DISPLAY_SERVICE) as? DisplayManager
                val mainHandler = Handler(Looper.getMainLooper())
                val listener = object : DisplayManager.DisplayListener {
                    override fun onDisplayAdded(displayId: Int) = Unit
                    override fun onDisplayRemoved(displayId: Int) = Unit
                    override fun onDisplayChanged(displayId: Int) {
                        if (displayId != Display.DEFAULT_DISPLAY) return
                        val view = state.activeTextureView ?: return
                        val geom = latestGeometry ?: return
                        if (view.width > 0 && view.height > 0) {
                            applyCameraGeometryTransform(
                                view = view,
                                viewWidth = view.width,
                                viewHeight = view.height,
                                geometry = geom,
                                mirrorHorizontal = latestMirror
                            )
                        }
                    }
                }
                val registered = runCatching {
                    dm?.registerDisplayListener(listener, mainHandler)
                    dm != null
                }.getOrDefault(false)
                onDispose {
                    if (registered) {
                        runCatching { dm?.unregisterDisplayListener(listener) }
                    }
                }
            }
        }

        AndroidView(
            modifier = modifier,
            factory = { context ->
                TextureView(context).apply {
                    isOpaque = false
                    state.activeTextureView = this
                    var firstFrameNotified = false
                    surfaceTextureListener = object : TextureView.SurfaceTextureListener {
                        override fun onSurfaceTextureAvailable(
                            surfaceTexture: SurfaceTexture,
                            width: Int,
                            height: Int
                        ) {
                            firstFrameNotified = false
                            detachActiveSurface()
                            state.activeTextureView = this@apply
                            val geom = latestGeometry
                            if (geom != null) {
                                if (geom.bufferWidth > 0 && geom.bufferHeight > 0) {
                                    surfaceTexture.setDefaultBufferSize(geom.bufferWidth, geom.bufferHeight)
                                }
                                applyCameraGeometryTransform(
                                    view = this@apply,
                                    viewWidth = width,
                                    viewHeight = height,
                                    geometry = geom,
                                    mirrorHorizontal = latestMirror
                                )
                            } else {
                                if (width > 0 && height > 0) {
                                    surfaceTexture.setDefaultBufferSize(width, height)
                                }
                                applyCameraAspectFitTransform(
                                    view = this@apply,
                                    viewWidth = width,
                                    viewHeight = height,
                                    sourceAspectRatio = latestAspect,
                                    mirrorHorizontal = latestMirror
                                )
                            }
                            val surface = Surface(surfaceTexture)
                            val lease = SurfaceLease(
                                releaseSurface = { surface.release() },
                                releaseTexture = { surfaceTexture.release() }
                            )
                            state.activeSurface = surface
                            state.activeLease = lease
                            state.textureLeases[surfaceTexture] = surface to lease
                            latestAvailable(trackKey, surface, width, height)
                        }

                        override fun onSurfaceTextureSizeChanged(
                            surfaceTexture: SurfaceTexture,
                            width: Int,
                            height: Int
                        ) {
                            val geom = latestGeometry
                            if (geom != null) {
                                if (geom.bufferWidth > 0 && geom.bufferHeight > 0) {
                                    surfaceTexture.setDefaultBufferSize(geom.bufferWidth, geom.bufferHeight)
                                }
                                applyCameraGeometryTransform(
                                    view = this@apply,
                                    viewWidth = width,
                                    viewHeight = height,
                                    geometry = geom,
                                    mirrorHorizontal = latestMirror
                                )
                            } else {
                                if (width > 0 && height > 0) {
                                    surfaceTexture.setDefaultBufferSize(width, height)
                                }
                                applyCameraAspectFitTransform(
                                    view = this@apply,
                                    viewWidth = width,
                                    viewHeight = height,
                                    sourceAspectRatio = latestAspect,
                                    mirrorHorizontal = latestMirror
                                )
                            }
                            latestResized(trackKey, width, height)
                        }

                        override fun onSurfaceTextureDestroyed(surfaceTexture: SurfaceTexture): Boolean {
                            if (state.activeTextureView === this@apply) {
                                state.activeTextureView = null
                            }
                            val entry = state.textureLeases.remove(surfaceTexture) ?: return true
                            val surface = entry.first
                            val lease = entry.second
                            if (state.activeLease === lease) {
                                state.activeSurface = null
                                state.activeLease = null
                            }
                            return lease.onSurfaceTextureDestroyed { done ->
                                latestDestroyed(trackKey, surface, done)
                            }
                        }

                        override fun onSurfaceTextureUpdated(surfaceTexture: SurfaceTexture) {
                            if (!firstFrameNotified) {
                                firstFrameNotified = true
                                latestFirstFrame(trackKey)
                            }
                        }
                    }
                }
            },
            update = { view ->
                state.activeTextureView = view
                val geom = cameraPreviewGeometry
                if (geom != null) {
                    if (geom.bufferWidth > 0 && geom.bufferHeight > 0) {
                        view.surfaceTexture?.setDefaultBufferSize(geom.bufferWidth, geom.bufferHeight)
                    }
                    applyCameraGeometryTransform(
                        view = view,
                        viewWidth = view.width,
                        viewHeight = view.height,
                        geometry = geom,
                        mirrorHorizontal = mirrorHorizontal
                    )
                    state.hadCameraGeometry = true
                } else {
                    if (state.hadCameraGeometry && view.width > 0 && view.height > 0) {
                        view.surfaceTexture?.setDefaultBufferSize(view.width, view.height)
                    }
                    state.hadCameraGeometry = false
                    applyCameraAspectFitTransform(
                        view = view,
                        viewWidth = view.width,
                        viewHeight = view.height,
                        sourceAspectRatio = cameraPreviewAspectRatio,
                        mirrorHorizontal = mirrorHorizontal
                    )
                }
            }
        )
        }
    }
}

private fun applyCameraGeometryTransform(
    view: TextureView,
    viewWidth: Int,
    viewHeight: Int,
    geometry: CameraPreviewGeometry,
    mirrorHorizontal: Boolean
) {
    if (viewWidth <= 0 || viewHeight <= 0) return
    val displayRot = CameraPreviewTransformMath.resolveDisplayRotationDegrees(view.context, view)
    val matrix = CameraPreviewTransformMath.computeTransformMatrix(
        viewWidth = viewWidth,
        viewHeight = viewHeight,
        geometry = geometry,
        displayRotationDeg = displayRot,
        mirrorHorizontal = mirrorHorizontal
    )
    view.setTransform(matrix)
}

private fun applyCameraAspectFitTransform(
    view: TextureView,
    viewWidth: Int,
    viewHeight: Int,
    sourceAspectRatio: Float?,
    mirrorHorizontal: Boolean
) {
    if (viewWidth <= 0 || viewHeight <= 0) return
    val vw = viewWidth.toFloat()
    val vh = viewHeight.toFloat()
    var baseSx = 1f
    var sy = 1f
    if (sourceAspectRatio != null && sourceAspectRatio > 0f) {
        val viewAspect = vw / vh
        if (sourceAspectRatio > viewAspect) {
            sy = viewAspect / sourceAspectRatio
        } else if (sourceAspectRatio < viewAspect) {
            baseSx = sourceAspectRatio / viewAspect
        }
    }
    val finalSx = if (mirrorHorizontal) -baseSx else baseSx
    if (finalSx == 1f && sy == 1f) {
        view.setTransform(Matrix())
        return
    }
    val matrix = Matrix()
    matrix.setScale(finalSx, sy, vw / 2f, vh / 2f)
    view.setTransform(matrix)
}
