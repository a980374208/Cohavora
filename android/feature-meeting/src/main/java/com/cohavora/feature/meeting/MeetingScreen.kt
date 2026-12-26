// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.meeting

import android.Manifest
import android.app.Activity
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.content.res.Configuration
import android.graphics.BitmapFactory
import android.os.Build
import android.view.Surface
import android.widget.Toast
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.animateDpAsState
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.snap
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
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
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.pager.HorizontalPager
import androidx.compose.foundation.pager.rememberPagerState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.Chat
import androidx.compose.material.icons.automirrored.rounded.ScreenShare
import androidx.compose.material.icons.automirrored.rounded.Send
import androidx.compose.material.icons.automirrored.rounded.StopScreenShare
import androidx.compose.material.icons.automirrored.rounded.ViewQuilt
import androidx.compose.material.icons.automirrored.rounded.VolumeOff
import androidx.compose.material.icons.automirrored.rounded.VolumeUp
import androidx.compose.material.icons.rounded.AttachFile
import androidx.compose.material.icons.rounded.AutoAwesome
import androidx.compose.material.icons.rounded.AutoFixHigh
import androidx.compose.material.icons.rounded.Brush
import androidx.compose.material.icons.rounded.Cameraswitch
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.ClosedCaption
import androidx.compose.material.icons.rounded.Description
import androidx.compose.material.icons.rounded.Dialpad
import androidx.compose.material.icons.rounded.Edit
import androidx.compose.material.icons.rounded.FiberManualRecord
import androidx.compose.material.icons.rounded.GraphicEq
import androidx.compose.material.icons.rounded.GridView
import androidx.compose.material.icons.rounded.Group
import androidx.compose.material.icons.rounded.HowToVote
import androidx.compose.material.icons.rounded.Image
import androidx.compose.material.icons.rounded.Mic
import androidx.compose.material.icons.rounded.MicOff
import androidx.compose.material.icons.rounded.MoreHoriz
import androidx.compose.material.icons.rounded.OpenWith
import androidx.compose.material.icons.rounded.PanTool
import androidx.compose.material.icons.rounded.PersonRemove
import androidx.compose.material.icons.rounded.PictureInPictureAlt
import androidx.compose.material.icons.rounded.PushPin
import androidx.compose.material.icons.rounded.ScreenRotation
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.Shield
import androidx.compose.material.icons.rounded.ShowChart
import androidx.compose.material.icons.rounded.Tune
import androidx.compose.material.icons.rounded.Undo
import androidx.compose.material.icons.rounded.Videocam
import androidx.compose.material.icons.rounded.VideocamOff
import androidx.compose.material.icons.rounded.Visibility
import androidx.compose.material.icons.rounded.VisibilityOff
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.BottomSheetDefaults
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.layout.boundsInWindow
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.AvatarCircle
import com.cohavora.core.designsystem.BadgeTone
import com.cohavora.core.designsystem.CohavoraCard
import com.cohavora.core.designsystem.CohavoraComboBox
import com.cohavora.core.designsystem.CohavoraOutlineButton
import com.cohavora.core.designsystem.CohavoraPrimaryButton
import com.cohavora.core.designsystem.CohavoraTestTags
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.EffectBox
import com.cohavora.core.designsystem.EffectScene
import com.cohavora.core.designsystem.EffectState
import com.cohavora.core.designsystem.CopilotChatPanel
import com.cohavora.core.designsystem.LocalAppLanguage
import com.cohavora.core.designsystem.ShareInteractionMode
import com.cohavora.core.designsystem.StatusBadgePill
import com.cohavora.core.designsystem.ZoomableShareViewportContainer
import com.cohavora.core.designsystem.cohavoraSemanticsRoot
import com.cohavora.core.designsystem.hasCompactImeViewport
import com.cohavora.core.designsystem.rememberReduceMotionEnabled
import com.cohavora.core.designsystem.tr
import com.cohavora.core.media.AiModelCatalogClient
import com.cohavora.core.media.AnnotationSyncBus
import com.cohavora.core.media.DanmakuSizeTierUi
import com.cohavora.core.media.DanmakuStyleUi
import com.cohavora.core.media.DanmakuUiState
import com.cohavora.core.media.FaceReshapeConfigUi
import com.cohavora.core.media.FrameTraceSnapshotParser
import com.cohavora.core.media.MediaEffectsUiState
import com.cohavora.core.media.MediaOperationCapabilities
import com.cohavora.core.media.MediaOperationCapability
import com.cohavora.core.media.LocalDirectSurfaceRenderedKeys
import com.cohavora.core.media.LocalPreferDirectVideoSurface
import com.cohavora.core.media.MeetingRoomEngine
import com.cohavora.core.media.NativeVideoSurfaceView
import com.cohavora.core.media.PollCreateInput
import com.cohavora.core.media.PollExportFormatUi
import com.cohavora.core.media.PollManageActionUi
import com.cohavora.core.media.PollRoomUiState
import com.cohavora.core.media.SkinBeautyConfigUi
import com.cohavora.core.media.VideoEffectConfigUi
import com.cohavora.core.media.VirtualBackgroundPresetUi
import com.cohavora.core.model.AiAgentProfile
import com.cohavora.core.model.AiCaptionDisplayMode
import com.cohavora.core.model.AiChatMode
import com.cohavora.core.model.AiProtocolDialect
import com.cohavora.core.model.AiTranslationWorkingMode
import com.cohavora.core.model.AppStringRef
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.AudioRoute
import com.cohavora.core.model.CameraPreviewGeometry
import com.cohavora.core.model.ChatMessageKind
import com.cohavora.core.model.ChatMessageUi
import com.cohavora.core.model.ChatTransferStatus
import com.cohavora.core.model.CopilotContextChipKind
import com.cohavora.core.model.CopilotConversationUiState
import com.cohavora.core.model.CopilotImageAttachment
import com.cohavora.core.model.CopilotSummaryUi
import com.cohavora.core.model.FloatingDockState
import com.cohavora.core.model.FrameTraceModeUi
import com.cohavora.core.model.FrameTraceSnapshotUi
import com.cohavora.core.model.FrameTraceTrackUi
import com.cohavora.core.model.MeetingCaptionEntry
import com.cohavora.core.model.MeetingLayoutMode
import com.cohavora.core.model.MeetingLiveTickerUi
import com.cohavora.core.model.MeetingQosMetrics
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.core.model.MeetingStageSelector
import com.cohavora.core.model.NetworkQualityTier
import com.cohavora.core.model.NormalizedPoint
import com.cohavora.core.model.ParticipantKind
import com.cohavora.core.model.ParticipantUi
import com.cohavora.core.model.PipelineLatencySample
import com.cohavora.core.model.PipelineStageMetric
import com.cohavora.core.model.QosHistorySample
import com.cohavora.core.model.RemoteControlPhase
import com.cohavora.core.model.RoomAgentTranslationConfig
import com.cohavora.core.model.RoomConnectionBannerState
import com.cohavora.core.model.MeetingSpeechMode
import com.cohavora.core.model.MeetingViewportCommand
import com.cohavora.core.model.SystemNetworkHint
import com.cohavora.core.model.ScreenShareSessionState
import com.cohavora.core.model.ShareQualityMode
import com.cohavora.core.model.StageSafeInsets
import com.cohavora.core.model.VideoRendererMetrics
import com.cohavora.core.model.ViewportIntentUi
import com.cohavora.core.model.VoiceInputPhase
import com.cohavora.core.model.VoiceInputTarget
import com.cohavora.core.model.VoiceInputUiState
import com.cohavora.core.model.WhiteboardStrokeUi
import com.cohavora.core.model.WhiteboardTool
import com.cohavora.core.model.formatAudioConcealmentSummary
import com.cohavora.core.model.remoteSipParticipants
import com.cohavora.core.model.resolveSipDtmfTargetIdentity
import com.cohavora.feature.meeting.danmaku.DanmakuControlBottomSheet
import com.cohavora.feature.meeting.danmaku.DanmakuQuickInputBar
import com.cohavora.feature.meeting.danmaku.DanmakuStageOverlay
import com.cohavora.feature.meeting.effects.VideoEffectsBottomSheet
import com.cohavora.feature.meeting.effects.VideoEffectsSheetStrings
import com.cohavora.feature.meeting.poll.PollBottomSheet
import com.cohavora.feature.meeting.poll.PollSheetStrings
import java.net.URI
import java.util.Locale
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

private data class MoreTileSpec(
    val label: String,
    val icon: ImageVector,
    val testTag: String? = null,
    val badgeCount: Int = 0,
    val onClick: () -> Unit
)

private enum class MeetingSheet {
    Participants,
    Chat,
    Copilot,
    More,
    AudioOutputPicker,
    Telemetry,
    LeaveConfirm,
    ShareProtection,
    ActiveShareControl,
    EncryptionRecovery,
    DtmfKeypad,
    Polls,
    VideoEffects
}
private enum class TelemetryTab(val labelRef: AppStringRef) {
    Network(S.meeting_telemetry_tab_network),
    Video(S.meeting_telemetry_tab_video),
    Audio(S.meeting_telemetry_tab_audio),
    RendererDiag(S.meeting_telemetry_tab_renderer),
    FrameTrace(S.meeting_telemetry_tab_frame_trace)
}

private enum class CopilotSheetTab {
    Assistant,
    Minutes,
}

