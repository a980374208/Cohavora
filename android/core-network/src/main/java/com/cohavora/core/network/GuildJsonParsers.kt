// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.network

import com.cohavora.core.model.ChannelMessageDeletedEventUi
import com.cohavora.core.model.ChannelMessagePage
import com.cohavora.core.model.ChannelMessageUi
import com.cohavora.core.model.CreateGuildInviteResult
import com.cohavora.core.model.DeleteGuildRoleResultUi
import com.cohavora.core.model.DmMessageCreatedEventUi
import com.cohavora.core.model.DmMessagePage
import com.cohavora.core.model.DmMessageUi
import com.cohavora.core.model.DmSendResult
import com.cohavora.core.model.DmThreadUi
import com.cohavora.core.model.GuildBanUi
import com.cohavora.core.model.GuildChannelUi
import com.cohavora.core.model.GuildJoinedEventUi
import com.cohavora.core.model.GuildLeftEventUi
import com.cohavora.core.model.GuildMemberRoleUpdatedEventUi
import com.cohavora.core.model.GuildMemberUi
import com.cohavora.core.model.GuildRoleUi
import com.cohavora.core.model.GuildSnapshotUi
import com.cohavora.core.model.GuildStructureUpdatedEventUi
import com.cohavora.core.model.GuildTemplateChannelSpecUi
import com.cohavora.core.model.GuildTemplateRoleSpecUi
import com.cohavora.core.model.GuildTemplateSpecUi
import com.cohavora.core.model.GuildTemplatesCatalogUi
import com.cohavora.core.model.JoinGuildVoiceResult
import com.cohavora.core.model.MessageReactionUi
import com.cohavora.core.model.SetGuildPrefResult
import com.cohavora.core.model.UploadedMediaUi
import com.cohavora.core.model.UpsertGuildRoleResultUi
import com.cohavora.core.model.VoiceMemberStateUi
import com.cohavora.core.model.VoiceStateUpdatedEventUi
import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.runCatchingLogged
import org.json.JSONArray
import org.json.JSONObject

internal fun JSONObject.safeStringAlias(primary: String, alias: String, fallback: String = ""): String {
    val first = safeString(primary, "")
    if (first.isNotEmpty()) return first
    return safeString(alias, fallback)
}

object GuildJsonParsers {
    private const val LOG_TAG = "GuildJsonParsers"

    fun parseGuildRole(obj: JSONObject): GuildRoleUi = GuildRoleUi(
        roleId = obj.safeStringAlias("roleId", "roleID"),
        guildId = obj.safeStringAlias("guildId", "guildID"),
        key = obj.safeString("key"),
        name = obj.safeString("name"),
        colorHex = obj.safeString("colorHex", "#94A3B8"),
        permissions = obj.safeLong("permissions", 0L),
        position = obj.optInt("position", 0),
        isSystem = obj.optBoolean("isSystem", false),
        description = obj.safeString("description"),
        hoist = obj.optBoolean("hoist", false),
        mentionable = obj.optBoolean("mentionable", false),
    )

    fun parseGuildChannel(obj: JSONObject): GuildChannelUi = GuildChannelUi(
        channelId = obj.safeStringAlias("channelId", "channelID"),
        guildId = obj.safeStringAlias("guildId", "guildID"),
        parentId = obj.safeStringAlias("parentId", "parentID"),
        kind = obj.safeString("kind", "text"),
        name = obj.safeString("name"),
        topic = obj.safeString("topic"),
        position = obj.optInt("position", 0),
        userLimit = obj.optInt("userLimit", 0),
        bitrateKbps = obj.optInt("bitrateKbps", 64),
        lastMsgSeq = obj.safeLong("lastMsgSeq", 0L),
        lastMsgPreview = obj.safeString("lastMsgPreview"),
        lastMsgAtMs = obj.safeLong("lastMsgAtMs", 0L),
        unreadCount = obj.safeLong("unreadCount", 0L).toInt().coerceAtLeast(0),
        muteUntilMs = obj.safeLong("muteUntilMs", 0L),
        followed = obj.optBoolean("followed", false),
        collapsed = obj.optBoolean("collapsed", false),
        lastReadSeq = obj.safeLong("lastReadSeq", 0L),
        locked = obj.optBoolean("locked", false),
        exposeVoicePresence = obj.optBoolean("exposeVoicePresence", false),
    )

