// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.meeting.effects

import android.content.Context
import android.net.Uri
import android.os.Build
import android.provider.OpenableColumns
import android.view.ViewGroup
import android.view.WindowManager
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.displayCutout
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.ime
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.union
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.AddPhotoAlternate
import androidx.compose.material.icons.rounded.AutoFixHigh
import androidx.compose.material.icons.rounded.BlurOn
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.CloudDownload
import androidx.compose.material.icons.rounded.Compare
import androidx.compose.material.icons.rounded.Extension
import androidx.compose.material.icons.rounded.FaceRetouchingNatural
import androidx.compose.material.icons.rounded.FileUpload
import androidx.compose.material.icons.rounded.Image
import androidx.compose.material.icons.rounded.KeyboardArrowDown
import androidx.compose.material.icons.rounded.KeyboardArrowUp
import androidx.compose.material.icons.rounded.Lock
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.RestartAlt
import androidx.compose.material.icons.rounded.VerifiedUser
import androidx.compose.material.icons.rounded.VisibilityOff
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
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
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import androidx.compose.ui.window.DialogWindowProvider
import androidx.core.view.WindowCompat
import com.cohavora.feature.meeting.R
import com.cohavora.core.designsystem.BadgeTone
import com.cohavora.core.designsystem.CohavoraCard
import com.cohavora.core.designsystem.CohavoraComboBox
import com.cohavora.core.designsystem.CohavoraOutlineButton
import com.cohavora.core.designsystem.CohavoraPrimaryButton
import com.cohavora.core.designsystem.CohavoraSwitchRow
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.StatusBadgePill
import com.cohavora.core.designsystem.cohavoraSemanticsRoot
import com.cohavora.core.media.MediaEffectsController
import com.cohavora.core.media.MediaEffectsUiState
import com.cohavora.core.media.PluginCatalogItemUi
import com.cohavora.core.media.VideoEffectConfigUi
import com.cohavora.core.media.VirtualBackgroundModeUi
import com.cohavora.core.media.VirtualBackgroundPresetKind
import com.cohavora.core.media.VirtualBackgroundPresetUi
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.ResolvedAppLanguage
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.util.Locale
import kotlin.math.roundToInt

data class VideoEffectsSheetStrings(
    val sheetTitle: String,
    val closeLabel: String,
    val resetAllLabel: String,
    val tabBackground: String,
    val tabBeautyReshape: String,
    val tabPlugins: String,
    val bgPresetsTitle: String,
    val bgAddCustomImage: String,
    val bgBlurStrength: String,
    val bgEdgeFeather: String,
    val bgActiveImageLabel: String,
    val bgHint: String,
    val presetOffLabel: String,
    val presetBlurLabel: String,
    val beautyTitle: String,
    val beautyEnableTitle: String,
    val beautyEnableSub: String,
    val beautySmooth: String,
    val beautyWhiten: String,
    val beautyRosiness: String,
    val beautySharpen: String,
    val beautyLutStrength: String,
    val resetSection: String,
    val reshapeTitle: String,
    val reshapeEnableTitle: String,
    val reshapeEnableSub: String,
    val reshapeMaxFacesLabel: String,
    val reshapeMaxFacesOne: String,
    val reshapeMaxFacesTwo: String,
    val reshapeSlimFace: String,
    val reshapeJawSlim: String,
    val reshapeChinLength: String,
    val reshapeEyeEnlarge: String,
    val reshapeNoseSlim: String,
    val reshapeMouthWidth: String,
    val reshapeForehead: String,
    val reshapeBrowLift: String,
    val e2eeRequiredBadge: String,
    val standardRoomBadge: String,
    val importChvpackBtn: String,
    val refreshCatalogBtn: String,
    val emptyCatalogTitle: String,
    val emptyCatalogSub: String,
    val badgeBuiltin: String,
    val badgeSigned: String,
    val badgeUnsigned: String,
    val badgeE2eeBlocked: String,
    val badgeAudio: String,
    val badgeVideo: String,
    val badgeInference: String,
    val schemaCardTitle: String,
    val schemaEmptyHint: String,
    val schemaLoadBuiltinBtn: String,
    val schemaApplyBtn: String,
    val beautyLutPresetLabel: String? = null,
    val beautyLutOriginal: String? = null,
    val beautyLutNatural: String? = null,
    val beautyLutClear: String? = null,
    val beautyLutWarm: String? = null,
    val beautyBacklight: String? = null,
    val beautyUnderEye: String? = null,
    val beautyFineRetouchTitle: String? = null,
    val beautyTeethWhiten: String? = null,
    val beautyEyeBrighten: String? = null,
    val beautyNasolabial: String? = null,
    val compareOriginalLabel: String? = null,
    val compareOriginalActiveLabel: String? = null,
    val compareOriginalActivePlainLabel: String? = null,
    val aiStatusRealModelLabel: String? = null,
    val aiStatusDownloadingLabel: String? = null,
    val aiStatusFallbackLabel: String? = null,
    val previewCameraOffHint: String? = null,
    val previewEnableCameraBtn: String? = null
) {
    companion object {
        fun defaults(): VideoEffectsSheetStrings {
            val zh = AppLocale.resolveEffectiveLanguage() == ResolvedAppLanguage.Chinese
            return if (zh) {
                VideoEffectsSheetStrings(
                    sheetTitle = "视频特效与插件",
                    closeLabel = "关闭",
                    resetAllLabel = "全部重置",
                    tabBackground = "虚拟背景",
                    tabBeautyReshape = "美颜与五官",
                    tabPlugins = "插件与参数",
                    bgPresetsTitle = "背景模式与预设",
                    bgAddCustomImage = "自定义图片",
                    bgBlurStrength = "虚化强度",
                    bgEdgeFeather = "边缘羽化",
                    bgActiveImageLabel = "当前背景图",
                    bgHint = "支持低分辨率人像分割 + GPU 同源网格合成，瘦脸时边缘不穿帮",
                    presetOffLabel = "关闭",
                    presetBlurLabel = "背景虚化",
                    beautyTitle = "肤质美颜",
                    beautyEnableTitle = "启用肤质美颜",
                    beautyEnableSub = "五官细节保护 + 高反差磨皮调色",
                    beautySmooth = "磨皮",
                    beautyWhiten = "美白",
                    beautyRosiness = "红润",
                    beautySharpen = "清晰度",
                    beautyLutStrength = "滤镜强度",
                    resetSection = "重置",
                    reshapeTitle = "8 维五官微调",
                    reshapeEnableTitle = "启用五官形变",
                    reshapeEnableSub = "1€ 抗抖滤波 + 侧脸自动衰减",
                    reshapeMaxFacesLabel = "作用人脸数",
                    reshapeMaxFacesOne = "主讲人单脸",
                    reshapeMaxFacesTwo = "最多 2 人",
                    reshapeSlimFace = "瘦脸",
                    reshapeJawSlim = "V 脸",
                    reshapeChinLength = "下巴",
                    reshapeEyeEnlarge = "大眼",
                    reshapeNoseSlim = "瘦鼻",
                    reshapeMouthWidth = "嘴型",
                    reshapeForehead = "额头",
                    reshapeBrowLift = "眉形",
                    e2eeRequiredBadge = "强制 E2EE：已拦截未签名外部插件",
                    standardRoomBadge = "标准会议：允许签名与本地插件",
                    importChvpackBtn = "导入 .chvpack",
                    refreshCatalogBtn = "刷新目录",
                    emptyCatalogTitle = "暂无可用媒体插件",
                    emptyCatalogSub = "可导入经过 Ed25519 签名的 .chvpack 模型与特效资源包",
                    badgeBuiltin = "内置",
                    badgeSigned = "已签名",
                    badgeUnsigned = "未签名",
                    badgeE2eeBlocked = "E2EE 拦截",
                    badgeAudio = "音频",
                    badgeVideo = "视频",
                    badgeInference = "推理",
                    schemaCardTitle = "动态参数面板",
                    schemaEmptyHint = "点击上方插件或加载内置视频参数 Schema 以编辑声明式属性",
                    schemaLoadBuiltinBtn = "内置视频 Schema",
                    schemaApplyBtn = "应用参数",
                    beautyLutPresetLabel = "滤镜预设",
                    beautyLutOriginal = "原色",
                    beautyLutNatural = "自然",
                    beautyLutClear = "清透",
                    beautyLutWarm = "暖阳",
                    beautyBacklight = "逆光补偿",
                    beautyUnderEye = "眼下淡化",
                    beautyFineRetouchTitle = "细节微美妆",
                    beautyTeethWhiten = "白牙",
                    beautyEyeBrighten = "亮眼",
                    beautyNasolabial = "法令纹淡化",
                    compareOriginalLabel = "长按对比原图",
                    compareOriginalActiveLabel = "正在对比原图（背景保护保持开启）",
                    compareOriginalActivePlainLabel = "正在对比原图",
                    aiStatusRealModelLabel = "AI 引擎就绪",
                    aiStatusDownloadingLabel = "模型下载中…",
                    aiStatusFallbackLabel = "基础模式（点击下载模型）",
                    previewCameraOffHint = "摄像头未开启",
                    previewEnableCameraBtn = "开启摄像头以预览"
                )
            } else {
                VideoEffectsSheetStrings(
                    sheetTitle = "Video Effects & Plugins",
                    closeLabel = "Close",
                    resetAllLabel = "Reset All",
                    tabBackground = "Background",
                    tabBeautyReshape = "Beauty & Reshape",
                    tabPlugins = "Plugins",
                    bgPresetsTitle = "Background Presets",
                    bgAddCustomImage = "Custom Image",
                    bgBlurStrength = "Blur Strength",
                    bgEdgeFeather = "Edge Feather",
                    bgActiveImageLabel = "Active Background",
                    bgHint = "Uses low-res segmentation + synchronized GPU mesh warp so reshaped edges never ghost",
                    presetOffLabel = "Off",
                    presetBlurLabel = "Blur",
                    beautyTitle = "Skin Beauty",
                    beautyEnableTitle = "Enable Skin Beauty",
                    beautyEnableSub = "Preserves eyes, brows, and lips while smoothing skin",
                    beautySmooth = "Smooth",
                    beautyWhiten = "Whiten",
                    beautyRosiness = "Rosiness",
                    beautySharpen = "Sharpen",
                    beautyLutStrength = "LUT Filter",
                    resetSection = "Reset",
                    reshapeTitle = "8-Dim Facial Reshape",
                    reshapeEnableTitle = "Enable Facial Reshape",
                    reshapeEnableSub = "1-Euro stabilized mesh + yaw attenuation",
                    reshapeMaxFacesLabel = "Target Faces",
                    reshapeMaxFacesOne = "Primary (1)",
                    reshapeMaxFacesTwo = "Up to 2",
                    reshapeSlimFace = "Slim Face",
                    reshapeJawSlim = "V-Jaw",
                    reshapeChinLength = "Chin",
                    reshapeEyeEnlarge = "Eye Enlarge",
                    reshapeNoseSlim = "Nose Slim",
                    reshapeMouthWidth = "Mouth",
                    reshapeForehead = "Forehead",
                    reshapeBrowLift = "Brow Lift",
                    e2eeRequiredBadge = "E2EE Required: Unsigned plugins blocked",
                    standardRoomBadge = "Standard Room: Signed & local plugins allowed",
                    importChvpackBtn = "Import .chvpack",
                    refreshCatalogBtn = "Refresh",
                    emptyCatalogTitle = "No media plugins registered",
                    emptyCatalogSub = "Import a signed .chvpack model or effect pack to extend capabilities",
                    badgeBuiltin = "Built-in",
                    badgeSigned = "Signed",
                    badgeUnsigned = "Unsigned",
                    badgeE2eeBlocked = "E2EE Blocked",
                    badgeAudio = "Audio",
                    badgeVideo = "Video",
                    badgeInference = "Inference",
                    schemaCardTitle = "Dynamic Schema Controls",
                    schemaEmptyHint = "Select a plugin above or load the built-in video schema to edit dynamic parameters",
                    schemaLoadBuiltinBtn = "Built-in Schema",
                    schemaApplyBtn = "Apply Params",
                    beautyLutPresetLabel = "Filter Preset",
                    beautyLutOriginal = "Original",
                    beautyLutNatural = "Natural",
                    beautyLutClear = "Clear",
                    beautyLutWarm = "Warm",
                    beautyBacklight = "Backlight",
                    beautyUnderEye = "Under-Eye",
                    beautyFineRetouchTitle = "Fine Retouch",
                    beautyTeethWhiten = "Teeth Whiten",
                    beautyEyeBrighten = "Eye Brighten",
                    beautyNasolabial = "Nasolabial",
                    compareOriginalLabel = "Hold to Compare",
                    compareOriginalActiveLabel = "Original preview (background kept)",
                    compareOriginalActivePlainLabel = "Original preview",
                    aiStatusRealModelLabel = "AI Engine Ready",
                    aiStatusDownloadingLabel = "Downloading models…",
                    aiStatusFallbackLabel = "Basic mode (Tap to download)",
                    previewCameraOffHint = "Camera is off",
                    previewEnableCameraBtn = "Enable Camera Preview"
                )
            }
        }
    }
}

