// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.whiteboard

import android.content.Context
import android.content.res.Configuration
import android.graphics.Bitmap
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.calculateCentroid
import androidx.compose.foundation.gestures.calculatePan
import androidx.compose.foundation.gestures.calculateZoom
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.displayCutout
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.union
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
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
import androidx.compose.material.icons.rounded.ScreenRotation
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
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.BlendMode
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.ImageBitmapConfig
import androidx.compose.ui.graphics.drawscope.CanvasDrawScope
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.input.pointer.positionChanged
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.LocalViewConfiguration
import androidx.compose.ui.text.TextMeasurer
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.LayoutDirection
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
import androidx.compose.ui.semantics.Role
import java.io.File
import java.io.FileOutputStream
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlin.math.hypot
import kotlin.math.min
import kotlin.math.roundToInt

private const val DEFAULT_WB_PAGE_WIDTH = 1920f
private const val DEFAULT_WB_PAGE_HEIGHT = 1080f
private const val MIN_WB_SCALE = 1f
private const val MAX_WB_SCALE = 4f
private const val MAX_OFFSCREEN_SIDE_PX = 1920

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
    onToggleOrientation: () -> Unit = {},
    onRestorePortrait: () -> Unit = {},
    onBack: () -> Unit,
    modifier: Modifier = Modifier,
    isProjectionCurrent: () -> Boolean = { true }
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current
    val composeDensity = LocalDensity.current
    val density = composeDensity.density
    val layoutDirection = LocalLayoutDirection.current
    val viewConfiguration = LocalViewConfiguration.current
    val textMeasurer = rememberTextMeasurer()
    val isLandscape = LocalConfiguration.current.orientation == Configuration.ORIENTATION_LANDSCAPE
    val initialLandscape = remember { isLandscape }
    val enteredLandscapeHereState = rememberSaveable { mutableStateOf(false) }
    var lastIsLandscape by rememberSaveable { mutableStateOf(isLandscape) }

    LaunchedEffect(Unit) { onOpenWhiteboardSession() }
    DisposableEffect(Unit) {
        onDispose {
            onCloseWhiteboardSession()
            if (enteredLandscapeHereState.value && !initialLandscape) {
                onRestorePortrait()
            }
        }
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
    val activePageW = (if (activeKernelPageIdx >= 0) kernelPages[activeKernelPageIdx].width else DEFAULT_WB_PAGE_WIDTH.toDouble())
        .coerceAtLeast(1.0)
        .toFloat()
    val activePageH = (if (activeKernelPageIdx >= 0) kernelPages[activeKernelPageIdx].height else DEFAULT_WB_PAGE_HEIGHT.toDouble())
        .coerceAtLeast(1.0)
        .toFloat()
    val effectiveLocked = if (wbState.connectedToKernel) wbState.isLocked else locked
    val canEditNow = if (wbState.connectedToKernel) {
        !wbState.isFrozen && wbState.canEdit && wbState.editTarget != null
    } else {
        wbState.canEdit && (wbState.canAdmin || !locked)
    }
    val totalPageCount = if (wbState.connectedToKernel) maxOf(1, kernelPages.size) else 3
    val displayPageNumber = if (activeKernelPageIdx >= 0) activeKernelPageIdx + 1 else currentPage + 1
    // Cancel the whole gesture, including text entry, on a page or permission
    // transition. A peer drawing on the same page keeps the gesture alive.
    val gesture = remember(wbState.connectedToKernel, wbState.editTarget, currentPage, canEditNow) { Any() }
    val latestGesture by rememberUpdatedState(gesture)
    val exportScope = rememberCoroutineScope()
    var exporting by remember { mutableStateOf(false) }
    val exportPage = remember(gesture, wbState.pageTarget, wbState.documentId, wbState.activePageId, wbState.activePageEpoch) { Any() }
    val latestExportPage by rememberUpdatedState(exportPage)
    var pendingTextPos by remember(gesture) { mutableStateOf<NormalizedPoint?>(null) }
    var pendingTextDraft by remember(gesture) { mutableStateOf("") }
    var draftStroke by remember(gesture) { mutableStateOf<WhiteboardStrokeUi?>(null) }
    val draftPoints = remember(gesture) { mutableListOf<NormalizedPoint>() }
    var draftRevision by remember(gesture) { mutableIntStateOf(0) }
    val committedCache = remember { CommittedWhiteboardCache() }
    DisposableEffect(committedCache) {
        onDispose { committedCache.release() }
    }

    LaunchedEffect(isLandscape) {
        if (lastIsLandscape != isLandscape) {
            canvasScale = MIN_WB_SCALE
            canvasOffsetX = 0f
            canvasOffsetY = 0f
            lastIsLandscape = isLandscape
        }
    }

    val stagePadPx = (if (isLandscape) 6f else 10f) * density
    val outerInsets = if (isLandscape) {
        WindowInsets.displayCutout
            .only(WindowInsetsSides.Top + WindowInsetsSides.Horizontal)
            .union(WindowInsets.navigationBars.only(WindowInsetsSides.Horizontal + WindowInsetsSides.Bottom))
    } else {
        WindowInsets.statusBars
            .union(WindowInsets.navigationBars)
            .union(WindowInsets.displayCutout.only(WindowInsetsSides.Horizontal))
    }

    Column(
        modifier = modifier
            .fillMaxSize()
            .background(p.bg)
            .windowInsetsPadding(outerInsets)
    ) {
        // Top collaboration action bar
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .background(p.surface)
                .padding(horizontal = 8.dp, vertical = if (isLandscape) 3.dp else 6.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(4.dp)
        ) {
            Row(
                modifier = Modifier.weight(1f),
                verticalAlignment = Alignment.CenterVertically
            ) {
                IconButton(
                    onClick = onBack,
                    modifier = Modifier.size(if (isLandscape) 32.dp else 34.dp)
                ) {
                    Icon(Icons.Rounded.ChevronLeft, contentDescription = tr(S.wb_back_cd), tint = p.text)
                }
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = tr(S.wb_title),
                        color = p.text,
                        fontWeight = FontWeight.Bold,
                        fontSize = if (isLandscape) 13.sp else 14.sp,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                    if (!isLandscape) {
                        Text(
                            text = when {
                                effectiveLocked && canEditNow -> tr(S.wb_subtitle_locked_host)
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
            }

            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(3.dp)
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
                    modifier = Modifier.size(32.dp)
                ) {
                    Icon(Icons.Rounded.Undo, contentDescription = tr(S.wb_undo_cd), tint = p.text, modifier = Modifier.size(18.dp))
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
                    modifier = Modifier.size(32.dp)
                ) {
                    Icon(Icons.Rounded.Redo, contentDescription = tr(S.wb_redo_cd), tint = p.text, modifier = Modifier.size(18.dp))
                }
                IconButton(
                    onClick = {
                        if (wbState.connectedToKernel) {
                            if (wbState.canAdmin) {
                                onSetLocked(!effectiveLocked)
                            } else {
                                toastMsg = AppStrings.get(S.wb_err_only_host_lock)
                            }
                        } else if (wbState.canAdmin) {
                            locked = !locked
                        }
                    },
                    modifier = Modifier.size(32.dp)
                ) {
                    Icon(
                        if (effectiveLocked) Icons.Rounded.Lock else Icons.Rounded.LockOpen,
                        contentDescription = tr(S.wb_lock_cd),
                        tint = if (effectiveLocked) p.warning else p.text,
                        modifier = Modifier.size(18.dp)
                    )
                }
                Row(
                    modifier = Modifier
                        .clip(RoundedCornerShape(999.dp))
                        .background(if (isLandscape) p.accent else p.surfaceAlt)
                        .border(1.dp, if (isLandscape) p.accent else p.border, RoundedCornerShape(999.dp))
                        .clickable {
                            if (!isLandscape && !initialLandscape) {
                                enteredLandscapeHereState.value = true
                            }
                            onToggleOrientation()
                        }
                        .padding(horizontal = 8.dp, vertical = 4.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(3.dp)
                ) {
                    Icon(
                        Icons.Rounded.ScreenRotation,
                        contentDescription = tr(S.wb_orientation_cd),
                        tint = if (isLandscape) Color.White else p.text,
                        modifier = Modifier.size(13.dp)
                    )
                    Text(
                        text = tr(if (isLandscape) S.wb_portrait_btn else S.wb_landscape_btn),
                        color = if (isLandscape) Color.White else p.text,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Bold,
                        maxLines = 1,
                        softWrap = false
                    )
                }
                Box(
                    modifier = Modifier
                        .clip(RoundedCornerShape(999.dp))
                        .background(p.accentSoft)
                        .clickable(enabled = !exporting, role = Role.Button) {
                            if (exporting || exportPage !== latestExportPage || !isProjectionCurrent()) return@clickable
                            val snapshot = (if (wbState.connectedToKernel) kernelPageStrokes.orEmpty() else currentList).toList()
                            val chalkboard = chalkboardMode
                            val app = context.applicationContext
                            exporting = true
                            exportScope.launch {
                                try {
                                    deliverWhiteboardExport(
                                        render = {
                                            exportWhiteboardPagePng(
                                                app, displayPageNumber, snapshot, chalkboard,
                                                activePageW.toDouble(), activePageH.toDouble()
                                            )
                                        },
                                        isCurrent = { exportPage === latestExportPage && isProjectionCurrent() },
                                        deliver = { file, sizeKb ->
                                            toastMsg = onExportWhiteboardFile?.invoke(file)
                                                ?: AppStrings.get(S.wb_export_success, displayPageNumber, file.name, sizeKb)
                                        }
                                    )
                                } catch (ex: CancellationException) {
                                    throw ex
                                } catch (ex: Exception) {
                                    if (exportPage === latestExportPage && isProjectionCurrent()) {
                                        toastMsg = AppStrings.get(S.wb_export_failed, ex.message ?: ex.javaClass.simpleName)
                                    }
                                } finally {
                                    exporting = false
                                }
                            }
                        }
                        .padding(horizontal = 9.dp, vertical = 4.dp)
                ) {
                    Text(
                        text = tr(S.wb_export_btn),
                        color = p.accent,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Bold,
                        maxLines = 1,
                        softWrap = false
                    )
                }
            }
        }

        val latestTool by rememberUpdatedState(activeTool)
        val latestColor by rememberUpdatedState(activeColor)
        val latestStrokeWidthDp by rememberUpdatedState(strokeWidthDp)
        val latestCanEditNow by rememberUpdatedState(canEditNow)
        val latestEffectiveLocked by rememberUpdatedState(effectiveLocked)
        val latestConnected by rememberUpdatedState(wbState.connectedToKernel)
        val latestKernelStrokes by rememberUpdatedState(kernelPageStrokes)
        val latestCurrentList by rememberUpdatedState(currentList)
        val latestCurrentRedo by rememberUpdatedState(currentRedo)
        val latestStageSize by rememberUpdatedState(stageSize)
        val latestPageW by rememberUpdatedState(activePageW)
        val latestPageH by rememberUpdatedState(activePageH)
        val latestStagePadPx by rememberUpdatedState(stagePadPx)
        val latestOnSubmitStroke by rememberUpdatedState(onSubmitStroke)
        val latestOnEraseObject by rememberUpdatedState(onEraseObject)

        // Aspect-preserving canvas stage with anytime 2-finger pinch zoom & pan + single-finger drawing
        Box(
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth()
                .clipToBounds()
                .background(if (chalkboardMode) Color(0xFF070B12) else p.surfaceAlt)
                .onSizeChanged { stageSize = it }
                .pointerInput(gesture) {
                    awaitEachGesture {
                        val firstDown = awaitFirstDown(requireUnconsumed = false)
                        if (gesture !== latestGesture) return@awaitEachGesture
                        val submit = latestOnSubmitStroke
                        val erase = latestOnEraseObject
                        val stageW = maxOf(1, latestStageSize.width).toFloat()
                        val stageH = maxOf(1, latestStageSize.height).toFloat()
                        val padPx = latestStagePadPx
                        val pageW = latestPageW
                        val pageH = latestPageH
                        val toolAtDown = latestTool
                        val canEditAtDown = latestCanEditNow
                        val lockedAtDown = latestEffectiveLocked
                        val initialRect = computeWhiteboardPageRect(
                            stageW = stageW,
                            stageH = stageH,
                            pageW = pageW,
                            pageH = pageH,
                            scale = canvasScale,
                            offsetX = canvasOffsetX,
                            offsetY = canvasOffsetY,
                            padPx = padPx
                        )
                        val downNorm = toNormalizedPagePoint(firstDown.position, initialRect, clamp = false)
                        val eraserTolPx = 18f * density
                        val erasedInGesture = mutableSetOf<String>()

                        var multiTouchActive = false
                        var movedBeyondSlop = false
                        var drawingActive = false
                        var toastShown = false

                        val isDrawingTool = toolAtDown != WhiteboardTool.Pan &&
                            toolAtDown != WhiteboardTool.Eraser &&
                            toolAtDown != WhiteboardTool.Text
                        if (isDrawingTool && canEditAtDown && downNorm != null) {
                            val isFreehand = toolAtDown == WhiteboardTool.Pen ||
                                toolAtDown == WhiteboardTool.Highlighter ||
                                toolAtDown == WhiteboardTool.Laser
                            draftPoints.clear()
                            if (isFreehand) draftPoints.add(downNorm)
                            draftStroke = if (isFreehand) {
                                WhiteboardStrokeUi(
                                    id = "d-${System.currentTimeMillis()}",
                                    tool = toolAtDown,
                                    colorArgb = latestColor,
                                    strokeWidthDp = latestStrokeWidthDp,
                                    points = emptyList()
                                )
                            } else {
                                WhiteboardStrokeUi(
                                    id = "d-${System.currentTimeMillis()}",
                                    tool = toolAtDown,
                                    colorArgb = latestColor,
                                    strokeWidthDp = latestStrokeWidthDp,
                                    start = downNorm,
                                    end = downNorm
                                )
                            }
                            draftRevision++
                            drawingActive = true
                        }

                        do {
                            val event = awaitPointerEvent(PointerEventPass.Main)
                            if (gesture !== latestGesture) return@awaitEachGesture
                            val pressed = event.changes.filter { it.pressed }

                            if (pressed.size >= 2) {
                                if (!multiTouchActive) {
                                    multiTouchActive = true
                                    if (drawingActive || draftStroke != null) {
                                        drawingActive = false
                                        draftPoints.clear()
                                        draftStroke = null
                                        draftRevision++
                                    }
                                }
                                val zoomChange = event.calculateZoom()
                                val panChange = event.calculatePan()
                                val centroid = event.calculateCentroid(useCurrent = true)
                                val fx = if (centroid != Offset.Unspecified) centroid.x else stageW / 2f
                                val fy = if (centroid != Offset.Unspecified) centroid.y else stageH / 2f
                                val curScale = canvasScale
                                val curOffX = canvasOffsetX
                                val curOffY = canvasOffsetY
                                val nextScale = (curScale * zoomChange).coerceIn(MIN_WB_SCALE, MAX_WB_SCALE)
                                if (nextScale <= 1.01f) {
                                    canvasScale = MIN_WB_SCALE
                                    canvasOffsetX = 0f
                                    canvasOffsetY = 0f
                                } else {
                                    val ratio = nextScale / curScale.coerceAtLeast(MIN_WB_SCALE)
                                    val (maxX, maxY) = computeMaxPan(stageW, stageH, pageW, pageH, nextScale, padPx)
                                    val rawOx = (curOffX + stageW / 2f - fx) * ratio + fx - stageW / 2f + panChange.x
                                    val rawOy = (curOffY + stageH / 2f - fy) * ratio + fy - stageH / 2f + panChange.y
                                    canvasScale = nextScale
                                    canvasOffsetX = rawOx.coerceIn(-maxX, maxX)
                                    canvasOffsetY = rawOy.coerceIn(-maxY, maxY)
                                }
                                event.changes.forEach { ch ->
                                    if (ch.positionChanged() || ch.pressed) ch.consume()
                                }
                            } else if (pressed.size == 1 && !multiTouchActive) {
                                val ch = pressed.first()
                                if (!movedBeyondSlop && (ch.position - firstDown.position).getDistance() > viewConfiguration.touchSlop) {
                                    movedBeyondSlop = true
                                }
                                if (toolAtDown == WhiteboardTool.Pan) {
                                    val step = ch.position - ch.previousPosition
                                    if (step != Offset.Zero) {
                                        val (maxX, maxY) = computeMaxPan(stageW, stageH, pageW, pageH, canvasScale, padPx)
                                        canvasOffsetX = (canvasOffsetX + step.x).coerceIn(-maxX, maxX)
                                        canvasOffsetY = (canvasOffsetY + step.y).coerceIn(-maxY, maxY)
                                        ch.consume()
                                    }
                                } else if (toolAtDown == WhiteboardTool.Eraser) {
                                    if (canEditAtDown && movedBeyondSlop) {
                                        val rectNow = computeWhiteboardPageRect(stageW, stageH, pageW, pageH, canvasScale, canvasOffsetX, canvasOffsetY, padPx)
                                        toNormalizedPagePoint(ch.position, rectNow, clamp = false)?.let { pt ->
                                            val sourceList = if (latestConnected) latestKernelStrokes.orEmpty() else latestCurrentList
                                            val hit = sourceList.lastOrNull {
                                                !erasedInGesture.contains(it.id) && isHit(it, pt.x, pt.y, rectNow, eraserTolPx)
                                            }
                                            if (hit != null) {
                                                erasedInGesture.add(hit.id)
                                                if (latestConnected) {
                                                    erase(hit.id)
                                                } else {
                                                    latestCurrentList.remove(hit)
                                                    latestCurrentRedo.add(hit)
                                                }
                                            }
                                        }
                                        ch.consume()
                                    } else if (!canEditAtDown && movedBeyondSlop && !toastShown && downNorm != null) {
                                        toastShown = true
                                        toastMsg = AppStrings.get(if (lockedAtDown) S.wb_err_locked_edit else S.wb_err_readonly_mode)
                                    }
                                } else if (drawingActive) {
                                    val rectNow = computeWhiteboardPageRect(stageW, stageH, pageW, pageH, canvasScale, canvasOffsetX, canvasOffsetY, padPx)
                                    val pt = toNormalizedPagePoint(ch.position, rectNow, clamp = true)
                                    val d = draftStroke
                                    if (pt != null && d != null) {
                                        if (d.tool == WhiteboardTool.Pen || d.tool == WhiteboardTool.Highlighter || d.tool == WhiteboardTool.Laser) {
                                            val lastPt = draftPoints.lastOrNull()
                                            if (lastPt == null || hypot((pt.x - lastPt.x) * rectNow.width, (pt.y - lastPt.y) * rectNow.height) >= 1.5f) {
                                                draftPoints.add(pt)
                                                draftRevision++
                                            }
                                        } else {
                                            draftStroke = d.copy(end = pt)
                                        }
                                    }
                                    ch.consume()
                                } else if (!canEditAtDown && movedBeyondSlop && toolAtDown != WhiteboardTool.Text && !toastShown && downNorm != null) {
                                    toastShown = true
                                    toastMsg = AppStrings.get(if (lockedAtDown) S.wb_err_locked_draw else S.wb_err_readonly_mode)
                                }
                            }
                        } while (event.changes.any { it.pressed })

                        if (!multiTouchActive) {
                            if (drawingActive) {
                                val d = draftStroke
                                val isFreehand = d != null && (d.tool == WhiteboardTool.Pen || d.tool == WhiteboardTool.Highlighter || d.tool == WhiteboardTool.Laser)
                                val finalized = if (d == null) null else if (isFreehand) d.copy(points = draftPoints.toList()) else d
                                draftPoints.clear()
                                draftStroke = null
                                draftRevision++
                                if (finalized != null && finalized.tool != WhiteboardTool.Laser) {
                                    if (!latestConnected) {
                                        latestCurrentList.add(finalized)
                                        latestCurrentRedo.clear()
                                    } else {
                                        submit(finalized)
                                    }
                                }
                            } else if (!movedBeyondSlop && downNorm != null) {
                                if (!canEditAtDown && toolAtDown != WhiteboardTool.Pan) {
                                    if (!toastShown) {
                                        toastMsg = AppStrings.get(if (lockedAtDown) S.wb_err_locked_edit else S.wb_err_readonly_mode)
                                    }
                                } else if (toolAtDown == WhiteboardTool.Text) {
                                    pendingTextPos = downNorm
                                    pendingTextDraft = ""
                                } else if (toolAtDown == WhiteboardTool.Eraser) {
                                    val rectNow = computeWhiteboardPageRect(stageW, stageH, pageW, pageH, canvasScale, canvasOffsetX, canvasOffsetY, padPx)
                                    val sourceList = if (latestConnected) latestKernelStrokes.orEmpty() else latestCurrentList
                                    val hit = sourceList.lastOrNull { isHit(it, downNorm.x, downNorm.y, rectNow, eraserTolPx) }
                                    if (hit != null) {
                                        if (latestConnected) {
                                            erase(hit.id)
                                        } else {
                                            latestCurrentList.remove(hit)
                                            latestCurrentRedo.add(hit)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
        ) {
            val defaultAnnotationText = tr(S.wb_default_annotation_text)
            Canvas(modifier = Modifier.fillMaxSize()) {
                val pageRect = computeWhiteboardPageRect(
                    stageW = size.width,
                    stageH = size.height,
                    pageW = activePageW,
                    pageH = activePageH,
                    scale = canvasScale,
                    offsetX = canvasOffsetX,
                    offsetY = canvasOffsetY,
                    padPx = stagePadPx
                )
                drawRect(
                    color = if (chalkboardMode) Color(0xFF070B12) else p.surfaceAlt,
                    topLeft = Offset.Zero,
                    size = size
                )
                if (pageRect.width > 1f && pageRect.height > 1f) {
                    val displayed = if (wbState.connectedToKernel) kernelPageStrokes.orEmpty() else currentList
                    val pageKey = if (wbState.connectedToKernel) {
                        val activePage = if (activeKernelPageIdx >= 0) kernelPages[activeKernelPageIdx] else null
                        "k:${wbState.documentId}:${activePage?.pageId ?: wbState.activePageId}:${activePage?.pageEpoch ?: wbState.activePageEpoch}"
                    } else {
                        "local:$currentPage"
                    }
                    val targetOffscreenSize = computeOffscreenBitmapSize(
                        pageWidth = activePageW,
                        pageHeight = activePageH,
                        stageWidth = size.width,
                        stageHeight = size.height,
                        padPx = stagePadPx
                    )
                    val committedBitmap = committedCache.syncAndGetBitmap(
                        strokes = displayed,
                        isMutableStateList = !wbState.connectedToKernel,
                        pageKey = pageKey,
                        chalkboardMode = chalkboardMode,
                        targetSize = targetOffscreenSize,
                        composeDensity = composeDensity,
                        layoutDirection = layoutDirection,
                        textMeasurer = textMeasurer,
                        defaultAnnotationText = defaultAnnotationText
                    )
                    drawRect(
                        color = if (chalkboardMode) Color(0xFF111822) else Color.White,
                        topLeft = Offset(pageRect.left, pageRect.top),
                        size = Size(pageRect.width, pageRect.height)
                    )
                    clipRect(
                        left = pageRect.left,
                        top = pageRect.top,
                        right = pageRect.right,
                        bottom = pageRect.bottom
                    ) {
                        if (committedBitmap != null) {
                            drawImage(
                                image = committedBitmap,
                                srcOffset = IntOffset.Zero,
                                srcSize = IntSize(committedBitmap.width, committedBitmap.height),
                                dstOffset = IntOffset(pageRect.left.roundToInt(), pageRect.top.roundToInt()),
                                dstSize = IntSize(
                                    pageRect.width.roundToInt().coerceAtLeast(1),
                                    pageRect.height.roundToInt().coerceAtLeast(1)
                                ),
                                filterQuality = FilterQuality.High
                            )
                        } else {
                            drawCanvasGrid(chalkboardMode, pageRect)
                            drawWhiteboardStrokeList(
                                strokes = displayed,
                                pageRect = pageRect,
                                chalkboardMode = chalkboardMode,
                                textMeasurer = textMeasurer,
                                defaultAnnotationText = defaultAnnotationText
                            )
                        }
                        val activeDraftRevision = draftRevision
                        draftStroke?.let { d ->
                            val isFreehand = d.tool == WhiteboardTool.Pen ||
                                d.tool == WhiteboardTool.Highlighter ||
                                d.tool == WhiteboardTool.Laser
                            if (activeDraftRevision >= 0) {
                                val pointMapper = { pt: NormalizedPoint ->
                                    Offset(
                                        pageRect.left + pt.x * pageRect.width,
                                        pageRect.top + pt.y * pageRect.height
                                    )
                                }
                                val pageMinDimDp = minOf(pageRect.width, pageRect.height) / density.coerceAtLeast(1f)
                                val strokeScale = (pageMinDimDp / 360f).coerceAtLeast(0.35f)
                                drawVectorStroke(
                                    stroke = d,
                                    color = Color(resolveWhiteboardInkArgb(d.colorArgb, chalkboardMode)),
                                    textMeasurer = textMeasurer,
                                    pointsOverride = if (isFreehand) draftPoints else null,
                                    pointMapper = pointMapper,
                                    strokeScale = strokeScale,
                                    highlightMultiplier = 3.5f,
                                    highlightAlpha = 0.34f,
                                    textFontSp = 22f,
                                    defaultText = defaultAnnotationText
                                )
                            }
                        }
                    }
                    drawRect(
                        color = if (chalkboardMode) Color(0xFF2B3B52) else Color(0xFFCBD5E1),
                        topLeft = Offset(pageRect.left, pageRect.top),
                        size = Size(pageRect.width, pageRect.height),
                        style = Stroke(width = 1.2f * density)
                    )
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
                if (totalPageCount > 1) {
                    LazyRow(
                        modifier = Modifier.widthIn(max = 128.dp),
                        horizontalArrangement = Arrangement.spacedBy(4.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        items(totalPageCount, key = { it }) { pageIdx ->
                            val isSelected = pageIdx == (displayPageNumber - 1)
                            Box(
                                modifier = Modifier
                                    .clip(RoundedCornerShape(999.dp))
                                    .background(if (isSelected) Color(0xFF0D7A67) else Color(0x28FFFFFF))
                                    .clickable {
                                        if (wbState.connectedToKernel && kernelPages.isNotEmpty()) {
                                            if (wbState.canAdmin) {
                                                val target = kernelPages.getOrNull(pageIdx)
                                                if (target != null) onSelectPage(target.pageId)
                                            } else {
                                                toastMsg = AppStrings.get(S.wb_err_only_host_switch_page)
                                            }
                                        } else {
                                            currentPage = pageIdx
                                        }
                                    }
                                    .padding(horizontal = 7.dp, vertical = 2.dp)
                            ) {
                                Text(
                                    text = "${pageIdx + 1}",
                                    color = Color.White,
                                    fontSize = 10.5.sp,
                                    fontWeight = if (isSelected) FontWeight.Bold else FontWeight.Medium
                                )
                            }
                        }
                    }
                } else {
                    Text("$displayPageNumber / $totalPageCount", color = Color.White, fontSize = 11.5.sp, fontWeight = FontWeight.Bold)
                }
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

        }

        // Bottom tool dock (compact single-row in landscape; 2-row card in portrait; never overlaps the page stage)
        Surface(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = if (isLandscape) 8.dp else 10.dp, vertical = if (isLandscape) 4.dp else 6.dp),
            shape = RoundedCornerShape(if (isLandscape) 14.dp else 18.dp),
            color = p.surface,
            border = BorderStroke(1.dp, p.border),
            shadowElevation = 6.dp
        ) {
            if (isLandscape) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .horizontalScroll(rememberScrollState())
                        .padding(horizontal = 8.dp, vertical = 4.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(5.dp)
                ) {
                    WhiteboardTool.entries.forEach { tool ->
                        val selected = activeTool == tool
                        Box(
                            modifier = Modifier
                                .size(30.dp)
                                .clip(RoundedCornerShape(8.dp))
                                .background(if (selected) p.accentSoft else Color.Transparent)
                                .border(1.dp, if (selected) p.accent else Color.Transparent, RoundedCornerShape(8.dp))
                                .clickable { activeTool = tool },
                            contentAlignment = Alignment.Center
                        ) {
                            Icon(
                                toolIcon(tool),
                                contentDescription = tool.label,
                                tint = if (selected) p.accent else p.textSub,
                                modifier = Modifier.size(16.dp)
                            )
                        }
                    }
                    Box(modifier = Modifier.width(1.dp).height(20.dp).background(p.border))
                    INK_PALETTE.forEach { hex ->
                        val selected = activeColor == hex
                        val displayHex = if (chalkboardMode && hex == 0xFF1F2329L) 0xFFF8FAFC else hex
                        Box(
                            modifier = Modifier
                                .size(18.dp)
                                .clip(CircleShape)
                                .background(Color(displayHex))
                                .border(if (selected) 2.dp else 1.dp, if (selected) p.accent else Color.White, CircleShape)
                                .clickable { activeColor = hex }
                        )
                    }
                    Box(modifier = Modifier.width(1.dp).height(20.dp).background(p.border))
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
                                .padding(horizontal = 6.dp, vertical = 2.dp)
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
                        Icon(Icons.Rounded.Delete, contentDescription = tr(S.wb_clear_cd), tint = p.danger, modifier = Modifier.size(16.dp))
                    }
                }
            } else {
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
                                val displayHex = if (chalkboardMode && hex == 0xFF1F2329L) 0xFFF8FAFC else hex
                                Box(
                                    modifier = Modifier
                                        .size(20.dp)
                                        .clip(CircleShape)
                                        .background(Color(displayHex))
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
                    if (gesture !== latestGesture || !canEditNow) return@TextButton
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

private data class WhiteboardPageRect(
    val left: Float,
    val top: Float,
    val width: Float,
    val height: Float
) {
    val right: Float get() = left + width
    val bottom: Float get() = top + height
}

internal enum class WhiteboardCacheAction {
    Hit,
    Append,
    Rebuild
}

internal data class WhiteboardCachePlan(
    val action: WhiteboardCacheAction,
    val appendFromIndex: Int = 0
)

internal fun computeOffscreenBitmapSize(
    pageWidth: Float,
    pageHeight: Float,
    stageWidth: Float,
    stageHeight: Float,
    padPx: Float
): IntSize {
    if (stageWidth <= 1f || stageHeight <= 1f) return IntSize.Zero
    val safePW = pageWidth.coerceAtLeast(1f)
    val safePH = pageHeight.coerceAtLeast(1f)
    val (baseW, baseH) = computeBasePageSize(stageWidth, stageHeight, safePW, safePH, padPx)
    val desiredMaxDim = (maxOf(baseW, baseH) * 2f).coerceIn(64f, MAX_OFFSCREEN_SIDE_PX.toFloat())
    val scale = minOf(desiredMaxDim / safePW, desiredMaxDim / safePH)
    val w = (safePW * scale).roundToInt().coerceIn(64, MAX_OFFSCREEN_SIDE_PX)
    val h = (safePH * scale).roundToInt().coerceIn(64, MAX_OFFSCREEN_SIDE_PX)
    return IntSize(w, h)
}

internal class CommittedWhiteboardCache {
    private val drawScope = CanvasDrawScope()
    private var bitmap: ImageBitmap? = null
    private var offscreenCanvas: androidx.compose.ui.graphics.Canvas? = null
    private val cachedStrokes = ArrayList<WhiteboardStrokeUi>()
    private var lastImmutableListRef: List<WhiteboardStrokeUi>? = null
    private var cachedWidthPx: Int = 0
    private var cachedHeightPx: Int = 0
    private var cachedPageKey: String = ""
    private var cachedChalkboard: Boolean = false
    private var cachedDensity: Float = 0f
    private var cachedFontScale: Float = 0f
    private var cachedDefaultText: String = ""

    fun syncAndGetBitmap(
        strokes: List<WhiteboardStrokeUi>,
        isMutableStateList: Boolean,
        pageKey: String,
        chalkboardMode: Boolean,
        targetSize: IntSize,
        composeDensity: Density,
        layoutDirection: LayoutDirection,
        textMeasurer: TextMeasurer,
        defaultAnnotationText: String
    ): ImageBitmap? {
        if (targetSize.width <= 1 || targetSize.height <= 1) return null

        val plan = planUpdate(
            strokes = strokes,
            isMutableStateList = isMutableStateList,
            pageKey = pageKey,
            chalkboardMode = chalkboardMode,
            targetSize = targetSize,
            composeDensity = composeDensity,
            defaultAnnotationText = defaultAnnotationText
        )

        when (plan.action) {
            WhiteboardCacheAction.Hit -> return bitmap
            WhiteboardCacheAction.Append -> {
                val targetBitmap = bitmap ?: return null
                val targetCanvas = offscreenCanvas ?: return null
                val offRect = WhiteboardPageRect(0f, 0f, cachedWidthPx.toFloat(), cachedHeightPx.toFloat())
                val delta = strokes.subList(plan.appendFromIndex, strokes.size)
                drawScope.draw(
                    density = composeDensity,
                    layoutDirection = layoutDirection,
                    canvas = targetCanvas,
                    size = Size(cachedWidthPx.toFloat(), cachedHeightPx.toFloat())
                ) {
                    drawWhiteboardStrokeList(
                        strokes = delta,
                        pageRect = offRect,
                        chalkboardMode = chalkboardMode,
                        textMeasurer = textMeasurer,
                        defaultAnnotationText = defaultAnnotationText
                    )
                }
                for (i in plan.appendFromIndex until strokes.size) {
                    cachedStrokes.add(strokes[i])
                }
                lastImmutableListRef = if (isMutableStateList) null else strokes
                return targetBitmap
            }
            WhiteboardCacheAction.Rebuild -> {
                val sizeChanged = bitmap == null ||
                    offscreenCanvas == null ||
                    cachedWidthPx != targetSize.width ||
                    cachedHeightPx != targetSize.height
                val targetBitmap: ImageBitmap
                val targetCanvas: androidx.compose.ui.graphics.Canvas
                if (sizeChanged) {
                    targetBitmap = ImageBitmap(
                        width = targetSize.width,
                        height = targetSize.height,
                        config = ImageBitmapConfig.Argb8888
                    )
                    targetCanvas = androidx.compose.ui.graphics.Canvas(targetBitmap)
                    bitmap = targetBitmap
                    offscreenCanvas = targetCanvas
                } else {
                    targetBitmap = bitmap!!
                    targetCanvas = offscreenCanvas!!
                }

                val wF = targetSize.width.toFloat()
                val hF = targetSize.height.toFloat()
                val offRect = WhiteboardPageRect(0f, 0f, wF, hF)
                val bgColor = if (chalkboardMode) Color(0xFF111822) else Color.White
                drawScope.draw(
                    density = composeDensity,
                    layoutDirection = layoutDirection,
                    canvas = targetCanvas,
                    size = Size(wF, hF)
                ) {
                    drawRect(
                        color = bgColor,
                        topLeft = Offset.Zero,
                        size = Size(wF, hF),
                        blendMode = BlendMode.Src
                    )
                    drawCanvasGrid(chalkboardMode, offRect)
                    drawWhiteboardStrokeList(
                        strokes = strokes,
                        pageRect = offRect,
                        chalkboardMode = chalkboardMode,
                        textMeasurer = textMeasurer,
                        defaultAnnotationText = defaultAnnotationText
                    )
                }

                cachedStrokes.clear()
                cachedStrokes.addAll(strokes)
                lastImmutableListRef = if (isMutableStateList) null else strokes
                cachedWidthPx = targetSize.width
                cachedHeightPx = targetSize.height
                cachedPageKey = pageKey
                cachedChalkboard = chalkboardMode
                cachedDensity = composeDensity.density
                cachedFontScale = composeDensity.fontScale
                cachedDefaultText = defaultAnnotationText
                return targetBitmap
            }
        }
    }

    internal fun planUpdate(
        strokes: List<WhiteboardStrokeUi>,
        isMutableStateList: Boolean,
        pageKey: String,
        chalkboardMode: Boolean,
        targetSize: IntSize,
        composeDensity: Density,
        defaultAnnotationText: String
    ): WhiteboardCachePlan {
        if (bitmap == null ||
            offscreenCanvas == null ||
            cachedWidthPx != targetSize.width ||
            cachedHeightPx != targetSize.height ||
            cachedPageKey != pageKey ||
            cachedChalkboard != chalkboardMode ||
            cachedDensity != composeDensity.density ||
            cachedFontScale != composeDensity.fontScale ||
            cachedDefaultText != defaultAnnotationText
        ) {
            return WhiteboardCachePlan(WhiteboardCacheAction.Rebuild)
        }

        if (!isMutableStateList && lastImmutableListRef === strokes) {
            return WhiteboardCachePlan(WhiteboardCacheAction.Hit)
        }

        val prevSize = cachedStrokes.size
        val nextSize = strokes.size
        if (nextSize < prevSize) {
            return WhiteboardCachePlan(WhiteboardCacheAction.Rebuild)
        }

        for (i in 0 until prevSize) {
            val prev = cachedStrokes[i]
            val next = strokes[i]
            if (prev !== next && prev != next) {
                return WhiteboardCachePlan(WhiteboardCacheAction.Rebuild)
            }
        }

        return if (nextSize == prevSize) {
            lastImmutableListRef = if (isMutableStateList) null else strokes
            WhiteboardCachePlan(WhiteboardCacheAction.Hit)
        } else {
            WhiteboardCachePlan(WhiteboardCacheAction.Append, appendFromIndex = prevSize)
        }
    }

    fun release() {
        bitmap = null
        offscreenCanvas = null
        cachedStrokes.clear()
        lastImmutableListRef = null
        cachedWidthPx = 0
        cachedHeightPx = 0
        cachedPageKey = ""
    }
}

private fun DrawScope.drawWhiteboardStrokeList(
    strokes: List<WhiteboardStrokeUi>,
    pageRect: WhiteboardPageRect,
    chalkboardMode: Boolean,
    textMeasurer: TextMeasurer,
    defaultAnnotationText: String
) {
    val pointMapper = { pt: NormalizedPoint ->
        Offset(
            pageRect.left + pt.x * pageRect.width,
            pageRect.top + pt.y * pageRect.height
        )
    }
    val pageMinDimDp = minOf(pageRect.width, pageRect.height) / density.coerceAtLeast(1f)
    val strokeScale = (pageMinDimDp / 360f).coerceAtLeast(0.35f)
    for (i in strokes.indices) {
        val stItem = strokes[i]
        drawVectorStroke(
            stroke = stItem,
            color = Color(resolveWhiteboardInkArgb(stItem.colorArgb, chalkboardMode)),
            textMeasurer = textMeasurer,
            pointMapper = pointMapper,
            strokeScale = strokeScale,
            highlightMultiplier = 3.5f,
            highlightAlpha = 0.34f,
            textFontSp = 22f,
            defaultText = defaultAnnotationText
        )
    }
}

private fun computeBasePageSize(
    stageW: Float,
    stageH: Float,
    pageW: Float,
    pageH: Float,
    padPx: Float
): Pair<Float, Float> {
    val availW = (stageW - padPx * 2f).coerceAtLeast(1f)
    val availH = (stageH - padPx * 2f).coerceAtLeast(1f)
    val safePageW = pageW.coerceAtLeast(1f)
    val safePageH = pageH.coerceAtLeast(1f)
    val fit = min(availW / safePageW, availH / safePageH)
    return Pair(safePageW * fit, safePageH * fit)
}

private fun computeMaxPan(
    stageW: Float,
    stageH: Float,
    pageW: Float,
    pageH: Float,
    scale: Float,
    padPx: Float
): Pair<Float, Float> {
    val (baseW, baseH) = computeBasePageSize(stageW, stageH, pageW, pageH, padPx)
    val scaledW = baseW * scale.coerceAtLeast(MIN_WB_SCALE)
    val scaledH = baseH * scale.coerceAtLeast(MIN_WB_SCALE)
    val maxX = maxOf(0f, (scaledW - stageW) / 2f + padPx)
    val maxY = maxOf(0f, (scaledH - stageH) / 2f + padPx)
    return Pair(maxX, maxY)
}

private fun computeWhiteboardPageRect(
    stageW: Float,
    stageH: Float,
    pageW: Float,
    pageH: Float,
    scale: Float,
    offsetX: Float,
    offsetY: Float,
    padPx: Float
): WhiteboardPageRect {
    val safeScale = scale.coerceIn(MIN_WB_SCALE, MAX_WB_SCALE)
    val (baseW, baseH) = computeBasePageSize(stageW, stageH, pageW, pageH, padPx)
    val scaledW = baseW * safeScale
    val scaledH = baseH * safeScale
    val maxX = maxOf(0f, (scaledW - stageW) / 2f + padPx)
    val maxY = maxOf(0f, (scaledH - stageH) / 2f + padPx)
    val clampedX = offsetX.coerceIn(-maxX, maxX)
    val clampedY = offsetY.coerceIn(-maxY, maxY)
    return WhiteboardPageRect(
        left = (stageW - scaledW) / 2f + clampedX,
        top = (stageH - scaledH) / 2f + clampedY,
        width = scaledW,
        height = scaledH
    )
}

private fun toNormalizedPagePoint(
    pos: Offset,
    pageRect: WhiteboardPageRect,
    clamp: Boolean
): NormalizedPoint? {
    if (pageRect.width <= 1f || pageRect.height <= 1f) return null
    val rawX = (pos.x - pageRect.left) / pageRect.width
    val rawY = (pos.y - pageRect.top) / pageRect.height
    if (!clamp && (rawX < 0f || rawX > 1f || rawY < 0f || rawY > 1f)) {
        return null
    }
    return NormalizedPoint(rawX.coerceIn(0f, 1f), rawY.coerceIn(0f, 1f))
}

// The background writer owns its output until the current page accepts
// it. Cancellation can also arrive while switching back to the UI thread.
internal suspend fun deliverWhiteboardExport(
    render: () -> File,
    isCurrent: () -> Boolean,
    deliver: (File, Long) -> Unit
) {
    var pending: File? = null
    try {
        val (file, sizeKb) = withContext(Dispatchers.IO) {
            val output = render()
            pending = output
            output to output.length() / 1024
        }
        if (isCurrent()) {
            deliver(file, sizeKb)
            pending = null
        }
    } finally {
        pending?.let { file ->
            withContext(NonCancellable + Dispatchers.IO) { file.delete() }
        }
    }
}

private fun exportWhiteboardPagePng(
    context: Context,
    pageNumber: Int,
    strokes: List<WhiteboardStrokeUi>,
    chalkboard: Boolean,
    pageWidth: Double = DEFAULT_WB_PAGE_WIDTH.toDouble(),
    pageHeight: Double = DEFAULT_WB_PAGE_HEIGHT.toDouble()
): File {
    val safePW = pageWidth.coerceAtLeast(1.0)
    val safePH = pageHeight.coerceAtLeast(1.0)
    val maxExportDim = 1280.0
    val scale = minOf(maxExportDim / safePW, maxExportDim / safePH)
    val w = maxOf(64, (safePW * scale).roundToInt())
    val h = maxOf(64, (safePH * scale).roundToInt())
    val exportScale = (minOf(w, h) / 720f).coerceAtLeast(0.5f)
    val bitmap = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
    try {
        val canvas = android.graphics.Canvas(bitmap)
        canvas.drawColor(if (chalkboard) 0xFF111822.toInt() else android.graphics.Color.WHITE)
        val dotPaint = android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG).apply {
            color = if (chalkboard) 0x1AFFFFFF else 0xFFD5DDE6.toInt()
        }
        val gridStep = (w / 28f).coerceAtLeast(24f)
        var gx = gridStep
        while (gx < w) {
            var gy = gridStep
            while (gy < h) {
                canvas.drawCircle(gx, gy, 2.2f * exportScale, dotPaint)
                gy += gridStep
            }
            gx += gridStep
        }
        val paint = android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG)
        for (st in strokes) {
            val baseColor = resolveWhiteboardInkArgb(st.colorArgb, chalkboard).toInt()
            paint.color = baseColor
            paint.style = android.graphics.Paint.Style.STROKE
            paint.strokeCap = android.graphics.Paint.Cap.ROUND
            paint.strokeJoin = android.graphics.Paint.Join.ROUND
            val strokePx = st.strokeWidthDp * 2f * exportScale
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
                    val head = 22.0 * exportScale
                    canvas.drawLine(x2, y2, (x2 - head * kotlin.math.cos(angle - 0.52)).toFloat(), (y2 - head * kotlin.math.sin(angle - 0.52)).toFloat(), paint)
                    canvas.drawLine(x2, y2, (x2 - head * kotlin.math.cos(angle + 0.52)).toFloat(), (y2 - head * kotlin.math.sin(angle + 0.52)).toFloat(), paint)
                }
                WhiteboardTool.Text -> {
                    val s = st.start ?: continue
                    paint.style = android.graphics.Paint.Style.FILL
                    paint.textSize = 28f * exportScale
                    canvas.drawText(st.text ?: "", s.x * w, s.y * h + 28f * exportScale, paint)
                }
                else -> Unit
            }
        }
        val dir = File(context.cacheDir, "whiteboard_exports").apply { mkdirs() }
        val file = File.createTempFile("whiteboard-p$pageNumber-", ".png", dir)
        try {
            FileOutputStream(file).use { out ->
                check(bitmap.compress(Bitmap.CompressFormat.PNG, 100, out)) { "PNG" }
            }
        } catch (error: Throwable) {
            file.delete()
            throw error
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

private fun DrawScope.drawCanvasGrid(chalkboard: Boolean, pageRect: WhiteboardPageRect) {
    val dotColor = if (chalkboard) Color(0x1AFFFFFF) else Color(0xFFD5DDE6)
    val step = (pageRect.width / 24f).coerceAtLeast(10.dp.toPx())
    val dotRadius = (step * 0.055f).coerceIn(0.8.dp.toPx(), 1.6.dp.toPx())
    var x = pageRect.left + step
    while (x < pageRect.right - step * 0.25f) {
        var y = pageRect.top + step
        while (y < pageRect.bottom - step * 0.25f) {
            drawCircle(color = dotColor, radius = dotRadius, center = Offset(x, y))
            y += step
        }
        x += step
    }
}

private fun resolveWhiteboardInkArgb(colorArgb: Long, chalkboard: Boolean): Long {
    val rgb = colorArgb and 0x00FFFFFFL
    val r = ((rgb ushr 16) and 0xFFL).toDouble()
    val g = ((rgb ushr 8) and 0xFFL).toDouble()
    val b = (rgb and 0xFFL).toDouble()
    val luma = 0.299 * r + 0.587 * g + 0.114 * b
    return when {
        chalkboard && luma < 60.0 -> 0xFFF8FAFC
        !chalkboard && luma > 235.0 -> 0xFF1F2329
        else -> (0xFF000000L or rgb)
    }
}

private fun distancePointToSegment(
    px: Float,
    py: Float,
    ax: Float,
    ay: Float,
    bx: Float,
    by: Float
): Float {
    val dx = bx - ax
    val dy = by - ay
    val lenSq = dx * dx + dy * dy
    if (lenSq <= 0.0001f) return hypot(px - ax, py - ay)
    val t = (((px - ax) * dx + (py - ay) * dy) / lenSq).coerceIn(0f, 1f)
    return hypot(px - (ax + t * dx), py - (ay + t * dy))
}

private fun isHit(
    s: WhiteboardStrokeUi,
    nx: Float,
    ny: Float,
    pageRect: WhiteboardPageRect,
    tolPx: Float
): Boolean {
    val px = nx * pageRect.width
    val py = ny * pageRect.height
    if (s.points.isNotEmpty()) {
        if (s.points.size == 1) {
            val pt = s.points[0]
            return hypot(pt.x * pageRect.width - px, pt.y * pageRect.height - py) <= tolPx
        }
        for (i in 0 until s.points.size - 1) {
            val a = s.points[i]
            val b = s.points[i + 1]
            if (distancePointToSegment(
                    px, py,
                    a.x * pageRect.width, a.y * pageRect.height,
                    b.x * pageRect.width, b.y * pageRect.height
                ) <= tolPx
            ) {
                return true
            }
        }
        return false
    }
    val st = s.start ?: return false
    val en = s.end ?: return hypot(st.x * pageRect.width - px, st.y * pageRect.height - py) <= (tolPx * 2.5f)
    val sx = st.x * pageRect.width
    val sy = st.y * pageRect.height
    val ex = en.x * pageRect.width
    val ey = en.y * pageRect.height
    if (s.tool == WhiteboardTool.Line || s.tool == WhiteboardTool.Arrow) {
        return distancePointToSegment(px, py, sx, sy, ex, ey) <= maxOf(tolPx, 12f)
    }
    return px in (min(sx, ex) - tolPx)..(maxOf(sx, ex) + tolPx) &&
        py in (min(sy, ey) - tolPx)..(maxOf(sy, ey) + tolPx)
}
