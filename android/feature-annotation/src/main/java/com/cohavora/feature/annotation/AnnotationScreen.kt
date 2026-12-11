// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.annotation

import android.os.Build
import android.view.HapticFeedbackConstants
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Brush
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Create
import androidx.compose.material.icons.rounded.CropSquare
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.Edit
import androidx.compose.material.icons.rounded.NorthEast
import androidx.compose.material.icons.rounded.OpenWith
import androidx.compose.material.icons.rounded.RadioButtonUnchecked
import androidx.compose.material.icons.rounded.Remove
import androidx.compose.material.icons.rounded.Title
import androidx.compose.material.icons.rounded.Undo
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.TextMeasurer
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.BadgeTone
import com.cohavora.core.designsystem.CohavoraCard
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.StatusBadgePill
import com.cohavora.core.designsystem.drawVectorStroke
import com.cohavora.core.designsystem.tr
import com.cohavora.core.media.AnnotationSyncBus
import com.cohavora.core.model.AnnotationTool
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.NormalizedPoint
import com.cohavora.core.model.WhiteboardStrokeUi
import com.cohavora.core.model.WhiteboardTool
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.min
import kotlin.math.sin

private val ANNO_PALETTE = listOf(0xFFE11D48, 0xFF0969DA, 0xFF0D7A67, 0xFFD97706, 0xFF7C3AED, 0xFF1F2329)