private enum class EffectsSheetTab {
    Background,
    BeautyReshape,
    Plugins
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun VideoEffectsBottomSheet(
    effectsState: MediaEffectsUiState,
    onDismiss: () -> Unit,
    onSelectBgPreset: (VirtualBackgroundPresetUi) -> Unit,
    onAddCustomBgImage: (imagePath: String) -> Unit,
    onRemoveCustomBgImage: (presetId: String) -> Unit,
    onUpdateVideoConfig: (VideoEffectConfigUi) -> Unit,
    onResetBeauty: () -> Unit,
    onResetReshape: () -> Unit,
    onResetAll: () -> Unit,
    onTogglePluginActive: (pluginId: String, active: Boolean) -> Unit,
    onRefreshCatalog: () -> Unit,
    onImportChvpack: (localFilePath: String) -> Unit,
    onLoadPluginSchema: (pluginId: String) -> Unit,
    onApplyPluginParams: (pluginId: String, paramsJson: String) -> Unit,
    strings: VideoEffectsSheetStrings = remember { VideoEffectsSheetStrings.defaults() },
    previewContent: (@Composable BoxScope.() -> Unit)? = null,
    initialTabIndex: Int = 0,
    isInMeeting: Boolean = false,
    onCompareOriginalChanged: ((Boolean) -> Unit)? = null,
    onRefreshVideoDiagnostics: (() -> Unit)? = null,
    onRetryVisionPackDownload: (() -> Unit)? = null
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val safeInitialTab = initialTabIndex.coerceIn(0, EffectsSheetTab.entries.lastIndex)
    var selectedTab by rememberSaveable(safeInitialTab) { mutableIntStateOf(safeInitialTab) }
    var isComparingOriginal by remember { mutableStateOf(false) }
    var isDraggingSlider by remember { mutableStateOf(false) }
    val compareActiveRef = remember { booleanArrayOf(false) }
    val latestCompareChanged = rememberUpdatedState(onCompareOriginalChanged)
    val latestRefreshDiag = rememberUpdatedState(onRefreshVideoDiagnostics)

    DisposableEffect(Unit) {
        onDispose {
            if (compareActiveRef[0]) {
                compareActiveRef[0] = false
                latestCompareChanged.value?.invoke(false)
            }
        }
    }

    LaunchedEffect(previewContent != null) {
        if (latestRefreshDiag.value == null) return@LaunchedEffect
        while (true) {
            latestRefreshDiag.value?.invoke()
            delay(2_500L)
        }
    }

    val customImageLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.GetContent()
    ) { uri ->
        if (uri != null) {
            scope.launch {
                val path = copyContentUriToCache(context, uri, "effect_bg", "bg.jpg")
                if (!path.isNullOrBlank()) {
                    onAddCustomBgImage(path)
                }
            }
        }
    }

