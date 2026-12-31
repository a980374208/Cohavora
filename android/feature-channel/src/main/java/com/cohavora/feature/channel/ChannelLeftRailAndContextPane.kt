// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.channel

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.Login
import androidx.compose.material.icons.automirrored.rounded.VolumeOff
import androidx.compose.material.icons.automirrored.rounded.VolumeUp
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.CallEnd
import androidx.compose.material.icons.rounded.ChatBubble
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material.icons.rounded.ExpandLess
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.FiberManualRecord
import androidx.compose.material.icons.rounded.GraphicEq
import androidx.compose.material.icons.rounded.Headset
import androidx.compose.material.icons.rounded.HeadsetOff
import androidx.compose.material.icons.rounded.KeyboardArrowDown
import androidx.compose.material.icons.rounded.KeyboardArrowRight
import androidx.compose.material.icons.rounded.Menu
import androidx.compose.material.icons.rounded.Mic
import androidx.compose.material.icons.rounded.MicOff
import androidx.compose.material.icons.rounded.MoreHoriz
import androidx.compose.material.icons.rounded.NotificationsOff
import androidx.compose.material.icons.rounded.PersonAdd
import androidx.compose.material.icons.rounded.PictureInPictureAlt
import androidx.compose.material.icons.rounded.ScreenShare
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.Speed
import androidx.compose.material.icons.rounded.Star
import androidx.compose.material.icons.rounded.StopScreenShare
import androidx.compose.material.icons.rounded.Tag
import androidx.compose.material.icons.rounded.Videocam
import androidx.compose.material.icons.rounded.VideocamOff
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.role
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.AvatarCircle
import com.cohavora.core.designsystem.CohavoraTestTags
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.LocalAppLanguage
import com.cohavora.core.designsystem.tr
import com.cohavora.core.model.AudioRoute
import com.cohavora.core.model.ContactRequestUi
import com.cohavora.core.model.ContactUi
import com.cohavora.core.model.DmThreadUi
import com.cohavora.core.model.GuildChannelUi
import com.cohavora.core.model.GuildSnapshotUi
import com.cohavora.core.model.MeetingQosMetrics
import com.cohavora.core.model.PresenceStatus
import com.cohavora.core.model.ResolvedAppLanguage
import com.cohavora.core.model.VoiceInputActivationMode
import com.cohavora.core.model.VoiceMemberStateUi
import com.cohavora.kernel.GuildPolicyNative
import kotlinx.coroutines.delay

internal val OopzNeonGreen = Color(0xFF4ADE80)
internal val OopzNeonGreenStrong = Color(0xFF22C55E)
internal val OopzLiveRed = Color(0xFFEF4444)

/**
 * Returns a current wall-clock timestamp that stays stable while idle and automatically refreshes
 * as soon as the earliest finite future DND expiry in [muteUntilTimestamps] elapses.
 */
@Composable
internal fun rememberDndClockMs(muteUntilTimestamps: List<Long>): Long {
    var nowMs by remember { mutableLongStateOf(System.currentTimeMillis()) }
    val nextExpiryMs = remember(muteUntilTimestamps, nowMs) {
        var earliest = Long.MAX_VALUE
        for (ts in muteUntilTimestamps) {
            if (ts > nowMs && ts < earliest) {
                earliest = ts
            }
        }
        if (earliest == Long.MAX_VALUE) null else earliest
    }
    LaunchedEffect(muteUntilTimestamps, nextExpiryMs) {
        val realNow = System.currentTimeMillis()
        if (muteUntilTimestamps.any { it in (nowMs + 1)..realNow }) {
            nowMs = realNow
            return@LaunchedEffect
        }
        if (nextExpiryMs != null) {
            val waitMs = (nextExpiryMs - realNow).coerceAtLeast(0L) + 250L
            delay(waitMs)
            nowMs = System.currentTimeMillis()
        }
    }
    return nowMs
}

/**
 * Column 1: 60dp vertical navigation rail:
 * - Top pinned 42dp rounded-square Friends/DM entry with unread DM + friend request red badge & neon-green active rail bar;
 * - Horizontal divider;
 * - Scrollable LazyColumn of joined guilds with stable keys, active green bar, connected-voice green speaker badge,
 *   DND slashed-bell badge, unread red badge, and trailing `+` create/join server button;
 * - Bottom fixed current user avatar + online presence dot + Settings gear button (with pending-restart amber dot).
 */
@Composable
fun ChannelServerRail(
    navTarget: ChannelNavTarget,
    guilds: List<GuildSnapshotUi>,
    connectedGuildId: String,
    friendsUnreadBadgeCount: Int,
    currentUserInitials: String,
    currentUserPresence: PresenceStatus,
    needsWorkspaceModeRestart: Boolean,
    onSelectFriends: () -> Unit,
    onSelectGuild: (String) -> Unit,
    onLongPressGuild: (GuildSnapshotUi) -> Unit,
    onOpenCreateOrJoinGuild: () -> Unit,
    onOpenSettings: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette
    val guildMuteTimers = remember(guilds) { guilds.map { it.muteUntilMs } }
    val nowMs = rememberDndClockMs(guildMuteTimers)
    val friendsSelected = navTarget is ChannelNavTarget.FriendsAndDm

    Surface(
        modifier = modifier
            .width(60.dp)
            .fillMaxHeight(),
        color = if (p.isDark) Color(0xFF0A0E14) else p.surfaceAlt,
    ) {
        Row(modifier = Modifier.fillMaxSize()) {
            Column(
                modifier = Modifier
                    .weight(1f)
                    .fillMaxHeight()
                    .statusBarsPadding()
                    .navigationBarsPadding()
                    .padding(vertical = 10.dp),
                horizontalAlignment = Alignment.CenterHorizontally,
            ) {
                // Top-left pinned Friends / Direct Messages button (42.dp rounded square)
                RailSlotContainer(
                    isSelected = friendsSelected,
                    badgeCount = friendsUnreadBadgeCount,
                    modifier = Modifier.testTag(CohavoraTestTags.CHANNEL_RAIL_FRIENDS_BTN),
                    onClick = onSelectFriends,
                ) {
                    Box(
                        modifier = Modifier
                            .size(42.dp)
                            .clip(RoundedCornerShape(14.dp))
                            .background(
                                if (friendsSelected) OopzNeonGreen.copy(alpha = 0.20f)
                                else p.surface
                            )
                            .border(
                                width = if (friendsSelected) 1.5.dp else 1.dp,
                                color = if (friendsSelected) OopzNeonGreen else p.border,
                                shape = RoundedCornerShape(14.dp),
                            ),
                        contentAlignment = Alignment.Center,
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.ChatBubble,
                            contentDescription = tr(S.ch_rail_friends_cd),
                            tint = if (friendsSelected) OopzNeonGreen else p.textSub,
                            modifier = Modifier.size(20.dp),
                        )
                    }
                }

                Spacer(Modifier.height(8.dp))
                HorizontalDivider(
                    color = p.border,
                    modifier = Modifier.padding(horizontal = 12.dp),
                )
                Spacer(Modifier.height(8.dp))

                // Middle scrollable server list + trailing `+` button
                LazyColumn(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth(),
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.spacedBy(8.dp),
                    contentPadding = PaddingValues(vertical = 2.dp),
                ) {
                    items(items = guilds, key = { it.guildId }) { guild ->
                        val isSelected = (navTarget as? ChannelNavTarget.Guild)?.guildId == guild.guildId
                        val isVoiceHere = connectedGuildId == guild.guildId
                        val isDnd = GuildPolicyNative.isDndMutedAt(guild.muteUntilMs, nowMs)
                        val swatch = parseGuildHexColor(guild.iconColor)

                        RailSlotContainer(
                            isSelected = isSelected,
                            badgeCount = guild.unreadCount,
                            showVoiceSpeakerBadge = isVoiceHere,
                            showDndBadge = isDnd,
                            onClick = { onSelectGuild(guild.guildId) },
                            onLongClick = { onLongPressGuild(guild) },
                        ) {
                            Box(
                                modifier = Modifier
                                    .size(42.dp)
                                    .clip(RoundedCornerShape(if (isSelected) 13.dp else 16.dp))
                                    .background(swatch.copy(alpha = if (isSelected) 0.95f else 0.80f))
                                    .border(
                                        width = if (isSelected) 1.8.dp else 1.dp,
                                        color = if (isSelected) OopzNeonGreen else Color.White.copy(alpha = 0.16f),
                                        shape = RoundedCornerShape(if (isSelected) 13.dp else 16.dp),
                                    ),
                                contentAlignment = Alignment.Center,
                            ) {
                                Text(
                                    text = guild.displayIconText.take(2),
                                    color = Color.White,
                                    fontWeight = FontWeight.ExtraBold,
                                    fontSize = 14.sp,
                                    maxLines = 1,
                                )
                            }
                        }
                    }

                    item(key = "rail_add_server_btn") {
                        Box(
                            modifier = Modifier
                                .size(42.dp)
                                .clip(RoundedCornerShape(15.dp))
                                .background(p.surface)
                                .border(1.dp, OopzNeonGreen.copy(alpha = 0.45f), RoundedCornerShape(15.dp))
                                .clickable(onClick = onOpenCreateOrJoinGuild)
                                .testTag(CohavoraTestTags.CHANNEL_RAIL_ADD_GUILD_BTN),
                            contentAlignment = Alignment.Center,
                        ) {
                            Icon(
                                imageVector = Icons.Rounded.Add,
                                contentDescription = tr(S.ch_rail_add_server_cd),
                                tint = OopzNeonGreen,
                                modifier = Modifier.size(22.dp),
                            )
                        }
                    }
                }

                Spacer(Modifier.height(8.dp))
                HorizontalDivider(
                    color = p.border,
                    modifier = Modifier.padding(horizontal = 12.dp),
                )
                Spacer(Modifier.height(8.dp))

                // Settings gear button (with pending-restart dot when mode switch awaits restart)
                Box(
                    modifier = Modifier
                        .size(36.dp)
                        .clip(CircleShape)
                        .background(p.surface)
                        .clickable(onClick = onOpenSettings)
                        .testTag(CohavoraTestTags.CHANNEL_RAIL_SETTINGS_BTN),
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(
                        imageVector = Icons.Rounded.Settings,
                        contentDescription = tr(S.ch_rail_settings_cd),
                        tint = p.textSub,
                        modifier = Modifier.size(18.dp),
                    )
                    if (needsWorkspaceModeRestart) {
                        Box(
                            modifier = Modifier
                                .align(Alignment.TopEnd)
                                .padding(top = 3.dp, end = 3.dp)
                                .size(8.dp)
                                .clip(CircleShape)
                                .background(p.warning),
                        )
                    }
                }

                Spacer(Modifier.height(8.dp))

                // Bottom-left pinned current user avatar + online presence dot
                AvatarCircle(
                    initials = currentUserInitials,
                    backgroundColor = p.accent,
                    size = 38.dp,
                    status = currentUserPresence,
                )
            }

            Box(
                modifier = Modifier
                    .width(1.dp)
                    .fillMaxHeight()
                    .background(p.border),
            )
        }
    }
}

