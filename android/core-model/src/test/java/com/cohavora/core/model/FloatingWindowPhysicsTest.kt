// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class FloatingWindowPhysicsTest {

    @Test
    fun clampRespectsDynamicSafeInsetsAndMargin() {
        val insets = StageSafeInsets(topPx = 120f, bottomPx = 160f, leftPx = 20f, rightPx = 20f)
        val (clampedX, clampedY) = FloatingWindowPhysics.clampPosition(
            x = 0f,
            y = 10f,
            cardW = 100f,
            cardH = 140f,
            stageW = 1080f,
            stageH = 1920f,
            safeInsets = insets,
            marginPx = 12f
        )
        assertEquals(32f, clampedX, 0.01f)
        assertEquals(132f, clampedY, 0.01f)

        val (clampedMaxX, clampedMaxY) = FloatingWindowPhysics.clampPosition(
            x = 2000f,
            y = 3000f,
            cardW = 100f,
            cardH = 140f,
            stageW = 1080f,
            stageH = 1920f,
            safeInsets = insets,
            marginPx = 12f
        )
        assertEquals(1080f - 20f - 100f - 12f, clampedMaxX, 0.01f)
        assertEquals(1920f - 160f - 140f - 12f, clampedMaxY, 0.01f)
    }

    @Test
    fun resolveDockSideSupportsFlingAndMidline() {
        // Still on the left half of the screen, but flung rapidly right -> snap to right side
        assertTrue(
            FloatingWindowPhysics.resolveDockSide(
                x = 120f,
                cardW = 100f,
                stageW = 1080f,
                velocityX = 650f,
                currentDockRight = false
            )
        )
        // Still on the right half of the screen, but flung rapidly left -> snap to left side
        assertFalse(
            FloatingWindowPhysics.resolveDockSide(
                x = 800f,
                cardW = 100f,
                stageW = 1080f,
                velocityX = -650f,
                currentDockRight = true
            )
        )
        // Slow drag decides dock side by whether center crosses the midline
        assertTrue(
            FloatingWindowPhysics.resolveDockSide(
                x = 520f,
                cardW = 100f,
                stageW = 1080f,
                velocityX = 20f,
                currentDockRight = false
            )
        )
    }

    @Test
    fun edgeDragOver35PercentTriggersCollapseAndRotationReprojectsWithinBounds() {
        val insets = StageSafeInsets(topPx = 80f, bottomPx = 120f, leftPx = 0f, rightPx = 0f)
        // Dragged 40% (>35%) past left edge -> collapse
        assertTrue(
            FloatingWindowPhysics.shouldCollapseOnRelease(
                rawX = -40f,
                cardW = 100f,
                stageW = 1080f,
                safeInsets = insets
            )
        )
        // Dragged only 20% (<=35%) past left edge -> do not collapse, rebound and dock
        assertFalse(
            FloatingWindowPhysics.shouldCollapseOnRelease(
                rawX = -20f,
                cardW = 100f,
                stageW = 1080f,
                safeInsets = insets
            )
        )

        // Bottom-right dock in portrait (yRatio = 1.0f) stays flush inside the bottom-right safe area after rotating to landscape (2400x1080)
        val state = FloatingDockState(collapsed = false, dockRight = true, yRatio = 1f)
        val (lx, ly) = FloatingWindowPhysics.projectFromDockState(
            state = state,
            cardW = 136f,
            cardH = 80f,
            stageW = 2400f,
            stageH = 1080f,
            safeInsets = StageSafeInsets(topPx = 60f, bottomPx = 90f, leftPx = 40f, rightPx = 40f),
            marginPx = 12f
        )
        assertEquals(2400f - 40f - 136f - 12f, lx, 0.01f)
        assertEquals(1080f - 90f - 80f - 12f, ly, 0.01f)
    }
}