@OptIn(ExperimentalMaterial3Api::class, ExperimentalFoundationApi::class)
@Composable
fun MeetingScreen(
    roomState: MeetingRoomUiState = MeetingRoomUiState(),
    rendererMetrics: VideoRendererMetrics = roomState.rendererMetrics,
    liveTickerFlow: StateFlow<MeetingLiveTickerUi>? = null,
    rendererMetricsFlow: StateFlow<VideoRendererMetrics>? = null,
    camMirror: Boolean = true,
    suppressPrivacyBanners: Boolean = false,
    isInPipMode: Boolean = false,
    canEnterPip: Boolean = false,
    onEnterPip: () -> Unit = {},
    onToggleMic: (Boolean) -> Unit = {},
    onToggleSpeakerMuted: (Boolean) -> Unit = {},
    onToggleCam: (Boolean) -> Unit = {},
    onSwitchCamera: () -> Unit = {},
    onToggleHandRaised: () -> Unit = {},
    inviteContactsLabel: String = "",
    onInviteContacts: (() -> Unit)? = null,
    onSendSipDtmf: (code: Int, digit: String, targetIdentity: String, onResult: (Boolean, String?) -> Unit) -> Unit = { _, _, _, done -> done(false, null) },
    onSendChatMessage: (String) -> Unit = {},
    onSendChatMessageTo: (text: String, recipientIdentity: String) -> Unit = { txt, _ -> onSendChatMessage(txt) },
    onPickChatAttachment: () -> Unit = {},
    onPickChatAttachmentForRecipient: ((recipientIdentity: String) -> Unit)? = null,
    onRecallChatMessage: (String) -> Unit = {},
    onCancelChatAttachment: (String) -> Unit = {},
    onOpenChatAttachment: (ChatMessageUi) -> Unit = {},
    onSaveChatAttachment: (ChatMessageUi) -> Unit = {},
    onSetAllParticipantsMuted: (Boolean) -> Unit = {},
    onMuteParticipant: (String) -> Unit = {},
    onSpotlightParticipant: (String?) -> Unit = {},
    onRemoveParticipant: (String) -> Unit = {},
    onSelectAudioRoute: (AudioRoute) -> Unit = {},
    onAttachSurface: (trackKey: String, surface: Surface, width: Int, height: Int) -> Unit = { _, _, _, _ -> },
    onResizeSurface: (trackKey: String, width: Int, height: Int) -> Unit = { _, _, _ -> },
    onDetachSurface: (trackKey: String, surface: Surface?, onDetached: () -> Unit) -> Unit = { _, _, done -> done() },
    onClearBanner: () -> Unit = {},
    onExportDiagnostics: () -> String? = { null },
    copilotAutoCaptions: Boolean = true,
    copilotTranslate: Boolean = false,
    translationWorkingMode: AiTranslationWorkingMode = AiTranslationWorkingMode.RoomAgentIfAvailable,
    captionDisplayMode: AiCaptionDisplayMode = AiCaptionDisplayMode.Bilingual,
    onChangeCaptionDisplayMode: (AiCaptionDisplayMode) -> Unit = {},
    copilotAutoMinutes: Boolean = true,
    onToggleLocalRecording: () -> Unit = {},
    onExportLocalRecording: (String) -> Unit = {},
    onExportMeetingMinutes: () -> String? = { null },
    onGenerateAiMinutes: (String, String, String, String) -> Unit = { _, _, _, _ -> },
    onCancelAiMinutes: () -> Unit = {},
    onStartDeviceCaptions: () -> Unit = {},
    onStartRoomCaptionAgent: (Boolean, RoomAgentTranslationConfig?) -> Unit = { _, _ -> },
    onStopMeetingSpeech: () -> Unit = {},
    defaultTranslationEndpoint: String = "",
    defaultTranslationModel: String = "",
    defaultTranslationApiKey: String = "",
    defaultTranslationTargetLanguage: String = "zh",
    defaultTranslationSystemPrompt: String = "",
    defaultTranslationCustomHeaders: Map<String, String> = emptyMap(),
    defaultTranslationConnectTimeoutMs: Int = AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS,
    defaultTranslationIdleTimeoutMs: Int = AiAgentProfile.DEFAULT_IDLE_TIMEOUT_MS,
    defaultTranslationProtocol: AiProtocolDialect = AiProtocolDialect.OpenAiChatSse,
    aiAssistantEndpoint: String = "",
    aiAssistantModel: String = "",
    aiAssistantApiKey: String = "",
    aiAssistantAllowActions: Boolean = false,
    aiAssistantAllowDirectory: Boolean = false,
    voiceInputState: VoiceInputUiState = VoiceInputUiState(),
    onToggleAssistantVoiceInput: (endpoint: String, key: String) -> Unit = { _, _ -> },
    onCancelVoiceInput: () -> Unit = {},
    onClearVoiceInputError: () -> Unit = {},
    onAskMeetingAssistant: (String, String, String, String, String, Boolean, Boolean) -> Unit = { _, _, _, _, _, _, _ -> },
    onResolveAssistantAction: (Long, Boolean) -> Unit = { _, _ -> },
    onCancelMeetingAssistant: () -> Unit = {},
    aiAssistantConfigured: Boolean = AiModelCatalogClient.isValidChatConfig(
        endpoint = aiAssistantEndpoint,
        model = aiAssistantModel,
        apiKey = aiAssistantApiKey,
    ),
    aiAssistantProfileSummary: String = "",
    assistantConversation: CopilotConversationUiState = roomState.assistant.conversation,
    pendingAssistantImages: List<CopilotImageAttachment> = emptyList(),
    onPickAssistantImages: (() -> Unit)? = null,
    onRemovePendingAssistantImage: (String) -> Unit = {},
    onSendMeetingAssistantFollowup: ((String, com.cohavora.core.model.CopilotFollowupUi) -> Unit)? = null,
    onSendMeetingAssistantPrompt: (String, String, List<CopilotContextChipKind>) -> Unit = { meetingId, text, _ ->
        onAskMeetingAssistant(
            meetingId,
            aiAssistantEndpoint,
            aiAssistantModel,
            aiAssistantApiKey,
            text,
            aiAssistantAllowActions,
            aiAssistantAllowDirectory,
        )
    },
    onChangeAssistantChatMode: (AiChatMode) -> Unit = {},
    onToggleAssistantE2eeAuthorized: (Boolean) -> Unit = {},
    onNewAssistantSession: () -> Unit = {},
    onSelectAssistantSession: (String) -> Unit = {},
    onRenameAssistantSession: (String, String) -> Unit = { _, _ -> },
    onDeleteAssistantSession: (String) -> Unit = {},
    onClearAssistantSession: () -> Unit = {},
    onExportAssistantMarkdown: () -> Unit = {},
    onRetryLastAssistantTurn: () -> Unit = {},
    onRegenerateAssistantMessage: (String) -> Unit = {},
    onEditAndResendAssistantMessage: (String, String) -> Unit = { _, _ -> },
    canEndMeetingForAll: Boolean = false,
    endingMeetingBusy: Boolean = false,
    onEndMeetingForAll: () -> Unit = {},
    onLeaveMeeting: () -> Unit,
    autoLaunchShareProjectionNonce: Long = 0L,
    onConsumeAutoLaunchShare: () -> Unit = {},
    canStartWirelessShare: Boolean = true,
    onOpenWhiteboard: () -> Unit,
    onOpenSettings: () -> Unit,
    onOpenAiAssistantSettings: () -> Unit = onOpenSettings,
    onOpenAiVoiceSettings: () -> Unit = onOpenAiAssistantSettings,
    reopenAssistantNonce: Long = 0L,
    onConsumeReopenAssistant: () -> Unit = {},
    shareState: ScreenShareSessionState = ScreenShareSessionState(),
    shareSystemAudioDefault: Boolean = false,
    sharePrivacyShield: Boolean = false,
    shareCallProtection: Boolean = false,
    shareFloatingBar: Boolean = false,
    shareDndProtection: Boolean = false,
    dndPermissionGranted: Boolean = false,
    shareStatusBarMask: Boolean = false,
    skipSharePreSheet: Boolean = false,
    shareQualityMode: ShareQualityMode = shareState.qualityMode,
    overlayPermissionGranted: Boolean = false,
    annotationOverlayRunning: Boolean = false,
    showNetworkHud: Boolean = true,
    onProjectionDialogPendingChanged: (Boolean) -> Unit = {},
    onStartScreenShare: (resultCode: Int, data: Intent, shareSystemAudio: Boolean, qualityMode: ShareQualityMode) -> Unit = { _, _, _, _ -> },
    onStopScreenShare: () -> Unit = {},
    onToggleShareAudio: (Boolean) -> Unit = {},
    onTogglePauseShare: () -> Unit = {},
    onUpdateShareQuality: (ShareQualityMode) -> Unit = {},
    onUpdateShareSystemAudioDefault: (Boolean) -> Unit = {},
    onUpdateSharePrivacyShield: (Boolean) -> Unit = {},
    onUpdateShareCallProtection: (Boolean) -> Unit = {},
    onUpdateShareFloatingBar: (Boolean) -> Unit = {},
    onUpdateShareDndProtection: (Boolean) -> Unit = {},
    onRequestDndPermission: () -> Unit = {},
    onUpdateShareStatusBarMask: (Boolean) -> Unit = {},
    onUpdateSkipSharePreSheet: (Boolean) -> Unit = {},
    onRequestOverlayPermission: () -> Unit = {},
    onToggleCrossAppAnnotation: () -> Unit = {},
    shareFloatingDockState: FloatingDockState = FloatingDockState(collapsed = false, dockRight = false, yRatio = 0.04f),
    onUpdateShareFloatingDockState: (FloatingDockState) -> Unit = {},
    onToggleOrientation: () -> Unit = {},
    onOrientationBackPressed: () -> Boolean = { false },
    onShareViewingActiveChanged: (Boolean) -> Unit = {},
    onRequestRemoteControl: () -> Unit = {},
    onStopRemoteControl: () -> Unit = {},
    onRemoteControlTap: (nx: Float, ny: Float) -> Unit = { _, _ -> },
    onRemoteControlRightClick: (nx: Float, ny: Float) -> Unit = { _, _ -> },
    onRemoteControlScroll: (nx: Float, ny: Float, delta: Int) -> Unit = { _, _, _ -> },
    onRecoverEncryptionKey: (keyMaterial: String, onFinished: (Boolean) -> Unit) -> Unit = { _, done -> done(false) },
    viewportCommand: MeetingViewportCommand? = null,
    onViewportIntentChanged: (ViewportIntentUi) -> Unit = {},
    onVideoStageRectChanged: (android.graphics.Rect) -> Unit = {},
    danmakuState: DanmakuUiState = DanmakuUiState(),
    onDanmakuViewportChanged: (widthPx: Int, heightPx: Int, trackCount: Int, safeTopInsetPx: Int) -> Unit = { _, _, _, _ -> },
    onPruneExpiredDanmaku: (nowMonoNanos: Long) -> Unit = {},
    onSendDanmaku: (text: String, style: DanmakuStyleUi, colorIndex: Int, sizeTier: DanmakuSizeTierUi) -> Unit = { _, _, _, _ -> },
    onToggleDanmakuLocalVisible: (Boolean) -> Unit = {},
    onSetDanmakuPolicy: (enabled: Boolean, hostOnly: Boolean) -> Unit = { _, _ -> },
    pollState: PollRoomUiState = PollRoomUiState(),
    onCreatePoll: (PollCreateInput) -> Unit = {},
    onCastPollVote: (pollId: String, optionIndices: List<Int>) -> Unit = { _, _ -> },
    onManagePoll: (pollId: String, action: PollManageActionUi) -> Unit = { _, _ -> },
    onRequestPollDetail: (pollId: String) -> Unit = {},
    onClearPollDetail: () -> Unit = {},
    onExportPollSnapshot: (pollId: String, format: PollExportFormatUi) -> String? = { _, _ -> null },
    mediaEffectsState: MediaEffectsUiState = MediaEffectsUiState(),
    onSelectBgPreset: (VirtualBackgroundPresetUi) -> Unit = {},
    onAddCustomBgImage: (String) -> Unit = {},
    onRemoveCustomBgImage: (String) -> Unit = {},
    onUpdateVideoEffectConfig: (VideoEffectConfigUi) -> Unit = {},
    onResetBeautyEffects: () -> Unit = {},
    onResetReshapeEffects: () -> Unit = {},
    onResetAllVideoEffects: () -> Unit = {},
    onToggleMediaPluginActive: (pluginId: String, active: Boolean) -> Unit = { _, _ -> },
    onRefreshMediaPluginCatalog: () -> Unit = {},
    onImportChvpack: (String) -> Unit = {},
    onLoadMediaPluginSchema: (String) -> Unit = {},
    onApplyMediaPluginParams: (String, String) -> Unit = { _, _ -> },
    onRefreshVideoDiagnostics: (() -> Unit)? = null,
    onRetryVisionPackDownload: (() -> Unit)? = null,
    frameTraceSnapshotFlow: StateFlow<FrameTraceSnapshotUi?>? = null,
    onSetFrameTraceMode: (FrameTraceModeUi) -> Unit = {},
    onFrameTracePanelVisibleChanged: (Boolean) -> Unit = {},
    onRefreshFrameTrace: () -> Unit = {},
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current
    val density = LocalDensity.current
    val layoutDir = LocalLayoutDirection.current
    val coroutineScope = rememberCoroutineScope()
    val isLandscape = LocalConfiguration.current.orientation == Configuration.ORIENTATION_LANDSCAPE

    val participants = roomState.participants
    val chatMessages = roomState.chatMessages
    val micEnabled = roomState.micEnabled
    val camEnabled = roomState.camEnabled
    val handRaised = roomState.handRaised
    val raisedHandCount = participants.count { !it.isLocal && it.handRaised } + if (handRaised) 1 else 0

    var layoutMode by rememberSaveable { mutableStateOf(MeetingLayoutMode.SpeakerFocus) }
    var pinnedParticipantId by rememberSaveable { mutableStateOf<String?>(null) }
    var previousPrimaryId by rememberSaveable { mutableStateOf<String?>(null) }
    var captionsOn by rememberSaveable { mutableStateOf(copilotAutoCaptions) }
    val recordingOn = roomState.localRecordingActive
    var activeSheet by remember { mutableStateOf<MeetingSheet?>(null) }
    val connectedMeeting = roomState.connectionState == RoomConnectionBannerState.Connected
    var previousRaisedHands by remember(roomState.meetingId) { mutableStateOf(emptySet<String>()) }
    var raisedHandNotice by remember(roomState.meetingId) { mutableStateOf<String?>(null) }
    val remoteRaised = remember(participants) { participants.filter { !it.isLocal && it.handRaised } }
    LaunchedEffect(connectedMeeting, remoteRaised) {
        val raised = if (connectedMeeting) remoteRaised.map { it.identity }.toSet() else emptySet()
        val added = remoteRaised.filter { it.identity in raised && it.identity !in previousRaisedHands }
        previousRaisedHands = raised
        if (added.isNotEmpty()) {
            raisedHandNotice = if (added.size == 1) {
                AppStrings.get(S.meeting_remote_hand_raised, added.first().displayName)
            } else {
                AppStrings.get(S.meeting_remote_hands_raised, added.size)
            }
        } else if (!connectedMeeting || raised.isEmpty()) {
            raisedHandNotice = null
        }
    }
    LaunchedEffect(raisedHandNotice) {
        if (raisedHandNotice != null) {
            delay(4_500)
            raisedHandNotice = null
        }
    }
    val knownPollNames = remember(roomState.meetingId) { mutableMapOf<String, String>() }
    LaunchedEffect(participants) {
        participants.forEach { participant ->
            if (participant.displayName.isNotBlank() && participant.displayName != participant.identity &&
                (knownPollNames.containsKey(participant.identity) || knownPollNames.size < 512)
            ) {
                knownPollNames[participant.identity] = participant.displayName
            }
        }
    }
    var lastReadChatCount by rememberSaveable { mutableIntStateOf(0) }
    var previousObservedChatCount by rememberSaveable { mutableIntStateOf(0) }
    LaunchedEffect(activeSheet, chatMessages.size) {
        val lastAddedIsMine =
            chatMessages.size > previousObservedChatCount && chatMessages.lastOrNull()?.isMine == true
        if (activeSheet == MeetingSheet.Chat || chatMessages.size < lastReadChatCount || lastAddedIsMine) {
            lastReadChatCount = chatMessages.size
        }
        previousObservedChatCount = chatMessages.size
    }
    val unreadChatCount = if (activeSheet == MeetingSheet.Chat) {
        0
    } else {
        (chatMessages.size - lastReadChatCount).coerceAtLeast(0)
    }
    LaunchedEffect(reopenAssistantNonce) {
        if (reopenAssistantNonce > 0L) {
            activeSheet = MeetingSheet.Copilot
            onConsumeReopenAssistant()
        }
    }
    var chatDraft by rememberSaveable { mutableStateOf("") }
    var chatRecipientIdentity by rememberSaveable { mutableStateOf("") }
    var showChatRecipientPicker by remember { mutableStateOf(false) }
    var showDanmakuQuickBar by rememberSaveable { mutableStateOf(false) }
    var showDanmakuControlSheet by rememberSaveable { mutableStateOf(false) }
    var removeConfirmParticipant by remember { mutableStateOf<ParticipantUi?>(null) }
    val canModerateHost = roomState.localIsHost || canEndMeetingForAll
    var draftE2eeRecoveryKey by remember { mutableStateOf("") }
    var e2eeRecoveryBusy by remember { mutableStateOf(false) }
    var e2eeRecoveryError by remember { mutableStateOf<String?>(null) }
    var dtmfToneCount by remember { mutableIntStateOf(0) }
    var dtmfFeedback by remember { mutableStateOf<String?>(null) }
    var dtmfFeedbackError by remember { mutableStateOf(false) }
    var selectedDtmfTargetIdentity by remember { mutableStateOf<String?>(null) }
    LaunchedEffect(activeSheet) {
        if (activeSheet != MeetingSheet.EncryptionRecovery) {
            draftE2eeRecoveryKey = ""
            e2eeRecoveryError = null
            e2eeRecoveryBusy = false
        }
        if (activeSheet != MeetingSheet.DtmfKeypad) {
            dtmfToneCount = 0
            dtmfFeedback = null
            dtmfFeedbackError = false
            selectedDtmfTargetIdentity = null
        }
    }
    var localBanner by rememberSaveable { mutableStateOf<String?>(null) }
    var localBannerNonce by remember { mutableLongStateOf(0L) }
    val showLocalBanner: (String) -> Unit = { msg ->
        localBanner = msg
        localBannerNonce += 1L
    }
    LaunchedEffect(localBanner, localBannerNonce) {
        if (localBanner != null) {
            delay(5_000L)
            localBanner = null
        }
    }
    var telemetryTab by rememberSaveable { mutableStateOf(TelemetryTab.Network) }
    var diagExportResult by remember { mutableStateOf<String?>(null) }
    var minutesExportResult by remember { mutableStateOf<String?>(null) }
    var rootStageSize by remember { mutableStateOf(IntSize.Zero) }
    var topOverlayTotalPx by remember { mutableIntStateOf(0) }
    var bottomOverlayTotalPx by remember { mutableIntStateOf(0) }
    var chromeVisible by rememberSaveable { mutableStateOf(true) }
    var interactionNonce by remember { mutableIntStateOf(0) }
    var voiceOnlyMode by rememberSaveable { mutableStateOf(false) }
    var annotatingOnShare by rememberSaveable { mutableStateOf(false) }
    var shareSwappedWithSpeaker by rememberSaveable { mutableStateOf(false) }
    var annoTool by rememberSaveable { mutableStateOf(WhiteboardTool.Pen) }
    var annoColor by rememberSaveable { mutableLongStateOf(0xFFE11D48) }
    var draftAnnoStroke by remember { mutableStateOf<WhiteboardStrokeUi?>(null) }
    val draftAnnoPoints = remember { mutableListOf<NormalizedPoint>() }
    var draftAnnoRevision by remember { mutableIntStateOf(0) }

    var speakerPipCollapsed by rememberSaveable { mutableStateOf(false) }
    var speakerPipDockRight by rememberSaveable { mutableStateOf(true) }
    var speakerPipYRatio by remember { mutableStateOf(0.06f) }

    var stickySpeakerId by remember { mutableStateOf<String?>(null) }
    var lastSpeakerSwitchMs by remember { mutableLongStateOf(0L) }

    var pendingShareAudio by remember { mutableStateOf(shareSystemAudioDefault) }
    var pendingShareQuality by remember { mutableStateOf(shareQualityMode) }

    var audioDeviceNotice by remember(roomState.meetingId) { mutableStateOf<String?>(null) }
    var previousAudioDevice by remember(roomState.meetingId) { mutableStateOf("") }
    LaunchedEffect(roomState.meetingId, roomState.activeAudioDeviceLabel) {
        val next = roomState.activeAudioDeviceLabel
        val previous = previousAudioDevice
        previousAudioDevice = next
        audioDeviceNotice = null
        if (previous.isNotBlank() && next.isNotBlank() && previous != next) {
            audioDeviceNotice = AppStrings.get(S.meeting_audio_device_changed, next)
            delay(3000)
            audioDeviceNotice = null
        }
    }

    val latestProjectionPendingCb by rememberUpdatedState(onProjectionDialogPendingChanged)
    val latestStartScreenShareCb by rememberUpdatedState(onStartScreenShare)
    val latestToggleShareAudioCb by rememberUpdatedState(onToggleShareAudio)
    val latestShareViewingChangedCb by rememberUpdatedState(onShareViewingActiveChanged)
    val latestOrientationBackCb by rememberUpdatedState(onOrientationBackPressed)
    val latestViewportIntentChangedCb by rememberUpdatedState(onViewportIntentChanged)

    val annoStrokes by AnnotationSyncBus.strokes.collectAsState()
    val annoLaser by AnnotationSyncBus.laserPoint.collectAsState()

    BackHandler(enabled = isLandscape && activeSheet == null && !isInPipMode) {
        if (!latestOrientationBackCb()) {
            chromeVisible = true
        }
    }

    DisposableEffect(Unit) {
        onDispose { latestProjectionPendingCb(false) }
    }

    val projectionLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.StartActivityForResult()
    ) { res ->
        latestProjectionPendingCb(false)
        val data = res.data
        if (res.resultCode == Activity.RESULT_OK && data != null) {
            latestStartScreenShareCb(res.resultCode, data, pendingShareAudio, pendingShareQuality)
            localBanner = null
        } else {
            showLocalBanner(AppStrings.get(S.meeting_banner_share_cancelled))
        }
    }

    fun launchMediaProjectionPicker() {
        val mgr = MediaOperationCapabilities.projectionManager(context)
        if (mgr == null) {
            latestProjectionPendingCb(false)
            showLocalBanner(AppStrings.get(S.meeting_banner_share_unsupported))
            return
        }
        latestProjectionPendingCb(true)
        runCatching {
            projectionLauncher.launch(MediaOperationCapabilities.createProjectionConsentIntent(mgr))
        }.onFailure {
            latestProjectionPendingCb(false)
            showLocalBanner(AppStrings.get(S.meeting_banner_share_picker_failed))
        }
    }

    val startAudioPermLauncher = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        pendingShareAudio = granted
        if (!granted) {
            showLocalBanner(AppStrings.get(S.meeting_banner_share_no_audio_perm))
        }
        launchMediaProjectionPicker()
    }

    val toggleAudioPermLauncher = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        if (granted) {
            latestToggleShareAudioCb(true)
        } else {
            showLocalBanner(AppStrings.get(S.meeting_banner_share_audio_perm_denied))
        }
    }

    fun launchScreenShareFlow(wantAudio: Boolean, quality: ShareQualityMode) {
        pendingShareQuality = quality
        val effectiveAudio = wantAudio && Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q
        if (effectiveAudio &&
            context.checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED
        ) {
            latestProjectionPendingCb(true)
            startAudioPermLauncher.launch(Manifest.permission.RECORD_AUDIO)
        } else {
            pendingShareAudio = effectiveAudio
            launchMediaProjectionPicker()
        }
    }

    LaunchedEffect(autoLaunchShareProjectionNonce, roomState.operationalReady) {
        if (autoLaunchShareProjectionNonce != 0L && roomState.operationalReady) {
            onConsumeAutoLaunchShare()
            if (!shareState.active && !shareState.starting) {
                if (canStartWirelessShare) {
                    launchScreenShareFlow(shareSystemAudioDefault, shareQualityMode)
                } else {
                    showLocalBanner(AppStrings.get(S.meeting_wireless_share_host_only))
                }
            }
        }
    }

    fun handleToggleShareAudioClick(enable: Boolean) {
        if (enable && Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q &&
            context.checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED
        ) {
            toggleAudioPermLauncher.launch(Manifest.permission.RECORD_AUDIO)
        } else {
            latestToggleShareAudioCb(enable)
        }
    }

    LaunchedEffect(copilotAutoCaptions) {
        captionsOn = copilotAutoCaptions
    }

    LaunchedEffect(participants) {
        val ids = participants.map { it.identity }.toSet()
        if (pinnedParticipantId != null && pinnedParticipantId !in ids) {
            pinnedParticipantId = null
        }
        if (previousPrimaryId != null && previousPrimaryId !in ids) {
            previousPrimaryId = null
        }
        if (chatRecipientIdentity.isNotEmpty() && chatRecipientIdentity !in ids) {
            chatRecipientIdentity = ""
        }
    }

    val micPermLauncher = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        if (granted) {
            localBanner = null
            onClearBanner()
            onToggleMic(true)
        } else {
            showLocalBanner(AppStrings.get(S.meeting_banner_mic_perm_denied))
        }
    }

    val camPermLauncher = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        if (granted) {
            localBanner = null
            onClearBanner()
            onToggleCam(true)
        } else {
            showLocalBanner(AppStrings.get(S.meeting_banner_cam_perm_denied))
        }
    }

    val shieldTint = when (roomState.connectionState) {
        RoomConnectionBannerState.Connected -> Color(0xFF4ADE80)
        RoomConnectionBannerState.Connecting, RoomConnectionBannerState.Reconnecting -> Color(0xFFFBBF24)
        RoomConnectionBannerState.Idle, RoomConnectionBannerState.Leaving -> Color(0xFF94A3B8)
    }

    val effectivePinnedId = pinnedParticipantId ?: roomState.spotlightParticipantId
    val stageSelection = remember(participants, effectivePinnedId, previousPrimaryId) {
        MeetingStageSelector.resolveStage(
            participants = participants,
            pinnedId = effectivePinnedId,
            previousPrimaryId = previousPrimaryId
        )
    }
    val primaryParticipant = stageSelection.primary

    val mirrorLocalFrontCamera = camMirror && roomState.frontCamera
    val remoteShareTrackKey = roomState.activeScreenShareTrackKey?.takeIf { !shareState.active }
    val configScreenWidthDp = LocalConfiguration.current.screenWidthDp
    val configScreenHeightDp = LocalConfiguration.current.screenHeightDp
    val stageWidthDpNow = if (rootStageSize.width > 0) {
        (rootStageSize.width / density.density).toInt().coerceAtLeast(1)
    } else {
        configScreenWidthDp.coerceAtLeast(1)
    }
    val stageHeightDpNow = if (rootStageSize.height > 0) {
        (rootStageSize.height / density.density).toInt().coerceAtLeast(1)
    } else {
        configScreenHeightDp.coerceAtLeast(1)
    }
    val dprNow = density.density.toDouble().coerceIn(1.0, 4.0)

    if (isInPipMode) {
        LaunchedEffect(
            remoteShareTrackKey,
            effectivePinnedId,
            voiceOnlyMode,
            camEnabled,
            shareState.active,
            stageWidthDpNow,
            stageHeightDpNow,
            dprNow
        ) {
            latestViewportIntentChangedCb(
                ViewportIntentUi(
                    layoutMode = MeetingLayoutMode.ImmersivePip,
                    page = 0,
                    pageSize = 1,
                    stageWidthDp = stageWidthDpNow.coerceAtLeast(160),
                    stageHeightDp = stageHeightDpNow.coerceAtLeast(90),
                    devicePixelRatio = dprNow,
                    remoteVideoEnabled = !voiceOnlyMode,
                    localParticipantPresent = camEnabled,
                    localScreenSharePresent = shareState.active,
                    pinnedParticipantId = if (remoteShareTrackKey == null) effectivePinnedId else null,
                    shareTrackKey = remoteShareTrackKey,
                    detachedShareActive = false
                )
            )
        }
        val pipShareKey = roomState.activeScreenShareTrackKey
        Box(
            modifier = modifier
                .fillMaxSize()
                .background(if (pipShareKey != null) Color.Black else p.stageBg)
        ) {
            if (pipShareKey != null) {
                NativeVideoSurfaceView(
                    trackKey = pipShareKey,
                    onSurfaceAvailable = onAttachSurface,
                    onSurfaceResized = onResizeSurface,
                    onSurfaceDestroyed = onDetachSurface,
                    modifier = Modifier.fillMaxSize()
                )
            } else {
                val pipFocus = primaryParticipant ?: participants.firstOrNull()
                if (pipFocus != null) {
                    VideoTileCard(
                        participant = pipFocus,
                        trackKeyOverride = pipFocus.cameraTrackKey,
                        attachSurface = pipFocus.cameraEnabled &&
                            !(activeSheet == MeetingSheet.VideoEffects && pipFocus.isLocal),
                        compact = true,
                        showParticipantBadge = false,
                        localCameraGeometry = roomState.localCameraGeometry,
                        mirrorLocalCamera = mirrorLocalFrontCamera,
                        onAttachSurface = onAttachSurface,
                        onResizeSurface = onResizeSurface,
                        onDetachSurface = onDetachSurface,
                        modifier = Modifier.fillMaxSize()
                    )
                } else {
                    Text(
                        text = roomState.meetingTitle,
                        color = Color.White,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.Bold,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.align(Alignment.Center).padding(8.dp)
                    )
                }
            }
            Box(
                modifier = Modifier
                    .align(Alignment.BottomStart)
                    .padding(6.dp)
                    .clip(RoundedCornerShape(999.dp))
                    .background(Color(0xB30F172A))
                    .padding(horizontal = 8.dp, vertical = 3.dp)
            ) {
                val statusWord = when {
                    roomState.audioInterrupted -> tr(S.meeting_pip_status_interrupted)
                    recordingOn -> tr(S.meeting_pip_status_recording)
                    micEnabled -> tr(S.meeting_pip_status_in_call)
                    else -> tr(S.meeting_mic_muted)
                }
                MeetingPipDurationText(
                    fallbackElapsedSeconds = roomState.elapsedSeconds,
                    statusWord = statusWord,
                    liveTickerFlow = liveTickerFlow
                )
            }
        }
        return
    }

    val hasRemoteShare = roomState.activeScreenShareTrackKey != null && !shareState.active
    var sawRemoteShareState by remember { mutableStateOf(hasRemoteShare) }
    LaunchedEffect(hasRemoteShare) {
        if (hasRemoteShare != sawRemoteShareState) {
            sawRemoteShareState = hasRemoteShare
            latestShareViewingChangedCb(hasRemoteShare)
        }
        if (!hasRemoteShare) {
            annotatingOnShare = false
            shareSwappedWithSpeaker = false
            draftAnnoPoints.clear()
            draftAnnoStroke = null
            draftAnnoRevision++
            chromeVisible = true
        }
    }

    LaunchedEffect(participants) {
        val nowMs = System.currentTimeMillis()
        val remoteSpeaking = participants.firstOrNull { !it.isLocal && it.speaking }?.identity
        val stickyStillPresent = stickySpeakerId != null && participants.any { it.identity == stickySpeakerId }
        if (!stickyStillPresent) {
            stickySpeakerId = remoteSpeaking
            lastSpeakerSwitchMs = nowMs
        } else if (remoteSpeaking != null && remoteSpeaking != stickySpeakerId &&
            (nowMs - lastSpeakerSwitchMs) >= 2000L
        ) {
            stickySpeakerId = remoteSpeaking
            lastSpeakerSwitchMs = nowMs
        }
    }

    val remoteSharer = participants.firstOrNull { !it.isLocal && it.screenShareActive }
    val overlaySpeaker = remember(participants, stickySpeakerId) {
        MeetingStageSelector.resolveShareOverlaySpeaker(participants, stickySpeakerId)
    }

    val stageShortestSideDp = minOf(stageWidthDpNow, stageHeightDpNow)
    val gridPageSize = if (layoutMode == MeetingLayoutMode.Grid2x2)
        MeetingStageSelector.resolveGridPageSize(stageShortestSideDp) else 4
    val sidebarLimit = MeetingStageSelector.resolveSidebarLimit(stageShortestSideDp)

    val budget = MeetingStageSelector.resolveVideoBudget(stageShortestSideDp)
    val capacity = minOf(gridPageSize, budget - if (hasRemoteShare && !voiceOnlyMode) 1 else 0)
    val gridPages = remember(participants, layoutMode, capacity) {
        MeetingStageSelector.participantPages(participants, layoutMode, capacity)
    }
    fun pageStage(items: List<ParticipantUi>) =
        MeetingStageSelector.resolveStage(items, effectivePinnedId, previousPrimaryId)
    val pagerPageCount = MeetingStageSelector.resolveStagePagerPageCount(
        hasRemoteShare = hasRemoteShare,
        layoutMode = layoutMode,
        gridPageCount = gridPages.size
    )
    val pagerState = rememberPagerState(initialPage = 0, pageCount = { pagerPageCount })
    var appliedViewportCommandSeq by remember(roomState.meetingId) { mutableLongStateOf(0L) }
    LaunchedEffect(viewportCommand, pagerPageCount, hasRemoteShare) {
        val cmd = viewportCommand ?: return@LaunchedEffect
        if (cmd.sequence <= appliedViewportCommandSeq) return@LaunchedEffect
        val requestedLayout = cmd.layoutMode
        if (requestedLayout != null && requestedLayout != layoutMode) {
            layoutMode = requestedLayout
        }
        if (cmd.clearPinned) {
            pinnedParticipantId = null
            previousPrimaryId = null
        }
        val requestedPage = cmd.page
        if (requestedPage != null) {
            val rawTarget = requestedPage + if (hasRemoteShare) 1 else 0
            if (rawTarget < pagerPageCount || requestedPage == 0 || pagerPageCount > 1) {
                val targetPage = rawTarget.coerceIn(0, (pagerPageCount - 1).coerceAtLeast(0))
                if (pagerState.currentPage != targetPage) {
                    pagerState.scrollToPage(targetPage)
                }
                appliedViewportCommandSeq = cmd.sequence
            }
        } else {
            appliedViewportCommandSeq = cmd.sequence
        }
    }

    var prevGridPageSize by remember { mutableIntStateOf(gridPageSize) }
    LaunchedEffect(gridPageSize) {
        if (gridPageSize != prevGridPageSize) {
            prevGridPageSize = gridPageSize
            if (!hasRemoteShare || pagerState.currentPage > 0) {
                pagerState.scrollToPage(if (hasRemoteShare) 1 else 0)
            }
        }
    }

    LaunchedEffect(pagerPageCount) {
        if (pagerState.currentPage >= pagerPageCount) {
            pagerState.scrollToPage((pagerPageCount - 1).coerceAtLeast(0))
        }
    }

    LaunchedEffect(roomState.activeScreenShareTrackKey) {
        if (roomState.activeScreenShareTrackKey != null) {
            annotatingOnShare = false
            shareSwappedWithSpeaker = false
            draftAnnoPoints.clear()
            draftAnnoStroke = null
            draftAnnoRevision++
            if (pagerState.currentPage != 0) {
                pagerState.animateScrollToPage(0)
            }
        }
    }

    LaunchedEffect(layoutMode, effectivePinnedId) {
        if (layoutMode != MeetingLayoutMode.Grid2x2 && effectivePinnedId != null) {
            val target = gridPages.indexOfFirst { page -> page.members.any { it.identity == effectivePinnedId } }
            if (target >= 0 && (!hasRemoteShare || pagerState.currentPage > 0)) {
                pagerState.scrollToPage(target + if (hasRemoteShare) 1 else 0)
            }
        }
    }
    val usesStagePager = hasRemoteShare || gridPages.size > 1
    var pagerInteraction by remember { mutableIntStateOf(0) }
    var pagerVisible by remember { mutableStateOf(true) }
    // Keep the page controls independent of the meeting toolbar and media updates.
    LaunchedEffect(usesStagePager, pagerInteraction) {
        pagerVisible = usesStagePager
        if (usesStagePager) {
            delay(15_000L)
            pagerVisible = false
        }
    }
    val currentPagerPage = if (usesStagePager) pagerState.currentPage.coerceIn(0, (pagerPageCount - 1).coerceAtLeast(0)) else 0
    val allowAutoHideChrome = (hasRemoteShare && currentPagerPage == 0) || isLandscape
    val isSharePageZero = hasRemoteShare && currentPagerPage == 0 && !shareSwappedWithSpeaker
    val isShareDetached = hasRemoteShare && !isSharePageZero
    val memberPage = gridPages[(currentPagerPage - if (hasRemoteShare) 1 else 0).coerceIn(0, gridPages.lastIndex)]
    val handleTileDoubleTap: (ParticipantUi) -> Unit = { tapped ->
        val res = MeetingStageSelector.onTileDoubleTap(
            tapped = tapped,
            layoutMode = layoutMode,
            participants = if (layoutMode == MeetingLayoutMode.Grid2x2) participants else memberPage.members,
            currentPinnedId = pinnedParticipantId,
            currentPreviousPrimaryId = previousPrimaryId
        )
        layoutMode = res.nextLayoutMode
        pinnedParticipantId = res.nextPinnedId
        previousPrimaryId = res.nextPreviousPrimaryId
        if (res.switchedToName != null) {
            showLocalBanner(AppStrings.get(S.meeting_banner_switched_main, res.switchedToName!!))
        }
    }

    val pipParticipant = pageStage(memberPage.members).pip
    // Participant pages use the native grid's contiguous demand window even when
    // the same seats are presented as a speaker strip or a two-person PiP.
    val participantStage = !hasRemoteShare || currentPagerPage > 0
    val intentLayoutMode = if (participantStage) MeetingLayoutMode.Grid2x2 else MeetingLayoutMode.ImmersivePip
    val intentPage = if (participantStage) memberPage.demandPage else 0
    val localSeat = if (participantStage) participants.any { it.isLocal } else camEnabled
    val intentShareKey = if (isSharePageZero) remoteShareTrackKey else null
    val intentPinnedId = if (participantStage || isSharePageZero) null else effectivePinnedId
    val intentDetachedActive = isShareDetached && !voiceOnlyMode && remoteShareTrackKey != null

    LaunchedEffect(
        pagerState.isScrollInProgress,
        intentLayoutMode,
        intentPage,
        gridPageSize,
        stageWidthDpNow,
        stageHeightDpNow,
        dprNow,
        voiceOnlyMode,
        localSeat,
        participantStage,
        shareState.active,
        intentPinnedId,
        intentShareKey,
        intentDetachedActive,
        remoteShareTrackKey
    ) {
        if (!pagerState.isScrollInProgress) {
            latestViewportIntentChangedCb(
                ViewportIntentUi(
                    layoutMode = intentLayoutMode,
                    page = intentPage,
                    pageSize = gridPageSize,
                    stageWidthDp = stageWidthDpNow,
                    stageHeightDp = stageHeightDpNow,
                    devicePixelRatio = dprNow,
                    remoteVideoEnabled = !voiceOnlyMode,
                    localParticipantPresent = localSeat,
                    localScreenSharePresent = !participantStage && shareState.active,
                    pinnedParticipantId = intentPinnedId,
                    shareTrackKey = intentShareKey,
                    detachedShareActive = intentDetachedActive,
                    detachedShareWidthDp = if (intentDetachedActive) stageWidthDpNow else 0,
                    detachedShareHeightDp = if (intentDetachedActive) stageHeightDpNow else 0,
                    detachedShareTrackKey = if (intentDetachedActive) remoteShareTrackKey else null
                )
            )
        }
    }

    LaunchedEffect(allowAutoHideChrome, chromeVisible, activeSheet, annotatingOnShare, roomState.remoteControl.isActive, interactionNonce) {
        if (!allowAutoHideChrome) {
            if (!chromeVisible) chromeVisible = true
            return@LaunchedEffect
        }
        if (chromeVisible && activeSheet == null && !annotatingOnShare && !roomState.remoteControl.isActive) {
            delay(5000L)
            chromeVisible = false
        }
    }

    val sysSafeInsets = WindowInsets.statusBars
        .union(WindowInsets.navigationBars)
        .union(WindowInsets.displayCutout)
    val sysTopPx = sysSafeInsets.getTop(density).toFloat()
    val sysBottomPx = sysSafeInsets.getBottom(density).toFloat()
    val sysLeftPx = sysSafeInsets.getLeft(density, layoutDir).toFloat()
    val sysRightPx = sysSafeInsets.getRight(density, layoutDir).toFloat()

    val stageSafeInsets = StageSafeInsets(
        topPx = if (chromeVisible && topOverlayTotalPx > 0) topOverlayTotalPx.toFloat() else sysTopPx,
        bottomPx = if (chromeVisible && bottomOverlayTotalPx > 0) bottomOverlayTotalPx.toFloat() else sysBottomPx,
        leftPx = sysLeftPx,
        rightPx = sysRightPx
    )
    val padTopDp by animateDpAsState(
        targetValue = with(density) { stageSafeInsets.topPx.toDp() },
        label = "stagePadTop"
    )
    val padBottomDp by animateDpAsState(
        targetValue = with(density) { stageSafeInsets.bottomPx.toDp() },
        label = "stagePadBottom"
    )
    val padLeftDp = with(density) { sysLeftPx.toDp() }
    val padRightDp = with(density) { sysRightPx.toDp() }
    val sysTopDp = with(density) { sysTopPx.toDp() }
    val sysBottomDp = with(density) { sysBottomPx.toDp() }

    val speakerPipDockState = FloatingDockState(
        collapsed = speakerPipCollapsed,
        dockRight = speakerPipDockRight,
        yRatio = speakerPipYRatio
    )
    val updateSpeakerPipDock: (FloatingDockState) -> Unit = { next ->
        speakerPipCollapsed = next.collapsed
        speakerPipDockRight = next.dockRight
        speakerPipYRatio = next.yRatio
    }

    val isVideoEffectsOpen = activeSheet == MeetingSheet.VideoEffects
    val shouldAttachCam: (ParticipantUi) -> Boolean = { member ->
        val allowedByVoiceMode = !voiceOnlyMode || member.isLocal
        val suppressedForEffectsPreview = isVideoEffectsOpen && member.isLocal
        allowedByVoiceMode && member.cameraEnabled && !suppressedForEffectsPreview
    }

    CompositionLocalProvider(
        LocalPreferDirectVideoSurface provides roomState.frameTraceActive,
        LocalDirectSurfaceRenderedKeys provides roomState.renderedVideoTrackKeys,
    ) {
    Box(
        modifier = modifier
            .fillMaxSize()
            .testTag(CohavoraTestTags.MEETING_SCREEN)
            .pointerInput(Unit) {
                awaitPointerEventScope {
                    while (true) {
                        val event = awaitPointerEvent(PointerEventPass.Initial)
                        if (event.changes.any { it.pressed && !it.previousPressed }) pagerInteraction++
                    }
                }
            }
            .background(p.stageBg)
            .onSizeChanged { rootStageSize = it }
    ) {
        // L1/L2 base stage (full-screen fill; measured size does not change with Chrome visibility)
        Box(
            modifier = Modifier
                .fillMaxSize()
                .testTag(CohavoraTestTags.MEETING_STAGE)
                .onGloballyPositioned { coords ->
                    val bounds = coords.boundsInWindow()
                    if (bounds.width > 0f && bounds.height > 0f) {
                        onVideoStageRectChanged(
                            android.graphics.Rect(
                                bounds.left.toInt(),
                                bounds.top.toInt(),
                                bounds.right.toInt(),
                                bounds.bottom.toInt()
                            )
                        )
                    }
                }
        ) {
            if (hasRemoteShare) {
                val remoteShareKey = roomState.activeScreenShareTrackKey!!
                val shareAspect = roomState.activeScreenShareSize?.takeIf { it.isValid }?.aspectRatio ?: (16f / 9f)
                HorizontalPager(
                    state = pagerState,
                    userScrollEnabled = !annotatingOnShare && !roomState.remoteControl.isActive && !shareSwappedWithSpeaker,
                    modifier = Modifier
                        .fillMaxSize()
                        .testTag(CohavoraTestTags.MEETING_STAGE_PAGER)
                ) { page ->
                    if (page == 0) {
                        Box(modifier = Modifier.fillMaxSize()) {
                            if (!shareSwappedWithSpeaker) {
                                val interactionMode = when {
                                    roomState.remoteControl.isActive -> ShareInteractionMode.RemoteControl
                                    annotatingOnShare -> ShareInteractionMode.Annotating
                                    else -> ShareInteractionMode.Viewing
                                }
                                ZoomableShareViewportContainer(
                                    contentAspectRatio = shareAspect,
                                    interactionMode = interactionMode,
                                    resetKey = Triple(remoteShareKey, isLandscape, pagerState.settledPage != 0),
                                    badgeTopPaddingDp = (with(density) { stageSafeInsets.topPx.toDp().value.toInt() } + 8),
                                    onSingleTap = {
                                        chromeVisible = !chromeVisible
                                        interactionNonce += 1
                                    },
                                    onRemoteTap = onRemoteControlTap,
                                    onRemoteRightClick = onRemoteControlRightClick,
                                    onRemoteScroll = onRemoteControlScroll,
                                    onAnnotateDown = { nx, ny ->
                                        val pt = NormalizedPoint(nx, ny)
                                        val id = "sa-${System.currentTimeMillis()}"
                                        if (annoTool == WhiteboardTool.Laser) {
                                            AnnotationSyncBus.emitLocalLaser(pt)
                                        }
                                        val isFreehand = annoTool == WhiteboardTool.Pen ||
                                            annoTool == WhiteboardTool.Highlighter ||
                                            annoTool == WhiteboardTool.Laser
                                        draftAnnoPoints.clear()
                                        if (isFreehand) draftAnnoPoints.add(pt)
                                        draftAnnoStroke = if (isFreehand) {
                                            WhiteboardStrokeUi(id, annoTool, annoColor, 3.2f, points = emptyList())
                                        } else {
                                            WhiteboardStrokeUi(id, annoTool, annoColor, 3.2f, start = pt, end = pt)
                                        }
                                        draftAnnoRevision++
                                    },
                                    onAnnotateMove = { nx, ny ->
                                        val pt = NormalizedPoint(nx, ny)
                                        val d = draftAnnoStroke ?: return@ZoomableShareViewportContainer
                                        if (d.tool == WhiteboardTool.Laser) {
                                            AnnotationSyncBus.emitLocalLaser(pt)
                                        }
                                        if (d.tool == WhiteboardTool.Pen ||
                                            d.tool == WhiteboardTool.Highlighter ||
                                            d.tool == WhiteboardTool.Laser
                                        ) {
                                            draftAnnoPoints.add(pt)
                                            draftAnnoRevision++
                                        } else {
                                            draftAnnoStroke = d.copy(end = pt)
                                        }
                                    },
                                    onAnnotateUp = {
                                        val d = draftAnnoStroke
                                        if (d != null) {
                                            val isFreehand = d.tool == WhiteboardTool.Pen ||
                                                d.tool == WhiteboardTool.Highlighter ||
                                                d.tool == WhiteboardTool.Laser
                                            if (d.tool == WhiteboardTool.Laser) {
                                                AnnotationSyncBus.emitLocalLaser(null)
                                            } else {
                                                val finalized = if (isFreehand) d.copy(points = draftAnnoPoints.toList()) else d
                                                AnnotationSyncBus.addLocalStroke(finalized)
                                            }
                                        }
                                        draftAnnoPoints.clear()
                                        draftAnnoStroke = null
                                        draftAnnoRevision++
                                    },
                                    onAnnotateCancel = {
                                        AnnotationSyncBus.emitLocalLaser(null)
                                        draftAnnoPoints.clear()
                                        draftAnnoStroke = null
                                        draftAnnoRevision++
                                    },
                                    videoContent = {
                                        NativeVideoSurfaceView(
                                            trackKey = remoteShareKey,
                                            onSurfaceAvailable = onAttachSurface,
                                            onSurfaceResized = onResizeSurface,
                                            onSurfaceDestroyed = onDetachSurface,
                                            modifier = Modifier.fillMaxSize()
                                        )
                                    },
                                    transformedOverlay = { _, transform ->
                                        ShareAnnotationCanvas(
                                            strokes = annoStrokes,
                                            draftStroke = draftAnnoStroke,
                                            laserPoint = annoLaser,
                                            contentAspectRatio = shareAspect,
                                            transform = transform,
                                            draftPointsOverride = draftAnnoPoints,
                                            draftRevision = draftAnnoRevision
                                        )
                                    },
                                    modifier = Modifier.fillMaxSize()
                                )
                            } else if (overlaySpeaker != null) {
                                Box(
                                    modifier = Modifier
                                        .fillMaxSize()
                                        .pointerInput(Unit) {
                                            detectTapGestures(
                                                onTap = {
                                                    chromeVisible = !chromeVisible
                                                    interactionNonce += 1
                                                },
                                                onDoubleTap = { shareSwappedWithSpeaker = false }
                                            )
                                        }
                                ) {
                                    VideoTileCard(
                                        participant = overlaySpeaker,
                                        trackKeyOverride = overlaySpeaker.cameraTrackKey,
                                        attachSurface = pagerState.currentPage == 0 &&
                                            !pagerState.isScrollInProgress &&
                                            shouldAttachCam(overlaySpeaker),
                                        localCameraGeometry = roomState.localCameraGeometry,
                                        mirrorLocalCamera = mirrorLocalFrontCamera && overlaySpeaker.isLocal,
                                        onAttachSurface = onAttachSurface,
                                        onResizeSurface = onResizeSurface,
                                        onDetachSurface = onDetachSurface,
                                        modifier = Modifier.fillMaxSize()
                                    )
                                }
                            }

                            // L4 persistent lightweight sharing indicator pill (kept visible even when control chrome is hidden)
                            Row(
                                modifier = Modifier
                                    .align(Alignment.TopStart)
                                    .padding(
                                        top = (if (chromeVisible) padTopDp else sysTopDp) + 6.dp,
                                        start = padLeftDp + 12.dp
                                    )
                                    .clip(RoundedCornerShape(999.dp))
                                    .background(Color(0xB80F172A))
                                    .border(1.dp, Color(0x2EFFFFFF), RoundedCornerShape(999.dp))
                                    .clickable {
                                        if (shareSwappedWithSpeaker) {
                                            shareSwappedWithSpeaker = false
                                        } else {
                                            chromeVisible = !chromeVisible
                                            interactionNonce += 1
                                        }
                                    }
                                    .padding(horizontal = 10.dp, vertical = 5.dp),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(5.dp)
                            ) {
                                Box(
                                    modifier = Modifier
                                        .size(7.dp)
                                        .clip(CircleShape)
                                        .background(Color(0xFF4ADE80))
                                )
                                Text(
                                    text = if (shareSwappedWithSpeaker) {
                                        tr(S.meeting_share_pill_speaker_swapped)
                                    } else {
                                        val sharerName = remoteSharer?.displayName ?: tr(S.meeting_participant_fallback)
                                        tr(S.meeting_share_pill_viewing, sharerName)
                                    },
                                    color = Color.White,
                                    fontSize = 11.sp,
                                    fontWeight = FontWeight.Medium,
                                    maxLines = 1
                                )
                                if (voiceOnlyMode) {
                                    Text(
                                        text = tr(S.meeting_share_pill_voice_mode),
                                        color = Color(0xFF7DD3FC),
                                        fontSize = 10.5.sp,
                                        fontWeight = FontWeight.Bold
                                    )
                                }
                            }

                            // Active remote-control banner
                            if (roomState.remoteControl.isActive) {
                                val rc = roomState.remoteControl
                                val rcText = when (rc.phase) {
                                    RemoteControlPhase.Requesting, RemoteControlPhase.AwaitingActivation ->
                                        tr(S.meeting_rc_status_with_peer, rc.phase.label, rc.peerDisplayName)
                                    RemoteControlPhase.Controlling -> if (rc.inputPaused) {
                                        tr(S.meeting_rc_paused_waiting, rc.peerDisplayName)
                                    } else {
                                        tr(S.meeting_rc_controlling_hint, rc.peerDisplayName)
                                    }
                                    RemoteControlPhase.Idle -> ""
                                }
                                Row(
                                    modifier = Modifier
                                        .align(Alignment.TopCenter)
                                        .padding(
                                            top = (if (chromeVisible) padTopDp else sysTopDp) + 38.dp,
                                            start = padLeftDp + 12.dp,
                                            end = padRightDp + 12.dp
                                        )
                                        .clip(RoundedCornerShape(999.dp))
                                        .background(if (rc.inputPaused) Color(0xD978350F) else Color(0xD9064E3B))
                                        .border(1.dp, Color(0x38FFFFFF), RoundedCornerShape(999.dp))
                                        .padding(horizontal = 12.dp, vertical = 5.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                                ) {
                                    Text(rcText, color = Color.White, fontSize = 11.sp, fontWeight = FontWeight.SemiBold, maxLines = 1, overflow = TextOverflow.Ellipsis)
                                    Box(
                                        modifier = Modifier
                                            .clip(RoundedCornerShape(999.dp))
                                            .background(Color(0xFFDC2626))
                                            .clickable(onClick = onStopRemoteControl)
                                            .padding(horizontal = 8.dp, vertical = 3.dp)
                                    ) {
                                        Text(tr(S.meeting_stop), color = Color.White, fontSize = 10.5.sp, fontWeight = FontWeight.Bold)
                                    }
                                }
                            }

                            // Annotation toolbar
                            if (annotatingOnShare && !shareSwappedWithSpeaker) {
                                ShareAnnotationToolbar(
                                    activeTool = annoTool,
                                    activeColor = annoColor,
                                    onSelectTool = { annoTool = it },
                                    onSelectColor = { annoColor = it },
                                    onUndo = { AnnotationSyncBus.undoLocal() },
                                    onClear = { AnnotationSyncBus.clearLocal() },
                                    onExit = {
                                        annotatingOnShare = false
                                        draftAnnoPoints.clear()
                                        draftAnnoStroke = null
                                        draftAnnoRevision++
                                        AnnotationSyncBus.emitLocalLaser(null)
                                    },
                                    modifier = Modifier
                                        .align(Alignment.BottomCenter)
                                        .padding(
                                            bottom = (if (chromeVisible) padBottomDp else sysBottomDp) + 12.dp,
                                            start = 10.dp,
                                            end = 10.dp
                                        )
                                )
                            }
                        }
                    } else {
                        val gridItems = gridPages[(page - 1).coerceIn(0, gridPages.lastIndex)].members
                        val selection = pageStage(gridItems)
                        Box(
                            modifier = Modifier
                                .fillMaxSize()
                                .padding(
                                    top = padTopDp + 6.dp,
                                    bottom = padBottomDp + 24.dp,
                                    start = padLeftDp + 10.dp,
                                    end = padRightDp + 10.dp
                                )
                                .pointerInput(Unit) {
                                    detectTapGestures(onTap = {
                                        chromeVisible = !chromeVisible
                                        interactionNonce += 1
                                    })
                                }
                        ) {
                            MeetingParticipantLayoutStage(
                                layoutMode = layoutMode,
                                primaryParticipant = selection.primary,
                                secondaryParticipants = selection.secondary,
                                gridItems = gridItems,
                                sidebarLimit = sidebarLimit,
                                isLandscape = isLandscape,
                                shouldAttachCam = { member ->
                                    pagerState.currentPage == page &&
                                        !pagerState.isScrollInProgress &&
                                        shouldAttachCam(member)
                                },
                                localCameraGeometry = roomState.localCameraGeometry,
                                mirrorLocalFrontCamera = mirrorLocalFrontCamera,
                                onTileDoubleTap = handleTileDoubleTap,
                                onAttachSurface = onAttachSurface,
                                onResizeSurface = onResizeSurface,
                                onDetachSurface = onDetachSurface
                            )

                            if (gridPages.size > 1) {
                                GridPagerIndicatorPill(
                                    visible = pagerVisible,
                                    currentPage = page - 1,
                                    totalPages = gridPages.size,
                                    onSelectPage = { targetGridPage ->
                                        pagerInteraction++
                                        coroutineScope.launch {
                                            pagerState.animateScrollToPage((targetGridPage + 1).coerceIn(1, pagerPageCount - 1))
                                        }
                                    },
                                    modifier = Modifier
                                        .align(Alignment.BottomCenter)
                                        .padding(bottom = 44.dp)
                                )
                            }

                            // Tap-to-return-to-share pill retained on the participant grid page
                            Box(
                                modifier = Modifier
                                    .align(Alignment.BottomCenter)
                                    .padding(bottom = 8.dp)
                                    .clip(RoundedCornerShape(999.dp))
                                    .testTag(CohavoraTestTags.MEETING_REMOTE_SHARE_BANNER)
                                    .background(Color(0xD90F172A))
                                    .border(1.dp, Color(0x3858B4FF), RoundedCornerShape(999.dp))
                                    .clickable {
                                        coroutineScope.launch { pagerState.animateScrollToPage(0) }
                                    }
                                    .padding(horizontal = 14.dp, vertical = 7.dp)
                            ) {
                                val sharerName = remoteSharer?.displayName ?: tr(S.meeting_participant_fallback)
                                Text(
                                    text = tr(S.meeting_share_banner_returning, sharerName),
                                    color = Color(0xFF7DD3FC),
                                    fontSize = 11.5.sp,
                                    fontWeight = FontWeight.SemiBold
                                )
                            }
                        }
                    }
                }
            } else {
                // No remote screen share: keep standard layout mode rendered within safe insets
                val showMinimalLocalShareStage = shareState.active && participants.size <= 1 && !camEnabled
                Box(
                    modifier = Modifier
                        .fillMaxSize()
                        .padding(
                            top = padTopDp + 4.dp,
                            bottom = padBottomDp + 4.dp,
                            start = padLeftDp + 10.dp,
                            end = padRightDp + 10.dp
                        )
                        .pointerInput(isLandscape) {
                            if (!isLandscape) return@pointerInput
                            detectTapGestures(onTap = {
                                chromeVisible = !chromeVisible
                                interactionNonce += 1
                            })
                        }
                ) {
                    if (showMinimalLocalShareStage) {
                        val localMember = participants.firstOrNull { it.isLocal }
                        Box(
                            modifier = Modifier
                                .fillMaxSize()
                                .testTag(CohavoraTestTags.MEETING_LOCAL_SHARE_STAGE)
                                .clip(RoundedCornerShape(18.dp))
                                .background(Color(0xFF21242B)),
                            contentAlignment = Alignment.Center
                        ) {
                            Column(
                                horizontalAlignment = Alignment.CenterHorizontally,
                                verticalArrangement = Arrangement.spacedBy(10.dp)
                            ) {
                                val meLabel = tr(S.meeting_me_short)
                                AvatarCircle(
                                    initials = localMember?.shortName ?: meLabel,
                                    backgroundColor = Color(localMember?.accentHex ?: 0xFFE67E22),
                                    size = 38.dp
                                )
                                Row(
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(5.dp)
                                ) {
                                    Icon(
                                        if (micEnabled) Icons.Rounded.Mic else Icons.Rounded.MicOff,
                                        contentDescription = null,
                                        tint = if (micEnabled) Color.White else Color(0xFFFF6B78),
                                        modifier = Modifier.size(16.dp)
                                    )
                                    Text(
                                        // Strip localized local-participant suffix across live language switches.
                                        text = localMember?.displayName
                                            ?.removeSuffix(" ($meLabel)")
                                            ?.removeSuffix(" (Me)")
                                            ?.removeSuffix(" (\u6211)")
                                            ?: meLabel,
                                        color = Color(0xFFE5E7EB),
                                        fontSize = 14.sp,
                                        fontWeight = FontWeight.Medium
                                    )
                                }
                                val localContentHidden = !shareState.capturedContentVisible && !shareState.paused
                                Text(
                                    text = tr(
                                        when {
                                            shareState.paused -> S.meeting_local_share_paused
                                            localContentHidden -> S.meeting_local_share_content_hidden
                                            else -> S.meeting_local_share_active
                                        }
                                    ),
                                    color = if (localContentHidden) Color(0xFFFCD34D) else Color(0xFF9CA3AF),
                                    fontSize = 11.5.sp
                                )
                            }
                        }
                    } else if (participants.isEmpty()) {
                        Box(modifier = Modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
                            Text(roomState.connectionState.label, color = Color(0xB3FFFFFF), fontSize = 14.sp)
                        }
                    } else if (gridPages.size > 1) {
                        Box(modifier = Modifier.fillMaxSize()) {
                            HorizontalPager(
                                state = pagerState,
                                modifier = Modifier
                                    .fillMaxSize()
                                    .testTag(CohavoraTestTags.MEETING_STAGE_PAGER)
                            ) { page ->
                                val pageItems = gridPages[page.coerceIn(0, gridPages.lastIndex)].members
                                val selection = pageStage(pageItems)
                                MeetingParticipantLayoutStage(
                                    layoutMode = layoutMode,
                                    primaryParticipant = selection.primary,
                                    secondaryParticipants = selection.secondary,
                                    gridItems = pageItems,
                                    sidebarLimit = sidebarLimit,
                                    isLandscape = isLandscape,
                                    shouldAttachCam = { member ->
                                        pagerState.currentPage == page &&
                                            !pagerState.isScrollInProgress &&
                                            shouldAttachCam(member)
                                    },
                                    localCameraGeometry = roomState.localCameraGeometry,
                                    mirrorLocalFrontCamera = mirrorLocalFrontCamera,
                                    onTileDoubleTap = handleTileDoubleTap,
                                    onAttachSurface = onAttachSurface,
                                    onResizeSurface = onResizeSurface,
                                    onDetachSurface = onDetachSurface
                                )
                            }
                            GridPagerIndicatorPill(
                                visible = pagerVisible,
                                currentPage = currentPagerPage,
                                totalPages = gridPages.size,
                                onSelectPage = { targetPage ->
                                    pagerInteraction++
                                    coroutineScope.launch {
                                        pagerState.animateScrollToPage(targetPage.coerceIn(0, gridPages.lastIndex))
                                    }
                                },
                                modifier = Modifier
                                    .align(Alignment.BottomCenter)
                                    .padding(bottom = 10.dp)
                            )
                        }
                    } else {
                        val singleStage = pageStage(gridPages.first().members)
                        MeetingParticipantLayoutStage(
                            layoutMode = layoutMode,
                            primaryParticipant = singleStage.primary,
                            secondaryParticipants = singleStage.secondary,
                            gridItems = gridPages.first().members,
                            sidebarLimit = sidebarLimit,
                            isLandscape = isLandscape,
                            shouldAttachCam = { shouldAttachCam(it) },
                            localCameraGeometry = roomState.localCameraGeometry,
                            mirrorLocalFrontCamera = mirrorLocalFrontCamera,
                            onTileDoubleTap = handleTileDoubleTap,
                            onAttachSurface = onAttachSurface,
                            onResizeSurface = onResizeSurface,
                            onDetachSurface = onDetachSurface
                        )
                    }
                }
            }
        }

        // L3 in-meeting floating overlay layer: speaker PiP + local screen-share control bar (subscribing uniformly to stageSafeInsets)
        if (hasRemoteShare && currentPagerPage == 0) {
            val remoteShareKey = roomState.activeScreenShareTrackKey
            if (shareSwappedWithSpeaker && remoteShareKey != null) {
                val sharerName = remoteSharer?.displayName ?: tr(S.meeting_participant_fallback)
                DraggableSpeakerPip(
                    title = tr(S.meeting_share_pip_title, sharerName),
                    shortName = remoteSharer?.shortName ?: tr(S.meeting_share_pip_short),
                    accentHex = remoteSharer?.accentHex ?: 0xFF0969DA,
                    audioMuted = remoteSharer?.audioMuted ?: false,
                    speaking = remoteSharer?.speaking ?: false,
                    videoTrackKey = remoteShareKey,
                    attachSurface = pagerState.currentPage == 0 && !pagerState.isScrollInProgress,
                    isLandscape = isLandscape,
                    dockState = speakerPipDockState,
                    stageSize = rootStageSize,
                    safeInsets = stageSafeInsets,
                    onDockStateChanged = updateSpeakerPipDock,
                    onDoubleTap = { shareSwappedWithSpeaker = false },
                    onAttachSurface = onAttachSurface,
                    onResizeSurface = onResizeSurface,
                    onDetachSurface = onDetachSurface
                )
            } else if (!voiceOnlyMode && overlaySpeaker != null) {
                DraggableSpeakerPip(
                    title = overlaySpeaker.displayName,
                    shortName = overlaySpeaker.shortName,
                    accentHex = overlaySpeaker.accentHex,
                    audioMuted = overlaySpeaker.audioMuted,
                    speaking = overlaySpeaker.speaking,
                    videoTrackKey = overlaySpeaker.cameraTrackKey,
                    attachSurface = pagerState.currentPage == 0 &&
                        !pagerState.isScrollInProgress &&
                        shouldAttachCam(overlaySpeaker),
                    isLandscape = isLandscape,
                    dockState = speakerPipDockState,
                    stageSize = rootStageSize,
                    safeInsets = stageSafeInsets,
                    onDockStateChanged = updateSpeakerPipDock,
                    cameraPreviewGeometry = if (overlaySpeaker.isLocal) roomState.localCameraGeometry else null,
                    mirrorHorizontal = overlaySpeaker.isLocal && mirrorLocalFrontCamera,
                    onDoubleTap = {
                        shareSwappedWithSpeaker = true
                        annotatingOnShare = false
                        chromeVisible = true
                    },
                    onAttachSurface = onAttachSurface,
                    onResizeSurface = onResizeSurface,
                    onDetachSurface = onDetachSurface
                )
            }
        } else if ((!hasRemoteShare || currentPagerPage > 0) &&
            !(shareState.active && participants.size <= 1 && !camEnabled) &&
            layoutMode == MeetingLayoutMode.ImmersivePip &&
            pipParticipant != null &&
            !voiceOnlyMode
        ) {
            DraggableSpeakerPip(
                title = pipParticipant.displayName,
                shortName = pipParticipant.shortName,
                accentHex = pipParticipant.accentHex,
                audioMuted = pipParticipant.audioMuted,
                speaking = pipParticipant.speaking,
                videoTrackKey = pipParticipant.cameraTrackKey,
                attachSurface = !pagerState.isScrollInProgress &&
                    shouldAttachCam(pipParticipant),
                isLandscape = isLandscape,
                dockState = speakerPipDockState,
                stageSize = rootStageSize,
                safeInsets = stageSafeInsets,
                onDockStateChanged = updateSpeakerPipDock,
                cameraPreviewGeometry = if (pipParticipant.isLocal) roomState.localCameraGeometry else null,
                mirrorHorizontal = pipParticipant.isLocal && mirrorLocalFrontCamera,
                onDoubleTap = { handleTileDoubleTap(pipParticipant) },
                onAttachSurface = onAttachSurface,
                onResizeSurface = onResizeSurface,
                onDetachSurface = onDetachSurface
            )
        }

        if (shareState.active) {
            ScreenShareFloatingControlBar(
                shareState = shareState,
                stageSize = rootStageSize,
                onStopShare = onStopScreenShare,
                onToggleAnnotation = onToggleCrossAppAnnotation,
                annotationRunning = annotationOverlayRunning,
                onToggleShareAudio = ::handleToggleShareAudioClick,
                dockState = shareFloatingDockState,
                safeInsets = stageSafeInsets,
                onDockStateChanged = onUpdateShareFloatingDockState
            )
            if (shareState.paused) {
                Box(
                    modifier = Modifier
                        .align(Alignment.BottomCenter)
                        .padding(bottom = padBottomDp + 14.dp)
                        .clip(RoundedCornerShape(999.dp))
                        .testTag(CohavoraTestTags.MEETING_SHARE_PAUSED_BANNER)
                        .background(Color(0xD978350F))
                        .border(1.dp, Color(0xFFF59E0B), RoundedCornerShape(999.dp))
                        .clickable(onClick = onTogglePauseShare)
                        .padding(horizontal = 14.dp, vertical = 7.dp)
                ) {
                    Text(
                        text = tr(
                            if (shareState.pausedBySystemCall) {
                                S.meeting_share_paused_call_banner
                            } else {
                                S.meeting_share_paused_banner
                            }
                        ),
                        color = Color(0xFFFEF3C7),
                        fontSize = 11.5.sp,
                        fontWeight = FontWeight.SemiBold
                    )
                }
            } else if (!shareState.capturedContentVisible) {
                Box(
                    modifier = Modifier
                        .align(Alignment.BottomCenter)
                        .padding(bottom = padBottomDp + 14.dp)
                        .clip(RoundedCornerShape(999.dp))
                        .background(Color(0xD978350F))
                        .border(1.dp, Color(0xFFF59E0B), RoundedCornerShape(999.dp))
                        .clickable { activeSheet = MeetingSheet.ActiveShareControl }
                        .padding(horizontal = 14.dp, vertical = 7.dp)
                ) {
                    Text(
                        text = tr(S.meeting_share_top_hidden_banner),
                        color = Color(0xFFFEF3C7),
                        fontSize = 11.5.sp,
                        fontWeight = FontWeight.SemiBold
                    )
                }
            }
        }

        // Bottom-right quick action FAB group (Annotation / Remote Control / Orientation Toggle)
        AnimatedVisibility(
            visible = chromeVisible && (hasRemoteShare || isLandscape) && !annotatingOnShare,
            enter = fadeIn(),
            exit = fadeOut(),
            modifier = Modifier
                .align(Alignment.BottomEnd)
                .padding(end = padRightDp + 12.dp, bottom = padBottomDp + 14.dp)
        ) {
            Column(
                horizontalAlignment = Alignment.End,
                verticalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                if (hasRemoteShare && currentPagerPage == 0 && !shareSwappedWithSpeaker) {
                    Row(
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        val rcActive = roomState.remoteControl.isActive
                        Surface(
                            shape = CircleShape,
                            color = if (rcActive) Color(0xFF059669) else Color(0xD9121924),
                            border = BorderStroke(1.dp, Color(0x33FFFFFF)),
                            shadowElevation = 6.dp,
                            modifier = Modifier
                                .size(40.dp)
                                .clickable {
                                    interactionNonce += 1
                                    if (rcActive) onStopRemoteControl() else onRequestRemoteControl()
                                }
                        ) {
                            Box(contentAlignment = Alignment.Center) {
                                Icon(
                                    imageVector = if (rcActive) Icons.Rounded.Close else Icons.Rounded.OpenWith,
                                    contentDescription = tr(if (rcActive) S.meeting_rc_stop_desc else S.meeting_rc_request_desc),
                                    tint = Color.White,
                                    modifier = Modifier.size(18.dp)
                                )
                            }
                        }
                        Surface(
                            shape = CircleShape,
                            color = Color(0xD9121924),
                            border = BorderStroke(1.dp, Color(0x33FFFFFF)),
                            shadowElevation = 6.dp,
                            modifier = Modifier
                                .size(40.dp)
                                .clickable {
                                    interactionNonce += 1
                                    if (roomState.remoteControl.isActive) onStopRemoteControl()
                                    annotatingOnShare = true
                                }
                        ) {
                            Box(contentAlignment = Alignment.Center) {
                                Icon(
                                    imageVector = Icons.Rounded.Edit,
                                    contentDescription = tr(S.meeting_anno_on_share_desc),
                                    tint = Color.White,
                                    modifier = Modifier.size(18.dp)
                                )
                            }
                        }
                    }
                }
                Surface(
                    shape = CircleShape,
                    color = Color(0xD9121924),
                    border = BorderStroke(1.dp, Color(0x33FFFFFF)),
                    shadowElevation = 6.dp,
                    modifier = Modifier
                        .size(42.dp)
                        .testTag(CohavoraTestTags.MEETING_ROTATE_BTN)
                        .clickable {
                            interactionNonce += 1
                            onToggleOrientation()
                        }
                ) {
                    Box(contentAlignment = Alignment.Center) {
                        Icon(
                            imageVector = Icons.Rounded.ScreenRotation,
                            contentDescription = tr(if (isLandscape) S.meeting_switch_portrait_desc else S.meeting_switch_landscape_desc),
                            tint = Color.White,
                            modifier = Modifier.size(20.dp)
                        )
                    }
                }
            }
        }

        // L4 touch-transparent Danmaku stage overlay (respects safe top inset, passes double-tap zoom/pan/RC through)
        if (!isInPipMode) {
            DanmakuStageOverlay(
                danmakuState = danmakuState,
                onViewportChanged = onDanmakuViewportChanged,
                onPruneExpired = onPruneExpiredDanmaku,
                safeTopInset = padTopDp + 4.dp,
                modifier = Modifier.fillMaxSize()
            )
        }

        // L5 collapsible top Overlay Chrome
        AnimatedVisibility(
            visible = chromeVisible,
            enter = fadeIn() + slideInVertically { -it / 2 },
            exit = fadeOut() + slideOutVertically { -it / 2 },
            modifier = Modifier.align(Alignment.TopCenter)
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .windowInsetsPadding(
                        WindowInsets.statusBars.union(WindowInsets.displayCutout.only(WindowInsetsSides.Top + WindowInsetsSides.Horizontal))
                    )
                    .onSizeChanged { topOverlayTotalPx = it.height }
            ) {
                Surface(
                    modifier = Modifier
                        .fillMaxWidth()
                        .testTag(CohavoraTestTags.MEETING_TOP_BAR),
                    color = Color(0xDA101721)
                ) {
                    Row(
                        modifier = Modifier.heightIn(min = 46.dp).padding(horizontal = 10.dp, vertical = 3.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        val copyableMeetingCode = roomState.meetingCode.ifBlank { roomState.meetingId }.trim()
                        Column(
                            modifier = Modifier
                                .weight(1f)
                                .clip(RoundedCornerShape(10.dp))
                                .clickable(
                                    enabled = copyableMeetingCode.isNotBlank(),
                                    onClickLabel = tr(S.meeting_copy_code_action)
                                ) {
                                    interactionNonce += 1
                                    val copied = runCatching {
                                        val cm = context.getSystemService(Context.CLIPBOARD_SERVICE) as? ClipboardManager
                                            ?: return@runCatching false
                                        cm.setPrimaryClip(
                                            ClipData.newPlainText(
                                                AppStrings.get(S.meeting_code_clip_label),
                                                copyableMeetingCode
                                            )
                                        )
                                        true
                                    }.getOrDefault(false)
                                    if (copied) {
                                        Toast.makeText(
                                            context,
                                            AppStrings.get(S.meeting_copied_code_toast, copyableMeetingCode),
                                            Toast.LENGTH_SHORT
                                        ).show()
                                    }
                                }
                        ) {
                            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(5.dp)) {
                                Icon(Icons.Rounded.Shield, contentDescription = null, tint = shieldTint, modifier = Modifier.size(14.dp))
                                Text(
                                    roomState.meetingTitle,
                                    color = Color.White,
                                    fontWeight = FontWeight.Bold,
                                    fontSize = 12.5.sp,
                                    lineHeight = 16.sp,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis,
                                    modifier = Modifier.weight(1f, fill = false).testTag(CohavoraTestTags.MEETING_TITLE)
                                )
                                if (raisedHandCount > 0) {
                                    Text(
                                        "✋ $raisedHandCount",
                                        color = Color(0xFFFBBF24), fontSize = 10.sp, lineHeight = 14.sp, maxLines = 1,
                                        modifier = Modifier.clickable(
                                            onClickLabel = tr(S.meeting_raised_hand_count, raisedHandCount)
                                        ) { activeSheet = MeetingSheet.Participants }
                                    )
                                }
                            }
                            Row(
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(5.dp)
                            ) {
                                val connected = roomState.connectionState == RoomConnectionBannerState.Connected
                                MeetingSubtitleText(
                                    meetingCode = copyableMeetingCode.takeUnless {
                                        roomState.meetingTitle.filterNot(Char::isWhitespace)
                                            .contains(it.filterNot(Char::isWhitespace))
                                    }.orEmpty(),
                                    connectionLabel = if (connected) "" else roomState.connectionState.label,
                                    fallbackElapsedSeconds = roomState.elapsedSeconds,
                                    liveTickerFlow = liveTickerFlow,
                                    modifier = Modifier.weight(1f, fill = false).testTag(CohavoraTestTags.MEETING_SUBTITLE)
                                )
                                if (showNetworkHud && connected) {
                                    MeetingTopQosPill(
                                        fallbackQos = roomState.qosMetrics,
                                        liveTickerFlow = liveTickerFlow,
                                        onClick = { activeSheet = MeetingSheet.Telemetry }
                                    )
                                }
                            }
                        }
                        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                            if (shareState.active) {
                                val shareContentHidden = !shareState.capturedContentVisible && !shareState.paused
                                val shareWarningVisual = shareState.paused || shareContentHidden
                                Row(
                                    modifier = Modifier
                                        .clip(RoundedCornerShape(999.dp))
                                        .testTag(CohavoraTestTags.MEETING_SHARE_STATUS_PILL)
                                        .semantics {
                                            stateDescription = when {
                                                shareState.paused -> "paused"
                                                shareContentHidden -> "hidden"
                                                else -> "active"
                                            }
                                        }
                                        .background(if (shareWarningVisual) Color(0xCC92400E) else Color(0xCC065F46))
                                        .clickable { activeSheet = MeetingSheet.ActiveShareControl }
                                        .padding(horizontal = 8.dp, vertical = 5.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(4.dp)
                                ) {
                                    Box(
                                        modifier = Modifier
                                            .size(7.dp)
                                            .clip(CircleShape)
                                            .background(if (shareWarningVisual) Color(0xFFFCD34D) else Color(0xFF34D399))
                                    )
                                    Text(
                                        text = tr(
                                            when {
                                                shareState.paused -> S.meeting_top_share_paused
                                                shareContentHidden -> S.meeting_share_status_content_hidden
                                                else -> S.meeting_top_share_active
                                            }
                                        ),
                                        color = Color.White,
                                        fontSize = 10.sp,
                                        fontWeight = FontWeight.Bold
                                    )
                                }
                            }
                            if (recordingOn) {
                                MeetingTopRecordingBadge(
                                    fallbackSeconds = roomState.localRecordingSeconds,
                                    liveTickerFlow = liveTickerFlow,
                                    onClick = onToggleLocalRecording
                                )
                            }
                            if (canEnterPip) {
                                TopBarIconPill(
                                    icon = Icons.Rounded.PictureInPictureAlt,
                                    desc = tr(S.meeting_pip_desc),
                                    onClick = onEnterPip
                                )
                            }
                            if (camEnabled) {
                                TopBarIconPill(
                                    icon = Icons.Rounded.Cameraswitch,
                                    desc = tr(S.meeting_switch_camera_desc),
                                    onClick = onSwitchCamera
                                )
                            }
                            TopBarIconPill(
                                icon = if (hasRemoteShare && currentPagerPage == 0) {
                                    Icons.Rounded.GridView
                                } else if (layoutMode == MeetingLayoutMode.Grid2x2) {
                                    Icons.AutoMirrored.Rounded.ViewQuilt
                                } else {
                                    Icons.Rounded.GridView
                                },
                                desc = tr(S.meeting_switch_layout_desc)
                            ) {
                                interactionNonce += 1
                                if (hasRemoteShare && currentPagerPage == 0) {
                                    showLocalBanner(AppStrings.get(S.meeting_banner_member_view, layoutMode.label))
                                    coroutineScope.launch { pagerState.animateScrollToPage(1) }
                                } else {
                                    val next = MeetingStageSelector.nextLayoutMode(layoutMode)
                                    layoutMode = next
                                    showLocalBanner(AppStrings.get(S.meeting_banner_switched_layout, next.label))
                                }
                            }
                            Box(
                                modifier = Modifier
                                    .clip(RoundedCornerShape(999.dp))
                                    .testTag(CohavoraTestTags.MEETING_LEAVE_BTN)
                                    .background(Color(0xFFDC2626))
                                    .clickable(enabled = !endingMeetingBusy) {
                                        if (canEndMeetingForAll) {
                                            activeSheet = MeetingSheet.LeaveConfirm
                                        } else {
                                            onLeaveMeeting()
                                        }
                                    }
                                    .padding(horizontal = 9.dp, vertical = 4.dp)
                            ) {
                                Text(tr(if (endingMeetingBusy) S.meeting_ending else S.meeting_leave), color = Color.White, fontSize = 11.sp, fontWeight = FontWeight.Bold)
                            }
                        }
                    }
                }

                if (roomState.audioInterrupted && !suppressPrivacyBanners) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 14.dp, vertical = 3.dp)
                            .clip(RoundedCornerShape(12.dp))
                            .background(Color(0xD978350F))
                            .border(1.dp, Color(0xFFF59E0B), RoundedCornerShape(12.dp))
                            .padding(horizontal = 12.dp, vertical = 6.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        Text(
                            text = roomState.audioInterruptionLabel ?: tr(S.meeting_audio_interrupted_fallback),
                            color = Color(0xFFFEF3C7),
                            fontSize = 11.sp,
                            fontWeight = FontWeight.SemiBold,
                            modifier = Modifier.weight(1f),
                            maxLines = 2,
                            overflow = TextOverflow.Ellipsis
                        )
                        Spacer(Modifier.width(8.dp))
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(999.dp))
                                .background(Color(0x33FFFFFF))
                                .clickable { onToggleMic(true) }
                                .padding(horizontal = 9.dp, vertical = 4.dp)
                        ) {
                            Text(tr(S.meeting_restore_mic), color = Color.White, fontSize = 10.5.sp, fontWeight = FontWeight.Bold)
                        }
                    }
                }

                val networkHint = if (roomState.connectionState == RoomConnectionBannerState.Connected) {
                    when (roomState.systemNetworkHint) {
                        SystemNetworkHint.None -> null
                        SystemNetworkHint.Missing -> tr(S.meeting_network_missing)
                        SystemNetworkHint.Changed -> tr(S.meeting_network_changed)
                        SystemNetworkHint.AvailableAgain -> tr(S.meeting_network_available)
                    }
                } else null
                val roomBanner = roomState.bannerMessage ?: localBanner
                val handNotice = if (roomBanner == null) raisedHandNotice else null
                val visibleBanner = if (suppressPrivacyBanners) null else (roomBanner ?: handNotice ?: audioDeviceNotice ?: networkHint)
                visibleBanner?.let { tip ->
                    Box(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 14.dp, vertical = 2.dp)
                            .clip(RoundedCornerShape(999.dp))
                            .background(Color(0xCC1E293B))
                            .then(when {
                                handNotice != null -> Modifier.clickable {
                                    raisedHandNotice = null
                                    activeSheet = MeetingSheet.Participants
                                }
                                roomBanner != null -> Modifier.clickable {
                                    localBanner = null
                                    onClearBanner()
                                }
                                else -> Modifier
                            })
                            .padding(horizontal = 12.dp, vertical = 4.dp)
                    ) {
                        Text(tip, color = Color(0xFF7DD3FC), fontSize = 11.sp)
                    }
                }
            }
        }

        // L5 collapsible bottom Overlay Chrome (page indicator dots + caption bar + control Dock)
        AnimatedVisibility(
            visible = chromeVisible,
            enter = fadeIn() + slideInVertically { it / 2 },
            exit = fadeOut() + slideOutVertically { it / 2 },
            modifier = Modifier.align(Alignment.BottomCenter)
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .windowInsetsPadding(
                        WindowInsets.navigationBars.union(WindowInsets.displayCutout.only(WindowInsetsSides.Bottom + WindowInsetsSides.Horizontal))
                    )
                    .onSizeChanged { bottomOverlayTotalPx = it.height },
                horizontalAlignment = Alignment.CenterHorizontally
            ) {
                if (pagerVisible && hasRemoteShare && pagerPageCount in 2..12) {
                    Row(
                        modifier = Modifier
                            .padding(bottom = 4.dp)
                            .clip(RoundedCornerShape(999.dp))
                            .background(Color(0x88000000))
                            .padding(horizontal = 10.dp, vertical = 4.dp),
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        repeat(pagerPageCount) { idx ->
                            val selected = pagerState.currentPage == idx
                            Box(
                                modifier = Modifier
                                    .size(width = if (selected) 16.dp else 6.dp, height = 6.dp)
                                    .clip(CircleShape)
                                    .background(
                                        if (selected) {
                                            if (idx == 0) Color(0xFF4ADE80) else Color.White
                                        } else {
                                            Color(0x66FFFFFF)
                                        }
                                    )
                                    .clickable {
                                        interactionNonce += 1
                                        coroutineScope.launch { pagerState.animateScrollToPage(idx) }
                                    }
                            )
                        }
                    }
                }

                val recentCaptions = if (captionsOn) roomState.captions.takeLast(2) else emptyList()
                if (recentCaptions.isNotEmpty()) {
                    Surface(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 12.dp, vertical = 4.dp),
                        shape = RoundedCornerShape(12.dp),
                        color = Color(0xCC0A0E14),
                        border = BorderStroke(1.dp, Color(0x1FFFFFFF))
                    ) {
                        Column(
                            modifier = Modifier.padding(horizontal = 12.dp, vertical = 7.dp),
                            verticalArrangement = Arrangement.spacedBy(3.dp)
                        ) {
                            val allowCaptionTranslation = copilotTranslate ||
                                roomState.speechTargetLanguage.isNotBlank() ||
                                captionDisplayMode == AiCaptionDisplayMode.TranslatedOnly
                            recentCaptions.forEach { entry ->
                                val lines = resolveCaptionLines(entry, captionDisplayMode, allowCaptionTranslation)
                                Text(
                                    text = lines.primaryText,
                                    color = Color(0xFFF1F5F9),
                                    fontSize = 11.5.sp,
                                    maxLines = 2,
                                    overflow = TextOverflow.Ellipsis
                                )
                                lines.translatedLine?.let { translated ->
                                    Text(
                                        text = translated,
                                        color = Color(0xFF7DD3FC),
                                        fontSize = 11.sp,
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis
                                    )
                                }
                            }
                        }
                    }
                }

                Surface(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 12.dp, vertical = 8.dp)
                        .testTag(CohavoraTestTags.MEETING_DOCK),
                    shape = RoundedCornerShape(999.dp),
                    color = Color(0xE0111721),
                    border = BorderStroke(1.dp, Color(0x24FFFFFF))
                ) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 10.dp, vertical = 7.dp),
                        horizontalArrangement = Arrangement.SpaceAround,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        DockActionItem(
                            label = tr(
                                when {
                                    roomState.micBusy -> S.meeting_switching
                                    micEnabled -> S.meeting_mic_on
                                    else -> S.meeting_mic_muted
                                }
                            ),
                            icon = if (micEnabled) Icons.Rounded.Mic else Icons.Rounded.MicOff,
                            danger = !micEnabled,
                            testTag = CohavoraTestTags.MEETING_MIC_BTN,
                            isSelected = micEnabled
                        ) {
                            interactionNonce += 1
                            if (!micEnabled &&
                                MediaOperationCapabilities.microphone(context) ==
                                    MediaOperationCapability.NeedsMicrophonePermission
                            ) {
                                micPermLauncher.launch(Manifest.permission.RECORD_AUDIO)
                            } else {
                                onToggleMic(!micEnabled)
                            }
                        }

                        DockActionItem(
                            label = tr(if (roomState.speakerMuted) S.meeting_speaker_muted else S.meeting_speaker_on),
                            icon = if (roomState.speakerMuted) Icons.AutoMirrored.Rounded.VolumeOff else Icons.AutoMirrored.Rounded.VolumeUp,
                            danger = roomState.speakerMuted,
                            testTag = CohavoraTestTags.MEETING_SPEAKER_BTN,
                            isSelected = !roomState.speakerMuted
                        ) {
                            interactionNonce += 1
                            onToggleSpeakerMuted(!roomState.speakerMuted)
                        }

                        DockActionItem(
                            label = tr(
                                when {
                                    roomState.camBusy -> S.meeting_switching
                                    camEnabled -> S.meeting_cam_on
                                    else -> S.meeting_cam_off
                                }
                            ),
                            icon = if (camEnabled) Icons.Rounded.Videocam else Icons.Rounded.VideocamOff,
                            danger = !camEnabled,
                            testTag = CohavoraTestTags.MEETING_CAM_BTN,
                            isSelected = camEnabled
                        ) {
                            interactionNonce += 1
                            if (!camEnabled &&
                                context.checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED
                            ) {
                                camPermLauncher.launch(Manifest.permission.CAMERA)
                            } else {
                                onToggleCam(!camEnabled)
                            }
                        }

                        DockActionItem(
                            label = tr(
                                when {
                                    shareState.starting -> S.meeting_share_starting
                                    shareState.active -> S.meeting_share_stop
                                    else -> S.meeting_share_screen
                                }
                            ),
                            icon = if (shareState.active) Icons.AutoMirrored.Rounded.StopScreenShare else Icons.AutoMirrored.Rounded.ScreenShare,
                            active = false,
                            danger = shareState.active,
                            testTag = CohavoraTestTags.MEETING_SHARE_BTN,
                            isSelected = shareState.active
                        ) {
                            interactionNonce += 1
                            if (shareState.active || shareState.starting) {
                                onStopScreenShare()
                            } else if (skipSharePreSheet) {
                                launchScreenShareFlow(shareSystemAudioDefault, shareQualityMode)
                            } else {
                                activeSheet = MeetingSheet.ShareProtection
                            }
                        }

                        DockActionItem(
                            label = tr(S.meeting_chat),
                            icon = Icons.AutoMirrored.Rounded.Chat,
                            badgeCount = unreadChatCount,
                            testTag = CohavoraTestTags.MEETING_CHAT_BTN
                        ) {
                            interactionNonce += 1
                            lastReadChatCount = chatMessages.size
                            activeSheet = MeetingSheet.Chat
                        }

                        DockActionItem(
                            label = tr(S.meeting_more),
                            icon = Icons.Rounded.MoreHoriz,
                            badgeCount = pollState.openUnvotedCount + raisedHandCount,
                            testTag = CohavoraTestTags.MEETING_MORE_BTN
                        ) {
                            interactionNonce += 1
                            activeSheet = MeetingSheet.More
                        }
                    }
                }
            }
        }
    }

    when (val sheet = activeSheet) {
        null -> Unit
        MeetingSheet.Polls -> {
            val pollStrings = rememberMeetingPollStrings()
            val displayPollState = remember(pollState, participants) {
                val names = participants.associate { it.identity to it.displayName }
                fun displayName(id: String) = names[id]?.takeIf { it.isNotBlank() && it != id } ?: knownPollNames[id] ?: id
                pollState.copy(
                    polls = pollState.polls.map { poll ->
                        poll.copy(
                            creatorIdentity = if (poll.anonymous) "" else displayName(poll.creatorIdentity),
                            options = poll.options.map { option ->
                                option.copy(voters = option.voters.map(::displayName))
                            },
                        )
                    },
                    activeDetail = pollState.activeDetail?.let { detail ->
                        detail.copy(optionVoters = detail.optionVoters.map { voters -> voters.map(::displayName) })
                    },
                )
            }
            PollBottomSheet(
                pollState = displayPollState,
                onDismiss = { activeSheet = null },
                onCreatePoll = onCreatePoll,
                onCastVote = onCastPollVote,
                onManagePoll = onManagePoll,
                onRequestDetail = onRequestPollDetail,
                onClearDetail = onClearPollDetail,
                onExportSnapshot = onExportPollSnapshot,
                strings = pollStrings
            )
        }
        MeetingSheet.VideoEffects -> {
            val effectsStrings = rememberMeetingVideoEffectsStrings()
            val latestEffectsCfg by rememberUpdatedState(mediaEffectsState.videoConfig)
            var savedCompareBeautyReshape by remember {
                mutableStateOf<Pair<SkinBeautyConfigUi, FaceReshapeConfigUi>?>(null)
            }
            val localTrackKey = participants.firstOrNull { it.isLocal }?.cameraTrackKey
                ?: MeetingRoomEngine.LOCAL_CAMERA_KEY
            VideoEffectsBottomSheet(
                effectsState = mediaEffectsState,
                onDismiss = { activeSheet = null },
                onSelectBgPreset = onSelectBgPreset,
                onAddCustomBgImage = onAddCustomBgImage,
                onRemoveCustomBgImage = onRemoveCustomBgImage,
                onUpdateVideoConfig = onUpdateVideoEffectConfig,
                onResetBeauty = onResetBeautyEffects,
                onResetReshape = onResetReshapeEffects,
                onResetAll = onResetAllVideoEffects,
                onTogglePluginActive = onToggleMediaPluginActive,
                onRefreshCatalog = onRefreshMediaPluginCatalog,
                onImportChvpack = onImportChvpack,
                onLoadPluginSchema = onLoadMediaPluginSchema,
                onApplyPluginParams = onApplyMediaPluginParams,
                strings = effectsStrings,
                isInMeeting = true,
                onCompareOriginalChanged = { comparing ->
                    if (comparing) {
                        if (savedCompareBeautyReshape == null) {
                            val cur = latestEffectsCfg
                            savedCompareBeautyReshape = cur.beauty to cur.reshape
                            onUpdateVideoEffectConfig(
                                cur.copy(
                                    beauty = cur.beauty.copy(enabled = false),
                                    reshape = cur.reshape.copy(enabled = false)
                                )
                            )
                        }
                    } else {
                        val saved = savedCompareBeautyReshape
                        if (saved != null) {
                            savedCompareBeautyReshape = null
                            val cur = latestEffectsCfg
                            onUpdateVideoEffectConfig(
                                cur.copy(
                                    beauty = saved.first,
                                    reshape = saved.second
                                )
                            )
                        }
                    }
                },
                onRefreshVideoDiagnostics = onRefreshVideoDiagnostics,
                onRetryVisionPackDownload = onRetryVisionPackDownload,
                previewContent = {
                    if (camEnabled) {
                        NativeVideoSurfaceView(
                            trackKey = localTrackKey,
                            cameraPreviewGeometry = roomState.localCameraGeometry,
                            mirrorHorizontal = mirrorLocalFrontCamera,
                            onSurfaceAvailable = onAttachSurface,
                            onSurfaceResized = onResizeSurface,
                            onSurfaceDestroyed = onDetachSurface,
                            modifier = Modifier.fillMaxSize()
                        )
                        Box(
                            modifier = Modifier
                                .align(Alignment.TopEnd)
                                .windowInsetsPadding(WindowInsets.statusBars)
                                .padding(end = 12.dp, top = 8.dp)
                        ) {
                            IconButton(
                                onClick = onSwitchCamera,
                                modifier = Modifier
                                    .size(36.dp)
                                    .clip(CircleShape)
                                    .background(Color(0x990F172A))
                            ) {
                                Icon(
                                    imageVector = Icons.Rounded.Cameraswitch,
                                    contentDescription = tr(S.meeting_switch_camera_desc),
                                    tint = Color.White,
                                    modifier = Modifier.size(20.dp)
                                )
                            }
                        }
                    } else {
                        Column(
                            modifier = Modifier.align(Alignment.Center).padding(16.dp),
                            horizontalAlignment = Alignment.CenterHorizontally,
                            verticalArrangement = Arrangement.spacedBy(10.dp)
                        ) {
                            Text(
                                text = effectsStrings.previewCameraOffHint ?: tr(S.meeting_effects_preview_cam_off),
                                color = Color(0xFFE2E8F0),
                                fontSize = 13.5.sp,
                                fontWeight = FontWeight.Medium
                            )
                            CohavoraPrimaryButton(
                                text = effectsStrings.previewEnableCameraBtn ?: tr(S.meeting_effects_preview_enable_cam),
                                height = 38.dp,
                                onClick = { onToggleCam(true) }
                            )
                        }
                    }
                }
            )
        }
        else -> {
        val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
        ModalBottomSheet(
            onDismissRequest = { activeSheet = null },
            sheetState = sheetState,
            windowInsets = WindowInsets.statusBars,
            dragHandle = if (hasCompactImeViewport()) null else { { BottomSheetDefaults.DragHandle() } },
            containerColor = p.surface,
            contentColor = p.text
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .cohavoraSemanticsRoot()
                    .then(
                        when (sheet) {
                            MeetingSheet.More -> Modifier
                                .testTag(CohavoraTestTags.MEETING_MORE_SHEET)
                                .verticalScroll(rememberScrollState())
                            MeetingSheet.AudioOutputPicker -> Modifier.testTag(CohavoraTestTags.MEETING_AUDIO_ROUTE_SHEET)
                            MeetingSheet.LeaveConfirm -> Modifier.testTag(CohavoraTestTags.MEETING_LEAVE_CONFIRM_SHEET)
                            MeetingSheet.DtmfKeypad -> Modifier.testTag(CohavoraTestTags.MEETING_DTMF_SHEET)
                            else -> Modifier
                        }
                    )
                    .windowInsetsPadding(WindowInsets.navigationBars.union(WindowInsets.ime))
                    .padding(horizontal = 18.dp)
                    .padding(bottom = 18.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                when (sheet) {
                    MeetingSheet.Participants -> {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Row(
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(8.dp)
                            ) {
                                Text(tr(S.meeting_participants_title, participants.size), fontWeight = FontWeight.Bold, fontSize = 16.sp)
                                if (roomState.allMutedByHost) {
                                    StatusBadgePill(tr(S.meeting_mod_all_muted_badge), BadgeTone.Warning)
                                }
                            }
                            if (canModerateHost) {
                                val nextMuteAll = !roomState.allMutedByHost
                                TextButton(onClick = { onSetAllParticipantsMuted(nextMuteAll) }) {
                                    Text(
                                        text = tr(if (nextMuteAll) S.meeting_mod_mute_all_btn else S.meeting_mod_unmute_all_btn),
                                        color = if (nextMuteAll) p.danger else p.accent,
                                        fontSize = 12.5.sp,
                                        fontWeight = FontWeight.Bold
                                    )
                                }
                            }
                        }
                        LazyColumn(
                            modifier = Modifier
                                .fillMaxWidth()
                                .height(260.dp),
                            verticalArrangement = Arrangement.spacedBy(4.dp)
                        ) {
                            items(participants, key = { it.identity }) { member ->
                                val isSpotlighted = roomState.spotlightParticipantId == member.identity
                                val canModMember = canModerateHost &&
                                    !member.isLocal &&
                                    member.participantKind != ParticipantKind.Agent &&
                                    !member.identity.startsWith("lk-agent-")
                                MeetingParticipantRowDelegate(
                                    member = member,
                                    isSpotlighted = isSpotlighted,
                                    canModerate = canModMember,
                                    onMute = { onMuteParticipant(member.identity) },
                                    onToggleSpotlight = {
                                        onSpotlightParticipant(if (isSpotlighted) null else member.identity)
                                    },
                                    onRequestRemove = { removeConfirmParticipant = member }
                                )
                                HorizontalDivider(color = p.border)
                            }
                        }
                        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            CohavoraOutlineButton(tr(S.meeting_mute_self), onClick = {
                                onToggleMic(false)
                                activeSheet = null
                            }, modifier = Modifier.weight(1f))
                            CohavoraPrimaryButton(tr(S.meeting_close_panel), onClick = {
                                activeSheet = null
                            }, modifier = Modifier.weight(1f))
                        }
                    }

                    MeetingSheet.Chat -> {
                        val chatListState = rememberLazyListState()
                        val lastMsg = chatMessages.lastOrNull()
                        LaunchedEffect(chatMessages.size, lastMsg?.transferStatus, lastMsg?.localFilePath) {
                            if (chatMessages.isNotEmpty()) {
                                chatListState.animateScrollToItem(chatMessages.lastIndex, 1024)
                            }
                        }
                        val recipientLabel = if (chatRecipientIdentity.isBlank()) {
                            tr(S.meeting_chat_everyone)
                        } else {
                            participants.firstOrNull { it.identity == chatRecipientIdentity }?.displayName
                                ?: chatRecipientIdentity
                        }
                        val submitChat = {
                            val txt = chatDraft.trim()
                            if (txt.isNotEmpty()) {
                                onSendChatMessageTo(txt, chatRecipientIdentity)
                                chatDraft = ""
                            }
                        }
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Text(tr(S.meeting_chat_title, chatMessages.size), fontWeight = FontWeight.Bold, fontSize = 16.sp)
                            Row(
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(6.dp)
                            ) {
                                StatusBadgePill(
                                    text = tr(if (roomState.chatAttachmentsSupported) S.meeting_chat_attachments_supported else S.meeting_chat_text_only),
                                    tone = if (roomState.chatAttachmentsSupported) BadgeTone.Success else BadgeTone.Warning
                                )
                            }
                        }
                        LazyColumn(
                            state = chatListState,
                            modifier = Modifier
                                .fillMaxWidth()
                                .weight(1f, fill = false)
                                .heightIn(min = 140.dp, max = 340.dp),
                            verticalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            items(chatMessages, key = { it.id }) { msg ->
                                MeetingChatMessageRowDelegate(
                                    msg = msg,
                                    onRecall = { onRecallChatMessage(msg.id) },
                                    onCancelAttachment = { onCancelChatAttachment(msg.id) },
                                    onOpenAttachment = { onOpenChatAttachment(msg) },
                                    onSaveAttachment = { onSaveChatAttachment(msg) }
                                )
                            }
                        }
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.SpaceBetween
                        ) {
                            Surface(
                                modifier = Modifier
                                    .clip(RoundedCornerShape(999.dp))
                                    .clickable { showChatRecipientPicker = true },
                                shape = RoundedCornerShape(999.dp),
                                color = if (chatRecipientIdentity.isNotEmpty()) p.accentSoft else p.surfaceAlt,
                                border = BorderStroke(1.dp, if (chatRecipientIdentity.isNotEmpty()) p.accent else p.border)
                            ) {
                                Text(
                                    text = tr(S.meeting_chat_to_label, recipientLabel),
                                    color = if (chatRecipientIdentity.isNotEmpty()) p.accent else p.textSub,
                                    fontSize = 11.5.sp,
                                    fontWeight = FontWeight.SemiBold,
                                    modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp)
                                )
                            }
                            Surface(
                                modifier = Modifier
                                    .clip(RoundedCornerShape(999.dp))
                                    .clickable { showDanmakuQuickBar = !showDanmakuQuickBar },
                                shape = RoundedCornerShape(999.dp),
                                color = if (showDanmakuQuickBar) p.accentSoft else p.surfaceAlt,
                                border = BorderStroke(1.dp, if (showDanmakuQuickBar) p.accent else p.border)
                            ) {
                                Text(
                                    text = tr(S.meeting_chat_danmaku_btn),
                                    color = if (showDanmakuQuickBar) p.accent else p.textSub,
                                    fontSize = 11.5.sp,
                                    fontWeight = FontWeight.SemiBold,
                                    modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp)
                                )
                            }
                        }
                        if (showDanmakuQuickBar) {
                            CohavoraCard(
                                containerColor = p.surfaceAlt,
                                cornerRadius = 12.dp,
                                contentPadding = PaddingValues(10.dp)
                            ) {
                                DanmakuQuickInputBar(
                                    danmakuState = danmakuState,
                                    onSendDanmaku = onSendDanmaku,
                                    onToggleLocalVisible = onToggleDanmakuLocalVisible
                                )
                            }
                        }
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(6.dp)
                        ) {
                            if (roomState.chatAttachmentsSupported) {
                                IconButton(onClick = {
                                    if (onPickChatAttachmentForRecipient != null) {
                                        onPickChatAttachmentForRecipient(chatRecipientIdentity)
                                    } else {
                                        onPickChatAttachment()
                                    }
                                }) {
                                    Icon(Icons.Rounded.AttachFile, contentDescription = tr(S.meeting_chat_attach_desc), tint = p.accent)
                                }
                            }
                            OutlinedTextField(
                                value = chatDraft,
                                onValueChange = { chatDraft = it },
                                modifier = Modifier.weight(1f),
                                placeholder = { Text(tr(S.meeting_chat_placeholder), fontSize = 12.5.sp) },
                                singleLine = true,
                                keyboardOptions = KeyboardOptions(imeAction = ImeAction.Send),
                                keyboardActions = KeyboardActions(onSend = { submitChat() }),
                                shape = RoundedCornerShape(12.dp)
                            )
                            IconButton(onClick = submitChat) {
                                Icon(Icons.AutoMirrored.Rounded.Send, contentDescription = tr(S.meeting_chat_send_desc), tint = p.accent)
                            }
                        }
                    }

                    MeetingSheet.Copilot -> {
                        var copilotTab by rememberSaveable { mutableStateOf(CopilotSheetTab.Assistant) }
                        val latestVoiceInputState by rememberUpdatedState(voiceInputState)
                        val latestCancelVoiceInput by rememberUpdatedState(onCancelVoiceInput)
                        DisposableEffect(Unit) {
                            onDispose {
                                if (latestVoiceInputState.target == VoiceInputTarget.MEETING &&
                                    latestVoiceInputState.phase != VoiceInputPhase.Idle
                                ) {
                                    latestCancelVoiceInput()
                                }
                            }
                        }
                        Column(
                            modifier = Modifier.fillMaxWidth(),
                            verticalArrangement = Arrangement.spacedBy(10.dp)
                        ) {
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(8.dp)
                            ) {
                                listOf(
                                    Triple(
                                        CopilotSheetTab.Assistant,
                                        S.meeting_copilot_tab_assistant,
                                        CohavoraTestTags.MEETING_COPILOT_TAB_ASSISTANT
                                    ),
                                    Triple(
                                        CopilotSheetTab.Minutes,
                                        S.meeting_copilot_tab_minutes,
                                        CohavoraTestTags.MEETING_COPILOT_TAB_MINUTES
                                    ),
                                ).forEach { (tab, labelRef, tag) ->
                                    val selected = copilotTab == tab
                                    Surface(
                                        modifier = Modifier
                                            .weight(1f)
                                            .clip(RoundedCornerShape(999.dp))
                                            .testTag(tag)
                                            .semantics { this.selected = selected }
                                            .clickable { copilotTab = tab },
                                        shape = RoundedCornerShape(999.dp),
                                        color = if (selected) p.accent else p.surfaceAlt,
                                        border = BorderStroke(1.dp, if (selected) p.accent else p.border)
                                    ) {
                                        Text(
                                            text = tr(labelRef),
                                            color = if (selected) p.onAccent else p.textSub,
                                            fontSize = 12.5.sp,
                                            fontWeight = FontWeight.Bold,
                                            textAlign = TextAlign.Center,
                                            maxLines = 1,
                                            overflow = TextOverflow.Ellipsis,
                                            modifier = Modifier.padding(horizontal = 12.dp, vertical = 8.dp)
                                        )
                                    }
                                }
                            }

                            when (copilotTab) {
                                CopilotSheetTab.Assistant -> {
                                    Box(
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .heightIn(min = 380.dp, max = 560.dp),
                                        propagateMinConstraints = true
                                    ) {
                                        CopilotChatPanel(
                                            title = tr(S.meeting_copilot_tab_assistant),
                                            inMeeting = true,
                                            configured = aiAssistantConfigured,
                                            profileSummary = aiAssistantProfileSummary,
                                            conversation = assistantConversation,
                                            e2eeActive = roomState.e2eeEnabled,
                                            voiceInputState = voiceInputState,
                                            voiceButtonTestTag = CohavoraTestTags.MEETING_ASSISTANT_VOICE_BTN,
                                            pendingImages = pendingAssistantImages,
                                            onPickImages = onPickAssistantImages,
                                            onRemovePendingImage = onRemovePendingAssistantImage,
                                            onSendPrompt = { text, chips -> onSendMeetingAssistantPrompt(roomState.meetingId, text, chips) },
                                            onSendFollowup = onSendMeetingAssistantFollowup?.let { handler ->
                                                { followup -> handler(roomState.meetingId, followup) }
                                            },
                                            onStopGenerating = onCancelMeetingAssistant,
                                            onResolvePendingAction = onResolveAssistantAction,
                                            onChangeChatMode = onChangeAssistantChatMode,
                                            onToggleE2eeAuthorized = onToggleAssistantE2eeAuthorized,
                                            onNewSession = onNewAssistantSession,
                                            onSelectSession = onSelectAssistantSession,
                                            onRenameSession = onRenameAssistantSession,
                                            onDeleteSession = onDeleteAssistantSession,
                                            onClearSession = onClearAssistantSession,
                                            onExportSessionMarkdown = onExportAssistantMarkdown,
                                            onRetryLastTurn = onRetryLastAssistantTurn,
                                            onRegenerateMessage = onRegenerateAssistantMessage,
                                            onEditAndResendMessage = onEditAndResendAssistantMessage,
                                            onToggleVoiceInput = { onToggleAssistantVoiceInput(aiAssistantEndpoint, aiAssistantApiKey) },
                                            onCancelVoiceInput = onCancelVoiceInput,
                                            onClearVoiceInputError = onClearVoiceInputError,
                                            onOpenSettings = {
                                                activeSheet = null
                                                onOpenAiAssistantSettings()
                                            },
                                            onOpenVoiceSettings = {
                                                activeSheet = null
                                                onOpenAiVoiceSettings()
                                            },
                                        )
                                    }
                                }

                                CopilotSheetTab.Minutes -> {
                                    val activeCopilot: CopilotSummaryUi? =
                                        roomState.copilotAiSummary?.takeUnless { roomState.e2eeEnabled } ?: roomState.copilotSummary
                                    var confirmRoomAgent by remember(roomState.meetingId, roomState.speechMode) { mutableStateOf(false) }
                                    Column(
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .heightIn(max = 500.dp)
                                            .verticalScroll(rememberScrollState()),
                                        verticalArrangement = Arrangement.spacedBy(10.dp)
                                    ) {
                                        EffectBox(
                                            EffectScene.Minutes,
                                            state = when {
                                                roomState.copilotAiBusy -> EffectState.Processing
                                                activeCopilot?.isAiGenerated == true -> EffectState.Completed
                                                else -> EffectState.Idle
                                            }
                                        ) {
                                            Row(
                                                modifier = Modifier.fillMaxWidth(),
                                                verticalAlignment = Alignment.CenterVertically,
                                                horizontalArrangement = Arrangement.SpaceBetween
                                            ) {
                                                Text(tr(S.meeting_copilot_minutes_section_title), fontWeight = FontWeight.Bold, fontSize = 16.sp)
                                                StatusBadgePill(
                                                    text = tr(
                                                        when {
                                                            activeCopilot?.isAiGenerated == true -> S.meeting_copilot_badge_ai
                                                            copilotAutoMinutes -> S.meeting_copilot_badge_local
                                                            else -> S.meeting_copilot_badge_manual
                                                        }
                                                    ),
                                                    tone = if (copilotAutoMinutes) BadgeTone.Success else BadgeTone.Accent
                                                )
                                            }
                                        }
                                        activeCopilot?.overview?.takeIf(String::isNotBlank)?.let {
                                            Text(it, color = p.text, fontSize = 13.sp)
                                        }
                                        if (roomState.connectionState == RoomConnectionBannerState.Connected) {
                                            roomState.speechStatus?.let { Text(it, color = p.textSub, fontSize = 12.sp) }
                                            when (roomState.speechMode) {
                                                MeetingSpeechMode.Starting, MeetingSpeechMode.Device, MeetingSpeechMode.RoomAgent -> {
                                                    val mode = when (roomState.speechMode) {
                                                        MeetingSpeechMode.Starting -> tr(S.meeting_speech_starting)
                                                        MeetingSpeechMode.RoomAgent -> if (roomState.speechTargetLanguage.isNotBlank()) {
                                                            tr(S.meeting_speech_room_agent_translated, roomState.speechTargetLanguage)
                                                        } else {
                                                            tr(S.meeting_speech_room_agent)
                                                        }
                                                        else -> tr(S.meeting_speech_device)
                                                    }
                                                    Text(mode, color = p.textSub, fontSize = 12.sp)
                                                    CohavoraPrimaryButton(tr(S.meeting_speech_stop), onStopMeetingSpeech)
                                                }
                                                else -> {
                                                    val preferRoomAgent = !roomState.e2eeEnabled &&
                                                        translationWorkingMode == AiTranslationWorkingMode.RoomAgentIfAvailable
                                                    if (!preferRoomAgent) {
                                                        CohavoraPrimaryButton(
                                                            text = tr(S.meeting_speech_start_device),
                                                            onClick = onStartDeviceCaptions,
                                                            modifier = Modifier.fillMaxWidth()
                                                        )
                                                    }
                                                    if (!roomState.e2eeEnabled) {
                                                        val takeover = roomState.speechMode == MeetingSpeechMode.Conflict
                                                        if (preferRoomAgent) {
                                                            StatusBadgePill(
                                                                text = tr(S.meeting_room_agent_recommended_badge),
                                                                tone = BadgeTone.Accent
                                                            )
                                                        }
                                                        if (confirmRoomAgent) {
                                                            val languageOptions = listOf(
                                                                "zh" to tr(S.meeting_lang_opt_zh),
                                                                "en" to "English",
                                                                "ja" to "日本語",
                                                                "ko" to "한국어",
                                                                "fr" to "Français",
                                                                "de" to "Deutsch",
                                                                "es" to "Español",
                                                            )
                                                            val prefillEndpoint = defaultTranslationEndpoint.trim()
                                                                .ifBlank { aiAssistantEndpoint.trim() }
                                                            val prefillModel = defaultTranslationModel.trim()
                                                                .ifBlank { aiAssistantModel.trim() }
                                                            val prefillKey = defaultTranslationApiKey.trim()
                                                                .ifBlank { aiAssistantApiKey.trim() }
                                                            val rawPrefillLang = defaultTranslationTargetLanguage.trim().ifBlank { "zh" }
                                                            val prefillTargetLang = languageOptions.firstOrNull {
                                                                it.first.equals(rawPrefillLang, ignoreCase = true)
                                                            }?.first ?: rawPrefillLang
                                                            val prefillSystemPrompt = defaultTranslationSystemPrompt.trim()

                                                            var enableAgentTranslate by remember(
                                                                roomState.meetingId,
                                                                copilotTranslate,
                                                                translationWorkingMode,
                                                            ) {
                                                                mutableStateOf(
                                                                    copilotTranslate ||
                                                                        translationWorkingMode == AiTranslationWorkingMode.RoomAgentIfAvailable
                                                                )
                                                            }
                                                            var targetLang by remember(roomState.meetingId) { mutableStateOf(prefillTargetLang) }
                                                            var targetLangEdited by remember(roomState.meetingId) { mutableStateOf(false) }
                                                            var transEndpoint by remember(roomState.meetingId) { mutableStateOf(prefillEndpoint) }
                                                            var transModel by remember(roomState.meetingId) { mutableStateOf(prefillModel) }
                                                            var transKey by remember(roomState.meetingId) { mutableStateOf(prefillKey) }
                                                            var transSystemPrompt by remember(roomState.meetingId) { mutableStateOf(prefillSystemPrompt) }

                                                            LaunchedEffect(
                                                                prefillEndpoint,
                                                                prefillModel,
                                                                prefillKey,
                                                                prefillTargetLang,
                                                                prefillSystemPrompt,
                                                            ) {
                                                                if (transEndpoint.isBlank() && prefillEndpoint.isNotBlank()) {
                                                                    transEndpoint = prefillEndpoint
                                                                }
                                                                if (transModel.isBlank() && prefillModel.isNotBlank()) {
                                                                    transModel = prefillModel
                                                                }
                                                                if (transKey.isBlank() && prefillKey.isNotBlank()) {
                                                                    transKey = prefillKey
                                                                }
                                                                if (!targetLangEdited) {
                                                                    targetLang = prefillTargetLang
                                                                }
                                                                if (transSystemPrompt.isBlank() && prefillSystemPrompt.isNotBlank()) {
                                                                    transSystemPrompt = prefillSystemPrompt
                                                                }
                                                            }

                                                            Text(
                                                                tr(if (takeover) S.meeting_room_agent_takeover_hint else S.meeting_room_agent_local_hint),
                                                                color = p.textSub, fontSize = 12.sp,
                                                            )
                                                            Row(verticalAlignment = Alignment.CenterVertically) {
                                                                androidx.compose.material3.Checkbox(enableAgentTranslate, { enableAgentTranslate = it })
                                                                Text(tr(S.meeting_room_agent_translate_toggle), fontSize = 12.sp)
                                                            }
                                                            if (enableAgentTranslate) {
                                                                val isLoopbackEndpoint = isLoopbackTranslationEndpoint(transEndpoint)
                                                                CohavoraComboBox(
                                                                    options = languageOptions,
                                                                    selected = targetLang,
                                                                    onSelect = {
                                                                        targetLang = it
                                                                        targetLangEdited = true
                                                                    },
                                                                )
                                                                OutlinedTextField(
                                                                    value = transEndpoint,
                                                                    onValueChange = { if (it.length <= 2048) transEndpoint = it },
                                                                    modifier = Modifier.fillMaxWidth(),
                                                                    label = { Text(tr(S.meeting_room_agent_trans_endpoint)) },
                                                                    singleLine = true,
                                                                )
                                                                OutlinedTextField(
                                                                    value = transModel,
                                                                    onValueChange = { if (it.length <= 160) transModel = it },
                                                                    modifier = Modifier.fillMaxWidth(),
                                                                    label = { Text(tr(S.meeting_room_agent_trans_model)) },
                                                                    singleLine = true,
                                                                )
                                                                OutlinedTextField(
                                                                    value = transKey,
                                                                    onValueChange = { if (it.length <= 4096) transKey = it },
                                                                    modifier = Modifier.fillMaxWidth(),
                                                                    label = { Text(tr(S.meeting_room_agent_trans_key)) },
                                                                    placeholder = if (isLoopbackEndpoint) {
                                                                        { Text(tr(S.meeting_room_agent_trans_key_loopback_hint), fontSize = 11.5.sp) }
                                                                    } else {
                                                                        null
                                                                    },
                                                                    singleLine = true,
                                                                    visualTransformation = PasswordVisualTransformation(),
                                                                )
                                                                OutlinedTextField(
                                                                    value = transSystemPrompt,
                                                                    onValueChange = { if (it.length <= 4096) transSystemPrompt = it },
                                                                    modifier = Modifier.fillMaxWidth(),
                                                                    label = { Text(tr(S.meeting_room_agent_trans_system_prompt)) },
                                                                    placeholder = {
                                                                        Text(tr(S.meeting_room_agent_trans_system_prompt_hint), fontSize = 11.5.sp)
                                                                    },
                                                                    minLines = 1,
                                                                    maxLines = 3,
                                                                )
                                                                if (transSystemPrompt.isNotBlank()) {
                                                                    Text(
                                                                        text = tr(S.meeting_room_agent_trans_prompt_override_note),
                                                                        color = p.accent,
                                                                        fontSize = 11.sp,
                                                                    )
                                                                }
                                                            }
                                                            val canConfirmAgent = !enableAgentTranslate || (
                                                                transEndpoint.isNotBlank() &&
                                                                    transModel.isNotBlank() &&
                                                                    (transKey.isNotBlank() || isLoopbackTranslationEndpoint(transEndpoint))
                                                                )
                                                            CohavoraPrimaryButton(
                                                                text = tr(if (takeover) S.meeting_room_agent_confirm_takeover else S.meeting_room_agent_confirm_publish),
                                                                enabled = canConfirmAgent,
                                                                onClick = {
                                                                    val config = if (enableAgentTranslate) {
                                                                        RoomAgentTranslationConfig(
                                                                            endpoint = transEndpoint.trim(),
                                                                            model = transModel.trim(),
                                                                            key = transKey.trim(),
                                                                            targetLanguage = targetLang.trim().ifBlank { "zh" },
                                                                            systemPrompt = transSystemPrompt.trim(),
                                                                            customHeaders = defaultTranslationCustomHeaders,
                                                                            connectTimeoutMs = defaultTranslationConnectTimeoutMs,
                                                                            idleTimeoutMs = defaultTranslationIdleTimeoutMs,
                                                                            protocol = defaultTranslationProtocol,
                                                                        )
                                                                    } else null
                                                                    transKey = ""
                                                                    confirmRoomAgent = false
                                                                    onStartRoomCaptionAgent(takeover, config)
                                                                },
                                                            )
                                                        } else {
                                                            val agentBtnText = tr(
                                                                if (takeover) S.meeting_room_agent_takeover else S.meeting_room_agent_serve
                                                            )
                                                            if (preferRoomAgent) {
                                                                CohavoraPrimaryButton(
                                                                    text = agentBtnText,
                                                                    onClick = { confirmRoomAgent = true },
                                                                    modifier = Modifier.fillMaxWidth()
                                                                )
                                                            } else {
                                                                CohavoraOutlineButton(
                                                                    text = agentBtnText,
                                                                    onClick = { confirmRoomAgent = true },
                                                                    modifier = Modifier.fillMaxWidth()
                                                                )
                                                            }
                                                        }
                                                    }
                                                    if (preferRoomAgent) {
                                                        CohavoraOutlineButton(
                                                            text = tr(S.meeting_speech_start_device),
                                                            onClick = onStartDeviceCaptions,
                                                            modifier = Modifier.fillMaxWidth()
                                                        )
                                                    }
                                                }
                                            }
                                        }
                                        CohavoraCard(containerColor = p.accentSoft, cornerRadius = 14.dp, contentPadding = PaddingValues(12.dp)) {
                                            Text(tr(S.meeting_copilot_highlights_title), color = p.accent, fontWeight = FontWeight.Bold, fontSize = 12.5.sp)
                                            Spacer(Modifier.height(6.dp))
                                            if (activeCopilot == null || activeCopilot.highlights.isEmpty()) {
                                                Text(
                                                    tr(if (copilotAutoMinutes) S.meeting_copilot_waiting else S.meeting_copilot_auto_off),
                                                    color = p.textSub,
                                                    fontSize = 12.sp,
                                                    lineHeight = 18.sp
                                                )
                                            } else {
                                                activeCopilot.highlights.forEach { h ->
                                                    Text("• $h", color = p.text, fontSize = 12.sp, lineHeight = 18.sp)
                                                    Spacer(Modifier.height(4.dp))
                                                }
                                            }
                                        }
                                        activeCopilot?.decisions?.takeIf { it.isNotEmpty() }?.let { decisions ->
                                            Text(tr(S.meeting_copilot_decisions_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.sp)
                                            decisions.forEach { Text("• $it", color = p.text, fontSize = 12.sp) }
                                        }
                                        if (activeCopilot != null && activeCopilot.actionItems.isNotEmpty()) {
                                            Text(tr(S.meeting_copilot_actions_title, activeCopilot.actionItems.size), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.sp)
                                            activeCopilot.actionItems.forEach { todo ->
                                                CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 12.dp, contentPadding = PaddingValues(10.dp)) {
                                                    Text(tr(S.meeting_copilot_action_item, todo.owner, todo.task), color = p.text, fontSize = 12.sp)
                                                }
                                            }
                                        }
                                        if (roomState.captions.isNotEmpty()) {
                                            Text(tr(S.meeting_copilot_transcript_title, roomState.captions.size), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.sp)
                                            CohavoraComboBox(
                                                options = listOf(
                                                    AiCaptionDisplayMode.Bilingual to tr(S.meeting_caption_mode_bilingual),
                                                    AiCaptionDisplayMode.TranslatedOnly to tr(S.meeting_caption_mode_translated),
                                                    AiCaptionDisplayMode.OriginalOnly to tr(S.meeting_caption_mode_original),
                                                ),
                                                selected = captionDisplayMode,
                                                onSelect = onChangeCaptionDisplayMode,
                                            )
                                            CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 12.dp, contentPadding = PaddingValues(10.dp)) {
                                                val allowCaptionTranslation = copilotTranslate ||
                                                    roomState.speechTargetLanguage.isNotBlank() ||
                                                    captionDisplayMode == AiCaptionDisplayMode.TranslatedOnly
                                                val transcriptListState = rememberLazyListState()
                                                LaunchedEffect(roomState.captions.size) {
                                                    if (roomState.captions.isNotEmpty()) {
                                                        transcriptListState.animateScrollToItem(roomState.captions.lastIndex)
                                                    }
                                                }
                                                LazyColumn(
                                                    state = transcriptListState,
                                                    modifier = Modifier
                                                        .fillMaxWidth()
                                                        .heightIn(max = 220.dp),
                                                    verticalArrangement = Arrangement.spacedBy(5.dp)
                                                ) {
                                                    items(
                                                        count = roomState.captions.size,
                                                        key = { idx -> idx }
                                                    ) { idx ->
                                                        val entry = roomState.captions[idx]
                                                        val lines = resolveCaptionLines(entry, captionDisplayMode, allowCaptionTranslation)
                                                        Column {
                                                            Text(
                                                                text = lines.primaryText,
                                                                color = p.text,
                                                                fontSize = 11.5.sp,
                                                                lineHeight = 16.sp
                                                            )
                                                            lines.translatedLine?.let { translated ->
                                                                Text(
                                                                    text = translated,
                                                                    color = p.accent,
                                                                    fontSize = 11.sp
                                                                )
                                                            }
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                        if (!roomState.e2eeEnabled) {
                                            roomState.copilotAiMessage?.let { Text(it, color = p.textSub, fontSize = 12.sp) }
                                            if (roomState.copilotAiBusy) {
                                                CohavoraPrimaryButton(
                                                    text = tr(S.meeting_ai_cancel),
                                                    onClick = onCancelAiMinutes,
                                                    modifier = Modifier.fillMaxWidth()
                                                )
                                            } else if (roomState.connectionState == RoomConnectionBannerState.Connected) {
                                                if (!aiAssistantConfigured) {
                                                    CohavoraCard(
                                                        containerColor = p.surfaceAlt,
                                                        cornerRadius = 12.dp,
                                                        contentPadding = PaddingValues(10.dp)
                                                    ) {
                                                        Text(
                                                            text = tr(S.meeting_ai_minutes_unconfigured_hint),
                                                            color = p.textSub,
                                                            fontSize = 12.sp,
                                                            lineHeight = 17.sp
                                                        )
                                                        Spacer(Modifier.height(8.dp))
                                                        CohavoraOutlineButton(
                                                            text = tr(S.meeting_ai_open_settings_btn),
                                                            icon = Icons.Rounded.Settings,
                                                            onClick = {
                                                                activeSheet = null
                                                                onOpenAiAssistantSettings()
                                                            },
                                                            height = 38.dp,
                                                            modifier = Modifier.fillMaxWidth()
                                                        )
                                                    }
                                                } else if (roomState.captions.any { it.isFinal }) {
                                                    if (aiAssistantProfileSummary.isNotBlank()) {
                                                        Text(aiAssistantProfileSummary, color = p.textSub, fontSize = 11.5.sp)
                                                    }
                                                    CohavoraPrimaryButton(
                                                        text = tr(S.meeting_ai_generate_with_ai),
                                                        onClick = {
                                                            onGenerateAiMinutes(
                                                                roomState.meetingId,
                                                                aiAssistantEndpoint.trim(),
                                                                aiAssistantModel.trim(),
                                                                aiAssistantApiKey.trim()
                                                            )
                                                        },
                                                        modifier = Modifier.fillMaxWidth()
                                                    )
                                                }
                                            }
                                        }
                                        CohavoraPrimaryButton(
                                            text = tr(S.meeting_copilot_export_md),
                                            onClick = {
                                                minutesExportResult = onExportMeetingMinutes() ?: AppStrings.get(S.meeting_copilot_export_failed)
                                            },
                                            modifier = Modifier.fillMaxWidth()
                                        )
                                        minutesExportResult?.let { tip ->
                                            Text(tip, color = p.accent, fontSize = 11.5.sp)
                                        }
                                    }
                                }
                            }
                        }
                    }

                    MeetingSheet.More -> {
                        val sheetRendererMetrics =
                            rendererMetricsFlow?.collectAsState()?.value ?: rendererMetrics
                        val sheetRecordingSec = if (recordingOn) {
                            liveTickerFlow?.collectAsState()?.value?.localRecordingSeconds
                                ?: roomState.localRecordingSeconds
                        } else {
                            0L
                        }
                        Text(tr(S.meeting_more_title), fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 12.dp, contentPadding = PaddingValues(10.dp)) {
                            Text(
                                tr(S.meeting_more_renderer_summary, sheetRendererMetrics.rendererModeLabel, sheetRendererMetrics.activeSurfaces),
                                color = p.text,
                                fontSize = 12.sp,
                                fontWeight = FontWeight.SemiBold
                            )
                            Text(
                                tr(
                                    S.meeting_more_renderer_frames,
                                    sheetRendererMetrics.hwZeroCopyFrames,
                                    sheetRendererMetrics.i420GpuFrames,
                                    sheetRendererMetrics.droppedFrames
                                ),
                                color = p.textSub,
                                fontSize = 11.sp
                            )
                            roomState.localRecordingSummary?.let { recInfo ->
                                Spacer(Modifier.height(4.dp))
                                Text(
                                    recInfo,
                                    color = if (recordingOn) Color(0xFFEF4444) else p.accent,
                                    fontSize = 11.sp,
                                    fontWeight = FontWeight.SemiBold
                                )
                                val recPath = roomState.localRecordingFilePath
                                if (!recordingOn && !recPath.isNullOrBlank()) {
                                    Spacer(Modifier.height(6.dp))
                                    CohavoraPrimaryButton(
                                        text = tr(S.meeting_more_export_recording),
                                        onClick = { onExportLocalRecording(recPath) },
                                        modifier = Modifier.fillMaxWidth()
                                    )
                                }
                            }
                        }
                        val moreLowerHandLabel = tr(S.meeting_more_lower_hand)
                        val moreRaiseHandLabel = tr(S.meeting_more_raise_hand)
                        val moreHideCaptionsLabel = tr(S.meeting_more_hide_captions)
                        val moreShowCaptionsLabel = tr(S.meeting_more_show_captions)
                        val moreParticipantsLabel = tr(S.meeting_more_participants, participants.size)
                        val moreCopilotLabel = tr(S.meeting_copilot_title)
                        val moreWhiteboardLabel = tr(S.meeting_more_whiteboard)
                        val moreRecLabel = if (recordingOn) {
                            tr(S.meeting_more_stop_recording, formatElapsed(sheetRecordingSec))
                        } else {
                            tr(S.meeting_more_local_recording)
                        }
                        val moreAudioLabel = tr(S.meeting_more_audio_output, roomState.audioRoute.label)
                        val moreTelemetryLabel = tr(S.meeting_more_telemetry)
                        val moreShareLabel = tr(if (shareState.active) S.meeting_more_share_manage else S.meeting_more_share_protect)
                        val moreVoiceLabel = tr(if (voiceOnlyMode) S.meeting_more_voice_mode_on else S.meeting_more_voice_mode_off)
                        val morePipLabel = tr(S.meeting_more_pip)
                        val moreDtmfLabel = tr(S.meeting_more_dtmf)
                        val moreDanmakuLabel = tr(
                            if (danmakuState.localVisible) S.meeting_danmaku_hide else S.meeting_danmaku_show
                        )
                        val morePollsLabel = tr(S.meeting_more_polls)
                        val moreEffectsLabel = tr(S.meeting_more_effects)
                        val moreE2eeRecoverLabel = tr(S.meeting_more_e2ee_recover)
                        val moreSettingsLabel = tr(S.meeting_more_settings)
                        val tiles = buildList {
                            add(
                                MoreTileSpec(if (handRaised) moreLowerHandLabel else moreRaiseHandLabel, Icons.Rounded.PanTool) {
                                    onToggleHandRaised()
                                    activeSheet = null
                                }
                            )
                            add(
                                MoreTileSpec(if (captionsOn) moreHideCaptionsLabel else moreShowCaptionsLabel, Icons.Rounded.ClosedCaption) {
                                    captionsOn = !captionsOn
                                    activeSheet = null
                                }
                            )
                            add(
                                MoreTileSpec(moreParticipantsLabel, Icons.Rounded.Group, badgeCount = raisedHandCount) {
                                    activeSheet = MeetingSheet.Participants
                                }
                            )
                            if (onInviteContacts != null) {
                                add(MoreTileSpec(inviteContactsLabel, Icons.Rounded.Group) {
                                    activeSheet = null
                                    onInviteContacts()
                                })
                            }
                            add(
                                MoreTileSpec(moreCopilotLabel, Icons.Rounded.AutoAwesome) {
                                    activeSheet = MeetingSheet.Copilot
                                }
                            )
                            add(
                                MoreTileSpec(
                                    label = moreWhiteboardLabel,
                                    icon = Icons.Rounded.Brush,
                                    testTag = CohavoraTestTags.MEETING_WHITEBOARD_BTN
                                ) {
                                    activeSheet = null
                                    onOpenWhiteboard()
                                }
                            )
                            add(
                                MoreTileSpec(
                                    moreRecLabel,
                                    Icons.Rounded.FiberManualRecord
                                ) {
                                    activeSheet = null
                                    onToggleLocalRecording()
                                }
                            )
                            add(
                                MoreTileSpec(
                                    label = moreAudioLabel,
                                    icon = Icons.AutoMirrored.Rounded.VolumeUp,
                                    testTag = CohavoraTestTags.MEETING_MORE_AUDIO_ROUTE_TILE
                                ) {
                                    activeSheet = MeetingSheet.AudioOutputPicker
                                }
                            )
                            add(
                                MoreTileSpec(moreTelemetryLabel, Icons.Rounded.ShowChart) {
                                    activeSheet = MeetingSheet.Telemetry
                                }
                            )
                            add(
                                MoreTileSpec(
                                    label = moreShareLabel,
                                    icon = Icons.Rounded.Tune,
                                    testTag = CohavoraTestTags.MEETING_MORE_SHARE_PROTECTION_TILE
                                ) {
                                    activeSheet = if (shareState.active) {
                                        MeetingSheet.ActiveShareControl
                                    } else {
                                        MeetingSheet.ShareProtection
                                    }
                                }
                            )
                            add(
                                MoreTileSpec(
                                    label = moreVoiceLabel,
                                    icon = Icons.Rounded.GraphicEq,
                                    testTag = CohavoraTestTags.MEETING_VOICE_MODE_TILE
                                ) {
                                    voiceOnlyMode = !voiceOnlyMode
                                    showLocalBanner(
                                        AppStrings.get(
                                            if (voiceOnlyMode) S.meeting_banner_voice_mode_on else S.meeting_banner_voice_mode_off
                                        )
                                    )
                                    activeSheet = null
                                }
                            )
                            if (canEnterPip) {
                                add(
                                    MoreTileSpec(morePipLabel, Icons.Rounded.PictureInPictureAlt) {
                                        activeSheet = null
                                        onEnterPip()
                                    }
                                )
                            }
                            add(
                                MoreTileSpec(
                                    label = moreDtmfLabel,
                                    icon = Icons.Rounded.Dialpad,
                                    testTag = CohavoraTestTags.MEETING_MORE_DTMF_TILE
                                ) {
                                    dtmfToneCount = 0
                                    dtmfFeedback = null
                                    dtmfFeedbackError = false
                                    selectedDtmfTargetIdentity = null
                                    activeSheet = MeetingSheet.DtmfKeypad
                                }
                            )
                            if (roomState.e2eeEnabled) {
                                add(
                                    MoreTileSpec(
                                        label = moreE2eeRecoverLabel,
                                        icon = Icons.Rounded.Shield,
                                        testTag = CohavoraTestTags.MEETING_MORE_E2EE_RECOVER_TILE
                                    ) {
                                        e2eeRecoveryError = null
                                        draftE2eeRecoveryKey = ""
                                        activeSheet = MeetingSheet.EncryptionRecovery
                                    }
                                )
                            }
                            add(
                                MoreTileSpec(
                                    label = tr(S.meeting_chat_danmaku_btn),
                                    icon = Icons.AutoMirrored.Rounded.Chat
                                ) {
                                    activeSheet = null
                                    showDanmakuControlSheet = true
                                }
                            )
                            add(
                                MoreTileSpec(
                                    label = moreDanmakuLabel,
                                    icon = if (danmakuState.localVisible) Icons.Rounded.Visibility else Icons.Rounded.VisibilityOff
                                ) {
                                    onToggleDanmakuLocalVisible(!danmakuState.localVisible)
                                    activeSheet = null
                                }
                            )
                            add(
                                MoreTileSpec(
                                    label = morePollsLabel,
                                    icon = Icons.Rounded.HowToVote,
                                    badgeCount = pollState.openUnvotedCount
                                ) {
                                    activeSheet = MeetingSheet.Polls
                                }
                            )
                            add(
                                MoreTileSpec(
                                    label = moreEffectsLabel,
                                    icon = Icons.Rounded.AutoFixHigh
                                ) {
                                    activeSheet = MeetingSheet.VideoEffects
                                }
                            )
                            add(
                                MoreTileSpec(moreSettingsLabel, Icons.Rounded.Settings) {
                                    activeSheet = null
                                    onOpenSettings()
                                }
                            )
                        }
                        tiles.chunked(3).forEach { rowItems ->
                            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                rowItems.forEach { tile ->
                                    CohavoraCard(
                                        modifier = Modifier
                                            .weight(1f)
                                            .then(
                                                if (!tile.testTag.isNullOrBlank()) Modifier.testTag(tile.testTag)
                                                else Modifier
                                            ),
                                        cornerRadius = 14.dp,
                                        onClick = tile.onClick,
                                        contentPadding = PaddingValues(vertical = 12.dp, horizontal = 6.dp)
                                    ) {
                                        Column(
                                            modifier = Modifier.fillMaxWidth(),
                                            horizontalAlignment = Alignment.CenterHorizontally,
                                            verticalArrangement = Arrangement.spacedBy(5.dp)
                                        ) {
                                            val iconTint = if (tile.icon == Icons.Rounded.FiberManualRecord && recordingOn) {
                                                Color(0xFFEF4444)
                                            } else {
                                                p.accent
                                            }
                                            Box {
                                                Icon(tile.icon, contentDescription = null, tint = iconTint, modifier = Modifier.size(20.dp))
                                                if (tile.badgeCount > 0) {
                                                    Box(
                                                        modifier = Modifier
                                                            .align(Alignment.TopEnd)
                                                            .clip(CircleShape)
                                                            .background(Color(0xFFEF4444))
                                                            .padding(horizontal = 4.dp, vertical = 1.dp)
                                                    ) {
                                                        Text(
                                                            text = "${tile.badgeCount}",
                                                            color = Color.White,
                                                            fontSize = 8.5.sp,
                                                            fontWeight = FontWeight.Bold
                                                        )
                                                    }
                                                }
                                            }
                                            Text(
                                                tile.label,
                                                color = p.text,
                                                fontSize = 11.sp,
                                                lineHeight = 13.sp,
                                                fontWeight = FontWeight.SemiBold,
                                                textAlign = TextAlign.Center,
                                                maxLines = 2,
                                                overflow = TextOverflow.Ellipsis
                                            )
                                        }
                                    }
                                }
                                repeat(3 - rowItems.size) { Spacer(Modifier.weight(1f)) }
                            }
                        }
                    }

                    MeetingSheet.AudioOutputPicker -> {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Text(tr(S.meeting_audio_picker_title), fontWeight = FontWeight.Bold, fontSize = 16.sp)
                            TextButton(onClick = { activeSheet = MeetingSheet.More }) {
                                Text(tr(S.meeting_back), fontSize = 12.sp, color = p.textSub)
                            }
                        }
                        CohavoraCard(
                            containerColor = p.surfaceAlt,
                            cornerRadius = 12.dp,
                            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 10.dp)
                        ) {
                            Text(
                                text = tr(
                                    S.meeting_audio_picker_current,
                                    roomState.activeAudioDeviceLabel.ifBlank { roomState.audioRoute.label }
                                ),
                                color = p.text,
                                fontSize = 12.5.sp,
                                fontWeight = FontWeight.SemiBold
                            )
                            Spacer(Modifier.height(2.dp))
                            Text(
                                text = tr(S.meeting_audio_picker_session_only),
                                color = p.textSub,
                                fontSize = 11.sp
                            )
                        }
                        AudioRoute.entries.forEach { route ->
                            val selected = roomState.audioRoute == route
                            val desc = tr(
                                when (route) {
                                    AudioRoute.SystemDefault -> S.meeting_audio_route_system_desc
                                    AudioRoute.Speaker -> S.meeting_audio_route_speaker_desc
                                    AudioRoute.BluetoothSco -> S.meeting_audio_route_bt_desc
                                    AudioRoute.Earpiece -> S.meeting_audio_route_earpiece_desc
                                }
                            )
                            CohavoraCard(
                                modifier = Modifier.fillMaxWidth(),
                                containerColor = if (selected) p.accentSoft else p.surfaceAlt,
                                borderColor = if (selected) p.accent else p.border,
                                cornerRadius = 14.dp,
                                onClick = {
                                    onSelectAudioRoute(route)
                                    activeSheet = null
                                },
                                contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp)
                            ) {
                                Row(
                                    modifier = Modifier.fillMaxWidth(),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.SpaceBetween
                                ) {
                                    Column(modifier = Modifier.weight(1f)) {
                                        Text(
                                            text = route.label,
                                            color = if (selected) p.accent else p.text,
                                            fontWeight = FontWeight.Bold,
                                            fontSize = 13.5.sp
                                        )
                                        Spacer(Modifier.height(2.dp))
                                        Text(
                                            text = desc,
                                            color = p.textSub,
                                            fontSize = 11.5.sp
                                        )
                                    }
                                    if (selected) {
                                        Spacer(Modifier.width(10.dp))
                                        Icon(
                                            imageVector = Icons.Rounded.Check,
                                            contentDescription = tr(S.meeting_selected_desc),
                                            tint = p.accent,
                                            modifier = Modifier.size(18.dp)
                                        )
                                    }
                                }
                            }
                        }
                    }

                    MeetingSheet.LeaveConfirm -> {
                        Text(tr(S.meeting_leave_confirm_title), fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        Text(
                            tr(S.meeting_leave_confirm_host_hint),
                            color = p.textSub,
                            fontSize = 12.5.sp
                        )
                        Spacer(Modifier.height(4.dp))
                        Button(
                            onClick = {
                                activeSheet = null
                                onEndMeetingForAll()
                            },
                            enabled = !endingMeetingBusy,
                            modifier = Modifier
                                .fillMaxWidth()
                                .height(46.dp)
                                .testTag(CohavoraTestTags.MEETING_END_ALL_BTN),
                            shape = RoundedCornerShape(14.dp),
                            colors = ButtonDefaults.buttonColors(
                                containerColor = Color(0xFFDC2626),
                                contentColor = Color.White
                            )
                        ) {
                            Text(
                                tr(if (endingMeetingBusy) S.meeting_ending_all else S.meeting_end_all),
                                fontWeight = FontWeight.Bold,
                                fontSize = 14.sp
                            )
                        }
                        CohavoraOutlineButton(
                            text = tr(S.meeting_leave_only),
                            onClick = {
                                activeSheet = null
                                onLeaveMeeting()
                            },
                            modifier = Modifier
                                .fillMaxWidth()
                                .testTag(CohavoraTestTags.MEETING_LEAVE_ONLY_BTN)
                        )
                        TextButton(
                            onClick = { activeSheet = null },
                            modifier = Modifier.align(Alignment.End)
                        ) {
                            Text(tr(S.meeting_cancel), color = p.textSub)
                        }
                    }

                    MeetingSheet.Telemetry -> {
                        TelemetrySheetContent(
                            roomState = roomState,
                            rendererMetrics = rendererMetrics,
                            liveTickerFlow = liveTickerFlow,
                            rendererMetricsFlow = rendererMetricsFlow,
                            frameTraceSnapshotFlow = frameTraceSnapshotFlow,
                            activeTab = telemetryTab,
                            exportResult = diagExportResult,
                            onSelectTab = { telemetryTab = it },
                            onExportDiagnostics = {
                                diagExportResult = onExportDiagnostics() ?: AppStrings.get(S.meeting_diag_export_failed)
                            },
                            onSetFrameTraceMode = onSetFrameTraceMode,
                            onFrameTracePanelVisibleChanged = onFrameTracePanelVisibleChanged,
                            onRefreshFrameTrace = onRefreshFrameTrace
                        )
                    }

                    MeetingSheet.ShareProtection -> {
                        ScreenShareProtectionSheetContent(
                            shareSystemAudio = shareSystemAudioDefault,
                            systemAudioSupported = shareState.systemAudioSupported && Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q,
                            sharePrivacyShield = sharePrivacyShield,
                            shareCallProtection = shareCallProtection,
                            shareFloatingBar = shareFloatingBar,
                            overlayPermissionGranted = overlayPermissionGranted,
                            qualityMode = shareQualityMode,
                            initialSkipPrompt = skipSharePreSheet,
                            onToggleSystemAudio = onUpdateShareSystemAudioDefault,
                            onTogglePrivacyShield = onUpdateSharePrivacyShield,
                            onToggleCallProtection = onUpdateShareCallProtection,
                            onToggleFloatingBar = onUpdateShareFloatingBar,
                            onRequestOverlayPermission = onRequestOverlayPermission,
                            onChangeQualityMode = onUpdateShareQuality,
                            onDismiss = { activeSheet = null },
                            onStartShare = { dontShowAgain ->
                                onUpdateSkipSharePreSheet(dontShowAgain)
                                activeSheet = null
                                launchScreenShareFlow(shareSystemAudioDefault, shareQualityMode)
                            },
                            shareDndProtection = shareDndProtection,
                            dndPermissionGranted = dndPermissionGranted,
                            shareStatusBarMask = shareStatusBarMask,
                            onToggleDndProtection = onUpdateShareDndProtection,
                            onRequestDndPermission = onRequestDndPermission,
                            onToggleStatusBarMask = onUpdateShareStatusBarMask
                        )
                    }

                    MeetingSheet.ActiveShareControl -> {
                        ActiveShareSettingsSheetContent(
                            shareState = shareState,
                            sharePrivacyShield = sharePrivacyShield,
                            shareCallProtection = shareCallProtection,
                            shareFloatingBar = shareFloatingBar,
                            overlayPermissionGranted = overlayPermissionGranted,
                            annotationOverlayRunning = annotationOverlayRunning,
                            onTogglePause = onTogglePauseShare,
                            onToggleShareAudio = ::handleToggleShareAudioClick,
                            onChangeQualityMode = onUpdateShareQuality,
                            onTogglePrivacyShield = onUpdateSharePrivacyShield,
                            onToggleCallProtection = onUpdateShareCallProtection,
                            onToggleFloatingBar = onUpdateShareFloatingBar,
                            onRequestOverlayPermission = onRequestOverlayPermission,
                            onToggleCrossAppAnnotation = onToggleCrossAppAnnotation,
                            onStopShare = {
                                activeSheet = null
                                onStopScreenShare()
                            },
                            shareDndProtection = shareDndProtection,
                            dndPermissionGranted = dndPermissionGranted,
                            shareStatusBarMask = shareStatusBarMask,
                            onToggleDndProtection = onUpdateShareDndProtection,
                            onRequestDndPermission = onRequestDndPermission,
                            onToggleStatusBarMask = onUpdateShareStatusBarMask
                        )
                    }

                    MeetingSheet.EncryptionRecovery -> {
                        val recoveryModifier = Modifier
                            .fillMaxWidth()
                            .testTag(CohavoraTestTags.MEETING_E2EE_RECOVER_SHEET)
                            .verticalScroll(rememberScrollState())
                        Column(
                            modifier = recoveryModifier,
                            verticalArrangement = Arrangement.spacedBy(10.dp)
                        ) {
                            Text(tr(S.meeting_e2ee_recover_title), fontWeight = FontWeight.Bold, fontSize = 16.sp)
                            Text(
                                tr(S.meeting_e2ee_recover_desc),
                                color = p.textSub,
                                fontSize = 12.sp
                            )
                            Text(
                                tr(S.meeting_e2ee_recover_status, roomState.e2eeStatusLabel),
                                color = p.accent,
                                fontSize = 12.sp,
                                fontWeight = FontWeight.SemiBold
                            )
                            OutlinedTextField(
                                value = draftE2eeRecoveryKey,
                                onValueChange = {
                                    draftE2eeRecoveryKey = it.take(4097)
                                    e2eeRecoveryError = null
                                },
                                label = { Text(tr(S.meeting_e2ee_key_label)) },
                                singleLine = true,
                                enabled = roomState.canRecoverE2eeKey && !e2eeRecoveryBusy,
                                visualTransformation = PasswordVisualTransformation(),
                                keyboardOptions = KeyboardOptions(
                                    keyboardType = KeyboardType.Password,
                                    imeAction = ImeAction.Done
                                ),
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .testTag(CohavoraTestTags.MEETING_E2EE_KEY_INPUT)
                            )
                            e2eeRecoveryError?.let { err ->
                                Text(err, color = p.danger, fontSize = 12.sp)
                            }
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.spacedBy(8.dp)
                            ) {
                                CohavoraOutlineButton(
                                    text = tr(S.meeting_cancel),
                                    onClick = {
                                        draftE2eeRecoveryKey = ""
                                        e2eeRecoveryError = null
                                        activeSheet = null
                                    },
                                    modifier = Modifier.weight(1f)
                                )
                                CohavoraPrimaryButton(
                                    text = tr(if (e2eeRecoveryBusy) S.meeting_e2ee_installing else S.meeting_e2ee_install),
                                    enabled = roomState.canRecoverE2eeKey && !e2eeRecoveryBusy,
                                    onClick = {
                                        val candidate = draftE2eeRecoveryKey
                                        draftE2eeRecoveryKey = ""
                                        if (candidate.isEmpty() || candidate.length > 4096 ||
                                            candidate.any { it.code !in 0x20..0x7e }
                                        ) {
                                            e2eeRecoveryError = AppStrings.get(S.meeting_e2ee_err_ascii)
                                            return@CohavoraPrimaryButton
                                        }
                                        e2eeRecoveryBusy = true
                                        e2eeRecoveryError = null
                                        onRecoverEncryptionKey(candidate) { ok ->
                                            e2eeRecoveryBusy = false
                                            if (ok) {
                                                showLocalBanner(AppStrings.get(S.meeting_banner_e2ee_recovered))
                                                activeSheet = null
                                            } else {
                                                e2eeRecoveryError = AppStrings.get(S.meeting_e2ee_err_generation)
                                            }
                                        }
                                    },
                                    modifier = Modifier
                                        .weight(1f)
                                        .testTag(CohavoraTestTags.MEETING_E2EE_SUBMIT_BTN)
                                )
                            }
                        }
                    }

                    MeetingSheet.DtmfKeypad -> {
                        val dtmfDisabledByE2ee = roomState.e2eeEnabled
                        val sipParticipants = remember(roomState.participants) {
                            remoteSipParticipants(roomState.participants)
                        }
                        val targetIdentity = remember(sipParticipants, selectedDtmfTargetIdentity) {
                            resolveSipDtmfTargetIdentity(sipParticipants, selectedDtmfTargetIdentity)
                        }
                        LaunchedEffect(sipParticipants, targetIdentity) {
                            if (selectedDtmfTargetIdentity != targetIdentity) {
                                selectedDtmfTargetIdentity = targetIdentity
                            }
                        }
                        val hasNoSipTarget = sipParticipants.isEmpty()
                        val keypadEnabled = !dtmfDisabledByE2ee && targetIdentity != null
                        val dtmfRows = listOf(
                            listOf("1" to 1, "2" to 2, "3" to 3),
                            listOf("4" to 4, "5" to 5, "6" to 6),
                            listOf("7" to 7, "8" to 8, "9" to 9),
                            listOf("*" to 10, "0" to 0, "#" to 11),
                        )
                        Column(
                            modifier = Modifier.fillMaxWidth(),
                            verticalArrangement = Arrangement.spacedBy(10.dp)
                        ) {
                            Text(tr(S.meeting_dtmf_title), fontWeight = FontWeight.Bold, fontSize = 16.sp)
                            Text(
                                text = when {
                                    dtmfDisabledByE2ee -> tr(S.meeting_dtmf_e2ee_hint)
                                    hasNoSipTarget -> tr(S.meeting_dtmf_no_sip_hint)
                                    else -> tr(S.meeting_dtmf_subtitle)
                                },
                                color = if (dtmfDisabledByE2ee || hasNoSipTarget) p.danger else p.textSub,
                                fontSize = 12.sp
                            )
                            if (sipParticipants.size == 1) {
                                val singleSip = sipParticipants.single()
                                val label = singleSip.displayName.trim().ifEmpty { singleSip.identity }
                                CohavoraCard(
                                    containerColor = p.surfaceAlt,
                                    cornerRadius = 12.dp,
                                    contentPadding = PaddingValues(horizontal = 12.dp, vertical = 8.dp)
                                ) {
                                    Text(
                                        text = tr(S.meeting_dtmf_bound_target, label),
                                        color = p.text,
                                        fontSize = 12.5.sp,
                                        fontWeight = FontWeight.SemiBold,
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis
                                    )
                                }
                            } else if (sipParticipants.size >= 3) {
                                Text(tr(S.meeting_dtmf_target_label), color = p.textSub, fontSize = 12.sp)
                                val labels = sipParticipants.map { sip ->
                                    sip.displayName.trim().ifEmpty { sip.identity }
                                }
                                CohavoraComboBox(
                                    options = sipParticipants.mapIndexed { index, sip ->
                                        val name = labels[index]
                                        val label = if (labels.count { it == name } > 1 && name != sip.identity) {
                                            "$name (${sip.identity})"
                                        } else name
                                        sip.identity to label
                                    },
                                    selected = targetIdentity.orEmpty(),
                                    enabled = !dtmfDisabledByE2ee,
                                    onSelect = {
                                        selectedDtmfTargetIdentity = it
                                        dtmfFeedback = null
                                        dtmfFeedbackError = false
                                    },
                                )
                            } else if (sipParticipants.size > 1) {
                                CohavoraCard(
                                    containerColor = p.surfaceAlt,
                                    cornerRadius = 12.dp,
                                    contentPadding = PaddingValues(horizontal = 12.dp, vertical = 10.dp)
                                ) {
                                    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                                        Text(
                                            text = tr(S.meeting_dtmf_target_label),
                                            color = p.textSub,
                                            fontSize = 12.sp,
                                            fontWeight = FontWeight.SemiBold
                                        )
                                        Row(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .horizontalScroll(rememberScrollState()),
                                            horizontalArrangement = Arrangement.spacedBy(8.dp),
                                            verticalAlignment = Alignment.CenterVertically
                                        ) {
                                            sipParticipants.forEach { sip ->
                                                val isSelected = sip.identity == targetIdentity
                                                val baseName = sip.displayName.trim().ifEmpty { sip.identity }
                                                val duplicateName = sipParticipants.count {
                                                    it.displayName.trim().ifEmpty { it.identity } == baseName
                                                } > 1
                                                val chipLabel = if (duplicateName && baseName != sip.identity) {
                                                    "$baseName (${sip.identity})"
                                                } else {
                                                    baseName
                                                }
                                                Row(
                                                    modifier = Modifier
                                                        .clip(RoundedCornerShape(999.dp))
                                                        .background(if (isSelected) p.accent else p.surface)
                                                        .border(
                                                            1.dp,
                                                            if (isSelected) p.accent else p.border,
                                                            RoundedCornerShape(999.dp)
                                                        )
                                                        .semantics { selected = isSelected }
                                                        .clickable(enabled = !dtmfDisabledByE2ee) {
                                                            if (selectedDtmfTargetIdentity != sip.identity) {
                                                                selectedDtmfTargetIdentity = sip.identity
                                                                dtmfFeedback = null
                                                                dtmfFeedbackError = false
                                                            }
                                                        }
                                                        .padding(horizontal = 12.dp, vertical = 6.dp),
                                                    verticalAlignment = Alignment.CenterVertically,
                                                    horizontalArrangement = Arrangement.spacedBy(4.dp)
                                                ) {
                                                    if (isSelected) {
                                                        Icon(
                                                            imageVector = Icons.Rounded.Check,
                                                            contentDescription = null,
                                                            tint = p.onAccent,
                                                            modifier = Modifier.size(14.dp)
                                                        )
                                                    }
                                                    Text(
                                                        text = chipLabel,
                                                        color = if (isSelected) p.onAccent else p.text,
                                                        fontSize = 12.sp,
                                                        fontWeight = FontWeight.SemiBold,
                                                        maxLines = 1
                                                    )
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(8.dp)
                            ) {
                                Box(
                                    modifier = Modifier
                                        .weight(1f)
                                        .clip(RoundedCornerShape(12.dp))
                                        .background(p.surfaceAlt)
                                        .border(1.dp, p.border, RoundedCornerShape(12.dp))
                                        .padding(horizontal = 12.dp, vertical = 10.dp)
                                ) {
                                    Text(
                                        text = if (dtmfToneCount > 0) {
                                            "•".repeat(minOf(dtmfToneCount, 24))
                                        } else {
                                            tr(S.meeting_dtmf_display_placeholder)
                                        },
                                        color = if (dtmfToneCount > 0) p.text else p.textMuted,
                                        fontSize = 15.sp,
                                        fontWeight = FontWeight.SemiBold,
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis
                                    )
                                }
                                CohavoraOutlineButton(
                                    text = tr(S.meeting_dtmf_clear_btn),
                                    onClick = {
                                        dtmfToneCount = 0
                                        dtmfFeedback = null
                                        dtmfFeedbackError = false
                                    },
                                    height = 40.dp
                                )
                            }
                            dtmfRows.forEach { row ->
                                Row(
                                    modifier = Modifier.fillMaxWidth(),
                                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                                ) {
                                    row.forEach { (digit, code) ->
                                        Button(
                                            onClick = {
                                                val boundTarget = targetIdentity?.trim()?.takeIf { it.isNotEmpty() } ?: return@Button
                                                onSendSipDtmf(code, digit, boundTarget) { ok, err ->
                                                    if (ok) {
                                                        dtmfToneCount += 1
                                                        dtmfFeedback = AppStrings.get(S.meeting_dtmf_sent)
                                                        dtmfFeedbackError = false
                                                    } else {
                                                        dtmfFeedback = err ?: AppStrings.get(S.meeting_dtmf_send_failed)
                                                        dtmfFeedbackError = true
                                                    }
                                                }
                                            },
                                            enabled = keypadEnabled,
                                            modifier = Modifier
                                                .weight(1f)
                                                .height(48.dp),
                                            shape = RoundedCornerShape(12.dp),
                                            colors = ButtonDefaults.buttonColors(
                                                containerColor = p.surfaceAlt,
                                                contentColor = p.text,
                                                disabledContainerColor = p.surfaceAlt.copy(alpha = 0.45f),
                                                disabledContentColor = p.textMuted
                                            )
                                        ) {
                                            Text(digit, fontSize = 17.sp, fontWeight = FontWeight.Bold)
                                        }
                                    }
                                }
                            }
                            dtmfFeedback?.let { msg ->
                                Text(
                                    text = msg,
                                    color = if (dtmfFeedbackError) p.danger else p.accent,
                                    fontSize = 12.sp
                                )
                            }
                            CohavoraOutlineButton(
                                text = tr(S.meeting_cancel),
                                onClick = { activeSheet = null },
                                modifier = Modifier.fillMaxWidth()
                            )
                        }
                    }

                    MeetingSheet.Polls,
                    MeetingSheet.VideoEffects -> Unit
                }
            }
        }
        }
    }

    removeConfirmParticipant?.let { member ->
        AlertDialog(
            onDismissRequest = { removeConfirmParticipant = null },
            containerColor = p.surface,
            titleContentColor = p.text,
            textContentColor = p.textSub,
            title = {
                Text(
                    text = tr(S.meeting_mod_remove_confirm_title),
                    fontWeight = FontWeight.Bold,
                    fontSize = 16.sp
                )
            },
            text = {
                Text(
                    text = tr(S.meeting_mod_remove_confirm_desc, member.displayName),
                    fontSize = 13.sp
                )
            },
            confirmButton = {
                TextButton(
                    onClick = {
                        removeConfirmParticipant = null
                        onRemoveParticipant(member.identity)
                    }
                ) {
                    Text(tr(S.meeting_mod_remove_confirm_btn), color = p.danger, fontWeight = FontWeight.Bold)
                }
            },
            dismissButton = {
                TextButton(onClick = { removeConfirmParticipant = null }) {
                    Text(tr(S.meeting_mod_cancel_btn), color = p.textSub)
                }
            }
        )
    }

    if (showDanmakuControlSheet) {
        DanmakuControlBottomSheet(
            danmakuState = danmakuState,
            onDismiss = { showDanmakuControlSheet = false },
            onSendDanmaku = onSendDanmaku,
            onToggleLocalVisible = onToggleDanmakuLocalVisible,
            onSetPolicy = onSetDanmakuPolicy
        )
    }

    if (showChatRecipientPicker) {
        val remoteRecipients = remember(participants) {
            participants.filter {
                !it.isLocal &&
                    it.participantKind != ParticipantKind.Agent &&
                    !it.identity.startsWith("lk-agent-") &&
                    it.identity.isNotBlank()
            }
        }
        AlertDialog(
            onDismissRequest = { showChatRecipientPicker = false },
            containerColor = p.surface,
            titleContentColor = p.text,
            textContentColor = p.text,
            title = {
                Text(
                    text = tr(S.meeting_chat_select_recipient_title),
                    fontWeight = FontWeight.Bold,
                    fontSize = 16.sp
                )
            },
            text = {
                LazyColumn(
                    modifier = Modifier
                        .fillMaxWidth()
                        .heightIn(max = 280.dp),
                    verticalArrangement = Arrangement.spacedBy(4.dp)
                ) {
                    item(key = "__everyone__") {
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .clip(RoundedCornerShape(10.dp))
                                .clickable {
                                    chatRecipientIdentity = ""
                                    showChatRecipientPicker = false
                                }
                                .padding(horizontal = 8.dp, vertical = 10.dp),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Text(tr(S.meeting_chat_everyone), color = p.text, fontWeight = FontWeight.SemiBold, fontSize = 13.5.sp)
                            if (chatRecipientIdentity.isEmpty()) {
                                Icon(Icons.Rounded.Check, contentDescription = null, tint = p.accent, modifier = Modifier.size(18.dp))
                            }
                        }
                    }
                    items(remoteRecipients, key = { it.identity }) { peer ->
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .clip(RoundedCornerShape(10.dp))
                                .clickable {
                                    chatRecipientIdentity = peer.identity
                                    showChatRecipientPicker = false
                                }
                                .padding(horizontal = 8.dp, vertical = 10.dp),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Text(peer.displayName, color = p.text, fontSize = 13.5.sp, maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.weight(1f))
                            if (chatRecipientIdentity == peer.identity) {
                                Icon(Icons.Rounded.Check, contentDescription = null, tint = p.accent, modifier = Modifier.size(18.dp))
                            }
                        }
                    }
                }
            },
            confirmButton = {
                TextButton(onClick = { showChatRecipientPicker = false }) {
                    Text(tr(S.meeting_mod_cancel_btn), color = p.textSub)
                }
            }
        )
    }
    }
}