    fun parseVoiceMemberState(obj: JSONObject): VoiceMemberStateUi = VoiceMemberStateUi(
        guildId = obj.safeStringAlias("guildId", "guildID"),
        channelId = obj.safeStringAlias("channelId", "channelID"),
        userId = obj.safeStringAlias("userId", "userID"),
        nickname = obj.safeString("nickname"),
        avatarColor = obj.safeString("avatarColor"),
        roleBadge = obj.safeString("roleBadge"),
        selfMuted = obj.optBoolean("selfMuted", false),
        selfDeafened = obj.optBoolean("selfDeafened", false),
        serverMuted = obj.optBoolean("serverMuted", false),
        screenSharing = obj.optBoolean("screenSharing", false),
        shareTitle = obj.safeString("shareTitle"),
        cameraOn = obj.optBoolean("cameraOn", false),
        joinedAtMs = obj.safeLong("joinedAtMs", 0L),
    )

    fun parseGuildSnapshot(obj: JSONObject): GuildSnapshotUi {
        val rolesArr = obj.optJSONArray("roles")
        val roles = ArrayList<GuildRoleUi>(rolesArr?.length() ?: 0)
        if (rolesArr != null) {
            for (i in 0 until rolesArr.length()) {
                rolesArr.optJSONObject(i)?.let { roles.add(parseGuildRole(it)) }
            }
        }
        val chArr = obj.optJSONArray("channels")
        val channels = ArrayList<GuildChannelUi>(chArr?.length() ?: 0)
        if (chArr != null) {
            for (i in 0 until chArr.length()) {
                chArr.optJSONObject(i)?.let { ch ->
                    val parsed = parseGuildChannel(ch)
                    if (parsed.channelId.isNotEmpty()) channels.add(parsed)
                }
            }
        }
        val vsArr = obj.optJSONArray("voiceStates")
        val voiceStates = ArrayList<VoiceMemberStateUi>(vsArr?.length() ?: 0)
        if (vsArr != null) {
            for (i in 0 until vsArr.length()) {
                vsArr.optJSONObject(i)?.let { vs ->
                    val parsed = parseVoiceMemberState(vs)
                    if (parsed.userId.isNotEmpty()) voiceStates.add(parsed)
                }
            }
        }
        val myRoles = obj.safeStringList("myRoleIds").ifEmpty { obj.safeStringList("myRoleIDs") }
        return GuildSnapshotUi(
            guildId = obj.safeStringAlias("guildId", "guildID"),
            name = obj.safeString("name"),
            iconText = obj.safeString("iconText"),
            iconColor = obj.safeString("iconColor", "#6366F1"),
            ownerUserId = obj.safeStringAlias("ownerUserId", "ownerUserID"),
            templateKey = obj.safeString("templateKey", "free"),
            regionTag = obj.safeString("regionTag", "cn-east"),
            inviteCode = obj.safeString("inviteCode"),
            muteUntilMs = obj.safeLong("muteUntilMs", 0L),
            allowDirectMessages = obj.optBoolean("allowDirectMessages", true),
            suppressEveryone = obj.optBoolean("suppressEveryone", false),
            unreadCount = obj.safeLong("unreadCount", 0L).toInt().coerceAtLeast(0),
            roles = roles.sortedByDescending { it.position },
            myRoleIds = myRoles,
            myPermissions = obj.safeLong("myPermissions", 0L),
            channels = channels.sortedBy { it.position },
            voiceStates = voiceStates,
            description = obj.safeString("description"),
            iconUrl = obj.safeStringAlias("iconUrl", "iconURL"),
            inviteOnly = obj.optBoolean("inviteOnly", false),
        )
    }

    fun parseJoinedGuildList(data: JSONObject): List<GuildSnapshotUi> {
        val arr = data.optJSONArray("guilds") ?: return emptyList()
        val out = ArrayList<GuildSnapshotUi>(arr.length())
        for (i in 0 until arr.length()) {
            val item = arr.optJSONObject(i) ?: continue
            val snap = parseGuildSnapshot(item)
            if (snap.guildId.isNotEmpty()) out.add(snap)
        }
        return out
    }

