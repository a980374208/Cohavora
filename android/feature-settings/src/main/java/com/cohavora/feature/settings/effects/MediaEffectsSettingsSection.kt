// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.settings.effects

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.AutoFixHigh
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.Extension
import androidx.compose.material.icons.rounded.FileUpload
import androidx.compose.material.icons.rounded.GraphicEq
import androidx.compose.material.icons.rounded.KeyboardArrowDown
import androidx.compose.material.icons.rounded.Lock
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.Speed
import androidx.compose.material.icons.rounded.VerifiedUser
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.feature.settings.R
import com.cohavora.core.designsystem.BadgeTone
import com.cohavora.core.designsystem.CohavoraCard
import com.cohavora.core.designsystem.CohavoraOutlineButton
import com.cohavora.core.designsystem.CohavoraPrimaryButton
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.StatusBadgePill
import com.cohavora.core.media.AudioDenoiseModeUi
import com.cohavora.core.media.AudioNsBackendUi
import com.cohavora.core.media.AudioUplinkDiagnosticsUi
import com.cohavora.core.media.MediaEffectsUiState
import com.cohavora.core.media.PluginCatalogItemUi
import com.cohavora.core.media.VirtualBackgroundModeUi
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.ResolvedAppLanguage
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.io.File

data class MediaEffectsSettingsStrings(
    val sectionDenoiseTitle: String,
    val denoiseSubtitle: String,
    val modeOff: String,
    val modeRnnoise: String,
    val modeGtcrn: String,
    val modePlugin: String,
    val directiveKeepAec: String,
    val directiveDisableOsNs: String,
    val directiveKeepOsNs: String,
    val directiveKeepAgc: String,
    val backendLabel: String,
    val backendDisabled: String,
    val backendWebRtcHigh: String,
    val backendWebRtcFallback: String,
    val backendAiPlugin: String,
    val sectionPluginsTitle: String,
    val importChvpackBtn: String,
    val refreshCatalogBtn: String,
    val e2eeRequiredBadge: String,
    val standardModeBadge: String,
    val emptyPluginsHint: String,
    val badgeBuiltin: String,
    val badgeSigned: String,
    val badgeUnsigned: String,
    val badgeE2eeBlocked: String,
    val badgeAudio: String,
    val badgeVideo: String,
    val sectionDiagnosticsTitle: String,
    val refreshDiagBtn: String,
    val diagNoAudioSource: String,
    val diagFaultedBadge: String,
    val diagHealthyBadge: String,
    val diagFramesFormat: String,
    val diagFrameLatencyFormat: String,
    val diagLockWaitFormat: String,
    val diagAuxSinkFormat: String,
    val diagVideoSummaryLabel: String,
    val diagVideoAttached: String,
    val diagVideoDetached: String,
    val videoBgOff: String,
    val videoBgBlur: String,
    val videoBgImage: String,
    val videoBgPlugin: String,
    val beautyActiveTag: String,
    val reshapeActiveTag: String,
    val openVideoEffectsBtn: String,
    val lutNaturalTag: String? = null,
    val lutClearTag: String? = null,
    val lutWarmTag: String? = null,
    val videoDiagAiRealModel: String? = null,
    val videoDiagAiDownloading: String? = null,
    val videoDiagAiFallback: String? = null
) {
    companion object {
        fun defaults(): MediaEffectsSettingsStrings {
            val zh = AppLocale.resolveEffectiveLanguage() == ResolvedAppLanguage.Chinese
            return if (zh) {
                MediaEffectsSettingsStrings(
                    sectionDenoiseTitle = "AI 语音降噪与 3A 协同",
                    denoiseSubtitle = "内置 RNNoise / GTCRN 流式降噪，激活时保留硬件 AEC 并自动关闭 OS 硬件 NS 防双重吞字",
                    modeOff = "关闭",
                    modeRnnoise = "RNNoise",
                    modeGtcrn = "GTCRN",
                    modePlugin = "外部插件",
                    directiveKeepAec = "保留硬件 AEC",
                    directiveDisableOsNs = "已关 OS NS",
                    directiveKeepOsNs = "OS NS 默认",
                    directiveKeepAgc = "保留平台 AGC",
                    backendLabel = "当前后端",
                    backendDisabled = "已停用",
                    backendWebRtcHigh = "WebRTC High",
                    backendWebRtcFallback = "WebRTC 兜底",
                    backendAiPlugin = "AI 插件运行中",
                    sectionPluginsTitle = "媒体插件与 .chvpack 模型包",
                    importChvpackBtn = "导入 .chvpack",
                    refreshCatalogBtn = "刷新目录",
                    e2eeRequiredBadge = "强制 E2EE：拦截未签名外部插件",
                    standardModeBadge = "标准模式：允许签名与本地插件",
                    emptyPluginsHint = "暂无外部或内置插件记录，可点击导入 .chvpack 加载签名模型包",
                    badgeBuiltin = "内置",
                    badgeSigned = "已签名",
                    badgeUnsigned = "未签名",
                    badgeE2eeBlocked = "E2EE 拦截",
                    badgeAudio = "音频",
                    badgeVideo = "视频",
                    sectionDiagnosticsTitle = "实时音视频上行诊断",
                    refreshDiagBtn = "刷新诊断",
                    diagNoAudioSource = "当前未入会（进入会议采集麦克风后将显示实时 P50/P99/Max 上行耗时）",
                    diagFaultedBadge = "插件已熔断回退",
                    diagHealthyBadge = "运行正常",
                    diagFramesFormat = "处理帧: %1\$d · 失败: %2\$d · 旁路: %3\$d · 错误: %4\$d",
                    diagFrameLatencyFormat = "单帧耗时 P50/P99/Max: %1\$d / %2\$d / %3\$d us",
                    diagLockWaitFormat = "等锁耗时 P50/P99/Max: %1\$d / %2\$d / %3\$d us",
                    diagAuxSinkFormat = "辅助 Sink P50/P99/Max: %1\$d / %2\$d / %3\$d us",
                    diagVideoSummaryLabel = "视频特效管线",
                    diagVideoAttached = "已挂载",
                    diagVideoDetached = "未挂载",
                    videoBgOff = "背景关闭",
                    videoBgBlur = "背景虚化",
                    videoBgImage = "图片背景",
                    videoBgPlugin = "插件背景",
                    beautyActiveTag = "美颜开启",
                    reshapeActiveTag = "五官微调开启",
                    openVideoEffectsBtn = "美颜",
                    lutNaturalTag = "滤镜：自然",
                    lutClearTag = "滤镜：清透",
                    lutWarmTag = "滤镜：暖阳",
                    videoDiagAiRealModel = "AI 模型已激活",
                    videoDiagAiDownloading = "模型包下载中",
                    videoDiagAiFallback = "轻量回退"
                )
            } else {
                MediaEffectsSettingsStrings(
                    sectionDenoiseTitle = "AI Audio Denoise & 3A Coordination",
                    denoiseSubtitle = "Built-in RNNoise / GTCRN keeps hardware AEC while disabling OS NS to avoid voice clipping",
                    modeOff = "Off",
                    modeRnnoise = "RNNoise",
                    modeGtcrn = "GTCRN",
                    modePlugin = "Plugin",
                    directiveKeepAec = "Keep HW AEC",
                    directiveDisableOsNs = "OS NS Disabled",
                    directiveKeepOsNs = "OS NS Default",
                    directiveKeepAgc = "Keep Platform AGC",
                    backendLabel = "Active Backend",
                    backendDisabled = "Disabled",
                    backendWebRtcHigh = "WebRTC High",
                    backendWebRtcFallback = "WebRTC Fallback",
                    backendAiPlugin = "AI Plugin Active",
                    sectionPluginsTitle = "Media Plugins & .chvpack Packs",
                    importChvpackBtn = "Import .chvpack",
                    refreshCatalogBtn = "Refresh",
                    e2eeRequiredBadge = "E2EE Required: Unsigned plugins blocked",
                    standardModeBadge = "Standard Mode: Signed & local plugins allowed",
                    emptyPluginsHint = "No plugin entries loaded yet. Import a signed .chvpack model or effect pack.",
                    badgeBuiltin = "Built-in",
                    badgeSigned = "Signed",
                    badgeUnsigned = "Unsigned",
                    badgeE2eeBlocked = "E2EE Blocked",
                    badgeAudio = "Audio",
                    badgeVideo = "Video",
                    sectionDiagnosticsTitle = "Live Audio & Video Uplink Diagnostics",
                    refreshDiagBtn = "Refresh",
                    diagNoAudioSource = "Not in an active microphone capture session (join a meeting to inspect live P50/P99/Max timings)",
                    diagFaultedBadge = "Plugin Faulted (Fallback)",
                    diagHealthyBadge = "Healthy",
                    diagFramesFormat = "Processed: %1\$d · Failed: %2\$d · Bypassed: %3\$d · Errors: %4\$d",
                    diagFrameLatencyFormat = "Frame Time P50/P99/Max: %1\$d / %2\$d / %3\$d us",
                    diagLockWaitFormat = "Lock Wait P50/P99/Max: %1\$d / %2\$d / %3\$d us",
                    diagAuxSinkFormat = "Aux Sink P50/P99/Max: %1\$d / %2\$d / %3\$d us",
                    diagVideoSummaryLabel = "Video Pipeline",
                    diagVideoAttached = "Attached",
                    diagVideoDetached = "Idle",
                    videoBgOff = "BG Off",
                    videoBgBlur = "BG Blur",
                    videoBgImage = "BG Image",
                    videoBgPlugin = "BG Plugin",
                    beautyActiveTag = "Beauty On",
                    reshapeActiveTag = "Reshape On",
                    openVideoEffectsBtn = "Beauty",
                    lutNaturalTag = "Filter: Natural",
                    lutClearTag = "Filter: Clear",
                    lutWarmTag = "Filter: Warm",
                    videoDiagAiRealModel = "AI Model Active",
                    videoDiagAiDownloading = "Downloading Pack",
                    videoDiagAiFallback = "Lite Fallback"
                )
            }
        }
    }
}

