// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/contact_types.h"
#include "src/net/guild_types.h"
#include "src/net/http_types.h"

#include <QtCore/QDateTime>
#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include <functional>
#include <optional>
#include <vector>

namespace OpenMeeting {

class SessionManager;
class UserEventStreamClient;
struct EventStreamHello;

class GuildCatalogController final : public QObject {
    Q_OBJECT
public:
    struct Backend {
        std::function<void(ResultCallback<std::vector<GuildSnapshot>>)> listJoinedGuilds;
        std::function<void(const CreateGuildRequest &, ResultCallback<GuildSnapshot>)> createGuild;
        std::function<void(const UpdateGuildRequest &, ResultCallback<GuildSnapshot>)> updateGuild;
        std::function<void(const QString &, ResultCallback<bool>)> deleteGuild;
        std::function<void(const QString &, ResultCallback<GuildSnapshot>)> joinGuildByInvite;
        std::function<void(const QString &, ResultCallback<bool>)> leaveGuild;
        std::function<void(const KickGuildMemberRequest &, ResultCallback<bool>)> kickMember;
        std::function<void(const CreateGuildInviteRequest &, ResultCallback<GuildInviteResponse>)> createInvite;
        std::function<void(const GuildListMembersRequest &, ResultCallback<GuildListMembersResponse>)> listMembers;
        std::function<void(const UpdateGuildMemberRolesRequest &, ResultCallback<GuildMember>)> updateMemberRoles;
        std::function<void(const UpsertGuildRoleRequest &, ResultCallback<UpsertGuildRoleResponse>)> upsertRole;
        std::function<void(const DeleteGuildRoleRequest &, ResultCallback<DeleteGuildRoleResponse>)> deleteRole;
        std::function<void(const ListGuildBansRequest &, ResultCallback<ListGuildBansResponse>)> listBans;
        std::function<void(const BanGuildMemberRequest &, ResultCallback<GuildBan>)> banMember;
        std::function<void(const UnbanGuildMemberRequest &, ResultCallback<bool>)> unbanMember;
        std::function<void(const KickVoiceMemberRequest &, ResultCallback<bool>)> kickVoiceMember;
        std::function<void(const CreateGuildChannelRequest &, ResultCallback<GuildChannel>)> createChannel;
        std::function<void(const UpdateGuildChannelRequest &, ResultCallback<GuildChannel>)> updateChannel;
        std::function<void(const QString &, const QString &, ResultCallback<bool>)> deleteChannel;
        std::function<void(const SetGuildPrefRequest &, ResultCallback<bool>)> setPreference;
    };

    GuildCatalogController(SessionManager &session,
                           UserEventStreamClient &eventStream,
                           QObject *parent = nullptr);
    GuildCatalogController(SessionManager &session,
                           UserEventStreamClient &eventStream,
                           Backend backend,
                           QObject *parent = nullptr);
    ~GuildCatalogController() override = default;

    // Authoritative read-only projections
    const std::vector<GuildSnapshot> &guilds() const { return _guilds; }
    std::optional<GuildSnapshot> findGuild(const QString &guildId) const;
    std::optional<GuildChannel> findChannel(const QString &guildId, const QString &channelId) const;
    std::vector<GuildMember> membersForGuild(const QString &guildId) const;
    std::vector<VoiceMemberState> voiceStatesForChannel(const QString &guildId, const QString &channelId) const;
    std::optional<VoiceMemberState> findVoiceMemberState(const QString &guildId, const QString &userId) const;

    const QString &selectedGuildId() const { return _selectedGuildId; }
    const QString &selectedTextChannelId() const { return _selectedTextChannelId; }
    bool isTextChannelActivelyViewed() const { return _textChannelActivelyViewed; }
    void setSelectedGuildId(const QString &guildId);
    void setSelectedTextChannelId(const QString &channelId);
    void setTextChannelActivelyViewed(bool activelyViewed);

    bool hasPermission(const QString &guildId, qint64 requiredFlag) const;
    qint64 effectiveChannelPermissions(const QString &guildId, const QString &channelId) const;
    bool hasChannelPermission(const QString &guildId, const QString &channelId, qint64 requiredFlag) const;
    bool canEditChannel(const QString &guildId, const QString &channelId) const;
    bool canBypassChannelLock(const QString &guildId, const QString &channelId) const;
    bool isGuildMutedAt(const QString &guildId, qint64 nowMs = QDateTime::currentMSecsSinceEpoch()) const;
    bool isChannelMutedAt(const QString &guildId,
                          const QString &channelId,
                          qint64 nowMs = QDateTime::currentMSecsSinceEpoch()) const;
    int totalUnreadCount() const { return _totalUnreadCount; }
    bool isLoading() const { return _loading; }
    const QString &lastError() const { return _lastError; }

    static QString templatesCatalogJson(const QString &langCode);