@Composable
private fun rememberMeetingPollStrings(): PollSheetStrings = PollSheetStrings(
    sheetTitle = tr(S.meeting_poll_sheet_title),
    createPollBtn = tr(S.meeting_poll_create_btn),
    createTitle = tr(S.meeting_poll_create_title),
    backLabel = tr(S.meeting_poll_back_label),
    closeLabel = tr(S.meeting_poll_close_label),
    emptyTitle = tr(S.meeting_poll_empty_title),
    emptySubtitle = tr(S.meeting_poll_empty_sub),
    statusOpen = tr(S.meeting_poll_status_open),
    statusClosed = tr(S.meeting_poll_status_closed),
    statusPublished = tr(S.meeting_poll_status_published),
    statusCancelled = tr(S.meeting_poll_status_cancelled),
    statusArchived = tr(S.meeting_poll_status_archived),
    singleChoiceTag = tr(S.meeting_poll_single_tag),
    multipleChoiceTag = tr(S.meeting_poll_multiple_tag),
    anonymousTag = tr(S.meeting_poll_anonymous_tag),
    namedTag = tr(S.meeting_poll_named_tag),
    votersCountFormat = tr(S.meeting_poll_voters_count),
    creatorFormat = tr(S.meeting_poll_created_by),
    votedBadge = tr(S.meeting_poll_voted_badge),
    submitVote = tr(S.meeting_poll_submit_vote),
    updateVote = tr(S.meeting_poll_update_vote),
    resultsHiddenUntilPublished = tr(S.meeting_poll_hidden_until_published),
    resultsHiddenAfterVote = tr(S.meeting_poll_hidden_after_vote),
    actionClose = tr(S.meeting_poll_action_close),
    actionPublish = tr(S.meeting_poll_action_publish),
    actionUnpublish = tr(S.meeting_poll_action_unpublish),
    actionCancel = tr(S.meeting_poll_action_cancel),
    actionArchive = tr(S.meeting_poll_action_archive),
    viewVoters = tr(S.meeting_poll_view_voters),
    exportJson = tr(S.meeting_poll_export_json),
    exportCsv = tr(S.meeting_poll_export_csv),
    shareJson = tr(S.meeting_poll_share_json),
    shareCsv = tr(S.meeting_poll_share_csv),
    voterDetailTitle = tr(S.meeting_poll_voter_detail_title),
    noVotersYet = tr(S.meeting_poll_no_voters_yet),
    loadMoreVoters = tr(S.meeting_poll_load_more_voters),
    loadingVoters = tr(S.meeting_poll_loading_voters),
    retryVoters = tr(S.meeting_poll_retry_voters),
    voterLoadFailed = tr(S.meeting_poll_voter_load_failed),
    titlePlaceholder = tr(S.meeting_poll_title_placeholder),
    optionPlaceholderFormat = tr(S.meeting_poll_option_placeholder),
    addOption = tr(S.meeting_poll_add_option),
    removeOptionDesc = tr(S.meeting_poll_remove_option_desc),
    choiceModeLabel = tr(S.meeting_poll_choice_mode_label),
    minMaxChoicesFormat = tr(S.meeting_poll_min_max_choices),
    anonymousSwitchTitle = tr(S.meeting_poll_anonymous_switch),
    allowChangeSwitchTitle = tr(S.meeting_poll_allow_change_switch),
    publishOnCloseSwitchTitle = tr(S.meeting_poll_publish_on_close_switch),
    visibilityLabel = tr(S.meeting_poll_visibility_label),
    visLivePublic = tr(S.meeting_poll_vis_live_public),
    visAfterVote = tr(S.meeting_poll_vis_after_vote),
    visHostOnly = tr(S.meeting_poll_vis_host_only),
    durationLabel = tr(S.meeting_poll_duration_label),
    durationManual = tr(S.meeting_poll_duration_manual),
    createSubmit = tr(S.meeting_poll_create_submit),
    createInvalidHint = tr(S.meeting_poll_create_invalid_hint),
    exportSavedToast = tr(S.meeting_poll_export_saved_toast),
    exportFailedToast = tr(S.meeting_poll_export_failed_toast),
    exportUnavailableToast = tr(S.meeting_poll_export_unavailable_toast),
)

