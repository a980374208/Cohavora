// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.whiteboard

import android.content.Context
import android.graphics.Bitmap
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.gestures.detectTransformGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Brush
import androidx.compose.material.icons.rounded.ChevronLeft
import androidx.compose.material.icons.rounded.ChevronRight
import androidx.compose.material.icons.rounded.Create
import androidx.compose.material.icons.rounded.CropSquare
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.Edit
import androidx.compose.material.icons.rounded.Lock
import androidx.compose.material.icons.rounded.LockOpen
import androidx.compose.material.icons.rounded.NorthEast
import androidx.compose.material.icons.rounded.OpenWith
import androidx.compose.material.icons.rounded.PanTool
import androidx.compose.material.icons.rounded.RadioButtonUnchecked
import androidx.compose.material.icons.rounded.Redo
import androidx.compose.material.icons.rounded.Remove
import androidx.compose.material.icons.rounded.Title
import androidx.compose.material.icons.rounded.Undo
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.TextMeasurer
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.drawVectorStroke
import com.cohavora.core.designsystem.tr
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.NormalizedPoint
import com.cohavora.core.model.WhiteboardProjectionState
import com.cohavora.core.model.WhiteboardStrokeUi
import com.cohavora.core.model.WhiteboardTool
import java.io.File
import java.io.FileOutputStream
import kotlin.math.atan2
import kotlin.math.cos
import kotlin.math.hypot
import kotlin.math.min
import kotlin.math.sin

private val INK_PALETTE = listOf(
    0xFF1F2329,
    0xFFE11D48,
    0xFF0969DA,
    0xFF0D7A67,
    0xFFD97706,
    0xFF7C3AED
)