    // Business actions
    bool refreshJoinedGuilds(ResultCallback<std::vector<GuildSnapshot>> callback = {});
    bool createGuild(const CreateGuildRequest &request, ResultCallback<GuildSnapshot> callback = {});
    bool updateGuild(const UpdateGuildRequest &request, ResultCallback<GuildSnapshot> callback = {});
    bool deleteGuild(const QString &guildId, ResultCallback<bool> callback = {});
    bool joinGuildByInvite(const QString &inviteCode, ResultCallback<GuildSnapshot> callback = {});
    bool leaveGuild(const QString &guildId, ResultCallback<bool> callback = {});
    bool kickGuildMember(const KickGuildMemberRequest &request, ResultCallback<bool> callback = {});
    bool createInvite(const CreateGuildInviteRequest &request, ResultCallback<GuildInviteResponse> callback = {});
    bool refreshGuildMembers(const QString &guildId,
                             const QString &keyword = {},
                             qint64 offset = 0,
                             qint64 limit = 200,
                             ResultCallback<GuildListMembersResponse> callback = {});
    bool updateMemberRoles(const UpdateGuildMemberRolesRequest &request,
                           ResultCallback<GuildMember> callback = {});
    bool upsertGuildRole(const UpsertGuildRoleRequest &request,
                         ResultCallback<UpsertGuildRoleResponse> callback = {});
    bool deleteGuildRole(const DeleteGuildRoleRequest &request,
                         ResultCallback<DeleteGuildRoleResponse> callback = {});
    bool listGuildBans(const ListGuildBansRequest &request,
                       ResultCallback<ListGuildBansResponse> callback = {});
    bool banGuildMember(const BanGuildMemberRequest &request,
                        ResultCallback<GuildBan> callback = {});
    bool unbanGuildMember(const UnbanGuildMemberRequest &request,
                          ResultCallback<bool> callback = {});
    bool kickVoiceMember(const KickVoiceMemberRequest &request, ResultCallback<bool> callback = {});
    bool createChannel(const CreateGuildChannelRequest &request, ResultCallback<GuildChannel> callback = {});
    bool updateChannel(const UpdateGuildChannelRequest &request, ResultCallback<GuildChannel> callback = {});
    bool deleteChannel(const QString &guildId, const QString &channelId, ResultCallback<bool> callback = {});
    bool setGuildDndDuration(const QString &guildId, int durationMinutes, ResultCallback<bool> callback = {});
    bool setChannelDndDuration(const QString &guildId,
                               const QString &channelId,
                               int durationMinutes,
                               ResultCallback<bool> callback = {});
    bool setGuildPreference(const SetGuildPrefRequest &request, ResultCallback<bool> callback = {});
    void markChannelReadLocal(const QString &guildId, const QString &channelId, qint64 lastReadSeq);
    void applyOptimisticVoiceState(const VoiceMemberState &state, bool leftChannel = false);
    void applyChannelVoiceStatesSnapshot(const QString &guildId,
                                         const QString &channelId,
                                         const std::vector<VoiceMemberState> &channelStates);

    // Incremental event stream hooks
    void applyGuildJoinedEvent(const QJsonObject &payload);
    void applyGuildLeftEvent(const QJsonObject &payload);
    void applyGuildStructureUpdatedEvent(const QJsonObject &payload);
    void applyGuildMemberRoleUpdatedEvent(const QJsonObject &payload);
    void applyGuildVoiceStateUpdatedEvent(const QJsonObject &payload);
    void applyChannelMessageCreatedEvent(const QJsonObject &payload);
    void applyPresenceBatchEvent(const std::vector<UserPresence> &items);
    void handleHelloReceived(const EventStreamHello &hello);
    void handleSyncResetRequired();

signals:
    void guildsChanged();
    void guildUpdated(const QString &guildId);
    void channelDeleted(const QString &guildId, const QString &channelId);
    void selectedGuildChanged(const QString &guildId);
    void selectedTextChannelChanged(const QString &guildId, const QString &channelId);
    void guildMembersChanged(const QString &guildId);
    void guildVoiceStatesChanged(const QString &guildId);
    void unreadCountsChanged(int totalUnread);
    void loadingStateChanged(bool loading);
    void errorOccurred(const QString &message);

private:
    struct RequestContext {
        quint64 authGeneration = 0;
        quint64 httpRevision = 0;
        QString serverUrl;
        QString userId;
    };

    struct GuildPrefFieldRevisions {
        quint64 muteRev = 0;
        quint64 allowDmRev = 0;
        quint64 suppressEveryoneRev = 0;
        quint64 nicknameRev = 0;
    };
    struct ChannelPrefFieldRevisions {
        quint64 muteRev = 0;
        quint64 followedRev = 0;
        quint64 collapsedRev = 0;
        quint64 readSeqRev = 0;
    };

    static Backend defaultBackend(SessionManager &session);
    static void recomputeMyGuildPermissions(
        GuildSnapshot &guild,
        const QString &selfUserId,
        bool allowEmptyRoleSetZero = false);
    std::optional<RequestContext> captureContext() const;
    bool isContextCurrent(const RequestContext &ctx) const;
    void resetForSessionChange();
    void syncGuildWatchSubscription();
    void syncGuildMemberPresenceWatch(const QString &guildId);
    void ensureValidSelection();
    QString firstTextChannelIdForGuild(const GuildSnapshot &guild) const;
    void upsertGuildLocal(GuildSnapshot guild);
    bool removeGuildLocal(const QString &guildId);
    void recomputeUnreadTotals();
    void bumpGuildPreferenceRevisions(const GuildSnapshot &guild);

    SessionManager &_session;
    UserEventStreamClient &_eventStream;
    Backend _backend;

    std::vector<GuildSnapshot> _guilds;
    QHash<QString, std::vector<GuildMember>> _membersByGuild;
    QHash<QString, QString> _lastTextChannelByGuild;
    QHash<QString, GuildPrefFieldRevisions> _guildPrefRevisions;
    QHash<QString, ChannelPrefFieldRevisions> _channelPrefRevisions;
    quint64 _nextPrefRevision = 0;
    QString _selectedGuildId;
    QString _selectedTextChannelId;
    bool _textChannelActivelyViewed = true;
    int _totalUnreadCount = 0;
    bool _loading = false;
    bool _hasSyncedOnce = false;
    QString _lastError;
    quint64 _listGeneration = 0;
};

} // namespace OpenMeeting