@OptIn(ExperimentalFoundationApi::class)
@Composable
private fun RailSlotContainer(
    isSelected: Boolean,
    badgeCount: Int = 0,
    showVoiceSpeakerBadge: Boolean = false,
    showDndBadge: Boolean = false,
    modifier: Modifier = Modifier,
    onClick: () -> Unit,
    onLongClick: (() -> Unit)? = null,
    content: @Composable () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    Box(
        modifier = modifier
            .fillMaxWidth()
            .height(46.dp)
            .combinedClickable(
                onClick = onClick,
                onLongClick = onLongClick,
            ),
        contentAlignment = Alignment.Center,
    ) {
        if (isSelected) {
            Box(
                modifier = Modifier
                    .align(Alignment.CenterStart)
                    .width(4.dp)
                    .height(26.dp)
                    .clip(RoundedCornerShape(topEnd = 4.dp, bottomEnd = 4.dp))
                    .background(OopzNeonGreen),
            )
        }
        Box(modifier = Modifier.size(44.dp), contentAlignment = Alignment.Center) {
            content()
            if (badgeCount > 0) {
                Box(
                    modifier = Modifier
                        .align(Alignment.TopEnd)
                        .clip(RoundedCornerShape(999.dp))
                        .background(OopzLiveRed)
                        .padding(horizontal = 4.5.dp, vertical = 0.5.dp),
                    contentAlignment = Alignment.Center,
                ) {
                    Text(
                        text = if (badgeCount > 99) "99+" else badgeCount.toString(),
                        color = Color.White,
                        fontSize = 9.sp,
                        fontWeight = FontWeight.Bold,
                        lineHeight = 11.sp,
                    )
                }
            }
            if (showVoiceSpeakerBadge) {
                Box(
                    modifier = Modifier
                        .align(Alignment.BottomEnd)
                        .size(16.dp)
                        .clip(CircleShape)
                        .background(OopzNeonGreenStrong)
                        .border(1.5.dp, p.bg, CircleShape),
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(
                        imageVector = Icons.AutoMirrored.Rounded.VolumeUp,
                        contentDescription = null,
                        tint = Color(0xFF052E16),
                        modifier = Modifier.size(10.dp),
                    )
                }
            }
            if (showDndBadge) {
                Box(
                    modifier = Modifier
                        .align(Alignment.BottomStart)
                        .size(15.dp)
                        .clip(CircleShape)
                        .background(p.surfaceAlt)
                        .border(1.dp, p.border, CircleShape),
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(
                        imageVector = Icons.Rounded.NotificationsOff,
                        contentDescription = null,
                        tint = p.textMuted,
                        modifier = Modifier.size(9.5.dp),
                    )
                }
            }
        }
    }
}

/**
 * Column 2: Context Sidebar (Friends/DM filters + DM threads OR Server Header + Flattened Channel Tree)
 * with optional docked [ThreeLayerVoiceConsole] at the bottom on expanded tablet layouts.
 */
