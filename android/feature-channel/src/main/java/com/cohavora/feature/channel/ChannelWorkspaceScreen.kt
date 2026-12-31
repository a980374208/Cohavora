// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.channel

import android.Manifest
import android.app.Activity
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.media.projection.MediaProjectionManager
import android.view.Surface
import android.widget.Toast
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.core.content.ContextCompat
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.CohavoraPrimaryButton
import com.cohavora.core.designsystem.CohavoraTestTags
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.LocalAppLanguage
import com.cohavora.core.designsystem.rememberIsExpandedLayout
import com.cohavora.core.designsystem.tr
import com.cohavora.core.model.AppSettingsState
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.CallMediaType
import com.cohavora.core.model.ContactRequestUi
import com.cohavora.core.model.ContactUi
import com.cohavora.core.model.GuildChannelUi
import com.cohavora.core.model.GuildSnapshotUi
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.core.model.PresenceStatus
import com.cohavora.core.model.RoomSessionKey
import com.cohavora.core.model.ScreenShareSessionState
import com.cohavora.core.model.ShareQualityMode

private data class ActiveMemberMenuTarget(
    val guildId: String,
    val userId: String,
    val nickname: String,
    val signature: String,
    val avatarColor: String,
    val roleIds: List<String>,
    val activeVoiceChannelId: String,
)

