// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.annotation

import android.view.WindowManager
import com.cohavora.core.media.AnnotationSyncBus
import com.cohavora.core.model.NormalizedPoint
import com.cohavora.core.model.WhiteboardStrokeUi
import com.cohavora.core.model.WhiteboardTool
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class OverlayAnnotationGuardTest {

    @Test
    fun stopGuardCatchesNullIntentActionStopAndIncompleteViews() {
        assertTrue(OverlayAnnotationService.shouldStopOnStartCommand(null, hasIntent = false, canvasAdded = true, controlAdded = true))
        assertTrue(OverlayAnnotationService.shouldStopOnStartCommand(OverlayAnnotationService.ACTION_STOP, hasIntent = true, canvasAdded = true, controlAdded = true))
        assertTrue(OverlayAnnotationService.shouldStopOnStartCommand("OTHER", hasIntent = true, canvasAdded = false, controlAdded = true))
        assertTrue(OverlayAnnotationService.shouldStopOnStartCommand("OTHER", hasIntent = true, canvasAdded = true, controlAdded = false))
        assertFalse(OverlayAnnotationService.shouldStopOnStartCommand(null, hasIntent = true, canvasAdded = true, controlAdded = true))
    }

    @Test
    fun canvasFlagsAlwaysStayNonTouchableWhenPassthroughOrControlMissing() {
        val base = WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or
            WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
        val touchablePass = OverlayAnnotationService.resolveCanvasWindowFlags(passthrough = true, controlAdded = true)
        assertEquals(base or WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE, touchablePass)

        val missingControl = OverlayAnnotationService.resolveCanvasWindowFlags(passthrough = false, controlAdded = false)
        assertEquals(base or WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE, missingControl)

        val interactive = OverlayAnnotationService.resolveCanvasWindowFlags(passthrough = false, controlAdded = true)
        assertEquals(base, interactive)
    }

    @Test
    fun syncBusResetsOverlayRunningAndPassthroughOnMeetingExit() {
        AnnotationSyncBus.setOverlayRunning(true)
        AnnotationSyncBus.setOverlayPassthrough(false)
        AnnotationSyncBus.addLocalStroke(
            WhiteboardStrokeUi(
                id = "s1",
                tool = WhiteboardTool.Pen,
                colorArgb = 0xFFE11D48,
                strokeWidthDp = 3f,
                points = listOf(NormalizedPoint(0.1f, 0.2f), NormalizedPoint(0.3f, 0.4f))
            ),
            fromCaptureOverlay = true
        )
        assertTrue(AnnotationSyncBus.overlayRunning.value)
        assertFalse(AnnotationSyncBus.overlayPassthrough.value)
        assertEquals(1, AnnotationSyncBus.strokes.value.size)

        AnnotationSyncBus.resetToDefaultForMeeting(clearStrokes = true)
        assertTrue(AnnotationSyncBus.overlayPassthrough.value)
        assertTrue(AnnotationSyncBus.strokes.value.isEmpty())
        assertTrue(AnnotationSyncBus.captureStrokes.value.isEmpty())

        AnnotationSyncBus.setOverlayRunning(false)
        assertFalse(AnnotationSyncBus.overlayRunning.value)
    }
}