@OptIn(ExperimentalFoundationApi::class)
@Composable
fun ChannelContextColumn(
    uiState: ChannelWorkspaceUiState,
    currentUserId: String,
    currentUserDisplayTag: String,
    contacts: List<ContactUi>,
    blockedContacts: List<ContactUi>,
    contactRequests: List<ContactRequestUi>,
    speakingUserIds: Set<String>,
    qosMetrics: MeetingQosMetrics,
    camEnabled: Boolean,
    showCameraButton: Boolean = false,
    screenShareActive: Boolean,
    localRecordingActive: Boolean,
    activeAudioRoute: AudioRoute,
    showDockedVoiceConsole: Boolean,
    onOpenQuickSearch: () -> Unit,
    onOpenAddFriend: () -> Unit,
    onSelectFriendFilter: (ChannelFriendFilter) -> Unit,
    onSelectDmThread: (DmThreadUi) -> Unit,
    onCopyGuildId: (String) -> Unit,
    onOpenGuildMenu: (GuildSnapshotUi) -> Unit,
    onToggleSectionCollapsed: (String) -> Unit,
    onOpenCreateChannel: (guildId: String, kind: String) -> Unit,
    onSelectTextChannel: (guildId: String, channelId: String) -> Unit,
    onSingleTapVoiceChannel: (channelId: String) -> Unit,
    onDoubleTapOrJoinVoiceChannel: (guildId: String, channelId: String) -> Unit,
    onOpenChannelMenu: (GuildChannelUi) -> Unit,
    onOpenVoiceMemberMenu: (guildId: String, channelId: String, member: VoiceMemberStateUi) -> Unit,
    onWatchLiveMember: (guildId: String, channelId: String, userId: String) -> Unit = { _, _, _ -> },
    onJumpToVoiceStage: () -> Unit,
    onDisconnectVoice: () -> Unit,
    onToggleScreenShare: () -> Unit,
    onToggleCamera: () -> Unit,
    onToggleLocalRecording: () -> Unit,
    onOpenAudioRoutePicker: () -> Unit,
    onToggleAiDenoise: () -> Unit,
    onToggleStatusOverlay: () -> Unit,
    onToggleLinkMonitor: () -> Unit,
    onSetVoiceInputMode: (VoiceInputActivationMode) -> Unit,
    onSetPttPressed: (Boolean) -> Unit,
    onToggleMicMute: () -> Unit,
    onToggleDeafen: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette
    val activeGuild = uiState.activeGuild
    val activeDndTimers = remember(activeGuild) {
        if (activeGuild == null) {
            emptyList()
        } else {
            buildList(activeGuild.channels.size + 1) {
                add(activeGuild.muteUntilMs)
                for (ch in activeGuild.channels) add(ch.muteUntilMs)
            }
        }
    }
    val nowMs = rememberDndClockMs(activeDndTimers)

    Surface(
        modifier = modifier.fillMaxHeight(),
        color = p.surface,
    ) {
        Row(modifier = Modifier.fillMaxSize()) {
            Column(
                modifier = Modifier
                    .weight(1f)
                    .fillMaxHeight()
                    .statusBarsPadding()
                    .then(if (showDockedVoiceConsole) Modifier.navigationBarsPadding() else Modifier),
            ) {
                if (activeGuild == null) {
                    // Friends / Direct Messages Context Column
                    FriendsContextContent(
                        uiState = uiState,
                        currentUserDisplayTag = currentUserDisplayTag,
                        contacts = contacts,
                        blockedContacts = blockedContacts,
                        contactRequests = contactRequests,
                        onOpenQuickSearch = onOpenQuickSearch,
                        onOpenAddFriend = onOpenAddFriend,
                        onSelectFriendFilter = onSelectFriendFilter,
                        onSelectDmThread = onSelectDmThread,
                        modifier = Modifier
                            .weight(1f)
                            .fillMaxWidth(),
                    )
                } else {
                    // Server Header + Flattened Channel Tree
                    val isGuildMuted = GuildPolicyNative.isDndMutedAt(activeGuild.muteUntilMs, nowMs)
                    val activeStage = uiState.activeGuildStage(activeGuild)
                    val treeNodes = remember(
                        activeGuild,
                        currentUserId,
                        activeStage,
                        uiState.isVoiceConnected,
                        uiState.connectedVoiceChannelId,
                        uiState.collapsedSections,
                        uiState.collapsedVoiceChannels,
                        speakingUserIds,
                        uiState.participantAudioPrefs,
                        nowMs,
                    ) {
                        buildFlattenedChannelTree(
                            guild = activeGuild,
                            currentUserId = currentUserId,
                            activeStage = activeStage,
                            connectedVoiceChannelId = if (uiState.isVoiceConnected) uiState.connectedVoiceChannelId else "",
                            collapsedSections = uiState.collapsedSections,
                            collapsedVoiceChannels = uiState.collapsedVoiceChannels,
                            speakingUserIds = speakingUserIds,
                            participantAudioPrefs = uiState.participantAudioPrefs,
                            nowMs = nowMs,
                        )
                    }

                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(horizontal = 12.dp, vertical = 10.dp),
                        verticalArrangement = Arrangement.spacedBy(6.dp),
                    ) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.SpaceBetween,
                        ) {
                            Row(
                                modifier = Modifier.weight(1f),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(6.dp),
                            ) {
                                Text(
                                    text = activeGuild.name,
                                    color = p.text,
                                    fontWeight = FontWeight.ExtraBold,
                                    fontSize = 15.5.sp,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis,
                                )
                                if (isGuildMuted) {
                                    Icon(
                                        imageVector = Icons.Rounded.NotificationsOff,
                                        contentDescription = tr(S.ch_dnd_muted_cd),
                                        tint = p.warning,
                                        modifier = Modifier.size(14.dp),
                                    )
                                }
                            }
                            Row(verticalAlignment = Alignment.CenterVertically) {
                                IconButton(
                                    onClick = onOpenQuickSearch,
                                    modifier = Modifier.size(30.dp),
                                ) {
                                    Icon(
                                        imageVector = Icons.Rounded.Search,
                                        contentDescription = tr(S.ch_quick_switcher_cd),
                                        tint = p.textSub,
                                        modifier = Modifier.size(17.dp),
                                    )
                                }
                                IconButton(
                                    onClick = { onOpenGuildMenu(activeGuild) },
                                    modifier = Modifier.size(30.dp),
                                ) {
                                    Icon(
                                        imageVector = Icons.Rounded.Menu,
                                        contentDescription = tr(S.ch_server_menu_cd),
                                        tint = p.text,
                                        modifier = Modifier.size(18.dp),
                                    )
                                }
                            }
                        }

                        // Clickable Server ID copy chip + region node badge
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(6.dp),
                        ) {
                            Row(
                                modifier = Modifier
                                    .clip(RoundedCornerShape(8.dp))
                                    .background(p.surfaceAlt)
                                    .clickable { onCopyGuildId(activeGuild.guildId) }
                                    .padding(horizontal = 7.dp, vertical = 3.dp),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(4.dp),
                            ) {
                                Text(
                                    text = "ID: ${activeGuild.guildId}",
                                    color = p.textSub,
                                    fontSize = 10.5.sp,
                                    fontFamily = FontFamily.Monospace,
                                    fontWeight = FontWeight.SemiBold,
                                )
                                Icon(
                                    imageVector = Icons.Rounded.ContentCopy,
                                    contentDescription = null,
                                    tint = p.textMuted,
                                    modifier = Modifier.size(11.dp),
                                )
                            }

                            Box(
                                modifier = Modifier
                                    .clip(RoundedCornerShape(8.dp))
                                    .background(OopzNeonGreen.copy(alpha = 0.14f))
                                    .padding(horizontal = 7.dp, vertical = 3.dp),
                            ) {
                                Text(
                                    text = activeGuild.regionTag.ifBlank { "cn-east" }.uppercase(),
                                    color = OopzNeonGreenStrong,
                                    fontSize = 10.sp,
                                    fontWeight = FontWeight.Bold,
                                )
                            }
                        }
                    }

                    HorizontalDivider(color = p.border)

                    LazyColumn(
                        modifier = Modifier
                            .weight(1f)
                            .fillMaxWidth(),
                        contentPadding = PaddingValues(horizontal = 8.dp, vertical = 8.dp),
                        verticalArrangement = Arrangement.spacedBy(3.dp),
                    ) {
                        items(items = treeNodes, key = { it.stableKey }) { node ->
                            when (node) {
                                is ChannelTreeNode.SectionHeader -> {
                                    ChannelSectionHeaderItem(
                                        node = node,
                                        onToggle = { onToggleSectionCollapsed(node.sectionId) },
                                        onCreate = { onOpenCreateChannel(activeGuild.guildId, node.kind) },
                                    )
                                }
                                is ChannelTreeNode.TextChannelRow -> {
                                    TextChannelTreeItem(
                                        row = node,
                                        onClick = { onSelectTextChannel(activeGuild.guildId, node.channel.channelId) },
                                        onOpenMenu = { onOpenChannelMenu(node.channel) },
                                    )
                                }
                                is ChannelTreeNode.VoiceChannelRow -> {
                                    VoiceChannelTreeItem(
                                        row = node,
                                        onSingleTap = { onSingleTapVoiceChannel(node.channel.channelId) },
                                        onDoubleTapOrQuickJoin = {
                                            onDoubleTapOrJoinVoiceChannel(activeGuild.guildId, node.channel.channelId)
                                        },
                                        onOpenMenu = { onOpenChannelMenu(node.channel) },
                                    )
                                }
                                is ChannelTreeNode.VoiceMemberRow -> {
                                    VoiceMemberTreeItem(
                                        row = node,
                                        onOpenMemberMenu = {
                                            onOpenVoiceMemberMenu(node.guildId, node.channelId, node.member)
                                        },
                                        onWatchLiveMember = {
                                            onWatchLiveMember(node.guildId, node.channelId, node.member.userId)
                                        },
                                    )
                                }
                            }
                        }
                    }
                }

                if (showDockedVoiceConsole) {
                    HorizontalDivider(color = p.border)
                    ThreeLayerVoiceConsole(
                        uiState = uiState,
                        qosMetrics = qosMetrics,
                        camEnabled = camEnabled,
                        showCameraButton = showCameraButton,
                        screenShareActive = screenShareActive,
                        localRecordingActive = localRecordingActive,
                        activeAudioRoute = activeAudioRoute,
                        onJumpToVoiceStage = onJumpToVoiceStage,
                        onDisconnectVoice = onDisconnectVoice,
                        onToggleScreenShare = onToggleScreenShare,
                        onToggleCamera = onToggleCamera,
                        onToggleLocalRecording = onToggleLocalRecording,
                        onOpenAudioRoutePicker = onOpenAudioRoutePicker,
                        onToggleAiDenoise = onToggleAiDenoise,
                        onToggleStatusOverlay = onToggleStatusOverlay,
                        onToggleLinkMonitor = onToggleLinkMonitor,
                        onSetVoiceInputMode = onSetVoiceInputMode,
                        onSetPttPressed = onSetPttPressed,
                        onToggleMicMute = onToggleMicMute,
                        onToggleDeafen = onToggleDeafen,
                    )
                }
            }

            Box(
                modifier = Modifier
                    .width(1.dp)
                    .fillMaxHeight()
                    .background(p.border),
            )
        }
    }
}

