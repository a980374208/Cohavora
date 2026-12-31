// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/guild/guild_templates.h"

#include <QtCore/QJsonObject>
#include <QtCore/QMetaType>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include <optional>
#include <vector>

namespace OpenMeeting {

constexpr int kGuildNotFoundCode = 320001;
constexpr int kGuildInviteInvalidCode = 320002;
constexpr int kGuildPermissionDeniedCode = 320003;
constexpr int kChannelNotFoundCode = 320004;
constexpr int kVoiceChannelFullCode = 320005;
constexpr int kDmBlockedByPrivacyCode = 320006;
constexpr int kGuildOwnerCannotLeaveCode = 320007;
constexpr int kChannelPasswordInvalidCode = 320008;

namespace GuildPerm {
inline constexpr qint64 View = cohavora::guild::kPermView;
inline constexpr qint64 SendMsg = cohavora::guild::kPermSendMsg;
inline constexpr qint64 ManageMsg = cohavora::guild::kPermManageMsg;
inline constexpr qint64 ManageTextCh = cohavora::guild::kPermManageTextCh;
inline constexpr qint64 ConnectVoice = cohavora::guild::kPermConnectVoice;
inline constexpr qint64 SpeakVoice = cohavora::guild::kPermSpeakVoice;
inline constexpr qint64 ShareScreen = cohavora::guild::kPermShareScreen;
inline constexpr qint64 KickVoice = cohavora::guild::kPermKickVoice;
inline constexpr qint64 ManageVoiceCh = cohavora::guild::kPermManageVoiceCh;
inline constexpr qint64 CreateInvite = cohavora::guild::kPermCreateInvite;
inline constexpr qint64 ManageRoles = cohavora::guild::kPermManageRoles;
inline constexpr qint64 Admin = cohavora::guild::kPermAdmin;
inline constexpr qint64 UploadFiles = cohavora::guild::kPermUploadFiles;
inline constexpr qint64 MentionEveryone = cohavora::guild::kPermMentionEveryone;
inline constexpr qint64 AddReactions = cohavora::guild::kPermAddReactions;
inline constexpr qint64 ReplyPosts = cohavora::guild::kPermReplyPosts;
inline constexpr qint64 PassiveConnectVoice = cohavora::guild::kPermPassiveConnectVoice;
inline constexpr qint64 PlaySoundtrack = cohavora::guild::kPermPlaySoundtrack;
inline constexpr qint64 ServerDeafenMembers = cohavora::guild::kPermServerDeafenMembers;
inline constexpr qint64 ServerMuteMembers = cohavora::guild::kPermServerMuteMembers;
inline constexpr qint64 UseVoiceActivity = cohavora::guild::kPermUseVoiceActivity;
inline constexpr qint64 StartRecording = cohavora::guild::kPermStartRecording;
inline constexpr qint64 StartTeamUp = cohavora::guild::kPermStartTeamUp;
inline constexpr qint64 All = cohavora::guild::kPermAll;
inline constexpr qint64 ExtendedMemberDefaults = cohavora::guild::kPermExtendedMemberDefaults;

constexpr bool hasPermission(qint64 mask, qint64 requiredFlag) noexcept {
    return (mask & Admin) != 0 || (mask & requiredFlag) == requiredFlag;
}
} // namespace GuildPerm

struct GuildRole {
    QString roleId;
    QString guildId;
    QString key; // "admin" | "text_admin" | "voice_admin" | "member" | "custom"
    QString name;
    QString description;
    QString colorHex;
    qint64 permissions = 0;
    int position = 0;
    bool isSystem = false;
    bool hoist = false;
    bool mentionable = false;

    bool operator==(const GuildRole &) const = default;
};

struct ChannelPermOverwrite {
    QString targetType; // "everyone" | "role" | "member"
    QString targetId;   // "everyone", roleId, or userId
    qint64 allow = 0;
    qint64 deny = 0;