/**
 * Combined settings section for AI Denoise mode, `.chvpack` plugin catalog, and live audio/video diagnostics.
 */
@Composable
fun MediaEffectsSettingsSection(
    effectsState: MediaEffectsUiState,
    onSelectDenoiseMode: (AudioDenoiseModeUi) -> Unit,
    onTogglePluginActive: (pluginId: String, active: Boolean) -> Unit,
    onImportChvpack: (localFilePath: String) -> Unit,
    onRefreshCatalog: () -> Unit,
    onRefreshDiagnostics: () -> Unit,
    onOpenVideoEffectsSheet: (() -> Unit)? = null,
    strings: MediaEffectsSettingsStrings = remember { MediaEffectsSettingsStrings.defaults() },
    modifier: Modifier = Modifier
) {
    Column(
        modifier = modifier.fillMaxWidth(),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        AudioDenoiseSettingsCard(
            effectsState = effectsState,
            onSelectDenoiseMode = onSelectDenoiseMode,
            strings = strings
        )
        MediaDiagnosticsSummaryCard(
            effectsState = effectsState,
            onRefreshDiagnostics = onRefreshDiagnostics,
            onOpenVideoEffectsSheet = onOpenVideoEffectsSheet,
            strings = strings
        )
        PluginPacksSettingsCard(
            effectsState = effectsState,
            onTogglePluginActive = onTogglePluginActive,
            onImportChvpack = onImportChvpack,
            onRefreshCatalog = onRefreshCatalog,
            strings = strings
        )
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun AudioDenoiseSettingsCard(
    effectsState: MediaEffectsUiState,
    onSelectDenoiseMode: (AudioDenoiseModeUi) -> Unit,
    strings: MediaEffectsSettingsStrings = remember { MediaEffectsSettingsStrings.defaults() },
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val directive = effectsState.last3aDirective
    val backendText = when (effectsState.audioDiagnostics?.activeNsBackend) {
        AudioNsBackendUi.AiPlugin -> strings.backendAiPlugin
        AudioNsBackendUi.WebRtcHigh -> strings.backendWebRtcHigh
        AudioNsBackendUi.WebRtcFallback -> strings.backendWebRtcFallback
        AudioNsBackendUi.Disabled, null -> strings.backendDisabled
    }

    CohavoraCard(
        modifier = modifier,
        cornerRadius = 18.dp,
        contentPadding = PaddingValues(14.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Icon(
                imageVector = Icons.Rounded.GraphicEq,
                contentDescription = null,
                tint = p.accent,
                modifier = Modifier.size(18.dp)
            )
            Text(
                text = strings.sectionDenoiseTitle,
                color = p.text,
                fontWeight = FontWeight.Bold,
                fontSize = 14.sp
            )
        }
        Spacer(Modifier.height(4.dp))
        Text(
            text = strings.denoiseSubtitle,
            color = p.textSub,
            fontSize = 11.5.sp,
            lineHeight = 16.sp
        )
        Spacer(Modifier.height(10.dp))

        var denoiseMenuExpanded by remember { mutableStateOf(false) }
        val denoiseOptions = remember(strings) {
            listOf(
                AudioDenoiseModeUi.Off to strings.modeOff,
                AudioDenoiseModeUi.Rnnoise to strings.modeRnnoise,
                AudioDenoiseModeUi.Gtcrn to strings.modeGtcrn,
                AudioDenoiseModeUi.Plugin to strings.modePlugin
            )
        }
        val selectedLabel = denoiseOptions.firstOrNull { it.first == effectsState.audioDenoiseMode }?.second
            ?: strings.modeGtcrn

        Box(modifier = Modifier.fillMaxWidth()) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(12.dp))
                    .background(p.surfaceAlt)
                    .border(1.dp, p.border, RoundedCornerShape(12.dp))
                    .clickable { denoiseMenuExpanded = true }
                    .padding(horizontal = 12.dp, vertical = 10.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Text(
                    text = selectedLabel,
                    color = p.text,
                    fontSize = 13.sp,
                    fontWeight = FontWeight.SemiBold,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f)
                )
                Icon(
                    imageVector = Icons.Rounded.KeyboardArrowDown,
                    contentDescription = null,
                    tint = p.textSub,
                    modifier = Modifier.size(18.dp)
                )
            }
            DropdownMenu(
                expanded = denoiseMenuExpanded,
                onDismissRequest = { denoiseMenuExpanded = false },
                modifier = Modifier.background(p.surface)
            ) {
                denoiseOptions.forEach { (mode, label) ->
                    val selected = effectsState.audioDenoiseMode == mode
                    DropdownMenuItem(
                        text = {
                            Text(
                                text = label,
                                color = if (selected) p.accent else p.text,
                                fontSize = 13.sp,
                                fontWeight = if (selected) FontWeight.Bold else FontWeight.Medium
                            )
                        },
                        trailingIcon = if (selected) {
                            {
                                Icon(
                                    imageVector = Icons.Rounded.Check,
                                    contentDescription = null,
                                    tint = p.accent,
                                    modifier = Modifier.size(16.dp)
                                )
                            }
                        } else {
                            null
                        },
                        onClick = {
                            denoiseMenuExpanded = false
                            onSelectDenoiseMode(mode)
                        }
                    )
                }
            }
        }

        Spacer(Modifier.height(10.dp))
        FlowRow(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(6.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            StatusBadgePill(
                text = "${strings.backendLabel}: $backendText",
                tone = if (effectsState.audioDiagnostics?.activeNsBackend == AudioNsBackendUi.AiPlugin) {
                    BadgeTone.Success
                } else {
                    BadgeTone.Accent
                }
            )
            if (directive.keepPlatformAec) {
                StatusBadgePill(text = strings.directiveKeepAec, tone = BadgeTone.Success)
            }
            StatusBadgePill(
                text = if (directive.disablePlatformNs) strings.directiveDisableOsNs else strings.directiveKeepOsNs,
                tone = if (directive.disablePlatformNs) BadgeTone.Accent else BadgeTone.Warning
            )
            if (directive.keepPlatformAgc) {
                StatusBadgePill(text = strings.directiveKeepAgc, tone = BadgeTone.Success)
            }
        }
    }
}