@Composable
fun rememberMeetingVideoEffectsStrings(): VideoEffectsSheetStrings = VideoEffectsSheetStrings(
    sheetTitle = tr(S.meeting_effects_sheet_title),
    closeLabel = tr(S.meeting_effects_close_label),
    resetAllLabel = tr(S.meeting_effects_reset_all),
    tabBackground = tr(S.meeting_effects_tab_bg),
    tabBeautyReshape = tr(S.meeting_effects_tab_beauty_reshape),
    tabPlugins = tr(S.meeting_effects_tab_plugins),
    bgPresetsTitle = tr(S.meeting_effects_bg_presets_title),
    bgAddCustomImage = tr(S.meeting_effects_bg_add_custom),
    bgBlurStrength = tr(S.meeting_effects_bg_blur_strength),
    bgEdgeFeather = tr(S.meeting_effects_bg_edge_feather),
    bgActiveImageLabel = tr(S.meeting_effects_bg_active_image),
    bgHint = tr(S.meeting_effects_bg_hint),
    presetOffLabel = tr(S.meeting_effects_preset_off),
    presetBlurLabel = tr(S.meeting_effects_preset_blur),
    beautyTitle = tr(S.meeting_effects_beauty_title),
    beautyEnableTitle = tr(S.meeting_effects_beauty_enable_title),
    beautyEnableSub = tr(S.meeting_effects_beauty_enable_sub),
    beautySmooth = tr(S.meeting_effects_beauty_smooth),
    beautyWhiten = tr(S.meeting_effects_beauty_whiten),
    beautyRosiness = tr(S.meeting_effects_beauty_rosiness),
    beautySharpen = tr(S.meeting_effects_beauty_sharpen),
    beautyLutStrength = tr(S.meeting_effects_beauty_lut_strength),
    resetSection = tr(S.meeting_effects_reset_section),
    reshapeTitle = tr(S.meeting_effects_reshape_title),
    reshapeEnableTitle = tr(S.meeting_effects_reshape_enable_title),
    reshapeEnableSub = tr(S.meeting_effects_reshape_enable_sub),
    reshapeMaxFacesLabel = tr(S.meeting_effects_reshape_max_faces_label),
    reshapeMaxFacesOne = tr(S.meeting_effects_reshape_max_faces_one),
    reshapeMaxFacesTwo = tr(S.meeting_effects_reshape_max_faces_two),
    reshapeSlimFace = tr(S.meeting_effects_reshape_slim_face),
    reshapeJawSlim = tr(S.meeting_effects_reshape_jaw_slim),
    reshapeChinLength = tr(S.meeting_effects_reshape_chin_length),
    reshapeEyeEnlarge = tr(S.meeting_effects_reshape_eye_enlarge),
    reshapeNoseSlim = tr(S.meeting_effects_reshape_nose_slim),
    reshapeMouthWidth = tr(S.meeting_effects_reshape_mouth_width),
    reshapeForehead = tr(S.meeting_effects_reshape_forehead),
    reshapeBrowLift = tr(S.meeting_effects_reshape_brow_lift),
    e2eeRequiredBadge = tr(S.meeting_effects_e2ee_required_badge),
    standardRoomBadge = tr(S.meeting_effects_standard_room_badge),
    importChvpackBtn = tr(S.meeting_effects_import_chvpack_btn),
    refreshCatalogBtn = tr(S.meeting_effects_refresh_catalog_btn),
    emptyCatalogTitle = tr(S.meeting_effects_empty_catalog_title),
    emptyCatalogSub = tr(S.meeting_effects_empty_catalog_sub),
    badgeBuiltin = tr(S.meeting_effects_badge_builtin),
    badgeSigned = tr(S.meeting_effects_badge_signed),
    badgeUnsigned = tr(S.meeting_effects_badge_unsigned),
    badgeE2eeBlocked = tr(S.meeting_effects_badge_e2ee_blocked),
    badgeAudio = tr(S.meeting_effects_badge_audio),
    badgeVideo = tr(S.meeting_effects_badge_video),
    badgeInference = tr(S.meeting_effects_badge_inference),
    schemaCardTitle = tr(S.meeting_effects_schema_card_title),
    schemaEmptyHint = tr(S.meeting_effects_schema_empty_hint),
    schemaLoadBuiltinBtn = tr(S.meeting_effects_schema_load_builtin_btn),
    schemaApplyBtn = tr(S.meeting_effects_schema_apply_btn),
    compareOriginalLabel = tr(S.meeting_effects_compare_hold),
    compareOriginalActiveLabel = tr(S.meeting_effects_compare_active_meeting),
    compareOriginalActivePlainLabel = tr(S.meeting_effects_compare_active_plain),
    aiStatusRealModelLabel = tr(S.meeting_effects_ai_ready),
    aiStatusDownloadingLabel = tr(S.meeting_effects_ai_downloading),
    aiStatusFallbackLabel = tr(S.meeting_effects_ai_fallback),
    previewCameraOffHint = tr(S.meeting_effects_preview_cam_off),
    previewEnableCameraBtn = tr(S.meeting_effects_preview_enable_cam),
)