@Composable
fun WhiteboardScreen(
    wbState: WhiteboardProjectionState = WhiteboardProjectionState(),
    onOpenWhiteboardSession: () -> Unit = {},
    onSubmitStroke: (WhiteboardStrokeUi) -> Unit = {},
    onUndo: () -> Unit = {},
    onRedo: () -> Unit = {},
    onEraseObject: (String) -> Unit = {},
    onClearPage: () -> Unit = {},
    onAddPage: () -> Unit = {},
    onSelectPage: (String) -> Unit = {},
    onSetLocked: (Boolean) -> Unit = {},
    onCloseWhiteboardSession: () -> Unit = {},
    onExportWhiteboardFile: ((File) -> String?)? = null,
    onBack: () -> Unit,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current
    val textMeasurer = rememberTextMeasurer()

    LaunchedEffect(Unit) { onOpenWhiteboardSession() }
    DisposableEffect(Unit) {
        onDispose { onCloseWhiteboardSession() }
    }

    if (!wbState.connectedToKernel && !wbState.canEdit && !wbState.canAdmin) {
        Row(modifier.statusBarsPadding(), verticalAlignment = Alignment.CenterVertically) {
            IconButton(onClick = onBack) {
                Icon(Icons.Rounded.ChevronLeft, contentDescription = tr(S.wb_back_cd), tint = p.text)
            }
            Text(wbState.stateLabel, color = p.text)
        }
        return
    }

    var currentPage by rememberSaveable { mutableIntStateOf(0) }
    var chalkboardMode by rememberSaveable { mutableStateOf(p.isDark) }
    var locked by rememberSaveable { mutableStateOf(false) }
    var activeTool by rememberSaveable { mutableStateOf(WhiteboardTool.Pen) }
    var activeColor by rememberSaveable { mutableLongStateOf(0xFF0969DA) }
    var strokeWidthDp by rememberSaveable { mutableFloatStateOf(3.5f) }
    var canvasScale by rememberSaveable { mutableFloatStateOf(1f) }
    var canvasOffsetX by rememberSaveable { mutableFloatStateOf(0f) }
    var canvasOffsetY by rememberSaveable { mutableFloatStateOf(0f) }
    var stageSize by remember { mutableStateOf(IntSize.Zero) }
    var pendingTextPos by remember { mutableStateOf<NormalizedPoint?>(null) }
    var pendingTextDraft by remember { mutableStateOf("") }
    var toastMsg by rememberSaveable { mutableStateOf<String?>(null) }

    val demoSyncStrokeText = tr(S.wb_demo_sync_text)
    val demoPage2TitleText = tr(S.wb_demo_page2_title)
    val pageStrokes = remember {
        mutableStateMapOf(
            0 to mutableStateListOf(
                WhiteboardStrokeUi("w1", WhiteboardTool.Text, 0xFF0969DA, 3f, start = NormalizedPoint(0.08f, 0.12f), text = "Cohavora Android Kernel v1"),
                WhiteboardStrokeUi("w2", WhiteboardTool.Rectangle, 0xFF0D7A67, 3f, start = NormalizedPoint(0.08f, 0.22f), end = NormalizedPoint(0.42f, 0.40f)),
                WhiteboardStrokeUi("w3", WhiteboardTool.Text, 0xFF0D7A67, 2.5f, start = NormalizedPoint(0.12f, 0.30f), text = "Session Strand"),
                WhiteboardStrokeUi("w4", WhiteboardTool.Arrow, 0xFF0969DA, 3f, start = NormalizedPoint(0.43f, 0.31f), end = NormalizedPoint(0.56f, 0.31f)),
                WhiteboardStrokeUi("w5", WhiteboardTool.Rectangle, 0xFF0969DA, 3f, start = NormalizedPoint(0.58f, 0.22f), end = NormalizedPoint(0.92f, 0.40f)),
                WhiteboardStrokeUi("w6", WhiteboardTool.Text, 0xFF0969DA, 2.5f, start = NormalizedPoint(0.61f, 0.30f), text = "SurfaceView GLES2"),
                WhiteboardStrokeUi("w7", WhiteboardTool.Ellipse, 0xFFD97706, 3f, start = NormalizedPoint(0.16f, 0.49f), end = NormalizedPoint(0.84f, 0.68f)),
                WhiteboardStrokeUi("w8", WhiteboardTool.Text, 0xFFD97706, 2.5f, start = NormalizedPoint(0.24f, 0.57f), text = demoSyncStrokeText)
            ),
            1 to mutableStateListOf(
                WhiteboardStrokeUi("w21", WhiteboardTool.Text, 0xFF7C3AED, 3f, start = NormalizedPoint(0.10f, 0.14f), text = demoPage2TitleText),
                WhiteboardStrokeUi("w22", WhiteboardTool.Rectangle, 0xFF1F2329, 3f, start = NormalizedPoint(0.10f, 0.22f), end = NormalizedPoint(0.68f, 0.70f)),
                WhiteboardStrokeUi("w23", WhiteboardTool.Rectangle, 0xFF0969DA, 2.5f, start = NormalizedPoint(0.72f, 0.22f), end = NormalizedPoint(0.90f, 0.44f)),
                WhiteboardStrokeUi("w24", WhiteboardTool.Rectangle, 0xFF0969DA, 2.5f, start = NormalizedPoint(0.72f, 0.48f), end = NormalizedPoint(0.90f, 0.70f))
            ),
            2 to mutableStateListOf()
        )
    }
    val redoStacks = remember {
        mutableStateMapOf(
            0 to mutableStateListOf<WhiteboardStrokeUi>(),
            1 to mutableStateListOf<WhiteboardStrokeUi>(),
            2 to mutableStateListOf<WhiteboardStrokeUi>()
        )
    }

    val currentList = pageStrokes.getOrPut(currentPage) { mutableStateListOf() }
    val currentRedo = redoStacks.getOrPut(currentPage) { mutableStateListOf() }
    val kernelPages = wbState.pages
    val activeKernelPageIdx = if (wbState.connectedToKernel && kernelPages.isNotEmpty()) {
        kernelPages.indexOfFirst { it.pageId == wbState.activePageId }.let { if (it >= 0) it else 0 }
    } else {
        -1
    }
    val kernelPageStrokes = if (activeKernelPageIdx >= 0) kernelPages[activeKernelPageIdx].strokes else null
    val effectiveLocked = if (wbState.connectedToKernel) wbState.isLocked else locked
    val canEditNow = if (wbState.connectedToKernel) (!wbState.isLocked && wbState.canEdit) else !locked
    val totalPageCount = if (wbState.connectedToKernel && kernelPages.isNotEmpty()) kernelPages.size else 3
    val displayPageNumber = if (activeKernelPageIdx >= 0) activeKernelPageIdx + 1 else currentPage + 1
    var draftStroke by remember { mutableStateOf<WhiteboardStrokeUi?>(null) }
    val draftPoints = remember { mutableListOf<NormalizedPoint>() }
    var draftRevision by remember { mutableIntStateOf(0) }

    Column(
        modifier = modifier
            .fillMaxSize()
            .background(p.bg)
            .statusBarsPadding()
            .navigationBarsPadding()
    ) {
        // Top collaboration action bar
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .background(p.surface)
                .padding(horizontal = 10.dp, vertical = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            Row(
                modifier = Modifier.weight(1f),
                verticalAlignment = Alignment.CenterVertically
            ) {
                IconButton(
                    onClick = onBack,
                    modifier = Modifier.size(36.dp)
                ) {
                    Icon(Icons.Rounded.ChevronLeft, contentDescription = tr(S.wb_back_cd), tint = p.text)
                }
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = tr(S.wb_title),
                        color = p.text,
                        fontWeight = FontWeight.Bold,
                        fontSize = 14.sp,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                    Text(
                        text = when {
                            effectiveLocked -> tr(S.wb_subtitle_locked)
                            wbState.connectedToKernel && !wbState.canEdit -> tr(S.wb_subtitle_readonly, wbState.stateLabel)
                            wbState.connectedToKernel -> "${wbState.stateLabel} · ${wbState.documentId.take(12)}"
                            else -> tr(S.wb_subtitle_local)
                        },
                        color = p.textSub,
                        fontSize = 11.sp,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
            }

            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(2.dp)
            ) {
                IconButton(
                    onClick = {
                        if (!canEditNow) {
                            toastMsg = AppStrings.get(S.wb_err_cannot_edit)
                        } else if (wbState.connectedToKernel) {
                            onUndo()
                        } else if (currentList.isNotEmpty()) {
                            currentRedo.add(currentList.removeAt(currentList.lastIndex))
                        }
                    },
                    modifier = Modifier.size(36.dp)
                ) {
                    Icon(Icons.Rounded.Undo, contentDescription = tr(S.wb_undo_cd), tint = p.text, modifier = Modifier.size(19.dp))
                }
                IconButton(
                    onClick = {
                        if (!canEditNow) {
                            toastMsg = AppStrings.get(S.wb_err_cannot_edit)
                        } else if (wbState.connectedToKernel) {
                            onRedo()
                        } else if (currentRedo.isNotEmpty()) {
                            currentList.add(currentRedo.removeAt(currentRedo.lastIndex))
                        }
                    },
                    modifier = Modifier.size(36.dp)
                ) {
                    Icon(Icons.Rounded.Redo, contentDescription = tr(S.wb_redo_cd), tint = p.text, modifier = Modifier.size(19.dp))
                }
                IconButton(
                    onClick = {
                        if (wbState.connectedToKernel) {
                            if (wbState.canAdmin) {
                                onSetLocked(!effectiveLocked)
                            } else {
                                toastMsg = AppStrings.get(S.wb_err_only_host_lock)
                            }
                        } else {
                            locked = !locked
                        }
                    },
                    modifier = Modifier.size(36.dp)
                ) {
                    Icon(
                        if (effectiveLocked) Icons.Rounded.Lock else Icons.Rounded.LockOpen,
                        contentDescription = tr(S.wb_lock_cd),
                        tint = if (effectiveLocked) p.warning else p.text,
                        modifier = Modifier.size(19.dp)
                    )
                }
                Box(
                    modifier = Modifier
                        .clip(RoundedCornerShape(999.dp))
                        .background(p.accentSoft)
                        .clickable {
                            val strokesToExport = kernelPageStrokes ?: currentList.toList()
                            toastMsg = runCatching {
                                val file = exportWhiteboardPagePng(
                                    context = context,
                                    pageNumber = displayPageNumber,
                                    strokes = strokesToExport,
                                    chalkboard = chalkboardMode
                                )
                                onExportWhiteboardFile?.invoke(file)
                                    ?: AppStrings.get(
                                        S.wb_export_success,
                                        displayPageNumber,
                                        file.name,
                                        file.length() / 1024
                                    )
                            }.getOrElse { ex ->
                                AppStrings.get(S.wb_export_failed, ex.message ?: ex.javaClass.simpleName)
                            }
                        }
                        .padding(horizontal = 10.dp, vertical = 5.dp)
                ) {
                    Text(
                        text = tr(S.wb_export_btn),
                        color = p.accent,
                        fontSize = 11.5.sp,
                        fontWeight = FontWeight.Bold,
                        maxLines = 1,
                        softWrap = false
                    )
                }
            }
        }

        // Canvas area (supports panning, pinch zoom, full vector tools, and kernel sync)
        Box(
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth()
                .clipToBounds()
                .background(if (chalkboardMode) Color(0xFF111822) else Color.White)
                .onSizeChanged { stageSize = it }
                .pointerInput(
                    currentPage,
                    kernelPageStrokes,
                    wbState.connectedToKernel,
                    effectiveLocked,
                    canEditNow,
                    activeTool,
                    activeColor,
                    strokeWidthDp,
                    stageSize
                ) {
                    detectTapGestures { pos ->
                        if (activeTool == WhiteboardTool.Pan) return@detectTapGestures
                        if (!canEditNow) {
                            toastMsg = AppStrings.get(
                                if (effectiveLocked) S.wb_err_locked_edit else S.wb_err_readonly_mode
                            )
                            return@detectTapGestures
                        }
                        val normPt = toNormalizedCanvasPoint(pos, stageSize, canvasScale, canvasOffsetX, canvasOffsetY)
                        if (activeTool == WhiteboardTool.Text) {
                            pendingTextPos = normPt
                            pendingTextDraft = ""
                        } else if (activeTool == WhiteboardTool.Eraser) {
                            val sourceList = kernelPageStrokes ?: currentList
                            val hitStroke = sourceList.lastOrNull { isHit(it, normPt.x, normPt.y) }
                            if (hitStroke != null) {
                                if (wbState.connectedToKernel) {
                                    onEraseObject(hitStroke.id)
                                } else {
                                    currentList.remove(hitStroke)
                                    currentRedo.add(hitStroke)
                                }
                            }
                        }
                    }
                }
                .pointerInput(activeTool == WhiteboardTool.Pan, stageSize) {
                    if (activeTool == WhiteboardTool.Pan) {
                        detectTransformGestures { _, pan, zoom, _ ->
                            val nextScale = (canvasScale * zoom).coerceIn(1f, 3f)
                            canvasScale = nextScale
                            if (nextScale <= 1.01f) {
                                canvasOffsetX = 0f
                                canvasOffsetY = 0f
                            } else {
                                val maxX = stageSize.width * (nextScale - 1f) / 2f
                                val maxY = stageSize.height * (nextScale - 1f) / 2f
                                canvasOffsetX = (canvasOffsetX + pan.x).coerceIn(-maxX, maxX)
                                canvasOffsetY = (canvasOffsetY + pan.y).coerceIn(-maxY, maxY)
                            }
                        }
                    }
                }
                .pointerInput(
                    currentPage,
                    wbState.connectedToKernel,
                    effectiveLocked,
                    canEditNow,
                    activeTool,
                    activeColor,
                    strokeWidthDp,
                    stageSize
                ) {
                    if (activeTool != WhiteboardTool.Pan &&
                        activeTool != WhiteboardTool.Eraser &&
                        activeTool != WhiteboardTool.Text
                    ) {
                        detectDragGestures(
                            onDragStart = { startOffset ->
                                if (!canEditNow) {
                                    toastMsg = AppStrings.get(
                                        if (effectiveLocked) S.wb_err_locked_draw else S.wb_err_readonly_mode
                                    )
                                    return@detectDragGestures
                                }
                                val pt = toNormalizedCanvasPoint(startOffset, stageSize, canvasScale, canvasOffsetX, canvasOffsetY)
                                val isFreehand = activeTool == WhiteboardTool.Pen || activeTool == WhiteboardTool.Highlighter || activeTool == WhiteboardTool.Laser
                                draftPoints.clear()
                                if (isFreehand) draftPoints.add(pt)
                                draftStroke = if (isFreehand) {
                                    WhiteboardStrokeUi(
                                        id = "d-${System.currentTimeMillis()}",
                                        tool = activeTool,
                                        colorArgb = activeColor,
                                        strokeWidthDp = strokeWidthDp,
                                        points = emptyList()
                                    )
                                } else {
                                    WhiteboardStrokeUi(
                                        id = "d-${System.currentTimeMillis()}",
                                        tool = activeTool,
                                        colorArgb = activeColor,
                                        strokeWidthDp = strokeWidthDp,
                                        start = pt,
                                        end = pt
                                    )
                                }
                                draftRevision++
                            },
                            onDrag = { change, _ ->
                                val d = draftStroke ?: return@detectDragGestures
                                val pt = toNormalizedCanvasPoint(change.position, stageSize, canvasScale, canvasOffsetX, canvasOffsetY)
                                if (d.tool == WhiteboardTool.Pen || d.tool == WhiteboardTool.Highlighter || d.tool == WhiteboardTool.Laser) {
                                    draftPoints.add(pt)
                                    draftRevision++
                                } else {
                                    draftStroke = d.copy(end = pt)
                                }
                            },
                            onDragEnd = {
                                val d = draftStroke ?: return@detectDragGestures
                                val isFreehand = d.tool == WhiteboardTool.Pen || d.tool == WhiteboardTool.Highlighter || d.tool == WhiteboardTool.Laser
                                val finalized = if (isFreehand) d.copy(points = draftPoints.toList()) else d
                                draftPoints.clear()
                                draftStroke = null
                                draftRevision++
                                if (finalized.tool != WhiteboardTool.Laser) {
                                    if (!wbState.connectedToKernel) {
                                        currentList.add(finalized)
                                        currentRedo.clear()
                                    } else {
                                        onSubmitStroke(finalized)
                                    }
                                }
                            },
                            onDragCancel = {
                                draftPoints.clear()
                                draftStroke = null
                                draftRevision++
                            }
                        )
                    }
                }
        ) {
            val defaultAnnotationText = tr(S.wb_default_annotation_text)
            Canvas(
                modifier = Modifier
                    .fillMaxSize()
                    .graphicsLayer {
                        scaleX = canvasScale
                        scaleY = canvasScale
                        translationX = canvasOffsetX
                        translationY = canvasOffsetY
                    }
            ) {
                drawCanvasGrid(chalkboardMode)
                val activeDraftRevision = draftRevision
                val displayed = kernelPageStrokes ?: currentList
                val resolveColor = { stItem: WhiteboardStrokeUi ->
                    if (chalkboardMode && stItem.colorArgb == 0xFF1F2329) Color(0xFFF8FAFC) else Color(stItem.colorArgb)
                }
                displayed.forEach { stItem ->
                    drawVectorStroke(
                        stroke = stItem,
                        color = resolveColor(stItem),
                        textMeasurer = textMeasurer,
                        highlightMultiplier = 3.5f,
                        highlightAlpha = 0.34f,
                        textFontSp = 13f,
                        defaultText = defaultAnnotationText
                    )
                }
                draftStroke?.let { d ->
                    val isFreehand = d.tool == WhiteboardTool.Pen || d.tool == WhiteboardTool.Highlighter || d.tool == WhiteboardTool.Laser
                    if (activeDraftRevision >= 0) {
                        drawVectorStroke(
                            stroke = d,
                            color = resolveColor(d),
                            textMeasurer = textMeasurer,
                            pointsOverride = if (isFreehand) draftPoints else null,
                            highlightMultiplier = 3.5f,
                            highlightAlpha = 0.34f,
                            textFontSp = 13f,
                            defaultText = defaultAnnotationText
                        )
                    }
                }
            }

            // Top-right page indicator, add-page, zoom-reset, and blackboard/white-paper mode pill
            Row(
                modifier = Modifier
                    .align(Alignment.TopEnd)
                    .padding(10.dp)
                    .clip(RoundedCornerShape(999.dp))
                    .background(Color(0xCC0F172A))
                    .padding(horizontal = 10.dp, vertical = 5.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                Icon(
                    Icons.Rounded.ChevronLeft,
                    contentDescription = tr(S.wb_prev_page_cd),
                    tint = Color.White,
                    modifier = Modifier.size(16.dp).clickable {
                        if (wbState.connectedToKernel && kernelPages.isNotEmpty()) {
                            if (wbState.canAdmin) {
                                val prevIdx = (activeKernelPageIdx - 1 + kernelPages.size) % kernelPages.size
                                onSelectPage(kernelPages[prevIdx].pageId)
                            } else {
                                toastMsg = AppStrings.get(S.wb_err_only_host_switch_page)
                            }
                        } else {
                            currentPage = (currentPage + 2) % 3
                        }
                    }
                )
                Text("$displayPageNumber / $totalPageCount", color = Color.White, fontSize = 11.5.sp, fontWeight = FontWeight.Bold)
                Icon(
                    Icons.Rounded.ChevronRight,
                    contentDescription = tr(S.wb_next_page_cd),
                    tint = Color.White,
                    modifier = Modifier.size(16.dp).clickable {
                        if (wbState.connectedToKernel && kernelPages.isNotEmpty()) {
                            if (wbState.canAdmin) {
                                val nextIdx = (activeKernelPageIdx + 1) % kernelPages.size
                                onSelectPage(kernelPages[nextIdx].pageId)
                            } else {
                                toastMsg = AppStrings.get(S.wb_err_only_host_switch_page)
                            }
                        } else {
                            currentPage = (currentPage + 1) % 3
                        }
                    }
                )
                if (wbState.connectedToKernel && wbState.canAdmin && kernelPages.size < 8) {
                    Icon(
                        Icons.Rounded.Add,
                        contentDescription = tr(S.wb_add_page_cd),
                        tint = Color(0xFF4ADE80),
                        modifier = Modifier.size(16.dp).clickable { onAddPage() }
                    )
                }
                if (canvasScale > 1.02f || canvasOffsetX != 0f || canvasOffsetY != 0f) {
                    Box(
                        modifier = Modifier
                            .clip(RoundedCornerShape(999.dp))
                            .background(Color(0x3338BDF8))
                            .clickable {
                                canvasScale = 1f
                                canvasOffsetX = 0f
                                canvasOffsetY = 0f
                            }
                            .padding(horizontal = 7.dp, vertical = 2.dp)
                    ) {
                        Text(tr(S.wb_zoom_reset, (canvasScale * 100).toInt()), color = Color(0xFF7DD3FC), fontSize = 10.sp, fontWeight = FontWeight.Bold)
                    }
                }
                Spacer(Modifier.size(2.dp))
                Box(
                    modifier = Modifier
                        .clip(RoundedCornerShape(999.dp))
                        .background(Color(0x2EFFFFFF))
                        .clickable { chalkboardMode = !chalkboardMode }
                        .padding(horizontal = 8.dp, vertical = 2.dp)
                ) {
                    Text(if (chalkboardMode) tr(S.wb_paper_mode) else tr(S.wb_chalkboard_mode), color = Color.White, fontSize = 10.5.sp, fontWeight = FontWeight.Bold)
                }
            }

            toastMsg?.let { msg ->
                Box(
                    modifier = Modifier
                        .align(Alignment.TopCenter)
                        .padding(top = 12.dp)
                        .clip(RoundedCornerShape(999.dp))
                        .background(Color(0xE60F172A))
                        .clickable { toastMsg = null }
                        .padding(horizontal = 14.dp, vertical = 6.dp)
                ) {
                    Text(msg, color = Color.White, fontSize = 11.5.sp)
                }
            }

            // Variant C bottom-centered floating glass tool island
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
                        items(WhiteboardTool.entries) { tool ->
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
                                Icon(
                                    toolIcon(tool),
                                    contentDescription = tool.label,
                                    tint = if (selected) p.accent else p.textSub,
                                    modifier = Modifier.size(18.dp)
                                )
                            }
                        }
                    }

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        Row(horizontalArrangement = Arrangement.spacedBy(7.dp)) {
                            INK_PALETTE.forEach { hex ->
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
                        Row(
                            horizontalArrangement = Arrangement.spacedBy(4.dp),
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            listOf(
                                2f to tr(S.wb_stroke_thin),
                                3.5f to tr(S.wb_stroke_medium),
                                6f to tr(S.wb_stroke_thick)
                            ).forEach { (wVal, wLabel) ->
                                val wSelected = strokeWidthDp == wVal
                                Box(
                                    modifier = Modifier
                                        .clip(RoundedCornerShape(999.dp))
                                        .background(if (wSelected) p.accentSoft else Color.Transparent)
                                        .border(1.dp, if (wSelected) p.accent else p.border, RoundedCornerShape(999.dp))
                                        .clickable { strokeWidthDp = wVal }
                                        .padding(horizontal = 7.dp, vertical = 2.dp)
                                ) {
                                    Text(wLabel, color = if (wSelected) p.accent else p.textSub, fontSize = 10.sp, fontWeight = FontWeight.Bold)
                                }
                            }
                            IconButton(
                                onClick = {
                                    if (wbState.connectedToKernel) {
                                        if (wbState.canAdmin) {
                                            onClearPage()
                                        } else {
                                            toastMsg = AppStrings.get(S.wb_err_only_host_clear)
                                        }
                                    } else {
                                        currentList.clear()
                                        currentRedo.clear()
                                        toastMsg = AppStrings.get(S.wb_cleared_toast)
                                    }
                                },
                                modifier = Modifier.size(28.dp)
                            ) {
                                Icon(Icons.Rounded.Delete, contentDescription = tr(S.wb_clear_cd), tint = p.danger, modifier = Modifier.size(17.dp))
                            }
                        }
                    }
                }
            }
        }
    }

    pendingTextPos?.let { pos ->
        AlertDialog(
            onDismissRequest = { pendingTextPos = null },
            title = { Text(tr(S.wb_text_dialog_title), fontWeight = FontWeight.Bold, fontSize = 16.sp) },
            text = {
                OutlinedTextField(
                    value = pendingTextDraft,
                    onValueChange = { pendingTextDraft = it.take(120) },
                    singleLine = true,
                    placeholder = { Text(tr(S.wb_text_dialog_placeholder)) },
                    modifier = Modifier.fillMaxWidth()
                )
            },
            confirmButton = {
                TextButton(onClick = {
                    val cleaned = pendingTextDraft.trim()
                    if (cleaned.isNotEmpty()) {
                        val textStroke = WhiteboardStrokeUi(
                            id = "t-${System.currentTimeMillis()}",
                            tool = WhiteboardTool.Text,
                            colorArgb = activeColor,
                            strokeWidthDp = strokeWidthDp,
                            start = pos,
                            text = cleaned
                        )
                        if (!wbState.connectedToKernel) {
                            currentList.add(textStroke)
                            currentRedo.clear()
                        } else {
                            onSubmitStroke(textStroke)
                        }
                    }
                    pendingTextPos = null
                }) {
                    Text(tr(S.wb_confirm_btn))
                }
            },
            dismissButton = {
                TextButton(onClick = { pendingTextPos = null }) {
                    Text(tr(S.wb_cancel_btn))
                }
            }
        )
    }
}