@Composable
private fun FriendsContextContent(
    uiState: ChannelWorkspaceUiState,
    currentUserDisplayTag: String,
    contacts: List<ContactUi>,
    blockedContacts: List<ContactUi>,
    contactRequests: List<ContactRequestUi>,
    onOpenQuickSearch: () -> Unit,
    onOpenAddFriend: () -> Unit,
    onSelectFriendFilter: (ChannelFriendFilter) -> Unit,
    onSelectDmThread: (DmThreadUi) -> Unit,
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette
    val onlineCount = remember(contacts) { contacts.count { !it.isBlocked && it.status != PresenceStatus.Offline } }
    val allCount = remember(contacts) { contacts.count { !it.isBlocked } }
    val intimateCount = remember(contacts) { contacts.count { !it.isBlocked && it.isIntimate } }
    val requestsCount = contactRequests.size
    val blockedCount = blockedContacts.size

    Column(modifier = modifier) {
        // Top `昵称#编号` + Quick Search bar
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 12.dp, vertical = 10.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Text(
                    text = currentUserDisplayTag,
                    color = p.text,
                    fontWeight = FontWeight.ExtraBold,
                    fontSize = 14.5.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f),
                )
                Row(
                    modifier = Modifier
                        .clip(RoundedCornerShape(10.dp))
                        .background(OopzNeonGreen.copy(alpha = 0.16f))
                        .clickable(onClick = onOpenAddFriend)
                        .padding(horizontal = 9.dp, vertical = 5.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    Icon(
                        imageVector = Icons.Rounded.PersonAdd,
                        contentDescription = null,
                        tint = OopzNeonGreenStrong,
                        modifier = Modifier.size(14.dp),
                    )
                    Text(
                        text = tr(S.ch_add_friend),
                        color = OopzNeonGreenStrong,
                        fontWeight = FontWeight.Bold,
                        fontSize = 11.5.sp,
                    )
                }
            }

            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(11.dp))
                    .background(p.surfaceAlt)
                    .border(1.dp, p.border, RoundedCornerShape(11.dp))
                    .clickable(onClick = onOpenQuickSearch)
                    .padding(horizontal = 10.dp, vertical = 7.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                Icon(
                    imageVector = Icons.Rounded.Search,
                    contentDescription = null,
                    tint = p.textMuted,
                    modifier = Modifier.size(15.dp),
                )
                Text(
                    text = tr(S.ch_search_placeholder),
                    color = p.textMuted,
                    fontSize = 12.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }

        HorizontalDivider(color = p.border)

        LazyColumn(
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth(),
            contentPadding = PaddingValues(horizontal = 8.dp, vertical = 8.dp),
            verticalArrangement = Arrangement.spacedBy(3.dp),
        ) {
            item(key = "friends_group_title") {
                Text(
                    text = tr(S.ch_friends_section_hdr),
                    color = p.textMuted,
                    fontSize = 11.sp,
                    fontWeight = FontWeight.Bold,
                    modifier = Modifier.padding(horizontal = 6.dp, vertical = 4.dp),
                )
            }

            val filterEntries = listOf(
                ChannelFriendFilter.ONLINE to onlineCount,
                ChannelFriendFilter.ALL to allCount,
                ChannelFriendFilter.INTIMATE to intimateCount,
                ChannelFriendFilter.REQUESTS to requestsCount,
                ChannelFriendFilter.BLOCKED to blockedCount,
            )

            items(items = filterEntries, key = { "filter_${it.first.name}" }) { (filter, count) ->
                val isSelected = uiState.friendsPaneMode is FriendsMainPaneMode.FriendCards &&
                    uiState.friendFilter == filter
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(10.dp))
                        .background(if (isSelected) p.accentSoft else Color.Transparent)
                        .clickable { onSelectFriendFilter(filter) }
                        .padding(horizontal = 10.dp, vertical = 8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    Text(
                        text = tr(filter.labelRef),
                        color = if (isSelected) p.accent else p.text,
                        fontWeight = if (isSelected) FontWeight.Bold else FontWeight.Medium,
                        fontSize = 13.sp,
                    )
                    val highlightDanger = filter == ChannelFriendFilter.REQUESTS && count > 0
                    Box(
                        modifier = Modifier
                            .clip(RoundedCornerShape(999.dp))
                            .background(
                                when {
                                    highlightDanger -> OopzLiveRed
                                    isSelected -> p.accent.copy(alpha = 0.2f)
                                    else -> p.surfaceAlt
                                }
                            )
                            .padding(horizontal = 7.dp, vertical = 1.5.dp),
                    ) {
                        Text(
                            text = count.toString(),
                            color = if (highlightDanger) Color.White else p.textSub,
                            fontSize = 11.sp,
                            fontWeight = FontWeight.Bold,
                        )
                    }
                }
            }

            item(key = "dm_group_divider") {
                Spacer(Modifier.height(8.dp))
                Text(
                    text = tr(S.ch_dm_section_hdr),
                    color = p.textMuted,
                    fontSize = 11.sp,
                    fontWeight = FontWeight.Bold,
                    modifier = Modifier.padding(horizontal = 6.dp, vertical = 4.dp),
                )
            }

            if (uiState.dmThreads.isEmpty()) {
                item(key = "dm_empty_hint") {
                    Text(
                        text = tr(S.ch_dm_empty_hint),
                        color = p.textMuted,
                        fontSize = 11.5.sp,
                        modifier = Modifier.padding(horizontal = 8.dp, vertical = 6.dp),
                    )
                }
            } else {
                items(items = uiState.dmThreads, key = { "dm_${it.threadId}" }) { thread ->
                    val activeDm = (uiState.friendsPaneMode as? FriendsMainPaneMode.DirectMessage)?.threadId == thread.threadId
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(11.dp))
                            .background(if (activeDm) p.accentSoft else Color.Transparent)
                            .clickable { onSelectDmThread(thread) }
                            .padding(horizontal = 8.dp, vertical = 7.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(9.dp),
                    ) {
                        AvatarCircle(
                            initials = thread.displayName.take(1).uppercase(),
                            backgroundColor = p.accent2,
                            size = 34.dp,
                            status = if (thread.online) PresenceStatus.Online else PresenceStatus.Offline,
                        )
                        Column(modifier = Modifier.weight(1f)) {
                            Row(
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(5.dp),
                            ) {
                                Text(
                                    text = thread.displayName,
                                    color = p.text,
                                    fontWeight = FontWeight.SemiBold,
                                    fontSize = 13.sp,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis,
                                    modifier = Modifier.weight(1f, fill = false),
                                )
                                if (thread.isSystem && thread.systemBadge.isNotBlank()) {
                                    Text(
                                        text = thread.systemBadge,
                                        color = p.accent,
                                        fontSize = 9.5.sp,
                                        fontWeight = FontWeight.Bold,
                                    )
                                }
                            }
                            if (thread.lastPreview.isNotBlank()) {
                                Text(
                                    text = thread.lastPreview,
                                    color = p.textSub,
                                    fontSize = 11.sp,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis,
                                )
                            }
                        }
                        if (thread.unreadCount > 0) {
                            Box(
                                modifier = Modifier
                                    .clip(RoundedCornerShape(999.dp))
                                    .background(OopzLiveRed)
                                    .padding(horizontal = 6.dp, vertical = 1.dp),
                            ) {
                                Text(
                                    text = if (thread.unreadCount > 99) "99+" else thread.unreadCount.toString(),
                                    color = Color.White,
                                    fontSize = 10.sp,
                                    fontWeight = FontWeight.Bold,
                                )
                            }
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun ChannelSectionHeaderItem(
    node: ChannelTreeNode.SectionHeader,
    onToggle: () -> Unit,
    onCreate: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(8.dp))
            .clickable(onClick = onToggle)
            .padding(start = 4.dp, end = 4.dp, top = 8.dp, bottom = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween,
    ) {
        Row(
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(3.dp),
            modifier = Modifier.weight(1f),
        ) {
            Icon(
                imageVector = if (node.collapsed) Icons.Rounded.KeyboardArrowRight else Icons.Rounded.KeyboardArrowDown,
                contentDescription = null,
                tint = p.textMuted,
                modifier = Modifier.size(15.dp),
            )
            Text(
                text = node.title,
                color = p.textMuted,
                fontSize = 11.5.sp,
                fontWeight = FontWeight.Bold,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
        }
        if (node.canCreate) {
            Box(
                modifier = Modifier
                    .size(22.dp)
                    .clip(RoundedCornerShape(6.dp))
                    .clickable(onClick = onCreate),
                contentAlignment = Alignment.Center,
            ) {
                Icon(
                    imageVector = Icons.Rounded.Add,
                    contentDescription = null,
                    tint = p.textSub,
                    modifier = Modifier.size(15.dp),
                )
            }
        }
    }
}

@OptIn(ExperimentalFoundationApi::class)
@Composable
private fun TextChannelTreeItem(
    row: ChannelTreeNode.TextChannelRow,
    onClick: () -> Unit,
    onOpenMenu: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val ch = row.channel
    val preview = ch.lastMsgPreview.ifBlank { ch.topic }

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(10.dp))
            .background(if (row.isSelected) p.accentSoft else Color.Transparent)
            .combinedClickable(
                onClick = onClick,
                onLongClick = onOpenMenu,
            )
            .padding(horizontal = 8.dp, vertical = 6.dp),
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(5.dp),
        ) {
            Icon(
                imageVector = Icons.Rounded.Tag,
                contentDescription = null,
                tint = if (row.isSelected) p.accent else p.textMuted,
                modifier = Modifier.size(15.dp),
            )
            Text(
                text = ch.name,
                color = if (row.isSelected) p.accent else if (ch.unreadCount > 0) p.text else p.textSub,
                fontWeight = if (row.isSelected || ch.unreadCount > 0) FontWeight.Bold else FontWeight.Medium,
                fontSize = 13.sp,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f),
            )
            if (ch.followed) {
                Icon(
                    imageVector = Icons.Rounded.Star,
                    contentDescription = null,
                    tint = p.warning,
                    modifier = Modifier.size(12.dp),
                )
            }
            if (row.isDndMuted) {
                Icon(
                    imageVector = Icons.Rounded.NotificationsOff,
                    contentDescription = null,
                    tint = p.textMuted,
                    modifier = Modifier.size(12.dp),
                )
            }
            if (ch.unreadCount > 0) {
                Box(
                    modifier = Modifier
                        .clip(RoundedCornerShape(999.dp))
                        .background(if (row.isDndMuted) p.textMuted else OopzLiveRed)
                        .padding(horizontal = 5.5.dp, vertical = 0.5.dp),
                ) {
                    Text(
                        text = if (ch.unreadCount > 99) "99+" else ch.unreadCount.toString(),
                        color = Color.White,
                        fontSize = 9.5.sp,
                        fontWeight = FontWeight.Bold,
                    )
                }
            }
            Box(
                modifier = Modifier
                    .size(20.dp)
                    .clip(CircleShape)
                    .clickable(onClick = onOpenMenu),
                contentAlignment = Alignment.Center,
            ) {
                Icon(
                    imageVector = Icons.Rounded.MoreHoriz,
                    contentDescription = null,
                    tint = p.textMuted,
                    modifier = Modifier.size(14.dp),
                )
            }
        }
        if (preview.isNotBlank()) {
            Text(
                text = preview,
                color = p.textMuted,
                fontSize = 11.sp,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.padding(start = 20.dp, top = 1.dp),
            )
        }
    }
}

