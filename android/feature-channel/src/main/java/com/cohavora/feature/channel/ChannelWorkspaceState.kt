// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.channel

import androidx.compose.ui.graphics.Color
import com.cohavora.core.model.AppStringRef
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.ChannelMessageUi
import com.cohavora.core.model.DmMessageUi
import com.cohavora.core.model.DmThreadUi
import com.cohavora.core.model.GuildChannelUi
import com.cohavora.core.model.GuildMemberUi
import com.cohavora.core.model.GuildPermissions
import com.cohavora.core.model.GuildSnapshotUi
import com.cohavora.core.model.ParticipantLocalAudioPref
import com.cohavora.core.model.RoomSessionKey
import com.cohavora.core.model.VoiceInputActivationMode
import com.cohavora.core.model.VoiceMemberStateUi
import com.cohavora.core.model.VoiceSelfAudioStateUi
import com.cohavora.kernel.GuildPolicyNative

sealed interface ChannelNavTarget {
    data object FriendsAndDm : ChannelNavTarget
    data class Guild(val guildId: String) : ChannelNavTarget
}

enum class ChannelFriendFilter {
    ONLINE,
    ALL,
    INTIMATE,
    REQUESTS,
    BLOCKED;

    val labelRef: AppStringRef
        get() = when (this) {
            ONLINE -> S.ch_filter_online
            ALL -> S.ch_filter_all
            INTIMATE -> S.ch_filter_intimate
            REQUESTS -> S.ch_filter_requests
            BLOCKED -> S.ch_filter_blocked
        }

    val label: String
        get() = AppStrings.get(labelRef)
}

sealed interface FriendsMainPaneMode {
    data object FriendCards : FriendsMainPaneMode
    data class DirectMessage(val threadId: String) : FriendsMainPaneMode
}

sealed interface GuildMainStageMode {
    data class TextChannel(val channelId: String) : GuildMainStageMode
    data class VoiceStage(val channelId: String) : GuildMainStageMode
}

sealed interface ChannelTreeNode {
    val stableKey: String

    data class SectionHeader(
        override val stableKey: String,
        val sectionId: String,
        val kind: String, // "text" | "voice"
        val title: String,
        val collapsed: Boolean,
        val canCreate: Boolean,
    ) : ChannelTreeNode

    data class TextChannelRow(
        override val stableKey: String,
        val channel: GuildChannelUi,
        val isSelected: Boolean,
        val isDndMuted: Boolean,
    ) : ChannelTreeNode

    data class VoiceChannelRow(
        override val stableKey: String,
        val channel: GuildChannelUi,
        val isConnectedHere: Boolean,
        val isViewingStage: Boolean,
        val collapsed: Boolean,
        val activeMemberCount: Int,
        val hasLiveShare: Boolean,
        val isDndMuted: Boolean,
    ) : ChannelTreeNode

    data class VoiceMemberRow(
        override val stableKey: String,
        val guildId: String,
        val channelId: String,
        val member: VoiceMemberStateUi,
        val isSpeaking: Boolean,
        val localAudioPref: ParticipantLocalAudioPref,
    ) : ChannelTreeNode
}

data class ReplyDraftUi(
    val messageId: String,
    val senderName: String,
    val preview: String,
)