    val chvpackLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri != null) {
            scope.launch {
                val path = copyContentUriToCache(context, uri, "effect_packs", "imported.chvpack")
                if (!path.isNullOrBlank()) {
                    onImportChvpack(path)
                }
            }
        }
    }

    val cfg = effectsState.videoConfig
    val activeTab = EffectsSheetTab.entries.getOrElse(selectedTab) { EffectsSheetTab.Background }
    val fallbackStrings = remember { VideoEffectsSheetStrings.defaults() }
    val compareHoldLabel = strings.compareOriginalLabel ?: fallbackStrings.compareOriginalLabel ?: "Hold to Compare"
    val compareActiveLabel = if (isInMeeting) {
        strings.compareOriginalActiveLabel ?: fallbackStrings.compareOriginalActiveLabel ?: "Original preview (background kept)"
    } else {
        strings.compareOriginalActivePlainLabel ?: fallbackStrings.compareOriginalActivePlainLabel ?: "Original preview"
    }
    val aiReadyLabel = strings.aiStatusRealModelLabel ?: fallbackStrings.aiStatusRealModelLabel ?: "AI Engine Ready"
    val aiDownloadingLabel = strings.aiStatusDownloadingLabel ?: fallbackStrings.aiStatusDownloadingLabel ?: "Downloading models…"
    val aiFallbackLabel = strings.aiStatusFallbackLabel ?: fallbackStrings.aiStatusFallbackLabel ?: "Basic mode (Tap to download)"

    val panelBody: @Composable (Boolean) -> Unit = { fillHeight ->
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .then(if (fillHeight) Modifier.fillMaxHeight() else Modifier)
                .cohavoraSemanticsRoot()
                .windowInsetsPadding(
                    WindowInsets.navigationBars
                        .union(WindowInsets.ime)
                        .union(WindowInsets.displayCutout.only(WindowInsetsSides.End))
                )
                .padding(horizontal = 16.dp)
                .padding(top = if (fillHeight) 4.dp else 8.dp, bottom = 14.dp),
            verticalArrangement = Arrangement.spacedBy(if (fillHeight) 6.dp else 8.dp)
        ) {
            // Header
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Row(
                    modifier = Modifier.weight(1f),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    Icon(
                        imageVector = Icons.Rounded.AutoFixHigh,
                        contentDescription = null,
                        tint = p.accent,
                        modifier = Modifier.size(20.dp)
                    )
                    Text(
                        text = strings.sheetTitle,
                        color = p.text,
                        fontWeight = FontWeight.Bold,
                        fontSize = 15.5.sp,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(4.dp)
                ) {
                    TextButton(onClick = onResetAll) {
                        Text(strings.resetAllLabel, color = p.accent, fontSize = 12.5.sp)
                    }
                    TextButton(onClick = onDismiss) {
                        Text(strings.closeLabel, color = p.textSub, fontSize = 13.sp)
                    }
                }
            }

            // Status / E2EE error feedback
            val bannerMessage = effectsState.lastActionMessage?.takeIf { it.isNotBlank() }
            if (bannerMessage != null) {
                StatusBadgePill(
                    text = bannerMessage,
                    tone = if (effectsState.lastActionError) BadgeTone.Danger else BadgeTone.Success
                )
            }

            // Segmented tab row
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(14.dp))
                    .background(p.surfaceAlt.copy(alpha = if (fillHeight) 0.92f else 1f))
                    .border(1.dp, p.border, RoundedCornerShape(14.dp))
                    .padding(4.dp),
                horizontalArrangement = Arrangement.spacedBy(4.dp)
            ) {
                listOf(
                    EffectsSheetTab.Background to strings.tabBackground,
                    EffectsSheetTab.BeautyReshape to strings.tabBeautyReshape,
                    EffectsSheetTab.Plugins to strings.tabPlugins
                ).forEachIndexed { idx, (_, title) ->
                    val isSelected = selectedTab == idx
                    Box(
                        modifier = Modifier
                            .weight(1f)
                            .clip(RoundedCornerShape(10.dp))
                            .background(if (isSelected) p.accent else Color.Transparent)
                            .clickable {
                                isDraggingSlider = false
                                selectedTab = idx
                            }
                            .padding(vertical = 7.dp, horizontal = 6.dp),
                        contentAlignment = Alignment.Center
                    ) {
                        Text(
                            text = title,
                            color = if (isSelected) p.onAccent else p.textSub,
                            fontSize = 12.sp,
                            fontWeight = FontWeight.Bold,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                }
            }

            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .then(if (fillHeight) Modifier.weight(1f) else Modifier)
            ) {
                when (activeTab) {
                    EffectsSheetTab.Background -> {
                        VirtualBackgroundSection(
                            cfg = cfg,
                            presets = effectsState.virtualBgPresets,
                            strings = strings,
                            fillHeight = fillHeight,
                            onSliderDragChanged = { isDraggingSlider = it },
                            onSelectPreset = onSelectBgPreset,
                            onAddCustomClick = { customImageLauncher.launch("image/*") },
                            onRemoveCustom = onRemoveCustomBgImage,
                            onUpdateConfig = onUpdateVideoConfig
                        )
                    }

                    EffectsSheetTab.BeautyReshape -> {
                        BeautyAndReshapeSection(
                            cfg = cfg,
                            strings = strings,
                            fillHeight = fillHeight,
                            onSliderDragChanged = { isDraggingSlider = it },
                            onUpdateConfig = onUpdateVideoConfig,
                            onResetBeauty = onResetBeauty,
                            onResetReshape = onResetReshape
                        )
                    }

                    EffectsSheetTab.Plugins -> {
                        PluginsAndSchemaSection(
                            effectsState = effectsState,
                            strings = strings,
                            fillHeight = fillHeight,
                            onSliderDragChanged = { isDraggingSlider = it },
                            onTogglePluginActive = onTogglePluginActive,
                            onRefreshCatalog = onRefreshCatalog,
                            onImportChvpackClick = {
                                chvpackLauncher.launch(arrayOf("application/zip", "application/octet-stream", "*/*"))
                            },
                            onLoadSchema = onLoadPluginSchema,
                            onApplyPluginParams = onApplyPluginParams
                        )
                    }
                }
            }
        }
    }

    if (previewContent != null) {
        val configuration = LocalConfiguration.current
        val isLandscape = configuration.screenWidthDp > configuration.screenHeightDp
        val panelAlpha by animateFloatAsState(
            targetValue = if (isDraggingSlider) 0.48f else 0.88f,
            label = "effectsPanelAlpha"
        )
        val diag = effectsState.videoDiagnostics
        val isDownloading = diag?.packDownloading == true || diag?.activationMode == "pack_downloading"
        val isRealModel = diag?.realModelActive == true
        val showFallbackRetry = !isDownloading && !isRealModel && onRetryVisionPackDownload != null

        val previewArea: @Composable (Modifier) -> Unit = { areaModifier ->
            Box(
                modifier = areaModifier.background(Color.Black)
            ) {
                previewContent()

                // AI status badge (top-left)
                Box(
                    modifier = Modifier
                        .align(Alignment.TopStart)
                        .windowInsetsPadding(
                            WindowInsets.statusBars
                                .union(WindowInsets.displayCutout.only(WindowInsetsSides.Start))
                        )
                        .padding(start = 12.dp, top = 10.dp)
                        .clip(RoundedCornerShape(999.dp))
                        .then(
                            if (showFallbackRetry) {
                                Modifier.clickable { onRetryVisionPackDownload?.invoke() }
                            } else {
                                Modifier
                            }
                        )
                ) {
                    val statusText = when {
                        isDownloading -> aiDownloadingLabel
                        isRealModel -> {
                            val backend = diag?.backendKind?.takeIf { it.isNotBlank() && it != "unknown" }
                            if (backend != null) "$aiReadyLabel · $backend" else aiReadyLabel
                        }
                        else -> aiFallbackLabel
                    }
                    StatusBadgePill(
                        text = statusText,
                        tone = when {
                            isDownloading -> BadgeTone.Accent
                            isRealModel -> BadgeTone.Success
                            else -> BadgeTone.Warning
                        },
                        icon = if (isDownloading || !isRealModel) Icons.Rounded.CloudDownload else Icons.Rounded.VerifiedUser
                    )
                }

                // Active comparing banner
                if (isComparingOriginal) {
                    Box(
                        modifier = Modifier
                            .align(Alignment.BottomStart)
                            .windowInsetsPadding(WindowInsets.displayCutout.only(WindowInsetsSides.Start))
                            .padding(start = 12.dp, bottom = 12.dp)
                            .clip(RoundedCornerShape(999.dp))
                            .background(Color(0xCC0F172A))
                            .border(1.dp, Color(0x55FFFFFF), RoundedCornerShape(999.dp))
                            .padding(horizontal = 10.dp, vertical = 5.dp)
                    ) {
                        Text(
                            text = compareActiveLabel,
                            color = Color.White,
                            fontSize = 11.sp,
                            fontWeight = FontWeight.SemiBold
                        )
                    }
                }

                // Hold-to-compare-original pill (bottom-right)
                if (onCompareOriginalChanged != null) {
                    Row(
                        modifier = Modifier
                            .align(Alignment.BottomEnd)
                            .padding(end = 12.dp, bottom = 12.dp)
                            .clip(RoundedCornerShape(999.dp))
                            .background(
                                if (isComparingOriginal) p.accent else Color(0xB80F172A)
                            )
                            .border(
                                1.dp,
                                if (isComparingOriginal) Color.White else Color(0x44FFFFFF),
                                RoundedCornerShape(999.dp)
                            )
                            .pointerInput(Unit) {
                                detectTapGestures(
                                    onPress = {
                                        compareActiveRef[0] = true
                                        isComparingOriginal = true
                                        latestCompareChanged.value?.invoke(true)
                                        try {
                                            tryAwaitRelease()
                                        } finally {
                                            compareActiveRef[0] = false
                                            isComparingOriginal = false
                                            latestCompareChanged.value?.invoke(false)
                                        }
                                    }
                                )
                            }
                            .padding(horizontal = 12.dp, vertical = 7.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(5.dp)
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.Compare,
                            contentDescription = compareHoldLabel,
                            tint = Color.White,
                            modifier = Modifier.size(16.dp)
                        )
                        Text(
                            text = compareHoldLabel,
                            color = Color.White,
                            fontSize = 11.5.sp,
                            fontWeight = FontWeight.Bold
                        )
                    }
                }
            }
        }

        Dialog(
            onDismissRequest = onDismiss,
            properties = DialogProperties(
                usePlatformDefaultWidth = false,
                decorFitsSystemWindows = false
            )
        ) {
            val dialogWindow = (LocalView.current.parent as? DialogWindowProvider)?.window
            SideEffect {
                dialogWindow?.let { w ->
                    WindowCompat.setDecorFitsSystemWindows(w, false)
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
                        w.attributes = w.attributes.apply {
                            layoutInDisplayCutoutMode = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
                            } else {
                                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
                            }
                        }
                    }
                    w.setLayout(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.MATCH_PARENT
                    )
                }
            }
            if (isLandscape) {
                Row(
                    modifier = Modifier
                        .fillMaxSize()
                        .background(Color.Black)
                ) {
                    previewArea(
                        Modifier
                            .fillMaxHeight()
                            .weight(1.1f)
                    )
                    Surface(
                        modifier = Modifier
                            .fillMaxHeight()
                            .weight(0.9f),
                        shape = RoundedCornerShape(topStart = 20.dp, bottomStart = 20.dp),
                        color = p.surface.copy(alpha = panelAlpha),
                        contentColor = p.text
                    ) {
                        Box(modifier = Modifier.windowInsetsPadding(WindowInsets.statusBars)) {
                            panelBody(true)
                        }
                    }
                }
            } else {
                Column(
                    modifier = Modifier
                        .fillMaxSize()
                        .background(Color.Black)
                ) {
                    previewArea(
                        Modifier
                            .fillMaxWidth()
                            .weight(1.15f)
                    )
                    Surface(
                        modifier = Modifier
                            .fillMaxWidth()
                            .weight(0.95f),
                        shape = RoundedCornerShape(topStart = 20.dp, topEnd = 20.dp),
                        color = p.surface.copy(alpha = panelAlpha),
                        contentColor = p.text
                    ) {
                        panelBody(true)
                    }
                }
            }
        }
    } else {
        val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
        ModalBottomSheet(
            onDismissRequest = onDismiss,
            sheetState = sheetState,
            dragHandle = null,
            scrimColor = Color.Black.copy(alpha = 0.14f),
            windowInsets = WindowInsets.statusBars,
            containerColor = p.surface,
            contentColor = p.text
        ) {
            panelBody(false)
        }
    }
}