/**
 * Voice channel row strictly adhering to the dual-gesture contract:
 * - Single tap collapses / expands the voice channel's nested member list;
 * - Double tap (or tapping the right quick-join button) invokes `/guild/join_voice` and opens the Stage!
 */
@OptIn(ExperimentalFoundationApi::class)
@Composable
private fun VoiceChannelTreeItem(
    row: ChannelTreeNode.VoiceChannelRow,
    onSingleTap: () -> Unit,
    onDoubleTapOrQuickJoin: () -> Unit,
    onOpenMenu: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val ch = row.channel
    val countFormatted = remember(row.activeMemberCount, ch.userLimit) {
        val activeStr = row.activeMemberCount.toString().padStart(2, '0')
        val limitStr = if (ch.userLimit > 0) ch.userLimit.toString().padStart(2, '0') else "50"
        "$activeStr/$limitStr"
    }

    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(10.dp))
            .background(
                when {
                    row.isConnectedHere -> OopzNeonGreen.copy(alpha = 0.15f)
                    row.isViewingStage -> p.accentSoft
                    else -> Color.Transparent
                }
            )
            .combinedClickable(
                onClick = onSingleTap,
                onDoubleClick = onDoubleTapOrQuickJoin,
                onLongClick = onOpenMenu,
            )
            .padding(horizontal = 8.dp, vertical = 7.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        Icon(
            imageVector = Icons.AutoMirrored.Rounded.VolumeUp,
            contentDescription = null,
            tint = if (row.isConnectedHere) OopzNeonGreenStrong else p.textSub,
            modifier = Modifier.size(15.dp),
        )
        Icon(
            imageVector = if (row.collapsed) Icons.Rounded.KeyboardArrowRight else Icons.Rounded.KeyboardArrowDown,
            contentDescription = null,
            tint = p.textMuted,
            modifier = Modifier.size(14.dp),
        )
        Text(
            text = ch.name,
            color = if (row.isConnectedHere) OopzNeonGreenStrong else p.text,
            fontWeight = if (row.isConnectedHere) FontWeight.Bold else FontWeight.SemiBold,
            fontSize = 13.sp,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.weight(1f),
        )
        if (row.hasLiveShare || row.activeMemberCount > 0) {
            Box(
                modifier = Modifier
                    .clip(RoundedCornerShape(5.dp))
                    .background(OopzNeonGreen.copy(alpha = 0.18f))
                    .padding(horizontal = 4.5.dp, vertical = 1.dp),
            ) {
                Text(
                    text = "LIVE",
                    color = OopzNeonGreenStrong,
                    fontSize = 9.sp,
                    fontWeight = FontWeight.ExtraBold,
                )
            }
        }
        Text(
            text = countFormatted,
            color = p.textMuted,
            fontSize = 10.5.sp,
            fontFamily = FontFamily.Monospace,
        )
        Box(
            modifier = Modifier
                .size(22.dp)
                .clip(RoundedCornerShape(6.dp))
                .background(
                    if (row.isConnectedHere) OopzNeonGreenStrong.copy(alpha = 0.22f) else p.surfaceAlt
                )
                .clickable(onClick = onDoubleTapOrQuickJoin),
            contentAlignment = Alignment.Center,
        ) {
            Icon(
                imageVector = Icons.AutoMirrored.Rounded.Login,
                contentDescription = tr(S.ch_join_voice_cd),
                tint = if (row.isConnectedHere) OopzNeonGreenStrong else p.textSub,
                modifier = Modifier.size(13.dp),
            )
        }
    }
}