@Composable
fun PluginPacksSettingsCard(
    effectsState: MediaEffectsUiState,
    onTogglePluginActive: (pluginId: String, active: Boolean) -> Unit,
    onImportChvpack: (localFilePath: String) -> Unit,
    onRefreshCatalog: () -> Unit,
    strings: MediaEffectsSettingsStrings = remember { MediaEffectsSettingsStrings.defaults() },
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current
    val scope = rememberCoroutineScope()

    val chvpackPicker = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri != null) {
            scope.launch {
                val localPath = copyPackUriToCache(context, uri)
                if (!localPath.isNullOrBlank()) {
                    onImportChvpack(localPath)
                }
            }
        }
    }

    CohavoraCard(
        modifier = modifier,
        cornerRadius = 18.dp,
        contentPadding = PaddingValues(14.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Icon(
                imageVector = Icons.Rounded.Extension,
                contentDescription = null,
                tint = p.accent,
                modifier = Modifier.size(18.dp)
            )
            Text(
                text = strings.sectionPluginsTitle,
                color = p.text,
                fontWeight = FontWeight.Bold,
                fontSize = 14.sp
            )
        }
        Spacer(Modifier.height(8.dp))

        StatusBadgePill(
            text = if (effectsState.e2eeRequired) strings.e2eeRequiredBadge else strings.standardModeBadge,
            tone = if (effectsState.e2eeRequired) BadgeTone.Warning else BadgeTone.Accent,
            icon = if (effectsState.e2eeRequired) Icons.Rounded.Lock else Icons.Rounded.VerifiedUser
        )

        effectsState.lastActionMessage?.takeIf { it.isNotBlank() }?.let { msg ->
            Spacer(Modifier.height(6.dp))
            StatusBadgePill(
                text = msg,
                tone = if (effectsState.lastActionError) BadgeTone.Danger else BadgeTone.Success
            )
        }

        Spacer(Modifier.height(10.dp))
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            CohavoraPrimaryButton(
                text = strings.importChvpackBtn,
                icon = Icons.Rounded.FileUpload,
                height = 36.dp,
                onClick = {
                    chvpackPicker.launch(arrayOf("application/zip", "application/octet-stream", "*/*"))
                }
            )
            CohavoraOutlineButton(
                text = strings.refreshCatalogBtn,
                icon = Icons.Rounded.Refresh,
                height = 36.dp,
                onClick = onRefreshCatalog
            )
        }

        Spacer(Modifier.height(10.dp))
        if (effectsState.catalog.isEmpty()) {
            Text(
                text = strings.emptyPluginsHint,
                color = p.textSub,
                fontSize = 12.sp,
                lineHeight = 16.sp
            )
        } else {
            // MVD: Bounded LazyColumn(key = { it.pluginId }) + stateless SettingsPluginRowDelegate
            LazyColumn(
                modifier = Modifier
                    .fillMaxWidth()
                    .heightIn(min = 76.dp, max = 240.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                items(effectsState.catalog, key = { it.pluginId }) { item ->
                    SettingsPluginRowDelegate(
                        item = item,
                        strings = strings,
                        onToggleActive = { active -> onTogglePluginActive(item.pluginId, active) }
                    )
                }
            }
        }
    }
}

