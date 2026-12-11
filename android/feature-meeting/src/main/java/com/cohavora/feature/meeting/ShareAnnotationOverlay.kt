// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.meeting

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.Undo
import androidx.compose.material.icons.rounded.Brush
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.CropSquare
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.Edit
import androidx.compose.material.icons.rounded.NorthEast
import androidx.compose.material.icons.rounded.OpenWith
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.TextMeasurer
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.CohavoraTestTags
import com.cohavora.core.designsystem.drawVectorStroke
import com.cohavora.core.designsystem.tr
import com.cohavora.core.media.AnnotationSyncBus
import com.cohavora.core.model.AppStringRef
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.NormalizedPoint
import com.cohavora.core.model.ShareViewportMath
import com.cohavora.core.model.ShareViewportTransform
import com.cohavora.core.model.WhiteboardStrokeUi
import com.cohavora.core.model.WhiteboardTool
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.min
import kotlin.math.sin

val SHARE_ANNOTATION_PALETTE = listOf(0xFFE11D48, 0xFF38BDF8, 0xFF22C55E, 0xFFFBBF24)

private val SHARE_ANNOTATION_TOOL_SPECS: List<Pair<WhiteboardTool, AppStringRef>> = listOf(
    WhiteboardTool.Pen to S.meeting_anno_tool_pen,
    WhiteboardTool.Highlighter to S.meeting_anno_tool_highlighter,
    WhiteboardTool.Arrow to S.meeting_anno_tool_arrow,
    WhiteboardTool.Rectangle to S.meeting_anno_tool_rectangle,
    WhiteboardTool.Laser to S.meeting_anno_tool_laser
)

val SHARE_ANNOTATION_TOOLS: List<Pair<WhiteboardTool, String>>
    get() = SHARE_ANNOTATION_TOOL_SPECS.map { (tool, ref) -> tool to AppStrings.get(ref) }

/**
 * Embedded vector annotation rendering layer inside the share canvas:
 * Maps normalized coordinates through ShareViewportMath.normalizedContentToStagePoint to the current zoom/pan state,
 * keeping vector strokes crisp while staying pixel-aligned with the underlying shared video frame.
 */
@Composable
fun ShareAnnotationCanvas(
    strokes: List<WhiteboardStrokeUi>,
    draftStroke: WhiteboardStrokeUi?,
    laserPoint: NormalizedPoint?,
    contentAspectRatio: Float?,
    transform: ShareViewportTransform,
    stageSize: IntSize = IntSize.Zero,
    draftPointsOverride: List<NormalizedPoint>? = null,
    draftRevision: Int = 0,
    modifier: Modifier = Modifier
) {
    val textMeasurer = rememberTextMeasurer()
    val vectorOnlyShare by AnnotationSyncBus.vectorOnlyShare.collectAsState()
    Canvas(modifier = modifier.fillMaxSize()) {
        if (vectorOnlyShare || AnnotationSyncBus.vectorOnlyShare.value) return@Canvas
        val w = stageSize.width.toFloat().takeIf { it > 0f } ?: size.width
        val h = stageSize.height.toFloat().takeIf { it > 0f } ?: size.height
        if (w <= 0f || h <= 0f) return@Canvas

        val toStage = { pt: NormalizedPoint ->
            val (sx, sy) = ShareViewportMath.normalizedContentToStagePoint(
                nx = pt.x,
                ny = pt.y,
                stageWidth = w,
                stageHeight = h,
                contentAspectRatio = contentAspectRatio,
                transform = transform
            )
            Offset(sx, sy)
        }

        strokes.forEach { drawVectorStroke(it, textMeasurer = textMeasurer, pointMapper = toStage) }
        val activeDraftRev = draftRevision
        draftStroke?.let { d ->
            val isFreehand = d.tool == WhiteboardTool.Pen ||
                d.tool == WhiteboardTool.Highlighter ||
                d.tool == WhiteboardTool.Laser
            if (activeDraftRev >= 0) {
                drawVectorStroke(
                    stroke = d,
                    textMeasurer = textMeasurer,
                    pointsOverride = if (isFreehand) draftPointsOverride else null,
                    pointMapper = toStage
                )
            }
        }
        laserPoint?.let { pt ->
            val center = toStage(pt)
            drawCircle(Color(0x55EF4444), radius = 16.dp.toPx(), center = center)
            drawCircle(Color(0xFFEF4444), radius = 6.dp.toPx(), center = center)
        }
    }
}