@Composable
private fun VirtualBackgroundSection(
    cfg: VideoEffectConfigUi,
    presets: List<VirtualBackgroundPresetUi>,
    strings: VideoEffectsSheetStrings,
    fillHeight: Boolean = false,
    onSliderDragChanged: (Boolean) -> Unit = {},
    onSelectPreset: (VirtualBackgroundPresetUi) -> Unit,
    onAddCustomClick: () -> Unit,
    onRemoveCustom: (String) -> Unit,
    onUpdateConfig: (VideoEffectConfigUi) -> Unit
) {
    val p = CohavoraThemeTokens.palette
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .then(if (fillHeight) Modifier.fillMaxHeight() else Modifier.heightIn(max = 400.dp))
            .verticalScroll(rememberScrollState()),
        verticalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        CohavoraCard(
            containerColor = p.surfaceAlt,
            cornerRadius = 16.dp,
            contentPadding = PaddingValues(horizontal = 14.dp, vertical = if (fillHeight) 10.dp else 14.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Text(
                    text = strings.bgPresetsTitle,
                    color = p.text,
                    fontWeight = FontWeight.Bold,
                    fontSize = 14.sp
                )
                CohavoraOutlineButton(
                    text = strings.bgAddCustomImage,
                    icon = Icons.Rounded.AddPhotoAlternate,
                    height = 34.dp,
                    onClick = onAddCustomClick
                )
            }

            Spacer(Modifier.height(if (fillHeight) 6.dp else 10.dp))

            // MVD: LazyRow(key = { it.id }) + stateless VirtualBgPresetDelegate
            LazyRow(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                items(presets, key = { it.id }) { item ->
                    val isSelected = isPresetSelected(cfg, item)
                    val displayTitle = when (item.kind) {
                        VirtualBackgroundPresetKind.Off -> strings.presetOffLabel
                        VirtualBackgroundPresetKind.Blur -> strings.presetBlurLabel
                        else -> item.title
                    }
                    VirtualBgPresetDelegate(
                        preset = item,
                        displayTitle = displayTitle,
                        isSelected = isSelected,
                        onSelect = { onSelectPreset(item) },
                        onRemove = if (item.isCustom) ({ onRemoveCustom(item.id) }) else null
                    )
                }
            }

            if (cfg.virtualBackground.mode == VirtualBackgroundModeUi.Image &&
                cfg.virtualBackground.imagePath.isNotBlank()
            ) {
                Spacer(Modifier.height(if (fillHeight) 6.dp else 10.dp))
                Text(
                    text = "${strings.bgActiveImageLabel}: ${cfg.virtualBackground.imagePath.substringAfterLast('/')}",
                    color = p.accent,
                    fontSize = 11.5.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }

            Spacer(Modifier.height(if (fillHeight) 6.dp else 10.dp))
            EffectSliderRow(
                label = strings.bgBlurStrength,
                value = cfg.virtualBackground.blurStrength,
                valueRange = 0f..1f,
                enabled = cfg.virtualBackground.mode == VirtualBackgroundModeUi.Blur,
                onDragChanged = onSliderDragChanged,
                onValueChange = { v ->
                    onUpdateConfig(
                        cfg.copy(virtualBackground = cfg.virtualBackground.copy(blurStrength = v))
                    )
                }
            )
            EffectSliderRow(
                label = strings.bgEdgeFeather,
                value = cfg.virtualBackground.edgeFeather,
                valueRange = 0f..1f,
                enabled = cfg.virtualBackground.mode == VirtualBackgroundModeUi.Blur ||
                    cfg.virtualBackground.mode == VirtualBackgroundModeUi.Image,
                onDragChanged = onSliderDragChanged,
                onValueChange = { v ->
                    onUpdateConfig(
                        cfg.copy(virtualBackground = cfg.virtualBackground.copy(edgeFeather = v))
                    )
                }
            )

            Spacer(Modifier.height(6.dp))
            Text(
                text = strings.bgHint,
                color = p.textMuted,
                fontSize = 11.sp,
                lineHeight = 15.sp
            )
        }
        Spacer(Modifier.height(18.dp))
    }
}

/**
 * Stateless MVD item delegate representing a single virtual background preset tile in `LazyRow`.
 */
@Composable
fun VirtualBgPresetDelegate(
    preset: VirtualBackgroundPresetUi,
    displayTitle: String,
    isSelected: Boolean,
    onSelect: () -> Unit,
    onRemove: (() -> Unit)? = null,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val borderColor = if (isSelected) p.accent else p.border
    val borderWidth = if (isSelected) 2.dp else 1.dp

    Column(
        modifier = modifier
            .width(86.dp)
            .clip(RoundedCornerShape(14.dp))
            .clickable(enabled = preset.available, onClick = onSelect),
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .height(62.dp)
                .clip(RoundedCornerShape(14.dp))
                .background(
                    Brush.linearGradient(
                        listOf(Color(preset.swatchStartArgb), Color(preset.swatchEndArgb))
                    )
                )
                .border(borderWidth, borderColor, RoundedCornerShape(14.dp)),
            contentAlignment = Alignment.Center
        ) {
            val icon = when (preset.kind) {
                VirtualBackgroundPresetKind.Off -> Icons.Rounded.VisibilityOff
                VirtualBackgroundPresetKind.Blur -> Icons.Rounded.BlurOn
                VirtualBackgroundPresetKind.Image -> Icons.Rounded.Image
                VirtualBackgroundPresetKind.Plugin -> Icons.Rounded.Extension
            }
            Icon(
                imageVector = icon,
                contentDescription = displayTitle,
                tint = Color.White.copy(alpha = 0.9f),
                modifier = Modifier.size(22.dp)
            )

            if (isSelected) {
                Box(
                    modifier = Modifier
                        .align(Alignment.TopStart)
                        .padding(5.dp)
                        .size(18.dp)
                        .clip(CircleShape)
                        .background(p.accent),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = Icons.Rounded.Check,
                        contentDescription = null,
                        tint = p.onAccent,
                        modifier = Modifier.size(12.dp)
                    )
                }
            }

            if (onRemove != null) {
                Box(
                    modifier = Modifier
                        .align(Alignment.TopEnd)
                        .padding(4.dp)
                        .size(18.dp)
                        .clip(CircleShape)
                        .background(Color(0x99000000))
                        .clickable(onClick = onRemove),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = Icons.Rounded.Close,
                        contentDescription = null,
                        tint = Color.White,
                        modifier = Modifier.size(11.dp)
                    )
                }
            }
        }
        Spacer(Modifier.height(4.dp))
        Text(
            text = displayTitle,
            color = if (isSelected) p.accent else p.textSub,
            fontSize = 11.sp,
            fontWeight = if (isSelected) FontWeight.Bold else FontWeight.Medium,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis
        )
    }
}

