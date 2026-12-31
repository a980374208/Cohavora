// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

/**
 * Guild, channel, voice presence, template catalog, and 1v1 DM models aligned with
 * `cohavora-server/internal/dto/guild.go`, `dm.go`, and `src/net/guild_types.h`.
 */
object GuildPermissions {
    const val VIEW: Long = 1L shl 0
    const val SEND_MSG: Long = 1L shl 1
    const val MANAGE_MSG: Long = 1L shl 2
    const val MANAGE_TEXT_CH: Long = 1L shl 3
    const val CONNECT_VOICE: Long = 1L shl 4
    const val SPEAK_VOICE: Long = 1L shl 5
    const val SHARE_SCREEN: Long = 1L shl 6
    const val KICK_VOICE: Long = 1L shl 7
    const val MANAGE_VOICE_CH: Long = 1L shl 8
    const val CREATE_INVITE: Long = 1L shl 9
    const val MANAGE_ROLES: Long = 1L shl 10
    const val ADMIN: Long = 1L shl 11

    fun hasPermission(mask: Long, requiredFlag: Long): Boolean =
        (mask and ADMIN) != 0L || (mask and requiredFlag) == requiredFlag
}

enum class DndDurationOption(val durationMinutes: Int) {
    MINUTES_15(15),
    HOUR_1(60),
    HOURS_8(480),
    HOURS_24(1440),
    UNTIL_TURNED_OFF(-1);

    val labelRef: AppStringRef
        get() = when (this) {
            MINUTES_15 -> S.model_dnd_15m
            HOUR_1 -> S.model_dnd_1h
            HOURS_8 -> S.model_dnd_8h
            HOURS_24 -> S.model_dnd_24h
            UNTIL_TURNED_OFF -> S.model_dnd_until_off
        }

    val label: String
        get() = AppStrings.get(labelRef)
}

data class VoiceSelfAudioStateUi(
    val selfMuted: Boolean = false,
    val selfDeafened: Boolean = false,
    val preDeafenMuted: Boolean = false,
) {
    companion object {
        fun fromPackedBits(mask: Int): VoiceSelfAudioStateUi = VoiceSelfAudioStateUi(
            selfMuted = (mask and 1) != 0,
            selfDeafened = (mask and 2) != 0,
            preDeafenMuted = (mask and 4) != 0,
        )
    }
}

data class ParticipantLocalAudioPref(
    val volumePercent: Int = 100,
    val locallyMuted: Boolean = false,
)

data class GuildRoleUi(
    val roleId: String,
    val guildId: String = "",
    val key: String = "",
    val name: String,
    val colorHex: String = "#94A3B8",
    val permissions: Long = 0L,
    val position: Int = 0,
    val isSystem: Boolean = false,
    val description: String = "",
    val hoist: Boolean = false,
    val mentionable: Boolean = false,
)

data class GuildChannelUi(
    val channelId: String,
    val guildId: String,
    val parentId: String = "",
    val kind: String,
    val name: String,
    val topic: String = "",
    val position: Int = 0,
    val userLimit: Int = 0,
    val bitrateKbps: Int = 64,
    val lastMsgSeq: Long = 0L,
    val lastMsgPreview: String = "",
    val lastMsgAtMs: Long = 0L,
    val unreadCount: Int = 0,
    val muteUntilMs: Long = 0L,
    val followed: Boolean = false,
    val collapsed: Boolean = false,
    val lastReadSeq: Long = 0L,
    val locked: Boolean = false,
    val exposeVoicePresence: Boolean = false,
) {
    val isCategory: Boolean get() = kind.equals("category", ignoreCase = true)
    val isText: Boolean get() = kind.equals("text", ignoreCase = true)
    val isVoice: Boolean get() = kind.equals("voice", ignoreCase = true)
}

data class VoiceMemberStateUi(
    val guildId: String,
    val channelId: String,
    val userId: String,
    val nickname: String,
    val avatarColor: String = "",
    val roleBadge: String = "",
    val selfMuted: Boolean = false,
    val selfDeafened: Boolean = false,
    val serverMuted: Boolean = false,
    val screenSharing: Boolean = false,
    val shareTitle: String = "",
    val cameraOn: Boolean = false,
    val joinedAtMs: Long = 0L,
) {
    val displayName: String
        get() = nickname.trim().ifEmpty { userId }

    val effectiveMicMuted: Boolean
        get() = selfMuted || serverMuted
}

