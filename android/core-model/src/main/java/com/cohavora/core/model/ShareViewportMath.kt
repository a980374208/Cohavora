// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import kotlin.math.max

data class ShareViewportTransform(
    val scale: Float = 1f,
    val panX: Float = 0f,
    val panY: Float = 0f
)

data class ContentFitRect(
    val left: Float,
    val top: Float,
    val width: Float,
    val height: Float
)

/**
 * Screen-share viewport math and gesture arbitration utilities:
 * - Fit/Contain aspect-preserving content rectangle calculation;
 * - Two-finger centroid-anchored zoom and active-content-bounded pan clamping (prevents dragging black bars into the center of the viewport);
 * - Edge handoff arbitration between zoom/pan and HorizontalPager horizontal page swiping;
 * - Forward and inverse canvas coordinate mapping for annotations and remote control.
 */
object ShareViewportMath {
    const val MIN_SCALE = 1.0f
    const val MAX_SCALE = 4.0f
    const val OVERSHOOT_MIN_SCALE = 0.85f
    const val OVERSHOOT_MAX_SCALE = 4.5f
    const val DOUBLE_TAP_SCALE = 2.5f
    const val SCALE_EPSILON = 0.01f

    fun computeFitRect(
        stageWidth: Float,
        stageHeight: Float,
        contentAspectRatio: Float?
    ): ContentFitRect {
        if (stageWidth <= 0f || stageHeight <= 0f) {
            return ContentFitRect(0f, 0f, 0f, 0f)
        }
        val aspect = contentAspectRatio?.takeIf { it > 0f && it.isFinite() }
            ?: return ContentFitRect(0f, 0f, stageWidth, stageHeight)

        val stageAspect = stageWidth / stageHeight
        return if (aspect >= stageAspect) {
            val w = stageWidth
            val h = w / aspect
            val top = (stageHeight - h) * 0.5f
            ContentFitRect(left = 0f, top = top, width = w, height = h)
        } else {
            val h = stageHeight
            val w = h * aspect
            val left = (stageWidth - w) * 0.5f
            ContentFitRect(left = left, top = 0f, width = w, height = h)
        }
    }

    fun maxPanOffsets(
        stageWidth: Float,
        stageHeight: Float,
        contentAspectRatio: Float?,
        scale: Float
    ): Pair<Float, Float> {
        if (stageWidth <= 0f || stageHeight <= 0f || scale <= 1f) {
            return 0f to 0f
        }
        val fit = computeFitRect(stageWidth, stageHeight, contentAspectRatio)
        val maxPanX = max(0f, (fit.width * scale - stageWidth) * 0.5f)
        val maxPanY = max(0f, (fit.height * scale - stageHeight) * 0.5f)
        return maxPanX to maxPanY
    }

    fun clampTransform(
        transform: ShareViewportTransform,
        stageWidth: Float,
        stageHeight: Float,
        contentAspectRatio: Float?,
        minScale: Float = MIN_SCALE,
        maxScale: Float = MAX_SCALE
    ): ShareViewportTransform {
        val clampedScale = transform.scale.coerceIn(minScale, maxScale)
        if (clampedScale <= 1f) {
            return ShareViewportTransform(scale = clampedScale, panX = 0f, panY = 0f)
        }
        val (maxX, maxY) = maxPanOffsets(stageWidth, stageHeight, contentAspectRatio, clampedScale)
        return ShareViewportTransform(
            scale = clampedScale,
            panX = transform.panX.coerceIn(-maxX, maxX),
            panY = transform.panY.coerceIn(-maxY, maxY)
        )
    }

    fun applyZoomAndPan(
        current: ShareViewportTransform,
        stageWidth: Float,
        stageHeight: Float,
        contentAspectRatio: Float?,
        centroidX: Float,
        centroidY: Float,
        zoomFactor: Float,
        panDeltaX: Float,
        panDeltaY: Float,
        allowOvershoot: Boolean = false
    ): ShareViewportTransform {
        val safeCurScale = current.scale.takeIf { it > 0.01f } ?: 1f
        val minBound = if (allowOvershoot) OVERSHOOT_MIN_SCALE else MIN_SCALE
        val maxBound = if (allowOvershoot) OVERSHOOT_MAX_SCALE else MAX_SCALE
        val nextScale = (safeCurScale * zoomFactor).coerceIn(minBound, maxBound)
        val ratio = nextScale / safeCurScale
        val cx = stageWidth * 0.5f
        val cy = stageHeight * 0.5f

        val rawPanX = current.panX * ratio + (centroidX - cx) * (1f - ratio) + panDeltaX
        val rawPanY = current.panY * ratio + (centroidY - cy) * (1f - ratio) + panDeltaY

        if (nextScale <= 1f) {
            // Allow slight centroid-following pan when overshooting zoom-out so spring settles back on release; non-overshoot <= 1f resets directly to zero
            return if (allowOvershoot && nextScale < 1f) {
                ShareViewportTransform(
                    scale = nextScale,
                    panX = rawPanX.coerceIn(-stageWidth * 0.25f, stageWidth * 0.25f),
                    panY = rawPanY.coerceIn(-stageHeight * 0.25f, stageHeight * 0.25f)
                )
            } else {
                ShareViewportTransform(scale = nextScale, panX = 0f, panY = 0f)
            }
        }
        val (maxX, maxY) = maxPanOffsets(stageWidth, stageHeight, contentAspectRatio, nextScale)
        return ShareViewportTransform(
            scale = nextScale,
            panX = rawPanX.coerceIn(-maxX, maxX),
            panY = rawPanY.coerceIn(-maxY, maxY)
        )
    }