@Composable
private fun MeetingSubtitleText(
    meetingCode: String,
    connectionLabel: String,
    fallbackElapsedSeconds: Long,
    liveTickerFlow: StateFlow<MeetingLiveTickerUi>?,
    modifier: Modifier = Modifier
) {
    val elapsed = liveTickerFlow?.collectAsState()?.value?.elapsedSeconds ?: fallbackElapsedSeconds
    val text = buildString {
        if (connectionLabel.isNotBlank()) {
            append(connectionLabel)
        } else {
            if (meetingCode.isNotBlank()) {
                append(meetingCode)
                append(" · ")
            }
            append(formatElapsed(elapsed))
        }
    }
    Text(
        text = text,
        color = if (connectionLabel.isBlank()) Color(0xB3FFFFFF) else Color(0xFFFBBF24),
        fontSize = 9.5.sp,
        lineHeight = 13.sp,
        letterSpacing = (-0.25).sp,
        maxLines = 1,
        overflow = TextOverflow.Ellipsis,
        modifier = modifier
    )
}

@Composable
private fun MeetingPipDurationText(
    fallbackElapsedSeconds: Long,
    statusWord: String,
    liveTickerFlow: StateFlow<MeetingLiveTickerUi>?
) {
    val elapsed = liveTickerFlow?.collectAsState()?.value?.elapsedSeconds ?: fallbackElapsedSeconds
    Text(
        text = "${formatElapsed(elapsed)} · $statusWord",
        color = Color.White,
        fontSize = 10.sp,
        fontWeight = FontWeight.Bold
    )
}

