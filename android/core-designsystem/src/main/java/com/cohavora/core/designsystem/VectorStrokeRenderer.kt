// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.designsystem

import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.TextMeasurer
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.NormalizedPoint
import com.cohavora.core.model.WhiteboardStrokeUi
import com.cohavora.core.model.WhiteboardTool
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.sin

/**
 * Shared Compose vector stroke renderer:
 * Unifies geometric rendering across the whiteboard, full-screen annotation, and share-viewport overlay annotation, and supports drawing draft point lists directly via [pointsOverride] without repeatedly copying collections.
 */
fun DrawScope.drawVectorStroke(
    stroke: WhiteboardStrokeUi,
    color: Color = Color(stroke.colorArgb),
    alphaFactor: Float = 1f,
    textMeasurer: TextMeasurer? = null,
    pointsOverride: List<NormalizedPoint>? = null,
    pointMapper: ((NormalizedPoint) -> Offset)? = null,
    strokeScale: Float = 1f,
    highlightMultiplier: Float = 3.2f,
    highlightAlpha: Float = 0.36f,
    laserColor: Color = Color(0xFFEF4444),
    arrowHeadDp: Float = 12f,
    textFontSp: Float = 12.5f,
    defaultText: String = AppStrings.get(S.ds_annotation_default_text),
    lineCap: StrokeCap = StrokeCap.Round
) {
    val mapper = pointMapper ?: { pt: NormalizedPoint ->
        Offset(pt.x * size.width, pt.y * size.height)
    }
    val baseWidthPx = stroke.strokeWidthDp.dp.toPx() * strokeScale
    val baseColor = color.copy(alpha = (color.alpha * alphaFactor).coerceIn(0f, 1f))

    when (stroke.tool) {
        WhiteboardTool.Pen, WhiteboardTool.Highlighter, WhiteboardTool.Laser -> {
            val pts = pointsOverride ?: stroke.points
            if (pts.isEmpty()) return
            val isHighlight = stroke.tool == WhiteboardTool.Highlighter
            val effectiveWidth = baseWidthPx * (if (isHighlight) highlightMultiplier else 1f)
            val strokeColor = when (stroke.tool) {
                WhiteboardTool.Highlighter -> baseColor.copy(alpha = (baseColor.alpha * highlightAlpha).coerceIn(0f, 1f))
                WhiteboardTool.Laser -> laserColor.copy(alpha = alphaFactor.coerceIn(0f, 1f))
                else -> baseColor
            }
            if (pts.size == 1) {
                drawCircle(
                    color = strokeColor,
                    radius = (effectiveWidth * 0.5f).coerceAtLeast(1f),
                    center = mapper(pts[0])
                )
            } else {
                val path = Path().apply {
                    val first = mapper(pts[0])
                    moveTo(first.x, first.y)
                    for (i in 1 until pts.size) {
                        val next = mapper(pts[i])
                        lineTo(next.x, next.y)
                    }
                }
                drawPath(
                    path = path,
                    color = strokeColor,
                    style = Stroke(width = effectiveWidth, cap = StrokeCap.Round, join = StrokeJoin.Round)
                )
            }
        }
        WhiteboardTool.Line -> {
            val st = stroke.start ?: return
            val ed = stroke.end ?: st
            drawLine(
                color = baseColor,
                start = mapper(st),
                end = mapper(ed),
                strokeWidth = baseWidthPx,
                cap = lineCap
            )
        }
        WhiteboardTool.Rectangle -> {
            val st = stroke.start ?: return
            val ed = stroke.end ?: st
            val p0 = mapper(st)
            val p1 = mapper(ed)
            val left = minOf(p0.x, p1.x)
            val top = minOf(p0.y, p1.y)
            val right = maxOf(p0.x, p1.x)
            val bottom = maxOf(p0.y, p1.y)
            drawRect(
                color = baseColor,
                topLeft = Offset(left, top),
                size = Size(right - left, bottom - top),
                style = Stroke(width = baseWidthPx, join = StrokeJoin.Round)
            )
        }
        WhiteboardTool.Ellipse -> {
            val st = stroke.start ?: return
            val ed = stroke.end ?: st
            val p0 = mapper(st)
            val p1 = mapper(ed)
            val left = minOf(p0.x, p1.x)
            val top = minOf(p0.y, p1.y)
            val right = maxOf(p0.x, p1.x)
            val bottom = maxOf(p0.y, p1.y)
            drawOval(
                color = baseColor,
                topLeft = Offset(left, top),
                size = Size(right - left, bottom - top),
                style = Stroke(width = baseWidthPx)
            )
        }
        WhiteboardTool.Arrow -> {
            val st = stroke.start ?: return
            val ed = stroke.end ?: st
            val p0 = mapper(st)
            val p1 = mapper(ed)
            drawLine(
                color = baseColor,
                start = p0,
                end = p1,
                strokeWidth = baseWidthPx,
                cap = StrokeCap.Round
            )
            val angle = atan2((p1.y - p0.y).toDouble(), (p1.x - p0.x).toDouble())
            val headLen = arrowHeadDp.dp.toPx() * strokeScale
            val p2 = Offset(
                (p1.x - headLen * cos(angle - 0.52)).toFloat(),
                (p1.y - headLen * sin(angle - 0.52)).toFloat()
            )
            val p3 = Offset(
                (p1.x - headLen * cos(angle + 0.52)).toFloat(),
                (p1.y - headLen * sin(angle + 0.52)).toFloat()
            )
            drawLine(color = baseColor, start = p1, end = p2, strokeWidth = baseWidthPx, cap = StrokeCap.Round)
            drawLine(color = baseColor, start = p1, end = p3, strokeWidth = baseWidthPx, cap = StrokeCap.Round)
        }
        WhiteboardTool.Text -> {
            val st = stroke.start ?: return
            val txt = stroke.text ?: defaultText
            val tm = textMeasurer ?: return
            val p0 = mapper(st)
            drawText(
                textMeasurer = tm,
                text = txt,
                topLeft = p0,
                style = TextStyle(
                    color = baseColor,
                    fontSize = (textFontSp * strokeScale).sp,
                    fontWeight = FontWeight.Bold
                )
            )
        }
        else -> Unit
    }
}
