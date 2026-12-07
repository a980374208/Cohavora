// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.share

import android.Manifest
import android.app.Activity
import android.content.Intent
import android.view.Surface
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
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
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ScreenShare
import androidx.compose.material.icons.rounded.Brush
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.ChevronLeft
import androidx.compose.material.icons.rounded.ChevronRight
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.Edit
import androidx.compose.material.icons.rounded.Lock
import androidx.compose.material.icons.rounded.Mic
import androidx.compose.material.icons.rounded.MicOff
import androidx.compose.material.icons.rounded.OpenWith
import androidx.compose.material.icons.rounded.PictureInPicture
import androidx.compose.material.icons.rounded.TouchApp
import androidx.compose.material.icons.rounded.Warning
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.AvatarCircle
import com.cohavora.core.designsystem.CohavoraCard
import com.cohavora.core.designsystem.CohavoraPrimaryButton
import com.cohavora.core.designsystem.CohavoraSwitchRow
import com.cohavora.core.designsystem.CohavoraTestTags
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.DraggableFloatingContainer
import com.cohavora.core.designsystem.ShareInteractionMode
import com.cohavora.core.designsystem.ZoomableShareViewportContainer
import com.cohavora.core.designsystem.tr
import com.cohavora.core.media.MediaOperationCapabilities
import com.cohavora.core.media.MediaOperationCapability
import com.cohavora.core.media.NativeVideoSurfaceView
import com.cohavora.core.media.ScreenShareSourceKind
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.FloatingDockState
import com.cohavora.core.model.MeetingLiveTickerUi
import com.cohavora.core.model.MeetingQosMetrics
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.core.model.NetworkQualityTier
import com.cohavora.core.model.RemoteControlPhase
import com.cohavora.core.model.ScreenShareSessionState
import com.cohavora.core.model.ShareQualityMode
import com.cohavora.core.model.ShareViewportTransform
import com.cohavora.core.model.StageSafeInsets
import kotlin.math.roundToInt
import kotlinx.coroutines.flow.StateFlow

