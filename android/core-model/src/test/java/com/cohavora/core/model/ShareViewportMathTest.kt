// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test

class ShareViewportMathTest {

    @Test
    fun fitRectCenters16By9ContentInPortraitAndLandscapeStages() {
        // Watching 16:9 share stream in portrait 1080x1920 -> full width 1080, height 607.5, vertically centered with black bars
        val portraitFit = ShareViewportMath.computeFitRect(1080f, 1920f, 16f / 9f)
        assertEquals(0f, portraitFit.left, 0.01f)
        assertEquals(1080f, portraitFit.width, 0.01f)
        assertEquals(607.5f, portraitFit.height, 0.05f)
        assertEquals((1920f - 607.5f) / 2f, portraitFit.top, 0.05f)

        // Watching 16:9 share stream in landscape 2400x1080 -> full height 1080, width 1920, horizontally centered with black bars
        val landscapeFit = ShareViewportMath.computeFitRect(2400f, 1080f, 16f / 9f)
        assertEquals(0f, landscapeFit.top, 0.01f)
        assertEquals(1080f, landscapeFit.height, 0.01f)
        assertEquals(1920f, landscapeFit.width, 0.05f)
        assertEquals(240f, landscapeFit.left, 0.05f)
    }

    @Test
    fun contentAreaPanClampPreventsDraggingBlackBarsInPortrait() {
        // Watching 16:9 (height 607.5) in portrait 1080x1920 zoomed 1.5x -> content height 911.25 < 1920, so maxPanY must be 0
        val (maxX15, maxY15) = ShareViewportMath.maxPanOffsets(1080f, 1920f, 16f / 9f, 1.5f)
        assertEquals((1080f * 1.5f - 1080f) / 2f, maxX15, 0.05f)
        assertEquals(0f, maxY15, 0.01f)

        // Zoomed 4.0x -> content height 2430 > 1920, allowing moderate vertical pan (2430 - 1920)/2 = 255
        val (maxX4, maxY4) = ShareViewportMath.maxPanOffsets(1080f, 1920f, 16f / 9f, 4.0f)
        assertEquals(1620f, maxX4, 0.1f)
        assertEquals(255f, maxY4, 0.1f)
    }

    @Test
    fun centroidAnchorZoomKeepsPivotPointFixedAndInverseTransformIsAccurate() {
        val stageW = 1000f
        val stageH = 2000f
        val aspect = 16f / 9f
        // Pick a point inside the content area toward the bottom-right of the stage as the anchor
        val pivotX = 720f
        val pivotY = 1040f

        val beforeNorm = ShareViewportMath.stagePointToNormalizedContent(
            pointX = pivotX,
            pointY = pivotY,
            stageWidth = stageW,
            stageHeight = stageH,
            contentAspectRatio = aspect,
            transform = ShareViewportTransform(1f, 0f, 0f)
        )
        assertNotNull(beforeNorm)

        // Zoom to 2.5x around (pivotX, pivotY)
        val zoomed = ShareViewportMath.applyZoomAndPan(
            current = ShareViewportTransform(1f, 0f, 0f),
            stageWidth = stageW,
            stageHeight = stageH,
            contentAspectRatio = aspect,
            centroidX = pivotX,
            centroidY = pivotY,
            zoomFactor = 2.5f,
            panDeltaX = 0f,
            panDeltaY = 0f,
            allowOvershoot = false
        )
        assertEquals(2.5f, zoomed.scale, 0.001f)

        // Map back from normalized coordinates to verify pixel alignment (here Fit height after zoom is still smaller than stage so panY=0 recalculates Y, while X remains strictly faithful)
        val stageMappedBack = ShareViewportMath.normalizedContentToStagePoint(
            nx = beforeNorm!!.first,
            ny = beforeNorm.second,
            stageWidth = stageW,
            stageHeight = stageH,
            contentAspectRatio = aspect,
            transform = zoomed
        )
        val roundTrip = ShareViewportMath.stagePointToNormalizedContent(
            pointX = stageMappedBack.first,
            pointY = stageMappedBack.second,
            stageWidth = stageW,
            stageHeight = stageH,
            contentAspectRatio = aspect,
            transform = zoomed
        )!!
        assertEquals(beforeNorm.first, roundTrip.first, 1e-4f)
        assertEquals(beforeNorm.second, roundTrip.second, 1e-4f)

        // When both anchor and content area have enough margin for panning (any interior point at 4.0x), the anchor keeps its screen position
        val t4 = ShareViewportMath.applyZoomAndPan(
            current = ShareViewportTransform(3.0f, 0f, 0f),
            stageWidth = 1000f,
            stageHeight = 1000f,
            contentAspectRatio = 1f,
            centroidX = 560f,
            centroidY = 540f,
            zoomFactor = 4.0f / 3.0f,
            panDeltaX = 0f,
            panDeltaY = 0f,
            allowOvershoot = false
        )
        val normBefore = ShareViewportMath.stagePointToNormalizedContent(
            560f, 540f, 1000f, 1000f, 1f, ShareViewportTransform(3.0f, 0f, 0f)
        )!!
        val normAfter = ShareViewportMath.stagePointToNormalizedContent(
            560f, 540f, 1000f, 1000f, 1f, t4
        )!!
        assertEquals(normBefore.first, normAfter.first, 1e-4f)
        assertEquals(normBefore.second, normAfter.second, 1e-4f)
    }

