// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.annotation

import android.app.Service
import android.content.Context
import android.content.Intent
import android.graphics.PixelFormat
import android.graphics.drawable.GradientDrawable
import android.os.Build
import android.os.IBinder
import android.util.Log
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.WindowManager
import android.widget.LinearLayout
import android.widget.TextView
import com.cohavora.core.media.AnnotationSyncBus
import com.cohavora.core.model.AppStringRef
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.WhiteboardTool
import kotlin.math.abs
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.launch

/**
 * Cross-app overlay annotation service (SYSTEM_ALERT_WINDOW):
 * - Full-screen transparent canvas layer supports dynamically toggling between "Annotation Mode" and "Passthrough (FLAG_NOT_TOUCHABLE)";
 * - Independent draggable floating annotation orb / frosted-glass control bar stays clickable at all times so users can annotate over any third-party app and sync strokes to room participants via DataChannel.
 */
class OverlayAnnotationService : Service() {

    private lateinit var windowManager: WindowManager
    private lateinit var canvasView: OverlayAnnotationCanvasView
    private lateinit var canvasParams: WindowManager.LayoutParams
    private lateinit var controlRoot: LinearLayout
    private lateinit var controlParams: WindowManager.LayoutParams
    private lateinit var orbButton: TextView
    private lateinit var pillPanel: LinearLayout
    private lateinit var modeBtn: TextView
    private lateinit var toolBtn: TextView
    private lateinit var colorBtn: TextView
    private lateinit var undoBtn: TextView
    private lateinit var clearBtn: TextView
    private lateinit var collapseBtn: TextView
    private lateinit var closeBtn: TextView

