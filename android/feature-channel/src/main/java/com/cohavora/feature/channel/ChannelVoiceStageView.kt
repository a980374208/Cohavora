// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.channel

import android.view.Surface
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.automirrored.rounded.Chat
import androidx.compose.material.icons.automirrored.rounded.Send
import androidx.compose.material.icons.automirrored.rounded.VolumeUp
import androidx.compose.material.icons.rounded.ChevronLeft
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.ExpandLess
import androidx.compose.material.icons.rounded.Group
import androidx.compose.material.icons.rounded.HeadsetOff
import androidx.compose.material.icons.rounded.MicOff
import androidx.compose.material.icons.rounded.PersonAdd
import androidx.compose.material.icons.rounded.ScreenShare
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.CohavoraPrimaryButton
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.ShareInteractionMode
import com.cohavora.core.designsystem.ZoomableShareViewportContainer
import com.cohavora.core.designsystem.tr
import com.cohavora.core.media.MeetingRoomEngine
import com.cohavora.core.media.NativeVideoSurfaceView
import com.cohavora.core.model.ChannelMessageUi
import com.cohavora.core.model.GuildChannelUi
import com.cohavora.core.model.GuildSnapshotUi
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.core.model.ScreenShareSessionState
import com.cohavora.core.model.VoiceMemberStateUi

/**
 * Figure 2: Voice & Screen-Share Stage Layout:
 * - Pure audio state (no active screen share and no camera enabled): renders centered Dual Hero Cards
 *   (Members Avatar Stack Card + Purple-Blue Quick Invite / Start Screen Share Card) and STRICTLY
 *   avoids mounting any [NativeVideoSurfaceView] rendering surface!
 * - Video / Screen-share state: mounts [NativeVideoSurfaceView] inside [ZoomableShareViewportContainer],
 *   horizontal participant strip cards, bottom-left `< # 上次文字频道` quick-return capsule,
 *   `▲ 全部成员` drawer, and right/drawer Voice Channel Side-Chat.
 */