@Composable
fun ShareAnnotationToolbar(
    activeTool: WhiteboardTool,
    activeColor: Long,
    onSelectTool: (WhiteboardTool) -> Unit,
    onSelectColor: (Long) -> Unit,
    onUndo: () -> Unit,
    onClear: () -> Unit,
    onExit: () -> Unit,
    modifier: Modifier = Modifier
) {
    Surface(
        modifier = modifier.testTag(CohavoraTestTags.MEETING_SHARE_ANNOTATION_BAR),
        shape = RoundedCornerShape(999.dp),
        color = Color(0xEB111721),
        border = BorderStroke(1.dp, Color(0x2EFFFFFF)),
        shadowElevation = 10.dp
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 10.dp, vertical = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(5.dp)
        ) {
            SHARE_ANNOTATION_TOOL_SPECS.forEach { (tool, labelRef) ->
                val selected = activeTool == tool
                Box(
                    modifier = Modifier
                        .size(30.dp)
                        .clip(CircleShape)
                        .background(if (selected) Color(0xFF2563EB) else Color(0x1AFFFFFF))
                        .clickable { onSelectTool(tool) },
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = shareAnnoIcon(tool),
                        contentDescription = tr(labelRef),
                        tint = Color.White,
                        modifier = Modifier.size(16.dp)
                    )
                }
            }

            Box(
                modifier = Modifier
                    .padding(horizontal = 2.dp)
                    .size(width = 1.dp, height = 18.dp)
                    .background(Color(0x2EFFFFFF))
            )

            SHARE_ANNOTATION_PALETTE.forEach { hex ->
                val selected = activeColor == hex
                Box(
                    modifier = Modifier
                        .size(18.dp)
                        .clip(CircleShape)
                        .background(Color(hex))
                        .border(if (selected) 2.dp else 1.dp, Color.White, CircleShape)
                        .clickable { onSelectColor(hex) }
                )
            }

            IconButton(onClick = onUndo, modifier = Modifier.size(28.dp)) {
                Icon(Icons.AutoMirrored.Rounded.Undo, contentDescription = tr(S.meeting_anno_undo_desc), tint = Color.White, modifier = Modifier.size(16.dp))
            }
            IconButton(onClick = onClear, modifier = Modifier.size(28.dp)) {
                Icon(Icons.Rounded.Delete, contentDescription = tr(S.meeting_anno_clear_desc), tint = Color(0xFFFF6B78), modifier = Modifier.size(16.dp))
            }
            Box(
                modifier = Modifier
                    .clip(RoundedCornerShape(999.dp))
                    .background(Color(0xFFDC2626))
                    .clickable(onClick = onExit)
                    .padding(horizontal = 9.dp, vertical = 4.dp),
                contentAlignment = Alignment.Center
            ) {
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(3.dp)) {
                    Icon(Icons.Rounded.Close, contentDescription = tr(S.meeting_anno_exit_desc), tint = Color.White, modifier = Modifier.size(13.dp))
                    Text(tr(S.meeting_anno_exit), color = Color.White, fontSize = 11.sp, fontWeight = FontWeight.Bold)
                }
            }
        }
    }
}

private fun shareAnnoIcon(tool: WhiteboardTool): ImageVector = when (tool) {
    WhiteboardTool.Pen -> Icons.Rounded.Edit
    WhiteboardTool.Highlighter -> Icons.Rounded.Brush
    WhiteboardTool.Arrow -> Icons.Rounded.NorthEast
    WhiteboardTool.Rectangle -> Icons.Rounded.CropSquare
    WhiteboardTool.Laser -> Icons.Rounded.OpenWith
    else -> Icons.Rounded.Edit
}