@Composable
fun AnnotationScreen(
    onExit: () -> Unit,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current
    val view = LocalView.current
    val textMeasurer = rememberTextMeasurer()

    val passthrough by AnnotationSyncBus.overlayPassthrough.collectAsState()
    val overlayRunning by AnnotationSyncBus.overlayRunning.collectAsState()
    val strokes by AnnotationSyncBus.strokes.collectAsState()
    val remoteLaser by AnnotationSyncBus.laserPoint.collectAsState()
    val vectorOnlyShare by AnnotationSyncBus.vectorOnlyShare.collectAsState()

    var collapsedFab by rememberSaveable { mutableStateOf(false) }
    var activeTool by rememberSaveable { mutableStateOf(AnnotationTool.Pen) }
    var activeColor by rememberSaveable { mutableLongStateOf(0xFFE11D48) }
    var toastMsg by rememberSaveable { mutableStateOf<String?>(null) }

    var draft by remember { mutableStateOf<WhiteboardStrokeUi?>(null) }
    val draftPoints = remember { mutableListOf<NormalizedPoint>() }
    var draftRevision by remember { mutableIntStateOf(0) }
    val hasOverlayPerm = OverlayAnnotationContract.canDrawOverlays(context)

    Column(
        modifier = modifier
            .fillMaxSize()
            .background(Color(0xFF111827))
            .statusBarsPadding()
            .navigationBarsPadding()
    ) {
        // Top annotation mode / passthrough toggle bar
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .background(Color(0xFF111827))
                .padding(horizontal = 12.dp, vertical = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                StatusBadgePill(tr(S.anno_status_annotating), BadgeTone.Danger, Icons.Rounded.Edit)
                Row(
                    modifier = Modifier
                        .clip(RoundedCornerShape(999.dp))
                        .background(Color(0x24FFFFFF))
                        .padding(3.dp),
                    horizontalArrangement = Arrangement.spacedBy(2.dp)
                ) {
                    listOf(false to tr(S.anno_mode_annotate), true to tr(S.anno_mode_passthrough)).forEach { (isPass, label) ->
                        val active = passthrough == isPass
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(999.dp))
                                .background(if (active) p.accent else Color.Transparent)
                                .clickable { AnnotationSyncBus.setOverlayPassthrough(isPass) }
                                .padding(horizontal = 10.dp, vertical = 4.dp)
                        ) {
                            Text(label, color = if (active) p.onAccent else Color.White, fontSize = 11.sp, fontWeight = FontWeight.Bold)
                        }
                    }
                }
            }

            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                IconButton(onClick = { AnnotationSyncBus.undoLocal() }, modifier = Modifier.size(30.dp)) {
                    Icon(Icons.Rounded.Undo, contentDescription = tr(S.anno_undo_cd), tint = Color.White, modifier = Modifier.size(17.dp))
                }
                Box(
                    modifier = Modifier
                        .clip(RoundedCornerShape(999.dp))
                        .background(Color(0xFFDC2626))
                        .clickable(onClick = onExit)
                        .padding(horizontal = 10.dp, vertical = 5.dp)
                ) {
                    Text(tr(S.anno_exit_btn), color = Color.White, fontSize = 11.5.sp, fontWeight = FontWeight.Bold)
                }
            }
        }

        if (vectorOnlyShare) {
            Text(
                tr(S.anno_viewer_only_hint),
                modifier = Modifier.padding(horizontal = 12.dp, vertical = 4.dp),
                color = Color.White,
                fontSize = 12.sp
            )
        }

        Box(modifier = Modifier.weight(1f).fillMaxWidth()) {
            // Underlying shared demo surface
            Column(
                modifier = Modifier
                    .fillMaxSize()
                    .background(Color(0xFFF4F7FB))
                    .verticalScroll(rememberScrollState())
                    .padding(14.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween, verticalAlignment = Alignment.CenterVertically) {
                    StatusBadgePill(tr(S.anno_demo_badge), BadgeTone.Accent)
                    Text(
                        if (passthrough) tr(S.anno_hint_passthrough) else tr(S.anno_hint_draw),
                        color = Color(0xFF64748B),
                        fontSize = 11.sp
                    )
                }

                CohavoraCard(containerColor = Color.White, borderColor = Color(0xFFD5DDE6), cornerRadius = 14.dp, contentPadding = PaddingValues(13.dp)) {
                    Text(tr(S.anno_card1_title), color = Color(0xFF1F2329), fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                    Spacer(Modifier.height(4.dp))
                    Text(
                        tr(S.anno_card1_body),
                        color = Color(0xFF4E5969),
                        fontSize = 12.sp,
                        lineHeight = 18.sp
                    )
                }

                CohavoraCard(containerColor = Color.White, borderColor = Color(0xFFD5DDE6), cornerRadius = 14.dp, contentPadding = PaddingValues(13.dp)) {
                    Text(tr(S.anno_card2_title), color = Color(0xFF1F2329), fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                    Spacer(Modifier.height(4.dp))
                    Text(
                        if (hasOverlayPerm) tr(S.anno_card2_perm_granted)
                        else tr(S.anno_card2_perm_missing),
                        color = Color(0xFF4E5969),
                        fontSize = 12.sp
                    )
                    Spacer(Modifier.height(8.dp))
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(999.dp))
                                .background(Color(0xFF0969DA))
                                .clickable { toastMsg = AppStrings.get(S.anno_passthrough_test_toast) }
                                .padding(horizontal = 12.dp, vertical = 6.dp)
                        ) {
                            Text(tr(S.anno_test_passthrough_btn), color = Color.White, fontSize = 11.5.sp, fontWeight = FontWeight.Bold)
                        }
                        if (!hasOverlayPerm) {
                            Box(
                                modifier = Modifier
                                    .clip(RoundedCornerShape(999.dp))
                                    .background(Color(0xFFEAF3FF))
                                    .clickable {
                                        runCatching {
                                            context.startActivity(OverlayAnnotationContract.createOverlayPermissionIntent(context))
                                        }
                                    }
                                    .padding(horizontal = 12.dp, vertical = 6.dp)
                            ) {
                                Text(tr(S.anno_grant_overlay_btn), color = Color(0xFF0969DA), fontSize = 11.5.sp, fontWeight = FontWeight.Bold)
                            }
                        } else {
                            Box(
                                modifier = Modifier
                                    .clip(RoundedCornerShape(999.dp))
                                    .background(if (overlayRunning) Color(0xFFFEE2E2) else Color(0xFFECFDF5))
                                    .clickable {
                                        if (overlayRunning) {
                                            OverlayAnnotationService.stop(context)
                                            toastMsg = AppStrings.get(S.anno_overlay_stopped_toast)
                                        } else {
                                            OverlayAnnotationService.start(context)
                                            toastMsg = AppStrings.get(S.anno_overlay_started_toast)
                                        }
                                    }
                                    .padding(horizontal = 12.dp, vertical = 6.dp)
                            ) {
                                Text(
                                    if (overlayRunning) tr(S.anno_stop_overlay_btn) else tr(S.anno_start_overlay_btn),
                                    color = if (overlayRunning) Color(0xFFDC2626) else Color(0xFF0D7A67),
                                    fontSize = 11.5.sp,
                                    fontWeight = FontWeight.Bold
                                )
                            }
                        }
                    }
                }
            }

            // Top transparent vector annotation canvas (does not intercept pointerInput in passthrough mode)
            val drawModifier = if (passthrough) {
                Modifier.fillMaxSize()
            } else {
                Modifier
                    .fillMaxSize()
                    .pointerInput(activeTool, activeColor, view) {
                        detectDragGestures(
                            onDragStart = { startOffset ->
                                val nx = (startOffset.x / size.width.coerceAtLeast(1)).coerceIn(0f, 1f)
                                val ny = (startOffset.y / size.height.coerceAtLeast(1)).coerceIn(0f, 1f)
                                val pt = NormalizedPoint(nx, ny)
                                val mapped = mapTool(activeTool)
                                val isFreehand = mapped == WhiteboardTool.Pen || mapped == WhiteboardTool.Highlighter || mapped == WhiteboardTool.Laser
                                draftPoints.clear()
                                if (isFreehand) draftPoints.add(pt)
                                draft = if (isFreehand) {
                                    WhiteboardStrokeUi("ad-${System.currentTimeMillis()}", mapped, activeColor, 3.5f, points = emptyList())
                                } else {
                                    WhiteboardStrokeUi("ad-${System.currentTimeMillis()}", mapped, activeColor, 3.5f, start = pt, end = pt)
                                }
                                draftRevision++
                                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE &&
                                    AnnotationSyncBus.vectorOnlyShare.value
                                ) {
                                    view.performHapticFeedback(HapticFeedbackConstants.SEGMENT_TICK)
                                }
                            },
                            onDrag = { change, _ ->
                                val d = draft ?: return@detectDragGestures
                                val nx = (change.position.x / size.width.coerceAtLeast(1)).coerceIn(0f, 1f)
                                val ny = (change.position.y / size.height.coerceAtLeast(1)).coerceIn(0f, 1f)
                                val pt = NormalizedPoint(nx, ny)
                                if (d.tool == WhiteboardTool.Laser) {
                                    AnnotationSyncBus.emitLocalLaser(pt)
                                }
                                if (d.tool == WhiteboardTool.Pen || d.tool == WhiteboardTool.Highlighter || d.tool == WhiteboardTool.Laser) {
                                    draftPoints.add(pt)
                                    draftRevision++
                                } else {
                                    draft = d.copy(end = pt)
                                }
                            },
                            onDragEnd = {
                                val d = draft ?: return@detectDragGestures
                                val isFreehand = d.tool == WhiteboardTool.Pen || d.tool == WhiteboardTool.Highlighter || d.tool == WhiteboardTool.Laser
                                val finalized = if (isFreehand) d.copy(points = draftPoints.toList()) else d
                                draftPoints.clear()
                                draft = null
                                draftRevision++
                                if (finalized.tool == WhiteboardTool.Laser) {
                                    AnnotationSyncBus.emitLocalLaser(null)
                                } else {
                                    AnnotationSyncBus.addLocalStroke(finalized)
                                }
                            },
                            onDragCancel = {
                                AnnotationSyncBus.emitLocalLaser(null)
                                draftPoints.clear()
                                draft = null
                                draftRevision++
                            }
                        )
                    }
            }

            Canvas(modifier = drawModifier) {
                if (vectorOnlyShare || AnnotationSyncBus.vectorOnlyShare.value) return@Canvas
                val alphaFactor = if (passthrough) 0.7f else 1f
                val activeDraftRev = draftRevision
                strokes.forEach {
                    drawVectorStroke(
                        stroke = it,
                        alphaFactor = alphaFactor,
                        textMeasurer = textMeasurer,
                        highlightMultiplier = 3.5f,
                        highlightAlpha = 0.34f
                    )
                }
                draft?.let { d ->
                    val isFreehand = d.tool == WhiteboardTool.Pen || d.tool == WhiteboardTool.Highlighter || d.tool == WhiteboardTool.Laser
                    if (activeDraftRev >= 0) {
                        drawVectorStroke(
                            stroke = d,
                            alphaFactor = alphaFactor,
                            textMeasurer = textMeasurer,
                            pointsOverride = if (isFreehand) draftPoints else null,
                            highlightMultiplier = 3.5f,
                            highlightAlpha = 0.34f
                        )
                    }
                }
                remoteLaser?.let { pt ->
                    val center = Offset(pt.x * size.width, pt.y * size.height)
                    drawCircle(Color(0x55EF4444), radius = 16.dp.toPx(), center = center)
                    drawCircle(Color(0xFFEF4444), radius = 6.dp.toPx(), center = center)
                }
            }

            toastMsg?.let { msg ->
                Box(
                    modifier = Modifier
                        .align(Alignment.TopCenter)
                        .padding(top = 10.dp)
                        .clip(RoundedCornerShape(999.dp))
                        .background(Color(0xE60F172A))
                        .clickable { toastMsg = null }
                        .padding(horizontal = 14.dp, vertical = 6.dp)
                ) {
                    Text(msg, color = Color.White, fontSize = 11.5.sp)
                }
            }

            // Variant C signature: floating glowing circular annotation FAB with one-tap collapse/expand
            if (collapsedFab) {
                Box(
                    modifier = Modifier
                        .align(Alignment.BottomEnd)
                        .padding(16.dp)
                        .size(52.dp)
                        .clip(CircleShape)
                        .background(Brush.linearGradient(listOf(Color(0xFF2563EB), Color(0xFF0D9488))))
                        .border(1.5.dp, Color(0x7358B4FF), CircleShape)
                        .clickable { collapsedFab = false },
                    contentAlignment = Alignment.Center
                ) {
                    Icon(Icons.Rounded.Edit, contentDescription = tr(S.anno_expand_tools_cd), tint = Color.White, modifier = Modifier.size(22.dp))
                }
            } else {
                Surface(
                    modifier = Modifier
                        .align(Alignment.BottomCenter)
                        .fillMaxWidth()
                        .padding(horizontal = 10.dp, vertical = 10.dp),
                    shape = RoundedCornerShape(20.dp),
                    color = p.glassBg,
                    border = BorderStroke(1.dp, p.glassBorder),
                    shadowElevation = 10.dp
                ) {
                    Column(modifier = Modifier.padding(horizontal = 10.dp, vertical = 8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        LazyRow(horizontalArrangement = Arrangement.spacedBy(5.dp)) {
                            items(AnnotationTool.entries) { tool ->
                                val selected = activeTool == tool
                                Box(
                                    modifier = Modifier
                                        .size(34.dp)
                                        .clip(RoundedCornerShape(10.dp))
                                        .background(if (selected) p.accentSoft else Color.Transparent)
                                        .border(1.dp, if (selected) p.accent else Color.Transparent, RoundedCornerShape(10.dp))
                                        .clickable { activeTool = tool },
                                    contentAlignment = Alignment.Center
                                ) {
                                    Icon(annoToolIcon(tool), contentDescription = tool.label, tint = if (selected) p.accent else p.textSub, modifier = Modifier.size(18.dp))
                                }
                            }
                        }

                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.SpaceBetween
                        ) {
                            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                ANNO_PALETTE.forEach { hex ->
                                    val selected = activeColor == hex
                                    Box(
                                        modifier = Modifier
                                            .size(20.dp)
                                            .clip(CircleShape)
                                            .background(Color(hex))
                                            .border(if (selected) 2.dp else 1.dp, if (selected) p.accent else Color.White, CircleShape)
                                            .clickable { activeColor = hex }
                                    )
                                }
                            }
                            Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                                IconButton(onClick = { AnnotationSyncBus.clearLocal() }, modifier = Modifier.size(28.dp)) {
                                    Icon(Icons.Rounded.Delete, contentDescription = tr(S.anno_clear_cd), tint = p.danger, modifier = Modifier.size(17.dp))
                                }
                                IconButton(onClick = { collapsedFab = true }, modifier = Modifier.size(28.dp)) {
                                    Icon(Icons.Rounded.Close, contentDescription = tr(S.anno_collapse_fab_cd), tint = p.textSub, modifier = Modifier.size(17.dp))
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

private fun mapTool(tool: AnnotationTool): WhiteboardTool = when (tool) {
    AnnotationTool.Pen -> WhiteboardTool.Pen
    AnnotationTool.Highlighter -> WhiteboardTool.Highlighter
    AnnotationTool.Line -> WhiteboardTool.Line
    AnnotationTool.Rectangle -> WhiteboardTool.Rectangle
    AnnotationTool.Ellipse -> WhiteboardTool.Ellipse
    AnnotationTool.Arrow -> WhiteboardTool.Arrow
    AnnotationTool.Text -> WhiteboardTool.Text
    AnnotationTool.Eraser -> WhiteboardTool.Eraser
    AnnotationTool.Laser -> WhiteboardTool.Laser
}

private fun annoToolIcon(tool: AnnotationTool): ImageVector = when (tool) {
    AnnotationTool.Pen -> Icons.Rounded.Edit
    AnnotationTool.Highlighter -> Icons.Rounded.Brush
    AnnotationTool.Line -> Icons.Rounded.Remove
    AnnotationTool.Rectangle -> Icons.Rounded.CropSquare
    AnnotationTool.Ellipse -> Icons.Rounded.RadioButtonUnchecked
    AnnotationTool.Arrow -> Icons.Rounded.NorthEast
    AnnotationTool.Text -> Icons.Rounded.Title
    AnnotationTool.Eraser -> Icons.Rounded.Create
    AnnotationTool.Laser -> Icons.Rounded.OpenWith
}