data class ChannelWorkspaceUiState(
    val loading: Boolean = false,
    val actionBusy: Boolean = false,
    val bannerMessage: String? = null,
    val bannerIsError: Boolean = false,
    val navTarget: ChannelNavTarget = ChannelNavTarget.FriendsAndDm,
    val friendFilter: ChannelFriendFilter = ChannelFriendFilter.ONLINE,
    val friendsPaneMode: FriendsMainPaneMode = FriendsMainPaneMode.FriendCards,
    val guilds: List<GuildSnapshotUi> = emptyList(),
    val guildStageByGuildId: Map<String, GuildMainStageMode> = emptyMap(),
    val lastTextChannelByGuildId: Map<String, String> = emptyMap(),
    val guildMembersByGuildId: Map<String, List<GuildMemberUi>> = emptyMap(),
    val collapsedSections: Set<String> = emptySet(),
    val collapsedVoiceChannels: Set<String> = emptySet(),
    val channelMessages: Map<String, List<ChannelMessageUi>> = emptyMap(),
    val pinnedMessagesByChannelId: Map<String, List<ChannelMessageUi>> = emptyMap(),
    val channelSearchResults: List<ChannelMessageUi> = emptyList(),
    val channelSearchKeyword: String = "",
    val channelSearchOpen: Boolean = false,
    val pinnedDrawerOpen: Boolean = false,
    val memberRosterRailExpanded: Boolean = true,
    val memberRosterSheetOpen: Boolean = false,
    val voiceSideChatOpen: Boolean = false,
    val voiceAllMembersSheetOpen: Boolean = false,
    val dmThreads: List<DmThreadUi> = emptyList(),
    val dmMessagesByThreadId: Map<String, List<DmMessageUi>> = emptyMap(),
    val replyDraft: ReplyDraftUi? = null,
    val pendingMentionInsertion: String? = null,
    val connectedGuildId: String = "",
    val connectedVoiceChannelId: String = "",
    val connectedVoiceChannelName: String = "",
    val connectingVoiceChannelName: String = "",
    val connectedVoiceRegionTag: String = "cn-east",
    val activeVoiceRoomName: String = "",
    val watchedStreamUserId: String = "",
    val voiceJoining: Boolean = false,
    val voiceAudioState: VoiceSelfAudioStateUi = VoiceSelfAudioStateUi(),
    val voiceInputMode: VoiceInputActivationMode = VoiceInputActivationMode.VOICE_ACTIVITY,
    val pttHolding: Boolean = false,
    val aiDenoiseEnabled: Boolean = false,
    val statusFloatingOverlayEnabled: Boolean = false,
    val linkMonitorExpanded: Boolean = false,
    val participantAudioPrefs: Map<String, ParticipantLocalAudioPref> = emptyMap(),
    val compactShowStagePane: Boolean = false,
    val compactVoiceConsoleExpanded: Boolean = false,
    val voiceSessionKey: RoomSessionKey? = null,
    val voiceRoomReady: Boolean = false,
    val voiceMicEnabled: Boolean = false,
) {
    val activeGuild: GuildSnapshotUi?
        get() = (navTarget as? ChannelNavTarget.Guild)?.let { t ->
            guilds.firstOrNull { it.guildId == t.guildId }
        }

    val isVoiceConnected: Boolean
        get() = voiceRoomReady && connectedGuildId.isNotEmpty() && connectedVoiceChannelId.isNotEmpty()

    val voiceMicDesired: Boolean
        get() = !voiceAudioState.selfMuted && !voiceAudioState.selfDeafened &&
            (voiceInputMode != VoiceInputActivationMode.PUSH_TO_TALK || pttHolding)

    val effectiveMicMuted: Boolean
        get() = !isVoiceConnected || !voiceMicDesired || !voiceMicEnabled

    val isVoiceConnecting: Boolean
        get() = voiceJoining

    val totalUnreadDmCount: Int
        get() = dmThreads.sumOf { it.unreadCount.coerceAtLeast(0) }

    fun activeGuildStage(guild: GuildSnapshotUi): GuildMainStageMode {
        guildStageByGuildId[guild.guildId]?.let { existing ->
            val valid = when (existing) {
                is GuildMainStageMode.TextChannel ->
                    guild.channels.any { it.channelId == existing.channelId && it.isText }
                is GuildMainStageMode.VoiceStage ->
                    guild.channels.any { it.channelId == existing.channelId && it.isVoice }
            }
            if (valid) return existing
        }
        val firstText = guild.channels.firstOrNull { it.isText }
        if (firstText != null) return GuildMainStageMode.TextChannel(firstText.channelId)
        val firstVoice = guild.channels.firstOrNull { it.isVoice }
        return if (firstVoice != null) {
            GuildMainStageMode.VoiceStage(firstVoice.channelId)
        } else {
            GuildMainStageMode.TextChannel("")
        }
    }
}