@Composable
private fun BeautyAndReshapeSection(
    cfg: VideoEffectConfigUi,
    strings: VideoEffectsSheetStrings,
    fillHeight: Boolean = false,
    onSliderDragChanged: (Boolean) -> Unit = {},
    onUpdateConfig: (VideoEffectConfigUi) -> Unit,
    onResetBeauty: () -> Unit,
    onResetReshape: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .then(if (fillHeight) Modifier.fillMaxHeight() else Modifier.heightIn(max = 400.dp))
            .verticalScroll(rememberScrollState()),
        verticalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        // Card 1: Skin Beauty
        CohavoraCard(
            containerColor = p.surfaceAlt,
            cornerRadius = 16.dp,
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
                        imageVector = Icons.Rounded.FaceRetouchingNatural,
                        contentDescription = null,
                        tint = p.accent,
                        modifier = Modifier.size(18.dp)
                    )
                    Text(
                        text = strings.beautyTitle,
                        color = p.text,
                        fontWeight = FontWeight.Bold,
                        fontSize = 14.sp
                    )
                }
                TextButton(onClick = onResetBeauty) {
                    Icon(Icons.Rounded.RestartAlt, contentDescription = null, tint = p.accent, modifier = Modifier.size(15.dp))
                    Spacer(Modifier.width(3.dp))
                    Text(strings.resetSection, color = p.accent, fontSize = 12.sp)
                }
            }

            CohavoraSwitchRow(
                title = strings.beautyEnableTitle,
                subtitle = strings.beautyEnableSub,
                checked = cfg.beauty.enabled,
                onCheckedChange = { enabled ->
                    onUpdateConfig(cfg.copy(beauty = cfg.beauty.copy(enabled = enabled)))
                }
            )
            HorizontalDivider(color = p.border)
            Spacer(Modifier.height(6.dp))

            val b = cfg.beauty
            val lutPresetLabel = strings.beautyLutPresetLabel
                ?: stringResource(R.string.meeting_effects_beauty_lut_preset)
            val lutOriginalLabel = strings.beautyLutOriginal
                ?: stringResource(R.string.meeting_effects_beauty_lut_original)
            val lutNaturalLabel = strings.beautyLutNatural
                ?: stringResource(R.string.meeting_effects_beauty_lut_natural)
            val lutClearLabel = strings.beautyLutClear
                ?: stringResource(R.string.meeting_effects_beauty_lut_clear)
            val lutWarmLabel = strings.beautyLutWarm
                ?: stringResource(R.string.meeting_effects_beauty_lut_warm)
            val backlightLabel = strings.beautyBacklight
                ?: stringResource(R.string.meeting_effects_beauty_backlight)
            val underEyeLabel = strings.beautyUnderEye
                ?: stringResource(R.string.meeting_effects_beauty_under_eye)
            val fineRetouchTitle = strings.beautyFineRetouchTitle
                ?: stringResource(R.string.meeting_effects_beauty_fine_retouch)
            val teethWhitenLabel = strings.beautyTeethWhiten
                ?: stringResource(R.string.meeting_effects_beauty_teeth_whiten)
            val eyeBrightenLabel = strings.beautyEyeBrighten
                ?: stringResource(R.string.meeting_effects_beauty_eye_brighten)
            val nasolabialLabel = strings.beautyNasolabial
                ?: stringResource(R.string.meeting_effects_beauty_nasolabial)

            val lutOptions = remember(lutOriginalLabel, lutNaturalLabel, lutClearLabel, lutWarmLabel) {
                listOf(
                    "" to lutOriginalLabel,
                    "natural" to lutNaturalLabel,
                    "clear" to lutClearLabel,
                    "warm" to lutWarmLabel
                )
            }
            val activeLutId = if (lutOptions.any { it.first == b.lutId }) b.lutId else ""
            Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                Text(
                    text = lutPresetLabel,
                    color = p.textSub,
                    fontSize = 12.sp,
                    fontWeight = FontWeight.SemiBold
                )
                CohavoraComboBox(
                    options = lutOptions,
                    selected = activeLutId,
                    onSelect = { presetId ->
                        if (presetId.isNotEmpty()) {
                            val nextStrength = if (b.lutStrength <= 1e-4f) 0.65f else b.lutStrength
                            onUpdateConfig(
                                cfg.copy(
                                    beauty = b.copy(
                                        enabled = true,
                                        lutId = presetId,
                                        lutStrength = nextStrength
                                    )
                                )
                            )
                        } else {
                            onUpdateConfig(
                                cfg.copy(
                                    beauty = b.copy(
                                        lutId = "",
                                        lutStrength = 0f
                                    )
                                )
                            )
                        }
                    }
                )
            }
            Spacer(Modifier.height(4.dp))

            EffectSliderRow(strings.beautySmooth, b.smooth, 0f..1f, b.enabled, onDragChanged = onSliderDragChanged) {
                onUpdateConfig(cfg.copy(beauty = b.copy(smooth = it)))
            }
            EffectSliderRow(strings.beautyWhiten, b.whiten, 0f..1f, b.enabled, onDragChanged = onSliderDragChanged) {
                onUpdateConfig(cfg.copy(beauty = b.copy(whiten = it)))
            }
            EffectSliderRow(strings.beautyRosiness, b.rosiness, 0f..1f, b.enabled, onDragChanged = onSliderDragChanged) {
                onUpdateConfig(cfg.copy(beauty = b.copy(rosiness = it)))
            }
            EffectSliderRow(strings.beautySharpen, b.sharpen, 0f..1f, b.enabled, onDragChanged = onSliderDragChanged) {
                onUpdateConfig(cfg.copy(beauty = b.copy(sharpen = it)))
            }
            EffectSliderRow(strings.beautyLutStrength, b.lutStrength, 0f..1f, b.enabled, onDragChanged = onSliderDragChanged) {
                onUpdateConfig(cfg.copy(beauty = b.copy(lutStrength = it)))
            }
            EffectSliderRow(backlightLabel, b.backlight, 0f..1f, b.enabled, onDragChanged = onSliderDragChanged) {
                onUpdateConfig(cfg.copy(beauty = b.copy(backlight = it)))
            }
            EffectSliderRow(underEyeLabel, b.underEye, 0f..1f, b.enabled, onDragChanged = onSliderDragChanged) {
                onUpdateConfig(cfg.copy(beauty = b.copy(underEye = it)))
            }

            var fineRetouchExpanded by rememberSaveable {
                mutableStateOf(
                    b.teethWhiten > 1e-4f || b.eyeBrighten > 1e-4f || b.nasolabial > 1e-4f
                )
            }
            Spacer(Modifier.height(4.dp))
            HorizontalDivider(color = p.border)
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(8.dp))
                    .clickable { fineRetouchExpanded = !fineRetouchExpanded }
                    .padding(vertical = 8.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Text(
                    text = fineRetouchTitle,
                    color = p.text,
                    fontSize = 12.5.sp,
                    fontWeight = FontWeight.SemiBold
                )
                Icon(
                    imageVector = if (fineRetouchExpanded) {
                        Icons.Rounded.KeyboardArrowUp
                    } else {
                        Icons.Rounded.KeyboardArrowDown
                    },
                    contentDescription = fineRetouchTitle,
                    tint = p.textSub,
                    modifier = Modifier.size(18.dp)
                )
            }
            if (fineRetouchExpanded) {
                EffectSliderRow(teethWhitenLabel, b.teethWhiten, 0f..1f, b.enabled, onDragChanged = onSliderDragChanged) {
                    onUpdateConfig(cfg.copy(beauty = b.copy(teethWhiten = it)))
                }
                EffectSliderRow(eyeBrightenLabel, b.eyeBrighten, 0f..1f, b.enabled, onDragChanged = onSliderDragChanged) {
                    onUpdateConfig(cfg.copy(beauty = b.copy(eyeBrighten = it)))
                }
                EffectSliderRow(nasolabialLabel, b.nasolabial, 0f..1f, b.enabled, onDragChanged = onSliderDragChanged) {
                    onUpdateConfig(cfg.copy(beauty = b.copy(nasolabial = it)))
                }
            }
        }

        // Card 2: 8-Dim Facial Reshape
        CohavoraCard(
            containerColor = p.surfaceAlt,
            cornerRadius = 16.dp,
            contentPadding = PaddingValues(14.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Text(
                    text = strings.reshapeTitle,
                    color = p.text,
                    fontWeight = FontWeight.Bold,
                    fontSize = 14.sp
                )
                TextButton(onClick = onResetReshape) {
                    Icon(Icons.Rounded.RestartAlt, contentDescription = null, tint = p.accent, modifier = Modifier.size(15.dp))
                    Spacer(Modifier.width(3.dp))
                    Text(strings.resetSection, color = p.accent, fontSize = 12.sp)
                }
            }

            CohavoraSwitchRow(
                title = strings.reshapeEnableTitle,
                subtitle = strings.reshapeEnableSub,
                checked = cfg.reshape.enabled,
                onCheckedChange = { enabled ->
                    onUpdateConfig(cfg.copy(reshape = cfg.reshape.copy(enabled = enabled)))
                }
            )

            // Max Faces (1 / 2)
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 14.dp, vertical = 6.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Text(
                    text = strings.reshapeMaxFacesLabel,
                    color = p.textSub,
                    fontSize = 12.sp,
                    fontWeight = FontWeight.SemiBold
                )
                Row(
                    modifier = Modifier
                        .clip(RoundedCornerShape(999.dp))
                        .background(p.surface)
                        .border(1.dp, p.border, RoundedCornerShape(999.dp))
                        .padding(3.dp),
                    horizontalArrangement = Arrangement.spacedBy(4.dp)
                ) {
                    listOf(
                        1 to strings.reshapeMaxFacesOne,
                        2 to strings.reshapeMaxFacesTwo
                    ).forEach { (count, label) ->
                        val selected = cfg.reshape.maxFaces == count
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(999.dp))
                                .background(if (selected) p.accent else Color.Transparent)
                                .clickable {
                                    onUpdateConfig(cfg.copy(reshape = cfg.reshape.copy(maxFaces = count)))
                                }
                                .padding(horizontal = 10.dp, vertical = 4.dp)
                        ) {
                            Text(
                                text = label,
                                color = if (selected) p.onAccent else p.textSub,
                                fontSize = 11.sp,
                                fontWeight = FontWeight.Bold
                            )
                        }
                    }
                }
            }

            HorizontalDivider(color = p.border)
            Spacer(Modifier.height(6.dp))

            val r = cfg.reshape
            EffectSliderRow(strings.reshapeSlimFace, r.slimFace, 0f..1f, r.enabled, onDragChanged = onSliderDragChanged) {
                onUpdateConfig(cfg.copy(reshape = r.copy(slimFace = it)))
            }
            EffectSliderRow(strings.reshapeJawSlim, r.jawSlim, 0f..1f, r.enabled, onDragChanged = onSliderDragChanged) {
                onUpdateConfig(cfg.copy(reshape = r.copy(jawSlim = it)))
            }
            EffectSliderRow(strings.reshapeChinLength, r.chinLength, -1f..1f, r.enabled, signed = true, onDragChanged = onSliderDragChanged) {
                onUpdateConfig(cfg.copy(reshape = r.copy(chinLength = it)))
            }
            EffectSliderRow(strings.reshapeEyeEnlarge, r.eyeEnlarge, 0f..1f, r.enabled, onDragChanged = onSliderDragChanged) {
                onUpdateConfig(cfg.copy(reshape = r.copy(eyeEnlarge = it)))
            }
            EffectSliderRow(strings.reshapeNoseSlim, r.noseSlim, 0f..1f, r.enabled, onDragChanged = onSliderDragChanged) {
                onUpdateConfig(cfg.copy(reshape = r.copy(noseSlim = it)))
            }
            EffectSliderRow(strings.reshapeMouthWidth, r.mouthWidth, -1f..1f, r.enabled, signed = true, onDragChanged = onSliderDragChanged) {
                onUpdateConfig(cfg.copy(reshape = r.copy(mouthWidth = it)))
            }
            EffectSliderRow(strings.reshapeForehead, r.forehead, -1f..1f, r.enabled, signed = true, onDragChanged = onSliderDragChanged) {
                onUpdateConfig(cfg.copy(reshape = r.copy(forehead = it)))
            }
            EffectSliderRow(strings.reshapeBrowLift, r.browLift, -1f..1f, r.enabled, signed = true, onDragChanged = onSliderDragChanged) {
                onUpdateConfig(cfg.copy(reshape = r.copy(browLift = it)))
            }
        }
        Spacer(Modifier.height(18.dp))
    }
}

