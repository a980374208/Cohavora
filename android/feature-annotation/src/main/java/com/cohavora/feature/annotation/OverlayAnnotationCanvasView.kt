// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.annotation

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Path
import android.os.Build
import android.util.Log
import android.view.HapticFeedbackConstants
import android.view.MotionEvent
import android.view.View
import com.cohavora.core.media.AnnotationSyncBus
import com.cohavora.core.model.NormalizedPoint
import com.cohavora.core.model.WhiteboardStrokeUi
import com.cohavora.core.model.WhiteboardTool
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.sin

/**
 * Native transparent vector annotation canvas View (attached to the full-screen SYSTEM_ALERT_WINDOW layer).
 */
class OverlayAnnotationCanvasView(context: Context) : View(context) {

    private val strokePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
        strokeJoin = Paint.Join.ROUND
    }
    private val textPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.FILL
    }
    private val laserPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.FILL
    }
    private val sharedPath = Path()
    private val draftPath = Path()
    private val draftPoints = ArrayList<NormalizedPoint>(64)
    private var draftHasStart = false

    private var strokes: List<WhiteboardStrokeUi> = emptyList()
    private var remoteLaser: NormalizedPoint? = null
    private var localLaser: NormalizedPoint? = null
    private var draftStroke: WhiteboardStrokeUi? = null

    private fun clearDraft() {
        draftStroke = null
        draftPoints.clear()
        draftPath.reset()
        draftHasStart = false
    }

    private fun rebuildDraftPath(w: Int, h: Int) {
        draftPath.reset()
        draftHasStart = false
        if (w <= 0 || h <= 0 || draftPoints.isEmpty()) return
        val wf = w.toFloat()
        val hf = h.toFloat()
        draftPath.moveTo(draftPoints[0].x * wf, draftPoints[0].y * hf)
        for (i in 1 until draftPoints.size) {
            val p = draftPoints[i]
            draftPath.lineTo(p.x * wf, p.y * hf)
        }
        draftHasStart = true
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        if (draftStroke != null) {
            rebuildDraftPath(w, h)
        }
    }

    var activeTool: WhiteboardTool = WhiteboardTool.Pen
    var activeColorArgb: Long = 0xFFE11D48
    var interactive: Boolean = true
        set(value) {
            field = value
            if (!value) {
                clearDraft()
                localLaser = null
            }
            invalidate()
        }

    fun updateScene(nextStrokes: List<WhiteboardStrokeUi>, nextLaser: NormalizedPoint?) {
        strokes = nextStrokes
        remoteLaser = nextLaser
        invalidate()
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (!interactive) return false
        val w = width.coerceAtLeast(1).toFloat()
        val h = height.coerceAtLeast(1).toFloat()
        val nx = (event.x / w).coerceIn(0f, 1f)
        val ny = (event.y / h).coerceIn(0f, 1f)
        val pt = NormalizedPoint(nx, ny)

        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                if (activeTool == WhiteboardTool.Laser) {
                    localLaser = pt
                    AnnotationSyncBus.emitLocalLaser(pt, fromCaptureOverlay = true)
                } else {
                    clearDraft()
                    val freehand = activeTool == WhiteboardTool.Pen || activeTool == WhiteboardTool.Highlighter
                    if (freehand) {
                        draftPoints.add(pt)
                        if (width > 0 && height > 0) {
                            draftPath.moveTo(pt.x * width, pt.y * height)
                            draftHasStart = true
                        }
                    }
                    draftStroke = WhiteboardStrokeUi(
                        id = "ov-${System.currentTimeMillis()}",
                        tool = activeTool,
                        colorArgb = activeColorArgb,
                        strokeWidthDp = 4f,
                        points = emptyList(),
                        start = if (freehand) null else pt,
                        end = if (freehand) null else pt
                    )
                }
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE &&
                    AnnotationSyncBus.vectorOnlyShare.value
                ) {
                    performHapticFeedback(HapticFeedbackConstants.SEGMENT_TICK)
                }
                invalidate()
                return true
            }
            MotionEvent.ACTION_MOVE -> {
                if (activeTool == WhiteboardTool.Laser) {
                    localLaser = pt
                    AnnotationSyncBus.emitLocalLaser(pt, fromCaptureOverlay = true)
                } else {
                    val cur = draftStroke ?: return false
                    if (cur.tool == WhiteboardTool.Pen || cur.tool == WhiteboardTool.Highlighter) {
                        draftPoints.add(pt)
                        if (width > 0 && height > 0) {
                            if (!draftHasStart) {
                                draftPath.moveTo(pt.x * width, pt.y * height)
                                draftHasStart = true
                            } else {
                                draftPath.lineTo(pt.x * width, pt.y * height)
                            }
                        }
                    } else {
                        draftStroke = cur.copy(end = pt)
                    }
                }
                invalidate()
                return true
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                if (activeTool == WhiteboardTool.Laser) {
                    localLaser = null
                    AnnotationSyncBus.emitLocalLaser(null, fromCaptureOverlay = true)
                } else {
                    val cur = draftStroke
                    val isFreehand = cur != null && (cur.tool == WhiteboardTool.Pen || cur.tool == WhiteboardTool.Highlighter)
                    val done = if (cur != null && event.actionMasked == MotionEvent.ACTION_UP) {
                        if (isFreehand) cur.copy(points = draftPoints.toList()) else cur
                    } else {
                        null
                    }
                    clearDraft()
                    if (done != null) {
                        Log.i("CohavoraE2E", "[Overlay] submit stroke id=${done.id} tool=${done.tool}")
                        AnnotationSyncBus.addLocalStroke(done, fromCaptureOverlay = true)
                    }
                }
                invalidate()
                return true
            }
        }
        return super.onTouchEvent(event)
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        if (AnnotationSyncBus.vectorOnlyShare.value) return
        val alphaFactor = if (interactive) 1f else 0.7f
        strokes.forEach { drawStroke(canvas, it, alphaFactor) }
        draftStroke?.let {
            drawStroke(
                canvas = canvas,
                stroke = it,
                alphaFactor = alphaFactor,
                draftFreehandPath = draftPath,
                draftPointCount = draftPoints.size,
                firstDraftPoint = draftPoints.firstOrNull()
            )
        }

        val laser = localLaser ?: remoteLaser
        if (laser != null) {
            val lx = laser.x * width
            val ly = laser.y * height
            laserPaint.color = 0x55FF3B30
            canvas.drawCircle(lx, ly, 28f, laserPaint)
            laserPaint.color = 0xFFFF3B30.toInt()
            canvas.drawCircle(lx, ly, 11f, laserPaint)
        }
    }

    private fun drawStroke(
        canvas: Canvas,
        stroke: WhiteboardStrokeUi,
        alphaFactor: Float,
        draftFreehandPath: Path? = null,
        draftPointCount: Int = 0,
        firstDraftPoint: NormalizedPoint? = null
    ) {
        val w = width.toFloat()
        val h = height.toFloat()
        if (w <= 0f || h <= 0f) return

        val isHighlight = stroke.tool == WhiteboardTool.Highlighter
        val density = resources.displayMetrics.density
        val strokePx = stroke.strokeWidthDp * density * (if (isHighlight) 3.2f else 1f)
        val baseColor = stroke.colorArgb.toInt()
        val alpha = ((if (isHighlight) 0.42f else 1f) * alphaFactor * 255f).toInt().coerceIn(0, 255)
        strokePaint.color = (baseColor and 0x00FFFFFF) or (alpha shl 24)
        strokePaint.strokeWidth = strokePx

        when (stroke.tool) {
            WhiteboardTool.Pen, WhiteboardTool.Highlighter -> {
                if (draftFreehandPath != null) {
                    if (draftPointCount == 0) return
                    if (draftPointCount == 1) {
                        val pt = firstDraftPoint ?: return
                        canvas.drawPoint(pt.x * w, pt.y * h, strokePaint)
                    } else {
                        canvas.drawPath(draftFreehandPath, strokePaint)
                    }
                } else {
                    val pts = stroke.points
                    if (pts.isEmpty()) return
                    if (pts.size == 1) {
                        canvas.drawPoint(pts[0].x * w, pts[0].y * h, strokePaint)
                    } else {
                        sharedPath.reset()
                        sharedPath.moveTo(pts[0].x * w, pts[0].y * h)
                        for (i in 1 until pts.size) {
                            sharedPath.lineTo(pts[i].x * w, pts[i].y * h)
                        }
                        canvas.drawPath(sharedPath, strokePaint)
                    }
                }
            }
            WhiteboardTool.Line -> {
                val st = stroke.start ?: return
                val ed = stroke.end ?: st
                canvas.drawLine(st.x * w, st.y * h, ed.x * w, ed.y * h, strokePaint)
            }
            WhiteboardTool.Rectangle -> {
                val st = stroke.start ?: return
                val ed = stroke.end ?: st
                canvas.drawRect(
                    minOf(st.x, ed.x) * w,
                    minOf(st.y, ed.y) * h,
                    maxOf(st.x, ed.x) * w,
                    maxOf(st.y, ed.y) * h,
                    strokePaint
                )
            }
            WhiteboardTool.Ellipse -> {
                val st = stroke.start ?: return
                val ed = stroke.end ?: st
                canvas.drawOval(
                    minOf(st.x, ed.x) * w,
                    minOf(st.y, ed.y) * h,
                    maxOf(st.x, ed.x) * w,
                    maxOf(st.y, ed.y) * h,
                    strokePaint
                )
            }
            WhiteboardTool.Arrow -> {
                val st = stroke.start ?: return
                val ed = stroke.end ?: st
                val sx = st.x * w
                val sy = st.y * h
                val ex = ed.x * w
                val ey = ed.y * h
                canvas.drawLine(sx, sy, ex, ey, strokePaint)
                val angle = atan2((ey - sy).toDouble(), (ex - sx).toDouble())
                val headLen = 14f * density
                val x1 = (ex - headLen * cos(angle - 0.5)).toFloat()
                val y1 = (ey - headLen * sin(angle - 0.5)).toFloat()
                val x2 = (ex - headLen * cos(angle + 0.5)).toFloat()
                val y2 = (ey - headLen * sin(angle + 0.5)).toFloat()
                canvas.drawLine(ex, ey, x1, y1, strokePaint)
                canvas.drawLine(ex, ey, x2, y2, strokePaint)
            }
            WhiteboardTool.Text -> {
                val st = stroke.start ?: return
                val txt = stroke.text ?: return
                textPaint.color = strokePaint.color
                textPaint.textSize = 14f * density
                canvas.drawText(txt, st.x * w, st.y * h, textPaint)
            }
            else -> Unit
        }
    }
}