fun buildFlattenedChannelTree(
    guild: GuildSnapshotUi,
    currentUserId: String,
    activeStage: GuildMainStageMode,
    connectedVoiceChannelId: String,
    collapsedSections: Set<String>,
    collapsedVoiceChannels: Set<String>,
    speakingUserIds: Set<String>,
    participantAudioPrefs: Map<String, ParticipantLocalAudioPref>,
    nowMs: Long = System.currentTimeMillis(),
): List<ChannelTreeNode> {
    val out = ArrayList<ChannelTreeNode>()
    val canCreateText = guild.hasPermission(GuildPermissions.MANAGE_TEXT_CH, currentUserId)
    val canCreateVoice = guild.hasPermission(GuildPermissions.MANAGE_VOICE_CH, currentUserId)
    val voiceByChannel = guild.voiceStates.groupBy { it.channelId }

    val categories = guild.channels.filter { it.isCategory }.sortedBy { it.position }
    val textChannels = guild.channels.filter { it.isText }.sortedBy { it.position }
    val voiceChannels = guild.channels.filter { it.isVoice }.sortedBy { it.position }

    fun appendTextSection(sectionKey: String, title: String, list: List<GuildChannelUi>) {
        val secCollapsed = sectionKey in collapsedSections
        out.add(
            ChannelTreeNode.SectionHeader(
                stableKey = "sec_$sectionKey",
                sectionId = sectionKey,
                kind = "text",
                title = title,
                collapsed = secCollapsed,
                canCreate = canCreateText,
            )
        )
        if (!secCollapsed) {
            for (ch in list) {
                val selected = activeStage is GuildMainStageMode.TextChannel && activeStage.channelId == ch.channelId
                val dnd = GuildPolicyNative.isDndMutedAt(ch.muteUntilMs, nowMs)
                out.add(
                    ChannelTreeNode.TextChannelRow(
                        stableKey = "txt_${ch.channelId}",
                        channel = ch,
                        isSelected = selected,
                        isDndMuted = dnd,
                    )
                )
            }
        }
    }

    fun appendVoiceSection(sectionKey: String, title: String, list: List<GuildChannelUi>) {
        val secCollapsed = sectionKey in collapsedSections
        out.add(
            ChannelTreeNode.SectionHeader(
                stableKey = "sec_$sectionKey",
                sectionId = sectionKey,
                kind = "voice",
                title = title,
                collapsed = secCollapsed,
                canCreate = canCreateVoice,
            )
        )
        if (!secCollapsed) {
            for (ch in list) {
                val members = voiceByChannel[ch.channelId].orEmpty().sortedBy { it.joinedAtMs }
                val rowCollapsed = ch.channelId in collapsedVoiceChannels
                val connectedHere = connectedVoiceChannelId == ch.channelId
                val viewingStage = activeStage is GuildMainStageMode.VoiceStage && activeStage.channelId == ch.channelId
                val hasLive = members.any { it.screenSharing || it.cameraOn }
                val dnd = GuildPolicyNative.isDndMutedAt(ch.muteUntilMs, nowMs)
                out.add(
                    ChannelTreeNode.VoiceChannelRow(
                        stableKey = "vc_${ch.channelId}",
                        channel = ch,
                        isConnectedHere = connectedHere,
                        isViewingStage = viewingStage,
                        collapsed = rowCollapsed,
                        activeMemberCount = members.size,
                        hasLiveShare = hasLive || members.isNotEmpty(),
                        isDndMuted = dnd,
                    )
                )
                if (!rowCollapsed) {
                    for (m in members) {
                        out.add(
                            ChannelTreeNode.VoiceMemberRow(
                                stableKey = "vm_${ch.channelId}_${m.userId}",
                                guildId = guild.guildId,
                                channelId = ch.channelId,
                                member = m,
                                isSpeaking = m.userId in speakingUserIds && !m.effectiveMicMuted,
                                localAudioPref = participantAudioPrefs[m.userId] ?: ParticipantLocalAudioPref(),
                            )
                        )
                    }
                }
            }
        }
    }

    if (categories.isEmpty()) {
        appendTextSection(
            sectionKey = "${guild.guildId}_default_text",
            title = AppStrings.get(S.ch_section_text_channels),
            list = textChannels,
        )
        appendVoiceSection(
            sectionKey = "${guild.guildId}_default_voice",
            title = AppStrings.get(S.ch_section_voice_channels),
            list = voiceChannels,
        )
        return out
    }

    val categorizedIds = HashSet<String>()
    for (cat in categories) {
        val catTexts = textChannels.filter { it.parentId == cat.channelId }
        val catVoices = voiceChannels.filter { it.parentId == cat.channelId }
        catTexts.forEach { categorizedIds.add(it.channelId) }
        catVoices.forEach { categorizedIds.add(it.channelId) }
        if (catTexts.isNotEmpty() || catVoices.isEmpty()) {
            appendTextSection("cat_txt_${cat.channelId}", cat.name, catTexts)
        }
        if (catVoices.isNotEmpty()) {
            appendVoiceSection("cat_vc_${cat.channelId}", cat.name, catVoices)
        }
    }
    val orphanTexts = textChannels.filterNot { it.channelId in categorizedIds }
    val orphanVoices = voiceChannels.filterNot { it.channelId in categorizedIds }
    if (orphanTexts.isNotEmpty() || textChannels.isEmpty()) {
        appendTextSection(
            sectionKey = "${guild.guildId}_uncat_text",
            title = AppStrings.get(S.ch_section_text_channels),
            list = orphanTexts,
        )
    }
    if (orphanVoices.isNotEmpty() || voiceChannels.isEmpty()) {
        appendVoiceSection(
            sectionKey = "${guild.guildId}_uncat_voice",
            title = AppStrings.get(S.ch_section_voice_channels),
            list = orphanVoices,
        )
    }
    return out
}

fun parseGuildHexColor(rawHex: String?, fallback: Color = Color(0xFF6366F1)): Color {
    val clean = rawHex?.trim()?.removePrefix("#").orEmpty()
    if (clean.length != 6 && clean.length != 8) return fallback
    val parsed = clean.toLongOrNull(16) ?: return fallback
    val argb = if (clean.length == 6) (0xFF000000L or parsed) else parsed
    return Color(argb.toInt())
}