@Composable
private fun MeetingTopRecordingBadge(
    fallbackSeconds: Long,
    liveTickerFlow: StateFlow<MeetingLiveTickerUi>?,
    onClick: () -> Unit
) {
    val recordingSec = liveTickerFlow?.collectAsState()?.value?.localRecordingSeconds ?: fallbackSeconds
    Row(
        modifier = Modifier
            .clip(RoundedCornerShape(999.dp))
            .background(Color(0xD9991B1B))
            .clickable(onClick = onClick)
            .padding(horizontal = 8.dp, vertical = 5.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(4.dp)
    ) {
        Box(
            modifier = Modifier
                .size(7.dp)
                .clip(CircleShape)
                .background(Color(0xFFFCA5A5))
        )
        Text(
            text = "REC ${formatElapsed(recordingSec)}",
            color = Color.White,
            fontSize = 10.sp,
            fontWeight = FontWeight.Bold
        )
    }
}

@Composable
private fun MeetingTopQosPill(
    fallbackQos: MeetingQosMetrics,
    liveTickerFlow: StateFlow<MeetingLiveTickerUi>?,
    onClick: () -> Unit
) {
    LocalAppLanguage.current
    val qos = liveTickerFlow?.collectAsState()?.value?.qosMetrics ?: fallbackQos
    val qosDotColor = when (qos.qualityTier) {
        NetworkQualityTier.Excellent -> Color(0xFF4ADE80)
        NetworkQualityTier.Good -> Color(0xFF38BDF8)
        NetworkQualityTier.Fair -> Color(0xFFFBBF24)
        NetworkQualityTier.Poor -> Color(0xFFEF4444)
        NetworkQualityTier.Critical -> Color(0xFFDC2626)
        NetworkQualityTier.Unknown -> Color(0xFF94A3B8)
    }
    val qosLabel = if (qos.available) {
        val rtt = if (qos.rttMs >= 0.0) qos.rttMs.toInt().toString() else "–"
        val loss = if (qos.packetLossPercent >= 0.0) {
            String.format(Locale.getDefault(), "%.1f%%", qos.packetLossPercent)
        } else "–"
        val bitrateVal = maxOf(qos.uplinkKbps, qos.downlinkKbps)
        val bitrate = if (bitrateVal >= 0) "${bitrateVal}kbps" else "–"
        "${rtt}ms · $loss · $bitrate"
    } else {
        "QoS"
    }
    Row(
        modifier = Modifier
            .clip(RoundedCornerShape(999.dp))
                        .clickable(onClick = onClick)
            .padding(horizontal = 2.dp, vertical = 1.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(4.dp)
    ) {
        Box(
            modifier = Modifier
                .size(5.dp)
                .clip(CircleShape)
                .background(qosDotColor)
        )
        Text(qosLabel, color = Color.White, fontSize = 10.sp, lineHeight = 13.sp, fontWeight = FontWeight.Bold, maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}

@Composable
private fun TelemetrySheetContent(
    roomState: MeetingRoomUiState,
    rendererMetrics: VideoRendererMetrics,
    activeTab: TelemetryTab,
    exportResult: String?,
    onSelectTab: (TelemetryTab) -> Unit,
    onExportDiagnostics: () -> Unit,
    liveTickerFlow: StateFlow<MeetingLiveTickerUi>? = null,
    rendererMetricsFlow: StateFlow<VideoRendererMetrics>? = null,
    frameTraceSnapshotFlow: StateFlow<FrameTraceSnapshotUi?>? = null,
    onSetFrameTraceMode: (FrameTraceModeUi) -> Unit = {},
    onFrameTracePanelVisibleChanged: (Boolean) -> Unit = {},
    onRefreshFrameTrace: () -> Unit = {}
) {
    val p = CohavoraThemeTokens.palette
    val qos = liveTickerFlow?.collectAsState()?.value?.qosMetrics ?: roomState.qosMetrics
    val liveRendererMetrics = rendererMetricsFlow?.collectAsState()?.value ?: rendererMetrics
    val liveFrameTrace = frameTraceSnapshotFlow?.collectAsState()?.value
    val latestVisibilityCallback by rememberUpdatedState(onFrameTracePanelVisibleChanged)
    val isFrameTraceTab = activeTab == TelemetryTab.FrameTrace
    DisposableEffect(isFrameTraceTab) {
        if (isFrameTraceTab) {
            latestVisibilityCallback(true)
        }
        onDispose {
            if (isFrameTraceTab) {
                latestVisibilityCallback(false)
            }
        }
    }
    val tierTone = when (qos.qualityTier) {
        NetworkQualityTier.Excellent -> BadgeTone.Success
        NetworkQualityTier.Good -> BadgeTone.Accent
        NetworkQualityTier.Fair -> BadgeTone.Warning
        NetworkQualityTier.Poor -> BadgeTone.Danger
        NetworkQualityTier.Critical -> BadgeTone.Danger
        NetworkQualityTier.Unknown -> BadgeTone.Accent
    }

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .heightIn(max = 520.dp)
            .verticalScroll(rememberScrollState()),
        verticalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(tr(S.meeting_telemetry_title), fontWeight = FontWeight.Bold, fontSize = 16.sp)
                Text(
                    tr(if (qos.available) S.meeting_telemetry_sub_active else S.meeting_telemetry_sub_waiting),
                    color = p.textSub,
                    fontSize = 11.sp
                )
            }
            StatusBadgePill(qos.qualityTier.label, tierTone)
        }

        Row(
            modifier = Modifier
                .fillMaxWidth()
                .horizontalScroll(rememberScrollState()),
            horizontalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            TelemetryTab.entries.forEach { tab ->
                val selected = activeTab == tab
                Box(
                    modifier = Modifier
                        .clip(RoundedCornerShape(999.dp))
                        .background(if (selected) p.accent else p.surfaceAlt)
                        .border(1.dp, if (selected) p.accent else p.border, RoundedCornerShape(999.dp))
                        .clickable { onSelectTab(tab) }
                        .padding(horizontal = 12.dp, vertical = 6.dp),
                    contentAlignment = Alignment.Center
                ) {
                    Text(
                        text = tr(tab.labelRef),
                        color = if (selected) p.onAccent else p.textSub,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Bold,
                        maxLines = 1
                    )
                }
            }
        }

        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            QosStatMiniCard("RTT", if (qos.rttMs >= 0.0) "${qos.rttMs.toInt()} ms" else "-", Modifier.weight(1f))
            QosStatMiniCard(tr(S.meeting_telemetry_jitter), if (qos.jitterMs >= 0.0) String.format(Locale.US, "%.1f ms", qos.jitterMs) else "-", Modifier.weight(1f))
            QosStatMiniCard(tr(S.meeting_telemetry_loss), if (qos.packetLossPercent >= 0.0) String.format(Locale.US, "%.1f%%", qos.packetLossPercent) else tr(S.meeting_ft_kind_unavailable), Modifier.weight(1f))
            QosStatMiniCard(
                tr(S.meeting_telemetry_throughput),
                if (qos.available && qos.uplinkKbps >= 0 && qos.downlinkKbps >= 0) "${qos.uplinkKbps}/${qos.downlinkKbps}k" else tr(S.meeting_ft_kind_unavailable),
                Modifier.weight(1f)
            )
        }

        when (activeTab) {
            TelemetryTab.Network -> {
                CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 14.dp, contentPadding = PaddingValues(12.dp)) {
                    Text(tr(S.meeting_telemetry_bitrate_trend), color = p.text, fontWeight = FontWeight.Bold, fontSize = 12.sp)
                    Spacer(Modifier.height(6.dp))
                    QosSparklineChart(
                        history = qos.history,
                        primaryExtractor = { if (it.uplinkKbps >= 0) it.uplinkKbps.toFloat() else null },
                        secondaryExtractor = { if (it.downlinkKbps >= 0) it.downlinkKbps.toFloat() else null },
                        primaryColor = Color(0xFF22C55E),
                        secondaryColor = Color(0xFF38BDF8),
                        unit = "kbps",
                        modifier = Modifier.fillMaxWidth().height(92.dp)
                    )
                    Spacer(Modifier.height(4.dp))
                    Text(
                        if (qos.available && qos.uplinkKbps >= 0 && qos.downlinkKbps >= 0) {
                            tr(S.meeting_telemetry_bitrate_legend, qos.uplinkKbps, qos.downlinkKbps)
                        } else tr(S.meeting_ft_kind_unavailable),
                        color = p.textSub,
                        fontSize = 10.5.sp
                    )
                }
                CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 14.dp, contentPadding = PaddingValues(12.dp)) {
                    Text(tr(S.meeting_telemetry_rtt_trend), color = p.text, fontWeight = FontWeight.Bold, fontSize = 12.sp)
                    Spacer(Modifier.height(6.dp))
                    QosSparklineChart(
                        history = qos.history,
                        primaryExtractor = { if (it.rttMs.isFinite() && it.rttMs >= 0.0) it.rttMs.toFloat() else null },
                        secondaryExtractor = null,
                        primaryColor = Color(0xFFF59E0B),
                        secondaryColor = Color.Transparent,
                        unit = "ms",
                        modifier = Modifier.fillMaxWidth().height(76.dp)
                    )
                }
                CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 14.dp, contentPadding = PaddingValues(12.dp)) {
                    QosKeyValueRow(tr(S.meeting_telemetry_transport), qos.transportProtocol.uppercase(Locale.US).ifBlank { "-" })
                    QosKeyValueRow(tr(S.meeting_telemetry_avail_bw), if (qos.availableOutgoingKbps >= 0) "${qos.availableOutgoingKbps} kbps" else "-")
                    QosKeyValueRow(tr(S.meeting_telemetry_retransmits), "${qos.retransmittedPacketsSent}")
                    QosKeyValueRow(tr(S.meeting_telemetry_peer_conns), "${qos.peerConnectionCount}")
                }
            }

            TelemetryTab.Video -> {
                Text(tr(S.meeting_pipeline_title), color = p.text, fontWeight = FontWeight.Bold)
                if (qos.pipelineLatencyV2.isEmpty()) {
                    Text(tr(S.meeting_pipeline_waiting), color = p.textSub)
                }
                qos.pipelineLatencyV2.forEach { row ->
                    val rowTitle = when {
                        row.trackIndex > 0L -> tr(
                            if (row.local) S.meeting_pipeline_local_indexed else S.meeting_pipeline_remote_indexed,
                            row.trackIndex
                        )
                        row.trackRef.isNotBlank() -> tr(
                            if (row.local) S.meeting_pipeline_local else S.meeting_pipeline_remote,
                            row.trackRef
                        )
                        else -> tr(
                            if (row.local) S.meeting_pipeline_local else S.meeting_pipeline_remote,
                            "—"
                        )
                    }
                    CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 14.dp, contentPadding = PaddingValues(12.dp)) {
                        Text(rowTitle, color = p.text, fontWeight = FontWeight.Bold)
                        QosKeyValueRow(
                            tr(S.meeting_pipeline_capture),
                            formatPipelineStageLatency(row.stages["captureMs"], row.captureMs)
                        )
                        QosKeyValueRow(
                            tr(S.meeting_pipeline_encode),
                            formatPipelineStageLatency(row.stages["encodeMs"], row.encodeMs)
                        )
                        QosKeyValueRow(
                            tr(S.meeting_pipeline_send),
                            formatPipelineStageLatency(row.stages["sendQueueMs"], row.sendQueueMs)
                        )
                        if (row.local) {
                            QosKeyValueRow(
                                tr(S.meeting_pipeline_link_rtt),
                                formatPipelineStageLatency(row.stages["linkRttMs"], row.linkRttMs)
                            )
                        } else {
                            QosKeyValueRow(
                                tr(S.meeting_pipeline_network),
                                formatPipelineStageLatency(row.stages["networkRttEstimateMs"], row.networkRttEstimateMs)
                            )
                            QosKeyValueRow(
                                tr(S.meeting_pipeline_receive),
                                "${formatPipelineStageLatency(row.stages["assemblyMs"], row.assemblyMs)} / ${formatPipelineStageLatency(row.stages["jitterBufferMs"], row.jitterBufferMs)}"
                            )
                            QosKeyValueRow(
                                tr(S.meeting_pipeline_decode),
                                formatPipelineStageLatency(row.stages["decodeMs"], row.decodeMs)
                            )
                            QosKeyValueRow(
                                tr(S.meeting_pipeline_render),
                                formatPipelineStageLatency(row.stages["renderMs"], row.renderMs)
                            )
                            QosKeyValueRow(
                                tr(S.meeting_pipeline_draw),
                                formatPipelineStageLatency(row.stages["renderDrawMs"], row.renderDrawMs)
                            )
                        }
                    }
                }

                CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 14.dp, contentPadding = PaddingValues(12.dp)) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Text(
                            tr(S.meeting_telemetry_local_enc),
                            color = p.text,
                            fontWeight = FontWeight.Bold,
                            fontSize = 12.5.sp,
                            modifier = Modifier.weight(1f)
                        )
                        StatusBadgePill(tr(if (qos.hardwareEncoder) S.meeting_telemetry_hw_enc else S.meeting_telemetry_sw_auto), if (qos.hardwareEncoder) BadgeTone.Success else BadgeTone.Accent)
                    }
                    Spacer(Modifier.height(6.dp))
                    QosKeyValueRow(tr(S.meeting_telemetry_res_fps), "${qos.videoSendResolution.ifBlank { "-" }} @ ${qos.videoSendFps.toInt()} fps")
                    QosKeyValueRow(tr(S.meeting_telemetry_enc_impl), "${qos.videoSendCodec.ifBlank { "-" }} (${qos.videoEncoderImpl.ifBlank { "-" }})")
                    QosKeyValueRow(tr(S.meeting_telemetry_limit_reason), qos.qualityLimitationReason.ifBlank { "none" })
                }
                CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 14.dp, contentPadding = PaddingValues(12.dp)) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Text(
                            tr(S.meeting_telemetry_remote_dec),
                            color = p.text,
                            fontWeight = FontWeight.Bold,
                            fontSize = 12.5.sp,
                            modifier = Modifier.weight(1f)
                        )
                        StatusBadgePill(tr(if (qos.hardwareDecoder) S.meeting_telemetry_hw_dec else S.meeting_telemetry_sw_auto), if (qos.hardwareDecoder) BadgeTone.Success else BadgeTone.Accent)
                    }
                    Spacer(Modifier.height(6.dp))
                    QosKeyValueRow(tr(S.meeting_telemetry_res_fps), "${qos.videoRecvResolution.ifBlank { "-" }} @ ${qos.videoRecvFps.toInt()} fps")
                    QosKeyValueRow(tr(S.meeting_telemetry_dec_impl), "${qos.videoRecvCodec.ifBlank { "-" }} (${qos.videoDecoderImpl.ifBlank { "-" }})")
                    QosKeyValueRow(tr(S.meeting_telemetry_freeze_drop), tr(S.meeting_telemetry_freeze_drop_val, qos.videoFreezeCount, qos.videoDroppedFrames))
                }
            }

            TelemetryTab.Audio -> {
                QosKeyValueRow(
                    tr(S.meeting_pipeline_audio),
                    formatPipelineStageLatency(qos.audioPlayoutStage, qos.audioPlayoutMs)
                )
                CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 14.dp, contentPadding = PaddingValues(12.dp)) {
                    QosKeyValueRow(tr(S.meeting_telemetry_audio_codec), qos.audioCodec.ifBlank { "opus" })
                    QosKeyValueRow(
                        tr(S.meeting_telemetry_jitter_buffer),
                        if (qos.audioJitterBufferMs >= 0.0) String.format(Locale.US, "%.1f ms", qos.audioJitterBufferMs) else tr(S.meeting_ft_kind_unavailable)
                    )
                    QosKeyValueRow(
                        tr(S.meeting_telemetry_plc_rate),
                        if (qos.audioConcealmentPercent >= 0.0) String.format(Locale.US, "%.2f%%", qos.audioConcealmentPercent) else tr(S.meeting_ft_kind_unavailable)
                    )
                    QosKeyValueRow(
                        tr(S.meeting_telemetry_plc_samples),
                        formatAudioConcealmentSummary(qos.audioConcealedSamples, qos.audioTotalSamples)
                    )
                    QosKeyValueRow(tr(S.meeting_telemetry_audio_device), roomState.activeAudioDeviceLabel.ifBlank { roomState.audioRoute.label })
                }
            }

            TelemetryTab.RendererDiag -> {
                CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 14.dp, contentPadding = PaddingValues(12.dp)) {
                    Text(tr(S.meeting_telemetry_pipeline, liveRendererMetrics.rendererModeLabel), color = p.text, fontWeight = FontWeight.Bold, fontSize = 12.5.sp)
                    Spacer(Modifier.height(6.dp))
                    QosKeyValueRow(tr(S.meeting_telemetry_active_surfaces), "${liveRendererMetrics.activeSurfaces}")
                    QosKeyValueRow(tr(S.meeting_telemetry_hw_zero_copy), "${liveRendererMetrics.hwZeroCopyFrames}")
                    QosKeyValueRow(tr(S.meeting_telemetry_gpu_i420), "${liveRendererMetrics.i420GpuFrames}")
                    QosKeyValueRow(tr(S.meeting_telemetry_drop_cpu), "${liveRendererMetrics.droppedFrames} / ${liveRendererMetrics.cpuSyncFallbacks}")
                }
                CohavoraPrimaryButton(
                    text = tr(S.meeting_telemetry_export_json),
                    onClick = onExportDiagnostics,
                    modifier = Modifier.fillMaxWidth()
                )
                exportResult?.let { msg ->
                    Text(msg, color = p.accent, fontSize = 11.5.sp)
                }
            }

            TelemetryTab.FrameTrace -> {
                FrameTraceTabContent(
                    roomState = roomState,
                    snapshot = liveFrameTrace,
                    onSetMode = onSetFrameTraceMode,
                    onRefresh = onRefreshFrameTrace,
                )
            }
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun FrameTraceTabContent(
    roomState: MeetingRoomUiState,
    snapshot: FrameTraceSnapshotUi?,
    onSetMode: (FrameTraceModeUi) -> Unit,
    onRefresh: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val effectiveMode = snapshot?.mode ?: roomState.frameTraceMode
    val gate = snapshot?.trailerGate ?: "disabled"
    val remSec = snapshot?.diagnosticRemainingMs?.takeIf { it > 0L }?.let { (it + 999L) / 1000L } ?: 0L
    val modeBadgeLabel = when {
        effectiveMode == FrameTraceModeUi.Diagnostic && remSec > 0L -> tr(S.meeting_ft_mode_diag_rem, remSec)
        effectiveMode == FrameTraceModeUi.Diagnostic -> tr(S.meeting_ft_mode_diagnostic)
        effectiveMode == FrameTraceModeUi.Normal -> tr(S.meeting_ft_mode_normal)
        else -> tr(S.meeting_ft_mode_off)
    }
    val modeBadgeTone = when (effectiveMode) {
        FrameTraceModeUi.Normal -> BadgeTone.Success
        FrameTraceModeUi.Diagnostic -> BadgeTone.Warning
        FrameTraceModeUi.Off -> BadgeTone.Accent
    }
    val (gateLabelRef, gateHintRef, gateTone) = when (gate) {
        "open" -> Triple(S.meeting_ft_gate_open, S.meeting_ft_gate_hint_open, BadgeTone.Success)
        "open_sfu_verified" -> Triple(S.meeting_ft_gate_open_sfu, S.meeting_ft_gate_hint_open_sfu, BadgeTone.Success)
        "blocked_no_local_trailer" -> Triple(S.meeting_ft_gate_no_trailer, S.meeting_ft_gate_hint_no_trailer, BadgeTone.Warning)
        "blocked_no_track_frame_id" -> Triple(S.meeting_ft_gate_no_frame_id, S.meeting_ft_gate_hint_no_frame_id, BadgeTone.Warning)
        "blocked_no_capable_peer" -> Triple(S.meeting_ft_gate_no_peer, S.meeting_ft_gate_hint_no_peer, BadgeTone.Warning)
        "blocked_mixed_client" -> Triple(S.meeting_ft_gate_mixed, S.meeting_ft_gate_hint_mixed, BadgeTone.Danger)
        else -> Triple(S.meeting_ft_gate_disabled, S.meeting_ft_gate_hint_disabled, BadgeTone.Accent)
    }

    CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 14.dp, contentPadding = PaddingValues(12.dp)) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Text(
                tr(S.meeting_ft_title),
                color = p.text,
                fontWeight = FontWeight.Bold,
                fontSize = 12.5.sp,
                modifier = Modifier.weight(1f)
            )
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                StatusBadgePill(modeBadgeLabel, modeBadgeTone)
                Box(
                    modifier = Modifier
                        .clip(RoundedCornerShape(999.dp))
                        .background(p.surface)
                        .border(1.dp, p.border, RoundedCornerShape(999.dp))
                        .clickable(enabled = roomState.isRealMeetingActive) { onRefresh() }
                        .padding(horizontal = 10.dp, vertical = 4.dp)
                ) {
                    Text(
                        tr(S.meeting_ft_refresh),
                        color = if (roomState.isRealMeetingActive) p.text else p.textMuted,
                        fontSize = 10.5.sp,
                        fontWeight = FontWeight.SemiBold
                    )
                }
            }
        }
        Spacer(Modifier.height(8.dp))
        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            listOf(
                FrameTraceModeUi.Off to tr(S.meeting_ft_mode_off),
                FrameTraceModeUi.Normal to tr(S.meeting_ft_mode_normal),
                FrameTraceModeUi.Diagnostic to tr(S.meeting_ft_mode_diagnostic),
            ).forEach { (mode, label) ->
                val selected = roomState.frameTraceMode == mode
                Box(
                    modifier = Modifier
                        .weight(1f)
                        .clip(RoundedCornerShape(10.dp))
                        .background(if (selected) p.accent else p.surface)
                        .border(1.dp, if (selected) p.accent else p.border, RoundedCornerShape(10.dp))
                        .clickable(enabled = roomState.isRealMeetingActive) { onSetMode(mode) }
                        .padding(vertical = 6.dp, horizontal = 4.dp),
                    contentAlignment = Alignment.Center
                ) {
                    Text(
                        text = label,
                        color = if (!roomState.isRealMeetingActive) p.textMuted else if (selected) p.onAccent else p.text,
                        fontSize = 10.5.sp,
                        fontWeight = FontWeight.SemiBold,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
            }
        }
        Spacer(Modifier.height(8.dp))
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(
                tr(S.meeting_ft_gate_label),
                color = p.textSub,
                fontSize = 11.sp,
                modifier = Modifier.weight(1f)
            )
            StatusBadgePill(tr(gateLabelRef), gateTone)
        }
        Spacer(Modifier.height(4.dp))
        Text(tr(gateHintRef), color = p.textSub, fontSize = 10.5.sp)
        Spacer(Modifier.height(3.dp))
        Text(
            tr(if (roomState.frameTraceActive) S.meeting_ft_surface_hint else S.meeting_ft_off_hint),
            color = p.textMuted,
            fontSize = 10.5.sp
        )
    }

    val tracks = snapshot?.tracks.orEmpty()
    var selectedTrackSid by rememberSaveable { mutableStateOf("") }
    val sortedTrackSids = tracks.keys.sorted()
    val defaultTrackSid = sortedTrackSids.firstOrNull { sid ->
        val t = tracks[sid]
        t != null && t.tracked && t.completedCount > 0L
    } ?: sortedTrackSids.firstOrNull().orEmpty()
    val resolvedTrackSid = if (selectedTrackSid in tracks) selectedTrackSid else defaultTrackSid
    val selectedTrack: FrameTraceTrackUi? = tracks[resolvedTrackSid]

    if (sortedTrackSids.size > 1) {
        FlowRow(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(6.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            sortedTrackSids.forEach { sid ->
                val trackItem = tracks[sid]
                val selected = sid == resolvedTrackSid
                val suffix = if (trackItem?.tracked == true) tr(S.meeting_ft_tracked_suffix) else ""
                Box(
                    modifier = Modifier
                        .clip(RoundedCornerShape(999.dp))
                        .background(if (selected) p.accent else p.surfaceAlt)
                        .border(1.dp, if (selected) p.accent else p.border, RoundedCornerShape(999.dp))
                        .clickable { selectedTrackSid = sid }
                        .padding(horizontal = 10.dp, vertical = 5.dp)
                ) {
                    Text(
                        text = "$sid$suffix",
                        color = if (selected) p.onAccent else p.text,
                        fontSize = 10.5.sp,
                        fontWeight = FontWeight.SemiBold,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
            }
        }
    }

    val peers = snapshot?.peers.orEmpty()
    val resolvedPeer = selectedTrack?.participantSid?.takeIf { it.isNotEmpty() }?.let { peers[it] }
        ?: peers.values.firstOrNull()
    val clockState = resolvedPeer?.clockState ?: selectedTrack?.latestFrame?.clockState ?: "invalid"
    val hasPeerClock = resolvedPeer != null || selectedTrack?.latestFrame != null
    val clockUncUs = resolvedPeer?.clockUncertaintyUs ?: selectedTrack?.latestFrame?.clockUncertaintyUs ?: 0L
    val acceptedSamples = resolvedPeer?.acceptedClockSamples ?: 0L
    val clockStateText = when (clockState) {
        "valid" -> tr(S.meeting_ft_clock_valid)
        "warming_up" -> tr(S.meeting_ft_clock_warming_up)
        "uncertain" -> tr(S.meeting_ft_clock_uncertain)
        "stale" -> tr(S.meeting_ft_clock_stale)
        else -> tr(S.meeting_ft_clock_invalid)
    }
    val clockCardVal = when {
        snapshot == null || (!snapshot.hasData && !hasPeerClock) -> "--"
        !hasPeerClock -> tr(S.meeting_ft_clock_waiting)
        clockState == "valid" || clockState == "uncertain" ->
            "$clockStateText (${FrameTraceSnapshotParser.formatUncertaintyUs(clockUncUs)})"
        else -> clockStateText
    }
    val submitP50 = selectedTrack?.stages?.get("e2eCaptureToSubmitUs")?.takeIf { it.n > 0L }?.p50Us
    val displayP50 = selectedTrack?.stages?.get("e2eCaptureToDisplayUs")?.takeIf { it.n > 0L }?.p50Us
    val presentP50 = selectedTrack?.stages?.get("submitToDisplayUs")?.takeIf { it.n > 0L }?.p50Us

    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        QosStatMiniCard(tr(S.meeting_ft_clock_label), clockCardVal, Modifier.weight(1f))
        QosStatMiniCard(tr(S.meeting_ft_e2e_submit), FrameTraceSnapshotParser.formatUs(submitP50), Modifier.weight(1f))
    }
    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        QosStatMiniCard(tr(S.meeting_ft_e2e_display), FrameTraceSnapshotParser.formatUs(displayP50), Modifier.weight(1f))
        QosStatMiniCard(tr(S.meeting_ft_present_delta), FrameTraceSnapshotParser.formatUs(presentP50), Modifier.weight(1f))
    }

    if (selectedTrack?.trailerStripped == true) {
        Text(tr(S.meeting_ft_trailer_stripped), color = p.danger, fontSize = 11.sp, fontWeight = FontWeight.SemiBold)
    }
    if (hasPeerClock && clockState != "valid") {
        Text(
            tr(S.meeting_ft_clock_not_valid_hint, clockStateText, acceptedSamples.toInt()),
            color = p.warning,
            fontSize = 11.sp
        )
    }

    if (selectedTrack != null) {
        CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 14.dp, contentPadding = PaddingValues(12.dp)) {
            Text(tr(S.meeting_ft_stages_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 12.5.sp)
            Spacer(Modifier.height(2.dp))
            Text(tr(S.meeting_ft_no_sum_note), color = p.textMuted, fontSize = 10.sp)
            Spacer(Modifier.height(8.dp))
            val latest = selectedTrack.latestFrame
            FrameTraceSnapshotParser.STAGE_ORDER.forEach { stageKey ->
                val stage = selectedTrack.stages[stageKey]
                val stageLabel = when (stageKey) {
                    "rtcPreprocessUs" -> tr(S.meeting_ft_stage_rtc_preprocess)
                    "encoderWaitUs" -> tr(S.meeting_ft_stage_encoder_wait)
                    "encodeUs" -> tr(S.meeting_ft_stage_encode)
                    "encodeToTrailerUs" -> tr(S.meeting_ft_stage_encode_to_trailer)
                    "trailerToFirstRtpUs" -> tr(S.meeting_ft_stage_trailer_to_first_rtp)
                    "networkOneWayUs" -> tr(S.meeting_ft_stage_network_one_way)
                    "rxSpanUs" -> tr(S.meeting_ft_stage_rx_span)
                    "lastRtpToTrailerUs" -> tr(S.meeting_ft_stage_last_rtp_to_trailer)
                    "trailerToDecodeUs" -> tr(S.meeting_ft_stage_trailer_to_decode)
                    "decodeUs" -> tr(S.meeting_ft_stage_decode)
                    "decodeDeliveryUs" -> tr(S.meeting_ft_stage_decode_delivery)
                    "renderQueueUs" -> tr(S.meeting_ft_stage_render_queue)
                    "rxTrailerToSubmitUs" -> tr(S.meeting_ft_stage_rx_trailer_to_submit)
                    "submitToDisplayUs" -> tr(S.meeting_ft_stage_submit_to_display)
                    "e2eCaptureToSubmitUs" -> tr(S.meeting_ft_stage_e2e_submit)
                    "e2eCaptureToDisplayUs" -> tr(S.meeting_ft_stage_e2e_display)
                    else -> stageKey
                }
                val kindLabel = when (stage?.kind) {
                    "measured" -> tr(S.meeting_ft_kind_measured)
                    "estimated_native_presentation" -> tr(S.meeting_ft_kind_native_pres)
                    "estimated" -> tr(S.meeting_ft_kind_estimated)
                    else -> tr(S.meeting_ft_kind_unavailable)
                }
                val uncSuffix = when (stageKey) {
                    "networkOneWayUs" -> (latest?.networkUncertaintyUs?.takeIf { it > 0L } ?: clockUncUs.takeIf { clockState == "valid" })
                    "e2eCaptureToSubmitUs", "e2eCaptureToDisplayUs" ->
                        (latest?.e2eUncertaintyUs?.takeIf { it > 0L } ?: clockUncUs.takeIf { clockState == "valid" })
                    else -> null
                }?.let { " · ${FrameTraceSnapshotParser.formatUncertaintyUs(it)}" }.orEmpty()
                val nVal = stage?.n ?: 0L
                val pStr = if (nVal > 0L && stage != null) {
                    "${FrameTraceSnapshotParser.formatUs(stage.p50Us)} / ${FrameTraceSnapshotParser.formatUs(stage.p95Us)} / ${FrameTraceSnapshotParser.formatUs(stage.p99Us)}"
                } else {
                    "-- / -- / --"
                }
                Column(modifier = Modifier.fillMaxWidth().padding(vertical = 3.dp)) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Text(stageLabel, color = p.text, fontSize = 11.sp, fontWeight = FontWeight.SemiBold, modifier = Modifier.weight(1f))
                        Text(pStr, color = p.text, fontSize = 10.5.sp, fontFamily = FontFamily.Monospace)
                    }
                    Text(
                        "$kindLabel · n=$nVal${if (nVal > 0L) uncSuffix else ""}",
                        color = p.textMuted,
                        fontSize = 9.5.sp
                    )
                }
            }
        }
    } else if (snapshot != null && snapshot.hasData) {
        CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 14.dp, contentPadding = PaddingValues(12.dp)) {
            Text(tr(S.meeting_ft_no_tracks), color = p.textSub, fontSize = 11.5.sp)
        }
    }

    if (snapshot != null && snapshot.hasData) {
        val c = snapshot.counters
        CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 14.dp, contentPadding = PaddingValues(12.dp)) {
            Text(tr(S.meeting_ft_counters_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 12.5.sp)
            Spacer(Modifier.height(6.dp))
            QosKeyValueRow(tr(S.meeting_ft_tx_sent), "${c.txSentFrames} / ${c.txSentBatches}")
            QosKeyValueRow(tr(S.meeting_ft_rx_matched), "${c.rxMatched} / ${c.rxTrailersSeen}")
            QosKeyValueRow(tr(S.meeting_ft_missing), "${c.rxMissingTrailer}/${c.rxMissingTx}/${c.rxExpired}")
            QosKeyValueRow(
                tr(S.meeting_ft_dropped),
                "${c.txDroppedCaptureOverwrite}/${c.txDroppedCapacity}/${c.txBudgetDropped}/${c.recorderDropped}"
            )
            if (selectedTrack != null) {
                val pc = selectedTrack.presentationCounts
                val presLine = listOf(
                    "${tr(S.meeting_ft_pres_confirmed)}=${pc.confirmed}",
                    "${tr(S.meeting_ft_pres_timeout)}=${pc.timeout}",
                    "${tr(S.meeting_ft_pres_unsupported)}=${pc.unsupported}",
                    "${tr(S.meeting_ft_pres_superseded)}=${pc.superseded}",
                    "${tr(S.meeting_ft_pres_disjoint)}=${pc.disjoint}",
                    "${tr(S.meeting_ft_pres_occluded)}=${pc.occluded}",
                    "${tr(S.meeting_ft_pres_reset)}=${pc.reset}",
                    "${tr(S.meeting_ft_pres_pending)}=${pc.pending}",
                ).joinToString(" · ")
                Spacer(Modifier.height(4.dp))
                Text("${tr(S.meeting_ft_pres_counts)}: $presLine", color = p.textSub, fontSize = 10.sp)
                selectedTrack.latestFrame?.let { lf ->
                    val lfStatus = when (lf.presentationStatus) {
                        "confirmed" -> tr(S.meeting_ft_pres_confirmed)
                        "pending" -> tr(S.meeting_ft_pres_pending)
                        "superseded" -> tr(S.meeting_ft_pres_superseded)
                        "disjoint" -> tr(S.meeting_ft_pres_disjoint)
                        "occluded" -> tr(S.meeting_ft_pres_occluded)
                        "timeout" -> tr(S.meeting_ft_pres_timeout)
                        "reset" -> tr(S.meeting_ft_pres_reset)
                        else -> tr(S.meeting_ft_pres_unsupported)
                    }
                    Spacer(Modifier.height(3.dp))
                    Text(
                        "${tr(S.meeting_ft_latest_frame)} #${lf.frameId} · $lfStatus · " +
                            "T01→T19 ${FrameTraceSnapshotParser.formatUs(lf.e2eCaptureToSubmitUs)} · " +
                            "T19→T20 ${FrameTraceSnapshotParser.formatUs(lf.submitToDisplayUs)} · " +
                            "T01→T20 ${FrameTraceSnapshotParser.formatUs(lf.e2eCaptureToDisplayUs)}",
                        color = p.textSub,
                        fontSize = 10.sp
                    )
                }
            }
        }
    }

    Text(tr(S.meeting_ft_unavailable_note), color = p.textMuted, fontSize = 10.sp)
}

