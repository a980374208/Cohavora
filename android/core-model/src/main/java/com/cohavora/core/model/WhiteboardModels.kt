// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

enum class WhiteboardTool {
    Pen,
    Highlighter,
    Line,
    Rectangle,
    Ellipse,
    Arrow,
    Text,
    Eraser,
    Laser,
    Pan;

    val labelRef: AppStringRef
        get() = when (this) {
            Pen -> S.model_wb_tool_pen
            Highlighter -> S.model_wb_tool_highlighter
            Line -> S.model_wb_tool_line
            Rectangle -> S.model_wb_tool_rectangle
            Ellipse -> S.model_wb_tool_ellipse
            Arrow -> S.model_wb_tool_arrow
            Text -> S.model_wb_tool_text
            Eraser -> S.model_wb_tool_eraser
            Laser -> S.model_wb_tool_laser
            Pan -> S.model_wb_tool_pan
        }

    val label: String
        get() = AppStrings.get(labelRef)
}

enum class AnnotationTool {
    Pen,
    Highlighter,
    Line,
    Rectangle,
    Ellipse,
    Arrow,
    Text,
    Eraser,
    Laser;

    val labelRef: AppStringRef
        get() = when (this) {
            Pen -> S.model_wb_tool_pen
            Highlighter -> S.model_wb_tool_highlighter
            Line -> S.model_wb_tool_line
            Rectangle -> S.model_wb_tool_rectangle
            Ellipse -> S.model_wb_tool_ellipse
            Arrow -> S.model_wb_tool_arrow
            Text -> S.model_wb_tool_text
            Eraser -> S.model_wb_tool_eraser
            Laser -> S.model_wb_tool_laser
        }

    val label: String
        get() = AppStrings.get(labelRef)
}

data class NormalizedPoint(
    val x: Float,
    val y: Float
)

data class WhiteboardStrokeUi(
    val id: String,
    val tool: WhiteboardTool,
    val colorArgb: Long,
    val strokeWidthDp: Float,
    val points: List<NormalizedPoint> = emptyList(),
    val start: NormalizedPoint? = null,
    val end: NormalizedPoint? = null,
    val text: String? = null
)

data class WhiteboardPageProjection(
    val pageId: String,
    val pageEpoch: Long,
    val width: Double,
    val height: Double,
    val strokes: List<WhiteboardStrokeUi>
)

// Page identity includes read-only views. Returning to a page must
// never revive a gesture or accept a late export from its previous visit.
class WhiteboardPageTarget

data class WhiteboardProjectionState(
    val connectedToKernel: Boolean = false,
    val stateLabel: String = AppStrings.get(S.model_wb_local_board),
    val documentId: String = "",
    val activePageId: String = "page-1",
    val activePageEpoch: Long = 1L,
    val interactionEpoch: Long = 1L,
    val canEdit: Boolean = true,
    val canAdmin: Boolean = true,
    val isLocked: Boolean = false,
    val writersOpen: Boolean = true,
    val isFrozen: Boolean = false,
    val sequence: Long = 0L,
    val authorityIdentity: String = "",
    val pages: List<WhiteboardPageProjection> = emptyList(),
    val lastRejectedCommandId: String? = null,
    val pageTarget: WhiteboardPageTarget? = null
) {
    val editTarget: WhiteboardPageTarget?
        get() = if (canEdit && !isFrozen) pageTarget else null

    fun isSamePage(current: WhiteboardProjectionState): Boolean =
        this === current || (pageTarget != null && pageTarget === current.pageTarget)
}

enum class AnnotationSyncAction(val wire: String) {
    Add("add"),
    Undo("undo"),
    Clear("clear"),
    Laser("laser");

    companion object {
        fun fromWire(value: String?): AnnotationSyncAction? =
            entries.firstOrNull { it.wire == value?.trim()?.lowercase() }
    }
}

data class AnnotationSyncMessage(
    val action: AnnotationSyncAction,
    val senderIdentity: String = "",
    val stroke: WhiteboardStrokeUi? = null,
    val laserPoint: NormalizedPoint? = null,
    val shareOwner: String = "",
    val shareTrackSid: String = "",
    val revision: Long = 0,
    val inVideo: Boolean = false
)

data class ScreenShareSessionState(
    val active: Boolean = false,
    val starting: Boolean = false,
    val paused: Boolean = false,
    val shareSystemAudio: Boolean = true,
    val systemAudioSupported: Boolean = true,
    val pausedBySystemCall: Boolean = false,
    val qualityMode: ShareQualityMode = ShareQualityMode.Smooth,
    val encoderName: String = "SurfaceVideoCodec H.264",
    val pipelineModeLabel: String = AppStrings.get(S.model_share_pipeline_idle),
    val width: Int = 0,
    val height: Int = 0,
    val targetFps: Int = 30,
    val encodedFrames: Long = 0L,
    val uplinkFrames: Long = 0L,
    val estimatedBitrateKbps: Int = 0,
    val elapsedSeconds: Long = 0L,
    val statusMessage: String? = null,
    val capturedContentVisible: Boolean = true,
    val statusBarCropActive: Boolean = false,
)