data class GuildSnapshotUi(
    val guildId: String,
    val name: String,
    val iconText: String = "",
    val iconColor: String = "#6366F1",
    val ownerUserId: String = "",
    val templateKey: String = "free",
    val regionTag: String = "cn-east",
    val inviteCode: String = "",
    val muteUntilMs: Long = 0L,
    val allowDirectMessages: Boolean = true,
    val suppressEveryone: Boolean = false,
    val unreadCount: Int = 0,
    val roles: List<GuildRoleUi> = emptyList(),
    val myRoleIds: List<String> = emptyList(),
    val myPermissions: Long = 0L,
    val channels: List<GuildChannelUi> = emptyList(),
    val voiceStates: List<VoiceMemberStateUi> = emptyList(),
    val description: String = "",
    val iconUrl: String = "",
    val inviteOnly: Boolean = false,
) {
    val displayIconText: String
        get() = iconText.trim().ifEmpty {
            name.trim().take(2).ifEmpty { "G" }
        }

    fun hasPermission(flag: Long, currentUserId: String = ""): Boolean =
        (currentUserId.isNotEmpty() && ownerUserId == currentUserId) ||
            GuildPermissions.hasPermission(myPermissions, flag)
}

data class GuildMemberUi(
    val guildId: String = "",
    val userId: String,
    val nickname: String,
    val signature: String = "",
    val avatarColor: String = "",
    val roleIds: List<String> = emptyList(),
    val roleBadge: String = "",
    val roleColor: String = "",
    val isOwner: Boolean = false,
    val online: Boolean = false,
    val presenceStatus: String = "offline",
    val activeChannelId: String = "",
    val activeChannelName: String = "",
    val screenSharing: Boolean = false,
    val selfMuted: Boolean = false,
    val selfDeafened: Boolean = false,
    val joinedAtMs: Long = 0L,
    val avatarUrl: String = "",
) {
    val displayName: String
        get() = nickname.trim().ifEmpty { userId }
}

data class MessageReactionUi(
    val emoji: String,
    val count: Int,
    val userIds: List<String> = emptyList(),
    val me: Boolean = false,
)

data class ChannelMessageUi(
    val messageId: String,
    val guildId: String,
    val channelId: String,
    val seq: Long = 0L,
    val senderUserId: String,
    val senderNickname: String,
    val senderRoleColor: String = "",
    val kind: String = "text",
    val content: String = "",
    val inviteChannelId: String = "",
    val inviteChannelName: String = "",
    val replyToId: String = "",
    val replySenderName: String = "",
    val replyPreview: String = "",
    val mentions: List<String> = emptyList(),
    val reactions: List<MessageReactionUi> = emptyList(),
    val pinned: Boolean = false,
    val createdAtMs: Long = 0L,
    val deleted: Boolean = false,
    val senderAvatarUrl: String = "",
    val imageUrl: String = "",
    val imageWidth: Int = 0,
    val imageHeight: Int = 0,
) {
    val displaySender: String
        get() = senderNickname.trim().ifEmpty { senderUserId }

    val isVoiceInvite: Boolean
        get() = kind == "voice_invite" || inviteChannelId.isNotBlank()
}

data class DmThreadUi(
    val threadId: String,
    val peerUserId: String,
    val peerNickname: String,
    val peerSignature: String = "",
    val isSystem: Boolean = false,
    val systemBadge: String = "",
    val online: Boolean = false,
    val lastSeq: Long = 0L,
    val lastPreview: String = "",
    val lastMsgAtMs: Long = 0L,
    val lastReadSeq: Long = 0L,
    val unreadCount: Int = 0,
) {
    val displayName: String
        get() = peerNickname.trim().ifEmpty { peerUserId }
}

data class DmMessageUi(
    val messageId: String,
    val threadId: String,
    val seq: Long = 0L,
    val senderUserId: String,
    val senderNickname: String,
    val kind: String = "text",
    val content: String = "",
    val inviteGuildId: String = "",
    val inviteChannelId: String = "",
    val inviteChannelName: String = "",
    val replyToId: String = "",
    val replyPreview: String = "",
    val reactions: List<MessageReactionUi> = emptyList(),
    val createdAtMs: Long = 0L,
    val senderAvatarUrl: String = "",
    val imageUrl: String = "",
    val imageWidth: Int = 0,
    val imageHeight: Int = 0,
) {
    val displaySender: String
        get() = senderNickname.trim().ifEmpty { senderUserId }

    val isVoiceInvite: Boolean
        get() = kind == "voice_invite" || inviteChannelId.isNotBlank()
}