@Composable
private fun QosStatMiniCard(label: String, value: String, modifier: Modifier = Modifier) {
    val p = CohavoraThemeTokens.palette
    Column(
        modifier = modifier
            .clip(RoundedCornerShape(12.dp))
            .background(p.surfaceAlt)
            .border(1.dp, p.border, RoundedCornerShape(12.dp))
            .padding(horizontal = 8.dp, vertical = 7.dp)
    ) {
        Text(label, color = p.textMuted, fontSize = 10.sp)
        Spacer(Modifier.height(2.dp))
        Text(value, color = p.text, fontSize = 12.sp, fontWeight = FontWeight.Bold, maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}

@Composable
private fun QosKeyValueRow(label: String, value: String) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(vertical = 3.dp),
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalAlignment = Alignment.Top
    ) {
        Text(
            text = label,
            color = p.textSub,
            fontSize = 11.5.sp,
            modifier = Modifier.widthIn(max = 168.dp)
        )
        Text(
            text = value,
            color = p.text,
            fontSize = 11.5.sp,
            fontWeight = FontWeight.SemiBold,
            textAlign = TextAlign.End,
            modifier = Modifier.weight(1f)
        )
    }
}

@Composable
private fun formatPipelineStageLatency(
    stage: PipelineStageMetric?,
    fallbackMs: Double
): String {
    if (stage != null) {
        return when (stage.reason) {
            "ok" -> if (stage.ms.isFinite() && stage.ms >= 0.0) {
                String.format(Locale.getDefault(), "%.1f ms", stage.ms)
            } else "—"
            "remote_window_unknown" -> if (stage.ms.isFinite() && stage.ms >= 0.0) {
                String.format(Locale.getDefault(), "~%.1f ms", stage.ms)
            } else "—"
            "quantized_zero" -> tr(S.meeting_pipeline_status_quantized_zero)
            "warming_up" -> tr(S.meeting_pipeline_status_warming_up)
            "no_samples" -> tr(S.meeting_pipeline_status_no_samples)
            "counter_reset" -> tr(S.meeting_pipeline_status_counter_reset)
            "expired" -> tr(S.meeting_pipeline_status_expired)
            "unsupported" -> tr(S.meeting_pipeline_status_unsupported)
            else -> "—"
        }
    }
    return if (fallbackMs.isFinite() && fallbackMs >= 0.0) {
        String.format(Locale.getDefault(), "%.1f ms", fallbackMs)
    } else "—"
}