/**
 * Root Composable for the v1.1.0 Oopz Community Channel Workspace (`activeWorkspaceMode == WorkspaceMode.CHANNEL`).
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun ChannelWorkspaceScreen(
    controller: ChannelWorkspaceController,
    roomState: MeetingRoomUiState,
    shareState: ScreenShareSessionState,
    settings: AppSettingsState,
    currentUserId: String,
    currentUserName: String,
    currentUserAccount: String,
    currentUserInitials: String,
    needsWorkspaceModeRestart: Boolean,
    contacts: List<ContactUi>,
    blockedContacts: List<ContactUi>,
    contactRequests: List<ContactRequestUi>,
    directoryResults: List<ContactUi>,
    onOpenSettings: () -> Unit,
    onStartDirectCall: (peerUserId: String, mediaType: CallMediaType) -> Unit,
    onSearchDirectory: (String) -> Unit,
    onSendFriendRequest: (userId: String, greeting: String) -> Unit,
    onHandleFriendRequest: (requestId: String, accept: Boolean) -> Unit,
    onToggleContactIntimate: (ContactUi) -> Unit,
    onSetContactBlocked: (userId: String, blocked: Boolean) -> Unit,
    onStartScreenShareWithProjection: (
        resultCode: Int,
        data: Intent,
        shareSystemAudio: Boolean,
        qualityMode: ShareQualityMode,
    ) -> Unit,
    onStopScreenShare: () -> Unit,
    onAttachVideoSurface: (String, Surface, Int, Int) -> Unit,
    onResizeVideoSurface: (String, Int, Int) -> Unit,
    onDetachVideoSurface: (String, Surface?, () -> Unit) -> Unit,
    modifier: Modifier = Modifier,
) {
    val context = LocalContext.current
    val p = CohavoraThemeTokens.palette
    val lang = LocalAppLanguage.current
    val isExpanded = rememberIsExpandedLayout()
    val uiState by controller.uiState.collectAsState()

    var showCreateOrJoinGuildDialog by remember { mutableStateOf(false) }
    var showQuickSearchDialog by remember { mutableStateOf(false) }
    var showAddFriendDialog by remember { mutableStateOf(false) }
    var showAudioRouteSheet by remember { mutableStateOf(false) }
    var activeServerMenuGuildId by remember { mutableStateOf<String?>(null) }
    var activeChannelMenuTarget by remember { mutableStateOf<Pair<String, String>?>(null) }
    var createChannelTarget by remember { mutableStateOf<Pair<String, String>?>(null) }
    var activeMemberMenuTarget by remember { mutableStateOf<ActiveMemberMenuTarget?>(null) }
    var pendingVoiceJoinAfterPerm by remember { mutableStateOf<Pair<String, String>?>(null) }
    var permissionSessionKey by remember { mutableStateOf<RoomSessionKey?>(null) }
    val voiceSessionKey = uiState.voiceSessionKey
    val setPttPressed: (Boolean) -> Unit = { pressed ->
        if (voiceSessionKey === controller.uiState.value.voiceSessionKey) {
            controller.setPttPressed(pressed)
        }
    }

    val micPermLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.RequestPermission()
    ) { granted ->
        val pending = pendingVoiceJoinAfterPerm
        pendingVoiceJoinAfterPerm = null
        if (permissionSessionKey !== controller.uiState.value.voiceSessionKey) return@rememberLauncherForActivityResult
        val effectiveGranted = granted &&
            ContextCompat.checkSelfPermission(
                context,
                Manifest.permission.RECORD_AUDIO
            ) == PackageManager.PERMISSION_GRANTED
        if (pending != null) {
            controller.joinVoiceChannel(
                guildId = pending.first,
                channelId = pending.second,
                micPermissionGranted = effectiveGranted,
            )
        } else if (effectiveGranted) {
            controller.toggleVoiceMicMute()
        } else {
            controller.showMicPermissionDeniedNotice()
        }
    }

    val camPermLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.RequestPermission()
    ) { granted ->
        if (granted) {
            controller.toggleVoiceCamera()
        }
    }

    val screenShareLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.StartActivityForResult()
    ) { result ->
        val data = result.data
        if (result.resultCode == Activity.RESULT_OK && data != null) {
            onStartScreenShareWithProjection(
                result.resultCode,
                data,
                settings.shareSystemAudioDefault,
                settings.shareQualityMode,
            )
        }
    }

    val requestJoinVoiceWithPerm: (String, String) -> Unit = { guildId, channelId ->
        val hasMicPerm = ContextCompat.checkSelfPermission(
            context,
            Manifest.permission.RECORD_AUDIO
        ) == PackageManager.PERMISSION_GRANTED
        if (hasMicPerm) {
            controller.joinVoiceChannel(guildId, channelId, micPermissionGranted = true)
        } else {
            pendingVoiceJoinAfterPerm = guildId to channelId
            permissionSessionKey = uiState.voiceSessionKey
            micPermLauncher.launch(Manifest.permission.RECORD_AUDIO)
        }
    }

    val handleWatchLiveMember: (String, String, String) -> Unit = { guildId, channelId, memberUserId ->
        val hasMicPerm = ContextCompat.checkSelfPermission(
            context,
            Manifest.permission.RECORD_AUDIO
        ) == PackageManager.PERMISSION_GRANTED
        controller.watchVoiceMemberStream(
            guildId = guildId,
            channelId = channelId,
            memberUserId = memberUserId,
            micPermissionGranted = hasMicPerm,
        )
    }

    val handleToggleMicMute: () -> Unit = {
        val currentlyMuted = uiState.voiceAudioState.selfMuted || uiState.voiceAudioState.selfDeafened ||
            (uiState.isVoiceConnected && uiState.voiceMicDesired && !uiState.voiceMicEnabled && !uiState.pttHolding)
        if (!currentlyMuted) {
            controller.toggleVoiceMicMute()
        } else {
            val hasMicPerm = ContextCompat.checkSelfPermission(
                context,
                Manifest.permission.RECORD_AUDIO
            ) == PackageManager.PERMISSION_GRANTED
            if (hasMicPerm) {
                controller.toggleVoiceMicMute()
            } else {
                permissionSessionKey = uiState.voiceSessionKey
                micPermLauncher.launch(Manifest.permission.RECORD_AUDIO)
            }
        }
    }

    val handleToggleScreenShare: () -> Unit = {
        if (shareState.active) {
            onStopScreenShare()
        } else if (uiState.isVoiceConnected) {
            val mgr = context.getSystemService(Context.MEDIA_PROJECTION_SERVICE) as? MediaProjectionManager
            if (mgr != null) {
                screenShareLauncher.launch(mgr.createScreenCaptureIntent())
            }
        }
    }

    val handleToggleCamera: () -> Unit = {
        val hasCamPerm = ContextCompat.checkSelfPermission(
            context,
            Manifest.permission.CAMERA
        ) == PackageManager.PERMISSION_GRANTED
        if (hasCamPerm) {
            controller.toggleVoiceCamera()
        } else {
            camPermLauncher.launch(Manifest.permission.CAMERA)
        }
    }

    val copyToClipboard: (String, String) -> Unit = { label, text ->
        val cb = context.getSystemService(ClipboardManager::class.java)
        cb?.setPrimaryClip(ClipData.newPlainText(label, text))
        Toast.makeText(
            context,
            AppStrings.get(S.ch_copied_toast, text),
            Toast.LENGTH_SHORT
        ).show()
    }

    if (!isExpanded && uiState.compactShowStagePane) {
        BackHandler {
            controller.setCompactShowStagePane(false)
        }
    }

    val speakingIds = remember(roomState.participants) {
        roomState.participants.filter { it.speaking }.mapTo(HashSet()) { it.identity }
    }
    val friendsUnreadTotal = uiState.totalUnreadDmCount + contactRequests.size
    val displayUserTag = remember(currentUserName, currentUserAccount, currentUserId) {
        val shortCode = currentUserAccount.ifBlank { currentUserId }.takeLast(5)
        "${currentUserName.ifBlank { currentUserId }}#$shortCode"
    }
    val hasActiveVoiceBar = uiState.isVoiceConnected || uiState.isVoiceConnecting
    LaunchedEffect(hasActiveVoiceBar) {
        if (!hasActiveVoiceBar && uiState.compactVoiceConsoleExpanded) {
            controller.setCompactVoiceConsoleExpanded(false)
        }
    }
    val compactBottomPodReserve = if (!isExpanded && hasActiveVoiceBar) 74.dp else 0.dp

    Box(
        modifier = modifier
            .fillMaxSize()
            .background(p.bg)
            .testTag(CohavoraTestTags.CHANNEL_WORKSPACE_SCREEN),
    ) {
        if (isExpanded) {
            // Expanded Multi-Column Tablet / Foldable / Landscape Layout
            Row(modifier = Modifier.fillMaxSize()) {
                ChannelServerRail(
                    navTarget = uiState.navTarget,
                    guilds = uiState.guilds,
                    connectedGuildId = uiState.connectedGuildId,
                    friendsUnreadBadgeCount = friendsUnreadTotal,
                    currentUserInitials = currentUserInitials,
                    currentUserPresence = if (uiState.isVoiceConnected) PresenceStatus.InMeeting else PresenceStatus.Online,
                    needsWorkspaceModeRestart = needsWorkspaceModeRestart,
                    onSelectFriends = controller::selectFriendsRoot,
                    onSelectGuild = controller::selectGuild,
                    onLongPressGuild = { g -> activeServerMenuGuildId = g.guildId },
                    onOpenCreateOrJoinGuild = { showCreateOrJoinGuildDialog = true },
                    onOpenSettings = onOpenSettings,
                )

                ChannelContextColumn(
                    uiState = uiState,
                    currentUserId = currentUserId,
                    currentUserDisplayTag = displayUserTag,
                    contacts = contacts,
                    blockedContacts = blockedContacts,
                    contactRequests = contactRequests,
                    speakingUserIds = speakingIds,
                    qosMetrics = roomState.qosMetrics,
                    camEnabled = roomState.camEnabled,
                    showCameraButton = settings.showChannelCameraButton,
                    screenShareActive = shareState.active,
                    localRecordingActive = roomState.localRecordingActive,
                    activeAudioRoute = roomState.audioRoute,
                    showDockedVoiceConsole = hasActiveVoiceBar,
                    onOpenQuickSearch = { showQuickSearchDialog = true },
                    onOpenAddFriend = { showAddFriendDialog = true },
                    onSelectFriendFilter = controller::selectFriendFilter,
                    onSelectDmThread = { t -> controller.selectDmThread(t.threadId, t.peerUserId, t.lastSeq) },
                    onCopyGuildId = { id -> copyToClipboard(AppStrings.get(S.ch_clipboard_server_id), id) },
                    onOpenGuildMenu = { g -> activeServerMenuGuildId = g.guildId },
                    onToggleSectionCollapsed = controller::toggleSectionCollapsed,
                    onOpenCreateChannel = { gid, kind -> createChannelTarget = gid to kind },
                    onSelectTextChannel = controller::selectTextChannel,
                    onSingleTapVoiceChannel = controller::toggleVoiceChannelCollapsed,
                    onDoubleTapOrJoinVoiceChannel = requestJoinVoiceWithPerm,
                    onOpenChannelMenu = { ch -> activeChannelMenuTarget = ch.guildId to ch.channelId },
                    onOpenVoiceMemberMenu = { gid, cid, vm ->
                        val fullMember = uiState.guildMembersByGuildId[gid]?.firstOrNull { it.userId == vm.userId }
                        activeMemberMenuTarget = ActiveMemberMenuTarget(
                            guildId = gid,
                            userId = vm.userId,
                            nickname = vm.displayName,
                            signature = fullMember?.signature.orEmpty(),
                            avatarColor = vm.avatarColor,
                            roleIds = fullMember?.roleIds.orEmpty(),
                            activeVoiceChannelId = cid,
                        )
                    },
                    onWatchLiveMember = handleWatchLiveMember,
                    onJumpToVoiceStage = controller::openConnectedVoiceStage,
                    onDisconnectVoice = { controller.disconnectVoice(notifyBackend = true) },
                    onToggleScreenShare = handleToggleScreenShare,
                    onToggleCamera = handleToggleCamera,
                    onToggleLocalRecording = controller::toggleLocalRecording,
                    onOpenAudioRoutePicker = { showAudioRouteSheet = true },
                    onToggleAiDenoise = controller::toggleAiDenoise,
                    onToggleStatusOverlay = controller::toggleStatusFloatingOverlay,
                    onToggleLinkMonitor = controller::toggleLinkMonitor,
                    onSetVoiceInputMode = controller::setVoiceInputMode,
                    onSetPttPressed = setPttPressed,
                    onToggleMicMute = handleToggleMicMute,
                    onToggleDeafen = controller::toggleVoiceDeafen,
                    modifier = Modifier
                        .width(256.dp)
                        .fillMaxHeight(),
                )

                ChannelMainStageHost(
                    uiState = uiState,
                    roomState = roomState,
                    shareState = shareState,
                    settings = settings,
                    currentUserId = currentUserId,
                    isExpandedLayout = true,
                    bottomInsetPadding = 0.dp,
                    contacts = contacts,
                    blockedContacts = blockedContacts,
                    contactRequests = contactRequests,
                    onBackInCompact = null,
                    onOpenCreateOrJoinGuild = { showCreateOrJoinGuildDialog = true },
                    onOpenAddFriend = { showAddFriendDialog = true },
                    onOpenChannelMenu = { ch -> activeChannelMenuTarget = ch.guildId to ch.channelId },
                    onRequestJoinVoice = requestJoinVoiceWithPerm,
                    onStartScreenShare = handleToggleScreenShare,
                    onStartDirectCall = onStartDirectCall,
                    onToggleContactIntimate = onToggleContactIntimate,
                    onSetContactBlocked = onSetContactBlocked,
                    onHandleFriendRequest = onHandleFriendRequest,
                    onOpenGuildMemberMenu = { gid, member ->
                        activeMemberMenuTarget = ActiveMemberMenuTarget(
                            guildId = gid,
                            userId = member.userId,
                            nickname = member.displayName,
                            signature = member.signature,
                            avatarColor = member.avatarColor,
                            roleIds = member.roleIds,
                            activeVoiceChannelId = member.activeChannelId,
                        )
                    },
                    onOpenVoiceStageMemberMenu = { gid, cid, vm ->
                        val fullMember = uiState.guildMembersByGuildId[gid]?.firstOrNull { it.userId == vm.userId }
                        activeMemberMenuTarget = ActiveMemberMenuTarget(
                            guildId = gid,
                            userId = vm.userId,
                            nickname = vm.displayName,
                            signature = fullMember?.signature.orEmpty(),
                            avatarColor = vm.avatarColor,
                            roleIds = fullMember?.roleIds.orEmpty(),
                            activeVoiceChannelId = cid,
                        )
                    },
                    controller = controller,
                    onAttachVideoSurface = onAttachVideoSurface,
                    onResizeVideoSurface = onResizeVideoSurface,
                    onDetachVideoSurface = onDetachVideoSurface,
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxHeight(),
                )
            }
        } else {
            // Compact Phone Two-Pane Layout + Persistent Bottom Mini Voice Pod
            if (!uiState.compactShowStagePane) {
                Row(
                    modifier = Modifier
                        .fillMaxSize()
                        .padding(bottom = compactBottomPodReserve),
                ) {
                    ChannelServerRail(
                        navTarget = uiState.navTarget,
                        guilds = uiState.guilds,
                        connectedGuildId = uiState.connectedGuildId,
                        friendsUnreadBadgeCount = friendsUnreadTotal,
                        currentUserInitials = currentUserInitials,
                        currentUserPresence = if (uiState.isVoiceConnected) PresenceStatus.InMeeting else PresenceStatus.Online,
                        needsWorkspaceModeRestart = needsWorkspaceModeRestart,
                        onSelectFriends = controller::selectFriendsRoot,
                        onSelectGuild = controller::selectGuild,
                        onLongPressGuild = { g -> activeServerMenuGuildId = g.guildId },
                        onOpenCreateOrJoinGuild = { showCreateOrJoinGuildDialog = true },
                        onOpenSettings = onOpenSettings,
                    )

                    ChannelContextColumn(
                        uiState = uiState,
                        currentUserId = currentUserId,
                        currentUserDisplayTag = displayUserTag,
                        contacts = contacts,
                        blockedContacts = blockedContacts,
                        contactRequests = contactRequests,
                        speakingUserIds = speakingIds,
                        qosMetrics = roomState.qosMetrics,
                        camEnabled = roomState.camEnabled,
                        screenShareActive = shareState.active,
                        localRecordingActive = roomState.localRecordingActive,
                        activeAudioRoute = roomState.audioRoute,
                        showDockedVoiceConsole = false,
                        onOpenQuickSearch = { showQuickSearchDialog = true },
                        onOpenAddFriend = { showAddFriendDialog = true },
                        onSelectFriendFilter = controller::selectFriendFilter,
                        onSelectDmThread = { t -> controller.selectDmThread(t.threadId, t.peerUserId, t.lastSeq) },
                        onCopyGuildId = { id -> copyToClipboard(AppStrings.get(S.ch_clipboard_server_id), id) },
                        onOpenGuildMenu = { g -> activeServerMenuGuildId = g.guildId },
                        onToggleSectionCollapsed = controller::toggleSectionCollapsed,
                        onOpenCreateChannel = { gid, kind -> createChannelTarget = gid to kind },
                        onSelectTextChannel = controller::selectTextChannel,
                        onSingleTapVoiceChannel = controller::toggleVoiceChannelCollapsed,
                        onDoubleTapOrJoinVoiceChannel = requestJoinVoiceWithPerm,
                        onOpenChannelMenu = { ch -> activeChannelMenuTarget = ch.guildId to ch.channelId },
                        onOpenVoiceMemberMenu = { gid, cid, vm ->
                            val fullMember = uiState.guildMembersByGuildId[gid]?.firstOrNull { it.userId == vm.userId }
                            activeMemberMenuTarget = ActiveMemberMenuTarget(
                                guildId = gid,
                                userId = vm.userId,
                                nickname = vm.displayName,
                                signature = fullMember?.signature.orEmpty(),
                                avatarColor = vm.avatarColor,
                                roleIds = fullMember?.roleIds.orEmpty(),
                                activeVoiceChannelId = cid,
                            )
                        },
                        onWatchLiveMember = handleWatchLiveMember,
                        onJumpToVoiceStage = controller::openConnectedVoiceStage,
                        onDisconnectVoice = { controller.disconnectVoice(notifyBackend = true) },
                        onToggleScreenShare = handleToggleScreenShare,
                        onToggleCamera = handleToggleCamera,
                        onToggleLocalRecording = controller::toggleLocalRecording,
                        onOpenAudioRoutePicker = { showAudioRouteSheet = true },
                        onToggleAiDenoise = controller::toggleAiDenoise,
                        onToggleStatusOverlay = controller::toggleStatusFloatingOverlay,
                        onToggleLinkMonitor = controller::toggleLinkMonitor,
                        onSetVoiceInputMode = controller::setVoiceInputMode,
                        onSetPttPressed = setPttPressed,
                        onToggleMicMute = handleToggleMicMute,
                        onToggleDeafen = controller::toggleVoiceDeafen,
                        modifier = Modifier
                            .weight(1f)
                            .fillMaxHeight(),
                    )
                }
            } else {
                ChannelMainStageHost(
                    uiState = uiState,
                    roomState = roomState,
                    shareState = shareState,
                    settings = settings,
                    currentUserId = currentUserId,
                    isExpandedLayout = false,
                    bottomInsetPadding = compactBottomPodReserve,
                    contacts = contacts,
                    blockedContacts = blockedContacts,
                    contactRequests = contactRequests,
                    onBackInCompact = { controller.setCompactShowStagePane(false) },
                    onOpenCreateOrJoinGuild = { showCreateOrJoinGuildDialog = true },
                    onOpenAddFriend = { showAddFriendDialog = true },
                    onOpenChannelMenu = { ch -> activeChannelMenuTarget = ch.guildId to ch.channelId },
                    onRequestJoinVoice = requestJoinVoiceWithPerm,
                    onStartScreenShare = handleToggleScreenShare,
                    onStartDirectCall = onStartDirectCall,
                    onToggleContactIntimate = onToggleContactIntimate,
                    onSetContactBlocked = onSetContactBlocked,
                    onHandleFriendRequest = onHandleFriendRequest,
                    onOpenGuildMemberMenu = { gid, member ->
                        activeMemberMenuTarget = ActiveMemberMenuTarget(
                            guildId = gid,
                            userId = member.userId,
                            nickname = member.displayName,
                            signature = member.signature,
                            avatarColor = member.avatarColor,
                            roleIds = member.roleIds,
                            activeVoiceChannelId = member.activeChannelId,
                        )
                    },
                    onOpenVoiceStageMemberMenu = { gid, cid, vm ->
                        val fullMember = uiState.guildMembersByGuildId[gid]?.firstOrNull { it.userId == vm.userId }
                        activeMemberMenuTarget = ActiveMemberMenuTarget(
                            guildId = gid,
                            userId = vm.userId,
                            nickname = vm.displayName,
                            signature = fullMember?.signature.orEmpty(),
                            avatarColor = vm.avatarColor,
                            roleIds = fullMember?.roleIds.orEmpty(),
                            activeVoiceChannelId = cid,
                        )
                    },
                    controller = controller,
                    onAttachVideoSurface = onAttachVideoSurface,
                    onResizeVideoSurface = onResizeVideoSurface,
                    onDetachVideoSurface = onDetachVideoSurface,
                    modifier = Modifier.fillMaxSize(),
                )
            }

            AnimatedVisibility(
                visible = hasActiveVoiceBar,
                enter = slideInVertically { it } + fadeIn(),
                exit = slideOutVertically { it } + fadeOut(),
                modifier = Modifier.align(Alignment.BottomCenter),
            ) {
                CompactMiniVoicePodBar(
                    uiState = uiState,
                    rttMs = roomState.qosMetrics.rttMs.toInt().coerceAtLeast(0),
                    onExpandConsole = { controller.setCompactVoiceConsoleExpanded(true) },
                    onJumpToVoiceStage = controller::openConnectedVoiceStage,
                    onToggleMicMute = handleToggleMicMute,
                    onToggleDeafen = controller::toggleVoiceDeafen,
                    onDisconnectVoice = { controller.disconnectVoice(notifyBackend = true) },
                )
            }
        }

        // Transient Status / Error Banner
        uiState.bannerMessage?.let { msg ->
            Surface(
                modifier = Modifier
                    .align(Alignment.TopCenter)
                    .statusBarsPadding()
                    .padding(top = 8.dp, start = 16.dp, end = 16.dp)
                    .clickable(onClick = controller::clearBanner),
                shape = RoundedCornerShape(12.dp),
                color = if (uiState.bannerIsError) p.danger else OopzNeonGreenStrong,
                shadowElevation = 6.dp,
            ) {
                Text(
                    text = msg,
                    color = if (uiState.bannerIsError) Color.White else Color(0xFF042F16),
                    fontWeight = FontWeight.Bold,
                    fontSize = 12.5.sp,
                    modifier = Modifier.padding(horizontal = 14.dp, vertical = 8.dp),
                )
            }
        }
    }

    // Compact Phone Expandable Full 3-Layer Voice Console Sheet
    if (!isExpanded && hasActiveVoiceBar && uiState.compactVoiceConsoleExpanded) {
        ModalBottomSheet(
            onDismissRequest = { controller.setCompactVoiceConsoleExpanded(false) },
            containerColor = p.surface,
        ) {
            ThreeLayerVoiceConsole(
                uiState = uiState,
                qosMetrics = roomState.qosMetrics,
                camEnabled = roomState.camEnabled,
                showCameraButton = settings.showChannelCameraButton,
                screenShareActive = shareState.active,
                localRecordingActive = roomState.localRecordingActive,
                activeAudioRoute = roomState.audioRoute,
                onJumpToVoiceStage = controller::openConnectedVoiceStage,
                onDisconnectVoice = { controller.disconnectVoice(notifyBackend = true) },
                onToggleScreenShare = {
                    controller.setCompactVoiceConsoleExpanded(false)
                    handleToggleScreenShare()
                },
                onToggleCamera = handleToggleCamera,
                onToggleLocalRecording = controller::toggleLocalRecording,
                onOpenAudioRoutePicker = {
                    controller.setCompactVoiceConsoleExpanded(false)
                    showAudioRouteSheet = true
                },
                onToggleAiDenoise = controller::toggleAiDenoise,
                onToggleStatusOverlay = controller::toggleStatusFloatingOverlay,
                onToggleLinkMonitor = controller::toggleLinkMonitor,
                onSetVoiceInputMode = controller::setVoiceInputMode,
                onSetPttPressed = setPttPressed,
                onToggleMicMute = handleToggleMicMute,
                onToggleDeafen = controller::toggleVoiceDeafen,
                modifier = Modifier.padding(bottom = 16.dp),
            )
        }
    }

    // Dialogs & Menus
    if (showCreateOrJoinGuildDialog) {
        val catalog = remember(lang) { controller.loadTemplatesCatalog() }
        CreateOrJoinGuildDialog(
            catalog = catalog,
            defaultUserName = currentUserName.ifBlank { "Cohavora" },
            isExpandedLayout = isExpanded,
            busy = uiState.actionBusy,
            onDismiss = { showCreateOrJoinGuildDialog = false },
            onCreateGuild = { name, iconText, iconColor, templateKey, regionTag ->
                controller.createGuild(name, iconText, iconColor, templateKey, regionTag) {
                    showCreateOrJoinGuildDialog = false
                }
            },
            onJoinByInvite = { codeOrId ->
                controller.joinGuildByInvite(codeOrId) {
                    showCreateOrJoinGuildDialog = false
                }
            },
        )
    }

    if (showQuickSearchDialog) {
        QuickSwitcherSearchDialog(
            guilds = uiState.guilds,
            contacts = contacts,
            dmThreads = uiState.dmThreads,
            onDismiss = { showQuickSearchDialog = false },
            onJumpToTextChannel = controller::selectTextChannel,
            onJumpToVoiceChannel = requestJoinVoiceWithPerm,
            onJumpToDmPeer = controller::openDirectMessageWithPeer,
        )
    }

    if (showAddFriendDialog) {
        AddFriendDirectoryDialog(
            directoryResults = directoryResults,
            onDismiss = { showAddFriendDialog = false },
            onSearchDirectory = onSearchDirectory,
            onSendFriendRequest = onSendFriendRequest,
        )
    }

    if (showAudioRouteSheet) {
        ChannelAudioRoutePickerSheet(
            currentRoute = roomState.audioRoute,
            onDismiss = { showAudioRouteSheet = false },
            onSelectRoute = controller::selectAudioRoute,
        )
    }

    activeServerMenuGuildId?.let { targetGid ->
        val guild = uiState.guilds.firstOrNull { it.guildId == targetGid }
        if (guild != null) {
            GuildServerMenuSheet(
                guild = guild,
                currentUserId = currentUserId,
                onDismiss = { activeServerMenuGuildId = null },
                onSelectDnd = { opt -> controller.setDndPreset(guild.guildId, option = opt) },
                onClearDnd = { controller.clearDnd(guild.guildId) },
                onMarkAllRead = { controller.markGuildAllRead(guild.guildId) },
                onGenerateInvite = {
                    controller.generateInviteCode(guild.guildId) { code ->
                        copyToClipboard(AppStrings.get(S.ch_clipboard_invite_code), code)
                    }
                },
                onCreateChannel = { kind -> createChannelTarget = guild.guildId to kind },
                onToggleAllowDm = { allow -> controller.updateGuildPrivacy(guild.guildId, allowDirectMessages = allow) },
                onToggleSuppressEveryone = { sup -> controller.updateGuildPrivacy(guild.guildId, suppressEveryone = sup) },
                onCopyServerId = { copyToClipboard(AppStrings.get(S.ch_clipboard_server_id), guild.guildId) },
                onLeaveServer = { controller.leaveGuild(guild.guildId) },
            )
        }
    }

    activeChannelMenuTarget?.let { (gid, cid) ->
        val guild = uiState.guilds.firstOrNull { it.guildId == gid }
        val channel = guild?.channels?.firstOrNull { it.channelId == cid }
        if (guild != null && channel != null) {
            GuildChannelMenuSheet(
                guild = guild,
                channel = channel,
                currentUserId = currentUserId,
                onDismiss = { activeChannelMenuTarget = null },
                onSelectDnd = { opt -> controller.setDndPreset(guild.guildId, channel.channelId, opt) },
                onClearDnd = { controller.clearDnd(guild.guildId, channel.channelId) },
                onToggleFollowed = { followed -> controller.toggleFollowChannel(guild.guildId, channel.channelId, followed) },
                onMarkRead = { controller.markChannelRead(guild.guildId, channel.channelId) },
                onCopyChannelId = { copyToClipboard(AppStrings.get(S.ch_clipboard_channel_id), channel.channelId) },
                onDeleteChannel = { controller.deleteChannel(guild.guildId, channel.channelId) },
            )
        }
    }

    createChannelTarget?.let { (gid, initialKind) ->
        CreateChannelDialog(
            initialKind = initialKind,
            onDismiss = { createChannelTarget = null },
            onConfirm = { kind, name, topic, userLimit, bitrate ->
                controller.createChannel(gid, kind, name, topic, userLimit, bitrate)
            },
        )
    }

    activeMemberMenuTarget?.let { target ->
        val guild = uiState.guilds.firstOrNull { it.guildId == target.guildId }
        if (guild != null) {
            val audioPref = uiState.participantAudioPrefs[target.userId]
                ?: settingsStoreAudioFallback(controller, target.userId)
            GuildMemberContextSheet(
                guild = guild,
                targetUserId = target.userId,
                targetNickname = target.nickname,
                targetSignature = target.signature,
                targetAvatarColor = target.avatarColor,
                targetRoleIds = target.roleIds,
                activeVoiceChannelId = target.activeVoiceChannelId,
                currentUserId = currentUserId,
                initialAudioPref = audioPref,
                onDismiss = { activeMemberMenuTarget = null },
                onMention = controller::queueMention,
                onSendDm = controller::openDirectMessageWithPeer,
                onUpdateLocalAudioPref = { vol, muted, persist ->
                    controller.setMemberLocalAudioPref(target.userId, vol, muted, persist)
                },
                onUpdateMemberRoles = { roleIds ->
                    controller.updateMemberRoles(guild.guildId, target.userId, roleIds)
                },
                onKickFromVoice = { voiceChannelId ->
                    controller.kickMemberFromVoice(guild.guildId, voiceChannelId, target.userId)
                },
            )
        }
    }
}

private fun settingsStoreAudioFallback(
    controller: ChannelWorkspaceController,
    userId: String,
) = controller.uiState.value.participantAudioPrefs[userId]
    ?: com.cohavora.core.model.ParticipantLocalAudioPref()

@Composable
private fun ChannelMainStageHost(
    uiState: ChannelWorkspaceUiState,
    roomState: MeetingRoomUiState,
    shareState: ScreenShareSessionState,
    settings: AppSettingsState,
    currentUserId: String,
    isExpandedLayout: Boolean,
    bottomInsetPadding: androidx.compose.ui.unit.Dp,
    contacts: List<ContactUi>,
    blockedContacts: List<ContactUi>,
    contactRequests: List<ContactRequestUi>,
    onBackInCompact: (() -> Unit)?,
    onOpenCreateOrJoinGuild: () -> Unit,
    onOpenAddFriend: () -> Unit,
    onOpenChannelMenu: (GuildChannelUi) -> Unit,
    onRequestJoinVoice: (guildId: String, channelId: String) -> Unit,
    onStartScreenShare: () -> Unit,
    onStartDirectCall: (peerUserId: String, mediaType: CallMediaType) -> Unit,
    onToggleContactIntimate: (ContactUi) -> Unit,
    onSetContactBlocked: (userId: String, blocked: Boolean) -> Unit,
    onHandleFriendRequest: (requestId: String, accept: Boolean) -> Unit,
    onOpenGuildMemberMenu: (guildId: String, member: com.cohavora.core.model.GuildMemberUi) -> Unit,
    onOpenVoiceStageMemberMenu: (guildId: String, channelId: String, member: com.cohavora.core.model.VoiceMemberStateUi) -> Unit,
    controller: ChannelWorkspaceController,
    onAttachVideoSurface: (String, Surface, Int, Int) -> Unit,
    onResizeVideoSurface: (String, Int, Int) -> Unit,
    onDetachVideoSurface: (String, Surface?, () -> Unit) -> Unit,
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette
    val activeGuild = uiState.activeGuild

    if (activeGuild == null) {
        FriendsAndDmMainPane(
            uiState = uiState,
            currentUserId = currentUserId,
            contacts = contacts,
            blockedContacts = blockedContacts,
            contactRequests = contactRequests,
            bottomInsetPadding = bottomInsetPadding,
            onBackInCompact = onBackInCompact,
            onOpenAddFriend = onOpenAddFriend,
            onStartDmWithPeer = controller::openDirectMessageWithPeer,
            onInvitePeerToActiveVoice = controller::sendVoiceInviteDm,
            onStartDirectCall = onStartDirectCall,
            onToggleIntimate = onToggleContactIntimate,
            onSetBlocked = onSetContactBlocked,
            onHandleFriendRequest = onHandleFriendRequest,
            onSendDmText = controller::sendDmText,
            onJoinVoiceInviteFromDm = { gid, cid ->
                if (gid.isNotBlank()) controller.selectGuild(gid)
                onRequestJoinVoice(gid, cid)
            },
            modifier = modifier,
        )
        return
    }

    when (val stage = uiState.activeGuildStage(activeGuild)) {
        is GuildMainStageMode.TextChannel -> {
            val channel = activeGuild.channels.firstOrNull { it.channelId == stage.channelId && it.isText }
            if (channel == null) {
                EmptyGuildChannelsPlaceholder(
                    guild = activeGuild,
                    onOpenCreateOrJoinGuild = onOpenCreateOrJoinGuild,
                    modifier = modifier,
                )
            } else {
                ChannelTextStageView(
                    guild = activeGuild,
                    channel = channel,
                    uiState = uiState,
                    currentUserId = currentUserId,
                    isExpandedLayout = isExpandedLayout,
                    bottomInsetPadding = bottomInsetPadding,
                    onBackInCompact = onBackInCompact,
                    onOpenChannelMenu = onOpenChannelMenu,
                    onTogglePinnedDrawer = { controller.togglePinnedDrawer(activeGuild.guildId, channel.channelId) },
                    onSetSearchOpen = controller::setChannelSearchOpen,
                    onSearchKeywordChanged = { kw -> controller.searchInChannel(activeGuild.guildId, channel.channelId, kw) },
                    onToggleMemberRoster = { controller.toggleMemberRoster(isExpandedLayout) },
                    onDismissMemberRosterSheet = { controller.setMemberRosterSheetOpen(false) },
                    onSendTextMessage = { content, mentions ->
                        controller.sendChannelTextMessage(activeGuild.guildId, channel.channelId, content, mentions)
                    },
                    onSendActiveVoiceInviteToChannel = {
                        controller.sendVoiceInviteToChannel(
                            guildId = activeGuild.guildId,
                            targetTextChannelId = channel.channelId,
                            voiceChannelId = uiState.connectedVoiceChannelId,
                            voiceChannelName = uiState.connectedVoiceChannelName,
                        )
                    },
                    onJoinVoiceFromCard = { vcId -> onRequestJoinVoice(activeGuild.guildId, vcId) },
                    onToggleReaction = { msg, emoji ->
                        controller.toggleMessageReaction(activeGuild.guildId, channel.channelId, msg, emoji)
                    },
                    onReplyToMessage = { msg ->
                        controller.setReplyDraft(
                            ReplyDraftUi(
                                messageId = msg.messageId,
                                senderName = msg.displaySender,
                                preview = msg.content.take(60),
                            )
                        )
                    },
                    onClearReplyDraft = { controller.setReplyDraft(null) },
                    onTogglePinMessage = { msg ->
                        controller.togglePinMessage(activeGuild.guildId, channel.channelId, msg)
                    },
                    onDeleteMessage = { msg ->
                        controller.deleteChannelMessage(activeGuild.guildId, channel.channelId, msg.messageId)
                    },
                    onConsumePendingMention = controller::consumePendingMention,
                    onOpenGuildMemberMenu = { m -> onOpenGuildMemberMenu(activeGuild.guildId, m) },
                    modifier = modifier,
                )
            }
        }

        is GuildMainStageMode.VoiceStage -> {
            val voiceChannel = activeGuild.channels.firstOrNull { it.channelId == stage.channelId && it.isVoice }
            if (voiceChannel == null) {
                EmptyGuildChannelsPlaceholder(
                    guild = activeGuild,
                    onOpenCreateOrJoinGuild = onOpenCreateOrJoinGuild,
                    modifier = modifier,
                )
            } else {
                ChannelVoiceStageView(
                    guild = activeGuild,
                    voiceChannel = voiceChannel,
                    uiState = uiState,
                    roomState = roomState,
                    shareState = shareState,
                    camMirror = settings.camMirror,
                    isExpandedLayout = isExpandedLayout,
                    onBackInCompact = onBackInCompact,
                    onReturnToLastTextChannel = { controller.returnToLastTextChannel(activeGuild.guildId) },
                    onJoinThisVoiceChannel = { onRequestJoinVoice(activeGuild.guildId, voiceChannel.channelId) },
                    onStartScreenShare = onStartScreenShare,
                    onSendQuickVoiceInvite = {
                        val targetText = uiState.lastTextChannelByGuildId[activeGuild.guildId]
                            ?: activeGuild.channels.firstOrNull { it.isText }?.channelId
                        if (!targetText.isNullOrEmpty()) {
                            controller.sendVoiceInviteToChannel(
                                guildId = activeGuild.guildId,
                                targetTextChannelId = targetText,
                                voiceChannelId = voiceChannel.channelId,
                                voiceChannelName = voiceChannel.name,
                            )
                        }
                    },
                    onToggleSideChat = controller::toggleVoiceSideChat,
                    onSetAllMembersSheetOpen = controller::setVoiceAllMembersSheetOpen,
                    onSendSideChatMessage = { text ->
                        controller.sendChannelTextMessage(activeGuild.guildId, voiceChannel.channelId, text)
                    },
                    onOpenMemberMenu = { vm ->
                        onOpenVoiceStageMemberMenu(activeGuild.guildId, voiceChannel.channelId, vm)
                    },
                    onWatchStream = { uid ->
                        controller.watchVoiceMemberStream(activeGuild.guildId, voiceChannel.channelId, uid)
                    },
                    onStopWatchingStream = controller::stopWatchingVoiceStream,
                    onAttachVideoSurface = onAttachVideoSurface,
                    onResizeVideoSurface = onResizeVideoSurface,
                    onDetachVideoSurface = onDetachVideoSurface,
                    modifier = modifier.padding(bottom = bottomInsetPadding),
                )
            }
        }
    }
}

@Composable
private fun EmptyGuildChannelsPlaceholder(
    guild: GuildSnapshotUi,
    onOpenCreateOrJoinGuild: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette
    Box(
        modifier = modifier.fillMaxSize(),
        contentAlignment = Alignment.Center,
    ) {
        Column(
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(10.dp),
            modifier = Modifier.padding(24.dp),
        ) {
            Text(
                text = guild.name,
                color = p.text,
                fontWeight = FontWeight.ExtraBold,
                fontSize = 18.sp,
            )
            Text(
                text = tr(S.ch_empty_guild_hint),
                color = p.textSub,
                fontSize = 13.sp,
            )
            CohavoraPrimaryButton(
                text = tr(S.ch_create_or_join_server_btn),
                onClick = onOpenCreateOrJoinGuild,
            )
        }
    }
}