    fun parseGuildMember(obj: JSONObject): GuildMemberUi = GuildMemberUi(
        guildId = obj.safeStringAlias("guildId", "guildID"),
        userId = obj.safeStringAlias("userId", "userID"),
        nickname = obj.safeString("nickname"),
        signature = obj.safeString("signature"),
        avatarColor = obj.safeString("avatarColor"),
        roleIds = obj.safeStringList("roleIds").ifEmpty { obj.safeStringList("roleIDs") },
        roleBadge = obj.safeString("roleBadge"),
        roleColor = obj.safeString("roleColor"),
        isOwner = obj.optBoolean("isOwner", false),
        online = obj.optBoolean("online", false),
        presenceStatus = obj.safeString("presenceStatus", "offline"),
        activeChannelId = obj.safeStringAlias("activeChannelId", "activeChannelID"),
        activeChannelName = obj.safeString("activeChannelName"),
        screenSharing = obj.optBoolean("screenSharing", false),
        selfMuted = obj.optBoolean("selfMuted", false),
        selfDeafened = obj.optBoolean("selfDeafened", false),
        joinedAtMs = obj.safeLong("joinedAtMs", 0L),
        avatarUrl = obj.safeStringAlias("avatarUrl", "avatarURL")
            .ifEmpty { obj.safeStringAlias("faceUrl", "faceURL") },
    )

    fun parseGuildMemberList(data: JSONObject): List<GuildMemberUi> {
        val arr = data.optJSONArray("members") ?: return emptyList()
        val out = ArrayList<GuildMemberUi>(arr.length())
        for (i in 0 until arr.length()) {
            val obj = arr.optJSONObject(i) ?: continue
            val m = parseGuildMember(obj)
            if (m.userId.isNotEmpty()) out.add(m)
        }
        return out
    }

    fun parseGuildBan(obj: JSONObject): GuildBanUi {
        val inner = obj.optJSONObject("ban")
            ?.takeIf { it.safeStringAlias("userId", "userID").isNotEmpty() }
            ?: obj
        return GuildBanUi(
            guildId = inner.safeStringAlias("guildId", "guildID"),
            userId = inner.safeStringAlias("userId", "userID"),
            account = inner.safeString("account"),
            nickname = inner.safeString("nickname"),
            avatarUrl = inner.safeStringAlias("avatarUrl", "avatarURL")
                .ifEmpty { inner.safeStringAlias("faceUrl", "faceURL") },
            operatorUserId = inner.safeStringAlias("operatorUserId", "operatorUserID"),
            operatorNickname = inner.safeString("operatorNickname"),
            reason = inner.safeString("reason"),
            createdAtMs = inner.safeLong("createdAtMs", 0L),
        )
    }

    fun parseGuildBanList(data: JSONObject): List<GuildBanUi> {
        val arr = data.optJSONArray("bans") ?: return emptyList()
        val out = ArrayList<GuildBanUi>(arr.length())
        for (i in 0 until arr.length()) {
            val item = arr.optJSONObject(i)?.let(::parseGuildBan) ?: continue
            if (item.userId.isNotEmpty()) out.add(item)
        }
        return out
    }

    fun parseUploadedMedia(data: JSONObject): UploadedMediaUi = UploadedMediaUi(
        mediaId = data.safeStringAlias("mediaId", "mediaID"),
        url = data.safeStringAlias("url", "URL"),
        mimeType = data.safeString("mimeType"),
        sizeBytes = data.safeLong("sizeBytes", 0L).coerceAtLeast(0L),
        width = data.safeLong("width", 0L).toInt().coerceAtLeast(0),
        height = data.safeLong("height", 0L).toInt().coerceAtLeast(0),
    )

    fun parseUpsertGuildRoleResult(data: JSONObject): UpsertGuildRoleResultUi {
        val role = parseGuildRole(data.optJSONObject("role") ?: data)
        val rolesArr = data.optJSONArray("roles")
        val roles = ArrayList<GuildRoleUi>(rolesArr?.length() ?: 0)
        if (rolesArr != null) {
            for (i in 0 until rolesArr.length()) {
                rolesArr.optJSONObject(i)?.let { r ->
                    val parsed = parseGuildRole(r)
                    if (parsed.roleId.isNotEmpty()) roles.add(parsed)
                }
            }
        }
        return UpsertGuildRoleResultUi(
            role = role,
            roles = roles.sortedByDescending { it.position },
        )
    }