/**
 * Nested live voice member row under a voice channel:
 * - Avatar with neon-green speaking ring;
 * - Red `直播` badge when screen sharing;
 * - CRITICAL: When BOTH mic-muted (`effectiveMicMuted`) AND deafened (`selfDeafened`),
 *   renders BOTH the MicOff icon AND HeadsetOff icon side-by-side!
 */
@OptIn(ExperimentalFoundationApi::class)
@Composable
private fun VoiceMemberTreeItem(
    row: ChannelTreeNode.VoiceMemberRow,
    onOpenMemberMenu: () -> Unit,
    onWatchLiveMember: () -> Unit = {},
) {
    val p = CohavoraThemeTokens.palette
    val m = row.member
    val avatarBg = parseGuildHexColor(m.avatarColor, p.accent)

    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(start = 22.dp)
            .clip(RoundedCornerShape(9.dp))
            .combinedClickable(
                onClick = {
                    if (m.screenSharing) {
                        onWatchLiveMember()
                    } else {
                        onOpenMemberMenu()
                    }
                },
                onLongClick = onOpenMemberMenu,
            )
            .padding(horizontal = 6.dp, vertical = 4.5.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(7.dp),
    ) {
        Box(
            modifier = Modifier
                .size(26.dp)
                .then(
                    if (row.isSpeaking) {
                        Modifier.border(2.dp, OopzNeonGreen, CircleShape)
                    } else {
                        Modifier
                    }
                )
                .padding(2.dp)
                .clip(CircleShape)
                .background(avatarBg),
            contentAlignment = Alignment.Center,
        ) {
            Text(
                text = m.displayName.take(1).uppercase(),
                color = Color.White,
                fontSize = 10.5.sp,
                fontWeight = FontWeight.Bold,
            )
        }

        Text(
            text = m.displayName,
            color = if (row.isSpeaking) OopzNeonGreenStrong else p.text,
            fontSize = 12.2.sp,
            fontWeight = if (row.isSpeaking) FontWeight.Bold else FontWeight.Normal,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.weight(1f),
        )

        if (row.localAudioPref.locallyMuted || row.localAudioPref.volumePercent != 100) {
            Text(
                text = if (row.localAudioPref.locallyMuted) "0%" else "${row.localAudioPref.volumePercent}%",
                color = p.warning,
                fontSize = 9.5.sp,
                fontWeight = FontWeight.Bold,
            )
        }

        if (m.screenSharing) {
            Box(
                modifier = Modifier
                    .clip(RoundedCornerShape(5.dp))
                    .background(OopzLiveRed)
                    .padding(horizontal = 4.5.dp, vertical = 1.dp),
            ) {
                Text(
                    text = tr(S.ch_live_badge),
                    color = Color.White,
                    fontSize = 9.sp,
                    fontWeight = FontWeight.Bold,
                )
            }
        }

        // Side-by-side mic-mute and deafen icons (both shown simultaneously when both states are active!)
        Row(
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(3.dp),
        ) {
            if (m.effectiveMicMuted) {
                Icon(
                    imageVector = Icons.Rounded.MicOff,
                    contentDescription = tr(S.ch_mic_muted_cd),
                    tint = p.danger,
                    modifier = Modifier.size(13.5.dp),
                )
            }
            if (m.selfDeafened) {
                Icon(
                    imageVector = Icons.Rounded.HeadsetOff,
                    contentDescription = tr(S.ch_deafened_cd),
                    tint = p.danger,
                    modifier = Modifier.size(13.5.dp),
                )
            }
        }
    }
}

/**
 * Bottom 3-Layer Voice Console:
 * - Layer 1: Node & RTT latency + AI Denoise / Status Floating Overlay / Link Monitor;
 * - Layer 2 (when voice connected): Active voice channel name (tap -> Stage) + Red Disconnect button;
 *   wide neon-green "屏幕共享" button + Camera / Local Recording / Audio Route buttons;
 * - Layer 3: Input mode (`语音感应` / `按住说话 PTT`) + Mic Mute + Deafen.
 */
