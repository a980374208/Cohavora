// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.settings

import android.Manifest
import android.content.ClipboardManager
import android.content.Context
import android.content.pm.PackageManager
import android.media.AudioDeviceCallback
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.util.Log
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.FastOutLinearInEasing
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import com.cohavora.core.designsystem.EffectBox
import com.cohavora.core.designsystem.EffectScene
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.ime
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.union
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.ChevronRight
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.Fingerprint
import androidx.compose.material.icons.rounded.Info
import androidx.compose.material.icons.rounded.Lock
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.Security
import androidx.compose.material.icons.rounded.Shield
import androidx.compose.material.icons.rounded.SmartToy
import androidx.compose.material.icons.rounded.Tune
import androidx.compose.material.icons.rounded.Videocam
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.BottomSheetDefaults
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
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
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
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
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.AvatarCircle
import com.cohavora.core.designsystem.BadgeTone
import com.cohavora.core.designsystem.CohavoraCard
import com.cohavora.core.designsystem.CohavoraOutlineButton
import com.cohavora.core.designsystem.CohavoraPrimaryButton
import com.cohavora.core.designsystem.CohavoraSwitchRow
import com.cohavora.core.designsystem.CohavoraTestTags
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.CohavoraComboBox
import com.cohavora.core.designsystem.CustomThemeHost
import com.cohavora.core.designsystem.LocalAppLanguage
import com.cohavora.core.designsystem.LocalVisualEffectMode
import com.cohavora.core.designsystem.StatusBadgePill
import com.cohavora.core.designsystem.cardAltGlass
import com.cohavora.core.designsystem.cardGlass
import com.cohavora.core.designsystem.controlPillGlass
import com.cohavora.core.designsystem.headerGlass
import com.cohavora.core.designsystem.inputGlass
import com.cohavora.core.designsystem.cohavoraSemanticsRoot
import com.cohavora.core.designsystem.hasCompactImeViewport
import com.cohavora.core.designsystem.rememberIsExpandedLayout
import com.cohavora.core.designsystem.tr
import com.cohavora.core.kernel.KernelInfoProvider
import com.cohavora.core.media.AiModelCapabilitiesResolver
import com.cohavora.core.media.AiModelCatalogClient
import com.cohavora.core.media.AiStreamingTransport
import com.cohavora.core.media.AudioDenoiseModeUi
import com.cohavora.core.media.MediaEffectsUiState
import com.cohavora.core.media.MicrophoneLevelMonitor
import com.cohavora.core.media.NativeSurfaceRendererBridge
import com.cohavora.core.media.PrejoinDeviceChecks
import com.cohavora.core.media.SettingsCameraPreviewView
import com.cohavora.core.media.SpeakerTestPlayer
import com.cohavora.core.media.SurfaceVideoCodecEncoder
import com.cohavora.feature.settings.effects.AudioDenoiseSettingsCard
import com.cohavora.feature.settings.effects.MediaDiagnosticsSummaryCard
import com.cohavora.feature.settings.effects.MediaEffectsSettingsStrings
import com.cohavora.feature.settings.effects.PluginPacksSettingsCard
import com.cohavora.core.model.AiAgentProfile
import com.cohavora.kernel.ProtocolNative
import com.cohavora.core.model.AiCaptionDisplayMode
import com.cohavora.core.model.AiChatMode
import com.cohavora.core.model.AiKeyStoragePolicy
import com.cohavora.core.model.AiModelCapabilities
import com.cohavora.core.model.AiProtocolDialect
import com.cohavora.core.model.AiReasoningEffort
import com.cohavora.core.model.AiSpeechProfile
import com.cohavora.core.model.AiSpeechSourceMode
import com.cohavora.core.model.AiTranslationWorkingMode
import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AppSettingsState
import com.cohavora.core.model.AppStringRef
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.AppUpdateStage
import com.cohavora.core.model.AppUpdateUi
import com.cohavora.core.model.VisualEffectMode
import com.cohavora.core.model.AppearanceMode
import com.cohavora.core.model.AudioRoute
import com.cohavora.core.model.CopilotProbeResultUi
import com.cohavora.core.model.EventStreamConnectionState
import com.cohavora.core.model.PresenceStatus
import com.cohavora.core.model.ResolvedAppLanguage
import com.cohavora.core.model.UserProfileDetail
import com.cohavora.core.model.VideoCodecPreference
import com.cohavora.core.model.CameraVideoPreset
import com.cohavora.core.model.WorkspaceMode
import kotlin.math.roundToInt
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

private enum class SettingsPickerSheet {
    VisualEffect,
    Language,
    Codec,
    AudioRoute,
    ProfileEdit,
    PasswordChange,
    AiModel,
    AiSpeechModel,
    AiProfile,
    AiSpeechProfile,
    AiTranslationProfile,
    AiProtocol,
    AiProviderPreset,
    AiVoicePreset,
    AiReasoning,
}

private val CHAT_ADVANCED_ENTRY_IDS = setOf(
    "ai_advanced_runtime",
    "ai_custom_headers",
    "ai_timeouts",
    "ai_context_history",
    "ai_clear_history",
)

private val SPEECH_ENTRY_IDS = setOf(
    "ai_voice_input",
    "ai_speech_source",
    "ai_vad_segmentation",
    "ai_speech_language",
    "ai_speech_advanced",
)

private val SPEECH_ADVANCED_ENTRY_IDS = setOf(
    "ai_vad_segmentation",
    "ai_speech_language",
    "ai_speech_advanced",
)

private val TRANSLATION_ADVANCED_ENTRY_IDS = setOf(
    "ai_translation_override",
)