    fun parseDeleteGuildRoleResult(
        data: JSONObject,
        fallbackGuildId: String = "",
        fallbackRoleId: String = "",
    ): DeleteGuildRoleResultUi {
        val rolesArr = data.optJSONArray("roles")
        val roles = ArrayList<GuildRoleUi>(rolesArr?.length() ?: 0)
        if (rolesArr != null) {
            for (i in 0 until rolesArr.length()) {
                rolesArr.optJSONObject(i)?.let { r ->
                    val parsed = parseGuildRole(r)
                    if (parsed.roleId.isNotEmpty()) roles.add(parsed)
                }
            }
        }
        return DeleteGuildRoleResultUi(
            guildId = data.safeStringAlias("guildId", "guildID").ifBlank { fallbackGuildId },
            roleId = data.safeStringAlias("roleId", "roleID").ifBlank { fallbackRoleId },
            roles = roles.sortedByDescending { it.position },
        )
    }

    fun parseMessageReaction(obj: JSONObject, selfUserId: String = ""): MessageReactionUi {
        val users = obj.safeStringList("userIds").ifEmpty { obj.safeStringList("userIDs") }
        val count = obj.optInt("count", users.size).coerceAtLeast(users.size)
        val wireMe = obj.optBoolean("me", false)
        val uid = selfUserId.trim()
        val isMe = wireMe || (uid.isNotEmpty() && users.contains(uid))
        return MessageReactionUi(
            emoji = obj.safeString("emoji"),
            count = count,
            userIds = users,
            me = isMe,
        )
    }

    fun normalizeReactionsForViewer(
        reactions: List<MessageReactionUi>,
        selfUserId: String,
    ): List<MessageReactionUi> {
        val uid = selfUserId.trim()
        if (reactions.isEmpty() || uid.isEmpty()) return reactions
        return reactions.map { r ->
            val isMe = r.me || r.userIds.contains(uid)
            if (isMe == r.me) r else r.copy(me = isMe)
        }
    }

    fun normalizeChannelMessageForViewer(
        message: ChannelMessageUi,
        selfUserId: String,
    ): ChannelMessageUi {
        val uid = selfUserId.trim()
        if (uid.isEmpty() || message.reactions.isEmpty()) return message
        return message.copy(reactions = normalizeReactionsForViewer(message.reactions, uid))
    }

    fun normalizeDmMessageForViewer(
        message: DmMessageUi,
        selfUserId: String,
    ): DmMessageUi {
        val uid = selfUserId.trim()
        if (uid.isEmpty() || message.reactions.isEmpty()) return message
        return message.copy(reactions = normalizeReactionsForViewer(message.reactions, uid))
    }

    private fun parseReactionsArray(arr: JSONArray?, selfUserId: String = ""): List<MessageReactionUi> {
        if (arr == null || arr.length() == 0) return emptyList()
        val out = ArrayList<MessageReactionUi>(arr.length())
        for (i in 0 until arr.length()) {
            val r = arr.optJSONObject(i)?.let { parseMessageReaction(it, selfUserId) } ?: continue
            if (r.emoji.isNotEmpty() && r.count > 0) out.add(r)
        }
        return out
    }

    fun parseChannelMessage(obj: JSONObject, selfUserId: String = ""): ChannelMessageUi {
        val inner = obj.optJSONObject("message")?.takeIf { it.safeStringAlias("messageId", "messageID").isNotEmpty() } ?: obj
        return ChannelMessageUi(
            messageId = inner.safeStringAlias("messageId", "messageID"),
            guildId = inner.safeStringAlias("guildId", "guildID"),
            channelId = inner.safeStringAlias("channelId", "channelID"),
            seq = inner.safeLong("seq", 0L),
            senderUserId = inner.safeStringAlias("senderUserId", "senderUserID"),
            senderNickname = inner.safeString("senderNickname"),
            senderRoleColor = inner.safeString("senderRoleColor"),
            kind = inner.safeString("kind", "text"),
            content = inner.safeString("content"),
            inviteChannelId = inner.safeStringAlias("inviteChannelId", "inviteChannelID"),
            inviteChannelName = inner.safeString("inviteChannelName"),
            replyToId = inner.safeStringAlias("replyToId", "replyToID"),
            replySenderName = inner.safeString("replySenderName"),
            replyPreview = inner.safeString("replyPreview"),
            mentions = inner.safeStringList("mentions"),
            reactions = parseReactionsArray(inner.optJSONArray("reactions"), selfUserId),
            pinned = inner.optBoolean("pinned", false),
            createdAtMs = inner.safeLong("createdAtMs", 0L),
            deleted = inner.optBoolean("deleted", false),
            senderAvatarUrl = inner.safeStringAlias("senderAvatarUrl", "senderAvatarURL"),
            imageUrl = inner.safeStringAlias("imageUrl", "imageURL"),
            imageWidth = inner.safeLong("imageWidth", 0L).toInt().coerceAtLeast(0),
            imageHeight = inner.safeLong("imageHeight", 0L).toInt().coerceAtLeast(0),
        )
    }

