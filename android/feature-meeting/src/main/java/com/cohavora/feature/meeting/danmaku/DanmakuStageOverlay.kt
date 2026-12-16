// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.meeting.danmaku

import android.content.res.Configuration
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.ime
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.union
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.Send
import androidx.compose.material.icons.rounded.Visibility
import androidx.compose.material.icons.rounded.VisibilityOff
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextLayoutResult
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.BadgeTone
import com.cohavora.core.designsystem.CohavoraCard
import com.cohavora.core.designsystem.CohavoraSwitchRow
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.StatusBadgePill
import com.cohavora.core.designsystem.cohavoraSemanticsRoot
import com.cohavora.core.media.DanmakuLaunchedItemUi
import com.cohavora.core.media.DanmakuSendRejectionReason
import com.cohavora.core.media.DanmakuSizeTierUi
import com.cohavora.core.media.DanmakuStyleUi
import com.cohavora.core.media.DanmakuUiState
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.ResolvedAppLanguage
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import java.util.Locale

private const val MAX_LAYOUT_CACHE_ENTRIES = 64
private const val PRUNE_INTERVAL_NANOS = 200_000_000L

private val DanmakuComposePalette: List<Color> = listOf(
    Color(0xFFFFFFFF), // 0: Pure White
    Color(0xFF2DD4BF), // 1: Teal Accent
    Color(0xFFFBBF24), // 2: Warm Amber
    Color(0xFFFB7185), // 3: Coral Rose
    Color(0xFF38BDF8), // 4: Sky Blue
    Color(0xFF4ADE80), // 5: Mint Green
    Color(0xFFC084FC), // 6: Soft Purple
    Color(0xFFF472B6)  // 7: Soft Pink
)

data class DanmakuUiStrings(
    val sheetTitle: String,
    val localVisibleTitle: String,
    val localVisibleSubtitle: String,
    val policyEnabledTitle: String,
    val policyEnabledSubtitle: String,
    val policyHostOnlyTitle: String,
    val policyHostOnlySubtitle: String,
    val inputPlaceholder: String,
    val sendDesc: String,
    val styleScroll: String,
    val stylePinned: String,
    val sizeNormal: String,
    val sizeLarge: String,
    val disabledBanner: String,
    val hostOnlyBanner: String,
    val rateLimitedHint: String,
    val invalidInputHint: String,
    val visibleOnLabel: String,
    val visibleOffLabel: String
) {
    companion object {
        fun defaults(): DanmakuUiStrings {
            val zh = AppLocale.resolveEffectiveLanguage() == ResolvedAppLanguage.Chinese
            return if (zh) {
                DanmakuUiStrings(
                    sheetTitle = "房间弹幕",
                    localVisibleTitle = "显示弹幕",
                    localVisibleSubtitle = "关闭仅隐藏本端屏幕弹幕，不影响其他人收发",
                    policyEnabledTitle = "允许发送弹幕",
                    policyEnabledSubtitle = "主持人可随时开启或关闭全房弹幕",
                    policyHostOnlyTitle = "仅主持人/联席主持人可发",
                    policyHostOnlySubtitle = "开启后普通参会人仅可观看弹幕",
                    inputPlaceholder = "发送弹幕（1–80 字）…",
                    sendDesc = "发送弹幕",
                    styleScroll = "滚动",
                    stylePinned = "顶部置顶",
                    sizeNormal = "标准",
                    sizeLarge = "大号",
                    disabledBanner = "主持人已关闭当前会议弹幕",
                    hostOnlyBanner = "当前仅主持人与联席主持人可发送弹幕",
                    rateLimitedHint = "发送过快，请 %ds 后再试",
                    invalidInputHint = "弹幕内容需为 1–80 个有效字符",
                    visibleOnLabel = "弹幕开",
                    visibleOffLabel = "弹幕关"
                )
            } else {
                DanmakuUiStrings(
                    sheetTitle = "Room Danmaku",
                    localVisibleTitle = "Show Danmaku",
                    localVisibleSubtitle = "Only hides danmaku on your screen without affecting others",
                    policyEnabledTitle = "Allow Danmaku",
                    policyEnabledSubtitle = "Host can enable or disable room danmaku anytime",
                    policyHostOnlyTitle = "Host & Co-Host Only",
                    policyHostOnlySubtitle = "Participants can view but not send danmaku",
                    inputPlaceholder = "Send danmaku (1–80 chars)…",
                    sendDesc = "Send danmaku",
                    styleScroll = "Scroll",
                    stylePinned = "Top Pinned",
                    sizeNormal = "Normal",
                    sizeLarge = "Large",
                    disabledBanner = "Danmaku has been disabled by the host",
                    hostOnlyBanner = "Only the host and co-hosts can send danmaku",
                    rateLimitedHint = "Too fast — retry in %ds",
                    invalidInputHint = "Please enter 1–80 valid characters",
                    visibleOnLabel = "Danmaku On",
                    visibleOffLabel = "Danmaku Off"
                )
            }
        }
    }
}