    bool operator==(const ChannelPermOverwrite &) const = default;
};

struct GuildChannel {
    QString channelId;
    QString guildId;
    QString parentId;
    QString kind; // "category" | "text" | "voice"
    QString name;
    QString topic;
    int position = 0;
    int userLimit = 0;
    int bitrateKbps = 64;
    bool defaultCollapsed = false;
    bool locked = false;
    bool exposeVoicePresence = false;
    std::vector<ChannelPermOverwrite> overwrites;
    qint64 lastMsgSeq = 0;
    QString lastMsgPreview;
    qint64 lastMsgAtMs = 0;
    int unreadCount = 0;
    qint64 muteUntilMs = 0;
    bool followed = false;
    bool collapsed = false;
    qint64 lastReadSeq = 0;

    bool isCategory() const { return kind == QStringLiteral("category"); }
    bool isText() const { return kind == QStringLiteral("text"); }
    bool isVoice() const { return kind == QStringLiteral("voice"); }

    bool operator==(const GuildChannel &) const = default;
};

struct VoiceMemberState {
    QString guildId;
    QString channelId;
    QString userId;
    QString nickname;
    QString avatarColor;
    QString roleBadge;
    bool selfMuted = false;
    bool selfDeafened = false;
    bool serverMuted = false;
    bool screenSharing = false;
    QString shareTitle;
    bool cameraOn = false;
    qint64 joinedAtMs = 0;

    QString displayName() const {
        const QString nick = nickname.trimmed();
        return nick.isEmpty() ? userId : nick;
    }

    bool operator==(const VoiceMemberState &) const = default;
};

struct GuildSnapshot {
    QString guildId;
    QString name;
    QString iconText;
    QString iconColor;
    QString iconUrl;
    QString description;
    QString ownerUserId;
    QString templateKey;
    QString regionTag;
    QString inviteCode;
    bool inviteOnly = false;
    QString myNickname;
    qint64 muteUntilMs = 0;
    bool allowDirectMessages = true;
    bool suppressEveryone = false;
    int unreadCount = 0;
    std::vector<GuildRole> roles;
    QStringList myRoleIds;
    qint64 myPermissions = 0;
    std::vector<GuildChannel> channels;
    std::vector<VoiceMemberState> voiceStates;
};

struct UploadedMediaInfo {
    QString mediaId;
    QString url;
    QString mimeType;
    qint64 sizeBytes = 0;
    int width = 0;
    int height = 0;

    bool operator==(const UploadedMediaInfo &) const = default;
};

struct GuildMember {
    QString userId;
    QString account;
    QString nickname;
    QString avatarUrl;
    QString signature;
    QStringList roleIds;
    QString highestRoleName;
    QString highestRoleColor;
    bool isOwner = false;
    bool online = false;
    QString presenceStatus;
    QString activeChannelId;
    QString activeChannelName;
    bool screenSharing = false;
    bool selfMuted = false;
    bool selfDeafened = false;
    qint64 joinedAtMs = 0;

    QString displayName() const {
        const QString nick = nickname.trimmed();
        if (!nick.isEmpty()) return nick;
        const QString acc = account.trimmed();
        return acc.isEmpty() ? userId : acc;
    }

    bool operator==(const GuildMember &) const = default;
};

struct MessageReaction {
    QString emoji;
    QStringList userIds;

    bool operator==(const MessageReaction &) const = default;
};

struct ChannelMessage {
    QString messageId;
    QString guildId;
    QString channelId;
    qint64 seq = 0;
    QString senderUserId;
    QString senderNickname;
    QString senderAvatarUrl;
    QString senderRoleColor;
    QString kind; // "text" | "image" | "sticker" | "voice_invite" | "system"
    QString content;
    QString imageUrl;
    int imageWidth = 0;
    int imageHeight = 0;
    QString inviteChannelId;
    QString inviteChannelName;
    QString replyToId;
    QString replySenderName;
    QString replyPreview;
    QStringList mentions;
    std::vector<MessageReaction> reactions;
    bool pinned = false;
    qint64 createdAtMs = 0;
    bool deleted = false;