@OptIn(ExperimentalMaterial3Api::class, ExperimentalLayoutApi::class)
@Composable
fun ChannelVoiceStageView(
    guild: GuildSnapshotUi,
    voiceChannel: GuildChannelUi,
    uiState: ChannelWorkspaceUiState,
    roomState: MeetingRoomUiState,
    shareState: ScreenShareSessionState,
    camMirror: Boolean,
    isExpandedLayout: Boolean,
    onBackInCompact: (() -> Unit)?,
    onReturnToLastTextChannel: () -> Unit,
    onJoinThisVoiceChannel: () -> Unit,
    onStartScreenShare: () -> Unit,
    onSendQuickVoiceInvite: () -> Unit,
    onToggleSideChat: () -> Unit,
    onSetAllMembersSheetOpen: (Boolean) -> Unit,
    onSendSideChatMessage: (String) -> Unit,
    onOpenMemberMenu: (VoiceMemberStateUi) -> Unit,
    onWatchStream: (String) -> Unit = {},
    onStopWatchingStream: () -> Unit = {},
    onAttachVideoSurface: (String, Surface, Int, Int) -> Unit,
    onResizeVideoSurface: (String, Int, Int) -> Unit,
    onDetachVideoSurface: (String, Surface?, () -> Unit) -> Unit,
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette
    val isConnectedToThisChannel = uiState.isVoiceConnected && uiState.connectedGuildId == guild.guildId &&
        uiState.connectedVoiceChannelId == voiceChannel.channelId

    val voiceMembers = remember(guild.voiceStates, voiceChannel.channelId) {
        guild.voiceStates.filter { it.channelId == voiceChannel.channelId }.sortedBy { it.joinedAtMs }
    }
    val speakingIds = remember(roomState.participants) {
        roomState.participants.filter { it.speaking }.mapTo(HashSet()) { it.identity }
    }

    val remoteShareTrackKey = roomState.activeScreenShareTrackKey?.takeIf { it.isNotBlank() }
    val remoteVideoParticipants = remember(roomState.participants) {
        roomState.participants.filter { !it.isLocal && (it.screenShareActive || it.videoEnabled) }
    }
    val localCamTrackKey = if (isConnectedToThisChannel && roomState.camEnabled) {
        MeetingRoomEngine.LOCAL_CAMERA_KEY
    } else null

    val watchedUid = uiState.watchedStreamUserId.trim()
    val localIdentity = roomState.participants.firstOrNull { it.isLocal }?.identity.orEmpty()
    val watchingLocalShare = isConnectedToThisChannel && shareState.active &&
        watchedUid.isNotEmpty() && (localIdentity.isEmpty() || watchedUid == localIdentity)

    val primaryTrackKey: String? = remember(
        isConnectedToThisChannel,
        watchedUid,
        localIdentity,
        remoteShareTrackKey,
        remoteVideoParticipants,
        localCamTrackKey,
    ) {
        if (!isConnectedToThisChannel || watchedUid.isEmpty()) {
            null
        } else if (localIdentity.isNotEmpty() && watchedUid == localIdentity) {
            localCamTrackKey
        } else {
            val part = remoteVideoParticipants.firstOrNull { it.identity == watchedUid }
            when {
                part?.screenShareActive == true -> part.screenShareTrackKey ?: part.videoTrackKey ?: remoteShareTrackKey
                part?.videoEnabled == true -> part.cameraTrackKey ?: part.videoTrackKey
                else -> null
            }
        }
    }
    val hasAnyVideoOrShare = isConnectedToThisChannel && (primaryTrackKey != null || watchingLocalShare)
    val availableStreamMembers = remember(voiceMembers, remoteVideoParticipants, shareState.active, localIdentity) {
        voiceMembers.filter { m ->
            m.screenSharing || m.cameraOn ||
                remoteVideoParticipants.any { it.identity == m.userId } ||
                (shareState.active && localIdentity.isNotEmpty() && m.userId == localIdentity)
        }
    }

    val lastTextChannel = remember(guild.channels, uiState.lastTextChannelByGuildId, guild.guildId) {
        val targetId = uiState.lastTextChannelByGuildId[guild.guildId]
        guild.channels.firstOrNull { it.channelId == targetId && it.isText }
            ?: guild.channels.firstOrNull { it.isText }
    }
    val sideChatMessages = uiState.channelMessages[voiceChannel.channelId].orEmpty()

    Box(
        modifier = modifier
            .fillMaxSize()
            .background(p.stageBg),
    ) {
        Row(modifier = Modifier.fillMaxSize()) {
            Column(
                modifier = Modifier
                    .weight(1f)
                    .fillMaxHeight()
                    .statusBarsPadding(),
            ) {
                // Stage Top Header Bar
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 14.dp, vertical = 10.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        modifier = Modifier.weight(1f),
                    ) {
                        if (onBackInCompact != null) {
                            IconButton(onClick = onBackInCompact, modifier = Modifier.size(32.dp)) {
                                Icon(
                                    imageVector = Icons.AutoMirrored.Rounded.ArrowBack,
                                    contentDescription = tr(S.ch_back_channel_list_cd),
                                    tint = Color.White,
                                    modifier = Modifier.size(20.dp),
                                )
                            }
                        }
                        Icon(
                            imageVector = Icons.AutoMirrored.Rounded.VolumeUp,
                            contentDescription = null,
                            tint = OopzNeonGreen,
                            modifier = Modifier.size(19.dp),
                        )
                        Text(
                            text = voiceChannel.name,
                            color = Color.White,
                            fontWeight = FontWeight.ExtraBold,
                            fontSize = 16.sp,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(6.dp))
                                .background(OopzNeonGreen.copy(alpha = 0.18f))
                                .padding(horizontal = 6.dp, vertical = 2.dp),
                        ) {
                            Text(
                                text = "${voiceChannel.bitrateKbps.coerceAtLeast(64)}kbps",
                                color = OopzNeonGreen,
                                fontSize = 10.sp,
                                fontFamily = FontFamily.Monospace,
                                fontWeight = FontWeight.Bold,
                            )
                        }
                    }

                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        if (!isConnectedToThisChannel) {
                            CohavoraPrimaryButton(
                                text = tr(S.ch_join_voice_now_btn),
                                height = 34.dp,
                                onClick = onJoinThisVoiceChannel,
                            )
                        }
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(10.dp))
                                .background(
                                    if (uiState.voiceSideChatOpen) OopzNeonGreen.copy(alpha = 0.22f)
                                    else Color.White.copy(alpha = 0.10f)
                                )
                                .clickable(onClick = onToggleSideChat)
                                .padding(horizontal = 10.dp, vertical = 6.dp),
                        ) {
                            Row(
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(5.dp),
                            ) {
                                Icon(
                                    imageVector = Icons.AutoMirrored.Rounded.Chat,
                                    contentDescription = null,
                                    tint = if (uiState.voiceSideChatOpen) OopzNeonGreen else Color.White,
                                    modifier = Modifier.size(15.dp),
                                )
                                Text(
                                    text = tr(S.ch_room_chat_btn),
                                    color = if (uiState.voiceSideChatOpen) OopzNeonGreen else Color.White,
                                    fontSize = 12.sp,
                                    fontWeight = FontWeight.SemiBold,
                                )
                            }
                        }
                    }
                }

                // Main Stage Body: Pure Audio Dual Hero Cards vs Video/Screen-Share Viewport
                Box(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth()
                        .padding(horizontal = 14.dp, vertical = 6.dp),
                    contentAlignment = Alignment.Center,
                ) {
                    if (!hasAnyVideoOrShare) {
                        // PURE VOICE STATE: Strictly NO NativeVideoSurfaceView mounted!
                        Column(
                            modifier = Modifier.fillMaxSize(),
                            verticalArrangement = Arrangement.Center,
                            horizontalAlignment = Alignment.CenterHorizontally,
                        ) {
                            PureVoiceDualHeroCards(
                                voiceChannel = voiceChannel,
                                voiceMembers = voiceMembers,
                                speakingIds = speakingIds,
                                isConnectedHere = isConnectedToThisChannel,
                                onJoinVoice = onJoinThisVoiceChannel,
                                onStartScreenShare = onStartScreenShare,
                                onSendQuickInvite = onSendQuickVoiceInvite,
                                onOpenMemberMenu = onOpenMemberMenu,
                            )
                            if (availableStreamMembers.isNotEmpty()) {
                                Spacer(Modifier.height(12.dp))
                                LazyRow(
                                    modifier = Modifier.fillMaxWidth(),
                                    horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.CenterHorizontally),
                                    contentPadding = PaddingValues(horizontal = 4.dp),
                                ) {
                                    items(items = availableStreamMembers, key = { "watch_${it.userId}" }) { member ->
                                        val isSpeaking = member.userId in speakingIds && !member.effectiveMicMuted
                                        StageParticipantStripCard(
                                            member = member,
                                            isSpeaking = isSpeaking,
                                            isFocused = false,
                                            watchActionLabel = tr(S.ch_watch_stream_btn),
                                            onClick = { onWatchStream(member.userId) },
                                        )
                                    }
                                }
                            }
                        }
                    } else {
                        // VIDEO / SCREEN-SHARE ACTIVE STATE
                        Column(
                            modifier = Modifier.fillMaxSize(),
                            verticalArrangement = Arrangement.spacedBy(10.dp),
                        ) {
                            Box(
                                modifier = Modifier
                                    .weight(1f)
                                    .fillMaxWidth()
                                    .clip(RoundedCornerShape(18.dp))
                                    .background(Color(0xFF0B1018))
                                    .border(1.dp, Color.White.copy(alpha = 0.14f), RoundedCornerShape(18.dp)),
                            ) {
                                if (primaryTrackKey != null) {
                                    val isLocalCam = primaryTrackKey == MeetingRoomEngine.LOCAL_CAMERA_KEY
                                    val isScreenShareTrack = primaryTrackKey == remoteShareTrackKey ||
                                        remoteVideoParticipants.any { it.screenShareTrackKey == primaryTrackKey }
                                    val aspect = when {
                                        isLocalCam -> roomState.localCameraAspectRatio
                                        isScreenShareTrack -> roomState.remoteVideoSizes[primaryTrackKey]?.takeIf { it.isValid }?.aspectRatio
                                            ?: roomState.activeScreenShareSize?.takeIf { it.isValid }?.aspectRatio
                                        else -> roomState.remoteVideoSizes[primaryTrackKey]?.takeIf { it.isValid }?.aspectRatio
                                    }
                                    ZoomableShareViewportContainer(
                                        contentAspectRatio = aspect,
                                        interactionMode = ShareInteractionMode.Viewing,
                                        resetKey = primaryTrackKey,
                                        modifier = Modifier.fillMaxSize(),
                                        videoContent = {
                                            NativeVideoSurfaceView(
                                                trackKey = primaryTrackKey,
                                                cameraPreviewGeometry = if (isLocalCam) roomState.localCameraGeometry else null,
                                                mirrorHorizontal = isLocalCam && camMirror && roomState.frontCamera,
                                                onSurfaceAvailable = onAttachVideoSurface,
                                                onSurfaceResized = onResizeVideoSurface,
                                                onSurfaceDestroyed = onDetachVideoSurface,
                                                modifier = Modifier.fillMaxSize(),
                                            )
                                        },
                                    )
                                } else if (shareState.active) {
                                    // Local user is sharing their own screen and no remote video is selected
                                    Column(
                                        modifier = Modifier
                                            .align(Alignment.Center)
                                            .padding(24.dp),
                                        horizontalAlignment = Alignment.CenterHorizontally,
                                        verticalArrangement = Arrangement.spacedBy(8.dp),
                                    ) {
                                        Icon(
                                            imageVector = Icons.Rounded.ScreenShare,
                                            contentDescription = null,
                                            tint = OopzNeonGreen,
                                            modifier = Modifier.size(36.dp),
                                        )
                                        Text(
                                            text = tr(S.ch_sharing_screen_stage_hint),
                                            color = Color.White,
                                            fontWeight = FontWeight.Bold,
                                            fontSize = 15.sp,
                                        )
                                    }
                                }

                                Box(
                                    modifier = Modifier
                                        .align(Alignment.TopEnd)
                                        .padding(10.dp)
                                        .clip(RoundedCornerShape(999.dp))
                                        .background(Color(0xCC0F172A))
                                        .border(1.dp, Color.White.copy(alpha = 0.22f), RoundedCornerShape(999.dp))
                                        .clickable(onClick = onStopWatchingStream)
                                        .padding(horizontal = 12.dp, vertical = 6.dp),
                                ) {
                                    Text(
                                        text = tr(S.ch_stop_watching_btn),
                                        color = Color.White,
                                        fontSize = 11.5.sp,
                                        fontWeight = FontWeight.Bold,
                                    )
                                }
                            }

                            // Horizontal Participant Cards Strip
                            LazyRow(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.spacedBy(8.dp),
                                contentPadding = PaddingValues(horizontal = 2.dp),
                            ) {
                                items(items = voiceMembers, key = { "strip_${it.userId}" }) { member ->
                                    val enginePart = roomState.participants.firstOrNull { it.identity == member.userId }
                                    val hasStream = member.screenSharing || member.cameraOn ||
                                        enginePart?.screenShareActive == true ||
                                        enginePart?.videoEnabled == true ||
                                        (enginePart?.isLocal == true && (roomState.camEnabled || shareState.active))
                                    val isFocused = watchedUid == member.userId
                                    val isSpeaking = member.userId in speakingIds && !member.effectiveMicMuted
                                    StageParticipantStripCard(
                                        member = member,
                                        isSpeaking = isSpeaking,
                                        isFocused = isFocused,
                                        watchActionLabel = when {
                                            isFocused -> tr(S.ch_stop_watching_btn)
                                            hasStream -> tr(S.ch_watch_stream_btn)
                                            else -> null
                                        },
                                        onClick = {
                                            if (isFocused) {
                                                onStopWatchingStream()
                                            } else if (hasStream) {
                                                onWatchStream(member.userId)
                                            } else {
                                                onOpenMemberMenu(member)
                                            }
                                        },
                                    )
                                }
                            }
                        }
                    }

                    // Optional Status Floating HUD Overlay Pill
                    if (uiState.statusFloatingOverlayEnabled && uiState.isVoiceConnected) {
                        Row(
                            modifier = Modifier
                                .align(Alignment.TopEnd)
                                .padding(8.dp)
                                .clip(RoundedCornerShape(999.dp))
                                .background(Color(0xD90F172A))
                                .border(1.dp, OopzNeonGreen.copy(alpha = 0.45f), RoundedCornerShape(999.dp))
                                .padding(horizontal = 10.dp, vertical = 5.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(6.dp),
                        ) {
                            Box(
                                modifier = Modifier
                                    .size(7.dp)
                                    .clip(CircleShape)
                                    .background(OopzNeonGreen),
                            )
                            val hudRtt = roomState.qosMetrics.rttMs.toInt().coerceAtLeast(0)
                            Text(
                                text = "${uiState.connectedVoiceChannelName} · ${hudRtt}ms · ${voiceMembers.size}P",
                                color = Color.White,
                                fontSize = 11.sp,
                                fontFamily = FontFamily.Monospace,
                                fontWeight = FontWeight.SemiBold,
                            )
                        }
                    }
                }

                // Stage Bottom Bar: Bottom-left `< # 上次文字频道` capsule + `▲ 全部成员` drawer trigger
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 14.dp, vertical = 10.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    if (lastTextChannel != null) {
                        Row(
                            modifier = Modifier
                                .clip(RoundedCornerShape(999.dp))
                                .background(Color.White.copy(alpha = 0.11f))
                                .border(1.dp, Color.White.copy(alpha = 0.18f), RoundedCornerShape(999.dp))
                                .clickable(onClick = onReturnToLastTextChannel)
                                .padding(horizontal = 12.dp, vertical = 7.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(4.dp),
                        ) {
                            Icon(
                                imageVector = Icons.Rounded.ChevronLeft,
                                contentDescription = null,
                                tint = Color.White,
                                modifier = Modifier.size(16.dp),
                            )
                            Text(
                                text = "# ${lastTextChannel.name}",
                                color = Color.White,
                                fontWeight = FontWeight.SemiBold,
                                fontSize = 12.5.sp,
                                maxLines = 1,
                            )
                        }
                    } else {
                        Spacer(Modifier.width(4.dp))
                    }

                    Row(
                        modifier = Modifier
                            .clip(RoundedCornerShape(999.dp))
                            .background(Color.White.copy(alpha = 0.11f))
                            .border(1.dp, Color.White.copy(alpha = 0.18f), RoundedCornerShape(999.dp))
                            .clickable { onSetAllMembersSheetOpen(true) }
                            .padding(horizontal = 12.dp, vertical = 7.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(5.dp),
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.ExpandLess,
                            contentDescription = null,
                            tint = OopzNeonGreen,
                            modifier = Modifier.size(16.dp),
                        )
                        Text(
                            text = tr(S.ch_all_members_count, voiceMembers.size),
                            color = Color.White,
                            fontWeight = FontWeight.SemiBold,
                            fontSize = 12.5.sp,
                        )
                    }
                }
            }

            // Expanded Tablet Right-hand Voice Channel Temporary Side Chat
            if (isExpandedLayout && uiState.voiceSideChatOpen) {
                VoiceRoomSideChatPane(
                    channelName = voiceChannel.name,
                    messages = sideChatMessages,
                    onClose = onToggleSideChat,
                    onSend = onSendSideChatMessage,
                    modifier = Modifier
                        .width(268.dp)
                        .fillMaxHeight(),
                )
            }
        }
    }

    // Compact Phone Voice Side-Chat Bottom Sheet
    if (!isExpandedLayout && uiState.voiceSideChatOpen) {
        ModalBottomSheet(
            onDismissRequest = onToggleSideChat,
            containerColor = p.surface,
        ) {
            VoiceRoomSideChatPane(
                channelName = voiceChannel.name,
                messages = sideChatMessages,
                onClose = onToggleSideChat,
                onSend = onSendSideChatMessage,
                modifier = Modifier
                    .fillMaxWidth()
                    .height(440.dp),
            )
        }
    }

    // `▲ 全部成员` Voice Members Bottom Drawer
    if (uiState.voiceAllMembersSheetOpen) {
        ModalBottomSheet(
            onDismissRequest = { onSetAllMembersSheetOpen(false) },
            containerColor = p.surface,
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 16.dp, vertical = 8.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                    ) {
                        Icon(Icons.Rounded.Group, contentDescription = null, tint = p.accent, modifier = Modifier.size(19.dp))
                        Text(
                            text = "${voiceChannel.name} · ${voiceMembers.size}",
                            color = p.text,
                            fontWeight = FontWeight.Bold,
                            fontSize = 16.sp,
                        )
                    }
                    IconButton(onClick = { onSetAllMembersSheetOpen(false) }) {
                        Icon(Icons.Rounded.Close, contentDescription = null, tint = p.textSub)
                    }
                }
                LazyColumn(
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(300.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    items(items = voiceMembers, key = { "drawer_vm_${it.userId}" }) { member ->
                        val isSpeaking = member.userId in speakingIds && !member.effectiveMicMuted
                        Surface(
                            modifier = Modifier
                                .fillMaxWidth()
                                .clip(RoundedCornerShape(12.dp))
                                .clickable {
                                    onSetAllMembersSheetOpen(false)
                                    onOpenMemberMenu(member)
                                },
                            shape = RoundedCornerShape(12.dp),
                            color = p.surfaceAlt,
                        ) {
                            Row(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .padding(horizontal = 12.dp, vertical = 10.dp),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(10.dp),
                            ) {
                                Box(
                                    modifier = Modifier
                                        .size(34.dp)
                                        .then(if (isSpeaking) Modifier.border(2.dp, OopzNeonGreen, CircleShape) else Modifier)
                                        .padding(2.dp)
                                        .clip(CircleShape)
                                        .background(parseGuildHexColor(member.avatarColor, p.accent)),
                                    contentAlignment = Alignment.Center,
                                ) {
                                    Text(
                                        text = member.displayName.take(1).uppercase(),
                                        color = Color.White,
                                        fontWeight = FontWeight.Bold,
                                        fontSize = 13.sp,
                                    )
                                }
                                Column(modifier = Modifier.weight(1f)) {
                                    Text(member.displayName, color = p.text, fontWeight = FontWeight.SemiBold, fontSize = 13.5.sp)
                                    if (member.roleBadge.isNotBlank()) {
                                        Text(member.roleBadge, color = p.accent, fontSize = 11.sp)
                                    }
                                }
                                if (member.screenSharing) {
                                    Box(
                                        modifier = Modifier
                                            .clip(RoundedCornerShape(5.dp))
                                            .background(OopzLiveRed)
                                            .padding(horizontal = 5.dp, vertical = 1.5.dp),
                                    ) {
                                        Text(
                                            text = tr(S.ch_live_badge),
                                            color = Color.White,
                                            fontSize = 9.5.sp,
                                            fontWeight = FontWeight.Bold,
                                        )
                                    }
                                }
                                if (member.effectiveMicMuted) {
                                    Icon(Icons.Rounded.MicOff, contentDescription = null, tint = p.danger, modifier = Modifier.size(16.dp))
                                }
                                if (member.selfDeafened) {
                                    Icon(Icons.Rounded.HeadsetOff, contentDescription = null, tint = p.danger, modifier = Modifier.size(16.dp))
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun PureVoiceDualHeroCards(
    voiceChannel: GuildChannelUi,
    voiceMembers: List<VoiceMemberStateUi>,
    speakingIds: Set<String>,
    isConnectedHere: Boolean,
    onJoinVoice: () -> Unit,
    onStartScreenShare: () -> Unit,
    onSendQuickInvite: () -> Unit,
    onOpenMemberMenu: (VoiceMemberStateUi) -> Unit,
) {
    FlowRow(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(14.dp, Alignment.CenterHorizontally),
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        // Card 1: Member Avatar Stack Hero Card
        Surface(
            modifier = Modifier
                .widthIn(min = 260.dp, max = 380.dp)
                .fillMaxWidth(0.48f),
            shape = RoundedCornerShape(22.dp),
            color = Color(0xFF141C27),
            border = BorderStroke(1.dp, Color.White.copy(alpha = 0.12f)),
        ) {
            Column(
                modifier = Modifier.padding(20.dp),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(14.dp),
            ) {
                Text(
                    text = tr(S.ch_in_voice_hero_title, voiceMembers.size),
                    color = OopzNeonGreen,
                    fontWeight = FontWeight.Bold,
                    fontSize = 13.sp,
                )

                if (voiceMembers.isEmpty()) {
                    Text(
                        text = tr(S.ch_voice_empty_hero_hint),
                        color = Color(0xFF94A3B8),
                        fontSize = 13.sp,
                    )
                } else {
                    FlowRow(
                        horizontalArrangement = Arrangement.spacedBy(10.dp, Alignment.CenterHorizontally),
                        verticalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        voiceMembers.take(8).forEach { member ->
                            val speaking = member.userId in speakingIds && !member.effectiveMicMuted
                            Column(
                                modifier = Modifier
                                    .clip(RoundedCornerShape(12.dp))
                                    .clickable { onOpenMemberMenu(member) }
                                    .padding(6.dp),
                                horizontalAlignment = Alignment.CenterHorizontally,
                                verticalArrangement = Arrangement.spacedBy(4.dp),
                            ) {
                                Box(
                                    modifier = Modifier
                                        .size(50.dp)
                                        .then(
                                            if (speaking) Modifier.border(2.5.dp, OopzNeonGreen, CircleShape)
                                            else Modifier.border(1.dp, Color.White.copy(alpha = 0.18f), CircleShape)
                                        )
                                        .padding(3.dp)
                                        .clip(CircleShape)
                                        .background(parseGuildHexColor(member.avatarColor)),
                                    contentAlignment = Alignment.Center,
                                ) {
                                    Text(
                                        text = member.displayName.take(1).uppercase(),
                                        color = Color.White,
                                        fontWeight = FontWeight.ExtraBold,
                                        fontSize = 18.sp,
                                    )
                                }
                                Row(
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(2.dp),
                                ) {
                                    Text(
                                        text = member.displayName.take(8),
                                        color = Color.White,
                                        fontSize = 11.5.sp,
                                        maxLines = 1,
                                    )
                                    if (member.effectiveMicMuted) {
                                        Icon(Icons.Rounded.MicOff, contentDescription = null, tint = OopzLiveRed, modifier = Modifier.size(11.dp))
                                    }
                                    if (member.selfDeafened) {
                                        Icon(Icons.Rounded.HeadsetOff, contentDescription = null, tint = OopzLiveRed, modifier = Modifier.size(11.dp))
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // Card 2: Purple-Blue Gradient Quick Invite & Start Screen Share Hero Card
        Box(
            modifier = Modifier
                .widthIn(min = 260.dp, max = 380.dp)
                .fillMaxWidth(0.48f)
                .clip(RoundedCornerShape(22.dp))
                .background(
                    Brush.linearGradient(
                        colors = listOf(Color(0xFF4338CA), Color(0xFF6D28D9), Color(0xFF2563EB))
                    )
                )
                .border(1.dp, Color.White.copy(alpha = 0.22f), RoundedCornerShape(22.dp))
                .padding(20.dp),
        ) {
            Column(
                verticalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Text(
                    text = tr(S.ch_hero_hd_share_title),
                    color = Color.White,
                    fontWeight = FontWeight.ExtraBold,
                    fontSize = 16.sp,
                )
                Text(
                    text = tr(S.ch_hero_hd_share_desc),
                    color = Color.White.copy(alpha = 0.86f),
                    fontSize = 12.5.sp,
                    lineHeight = 18.sp,
                )

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    Row(
                        modifier = Modifier
                            .weight(1f)
                            .height(38.dp)
                            .clip(RoundedCornerShape(11.dp))
                            .background(Color.White.copy(alpha = 0.18f))
                            .clickable(onClick = onSendQuickInvite)
                            .padding(horizontal = 10.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.Center,
                    ) {
                        Icon(Icons.Rounded.PersonAdd, contentDescription = null, tint = Color.White, modifier = Modifier.size(15.dp))
                        Spacer(Modifier.width(5.dp))
                        Text(
                            text = tr(S.ch_hero_invite_btn),
                            color = Color.White,
                            fontWeight = FontWeight.Bold,
                            fontSize = 12.5.sp,
                        )
                    }

                    Row(
                        modifier = Modifier
                            .weight(1f)
                            .height(38.dp)
                            .clip(RoundedCornerShape(11.dp))
                            .background(OopzNeonGreenStrong)
                            .clickable {
                                if (isConnectedHere) onStartScreenShare() else onJoinVoice()
                            }
                            .padding(horizontal = 10.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.Center,
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.ScreenShare,
                            contentDescription = null,
                            tint = Color(0xFF042F16),
                            modifier = Modifier.size(15.dp),
                        )
                        Spacer(Modifier.width(5.dp))
                        Text(
                            text = if (isConnectedHere) {
                                tr(S.ch_hero_share_btn)
                            } else {
                                tr(S.ch_hero_join_channel_btn)
                            },
                            color = Color(0xFF042F16),
                            fontWeight = FontWeight.ExtraBold,
                            fontSize = 12.5.sp,
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun StageParticipantStripCard(
    member: VoiceMemberStateUi,
    isSpeaking: Boolean,
    isFocused: Boolean,
    watchActionLabel: String? = null,
    onClick: () -> Unit,
) {
    Surface(
        modifier = Modifier
            .width(128.dp)
            .height(if (watchActionLabel != null) 88.dp else 68.dp)
            .clip(RoundedCornerShape(14.dp))
            .clickable(onClick = onClick),
        shape = RoundedCornerShape(14.dp),
        color = Color(0xFF17202D),
        border = BorderStroke(
            width = if (isFocused || isSpeaking) 1.8.dp else 1.dp,
            color = when {
                isSpeaking -> OopzNeonGreen
                isFocused -> Color(0xFF58B4FF)
                else -> Color.White.copy(alpha = 0.14f)
            }
        ),
    ) {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .padding(8.dp),
            verticalArrangement = Arrangement.SpaceBetween,
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Box(
                    modifier = Modifier
                        .size(26.dp)
                        .clip(CircleShape)
                        .background(parseGuildHexColor(member.avatarColor)),
                    contentAlignment = Alignment.Center,
                ) {
                    Text(
                        text = member.displayName.take(1).uppercase(),
                        color = Color.White,
                        fontWeight = FontWeight.Bold,
                        fontSize = 11.sp,
                    )
                }
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(2.dp),
                ) {
                    if (member.screenSharing) {
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(4.dp))
                                .background(OopzLiveRed)
                                .padding(horizontal = 4.dp, vertical = 0.5.dp),
                        ) {
                            Text(
                                text = tr(S.ch_live_badge),
                                color = Color.White,
                                fontSize = 8.5.sp,
                                fontWeight = FontWeight.Bold,
                            )
                        }
                    }
                    if (member.effectiveMicMuted) {
                        Icon(Icons.Rounded.MicOff, contentDescription = null, tint = OopzLiveRed, modifier = Modifier.size(12.dp))
                    }
                    if (member.selfDeafened) {
                        Icon(Icons.Rounded.HeadsetOff, contentDescription = null, tint = OopzLiveRed, modifier = Modifier.size(12.dp))
                    }
                }
            }
            Text(
                text = member.displayName,
                color = Color.White,
                fontSize = 11.5.sp,
                fontWeight = FontWeight.SemiBold,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
            if (watchActionLabel != null) {
                Box(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(999.dp))
                        .background(if (isFocused) Color.White.copy(alpha = 0.14f) else OopzNeonGreen)
                        .padding(vertical = 2.dp),
                    contentAlignment = Alignment.Center,
                ) {
                    Text(
                        text = watchActionLabel,
                        color = if (isFocused) Color.White else Color(0xFF042F16),
                        fontSize = 10.sp,
                        fontWeight = FontWeight.Bold,
                        maxLines = 1,
                    )
                }
            }
        }
    }
}

@Composable
private fun VoiceRoomSideChatPane(
    channelName: String,
    messages: List<ChannelMessageUi>,
    onClose: () -> Unit,
    onSend: (String) -> Unit,
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette
    var draft by rememberSaveable(channelName) { mutableStateOf("") }

    Surface(
        modifier = modifier,
        color = p.surface,
    ) {
        Column(modifier = Modifier.fillMaxSize()) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 12.dp, vertical = 10.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = tr(S.ch_voice_room_chat_title),
                        color = p.text,
                        fontWeight = FontWeight.Bold,
                        fontSize = 14.sp,
                    )
                    Text(
                        text = channelName,
                        color = p.textSub,
                        fontSize = 11.sp,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
                IconButton(onClick = onClose, modifier = Modifier.size(28.dp)) {
                    Icon(Icons.Rounded.Close, contentDescription = null, tint = p.textSub, modifier = Modifier.size(17.dp))
                }
            }
            HorizontalDivider(color = p.border)

            LazyColumn(
                modifier = Modifier
                    .weight(1f)
                    .fillMaxWidth(),
                contentPadding = PaddingValues(12.dp),
                verticalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                items(items = messages, key = { "vchat_${it.messageId}" }) { msg ->
                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(10.dp))
                            .background(p.surfaceAlt)
                            .padding(8.dp),
                    ) {
                        Text(
                            text = msg.displaySender,
                            color = p.accent,
                            fontWeight = FontWeight.Bold,
                            fontSize = 11.5.sp,
                        )
                        Spacer(Modifier.height(2.dp))
                        when {
                            msg.kind.equals("sticker", ignoreCase = true) -> {
                                ChannelStickerBadgeCard(stickerKey = msg.content)
                            }
                            msg.kind.equals("image", ignoreCase = true) -> {
                                val resolvedImageUrl = msg.imageUrl.ifBlank { msg.content }
                                ChannelImageAttachmentCard(
                                    imageUrl = resolvedImageUrl,
                                    imageWidth = msg.imageWidth,
                                    imageHeight = msg.imageHeight,
                                    caption = if (msg.imageUrl.isNotBlank()) msg.content else "",
                                )
                            }
                            else -> {
                                Text(
                                    text = msg.content,
                                    color = p.text,
                                    fontSize = 12.5.sp,
                                )
                            }
                        }
                    }
                }
            }

            HorizontalDivider(color = p.border)
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(8.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                OutlinedTextField(
                    value = draft,
                    onValueChange = { draft = it },
                    modifier = Modifier.weight(1f),
                    placeholder = {
                        Text(
                            text = tr(S.ch_voice_room_chat_placeholder),
                            fontSize = 12.sp,
                        )
                    },
                    singleLine = true,
                    shape = RoundedCornerShape(14.dp),
                    colors = OutlinedTextFieldDefaults.colors(
                        focusedBorderColor = p.accent,
                        unfocusedBorderColor = p.border,
                    ),
                )
                IconButton(
                    onClick = {
                        val text = draft.trim()
                        if (text.isNotEmpty()) {
                            onSend(text)
                            draft = ""
                        }
                    },
                ) {
                    Icon(
                        imageVector = Icons.AutoMirrored.Rounded.Send,
                        contentDescription = null,
                        tint = p.accent,
                    )
                }
            }
        }
    }
}