    private val serviceScope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)

    private val toolCycle = listOf(
        WhiteboardTool.Pen,
        WhiteboardTool.Highlighter,
        WhiteboardTool.Arrow,
        WhiteboardTool.Rectangle,
        WhiteboardTool.Laser
    )
    private val colorCycle: List<Pair<Long, AppStringRef>> = listOf(
        0xFFE11D48L to S.anno_color_red,
        0xFF58B4FFL to S.anno_color_blue,
        0xFF2DD4BFL to S.anno_color_cyan,
        0xFFFBBF24L to S.anno_color_orange,
        0xFF9333EAL to S.anno_color_purple
    )
    private var toolIndex = 0
    private var colorIndex = 0
    private var expanded = false
    private var canvasAdded = false
    private var controlAdded = false

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        if (!OverlayAnnotationContract.canDrawOverlays(this)) {
            stopSelf()
            return
        }

        windowManager = getSystemService(Context.WINDOW_SERVICE) as WindowManager
        val windowType = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY
        } else {
            @Suppress("DEPRECATION")
            WindowManager.LayoutParams.TYPE_PHONE
        }

        canvasView = OverlayAnnotationCanvasView(this)
        canvasParams = WindowManager.LayoutParams(
            WindowManager.LayoutParams.MATCH_PARENT,
            WindowManager.LayoutParams.MATCH_PARENT,
            windowType,
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or
                WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN or
                WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE,
            PixelFormat.TRANSLUCENT
        )
        canvasAdded = runCatching { windowManager.addView(canvasView, canvasParams); true }
            .onFailure { Log.w("CohavoraE2E", "[Overlay] add canvas failed: ${it.message}") }
            .getOrDefault(false)
        if (!canvasAdded) {
            stopSelf()
            return
        }

        buildControlViews()
        controlParams = WindowManager.LayoutParams(
            WindowManager.LayoutParams.WRAP_CONTENT,
            WindowManager.LayoutParams.WRAP_CONTENT,
            windowType,
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE,
            PixelFormat.TRANSLUCENT
        ).apply {
            gravity = Gravity.TOP or Gravity.START
            x = dp(18)
            y = dp(180)
        }
        controlAdded = runCatching { windowManager.addView(controlRoot, controlParams); true }
            .onFailure { Log.w("CohavoraE2E", "[Overlay] add control failed: ${it.message}") }
            .getOrDefault(false)
        if (!controlAdded) {
            runCatching { windowManager.removeViewImmediate(canvasView) }
            canvasAdded = false
            stopSelf()
            return
        }

        AnnotationSyncBus.setOverlayRunning(true)
        Log.i("CohavoraE2E", "[Overlay] service started")

        serviceScope.launch {
            combine(AnnotationSyncBus.strokes, AnnotationSyncBus.laserPoint) { strokes, laser ->
                strokes to laser
            }.collect { (strokes, laser) ->
                canvasView.updateScene(strokes, laser)
            }
        }

        serviceScope.launch {
            AnnotationSyncBus.overlayPassthrough.collect { pass ->
                applyPassthroughMode(pass)
            }
        }
        serviceScope.launch {
            AnnotationSyncBus.vectorOnlyShare.collect {
                canvasView.invalidate()
                refreshControlLabels()
            }
        }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (shouldStopOnStartCommand(intent?.action, intent != null, canvasAdded, controlAdded)) {
            stopSelf()
            return START_NOT_STICKY
        }
        if (intent?.getBooleanExtra(EXTRA_DRAW_IMMEDIATELY, false) == true) {
            expanded = true
            syncControlExpansion()
            AnnotationSyncBus.setOverlayPassthrough(false)
        }
        refreshControlLabels()
        return START_NOT_STICKY
    }

    private fun buildControlViews() {
        controlRoot = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
        }

        orbButton = TextView(this).apply {
            text = "✎"
            textSize = 18f
            setTextColor(0xFFFFFFFF.toInt())
            gravity = Gravity.CENTER
            background = GradientDrawable(
                GradientDrawable.Orientation.TL_BR,
                intArrayOf(0xFF2563EB.toInt(), 0xFF0D9488.toInt())
            ).apply {
                shape = GradientDrawable.OVAL
                setStroke(dp(1), 0x8058B4FF.toInt())
            }
            val sizePx = dp(48)
            layoutParams = LinearLayout.LayoutParams(sizePx, sizePx)
            elevation = dp(6).toFloat()
            attachDraggableTap(this) {
                expanded = true
                refreshControlLabels()
                syncControlExpansion()
            }
        }

        pillPanel = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(10), dp(6), dp(10), dp(6))
            background = GradientDrawable().apply {
                shape = GradientDrawable.RECTANGLE
                cornerRadius = dp(999).toFloat()
                setColor(0xEB141A24.toInt())
                setStroke(dp(1), 0x33FFFFFF)
            }
            visibility = View.GONE
        }

        val dragGrip = makePillChip("⋮⋮", 0xFF94A3B8.toInt())
        attachDraggableTap(dragGrip) {}

        modeBtn = makePillChip(AppStrings.get(S.anno_overlay_mode_passthrough), 0xFF4ADE80.toInt())
        modeBtn.setOnClickListener {
            val next = !AnnotationSyncBus.overlayPassthrough.value
            AnnotationSyncBus.setOverlayPassthrough(next)
        }

        toolBtn = makePillChip(toolCycle[toolIndex].label, 0xFFE2E8F0.toInt())
        toolBtn.setOnClickListener {
            toolIndex = (toolIndex + 1) % toolCycle.size
            val tool = toolCycle[toolIndex]
            canvasView.activeTool = tool
            toolBtn.text = tool.label
            if (AnnotationSyncBus.overlayPassthrough.value) {
                AnnotationSyncBus.setOverlayPassthrough(false)
            }
        }

        colorBtn = makePillChip(
            "●${AppStrings.get(colorCycle[colorIndex].second)}",
            colorCycle[colorIndex].first.toInt()
        )
        colorBtn.setOnClickListener {
            colorIndex = (colorIndex + 1) % colorCycle.size
            val (col, nameRef) = colorCycle[colorIndex]
            canvasView.activeColorArgb = col
            colorBtn.text = "●${AppStrings.get(nameRef)}"
            colorBtn.setTextColor(col.toInt())
        }

        undoBtn = makePillChip(AppStrings.get(S.anno_overlay_undo), 0xFFE2E8F0.toInt()).apply {
            setOnClickListener { AnnotationSyncBus.undoLocal() }
        }
        clearBtn = makePillChip(AppStrings.get(S.anno_overlay_clear), 0xFFFBBF24.toInt()).apply {
            setOnClickListener { AnnotationSyncBus.clearLocal() }
        }
        collapseBtn = makePillChip(AppStrings.get(S.anno_overlay_collapse), 0xFF94A3B8.toInt()).apply {
            setOnClickListener {
                expanded = false
                syncControlExpansion()
            }
        }
        closeBtn = makePillChip(AppStrings.get(S.anno_overlay_close), 0xFFFF6B78.toInt()).apply {
            setOnClickListener { stopSelf() }
        }

        listOf(dragGrip, modeBtn, toolBtn, colorBtn, undoBtn, clearBtn, collapseBtn, closeBtn).forEach {
            pillPanel.addView(it)
        }

        controlRoot.addView(orbButton)
        controlRoot.addView(pillPanel)
    }

    private fun makePillChip(label: String, textColor: Int): TextView = TextView(this).apply {
        text = label
        textSize = 11.5f
        setTextColor(textColor)
        setPadding(dp(7), dp(4), dp(7), dp(4))
        isSingleLine = true
    }

    private fun attachDraggableTap(view: View, onTap: () -> Unit) {
        var downRawX = 0f
        var downRawY = 0f
        var startX = 0
        var startY = 0
        var moved = false
        view.setOnTouchListener { _, ev ->
            when (ev.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    downRawX = ev.rawX
                    downRawY = ev.rawY
                    startX = controlParams.x
                    startY = controlParams.y
                    moved = false
                    true
                }
                MotionEvent.ACTION_MOVE -> {
                    val dx = (ev.rawX - downRawX).toInt()
                    val dy = (ev.rawY - downRawY).toInt()
                    if (abs(dx) > dp(4) || abs(dy) > dp(4)) {
                        moved = true
                    }
                    controlParams.x = startX + dx
                    controlParams.y = startY + dy
                    runCatching { windowManager.updateViewLayout(controlRoot, controlParams) }
                    true
                }
                MotionEvent.ACTION_UP -> {
                    if (!moved) onTap()
                    true
                }
                else -> false
            }
        }
    }

    private fun syncControlExpansion() {
        orbButton.visibility = if (expanded) View.GONE else View.VISIBLE
        pillPanel.visibility = if (expanded) View.VISIBLE else View.GONE
        runCatching { windowManager.updateViewLayout(controlRoot, controlParams) }
    }

    private fun refreshControlLabels() {
        if (!::modeBtn.isInitialized) return
        val passthrough = AnnotationSyncBus.overlayPassthrough.value
        modeBtn.text = AppStrings.get(when {
            passthrough -> S.anno_overlay_mode_passthrough
            AnnotationSyncBus.vectorOnlyShare.value -> S.anno_overlay_mode_viewers
            else -> S.anno_overlay_mode_draw
        })
        toolBtn.text = toolCycle[toolIndex].label
        colorBtn.text = "●${AppStrings.get(colorCycle[colorIndex].second)}"
        undoBtn.text = AppStrings.get(S.anno_overlay_undo)
        clearBtn.text = AppStrings.get(S.anno_overlay_clear)
        collapseBtn.text = AppStrings.get(S.anno_overlay_collapse)
        closeBtn.text = AppStrings.get(S.anno_overlay_close)
    }

    private fun applyPassthroughMode(passthrough: Boolean) {
        if (!canvasAdded || !::canvasView.isInitialized) return
        if (!passthrough && !controlAdded) return
        canvasView.interactive = !passthrough
        refreshControlLabels()
        modeBtn.setTextColor(if (passthrough) 0xFF4ADE80.toInt() else 0xFF58B4FF.toInt())

        canvasParams.flags = resolveCanvasWindowFlags(passthrough, controlAdded)
        runCatching { windowManager.updateViewLayout(canvasView, canvasParams) }
        Log.i("CohavoraE2E", "[Overlay] passthrough=$passthrough")
    }

    private fun dp(value: Int): Int =
        (value * resources.displayMetrics.density).toInt()

    override fun onDestroy() {
        Log.i("CohavoraE2E", "[Overlay] service destroyed")
        AnnotationSyncBus.setOverlayRunning(false)
        serviceScope.cancel()
        if (::windowManager.isInitialized) {
            if (canvasAdded && ::canvasView.isInitialized) {
                runCatching { windowManager.removeViewImmediate(canvasView) }
                canvasAdded = false
            }
            if (controlAdded && ::controlRoot.isInitialized) {
                runCatching { windowManager.removeViewImmediate(controlRoot) }
                controlAdded = false
            }
        }
        super.onDestroy()
    }

    companion object {
        internal const val ACTION_STOP = "com.cohavora.feature.annotation.STOP_OVERLAY"

        internal fun shouldStopOnStartCommand(
            action: String?,
            hasIntent: Boolean,
            canvasAdded: Boolean,
            controlAdded: Boolean
        ): Boolean = !hasIntent || action == ACTION_STOP || !canvasAdded || !controlAdded

        internal fun resolveCanvasWindowFlags(passthrough: Boolean, controlAdded: Boolean): Int {
            val baseFlags = WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or
                WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
            return if (passthrough || !controlAdded) {
                baseFlags or WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
            } else {
                baseFlags
            }
        }

        private const val EXTRA_DRAW_IMMEDIATELY = "draw_immediately"

        fun start(context: Context, drawImmediately: Boolean = false): Boolean {
            if (!OverlayAnnotationContract.canDrawOverlays(context)) return false
            context.applicationContext.startService(
                Intent(context.applicationContext, OverlayAnnotationService::class.java)
                    .putExtra(EXTRA_DRAW_IMMEDIATELY, drawImmediately)
            )
            return true
        }

        fun stop(context: Context) {
            context.applicationContext.stopService(
                Intent(context.applicationContext, OverlayAnnotationService::class.java)
            )
        }
    }
}