    bool operator==(const ChannelMessage &) const = default;
};

struct DmThread {
    QString threadId;
    QString peerUserId;
    QString peerNickname;
    QString peerAvatarUrl;
    QString peerSignature;
    bool isSystem = false;
    QString systemBadge;
    bool online = false;
    qint64 lastSeq = 0;
    QString lastPreview;
    qint64 lastMsgAtMs = 0;
    qint64 lastReadSeq = 0;
    int unreadCount = 0;

    QString displayName() const {
        const QString nick = peerNickname.trimmed();
        return nick.isEmpty() ? peerUserId : nick;
    }

    bool operator==(const DmThread &) const = default;
};

struct DmMessage {
    QString messageId;
    QString threadId;
    qint64 seq = 0;
    QString senderUserId;
    QString senderNickname;
    QString senderAvatarUrl;
    QString kind; // "text" | "image" | "sticker" | "voice_invite"
    QString content;
    QString imageUrl;
    int imageWidth = 0;
    int imageHeight = 0;
    QString inviteGuildId;
    QString inviteChannelId;
    QString inviteChannelName;
    QString replyToId;
    QString replyPreview;
    std::vector<MessageReaction> reactions;
    qint64 createdAtMs = 0;

    bool operator==(const DmMessage &) const = default;
};

// -------------------------------------------------------------------------
// HTTP Request & Response DTOs
// -------------------------------------------------------------------------

struct CreateGuildRequest {
    QString name;
    QString templateKey = QStringLiteral("free");
    QString iconText;
    QString iconColor;
    QString iconUrl;
    QString regionTag;
    bool inviteOnly = false;
};

struct UpdateGuildRequest {
    QString guildId;
    std::optional<QString> name;
    std::optional<QString> iconText;
    std::optional<QString> iconColor;
    std::optional<QString> iconUrl;
    std::optional<QString> description;
    std::optional<QString> regionTag;
    std::optional<bool> inviteOnly;
};

struct UpsertGuildRoleRequest {
    QString guildId;
    QString roleId; // empty creates a new custom role
    QString name;
    QString description;
    QString colorHex;
    qint64 permissions = 0;
    bool hoist = false;
    bool mentionable = false;
};

struct UpsertGuildRoleResponse {
    GuildRole role;
    std::vector<GuildRole> roles;
};

struct DeleteGuildRoleRequest {
    QString guildId;
    QString roleId;
};

struct DeleteGuildRoleResponse {
    QString guildId;
    QString roleId;
    std::vector<GuildRole> roles;
};

struct GuildBan {
    QString guildId;
    QString userId;
    QString account;
    QString nickname;
    QString avatarUrl;
    QString operatorUserId;
    QString operatorNickname;
    QString reason;
    qint64 createdAtMs = 0;

    QString displayName() const {
        const QString nick = nickname.trimmed();
        if (!nick.isEmpty()) return nick;
        const QString acc = account.trimmed();
        return acc.isEmpty() ? userId : acc;
    }