    @Test
    fun doubleTapTogglesZoomAndResetsCleanly() {
        val zoomed = ShareViewportMath.doubleTapTarget(
            current = ShareViewportTransform(1f, 0f, 0f),
            stageWidth = 1080f,
            stageHeight = 1920f,
            contentAspectRatio = 16f / 9f,
            tapX = 800f,
            tapY = 960f
        )
        assertEquals(ShareViewportMath.DOUBLE_TAP_SCALE, zoomed.scale, 0.001f)
        assertTrue(zoomed.panX < 0f) // Tapped right side: canvas shifts left to reveal right-side detail

        val reset = ShareViewportMath.doubleTapTarget(
            current = zoomed,
            stageWidth = 1080f,
            stageHeight = 1920f,
            contentAspectRatio = 16f / 9f,
            tapX = 540f,
            tapY = 960f
        )
        assertEquals(ShareViewportTransform(1f, 0f, 0f), reset)
    }

    @Test
    fun horizontalDragHandoffToPagerCoversAllFiveBoundaryCases() {
        // 1. Unzoomed at 1x -> release to Pager
        assertTrue(
            ShareViewportMath.shouldReleaseHorizontalDragToPager(
                scale = 1.0f,
                panX = 0f,
                maxPanX = 0f,
                initialDragDx = -20f,
                gestureAlreadyPannedCanvas = false
            )
        )
        // 2. Zoomed and in the middle of canvas -> intercept pan, do not turn page
        assertFalse(
            ShareViewportMath.shouldReleaseHorizontalDragToPager(
                scale = 2.0f,
                panX = 100f,
                maxPanX = 500f,
                initialDragDx = 25f,
                gestureAlreadyPannedCanvas = false
            )
        )
        // 3. Reached left boundary after panning internally within the same gesture -> lock canvas, avoid sudden page jump
        assertFalse(
            ShareViewportMath.shouldReleaseHorizontalDragToPager(
                scale = 2.0f,
                panX = 500f,
                maxPanX = 500f,
                initialDragDx = 25f,
                gestureAlreadyPannedCanvas = true
            )
        )
        // 4. Already flush at left boundary at drag start and swiping right (to view previous page) -> hand off to Pager
        assertTrue(
            ShareViewportMath.shouldReleaseHorizontalDragToPager(
                scale = 2.0f,
                panX = 500f,
                maxPanX = 500f,
                initialDragDx = 25f,
                gestureAlreadyPannedCanvas = false
            )
        )
        // 5. Already flush at left boundary at drag start but swiping left (pulling back inside canvas) -> intercept pan, do not hand off
        assertFalse(
            ShareViewportMath.shouldReleaseHorizontalDragToPager(
                scale = 2.0f,
                panX = 500f,
                maxPanX = 500f,
                initialDragDx = -25f,
                gestureAlreadyPannedCanvas = false
            )
        )
    }
}
