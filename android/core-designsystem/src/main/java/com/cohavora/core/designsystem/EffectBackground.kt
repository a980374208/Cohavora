// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.designsystem

import com.cohavora.core.model.VisualEffectMode
import android.animation.ValueAnimator
import android.content.Context
import android.graphics.SurfaceTexture
import android.os.Build
import android.view.Surface
import android.view.TextureView
import android.view.View
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Modifier
import androidx.compose.ui.MotionDurationScale
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.boundsInWindow
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.platform.LocalInspectionMode
import androidx.compose.ui.viewinterop.AndroidView

// Explicit values match the native Scene and State enums.
enum class EffectScene(val code: Int) { Login(0), Home(1), Hero(2), Assistant(3), Minutes(4), Panel(5) }
enum class EffectState(val code: Int) { Idle(0), Processing(1), Completed(2), Failed(3), Suspended(4) }

private object EffectBridge {
    init { System.loadLibrary("cohavora_kernel_jni") }
    external fun attach(surface: Surface, scene: Int): Int
    external fun configure(id: Int, state: Int, background: Int, accent: Int, density: Float, effect: Int)
    external fun touch(id: Int, x: Float, y: Float, active: Boolean)
    external fun detach(id: Int)
}

private class EffectTexture(context: Context, val scene: EffectScene) :
    TextureView(context), TextureView.SurfaceTextureListener {
    private var id = 0
    private var backgroundColor = 0
    private var accentColor = 0
    private var effect = VisualEffectMode.Nebula
    private var mode = EffectState.Idle
    private var onScreen = false

    init {
        isOpaque = false
        alpha = 0f
        importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
        surfaceTextureListener = this
    }

    fun applyStyle(background: Int, accent: Int, state: EffectState, style: VisualEffectMode) {
        if (backgroundColor == background && accentColor == accent && mode == state && effect == style) return
        effect = style
        backgroundColor = background
        accentColor = accent
        mode = state
        refresh()
    }

    fun visible(value: Boolean) {
        if (value == onScreen) return
        onScreen = value
        refresh()
    }

    fun point(x: Float, y: Float, pressed: Boolean) {
        if (id != 0) EffectBridge.touch(id, x, y, pressed)
    }

    private fun refresh() {
        if (id == 0) return
        val current = if (onScreen && isShown && windowVisibility == VISIBLE) mode else EffectState.Suspended
        EffectBridge.configure(id, current.code, backgroundColor, accentColor, resources.displayMetrics.density, effect.code)
    }

    override fun onVisibilityAggregated(isVisible: Boolean) {
        super.onVisibilityAggregated(isVisible)
        if (isVisible) refresh() else if (id != 0) {
            EffectBridge.configure(id, EffectState.Suspended.code, backgroundColor, accentColor, 1f, effect.code)
        }
    }

    override fun onSurfaceTextureAvailable(texture: SurfaceTexture, width: Int, height: Int) {
        releaseEffect()
        val window = Surface(texture)
        try {
            id = EffectBridge.attach(window, scene.code)
        } finally {
            window.release()
        }
        refresh()
    }

    override fun onSurfaceTextureSizeChanged(texture: SurfaceTexture, width: Int, height: Int) = refresh()
    override fun onSurfaceTextureUpdated(texture: SurfaceTexture) {
        if (id != 0 && alpha == 0f) alpha = 1f
    }

    fun releaseEffect() {
        if (id != 0) EffectBridge.detach(id)
        id = 0
        alpha = 0f
    }

    override fun onSurfaceTextureDestroyed(texture: SurfaceTexture): Boolean {
        releaseEffect()
        return true
    }
}

@Composable
fun EffectBox(
    scene: EffectScene,
    modifier: Modifier = Modifier,
    state: EffectState = EffectState.Idle,
    renderBackground: Boolean = true,
    content: @Composable BoxScope.() -> Unit
) {
    val p = CohavoraThemeTokens.palette
    // Observe the window's existing scale, including changes while this page is open.
    val motionScale = rememberCoroutineScope().coroutineContext[MotionDurationScale]
    val reduced = motionScale?.let { it.scaleFactor <= 0f } ?: rememberReduceMotionEnabled()
    val effect = LocalVisualEffectMode.current
    val enabled = effect != VisualEffectMode.Simple && renderBackground && !LocalInspectionMode.current && !reduced &&
        (Build.VERSION.SDK_INT < 26 || ValueAnimator.areAnimatorsEnabled())
    val host = remember(scene) { arrayOfNulls<EffectTexture>(1) }
    val input = if (!enabled || state == EffectState.Suspended || scene == EffectScene.Assistant || scene == EffectScene.Minutes) Modifier
    else Modifier.pointerInput(scene) {
        try {
            awaitPointerEventScope {
                while (true) {
                    val change = awaitPointerEvent(PointerEventPass.Final).changes.firstOrNull() ?: continue
                    host[0]?.point(
                        change.position.x / size.width.coerceAtLeast(1),
                        change.position.y / size.height.coerceAtLeast(1),
                        change.pressed && !change.isConsumed
                    )
                }
            }
        } finally {
            host[0]?.point(0f, 0f, false)
        }
    }
    Box(modifier.then(input)) {
        if (enabled) {
            AndroidView(
                factory = { context -> EffectTexture(context, scene).also { host[0] = it } },
                modifier = Modifier.matchParentSize().onGloballyPositioned {
                    host[0]?.visible(!it.boundsInWindow().isEmpty)
                },
                onRelease = {
                    it.releaseEffect()
                    if (host[0] === it) host[0] = null
                },
                update = { it.applyStyle((if (scene == EffectScene.Home || scene == EffectScene.Login) p.bg else p.surface).toArgb(), p.accent.toArgb(), state, effect) }
            )
        }
        content()
    }
}