private class BoundedDanmakuLayoutCache {
    private val map = object : LinkedHashMap<String, TextLayoutResult>(
        MAX_LAYOUT_CACHE_ENTRIES,
        0.75f,
        true
    ) {
        override fun removeEldestEntry(eldest: MutableMap.MutableEntry<String, TextLayoutResult>?): Boolean =
            size > MAX_LAYOUT_CACHE_ENTRIES
    }

    fun get(key: String): TextLayoutResult? = map[key]

    fun put(key: String, value: TextLayoutResult) {
        map[key] = value
    }

    fun clear() {
        map.clear()
    }
}

/**
 * Touch-transparent Compose Canvas overlay rendering live danmaku on top of the meeting video stage.
 * - ZERO gesture / pointerInput modifiers so stage double-tap zoom, pan, and remote-control touches pass through.
 * - Animation loop (`withFrameNanos`) suspends completely when `!danmakuState.localVisible || activeItems.isEmpty()`.
 */
@Composable
fun DanmakuStageOverlay(
    danmakuState: DanmakuUiState,
    onViewportChanged: (widthPx: Int, heightPx: Int, trackCount: Int, safeTopInsetPx: Int) -> Unit,
    onPruneExpired: (nowMonoNanos: Long) -> Unit,
    modifier: Modifier = Modifier,
    safeTopInset: Dp = 8.dp
) {
    val configuration = LocalConfiguration.current
    val density = LocalDensity.current
    val isLandscape = configuration.orientation == Configuration.ORIENTATION_LANDSCAPE
    val trackCount = if (isLandscape) 5 else 4
    val safeTopInsetPx = with(density) { safeTopInset.roundToPx() }
    val laneHeightPx = maxOf(
        with(density) { 38.dp.toPx() },
        with(density) { 32.sp.toPx() } + with(density) { 6.dp.toPx() }
    )
    val pinnedTopPadPx = with(density) { 8.dp.toPx() }
    val pinnedPadHPx = with(density) { 14.dp.toPx() }
    val pinnedPadVPx = with(density) { 6.dp.toPx() }
    val strokeWidthPx = with(density) { 3.2.dp.toPx() }

    val textMeasurer = rememberTextMeasurer(cacheSize = MAX_LAYOUT_CACHE_ENTRIES)
    val layoutCache = remember { BoundedDanmakuLayoutCache() }
    val normalStyle = remember {
        TextStyle(
            fontSize = 20.sp,
            fontWeight = FontWeight.SemiBold,
            lineHeight = 26.sp
        )
    }
    val largeStyle = remember {
        TextStyle(
            fontSize = 24.sp,
            fontWeight = FontWeight.Bold,
            lineHeight = 32.sp
        )
    }

    val activeItems = danmakuState.activeItems
    val shouldAnimate = danmakuState.localVisible && activeItems.isNotEmpty()
    var frameNanos by remember { mutableLongStateOf(0L) }

    LaunchedEffect(shouldAnimate) {
        if (!shouldAnimate) {
            layoutCache.clear()
            return@LaunchedEffect
        }
        var lastPrune = 0L
        while (isActive) {
            val now = withFrameNanos { it }
            frameNanos = now
            if (lastPrune == 0L || now - lastPrune >= PRUNE_INTERVAL_NANOS) {
                lastPrune = now
                onPruneExpired(now)
            }
        }
    }

    DisposableEffect(Unit) {
        onDispose {
            layoutCache.clear()
        }
    }

    Box(
        modifier = modifier
            .fillMaxSize()
            .onSizeChanged { size ->
                if (size.width > 0 && size.height > 0) {
                    onViewportChanged(size.width, size.height, trackCount, safeTopInsetPx)
                }
            }
    ) {
        if (shouldAnimate) {
            Canvas(modifier = Modifier.fillMaxSize()) {
                val now = if (frameNanos != 0L) frameNanos else System.nanoTime()
                val stageW = size.width
                val stageH = size.height
                if (stageW <= 0f || stageH <= 0f) return@Canvas

                clipRect {
                    for (item in activeItems) {
                        val elapsedNanos = now - item.launchMonoNanos
                        val durationNanos = item.durationMs.toLong() * 1_000_000L
                        if (elapsedNanos < 0L || elapsedNanos >= durationNanos) continue

                        val cacheKey = "${item.id}_${item.sizeTier.code}"
                        val layout = layoutCache.get(cacheKey) ?: run {
                            val style = if (item.sizeTier == DanmakuSizeTierUi.Large) {
                                largeStyle
                            } else {
                                normalStyle
                            }
                            textMeasurer.measure(
                                text = item.text,
                                style = style,
                                maxLines = 1,
                                softWrap = false
                            ).also { measured ->
                                layoutCache.put(cacheKey, measured)
                            }
                        }

                        val fillColor = DanmakuComposePalette.getOrElse(item.colorIndex) {
                            DanmakuComposePalette[0]
                        }
                        val outlineColor = Color.Black.copy(alpha = 0.85f)
                        val textW = layout.size.width.toFloat()
                        val textH = layout.size.height.toFloat()

                        if (item.style == DanmakuStyleUi.TopPinned) {
                            val x = ((stageW - textW) * 0.5f).coerceAtLeast(pinnedPadHPx)
                            val y = safeTopInsetPx + pinnedTopPadPx
                            drawRoundRect(
                                color = Color.Black.copy(alpha = 0.52f),
                                topLeft = Offset(x - pinnedPadHPx, y - pinnedPadVPx),
                                size = Size(textW + pinnedPadHPx * 2f, textH + pinnedPadVPx * 2f),
                                cornerRadius = CornerRadius(999f, 999f)
                            )
                            drawText(
                                textLayoutResult = layout,
                                color = outlineColor,
                                topLeft = Offset(x, y),
                                drawStyle = Stroke(width = strokeWidthPx, join = StrokeJoin.Round)
                            )
                            drawText(
                                textLayoutResult = layout,
                                color = fillColor,
                                topLeft = Offset(x, y)
                            )
                        } else {
                            val elapsedSec = elapsedNanos / 1_000_000_000f
                            val durationSec = (item.durationMs / 1000f).coerceAtLeast(0.5f)
                            val minTraverseSpeed = (stageW + textW) / durationSec
                            val speed = maxOf(item.speedPxPerSec, minTraverseSpeed)
                            val x = stageW - speed * elapsedSec
                            if (x > stageW || x + textW < 0f) continue

                            val clampedTrack = item.trackIndex.coerceIn(0, (trackCount - 1).coerceAtLeast(0))
                            val y = (safeTopInsetPx + pinnedTopPadPx + clampedTrack * laneHeightPx)
                                .coerceAtMost((stageH - textH).coerceAtLeast(0f))

                            drawText(
                                textLayoutResult = layout,
                                color = outlineColor,
                                topLeft = Offset(x, y),
                                drawStyle = Stroke(width = strokeWidthPx, join = StrokeJoin.Round)
                            )
                            drawText(
                                textLayoutResult = layout,
                                color = fillColor,
                                topLeft = Offset(x, y)
                            )
                        }
                    }
                }
            }
        }
    }
}

