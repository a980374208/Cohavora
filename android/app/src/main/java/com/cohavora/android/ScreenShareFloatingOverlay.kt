// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.PixelFormat
import android.graphics.drawable.GradientDrawable
import android.os.Build
import android.provider.Settings
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import android.view.WindowManager
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView
import com.cohavora.core.media.AnnotationSyncBus
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.FloatingDockState
import com.cohavora.core.model.FloatingWindowPhysics
import com.cohavora.core.model.ScreenShareSessionState
import com.cohavora.core.model.StageSafeInsets
import kotlin.math.abs
import kotlin.math.roundToInt

/**
 * Cross-app screen-sharing floating control bar (WindowManager TYPE_APPLICATION_OVERLAY):
 * - Styled after Tencent Meeting mobile: red circle "Stop Share" | emerald/slate circle "Share Audio: On / Off" | compact "Return" | collapse chevron;
 * - Supports dragging anywhere on the overlay and automatically snapping to the left/right screen edge;
 * - Shown automatically by ScreenShareForegroundService when switching out of Cohavora to another app, and hidden on returning to the meeting.
 */
internal class ScreenShareFloatingOverlay(
    private val context: Context,
    private val onStopShare: () -> Unit,
    private val onToggleAudio: (Boolean) -> Unit,
    private val onToggleAnnotation: () -> Unit,
    private val onReturnToMeeting: () -> Unit,
    private val onDockStateChanged: (FloatingDockState) -> Unit = {}
) {
    private val windowManager = context.getSystemService(Context.WINDOW_SERVICE) as WindowManager
    private val touchSlop = ViewConfiguration.get(context).scaledTouchSlop

    private var attached = false
    private var dragging = false
    private var collapsed = false
    private var dockRight = false
    private var currentDockState = FloatingDockState(collapsed = false, dockRight = false, yRatio = 0.06f)
    private var latestState = ScreenShareSessionState()

    private lateinit var rootContainer: FrameLayout
    private lateinit var expandedCard: LinearLayout
    private lateinit var collapsedPill: LinearLayout
    private lateinit var layoutParams: WindowManager.LayoutParams

    private lateinit var stopColumn: LinearLayout
    private lateinit var stopLabelView: TextView
    private lateinit var returnColumn: LinearLayout
    private lateinit var returnLabelView: TextView
    private lateinit var annotationButton: LinearLayout
    private lateinit var annotationLabel: TextView
    private var annotationActive = false

    fun setAnnotationActive(active: Boolean) {
        annotationActive = active
        if (::annotationButton.isInitialized) {
            annotationButton.isSelected = active
            (annotationButton.getChildAt(0).background as? GradientDrawable)
                ?.setColor(if (active) 0xFF2563EB.toInt() else 0xFF2B3340.toInt())
        }
    }
    private lateinit var audioColumn: LinearLayout
    private lateinit var audioIconCircle: FrameLayout
    private lateinit var audioIconView: ImageView
    private lateinit var audioLabelView: TextView
    private lateinit var collapseBtn: TextView
    private lateinit var collapsedStatusDot: View
    private lateinit var collapsedLeftArrow: TextView
    private lateinit var collapsedRightArrow: TextView

    fun showOrUpdate(shareState: ScreenShareSessionState, dockState: FloatingDockState = currentDockState) {
        if (!Settings.canDrawOverlays(context)) {
            hide()
            return
        }
        latestState = shareState
        if (!dragging) {
            currentDockState = dockState
            collapsed = dockState.collapsed
            dockRight = dockState.dockRight
        }
        if (!attached) {
            ensureViews()
            layoutParams = createLayoutParams()
            val added = runCatching {
                windowManager.addView(rootContainer, layoutParams)
                true
            }.getOrDefault(false)
            if (!added) return
            attached = true
        }
        bindState(shareState)
        if (!dragging) {
            syncModeAndSnap()
        }
    }

    fun onDisplayGeometryChanged() {
        if (attached && !dragging) {
            updateEdgePosition()
        }
    }

    fun onLocaleChanged() {
        if (!attached) return
        bindState(latestState)
        rootContainer.requestLayout()
        if (!dragging) {
            updateEdgePosition()
        }
    }

    fun hide() {
        if (!attached) return
        attached = false
        if (::rootContainer.isInitialized) {
            runCatching { windowManager.removeViewImmediate(rootContainer) }
        }
    }

    private fun ensureViews() {
        if (::rootContainer.isInitialized) return

        rootContainer = FrameLayout(context)

        expandedCard = LinearLayout(context).apply {
            id = R.id.cohavora_overlay_share_expanded
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(10), dp(10), dp(10), dp(10))
            background = GradientDrawable().apply {
                shape = GradientDrawable.RECTANGLE
                cornerRadius = dp(14).toFloat()
                setColor(0xEB22252B.toInt())
                setStroke(dp(1), 0x26FFFFFF.toInt())
            }
            elevation = dp(8).toFloat()
        }

        collapseBtn = makeCollapseArrowView("<") {
            collapsed = true
            syncModeAndSnap()
            publishCurrentDockState()
        }.apply {
            id = R.id.cohavora_overlay_share_collapse_btn
            contentDescription = AppStrings.get(S.app_overlay_collapse_desc)
        }

        val stopLabel = AppStrings.get(S.app_overlay_stop_share)
        val (createdStopCol, createdStopLabel) = makeActionButtonColumn(
            iconRes = R.drawable.ic_overlay_stop_share,
            circleColor = 0xFFF2555A.toInt(),
            label = stopLabel,
            onTap = onStopShare
        )
        stopColumn = createdStopCol.apply {
            id = R.id.cohavora_overlay_share_stop_btn
            contentDescription = stopLabel
        }
        stopLabelView = createdStopLabel

        val divider1 = makeVerticalDivider()

        val initialAudioLabel = AppStrings.get(S.app_overlay_audio_on)
        audioColumn = LinearLayout(context).apply {
            id = R.id.cohavora_overlay_share_audio_btn
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER_HORIZONTAL
            contentDescription = initialAudioLabel
            setPadding(dp(7), dp(2), dp(7), dp(2))
        }
        audioIconCircle = FrameLayout(context).apply {
            val size = dp(40)
            layoutParams = LinearLayout.LayoutParams(size, size)
            background = GradientDrawable().apply {
                shape = GradientDrawable.OVAL
                setColor(0xFF07C160.toInt())
            }
        }
        audioIconView = ImageView(context).apply {
            setImageResource(R.drawable.ic_overlay_audio_on)
            val iconSize = dp(20)
            layoutParams = FrameLayout.LayoutParams(iconSize, iconSize, Gravity.CENTER)
        }
        audioIconCircle.addView(audioIconView)
        audioLabelView = TextView(context).apply {
            text = initialAudioLabel
            textSize = 10.5f
            setTextColor(0xFFE5E7EB.toInt())
            setPadding(0, dp(5), 0, 0)
            gravity = Gravity.CENTER_HORIZONTAL
            isSingleLine = true
            layoutParams = LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT,
                LinearLayout.LayoutParams.WRAP_CONTENT
            )
        }
        audioColumn.addView(audioIconCircle)
        audioColumn.addView(audioLabelView)
        attachDragAndTap(audioColumn) {
            onToggleAudio(!latestState.shareSystemAudio)
        }

        val divider2 = makeVerticalDivider()

        val returnLabel = AppStrings.get(S.app_overlay_return_meeting)
        val (createdReturnCol, createdReturnLabel) = makeActionButtonColumn(
            iconRes = R.drawable.ic_overlay_return_meeting,
            circleColor = 0xFF2B3340.toInt(),
            label = returnLabel,
            circleSizeDp = 36,
            onTap = onReturnToMeeting
        )
        returnColumn = createdReturnCol.apply {
            id = R.id.cohavora_overlay_share_return_btn
            contentDescription = returnLabel
        }
        returnLabelView = createdReturnLabel

        val (createdAnnotation, createdAnnotationLabel) = makeActionButtonColumn(
            iconRes = R.drawable.ic_overlay_annotation,
            circleColor = 0xFF2B3340.toInt(),
            label = AppStrings.get(S.app_overlay_annotation),
            circleSizeDp = 36,
            onTap = onToggleAnnotation,
        )
        annotationButton = createdAnnotation
        annotationLabel = createdAnnotationLabel.apply {
            isSingleLine = false
            maxLines = 2
        }
        setAnnotationActive(annotationActive)

        expandedCard.addView(stopColumn)
        expandedCard.addView(divider1)
        expandedCard.addView(audioColumn)
        expandedCard.addView(divider2)
        expandedCard.addView(annotationButton)
        expandedCard.addView(returnColumn)
        expandedCard.addView(collapseBtn)
        attachDragAndTap(expandedCard) {}

        collapsedPill = LinearLayout(context).apply {
            id = R.id.cohavora_overlay_share_collapsed
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            contentDescription = AppStrings.get(S.app_overlay_share_active)
            setPadding(dp(10), dp(10), dp(10), dp(10))
            elevation = dp(8).toFloat()
            visibility = View.GONE
        }
        collapsedLeftArrow = TextView(context).apply {
            text = "<"
            textSize = 14f
            setTextColor(0xFFE5E7EB.toInt())
            setPadding(0, 0, dp(5), 0)
        }
        collapsedStatusDot = View(context).apply {
            val dotSize = dp(8)
            layoutParams = LinearLayout.LayoutParams(dotSize, dotSize).apply {
                setMargins(dp(2), 0, dp(5), 0)
            }
            background = GradientDrawable().apply {
                shape = GradientDrawable.OVAL
                setColor(0xFF07C160.toInt())
            }
        }
        val collapsedIcon = ImageView(context).apply {
            setImageResource(R.drawable.ic_stat_screen_share)
            val size = dp(16)
            layoutParams = LinearLayout.LayoutParams(size, size)
        }
        collapsedRightArrow = TextView(context).apply {
            text = ">"
            textSize = 14f
            setTextColor(0xFFE5E7EB.toInt())
            setPadding(dp(5), 0, 0, 0)
        }
        collapsedPill.addView(collapsedLeftArrow)
        collapsedPill.addView(collapsedStatusDot)
        collapsedPill.addView(collapsedIcon)
        collapsedPill.addView(collapsedRightArrow)
        attachDragAndTap(collapsedPill) {
            collapsed = false
            syncModeAndSnap()
            publishCurrentDockState()
        }

        rootContainer.addView(expandedCard)
        rootContainer.addView(collapsedPill)
    }

    private fun makeActionButtonColumn(
        iconRes: Int,
        circleColor: Int,
        label: String,
        circleSizeDp: Int = 40,
        onTap: () -> Unit
    ): Pair<LinearLayout, TextView> {
        val column = LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER_HORIZONTAL
            setPadding(dp(7), dp(2), dp(7), dp(2))
        }
        val circle = FrameLayout(context).apply {
            val size = dp(circleSizeDp)
            layoutParams = LinearLayout.LayoutParams(size, size)
            background = GradientDrawable().apply {
                shape = GradientDrawable.OVAL
                setColor(circleColor)
            }
        }
        val icon = ImageView(context).apply {
            setImageResource(iconRes)
            val iconSize = dp(20)
            layoutParams = FrameLayout.LayoutParams(iconSize, iconSize, Gravity.CENTER)
        }
        circle.addView(icon)
        val text = TextView(context).apply {
            this.text = label
            textSize = 10.5f
            setTextColor(0xFFE5E7EB.toInt())
            setPadding(0, dp(5), 0, 0)
            gravity = Gravity.CENTER_HORIZONTAL
            isSingleLine = true
            layoutParams = LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT,
                LinearLayout.LayoutParams.WRAP_CONTENT
            )
        }
        column.addView(circle)
        column.addView(text)
        attachDragAndTap(column, onTap)
        return column to text
    }

    private fun makeVerticalDivider(): View = View(context).apply {
        layoutParams = LinearLayout.LayoutParams(dp(1), dp(34)).apply {
            setMargins(dp(4), 0, dp(4), 0)
        }
        setBackgroundColor(0x26FFFFFF.toInt())
    }

    private fun makeCollapseArrowView(symbol: String, onTap: () -> Unit): TextView = TextView(context).apply {
        text = symbol
        textSize = 15f
        setTextColor(0xFF9CA3AF.toInt())
        setPadding(dp(6), dp(12), dp(6), dp(12))
        gravity = Gravity.CENTER
        attachDragAndTap(this, onTap)
    }

    private fun createLayoutParams(): WindowManager.LayoutParams {
        val windowType = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY
        } else {
            @Suppress("DEPRECATION")
            WindowManager.LayoutParams.TYPE_PHONE
        }
        return WindowManager.LayoutParams(
            WindowManager.LayoutParams.WRAP_CONTENT,
            WindowManager.LayoutParams.WRAP_CONTENT,
            windowType,
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN,
            PixelFormat.TRANSLUCENT
        ).apply {
            gravity = Gravity.TOP or Gravity.START
            x = dp(10)
            y = dp(96)
        }
    }

    private fun bindState(shareState: ScreenShareSessionState) {
        // Refresh all overlay labels on every update so live language changes apply immediately.
        collapseBtn.contentDescription = AppStrings.get(S.app_overlay_collapse_desc)
        val stopLabel = AppStrings.get(S.app_overlay_stop_share)
        stopLabelView.text = stopLabel
        stopColumn.contentDescription = stopLabel
        val returnLabel = AppStrings.get(S.app_overlay_return_meeting)
        returnLabelView.text = returnLabel
        annotationLabel.text = AppStrings.get(
            if (AnnotationSyncBus.vectorOnlyShare.value) S.app_overlay_annotation_viewers_only
            else S.app_overlay_annotation
        )
        annotationButton.contentDescription = annotationLabel.text
        returnColumn.contentDescription = returnLabel

        val audioOn = shareState.shareSystemAudio
        val audioLabel = AppStrings.get(if (audioOn) S.app_overlay_audio_on else S.app_overlay_audio_off)
        audioColumn.isSelected = audioOn
        audioColumn.contentDescription = audioLabel
        (audioIconCircle.background as? GradientDrawable)?.setColor(
            if (audioOn) 0xFF07C160.toInt() else 0xFF3E444D.toInt()
        )
        audioIconView.setImageResource(
            if (audioOn) R.drawable.ic_overlay_audio_on else R.drawable.ic_overlay_audio_off
        )
        audioLabelView.text = audioLabel
        collapsedPill.contentDescription = AppStrings.get(
            when {
                shareState.paused -> S.app_overlay_share_paused
                !shareState.capturedContentVisible -> S.app_overlay_share_hidden
                else -> S.app_overlay_share_active
            }
        )
        (collapsedStatusDot.background as? GradientDrawable)?.setColor(
            if (shareState.paused || !shareState.capturedContentVisible) 0xFFFBBF24.toInt() else 0xFF07C160.toInt()
        )
        expandedCard.requestLayout()
    }

    private fun syncModeAndSnap() {
        if (!attached) return
        expandedCard.visibility = if (collapsed) View.GONE else View.VISIBLE
        collapsedPill.visibility = if (collapsed) View.VISIBLE else View.GONE

        collapseBtn.text = if (dockRight) ">" else "<"
        val currentIdx = expandedCard.indexOfChild(collapseBtn)
        val targetIdx = if (dockRight) 0 else expandedCard.childCount - 1
        if (currentIdx != targetIdx && currentIdx >= 0) {
            expandedCard.removeView(collapseBtn)
            expandedCard.addView(collapseBtn, if (dockRight) 0 else expandedCard.childCount)
        }

        collapsedLeftArrow.visibility = if (dockRight) View.VISIBLE else View.GONE
        collapsedRightArrow.visibility = if (dockRight) View.GONE else View.VISIBLE

        val r = dp(20).toFloat()
        collapsedPill.background = GradientDrawable().apply {
            shape = GradientDrawable.RECTANGLE
            cornerRadii = if (dockRight) {
                floatArrayOf(r, r, 0f, 0f, 0f, 0f, r, r)
            } else {
                floatArrayOf(0f, 0f, r, r, r, r, 0f, 0f)
            }
            setColor(0xEB22252B.toInt())
            setStroke(dp(1), 0x2EFFFFFF.toInt())
        }

        updateEdgePosition()
    }

    private fun overlaySafeInsets(): StageSafeInsets =
        StageSafeInsets(topPx = dp(26).toFloat(), bottomPx = dp(14).toFloat())

    private fun publishCurrentDockState() {
        val dm = context.resources.displayMetrics
        val viewH = rootContainer.measuredHeight.takeIf { it > 0 } ?: rootContainer.height.coerceAtLeast(1)
        val yRatio = FloatingWindowPhysics.computeYRatio(
            y = layoutParams.y.toFloat(),
            cardH = viewH.toFloat(),
            stageH = dm.heightPixels.toFloat(),
            safeInsets = overlaySafeInsets(),
            marginPx = dp(10).toFloat()
        )
        currentDockState = FloatingDockState(
            collapsed = collapsed,
            dockRight = dockRight,
            yRatio = yRatio
        )
        onDockStateChanged(currentDockState)
    }

    private fun updateEdgePosition() {
        if (!attached) return
        rootContainer.measure(
            View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED),
            View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED)
        )
        val dm = context.resources.displayMetrics
        val viewW = rootContainer.measuredWidth.takeIf { it > 0 } ?: rootContainer.width
        val viewH = rootContainer.measuredHeight.takeIf { it > 0 } ?: rootContainer.height
        val targetState = currentDockState.copy(collapsed = collapsed, dockRight = dockRight)
        val (tx, ty) = FloatingWindowPhysics.projectFromDockState(
            state = targetState,
            cardW = viewW.toFloat(),
            cardH = viewH.toFloat(),
            stageW = dm.widthPixels.toFloat(),
            stageH = dm.heightPixels.toFloat(),
            safeInsets = overlaySafeInsets(),
            marginPx = dp(10).toFloat()
        )
        layoutParams.x = tx.roundToInt()
        layoutParams.y = ty.roundToInt()
        runCatching { windowManager.updateViewLayout(rootContainer, layoutParams) }
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun attachDragAndTap(view: View, onTap: () -> Unit) {
        var downRawX = 0f
        var downRawY = 0f
        var startX = 0
        var startY = 0
        var moved = false

        view.setOnTouchListener { _, ev ->
            if (!attached) return@setOnTouchListener false
            when (ev.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    downRawX = ev.rawX
                    downRawY = ev.rawY
                    startX = layoutParams.x
                    startY = layoutParams.y
                    moved = false
                    true
                }
                MotionEvent.ACTION_MOVE -> {
                    val dx = (ev.rawX - downRawX).toInt()
                    val dy = (ev.rawY - downRawY).toInt()
                    if (abs(dx) > touchSlop || abs(dy) > touchSlop) {
                        moved = true
                        dragging = true
                    }
                    if (moved) {
                        val dm = context.resources.displayMetrics
                        val viewW = rootContainer.width.coerceAtLeast(1)
                        val viewH = rootContainer.height.coerceAtLeast(1)
                        val maxX = (dm.widthPixels - viewW).coerceAtLeast(0)
                        val maxY = (dm.heightPixels - viewH - dp(24)).coerceAtLeast(dp(36))
                        layoutParams.x = (startX + dx).coerceIn(0, maxX)
                        layoutParams.y = (startY + dy).coerceIn(dp(36), maxY)
                        runCatching { windowManager.updateViewLayout(rootContainer, layoutParams) }
                    }
                    true
                }
                MotionEvent.ACTION_UP -> {
                    dragging = false
                    if (!moved) {
                        onTap()
                    } else {
                        val dm = context.resources.displayMetrics
                        val viewW = rootContainer.width.coerceAtLeast(1)
                        val centerX = layoutParams.x + viewW / 2
                        dockRight = centerX > dm.widthPixels / 2
                        publishCurrentDockState()
                        syncModeAndSnap()
                    }
                    true
                }
                MotionEvent.ACTION_CANCEL -> {
                    dragging = false
                    if (moved) {
                        publishCurrentDockState()
                        syncModeAndSnap()
                    }
                    true
                }
                else -> false
            }
        }
    }

    private fun dp(value: Int): Int = (value * context.resources.displayMetrics.density).toInt()
}