    fun parseChannelMessageList(arr: JSONArray?, selfUserId: String = ""): List<ChannelMessageUi> {
        if (arr == null || arr.length() == 0) return emptyList()
        val out = ArrayList<ChannelMessageUi>(arr.length())
        for (i in 0 until arr.length()) {
            val item = arr.optJSONObject(i)?.let { parseChannelMessage(it, selfUserId) } ?: continue
            if (item.messageId.isNotEmpty()) out.add(item)
        }
        return out
    }

    fun parseChannelMessagePage(data: JSONObject, selfUserId: String = ""): ChannelMessagePage = ChannelMessagePage(
        guildId = data.safeStringAlias("guildId", "guildID"),
        channelId = data.safeStringAlias("channelId", "channelID"),
        messages = parseChannelMessageList(data.optJSONArray("messages"), selfUserId).sortedBy { it.seq },
        hasMore = data.optBoolean("hasMore", false),
    )

    fun parseDmThread(obj: JSONObject): DmThreadUi = DmThreadUi(
        threadId = obj.safeStringAlias("threadId", "threadID"),
        peerUserId = obj.safeStringAlias("peerUserId", "peerUserID"),
        peerNickname = obj.safeString("peerNickname"),
        peerSignature = obj.safeString("peerSignature"),
        isSystem = obj.optBoolean("isSystem", false),
        systemBadge = obj.safeString("systemBadge"),
        online = obj.optBoolean("online", false),
        lastSeq = obj.safeLong("lastSeq", 0L),
        lastPreview = obj.safeString("lastPreview"),
        lastMsgAtMs = obj.safeLong("lastMsgAtMs", 0L),
        lastReadSeq = obj.safeLong("lastReadSeq", 0L),
        unreadCount = obj.safeLong("unreadCount", 0L).toInt().coerceAtLeast(0),
    )

    fun parseDmThreadList(data: JSONObject): List<DmThreadUi> {
        val arr = data.optJSONArray("threads") ?: return emptyList()
        val out = ArrayList<DmThreadUi>(arr.length())
        for (i in 0 until arr.length()) {
            val item = arr.optJSONObject(i)?.let(::parseDmThread) ?: continue
            if (item.threadId.isNotEmpty()) out.add(item)
        }
        return out
    }

    fun parseDmMessage(obj: JSONObject, selfUserId: String = ""): DmMessageUi {
        val inner = obj.optJSONObject("message")?.takeIf { it.safeStringAlias("messageId", "messageID").isNotEmpty() } ?: obj
        return DmMessageUi(
            messageId = inner.safeStringAlias("messageId", "messageID"),
            threadId = inner.safeStringAlias("threadId", "threadID"),
            seq = inner.safeLong("seq", 0L),
            senderUserId = inner.safeStringAlias("senderUserId", "senderUserID"),
            senderNickname = inner.safeString("senderNickname"),
            kind = inner.safeString("kind", "text"),
            content = inner.safeString("content"),
            inviteGuildId = inner.safeStringAlias("inviteGuildId", "inviteGuildID"),
            inviteChannelId = inner.safeStringAlias("inviteChannelId", "inviteChannelID"),
            inviteChannelName = inner.safeString("inviteChannelName"),
            replyToId = inner.safeStringAlias("replyToId", "replyToID"),
            replyPreview = inner.safeString("replyPreview"),
            reactions = parseReactionsArray(inner.optJSONArray("reactions"), selfUserId),
            createdAtMs = inner.safeLong("createdAtMs", 0L),
            senderAvatarUrl = inner.safeStringAlias("senderAvatarUrl", "senderAvatarURL"),
            imageUrl = inner.safeStringAlias("imageUrl", "imageURL"),
            imageWidth = inner.safeLong("imageWidth", 0L).toInt().coerceAtLeast(0),
            imageHeight = inner.safeLong("imageHeight", 0L).toInt().coerceAtLeast(0),
        )
    }

