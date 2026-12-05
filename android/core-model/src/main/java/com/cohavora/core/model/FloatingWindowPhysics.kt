// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

/**
 * Common physics and geometry constraint calculations for in-meeting and cross-app floating windows:
 * - Dynamic safe-area clamping;
 * - Velocity + midline magnetic edge-docking decision;
 * - Edge-collapse decision when dragged > 35% past screen edge;
 * - Stable re-projection by (dockRight, yRatio) on rotation or screen size changes.
 */
object FloatingWindowPhysics {

    fun clampPosition(
        x: Float,
        y: Float,
        cardW: Float,
        cardH: Float,
        stageW: Float,
        stageH: Float,
        safeInsets: StageSafeInsets,
        marginPx: Float,
        collapsed: Boolean = false
    ): Pair<Float, Float> {
        if (stageW <= 0f || stageH <= 0f) return x to y
        val edgeGap = if (collapsed) 0f else marginPx
        val minX = safeInsets.leftPx + edgeGap
        val maxX = (stageW - safeInsets.rightPx - cardW - edgeGap).coerceAtLeast(minX)
        val minY = safeInsets.topPx + marginPx
        val maxY = (stageH - safeInsets.bottomPx - cardH - marginPx).coerceAtLeast(minY)
        return x.coerceIn(minX, maxX) to y.coerceIn(minY, maxY)
    }

    fun resolveDockSide(
        x: Float,
        cardW: Float,
        stageW: Float,
        velocityX: Float,
        currentDockRight: Boolean,
        flingThresholdPxPerSec: Float = 500f
    ): Boolean {
        if (velocityX >= flingThresholdPxPerSec) return true
        if (velocityX <= -flingThresholdPxPerSec) return false
        if (stageW <= 0f) return currentDockRight
        return (x + cardW * 0.5f) > stageW * 0.5f
    }

    fun shouldCollapseOnRelease(
        rawX: Float,
        cardW: Float,
        stageW: Float,
        safeInsets: StageSafeInsets = StageSafeInsets(),
        thresholdFraction: Float = 0.35f
    ): Boolean {
        if (cardW <= 0f || stageW <= 0f) return false
        val thresholdPx = cardW * thresholdFraction
        val overflowLeft = safeInsets.leftPx - rawX
        val overflowRight = (rawX + cardW) - (stageW - safeInsets.rightPx)
        return overflowLeft > thresholdPx || overflowRight > thresholdPx
    }

    fun computeYRatio(
        y: Float,
        cardH: Float,
        stageH: Float,
        safeInsets: StageSafeInsets,
        marginPx: Float
    ): Float {
        if (stageH <= 0f) return 0f
        val minY = safeInsets.topPx + marginPx
        val maxY = (stageH - safeInsets.bottomPx - cardH - marginPx).coerceAtLeast(minY)
        val span = maxY - minY
        if (span <= 1f) return 0f
        return ((y - minY) / span).coerceIn(0f, 1f)
    }

    fun projectFromDockState(
        state: FloatingDockState,
        cardW: Float,
        cardH: Float,
        stageW: Float,
        stageH: Float,
        safeInsets: StageSafeInsets,
        marginPx: Float
    ): Pair<Float, Float> {
        if (stageW <= 0f || stageH <= 0f) return marginPx to marginPx
        val edgeGap = if (state.collapsed) 0f else marginPx
        val minX = safeInsets.leftPx + edgeGap
        val maxX = (stageW - safeInsets.rightPx - cardW - edgeGap).coerceAtLeast(minX)
        val targetX = if (state.dockRight) maxX else minX

        val minY = safeInsets.topPx + marginPx
        val maxY = (stageH - safeInsets.bottomPx - cardH - marginPx).coerceAtLeast(minY)
        val targetY = minY + (maxY - minY) * state.yRatio.coerceIn(0f, 1f)
        return targetX to targetY
    }
}