@Composable
private fun PluginsAndSchemaSection(
    effectsState: MediaEffectsUiState,
    strings: VideoEffectsSheetStrings,
    fillHeight: Boolean = false,
    onSliderDragChanged: (Boolean) -> Unit = {},
    onTogglePluginActive: (pluginId: String, active: Boolean) -> Unit,
    onRefreshCatalog: () -> Unit,
    onImportChvpackClick: () -> Unit,
    onLoadSchema: (pluginId: String) -> Unit,
    onApplyPluginParams: (pluginId: String, paramsJson: String) -> Unit
) {
    val p = CohavoraThemeTokens.palette
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .then(if (fillHeight) Modifier.fillMaxHeight() else Modifier.heightIn(max = 460.dp)),
        verticalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        // E2EE status + import/refresh toolbar
        StatusBadgePill(
            text = if (effectsState.e2eeRequired) strings.e2eeRequiredBadge else strings.standardRoomBadge,
            tone = if (effectsState.e2eeRequired) BadgeTone.Warning else BadgeTone.Accent,
            icon = if (effectsState.e2eeRequired) Icons.Rounded.Lock else Icons.Rounded.VerifiedUser
        )

        Row(
            modifier = Modifier
                .fillMaxWidth()
                .horizontalScroll(rememberScrollState()),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            CohavoraPrimaryButton(
                text = strings.importChvpackBtn,
                icon = Icons.Rounded.FileUpload,
                height = 36.dp,
                onClick = onImportChvpackClick
            )
            CohavoraOutlineButton(
                text = strings.refreshCatalogBtn,
                icon = Icons.Rounded.Refresh,
                height = 36.dp,
                onClick = onRefreshCatalog
            )
            CohavoraOutlineButton(
                text = strings.schemaLoadBuiltinBtn,
                height = 36.dp,
                onClick = { onLoadSchema(MediaEffectsController.BUILTIN_VIDEO_EFFECT_SCHEMA_ID) }
            )
        }

        // MVD: LazyColumn(key = { it.pluginId }) + stateless PluginCatalogItemDelegate
        if (effectsState.catalog.isEmpty()) {
            CohavoraCard(
                containerColor = p.surfaceAlt,
                cornerRadius = 14.dp,
                contentPadding = PaddingValues(14.dp)
            ) {
                Text(strings.emptyCatalogTitle, color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                Spacer(Modifier.height(4.dp))
                Text(strings.emptyCatalogSub, color = p.textSub, fontSize = 12.sp)
            }
        } else {
            LazyColumn(
                modifier = Modifier
                    .fillMaxWidth()
                    .heightIn(min = 90.dp, max = 210.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                items(effectsState.catalog, key = { it.pluginId }) { item ->
                    PluginCatalogItemDelegate(
                        item = item,
                        isSelectedForSchema = effectsState.selectedSchemaPluginId == item.pluginId,
                        strings = strings,
                        onSelect = { onLoadSchema(item.pluginId) },
                        onToggleActive = { next -> onTogglePluginActive(item.pluginId, next) }
                    )
                }
            }
        }

        // Dynamic JSON Schema controls
        val schemaJson = effectsState.selectedSchemaJson
        val schemaPluginId = effectsState.selectedSchemaPluginId
        if (!schemaJson.isNullOrBlank() && !schemaPluginId.isNullOrBlank()) {
            DynamicEffectSchemaForm(
                pluginId = schemaPluginId,
                schemaJson = schemaJson,
                initialValuesJson = if (schemaPluginId == MediaEffectsController.BUILTIN_VIDEO_EFFECT_SCHEMA_ID) {
                    effectsState.videoConfig.toJsonString()
                } else {
                    effectsState.videoConfig.externalPlugin.pluginParamsJson
                },
                title = "${strings.schemaCardTitle} · $schemaPluginId",
                applyLabel = strings.schemaApplyBtn,
                onSliderDragChanged = onSliderDragChanged,
                onApplyParams = { json -> onApplyPluginParams(schemaPluginId, json) }
            )
        } else {
            CohavoraCard(
                containerColor = p.surfaceAlt,
                cornerRadius = 14.dp,
                contentPadding = PaddingValues(12.dp)
            ) {
                Text(
                    text = strings.schemaEmptyHint,
                    color = p.textSub,
                    fontSize = 12.sp
                )
            }
        }
        Spacer(Modifier.height(18.dp))
    }
}

/**
 * Stateless MVD row delegate representing a single plugin catalog entry inside `LazyColumn`.
 */
@Composable
fun PluginCatalogItemDelegate(
    item: PluginCatalogItemUi,
    isSelectedForSchema: Boolean,
    strings: VideoEffectsSheetStrings,
    onSelect: () -> Unit,
    onToggleActive: (Boolean) -> Unit,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val border = if (isSelectedForSchema) p.accent else p.border

    CohavoraCard(
        modifier = modifier,
        containerColor = p.surfaceAlt,
        borderColor = border,
        cornerRadius = 14.dp,
        onClick = onSelect,
        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 10.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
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
                    StatusBadgePill(
                        text = "v${item.version}",
                        tone = BadgeTone.Accent
                    )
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
                        StatusBadgePill(strings.badgeAudio, BadgeTone.Accent)
                    }
                    if (item.supportsVideo) {
                        StatusBadgePill(strings.badgeVideo, BadgeTone.Accent)
                    }
                    if (item.supportsInference) {
                        StatusBadgePill(strings.badgeInference, BadgeTone.Accent)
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

private enum class SchemaFieldType {
    Boolean,
    Number,
    Integer,
    Enum,
    String
}

private data class SchemaFieldSpec(
    val key: String,
    val path: String,
    val label: String,
    val type: SchemaFieldType,
    val defaultValue: Any?,
    val minValue: Float = 0f,
    val maxValue: Float = 1f,
    val options: List<Pair<String, String>> = emptyList(),
    val visibleWhenPath: String? = null,
    val visibleWhenEquals: String? = null
)

@Composable
fun DynamicEffectSchemaForm(
    pluginId: String,
    schemaJson: String,
    initialValuesJson: String,
    title: String,
    applyLabel: String,
    onSliderDragChanged: (Boolean) -> Unit = {},
    onApplyParams: (String) -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val specs = remember(pluginId, schemaJson) { parseSchemaFields(schemaJson) }
    val values = remember(pluginId, schemaJson, initialValuesJson) {
        mutableStateMapOf<String, Any?>().apply {
            val initObj = runCatching { JSONObject(initialValuesJson) }.getOrNull()
            for (spec in specs) {
                val initVal = lookupJsonPath(initObj, spec.path) ?: spec.defaultValue
                put(spec.path, initVal)
            }
        }
    }

    CohavoraCard(
        containerColor = p.surfaceAlt,
        cornerRadius = 14.dp,
        contentPadding = PaddingValues(12.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Text(
                text = title,
                color = p.text,
                fontWeight = FontWeight.Bold,
                fontSize = 13.sp,
                modifier = Modifier.weight(1f),
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
            CohavoraPrimaryButton(
                text = applyLabel,
                height = 32.dp,
                onClick = {
                    val out = JSONObject()
                    for (spec in specs) {
                        val v = values[spec.path] ?: spec.defaultValue
                        if (v != null) {
                            insertJsonPath(out, spec.path, v)
                        }
                    }
                    onApplyParams(out.toString())
                }
            )
        }
        Spacer(Modifier.height(8.dp))
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .heightIn(max = 170.dp)
                .verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            specs.forEach { spec ->
                val condPath = spec.visibleWhenPath
                val condEq = spec.visibleWhenEquals
                val visible = if (condPath != null && condEq != null) {
                    values[condPath]?.toString() == condEq
                } else {
                    true
                }
                if (!visible) return@forEach

                when (spec.type) {
                    SchemaFieldType.Boolean -> {
                        val checked = (values[spec.path] as? Boolean) ?: (spec.defaultValue as? Boolean) ?: false
                        CohavoraSwitchRow(
                            title = spec.label,
                            checked = checked,
                            onCheckedChange = { values[spec.path] = it }
                        )
                    }
                    SchemaFieldType.Number -> {
                        val cur = ((values[spec.path] as? Number)?.toFloat()
                            ?: (spec.defaultValue as? Number)?.toFloat()
                            ?: spec.minValue).coerceIn(spec.minValue, spec.maxValue)
                        EffectSliderRow(
                            label = spec.label,
                            value = cur,
                            valueRange = spec.minValue..spec.maxValue,
                            enabled = true,
                            signed = spec.minValue < 0f,
                            onDragChanged = onSliderDragChanged,
                            onValueChange = { values[spec.path] = it }
                        )
                    }
                    SchemaFieldType.Integer -> {
                        val cur = ((values[spec.path] as? Number)?.toFloat()
                            ?: (spec.defaultValue as? Number)?.toFloat()
                            ?: spec.minValue).coerceIn(spec.minValue, spec.maxValue)
                        EffectSliderRow(
                            label = spec.label,
                            value = cur,
                            valueRange = spec.minValue..spec.maxValue,
                            enabled = true,
                            isInteger = true,
                            onDragChanged = onSliderDragChanged,
                            onValueChange = { values[spec.path] = it.roundToInt() }
                        )
                    }
                    SchemaFieldType.Enum -> {
                        val curStr = values[spec.path]?.toString() ?: spec.options.firstOrNull()?.first.orEmpty()
                        Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
                            Text(spec.label, color = p.textSub, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
                            if (spec.options.size >= 3) {
                                CohavoraComboBox(
                                    options = spec.options,
                                    selected = curStr,
                                    onSelect = { values[spec.path] = it },
                                )
                            } else {
                                Row(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .horizontalScroll(rememberScrollState()),
                                    horizontalArrangement = Arrangement.spacedBy(6.dp)
                                ) {
                                    spec.options.forEach { (valStr, optLabel) ->
                                        val sel = curStr == valStr
                                        Surface(
                                            modifier = Modifier
                                                .clip(RoundedCornerShape(999.dp))
                                                .clickable { values[spec.path] = valStr },
                                            shape = RoundedCornerShape(999.dp),
                                            color = if (sel) p.accentSoft else p.surface,
                                            border = BorderStroke(1.dp, if (sel) p.accent else p.border)
                                        ) {
                                            Text(
                                                text = optLabel,
                                                color = if (sel) p.accent else p.textSub,
                                                fontSize = 11.5.sp,
                                                fontWeight = FontWeight.SemiBold,
                                                modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp)
                                            )
                                        }
                                    }
                                }
                            }
                        }
                    }
                    SchemaFieldType.String -> {
                        val curStr = values[spec.path]?.toString().orEmpty()
                        OutlinedTextField(
                            value = curStr,
                            onValueChange = { values[spec.path] = it },
                            label = { Text(spec.label, fontSize = 11.5.sp) },
                            singleLine = true,
                            modifier = Modifier.fillMaxWidth()
                        )
                    }
                }
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun EffectSliderRow(
    label: String,
    value: Float,
    valueRange: ClosedFloatingPointRange<Float>,
    enabled: Boolean,
    signed: Boolean = false,
    isInteger: Boolean = false,
    onDragChanged: (Boolean) -> Unit = {},
    onValueChange: (Float) -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val displayText = when {
        isInteger -> value.roundToInt().toString()
        signed -> String.format(Locale.US, "%+.2f", value)
        else -> "${(value * 100f).roundToInt()}%"
    }
    Column(modifier = Modifier.fillMaxWidth()) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Text(
                text = label,
                color = if (enabled) p.text else p.textMuted,
                fontSize = 12.5.sp,
                fontWeight = FontWeight.SemiBold
            )
            Text(
                text = displayText,
                color = if (enabled) p.accent else p.textMuted,
                fontSize = 12.sp,
                fontWeight = FontWeight.Bold
            )
        }
        Slider(
            value = value.coerceIn(valueRange.start, valueRange.endInclusive),
            onValueChange = { v ->
                onDragChanged(true)
                onValueChange(v)
            },
            onValueChangeFinished = {
                onDragChanged(false)
            },
            valueRange = valueRange,
            enabled = enabled,
            modifier = Modifier
                .fillMaxWidth()
                .height(30.dp),
            colors = SliderDefaults.colors(
                thumbColor = p.surface,
                activeTrackColor = p.accent,
                inactiveTrackColor = p.border
            ),
            thumb = {
                Box(
                    modifier = Modifier
                        .size(16.dp)
                        .clip(CircleShape)
                        .background(p.surface)
                        .border(
                            width = 2.5.dp,
                            color = if (enabled) p.accent else p.textMuted,
                            shape = CircleShape
                        )
                )
            },
            track = { sliderState ->
                val span = (sliderState.valueRange.endInclusive - sliderState.valueRange.start)
                    .coerceAtLeast(1e-5f)
                val fraction = ((sliderState.value - sliderState.valueRange.start) / span)
                    .coerceIn(0f, 1f)
                Box(
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(4.dp)
                        .clip(CircleShape)
                        .background(p.border)
                ) {
                    if (fraction > 0f) {
                        Box(
                            modifier = Modifier
                                .fillMaxWidth(fraction)
                                .height(4.dp)
                                .clip(CircleShape)
                                .background(if (enabled) p.accent else p.textMuted)
                        )
                    }
                }
            }
        )
    }
}

private fun isPresetSelected(cfg: VideoEffectConfigUi, preset: VirtualBackgroundPresetUi): Boolean =
    when (preset.kind) {
        VirtualBackgroundPresetKind.Off -> cfg.virtualBackground.mode == VirtualBackgroundModeUi.Off
        VirtualBackgroundPresetKind.Blur -> cfg.virtualBackground.mode == VirtualBackgroundModeUi.Blur
        VirtualBackgroundPresetKind.Image ->
            cfg.virtualBackground.mode == VirtualBackgroundModeUi.Image &&
                cfg.virtualBackground.imagePath == preset.imagePath
        VirtualBackgroundPresetKind.Plugin ->
            cfg.virtualBackground.mode == VirtualBackgroundModeUi.Plugin &&
                (preset.pluginId.isBlank() || cfg.externalPlugin.activePluginId == preset.pluginId)
    }

private fun parseSchemaFields(schemaJson: String): List<SchemaFieldSpec> {
    val out = mutableListOf<SchemaFieldSpec>()
    fun parseProp(fallbackKey: String, prop: JSONObject) {
        val key = prop.optString("key", fallbackKey).trim()
        if (key.isEmpty()) return
        val path = prop.optString("path", key).trim()
        val labelRaw = prop.optString("title", "").trim()
            .ifEmpty { prop.optString("label_key", key).substringAfterLast('.').replace('_', ' ') }
        val label = labelRaw.replaceFirstChar { it.uppercaseChar() }
        val typeStr = prop.optString("type", "string").lowercase(Locale.US)
        val hasEnum = prop.has("enum") && prop.optJSONArray("enum") != null
        val hasOptions = prop.has("options") && prop.optJSONArray("options") != null
        val vwObj = prop.optJSONObject("visible_when")
        val vwPath = vwObj?.optString("path")?.takeIf { it.isNotBlank() }
        val vwEq = vwObj?.opt("equals")?.toString()

        when {
            typeStr == "enum" || hasEnum || hasOptions -> {
                val opts = mutableListOf<Pair<String, String>>()
                val optArr = prop.optJSONArray("options")
                if (optArr != null) {
                    for (i in 0 until optArr.length()) {
                        val ov = optArr.opt(i)
                        if (ov is JSONObject) {
                            val valStr = ov.opt("value")?.toString().orEmpty()
                            val lbl = ov.optString("label", "")
                                .ifBlank { ov.optString("label_key", valStr).substringAfterLast('.').replace('_', ' ') }
                            opts += valStr to lbl
                        } else if (ov != null) {
                            opts += ov.toString() to ov.toString()
                        }
                    }
                } else {
                    val enumArr = prop.optJSONArray("enum")
                    if (enumArr != null) {
                        for (i in 0 until enumArr.length()) {
                            val s = enumArr.opt(i)?.toString().orEmpty()
                            opts += s to s
                        }
                    }
                }
                val def = prop.opt("default")?.toString() ?: opts.firstOrNull()?.first.orEmpty()
                out += SchemaFieldSpec(key, path, label, SchemaFieldType.Enum, def, options = opts, visibleWhenPath = vwPath, visibleWhenEquals = vwEq)
            }
            typeStr == "bool" || typeStr == "boolean" -> {
                out += SchemaFieldSpec(key, path, label, SchemaFieldType.Boolean, prop.optBoolean("default", false), visibleWhenPath = vwPath, visibleWhenEquals = vwEq)
            }
            typeStr == "int" || typeStr == "integer" -> {
                val minV = (if (prop.has("minimum")) prop.optDouble("minimum", 0.0) else prop.optDouble("min", 0.0)).toFloat()
                val maxV = (if (prop.has("maximum")) prop.optDouble("maximum", 100.0) else prop.optDouble("max", 100.0)).toFloat()
                out += SchemaFieldSpec(key, path, label, SchemaFieldType.Integer, prop.optInt("default", minV.roundToInt()), minV, maxOf(minV + 1f, maxV), visibleWhenPath = vwPath, visibleWhenEquals = vwEq)
            }
            typeStr == "float" || typeStr == "number" -> {
                val minV = (if (prop.has("minimum")) prop.optDouble("minimum", 0.0) else prop.optDouble("min", 0.0)).toFloat()
                val maxV = (if (prop.has("maximum")) prop.optDouble("maximum", 1.0) else prop.optDouble("max", 1.0)).toFloat()
                out += SchemaFieldSpec(key, path, label, SchemaFieldType.Number, prop.optDouble("default", minV.toDouble()).toFloat(), minV, maxOf(minV + 0.01f, maxV), visibleWhenPath = vwPath, visibleWhenEquals = vwEq)
            }
            else -> {
                out += SchemaFieldSpec(key, path, label, SchemaFieldType.String, prop.optString("default", ""), visibleWhenPath = vwPath, visibleWhenEquals = vwEq)
            }
        }
    }

    val rootObj = runCatching { JSONObject(schemaJson) }.getOrNull()
    if (rootObj != null) {
        val groups = rootObj.optJSONArray("groups")
        if (groups != null) {
            for (i in 0 until groups.length()) {
                val g = groups.optJSONObject(i) ?: continue
                val props = g.optJSONArray("properties") ?: continue
                for (j in 0 until props.length()) {
                    props.optJSONObject(j)?.let { parseProp("", it) }
                }
            }
        } else {
            val propsArr = rootObj.optJSONArray("properties")
            if (propsArr != null) {
                for (i in 0 until propsArr.length()) {
                    propsArr.optJSONObject(i)?.let { parseProp("", it) }
                }
            } else {
                val propsObj = rootObj.optJSONObject("properties")
                if (propsObj != null) {
                    val keys = propsObj.keys()
                    while (keys.hasNext()) {
                        val k = keys.next()
                        propsObj.optJSONObject(k)?.let { parseProp(k, it) }
                    }
                }
            }
        }
    } else {
        val rootArr = runCatching { JSONArray(schemaJson) }.getOrNull()
        if (rootArr != null) {
            for (i in 0 until rootArr.length()) {
                rootArr.optJSONObject(i)?.let { parseProp("", it) }
            }
        }
    }
    return out
}

private fun lookupJsonPath(root: JSONObject?, path: String): Any? {
    if (root == null) return null
    if (root.has(path)) return root.opt(path)
    val parts = path.split('.').filter { it.isNotEmpty() }
    var cur: Any? = root
    for (part in parts) {
        if (cur !is JSONObject || !cur.has(part)) return null
        cur = cur.opt(part)
    }
    return cur
}

private fun insertJsonPath(root: JSONObject, path: String, value: Any) {
    val parts = path.split('.').filter { it.isNotEmpty() }
    if (parts.size <= 1) {
        root.put(path, value)
        return
    }
    var cur = root
    for (i in 0 until parts.size - 1) {
        val part = parts[i]
        val next = cur.optJSONObject(part) ?: JSONObject().also { cur.put(part, it) }
        cur = next
    }
    cur.put(parts.last(), value)
}

private suspend fun copyContentUriToCache(
    context: Context,
    uri: Uri,
    subDir: String,
    fallbackName: String
): String? = withContext(Dispatchers.IO) {
    runCatching {
        val dir = File(context.cacheDir, subDir).apply { mkdirs() }
        val displayName = queryUriDisplayName(context, uri)
            ?.replace(Regex("[^A-Za-z0-9._-]"), "_")
            ?.takeIf { it.isNotBlank() }
            ?: fallbackName
        val dst = File(dir, "${System.currentTimeMillis()}_$displayName")
        context.contentResolver.openInputStream(uri)?.use { input ->
            dst.outputStream().use { output ->
                input.copyTo(output)
            }
        } ?: return@withContext null
        dst.absolutePath
    }.getOrNull()
}

private fun queryUriDisplayName(context: Context, uri: Uri): String? {
    if (uri.scheme == "file") return uri.lastPathSegment
    return runCatching {
        context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { cursor ->
            if (cursor.moveToFirst()) cursor.getString(0) else null
        }
    }.getOrNull()
}