@Composable
fun ThreeLayerVoiceConsole(
    uiState: ChannelWorkspaceUiState,
    qosMetrics: MeetingQosMetrics,
    camEnabled: Boolean,
    showCameraButton: Boolean = false,
    screenShareActive: Boolean,
    localRecordingActive: Boolean,
    activeAudioRoute: AudioRoute,
    onJumpToVoiceStage: () -> Unit,
    onDisconnectVoice: () -> Unit,
    onToggleScreenShare: () -> Unit,
    onToggleCamera: () -> Unit,
    onToggleLocalRecording: () -> Unit,
    onOpenAudioRoutePicker: () -> Unit,
    onToggleAiDenoise: () -> Unit,
    onToggleStatusOverlay: () -> Unit,
    onToggleLinkMonitor: () -> Unit,
    onSetVoiceInputMode: (VoiceInputActivationMode) -> Unit,
    onSetPttPressed: (Boolean) -> Unit,
    onToggleMicMute: () -> Unit,
    onToggleDeafen: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette
    val lang = LocalAppLanguage.current
    val rttMs = qosMetrics.rttMs.toInt().coerceAtLeast(0)
    val jitterMs = qosMetrics.jitterMs.toInt().coerceAtLeast(0)
    val upKbps = qosMetrics.uplinkKbps.coerceAtLeast(0)
    val downKbps = qosMetrics.downlinkKbps.coerceAtLeast(0)
    val rttColor = when {
        uiState.isVoiceConnecting && !uiState.isVoiceConnected -> p.warning
        !uiState.isVoiceConnected -> p.textMuted
        rttMs <= 80 -> OopzNeonGreenStrong
        rttMs <= 180 -> p.warning
        else -> p.danger
    }
    val regionLabel = (uiState.connectedVoiceRegionTag.takeIf { uiState.isVoiceConnected }
        ?: uiState.activeGuild?.regionTag
        ?: "cn-east").uppercase()
    val connectingLabel = if (lang == ResolvedAppLanguage.Chinese || lang == ResolvedAppLanguage.TraditionalChinese) {
        "连接中..."
    } else {
        "Connecting..."
    }
    val activeVoiceTitle = uiState.connectedVoiceChannelName
        .ifBlank { uiState.connectingVoiceChannelName }
        .ifBlank { tr(S.ch_voice_channel_fallback) }

    Column(
        modifier = modifier
            .fillMaxWidth()
            .background(p.surface)
            .padding(horizontal = 12.dp, vertical = 10.dp)
            .testTag(CohavoraTestTags.CHANNEL_VOICE_CONSOLE),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        // Layer 1: Node & RTT + AI Denoise / Status Floating Overlay / Link Monitor
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(5.dp),
            ) {
                Box(
                    modifier = Modifier
                        .size(12.dp)
                        .clip(CircleShape)
                        .background(rttColor.copy(alpha = 0.20f)),
                    contentAlignment = Alignment.Center,
                ) {
                    Box(
                        modifier = Modifier
                            .size(6.dp)
                            .clip(CircleShape)
                            .background(rttColor),
                    )
                }
                Text(
                    text = when {
                        uiState.isVoiceConnected -> "$regionLabel · ${rttMs}ms"
                        uiState.isVoiceConnecting -> "$regionLabel · $connectingLabel"
                        else -> regionLabel
                    },
                    color = p.textSub,
                    fontSize = 10.5.sp,
                    fontFamily = FontFamily.Monospace,
                    fontWeight = FontWeight.SemiBold,
                )
            }
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(4.dp),
            ) {
                MiniConsoleChip(
                    icon = Icons.Rounded.GraphicEq,
                    label = tr(S.ch_console_ai_ns),
                    active = uiState.aiDenoiseEnabled,
                    onClick = onToggleAiDenoise,
                )
                MiniConsoleChip(
                    icon = Icons.Rounded.PictureInPictureAlt,
                    label = tr(S.ch_console_hud),
                    active = uiState.statusFloatingOverlayEnabled,
                    onClick = onToggleStatusOverlay,
                )
                MiniConsoleChip(
                    icon = Icons.Rounded.Speed,
                    label = tr(S.ch_console_link),
                    active = uiState.linkMonitorExpanded,
                    onClick = onToggleLinkMonitor,
                )
            }
        }

        if (uiState.linkMonitorExpanded) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(10.dp))
                    .background(p.surfaceAlt)
                    .border(1.dp, p.border, RoundedCornerShape(10.dp))
                    .padding(horizontal = 10.dp, vertical = 6.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Text(
                    text = "RTT ${rttMs}ms · Jitter ${jitterMs}ms",
                    color = p.textSub,
                    fontSize = 10.sp,
                    fontFamily = FontFamily.Monospace,
                )
                Text(
                    text = "↑${upKbps} / ↓${downKbps} kbps",
                    color = p.textSub,
                    fontSize = 10.sp,
                    fontFamily = FontFamily.Monospace,
                )
            }
        }

        // Layer 2: Shown when connected or connecting to a voice channel
        if (uiState.isVoiceConnected || uiState.isVoiceConnecting) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(14.dp))
                    .background(p.surfaceAlt)
                    .border(1.dp, p.border, RoundedCornerShape(14.dp))
                    .padding(10.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    Row(
                        modifier = Modifier
                            .weight(1f)
                            .clip(RoundedCornerShape(8.dp))
                            .clickable(enabled = uiState.isVoiceConnected, onClick = onJumpToVoiceStage)
                            .padding(vertical = 2.dp, horizontal = 2.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(7.dp),
                    ) {
                        Box(
                            modifier = Modifier
                                .size(24.dp)
                                .clip(CircleShape)
                                .background(OopzNeonGreenStrong.copy(alpha = 0.16f)),
                            contentAlignment = Alignment.Center,
                        ) {
                            Icon(
                                imageVector = Icons.AutoMirrored.Rounded.VolumeUp,
                                contentDescription = null,
                                tint = OopzNeonGreenStrong,
                                modifier = Modifier.size(14.dp),
                            )
                        }
                        Column {
                            Text(
                                text = activeVoiceTitle,
                                color = p.text,
                                fontWeight = FontWeight.SemiBold,
                                fontSize = 13.sp,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                            Text(
                                text = if (uiState.isVoiceConnected) {
                                    tr(S.ch_console_tap_voice_stage)
                                } else {
                                    connectingLabel
                                },
                                color = p.textMuted,
                                fontSize = 10.sp,
                            )
                        }
                    }

                    Box(
                        modifier = Modifier
                            .size(32.dp)
                            .clip(CircleShape)
                            .background(p.dangerSoft)
                            .clickable(onClick = onDisconnectVoice)
                            .testTag(CohavoraTestTags.CHANNEL_VOICE_DISCONNECT_BTN),
                        contentAlignment = Alignment.Center,
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.CallEnd,
                            contentDescription = tr(S.ch_console_disconnect_cd),
                            tint = OopzLiveRed,
                            modifier = Modifier.size(16.dp),
                        )
                    }
                }

                // Screen Share action + Camera / Local Recording / Audio Route
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    Row(
                        modifier = Modifier
                            .weight(1f)
                            .height(34.dp)
                            .clip(RoundedCornerShape(10.dp))
                            .background(if (screenShareActive) p.danger else OopzNeonGreenStrong)
                            .clickable(enabled = uiState.isVoiceConnected, onClick = onToggleScreenShare)
                            .testTag(CohavoraTestTags.CHANNEL_VOICE_SHARE_BTN)
                            .padding(horizontal = 10.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.Center,
                    ) {
                        Icon(
                            imageVector = if (screenShareActive) Icons.Rounded.StopScreenShare else Icons.Rounded.ScreenShare,
                            contentDescription = null,
                            tint = if (screenShareActive) Color.White else Color(0xFF042F16),
                            modifier = Modifier.size(15.dp),
                        )
                        Spacer(Modifier.width(5.dp))
                        Text(
                            text = if (screenShareActive) {
                                tr(S.ch_console_stop_share)
                            } else {
                                tr(S.ch_console_screen_share)
                            },
                            color = if (screenShareActive) Color.White else Color(0xFF042F16),
                            fontWeight = FontWeight.Bold,
                            fontSize = 12.sp,
                            maxLines = 1,
                        )
                    }

                    if (showCameraButton) {
                        ConsoleIconSquareButton(
                            icon = if (camEnabled) Icons.Rounded.Videocam else Icons.Rounded.VideocamOff,
                            active = camEnabled,
                            contentDescription = tr(S.ch_console_camera_cd),
                            onClick = onToggleCamera,
                        )
                    }
                    ConsoleIconSquareButton(
                        icon = Icons.Rounded.FiberManualRecord,
                        active = localRecordingActive,
                        activeTint = OopzLiveRed,
                        contentDescription = tr(S.ch_console_record_cd),
                        onClick = onToggleLocalRecording,
                    )
                    ConsoleIconSquareButton(
                        icon = if (activeAudioRoute == AudioRoute.Earpiece) {
                            Icons.AutoMirrored.Rounded.VolumeOff
                        } else {
                            Icons.AutoMirrored.Rounded.VolumeUp
                        },
                        active = activeAudioRoute != AudioRoute.SystemDefault,
                        contentDescription = tr(S.ch_console_audio_route_cd),
                        onClick = onOpenAudioRoutePicker,
                    )
                }
            }
        }

        // Layer 3: Input mode (Voice Activity / PTT) + Mic Mute + Deafen
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            val isPtt = uiState.voiceInputMode == VoiceInputActivationMode.PUSH_TO_TALK
            Row(
                modifier = Modifier
                    .weight(1f)
                    .height(34.dp)
                    .clip(RoundedCornerShape(10.dp))
                    .background(p.surfaceAlt)
                    .border(1.dp, p.border, RoundedCornerShape(10.dp))
                    .clickable {
                        val next = if (isPtt) {
                            VoiceInputActivationMode.VOICE_ACTIVITY
                        } else {
                            VoiceInputActivationMode.PUSH_TO_TALK
                        }
                        onSetVoiceInputMode(next)
                    }
                    .padding(horizontal = 10.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Text(
                    text = tr(uiState.voiceInputMode.labelRef),
                    color = if (isPtt) p.accent else p.text,
                    fontSize = 11.5.sp,
                    fontWeight = FontWeight.SemiBold,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                Icon(
                    imageVector = Icons.Rounded.ExpandMore,
                    contentDescription = null,
                    tint = p.textMuted,
                    modifier = Modifier.size(15.dp),
                )
            }

            val preferenceMuted = uiState.voiceAudioState.selfMuted || uiState.voiceAudioState.selfDeafened
            val micMuted = if (uiState.voiceSessionKey != null) uiState.effectiveMicMuted else preferenceMuted
            val mutedLabel = tr(S.ch_mic_muted_cd)
            Box(
                modifier = Modifier
                    .size(34.dp)
                    .clip(CircleShape)
                    .background(if (preferenceMuted) p.dangerSoft else p.surfaceAlt)
                    .border(1.dp, if (preferenceMuted) p.danger.copy(alpha = 0.35f) else p.border, CircleShape)
                    .clickable(onClick = onToggleMicMute)
                    .semantics {
                        selected = preferenceMuted
                        if (micMuted) stateDescription = mutedLabel
                    }
                    .testTag(CohavoraTestTags.CHANNEL_VOICE_MIC_BTN),
                contentAlignment = Alignment.Center,
            ) {
                Icon(
                    imageVector = if (micMuted) Icons.Rounded.MicOff else Icons.Rounded.Mic,
                    contentDescription = tr(S.ch_console_toggle_mic_cd),
                    tint = if (micMuted) p.danger else p.text,
                    modifier = Modifier.size(17.dp),
                )
            }

            val deafened = uiState.voiceAudioState.selfDeafened
            Box(
                modifier = Modifier
                    .size(34.dp)
                    .clip(CircleShape)
                    .background(if (deafened) p.dangerSoft else p.surfaceAlt)
                    .border(1.dp, if (deafened) p.danger.copy(alpha = 0.35f) else p.border, CircleShape)
                    .clickable(onClick = onToggleDeafen)
                    .testTag(CohavoraTestTags.CHANNEL_VOICE_DEAFEN_BTN),
                contentAlignment = Alignment.Center,
            ) {
                Icon(
                    imageVector = if (deafened) Icons.Rounded.HeadsetOff else Icons.Rounded.Headset,
                    contentDescription = tr(S.ch_console_toggle_deafen_cd),
                    tint = if (deafened) p.danger else p.textSub,
                    modifier = Modifier.size(17.dp),
                )
            }
        }

        if (uiState.voiceInputMode == VoiceInputActivationMode.PUSH_TO_TALK && uiState.isVoiceConnected) {
            val transmitting = uiState.pttHolding && !uiState.effectiveMicMuted
            val pttState = tr(if (transmitting) S.ch_ptt_speaking else S.ch_mic_muted_cd)
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(34.dp)
                    .clip(RoundedCornerShape(10.dp))
                    .background(
                        if (uiState.pttHolding) OopzNeonGreenStrong else p.accentSoft
                    )
                    .semantics {
                        role = Role.Button
                        selected = uiState.pttHolding
                        stateDescription = pttState
                    }
                    .pointerInput(uiState.voiceSessionKey) {
                        detectTapGestures(
                            onPress = {
                                onSetPttPressed(true)
                                try {
                                    tryAwaitRelease()
                                } finally {
                                    onSetPttPressed(false)
                                }
                            }
                        )
                    },
                contentAlignment = Alignment.Center,
            ) {
                Text(
                    text = if (transmitting) {
                        tr(S.ch_ptt_speaking)
                    } else {
                        tr(S.ch_ptt_hold_to_talk)
                    },
                    color = if (uiState.pttHolding) Color(0xFF042F16) else p.accent,
                    fontWeight = FontWeight.Bold,
                    fontSize = 12.sp,
                )
            }
        }
    }
}