@OptIn(ExperimentalMaterial3Api::class, ExperimentalLayoutApi::class)
@Composable
fun SettingsScreen(
    settings: AppSettingsState,
    userName: String = "",
    userSubtitle: String = "",
    userInitials: String = "",
    userProfile: UserProfileDetail = UserProfileDetail(),
    streamState: EventStreamConnectionState = EventStreamConnectionState.Disconnected,
    syncSeq: Long = 0L,
    appVersionName: String = "1.0.0",
    isMeetingCameraActive: Boolean = false,
    isMeetingMicActive: Boolean = false,
    deviceChecks: PrejoinDeviceChecks? = null,
    e2eeSessionActive: Boolean = false,
    activeMeetingCode: String? = null,
    onSelectVisualEffect: (VisualEffectMode) -> Unit,
    onToggleBackgroundIdlePowerSave: (Boolean) -> Unit = {},
    onPreviewPanelOpacityDelta: (Int) -> Unit = {},
    onCommitPanelOpacityDelta: (Int) -> Unit = {},
    onSelectAppearance: (AppearanceMode) -> Unit,
    onSelectLanguage: (AppLanguage) -> Unit = {},
    onUpdateSettings: ((AppSettingsState) -> AppSettingsState) -> Unit,
    onSelectCodec: (VideoCodecPreference) -> Unit,
    onSelectAudioRoute: (AudioRoute) -> Unit,
    onSetMeetingKey: (String) -> Boolean = { false },
    recentDiagnosticEvents: List<String> = emptyList(),
    onExportDiagnostics: () -> String? = { null },
    onCopyDiagnosticSummary: () -> String? = { null },
    onUpdateProfile: (nickname: String, signature: String, email: String, phone: String) -> Unit = { _, _, _, _ -> },
    canChangePassword: Boolean = false,
    onChangePassword: (currentPassword: String, newPassword: String, onFinished: (Boolean, String?) -> Unit) -> Unit = { _, _, done -> done(false, null) },
    biometricProtected: Boolean = false,
    biometricDeviceReady: Boolean = false,
    biometricStrongCrypto: Boolean = false,
    biometricCanEnable: Boolean = false,
    onToggleBiometric: (enable: Boolean, onFinished: (Boolean, String?) -> Unit) -> Unit = { _, done -> done(false, null) },
    logoutRequiresTwoOptionSheet: Boolean = false,
    onLogoutChoice: (keepBiometric: Boolean) -> Unit = {},
    onLogout: () -> Unit = {},
    bottomBarPadding: PaddingValues = PaddingValues(0.dp),
    modifier: Modifier = Modifier,
    appUpdate: AppUpdateUi? = null,
    onCheckUpdate: () -> Unit = {},
    onDownloadUpdate: () -> Unit = {},
    onInstallUpdate: () -> Unit = {},
    onCancelUpdate: () -> Unit = {},
    aiAssistantApiKey: String = "",
    onUpdateAiAssistantApiKey: (String) -> Unit = {},
    aiProbeResult: CopilotProbeResultUi = CopilotProbeResultUi(),
    aiApiKeyPersisted: Boolean = false,
    onProbeAiConnection: () -> Unit = {},
    onSelectAiProfile: (String) -> Unit = {},
    onCreateAiProfile: (String) -> Unit = {},
    onDeleteAiProfile: (String) -> Unit = {},
    onChangeAiKeyStoragePolicy: (AiKeyStoragePolicy) -> Unit = {},
    onUpdateActiveAiProfile: ((AiAgentProfile) -> AiAgentProfile) -> Unit = { transform ->
        onUpdateSettings { cur ->
            val p = transform(cur.activeAiProfile())
            val list = cur.effectiveAiProfiles().map { if (it.id == p.id) p else it }
            cur.copy(aiProfiles = list, aiAssistantEndpoint = p.endpoint, aiAssistantModel = p.model)
        }
    },
    navRequest: SettingsNavRequest? = null,
    onConsumeNavRequest: () -> Unit = {},
    onSubPageActiveChanged: (Boolean) -> Unit = {},
    onNavigateBackToCaller: (() -> Unit)? = null,
    dndPermissionGranted: Boolean = false,
    onRequestDndPermission: () -> Unit = {},
    aiVoiceApiKey: String = "",
    onUpdateAiVoiceApiKey: (String) -> Unit = {},
    aiVoiceProbeResult: CopilotProbeResultUi = CopilotProbeResultUi(),
    onProbeAiVoiceConnection: () -> Unit = {},
    aiHasSavedKey: Boolean = aiAssistantApiKey.isNotBlank() || aiApiKeyPersisted,
    onSaveAiApiKey: (String) -> Unit = { key -> onUpdateAiAssistantApiKey(key) },
    onClearAiApiKey: () -> Unit = { onUpdateAiAssistantApiKey("") },
    onProbeAiConfig: ((draftKeyOverride: String?) -> Unit)? = null,
    onDuplicateAiProfile: (String) -> Unit = { sourceId ->
        onUpdateSettings { cur ->
            val list = cur.effectiveAiProfiles()
            if (list.size >= AiAgentProfile.MAX_PROFILES) return@onUpdateSettings cur
            val src = list.firstOrNull { it.id == sourceId } ?: cur.activeAiProfile()
            val newId = "profile_${System.currentTimeMillis()}"
            val copySuffix = AppStrings.get(S.settings_ai_profile_copy_suffix)
            val cloned = src.copy(id = newId, name = "${src.displayName} ($copySuffix)")
            cur.copy(
                aiProfiles = list + cloned,
                activeAiProfileId = newId,
                aiAssistantEndpoint = cloned.endpoint,
                aiAssistantModel = cloned.model,
            )
        }
    },
    onClearSavedAiHistory: () -> Boolean = { false },
    onResetAiAdvancedDefaults: () -> Unit = {
        onUpdateActiveAiProfile { cur ->
            cur.copy(
                temperature = AiAgentProfile.DEFAULT_TEMPERATURE,
                maxContextMessages = AiAgentProfile.DEFAULT_MAX_CONTEXT_MESSAGES,
                persistHistory = true,
                customHeaders = emptyMap(),
                connectTimeoutMs = AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS,
                idleTimeoutMs = AiAgentProfile.DEFAULT_IDLE_TIMEOUT_MS,
            )
        }
    },
    aiVoiceHasSavedKey: Boolean = aiVoiceApiKey.isNotBlank(),
    aiSpeechApiKeyPersisted: Boolean = false,
    onSetAiSpeechSourceMode: (AiSpeechSourceMode) -> Unit = { mode ->
        onUpdateSettings { it.copy(aiSpeechSourceMode = mode) }
    },
    onSelectAiSpeechProfile: (String) -> Unit = { profileId ->
        onUpdateSettings { cur ->
            val target = cur.effectiveAiSpeechProfiles().firstOrNull { it.id == profileId }
                ?: return@onUpdateSettings cur
            cur.copy(
                activeAiSpeechProfileId = target.id,
                aiVoiceInputEndpoint = target.endpoint,
                aiVoiceInputModel = target.model,
                aiVoiceInputLanguage = target.language,
                aiVoiceInputPrompt = target.prompt,
            )
        }
    },
    onCreateAiSpeechProfile: (String) -> Unit = { name ->
        onUpdateSettings { cur ->
            val list = cur.effectiveAiSpeechProfiles()
            if (list.size >= AiSpeechProfile.MAX_SPEECH_PROFILES) return@onUpdateSettings cur
            val clean = name.trim().take(64).ifBlank { return@onUpdateSettings cur }
            val newId = "speech_${System.currentTimeMillis()}"
            val created = AiSpeechProfile(id = newId, name = clean)
            cur.copy(
                aiSpeechProfiles = list + created,
                activeAiSpeechProfileId = newId,
                aiVoiceInputEndpoint = created.endpoint,
                aiVoiceInputModel = created.model,
                aiVoiceInputLanguage = created.language,
                aiVoiceInputPrompt = created.prompt,
            )
        }
    },
    onDuplicateAiSpeechProfile: (String) -> Unit = { sourceId ->
        onUpdateSettings { cur ->
            val list = cur.effectiveAiSpeechProfiles()
            if (list.size >= AiSpeechProfile.MAX_SPEECH_PROFILES) return@onUpdateSettings cur
            val src = list.firstOrNull { it.id == sourceId } ?: cur.activeAiSpeechProfile()
            val newId = "speech_${System.currentTimeMillis()}"
            val copySuffix = AppStrings.get(S.settings_ai_profile_copy_suffix)
            val cloned = src.copy(id = newId, name = "${src.displayName} ($copySuffix)")
            cur.copy(
                aiSpeechProfiles = list + cloned,
                activeAiSpeechProfileId = newId,
                aiVoiceInputEndpoint = cloned.endpoint,
                aiVoiceInputModel = cloned.model,
                aiVoiceInputLanguage = cloned.language,
                aiVoiceInputPrompt = cloned.prompt,
            )
        }
    },
    onDeleteAiSpeechProfile: (String) -> Unit = { profileId ->
        onUpdateSettings { cur ->
            val list = cur.effectiveAiSpeechProfiles()
            if (list.size <= 1 || list.none { it.id == profileId }) {
                return@onUpdateSettings cur
            }
            val next = list.filterNot { it.id == profileId }
            val active = next.firstOrNull { it.id == cur.activeAiSpeechProfileId } ?: next.first()
            cur.copy(
                aiSpeechProfiles = next,
                activeAiSpeechProfileId = active.id,
                aiVoiceInputEndpoint = active.endpoint,
                aiVoiceInputModel = active.model,
                aiVoiceInputLanguage = active.language,
                aiVoiceInputPrompt = active.prompt,
            )
        }
    },
    onSaveAiSpeechProfile: (AiSpeechProfile) -> Unit = { updated ->
        onUpdateSettings { cur ->
            val list = cur.effectiveAiSpeechProfiles()
            val nextList = list.map { if (it.id == updated.id) updated else it }
            cur.copy(
                aiSpeechProfiles = nextList,
                activeAiSpeechProfileId = updated.id,
                aiVoiceInputEndpoint = updated.endpoint,
                aiVoiceInputModel = updated.model,
                aiVoiceInputLanguage = updated.language,
                aiVoiceInputPrompt = updated.prompt,
            )
        }
    },
    onSaveAiSpeechKey: (String) -> Unit = { key -> onUpdateAiVoiceApiKey(key) },
    onClearAiSpeechKey: () -> Unit = { onUpdateAiVoiceApiKey("") },
    onChangeAiSpeechKeyStoragePolicy: (AiKeyStoragePolicy) -> Unit = {},
    onProbeAiSpeechConfig: ((draftKeyOverride: String?) -> Unit)? = null,
    onSetAiVadConfig: (autoSegment: Boolean, thresholdDb: Int, silenceCommitMs: Int) -> Unit = { autoSeg, thresh, silenceMs ->
        onUpdateSettings {
            it.copy(
                aiVadAutoSegment = autoSeg,
                aiVadThresholdDb = thresh.coerceIn(-70, -15),
                aiVadSilenceCommitMs = silenceMs.coerceIn(200, 3000),
            )
        }
    },
    onSetAiVoiceLanguageAndPrompt: (language: String, prompt: String) -> Unit = { lang, prompt ->
        onUpdateSettings { cur ->
            val cleanLang = lang.trim().ifBlank { "auto" }
            val cleanPrompt = prompt.take(500)
            val list = cur.effectiveAiSpeechProfiles()
            val active = cur.activeAiSpeechProfile()
            val updated = active.copy(language = cleanLang, prompt = cleanPrompt)
            cur.copy(
                aiSpeechProfiles = list.map { if (it.id == updated.id) updated else it },
                aiVoiceInputLanguage = cleanLang,
                aiVoiceInputPrompt = cleanPrompt,
            )
        }
    },
    onResetAiSpeechAdvancedDefaults: () -> Unit = {
        onUpdateSettings { cur ->
            val list = cur.effectiveAiSpeechProfiles()
            val active = cur.activeAiSpeechProfile()
            val updated = active.copy(
                language = "auto",
                prompt = "",
                customHeaders = emptyMap(),
                connectTimeoutMs = AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS,
                idleTimeoutMs = AiSpeechProfile.DEFAULT_SPEECH_IDLE_TIMEOUT_MS,
            )
            cur.copy(
                aiSpeechProfiles = list.map { if (it.id == updated.id) updated else it },
                aiVadAutoSegment = true,
                aiVadThresholdDb = AppSettingsState.DEFAULT_VAD_THRESHOLD_DB,
                aiVadSilenceCommitMs = AppSettingsState.DEFAULT_VAD_SILENCE_COMMIT_MS,
                aiVoiceInputLanguage = "auto",
                aiVoiceInputPrompt = "",
            )
        }
    },
    onSetAiChatMode: (AiChatMode) -> Unit = { mode ->
        onUpdateSettings { it.copy(aiChatMode = mode) }
    },
    onSetAiCaptionDisplayMode: (AiCaptionDisplayMode) -> Unit = { mode ->
        onUpdateSettings { it.copy(aiCaptionDisplayMode = mode) }
    },
    onSetAiTranslationConfig: (
        targetLanguage: String,
        workingMode: AiTranslationWorkingMode,
        preferRoomAgent: Boolean,
        includeLocalMic: Boolean,
        profileId: String,
        modelOverride: String,
        systemPrompt: String,
    ) -> Unit = { targetLanguage, workingMode, preferRoomAgent, includeLocalMic, profileId, modelOverride, systemPrompt ->
        onUpdateSettings {
            it.copy(
                aiTranslationTargetLanguage = targetLanguage.trim().ifBlank { AppSettingsState.DEFAULT_TRANSLATION_TARGET_LANGUAGE },
                aiTranslationWorkingMode = workingMode,
                aiPreferRoomAgentTranslation = preferRoomAgent,
                aiTranslationIncludeLocalMic = includeLocalMic,
                aiTranslationProfileId = profileId.trim(),
                aiTranslationModelOverride = modelOverride.trim().take(160),
                aiTranslationSystemPrompt = systemPrompt.take(2000),
            )
        }
    },
    onResetAiTranslationAdvancedDefaults: () -> Unit = {
        onUpdateSettings {
            it.copy(
                aiTranslationProfileId = "",
                aiTranslationModelOverride = "",
                aiTranslationSystemPrompt = "",
            )
        }
    },
    mediaEffectsState: MediaEffectsUiState = MediaEffectsUiState(),
    onSelectAudioDenoiseMode: (AudioDenoiseModeUi) -> Unit = {},
    onToggleMediaPluginActive: (pluginId: String, active: Boolean) -> Unit = { _, _ -> },
    onImportChvpack: (localFilePath: String) -> Unit = {},
    onRefreshMediaPluginCatalog: () -> Unit = {},
    onRefreshMediaAudioDiagnostics: () -> Unit = {},
    onOpenVideoEffectsSheet: (() -> Unit)? = null,
    onEnsureMediaEffectsBound: () -> Unit = {},
    onAcquirePreviewVideoSource: ((width: Int, height: Int) -> Long)? = null,
    onReleasePreviewVideoSource: ((Long) -> Unit)? = null,
    suppressInlineCameraPreview: Boolean = false,
    activeWorkspaceMode: WorkspaceMode = WorkspaceMode.MEETING,
    needsWorkspaceModeRestart: Boolean = false,
    onSelectWorkspaceMode: (WorkspaceMode) -> Unit = { mode ->
        onUpdateSettings { it.copy(configuredWorkspaceMode = mode) }
    },
    onRestartForWorkspaceMode: () -> Unit = {},
    onReturnToWorkspaceRoot: (() -> Unit)? = null,
) {
    val p = CohavoraThemeTokens.palette
    val currentLanguage = LocalAppLanguage.current
    val systemResolved = if (settings.appLanguage == AppLanguage.System) {
        currentLanguage
    } else if (AppLocale.isAndroidInitialized) {
        AppLocale.resolveEffectiveLanguage(AppLanguage.System)
    } else {
        currentLanguage
    }
    val systemSubtitle = when (systemResolved) {
        ResolvedAppLanguage.Chinese -> tr(S.settings_language_system_sub_zh)
        ResolvedAppLanguage.English -> tr(S.settings_language_system_sub_en)
        else -> tr(S.settings_language_system_sub_lang, systemResolved.nativeEndonym)
    }
    val context = LocalContext.current
    var kernelDiag by remember { mutableStateOf(KernelInfoProvider.probe()) }
    var hwAvcName by remember { mutableStateOf(SurfaceVideoCodecEncoder.probeHardwareAvcName()) }
    var rendererReady by remember { mutableStateOf(NativeSurfaceRendererBridge.isAvailable) }

    var currentPage by rememberSaveable { mutableStateOf(SettingsPage.Root) }
    var returnFromPage by rememberSaveable { mutableStateOf<SettingsPage?>(null) }
    var avSubTab by rememberSaveable { mutableStateOf(AvSubTab.Audio) }
    var shareSecuritySubTab by rememberSaveable { mutableStateOf(ShareSecuritySubTab.Share) }
    var aiSubTab by rememberSaveable { mutableStateOf(AiSubTab.Config) }
    var aboutSubTab by rememberSaveable { mutableStateOf(AboutSubTab.Update) }
    var searchQuery by rememberSaveable { mutableStateOf("") }

    var highlightedItemId by remember { mutableStateOf<String?>(null) }
    var highlightNonce by remember { mutableLongStateOf(0L) }

    var activePicker by rememberSaveable { mutableStateOf<SettingsPickerSheet?>(null) }
    var camPreviewEnabled by rememberSaveable { mutableStateOf(false) }
    val previewFrontCamera = settings.preferFrontCamera
    var camPreviewStatus by remember { mutableStateOf<String?>(null) }
    var camPreviewRes by remember { mutableStateOf<String?>(null) }
    var micTesting by rememberSaveable { mutableStateOf(false) }
    var micLevel by remember { mutableFloatStateOf(0f) }
    var micHasSamples by remember { mutableStateOf(false) }
    val mainHandler = remember { Handler(Looper.getMainLooper()) }
    var micStatusMessage by remember { mutableStateOf<String?>(null) }
    val isMeetingAudioActive = !activeMeetingCode.isNullOrBlank() || isMeetingMicActive
    val audioManager = remember(context) { context.applicationContext.getSystemService(AudioManager::class.java) }
    val speakerPlayer = remember(context) { SpeakerTestPlayer(context) }
    var speakerTesting by remember { mutableStateOf(false) }
    var speakerStatusMessage by remember { mutableStateOf<String?>(null) }
    var speakerStatusError by remember { mutableStateOf(false) }
    var speakerCheckVersion by remember { mutableIntStateOf(0) }
    var speakerTestToken by remember { mutableIntStateOf(0) }
    val postToMain: (() -> Unit) -> Unit = { action ->
        if (Looper.myLooper() == Looper.getMainLooper()) action() else mainHandler.post(action)
    }
    var diagToast by rememberSaveable { mutableStateOf<String?>(null) }
    var profileToast by rememberSaveable { mutableStateOf<String?>(null) }
    var e2eeKeyToast by rememberSaveable { mutableStateOf<String?>(null) }
    var e2eeKeyError by rememberSaveable { mutableStateOf(false) }
    var showDiagTimeline by rememberSaveable { mutableStateOf(false) }
    var profileNick by rememberSaveable { mutableStateOf("") }
    var profileSig by rememberSaveable { mutableStateOf("") }
    var profileEmail by rememberSaveable { mutableStateOf("") }
    var profilePhone by rememberSaveable { mutableStateOf("") }
    var pwdCurrent by remember { mutableStateOf("") }
    var pwdNew by remember { mutableStateOf("") }
    var pwdConfirm by remember { mutableStateOf("") }
    var pwdBusy by remember { mutableStateOf(false) }
    var pwdError by remember { mutableStateOf<String?>(null) }
    var biometricBusy by remember { mutableStateOf(false) }
    var biometricFeedback by remember { mutableStateOf<String?>(null) }
    var biometricFeedbackError by remember { mutableStateOf(false) }
    var showLogoutChoiceDialog by remember { mutableStateOf(false) }

    LaunchedEffect(activePicker) {
        if (activePicker != SettingsPickerSheet.PasswordChange) {
            pwdCurrent = ""
            pwdNew = ""
            pwdConfirm = ""
            pwdBusy = false
            pwdError = null
        }
    }

    val latestSettings by rememberUpdatedState(settings)
    val aiProfiles = settings.effectiveAiProfiles()
    val activeProfile = settings.activeAiProfile()
    val aiSpeechProfiles = settings.effectiveAiSpeechProfiles()
    val activeSpeechProfile = settings.activeAiSpeechProfile()

    // Non-prefilled per-profile key drafts and P0/P1/P2 AI UI state
    var draftAiApiKey by rememberSaveable(activeProfile.id) { mutableStateOf("") }
    var showAiApiKey by rememberSaveable { mutableStateOf(false) }
    var draftSpeechApiKey by rememberSaveable(activeSpeechProfile.id) { mutableStateOf("") }
    var showAiVoiceApiKey by rememberSaveable { mutableStateOf(false) }

    val latestDraftAiApiKey by rememberUpdatedState(draftAiApiKey)
    val latestDraftSpeechApiKey by rememberUpdatedState(draftSpeechApiKey)
    val latestAiAssistantApiKey by rememberUpdatedState(aiAssistantApiKey)
    val latestAiVoiceApiKey by rememberUpdatedState(aiVoiceApiKey)
    val latestOnSaveAiApiKey by rememberUpdatedState(onSaveAiApiKey)
    val latestOnSaveAiSpeechKey by rememberUpdatedState(onSaveAiSpeechKey)

    val commitPendingChatApiKey: () -> String? = {
        val valid = normalizeCommitableAiApiKey(latestDraftAiApiKey)
        if (valid != null) {
            latestOnSaveAiApiKey(valid)
            draftAiApiKey = ""
        }
        valid
    }
    val commitPendingSpeechApiKey: () -> String? = {
        val valid = normalizeCommitableAiApiKey(latestDraftSpeechApiKey)
        if (valid != null) {
            latestOnSaveAiSpeechKey(valid)
            draftSpeechApiKey = ""
        }
        valid
    }
    val commitAllPendingAiApiKeys: () -> Unit = {
        commitPendingChatApiKey()
        commitPendingSpeechApiKey()
    }

    var showAdvancedAiParams by rememberSaveable { mutableStateOf(false) }
    var showAdvancedSpeechParams by rememberSaveable { mutableStateOf(false) }
    var showAdvancedTranslationParams by rememberSaveable { mutableStateOf(false) }

    var showCreateChatProfileDialog by rememberSaveable { mutableStateOf(false) }
    var pendingDeleteChatProfileId by rememberSaveable { mutableStateOf<String?>(null) }
    var showCreateSpeechProfileDialog by rememberSaveable { mutableStateOf(false) }
    var pendingDeleteSpeechProfileId by rememberSaveable { mutableStateOf<String?>(null) }
    var showClearHistoryDialog by rememberSaveable { mutableStateOf(false) }
    var historyClearedFeedback by remember { mutableStateOf<Boolean?>(null) }
    var activeAiInfoDialog by remember { mutableStateOf<Pair<AppStringRef, AppStringRef>?>(null) }

    var fetchingModels by remember { mutableStateOf(false) }
    var fetchedModels by remember { mutableStateOf<List<String>>(emptyList()) }
    var fetchedCapabilities by remember { mutableStateOf<Map<String, AiModelCapabilities>>(emptyMap()) }
    var fetchedChatSpeechModels by remember { mutableStateOf<List<String>>(emptyList()) }
    var hasFetchedChatSpeechModels by remember { mutableStateOf(false) }
    var filteredNonChatCount by remember { mutableIntStateOf(0) }
    var hasFetchedModels by remember { mutableStateOf(false) }
    var modelFetchError by remember { mutableStateOf<String?>(null) }
    var modelFilterQuery by remember { mutableStateOf("") }
    var activeFetchCancel by remember { mutableStateOf<(() -> Unit)?>(null) }
    var fetchEpoch by remember { mutableIntStateOf(0) }
    var chatModelEditRevision by remember { mutableIntStateOf(0) }
    val editChatModel: (String) -> Unit = { model ->
        chatModelEditRevision++
        onUpdateActiveAiProfile { it.copy(model = model) }
    }
    // Scope results and caches to the exact request inputs. A model edit
    // changes only the permission to fill the field, not the catalog.
    val effectiveChatKeyForFetch = draftAiApiKey.trim().ifBlank { aiAssistantApiKey.trim() }
    val chatCatalogSource = remember(
        activeProfile.id, activeProfile.endpoint, activeProfile.protocol, effectiveChatKeyForFetch,
        activeProfile.customHeaders, activeProfile.connectTimeoutMs, activeProfile.idleTimeoutMs,
    ) { Any() }
    val latestChatCatalogSource by rememberUpdatedState(chatCatalogSource)
    var lastCachedChatSource by remember { mutableStateOf(chatCatalogSource) }
    var lastAutoFetchSource by remember { mutableStateOf<Any?>(null) }

    val cancelInFlightModelFetch = {
        fetchEpoch++
        activeFetchCancel?.invoke()
        activeFetchCancel = null
        fetchingModels = false
    }

    LaunchedEffect(chatCatalogSource) {
        if (chatCatalogSource !== lastCachedChatSource) {
            lastCachedChatSource = chatCatalogSource
            lastAutoFetchSource = null
            cancelInFlightModelFetch()
            fetchedModels = emptyList()
            fetchedCapabilities = emptyMap()
            fetchedChatSpeechModels = emptyList()
            hasFetchedChatSpeechModels = false
            filteredNonChatCount = 0
            hasFetchedModels = false
            modelFetchError = null
            if (activePicker == SettingsPickerSheet.AiModel) {
                activePicker = null
            }
        }
    }

    var fetchingSpeechModels by remember { mutableStateOf(false) }
    var fetchedSpeechModels by remember { mutableStateOf<List<String>>(emptyList()) }
    var hasFetchedSpeechModels by remember { mutableStateOf(false) }
    var speechModelFetchError by remember { mutableStateOf<String?>(null) }
    var speechModelFilterQuery by remember { mutableStateOf("") }
    var activeSpeechFetchCancel by remember { mutableStateOf<(() -> Unit)?>(null) }
    var speechFetchEpoch by remember { mutableIntStateOf(0) }
    var lastSpeechAutoFetchSource by remember { mutableStateOf<Any?>(null) }

    val effectiveSpeechSourceMode = settings.aiSpeechSourceMode
    val effectiveSpeechOwnerId = if (effectiveSpeechSourceMode == AiSpeechSourceMode.FollowChat) {
        "chat:${activeProfile.id}"
    } else {
        "speech:${activeSpeechProfile.id}"
    }
    val effectiveSpeechEndpoint = if (effectiveSpeechSourceMode == AiSpeechSourceMode.FollowChat) {
        activeProfile.endpoint
    } else {
        activeSpeechProfile.endpoint
    }
    val effectiveSpeechProtocol = if (effectiveSpeechSourceMode == AiSpeechSourceMode.FollowChat) {
        activeProfile.protocol
    } else {
        AiProtocolDialect.OpenAiChatSse
    }
    val effectiveSpeechKeyForFetch = resolveEffectiveSpeechApiKey(
        sourceMode = effectiveSpeechSourceMode,
        chatEndpoint = activeProfile.endpoint,
        speechEndpoint = activeSpeechProfile.endpoint,
        draftChatKey = draftAiApiKey,
        savedChatKey = aiAssistantApiKey,
        draftSpeechKey = draftSpeechApiKey,
        savedSpeechKey = aiVoiceApiKey,
    )
    val effectiveSpeechHeadersForFetch = if (effectiveSpeechSourceMode == AiSpeechSourceMode.FollowChat) {
        activeProfile.customHeaders
    } else {
        activeSpeechProfile.customHeaders
    }
    val effectiveSpeechConnectTimeoutMs = if (effectiveSpeechSourceMode == AiSpeechSourceMode.FollowChat) {
        activeProfile.connectTimeoutMs
    } else {
        activeSpeechProfile.connectTimeoutMs
    }
    val effectiveSpeechIdleTimeoutMs = activeSpeechProfile.idleTimeoutMs

    val speechCatalogSource = remember(
        effectiveSpeechSourceMode, effectiveSpeechOwnerId, effectiveSpeechEndpoint, effectiveSpeechProtocol,
        effectiveSpeechKeyForFetch, effectiveSpeechHeadersForFetch, effectiveSpeechConnectTimeoutMs,
        effectiveSpeechIdleTimeoutMs,
    ) { Any() }
    val latestSpeechCatalogSource by rememberUpdatedState(speechCatalogSource)
    var lastCachedSpeechSource by remember { mutableStateOf(speechCatalogSource) }

    val cancelInFlightSpeechModelFetch = {
        speechFetchEpoch++
        activeSpeechFetchCancel?.invoke()
        activeSpeechFetchCancel = null
        fetchingSpeechModels = false
    }

    LaunchedEffect(speechCatalogSource) {
        if (speechCatalogSource !== lastCachedSpeechSource) {
            lastCachedSpeechSource = speechCatalogSource
            lastSpeechAutoFetchSource = null
            cancelInFlightSpeechModelFetch()
            val canReuseChatSpeechCache =
                effectiveSpeechSourceMode == AiSpeechSourceMode.FollowChat &&
                    hasFetchedChatSpeechModels &&
                    chatCatalogSource === lastCachedChatSource
            if (canReuseChatSpeechCache) {
                fetchedSpeechModels = fetchedChatSpeechModels
                hasFetchedSpeechModels = true
                speechModelFetchError = null
                lastSpeechAutoFetchSource = speechCatalogSource
            } else {
                fetchedSpeechModels = emptyList()
                hasFetchedSpeechModels = false
                speechModelFetchError = null
            }
            if (activePicker == SettingsPickerSheet.AiSpeechModel) {
                activePicker = null
            }
        }
    }

    var hasCamPermission by remember {
        mutableStateOf(context.checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED)
    }
    var hasMicPermission by remember {
        mutableStateOf(context.checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED)
    }

    val camPermLauncher = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        hasCamPermission = granted
        if (granted) {
            camPreviewStatus = null
            camPreviewRes = null
            camPreviewEnabled = true
        } else {
            deviceChecks?.recordCamera(null, previewFrontCamera)
            camPreviewStatus = AppStrings.get(S.settings_cam_perm_denied)
        }
    }
    val micPermLauncher = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        hasMicPermission = granted
        if (granted) {
            micStatusMessage = null
            micTesting = true
        } else {
            deviceChecks?.recordMicrophone(null, settings.audioRoute)
            micStatusMessage = AppStrings.get(S.settings_mic_perm_denied)
        }
    }

    val customThemeScope = rememberCoroutineScope()
    var customThemeShareDialogVisible by rememberSaveable { mutableStateOf(false) }
    var customThemeShareDraft by rememberSaveable { mutableStateOf("") }
    var customThemeErrorMessage by rememberSaveable { mutableStateOf<String?>(null) }
    var customThemeBusy by remember { mutableStateOf(false) }
    LaunchedEffect(Unit) {
        withContext(Dispatchers.IO) { CustomThemeHost.restoreIfSaved(context) }
    }
    val customThemePickerLauncher = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri == null || customThemeBusy) return@rememberLauncherForActivityResult
        val reqSeq = CustomThemeHost.beginRequest()
        customThemeBusy = true
        customThemeErrorMessage = null
        customThemeScope.launch {
            try {
                val res = withContext(Dispatchers.IO) {
                    val bytes = CustomThemeHost.readBoundedUriBytes(context, uri)
                    if (bytes == null) null else CustomThemeHost.applyZipBytes(context, bytes, reqSeq)
                }
                if (reqSeq != CustomThemeHost.currentRequestSeq()) return@launch
                if (res == null) {
                    customThemeErrorMessage = AppStrings.get(S.settings_fx_read_failed)
                } else if (res.errorCode == "STALE_REQUEST") {
                    // Superseded by a newer selection or clear.
                } else if (res.ok) {
                    customThemeErrorMessage = null
                    onSelectVisualEffect(VisualEffectMode.Custom)
                } else {
                    val reason = res.errorMessage.ifBlank { res.errorCode }
                    customThemeErrorMessage = AppStrings.get(S.settings_fx_invalid_prefix, reason)
                }
            } catch (_: Throwable) {
                if (reqSeq == CustomThemeHost.currentRequestSeq()) {
                    customThemeErrorMessage = AppStrings.get(S.settings_fx_read_failed)
                }
            } finally {
                if (reqSeq == CustomThemeHost.currentRequestSeq()) {
                    customThemeBusy = false
                }
            }
        }
    }

    val isWide = rememberIsExpandedLayout()
    val compactIme = hasCompactImeViewport()
    val activeDetailPage = if (isWide && currentPage == SettingsPage.Root) SettingsPage.General else currentPage

    LaunchedEffect(navRequest) {
        val req = navRequest ?: return@LaunchedEffect
        commitAllPendingAiApiKeys()
        currentPage = req.page
        val targetHighlight = req.highlightItemId
        if (req.page == SettingsPage.AiAssistant) {
            val resolvedTab = when {
                targetHighlight in SPEECH_ENTRY_IDS &&
                    (req.aiSubTab == null || req.aiSubTab == AiSubTab.Config) -> AiSubTab.Speech
                req.aiSubTab != null -> req.aiSubTab
                !targetHighlight.isNullOrBlank() -> SettingsSearchIndex.entryById(targetHighlight)?.aiSubTab
                else -> null
            }
            if (resolvedTab != null) {
                aiSubTab = resolvedTab
            }
        }
        returnFromPage = if (req.returnToCallerOnBack) req.page else null
        searchQuery = ""
        highlightedItemId = targetHighlight
        if (targetHighlight != null) {
            if (targetHighlight in CHAT_ADVANCED_ENTRY_IDS) {
                showAdvancedAiParams = true
            }
            if (targetHighlight in SPEECH_ADVANCED_ENTRY_IDS) {
                showAdvancedSpeechParams = true
            }
            if (targetHighlight in TRANSLATION_ADVANCED_ENTRY_IDS) {
                showAdvancedTranslationParams = true
            }
            highlightNonce++
        }
        onConsumeNavRequest()
    }

    LaunchedEffect(isWide, currentPage) {
        onSubPageActiveChanged(!isWide && currentPage != SettingsPage.Root)
    }

    DisposableEffect(Unit) {
        onDispose {
            commitAllPendingAiApiKeys()
            onSubPageActiveChanged(false)
            returnFromPage = null
            fetchEpoch++
            activeFetchCancel?.invoke()
            activeFetchCancel = null
            speechFetchEpoch++
            activeSpeechFetchCancel?.invoke()
            activeSpeechFetchCancel = null
        }
    }

    val canReturnToCaller = returnFromPage != null && currentPage == returnFromPage && onNavigateBackToCaller != null
    val handleSubPageBack: () -> Unit = {
        commitAllPendingAiApiKeys()
        if (canReturnToCaller) {
            returnFromPage = null
            currentPage = SettingsPage.Root
            onNavigateBackToCaller?.invoke()
        } else {
            returnFromPage = null
            currentPage = SettingsPage.Root
        }
    }

    BackHandler(enabled = (!isWide && currentPage != SettingsPage.Root) || (isWide && canReturnToCaller)) {
        handleSubPageBack()
    }

    LaunchedEffect(activeDetailPage, avSubTab) {
        if (activeDetailPage == SettingsPage.AudioVideo) {
            onEnsureMediaEffectsBound()
        }
        val onVideoTab = activeDetailPage == SettingsPage.AudioVideo && avSubTab == AvSubTab.Video
        val onAudioTab = activeDetailPage == SettingsPage.AudioVideo && avSubTab == AvSubTab.Audio
        if (!onVideoTab && camPreviewEnabled) {
            camPreviewEnabled = false
        }
        if (!onAudioTab) {
            if (micTesting) micTesting = false
            if (speakerTesting) {
                speakerTestToken++
                speakerPlayer.stop()
                speakerTesting = false
            }
        }
    }

    LaunchedEffect(isMeetingCameraActive) {
        if (isMeetingCameraActive && camPreviewEnabled) {
            camPreviewEnabled = false
            camPreviewStatus = AppStrings.get(S.settings_camera_released_in_meeting)
        }
    }

    LaunchedEffect(isMeetingMicActive) {
        if (isMeetingMicActive && micTesting) {
            micTesting = false
            micStatusMessage = AppStrings.get(S.settings_mic_in_meeting_active)
        }
    }

    LaunchedEffect(isMeetingAudioActive) {
        if (isMeetingAudioActive && speakerTesting) {
            speakerTestToken++
            speakerPlayer.stop()
            speakerTesting = false
            speakerStatusError = false
            speakerStatusMessage = AppStrings.get(S.settings_speaker_stopped_in_meeting)
        }
    }

    DisposableEffect(speakerPlayer, settings.audioRoute) {
        speakerStatusMessage = null
        speakerStatusError = false
        onDispose {
            speakerTestToken++
            speakerPlayer.stop()
            speakerTesting = false
        }
    }

    DisposableEffect(audioManager) {
        val cb = object : AudioDeviceCallback() {
            override fun onAudioDevicesAdded(addedDevices: Array<out AudioDeviceInfo>) {
                if (addedDevices.any { it.isSink }) speakerCheckVersion++
            }

            override fun onAudioDevicesRemoved(removedDevices: Array<out AudioDeviceInfo>) {
                if (removedDevices.any { it.isSink }) speakerCheckVersion++
            }
        }
        val registered = audioManager != null && runCatching {
            audioManager.registerAudioDeviceCallback(cb, mainHandler)
            true
        }.getOrDefault(false)
        onDispose {
            if (registered) {
                runCatching { audioManager?.unregisterAudioDeviceCallback(cb) }
            }
        }
    }

    val speakerCheckStatus = remember(deviceChecks, settings.audioRoute, settings.preferFrontCamera, speakerCheckVersion) {
        runCatching {
            deviceChecks?.snapshot(settings.preferFrontCamera, settings.audioRoute)?.speaker
        }.getOrNull() ?: PrejoinDeviceChecks.Status.Unchecked
    }

    DisposableEffect(micTesting, hasMicPermission, isMeetingMicActive, settings.audioRoute) {
        var monitor: MicrophoneLevelMonitor? = null
        var alive = true
        if (micTesting && hasMicPermission && !isMeetingMicActive) {
            micStatusMessage = null
            monitor = MicrophoneLevelMonitor.start(
                onLevel = { level ->
                    mainHandler.post {
                        if (alive) {
                            micLevel = level
                            micHasSamples = true
                        }
                    }
                },
                onError = { err ->
                    mainHandler.post {
                        if (alive) {
                            deviceChecks?.recordMicrophone(null, settings.audioRoute)
                            micStatusMessage = err
                            micTesting = false
                        }
                    }
                },
                onCaptureRoute = { endpoint ->
                    mainHandler.post {
                        if (alive) deviceChecks?.recordMicrophone(endpoint, settings.audioRoute)
                    }
                }
            )
        }
        onDispose {
            alive = false
            monitor?.close()
            micLevel = 0f
            micHasSamples = false
        }
    }

    val rootListState = rememberLazyListState()
    val generalListState = rememberLazyListState()
    val avAudioListState = rememberLazyListState()
    val avVideoListState = rememberLazyListState()
    val shareListState = rememberLazyListState()
    val e2eeListState = rememberLazyListState()
    val aiConfigListState = rememberLazyListState()
    val aiSpeechListState = rememberLazyListState()
    val aiCopilotListState = rememberLazyListState()
    val aboutUpdateListState = rememberLazyListState()
    val aboutDiagListState = rememberLazyListState()
    val subListStateForPage: (SettingsPage) -> LazyListState = { target ->
        when (target) {
            SettingsPage.General -> generalListState
            SettingsPage.AudioVideo -> when (avSubTab) {
                AvSubTab.Audio -> avAudioListState
                AvSubTab.Video -> avVideoListState
            }
            SettingsPage.ShareSecurity -> when (shareSecuritySubTab) {
                ShareSecuritySubTab.Share -> shareListState
                ShareSecuritySubTab.E2ee -> e2eeListState
            }
            SettingsPage.AiAssistant -> when (aiSubTab) {
                AiSubTab.Config -> aiConfigListState
                AiSubTab.Speech -> aiSpeechListState
                AiSubTab.Copilot -> aiCopilotListState
            }
            SettingsPage.About -> when (aboutSubTab) {
                AboutSubTab.Update -> aboutUpdateListState
                AboutSubTab.Diagnostics -> aboutDiagListState
            }
            SettingsPage.Root -> rootListState
        }
    }

    val openProfileSheet: () -> Unit = {
        profileNick = userProfile.nickname.ifBlank { userName }
        profileSig = userProfile.signature
        profileEmail = userProfile.email
        profilePhone = userProfile.phone
        activePicker = SettingsPickerSheet.ProfileEdit
    }

    val openPasswordSheet: () -> Unit = {
        pwdCurrent = ""
        pwdNew = ""
        pwdConfirm = ""
        pwdBusy = false
        pwdError = null
        activePicker = SettingsPickerSheet.PasswordChange
    }

    val navigateFromSearch: (SettingsSearchEntry) -> Unit = { entry ->
        commitAllPendingAiApiKeys()
        if (entry.opensProfileSheet) {
            currentPage = SettingsPage.Root
            openProfileSheet()
        } else if (entry.opensPasswordSheet) {
            if (canChangePassword) {
                currentPage = SettingsPage.ShareSecurity
                shareSecuritySubTab = ShareSecuritySubTab.E2ee
                openPasswordSheet()
            }
        } else {
            currentPage = entry.page
            entry.avSubTab?.let { avSubTab = it }
            entry.shareSecuritySubTab?.let { shareSecuritySubTab = it }
            entry.aiSubTab?.let { aiSubTab = it }
            entry.aboutSubTab?.let { aboutSubTab = it }
            if (entry.page == SettingsPage.Root) {
                searchQuery = ""
            }
            if (entry.id in CHAT_ADVANCED_ENTRY_IDS) {
                showAdvancedAiParams = true
            }
            if (entry.id in SPEECH_ADVANCED_ENTRY_IDS) {
                showAdvancedSpeechParams = true
            }
            if (entry.id in TRANSLATION_ADVANCED_ENTRY_IDS) {
                showAdvancedTranslationParams = true
            }
            highlightedItemId = entry.id
            highlightNonce++
        }
    }

    val visibleSubKeys = remember(activeDetailPage, avSubTab, shareSecuritySubTab, aiSubTab, aboutSubTab) {
        subPageScrollKeys(activeDetailPage, avSubTab, shareSecuritySubTab, aiSubTab, aboutSubTab)
    }

    LaunchedEffect(activeDetailPage, avSubTab, shareSecuritySubTab, aiSubTab, aboutSubTab) {
        if (highlightedItemId == null && activeDetailPage != SettingsPage.Root) {
            subListStateForPage(activeDetailPage).scrollToItem(0)
        }
    }

    LaunchedEffect(highlightedItemId, highlightNonce, currentPage, activeDetailPage, visibleSubKeys) {
        val targetId = highlightedItemId ?: return@LaunchedEffect
        if (currentPage == SettingsPage.Root && targetId == "logout") {
            runCatching { rootListState.animateScrollToItem(4) }
        } else if (activeDetailPage != SettingsPage.Root) {
            val targetKey = scrollKeyForEntry(targetId)
            val idx = visibleSubKeys.indexOf(targetKey)
            if (idx >= 0) {
                runCatching { subListStateForPage(activeDetailPage).animateScrollToItem(idx) }
            }
        }
        delay(1800L)
        if (highlightedItemId == targetId) {
            highlightedItemId = null
        }
    }

    val runFetchModels: (manual: Boolean, requestedRevision: Int) -> Unit = { manual, requestedRevision ->
        val profileSnapshot = latestSettings.activeAiProfile()
        val ep = profileSnapshot.endpoint.trim()
        val committedKey = if (manual) commitPendingChatApiKey() else null
        val keyForFetch = committedKey ?: latestDraftAiApiKey.trim().ifBlank { latestAiAssistantApiKey.trim() }
        if (ep.isEmpty()) {
            if (manual) {
                modelFetchError = AppStrings.get(S.settings_ai_endpoint_required)
            }
        } else if (!AiModelCapabilitiesResolver.isAllowedAiEndpointUri(ep)) {
            if (manual) {
                modelFetchError = AppStrings.get(S.settings_ai_invalid_url_hint)
            }
        } else {
            val resolved = runCatching { AiModelCatalogClient.resolveModelsUrl(ep, profileSnapshot.protocol) }
            if (resolved.isFailure) {
                if (manual) {
                    modelFetchError = resolved.exceptionOrNull()?.message?.takeIf { it.isNotBlank() }
                        ?: AppStrings.get(S.settings_ai_invalid_url_for_models)
                }
            } else {
                fetchEpoch++
                val reqEpoch = fetchEpoch
                activeFetchCancel?.invoke()
                activeFetchCancel = null
                fetchingModels = true
                if (manual) {
                    modelFetchError = null
                }
                val cancelFn = AiModelCatalogClient.fetchModels(
                    endpoint = ep,
                    apiKey = keyForFetch,
                    protocol = profileSnapshot.protocol,
                    customHeaders = profileSnapshot.customHeaders,
                    connectTimeoutMs = profileSnapshot.connectTimeoutMs,
                    idleTimeoutMs = profileSnapshot.idleTimeoutMs,
                    onComplete = { result ->
                        postToMain {
                            if (reqEpoch != fetchEpoch) return@postToMain
                            fetchingModels = false
                            activeFetchCancel = null
                            if (chatCatalogSource !== latestChatCatalogSource) return@postToMain
                            result.onSuccess { catalog ->
                                fetchedModels = catalog.models
                                fetchedCapabilities = catalog.capabilities
                                fetchedChatSpeechModels = catalog.speechModels
                                hasFetchedChatSpeechModels = true
                                filteredNonChatCount = catalog.filteredNonChatCount
                                hasFetchedModels = true
                                modelFetchError = null
                                val liveNow = latestSettings
                                if (liveNow.aiSpeechSourceMode == AiSpeechSourceMode.FollowChat) {
                                    fetchedSpeechModels = catalog.speechModels
                                    hasFetchedSpeechModels = true
                                    speechModelFetchError = null
                                    lastSpeechAutoFetchSource = latestSpeechCatalogSource
                                }
                                if (catalog.models.isNotEmpty()) {
                                    fun canFill(current: AiAgentProfile) = canFillChatModelFromCatalog(
                                        profileSnapshot, current, requestedRevision, chatModelEditRevision
                                    )
                                    if (canFill(liveNow.activeAiProfile())) {
                                        onUpdateActiveAiProfile { cur ->
                                            if (canFill(cur)) cur.copy(model = catalog.models.first()) else cur
                                        }
                                    }
                                    if (manual && requestedRevision == chatModelEditRevision) {
                                        modelFilterQuery = ""
                                        activePicker = SettingsPickerSheet.AiModel
                                    }
                                }
                            }.onFailure { err ->
                                if (manual) {
                                    modelFetchError = err.message?.takeIf { it.isNotBlank() }
                                        ?: AppStrings.get(S.settings_ai_fetch_failed)
                                }
                            }
                        }
                    }
                )
                if (reqEpoch == fetchEpoch && fetchingModels) {
                    activeFetchCancel = cancelFn
                }
            }
        }
    }

    LaunchedEffect(activeDetailPage, aiSubTab, chatCatalogSource) {
        if (activeDetailPage != SettingsPage.AiAssistant || aiSubTab != AiSubTab.Config) {
            return@LaunchedEffect
        }
        val ep = activeProfile.endpoint.trim()
        if (ep.isEmpty() || !AiModelCapabilitiesResolver.isAllowedAiEndpointUri(ep)) {
            return@LaunchedEffect
        }
        if (runCatching { AiModelCatalogClient.resolveModelsUrl(ep, activeProfile.protocol) }.isFailure) {
            return@LaunchedEffect
        }
        val keyOk = (effectiveChatKeyForFetch.isNotEmpty() &&
            runCatching { AiModelCatalogClient.validateApiKey(effectiveChatKeyForFetch) }.isSuccess) ||
            isLoopbackAiEndpoint(ep)
        if (!keyOk) return@LaunchedEffect

        if (chatCatalogSource === lastAutoFetchSource && hasFetchedModels) return@LaunchedEffect
        val requestedRevision = chatModelEditRevision
        val pendingEpoch = fetchEpoch
        delay(750L)
        if (pendingEpoch != fetchEpoch || fetchingModels) return@LaunchedEffect
        lastAutoFetchSource = chatCatalogSource
        runFetchModels(false, requestedRevision)
    }

    val runFetchSpeechModels: (manualTrigger: Boolean) -> Unit = { manualTrigger ->
        val curSettings = latestSettings
        val sourceModeSnapshot = curSettings.aiSpeechSourceMode
        val chatSnapshot = curSettings.activeAiProfile()
        val speechSnapshot = curSettings.activeAiSpeechProfile()
        val ep = (if (sourceModeSnapshot == AiSpeechSourceMode.FollowChat) chatSnapshot.endpoint else speechSnapshot.endpoint).trim()
        val committedChatKey = if (manualTrigger && sourceModeSnapshot == AiSpeechSourceMode.FollowChat) {
            commitPendingChatApiKey()
        } else {
            null
        }
        val committedSpeechKey = if (manualTrigger && sourceModeSnapshot == AiSpeechSourceMode.CustomProfile) {
            commitPendingSpeechApiKey()
        } else {
            null
        }
        val keyForFetch = resolveEffectiveSpeechApiKey(
            sourceMode = sourceModeSnapshot,
            chatEndpoint = chatSnapshot.endpoint,
            speechEndpoint = speechSnapshot.endpoint,
            draftChatKey = committedChatKey ?: latestDraftAiApiKey,
            savedChatKey = committedChatKey ?: latestAiAssistantApiKey,
            draftSpeechKey = committedSpeechKey ?: latestDraftSpeechApiKey,
            savedSpeechKey = committedSpeechKey ?: latestAiVoiceApiKey,
        )
        val protocolForFetch = if (sourceModeSnapshot == AiSpeechSourceMode.FollowChat) {
            chatSnapshot.protocol
        } else {
            AiProtocolDialect.OpenAiChatSse
        }
        val headersForFetch = if (sourceModeSnapshot == AiSpeechSourceMode.FollowChat) {
            chatSnapshot.customHeaders
        } else {
            speechSnapshot.customHeaders
        }
        val connectTimeoutForFetch = if (sourceModeSnapshot == AiSpeechSourceMode.FollowChat) {
            chatSnapshot.connectTimeoutMs
        } else {
            speechSnapshot.connectTimeoutMs
        }
        val idleTimeoutForFetch = speechSnapshot.idleTimeoutMs

        val isWsEndpoint = ep.startsWith("ws://", ignoreCase = true) || ep.startsWith("wss://", ignoreCase = true)
        if (ep.isEmpty()) {
            if (manualTrigger) {
                speechModelFetchError = AppStrings.get(
                    if (sourceModeSnapshot == AiSpeechSourceMode.FollowChat) S.settings_ai_endpoint_required
                    else S.settings_ai_speech_endpoint_required
                )
            }
        } else if (isWsEndpoint) {
            if (!AiModelCapabilitiesResolver.isAllowedSpeechEndpointUri(ep)) {
                if (manualTrigger) {
                    speechModelFetchError = AppStrings.get(S.settings_ai_invalid_url_hint)
                }
            } else {
                fetchedSpeechModels = AiModelCatalogClient.suggestedSpeechModelsForEndpoint(ep)
                hasFetchedSpeechModels = false
                speechModelFetchError = null
            }
        } else if (!AiModelCapabilitiesResolver.isAllowedAiEndpointUri(ep)) {
            if (manualTrigger) {
                speechModelFetchError = AppStrings.get(S.settings_ai_invalid_url_hint)
            }
        } else if (keyForFetch.isBlank() && !isLoopbackAiEndpoint(ep)) {
            if (manualTrigger) {
                speechModelFetchError = AppStrings.get(S.settings_ai_speech_key_required_for_models)
            }
        } else {
            speechFetchEpoch++
            val reqEpoch = speechFetchEpoch
            activeSpeechFetchCancel?.invoke()
            activeSpeechFetchCancel = null
            fetchingSpeechModels = true
            if (manualTrigger) {
                speechModelFetchError = null
            }
            val cancelResult = runCatching {
                AiModelCatalogClient.fetchSpeechModels(
                    endpoint = ep,
                    apiKey = keyForFetch,
                    protocol = protocolForFetch,
                    customHeaders = headersForFetch,
                    connectTimeoutMs = connectTimeoutForFetch,
                    idleTimeoutMs = idleTimeoutForFetch,
                    onComplete = { result ->
                        postToMain {
                            if (reqEpoch != speechFetchEpoch) return@postToMain
                            fetchingSpeechModels = false
                            activeSpeechFetchCancel = null
                            if (speechCatalogSource !== latestSpeechCatalogSource) return@postToMain
                            result.onSuccess { catalog ->
                                fetchedSpeechModels = catalog.models
                                hasFetchedSpeechModels = true
                                speechModelFetchError = null
                                if (sourceModeSnapshot == AiSpeechSourceMode.FollowChat) {
                                    val liveNow = latestSettings
                                    if (liveNow.activeAiProfile().id == chatSnapshot.id &&
                                        liveNow.activeAiProfile().endpoint.trim() == ep &&
                                        liveNow.activeAiProfile().protocol == protocolForFetch
                                    ) {
                                        fetchedChatSpeechModels = catalog.models
                                        hasFetchedChatSpeechModels = true
                                    }
                                }
                            }.onFailure { err ->
                                if (manualTrigger) {
                                    speechModelFetchError = err.message?.takeIf { it.isNotBlank() }
                                        ?: AppStrings.get(S.settings_ai_fetch_failed)
                                }
                            }
                        }
                    },
                )
            }
            cancelResult.onSuccess { cancelFn ->
                if (reqEpoch == speechFetchEpoch && fetchingSpeechModels) {
                    activeSpeechFetchCancel = cancelFn
                } else if (reqEpoch != speechFetchEpoch) {
                    cancelFn.invoke()
                }
            }.onFailure { err ->
                if (reqEpoch == speechFetchEpoch) {
                    fetchingSpeechModels = false
                    activeSpeechFetchCancel = null
                    if (manualTrigger) {
                        speechModelFetchError = err.message?.takeIf { it.isNotBlank() }
                            ?: AppStrings.get(S.settings_ai_fetch_failed)
                    }
                }
            }
        }
    }

    LaunchedEffect(currentPage, activeDetailPage, aiSubTab, speechCatalogSource) {
        if (currentPage != SettingsPage.AiAssistant && activeDetailPage != SettingsPage.AiAssistant) {
            return@LaunchedEffect
        }
        val ep = effectiveSpeechEndpoint.trim()
        if (ep.isEmpty() ||
            ep.startsWith("ws://", ignoreCase = true) ||
            ep.startsWith("wss://", ignoreCase = true) ||
            !AiModelCapabilitiesResolver.isAllowedAiEndpointUri(ep)
        ) {
            return@LaunchedEffect
        }
        val keyOk = (effectiveSpeechKeyForFetch.isNotBlank() &&
            runCatching { AiModelCatalogClient.validateApiKey(effectiveSpeechKeyForFetch) }.isSuccess) ||
            isLoopbackAiEndpoint(ep)
        if (!keyOk) return@LaunchedEffect

        if (speechCatalogSource === lastSpeechAutoFetchSource &&
            (hasFetchedSpeechModels || aiSubTab != AiSubTab.Speech)
        ) return@LaunchedEffect
        val pendingEpoch = speechFetchEpoch
        delay(750L)
        if (pendingEpoch != speechFetchEpoch || fetchingSpeechModels) return@LaunchedEffect
        lastSpeechAutoFetchSource = speechCatalogSource
        runFetchSpeechModels(false)
    }

    LaunchedEffect(effectiveChatKeyForFetch) {
        if (effectiveChatKeyForFetch.isNotEmpty() || isLoopbackAiEndpoint(activeProfile.endpoint)) {
            modelFetchError = null
        }
    }

    LaunchedEffect(effectiveSpeechKeyForFetch) {
        if (effectiveSpeechKeyForFetch.isNotEmpty() || isLoopbackAiEndpoint(effectiveSpeechEndpoint)) {
            speechModelFetchError = null
        }
    }

    val effectiveName = userName.ifBlank { tr(S.settings_account_signed_out) }
    val effectiveSubtitle = userSubtitle.ifBlank { tr(S.settings_tap_edit_profile) }
    val effectiveInitials = userInitials.ifBlank {
        effectiveName.firstOrNull()?.uppercaseChar()?.toString() ?: "C"
    }

    val isSimpleFx = LocalVisualEffectMode.current == VisualEffectMode.Simple
    val renderRootPane: @Composable (selectedCategory: SettingsPage?, paneModifier: Modifier) -> Unit = { selectedCategory, paneModifier ->
        Column(modifier = paneModifier) {
            if (compactIme) Spacer(Modifier.statusBarsPadding()) else {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .then(
                            if (isSimpleFx) Modifier.background(p.surface)
                            else Modifier.background(
                                Brush.verticalGradient(
                                    listOf(
                                        p.headerGlass,
                                        p.headerGlass.copy(alpha = p.headerGlass.alpha * 0.5f),
                                        Color.Transparent
                                    )
                                )
                            )
                        )
                        .statusBarsPadding()
                        .padding(horizontal = 16.dp, vertical = 10.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween
                ) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(6.dp)
                    ) {
                        if (onReturnToWorkspaceRoot != null) {
                            IconButton(
                                onClick = onReturnToWorkspaceRoot,
                                modifier = Modifier
                                    .size(34.dp)
                                    .testTag(CohavoraTestTags.SETTINGS_BACK_BTN)
                            ) {
                                Icon(
                                    imageVector = Icons.AutoMirrored.Rounded.ArrowBack,
                                    contentDescription = tr(S.settings_ws_back_cd),
                                    tint = p.text,
                                    modifier = Modifier.size(20.dp)
                                )
                            }
                        }
                        Text(tr(SettingsPage.Root.titleRef), color = p.text, fontSize = 19.sp, fontWeight = FontWeight.Bold)
                    }
                    StatusBadgePill(
                        text = if (kernelDiag.loaded) {
                            tr(S.settings_kernel_abi_badge, kernelDiag.abiTag)
                        } else {
                            tr(S.settings_kernel_preview_badge)
                        },
                        tone = BadgeTone.Accent
                    )
                }
            }

            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 16.dp, vertical = 8.dp)
            ) {
                OutlinedTextField(
                    value = searchQuery,
                    onValueChange = { searchQuery = it },
                    modifier = Modifier
                        .fillMaxWidth()
                        .testTag(CohavoraTestTags.SETTINGS_SEARCH_INPUT),
                    placeholder = {
                        Text(
                            tr(S.settings_search_placeholder),
                            fontSize = 12.5.sp,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    },
                    leadingIcon = {
                        Icon(
                            imageVector = Icons.Rounded.Search,
                            contentDescription = null,
                            tint = p.textSub,
                            modifier = Modifier.size(19.dp)
                        )
                    },
                    trailingIcon = {
                        if (searchQuery.isNotEmpty()) {
                            IconButton(onClick = { searchQuery = "" }) {
                                Icon(
                                    imageVector = Icons.Rounded.Close,
                                    contentDescription = tr(S.settings_clear_search_cd),
                                    tint = p.textSub,
                                    modifier = Modifier.size(18.dp)
                                )
                            }
                        }
                    },
                    singleLine = true,
                    shape = RoundedCornerShape(24.dp),
                    colors = OutlinedTextFieldDefaults.colors(
                        focusedBorderColor = p.accent,
                        unfocusedBorderColor = p.border,
                        focusedContainerColor = p.inputGlass,
                        unfocusedContainerColor = p.inputGlass
                    )
                )
            }

            val trimmedQuery = searchQuery.trim()
            if (trimmedQuery.isNotEmpty()) {
                val searchResults = remember(trimmedQuery, currentLanguage) { SettingsSearchIndex.search(trimmedQuery) }
                val hotKeywords = remember(currentLanguage) { SettingsSearchIndex.hotKeywords }
                LazyColumn(
                    modifier = Modifier
                        .fillMaxWidth()
                        .weight(1f),
                    contentPadding = PaddingValues(
                        start = 16.dp,
                        end = 16.dp,
                        top = 10.dp,
                        bottom = bottomBarPadding.calculateBottomPadding() + 14.dp
                    ),
                    verticalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    if (searchResults.isEmpty()) {
                        item(key = "search-empty") {
                            CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(16.dp)) {
                                Text(
                                    text = tr(S.settings_search_empty_title, trimmedQuery),
                                    color = p.text,
                                    fontWeight = FontWeight.Bold,
                                    fontSize = 14.sp
                                )
                                Spacer(Modifier.height(4.dp))
                                Text(
                                    text = tr(S.settings_search_empty_hint),
                                    color = p.textSub,
                                    fontSize = 12.sp
                                )
                                Spacer(Modifier.height(10.dp))
                                FlowRow(
                                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                                    verticalArrangement = Arrangement.spacedBy(8.dp)
                                ) {
                                    hotKeywords.forEach { keyword ->
                                        Box(
                                            modifier = Modifier
                                                .clip(RoundedCornerShape(999.dp))
                                                .background(p.accentSoft)
                                                .clickable { searchQuery = keyword }
                                                .padding(horizontal = 12.dp, vertical = 6.dp)
                                        ) {
                                            Text(
                                                text = keyword,
                                                color = p.accent,
                                                fontSize = 12.sp,
                                                fontWeight = FontWeight.SemiBold
                                            )
                                        }
                                    }
                                }
                            }
                        }
                    } else {
                        item(key = "search-count") {
                            Text(
                                text = tr(S.settings_search_results_count, searchResults.size),
                                color = p.textMuted,
                                fontSize = 11.5.sp,
                                fontWeight = FontWeight.Bold,
                                modifier = Modifier.padding(start = 4.dp)
                            )
                        }
                        items(searchResults, key = { it.id }) { entry ->
                            // Read LocalAppLanguage inside item scope so categoryPath updates immediately.
                            LocalAppLanguage.current
                            CohavoraCard(
                                cornerRadius = 16.dp,
                                onClick = { navigateFromSearch(entry) },
                                contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp)
                            ) {
                                Row(
                                    modifier = Modifier.fillMaxWidth(),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.SpaceBetween
                                ) {
                                    Column(modifier = Modifier.weight(1f)) {
                                        Text(
                                            text = entry.title,
                                            color = p.text,
                                            fontWeight = FontWeight.Bold,
                                            fontSize = 14.sp
                                        )
                                        Spacer(Modifier.height(2.dp))
                                        Text(
                                            text = entry.subtitle,
                                            color = p.textSub,
                                            fontSize = 11.5.sp,
                                            maxLines = 2,
                                            overflow = TextOverflow.Ellipsis
                                        )
                                        Spacer(Modifier.height(4.dp))
                                        Text(
                                            text = entry.categoryPath,
                                            color = p.accent,
                                            fontSize = 11.sp,
                                            fontWeight = FontWeight.SemiBold
                                        )
                                    }
                                    Spacer(Modifier.width(8.dp))
                                    Icon(
                                        imageVector = Icons.Rounded.ChevronRight,
                                        contentDescription = null,
                                        tint = p.textMuted,
                                        modifier = Modifier.size(18.dp)
                                    )
                                }
                            }
                        }
                    }
                }
            } else {
                LazyColumn(
                    state = rootListState,
                    modifier = Modifier
                        .fillMaxWidth()
                        .weight(1f),
                    contentPadding = PaddingValues(
                        start = 16.dp,
                        end = 16.dp,
                        top = 10.dp,
                        bottom = bottomBarPadding.calculateBottomPadding() + 14.dp
                    ),
                    verticalArrangement = Arrangement.spacedBy(12.dp)
                ) {
                    item(key = "profile-card") {
                        val (badgeLabel, badgeTone) = when (streamState) {
                            EventStreamConnectionState.Connected -> tr(S.settings_stream_connected, syncSeq) to BadgeTone.Success
                            EventStreamConnectionState.Reconnecting -> tr(S.settings_stream_reconnecting) to BadgeTone.Warning
                            EventStreamConnectionState.Connecting -> tr(S.settings_stream_connecting) to BadgeTone.Accent
                            EventStreamConnectionState.Disconnected -> tr(S.settings_stream_disconnected) to BadgeTone.Danger
                        }
                        CohavoraCard(
                            cornerRadius = 18.dp,
                            onClick = openProfileSheet,
                            contentPadding = PaddingValues(14.dp)
                        ) {
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.SpaceBetween
                            ) {
                                Row(
                                    modifier = Modifier.weight(1f),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(11.dp)
                                ) {
                                    AvatarCircle(effectiveInitials, p.accent, size = 44.dp, status = PresenceStatus.Online)
                                    Column {
                                        Text(
                                            text = effectiveName,
                                            color = p.text,
                                            fontWeight = FontWeight.Bold,
                                            fontSize = 15.sp,
                                            maxLines = 1,
                                            overflow = TextOverflow.Ellipsis
                                        )
                                        Text(
                                            text = effectiveSubtitle,
                                            color = p.textSub,
                                            fontSize = 11.5.sp,
                                            maxLines = 1,
                                            overflow = TextOverflow.Ellipsis
                                        )
                                        if (userProfile.signature.isNotBlank()) {
                                            Text(
                                                text = userProfile.signature,
                                                color = p.textMuted,
                                                fontSize = 11.sp,
                                                maxLines = 1,
                                                overflow = TextOverflow.Ellipsis
                                            )
                                        }
                                    }
                                }
                                Spacer(Modifier.width(8.dp))
                                Column(horizontalAlignment = Alignment.End, verticalArrangement = Arrangement.spacedBy(4.dp)) {
                                    StatusBadgePill(badgeLabel, badgeTone)
                                    Text(tr(S.settings_edit_profile_link), color = p.accent, fontSize = 11.sp, fontWeight = FontWeight.SemiBold)
                                }
                            }
                            profileToast?.let { msg ->
                                Spacer(Modifier.height(8.dp))
                                Text(msg, color = p.accent, fontSize = 11.5.sp)
                            }
                        }
                    }

                    item(key = "group-meeting-prefs") {
                        SectionLabel(tr(S.settings_section_meeting_prefs))
                        CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
                            val appearanceLabel = appearanceDisplayName(settings.appearanceMode)
                            val modePrefix = if (needsWorkspaceModeRestart) {
                                tr(
                                    S.settings_ws_mode_summary_pending,
                                    tr(settings.configuredWorkspaceMode.titleRef),
                                    tr(S.settings_ws_restart_pending)
                                )
                            } else {
                                tr(activeWorkspaceMode.titleRef)
                            }
                            val generalSummary = "$modePrefix · " + if (settings.autoMicOnJoin) {
                                tr(S.settings_general_summary_with_automic, appearanceLabel)
                            } else {
                                appearanceLabel
                            }
                            SettingsDirectoryRow(
                                icon = Icons.Rounded.Tune,
                                title = tr(SettingsPage.General.titleRef),
                                summary = generalSummary,
                                selected = selectedCategory == SettingsPage.General,
                                onClick = {
                                    commitAllPendingAiApiKeys()
                                    currentPage = SettingsPage.General
                                }
                            )
                            HorizontalDivider(color = p.border, modifier = Modifier.padding(start = 54.dp))
                            SettingsDirectoryRow(
                                icon = Icons.Rounded.Videocam,
                                title = tr(SettingsPage.AudioVideo.titleRef),
                                summary = "${audioRouteLabel(settings.audioRoute)} · ${shortCodecSummary(settings.codecPreference)}",
                                selected = selectedCategory == SettingsPage.AudioVideo,
                                onClick = {
                                    commitAllPendingAiApiKeys()
                                    currentPage = SettingsPage.AudioVideo
                                }
                            )
                            HorizontalDivider(color = p.border, modifier = Modifier.padding(start = 54.dp))
                            val securitySummary = when {
                                e2eeSessionActive -> tr(S.settings_security_summary_e2ee_active)
                                settings.e2eeDefault -> tr(S.settings_security_summary_e2ee_default)
                                settings.sharePrivacyShield -> tr(S.settings_security_summary_privacy_on)
                                else -> tr(S.settings_security_summary_standard)
                            }
                            SettingsDirectoryRow(
                                icon = Icons.Rounded.Security,
                                title = tr(SettingsPage.ShareSecurity.titleRef),
                                summary = securitySummary,
                                selected = selectedCategory == SettingsPage.ShareSecurity,
                                onClick = {
                                    commitAllPendingAiApiKeys()
                                    currentPage = SettingsPage.ShareSecurity
                                }
                            )
                        }
                    }

                    item(key = "group-ai-collab") {
                        SectionLabel(tr(S.settings_section_ai_collab))
                        CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
                            val aiSummary = when {
                                activeProfile.model.isNotBlank() -> {
                                    if (aiProfiles.size > 1) "${activeProfile.displayName} · ${activeProfile.model}"
                                    else activeProfile.model
                                }
                                activeProfile.endpoint.isNotBlank() -> tr(S.settings_ai_summary_select_model)
                                settings.copilotAutoCaptions -> tr(S.settings_ai_summary_captions_on)
                                else -> tr(S.settings_ai_summary_unconfigured)
                            }
                            SettingsDirectoryRow(
                                icon = Icons.Rounded.SmartToy,
                                title = tr(SettingsPage.AiAssistant.titleRef),
                                summary = aiSummary,
                                selected = selectedCategory == SettingsPage.AiAssistant,
                                onClick = {
                                    commitAllPendingAiApiKeys()
                                    currentPage = SettingsPage.AiAssistant
                                }
                            )
                        }
                    }

                    item(key = "group-system-support") {
                        SectionLabel(tr(S.settings_section_system_support))
                        CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
                            val aboutSummary = when (appUpdate?.stage) {
                                AppUpdateStage.Available -> tr(S.settings_update_summary_available, appUpdate.version.orEmpty())
                                AppUpdateStage.Ready -> tr(S.settings_update_summary_ready)
                                AppUpdateStage.Downloading -> tr(S.settings_update_summary_downloading)
                                else -> "v$appVersionName"
                            }
                            SettingsDirectoryRow(
                                icon = Icons.Rounded.Info,
                                title = tr(SettingsPage.About.titleRef),
                                summary = aboutSummary,
                                selected = selectedCategory == SettingsPage.About,
                                onClick = {
                                    commitAllPendingAiApiKeys()
                                    currentPage = SettingsPage.About
                                }
                            )
                        }
                    }

                    item(key = "logout") {
                        HighlightContainer(
                            highlighted = highlightedItemId == "logout",
                            cornerRadius = 14.dp
                        ) {
                            CohavoraOutlineButton(
                                text = tr(
                                    if (logoutRequiresTwoOptionSheet) S.settings_logout_btn_biometric
                                    else S.settings_logout_btn
                                ),
                                onClick = {
                                    if (logoutRequiresTwoOptionSheet) {
                                        showLogoutChoiceDialog = true
                                    } else {
                                        onLogout()
                                    }
                                },
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .testTag("cohavora_settings_logout_btn")
                            )
                        }
                    }
                }
            }
        }
    }

    val renderDetailPane: @Composable (page: SettingsPage, showBackButton: Boolean, paneModifier: Modifier) -> Unit = { page, showBackButton, paneModifier ->
        Column(modifier = paneModifier) {
            if (compactIme) Spacer(Modifier.statusBarsPadding()) else {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .then(
                            if (isSimpleFx) Modifier.background(p.surface)
                            else Modifier.background(
                                Brush.verticalGradient(
                                    listOf(
                                        p.headerGlass,
                                        p.headerGlass.copy(alpha = p.headerGlass.alpha * 0.5f),
                                        Color.Transparent
                                    )
                                )
                            )
                        )
                        .statusBarsPadding()
                        .padding(
                            horizontal = if (showBackButton) 10.dp else 16.dp,
                            vertical = if (showBackButton) 8.dp else 10.dp
                        ),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween
                ) {
                    Row(
                        modifier = Modifier.weight(1f),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        if (showBackButton) {
                            val pillShape = RoundedCornerShape(999.dp)
                            Row(
                                modifier = Modifier
                                    .clip(pillShape)
                                    .background(p.controlPillGlass)
                                    .then(
                                        if (!isSimpleFx) Modifier.border(1.dp, p.glassBorder, pillShape)
                                        else Modifier
                                    )
                                    .testTag(CohavoraTestTags.SETTINGS_BACK_BTN)
                                    .clickable { handleSubPageBack() }
                                    .padding(horizontal = 10.dp, vertical = 6.dp),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(4.dp)
                            ) {
                                Icon(
                                    imageVector = Icons.AutoMirrored.Rounded.ArrowBack,
                                    contentDescription = tr(S.settings_back),
                                    tint = p.accent,
                                    modifier = Modifier.size(19.dp)
                                )
                                Text(tr(S.settings_back), color = p.accent, fontSize = 13.5.sp, fontWeight = FontWeight.SemiBold)
                            }
                        }
                        Text(
                            text = tr(page.titleRef),
                            color = p.text,
                            fontSize = if (showBackButton) 17.sp else 19.sp,
                            fontWeight = FontWeight.Bold,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                    when (page) {
                        SettingsPage.AiAssistant -> {
                            val ready = AiStreamingTransport.isValidProfileConfig(
                                profile = activeProfile,
                                apiKey = resolveAiReadinessKey(
                                    draftKey = draftAiApiKey,
                                    savedKey = aiAssistantApiKey,
                                    hasSavedKey = aiHasSavedKey,
                                ),
                            )
                            StatusBadgePill(
                                text = if (ready) tr(S.settings_ai_status_ready) else tr(S.settings_ai_status_pending),
                                tone = if (ready) BadgeTone.Success else BadgeTone.Accent
                            )
                        }
                        SettingsPage.About -> StatusBadgePill(
                            text = "v$appVersionName",
                            tone = BadgeTone.Accent
                        )
                        else -> Unit
                    }
                }
            }

            if (!compactIme) when (page) {
                SettingsPage.AudioVideo -> SubTabCapsuleRow(
                    tabs = AvSubTab.entries,
                    selected = avSubTab,
                    labelOf = { tr(it.labelRef) },
                    onSelect = { avSubTab = it }
                )
                SettingsPage.ShareSecurity -> SubTabCapsuleRow(
                    tabs = ShareSecuritySubTab.entries,
                    selected = shareSecuritySubTab,
                    labelOf = { tr(it.labelRef) },
                    onSelect = { shareSecuritySubTab = it }
                )
                SettingsPage.AiAssistant -> SubTabCapsuleRow(
                    tabs = AiSubTab.entries,
                    selected = aiSubTab,
                    labelOf = { tr(it.labelRef) },
                    tagOf = { tab ->
                        when (tab) {
                            AiSubTab.Config -> AiLocalTestTags.AI_TAB_CONFIG
                            AiSubTab.Speech -> AiLocalTestTags.AI_TAB_SPEECH
                            AiSubTab.Copilot -> AiLocalTestTags.AI_TAB_TRANSLATION
                        }
                    },
                    onSelect = {
                        commitAllPendingAiApiKeys()
                        aiSubTab = it
                    }
                )
                SettingsPage.About -> SubTabCapsuleRow(
                    tabs = AboutSubTab.entries,
                    selected = aboutSubTab,
                    labelOf = { tr(it.labelRef) },
                    onSelect = { aboutSubTab = it }
                )
                else -> Unit
            }

            val hasSubTabs = page == SettingsPage.AudioVideo ||
                page == SettingsPage.ShareSecurity ||
                page == SettingsPage.AiAssistant ||
                page == SettingsPage.About
            if (hasSubTabs) {
                HorizontalDivider(color = p.border.copy(alpha = 0.55f))
            }

            LazyColumn(
                state = subListStateForPage(page),
                modifier = Modifier
                    .fillMaxWidth()
                    .weight(1f)
                    .imePadding()
                    .navigationBarsPadding(),
                contentPadding = PaddingValues(
                    start = 16.dp,
                    end = 16.dp,
                    top = if (hasSubTabs) 14.dp else 12.dp,
                    bottom = bottomBarPadding.calculateBottomPadding() + 22.dp,
                ),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                when (page) {
                    SettingsPage.General -> {
                        item(key = "workspace_mode") {
                            SectionLabel(tr(S.settings_ws_mode_title))
                            HighlightCard(
                                highlighted = highlightedItemId == "workspace_mode",
                                cornerRadius = 18.dp,
                                contentPadding = PaddingValues(14.dp),
                                modifier = Modifier.testTag(CohavoraTestTags.SETTINGS_WORKSPACE_MODE_CARD)
                            ) {
                                Column(
                                    modifier = Modifier.fillMaxWidth(),
                                    verticalArrangement = Arrangement.spacedBy(10.dp)
                                ) {
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.SpaceBetween
                                    ) {
                                        Text(
                                            text = tr(S.settings_ws_mode_select_hint),
                                            color = p.textSub,
                                            fontSize = 12.sp
                                        )
                                        StatusBadgePill(
                                            text = tr(S.settings_ws_mode_active_process, tr(activeWorkspaceMode.titleRef)),
                                            tone = if (needsWorkspaceModeRestart) BadgeTone.Warning else BadgeTone.Success
                                        )
                                    }

                                    WorkspaceMode.entries.forEach { option ->
                                        val isSelected = settings.configuredWorkspaceMode == option
                                        val isProcessActive = activeWorkspaceMode == option
                                        val tag = if (option == WorkspaceMode.MEETING) {
                                            CohavoraTestTags.SETTINGS_WORKSPACE_MODE_MEETING
                                        } else {
                                            CohavoraTestTags.SETTINGS_WORKSPACE_MODE_CHANNEL
                                        }
                                        Surface(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .clip(RoundedCornerShape(14.dp))
                                                .clickable { onSelectWorkspaceMode(option) }
                                                .testTag(tag)
                                                .semantics { selected = isSelected },
                                            shape = RoundedCornerShape(14.dp),
                                            color = if (isSelected) p.accentSoft else p.surfaceAlt.copy(alpha = 0.6f),
                                            border = BorderStroke(
                                                width = if (isSelected) 1.5.dp else 1.dp,
                                                color = if (isSelected) p.accent else p.border
                                            )
                                        ) {
                                            Row(
                                                modifier = Modifier
                                                    .fillMaxWidth()
                                                    .padding(horizontal = 13.dp, vertical = 11.dp),
                                                verticalAlignment = Alignment.CenterVertically,
                                                horizontalArrangement = Arrangement.spacedBy(10.dp)
                                            ) {
                                                Column(modifier = Modifier.weight(1f)) {
                                                    Row(
                                                        verticalAlignment = Alignment.CenterVertically,
                                                        horizontalArrangement = Arrangement.spacedBy(6.dp)
                                                    ) {
                                                        Text(
                                                            text = tr(option.titleRef),
                                                            color = p.text,
                                                            fontWeight = FontWeight.Bold,
                                                            fontSize = 14.sp
                                                        )
                                                        if (isProcessActive) {
                                                            StatusBadgePill(
                                                                text = tr(S.settings_ws_mode_active_badge),
                                                                tone = BadgeTone.Success
                                                            )
                                                        }
                                                    }
                                                    Spacer(Modifier.height(3.dp))
                                                    Text(
                                                        text = tr(option.subtitleRef),
                                                        color = p.textSub,
                                                        fontSize = 11.5.sp,
                                                        lineHeight = 16.sp
                                                    )
                                                }
                                                if (isSelected) {
                                                    Icon(
                                                        imageVector = Icons.Rounded.Check,
                                                        contentDescription = null,
                                                        tint = p.accent,
                                                        modifier = Modifier.size(20.dp)
                                                    )
                                                }
                                            }
                                        }
                                    }

                                    if (needsWorkspaceModeRestart) {
                                        Surface(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .testTag(CohavoraTestTags.SETTINGS_WORKSPACE_RESTART_BANNER),
                                            shape = RoundedCornerShape(14.dp),
                                            color = p.warningSoft,
                                            border = BorderStroke(1.dp, p.warning.copy(alpha = 0.55f))
                                        ) {
                                            Column(
                                                modifier = Modifier
                                                    .fillMaxWidth()
                                                    .padding(12.dp),
                                                verticalArrangement = Arrangement.spacedBy(8.dp)
                                            ) {
                                                Row(
                                                    verticalAlignment = Alignment.CenterVertically,
                                                    horizontalArrangement = Arrangement.spacedBy(7.dp)
                                                ) {
                                                    Icon(
                                                        imageVector = Icons.Rounded.Info,
                                                        contentDescription = null,
                                                        tint = p.warning,
                                                        modifier = Modifier.size(17.dp)
                                                    )
                                                    Text(
                                                        text = tr(
                                                            S.settings_ws_mode_restart_notice,
                                                            tr(settings.configuredWorkspaceMode.titleRef)
                                                        ),
                                                        color = p.warning,
                                                        fontSize = 12.sp,
                                                        fontWeight = FontWeight.SemiBold,
                                                        lineHeight = 16.5.sp
                                                    )
                                                }
                                                CohavoraPrimaryButton(
                                                    text = tr(S.settings_ws_mode_restart_btn),
                                                    height = 38.dp,
                                                    onClick = onRestartForWorkspaceMode,
                                                    modifier = Modifier
                                                        .fillMaxWidth()
                                                        .testTag(CohavoraTestTags.SETTINGS_WORKSPACE_RESTART_BTN)
                                                )
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        item(key = "appearance_mode") {
                            SectionLabel(tr(S.settings_appearance_section))
                            HighlightCard(
                                highlighted = highlightedItemId == "appearance_mode",
                                cornerRadius = 18.dp,
                                contentPadding = PaddingValues(horizontal = 12.dp, vertical = 12.dp)
                            ) {
                                Column(
                                    modifier = Modifier.fillMaxWidth(),
                                    verticalArrangement = Arrangement.spacedBy(8.dp)
                                ) {
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                                    ) {
                                        AppearanceChoiceCard(
                                            mode = AppearanceMode.System,
                                            primaryDot = Color(0xFFF5F7FA),
                                            bgDot = Color(0xFF0D1117),
                                            selected = settings.appearanceMode == AppearanceMode.System,
                                            onClick = { onSelectAppearance(AppearanceMode.System) },
                                            modifier = Modifier.weight(1f)
                                        )
                                        AppearanceChoiceCard(
                                            mode = AppearanceMode.Obsidian,
                                            primaryDot = Color(0xFF58B4FF),
                                            bgDot = Color(0xFF0D1117),
                                            selected = settings.appearanceMode == AppearanceMode.Obsidian,
                                            onClick = { onSelectAppearance(AppearanceMode.Obsidian) },
                                            modifier = Modifier.weight(1f)
                                        )
                                    }
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                                    ) {
                                        AppearanceChoiceCard(
                                            mode = AppearanceMode.Teal,
                                            primaryDot = Color(0xFF0D7A67),
                                            bgDot = Color(0xFFEFF6F3),
                                            selected = settings.appearanceMode == AppearanceMode.Teal,
                                            onClick = { onSelectAppearance(AppearanceMode.Teal) },
                                            modifier = Modifier.weight(1f)
                                        )
                                        AppearanceChoiceCard(
                                            mode = AppearanceMode.BusinessLight,
                                            primaryDot = Color(0xFF0969DA),
                                            bgDot = Color(0xFFF5F7FA),
                                            selected = settings.appearanceMode == AppearanceMode.BusinessLight,
                                            onClick = { onSelectAppearance(AppearanceMode.BusinessLight) },
                                            modifier = Modifier.weight(1f)
                                        )
                                    }
                                }
                            }
                        }

                        item(key = "visual_effect") {
                            HighlightCard(
                                highlighted = highlightedItemId == "panel_opacity",
                                cornerRadius = 18.dp,
                                contentPadding = PaddingValues(0.dp)
                            ) {
                                Column {
                                    Column(
                                        modifier = Modifier.padding(14.dp),
                                        verticalArrangement = Arrangement.spacedBy(10.dp)
                                    ) {
                                        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                                            Text(tr(S.settings_fx_title), Modifier.weight(1f), color = p.text, fontWeight = FontWeight.Bold)
                                            DropdownPillButton(effectLabel(settings.visualEffectMode)) {
                                                activePicker = SettingsPickerSheet.VisualEffect
                                            }
                                        }
                                        val themeDisplayName = CustomThemeHost.loadedThemeName.ifBlank {
                                            tr(S.settings_fx_custom_unnamed)
                                        }
                                        val isCustomActive = settings.visualEffectMode == VisualEffectMode.Custom
                                        Text(
                                            text = when {
                                                CustomThemeHost.hasCustomThemeLoaded && isCustomActive ->
                                                    tr(S.settings_fx_custom_loaded, themeDisplayName)
                                                CustomThemeHost.hasCustomThemeLoaded ->
                                                    tr(S.settings_fx_custom_cached_inactive, themeDisplayName)
                                                else ->
                                                    tr(S.settings_fx_custom_sub_empty)
                                            },
                                            color = when {
                                                CustomThemeHost.hasCustomThemeLoaded && isCustomActive -> p.accent
                                                CustomThemeHost.hasCustomThemeLoaded -> p.textSub
                                                else -> p.textMuted
                                            },
                                            fontSize = 12.sp
                                        )
                                        customThemeErrorMessage?.let { errText ->
                                            Text(
                                                text = errText,
                                                color = p.danger,
                                                fontSize = 12.sp
                                            )
                                        }
                                        FlowRow(
                                            horizontalArrangement = Arrangement.spacedBy(8.dp),
                                            verticalArrangement = Arrangement.spacedBy(8.dp)
                                        ) {
                                            CohavoraPrimaryButton(
                                                text = tr(S.settings_fx_import_zip),
                                                enabled = !customThemeBusy,
                                                height = 38.dp,
                                                onClick = {
                                                    customThemeErrorMessage = null
                                                    customThemePickerLauncher.launch(arrayOf("application/octet-stream", "application/zip", "*/*"))
                                                },
                                                modifier = Modifier.testTag("settings_fx_import_zip")
                                            )
                                            CohavoraOutlineButton(
                                                text = tr(S.settings_fx_import_code),
                                                height = 38.dp,
                                                onClick = {
                                                    customThemeErrorMessage = null
                                                    customThemeShareDialogVisible = true
                                                },
                                                modifier = Modifier.testTag("settings_fx_import_code")
                                            )
                                            if (CustomThemeHost.hasCustomThemeLoaded || settings.visualEffectMode == VisualEffectMode.Custom) {
                                                CohavoraOutlineButton(
                                                    text = tr(S.settings_fx_clear),
                                                    height = 38.dp,
                                                    onClick = {
                                                        customThemeErrorMessage = null
                                                        customThemeShareDraft = ""
                                                        customThemeBusy = false
                                                        CustomThemeHost.clear(context)
                                                        if (settings.visualEffectMode == VisualEffectMode.Custom) {
                                                            onSelectVisualEffect(VisualEffectMode.Nebula)
                                                        }
                                                    },
                                                    modifier = Modifier.testTag("settings_fx_clear")
                                                )
                                            }
                                        }
                                    }
                                    HorizontalDivider(color = p.border)
                                    val isSimpleFx = settings.visualEffectMode == VisualEffectMode.Simple
                                    val opacityPercent = AppSettingsState.panelOpacityPercentFromDelta(settings.panelOpacityDelta)
                                    Column(
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .padding(horizontal = 14.dp, vertical = 12.dp),
                                        verticalArrangement = Arrangement.spacedBy(4.dp)
                                    ) {
                                        Row(
                                            modifier = Modifier.fillMaxWidth(),
                                            verticalAlignment = Alignment.CenterVertically,
                                            horizontalArrangement = Arrangement.SpaceBetween
                                        ) {
                                            Text(
                                                text = tr(S.settings_fx_panel_opacity_label),
                                                color = if (isSimpleFx) p.textMuted else p.text,
                                                fontSize = 13.5.sp,
                                                fontWeight = FontWeight.SemiBold
                                            )
                                            Text(
                                                text = "$opacityPercent%",
                                                color = if (isSimpleFx) p.textMuted else p.accent,
                                                fontSize = 12.5.sp,
                                                fontWeight = FontWeight.Bold,
                                                fontFamily = FontFamily.Monospace
                                            )
                                        }
                                        Slider(
                                            value = opacityPercent.toFloat(),
                                            onValueChange = { raw ->
                                                val nextDelta = AppSettingsState.panelOpacityDeltaFromPercent(raw.roundToInt())
                                                onPreviewPanelOpacityDelta(nextDelta)
                                            },
                                            onValueChangeFinished = {
                                                onCommitPanelOpacityDelta(settings.panelOpacityDelta)
                                            },
                                            valueRange = AppSettingsState.MIN_PANEL_OPACITY_PERCENT.toFloat()..AppSettingsState.MAX_PANEL_OPACITY_PERCENT.toFloat(),
                                            enabled = !isSimpleFx,
                                            colors = SliderDefaults.colors(
                                                thumbColor = p.accent,
                                                activeTrackColor = p.accent,
                                                inactiveTrackColor = p.surfaceAlt,
                                                disabledThumbColor = p.textMuted,
                                                disabledActiveTrackColor = p.textMuted
                                            ),
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .testTag("settings_fx_panel_opacity_slider")
                                        )
                                        if (isSimpleFx) {
                                            Text(
                                                text = tr(S.settings_fx_panel_opacity_simple_hint),
                                                color = p.textMuted,
                                                fontSize = 11.5.sp,
                                                lineHeight = 15.sp
                                            )
                                        }
                                    }
                                    HorizontalDivider(color = p.border)
                                    CohavoraSwitchRow(
                                        title = tr(S.settings_fx_idle_power_save_title),
                                        subtitle = tr(S.settings_fx_idle_power_save_sub),
                                        checked = settings.backgroundIdlePowerSave,
                                        onCheckedChange = onToggleBackgroundIdlePowerSave,
                                        modifier = Modifier.testTag("settings_fx_idle_power_save_switch")
                                    )
                                }
                            }
                        }

                        item(key = "app_language") {
                            SectionLabel(tr(S.settings_language_section))
                            val activeLanguage = AppLanguage.coerceSupported(settings.appLanguage)
                            val currentLabel = activeLanguage.displayName
                            val languageSubtitle = if (activeLanguage == AppLanguage.System) {
                                systemSubtitle
                            } else {
                                tr(S.settings_language_current, currentLabel)
                            }
                            HighlightCard(
                                highlighted = highlightedItemId == "app_language",
                                cornerRadius = 18.dp,
                                contentPadding = PaddingValues(0.dp)
                            ) {
                                Row(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .testTag(CohavoraTestTags.SETTINGS_LANGUAGE_CARD)
                                        .clickable { activePicker = SettingsPickerSheet.Language }
                                        .padding(horizontal = 14.dp, vertical = 12.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.SpaceBetween
                                ) {
                                    Column(modifier = Modifier.weight(1f)) {
                                        Text(tr(S.settings_language_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                                        Text(
                                            text = languageSubtitle,
                                            color = p.textSub,
                                            fontSize = 11.5.sp
                                        )
                                    }
                                    Spacer(Modifier.width(8.dp))
                                    DropdownPillButton(currentLabel) {
                                        activePicker = SettingsPickerSheet.Language
                                    }
                                }
                            }
                        }

                        item(key = "general_join_prefs") {
                            SectionLabel(tr(S.settings_general_join_section))
                            CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
                                HighlightRow(highlighted = highlightedItemId == "auto_mic") {
                                    CohavoraSwitchRow(
                                        tr(S.settings_auto_mic_title),
                                        tr(S.settings_auto_mic_sub),
                                        settings.autoMicOnJoin,
                                        { v -> onUpdateSettings { it.copy(autoMicOnJoin = v) } }
                                    )
                                }
                                HorizontalDivider(color = p.border)
                                HighlightRow(highlighted = highlightedItemId == "auto_cam") {
                                    CohavoraSwitchRow(
                                        tr(S.settings_auto_cam_title),
                                        tr(S.settings_auto_cam_sub),
                                        settings.autoCamOnJoin,
                                        { v -> onUpdateSettings { it.copy(autoCamOnJoin = v) } }
                                    )
                                }
                                HorizontalDivider(color = p.border)
                                HighlightRow(highlighted = highlightedItemId == "network_hud") {
                                    CohavoraSwitchRow(
                                        tr(S.settings_network_hud_title),
                                        tr(S.settings_network_hud_sub),
                                        settings.showNetworkHud,
                                        { v -> onUpdateSettings { it.copy(showNetworkHud = v) } }
                                    )
                                }
                                HorizontalDivider(color = p.border)
                                HighlightRow(highlighted = highlightedItemId == "keep_screen_on") {
                                    CohavoraSwitchRow(
                                        tr(S.settings_keep_screen_on_title),
                                        tr(S.settings_keep_screen_on_sub),
                                        settings.keepScreenOn,
                                        { v -> onUpdateSettings { it.copy(keepScreenOn = v) } }
                                    )
                                }
                            }
                        }
                    }

                    SettingsPage.AudioVideo -> when (avSubTab) {
                        AvSubTab.Audio -> {
                            item(key = "audio_route") {
                                SectionLabel(tr(S.settings_audio_route_section))
                                val routeDisplay = audioRouteLabel(settings.audioRoute)
                                HighlightCard(
                                    highlighted = highlightedItemId == "audio_route",
                                    cornerRadius = 18.dp,
                                    contentPadding = PaddingValues(0.dp)
                                ) {
                                    Row(
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .clickable { activePicker = SettingsPickerSheet.AudioRoute }
                                            .padding(horizontal = 14.dp, vertical = 12.dp),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.SpaceBetween
                                    ) {
                                        Column(modifier = Modifier.weight(1f)) {
                                            Text(tr(S.settings_audio_route_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                                            Text(
                                                tr(S.settings_audio_route_current, routeDisplay),
                                                color = p.textSub,
                                                fontSize = 11.5.sp
                                            )
                                        }
                                        Spacer(Modifier.width(8.dp))
                                        DropdownPillButton(routeDisplay) {
                                            activePicker = SettingsPickerSheet.AudioRoute
                                        }
                                    }
                                }
                            }

                            item(key = "mic_test") {
                                SectionLabel(tr(S.settings_mic_test_section))
                                HighlightCard(
                                    highlighted = highlightedItemId == "mic_test",
                                    cornerRadius = 18.dp,
                                    contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp)
                                ) {
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.SpaceBetween
                                    ) {
                                        Text(
                                            tr(S.settings_mic_test_title),
                                            color = p.text,
                                            fontWeight = FontWeight.Bold,
                                            fontSize = 13.5.sp
                                        )
                                        Text(
                                            when {
                                                micHasSamples -> "${(micLevel * 100f).roundToInt()}%"
                                                micTesting -> tr(S.settings_mic_waiting_samples)
                                                else -> tr(S.settings_mic_untested)
                                            },
                                            color = if (micTesting) p.accent2 else p.textMuted,
                                            fontSize = 12.sp,
                                            fontFamily = FontFamily.Monospace
                                        )
                                    }
                                    Spacer(Modifier.height(8.dp))
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.spacedBy(10.dp)
                                    ) {
                                        LinearProgressIndicator(
                                            progress = { micLevel },
                                            modifier = Modifier
                                                .weight(1f)
                                                .height(8.dp)
                                                .clip(RoundedCornerShape(999.dp)),
                                            color = p.accent2,
                                            trackColor = p.surfaceAlt
                                        )
                                        Box(
                                            modifier = Modifier
                                                .clip(RoundedCornerShape(999.dp))
                                                .background(p.accent)
                                                .clickable {
                                                    micStatusMessage = null
                                                    if (isMeetingMicActive) {
                                                        micStatusMessage = AppStrings.get(S.settings_mic_in_meeting_active)
                                                    } else if (micTesting) {
                                                        micTesting = false
                                                    } else if (hasMicPermission) {
                                                        micTesting = true
                                                    } else {
                                                        micPermLauncher.launch(Manifest.permission.RECORD_AUDIO)
                                                    }
                                                }
                                                .padding(horizontal = 12.dp, vertical = 6.dp)
                                        ) {
                                            Text(
                                                if (micTesting) tr(S.settings_mic_stop_btn) else tr(S.settings_mic_start_btn),
                                                color = p.onAccent,
                                                fontSize = 11.5.sp,
                                                fontWeight = FontWeight.Bold
                                            )
                                        }
                                    }
                                    micStatusMessage?.let { msg ->
                                        Spacer(Modifier.height(6.dp))
                                        Text(msg, color = p.warning, fontSize = 11.5.sp)
                                    }
                                }
                            }

                            item(key = "speaker_test") {
                                SectionLabel(tr(S.settings_speaker_test_section))
                                val routeDisplay = audioRouteLabel(settings.audioRoute)
                                HighlightCard(
                                    highlighted = highlightedItemId == "speaker_test",
                                    cornerRadius = 18.dp,
                                    contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp)
                                ) {
                                    val (speakerBadgeLabel, speakerBadgeTone) = when (speakerCheckStatus) {
                                        PrejoinDeviceChecks.Status.Verified -> tr(S.settings_status_verified) to BadgeTone.Success
                                        PrejoinDeviceChecks.Status.Stale -> tr(S.settings_status_stale) to BadgeTone.Warning
                                        PrejoinDeviceChecks.Status.Unavailable -> tr(S.settings_status_unavailable) to BadgeTone.Warning
                                        PrejoinDeviceChecks.Status.Failed -> tr(S.settings_status_failed) to BadgeTone.Danger
                                        PrejoinDeviceChecks.Status.Unchecked -> tr(S.settings_status_unchecked) to BadgeTone.Accent
                                    }
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.SpaceBetween
                                    ) {
                                        Text(
                                            tr(S.settings_speaker_test_title),
                                            color = p.text,
                                            fontWeight = FontWeight.Bold,
                                            fontSize = 13.5.sp
                                        )
                                        StatusBadgePill(speakerBadgeLabel, speakerBadgeTone)
                                    }
                                    Spacer(Modifier.height(8.dp))
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.spacedBy(10.dp)
                                    ) {
                                        Text(
                                            text = when {
                                                speakerTesting -> tr(S.settings_speaker_playing_desc, routeDisplay)
                                                isMeetingAudioActive -> tr(S.settings_speaker_in_meeting_desc)
                                                else -> tr(S.settings_speaker_idle_desc, routeDisplay)
                                            },
                                            color = if (speakerTesting) p.accent2 else p.textSub,
                                            fontSize = 11.5.sp,
                                            modifier = Modifier.weight(1f)
                                        )
                                        Box(
                                            modifier = Modifier
                                                .clip(RoundedCornerShape(999.dp))
                                                .background(if (isMeetingAudioActive) p.surfaceAlt else p.accent)
                                                .clickable {
                                                    if (isMeetingAudioActive) {
                                                        speakerStatusError = false
                                                        speakerStatusMessage = AppStrings.get(S.settings_speaker_in_meeting_toast)
                                                    } else if (speakerTesting) {
                                                        speakerTestToken++
                                                        speakerPlayer.stop()
                                                        speakerTesting = false
                                                        speakerStatusError = false
                                                        speakerStatusMessage = AppStrings.get(S.settings_speaker_stopped_toast)
                                                    } else {
                                                        val route = settings.audioRoute
                                                        val routeText = audioRouteText(route)
                                                        val token = ++speakerTestToken
                                                        speakerStatusError = false
                                                        speakerStatusMessage = AppStrings.get(S.settings_speaker_playing_toast, routeText)
                                                        speakerTesting = true
                                                        val started = speakerPlayer.start(
                                                            route = route,
                                                            onCompleted = { endpointId ->
                                                                postToMain {
                                                                    if (token == speakerTestToken) {
                                                                        deviceChecks?.recordSpeaker(endpointId, route)
                                                                        speakerTesting = false
                                                                        speakerStatusError = false
                                                                        speakerStatusMessage = AppStrings.get(
                                                                            S.settings_speaker_done_toast,
                                                                            audioRouteText(route)
                                                                        )
                                                                        speakerCheckVersion++
                                                                    }
                                                                }
                                                            },
                                                            onError = { err ->
                                                                postToMain {
                                                                    if (token == speakerTestToken) {
                                                                        deviceChecks?.recordSpeaker(null, route)
                                                                        speakerTesting = false
                                                                        speakerStatusError = true
                                                                        speakerStatusMessage = err
                                                                        speakerCheckVersion++
                                                                    }
                                                                }
                                                            }
                                                        )
                                                        if (!started && token == speakerTestToken) {
                                                            speakerTesting = false
                                                        }
                                                    }
                                                }
                                                .padding(horizontal = 12.dp, vertical = 6.dp)
                                        ) {
                                            Text(
                                                if (speakerTesting) tr(S.settings_speaker_stop_btn) else tr(S.settings_speaker_start_btn),
                                                color = if (isMeetingAudioActive) p.textMuted else p.onAccent,
                                                fontSize = 11.5.sp,
                                                fontWeight = FontWeight.Bold
                                            )
                                        }
                                    }
                                    if (speakerTesting) {
                                        Spacer(Modifier.height(8.dp))
                                        LinearProgressIndicator(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .height(4.dp)
                                                .clip(RoundedCornerShape(999.dp)),
                                            color = p.accent2,
                                            trackColor = p.surfaceAlt
                                        )
                                    }
                                    speakerStatusMessage?.let { msg ->
                                        Spacer(Modifier.height(6.dp))
                                        Text(
                                            msg,
                                            color = if (speakerStatusError) p.warning else p.textSub,
                                            fontSize = 11.5.sp
                                        )
                                    }
                                }
                            }

                            item(key = "audio_denoise") {
                                val effectsStrings = rememberSettingsMediaEffectsStrings()
                                AudioDenoiseSettingsCard(
                                    effectsState = mediaEffectsState,
                                    onSelectDenoiseMode = onSelectAudioDenoiseMode,
                                    strings = effectsStrings
                                )
                            }
                        }

                        AvSubTab.Video -> {
                            item(key = "camera_card") {
                                SectionLabel(tr(S.settings_camera_section))
                                val lensLabel = if (previewFrontCamera) {
                                    tr(S.settings_camera_front)
                                } else {
                                    tr(S.settings_camera_rear)
                                }
                                CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(top = 12.dp)) {
                                    Box(
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .padding(horizontal = 13.dp)
                                            .height(156.dp)
                                            .clip(RoundedCornerShape(14.dp))
                                            .background(Brush.linearGradient(listOf(Color(0xFF1B2838), Color(0xFF243B55))))
                                    ) {
                                        if (camPreviewEnabled && hasCamPermission && !isMeetingCameraActive && !suppressInlineCameraPreview) {
                                            SettingsCameraPreviewView(
                                                mirror = settings.camMirror,
                                                frontCamera = previewFrontCamera,
                                                preset = settings.cameraVideoPreset,
                                                onCapturedDevice = { id, front -> deviceChecks?.recordCamera(id, front) },
                                                acquireVideoSource = onAcquirePreviewVideoSource,
                                                releaseVideoSource = onReleasePreviewVideoSource,
                                                modifier = Modifier.fillMaxSize()
                                            ) { active, resLabel, err ->
                                                camPreviewRes = if (active) resLabel else null
                                                if (err != null) {
                                                    deviceChecks?.recordCamera(null, previewFrontCamera)
                                                    camPreviewStatus = err
                                                    if (!active) camPreviewEnabled = false
                                                }
                                            }
                                        } else {
                                            Box(
                                                modifier = Modifier
                                                    .align(Alignment.Center)
                                                    .graphicsLayer { scaleX = if (previewFrontCamera && settings.camMirror) -1f else 1f }
                                            ) {
                                                AvatarCircle(effectiveInitials, p.accent, size = 50.dp)
                                            }
                                        }
                                        Text(
                                            text = if (camPreviewEnabled && hasCamPermission && !isMeetingCameraActive && !suppressInlineCameraPreview) {
                                                tr(
                                                    S.settings_camera_preview_overlay_active,
                                                    lensLabel,
                                                    camPreviewRes ?: tr(S.settings_camera_waiting_first_frame_short)
                                                )
                                            } else {
                                                tr(
                                                    S.settings_camera_preview_overlay_idle,
                                                    lensLabel,
                                                    settings.cameraVideoPreset.label
                                                )
                                            },
                                            color = Color(0xFFE2E8F0),
                                            fontSize = 11.sp,
                                            modifier = Modifier
                                                .align(Alignment.BottomStart)
                                                .clip(RoundedCornerShape(topEnd = 10.dp))
                                                .background(Color(0x88000000))
                                                .padding(horizontal = 10.dp, vertical = 6.dp)
                                        )
                                        Box(modifier = Modifier.align(Alignment.TopEnd).padding(8.dp)) {
                                            val badgeText = when {
                                                !previewFrontCamera -> tr(S.settings_camera_rear)
                                                settings.camMirror -> tr(S.settings_camera_badge_front_mirrored)
                                                else -> tr(S.settings_camera_badge_front_normal)
                                            }
                                            StatusBadgePill(badgeText, BadgeTone.Accent)
                                        }
                                    }
                                    HighlightRow(highlighted = highlightedItemId == "camera_preview") {
                                        Row(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .padding(horizontal = 14.dp, vertical = 10.dp),
                                            verticalAlignment = Alignment.CenterVertically,
                                            horizontalArrangement = Arrangement.SpaceBetween
                                        ) {
                                            Column(modifier = Modifier.weight(1f)) {
                                                Text(tr(S.settings_camera_preview_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                                                Text(
                                                    camPreviewStatus ?: if (isMeetingCameraActive) {
                                                        tr(S.settings_camera_busy_in_meeting)
                                                    } else if (camPreviewEnabled && camPreviewRes != null) {
                                                        tr(S.settings_camera_first_frame_ready, lensLabel)
                                                    } else if (camPreviewEnabled) {
                                                        tr(S.settings_camera_waiting_first_frame)
                                                    } else {
                                                        tr(S.settings_camera_idle_hint)
                                                    },
                                                    color = if (camPreviewStatus != null) p.warning else p.textSub,
                                                    fontSize = 11.5.sp
                                                )
                                            }
                                            Spacer(Modifier.width(8.dp))
                                            Row(
                                                horizontalArrangement = Arrangement.spacedBy(6.dp),
                                                verticalAlignment = Alignment.CenterVertically
                                            ) {
                                                if (onOpenVideoEffectsSheet != null) {
                                                    SmallPillButton(
                                                        text = tr(S.settings_media_effects_open_video_btn),
                                                        active = mediaEffectsState.videoConfig.hasAnyActiveEffect,
                                                        onClick = onOpenVideoEffectsSheet
                                                    )
                                                }
                                                SmallPillButton(
                                                    if (camPreviewEnabled) tr(S.settings_camera_stop_btn)
                                                    else tr(S.settings_camera_start_btn)
                                                ) {
                                                    camPreviewStatus = null
                                                    camPreviewRes = null
                                                    if (isMeetingCameraActive) {
                                                        camPreviewStatus = AppStrings.get(S.settings_camera_in_meeting_active)
                                                    } else if (camPreviewEnabled) {
                                                        camPreviewEnabled = false
                                                    } else if (hasCamPermission) {
                                                        camPreviewEnabled = true
                                                    } else {
                                                        camPermLauncher.launch(Manifest.permission.CAMERA)
                                                    }
                                                }
                                            }
                                        }
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "camera_lens") {
                                        Row(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .padding(horizontal = 14.dp, vertical = 10.dp),
                                            verticalAlignment = Alignment.CenterVertically,
                                            horizontalArrangement = Arrangement.SpaceBetween
                                        ) {
                                            Column(modifier = Modifier.weight(1f)) {
                                                Text(tr(S.settings_camera_lens_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                                                Text(tr(S.settings_camera_lens_sub), color = p.textSub, fontSize = 11.5.sp)
                                            }
                                            Spacer(Modifier.width(8.dp))
                                            Row(
                                                modifier = Modifier
                                                    .clip(RoundedCornerShape(999.dp))
                                                    .background(p.surfaceAlt)
                                                    .border(1.dp, p.border, RoundedCornerShape(999.dp))
                                                    .padding(3.dp),
                                                horizontalArrangement = Arrangement.spacedBy(3.dp)
                                            ) {
                                                listOf(
                                                    true to tr(S.settings_camera_front),
                                                    false to tr(S.settings_camera_rear)
                                                ).forEach { (isFront, label) ->
                                                    val selected = previewFrontCamera == isFront
                                                    Box(
                                                        modifier = Modifier
                                                            .clip(RoundedCornerShape(999.dp))
                                                            .background(if (selected) p.accent else Color.Transparent)
                                                            .clickable {
                                                                if (previewFrontCamera != isFront) {
                                                                    onUpdateSettings { it.copy(preferFrontCamera = isFront) }
                                                                    camPreviewStatus = null
                                                                    camPreviewRes = null
                                                                }
                                                            }
                                                            .padding(horizontal = 12.dp, vertical = 5.dp)
                                                    ) {
                                                        Text(
                                                            text = label,
                                                            color = if (selected) p.onAccent else p.textSub,
                                                            fontSize = 11.5.sp,
                                                            fontWeight = FontWeight.Bold
                                                        )
                                                    }
                                                }
                                            }
                                        }
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "cam_mirror") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_cam_mirror_title),
                                            tr(S.settings_cam_mirror_sub),
                                            settings.camMirror,
                                            { v -> onUpdateSettings { it.copy(camMirror = v) } }
                                        )
                                    }
                                    if (activeWorkspaceMode == WorkspaceMode.CHANNEL) {
                                        HorizontalDivider(color = p.border)
                                        HighlightRow(highlighted = highlightedItemId == "channel_show_camera_btn") {
                                            CohavoraSwitchRow(
                                                tr(S.settings_channel_show_camera_btn_title),
                                                tr(S.settings_channel_show_camera_btn_sub),
                                                settings.showChannelCameraButton,
                                                { v -> onUpdateSettings { it.copy(showChannelCameraButton = v) } }
                                            )
                                        }
                                    }
                                }
                            }

                            item(key = "camera_video_preset") {
                                SectionLabel(tr(S.settings_camera_video_preset))
                                CohavoraComboBox(
                                    options = CameraVideoPreset.entries.map { it to it.label },
                                    selected = settings.cameraVideoPreset,
                                    onSelect = { preset -> onUpdateSettings { it.copy(cameraVideoPreset = preset) } },
                                )
                            }

                            item(key = "video_codec") {
                                SectionLabel(tr(S.settings_video_codec_section))
                                HighlightCard(
                                    highlighted = highlightedItemId == "video_codec",
                                    cornerRadius = 18.dp,
                                    contentPadding = PaddingValues(0.dp)
                                ) {
                                    Row(
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .clickable { activePicker = SettingsPickerSheet.Codec }
                                            .padding(horizontal = 14.dp, vertical = 12.dp),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.SpaceBetween
                                    ) {
                                        Column(modifier = Modifier.weight(1f)) {
                                            Text(tr(S.settings_video_codec_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                                            Text(videoCodecLabel(settings.codecPreference), color = p.textSub, fontSize = 11.5.sp)
                                        }
                                        Spacer(Modifier.width(8.dp))
                                        DropdownPillButton(tr(S.settings_select_btn)) { activePicker = SettingsPickerSheet.Codec }
                                    }
                                }
                            }

                            item(key = "media_diagnostics") {
                                val effectsStrings = rememberSettingsMediaEffectsStrings()
                                MediaDiagnosticsSummaryCard(
                                    effectsState = mediaEffectsState,
                                    onRefreshDiagnostics = onRefreshMediaAudioDiagnostics,
                                    onOpenVideoEffectsSheet = null,
                                    strings = effectsStrings
                                )
                            }

                            item(key = "plugin_packs") {
                                val effectsStrings = rememberSettingsMediaEffectsStrings()
                                PluginPacksSettingsCard(
                                    effectsState = mediaEffectsState,
                                    onTogglePluginActive = onToggleMediaPluginActive,
                                    onImportChvpack = onImportChvpack,
                                    onRefreshCatalog = onRefreshMediaPluginCatalog,
                                    strings = effectsStrings
                                )
                            }
                        }
                    }

                    SettingsPage.ShareSecurity -> when (shareSecuritySubTab) {
                        ShareSecuritySubTab.Share -> {
                            item(key = "share_privacy_card") {
                                SectionLabel(tr(S.settings_share_privacy_section))
                                CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
                                    HighlightRow(highlighted = highlightedItemId == "share_privacy_shield") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_share_privacy_shield_title),
                                            tr(S.settings_share_privacy_shield_sub),
                                            settings.sharePrivacyShield,
                                            { v -> onUpdateSettings { it.copy(sharePrivacyShield = v) } }
                                        )
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "share_system_audio") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_share_system_audio_title),
                                            tr(S.settings_share_system_audio_sub),
                                            settings.shareSystemAudioDefault,
                                            { v -> onUpdateSettings { it.copy(shareSystemAudioDefault = v) } }
                                        )
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "share_call_protection") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_share_call_protection_title),
                                            tr(S.settings_share_call_protection_sub),
                                            settings.shareCallProtection,
                                            { v -> onUpdateSettings { it.copy(shareCallProtection = v) } }
                                        )
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "share_dnd_protection") {
                                        Row(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .clickable {
                                                    onUpdateSettings { it.copy(shareDndProtection = !it.shareDndProtection) }
                                                }
                                                .padding(horizontal = 14.dp, vertical = 11.dp),
                                            verticalAlignment = Alignment.CenterVertically,
                                            horizontalArrangement = Arrangement.SpaceBetween
                                        ) {
                                            Column(modifier = Modifier.weight(1f)) {
                                                Text(
                                                    text = tr(S.settings_share_dnd_title),
                                                    color = p.text,
                                                    fontWeight = FontWeight.Bold,
                                                    fontSize = 13.5.sp
                                                )
                                                Spacer(Modifier.height(2.dp))
                                                Text(
                                                    text = tr(
                                                        if (settings.shareDndProtection && !dndPermissionGranted) {
                                                            S.settings_share_dnd_sub_perm
                                                        } else {
                                                            S.settings_share_dnd_sub
                                                        }
                                                    ),
                                                    color = p.textSub,
                                                    fontSize = 11.5.sp
                                                )
                                            }
                                            if (settings.shareDndProtection && !dndPermissionGranted) {
                                                Spacer(Modifier.width(8.dp))
                                                SmallPillButton(tr(S.settings_share_grant_perm)) {
                                                    onRequestDndPermission()
                                                }
                                            }
                                            Spacer(Modifier.width(10.dp))
                                            Switch(
                                                checked = settings.shareDndProtection,
                                                onCheckedChange = { v ->
                                                    onUpdateSettings { it.copy(shareDndProtection = v) }
                                                },
                                                colors = SwitchDefaults.colors(
                                                    checkedThumbColor = Color.White,
                                                    checkedTrackColor = p.accent,
                                                    uncheckedThumbColor = Color.White,
                                                    uncheckedTrackColor = p.border
                                                )
                                            )
                                        }
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "share_status_bar_mask") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_share_status_bar_title),
                                            tr(S.settings_share_status_bar_sub),
                                            settings.shareStatusBarMask,
                                            { v -> onUpdateSettings { it.copy(shareStatusBarMask = v) } }
                                        )
                                    }
                                }
                            }

                            item(key = "share_overlay_card") {
                                SectionLabel(tr(S.settings_share_overlay_section))
                                CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
                                    HighlightRow(highlighted = highlightedItemId == "share_floating_bar") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_share_floating_bar_title),
                                            tr(S.settings_share_floating_bar_sub),
                                            settings.shareFloatingBar,
                                            { v -> onUpdateSettings { it.copy(shareFloatingBar = v) } }
                                        )
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "share_pre_sheet") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_share_pre_sheet_title),
                                            tr(S.settings_share_pre_sheet_sub),
                                            !settings.skipSharePreSheet,
                                            { show -> onUpdateSettings { it.copy(skipSharePreSheet = !show) } }
                                        )
                                    }
                                }
                            }
                        }

                        ShareSecuritySubTab.E2ee -> {
                            item(key = "e2ee_config_card") {
                                SectionLabel(tr(S.settings_e2ee_section))
                                val (fpText, fpBadge, fpTone) = when {
                                    e2eeSessionActive && !activeMeetingCode.isNullOrBlank() ->
                                        Triple(tr(S.settings_e2ee_fp_active), tr(S.settings_e2ee_badge_enabled), BadgeTone.Success)
                                    kernelDiag.e2eeAvailable ->
                                        Triple(tr(S.settings_e2ee_fp_ready), tr(S.settings_e2ee_badge_ready), BadgeTone.Success)
                                    else ->
                                        Triple(tr(S.settings_e2ee_fp_unavailable), tr(S.settings_status_unavailable), BadgeTone.Warning)
                                }
                                CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
                                    HighlightRow(highlighted = highlightedItemId == "e2ee_default") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_e2ee_default_title),
                                            tr(S.settings_e2ee_default_sub),
                                            settings.e2eeDefault,
                                            { v -> onUpdateSettings { it.copy(e2eeDefault = v) } }
                                        )
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "e2ee_key") {
                                        var keyInput by remember { mutableStateOf("") }
                                        Column(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .padding(horizontal = 14.dp, vertical = 12.dp),
                                            verticalArrangement = Arrangement.spacedBy(8.dp)
                                        ) {
                                            OutlinedTextField(
                                                value = keyInput,
                                                onValueChange = { keyInput = it.take(4096) },
                                                modifier = Modifier.fillMaxWidth(),
                                                label = { Text(tr(S.settings_e2ee_key_label)) },
                                                singleLine = true,
                                                visualTransformation = PasswordVisualTransformation(),
                                                shape = RoundedCornerShape(14.dp)
                                            )
                                            Row(
                                                modifier = Modifier.fillMaxWidth(),
                                                verticalAlignment = Alignment.CenterVertically,
                                                horizontalArrangement = Arrangement.SpaceBetween
                                            ) {
                                                Text(
                                                    text = e2eeKeyToast ?: tr(S.settings_e2ee_key_memory_hint),
                                                    color = if (e2eeKeyError) p.danger else if (e2eeKeyToast != null) p.success else p.textSub,
                                                    fontSize = 11.5.sp,
                                                    modifier = Modifier.weight(1f)
                                                )
                                                Spacer(Modifier.width(8.dp))
                                                SmallPillButton(tr(S.settings_e2ee_apply_key_btn)) {
                                                    if (onSetMeetingKey(keyInput)) {
                                                        keyInput = ""
                                                        e2eeKeyError = false
                                                        e2eeKeyToast = AppStrings.get(S.settings_e2ee_key_set_ok)
                                                    } else {
                                                        e2eeKeyError = true
                                                        e2eeKeyToast = AppStrings.get(S.settings_e2ee_key_invalid)
                                                    }
                                                }
                                            }
                                        }
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "e2ee_status") {
                                        Row(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .padding(horizontal = 14.dp, vertical = 12.dp),
                                            verticalAlignment = Alignment.CenterVertically,
                                            horizontalArrangement = Arrangement.SpaceBetween
                                        ) {
                                            Column(modifier = Modifier.weight(1f)) {
                                                Text(tr(S.settings_e2ee_status_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                                                Text(
                                                    fpText,
                                                    color = p.textSub,
                                                    fontSize = 11.5.sp,
                                                    fontFamily = if (e2eeSessionActive) FontFamily.Monospace else FontFamily.Default
                                                )
                                            }
                                            Spacer(Modifier.width(8.dp))
                                            StatusBadgePill(fpBadge, fpTone, Icons.Rounded.Shield)
                                        }
                                    }
                                }
                            }
                            item(key = "account_biometric_card") {
                                SectionLabel(tr(S.settings_account_security_section))
                                HighlightContainer(
                                    highlighted = highlightedItemId == "biometric_login",
                                    cornerRadius = 18.dp
                                ) {
                                    CohavoraCard(
                                        cornerRadius = 18.dp,
                                        contentPadding = PaddingValues(14.dp)
                                    ) {
                                        val bioBadgeText = when {
                                            biometricProtected -> tr(S.settings_biometric_badge_enabled)
                                            biometricDeviceReady -> tr(S.settings_biometric_badge_off)
                                            else -> tr(S.settings_biometric_badge_unavailable)
                                        }
                                        val bioBadgeTone = when {
                                            biometricProtected -> BadgeTone.Success
                                            biometricDeviceReady -> BadgeTone.Accent
                                            else -> BadgeTone.Warning
                                        }
                                        val bioSubtitle = when {
                                            biometricProtected && biometricStrongCrypto -> tr(S.settings_biometric_sub_strong)
                                            biometricProtected -> tr(S.settings_biometric_sub_weak)
                                            !biometricDeviceReady -> tr(S.settings_biometric_sub_not_enrolled)
                                            !biometricCanEnable -> tr(S.settings_biometric_sub_no_remember)
                                            else -> tr(S.settings_biometric_sub_off)
                                        }
                                        Row(
                                            modifier = Modifier.fillMaxWidth(),
                                            verticalAlignment = Alignment.CenterVertically,
                                            horizontalArrangement = Arrangement.SpaceBetween
                                        ) {
                                            Row(
                                                verticalAlignment = Alignment.CenterVertically,
                                                horizontalArrangement = Arrangement.spacedBy(8.dp)
                                            ) {
                                                Icon(
                                                    Icons.Rounded.Fingerprint,
                                                    contentDescription = null,
                                                    tint = p.accent,
                                                    modifier = Modifier.size(19.dp)
                                                )
                                                Text(
                                                    tr(S.settings_biometric_title),
                                                    color = p.text,
                                                    fontWeight = FontWeight.Bold,
                                                    fontSize = 13.5.sp
                                                )
                                            }
                                            StatusBadgePill(bioBadgeText, bioBadgeTone, Icons.Rounded.Fingerprint)
                                        }
                                        Spacer(Modifier.height(6.dp))
                                        CohavoraSwitchRow(
                                            title = tr(S.settings_biometric_title),
                                            subtitle = bioSubtitle,
                                            checked = biometricProtected,
                                            onCheckedChange = { enable ->
                                                if (!biometricBusy) {
                                                    biometricBusy = true
                                                    biometricFeedback = null
                                                    biometricFeedbackError = false
                                                    onToggleBiometric(enable) { ok, err ->
                                                        biometricBusy = false
                                                        if (ok) {
                                                            biometricFeedbackError = false
                                                            biometricFeedback = AppStrings.get(
                                                                if (enable) S.settings_biometric_enabled_toast
                                                                else S.settings_biometric_disabled_toast
                                                            )
                                                        } else if (!err.isNullOrBlank()) {
                                                            biometricFeedbackError = true
                                                            biometricFeedback = err
                                                        }
                                                    }
                                                }
                                            },
                                            switchTag = "cohavora_settings_biometric_switch",
                                            enabled = !biometricBusy && (biometricProtected || biometricDeviceReady)
                                        )
                                        biometricFeedback?.let { msg ->
                                            Spacer(Modifier.height(4.dp))
                                            Text(
                                                text = msg,
                                                color = if (biometricFeedbackError) p.danger else p.success,
                                                fontSize = 11.5.sp
                                            )
                                        }
                                    }
                                }
                            }
                            if (canChangePassword) {
                                item(key = "account_password_card") {
                                    CohavoraCard(
                                        cornerRadius = 18.dp,
                                        onClick = openPasswordSheet,
                                        contentPadding = PaddingValues(14.dp)
                                    ) {
                                        HighlightRow(highlighted = highlightedItemId == "password_change") {
                                            Row(
                                                modifier = Modifier
                                                    .fillMaxWidth()
                                                    .testTag(CohavoraTestTags.SETTINGS_CHANGE_PASSWORD_BTN),
                                                verticalAlignment = Alignment.CenterVertically,
                                                horizontalArrangement = Arrangement.SpaceBetween
                                            ) {
                                                Row(
                                                    modifier = Modifier.weight(1f),
                                                    verticalAlignment = Alignment.CenterVertically,
                                                    horizontalArrangement = Arrangement.spacedBy(10.dp)
                                                ) {
                                                    Icon(Icons.Rounded.Lock, contentDescription = null, tint = p.accent, modifier = Modifier.size(19.dp))
                                                    Column {
                                                        Text(tr(S.settings_password_change_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                                                        Text(tr(S.settings_password_change_sub), color = p.textSub, fontSize = 11.5.sp)
                                                    }
                                                }
                                                Icon(Icons.Rounded.ChevronRight, contentDescription = null, tint = p.textMuted)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    SettingsPage.AiAssistant -> when (aiSubTab) {
                        AiSubTab.Config -> {
                            item(key = "ai_readiness_card") {
                                val epTrimmed = activeProfile.endpoint.trim()
                                val readinessKey = resolveAiReadinessKey(
                                    draftKey = draftAiApiKey,
                                    savedKey = aiAssistantApiKey,
                                    hasSavedKey = aiHasSavedKey,
                                )
                                val isReady = AiStreamingTransport.isValidProfileConfig(activeProfile, readinessKey)
                                AiReadinessSummaryCard(
                                    activeProfile = activeProfile,
                                    isReady = isReady,
                                    isLoopback = isLoopbackAiEndpoint(epTrimmed),
                                    hasSavedKey = aiHasSavedKey || draftAiApiKey.isNotBlank(),
                                    apiKeyPersisted = aiApiKeyPersisted,
                                )
                            }

                            item(key = "ai_profiles_card") {
                                AiProfileToolbarCard(
                                    sectionTitle = tr(S.settings_ai_profiles_label),
                                    displayName = activeProfile.displayName,
                                    subtitle = "${activeProfile.model.trim().ifBlank { tr(S.settings_ai_profile_model_unset) }} · ${activeProfile.protocol.label}",
                                    profileCount = aiProfiles.size,
                                    maxProfiles = AiAgentProfile.MAX_PROFILES,
                                    highlighted = highlightedItemId == "ai_profiles",
                                    addBtnTag = CohavoraTestTags.SETTINGS_AI_PROFILE_ADD_BTN,
                                    duplicateBtnTag = CohavoraTestTags.SETTINGS_AI_PROFILE_DUPLICATE_BTN,
                                    deleteBtnTag = CohavoraTestTags.SETTINGS_AI_PROFILE_DELETE_BTN,
                                    onOpenPicker = { activePicker = SettingsPickerSheet.AiProfile },
                                    onCreateClick = { showCreateChatProfileDialog = true },
                                    onDuplicateClick = {
                                        commitPendingChatApiKey()
                                        onDuplicateAiProfile(activeProfile.id)
                                    },
                                    onDeleteClick = {
                                        if (aiProfiles.size > 1) {
                                            pendingDeleteChatProfileId = activeProfile.id
                                        }
                                    },
                                )
                            }

                            item(key = "ai_connection_card") {
                                DisposableEffect(Unit) {
                                    onDispose {
                                        cancelInFlightModelFetch()
                                    }
                                }
                                AiConnectionAndModelCard(
                                    activeProfile = activeProfile,
                                    draftApiKey = draftAiApiKey,
                                    onDraftApiKeyChange = { draftAiApiKey = it },
                                    savedApiKey = aiAssistantApiKey,
                                    hasSavedKey = aiHasSavedKey,
                                    apiKeyPersisted = aiApiKeyPersisted,
                                    showApiKey = showAiApiKey,
                                    onToggleShowApiKey = { showAiApiKey = !showAiApiKey },
                                    aiProbeResult = aiProbeResult,
                                    fetchingModels = fetchingModels,
                                    fetchedModels = fetchedModels,
                                    fetchedCapabilities = fetchedCapabilities,
                                    hasFetchedModels = hasFetchedModels,
                                    modelFetchError = modelFetchError,
                                    highlightedItemId = highlightedItemId,
                                    onOpenPresetPicker = { activePicker = SettingsPickerSheet.AiProviderPreset },
                                    onOpenProtocolPicker = { activePicker = SettingsPickerSheet.AiProtocol },
                                    onOpenReasoningPicker = { activePicker = SettingsPickerSheet.AiReasoning },
                                    onOpenModelPicker = {
                                        modelFilterQuery = ""
                                        activePicker = SettingsPickerSheet.AiModel
                                    },
                                    onEditModel = editChatModel,
                                    onOpenInfo = { titleRef, bodyRef -> activeAiInfoDialog = titleRef to bodyRef },
                                    onUpdateActiveProfile = onUpdateActiveAiProfile,
                                    onSaveApiKey = onSaveAiApiKey,
                                    onClearApiKey = onClearAiApiKey,
                                    onChangeKeyStoragePolicy = onChangeAiKeyStoragePolicy,
                                    onRefreshModels = { runFetchModels(true, chatModelEditRevision) },
                                    onProbeConnection = {
                                        val committed = commitPendingChatApiKey()
                                        val overrideKey = committed ?: draftAiApiKey.trim().takeIf { it.isNotEmpty() }
                                        if (onProbeAiConfig != null) onProbeAiConfig(overrideKey) else onProbeAiConnection()
                                    },
                                )
                            }

                            item(key = "ai_advanced_card") {
                                AiAdvancedRuntimeCard(
                                    activeProfile = activeProfile,
                                    expanded = showAdvancedAiParams,
                                    onToggleExpanded = { showAdvancedAiParams = !showAdvancedAiParams },
                                    highlightedItemId = highlightedItemId,
                                    onUpdateActiveProfile = onUpdateActiveAiProfile,
                                    onResetDefaults = onResetAiAdvancedDefaults,
                                    onRequestClearHistory = { showClearHistoryDialog = true },
                                    historyClearedFeedback = historyClearedFeedback,
                                )
                            }

                            item(key = "ai_permissions_card") {
                                AiPermissionsCard(
                                    allowActions = settings.aiAssistantAllowActions,
                                    allowDirectory = settings.aiAssistantAllowDirectory,
                                    highlightedItemId = highlightedItemId,
                                    onToggleActions = { v -> onUpdateSettings { it.copy(aiAssistantAllowActions = v) } },
                                    onToggleDirectory = { v -> onUpdateSettings { it.copy(aiAssistantAllowDirectory = v) } },
                                    onInfoClick = {
                                        activeAiInfoDialog = S.settings_ai_info_permissions_title to S.settings_ai_info_permissions_body
                                    },
                                )
                            }
                        }

                        AiSubTab.Speech -> {
                            item(key = "ai_voice_input_card") {
                                AiVoiceModeCard(
                                    voiceInputMode = settings.aiVoiceInputMode,
                                    speechSourceMode = settings.aiSpeechSourceMode,
                                    highlighted = highlightedItemId == "ai_voice_input",
                                    onSelectMode = { mode -> onUpdateSettings { it.copy(aiVoiceInputMode = mode) } },
                                    onInfoClick = {
                                        activeAiInfoDialog = S.settings_ai_info_voice_title to S.settings_ai_info_voice_body
                                    },
                                )
                            }

                            item(key = "ai_speech_source_card") {
                                AiSpeechSourceCard(
                                    settings = settings,
                                    activeChatProfile = activeProfile,
                                    activeSpeechProfile = activeSpeechProfile,
                                    speechProfiles = aiSpeechProfiles,
                                    chatHasSavedKey = aiHasSavedKey,
                                    savedChatKey = aiAssistantApiKey,
                                    draftChatKey = draftAiApiKey,
                                    draftSpeechKey = draftSpeechApiKey,
                                    onDraftSpeechKeyChange = { draftSpeechApiKey = it },
                                    savedSpeechKey = aiVoiceApiKey,
                                    speechHasSavedKey = aiVoiceHasSavedKey,
                                    speechKeyPersisted = aiSpeechApiKeyPersisted,
                                    showSpeechKey = showAiVoiceApiKey,
                                    onToggleShowSpeechKey = { showAiVoiceApiKey = !showAiVoiceApiKey },
                                    voiceProbeResult = aiVoiceProbeResult,
                                    fetchingSpeechModels = fetchingSpeechModels,
                                    fetchedSpeechModels = fetchedSpeechModels,
                                    hasFetchedSpeechModels = hasFetchedSpeechModels,
                                    speechModelFetchError = speechModelFetchError,
                                    highlighted = highlightedItemId == "ai_speech_source",
                                    onSetSourceMode = { mode ->
                                        commitAllPendingAiApiKeys()
                                        onSetAiSpeechSourceMode(mode)
                                    },
                                    onOpenSpeechProfilePicker = { activePicker = SettingsPickerSheet.AiSpeechProfile },
                                    onCreateSpeechProfileClick = { showCreateSpeechProfileDialog = true },
                                    onDuplicateSpeechProfileClick = {
                                        commitPendingSpeechApiKey()
                                        onDuplicateAiSpeechProfile(activeSpeechProfile.id)
                                    },
                                    onDeleteSpeechProfileClick = {
                                        if (aiSpeechProfiles.size > 1) {
                                            pendingDeleteSpeechProfileId = activeSpeechProfile.id
                                        }
                                    },
                                    onOpenVoicePresetPicker = { activePicker = SettingsPickerSheet.AiVoicePreset },
                                    onOpenSpeechModelPicker = {
                                        speechModelFilterQuery = ""
                                        activePicker = SettingsPickerSheet.AiSpeechModel
                                        if (!hasFetchedSpeechModels && !fetchingSpeechModels) {
                                            runFetchSpeechModels(false)
                                        }
                                    },
                                    onRefreshSpeechModels = { runFetchSpeechModels(true) },
                                    onSaveSpeechProfile = onSaveAiSpeechProfile,
                                    onSaveSpeechKey = onSaveAiSpeechKey,
                                    onClearSpeechKey = onClearAiSpeechKey,
                                    onChangeSpeechKeyStoragePolicy = onChangeAiSpeechKeyStoragePolicy,
                                    onProbeSpeech = {
                                        val overrideKey = if (settings.aiSpeechSourceMode == AiSpeechSourceMode.FollowChat) {
                                            commitPendingChatApiKey() ?: draftAiApiKey.trim().takeIf { it.isNotEmpty() }
                                        } else {
                                            commitPendingSpeechApiKey() ?: draftSpeechApiKey.trim().takeIf { it.isNotEmpty() }
                                        }
                                        if (onProbeAiSpeechConfig != null) onProbeAiSpeechConfig(overrideKey) else onProbeAiVoiceConnection()
                                    },
                                )
                            }

                            item(key = "ai_speech_advanced_card") {
                                AiSpeechAdvancedCard(
                                    settings = settings,
                                    activeSpeechProfile = activeSpeechProfile,
                                    expanded = showAdvancedSpeechParams,
                                    onToggleExpanded = { showAdvancedSpeechParams = !showAdvancedSpeechParams },
                                    highlightedItemId = highlightedItemId,
                                    onSetVadConfig = onSetAiVadConfig,
                                    onSetLanguageAndPrompt = onSetAiVoiceLanguageAndPrompt,
                                    onSaveSpeechProfile = onSaveAiSpeechProfile,
                                    onResetDefaults = onResetAiSpeechAdvancedDefaults,
                                )
                            }
                        }

                        AiSubTab.Copilot -> {
                            item(key = "ai_chat_mode_card") {
                                AiChatModeCard(
                                    chatMode = settings.aiChatMode,
                                    highlighted = highlightedItemId == "ai_chat_mode",
                                    onSelectMode = onSetAiChatMode,
                                    onInfoClick = {
                                        activeAiInfoDialog = S.settings_ai_info_chat_mode_title to S.settings_ai_info_chat_mode_body
                                    },
                                )
                            }

                            item(key = "copilot_card") {
                                AiCopilotTogglesCard(
                                    settings = settings,
                                    highlightedItemId = highlightedItemId,
                                    onUpdateSettings = onUpdateSettings,
                                )
                            }

                            item(key = "ai_translation_card") {
                                AiLiveTranslationCard(
                                    settings = settings,
                                    highlighted = highlightedItemId == "ai_translation_config" ||
                                        highlightedItemId == "ai_translation_mode",
                                    highlightWorkingMode = highlightedItemId == "ai_translation_mode",
                                    onSetCaptionDisplayMode = onSetAiCaptionDisplayMode,
                                    onUpdateTranslationConfig = { targetLang, workingMode, _, includeLocalMic ->
                                        onSetAiTranslationConfig(
                                            targetLang,
                                            workingMode,
                                            workingMode == AiTranslationWorkingMode.RoomAgentIfAvailable,
                                            includeLocalMic,
                                            settings.aiTranslationProfileId,
                                            settings.aiTranslationModelOverride,
                                            settings.aiTranslationSystemPrompt,
                                        )
                                    },
                                    onInfoClick = {
                                        activeAiInfoDialog = S.settings_ai_info_translation_title to S.settings_ai_info_translation_body
                                    },
                                )
                            }

                            item(key = "ai_translation_override_card") {
                                AiTranslationOverrideCard(
                                    settings = settings,
                                    chatProfiles = aiProfiles,
                                    fetchedModels = fetchedModels,
                                    expanded = showAdvancedTranslationParams,
                                    highlighted = highlightedItemId == "ai_translation_override",
                                    onToggleExpanded = { showAdvancedTranslationParams = !showAdvancedTranslationParams },
                                    onOpenProfilePicker = { activePicker = SettingsPickerSheet.AiTranslationProfile },
                                    onUpdateOverride = { profileId, modelOverride, systemPrompt ->
                                        val mode = settings.aiTranslationWorkingMode
                                        onSetAiTranslationConfig(
                                            settings.aiTranslationTargetLanguage,
                                            mode,
                                            mode == AiTranslationWorkingMode.RoomAgentIfAvailable,
                                            settings.aiTranslationIncludeLocalMic,
                                            profileId,
                                            modelOverride,
                                            systemPrompt,
                                        )
                                    },
                                    onResetDefaults = onResetAiTranslationAdvancedDefaults,
                                )
                            }
                        }
                    }

                    SettingsPage.About -> when (aboutSubTab) {
                        AboutSubTab.Update -> {
                            item(key = "app_update") {
                                SectionLabel(tr(S.settings_update_section))
                                HighlightCard(
                                    highlighted = highlightedItemId == "app_update",
                                    cornerRadius = 18.dp,
                                    contentPadding = PaddingValues(14.dp)
                                ) {
                                    Text(
                                        text = tr(S.settings_about_app_version, appVersionName),
                                        color = p.text,
                                        fontWeight = FontWeight.Bold,
                                        fontSize = 14.5.sp
                                    )
                                    Spacer(Modifier.height(3.dp))
                                    Text(
                                        text = "${Build.MANUFACTURER} ${Build.MODEL} · Android ${Build.VERSION.RELEASE}",
                                        color = p.textMuted,
                                        fontSize = 11.5.sp
                                    )
                                    Spacer(Modifier.height(10.dp))
                                    HorizontalDivider(color = p.border)
                                    Spacer(Modifier.height(10.dp))
                                    if (appUpdate != null) {
                                        val status = when (appUpdate.stage) {
                                            AppUpdateStage.Idle -> tr(S.settings_update_stage_idle, appVersionName)
                                            AppUpdateStage.Checking -> tr(S.settings_update_stage_checking)
                                            AppUpdateStage.UpToDate -> tr(S.settings_update_stage_uptodate)
                                            AppUpdateStage.Available -> if (appUpdate.forceUpdate) {
                                                tr(S.settings_update_stage_available_force, appUpdate.version.orEmpty())
                                            } else {
                                                tr(S.settings_update_stage_available, appUpdate.version.orEmpty())
                                            }
                                            AppUpdateStage.Downloading -> appUpdate.progress?.let {
                                                tr(S.settings_update_stage_downloading_pct, it)
                                            } ?: tr(S.settings_update_stage_downloading)
                                            AppUpdateStage.Ready -> tr(S.settings_update_stage_ready)
                                            AppUpdateStage.Verifying -> tr(S.settings_update_stage_verifying)
                                            AppUpdateStage.InstallerOpened -> tr(S.settings_update_stage_installer_opened)
                                            AppUpdateStage.Failed -> tr(S.settings_update_stage_failed)
                                        }
                                        Text(status, color = p.text, fontWeight = FontWeight.SemiBold, fontSize = 13.sp)
                                        if (appUpdate.stage == AppUpdateStage.Available && appUpdate.notes.isNotBlank()) {
                                            Spacer(Modifier.height(4.dp))
                                            Text(appUpdate.notes, color = p.textSub, fontSize = 12.sp)
                                        }
                                        appUpdate.message?.let {
                                            Spacer(Modifier.height(4.dp))
                                            Text(it, color = p.textSub, fontSize = 12.sp)
                                        }
                                        Spacer(Modifier.height(10.dp))
                                        when (appUpdate.stage) {
                                            AppUpdateStage.Checking, AppUpdateStage.Downloading ->
                                                SmallPillButton(tr(S.settings_cancel), onCancelUpdate)
                                            AppUpdateStage.Available -> Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                                SmallPillButton(tr(S.settings_update_download_btn), onDownloadUpdate)
                                                SmallPillButton(tr(S.settings_update_recheck_btn), onCheckUpdate)
                                            }
                                            AppUpdateStage.Ready, AppUpdateStage.InstallerOpened ->
                                                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                                    SmallPillButton(tr(S.settings_update_install_btn), onInstallUpdate)
                                                    SmallPillButton(tr(S.settings_update_recheck_btn), onCheckUpdate)
                                                }
                                            AppUpdateStage.Verifying -> Unit
                                            else -> SmallPillButton(tr(S.settings_update_check_btn), onCheckUpdate)
                                        }
                                    } else {
                                        Text(
                                            text = tr(S.settings_update_service_disabled, appVersionName),
                                            color = p.textSub,
                                            fontSize = 12.5.sp
                                        )
                                    }
                                }
                            }
                        }

                        AboutSubTab.Diagnostics -> {
                            item(key = "kernel_diag") {
                                SectionLabel(tr(S.settings_diag_section))
                                HighlightCard(
                                    highlighted = highlightedItemId == "kernel_diag",
                                    cornerRadius = 18.dp,
                                    contentPadding = PaddingValues(14.dp)
                                ) {
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.SpaceBetween
                                    ) {
                                        Column(modifier = Modifier.weight(1f)) {
                                            Text(
                                                "Cohavora Kernel · ${if (kernelDiag.loaded) kernelDiag.abiTag else tr(S.settings_diag_preview)}",
                                                color = p.text,
                                                fontWeight = FontWeight.Bold,
                                                fontSize = 13.5.sp
                                            )
                                            Spacer(Modifier.height(3.dp))
                                            Text(
                                                "${Build.MANUFACTURER} ${Build.MODEL} · Android ${Build.VERSION.RELEASE}",
                                                color = p.textMuted,
                                                fontSize = 11.sp
                                            )
                                            Spacer(Modifier.height(2.dp))
                                            Text(
                                                "${kernelDiag.summary} · $hwAvcName · GLES2=${if (rendererReady) "Ready" else "Off"}",
                                                color = p.textSub,
                                                fontSize = 11.5.sp
                                            )
                                        }
                                        Spacer(Modifier.width(8.dp))
                                        SmallPillButton(tr(S.settings_diag_rerun_btn)) {
                                            val nextDiag = KernelInfoProvider.probe()
                                            val nextAvc = SurfaceVideoCodecEncoder.probeHardwareAvcName()
                                            val nextGl = NativeSurfaceRendererBridge.isAvailable
                                            kernelDiag = nextDiag
                                            hwAvcName = nextAvc
                                            rendererReady = nextGl
                                            val msg = AppStrings.get(
                                                S.settings_diag_reprobe_done,
                                                nextDiag.abiTag,
                                                nextAvc,
                                                if (nextGl) "Ready" else "Off"
                                            )
                                            diagToast = msg
                                            Log.i("CohavoraE2E", "[SettingsDiag] version=$appVersionName $msg")
                                        }
                                    }
                                    diagToast?.let { msg ->
                                        Spacer(Modifier.height(8.dp))
                                        Text(msg, color = p.accent, fontSize = 12.sp)
                                    }
                                }
                            }

                            item(key = "export_diag") {
                                SectionLabel(tr(S.settings_diag_export_section))
                                HighlightCard(
                                    highlighted = highlightedItemId == "export_diag",
                                    cornerRadius = 18.dp,
                                    contentPadding = PaddingValues(14.dp)
                                ) {
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                                    ) {
                                        SmallPillButton(tr(S.settings_diag_export_btn)) {
                                            diagToast = onExportDiagnostics() ?: AppStrings.get(S.settings_diag_export_failed)
                                        }
                                        SmallPillButton(tr(S.settings_diag_copy_btn)) {
                                            diagToast = onCopyDiagnosticSummary() ?: AppStrings.get(S.settings_diag_copy_failed)
                                        }
                                        SmallPillButton(
                                            if (showDiagTimeline) tr(S.settings_diag_hide_logs, recentDiagnosticEvents.size)
                                            else tr(S.settings_diag_show_events, recentDiagnosticEvents.size)
                                        ) {
                                            showDiagTimeline = !showDiagTimeline
                                        }
                                    }
                                    if (showDiagTimeline) {
                                        Spacer(Modifier.height(10.dp))
                                        Column(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .clip(RoundedCornerShape(12.dp))
                                                .background(p.surfaceAlt)
                                                .padding(10.dp),
                                            verticalArrangement = Arrangement.spacedBy(4.dp)
                                        ) {
                                            if (recentDiagnosticEvents.isEmpty()) {
                                                Text(tr(S.settings_diag_no_events), color = p.textMuted, fontSize = 11.sp)
                                            } else {
                                                recentDiagnosticEvents.take(10).forEach { line ->
                                                    Text(
                                                        text = line,
                                                        color = p.textSub,
                                                        fontSize = 10.5.sp,
                                                        fontFamily = FontFamily.Monospace,
                                                        maxLines = 2,
                                                        overflow = TextOverflow.Ellipsis
                                                    )
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    SettingsPage.Root -> Unit
                }
            }
        }
    }

    EffectBox(
        scene = EffectScene.FullWindow,
        modifier = modifier
            .fillMaxSize()
            .background(p.bg),
        renderBackground = !compactIme
    ) {
    if (isWide) {
        Row(
            modifier = Modifier.fillMaxSize()
        ) {
            renderRootPane(
                activeDetailPage,
                Modifier
                    .weight(0.38f)
                    .fillMaxHeight()
            )
            Box(
                modifier = Modifier
                    .width(1.dp)
                    .fillMaxHeight()
                    .background(p.border)
            )
            AnimatedContent(
                targetState = activeDetailPage,
                modifier = Modifier
                    .weight(0.62f)
                    .fillMaxHeight(),
                transitionSpec = {
                    fadeIn(tween(140, easing = FastOutSlowInEasing)) togetherWith
                        fadeOut(tween(100, easing = FastOutLinearInEasing))
                },
                label = "settingsWideDetailTransition"
            ) { page ->
                renderDetailPane(page, returnFromPage == page && onNavigateBackToCaller != null, Modifier.fillMaxSize())
            }
        }
    } else {
        AnimatedContent(
            targetState = currentPage,
            modifier = Modifier.fillMaxSize(),
            transitionSpec = {
                val enteringSubPage = initialState == SettingsPage.Root && targetState != SettingsPage.Root
                val returningToRoot = initialState != SettingsPage.Root && targetState == SettingsPage.Root
                when {
                    enteringSubPage -> {
                        (slideInHorizontally(
                            initialOffsetX = { it / 5 },
                            animationSpec = tween(180, easing = FastOutSlowInEasing)
                        ) + fadeIn(tween(150, easing = FastOutSlowInEasing))) togetherWith
                            (slideOutHorizontally(
                                targetOffsetX = { -it / 12 },
                                animationSpec = tween(180, easing = FastOutSlowInEasing)
                            ) + fadeOut(tween(130, easing = FastOutLinearInEasing)))
                    }
                    returningToRoot -> {
                        (slideInHorizontally(
                            initialOffsetX = { -it / 12 },
                            animationSpec = tween(180, easing = FastOutSlowInEasing)
                        ) + fadeIn(tween(150, easing = FastOutSlowInEasing))) togetherWith
                            (slideOutHorizontally(
                                targetOffsetX = { it / 5 },
                                animationSpec = tween(180, easing = FastOutSlowInEasing)
                            ) + fadeOut(tween(130, easing = FastOutLinearInEasing)))
                    }
                    else -> {
                        fadeIn(tween(150, easing = FastOutSlowInEasing)) togetherWith
                            fadeOut(tween(120, easing = FastOutLinearInEasing))
                    }
                }
            },
            label = "settingsPageTransition"
        ) { page ->
            if (page == SettingsPage.Root) {
                renderRootPane(null, Modifier.fillMaxSize())
            } else {
                renderDetailPane(page, true, Modifier.fillMaxSize())
            }
        }
    }
    }

    activePicker?.let { picker ->
        val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
        ModalBottomSheet(
            onDismissRequest = {
                activePicker = null
            },
            sheetState = sheetState,
            windowInsets = WindowInsets.statusBars,
            dragHandle = if (hasCompactImeViewport()) null else { { BottomSheetDefaults.DragHandle() } },
            containerColor = p.surface,
            contentColor = p.text
        ) {
            val baseColMod = Modifier
                .fillMaxWidth()
                .cohavoraSemanticsRoot()
                .windowInsetsPadding(WindowInsets.navigationBars.union(WindowInsets.ime))
                .let { mod ->
                    if (picker == SettingsPickerSheet.AiModel || picker == SettingsPickerSheet.AiSpeechModel) {
                        mod
                    } else {
                        mod.verticalScroll(rememberScrollState())
                    }
                }
                .padding(horizontal = 18.dp)
                .padding(bottom = 18.dp)

            Column(
                modifier = baseColMod,
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                val sheetProfiles = settings.effectiveAiProfiles()
                val sheetActiveProfile = settings.activeAiProfile()
                val sheetSpeechProfiles = settings.effectiveAiSpeechProfiles()
                val sheetActiveSpeechProfile = settings.activeAiSpeechProfile()
                when (picker) {
                    SettingsPickerSheet.VisualEffect -> {
                        Text(tr(S.settings_fx_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        VisualEffectMode.entries.forEach { mode ->
                            val chosen = settings.visualEffectMode == mode
                            PickerOptionCard(
                                title = effectLabel(mode), subtitle = effectSubtitle(mode), selected = chosen,
                                modifier = Modifier.testTag("settings_fx_" + mode.key).semantics { selected = chosen },
                                onClick = {
                                    if (mode == VisualEffectMode.Custom && !CustomThemeHost.hasCustomThemeLoaded) {
                                        activePicker = null
                                        customThemeErrorMessage = AppStrings.get(S.settings_fx_custom_sub_empty)
                                    } else {
                                        CustomThemeHost.invalidatePendingRequests()
                                        customThemeBusy = false
                                        onSelectVisualEffect(mode)
                                        activePicker = null
                                    }
                                }
                            )
                        }
                    }
                    SettingsPickerSheet.Language -> {
                        Text(tr(S.settings_picker_language_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        val activeLanguage = AppLanguage.coerceSupported(settings.appLanguage)
                        AppLanguage.availableEntries().forEach { lang ->
                            val selected = activeLanguage == lang
                            val tag = CohavoraTestTags.settingsLanguageTag(lang.id)
                            val title = lang.displayName
                            val subtitle = when (lang) {
                                AppLanguage.System -> systemSubtitle
                                AppLanguage.Chinese -> tr(S.settings_language_zh_sub)
                                AppLanguage.English -> tr(S.settings_language_en_sub)
                                else -> tr(S.settings_language_always_use, lang.nativeEndonym)
                            }
                            PickerOptionCard(
                                title = title,
                                subtitle = subtitle,
                                selected = selected,
                                modifier = Modifier
                                    .testTag(tag)
                                    .semantics { this.selected = selected },
                                onClick = {
                                    onSelectLanguage(lang)
                                    activePicker = null
                                }
                            )
                        }
                    }

                    SettingsPickerSheet.Codec -> {
                        Text(tr(S.settings_picker_codec_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        VideoCodecPreference.entries.forEach { pref ->
                            val selected = settings.codecPreference == pref
                            val desc = when (pref) {
                                VideoCodecPreference.H264Hardware -> tr(S.settings_codec_h264_desc)
                                VideoCodecPreference.HevcPowerSave -> tr(S.settings_codec_hevc_desc)
                                VideoCodecPreference.Av1Fallback -> tr(S.settings_codec_av1_desc)
                            }
                            PickerOptionCard(
                                title = videoCodecLabel(pref),
                                subtitle = desc,
                                selected = selected,
                                onClick = {
                                    onSelectCodec(pref)
                                    activePicker = null
                                }
                            )
                        }
                    }

                    SettingsPickerSheet.AiProfile -> {
                        Text(tr(S.settings_picker_ai_profile_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        sheetProfiles.forEach { profile ->
                            val selected = profile.id == sheetActiveProfile.id
                            val subtitle = "${profile.protocol.label} · ${
                                profile.model.trim().ifBlank { tr(S.settings_ai_profile_model_unset) }
                            }"
                            AiProfilePickerRowCard(
                                title = profile.displayName,
                                subtitle = subtitle,
                                selected = selected,
                                canDelete = sheetProfiles.size > 1,
                                onSelect = {
                                    commitPendingChatApiKey()
                                    onSelectAiProfile(profile.id)
                                    activePicker = null
                                },
                                onDelete = {
                                    pendingDeleteChatProfileId = profile.id
                                },
                            )
                        }
                        if (sheetProfiles.size < AiAgentProfile.MAX_PROFILES) {
                            CohavoraCard(
                                modifier = Modifier.fillMaxWidth(),
                                containerColor = p.accentSoft,
                                borderColor = p.accent,
                                cornerRadius = 14.dp,
                                onClick = {
                                    activePicker = null
                                    showCreateChatProfileDialog = true
                                },
                                contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp),
                            ) {
                                Text(
                                    text = tr(S.settings_ai_profile_add_btn),
                                    color = p.accent,
                                    fontWeight = FontWeight.Bold,
                                    fontSize = 13.5.sp,
                                )
                            }
                        }
                    }

                    SettingsPickerSheet.AiSpeechProfile -> {
                        Text(tr(S.settings_picker_ai_speech_profile_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        sheetSpeechProfiles.forEach { profile ->
                            val selected = profile.id == sheetActiveSpeechProfile.id
                            val subtitle = profile.model.trim().ifBlank { tr(S.settings_ai_profile_model_unset) }
                            AiProfilePickerRowCard(
                                title = profile.displayName,
                                subtitle = subtitle,
                                selected = selected,
                                canDelete = sheetSpeechProfiles.size > 1,
                                onSelect = {
                                    commitPendingSpeechApiKey()
                                    onSelectAiSpeechProfile(profile.id)
                                    activePicker = null
                                },
                                onDelete = {
                                    pendingDeleteSpeechProfileId = profile.id
                                },
                            )
                        }
                        if (sheetSpeechProfiles.size < AiSpeechProfile.MAX_SPEECH_PROFILES) {
                            CohavoraCard(
                                modifier = Modifier.fillMaxWidth(),
                                containerColor = p.accentSoft,
                                borderColor = p.accent,
                                cornerRadius = 14.dp,
                                onClick = {
                                    activePicker = null
                                    showCreateSpeechProfileDialog = true
                                },
                                contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp),
                            ) {
                                Text(
                                    text = tr(S.settings_ai_profile_add_btn),
                                    color = p.accent,
                                    fontWeight = FontWeight.Bold,
                                    fontSize = 13.5.sp,
                                )
                            }
                        }
                    }

                    SettingsPickerSheet.AiTranslationProfile -> {
                        Text(tr(S.settings_picker_ai_translation_profile_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        val selectedId = settings.aiTranslationProfileId.trim()
                        val mode = settings.aiTranslationWorkingMode
                        val derivedPreferAgent = mode == AiTranslationWorkingMode.RoomAgentIfAvailable
                        PickerOptionCard(
                            title = tr(S.settings_ai_translation_profile_follow),
                            subtitle = "${sheetActiveProfile.displayName} · ${sheetActiveProfile.model.trim().ifBlank { tr(S.settings_ai_profile_model_unset) }}",
                            selected = selectedId.isEmpty(),
                            onClick = {
                                onSetAiTranslationConfig(
                                    settings.aiTranslationTargetLanguage,
                                    mode,
                                    derivedPreferAgent,
                                    settings.aiTranslationIncludeLocalMic,
                                    "",
                                    settings.aiTranslationModelOverride,
                                    settings.aiTranslationSystemPrompt,
                                )
                                activePicker = null
                            },
                        )
                        sheetProfiles.forEach { profile ->
                            PickerOptionCard(
                                title = profile.displayName,
                                subtitle = "${profile.protocol.label} · ${profile.model.trim().ifBlank { tr(S.settings_ai_profile_model_unset) }}",
                                selected = selectedId == profile.id,
                                onClick = {
                                    onSetAiTranslationConfig(
                                        settings.aiTranslationTargetLanguage,
                                        mode,
                                        derivedPreferAgent,
                                        settings.aiTranslationIncludeLocalMic,
                                        profile.id,
                                        settings.aiTranslationModelOverride,
                                        settings.aiTranslationSystemPrompt,
                                    )
                                    activePicker = null
                                },
                            )
                        }
                    }

                    SettingsPickerSheet.AiProviderPreset -> {
                        val matched = AiProviderPresets.matchChatProviderPreset(
                            endpoint = sheetActiveProfile.endpoint,
                            protocol = sheetActiveProfile.protocol,
                        )
                        Text(tr(S.settings_picker_ai_provider_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        AiProviderPresets.CHAT_PROVIDER_PRESETS.forEach { preset ->
                            PickerOptionCard(
                                title = preset.title,
                                subtitle = preset.subtitle,
                                selected = matched?.id == preset.id,
                                onClick = {
                                    chatModelEditRevision++
                                    onUpdateActiveAiProfile {
                                        it.copy(
                                            protocol = preset.protocol,
                                            endpoint = preset.endpoint,
                                            model = preset.defaultModel,
                                        )
                                    }
                                    activePicker = null
                                }
                            )
                        }
                    }

                    SettingsPickerSheet.AiVoicePreset -> {
                        val matched = AiProviderPresets.matchVoiceProviderPreset(
                            endpoint = sheetActiveSpeechProfile.endpoint,
                            model = sheetActiveSpeechProfile.model,
                        )
                        Text(tr(S.settings_picker_ai_voice_preset_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        AiProviderPresets.VOICE_PROVIDER_PRESETS.forEach { preset ->
                            val isReuse = preset.id == "reuse_chat"
                            PickerOptionCard(
                                title = preset.title,
                                subtitle = preset.subtitle,
                                selected = if (isReuse) {
                                    settings.aiSpeechSourceMode == AiSpeechSourceMode.FollowChat
                                } else {
                                    settings.aiSpeechSourceMode == AiSpeechSourceMode.CustomProfile && matched?.id == preset.id
                                },
                                onClick = {
                                    commitAllPendingAiApiKeys()
                                    if (isReuse) {
                                        onSetAiSpeechSourceMode(AiSpeechSourceMode.FollowChat)
                                    } else {
                                        onSetAiSpeechSourceMode(AiSpeechSourceMode.CustomProfile)
                                        onSaveAiSpeechProfile(
                                            sheetActiveSpeechProfile.copy(
                                                endpoint = preset.endpoint,
                                                model = preset.defaultModel,
                                            )
                                        )
                                    }
                                    activePicker = null
                                }
                            )
                        }
                    }

                    SettingsPickerSheet.AiReasoning -> {
                        Text(tr(S.settings_picker_ai_reasoning_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        AiReasoningEffort.entries.forEach { effort ->
                            PickerOptionCard(
                                title = effort.label,
                                subtitle = tr(aiReasoningDescRef(effort)),
                                selected = sheetActiveProfile.reasoningEffort == effort,
                                onClick = {
                                    onUpdateActiveAiProfile { it.copy(reasoningEffort = effort) }
                                    activePicker = null
                                }
                            )
                        }
                    }

                    SettingsPickerSheet.AiProtocol -> {
                        Text(tr(S.settings_picker_ai_protocol_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        AiProtocolDialect.entries.forEach { dialect ->
                            val selected = sheetActiveProfile.protocol == dialect
                            PickerOptionCard(
                                title = dialect.label,
                                subtitle = tr(aiProtocolHintRef(dialect)),
                                selected = selected,
                                onClick = {
                                    onUpdateActiveAiProfile { it.copy(protocol = dialect) }
                                    activePicker = null
                                }
                            )
                        }
                    }

                    SettingsPickerSheet.AudioRoute -> {
                        Text(tr(S.settings_picker_audio_route_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        AudioRoute.entries.forEach { route ->
                            val selected = settings.audioRoute == route
                            val desc = when (route) {
                                AudioRoute.Speaker -> tr(S.settings_audio_route_speaker_desc)
                                AudioRoute.BluetoothSco -> tr(S.settings_audio_route_bt_desc)
                                AudioRoute.Earpiece -> tr(S.settings_audio_route_earpiece_desc)
                                AudioRoute.SystemDefault -> tr(S.settings_audio_route_system_desc)
                            }
                            PickerOptionCard(
                                title = audioRouteLabel(route),
                                subtitle = desc,
                                selected = selected,
                                onClick = {
                                    onSelectAudioRoute(route)
                                    activePicker = null
                                }
                            )
                        }
                    }

                    SettingsPickerSheet.ProfileEdit -> {
                        Text(tr(S.settings_profile_edit_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        OutlinedTextField(
                            value = profileNick,
                            onValueChange = { profileNick = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.settings_profile_nickname_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        OutlinedTextField(
                            value = profileSig,
                            onValueChange = { profileSig = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.settings_profile_signature_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        OutlinedTextField(
                            value = profileEmail,
                            onValueChange = { profileEmail = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.settings_profile_email_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        OutlinedTextField(
                            value = profilePhone,
                            onValueChange = { profilePhone = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.settings_profile_phone_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        CohavoraPrimaryButton(
                            text = tr(S.settings_profile_save_btn),
                            icon = Icons.Rounded.Check,
                            onClick = {
                                if (profileNick.trim().isEmpty()) {
                                    profileToast = AppStrings.get(S.settings_profile_nickname_empty)
                                } else {
                                    activePicker = null
                                    onUpdateProfile(profileNick, profileSig, profileEmail, profilePhone)
                                    profileToast = AppStrings.get(S.settings_profile_submitted)
                                }
                            },
                            modifier = Modifier.fillMaxWidth()
                        )
                        if (canChangePassword) {
                            CohavoraOutlineButton(
                                text = tr(S.settings_password_change_btn),
                                icon = Icons.Rounded.Lock,
                                onClick = openPasswordSheet,
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .testTag(CohavoraTestTags.SETTINGS_CHANGE_PASSWORD_BTN)
                            )
                        }
                    }

                    SettingsPickerSheet.PasswordChange -> {
                        Column(
                            modifier = Modifier
                                .fillMaxWidth()
                                .testTag(CohavoraTestTags.SETTINGS_PASSWORD_SHEET),
                            verticalArrangement = Arrangement.spacedBy(10.dp)
                        ) {
                            Text(tr(S.settings_password_sheet_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                            Text(tr(S.settings_password_sheet_desc), color = p.textSub, fontSize = 12.sp)
                            OutlinedTextField(
                                value = pwdCurrent,
                                onValueChange = {
                                    pwdCurrent = it.take(16)
                                    pwdError = null
                                },
                                modifier = Modifier.fillMaxWidth(),
                                label = { Text(tr(S.settings_password_current_label)) },
                                singleLine = true,
                                enabled = !pwdBusy,
                                visualTransformation = PasswordVisualTransformation(),
                                keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password),
                                shape = RoundedCornerShape(14.dp)
                            )
                            OutlinedTextField(
                                value = pwdNew,
                                onValueChange = {
                                    pwdNew = it.take(16)
                                    pwdError = null
                                },
                                modifier = Modifier.fillMaxWidth(),
                                label = { Text(tr(S.settings_password_new_label)) },
                                singleLine = true,
                                enabled = !pwdBusy,
                                visualTransformation = PasswordVisualTransformation(),
                                keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password),
                                shape = RoundedCornerShape(14.dp)
                            )
                            OutlinedTextField(
                                value = pwdConfirm,
                                onValueChange = {
                                    pwdConfirm = it.take(16)
                                    pwdError = null
                                },
                                modifier = Modifier.fillMaxWidth(),
                                label = { Text(tr(S.settings_password_confirm_label)) },
                                singleLine = true,
                                enabled = !pwdBusy,
                                visualTransformation = PasswordVisualTransformation(),
                                keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password),
                                shape = RoundedCornerShape(14.dp)
                            )
                            pwdError?.let { msg ->
                                Text(msg, color = p.danger, fontSize = 12.sp)
                            }
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.spacedBy(8.dp)
                            ) {
                                CohavoraOutlineButton(
                                    text = tr(S.settings_cancel),
                                    onClick = { activePicker = null },
                                    modifier = Modifier.weight(1f)
                                )
                                CohavoraPrimaryButton(
                                    text = tr(if (pwdBusy) S.settings_password_updating else S.settings_password_submit_btn),
                                    enabled = !pwdBusy,
                                    onClick = {
                                        val code = ProtocolNative.validatePasswordUpdate(pwdCurrent, pwdNew, pwdConfirm)
                                        if (code != ProtocolNative.PASSWORD_UPDATE_OK) {
                                            pwdError = AppStrings.get(
                                                when (code) {
                                                    ProtocolNative.PASSWORD_UPDATE_CURRENT_REQUIRED -> S.settings_password_err_current_required
                                                    ProtocolNative.PASSWORD_UPDATE_NEW_LENGTH -> S.settings_password_err_length
                                                    ProtocolNative.PASSWORD_UPDATE_CONFIRM_MISMATCH -> S.settings_password_err_mismatch
                                                    else -> S.settings_password_err_same_as_current
                                                }
                                            )
                                            return@CohavoraPrimaryButton
                                        }
                                        val curSnapshot = pwdCurrent
                                        val newSnapshot = pwdNew
                                        pwdBusy = true
                                        pwdError = null
                                        onChangePassword(curSnapshot, newSnapshot) { ok, err ->
                                            pwdBusy = false
                                            if (ok) {
                                                profileToast = AppStrings.get(S.settings_password_updated_toast)
                                                activePicker = null
                                            } else {
                                                pwdCurrent = ""
                                                pwdNew = ""
                                                pwdConfirm = ""
                                                pwdError = err ?: AppStrings.get(S.settings_password_err_failed)
                                            }
                                        }
                                    },
                                    modifier = Modifier.weight(1f)
                                )
                            }
                        }
                    }

                    SettingsPickerSheet.AiModel -> {
                        AiModelPickerSheetContent(
                            selectedModel = sheetActiveProfile.model,
                            fetchedModels = fetchedModels,
                            fetchedCapabilities = fetchedCapabilities,
                            filteredNonChatCount = filteredNonChatCount,
                            modelFilterQuery = modelFilterQuery,
                            onFilterChange = { modelFilterQuery = it },
                            onSelectModel = { modelId ->
                                editChatModel(modelId)
                                activePicker = null
                            },
                            onClose = { activePicker = null },
                        )
                    }

                    SettingsPickerSheet.AiSpeechModel -> {
                        val sheetSpeechEndpoint = if (settings.aiSpeechSourceMode == AiSpeechSourceMode.FollowChat) {
                            sheetActiveProfile.endpoint
                        } else {
                            sheetActiveSpeechProfile.endpoint
                        }
                        val inferredDefaultModel = remember(sheetSpeechEndpoint) {
                            inferDefaultSpeechModelForEndpoint(sheetSpeechEndpoint)
                        }
                        AiSpeechModelPickerSheetContent(
                            selectedModel = sheetActiveSpeechProfile.model,
                            effectiveSpeechEndpoint = sheetSpeechEndpoint,
                            inferredDefaultModel = inferredDefaultModel,
                            fetchingSpeechModels = fetchingSpeechModels,
                            fetchedSpeechModels = fetchedSpeechModels,
                            hasFetchedSpeechModels = hasFetchedSpeechModels,
                            speechModelFetchError = speechModelFetchError,
                            filterQuery = speechModelFilterQuery,
                            onFilterChange = { speechModelFilterQuery = it },
                            onRefreshModels = { runFetchSpeechModels(true) },
                            onSelectModel = { chosenModel ->
                                onSaveAiSpeechProfile(sheetActiveSpeechProfile.copy(model = chosenModel))
                                activePicker = null
                            },
                            onClose = { activePicker = null },
                        )
                    }
                }
            }
        }
    }

    if (showCreateChatProfileDialog) {
        AiCreateProfileDialog(
            title = tr(S.settings_ai_profile_new_title),
            onConfirm = { name ->
                commitPendingChatApiKey()
                onCreateAiProfile(name)
                showCreateChatProfileDialog = false
            },
            onDismiss = { showCreateChatProfileDialog = false },
        )
    }

    pendingDeleteChatProfileId?.let { targetId ->
        val target = aiProfiles.firstOrNull { it.id == targetId }
        if (target == null || aiProfiles.size <= 1) {
            pendingDeleteChatProfileId = null
        } else {
            AiConfirmActionDialog(
                title = tr(S.settings_ai_profile_delete_confirm_title),
                body = tr(S.settings_ai_profile_delete_confirm_body, target.displayName),
                onConfirm = {
                    if (target.id == activeProfile.id) {
                        draftAiApiKey = ""
                    }
                    onDeleteAiProfile(target.id)
                    pendingDeleteChatProfileId = null
                },
                onDismiss = { pendingDeleteChatProfileId = null },
            )
        }
    }

    if (showCreateSpeechProfileDialog) {
        AiCreateProfileDialog(
            title = tr(S.settings_ai_speech_profile_new_title),
            onConfirm = { name ->
                commitPendingSpeechApiKey()
                onCreateAiSpeechProfile(name)
                showCreateSpeechProfileDialog = false
            },
            onDismiss = { showCreateSpeechProfileDialog = false },
        )
    }

    pendingDeleteSpeechProfileId?.let { targetId ->
        val target = aiSpeechProfiles.firstOrNull { it.id == targetId }
        if (target == null || aiSpeechProfiles.size <= 1) {
            pendingDeleteSpeechProfileId = null
        } else {
            AiConfirmActionDialog(
                title = tr(S.settings_ai_profile_delete_confirm_title),
                body = tr(S.settings_ai_profile_delete_confirm_body, target.displayName),
                onConfirm = {
                    if (target.id == activeSpeechProfile.id) {
                        draftSpeechApiKey = ""
                    }
                    onDeleteAiSpeechProfile(target.id)
                    pendingDeleteSpeechProfileId = null
                },
                onDismiss = { pendingDeleteSpeechProfileId = null },
            )
        }
    }

    if (showClearHistoryDialog) {
        AiConfirmActionDialog(
            title = tr(S.settings_ai_clear_history_confirm_title),
            body = tr(S.settings_ai_clear_history_confirm_body),
            onConfirm = {
                historyClearedFeedback = onClearSavedAiHistory()
                showClearHistoryDialog = false
            },
            onDismiss = { showClearHistoryDialog = false },
        )
    }

    activeAiInfoDialog?.let { (titleRef, bodyRef) ->
        AiInfoDialog(
            title = tr(titleRef),
            body = tr(bodyRef),
            onDismiss = { activeAiInfoDialog = null },
        )
    }

    if (showLogoutChoiceDialog) {
        AlertDialog(
            onDismissRequest = { showLogoutChoiceDialog = false },
            containerColor = p.surface,
            title = {
                Text(
                    text = tr(S.settings_logout_sheet_title),
                    color = p.text,
                    fontWeight = FontWeight.Bold,
                    fontSize = 17.sp
                )
            },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    Text(
                        text = tr(S.settings_logout_sheet_desc),
                        color = p.textSub,
                        fontSize = 13.sp
                    )
                    CohavoraPrimaryButton(
                        text = tr(S.settings_logout_keep_biometric_btn),
                        icon = Icons.Rounded.Fingerprint,
                        onClick = {
                            showLogoutChoiceDialog = false
                            onLogoutChoice(true)
                        },
                        modifier = Modifier
                            .fillMaxWidth()
                            .testTag("cohavora_logout_keep_biometric_btn")
                    )
                    CohavoraOutlineButton(
                        text = tr(S.settings_logout_wipe_btn),
                        onClick = {
                            showLogoutChoiceDialog = false
                            onLogoutChoice(false)
                        },
                        modifier = Modifier
                            .fillMaxWidth()
                            .testTag("cohavora_logout_wipe_btn")
                    )
                }
            },
            confirmButton = {},
            dismissButton = {
                TextButton(onClick = { showLogoutChoiceDialog = false }) {
                    Text(tr(S.settings_cancel), color = p.textSub)
                }
            }
        )
    }

    if (customThemeShareDialogVisible) {
        AlertDialog(
            onDismissRequest = {
                customThemeShareDialogVisible = false
            },
            containerColor = p.surface,
            title = {
                Text(
                    text = tr(S.settings_fx_code_dialog_title),
                    color = p.text,
                    fontWeight = FontWeight.Bold,
                    fontSize = 17.sp
                )
            },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    Text(
                        text = tr(S.settings_fx_code_dialog_desc),
                        color = p.textSub,
                        fontSize = 13.sp
                    )
                    OutlinedTextField(
                        value = customThemeShareDraft,
                        onValueChange = {
                            customThemeShareDraft = it.take(16384)
                            if (customThemeErrorMessage != null) customThemeErrorMessage = null
                        },
                        modifier = Modifier
                            .fillMaxWidth()
                            .testTag("settings_fx_share_code_input"),
                        placeholder = { Text(tr(S.settings_fx_code_placeholder)) },
                        maxLines = 4,
                        shape = RoundedCornerShape(14.dp)
                    )
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.End
                    ) {
                        TextButton(
                            onClick = {
                                val clipboard = context.getSystemService(Context.CLIPBOARD_SERVICE) as? ClipboardManager
                                val pasted = clipboard?.primaryClip?.takeIf { it.itemCount > 0 }
                                    ?.getItemAt(0)?.coerceToText(context)?.toString()?.trim().orEmpty()
                                if (pasted.isBlank()) {
                                    customThemeErrorMessage = AppStrings.get(S.settings_fx_paste_empty)
                                } else {
                                    customThemeShareDraft = pasted.take(16384)
                                    customThemeErrorMessage = null
                                }
                            },
                            modifier = Modifier.testTag("settings_fx_paste_code_btn")
                        ) {
                            Text(tr(S.settings_fx_paste), color = p.accent, fontWeight = FontWeight.SemiBold)
                        }
                    }
                    customThemeErrorMessage?.let { errText ->
                        Text(
                            text = errText,
                            color = p.danger,
                            fontSize = 12.sp
                        )
                    }
                }
            },
            confirmButton = {
                TextButton(
                    enabled = !customThemeBusy && customThemeShareDraft.isNotBlank(),
                    onClick = {
                        if (customThemeBusy) return@TextButton
                        val draft = customThemeShareDraft
                        val reqSeq = CustomThemeHost.beginRequest()
                        customThemeBusy = true
                        customThemeErrorMessage = null
                        customThemeScope.launch {
                            try {
                                val res = withContext(Dispatchers.IO) {
                                    CustomThemeHost.applyShareCode(context, draft, reqSeq)
                                }
                                if (reqSeq != CustomThemeHost.currentRequestSeq() || res.errorCode == "STALE_REQUEST") {
                                    return@launch
                                }
                                if (res.ok) {
                                    customThemeShareDialogVisible = false
                                    onSelectVisualEffect(VisualEffectMode.Custom)
                                } else {
                                    val reason = res.errorMessage.ifBlank { res.errorCode }
                                    customThemeErrorMessage = AppStrings.get(S.settings_fx_invalid_prefix, reason)
                                }
                            } catch (_: Throwable) {
                                if (reqSeq == CustomThemeHost.currentRequestSeq()) {
                                    customThemeErrorMessage = AppStrings.get(S.settings_fx_read_failed)
                                }
                            } finally {
                                if (reqSeq == CustomThemeHost.currentRequestSeq()) {
                                    customThemeBusy = false
                                }
                            }
                        }
                    },
                    modifier = Modifier.testTag("settings_fx_apply_code_btn")
                ) {
                    Text(tr(S.settings_fx_apply), color = p.accent, fontWeight = FontWeight.Bold)
                }
            },
            dismissButton = {
                TextButton(onClick = { customThemeShareDialogVisible = false }) {
                    Text(tr(S.settings_fx_cancel), color = p.textSub)
                }
            }
        )
    }
}

private fun scrollKeyForEntry(entryId: String): String = when (entryId) {
    "appearance_mode" -> "appearance_mode"
    "panel_opacity" -> "visual_effect"
    "app_language" -> "app_language"
    "auto_mic", "auto_cam", "network_hud", "keep_screen_on" -> "general_join_prefs"
    "audio_route" -> "audio_route"
    "mic_test" -> "mic_test"
    "speaker_test" -> "speaker_test"
    "camera_preview", "camera_lens", "cam_mirror" -> "camera_card"
    "video_codec" -> "video_codec"
    "share_privacy_shield", "share_system_audio", "share_call_protection", "share_dnd_protection", "share_status_bar_mask" -> "share_privacy_card"
    "share_floating_bar", "share_pre_sheet" -> "share_overlay_card"
    "e2ee_default", "e2ee_key", "e2ee_status" -> "e2ee_config_card"
    "biometric_login" -> "account_biometric_card"
    "password_change" -> "account_password_card"
    "ai_profiles" -> "ai_profiles_card"
    "ai_endpoint", "ai_api_key", "ai_model", "ai_key_storage", "ai_reasoning_effort" -> "ai_connection_card"
    "ai_advanced_runtime", "ai_custom_headers", "ai_timeouts", "ai_context_history", "ai_clear_history" -> "ai_advanced_card"
    "ai_allow_actions", "ai_allow_directory" -> "ai_permissions_card"
    "ai_voice_input" -> "ai_voice_input_card"
    "ai_speech_source" -> "ai_speech_source_card"
    "ai_vad_segmentation", "ai_speech_language", "ai_speech_advanced" -> "ai_speech_advanced_card"
    "ai_chat_mode" -> "ai_chat_mode_card"
    "copilot_captions", "copilot_translate", "copilot_minutes" -> "copilot_card"
    "ai_translation_config", "ai_translation_mode" -> "ai_translation_card"
    "ai_translation_override" -> "ai_translation_override_card"
    "app_update" -> "app_update"
    "kernel_diag" -> "kernel_diag"
    "export_diag" -> "export_diag"
    else -> entryId
}

private fun subPageScrollKeys(
    page: SettingsPage,
    avSubTab: AvSubTab,
    shareSecuritySubTab: ShareSecuritySubTab,
    aiSubTab: AiSubTab,
    aboutSubTab: AboutSubTab
): List<String> = when (page) {
    SettingsPage.Root -> emptyList()
    SettingsPage.General -> listOf("workspace_mode", "appearance_mode", "visual_effect", "app_language", "general_join_prefs")
    SettingsPage.AudioVideo -> when (avSubTab) {
        AvSubTab.Audio -> listOf("audio_route", "mic_test", "speaker_test", "audio_denoise")
        AvSubTab.Video -> listOf("camera_card", "camera_video_preset", "video_codec", "media_diagnostics", "plugin_packs")
    }
    SettingsPage.ShareSecurity -> when (shareSecuritySubTab) {
        ShareSecuritySubTab.Share -> listOf("share_privacy_card", "share_overlay_card")
        ShareSecuritySubTab.E2ee -> listOf("e2ee_config_card", "account_biometric_card", "account_password_card")
    }
    SettingsPage.AiAssistant -> when (aiSubTab) {
        AiSubTab.Config -> listOf(
            "ai_readiness_card",
            "ai_profiles_card",
            "ai_connection_card",
            "ai_advanced_card",
            "ai_permissions_card",
        )
        AiSubTab.Speech -> listOf(
            "ai_voice_input_card",
            "ai_speech_source_card",
            "ai_speech_advanced_card",
        )
        AiSubTab.Copilot -> listOf(
            "ai_chat_mode_card",
            "copilot_card",
            "ai_translation_card",
            "ai_translation_override_card",
        )
    }
    SettingsPage.About -> when (aboutSubTab) {
        AboutSubTab.Update -> listOf("app_update")
        AboutSubTab.Diagnostics -> listOf("kernel_diag", "export_diag")
    }
}

private fun shortCodecSummary(pref: VideoCodecPreference): String = when (pref) {
    VideoCodecPreference.H264Hardware -> "H.264"
    VideoCodecPreference.HevcPowerSave -> "HEVC"
    VideoCodecPreference.Av1Fallback -> "AV1"
}

@Composable
private fun rememberSettingsMediaEffectsStrings(): MediaEffectsSettingsStrings = MediaEffectsSettingsStrings(
    sectionDenoiseTitle = tr(S.settings_media_effects_denoise_title),
    denoiseSubtitle = tr(S.settings_media_effects_denoise_sub),
    modeOff = tr(S.settings_media_effects_mode_off),
    modeRnnoise = tr(S.settings_media_effects_mode_rnnoise),
    modeGtcrn = tr(S.settings_media_effects_mode_gtcrn),
    modePlugin = tr(S.settings_media_effects_mode_plugin),
    directiveKeepAec = tr(S.settings_media_effects_directive_keep_aec),
    directiveDisableOsNs = tr(S.settings_media_effects_directive_disable_os_ns),
    directiveKeepOsNs = tr(S.settings_media_effects_directive_keep_os_ns),
    directiveKeepAgc = tr(S.settings_media_effects_directive_keep_agc),
    backendLabel = tr(S.settings_media_effects_backend_label),
    backendDisabled = tr(S.settings_media_effects_backend_disabled),
    backendWebRtcHigh = tr(S.settings_media_effects_backend_webrtc_high),
    backendWebRtcFallback = tr(S.settings_media_effects_backend_webrtc_fallback),
    backendAiPlugin = tr(S.settings_media_effects_backend_ai_plugin),
    sectionPluginsTitle = tr(S.settings_media_effects_plugins_title),
    importChvpackBtn = tr(S.settings_media_effects_import_chvpack),
    refreshCatalogBtn = tr(S.settings_media_effects_refresh_catalog),
    e2eeRequiredBadge = tr(S.settings_media_effects_e2ee_required_badge),
    standardModeBadge = tr(S.settings_media_effects_standard_mode_badge),
    emptyPluginsHint = tr(S.settings_media_effects_empty_plugins_hint),
    badgeBuiltin = tr(S.settings_media_effects_badge_builtin),
    badgeSigned = tr(S.settings_media_effects_badge_signed),
    badgeUnsigned = tr(S.settings_media_effects_badge_unsigned),
    badgeE2eeBlocked = tr(S.settings_media_effects_badge_e2ee_blocked),
    badgeAudio = tr(S.settings_media_effects_badge_audio),
    badgeVideo = tr(S.settings_media_effects_badge_video),
    sectionDiagnosticsTitle = tr(S.settings_media_effects_diag_title),
    refreshDiagBtn = tr(S.settings_media_effects_refresh_diag),
    diagNoAudioSource = tr(S.settings_media_effects_diag_no_audio),
    diagFaultedBadge = tr(S.settings_media_effects_diag_faulted),
    diagHealthyBadge = tr(S.settings_media_effects_diag_healthy),
    diagFramesFormat = tr(S.settings_media_effects_diag_frames),
    diagFrameLatencyFormat = tr(S.settings_media_effects_diag_frame_latency),
    diagLockWaitFormat = tr(S.settings_media_effects_diag_lock_wait),
    diagAuxSinkFormat = tr(S.settings_media_effects_diag_aux_sink),
    diagVideoSummaryLabel = tr(S.settings_media_effects_diag_video_label),
    diagVideoAttached = tr(S.settings_media_effects_diag_video_attached),
    diagVideoDetached = tr(S.settings_media_effects_diag_video_detached),
    videoBgOff = tr(S.settings_media_effects_video_bg_off),
    videoBgBlur = tr(S.settings_media_effects_video_bg_blur),
    videoBgImage = tr(S.settings_media_effects_video_bg_image),
    videoBgPlugin = tr(S.settings_media_effects_video_bg_plugin),
    beautyActiveTag = tr(S.settings_media_effects_beauty_active),
    reshapeActiveTag = tr(S.settings_media_effects_reshape_active),
    openVideoEffectsBtn = tr(S.settings_media_effects_open_video_btn),
)

@Composable
private fun <T> SubTabCapsuleRow(
    tabs: List<T>,
    selected: T,
    labelOf: @Composable (T) -> String,
    tagOf: ((T) -> String)? = null,
    onSelect: (T) -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val isSimpleFx = LocalVisualEffectMode.current == VisualEffectMode.Simple
    LazyRow(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp, vertical = 8.dp),
        horizontalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        items(tabs) { tab ->
            val active = tab == selected
            val tag = tagOf?.invoke(tab)
            Surface(
                modifier = Modifier
                    .clip(RoundedCornerShape(999.dp))
                    .let { if (tag != null) it.testTag(tag) else it }
                    .clickable { onSelect(tab) },
                shape = RoundedCornerShape(999.dp),
                color = if (active) p.accent else p.cardAltGlass,
                border = BorderStroke(1.dp, if (active) p.accent else if (isSimpleFx) p.border else p.glassBorder)
            ) {
                Text(
                    text = labelOf(tab),
                    color = if (active) p.onAccent else p.textSub,
                    fontSize = 12.5.sp,
                    fontWeight = FontWeight.SemiBold,
                    modifier = Modifier.padding(horizontal = 14.dp, vertical = 7.dp)
                )
            }
        }
    }
}

@Composable
private fun SettingsDirectoryRow(
    icon: ImageVector,
    title: String,
    summary: String,
    selected: Boolean = false,
    onClick: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .background(if (selected) p.accentSoft else Color.Transparent)
            .clickable(onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 13.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween
    ) {
        Row(
            modifier = Modifier.weight(1f),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(11.dp)
        ) {
            Box(
                modifier = Modifier
                    .size(30.dp)
                    .clip(RoundedCornerShape(9.dp))
                    .background(if (selected) p.accent else p.accentSoft),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = icon,
                    contentDescription = null,
                    tint = if (selected) p.onAccent else p.accent,
                    modifier = Modifier.size(17.dp)
                )
            }
            Text(
                text = title,
                color = if (selected) p.accent else p.text,
                fontWeight = FontWeight.SemiBold,
                fontSize = 14.sp,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
        }
        Spacer(Modifier.width(8.dp))
        Row(
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(4.dp)
        ) {
            Text(
                text = summary,
                color = p.textSub,
                fontSize = 12.sp,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.widthIn(max = 156.dp)
            )
            Icon(
                imageVector = Icons.Rounded.ChevronRight,
                contentDescription = null,
                tint = if (selected) p.accent else p.textMuted,
                modifier = Modifier.size(18.dp)
            )
        }
    }
}

@Composable
private fun HighlightCard(
    highlighted: Boolean,
    modifier: Modifier = Modifier,
    cornerRadius: Dp = 18.dp,
    contentPadding: PaddingValues = PaddingValues(14.dp),
    content: @Composable androidx.compose.foundation.layout.ColumnScope.() -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val borderColor by animateColorAsState(
        targetValue = if (highlighted) p.accent else p.border,
        animationSpec = tween(250),
        label = "highlightCardBorder"
    )
    val bgColor by animateColorAsState(
        targetValue = if (highlighted) p.accentSoft.copy(alpha = 0.35f) else p.cardGlass,
        animationSpec = tween(250),
        label = "highlightCardBg"
    )
    CohavoraCard(
        modifier = modifier,
        containerColor = bgColor,
        borderColor = borderColor,
        cornerRadius = cornerRadius,
        contentPadding = contentPadding,
        content = content
    )
}

@Composable
private fun HighlightContainer(
    highlighted: Boolean,
    cornerRadius: Dp = 14.dp,
    content: @Composable () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val borderColor by animateColorAsState(
        targetValue = if (highlighted) p.accent else Color.Transparent,
        animationSpec = tween(250),
        label = "highlightContainerBorder"
    )
    val bgColor by animateColorAsState(
        targetValue = if (highlighted) p.accentSoft else Color.Transparent,
        animationSpec = tween(250),
        label = "highlightContainerBg"
    )
    val shape = RoundedCornerShape(cornerRadius)
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(bgColor, shape)
            .border(1.5.dp, borderColor, shape)
    ) {
        content()
    }
}

@Composable
private fun HighlightRow(
    highlighted: Boolean,
    cornerRadius: Dp = 0.dp,
    content: @Composable () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val bgColor by animateColorAsState(
        targetValue = if (highlighted) p.accentSoft else Color.Transparent,
        animationSpec = tween(250),
        label = "highlightRowBg"
    )
    val shape = RoundedCornerShape(cornerRadius)
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .background(bgColor, shape)
    ) {
        content()
    }
}

@Composable
private fun DropdownPillButton(text: String, onClick: () -> Unit) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = Modifier
            .clip(RoundedCornerShape(999.dp))
            .background(p.accentSoft)
            .clickable(onClick = onClick)
            .padding(start = 12.dp, end = 8.dp, top = 6.dp, bottom = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(2.dp)
    ) {
        Text(text, color = p.accent, fontSize = 11.5.sp, fontWeight = FontWeight.Bold)
        Icon(Icons.Rounded.ExpandMore, contentDescription = null, tint = p.accent, modifier = Modifier.size(15.dp))
    }
}

@Composable
private fun PickerOptionCard(
    title: String,
    subtitle: String,
    selected: Boolean,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    CohavoraCard(
        modifier = modifier.fillMaxWidth(),
        containerColor = if (selected) p.accentSoft else p.surfaceAlt,
        borderColor = if (selected) p.accent else p.border,
        cornerRadius = 14.dp,
        onClick = onClick,
        contentPadding = PaddingValues(horizontal = 14.dp, vertical = 10.dp)
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .heightIn(min = 28.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = title,
                    color = if (selected) p.accent else p.text,
                    fontWeight = FontWeight.Bold,
                    fontSize = 13.5.sp
                )
                if (subtitle.isNotBlank()) {
                    Spacer(Modifier.height(2.dp))
                    Text(
                        text = subtitle,
                        color = p.textSub,
                        fontSize = 11.5.sp
                    )
                }
            }
            if (selected) {
                Spacer(Modifier.width(10.dp))
                Icon(
                    imageVector = Icons.Rounded.Check,
                    contentDescription = tr(S.settings_selected_cd),
                    tint = p.accent,
                    modifier = Modifier.size(18.dp)
                )
            }
        }
    }
}

@Composable
private fun SectionLabel(text: String) {
    val p = CohavoraThemeTokens.palette
    Text(
        text = text,
        color = p.textSub,
        fontSize = 11.5.sp,
        fontWeight = FontWeight.Bold,
        modifier = Modifier.padding(start = 4.dp, bottom = 6.dp)
    )
}

@Composable
private fun SmallPillButton(text: String, onClick: () -> Unit) {
    SmallPillButton(text = text, active = false, onClick = onClick)
}

@Composable
private fun SmallPillButton(text: String, active: Boolean, onClick: () -> Unit) {
    val p = CohavoraThemeTokens.palette
    Box(
        modifier = Modifier
            .clip(RoundedCornerShape(999.dp))
            .background(if (active) p.accent else p.accentSoft)
            .clickable(onClick = onClick)
            .padding(horizontal = 12.dp, vertical = 6.dp)
    ) {
        Text(
            text = text,
            color = if (active) p.onAccent else p.accent,
            fontSize = 11.5.sp,
            fontWeight = FontWeight.Bold
        )
    }
}

@Composable
private fun AppearanceChoiceCard(
    mode: AppearanceMode,
    primaryDot: Color,
    bgDot: Color,
    selected: Boolean,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val shape = RoundedCornerShape(14.dp)
    Column(
        modifier = modifier
            .clip(shape)
            .background(if (selected) p.accentSoft else p.cardAltGlass)
            .border(1.5.dp, if (selected) p.accent else p.border, shape)
            .clickable(onClick = onClick)
            .padding(vertical = 10.dp, horizontal = 6.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(5.dp)
    ) {
        Row(horizontalArrangement = Arrangement.spacedBy(5.dp)) {
            Box(
                modifier = Modifier
                    .size(13.dp)
                    .clip(CircleShape)
                    .background(primaryDot)
                    .border(1.dp, Color.Gray.copy(alpha = 0.35f), CircleShape)
            )
            Box(
                modifier = Modifier
                    .size(13.dp)
                    .clip(CircleShape)
                    .background(bgDot)
                    .border(1.dp, Color.Gray.copy(alpha = 0.35f), CircleShape)
            )
        }
        Text(
            text = appearanceDisplayName(mode),
            color = if (selected) p.accent else p.text,
            fontSize = 11.5.sp,
            fontWeight = FontWeight.Bold,
            maxLines = 1
        )
    }
}

@Composable
private fun effectLabel(mode: VisualEffectMode): String = when (mode) {
    VisualEffectMode.Simple -> tr(S.settings_fx_simple)
    VisualEffectMode.Nebula -> tr(S.settings_fx_nebula)
    VisualEffectMode.Tide -> tr(S.settings_fx_tide)
    VisualEffectMode.Aurora -> tr(S.settings_fx_aurora)
    VisualEffectMode.Orbit -> tr(S.settings_fx_orbit)
    VisualEffectMode.Bokeh -> tr(S.settings_fx_bokeh)
    VisualEffectMode.Contours -> tr(S.settings_fx_contours)
    VisualEffectMode.Custom -> tr(S.settings_fx_custom)
}

@Composable
private fun effectSubtitle(mode: VisualEffectMode): String = when (mode) {
    VisualEffectMode.Simple -> tr(S.settings_fx_simple_sub)
    VisualEffectMode.Nebula -> tr(S.settings_fx_nebula_sub)
    VisualEffectMode.Tide -> tr(S.settings_fx_tide_sub)
    VisualEffectMode.Aurora -> tr(S.settings_fx_aurora_sub)
    VisualEffectMode.Orbit -> tr(S.settings_fx_orbit_sub)
    VisualEffectMode.Bokeh -> tr(S.settings_fx_bokeh_sub)
    VisualEffectMode.Contours -> tr(S.settings_fx_contours_sub)
    VisualEffectMode.Custom -> tr(S.settings_fx_custom_sub)
}

@Composable
private fun appearanceDisplayName(mode: AppearanceMode): String = when (mode) {
    AppearanceMode.System -> tr(S.settings_appearance_system)
    AppearanceMode.Obsidian -> tr(S.settings_appearance_obsidian)
    AppearanceMode.Teal -> tr(S.settings_appearance_teal)
    AppearanceMode.BusinessLight -> tr(S.settings_appearance_business_light)
}

@Composable
private fun audioRouteLabel(route: AudioRoute): String = when (route) {
    AudioRoute.SystemDefault -> tr(S.settings_audio_route_system)
    AudioRoute.Speaker -> tr(S.settings_audio_route_speaker)
    AudioRoute.BluetoothSco -> tr(S.settings_audio_route_bluetooth)
    AudioRoute.Earpiece -> tr(S.settings_audio_route_earpiece)
}

private fun audioRouteText(route: AudioRoute): String = AppStrings.get(
    when (route) {
        AudioRoute.SystemDefault -> S.settings_audio_route_system
        AudioRoute.Speaker -> S.settings_audio_route_speaker
        AudioRoute.BluetoothSco -> S.settings_audio_route_bluetooth
        AudioRoute.Earpiece -> S.settings_audio_route_earpiece
    }
)

@Composable
private fun videoCodecLabel(pref: VideoCodecPreference): String = when (pref) {
    VideoCodecPreference.H264Hardware -> tr(S.settings_codec_h264)
    VideoCodecPreference.HevcPowerSave -> tr(S.settings_codec_hevc)
    VideoCodecPreference.Av1Fallback -> tr(S.settings_codec_av1)
}