    fun parseDmMessagePage(data: JSONObject, selfUserId: String = ""): DmMessagePage {
        val arr = data.optJSONArray("messages")
        val list = ArrayList<DmMessageUi>(arr?.length() ?: 0)
        if (arr != null) {
            for (i in 0 until arr.length()) {
                val item = arr.optJSONObject(i)?.let { parseDmMessage(it, selfUserId) } ?: continue
                if (item.messageId.isNotEmpty()) list.add(item)
            }
        }
        return DmMessagePage(
            threadId = data.safeStringAlias("threadId", "threadID"),
            messages = list.sortedBy { it.seq },
            hasMore = data.optBoolean("hasMore", false),
        )
    }

    fun parseDmSendResult(data: JSONObject): DmSendResult = DmSendResult(
        thread = parseDmThread(data.optJSONObject("thread") ?: JSONObject()),
        message = parseDmMessage(data.optJSONObject("message") ?: data),
    )

    fun parseCreateGuildInviteResult(data: JSONObject): CreateGuildInviteResult = CreateGuildInviteResult(
        guildId = data.safeStringAlias("guildId", "guildID"),
        channelId = data.safeStringAlias("channelId", "channelID"),
        inviteCode = data.safeString("inviteCode"),
    )

    fun parseSetGuildPrefResult(data: JSONObject): SetGuildPrefResult = SetGuildPrefResult(
        guildId = data.safeStringAlias("guildId", "guildID"),
        channelId = data.safeStringAlias("channelId", "channelID"),
        muteUntilMs = data.safeLong("muteUntilMs", 0L),
        followed = data.optBoolean("followed", false),
        collapsed = data.optBoolean("collapsed", false),
        lastReadSeq = data.safeLong("lastReadSeq", 0L),
        allowDirectMessages = data.optBoolean("allowDirectMessages", true),
        suppressEveryone = data.optBoolean("suppressEveryone", false),
    )

    fun parseJoinGuildVoiceResult(data: JSONObject): JoinGuildVoiceResult {
        val vsArr = data.optJSONArray("voiceStates")
        val states = ArrayList<VoiceMemberStateUi>(vsArr?.length() ?: 0)
        if (vsArr != null) {
            for (i in 0 until vsArr.length()) {
                vsArr.optJSONObject(i)?.let { vs ->
                    val parsed = parseVoiceMemberState(vs)
                    if (parsed.userId.isNotEmpty()) states.add(parsed)
                }
            }
        }
        return JoinGuildVoiceResult(
            guildId = data.safeStringAlias("guildId", "guildID"),
            channelId = data.safeStringAlias("channelId", "channelID"),
            roomName = data.safeString("roomName"),
            livekitUrl = data.safeStringAlias("livekitUrl", "liveKitUrl"),
            token = data.safeString("token"),
            voiceStates = states,
        )
    }

    fun parseGuildJoinedEvent(payload: JSONObject): GuildJoinedEventUi = GuildJoinedEventUi(
        guildId = payload.safeStringAlias("guildId", "guildID"),
        userId = payload.safeStringAlias("userId", "userID"),
        guild = payload.optJSONObject("guild")?.let(::parseGuildSnapshot)
            ?.takeIf { it.guildId.isNotEmpty() },
    )

    fun parseGuildLeftEvent(payload: JSONObject): GuildLeftEventUi = GuildLeftEventUi(
        guildId = payload.safeStringAlias("guildId", "guildID"),
        userId = payload.safeStringAlias("userId", "userID"),
    )

    fun parseGuildStructureUpdatedEvent(payload: JSONObject): GuildStructureUpdatedEventUi =
        GuildStructureUpdatedEventUi(
            guildId = payload.safeStringAlias("guildId", "guildID"),
            action = payload.safeString("action"),
            channelId = payload.safeStringAlias("channelId", "channelID"),
            channel = payload.optJSONObject("channel")?.let(::parseGuildChannel)
                ?.takeIf { it.channelId.isNotEmpty() },
        )

    fun parseGuildMemberRoleUpdatedEvent(payload: JSONObject): GuildMemberRoleUpdatedEventUi =
        GuildMemberRoleUpdatedEventUi(
            guildId = payload.safeStringAlias("guildId", "guildID"),
            targetUserId = payload.safeStringAlias("targetUserId", "userId")
                .ifEmpty { payload.safeString("targetUserID") },
            roleIds = payload.safeStringList("roleIds").ifEmpty { payload.safeStringList("roleIDs") },
            permissions = payload.safeLong("permissions", 0L),
        )

