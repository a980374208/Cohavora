// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.designsystem

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.Spring
import androidx.compose.animation.core.spring
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.calculateCentroid
import androidx.compose.foundation.gestures.calculatePan
import androidx.compose.foundation.gestures.calculateZoom
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.input.pointer.positionChanged
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.model.ContentFitRect
import com.cohavora.core.model.ShareViewportMath
import com.cohavora.core.model.ShareViewportTransform
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlin.math.abs
import kotlin.math.roundToInt

enum class ShareInteractionMode {
    Viewing,
    Annotating,
    RemoteControl
}

/**
 * Zoomable, pannable screen-share viewport container with HorizontalPager edge handoff arbitration:
 * - Supports two-finger centroid-anchored pinch zoom (overshoot range [0.85x, 4.5x] during gesture, spring-back to [1.0x, 4.0x] on release);
 * - Computes pan bounds from the active video content dimensions to avoid dragging top/bottom or left/right letterbox bars into screen center;
 * - Automatically passes events through to the outer HorizontalPager when unzoomed (1x) or when dragging outward from an edge;
 * - Applies the inverse transform to screen touches in annotation / remote-control mode to stay pixel-aligned with the video frame.
 */
@Composable
fun ZoomableShareViewportContainer(
    contentAspectRatio: Float?,
    interactionMode: ShareInteractionMode,
    resetKey: Any? = null,
    badgeTopPaddingDp: Int = 52,
    onSingleTap: () -> Unit = {},
    onRemoteTap: (nx: Float, ny: Float) -> Unit = { _, _ -> },
    onRemoteRightClick: (nx: Float, ny: Float) -> Unit = { _, _ -> },
    onRemoteScroll: (nx: Float, ny: Float, delta: Int) -> Unit = { _, _, _ -> },
    onAnnotateDown: (nx: Float, ny: Float) -> Unit = { _, _ -> },
    onAnnotateMove: (nx: Float, ny: Float) -> Unit = { _, _ -> },
    onAnnotateUp: () -> Unit = {},
    onAnnotateCancel: () -> Unit = {},
    onTransformStateChanged: (ShareViewportTransform) -> Unit = {},
    modifier: Modifier = Modifier,
    videoContent: @Composable BoxScope.() -> Unit,
    transformedOverlay: @Composable BoxScope.(fitRect: ContentFitRect, transform: ShareViewportTransform) -> Unit = { _, _ -> }
) {
    val scope = rememberCoroutineScope()
    var stageSize by remember { mutableStateOf(IntSize.Zero) }
    var transform by remember { mutableStateOf(ShareViewportTransform()) }
    var badgeVisible by remember { mutableStateOf(false) }
    var gestureBump by remember { mutableIntStateOf(0) }
    var animJob by remember { mutableStateOf<Job?>(null) }

    val latestAspect by rememberUpdatedState(contentAspectRatio)
    val latestMode by rememberUpdatedState(interactionMode)
    val latestStageSize by rememberUpdatedState(stageSize)
    val latestOnSingleTap by rememberUpdatedState(onSingleTap)
    val latestRemoteTap by rememberUpdatedState(onRemoteTap)
    val latestRemoteRightClick by rememberUpdatedState(onRemoteRightClick)
    val latestRemoteScroll by rememberUpdatedState(onRemoteScroll)
    val latestAnnotateDown by rememberUpdatedState(onAnnotateDown)
    val latestAnnotateMove by rememberUpdatedState(onAnnotateMove)
    val latestAnnotateUp by rememberUpdatedState(onAnnotateUp)
    val latestAnnotateCancel by rememberUpdatedState(onAnnotateCancel)
    val latestOnTransformChanged by rememberUpdatedState(onTransformStateChanged)

    fun setTransform(next: ShareViewportTransform, showBadge: Boolean = true) {
        transform = next
        latestOnTransformChanged(next)
        if (showBadge && next.scale > 1.02f) {
            badgeVisible = true
            gestureBump += 1
        } else if (next.scale <= 1.02f) {
            badgeVisible = false
        }
    }

    fun animateToTransform(target: ShareViewportTransform) {
        animJob?.cancel()
        val start = transform
        val keepBadge = target.scale > 1.02f
        animJob = scope.launch {
            val progress = Animatable(0f)
            val spec = spring<Float>(stiffness = Spring.StiffnessMediumLow, dampingRatio = 0.85f)
            progress.animateTo(1f, spec) {
                val t = value
                setTransform(
                    ShareViewportTransform(
                        scale = start.scale + (target.scale - start.scale) * t,
                        panX = start.panX + (target.panX - start.panX) * t,
                        panY = start.panY + (target.panY - start.panY) * t
                    ),
                    showBadge = keepBadge
                )
            }
        }
    }

    LaunchedEffect(resetKey) {
        animJob?.cancel()
        setTransform(ShareViewportTransform(1f, 0f, 0f), showBadge = false)
    }

    LaunchedEffect(stageSize, contentAspectRatio) {
        if (stageSize.width > 0 && stageSize.height > 0 && transform.scale > 1f) {
            val clamped = ShareViewportMath.clampTransform(
                transform = transform,
                stageWidth = stageSize.width.toFloat(),
                stageHeight = stageSize.height.toFloat(),
                contentAspectRatio = contentAspectRatio
            )
            if (clamped != transform) {
                setTransform(clamped, showBadge = false)
            }
        }
    }

    LaunchedEffect(gestureBump, transform.scale) {
        if (transform.scale > 1.02f) {
            badgeVisible = true
            delay(1800L)
            badgeVisible = false
        } else {
            badgeVisible = false
        }
    }

    var pendingSingleTapJob by remember { mutableStateOf<Job?>(null) }
    var lastTapTimeMs by remember { mutableLongStateOf(0L) }
    var lastTapPos by remember { mutableStateOf(Offset.Zero) }

    val fitRect = remember(stageSize, contentAspectRatio) {
        ShareViewportMath.computeFitRect(
            stageWidth = stageSize.width.toFloat(),
            stageHeight = stageSize.height.toFloat(),
            contentAspectRatio = contentAspectRatio
        )
    }

    Box(
        modifier = modifier
            .fillMaxSize()
            .testTag(CohavoraTestTags.MEETING_SHARE_VIEWPORT)
            .clipToBounds()
            .onSizeChanged { stageSize = it }
    ) {
        Box(
            modifier = Modifier
                .fillMaxSize()
                .pointerInput(interactionMode) {
                    awaitEachGesture {
                        val firstDown = awaitFirstDown(requireUnconsumed = true)
                        val w = latestStageSize.width.toFloat().coerceAtLeast(1f)
                        val h = latestStageSize.height.toFloat().coerceAtLeast(1f)
                        val aspect = latestAspect
                        val mode = latestMode
                        val downPos = firstDown.position
                        val downTimeMs = System.currentTimeMillis()

                        if (mode == ShareInteractionMode.Viewing &&
                            lastTapTimeMs > 0L &&
                            (downTimeMs - lastTapTimeMs) <= viewConfiguration.doubleTapTimeoutMillis &&
                            (downPos - lastTapPos).getDistance() <= viewConfiguration.touchSlop * 5f
                        ) {
                            pendingSingleTapJob?.cancel()
                        }

                        animJob?.cancel()

                        var sawMultiTouch = false
                        var movedPastSlop = false
                        var gestureAlreadyPannedCanvas = false
                        var handedOffToPager = false
                        var lastSinglePos = downPos
                        var startedStroke = false
                        var longPressFired = false
                        var scrolledVertically = false
                        var accumulatedScrollY = 0f

                        var longPressJob: Job? = null
                        if (mode == ShareInteractionMode.RemoteControl) {
                            firstDown.consume()
                            longPressJob = scope.launch {
                                delay(viewConfiguration.longPressTimeoutMillis)
                                if (!movedPastSlop && !sawMultiTouch) {
                                    longPressFired = true
                                    ShareViewportMath.stagePointToNormalizedContent(
                                        pointX = downPos.x,
                                        pointY = downPos.y,
                                        stageWidth = w,
                                        stageHeight = h,
                                        contentAspectRatio = aspect,
                                        transform = transform
                                    )?.let { (nx, ny) -> latestRemoteRightClick(nx, ny) }
                                }
                            }
                        } else if (mode == ShareInteractionMode.Annotating) {
                            firstDown.consume()
                            ShareViewportMath.stagePointToNormalizedContent(
                                pointX = downPos.x,
                                pointY = downPos.y,
                                stageWidth = w,
                                stageHeight = h,
                                contentAspectRatio = aspect,
                                transform = transform
                            )?.let { (nx, ny) ->
                                startedStroke = true
                                latestAnnotateDown(nx, ny)
                            }
                        }

                        do {
                            val event = awaitPointerEvent(PointerEventPass.Main)
                            val pressedChanges = event.changes.filter { it.pressed }

                            if (pressedChanges.size >= 2) {
                                if (!sawMultiTouch) {
                                    sawMultiTouch = true
                                    pendingSingleTapJob?.cancel()
                                    longPressJob?.cancel()
                                    if (startedStroke) {
                                        startedStroke = false
                                        latestAnnotateCancel()
                                    }
                                }
                                gestureAlreadyPannedCanvas = true
                                val zoomFactor = event.calculateZoom()
                                val pan = event.calculatePan()
                                val centroid = event.calculateCentroid(useCurrent = true)
                                if (centroid != Offset.Unspecified) {
                                    val next = ShareViewportMath.applyZoomAndPan(
                                        current = transform,
                                        stageWidth = w,
                                        stageHeight = h,
                                        contentAspectRatio = aspect,
                                        centroidX = centroid.x,
                                        centroidY = centroid.y,
                                        zoomFactor = zoomFactor,
                                        panDeltaX = pan.x,
                                        panDeltaY = pan.y,
                                        allowOvershoot = true
                                    )
                                    setTransform(next)
                                }
                                event.changes.forEach {
                                    if (it.positionChanged() || it.pressed) it.consume()
                                }
                            } else if (pressedChanges.size == 1 && !sawMultiTouch) {
                                val c = pressedChanges.first()
                                lastSinglePos = c.position
                                val deltaFromDown = c.position - downPos
                                val deltaStep = c.position - c.previousPosition

                                when (mode) {
                                    ShareInteractionMode.Viewing -> {
                                        if (!movedPastSlop && deltaFromDown.getDistance() > viewConfiguration.touchSlop) {
                                            movedPastSlop = true
                                            pendingSingleTapJob?.cancel()
                                            lastTapTimeMs = 0L

                                            val (maxPanX, _) = ShareViewportMath.maxPanOffsets(w, h, aspect, transform.scale)
                                            val mostlyHorizontal = abs(deltaFromDown.x) > abs(deltaFromDown.y)
                                            val releaseToPager = if (transform.scale <= 1f + ShareViewportMath.SCALE_EPSILON) {
                                                true
                                            } else {
                                                mostlyHorizontal && ShareViewportMath.shouldReleaseHorizontalDragToPager(
                                                    scale = transform.scale,
                                                    panX = transform.panX,
                                                    maxPanX = maxPanX,
                                                    initialDragDx = deltaFromDown.x,
                                                    gestureAlreadyPannedCanvas = gestureAlreadyPannedCanvas
                                                )
                                            }

                                            if (releaseToPager) {
                                                handedOffToPager = true
                                            } else {
                                                gestureAlreadyPannedCanvas = true
                                                c.consume()
                                                val next = ShareViewportMath.applyZoomAndPan(
                                                    current = transform,
                                                    stageWidth = w,
                                                    stageHeight = h,
                                                    contentAspectRatio = aspect,
                                                    centroidX = w * 0.5f,
                                                    centroidY = h * 0.5f,
                                                    zoomFactor = 1f,
                                                    panDeltaX = deltaFromDown.x,
                                                    panDeltaY = deltaFromDown.y,
                                                    allowOvershoot = false
                                                )
                                                setTransform(next)
                                            }
                                        } else if (movedPastSlop && !handedOffToPager &&
                                            transform.scale > 1f + ShareViewportMath.SCALE_EPSILON
                                        ) {
                                            gestureAlreadyPannedCanvas = true
                                            c.consume()
                                            val next = ShareViewportMath.applyZoomAndPan(
                                                current = transform,
                                                stageWidth = w,
                                                stageHeight = h,
                                                contentAspectRatio = aspect,
                                                centroidX = w * 0.5f,
                                                centroidY = h * 0.5f,
                                                zoomFactor = 1f,
                                                panDeltaX = deltaStep.x,
                                                panDeltaY = deltaStep.y,
                                                allowOvershoot = false
                                            )
                                            setTransform(next)
                                        }
                                    }

                                    ShareInteractionMode.Annotating -> {
                                        c.consume()
                                        if (deltaFromDown.getDistance() > viewConfiguration.touchSlop) {
                                            movedPastSlop = true
                                        }
                                        if (startedStroke) {
                                            ShareViewportMath.stagePointToNormalizedContent(
                                                pointX = c.position.x,
                                                pointY = c.position.y,
                                                stageWidth = w,
                                                stageHeight = h,
                                                contentAspectRatio = aspect,
                                                transform = transform
                                            )?.let { (nx, ny) -> latestAnnotateMove(nx, ny) }
                                        }
                                    }

                                    ShareInteractionMode.RemoteControl -> {
                                        c.consume()
                                        if (!movedPastSlop && deltaFromDown.getDistance() > viewConfiguration.touchSlop) {
                                            movedPastSlop = true
                                            longPressJob?.cancel()
                                        }
                                        if (movedPastSlop) {
                                            accumulatedScrollY += deltaStep.y
                                            if (abs(accumulatedScrollY) >= 24f) {
                                                scrolledVertically = true
                                                val step = if (accumulatedScrollY > 0f) 120 else -120
                                                accumulatedScrollY = 0f
                                                ShareViewportMath.stagePointToNormalizedContent(
                                                    pointX = c.position.x,
                                                    pointY = c.position.y,
                                                    stageWidth = w,
                                                    stageHeight = h,
                                                    contentAspectRatio = aspect,
                                                    transform = transform
                                                )?.let { (nx, ny) -> latestRemoteScroll(nx, ny, step) }
                                            }
                                        }
                                    }
                                }
                            }
                        } while (event.changes.any { it.pressed })

                        longPressJob?.cancel()

                        if (sawMultiTouch) {
                            val clamped = ShareViewportMath.clampTransform(
                                transform = transform,
                                stageWidth = w,
                                stageHeight = h,
                                contentAspectRatio = aspect
                            )
                            if (clamped != transform) {
                                animateToTransform(clamped)
                            }
                        } else {
                            when (mode) {
                                ShareInteractionMode.Viewing -> {
                                    if (!movedPastSlop && !handedOffToPager) {
                                        val upTimeMs = System.currentTimeMillis()
                                        val isDoubleTap = lastTapTimeMs > 0L &&
                                            (upTimeMs - lastTapTimeMs) <= viewConfiguration.doubleTapTimeoutMillis &&
                                            (downPos - lastTapPos).getDistance() <= viewConfiguration.touchSlop * 5f
                                        if (isDoubleTap) {
                                            lastTapTimeMs = 0L
                                            pendingSingleTapJob?.cancel()
                                            val target = ShareViewportMath.doubleTapTarget(
                                                current = transform,
                                                stageWidth = w,
                                                stageHeight = h,
                                                contentAspectRatio = aspect,
                                                tapX = downPos.x,
                                                tapY = downPos.y
                                            )
                                            animateToTransform(target)
                                        } else {
                                            lastTapTimeMs = upTimeMs
                                            lastTapPos = downPos
                                            pendingSingleTapJob?.cancel()
                                            pendingSingleTapJob = scope.launch {
                                                delay(viewConfiguration.doubleTapTimeoutMillis)
                                                lastTapTimeMs = 0L
                                                latestOnSingleTap()
                                            }
                                        }
                                    }
                                }

                                ShareInteractionMode.Annotating -> {
                                    if (startedStroke) {
                                        startedStroke = false
                                        latestAnnotateUp()
                                    }
                                }

                                ShareInteractionMode.RemoteControl -> {
                                    if (!longPressFired && !scrolledVertically && !movedPastSlop) {
                                        ShareViewportMath.stagePointToNormalizedContent(
                                            pointX = lastSinglePos.x,
                                            pointY = lastSinglePos.y,
                                            stageWidth = w,
                                            stageHeight = h,
                                            contentAspectRatio = aspect,
                                            transform = transform
                                        )?.let { (nx, ny) -> latestRemoteTap(nx, ny) }
                                    }
                                }
                            }
                        }
                    }
                }
        ) {
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .graphicsLayer {
                        scaleX = transform.scale
                        scaleY = transform.scale
                        translationX = transform.panX
                        translationY = transform.panY
                    },
                content = videoContent
            )

            Box(modifier = Modifier.fillMaxSize()) {
                transformedOverlay(fitRect, transform)
            }
        }

        AnimatedVisibility(
            visible = badgeVisible && transform.scale > 1.02f,
            enter = fadeIn(),
            exit = fadeOut(),
            modifier = Modifier
                .align(Alignment.TopCenter)
                .padding(top = badgeTopPaddingDp.dp)
        ) {
            Box(
                modifier = Modifier
                    .clip(RoundedCornerShape(999.dp))
                    .testTag(CohavoraTestTags.MEETING_SHARE_ZOOM_BADGE)
                    .background(Color(0xCC0F172A))
                    .border(1.dp, Color(0x33FFFFFF), RoundedCornerShape(999.dp))
                    .clickable { animateToTransform(ShareViewportTransform(1f, 0f, 0f)) }
                    .padding(horizontal = 11.dp, vertical = 5.dp)
            ) {
                Text(
                    text = tr(S.ds_share_zoom_reset_badge, (transform.scale * 100).roundToInt()),
                    color = Color.White,
                    fontSize = 11.sp,
                    fontWeight = FontWeight.SemiBold
                )
            }
        }
    }
}