    bool operator==(const GuildBan &) const = default;
};

struct ListGuildBansRequest {
    QString guildId;
    QString keyword;
};

struct ListGuildBansResponse {
    QString guildId;
    qint64 total = 0;
    std::vector<GuildBan> bans;
};

struct BanGuildMemberRequest {
    QString guildId;
    QString targetUserId; // userId or account
    QString reason;
};

struct UnbanGuildMemberRequest {
    QString guildId;
    QString targetUserId;
};

struct KickGuildMemberRequest {
    QString guildId;
    QString targetUserId;
};

struct CreateGuildInviteRequest {
    QString guildId;
    QString channelId;
};

struct GuildInviteResponse {
    QString guildId;
    QString channelId;
    QString inviteCode;
    qint64 expiresAtMs = 0;
};

struct GuildListMembersRequest {
    QString guildId;
    QString keyword;
    qint64 offset = 0;
    qint64 limit = 200;
};

struct GuildListMembersResponse {
    QString guildId;
    qint64 total = 0;
    std::vector<GuildMember> members;
};

struct UpdateGuildMemberRolesRequest {
    QString guildId;
    QString targetUserId;
    QStringList roleIds;
};

struct KickVoiceMemberRequest {
    QString guildId;
    QString channelId;
    QString targetUserId;
    QString reason;
};

struct CreateGuildChannelRequest {
    QString guildId;
    QString parentId;
    QString kind = QStringLiteral("text"); // "category" | "text" | "voice"
    QString name;
    QString topic;
    int position = 0;
    int userLimit = 0;
    int bitrateKbps = 64;
    bool defaultCollapsed = false;
    bool exposeVoicePresence = false;
    QString password;
    std::vector<ChannelPermOverwrite> overwrites;
};

struct UpdateGuildChannelRequest {
    QString guildId;
    QString channelId;
    std::optional<QString> parentId;
    std::optional<QString> name;
    std::optional<QString> topic;
    std::optional<int> position;
    std::optional<int> userLimit;
    std::optional<int> bitrateKbps;
    std::optional<bool> defaultCollapsed;
    std::optional<bool> exposeVoicePresence;
    std::optional<QString> password;
    std::optional<std::vector<ChannelPermOverwrite>> overwrites;
};

struct SetGuildPrefRequest {
    QString guildId;
    QString channelId;
    std::optional<int> muteDurationMinutes;
    std::optional<bool> allowDirectMessages;
    std::optional<bool> suppressEveryone;
    std::optional<QString> nickname;
    std::optional<bool> followed;
    std::optional<bool> collapsed;
    std::optional<qint64> markReadSeq;
};

struct JoinGuildVoiceRequest {
    QString guildId;
    QString channelId;
    bool selfMuted = false;
    bool selfDeafened = false;
    QString password;
};

struct JoinGuildVoiceResponse {
    QString guildId;
    QString channelId;
    QString roomName;
    QString livekitUrl;
    QString token;
    VoiceMemberState voiceState;
    std::vector<VoiceMemberState> voiceStates;
};

struct UpdateGuildVoiceStateRequest {
    QString guildId;
    QString channelId;
    bool selfMuted = false;
    bool selfDeafened = false;
    bool screenSharing = false;
    QString shareTitle;
    bool cameraOn = false;
};

struct ChannelMessageHistoryRequest {
    QString guildId;
    QString channelId;
    qint64 beforeSeq = 0;
    qint64 afterSeq = 0;
    int limit = 50;
    bool pinnedOnly = false;
    QString password;
};

struct ChannelMessageHistoryResponse {
    QString guildId;
    QString channelId;
    bool hasMore = false;
    qint64 latestSeq = 0;
    std::vector<ChannelMessage> messages;
};

struct ChannelMessageSearchRequest {
    QString guildId;
    QString channelId;
    QString keyword;
    QString senderUserId;
    bool pinnedOnly = false;
    int offset = 0;
    int limit = 50;
    QString password;
};

struct ChannelMessageSearchResponse {
    qint64 total = 0;
    std::vector<ChannelMessage> messages;
};

struct SendChannelMessageRequest {
    QString guildId;
    QString channelId;
    QString kind = QStringLiteral("text"); // "text" | "image" | "sticker" | "voice_invite"
    QString content;
    QString imageUrl;
    int imageWidth = 0;
    int imageHeight = 0;
    QString inviteChannelId;
    QString inviteChannelName;
    QString replyToId;
    QStringList mentions;
    QString clientMsgId;
    QString password;
};

struct ReactChannelMessageRequest {
    QString guildId;
    QString channelId;
    QString messageId;
    QString emoji;
    bool add = true;
    QString password;
};

struct PinChannelMessageRequest {
    QString guildId;
    QString channelId;
    QString messageId;
    bool pinned = true;
};

struct DeleteChannelMessageRequest {
    QString guildId;
    QString channelId;
    QString messageId;
};

struct DmHistoryRequest {
    QString threadId;
    qint64 beforeSeq = 0;
    qint64 afterSeq = 0;
    int limit = 50;
};

struct DmHistoryResponse {
    QString threadId;
    bool hasMore = false;
    qint64 latestSeq = 0;
    std::vector<DmMessage> messages;
};

struct SendDmMessageRequest {
    QString threadId;
    QString peerUserId;
    QString kind = QStringLiteral("text"); // "text" | "image" | "sticker" | "voice_invite"
    QString content;
    QString imageUrl;
    int imageWidth = 0;
    int imageHeight = 0;
    QString inviteGuildId;
    QString inviteChannelId;
    QString inviteChannelName;
    QString replyToId;
    QString clientMsgId;
};

struct SendDmMessageResponse {
    DmThread thread;
    DmMessage message;
};

// Parsers
UploadedMediaInfo parseUploadedMediaResponse(const QJsonObject &obj);
GuildRole parseGuildRole(const QJsonObject &obj);
GuildChannel parseGuildChannel(const QJsonObject &obj);
VoiceMemberState parseVoiceMemberState(const QJsonObject &obj);
GuildSnapshot parseGuildSnapshot(const QJsonObject &obj);
GuildMember parseGuildMember(const QJsonObject &obj);
MessageReaction parseMessageReaction(const QJsonObject &obj);
ChannelMessage parseChannelMessage(const QJsonObject &obj);
DmThread parseDmThread(const QJsonObject &obj);
DmMessage parseDmMessage(const QJsonObject &obj);

std::vector<GuildSnapshot> parseJoinedGuildsResponse(const QJsonValue &data);
GuildSnapshot parseSingleGuildResponse(const QJsonObject &obj);
UpsertGuildRoleResponse parseUpsertGuildRoleResponse(const QJsonObject &obj);
DeleteGuildRoleResponse parseDeleteGuildRoleResponse(const QJsonObject &obj);
GuildBan parseGuildBan(const QJsonObject &obj);
GuildBan parseSingleGuildBanResponse(const QJsonObject &obj);
ListGuildBansResponse parseListGuildBansResponse(const QJsonObject &obj);
GuildInviteResponse parseGuildInviteResponse(const QJsonObject &obj);
GuildListMembersResponse parseGuildListMembersResponse(const QJsonObject &obj);
GuildChannel parseSingleChannelResponse(const QJsonObject &obj);
JoinGuildVoiceResponse parseJoinGuildVoiceResponse(const QJsonObject &obj);
VoiceMemberState parseSingleVoiceStateResponse(const QJsonObject &obj);
ChannelMessageHistoryResponse parseChannelMessageHistoryResponse(const QJsonObject &obj);
ChannelMessageSearchResponse parseChannelMessageSearchResponse(const QJsonObject &obj);
ChannelMessage parseSingleChannelMessageResponse(const QJsonObject &obj);
std::vector<DmThread> parseDmThreadListResponse(const QJsonValue &data);
DmThread parseSingleDmThreadResponse(const QJsonObject &obj);
DmHistoryResponse parseDmHistoryResponse(const QJsonObject &obj);
DmMessage parseSingleDmMessageResponse(const QJsonObject &obj);
SendDmMessageResponse parseSendDmMessageResponse(const QJsonObject &obj);

} // namespace OpenMeeting

Q_DECLARE_METATYPE(OpenMeeting::UploadedMediaInfo)
Q_DECLARE_METATYPE(OpenMeeting::GuildRole)
Q_DECLARE_METATYPE(OpenMeeting::GuildBan)
Q_DECLARE_METATYPE(OpenMeeting::GuildSnapshot)
Q_DECLARE_METATYPE(OpenMeeting::GuildChannel)
Q_DECLARE_METATYPE(OpenMeeting::VoiceMemberState)
Q_DECLARE_METATYPE(OpenMeeting::GuildMember)
Q_DECLARE_METATYPE(OpenMeeting::ChannelMessage)
Q_DECLARE_METATYPE(OpenMeeting::DmThread)
Q_DECLARE_METATYPE(OpenMeeting::DmMessage)