private fun toNormalizedCanvasPoint(
    pos: Offset,
    stageSize: IntSize,
    scale: Float,
    offsetX: Float,
    offsetY: Float
): NormalizedPoint {
    val w = maxOf(1, stageSize.width).toFloat()
    val h = maxOf(1, stageSize.height).toFloat()
    val lx = (pos.x - w / 2f - offsetX) / scale.coerceAtLeast(1f) + w / 2f
    val ly = (pos.y - h / 2f - offsetY) / scale.coerceAtLeast(1f) + h / 2f
    return NormalizedPoint((lx / w).coerceIn(0f, 1f), (ly / h).coerceIn(0f, 1f))
}

private fun exportWhiteboardPagePng(
    context: Context,
    pageNumber: Int,
    strokes: List<WhiteboardStrokeUi>,
    chalkboard: Boolean
): File {
    val w = 1280
    val h = 720
    val bitmap = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
    try {
        val canvas = android.graphics.Canvas(bitmap)
        canvas.drawColor(if (chalkboard) 0xFF111822.toInt() else android.graphics.Color.WHITE)
        val dotPaint = android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG).apply {
            color = if (chalkboard) 0x1AFFFFFF else 0xFFD5DDE6.toInt()
        }
        var gx = 44f
        while (gx < w) {
            var gy = 44f
            while (gy < h) {
                canvas.drawCircle(gx, gy, 2.2f, dotPaint)
                gy += 44f
            }
            gx += 44f
        }
        val paint = android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG)
        for (st in strokes) {
            val baseColor = if (chalkboard && st.colorArgb == 0xFF1F2329) 0xFFF8FAFC.toInt() else st.colorArgb.toInt()
            paint.color = baseColor
            paint.style = android.graphics.Paint.Style.STROKE
            paint.strokeCap = android.graphics.Paint.Cap.ROUND
            paint.strokeJoin = android.graphics.Paint.Join.ROUND
            val strokePx = st.strokeWidthDp * 2f
            paint.strokeWidth = if (st.tool == WhiteboardTool.Highlighter) strokePx * 3.5f else strokePx
            paint.alpha = if (st.tool == WhiteboardTool.Highlighter) 90 else 255

            when (st.tool) {
                WhiteboardTool.Pen, WhiteboardTool.Highlighter, WhiteboardTool.Laser -> {
                    if (st.points.isNotEmpty()) {
                        val path = android.graphics.Path()
                        path.moveTo(st.points.first().x * w, st.points.first().y * h)
                        for (i in 1 until st.points.size) {
                            path.lineTo(st.points[i].x * w, st.points[i].y * h)
                        }
                        canvas.drawPath(path, paint)
                    }
                }
                WhiteboardTool.Line -> {
                    val s = st.start ?: continue
                    val e = st.end ?: continue
                    canvas.drawLine(s.x * w, s.y * h, e.x * w, e.y * h, paint)
                }
                WhiteboardTool.Rectangle -> {
                    val s = st.start ?: continue
                    val e = st.end ?: continue
                    canvas.drawRect(minOf(s.x, e.x) * w, minOf(s.y, e.y) * h, maxOf(s.x, e.x) * w, maxOf(s.y, e.y) * h, paint)
                }
                WhiteboardTool.Ellipse -> {
                    val s = st.start ?: continue
                    val e = st.end ?: continue
                    val rect = android.graphics.RectF(minOf(s.x, e.x) * w, minOf(s.y, e.y) * h, maxOf(s.x, e.x) * w, maxOf(s.y, e.y) * h)
                    canvas.drawOval(rect, paint)
                }
                WhiteboardTool.Arrow -> {
                    val s = st.start ?: continue
                    val e = st.end ?: continue
                    val x1 = s.x * w
                    val y1 = s.y * h
                    val x2 = e.x * w
                    val y2 = e.y * h
                    canvas.drawLine(x1, y1, x2, y2, paint)
                    val angle = kotlin.math.atan2((y2 - y1).toDouble(), (x2 - x1).toDouble())
                    val head = 22.0
                    canvas.drawLine(x2, y2, (x2 - head * kotlin.math.cos(angle - 0.52)).toFloat(), (y2 - head * kotlin.math.sin(angle - 0.52)).toFloat(), paint)
                    canvas.drawLine(x2, y2, (x2 - head * kotlin.math.cos(angle + 0.52)).toFloat(), (y2 - head * kotlin.math.sin(angle + 0.52)).toFloat(), paint)
                }
                WhiteboardTool.Text -> {
                    val s = st.start ?: continue
                    paint.style = android.graphics.Paint.Style.FILL
                    paint.textSize = 28f
                    canvas.drawText(st.text ?: "", s.x * w, s.y * h + 28f, paint)
                }
                else -> Unit
            }
        }
        val dir = File(context.cacheDir, "whiteboard_exports").apply { mkdirs() }
        val file = File(dir, "whiteboard-p$pageNumber-${System.currentTimeMillis()}.png")
        FileOutputStream(file).use { out ->
            bitmap.compress(Bitmap.CompressFormat.PNG, 100, out)
        }
        val oldFiles = dir.listFiles { f -> f.isFile && f.name.endsWith(".png") }
            ?.sortedByDescending { it.lastModified() }
            ?: emptyList()
        if (oldFiles.size > 10) {
            oldFiles.drop(10).forEach { runCatching { it.delete() } }
        }
        return file
    } finally {
        bitmap.recycle()
    }
}