data class CreateGuildInviteResult(
    val guildId: String,
    val channelId: String,
    val inviteCode: String,
)

data class SetGuildPrefResult(
    val guildId: String,
    val channelId: String,
    val muteUntilMs: Long,
    val followed: Boolean,
    val collapsed: Boolean,
    val lastReadSeq: Long,
    val allowDirectMessages: Boolean,
    val suppressEveryone: Boolean,
)

data class JoinGuildVoiceResult(
    val guildId: String,
    val channelId: String,
    val roomName: String,
    val livekitUrl: String,
    val token: String,
    val voiceStates: List<VoiceMemberStateUi>,
)

data class ChannelMessagePage(
    val guildId: String,
    val channelId: String,
    val messages: List<ChannelMessageUi>,
    val hasMore: Boolean,
)

data class DmMessagePage(
    val threadId: String,
    val messages: List<DmMessageUi>,
    val hasMore: Boolean,
)

data class DmSendResult(
    val thread: DmThreadUi,
    val message: DmMessageUi,
)

data class GuildJoinedEventUi(
    val guildId: String,
    val userId: String,
    val guild: GuildSnapshotUi?,
)

data class GuildLeftEventUi(
    val guildId: String,
    val userId: String,
)

data class GuildStructureUpdatedEventUi(
    val guildId: String,
    val action: String,
    val channelId: String,
    val channel: GuildChannelUi?,
)

data class GuildMemberRoleUpdatedEventUi(
    val guildId: String,
    val targetUserId: String,
    val roleIds: List<String>,
    val permissions: Long,
)

data class VoiceStateUpdatedEventUi(
    val voiceState: VoiceMemberStateUi,
    val left: Boolean,
)

data class ChannelMessageDeletedEventUi(
    val guildId: String,
    val channelId: String,
    val messageId: String,
)

data class DmMessageCreatedEventUi(
    val thread: DmThreadUi?,
    val message: DmMessageUi,
)

data class GuildTemplateRoleSpecUi(
    val key: String,
    val name: String,
    val colorHex: String,
    val permissions: Long,
    val description: String,
)

data class GuildTemplateChannelSpecUi(
    val kind: String,
    val category: String,
    val name: String,
    val topic: String,
    val userLimit: Int,
    val bitrateKbps: Int,
) {
    val isVoice: Boolean get() = kind.equals("voice", ignoreCase = true)
}

data class GuildTemplateSpecUi(
    val key: String,
    val name: String,
    val description: String,
    val iconText: String,
    val iconColor: String,
    val textChannels: List<GuildTemplateChannelSpecUi>,
    val voiceChannels: List<GuildTemplateChannelSpecUi>,
    val managementRoles: List<GuildTemplateRoleSpecUi>,
)

data class GuildTemplatesCatalogUi(
    val lang: String,
    val managementRoles: List<GuildTemplateRoleSpecUi>,
    val templates: List<GuildTemplateSpecUi>,
)

data class GuildBanUi(
    val guildId: String = "",
    val userId: String,
    val account: String = "",
    val nickname: String = "",
    val avatarUrl: String = "",
    val operatorUserId: String = "",
    val operatorNickname: String = "",
    val reason: String = "",
    val createdAtMs: Long = 0L,
) {
    val displayName: String
        get() = nickname.trim().ifEmpty { account.trim().ifEmpty { userId } }
}

data class UploadedMediaUi(
    val mediaId: String,
    val url: String,
    val mimeType: String = "",
    val sizeBytes: Long = 0L,
    val width: Int = 0,
    val height: Int = 0,
)

data class UpsertGuildRoleResultUi(
    val role: GuildRoleUi,
    val roles: List<GuildRoleUi> = emptyList(),
)

data class DeleteGuildRoleResultUi(
    val guildId: String,
    val roleId: String,
    val roles: List<GuildRoleUi> = emptyList(),
)
