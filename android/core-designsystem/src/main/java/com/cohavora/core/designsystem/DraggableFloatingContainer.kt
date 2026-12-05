// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.designsystem

import android.os.SystemClock
import androidx.compose.animation.core.animateIntOffsetAsState
import androidx.compose.animation.core.spring
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.offset
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.input.pointer.util.VelocityTracker
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import com.cohavora.core.model.FloatingDockState
import com.cohavora.core.model.FloatingWindowPhysics
import com.cohavora.core.model.StageSafeInsets
import kotlin.math.roundToInt

/**
 * Generic draggable floating container:
 * - Tracks the finger with zero latency during drag, and snaps elastically to the left/right safe edge on release based on centerline + horizontal velocity;
 * - Automatically collapses into an edge-docked pill when dragged > 35% past the screen edge, and smoothly repositions to avoid changing safe insets (top bar / bottom bar / subtitles);
 * - Supports stable re-projection across foreground/background switches and rotation via FloatingDockState (collapsed, dockRight, yRatio).
 */
@Composable
fun DraggableFloatingContainer(
    dockState: FloatingDockState,
    stageSize: IntSize,
    safeInsets: StageSafeInsets,
    marginDp: Dp = 10.dp,
    allowEdgeCollapseByDrag: Boolean = true,
    onDockStateChanged: (FloatingDockState) -> Unit,
    modifier: Modifier = Modifier,
    expandedContent: @Composable BoxScope.() -> Unit,
    collapsedContent: @Composable BoxScope.() -> Unit
) {
    val density = LocalDensity.current
    val marginPx = with(density) { marginDp.toPx() }

    val latestDockState by rememberUpdatedState(dockState)
    val latestStageSize by rememberUpdatedState(stageSize)
    val latestSafeInsets by rememberUpdatedState(safeInsets)
    val latestOnDockStateChanged by rememberUpdatedState(onDockStateChanged)

    var cardSize by remember { mutableStateOf(IntSize.Zero) }
    var dragging by remember { mutableStateOf(false) }
    var rawOffsetX by remember { mutableFloatStateOf(marginPx) }
    var rawOffsetY by remember { mutableFloatStateOf(marginPx) }
    var initialized by remember { mutableStateOf(false) }

    LaunchedEffect(stageSize, cardSize, safeInsets, dockState, dragging) {
        if (!dragging && stageSize.width > 0 && stageSize.height > 0 && cardSize.width > 0 && cardSize.height > 0) {
            val (tx, ty) = FloatingWindowPhysics.projectFromDockState(
                state = dockState,
                cardW = cardSize.width.toFloat(),
                cardH = cardSize.height.toFloat(),
                stageW = stageSize.width.toFloat(),
                stageH = stageSize.height.toFloat(),
                safeInsets = safeInsets,
                marginPx = marginPx
            )
            rawOffsetX = tx
            rawOffsetY = ty
            initialized = true
        }
    }

    val animatedOffset by animateIntOffsetAsState(
        targetValue = IntOffset(rawOffsetX.roundToInt(), rawOffsetY.roundToInt()),
        animationSpec = spring(stiffness = 600f, dampingRatio = 0.85f),
        label = "floatingDockOffset"
    )

    Box(
        modifier = modifier
            .alpha(if (initialized) 1f else 0f)
            .offset {
                if (dragging) IntOffset(rawOffsetX.roundToInt(), rawOffsetY.roundToInt())
                else animatedOffset
            }
            .onSizeChanged { cardSize = it }
            .pointerInput(allowEdgeCollapseByDrag, marginPx) {
                val velocityTracker = VelocityTracker()
                detectDragGestures(
                    onDragStart = {
                        dragging = true
                        velocityTracker.resetTracking()
                        velocityTracker.addPosition(SystemClock.uptimeMillis(), Offset(rawOffsetX, rawOffsetY))
                    },
                    onDragEnd = {
                        dragging = false
                        val st = latestStageSize
                        val cs = cardSize
                        val si = latestSafeInsets
                        val cur = latestDockState
                        if (st.width > 0 && st.height > 0 && cs.width > 0 && cs.height > 0) {
                            val vx = runCatching { velocityTracker.calculateVelocity().x }.getOrDefault(0f)
                            val collapsedByDrag = allowEdgeCollapseByDrag && !cur.collapsed &&
                                FloatingWindowPhysics.shouldCollapseOnRelease(
                                    rawX = rawOffsetX,
                                    cardW = cs.width.toFloat(),
                                    stageW = st.width.toFloat(),
                                    safeInsets = si
                                )
                            val nextDockRight = if (collapsedByDrag) {
                                (rawOffsetX + cs.width * 0.5f) > st.width * 0.5f
                            } else {
                                FloatingWindowPhysics.resolveDockSide(
                                    x = rawOffsetX,
                                    cardW = cs.width.toFloat(),
                                    stageW = st.width.toFloat(),
                                    velocityX = vx,
                                    currentDockRight = cur.dockRight
                                )
                            }
                            val nextYRatio = FloatingWindowPhysics.computeYRatio(
                                y = rawOffsetY,
                                cardH = cs.height.toFloat(),
                                stageH = st.height.toFloat(),
                                safeInsets = si,
                                marginPx = marginPx
                            )
                            latestOnDockStateChanged(
                                cur.copy(
                                    collapsed = if (collapsedByDrag) true else cur.collapsed,
                                    dockRight = nextDockRight,
                                    yRatio = nextYRatio
                                )
                            )
                        }
                    },
                    onDragCancel = { dragging = false },
                    onDrag = { change, dragAmount ->
                        change.consume()
                        val st = latestStageSize
                        val cs = cardSize
                        val si = latestSafeInsets
                        if (st.width > 0 && st.height > 0 && cs.width > 0 && cs.height > 0) {
                            val minX = if (allowEdgeCollapseByDrag && !latestDockState.collapsed) {
                                si.leftPx - cs.width * 0.45f
                            } else {
                                si.leftPx
                            }
                            val maxX = if (allowEdgeCollapseByDrag && !latestDockState.collapsed) {
                                st.width.toFloat() - si.rightPx - cs.width * 0.55f
                            } else {
                                (st.width.toFloat() - si.rightPx - cs.width).coerceAtLeast(minX)
                            }
                            val minY = si.topPx + marginPx
                            val maxY = (st.height.toFloat() - si.bottomPx - cs.height - marginPx).coerceAtLeast(minY)
                            rawOffsetX = (rawOffsetX + dragAmount.x).coerceIn(minX, maxX)
                            rawOffsetY = (rawOffsetY + dragAmount.y).coerceIn(minY, maxY)
                            velocityTracker.addPosition(change.uptimeMillis, Offset(rawOffsetX, rawOffsetY))
                        }
                    }
                )
            }
    ) {
        if (dockState.collapsed) {
            collapsedContent()
        } else {
            expandedContent()
        }
    }
}