    fun parseVoiceStateUpdatedEvent(payload: JSONObject): VoiceStateUpdatedEventUi {
        val stateObj = payload.optJSONObject("voiceState") ?: payload
        return VoiceStateUpdatedEventUi(
            voiceState = parseVoiceMemberState(stateObj),
            left = payload.optBoolean("left", false),
        )
    }

    fun parseChannelMessageDeletedEvent(payload: JSONObject): ChannelMessageDeletedEventUi =
        ChannelMessageDeletedEventUi(
            guildId = payload.safeStringAlias("guildId", "guildID"),
            channelId = payload.safeStringAlias("channelId", "channelID"),
            messageId = payload.safeStringAlias("messageId", "messageID"),
        )

    fun parseDmMessageCreatedEvent(payload: JSONObject): DmMessageCreatedEventUi =
        DmMessageCreatedEventUi(
            thread = payload.optJSONObject("thread")?.let(::parseDmThread)
                ?.takeIf { it.threadId.isNotEmpty() },
            message = parseDmMessage(payload.optJSONObject("message") ?: payload),
        )

    fun parseGuildTemplatesCatalog(rawJson: String): GuildTemplatesCatalogUi {
        if (rawJson.isBlank()) return GuildTemplatesCatalogUi("en", emptyList(), emptyList())
        return runCatchingLogged(LOG_TAG, "parseTemplatesCatalog") {
            val root = JSONObject(rawJson)
            fun parseRoles(arr: JSONArray?): List<GuildTemplateRoleSpecUi> {
                if (arr == null) return emptyList()
                val out = ArrayList<GuildTemplateRoleSpecUi>(arr.length())
                for (i in 0 until arr.length()) {
                    val r = arr.optJSONObject(i) ?: continue
                    out.add(
                        GuildTemplateRoleSpecUi(
                            key = r.safeString("key"),
                            name = r.safeString("name"),
                            colorHex = r.safeString("colorHex", "#94A3B8"),
                            permissions = r.safeLong("permissions", 0L),
                            description = r.safeString("description"),
                        )
                    )
                }
                return out
            }
            fun parseChannels(arr: JSONArray?): List<GuildTemplateChannelSpecUi> {
                if (arr == null) return emptyList()
                val out = ArrayList<GuildTemplateChannelSpecUi>(arr.length())
                for (i in 0 until arr.length()) {
                    val c = arr.optJSONObject(i) ?: continue
                    out.add(
                        GuildTemplateChannelSpecUi(
                            kind = c.safeString("kind", "text"),
                            category = c.safeString("category"),
                            name = c.safeString("name"),
                            topic = c.safeString("topic"),
                            userLimit = c.optInt("userLimit", 0),
                            bitrateKbps = c.optInt("bitrateKbps", 64),
                        )
                    )
                }
                return out
            }
            val topRoles = parseRoles(root.optJSONArray("managementRoles"))
            val tplArr = root.optJSONArray("templates")
            val templates = ArrayList<GuildTemplateSpecUi>(tplArr?.length() ?: 0)
            if (tplArr != null) {
                for (i in 0 until tplArr.length()) {
                    val t = tplArr.optJSONObject(i) ?: continue
                    val key = t.safeString("key")
                    if (key.isEmpty()) continue
                    templates.add(
                        GuildTemplateSpecUi(
                            key = key,
                            name = t.safeString("name"),
                            description = t.safeString("description"),
                            iconText = t.safeString("iconText"),
                            iconColor = t.safeString("iconColor", "#6366F1"),
                            textChannels = parseChannels(t.optJSONArray("textChannels")),
                            voiceChannels = parseChannels(t.optJSONArray("voiceChannels")),
                            managementRoles = parseRoles(t.optJSONArray("managementRoles")).ifEmpty { topRoles },
                        )
                    )
                }
            }
            GuildTemplatesCatalogUi(
                lang = root.safeString("lang", "en"),
                managementRoles = topRoles,
                templates = templates,
            )
        }.getOrElse {
            CohavoraLog.w(LOG_TAG, "parseGuildTemplatesCatalogFallback", it)
            GuildTemplatesCatalogUi("en", emptyList(), emptyList())
        }
    }
}