/**
 * Stateless MVD row delegate representing a plugin catalog item in settings `LazyColumn`.
 */
@Composable
fun SettingsPluginRowDelegate(
    item: PluginCatalogItemUi,
    strings: MediaEffectsSettingsStrings,
    onToggleActive: (Boolean) -> Unit,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    Surface(
        modifier = modifier.fillMaxWidth(),
        shape = RoundedCornerShape(14.dp),
        color = p.surfaceAlt,
        border = BorderStroke(1.dp, p.border)
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 12.dp, vertical = 9.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Column(
                modifier = Modifier.weight(1f),
                verticalArrangement = Arrangement.spacedBy(4.dp)
            ) {
                Text(
                    text = item.pluginId,
                    color = p.text,
                    fontWeight = FontWeight.Bold,
                    fontSize = 13.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .horizontalScroll(rememberScrollState()),
                    horizontalArrangement = Arrangement.spacedBy(5.dp),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    StatusBadgePill(text = "v${item.version}", tone = BadgeTone.Accent)
                    StatusBadgePill(
                        text = when {
                            item.e2eeBlocked -> strings.badgeE2eeBlocked
                            item.isBuiltin -> strings.badgeBuiltin
                            item.isSignedVerified -> strings.badgeSigned
                            else -> strings.badgeUnsigned
                        },
                        tone = when {
                            item.e2eeBlocked -> BadgeTone.Danger
                            item.isBuiltin || item.isSignedVerified -> BadgeTone.Success
                            else -> BadgeTone.Warning
                        }
                    )
                    if (item.supportsAudio) {
                        StatusBadgePill(text = strings.badgeAudio, tone = BadgeTone.Accent)
                    }
                    if (item.supportsVideo) {
                        StatusBadgePill(text = strings.badgeVideo, tone = BadgeTone.Accent)
                    }
                }
            }
            Spacer(Modifier.width(8.dp))
            Switch(
                checked = item.active,
                onCheckedChange = onToggleActive,
                enabled = !item.e2eeBlocked,
                colors = SwitchDefaults.colors(
                    checkedThumbColor = Color.White,
                    checkedTrackColor = p.accent,
                    uncheckedThumbColor = Color.White,
                    uncheckedTrackColor = p.border
                )
            )
        }
    }
}