@Composable
private fun QosSparklineChart(
    history: List<QosHistorySample>,
    primaryExtractor: (QosHistorySample) -> Float?,
    secondaryExtractor: ((QosHistorySample) -> Float?)?,
    primaryColor: Color,
    secondaryColor: Color,
    unit: String,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val values1 = history.map(primaryExtractor).map { v -> if (v != null && v.isFinite() && v >= 0f) v else null }
    val values2 = secondaryExtractor?.let { ext ->
        history.map(ext).map { v -> if (v != null && v.isFinite() && v >= 0f) v else null }
    } ?: emptyList()
    val valid1 = values1.filterNotNull()
    val valid2 = values2.filterNotNull()
    if (valid1.size < 2 && valid2.size < 2) {
        Box(
            modifier = modifier
                .clip(RoundedCornerShape(10.dp))
                .background(p.bg.copy(alpha = 0.55f)),
            contentAlignment = Alignment.Center
        ) {
            Text(tr(S.meeting_telemetry_chart_waiting), color = p.textMuted, fontSize = 11.sp)
        }
        return
    }
    val maxVal = maxOf(1f, valid1.maxOrNull() ?: 1f, valid2.maxOrNull() ?: 1f)
    Column(
        modifier = modifier
            .clip(RoundedCornerShape(10.dp))
            .background(p.bg.copy(alpha = 0.55f))
            .padding(8.dp)
    ) {
        Text(
            text = tr(S.meeting_telemetry_chart_peak, maxVal.toInt(), unit),
            color = p.textMuted,
            fontSize = 9.5.sp,
            modifier = Modifier.align(Alignment.End)
        )
        Spacer(Modifier.height(2.dp))
        Canvas(modifier = Modifier.fillMaxWidth().weight(1f)) {
            val w = size.width
            val h = size.height
            drawLine(p.border, Offset(0f, h * 0.5f), Offset(w, h * 0.5f), strokeWidth = 1.dp.toPx())
            fun drawSeries(vals: List<Float?>, color: Color, strokeWidthPx: Float) {
                if (vals.isEmpty()) return
                val path = Path()
                val singlePoints = ArrayList<Offset>()
                var active = false
                var runLen = 0
                var lastPt = Offset.Zero
                vals.forEachIndexed { idx, v ->
                    if (v == null) {
                        if (active && runLen == 1) singlePoints.add(lastPt)
                        active = false
                        runLen = 0
                        return@forEachIndexed
                    }
                    val x = if (vals.size <= 1) 0f else (idx.toFloat() / (vals.size - 1)) * w
                    val y = h - ((v / maxVal).coerceIn(0f, 1f) * (h - 4.dp.toPx())) - 2.dp.toPx()
                    val pt = Offset(x, y)
                    if (!active) {
                        path.moveTo(x, y)
                        active = true
                        runLen = 1
                    } else {
                        path.lineTo(x, y)
                        runLen += 1
                    }
                    lastPt = pt
                }
                if (active && runLen == 1) singlePoints.add(lastPt)
                drawPath(path, color = color, style = Stroke(width = strokeWidthPx, cap = StrokeCap.Round))
                singlePoints.forEach { pt ->
                    drawCircle(color = color, radius = 2.dp.toPx(), center = pt)
                }
            }
            if (values2.isNotEmpty()) {
                drawSeries(values2, secondaryColor, 2.dp.toPx())
            }
            drawSeries(values1, primaryColor, 2.2.dp.toPx())
        }
    }
}

private fun formatElapsed(seconds: Long): String {
    val safe = maxOf(0L, seconds)
    val h = safe / 3600L
    val m = (safe % 3600L) / 60L
    val s = safe % 60L
    return if (h > 0L) "%02d:%02d:%02d".format(h, m, s) else "%02d:%02d".format(m, s)
}

@Composable
private fun TopBarIconPill(icon: ImageVector, desc: String, onClick: () -> Unit) {
    Box(
        modifier = Modifier
            .size(26.dp)
            .clip(CircleShape)
            .background(Color(0x1FFFFFFF))
            .clickable(onClick = onClick),
        contentAlignment = Alignment.Center
    ) {
        Icon(icon, contentDescription = desc, tint = Color.White, modifier = Modifier.size(14.dp))
    }
}

@Composable
private fun GridPagerIndicatorPill(
    visible: Boolean,
    currentPage: Int,
    totalPages: Int,
    onSelectPage: (Int) -> Unit,
    modifier: Modifier = Modifier
) {
    if (totalPages <= 1) return
    val clamped = currentPage.coerceIn(0, totalPages - 1)
    val jump = tr(S.meeting_page_jump)
    val previous = tr(S.meeting_page_prev)
    val next = tr(S.meeting_page_next)
    var showJump by remember { mutableStateOf(false) }
    if (showJump) {
        var input by remember { mutableStateOf("") }
        val target = input.toIntOrNull()?.takeIf { it in 1..totalPages }
        androidx.compose.material3.AlertDialog(
            onDismissRequest = { showJump = false },
            title = { Text(jump) },
            text = {
                OutlinedTextField(
                    value = input,
                    onValueChange = { if (it.all(Char::isDigit)) input = it },
                    label = { Text("$jump (1–$totalPages)") },
                    singleLine = true,
                    isError = input.isNotEmpty() && target == null,
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number)
                )
            },
            confirmButton = {
                TextButton(enabled = target != null, onClick = {
                    showJump = false
                    if (target != null) onSelectPage(target - 1)
                }) { Text(jump) }
            },
            dismissButton = { TextButton(onClick = { showJump = false }) { Text(tr(S.meeting_cancel)) } }
        )
    }
    if (!visible) return
    val button = androidx.compose.ui.semantics.Role.Button
    Row(
        modifier = modifier
            .clip(RoundedCornerShape(999.dp))
            .background(Color(0xB30F172A))
            .border(1.dp, Color(0x33FFFFFF), RoundedCornerShape(999.dp))
            .padding(horizontal = 8.dp, vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        Box(
            modifier = Modifier
                .size(32.dp)
                .clip(CircleShape)
                .background(Color(0x26FFFFFF))
                .clickable(role = button, onClickLabel = previous, enabled = clamped > 0) { onSelectPage(clamped - 1) },
            contentAlignment = Alignment.Center
        ) {
            Text(
                text = "<",
                color = if (clamped > 0) Color.White else Color(0x66FFFFFF),
                fontSize = 11.sp,
                fontWeight = FontWeight.Bold
            )
        }
        Text(
            text = "${clamped + 1} / $totalPages",
            modifier = Modifier.clickable(role = button, onClickLabel = jump) { showJump = true }
                .padding(vertical = 6.dp),
            color = Color.White,
            fontSize = 11.sp,
            fontWeight = FontWeight.SemiBold
        )
        Box(
            modifier = Modifier
                .size(32.dp)
                .clip(CircleShape)
                .background(Color(0x26FFFFFF))
                .clickable(role = button, onClickLabel = next, enabled = clamped + 1 < totalPages) { onSelectPage(clamped + 1) },
            contentAlignment = Alignment.Center
        ) {
            Text(
                text = ">",
                color = if (clamped + 1 < totalPages) Color.White else Color(0x66FFFFFF),
                fontSize = 11.sp,
                fontWeight = FontWeight.Bold
            )
        }
    }
}

@Composable
private fun MeetingParticipantLayoutStage(
    layoutMode: MeetingLayoutMode,
    primaryParticipant: ParticipantUi?,
    secondaryParticipants: List<ParticipantUi>,
    gridItems: List<ParticipantUi>,
    sidebarLimit: Int,
    isLandscape: Boolean,
    shouldAttachCam: (ParticipantUi) -> Boolean,
    localCameraGeometry: CameraPreviewGeometry,
    mirrorLocalFrontCamera: Boolean,
    onTileDoubleTap: (ParticipantUi) -> Unit,
    onAttachSurface: (trackKey: String, surface: Surface, width: Int, height: Int) -> Unit,
    onResizeSurface: (trackKey: String, width: Int, height: Int) -> Unit,
    onDetachSurface: (trackKey: String, surface: Surface?, onDetached: () -> Unit) -> Unit
) {
    when (layoutMode) {
        MeetingLayoutMode.ImmersivePip -> {
            if (primaryParticipant != null) {
                VideoTileCard(
                    participant = primaryParticipant,
                    trackKeyOverride = primaryParticipant.cameraTrackKey,
                    attachSurface = shouldAttachCam(primaryParticipant),
                    localCameraGeometry = localCameraGeometry,
                    mirrorLocalCamera = mirrorLocalFrontCamera,
                    onAttachSurface = onAttachSurface,
                    onResizeSurface = onResizeSurface,
                    onDetachSurface = onDetachSurface,
                    modifier = Modifier.fillMaxSize()
                )
            }
        }

        MeetingLayoutMode.SpeakerFocus -> {
            val strip = secondaryParticipants.take(sidebarLimit.coerceAtLeast(1))
            if (isLandscape) {
                Row(modifier = Modifier.fillMaxSize(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    if (primaryParticipant != null) {
                        VideoTileCard(
                            participant = primaryParticipant,
                            trackKeyOverride = primaryParticipant.cameraTrackKey,
                            attachSurface = shouldAttachCam(primaryParticipant),
                            localCameraGeometry = localCameraGeometry,
                            mirrorLocalCamera = mirrorLocalFrontCamera,
                            onAttachSurface = onAttachSurface,
                            onResizeSurface = onResizeSurface,
                            onDetachSurface = onDetachSurface,
                            modifier = Modifier.weight(1f).fillMaxHeight()
                        )
                    }
                    if (strip.isNotEmpty()) {
                        Column(
                            modifier = Modifier.width(156.dp).fillMaxHeight(),
                            verticalArrangement = Arrangement.spacedBy(7.dp)
                        ) {
                            strip.forEach { member ->
                                VideoTileCard(
                                    participant = member,
                                    trackKeyOverride = member.cameraTrackKey,
                                    attachSurface = shouldAttachCam(member),
                                    compact = true,
                                    localCameraGeometry = localCameraGeometry,
                                    mirrorLocalCamera = mirrorLocalFrontCamera,
                                    onDoubleTap = { onTileDoubleTap(member) },
                                    onAttachSurface = onAttachSurface,
                                    onResizeSurface = onResizeSurface,
                                    onDetachSurface = onDetachSurface,
                                    modifier = Modifier.weight(1f).fillMaxWidth()
                                )
                            }
                        }
                    }
                }
            } else {
                Column(modifier = Modifier.fillMaxSize(), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    if (primaryParticipant != null) {
                        VideoTileCard(
                            participant = primaryParticipant,
                            trackKeyOverride = primaryParticipant.cameraTrackKey,
                            attachSurface = shouldAttachCam(primaryParticipant),
                            localCameraGeometry = localCameraGeometry,
                            mirrorLocalCamera = mirrorLocalFrontCamera,
                            onAttachSurface = onAttachSurface,
                            onResizeSurface = onResizeSurface,
                            onDetachSurface = onDetachSurface,
                            modifier = Modifier.weight(1f).fillMaxWidth()
                        )
                    }
                    if (strip.isNotEmpty()) {
                        Row(
                            modifier = Modifier.height(114.dp).fillMaxWidth(),
                            horizontalArrangement = Arrangement.spacedBy(7.dp)
                        ) {
                            strip.forEach { member ->
                                VideoTileCard(
                                    participant = member,
                                    trackKeyOverride = member.cameraTrackKey,
                                    attachSurface = shouldAttachCam(member),
                                    compact = true,
                                    localCameraGeometry = localCameraGeometry,
                                    mirrorLocalCamera = mirrorLocalFrontCamera,
                                    onDoubleTap = { onTileDoubleTap(member) },
                                    onAttachSurface = onAttachSurface,
                                    onResizeSurface = onResizeSurface,
                                    onDetachSurface = onDetachSurface,
                                    modifier = Modifier.weight(1f).fillMaxHeight()
                                )
                            }
                        }
                    }
                }
            }
        }

        MeetingLayoutMode.Grid2x2 -> {
            val items = gridItems
            val columns = when {
                items.size <= 1 -> 1
                items.size == 2 -> if (isLandscape) 2 else 1
                items.size <= 4 -> 2
                else -> 3
            }
            val rows = items.chunked(columns)
            Column(modifier = Modifier.fillMaxSize(), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                rows.forEach { rowItems ->
                    Row(
                        modifier = Modifier.weight(1f).fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        rowItems.forEach { member ->
                            VideoTileCard(
                                participant = member,
                                trackKeyOverride = member.cameraTrackKey,
                                attachSurface = shouldAttachCam(member),
                                localCameraGeometry = localCameraGeometry,
                                mirrorLocalCamera = mirrorLocalFrontCamera,
                                onDoubleTap = { onTileDoubleTap(member) },
                                onAttachSurface = onAttachSurface,
                                onResizeSurface = onResizeSurface,
                                onDetachSurface = onDetachSurface,
                                modifier = Modifier.weight(1f).fillMaxHeight()
                            )
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun VideoTileCard(
    participant: ParticipantUi,
    modifier: Modifier = Modifier,
    trackKeyOverride: String? = null,
    compact: Boolean = false,
    showParticipantBadge: Boolean = true,
    attachSurface: Boolean = false,
    isZOrderMediaOverlay: Boolean = false,
    localCameraGeometry: CameraPreviewGeometry? = null,
    mirrorLocalCamera: Boolean = false,
    onDoubleTap: (() -> Unit)? = null,
    onAttachSurface: (trackKey: String, surface: Surface, width: Int, height: Int) -> Unit = { _, _, _, _ -> },
    onResizeSurface: (trackKey: String, width: Int, height: Int) -> Unit = { _, _, _ -> },
    onDetachSurface: (trackKey: String, surface: Surface?, onDetached: () -> Unit) -> Unit = { _, _, done -> done() }
) {
    val shape = RoundedCornerShape(18.dp)
    val accentCol = Color(participant.accentHex)
    val effectiveTrackKey = trackKeyOverride ?: participant.cameraTrackKey ?: participant.videoTrackKey
    val reduceMotion = rememberReduceMotionEnabled()
    val borderCol by animateColorAsState(
        targetValue = if (participant.speaking) Color(0xFF2DD4BF) else Color(0x1AFFFFFF),
        animationSpec = if (reduceMotion) snap() else tween(150),
        label = "speakerBorder"
    )
    var firstFrameArrived by remember(effectiveTrackKey, attachSurface) { mutableStateOf(false) }
    val avatarCoverAlpha by animateFloatAsState(
        targetValue = if (attachSurface && firstFrameArrived) 0f else 1f,
        animationSpec = if (reduceMotion) snap() else tween(150),
        label = "avatarCoverAlpha"
    )
    Box(
        modifier = modifier
            .clip(shape)
            .background(
                Brush.linearGradient(
                    if (attachSurface) listOf(accentCol.copy(alpha = 0.35f), Color(0xFF101722))
                    else listOf(Color(0xFF1B222E), Color(0xFF11161F))
                )
            )
            .border(
                width = if (participant.speaking) 2.dp else 1.dp,
                color = borderCol,
                shape = shape
            )
    ) {
        if (attachSurface) {
            NativeVideoSurfaceView(
                trackKey = effectiveTrackKey,
                isZOrderMediaOverlay = isZOrderMediaOverlay,
                cameraPreviewGeometry = if (participant.isLocal) localCameraGeometry else null,
                mirrorHorizontal = participant.isLocal && mirrorLocalCamera,
                onSurfaceAvailable = onAttachSurface,
                onSurfaceResized = onResizeSurface,
                onSurfaceDestroyed = onDetachSurface,
                onFirstFrameRendered = { firstFrameArrived = true },
                modifier = Modifier.fillMaxSize()
            )
        }
        if (!attachSurface || avatarCoverAlpha > 0.01f) {
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .graphicsLayer { alpha = avatarCoverAlpha },
                contentAlignment = Alignment.Center
            ) {
                AvatarCircle(
                    initials = participant.shortName,
                    backgroundColor = accentCol,
                    size = if (compact) 42.dp else 66.dp
                )
            }
        }

        if (onDoubleTap != null) {
            val latestDoubleTap by rememberUpdatedState(onDoubleTap)
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .pointerInput(participant.identity) {
                        detectTapGestures(onDoubleTap = { latestDoubleTap() })
                    }
            )
        }

        if (participant.handRaised) {
            Box(Modifier.align(Alignment.TopEnd).padding(8.dp)) {
                StatusBadgePill(tr(S.meeting_hand_raised_badge), BadgeTone.Warning)
            }
        }

        if (showParticipantBadge) {
            Row(
                modifier = Modifier
                    .align(Alignment.BottomStart)
                    .padding(8.dp)
                    .clip(RoundedCornerShape(8.dp))
                    .background(Color(0x94000000))
                    .padding(horizontal = 8.dp, vertical = 3.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(5.dp)
            ) {
                Icon(
                    if (participant.audioMuted) Icons.Rounded.MicOff else Icons.Rounded.Mic,
                    contentDescription = null,
                    tint = if (participant.speaking) Color(0xFF2DD4BF) else if (participant.audioMuted) Color(0xFFFF6B78) else Color.White,
                    modifier = Modifier.size(12.dp)
                )
                Text(participant.displayName, color = Color.White, fontSize = 11.sp, fontWeight = FontWeight.SemiBold, maxLines = 1)
            }
        }
    }
}

@Composable
private fun DockActionItem(
    label: String,
    icon: ImageVector,
    active: Boolean = false,
    danger: Boolean = false,
    badgeCount: Int = 0,
    testTag: String? = null,
    isSelected: Boolean = false,
    onClick: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val circleBg = when {
        danger -> Color(0xFFDC2626)
        active -> p.accent
        else -> Color(0x1FFFFFFF)
    }
    val circleFg = when {
        danger -> Color.White
        active -> p.onAccent
        else -> Color.White
    }
    Column(
        modifier = Modifier
            .clip(RoundedCornerShape(12.dp))
            .then(if (!testTag.isNullOrBlank()) Modifier.testTag(testTag) else Modifier)
            .semantics { selected = isSelected }
            .clickable(onClick = onClick)
            .padding(horizontal = 6.dp, vertical = 2.dp),
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        Box {
            Box(
                modifier = Modifier
                    .size(36.dp)
                    .clip(CircleShape)
                    .background(circleBg),
                contentAlignment = Alignment.Center
            ) {
                Icon(icon, contentDescription = label, tint = circleFg, modifier = Modifier.size(18.dp))
            }
            if (badgeCount > 0) {
                Box(
                    modifier = Modifier
                        .align(Alignment.TopEnd)
                        .clip(CircleShape)
                        .background(Color(0xFFEF4444))
                        .padding(horizontal = 4.dp, vertical = 1.dp)
                ) {
                    Text("$badgeCount", color = Color.White, fontSize = 9.sp, fontWeight = FontWeight.Bold)
                }
            }
        }
        Spacer(Modifier.height(2.dp))
        Text(label, color = Color(0xFFE2E8F0), fontSize = 10.sp, fontWeight = FontWeight.SemiBold)
    }
}

@Composable
private fun MeetingParticipantRowDelegate(
    member: ParticipantUi,
    isSpotlighted: Boolean,
    canModerate: Boolean,
    onMute: () -> Unit,
    onToggleSpotlight: () -> Unit,
    onRequestRemove: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween
    ) {
        Row(
            modifier = Modifier.weight(1f),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            AvatarCircle(member.shortName, Color(member.accentHex), size = 34.dp)
            Column(modifier = Modifier.weight(1f)) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    Text(
                        text = member.displayName,
                        color = p.text,
                        fontWeight = FontWeight.Bold,
                        fontSize = 13.sp,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                    if (isSpotlighted) {
                        StatusBadgePill(tr(S.meeting_mod_spotlight_badge), BadgeTone.Accent)
                    }
                }
                Text(
                    text = "${member.roleLabel} · ${member.deviceType}",
                    color = p.textSub,
                    fontSize = 11.5.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
            }
        }
        Row(horizontalArrangement = Arrangement.spacedBy(2.dp), verticalAlignment = Alignment.CenterVertically) {
            if (member.handRaised) StatusBadgePill(tr(S.meeting_hand_raised_badge), BadgeTone.Warning)
            if (canModerate) {
                IconButton(onClick = onMute, modifier = Modifier.size(30.dp)) {
                    Icon(
                        Icons.Rounded.MicOff,
                        contentDescription = tr(S.meeting_mod_mute_member_cd),
                        tint = if (member.audioMuted) p.textMuted else p.warning,
                        modifier = Modifier.size(17.dp)
                    )
                }
                IconButton(onClick = onToggleSpotlight, modifier = Modifier.size(30.dp)) {
                    Icon(
                        Icons.Rounded.PushPin,
                        contentDescription = tr(if (isSpotlighted) S.meeting_mod_unspotlight_cd else S.meeting_mod_spotlight_cd),
                        tint = if (isSpotlighted) p.accent else p.textSub,
                        modifier = Modifier.size(17.dp)
                    )
                }
                IconButton(onClick = onRequestRemove, modifier = Modifier.size(30.dp)) {
                    Icon(
                        Icons.Rounded.PersonRemove,
                        contentDescription = tr(S.meeting_mod_remove_member_cd),
                        tint = p.danger,
                        modifier = Modifier.size(17.dp)
                    )
                }
            } else {
                Icon(
                    if (member.audioMuted) Icons.Rounded.MicOff else Icons.Rounded.Mic,
                    contentDescription = null,
                    tint = if (member.audioMuted) p.danger else p.success,
                    modifier = Modifier.size(16.dp)
                )
                Spacer(Modifier.width(4.dp))
                Icon(
                    if (member.videoEnabled) Icons.Rounded.Videocam else Icons.Rounded.VideocamOff,
                    contentDescription = null,
                    tint = if (member.videoEnabled) p.accent else p.textMuted,
                    modifier = Modifier.size(16.dp)
                )
            }
        }
    }
}

@Composable
private fun MeetingChatMessageRowDelegate(
    msg: ChatMessageUi,
    onRecall: () -> Unit,
    onCancelAttachment: () -> Unit,
    onOpenAttachment: () -> Unit,
    onSaveAttachment: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    Column(
        modifier = Modifier.fillMaxWidth(),
        horizontalAlignment = if (msg.isMine) Alignment.End else Alignment.Start
    ) {
        Row(
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            Text("${msg.senderName} · ${msg.timeLabel}", color = p.textMuted, fontSize = 11.sp)
            if (msg.isPrivate) {
                val badgeLabel = if (msg.isMine && msg.recipientName.isNotBlank()) {
                    tr(S.meeting_chat_private_to_badge, msg.recipientName)
                } else {
                    tr(S.meeting_chat_private_badge)
                }
                StatusBadgePill(badgeLabel, BadgeTone.Warning)
            }
            if (msg.isMine) {
                Row(
                    modifier = Modifier
                        .clip(RoundedCornerShape(8.dp))
                        .clickable(onClick = onRecall)
                        .padding(horizontal = 4.dp, vertical = 1.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(2.dp)
                ) {
                    Icon(Icons.Rounded.Undo, contentDescription = tr(S.meeting_chat_recall_btn), tint = p.textSub, modifier = Modifier.size(12.dp))
                    Text(tr(S.meeting_chat_recall_btn), color = p.textSub, fontSize = 10.5.sp)
                }
            }
        }
        Spacer(Modifier.height(2.dp))
        if (msg.kind == ChatMessageKind.Text) {
            Box(
                modifier = Modifier
                    .clip(RoundedCornerShape(12.dp))
                    .background(if (msg.isMine) p.accent else p.surfaceAlt)
                    .padding(horizontal = 11.dp, vertical = 8.dp)
            ) {
                Text(msg.content, color = if (msg.isMine) p.onAccent else p.text, fontSize = 12.5.sp)
            }
        } else {
            ChatAttachmentCard(
                msg = msg,
                onCancel = onCancelAttachment,
                onOpen = onOpenAttachment,
                onSave = onSaveAttachment
            )
        }
    }
}

@Composable
private fun ChatAttachmentCard(
    msg: ChatMessageUi,
    onCancel: () -> Unit,
    onOpen: () -> Unit,
    onSave: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val inProgress = msg.transferStatus == ChatTransferStatus.Sending ||
        msg.transferStatus == ChatTransferStatus.Receiving
    val isCompleted = msg.transferStatus == ChatTransferStatus.Completed
    val isFailed = msg.transferStatus == ChatTransferStatus.Failed ||
        msg.transferStatus == ChatTransferStatus.Cancelled
    val previewBitmap by produceState<ImageBitmap?>(
        initialValue = null,
        msg.localFilePath,
        msg.kind,
        msg.transferStatus
    ) {
        value = if (msg.kind == ChatMessageKind.Image &&
            isCompleted &&
            msg.localFilePath.isNotBlank()
        ) {
            withContext(Dispatchers.IO) {
                decodeScaledImageBitmap(msg.localFilePath, maxDimPx = 320)
            }
        } else {
            null
        }
    }

    Column(
        modifier = Modifier
            .fillMaxWidth(0.86f)
            .clip(RoundedCornerShape(12.dp))
            .background(if (msg.isMine) p.accentSoft else p.surfaceAlt)
            .border(1.dp, p.border, RoundedCornerShape(12.dp))
            .padding(10.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Icon(
                if (msg.kind == ChatMessageKind.Image) Icons.Rounded.Image else Icons.Rounded.Description,
                contentDescription = null,
                tint = p.accent,
                modifier = Modifier.size(20.dp)
            )
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = msg.fileName.ifBlank { msg.content },
                    color = p.text,
                    fontSize = 12.5.sp,
                    fontWeight = FontWeight.SemiBold,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
                val metaParts = buildList {
                    if (msg.fileSizeBytes > 0L) add(formatAttachmentSize(msg.fileSizeBytes))
                    if (msg.fileHashHex.length >= 10) add("SHA-256:${msg.fileHashHex.take(10)}")
                }
                if (metaParts.isNotEmpty()) {
                    Text(
                        text = metaParts.joinToString(" · "),
                        color = p.textMuted,
                        fontSize = 10.5.sp,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
            }
        }

        previewBitmap?.let { bmp ->
            Image(
                bitmap = bmp,
                contentDescription = msg.fileName,
                contentScale = ContentScale.Crop,
                modifier = Modifier
                    .fillMaxWidth()
                    .heightIn(min = 64.dp, max = 120.dp)
                    .clip(RoundedCornerShape(8.dp))
                    .clickable(onClick = onOpen)
            )
        }

        if (inProgress) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                LinearProgressIndicator(
                    progress = { msg.progress.coerceIn(0, 100) / 100f },
                    modifier = Modifier
                        .weight(1f)
                        .height(6.dp)
                        .clip(RoundedCornerShape(999.dp)),
                    color = p.accent,
                    trackColor = p.surface
                )
                Text("${msg.progress.coerceIn(0, 100)}%", color = p.textSub, fontSize = 11.sp)
                TextButton(
                    onClick = onCancel,
                    contentPadding = PaddingValues(horizontal = 6.dp, vertical = 0.dp)
                ) {
                    Text(tr(S.meeting_cancel), fontSize = 11.sp, color = p.danger)
                }
            }
        } else if (isFailed) {
            Text(
                text = msg.failureReason.ifBlank { tr(S.meeting_chat_transfer_stopped) },
                color = p.danger,
                fontSize = 11.sp
            )
        } else if (isCompleted && msg.localFilePath.isNotBlank()) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                TextButton(
                    onClick = onOpen,
                    contentPadding = PaddingValues(horizontal = 8.dp, vertical = 2.dp)
                ) {
                    Text(tr(S.meeting_open), fontSize = 11.5.sp, color = p.accent)
                }
                TextButton(
                    onClick = onSave,
                    contentPadding = PaddingValues(horizontal = 8.dp, vertical = 2.dp)
                ) {
                    Text(tr(S.meeting_save), fontSize = 11.5.sp, color = p.accent)
                }
            }
        }
    }
}

private data class ResolvedCaptionLines(
    val primaryText: String,
    val translatedLine: String? = null,
)

@Composable
private fun resolveCaptionLines(
    entry: MeetingCaptionEntry,
    displayMode: AiCaptionDisplayMode,
    allowTranslation: Boolean = true,
): ResolvedCaptionLines {
    val suffix = if (entry.isFinal) "" else "…"
    val original = "${entry.text}$suffix"
    val hasTranslated = entry.translatedText.isNotBlank()
    return when (displayMode) {
        AiCaptionDisplayMode.Bilingual -> ResolvedCaptionLines(
            primaryText = tr(S.meeting_caption_line, entry.speakerName, original),
            translatedLine = if (allowTranslation && hasTranslated) {
                tr(S.meeting_caption_translated, entry.translatedText)
            } else {
                null
            },
        )
        AiCaptionDisplayMode.TranslatedOnly -> ResolvedCaptionLines(
            primaryText = tr(
                S.meeting_caption_line,
                entry.speakerName,
                if (hasTranslated) entry.translatedText else original,
            ),
            translatedLine = null,
        )
        AiCaptionDisplayMode.OriginalOnly -> ResolvedCaptionLines(
            primaryText = tr(S.meeting_caption_line, entry.speakerName, original),
            translatedLine = null,
        )
    }
}

private fun isLoopbackTranslationEndpoint(rawEndpoint: String): Boolean {
    val trimmed = rawEndpoint.trim()
    if (trimmed.isEmpty() || '\\' in trimmed) return false
    val uri = runCatching { URI(trimmed) }.getOrNull() ?: return false
    val scheme = uri.scheme?.lowercase().orEmpty()
    if (scheme != "http" && scheme != "https") return false
    if (!uri.rawUserInfo.isNullOrEmpty() || uri.rawQuery != null || uri.rawFragment != null) return false
    val host = uri.host?.lowercase().orEmpty().removeSurrounding("[", "]")
    return host == "localhost" || host == "127.0.0.1" || host == "::1"
}

private fun decodeScaledImageBitmap(path: String, maxDimPx: Int): ImageBitmap? {
    return runCatching {
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeFile(path, bounds)
        val w = bounds.outWidth
        val h = bounds.outHeight
        if (w <= 0 || h <= 0) return null
        var sample = 1
        while ((w / sample) > maxDimPx || (h / sample) > maxDimPx) {
            sample *= 2
        }
        val opts = BitmapFactory.Options().apply { inSampleSize = sample }
        BitmapFactory.decodeFile(path, opts)?.asImageBitmap()
    }.getOrNull()
}

private fun formatAttachmentSize(bytes: Long): String {
    if (bytes < 1024L) return "${bytes}B"
    val kb = bytes / 1024.0
    if (kb < 1024.0) return String.format(Locale.getDefault(), "%.1fKB", kb)
    val mb = kb / 1024.0
    return String.format(Locale.getDefault(), "%.2fMB", mb)
}