/**
 * Sleek floating bottom pill voice capsule shown on compact phones ONLY while connected/connecting to voice.
 */
@Composable
fun CompactMiniVoicePodBar(
    uiState: ChannelWorkspaceUiState,
    rttMs: Int,
    onExpandConsole: () -> Unit,
    onJumpToVoiceStage: () -> Unit,
    onToggleMicMute: () -> Unit,
    onToggleDeafen: () -> Unit,
    onDisconnectVoice: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette
    val lang = LocalAppLanguage.current
    val micMuted = uiState.effectiveMicMuted
    val deafened = uiState.voiceAudioState.selfDeafened
    val isConnectingOnly = uiState.isVoiceConnecting && !uiState.isVoiceConnected
    val channelTitle = uiState.connectedVoiceChannelName
        .ifBlank { uiState.connectingVoiceChannelName }
        .ifBlank { tr(S.ch_voice_channel_fallback) }
    val subtitleText = if (isConnectingOnly) {
        if (lang == ResolvedAppLanguage.Chinese || lang == ResolvedAppLanguage.TraditionalChinese) {
            "连接中..."
        } else {
            "Connecting..."
        }
    } else {
        "${uiState.connectedVoiceRegionTag.uppercase()} · ${rttMs}ms"
    }
    val statusDotColor = if (isConnectingOnly) p.warning else OopzNeonGreenStrong

    Surface(
        modifier = modifier
            .fillMaxWidth()
            .navigationBarsPadding()
            .padding(start = 14.dp, end = 14.dp, bottom = 10.dp),
        shape = RoundedCornerShape(22.dp),
        color = p.surface.copy(alpha = 0.96f),
        border = BorderStroke(1.dp, p.border),
        shadowElevation = 6.dp,
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 12.dp, vertical = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Row(
                modifier = Modifier
                    .weight(1f)
                    .clip(RoundedCornerShape(14.dp))
                    .clickable {
                        if (uiState.isVoiceConnected) onJumpToVoiceStage() else onExpandConsole()
                    }
                    .padding(vertical = 2.dp, horizontal = 2.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(9.dp),
            ) {
                Box(
                    modifier = Modifier
                        .size(18.dp)
                        .clip(CircleShape)
                        .background(statusDotColor.copy(alpha = 0.18f)),
                    contentAlignment = Alignment.Center,
                ) {
                    Box(
                        modifier = Modifier
                            .size(8.dp)
                            .clip(CircleShape)
                            .background(statusDotColor),
                    )
                }
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = channelTitle,
                        color = p.text,
                        fontWeight = FontWeight.SemiBold,
                        fontSize = 13.sp,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                    Text(
                        text = subtitleText,
                        color = p.textMuted,
                        fontSize = 10.5.sp,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
            }

            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                Box(
                    modifier = Modifier
                        .size(34.dp)
                        .clip(CircleShape)
                        .background(if (micMuted) p.dangerSoft else p.surfaceAlt)
                        .clickable(onClick = onToggleMicMute)
                        .testTag(CohavoraTestTags.CHANNEL_VOICE_MIC_BTN),
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(
                        imageVector = if (micMuted) Icons.Rounded.MicOff else Icons.Rounded.Mic,
                        contentDescription = tr(S.ch_console_toggle_mic_cd),
                        tint = if (micMuted) p.danger else p.text,
                        modifier = Modifier.size(17.dp),
                    )
                }
                Box(
                    modifier = Modifier
                        .size(34.dp)
                        .clip(CircleShape)
                        .background(if (deafened) p.dangerSoft else p.surfaceAlt)
                        .clickable(onClick = onToggleDeafen)
                        .testTag(CohavoraTestTags.CHANNEL_VOICE_DEAFEN_BTN),
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(
                        imageVector = if (deafened) Icons.Rounded.HeadsetOff else Icons.Rounded.Headset,
                        contentDescription = tr(S.ch_console_toggle_deafen_cd),
                        tint = if (deafened) p.danger else p.textSub,
                        modifier = Modifier.size(17.dp),
                    )
                }
                Box(
                    modifier = Modifier
                        .size(34.dp)
                        .clip(CircleShape)
                        .background(p.surfaceAlt)
                        .clickable(onClick = onExpandConsole),
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(
                        imageVector = Icons.Rounded.ExpandLess,
                        contentDescription = tr(S.ch_mini_pod_expand_cd),
                        tint = p.textSub,
                        modifier = Modifier.size(18.dp),
                    )
                }
                Box(
                    modifier = Modifier
                        .size(34.dp)
                        .clip(CircleShape)
                        .background(p.dangerSoft)
                        .clickable(onClick = onDisconnectVoice)
                        .testTag(CohavoraTestTags.CHANNEL_VOICE_DISCONNECT_BTN),
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(
                        imageVector = Icons.Rounded.CallEnd,
                        contentDescription = tr(S.ch_console_disconnect_cd),
                        tint = OopzLiveRed,
                        modifier = Modifier.size(17.dp),
                    )
                }
            }
        }
    }
}

@Composable
private fun MiniConsoleChip(
    icon: ImageVector,
    label: String,
    active: Boolean,
    onClick: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = Modifier
            .clip(RoundedCornerShape(7.dp))
            .background(if (active) p.accentSoft else p.surface)
            .border(1.dp, if (active) p.accent.copy(alpha = 0.5f) else p.border, RoundedCornerShape(7.dp))
            .clickable(onClick = onClick)
            .padding(horizontal = 5.5.dp, vertical = 2.5.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(2.5.dp),
    ) {
        Icon(
            imageVector = icon,
            contentDescription = null,
            tint = if (active) p.accent else p.textMuted,
            modifier = Modifier.size(11.dp),
        )
        Text(
            text = label,
            color = if (active) p.accent else p.textSub,
            fontSize = 9.5.sp,
            fontWeight = FontWeight.SemiBold,
        )
    }
}

@Composable
private fun ConsoleIconSquareButton(
    icon: ImageVector,
    active: Boolean,
    contentDescription: String,
    activeTint: Color? = null,
    onClick: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val resolvedTint = if (active) (activeTint ?: p.accent) else p.textSub
    Box(
        modifier = Modifier
            .size(34.dp)
            .clip(RoundedCornerShape(9.dp))
            .background(if (active) resolvedTint.copy(alpha = 0.16f) else p.surfaceAlt)
            .border(1.dp, if (active) resolvedTint.copy(alpha = 0.45f) else p.border, RoundedCornerShape(9.dp))
            .clickable(onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        Icon(
            imageVector = icon,
            contentDescription = contentDescription,
            tint = resolvedTint,
            modifier = Modifier.size(16.dp),
        )
    }
}