@Composable
fun MediaDiagnosticsSummaryCard(
    effectsState: MediaEffectsUiState,
    onRefreshDiagnostics: () -> Unit,
    onOpenVideoEffectsSheet: (() -> Unit)? = null,
    strings: MediaEffectsSettingsStrings = remember { MediaEffectsSettingsStrings.defaults() },
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val diag: AudioUplinkDiagnosticsUi? = effectsState.audioDiagnostics
    val vcfg = effectsState.videoConfig

    CohavoraCard(
        modifier = modifier,
        cornerRadius = 18.dp,
        contentPadding = PaddingValues(14.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(6.dp)
            ) {
                Icon(
                    imageVector = Icons.Rounded.Speed,
                    contentDescription = null,
                    tint = p.accent,
                    modifier = Modifier.size(18.dp)
                )
                Text(
                    text = strings.sectionDiagnosticsTitle,
                    color = p.text,
                    fontWeight = FontWeight.Bold,
                    fontSize = 14.sp
                )
            }
            CohavoraOutlineButton(
                text = strings.refreshDiagBtn,
                icon = Icons.Rounded.Refresh,
                height = 32.dp,
                onClick = onRefreshDiagnostics
            )
        }

        Spacer(Modifier.height(8.dp))
        if (diag == null) {
            Text(
                text = strings.diagNoAudioSource,
                color = p.textSub,
                fontSize = 12.sp,
                lineHeight = 16.sp
            )
        } else {
            StatusBadgePill(
                text = if (diag.pluginFaulted) strings.diagFaultedBadge else strings.diagHealthyBadge,
                tone = if (diag.pluginFaulted) BadgeTone.Danger else BadgeTone.Success
            )
            Spacer(Modifier.height(6.dp))
            Text(
                text = String.format(
                    strings.diagFramesFormat,
                    diag.framesProcessed,
                    diag.framesFailed,
                    diag.framesBypassed,
                    diag.pluginErrors
                ),
                color = p.text,
                fontSize = 12.sp,
                fontFamily = FontFamily.Monospace
            )
            Spacer(Modifier.height(3.dp))
            Text(
                text = String.format(
                    strings.diagFrameLatencyFormat,
                    diag.frameTimeP50Us,
                    diag.frameTimeP99Us,
                    diag.frameTimeMaxUs
                ),
                color = p.textSub,
                fontSize = 11.5.sp,
                fontFamily = FontFamily.Monospace
            )
            Spacer(Modifier.height(2.dp))
            Text(
                text = String.format(
                    strings.diagLockWaitFormat,
                    diag.lockWaitP50Us,
                    diag.lockWaitP99Us,
                    diag.lockWaitMaxUs
                ),
                color = p.textSub,
                fontSize = 11.5.sp,
                fontFamily = FontFamily.Monospace
            )
            Spacer(Modifier.height(2.dp))
            Text(
                text = String.format(
                    strings.diagAuxSinkFormat,
                    diag.auxSinkP50Us,
                    diag.auxSinkP99Us,
                    diag.auxSinkMaxUs
                ),
                color = p.textSub,
                fontSize = 11.5.sp,
                fontFamily = FontFamily.Monospace
            )
        }

        Spacer(Modifier.height(10.dp))
        HorizontalDivider(color = p.border)
        Spacer(Modifier.height(8.dp))

        Row(
            modifier = Modifier
                .fillMaxWidth()
                .horizontalScroll(rememberScrollState()),
            horizontalArrangement = Arrangement.spacedBy(6.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(
                text = "${strings.diagVideoSummaryLabel}:",
                color = p.textSub,
                fontSize = 12.sp,
                fontWeight = FontWeight.SemiBold
            )
            StatusBadgePill(
                text = if (effectsState.videoSourceAttached) strings.diagVideoAttached else strings.diagVideoDetached,
                tone = if (effectsState.videoSourceAttached) BadgeTone.Success else BadgeTone.Accent
            )
            StatusBadgePill(
                text = when (vcfg.virtualBackground.mode) {
                    VirtualBackgroundModeUi.Off -> strings.videoBgOff
                    VirtualBackgroundModeUi.Blur -> strings.videoBgBlur
                    VirtualBackgroundModeUi.Image -> strings.videoBgImage
                    VirtualBackgroundModeUi.Plugin -> strings.videoBgPlugin
                },
                tone = if (vcfg.virtualBackground.mode == VirtualBackgroundModeUi.Off) {
                    BadgeTone.Accent
                } else {
                    BadgeTone.Success
                }
            )
            if (!vcfg.beauty.isIdentity) {
                StatusBadgePill(text = strings.beautyActiveTag, tone = BadgeTone.Success)
                if (vcfg.beauty.lutStrength > 1e-4f) {
                    val lutBadge = when (vcfg.beauty.lutId) {
                        "natural" -> strings.lutNaturalTag
                            ?: stringResource(R.string.settings_media_effects_lut_natural)
                        "clear" -> strings.lutClearTag
                            ?: stringResource(R.string.settings_media_effects_lut_clear)
                        "warm" -> strings.lutWarmTag
                            ?: stringResource(R.string.settings_media_effects_lut_warm)
                        else -> null
                    }
                    if (!lutBadge.isNullOrBlank()) {
                        StatusBadgePill(text = lutBadge, tone = BadgeTone.Accent)
                    }
                }
            }
            if (!vcfg.reshape.isIdentity) {
                StatusBadgePill(text = strings.reshapeActiveTag, tone = BadgeTone.Success)
            }
            val activationMode = remember(effectsState.videoDiagnosticsJson) {
                effectsState.videoDiagnosticsJson
                    ?.takeIf { it.isNotBlank() }
                    ?.let { raw -> runCatching { JSONObject(raw).optString("activation_mode", "") }.getOrNull() }
                    .orEmpty()
            }
            when (activationMode) {
                "real_model", "platform_vision" -> {
                    StatusBadgePill(
                        text = strings.videoDiagAiRealModel
                            ?: stringResource(R.string.settings_media_effects_video_diag_real_model),
                        tone = BadgeTone.Success
                    )
                }
                "pack_downloading" -> {
                    StatusBadgePill(
                        text = strings.videoDiagAiDownloading
                            ?: stringResource(R.string.settings_media_effects_video_diag_downloading),
                        tone = BadgeTone.Warning
                    )
                }
                "heuristic_fallback" -> {
                    StatusBadgePill(
                        text = strings.videoDiagAiFallback
                            ?: stringResource(R.string.settings_media_effects_video_diag_fallback),
                        tone = BadgeTone.Accent
                    )
                }
            }
        }

        if (onOpenVideoEffectsSheet != null) {
            Spacer(Modifier.height(10.dp))
            CohavoraOutlineButton(
                text = strings.openVideoEffectsBtn,
                icon = Icons.Rounded.AutoFixHigh,
                height = 36.dp,
                onClick = onOpenVideoEffectsSheet,
                modifier = Modifier.fillMaxWidth()
            )
        }
    }
}

private suspend fun copyPackUriToCache(context: Context, uri: Uri): String? =
    withContext(Dispatchers.IO) {
        runCatching {
            val dir = File(context.cacheDir, "effect_packs").apply { mkdirs() }
            val displayName = queryPackDisplayName(context, uri)
                ?.replace(Regex("[^A-Za-z0-9._-]"), "_")
                ?.takeIf { it.isNotBlank() }
                ?: "imported.chvpack"
            val dst = File(dir, "${System.currentTimeMillis()}_$displayName")
            context.contentResolver.openInputStream(uri)?.use { input ->
                dst.outputStream().use { output ->
                    input.copyTo(output)
                }
            } ?: return@withContext null
            dst.absolutePath
        }.getOrNull()
    }

private fun queryPackDisplayName(context: Context, uri: Uri): String? {
    if (uri.scheme == "file") return uri.lastPathSegment
    return runCatching {
        context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { cursor ->
            if (cursor.moveToFirst()) cursor.getString(0) else null
        }
    }.getOrNull()
}