/**
 * Compact quick-composer bar for danmaku (can be embedded in chat or standalone bottom bar).
 */
@Composable
fun DanmakuQuickInputBar(
    danmakuState: DanmakuUiState,
    onSendDanmaku: (text: String, style: DanmakuStyleUi, colorIndex: Int, sizeTier: DanmakuSizeTierUi) -> Unit,
    onToggleLocalVisible: (Boolean) -> Unit,
    modifier: Modifier = Modifier,
    strings: DanmakuUiStrings = remember { DanmakuUiStrings.defaults() }
) {
    val p = CohavoraThemeTokens.palette
    var draft by rememberSaveable { mutableStateOf("") }
    var selectedColor by rememberSaveable { mutableIntStateOf(0) }
    var selectedSize by rememberSaveable { mutableStateOf(DanmakuSizeTierUi.Normal) }
    var selectedStyle by rememberSaveable { mutableStateOf(DanmakuStyleUi.Scroll) }
    var cooldownRemainingSec by remember { mutableIntStateOf(0) }

    LaunchedEffect(danmakuState.cooldownUntilMonoMs) {
        while (true) {
            val nowMs = System.nanoTime() / 1_000_000L
            val remainMs = danmakuState.cooldownUntilMonoMs - nowMs
            if (remainMs <= 0L) {
                cooldownRemainingSec = 0
                break
            }
            cooldownRemainingSec = ((remainMs + 999L) / 1000L).toInt()
            delay(250L)
        }
    }

    val canSendByPolicy = danmakuState.policy.enabled &&
        (!danmakuState.policy.hostOnly || danmakuState.localIsAuthority)

    val submit = {
        val cleaned = draft.trim()
        if (cleaned.isNotEmpty() && canSendByPolicy && cooldownRemainingSec == 0) {
            onSendDanmaku(
                cleaned,
                if (danmakuState.localIsAuthority) selectedStyle else DanmakuStyleUi.Scroll,
                selectedColor,
                selectedSize
            )
            draft = ""
        }
    }

    Column(
        modifier = modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        if (!danmakuState.policy.enabled) {
            StatusBadgePill(text = strings.disabledBanner, tone = BadgeTone.Warning)
        } else if (danmakuState.policy.hostOnly && !danmakuState.localIsAuthority) {
            StatusBadgePill(text = strings.hostOnlyBanner, tone = BadgeTone.Warning)
        } else if (cooldownRemainingSec > 0) {
            StatusBadgePill(
                text = String.format(Locale.getDefault(), strings.rateLimitedHint, cooldownRemainingSec),
                tone = BadgeTone.Warning
            )
        } else if (danmakuState.lastRejectionReason == DanmakuSendRejectionReason.InvalidInput) {
            StatusBadgePill(text = strings.invalidInputHint, tone = BadgeTone.Danger)
        }

        // Palette + Style + Size + Local visibility row
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .horizontalScroll(rememberScrollState()),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Surface(
                modifier = Modifier
                    .clip(RoundedCornerShape(999.dp))
                    .clickable { onToggleLocalVisible(!danmakuState.localVisible) },
                shape = RoundedCornerShape(999.dp),
                color = if (danmakuState.localVisible) p.accentSoft else p.surfaceAlt,
                border = BorderStroke(1.dp, if (danmakuState.localVisible) p.accent else p.border)
            ) {
                Row(
                    modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(4.dp)
                ) {
                    Icon(
                        imageVector = if (danmakuState.localVisible) {
                            Icons.Rounded.Visibility
                        } else {
                            Icons.Rounded.VisibilityOff
                        },
                        contentDescription = null,
                        tint = if (danmakuState.localVisible) p.accent else p.textMuted,
                        modifier = Modifier.size(14.dp)
                    )
                    Text(
                        text = if (danmakuState.localVisible) strings.visibleOnLabel else strings.visibleOffLabel,
                        color = if (danmakuState.localVisible) p.accent else p.textSub,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.SemiBold
                    )
                }
            }

            DanmakuComposePalette.forEachIndexed { idx, color ->
                val isSelected = selectedColor == idx
                Box(
                    modifier = Modifier
                        .size(22.dp)
                        .clip(CircleShape)
                        .background(color)
                        .border(
                            width = if (isSelected) 2.5.dp else 1.dp,
                            color = if (isSelected) p.accent else p.border,
                            shape = CircleShape
                        )
                        .semantics { selected = isSelected }
                        .clickable { selectedColor = idx }
                )
            }

            listOf(
                DanmakuSizeTierUi.Normal to strings.sizeNormal,
                DanmakuSizeTierUi.Large to strings.sizeLarge
            ).forEach { (tier, label) ->
                val isSelected = selectedSize == tier
                Surface(
                    modifier = Modifier
                        .clip(RoundedCornerShape(999.dp))
                        .clickable { selectedSize = tier },
                    shape = RoundedCornerShape(999.dp),
                    color = if (isSelected) p.accent else p.surfaceAlt,
                    border = BorderStroke(1.dp, if (isSelected) p.accent else p.border)
                ) {
                    Text(
                        text = label,
                        color = if (isSelected) p.onAccent else p.textSub,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.SemiBold,
                        modifier = Modifier.padding(horizontal = 9.dp, vertical = 4.dp)
                    )
                }
            }

            if (danmakuState.localIsAuthority) {
                listOf(
                    DanmakuStyleUi.Scroll to strings.styleScroll,
                    DanmakuStyleUi.TopPinned to strings.stylePinned
                ).forEach { (st, label) ->
                    val isSelected = selectedStyle == st
                    Surface(
                        modifier = Modifier
                            .clip(RoundedCornerShape(999.dp))
                            .clickable { selectedStyle = st },
                        shape = RoundedCornerShape(999.dp),
                        color = if (isSelected) p.accent2.copy(alpha = 0.2f) else p.surfaceAlt,
                        border = BorderStroke(1.dp, if (isSelected) p.accent2 else p.border)
                    ) {
                        Text(
                            text = label,
                            color = if (isSelected) p.accent2 else p.textSub,
                            fontSize = 11.sp,
                            fontWeight = FontWeight.SemiBold,
                            modifier = Modifier.padding(horizontal = 9.dp, vertical = 4.dp)
                        )
                    }
                }
            }
        }

        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            OutlinedTextField(
                value = draft,
                onValueChange = { if (it.length <= 160) draft = it },
                enabled = canSendByPolicy,
                modifier = Modifier.weight(1f),
                placeholder = {
                    Text(
                        text = strings.inputPlaceholder,
                        fontSize = 12.5.sp,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                },
                singleLine = true,
                keyboardOptions = KeyboardOptions(imeAction = ImeAction.Send),
                keyboardActions = KeyboardActions(onSend = { submit() }),
                shape = RoundedCornerShape(12.dp)
            )
            IconButton(
                onClick = submit,
                enabled = canSendByPolicy && draft.trim().isNotEmpty() && cooldownRemainingSec == 0
            ) {
                Icon(
                    imageVector = Icons.AutoMirrored.Rounded.Send,
                    contentDescription = strings.sendDesc,
                    tint = if (canSendByPolicy && draft.trim().isNotEmpty()) p.accent else p.textMuted
                )
            }
        }
    }
}