@Composable
fun ShareScreen(
    roomState: MeetingRoomUiState = MeetingRoomUiState(),
    liveTickerFlow: StateFlow<MeetingLiveTickerUi>? = null,
    shareState: ScreenShareSessionState = ScreenShareSessionState(),
    overlayRunning: Boolean = false,
    initialPrivacyShield: Boolean = false,
    initialDndProtection: Boolean = false,
    dndPermissionGranted: Boolean = false,
    initialStatusBarMask: Boolean = false,
    initialQualityMode: ShareQualityMode = shareState.qualityMode,
    initialSystemAudio: Boolean = false,
    onToggleMic: (Boolean) -> Unit = {},
    onProjectionDialogPendingChanged: (Boolean) -> Unit = {},
    onStartScreenShare: (resultCode: Int, data: Intent, shareSystemAudio: Boolean, qualityMode: ShareQualityMode) -> Unit = { _, _, _, _ -> },
    onTogglePauseShare: () -> Unit = {},
    onToggleShareAudio: (Boolean) -> Unit = {},
    onStopScreenShare: () -> Unit = {},
    onUpdateShareQuality: (ShareQualityMode) -> Unit = {},
    onPrivacyShieldChanged: (Boolean) -> Unit = {},
    onDndProtectionChanged: (Boolean) -> Unit = {},
    onRequestDndPermission: () -> Unit = {},
    onStatusBarMaskChanged: (Boolean) -> Unit = {},
    onQualityModeChanged: (ShareQualityMode) -> Unit = {},
    onToggleCrossAppOverlay: () -> Unit = {},
    onAttachSurface: (trackKey: String, surface: Surface, width: Int, height: Int) -> Unit = { _, _, _, _ -> },
    onResizeSurface: (trackKey: String, width: Int, height: Int) -> Unit = { _, _, _ -> },
    onDetachSurface: (trackKey: String, surface: Surface?, onDetached: () -> Unit) -> Unit = { _, _, done -> done() },
    onRequestRemoteControl: () -> Unit = {},
    onStopRemoteControl: () -> Unit = {},
    onRemoteControlTap: (nx: Float, ny: Float) -> Unit = { _, _ -> },
    onRemoteControlRightClick: (nx: Float, ny: Float) -> Unit = { _, _ -> },
    onRemoteControlScroll: (nx: Float, ny: Float, delta: Int) -> Unit = { _, _, _ -> },
    onBackToMeeting: () -> Unit,
    onOpenAnnotation: () -> Unit,
    onOpenWhiteboard: () -> Unit,
    canParticipantsShareScreen: Boolean = true,
    isMeetingHost: Boolean = true,
    autoLaunchProjectionNonce: Long = 0L,
    onConsumeAutoLaunchProjection: () -> Unit = {},
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current

    var viewingOthers by rememberSaveable { mutableStateOf(roomState.activeScreenShareTrackKey != null && !shareState.active) }
    var userManuallySelectedViewTab by rememberSaveable { mutableStateOf(false) }
    var viewportTransform by remember { mutableStateOf(ShareViewportTransform()) }
    var viewportResetNonce by remember { mutableIntStateOf(0) }
    var stageSize by remember { mutableStateOf(IntSize.Zero) }
    var pipExpanded by rememberSaveable { mutableStateOf(true) }
    var pipCollapsed by rememberSaveable { mutableStateOf(false) }
    var pipDockRight by rememberSaveable { mutableStateOf(true) }
    var pipYRatio by remember { mutableFloatStateOf(0.06f) }

    var selectedSource by rememberSaveable { mutableStateOf(ScreenShareSourceKind.FullScreen) }
    var shareSystemAudio by rememberSaveable { mutableStateOf(initialSystemAudio) }
    var pendingShareAudio by rememberSaveable { mutableStateOf(false) }
    var privacyShield by rememberSaveable { mutableStateOf(initialPrivacyShield) }
    var dndProtection by rememberSaveable { mutableStateOf(initialDndProtection) }
    var statusBarMask by rememberSaveable { mutableStateOf(initialStatusBarMask) }
    var qualityMode by rememberSaveable { mutableStateOf(initialQualityMode) }
    var statusBanner by rememberSaveable { mutableStateOf<String?>(null) }

    LaunchedEffect(initialPrivacyShield) {
        privacyShield = initialPrivacyShield
    }
    LaunchedEffect(initialDndProtection) {
        dndProtection = initialDndProtection
    }
    LaunchedEffect(initialStatusBarMask) {
        statusBarMask = initialStatusBarMask
    }
    LaunchedEffect(initialQualityMode) {
        qualityMode = initialQualityMode
    }
    LaunchedEffect(initialSystemAudio) {
        shareSystemAudio = initialSystemAudio
    }
    DisposableEffect(Unit) {
        onDispose { onProjectionDialogPendingChanged(false) }
    }

    val projectionLauncher = rememberLauncherForActivityResult(
        contract = ActivityResultContracts.StartActivityForResult()
    ) { res ->
        onProjectionDialogPendingChanged(false)
        val data = res.data
        if (res.resultCode == Activity.RESULT_OK && data != null) {
            onStartScreenShare(res.resultCode, data, pendingShareAudio, qualityMode)
            userManuallySelectedViewTab = false
            viewingOthers = false
            statusBanner = null
        } else {
            statusBanner = AppStrings.get(S.share_err_projection_cancelled)
        }
    }

    fun launchProjectionPicker(withAudio: Boolean) {
        val manager = MediaOperationCapabilities.projectionManager(context)
        if (manager == null) {
            onProjectionDialogPendingChanged(false)
            statusBanner = AppStrings.get(S.share_err_projection_unsupported)
            return
        }
        pendingShareAudio = withAudio
        onProjectionDialogPendingChanged(true)
        runCatching {
            projectionLauncher.launch(MediaOperationCapabilities.createProjectionConsentIntent(manager))
        }.onFailure {
            onProjectionDialogPendingChanged(false)
            statusBanner = AppStrings.get(S.share_err_projection_launch_failed)
        }
    }

    val startShareAudioPermission = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        if (!granted) statusBanner = AppStrings.get(S.share_warn_no_audio_perm_video_only)
        launchProjectionPicker(granted)
    }
    val toggleShareAudioPermission = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        if (granted) {
            if (shareState.active) onToggleShareAudio(true)
        } else {
            statusBanner = AppStrings.get(S.share_err_no_audio_perm_system_audio)
        }
    }

    val micPermLauncher = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        if (granted) onToggleMic(true)
        else statusBanner = AppStrings.get(S.share_err_no_mic_perm)
    }

    val micMuted = !roomState.micEnabled
    val remoteShareKey = roomState.activeScreenShareTrackKey
    val remoteSharer = roomState.participants.firstOrNull { it.screenShareActive }
    val rc = roomState.remoteControl
    val rcInteractive = rc.canSendInput && remoteShareKey != null
    val roomReady = roomState.hasActiveMeeting && roomState.operationalReady
    val sharePermitted = isMeetingHost || canParticipantsShareScreen

    fun triggerStartScreenShare() {
        if (!roomReady) {
            statusBanner = AppStrings.get(S.share_err_not_in_meeting)
            return
        }
        if (!sharePermitted) {
            statusBanner = AppStrings.get(S.share_err_host_disabled_share)
            return
        }
        statusBanner = null
        if (!shareSystemAudio) {
            launchProjectionPicker(false)
        } else {
            when (MediaOperationCapabilities.systemAudioCapture(context)) {
                MediaOperationCapability.Available -> launchProjectionPicker(true)
                MediaOperationCapability.NeedsMicrophonePermission -> {
                    onProjectionDialogPendingChanged(true)
                    startShareAudioPermission.launch(Manifest.permission.RECORD_AUDIO)
                }
                else -> launchProjectionPicker(false)
            }
        }
    }

    LaunchedEffect(remoteShareKey, shareState.active) {
        when {
            shareState.active -> {
                userManuallySelectedViewTab = false
                viewingOthers = false
            }
            remoteShareKey != null -> {
                viewingOthers = true
            }
            viewingOthers && !userManuallySelectedViewTab -> {
                viewingOthers = false
            }
        }
    }

    LaunchedEffect(autoLaunchProjectionNonce, roomReady, sharePermitted, shareState.active, shareState.starting) {
        if (autoLaunchProjectionNonce != 0L && roomReady) {
            onConsumeAutoLaunchProjection()
            userManuallySelectedViewTab = false
            viewingOthers = false
            if (!shareState.active && !shareState.starting && sharePermitted) {
                triggerStartScreenShare()
            } else if (!sharePermitted) {
                statusBanner = AppStrings.get(S.share_err_host_disabled_share)
            }
        }
    }

    LaunchedEffect(rc.isActive) {
        if (rc.isActive) {
            viewportResetNonce += 1
        }
    }

    Column(
        modifier = modifier
            .fillMaxSize()
            .background(if (viewingOthers) p.stageBg else p.bg)
            .statusBarsPadding()
            .navigationBarsPadding()
    ) {
        // Top dual-mode switcher bar
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .background(p.stageBg)
                .padding(horizontal = 14.dp, vertical = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Row(
                modifier = Modifier
                    .weight(1f)
                    .clip(RoundedCornerShape(999.dp))
                    .background(Color(0x1AFFFFFF))
                    .padding(3.dp),
                horizontalArrangement = Arrangement.spacedBy(3.dp)
            ) {
                listOf(
                    true to tr(S.share_tab_view_others),
                    false to tr(S.share_tab_local_console)
                ).forEach { (isView, label) ->
                    val active = viewingOthers == isView
                    Box(
                        modifier = Modifier
                            .weight(1f)
                            .clip(RoundedCornerShape(999.dp))
                            .background(if (active) p.accent else Color.Transparent)
                            .clickable {
                                userManuallySelectedViewTab = isView
                                viewingOthers = isView
                            }
                            .padding(vertical = 6.dp),
                        contentAlignment = Alignment.Center
                    ) {
                        Text(
                            label,
                            color = if (active) p.onAccent else Color(0xFFE2E8F0),
                            fontSize = 11.5.sp,
                            fontWeight = FontWeight.Bold
                        )
                    }
                }
            }
            Box(
                modifier = Modifier
                    .clip(RoundedCornerShape(999.dp))
                    .testTag(CohavoraTestTags.SHARE_CONSOLE_BACK_BTN)
                    .background(Color(0x24FFFFFF))
                    .clickable(onClick = onBackToMeeting)
                    .padding(horizontal = 12.dp, vertical = 6.dp)
            ) {
                Text(
                    tr(if (roomState.hasActiveMeeting) S.share_back_to_meeting_btn else S.share_back_btn),
                    color = Color.White,
                    fontSize = 11.5.sp,
                    fontWeight = FontWeight.Bold
                )
            }
        }

        if (viewingOthers) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(Color(0xDB0F172A))
                    .padding(horizontal = 14.dp, vertical = 7.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    Icon(Icons.Rounded.Lock, contentDescription = null, tint = Color(0xFF4ADE80), modifier = Modifier.size(13.dp))
                    val headerText = when {
                        remoteSharer != null -> tr(S.share_remote_sharer_named, remoteSharer.displayName)
                        remoteShareKey != null -> tr(S.share_remote_sharer_unnamed)
                        else -> tr(S.share_no_remote_share)
                    }
                    Text(headerText, color = Color.White, fontSize = 11.5.sp)
                }
                if (remoteShareKey != null) {
                    Box(
                        modifier = Modifier
                            .clip(RoundedCornerShape(999.dp))
                            .background(p.accentSoft)
                            .clickable {
                                if (rc.isActive) return@clickable
                                viewportResetNonce += 1
                            }
                            .padding(horizontal = 9.dp, vertical = 3.dp)
                    ) {
                        Text(
                            when {
                                rc.isActive -> tr(S.share_rc_inverse_mapping)
                                viewportTransform.scale > 1.05f -> tr(S.share_zoom_reset, (viewportTransform.scale * 100).roundToInt())
                                else -> tr(S.share_zoom_default)
                            },
                            color = p.accent,
                            fontSize = 11.sp,
                            fontWeight = FontWeight.Bold
                        )
                    }
                }
            }

            if (rc.isActive) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .background(if (rc.inputPaused) Color(0xCC78350F) else Color(0xCC064E3B))
                        .padding(horizontal = 14.dp, vertical = 6.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween
                ) {
                    val rcText = when (rc.phase) {
                        RemoteControlPhase.Requesting, RemoteControlPhase.AwaitingActivation ->
                            "${rc.phase.label} (${rc.peerDisplayName})"
                        RemoteControlPhase.Controlling -> if (rc.inputPaused) {
                            tr(S.share_rc_paused_waiting, rc.peerDisplayName)
                        } else {
                            tr(S.share_rc_controlling_hint, rc.peerDisplayName)
                        }
                        RemoteControlPhase.Idle -> ""
                    }
                    Text(
                        text = rcText,
                        color = Color.White,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.SemiBold,
                        modifier = Modifier.weight(1f)
                    )
                    Spacer(Modifier.width(8.dp))
                    Box(
                        modifier = Modifier
                            .clip(RoundedCornerShape(999.dp))
                            .background(Color(0xFFDC2626))
                            .clickable(onClick = onStopRemoteControl)
                            .padding(horizontal = 10.dp, vertical = 4.dp)
                    ) {
                        Text(tr(S.share_rc_stop_btn), color = Color.White, fontSize = 10.5.sp, fontWeight = FontWeight.Bold)
                    }
                }
            }

            Box(
                modifier = Modifier
                    .weight(1f)
                    .fillMaxWidth()
                    .background(Color(0xFF0D131A))
                    .onSizeChanged { stageSize = it }
            ) {
                if (remoteShareKey != null) {
                    val shareAspect = roomState.activeScreenShareSize?.takeIf { it.isValid }?.aspectRatio ?: (16f / 9f)
                    val mode = if (rcInteractive) ShareInteractionMode.RemoteControl else ShareInteractionMode.Viewing

                    ZoomableShareViewportContainer(
                        contentAspectRatio = shareAspect,
                        interactionMode = mode,
                        resetKey = Triple(remoteShareKey, rc.isActive, viewportResetNonce),
                        badgeTopPaddingDp = 12,
                        onRemoteTap = onRemoteControlTap,
                        onRemoteRightClick = onRemoteControlRightClick,
                        onRemoteScroll = onRemoteControlScroll,
                        onTransformStateChanged = { viewportTransform = it },
                        videoContent = {
                            NativeVideoSurfaceView(
                                trackKey = remoteShareKey,
                                onSurfaceAvailable = onAttachSurface,
                                onSurfaceResized = onResizeSurface,
                                onSurfaceDestroyed = onDetachSurface,
                                modifier = Modifier.fillMaxSize()
                            )
                        },
                        modifier = Modifier.fillMaxSize()
                    )
                } else {
                    Box(
                        modifier = Modifier
                            .fillMaxSize()
                            .padding(20.dp),
                        contentAlignment = Alignment.Center
                    ) {
                        Surface(
                            modifier = Modifier.fillMaxWidth(),
                            shape = RoundedCornerShape(18.dp),
                            color = Color(0xFF151E29),
                            border = BorderStroke(1.dp, Color(0x26FFFFFF)),
                            shadowElevation = 8.dp
                        ) {
                            Column(
                                modifier = Modifier.padding(horizontal = 20.dp, vertical = 22.dp),
                                horizontalAlignment = Alignment.CenterHorizontally,
                                verticalArrangement = Arrangement.spacedBy(10.dp)
                            ) {
                                Box(
                                    modifier = Modifier
                                        .size(48.dp)
                                        .clip(CircleShape)
                                        .background(p.accent.copy(alpha = 0.18f)),
                                    contentAlignment = Alignment.Center
                                ) {
                                    Icon(
                                        imageVector = Icons.AutoMirrored.Rounded.ScreenShare,
                                        contentDescription = null,
                                        tint = p.accent,
                                        modifier = Modifier.size(24.dp)
                                    )
                                }
                                Text(
                                    text = tr(S.share_no_remote_share),
                                    color = Color.White,
                                    fontWeight = FontWeight.Bold,
                                    fontSize = 15.sp,
                                    textAlign = TextAlign.Center
                                )
                                Text(
                                    text = tr(S.share_no_remote_share_sub),
                                    color = Color(0xFF94A3B8),
                                    fontSize = 12.sp,
                                    lineHeight = 17.sp,
                                    textAlign = TextAlign.Center
                                )
                                if (roomState.hasActiveMeeting) {
                                    Spacer(Modifier.height(2.dp))
                                    CohavoraPrimaryButton(
                                        text = tr(S.share_go_local_console_btn),
                                        icon = Icons.AutoMirrored.Rounded.ScreenShare,
                                        onClick = {
                                            userManuallySelectedViewTab = false
                                            viewingOthers = false
                                        },
                                        modifier = Modifier.fillMaxWidth()
                                    )
                                }
                            }
                        }
                    }
                }

                if (pipExpanded && remoteShareKey != null) {
                    val pipPerson = remoteSharer ?: roomState.participants.firstOrNull { !it.isLocal }
                    val dock = FloatingDockState(
                        collapsed = pipCollapsed,
                        dockRight = pipDockRight,
                        yRatio = pipYRatio
                    )
                    DraggableFloatingContainer(
                        dockState = dock,
                        stageSize = stageSize,
                        safeInsets = StageSafeInsets(),
                        marginDp = 12.dp,
                        allowEdgeCollapseByDrag = true,
                        onDockStateChanged = { next ->
                            pipCollapsed = next.collapsed
                            pipDockRight = next.dockRight
                            pipYRatio = next.yRatio
                        },
                        expandedContent = {
                            Surface(
                                modifier = Modifier.size(width = 88.dp, height = 114.dp),
                                shape = RoundedCornerShape(14.dp),
                                color = Color(0xFF172536),
                                border = BorderStroke(1.5.dp, Color(0x47FFFFFF))
                            ) {
                                Box(contentAlignment = Alignment.Center) {
                                    val camKey = pipPerson?.cameraTrackKey
                                    if (pipPerson != null && pipPerson.cameraEnabled && camKey != null) {
                                        NativeVideoSurfaceView(
                                            trackKey = camKey,
                                            isZOrderMediaOverlay = true,
                                            onSurfaceAvailable = onAttachSurface,
                                            onSurfaceResized = onResizeSurface,
                                            onSurfaceDestroyed = onDetachSurface,
                                            modifier = Modifier.fillMaxSize()
                                        )
                                    } else {
                                        AvatarCircle(
                                            initials = pipPerson?.shortName ?: tr(S.share_pip_wait_initial),
                                            backgroundColor = Color(pipPerson?.accentHex ?: 0xFF0969DA),
                                            size = 40.dp
                                        )
                                    }
                                    Box(
                                        modifier = Modifier
                                            .align(Alignment.TopEnd)
                                            .padding(4.dp)
                                            .size(20.dp)
                                            .clip(CircleShape)
                                            .background(Color(0x88000000))
                                            .clickable { pipCollapsed = true },
                                        contentAlignment = Alignment.Center
                                    ) {
                                        Icon(
                                            imageVector = if (pipDockRight) Icons.Rounded.ChevronRight else Icons.Rounded.ChevronLeft,
                                            contentDescription = tr(S.share_pip_collapse_cd),
                                            tint = Color.White,
                                            modifier = Modifier.size(14.dp)
                                        )
                                    }
                                    Text(
                                        pipPerson?.displayName ?: tr(S.share_pip_waiting_remote),
                                        color = Color.White,
                                        fontSize = 10.5.sp,
                                        modifier = Modifier
                                            .align(Alignment.BottomStart)
                                            .clip(RoundedCornerShape(topEnd = 8.dp))
                                            .background(Color(0x99000000))
                                            .padding(horizontal = 6.dp, vertical = 3.dp)
                                    )
                                }
                            }
                        },
                        collapsedContent = {
                            val pillShape = if (pipDockRight) {
                                RoundedCornerShape(topStart = 16.dp, bottomStart = 16.dp)
                            } else {
                                RoundedCornerShape(topEnd = 16.dp, bottomEnd = 16.dp)
                            }
                            Surface(
                                modifier = Modifier.clickable { pipCollapsed = false },
                                shape = pillShape,
                                color = Color(0xEB1A212D),
                                border = BorderStroke(1.dp, Color(0x38FFFFFF)),
                                shadowElevation = 6.dp
                            ) {
                                Icon(
                                    imageVector = if (pipDockRight) Icons.Rounded.ChevronLeft else Icons.Rounded.ChevronRight,
                                    contentDescription = tr(S.share_pip_expand_cd),
                                    tint = Color.White,
                                    modifier = Modifier.padding(horizontal = 6.dp, vertical = 14.dp).size(16.dp)
                                )
                            }
                        }
                    )
                }
            }

            val hiddenWarn = if (shareState.active && !shareState.capturedContentVisible && !shareState.paused) {
                tr(S.share_content_hidden_warning)
            } else {
                null
            }
            (hiddenWarn ?: shareState.statusMessage ?: statusBanner ?: rc.statusNotice ?: roomState.bannerMessage)?.let { msg ->
                Text(
                    text = msg,
                    color = if (hiddenWarn != null) Color(0xFFFBBF24) else Color(0xFF7DD3FC),
                    fontSize = 11.5.sp,
                    modifier = Modifier.padding(horizontal = 16.dp, vertical = 4.dp)
                )
            }

            Surface(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 12.dp, vertical = 8.dp),
                shape = RoundedCornerShape(999.dp),
                color = Color(0xE0111721),
                border = BorderStroke(1.dp, Color(0x24FFFFFF))
            ) {
                val hasShareContext = remoteShareKey != null || shareState.active
                Row(
                    modifier = Modifier.padding(horizontal = 10.dp, vertical = 7.dp),
                    horizontalArrangement = Arrangement.SpaceAround
                ) {
                    ShareControlBtn(
                        label = if (micMuted) tr(S.share_ctrl_muted) else tr(S.share_ctrl_mute),
                        icon = if (micMuted) Icons.Rounded.MicOff else Icons.Rounded.Mic,
                        danger = micMuted && roomReady,
                        enabled = roomReady
                    ) {
                        if (!roomState.micEnabled &&
                            MediaOperationCapabilities.microphone(context) ==
                                MediaOperationCapability.NeedsMicrophonePermission
                        ) {
                            micPermLauncher.launch(Manifest.permission.RECORD_AUDIO)
                        } else {
                            onToggleMic(!roomState.micEnabled)
                        }
                    }
                    if (remoteShareKey != null) {
                        ShareControlBtn(
                            label = if (rc.isActive) tr(S.share_ctrl_stop_rc) else tr(S.share_ctrl_rc),
                            icon = if (rc.isActive) Icons.Rounded.Close else Icons.Rounded.OpenWith,
                            active = rc.isActive
                        ) {
                            if (rc.isActive) onStopRemoteControl() else onRequestRemoteControl()
                        }
                    }
                    ShareControlBtn(
                        label = tr(S.share_ctrl_annotate),
                        icon = Icons.Rounded.Edit,
                        active = hasShareContext,
                        enabled = hasShareContext
                    ) { onOpenAnnotation() }
                    ShareControlBtn(
                        label = if (pipExpanded && remoteShareKey != null) tr(S.share_ctrl_hide_pip) else tr(S.share_ctrl_pip),
                        icon = Icons.Rounded.PictureInPicture,
                        enabled = remoteShareKey != null
                    ) {
                        pipExpanded = !pipExpanded
                    }
                    ShareControlBtn(
                        label = tr(S.share_ctrl_overlay),
                        icon = Icons.Rounded.TouchApp,
                        active = overlayRunning,
                        enabled = hasShareContext || overlayRunning
                    ) {
                        onToggleCrossAppOverlay()
                    }
                }
            }
        } else {
            Column(
                modifier = Modifier
                    .weight(1f)
                    .verticalScroll(rememberScrollState())
                    .padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                Text(tr(S.share_select_source_heading), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)

                val sources = listOf(
                    Triple(ScreenShareSourceKind.FullScreen, tr(S.share_source_fullscreen_title), tr(S.share_source_fullscreen_sub)),
                    Triple(ScreenShareSourceKind.Whiteboard, tr(S.share_source_whiteboard_title), tr(S.share_source_whiteboard_sub))
                )
                sources.forEach { (kind, title, sub) ->
                    val selected = selectedSource == kind
                    CohavoraCard(
                        containerColor = if (selected) p.accentSoft else p.surface,
                        borderColor = if (selected) p.accent else p.border,
                        cornerRadius = 16.dp,
                        onClick = {
                            when (kind) {
                                ScreenShareSourceKind.Whiteboard -> {
                                    if (roomReady) {
                                        selectedSource = kind
                                        statusBanner = null
                                        onOpenWhiteboard()
                                    } else {
                                        statusBanner = AppStrings.get(S.share_err_not_in_meeting)
                                    }
                                }
                                else -> {
                                    selectedSource = ScreenShareSourceKind.FullScreen
                                    statusBanner = null
                                }
                            }
                        },
                        contentPadding = PaddingValues(13.dp)
                    ) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.SpaceBetween
                        ) {
                            Row(
                                modifier = Modifier.weight(1f),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(10.dp)
                            ) {
                                Box(
                                    modifier = Modifier
                                        .size(36.dp)
                                        .clip(CircleShape)
                                        .background(p.accent),
                                    contentAlignment = Alignment.Center
                                ) {
                                    Icon(
                                        when (kind) {
                                            ScreenShareSourceKind.Whiteboard -> Icons.Rounded.Brush
                                            else -> Icons.AutoMirrored.Rounded.ScreenShare
                                        },
                                        contentDescription = null,
                                        tint = p.onAccent,
                                        modifier = Modifier.size(18.dp)
                                    )
                                }
                                Column {
                                    Text(title, color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                                    Text(sub, color = p.textSub, fontSize = 11.5.sp)
                                }
                            }
                            if (selected) {
                                Icon(Icons.Rounded.Check, contentDescription = null, tint = p.accent)
                            }
                        }
                    }
                }

                CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
                    CohavoraSwitchRow(
                        tr(S.share_system_audio_title),
                        "Android 10+ AudioPlaybackCapture",
                        shareSystemAudio,
                        { shareSystemAudio = it }
                    )
                    HorizontalDivider(color = p.border)
                    CohavoraSwitchRow(
                        tr(S.share_privacy_shield_title),
                        tr(S.share_privacy_shield_sub),
                        privacyShield,
                        {
                            privacyShield = it
                            onPrivacyShieldChanged(it)
                        }
                    )
                    HorizontalDivider(color = p.border)
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clickable {
                                val next = !dndProtection
                                dndProtection = next
                                onDndProtectionChanged(next)
                            }
                            .padding(horizontal = 14.dp, vertical = 11.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text(tr(S.share_dnd_protection_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                            Spacer(Modifier.height(2.dp))
                            Text(
                                text = tr(
                                    if (dndProtection && !dndPermissionGranted) {
                                        S.share_dnd_protection_sub_perm
                                    } else {
                                        S.share_dnd_protection_sub
                                    }
                                ),
                                color = p.textSub,
                                fontSize = 11.5.sp
                            )
                        }
                        if (dndProtection && !dndPermissionGranted) {
                            Spacer(Modifier.width(8.dp))
                            Box(
                                modifier = Modifier
                                    .clip(RoundedCornerShape(999.dp))
                                    .background(p.accentSoft)
                                    .clickable(onClick = onRequestDndPermission)
                                    .padding(horizontal = 9.dp, vertical = 5.dp)
                            ) {
                                Text(tr(S.share_grant_permission), color = p.accent, fontSize = 11.sp, fontWeight = FontWeight.Bold)
                            }
                        }
                        Spacer(Modifier.width(10.dp))
                        Switch(
                            checked = dndProtection,
                            onCheckedChange = {
                                dndProtection = it
                                onDndProtectionChanged(it)
                            },
                            colors = SwitchDefaults.colors(
                                checkedThumbColor = Color.White,
                                checkedTrackColor = p.accent,
                                uncheckedThumbColor = Color.White,
                                uncheckedTrackColor = p.border
                            )
                        )
                    }
                    HorizontalDivider(color = p.border)
                    CohavoraSwitchRow(
                        title = tr(S.share_status_bar_mask_title),
                        subtitle = tr(
                            if (shareState.active && shareState.statusBarCropActive) {
                                S.share_status_bar_mask_sub_cropping
                            } else {
                                S.share_status_bar_mask_sub
                            }
                        ),
                        checked = statusBarMask,
                        onCheckedChange = {
                            statusBarMask = it
                            onStatusBarMaskChanged(it)
                        }
                    )
                    HorizontalDivider(color = p.border)
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 14.dp, vertical = 12.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        Column {
                            Text(tr(S.share_quality_strategy_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                            Text(qualityMode.label, color = p.textSub, fontSize = 11.5.sp)
                        }
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(999.dp))
                                .background(p.accentSoft)
                                .clickable {
                                    qualityMode = if (qualityMode == ShareQualityMode.Smooth) {
                                        ShareQualityMode.Clarity
                                    } else {
                                        ShareQualityMode.Smooth
                                    }
                                    onQualityModeChanged(qualityMode)
                                    if (shareState.active) {
                                        onUpdateShareQuality(qualityMode)
                                    }
                                }
                                .padding(horizontal = 12.dp, vertical = 6.dp)
                        ) {
                            Text(tr(S.share_switch_btn), color = p.accent, fontSize = 12.sp, fontWeight = FontWeight.Bold)
                        }
                    }
                }

                val guardWarning = when {
                    shareState.active -> null
                    !roomReady -> tr(S.share_err_not_in_meeting)
                    !sharePermitted -> tr(S.share_err_host_disabled_share)
                    else -> null
                }
                if (guardWarning != null) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(12.dp))
                            .background(p.warningSoft)
                            .border(1.dp, p.warning.copy(alpha = 0.45f), RoundedCornerShape(12.dp))
                            .padding(horizontal = 12.dp, vertical = 9.dp),
                        verticalAlignment = Alignment.Top,
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        Icon(
                            Icons.Rounded.Warning,
                            contentDescription = null,
                            tint = p.warning,
                            modifier = Modifier
                                .padding(top = 1.dp)
                                .size(15.dp)
                        )
                        Text(
                            text = guardWarning,
                            color = p.text,
                            fontSize = 11.5.sp,
                            lineHeight = 16.sp
                        )
                    }
                }

                (statusBanner ?: shareState.statusMessage)?.takeIf { it != guardWarning }?.let { msg ->
                    Text(msg, color = p.accent, fontSize = 11.5.sp)
                }

                if (shareState.starting) {
                    Text(tr(S.share_waiting_frame), color = p.textSub, fontSize = 12.sp)
                } else if (!shareState.active) {
                    CohavoraPrimaryButton(
                        text = tr(S.share_start_btn),
                        enabled = roomReady && sharePermitted,
                        onClick = { triggerStartScreenShare() },
                        icon = Icons.AutoMirrored.Rounded.ScreenShare,
                        modifier = Modifier
                            .fillMaxWidth()
                            .testTag(CohavoraTestTags.SHARE_CONSOLE_START_BTN)
                    )
                }

                val contentHidden = shareState.active && !shareState.capturedContentVisible && !shareState.paused
                if (contentHidden) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(12.dp))
                            .background(p.warningSoft)
                            .border(1.dp, p.warning.copy(alpha = 0.45f), RoundedCornerShape(12.dp))
                            .padding(horizontal = 12.dp, vertical = 9.dp),
                        verticalAlignment = Alignment.Top,
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        Icon(
                            Icons.Rounded.Warning,
                            contentDescription = null,
                            tint = p.warning,
                            modifier = Modifier
                                .padding(top = 1.dp)
                                .size(15.dp)
                        )
                        Text(
                            text = tr(S.share_content_hidden_warning),
                            color = p.text,
                            fontSize = 11.5.sp,
                            lineHeight = 16.sp
                        )
                    }
                }

                CohavoraCard(containerColor = p.stageBg, cornerRadius = 18.dp, contentPadding = PaddingValues(14.dp)) {
                    val m = shareState.elapsedSeconds / 60L
                    val s = shareState.elapsedSeconds % 60L
                    val durationStr = "%02d:%02d".format(m, s)
                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                        Text(
                            when {
                                shareState.active && shareState.paused -> tr(S.share_status_paused)
                                contentHidden -> tr(S.share_status_content_hidden)
                                shareState.active -> tr(S.share_status_encoding)
                                else -> tr(S.share_status_encoder_ready, shareState.encoderName)
                            },
                            color = when {
                                contentHidden || (shareState.active && shareState.paused) -> Color(0xFFFBBF24)
                                shareState.active -> Color(0xFF4ADE80)
                                else -> Color(0xFF7DD3FC)
                            },
                            fontSize = 11.5.sp,
                            fontWeight = FontWeight.Bold
                        )
                        Text(durationStr, color = Color(0xB3FFFFFF), fontSize = 11.5.sp)
                    }
                    if (shareState.active) {
                        Spacer(Modifier.height(6.dp))
                        ShareActiveStatsText(
                            shareState = shareState,
                            fallbackQos = roomState.qosMetrics,
                            liveTickerFlow = liveTickerFlow
                        )
                    }
                    if (shareState.active && shareState.systemAudioSupported) {
                        Spacer(Modifier.height(8.dp))
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(999.dp))
                                .testTag(CohavoraTestTags.SHARE_CONSOLE_AUDIO_TOGGLE_BTN)
                                .semantics { selected = shareState.shareSystemAudio }
                                .background(if (shareState.shareSystemAudio) Color(0xCC07C160) else Color(0x33FFFFFF))
                                .clickable {
                                    statusBanner = null
                                    if (shareState.shareSystemAudio) {
                                        onToggleShareAudio(false)
                                    } else {
                                        when (MediaOperationCapabilities.systemAudioCapture(context)) {
                                            MediaOperationCapability.Available -> onToggleShareAudio(true)
                                            MediaOperationCapability.NeedsMicrophonePermission -> {
                                                toggleShareAudioPermission.launch(Manifest.permission.RECORD_AUDIO)
                                            }
                                            else -> statusBanner = AppStrings.get(S.share_err_device_audio_unsupported)
                                        }
                                    }
                                }
                                .padding(horizontal = 12.dp, vertical = 6.dp)
                        ) {
                            Text(
                                text = if (shareState.shareSystemAudio) tr(S.share_audio_on_btn) else tr(S.share_audio_off_btn),
                                color = Color.White,
                                fontSize = 11.5.sp,
                                fontWeight = FontWeight.Bold
                            )
                        }
                    }
                    Spacer(Modifier.height(10.dp))
                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(999.dp))
                                .testTag(CohavoraTestTags.SHARE_CONSOLE_PAUSE_BTN)
                                .background(Color(0x1FFFFFFF))
                                .clickable(enabled = shareState.active, onClick = onTogglePauseShare)
                                .padding(horizontal = 12.dp, vertical = 7.dp)
                        ) {
                            Text(
                                if (shareState.paused) tr(S.share_resume_btn) else tr(S.share_pause_btn),
                                color = Color.White,
                                fontSize = 12.sp,
                                fontWeight = FontWeight.Bold
                            )
                        }
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(999.dp))
                                .background(p.accent)
                                .clickable {
                                    val willOpen = !overlayRunning
                                    onToggleCrossAppOverlay()
                                    if (willOpen) {
                                        onOpenAnnotation()
                                    }
                                }
                                .padding(horizontal = 12.dp, vertical = 7.dp)
                        ) {
                            Text(
                                if (overlayRunning) tr(S.share_overlay_stop_btn) else tr(S.share_overlay_start_btn),
                                color = p.onAccent,
                                fontSize = 12.sp,
                                fontWeight = FontWeight.Bold
                            )
                        }
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(999.dp))
                                .testTag(CohavoraTestTags.SHARE_CONSOLE_STOP_BTN)
                                .background(Color(0xFFDC2626))
                                .clickable {
                                    if (shareState.active || shareState.starting) onStopScreenShare() else onBackToMeeting()
                                }
                                .padding(horizontal = 12.dp, vertical = 7.dp)
                        ) {
                            Text(tr(S.share_stop_btn), color = Color.White, fontSize = 12.sp, fontWeight = FontWeight.Bold)
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun ShareControlBtn(
    label: String,
    icon: ImageVector,
    active: Boolean = false,
    danger: Boolean = false,
    enabled: Boolean = true,
    onClick: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val bg = when {
        !enabled -> Color(0x14FFFFFF)
        danger -> Color(0xFFDC2626)
        active -> p.accent
        else -> Color(0x1FFFFFFF)
    }
    val fg = if (active && !danger && enabled) p.onAccent else Color.White
    Column(
        modifier = Modifier
            .alpha(if (enabled) 1f else 0.42f)
            .clip(RoundedCornerShape(12.dp))
            .clickable(enabled = enabled, onClick = onClick)
            .padding(horizontal = 8.dp, vertical = 2.dp),
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        Box(
            modifier = Modifier
                .size(34.dp)
                .clip(CircleShape)
                .background(bg),
            contentAlignment = Alignment.Center
        ) {
            Icon(icon, contentDescription = label, tint = fg, modifier = Modifier.size(17.dp))
        }
        Spacer(Modifier.height(2.dp))
        Text(label, color = Color.White, fontSize = 10.sp, fontWeight = FontWeight.SemiBold)
    }
}

@Composable
private fun ShareActiveStatsText(
    shareState: ScreenShareSessionState,
    fallbackQos: MeetingQosMetrics,
    liveTickerFlow: StateFlow<MeetingLiveTickerUi>?
) {
    val qos = liveTickerFlow?.collectAsState()?.value?.qosMetrics ?: fallbackQos
    val qosSuffix = if (qos.available && qos.qualityTier != NetworkQualityTier.Unknown) {
        " · QoS ${qos.qualityTier.label}${if (qos.rttMs >= 0.0) " (${qos.rttMs.toInt()}ms)" else ""}"
    } else {
        ""
    }
    Text(
        tr(
            S.share_active_stats,
            shareState.pipelineModeLabel,
            shareState.width,
            shareState.height,
            shareState.targetFps,
            shareState.encodedFrames,
            shareState.uplinkFrames,
            shareState.estimatedBitrateKbps,
            qosSuffix
        ),
        color = Color(0xCCF1F5F9),
        fontSize = 11.sp,
        lineHeight = 16.sp
    )
}