    fun doubleTapTarget(
        current: ShareViewportTransform,
        stageWidth: Float,
        stageHeight: Float,
        contentAspectRatio: Float?,
        tapX: Float,
        tapY: Float
    ): ShareViewportTransform {
        if (current.scale > 1.05f) {
            return ShareViewportTransform(scale = 1f, panX = 0f, panY = 0f)
        }
        val safeCur = current.scale.takeIf { it > 0.01f } ?: 1f
        return applyZoomAndPan(
            current = current,
            stageWidth = stageWidth,
            stageHeight = stageHeight,
            contentAspectRatio = contentAspectRatio,
            centroidX = tapX,
            centroidY = tapY,
            zoomFactor = DOUBLE_TAP_SCALE / safeCur,
            panDeltaX = 0f,
            panDeltaY = 0f,
            allowOvershoot = false
        )
    }

    fun stagePointToNormalizedContent(
        pointX: Float,
        pointY: Float,
        stageWidth: Float,
        stageHeight: Float,
        contentAspectRatio: Float?,
        transform: ShareViewportTransform
    ): Pair<Float, Float>? {
        if (stageWidth <= 0f || stageHeight <= 0f) return null
        val fit = computeFitRect(stageWidth, stageHeight, contentAspectRatio)
        if (fit.width <= 0f || fit.height <= 0f) return null
        val scale = transform.scale.takeIf { it > 0.01f } ?: 1f
        val cx = stageWidth * 0.5f
        val cy = stageHeight * 0.5f
        val unscaledX = (pointX - cx - transform.panX) / scale + cx
        val unscaledY = (pointY - cy - transform.panY) / scale + cy
        val nx = ((unscaledX - fit.left) / fit.width).coerceIn(0f, 1f)
        val ny = ((unscaledY - fit.top) / fit.height).coerceIn(0f, 1f)
        return nx to ny
    }

    fun normalizedContentToStagePoint(
        nx: Float,
        ny: Float,
        stageWidth: Float,
        stageHeight: Float,
        contentAspectRatio: Float?,
        transform: ShareViewportTransform
    ): Pair<Float, Float> {
        val fit = computeFitRect(stageWidth, stageHeight, contentAspectRatio)
        val unscaledX = fit.left + nx * fit.width
        val unscaledY = fit.top + ny * fit.height
        val cx = stageWidth * 0.5f
        val cy = stageHeight * 0.5f
        val stageX = (unscaledX - cx) * transform.scale + cx + transform.panX
        val stageY = (unscaledY - cy) * transform.scale + cy + transform.panY
        return stageX to stageY
    }

    /**
     * Determines whether a single-finger horizontal drag should be handed off to the outer HorizontalPager:
     * - Not zoomed in (<= 1.01x): always allow paging;
     * - Canvas already panned internally during this gesture: lock inside the canvas to avoid accidental page flips while inspecting edges;
     * - Zoomed in and already flush at the left edge at drag start while pulling right (initialDragDx > 0), or flush at the right edge while pulling left (initialDragDx < 0): hand off to pager.
     */
    fun shouldReleaseHorizontalDragToPager(
        scale: Float,
        panX: Float,
        maxPanX: Float,
        initialDragDx: Float,
        gestureAlreadyPannedCanvas: Boolean,
        edgeEpsilonPx: Float = 1.5f
    ): Boolean {
        if (scale <= 1f + SCALE_EPSILON) return true
        if (gestureAlreadyPannedCanvas) return false
        if (maxPanX <= edgeEpsilonPx) return true
        val atLeftEdge = panX >= maxPanX - edgeEpsilonPx
        val atRightEdge = panX <= -maxPanX + edgeEpsilonPx
        return (atLeftEdge && initialDragDx > 0f) || (atRightEdge && initialDragDx < 0f)
    }
}