/**
 * Full Material3 BottomSheet for sending danmaku and managing local/room danmaku policies.
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun DanmakuControlBottomSheet(
    danmakuState: DanmakuUiState,
    onDismiss: () -> Unit,
    onSendDanmaku: (text: String, style: DanmakuStyleUi, colorIndex: Int, sizeTier: DanmakuSizeTierUi) -> Unit,
    onToggleLocalVisible: (Boolean) -> Unit,
    onSetPolicy: (enabled: Boolean, hostOnly: Boolean) -> Unit,
    strings: DanmakuUiStrings = remember { DanmakuUiStrings.defaults() }
) {
    val p = CohavoraThemeTokens.palette
    val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
    ModalBottomSheet(
        onDismissRequest = onDismiss,
        sheetState = sheetState,
        windowInsets = WindowInsets.statusBars,
        containerColor = p.surface,
        contentColor = p.text
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .cohavoraSemanticsRoot()
                .windowInsetsPadding(WindowInsets.navigationBars.union(WindowInsets.ime))
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 18.dp)
                .padding(bottom = 18.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Text(
                text = strings.sheetTitle,
                fontWeight = FontWeight.Bold,
                fontSize = 16.sp,
                color = p.text
            )

            DanmakuQuickInputBar(
                danmakuState = danmakuState,
                onSendDanmaku = onSendDanmaku,
                onToggleLocalVisible = onToggleLocalVisible,
                strings = strings
            )

            CohavoraCard(
                containerColor = p.surfaceAlt,
                cornerRadius = 14.dp,
                contentPadding = PaddingValues(vertical = 2.dp)
            ) {
                CohavoraSwitchRow(
                    title = strings.localVisibleTitle,
                    subtitle = strings.localVisibleSubtitle,
                    checked = danmakuState.localVisible,
                    onCheckedChange = onToggleLocalVisible
                )
                if (danmakuState.localIsAuthority) {
                    CohavoraSwitchRow(
                        title = strings.policyEnabledTitle,
                        subtitle = strings.policyEnabledSubtitle,
                        checked = danmakuState.policy.enabled,
                        onCheckedChange = { enabled ->
                            onSetPolicy(enabled, danmakuState.policy.hostOnly)
                        }
                    )
                    CohavoraSwitchRow(
                        title = strings.policyHostOnlyTitle,
                        subtitle = strings.policyHostOnlySubtitle,
                        checked = danmakuState.policy.hostOnly,
                        onCheckedChange = { hostOnly ->
                            onSetPolicy(danmakuState.policy.enabled, hostOnly)
                        },
                        enabled = danmakuState.policy.enabled
                    )
                }
            }
            Spacer(Modifier.height(4.dp))
        }
    }
}
