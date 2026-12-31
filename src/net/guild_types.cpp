// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/net/guild_types.h"

#include <QtCore/QJsonArray>

namespace OpenMeeting {
namespace {

qint64 readGuildInt64(const QJsonObject &obj, const QString &key, qint64 fallback = 0) {
    const QJsonValue v = obj.value(key);
    if (v.isUndefined() || v.isNull()) return fallback;
    if (v.isString()) {
        bool ok = false;
        const qint64 parsed = v.toString().toLongLong(&ok);
        return ok ? parsed : fallback;
    }
    return static_cast<qint64>(v.toDouble(static_cast<double>(fallback)));
}

QString readStringWithAlias(
    const QJsonObject &obj,
    const QString &primaryKey,
    const QString &aliasKey = QString()) {
    const QJsonValue v = obj.value(primaryKey);
    if (v.isString()) {
        return v.toString();
    }
    if (!aliasKey.isEmpty()) {
        const QJsonValue alias = obj.value(aliasKey);
        if (alias.isString()) {
            return alias.toString();
        }
    }
    return {};
}

QStringList readGuildStringList(const QJsonValue &val) {
    QStringList out;
    if (!val.isArray()) return out;
    for (const auto &item : val.toArray()) {
        const QString s = item.toString().trimmed();
        if (!s.isEmpty()) out.push_back(s);
    }
    return out;
}

std::vector<MessageReaction> readReactions(const QJsonValue &val) {
    std::vector<MessageReaction> out;
    if (!val.isArray()) return out;
    const QJsonArray arr = val.toArray();
    out.reserve(static_cast<size_t>(arr.size()));
    for (const auto &item : arr) {
        if (item.isObject()) {
            MessageReaction r = parseMessageReaction(item.toObject());
            if (!r.emoji.isEmpty()) {
                out.push_back(std::move(r));
            }
        }
    }
    return out;
}

} // namespace

UploadedMediaInfo parseUploadedMediaResponse(const QJsonObject &obj) {
    UploadedMediaInfo info;
    info.mediaId = readStringWithAlias(obj, QStringLiteral("mediaId"), QStringLiteral("mediaID"));
    info.url = obj.value(QStringLiteral("url")).toString();
    info.mimeType = obj.value(QStringLiteral("mimeType")).toString();
    info.sizeBytes = readGuildInt64(obj, QStringLiteral("sizeBytes"));
    info.width = obj.value(QStringLiteral("width")).toInt(0);
    info.height = obj.value(QStringLiteral("height")).toInt(0);
    return info;
}

GuildRole parseGuildRole(const QJsonObject &obj) {
    GuildRole r;
    r.roleId = readStringWithAlias(obj, QStringLiteral("roleId"), QStringLiteral("roleID"));
    r.guildId = readStringWithAlias(obj, QStringLiteral("guildId"), QStringLiteral("guildID"));
    r.key = obj.value(QStringLiteral("key")).toString();
    r.name = obj.value(QStringLiteral("name")).toString();
    r.description = obj.value(QStringLiteral("description")).toString();
    r.colorHex = obj.value(QStringLiteral("colorHex")).toString();
    r.permissions = readGuildInt64(obj, QStringLiteral("permissions"));
    r.position = obj.value(QStringLiteral("position")).toInt(0);
    r.isSystem = obj.value(QStringLiteral("isSystem")).toBool(false);
    r.hoist = obj.value(QStringLiteral("hoist")).toBool(false);
    r.mentionable = obj.value(QStringLiteral("mentionable")).toBool(false);
    return r;
}

GuildChannel parseGuildChannel(const QJsonObject &obj) {
    GuildChannel ch;
    ch.channelId = readStringWithAlias(obj, QStringLiteral("channelId"), QStringLiteral("channelID"));
    ch.guildId = readStringWithAlias(obj, QStringLiteral("guildId"), QStringLiteral("guildID"));
    ch.parentId = readStringWithAlias(obj, QStringLiteral("parentId"), QStringLiteral("parentID"));
    ch.kind = obj.value(QStringLiteral("kind")).toString();
    ch.name = obj.value(QStringLiteral("name")).toString();
    ch.topic = obj.value(QStringLiteral("topic")).toString();
    ch.position = obj.value(QStringLiteral("position")).toInt(0);
    ch.userLimit = obj.value(QStringLiteral("userLimit")).toInt(0);
    ch.bitrateKbps = obj.value(QStringLiteral("bitrateKbps")).toInt(64);
    ch.defaultCollapsed = obj.value(QStringLiteral("defaultCollapsed")).toBool(false);
    ch.locked = obj.value(QStringLiteral("locked")).toBool(false);
    ch.exposeVoicePresence = obj.value(QStringLiteral("exposeVoicePresence")).toBool(false);
    const QJsonValue ovVal = obj.value(QStringLiteral("overwrites"));
    if (ovVal.isArray()) {
        const QJsonArray arr = ovVal.toArray();
        ch.overwrites.reserve(static_cast<size_t>(arr.size()));
        for (const auto &item : arr) {
            if (!item.isObject()) continue;
            const QJsonObject ovObj = item.toObject();
            ChannelPermOverwrite ov;
            ov.targetType = ovObj.value(QStringLiteral("targetType")).toString().trimmed();
            ov.targetId = readStringWithAlias(ovObj, QStringLiteral("targetId"), QStringLiteral("targetID"));
            ov.allow = readGuildInt64(ovObj, QStringLiteral("allow"));
            ov.deny = readGuildInt64(ovObj, QStringLiteral("deny"));
            if (!ov.targetType.isEmpty()) {
                ch.overwrites.push_back(std::move(ov));
            }
        }
    }
    ch.lastMsgSeq = readGuildInt64(obj, QStringLiteral("lastMsgSeq"));
    ch.lastMsgPreview = obj.value(QStringLiteral("lastMsgPreview")).toString();
    ch.lastMsgAtMs = readGuildInt64(obj, QStringLiteral("lastMsgAtMs"));
    ch.unreadCount = obj.value(QStringLiteral("unreadCount")).toInt(0);
    ch.muteUntilMs = readGuildInt64(obj, QStringLiteral("muteUntilMs"));
    ch.followed = obj.value(QStringLiteral("followed")).toBool(false);
    ch.collapsed = obj.value(QStringLiteral("collapsed")).toBool(false);
    ch.lastReadSeq = readGuildInt64(obj, QStringLiteral("lastReadSeq"));
    return ch;
}

VoiceMemberState parseVoiceMemberState(const QJsonObject &obj) {
    VoiceMemberState st;
    st.guildId = readStringWithAlias(obj, QStringLiteral("guildId"), QStringLiteral("guildID"));
    st.channelId = readStringWithAlias(obj, QStringLiteral("channelId"), QStringLiteral("channelID"));
    st.userId = readStringWithAlias(obj, QStringLiteral("userId"), QStringLiteral("userID"));
    st.nickname = obj.value(QStringLiteral("nickname")).toString();
    st.avatarColor = obj.value(QStringLiteral("avatarColor")).toString();
    st.roleBadge = obj.value(QStringLiteral("roleBadge")).toString();
    st.selfMuted = obj.value(QStringLiteral("selfMuted")).toBool(false);
    st.selfDeafened = obj.value(QStringLiteral("selfDeafened")).toBool(false);
    st.serverMuted = obj.value(QStringLiteral("serverMuted")).toBool(false);
    st.screenSharing = obj.value(QStringLiteral("screenSharing")).toBool(false);
    st.shareTitle = obj.value(QStringLiteral("shareTitle")).toString();
    st.cameraOn = obj.value(QStringLiteral("cameraOn")).toBool(false);
    st.joinedAtMs = readGuildInt64(obj, QStringLiteral("joinedAtMs"));
    return st;
}

GuildSnapshot parseGuildSnapshot(const QJsonObject &obj) {
    GuildSnapshot g;
    g.guildId = readStringWithAlias(obj, QStringLiteral("guildId"), QStringLiteral("guildID"));
    g.name = obj.value(QStringLiteral("name")).toString();
    g.iconText = obj.value(QStringLiteral("iconText")).toString();
    g.iconColor = obj.value(QStringLiteral("iconColor")).toString();
    g.iconUrl = readStringWithAlias(obj, QStringLiteral("iconUrl"), QStringLiteral("iconURL"));
    g.description = obj.value(QStringLiteral("description")).toString();
    g.ownerUserId = readStringWithAlias(obj, QStringLiteral("ownerUserId"), QStringLiteral("ownerUserID"));
    g.templateKey = obj.value(QStringLiteral("templateKey")).toString();
    g.regionTag = obj.value(QStringLiteral("regionTag")).toString();
    g.inviteCode = obj.value(QStringLiteral("inviteCode")).toString();
    g.inviteOnly = obj.value(QStringLiteral("inviteOnly")).toBool(false);
    g.myNickname = obj.value(QStringLiteral("myNickname")).toString();
    g.muteUntilMs = readGuildInt64(obj, QStringLiteral("muteUntilMs"));
    g.allowDirectMessages = obj.value(QStringLiteral("allowDirectMessages")).toBool(true);
    g.suppressEveryone = obj.value(QStringLiteral("suppressEveryone")).toBool(false);
    g.unreadCount = obj.value(QStringLiteral("unreadCount")).toInt(0);

    const QJsonValue rolesVal = obj.value(QStringLiteral("roles"));
    if (rolesVal.isArray()) {
        const QJsonArray arr = rolesVal.toArray();
        g.roles.reserve(static_cast<size_t>(arr.size()));
        for (const auto &v : arr) {
            if (v.isObject()) g.roles.push_back(parseGuildRole(v.toObject()));
        }
    }

    g.myRoleIds = readGuildStringList(
        obj.contains(QStringLiteral("myRoleIds"))
            ? obj.value(QStringLiteral("myRoleIds"))
            : obj.value(QStringLiteral("myRoleIDs")));
    g.myPermissions = readGuildInt64(obj, QStringLiteral("myPermissions"));

    const QJsonValue chVal = obj.value(QStringLiteral("channels"));
    if (chVal.isArray()) {
        const QJsonArray arr = chVal.toArray();
        g.channels.reserve(static_cast<size_t>(arr.size()));
        for (const auto &v : arr) {
            if (v.isObject()) g.channels.push_back(parseGuildChannel(v.toObject()));
        }
    }

    const QJsonValue vsVal = obj.value(QStringLiteral("voiceStates"));
    if (vsVal.isArray()) {
        const QJsonArray arr = vsVal.toArray();
        g.voiceStates.reserve(static_cast<size_t>(arr.size()));
        for (const auto &v : arr) {
            if (v.isObject()) g.voiceStates.push_back(parseVoiceMemberState(v.toObject()));
        }
    }
    return g;
}

GuildMember parseGuildMember(const QJsonObject &obj) {
    GuildMember m;
    m.userId = readStringWithAlias(obj, QStringLiteral("userId"), QStringLiteral("userID"));
    m.account = obj.value(QStringLiteral("account")).toString();
    m.nickname = obj.value(QStringLiteral("nickname")).toString();
    m.avatarUrl = readStringWithAlias(obj, QStringLiteral("avatarUrl"), QStringLiteral("avatarURL"));
    m.signature = obj.value(QStringLiteral("signature")).toString();
    m.roleIds = readGuildStringList(
        obj.contains(QStringLiteral("roleIds"))
            ? obj.value(QStringLiteral("roleIds"))
            : obj.value(QStringLiteral("roleIDs")));
    const QString roleBadge = obj.value(QStringLiteral("roleBadge")).toString();
    m.highestRoleName = !roleBadge.isEmpty()
        ? roleBadge
        : obj.value(QStringLiteral("highestRoleName")).toString();
    const QString roleColor = obj.value(QStringLiteral("roleColor")).toString();
    m.highestRoleColor = !roleColor.isEmpty()
        ? roleColor
        : obj.value(QStringLiteral("highestRoleColor")).toString();
    m.isOwner = obj.value(QStringLiteral("isOwner")).toBool(false);
    m.online = obj.value(QStringLiteral("online")).toBool(false);
    m.presenceStatus = obj.value(QStringLiteral("presenceStatus")).toString();
    m.activeChannelId = readStringWithAlias(
        obj, QStringLiteral("activeChannelId"), QStringLiteral("activeChannelID"));
    m.activeChannelName = obj.value(QStringLiteral("activeChannelName")).toString();
    m.screenSharing = obj.value(QStringLiteral("screenSharing")).toBool(false);
    m.selfMuted = obj.value(QStringLiteral("selfMuted")).toBool(false);
    m.selfDeafened = obj.value(QStringLiteral("selfDeafened")).toBool(false);
    m.joinedAtMs = readGuildInt64(obj, QStringLiteral("joinedAtMs"));
    return m;
}

MessageReaction parseMessageReaction(const QJsonObject &obj) {
    MessageReaction r;
    r.emoji = obj.value(QStringLiteral("emoji")).toString();
    r.userIds = readGuildStringList(
        obj.contains(QStringLiteral("userIds"))
            ? obj.value(QStringLiteral("userIds"))
            : obj.value(QStringLiteral("userIDs")));
    return r;
}

ChannelMessage parseChannelMessage(const QJsonObject &obj) {
    ChannelMessage msg;
    msg.messageId = readStringWithAlias(obj, QStringLiteral("messageId"), QStringLiteral("messageID"));
    msg.guildId = readStringWithAlias(obj, QStringLiteral("guildId"), QStringLiteral("guildID"));
    msg.channelId = readStringWithAlias(obj, QStringLiteral("channelId"), QStringLiteral("channelID"));
    msg.seq = readGuildInt64(obj, QStringLiteral("seq"));
    msg.senderUserId = readStringWithAlias(
        obj, QStringLiteral("senderUserId"), QStringLiteral("senderUserID"));
    msg.senderNickname = obj.value(QStringLiteral("senderNickname")).toString();
    msg.senderAvatarUrl = readStringWithAlias(
        obj, QStringLiteral("senderAvatarUrl"), QStringLiteral("senderAvatarURL"));
    msg.senderRoleColor = obj.value(QStringLiteral("senderRoleColor")).toString();
    msg.kind = obj.value(QStringLiteral("kind")).toString(QStringLiteral("text"));
    msg.content = obj.value(QStringLiteral("content")).toString();
    msg.imageUrl = readStringWithAlias(
        obj, QStringLiteral("imageUrl"), QStringLiteral("imageURL"));
    msg.imageWidth = obj.value(QStringLiteral("imageWidth")).toInt(0);
    msg.imageHeight = obj.value(QStringLiteral("imageHeight")).toInt(0);
    msg.inviteChannelId = readStringWithAlias(
        obj, QStringLiteral("inviteChannelId"), QStringLiteral("inviteChannelID"));
    msg.inviteChannelName = obj.value(QStringLiteral("inviteChannelName")).toString();
    msg.replyToId = readStringWithAlias(obj, QStringLiteral("replyToId"), QStringLiteral("replyToID"));
    msg.replySenderName = obj.value(QStringLiteral("replySenderName")).toString();
    msg.replyPreview = obj.value(QStringLiteral("replyPreview")).toString();
    msg.mentions = readGuildStringList(obj.value(QStringLiteral("mentions")));
    msg.reactions = readReactions(obj.value(QStringLiteral("reactions")));
    msg.pinned = obj.value(QStringLiteral("pinned")).toBool(false);
    msg.createdAtMs = readGuildInt64(obj, QStringLiteral("createdAtMs"));
    msg.deleted = obj.value(QStringLiteral("deleted")).toBool(false);
    return msg;
}

DmThread parseDmThread(const QJsonObject &obj) {
    DmThread t;
    t.threadId = readStringWithAlias(obj, QStringLiteral("threadId"), QStringLiteral("threadID"));
    t.peerUserId = readStringWithAlias(obj, QStringLiteral("peerUserId"), QStringLiteral("peerUserID"));
    t.peerNickname = obj.value(QStringLiteral("peerNickname")).toString();
    t.peerAvatarUrl = readStringWithAlias(
        obj, QStringLiteral("peerAvatarUrl"), QStringLiteral("peerAvatarURL"));
    t.peerSignature = obj.value(QStringLiteral("peerSignature")).toString();
    t.isSystem = obj.value(QStringLiteral("isSystem")).toBool(false);
    t.systemBadge = obj.value(QStringLiteral("systemBadge")).toString();
    t.online = obj.value(QStringLiteral("online")).toBool(false);
    t.lastSeq = readGuildInt64(obj, QStringLiteral("lastSeq"));
    t.lastPreview = obj.value(QStringLiteral("lastPreview")).toString();
    t.lastMsgAtMs = readGuildInt64(obj, QStringLiteral("lastMsgAtMs"));
    t.lastReadSeq = readGuildInt64(obj, QStringLiteral("lastReadSeq"));
    t.unreadCount = obj.value(QStringLiteral("unreadCount")).toInt(0);
    return t;
}

DmMessage parseDmMessage(const QJsonObject &obj) {
    DmMessage msg;
    msg.messageId = readStringWithAlias(obj, QStringLiteral("messageId"), QStringLiteral("messageID"));
    msg.threadId = readStringWithAlias(obj, QStringLiteral("threadId"), QStringLiteral("threadID"));
    msg.seq = readGuildInt64(obj, QStringLiteral("seq"));
    msg.senderUserId = readStringWithAlias(
        obj, QStringLiteral("senderUserId"), QStringLiteral("senderUserID"));
    msg.senderNickname = obj.value(QStringLiteral("senderNickname")).toString();
    msg.senderAvatarUrl = readStringWithAlias(
        obj, QStringLiteral("senderAvatarUrl"), QStringLiteral("senderAvatarURL"));
    msg.kind = obj.value(QStringLiteral("kind")).toString(QStringLiteral("text"));
    msg.content = obj.value(QStringLiteral("content")).toString();
    msg.imageUrl = readStringWithAlias(
        obj, QStringLiteral("imageUrl"), QStringLiteral("imageURL"));
    msg.imageWidth = obj.value(QStringLiteral("imageWidth")).toInt(0);
    msg.imageHeight = obj.value(QStringLiteral("imageHeight")).toInt(0);
    msg.inviteGuildId = readStringWithAlias(
        obj, QStringLiteral("inviteGuildId"), QStringLiteral("inviteGuildID"));
    msg.inviteChannelId = readStringWithAlias(
        obj, QStringLiteral("inviteChannelId"), QStringLiteral("inviteChannelID"));
    msg.inviteChannelName = obj.value(QStringLiteral("inviteChannelName")).toString();
    msg.replyToId = readStringWithAlias(obj, QStringLiteral("replyToId"), QStringLiteral("replyToID"));
    msg.replyPreview = obj.value(QStringLiteral("replyPreview")).toString();
    msg.reactions = readReactions(obj.value(QStringLiteral("reactions")));
    msg.createdAtMs = readGuildInt64(obj, QStringLiteral("createdAtMs"));
    return msg;
}

std::vector<GuildSnapshot> parseJoinedGuildsResponse(const QJsonValue &data) {
    std::vector<GuildSnapshot> out;
    QJsonArray arr;
    if (data.isArray()) {
        arr = data.toArray();
    } else if (data.isObject()) {
        arr = data.toObject().value(QStringLiteral("guilds")).toArray();
    }
    out.reserve(static_cast<size_t>(arr.size()));
    for (const auto &v : arr) {
        if (v.isObject()) out.push_back(parseGuildSnapshot(v.toObject()));
    }
    return out;
}

GuildSnapshot parseSingleGuildResponse(const QJsonObject &obj) {
    if (obj.value(QStringLiteral("guild")).isObject()) {
        return parseGuildSnapshot(obj.value(QStringLiteral("guild")).toObject());
    }
    return parseGuildSnapshot(obj);
}

UpsertGuildRoleResponse parseUpsertGuildRoleResponse(const QJsonObject &obj) {
    UpsertGuildRoleResponse resp;
    if (obj.value(QStringLiteral("role")).isObject()) {
        resp.role = parseGuildRole(obj.value(QStringLiteral("role")).toObject());
    } else if (obj.contains(QStringLiteral("roleId")) || obj.contains(QStringLiteral("roleID"))) {
        resp.role = parseGuildRole(obj);
    }
    const QJsonArray arr = obj.value(QStringLiteral("roles")).toArray();
    resp.roles.reserve(static_cast<size_t>(arr.size()));
    for (const auto &v : arr) {
        if (v.isObject()) resp.roles.push_back(parseGuildRole(v.toObject()));
    }
    return resp;
}

DeleteGuildRoleResponse parseDeleteGuildRoleResponse(const QJsonObject &obj) {
    DeleteGuildRoleResponse resp;
    resp.guildId = readStringWithAlias(obj, QStringLiteral("guildId"), QStringLiteral("guildID"));
    resp.roleId = readStringWithAlias(obj, QStringLiteral("roleId"), QStringLiteral("roleID"));
    const QJsonArray arr = obj.value(QStringLiteral("roles")).toArray();
    resp.roles.reserve(static_cast<size_t>(arr.size()));
    for (const auto &v : arr) {
        if (v.isObject()) resp.roles.push_back(parseGuildRole(v.toObject()));
    }
    return resp;
}

GuildBan parseGuildBan(const QJsonObject &obj) {
    GuildBan b;
    b.guildId = readStringWithAlias(obj, QStringLiteral("guildId"), QStringLiteral("guildID"));
    b.userId = readStringWithAlias(obj, QStringLiteral("userId"), QStringLiteral("userID"));
    b.account = obj.value(QStringLiteral("account")).toString();
    b.nickname = obj.value(QStringLiteral("nickname")).toString();
    b.avatarUrl = readStringWithAlias(obj, QStringLiteral("avatarUrl"), QStringLiteral("avatarURL"));
    b.operatorUserId = readStringWithAlias(
        obj, QStringLiteral("operatorUserId"), QStringLiteral("operatorUserID"));
    b.operatorNickname = obj.value(QStringLiteral("operatorNickname")).toString();
    b.reason = obj.value(QStringLiteral("reason")).toString();
    b.createdAtMs = readGuildInt64(obj, QStringLiteral("createdAtMs"));
    return b;
}

GuildBan parseSingleGuildBanResponse(const QJsonObject &obj) {
    if (obj.value(QStringLiteral("ban")).isObject()) {
        return parseGuildBan(obj.value(QStringLiteral("ban")).toObject());
    }
    return parseGuildBan(obj);
}

ListGuildBansResponse parseListGuildBansResponse(const QJsonObject &obj) {
    ListGuildBansResponse resp;
    resp.guildId = readStringWithAlias(obj, QStringLiteral("guildId"), QStringLiteral("guildID"));
    resp.total = readGuildInt64(obj, QStringLiteral("total"));
    const QJsonArray arr = obj.value(QStringLiteral("bans")).toArray();
    resp.bans.reserve(static_cast<size_t>(arr.size()));
    for (const auto &v : arr) {
        if (v.isObject()) resp.bans.push_back(parseGuildBan(v.toObject()));
    }
    if (resp.total == 0 && !resp.bans.empty()) {
        resp.total = static_cast<qint64>(resp.bans.size());
    }
    return resp;
}

GuildInviteResponse parseGuildInviteResponse(const QJsonObject &obj) {
    GuildInviteResponse resp;
    resp.guildId = readStringWithAlias(obj, QStringLiteral("guildId"), QStringLiteral("guildID"));
    resp.channelId = readStringWithAlias(obj, QStringLiteral("channelId"), QStringLiteral("channelID"));
    resp.inviteCode = obj.value(QStringLiteral("inviteCode")).toString();
    resp.expiresAtMs = readGuildInt64(obj, QStringLiteral("expiresAtMs"));
    return resp;
}

GuildListMembersResponse parseGuildListMembersResponse(const QJsonObject &obj) {
    GuildListMembersResponse resp;
    resp.guildId = readStringWithAlias(obj, QStringLiteral("guildId"), QStringLiteral("guildID"));
    resp.total = readGuildInt64(obj, QStringLiteral("total"));
    const QJsonArray arr = obj.value(QStringLiteral("members")).toArray();
    resp.members.reserve(static_cast<size_t>(arr.size()));
    for (const auto &v : arr) {
        if (v.isObject()) resp.members.push_back(parseGuildMember(v.toObject()));
    }
    if (resp.total == 0 && !resp.members.empty()) {
        resp.total = static_cast<qint64>(resp.members.size());
    }
    return resp;
}

GuildChannel parseSingleChannelResponse(const QJsonObject &obj) {
    if (obj.value(QStringLiteral("channel")).isObject()) {
        return parseGuildChannel(obj.value(QStringLiteral("channel")).toObject());
    }
    return parseGuildChannel(obj);
}

JoinGuildVoiceResponse parseJoinGuildVoiceResponse(const QJsonObject &obj) {
    JoinGuildVoiceResponse resp;
    resp.guildId = readStringWithAlias(obj, QStringLiteral("guildId"), QStringLiteral("guildID"));
    resp.channelId = readStringWithAlias(obj, QStringLiteral("channelId"), QStringLiteral("channelID"));
    resp.roomName = obj.value(QStringLiteral("roomName")).toString();
    resp.livekitUrl = readStringWithAlias(obj, QStringLiteral("livekitUrl"), QStringLiteral("url"));
    resp.token = obj.value(QStringLiteral("token")).toString();
    if (obj.value(QStringLiteral("voiceState")).isObject()) {
        resp.voiceState = parseVoiceMemberState(obj.value(QStringLiteral("voiceState")).toObject());
        if (resp.voiceState.guildId.isEmpty()) resp.voiceState.guildId = resp.guildId;
        if (resp.voiceState.channelId.isEmpty()) resp.voiceState.channelId = resp.channelId;
    }
    const QJsonArray arr = obj.value(QStringLiteral("voiceStates")).toArray();
    resp.voiceStates.reserve(static_cast<size_t>(arr.size()));
    for (const auto &v : arr) {
        if (!v.isObject()) continue;
        VoiceMemberState st = parseVoiceMemberState(v.toObject());
        if (st.guildId.isEmpty()) st.guildId = resp.guildId;
        if (st.channelId.isEmpty()) st.channelId = resp.channelId;
        resp.voiceStates.push_back(std::move(st));
    }
    if (resp.voiceStates.empty() && !resp.voiceState.userId.isEmpty()) {
        resp.voiceStates.push_back(resp.voiceState);
    } else if (resp.voiceState.userId.isEmpty() && resp.voiceStates.size() == 1) {
        resp.voiceState = resp.voiceStates.front();
    }
    return resp;
}

VoiceMemberState parseSingleVoiceStateResponse(const QJsonObject &obj) {
    if (obj.value(QStringLiteral("voiceState")).isObject()) {
        return parseVoiceMemberState(obj.value(QStringLiteral("voiceState")).toObject());
    }
    return parseVoiceMemberState(obj);
}

ChannelMessageHistoryResponse parseChannelMessageHistoryResponse(const QJsonObject &obj) {
    ChannelMessageHistoryResponse resp;
    resp.guildId = readStringWithAlias(obj, QStringLiteral("guildId"), QStringLiteral("guildID"));
    resp.channelId = readStringWithAlias(obj, QStringLiteral("channelId"), QStringLiteral("channelID"));
    resp.hasMore = obj.value(QStringLiteral("hasMore")).toBool(false);
    resp.latestSeq = readGuildInt64(obj, QStringLiteral("latestSeq"));
    const QJsonArray arr = obj.value(QStringLiteral("messages")).toArray();
    resp.messages.reserve(static_cast<size_t>(arr.size()));
    for (const auto &v : arr) {
        if (v.isObject()) resp.messages.push_back(parseChannelMessage(v.toObject()));
    }
    return resp;
}

ChannelMessageSearchResponse parseChannelMessageSearchResponse(const QJsonObject &obj) {
    ChannelMessageSearchResponse resp;
    resp.total = readGuildInt64(obj, QStringLiteral("total"));
    const QJsonArray arr = obj.value(QStringLiteral("messages")).toArray();
    resp.messages.reserve(static_cast<size_t>(arr.size()));
    for (const auto &v : arr) {
        if (v.isObject()) resp.messages.push_back(parseChannelMessage(v.toObject()));
    }
    if (resp.total == 0 && !resp.messages.empty()) {
        resp.total = static_cast<qint64>(resp.messages.size());
    }
    return resp;
}

ChannelMessage parseSingleChannelMessageResponse(const QJsonObject &obj) {
    if (obj.value(QStringLiteral("message")).isObject()) {
        return parseChannelMessage(obj.value(QStringLiteral("message")).toObject());
    }
    return parseChannelMessage(obj);
}

std::vector<DmThread> parseDmThreadListResponse(const QJsonValue &data) {
    std::vector<DmThread> out;
    QJsonArray arr;
    if (data.isArray()) {
        arr = data.toArray();
    } else if (data.isObject()) {
        arr = data.toObject().value(QStringLiteral("threads")).toArray();
    }
    out.reserve(static_cast<size_t>(arr.size()));
    for (const auto &v : arr) {
        if (v.isObject()) out.push_back(parseDmThread(v.toObject()));
    }
    return out;
}

DmThread parseSingleDmThreadResponse(const QJsonObject &obj) {
    if (obj.value(QStringLiteral("thread")).isObject()) {
        return parseDmThread(obj.value(QStringLiteral("thread")).toObject());
    }
    return parseDmThread(obj);
}

DmHistoryResponse parseDmHistoryResponse(const QJsonObject &obj) {
    DmHistoryResponse resp;
    resp.threadId = readStringWithAlias(obj, QStringLiteral("threadId"), QStringLiteral("threadID"));
    resp.hasMore = obj.value(QStringLiteral("hasMore")).toBool(false);
    resp.latestSeq = readGuildInt64(obj, QStringLiteral("latestSeq"));
    const QJsonArray arr = obj.value(QStringLiteral("messages")).toArray();
    resp.messages.reserve(static_cast<size_t>(arr.size()));
    for (const auto &v : arr) {
        if (v.isObject()) resp.messages.push_back(parseDmMessage(v.toObject()));
    }
    return resp;
}

DmMessage parseSingleDmMessageResponse(const QJsonObject &obj) {
    if (obj.value(QStringLiteral("message")).isObject()) {
        return parseDmMessage(obj.value(QStringLiteral("message")).toObject());
    }
    return parseDmMessage(obj);
}

SendDmMessageResponse parseSendDmMessageResponse(const QJsonObject &obj) {
    SendDmMessageResponse resp;
    if (obj.value(QStringLiteral("thread")).isObject()) {
        resp.thread = parseDmThread(obj.value(QStringLiteral("thread")).toObject());
    }
    resp.message = parseSingleDmMessageResponse(obj);
    return resp;
}

} // namespace OpenMeeting
