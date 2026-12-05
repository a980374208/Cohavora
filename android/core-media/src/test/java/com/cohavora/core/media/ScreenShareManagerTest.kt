// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.ShareQualityMode
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class ScreenShareManagerTest {

    @Test
    fun computeAlignedCaptureSizeUpgradesResolutionAcrossSmoothAndClarity() {
        val (smoothW, smoothH) = ScreenShareManager.computeAlignedCaptureSize(1080, 2400, ShareQualityMode.Smooth)
        assertEquals(864, smoothW)
        assertEquals(1920, smoothH)

        val (clarityW, clarityH) = ScreenShareManager.computeAlignedCaptureSize(1080, 2400, ShareQualityMode.Clarity)
        assertEquals(1072, clarityW)
        assertEquals(2400, clarityH)

        val (hiSmoothW, hiSmoothH) = ScreenShareManager.computeAlignedCaptureSize(1260, 2800, ShareQualityMode.Smooth)
        assertEquals(864, hiSmoothW)
        assertEquals(1920, hiSmoothH)

        val (hiClarityW, hiClarityH) = ScreenShareManager.computeAlignedCaptureSize(1260, 2800, ShareQualityMode.Clarity)
        assertEquals(1152, hiClarityW)
        assertEquals(2560, hiClarityH)
    }

    @Test
    fun computeAlignedCaptureSizeRespectsLandscapeAlignmentAndFloorBounds() {
        val (landSmoothW, landSmoothH) = ScreenShareManager.computeAlignedCaptureSize(2400, 1080, ShareQualityMode.Smooth)
        assertEquals(1920, landSmoothW)
        assertEquals(864, landSmoothH)

        val (landClarityW, landClarityH) = ScreenShareManager.computeAlignedCaptureSize(1920, 1080, ShareQualityMode.Clarity)
        assertEquals(1920, landClarityW)
        assertEquals(1072, landClarityH)

        val (minW, minH) = ScreenShareManager.computeAlignedCaptureSize(200, 200, ShareQualityMode.Smooth)
        assertEquals(320, minW)
        assertEquals(320, minH)

        listOf(
            landSmoothW to landSmoothH,
            landClarityW to landClarityH,
            minW to minH
        ).forEach { (w, h) ->
            assertTrue(w % 16 == 0)
            assertTrue(h % 16 == 0)
            assertTrue(w >= 320 && h >= 320)
        }
    }

    @Test
    fun narrowAppWindowsKeepTheirAspectRatioWithinTheQualityLimit() {
        assertEquals(320 to 1280,
            ScreenShareManager.computeAlignedCaptureSize(200, 800, ShareQualityMode.Smooth))
        assertEquals(1280 to 320,
            ScreenShareManager.computeAlignedCaptureSize(800, 200, ShareQualityMode.Smooth))
        assertEquals(144 to 1920,
            ScreenShareManager.computeAlignedCaptureSize(240, 3200, ShareQualityMode.Smooth))
    }
}