private fun toolIcon(tool: WhiteboardTool): ImageVector = when (tool) {
    WhiteboardTool.Pen -> Icons.Rounded.Edit
    WhiteboardTool.Highlighter -> Icons.Rounded.Brush
    WhiteboardTool.Line -> Icons.Rounded.Remove
    WhiteboardTool.Rectangle -> Icons.Rounded.CropSquare
    WhiteboardTool.Ellipse -> Icons.Rounded.RadioButtonUnchecked
    WhiteboardTool.Arrow -> Icons.Rounded.NorthEast
    WhiteboardTool.Text -> Icons.Rounded.Title
    WhiteboardTool.Eraser -> Icons.Rounded.Create
    WhiteboardTool.Laser -> Icons.Rounded.OpenWith
    WhiteboardTool.Pan -> Icons.Rounded.PanTool
}

private fun DrawScope.drawCanvasGrid(chalkboard: Boolean) {
    val dotColor = if (chalkboard) Color(0x1AFFFFFF) else Color(0xFFD5DDE6)
    val step = 22.dp.toPx()
    var x = step
    while (x < size.width) {
        var y = step
        while (y < size.height) {
            drawCircle(color = dotColor, radius = 1.2.dp.toPx(), center = Offset(x, y))
            y += step
        }
        x += step
    }
}

private fun isHit(s: WhiteboardStrokeUi, nx: Float, ny: Float): Boolean {
    val tol = 0.05f
    if (s.points.isNotEmpty()) {
        return s.points.any { hypot(it.x - nx, it.y - ny) < tol }
    }
    val st = s.start ?: return false
    val en = s.end ?: return hypot(st.x - nx, st.y - ny) < 0.14f
    return nx in (min(st.x, en.x) - tol)..(kotlin.math.max(st.x, en.x) + tol) &&
        ny in (min(st.y, en.y) - tol)..(kotlin.math.max(st.y, en.y) + tol)
}
