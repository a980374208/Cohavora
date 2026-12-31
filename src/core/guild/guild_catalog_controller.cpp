// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/guild/guild_catalog_controller.h"

#include "src/core/guild/dnd_schedule_policy.h"
#include "src/core/guild/guild_templates.h"
#include "src/net/server_error_messages.h"
#include "src/net/session_manager.h"
#include "src/net/user_event_stream_client.h"

#include <QtCore/QJsonArray>
#include <QtCore/QPointer>
#include <QtCore/QSet>

#include <algorithm>
#include <limits>

namespace OpenMeeting {
namespace {

QString extractIdField(const QJsonObject &obj, const QString &camelKey, const QString &upperKey) {
    const QJsonValue v = obj.value(camelKey);
    if (v.isString()) return v.toString().trimmed();
    const QJsonValue u = obj.value(upperKey);
    if (u.isString()) return u.toString().trimmed();
    return {};
}

QString channelPrefKey(const QString &guildId, const QString &channelId) {
    return guildId + QLatin1Char('\n') + channelId;
}

int computeUnreadCountFromSeq(qint64 lastMsgSeq, qint64 lastReadSeq, int fallbackWhenNoMsgSeq = 0) {
    if (lastMsgSeq <= 0) {
        return std::max(0, fallbackWhenNoMsgSeq);
    }
    if (lastReadSeq >= lastMsgSeq) {
        return 0;
    }
    const qint64 diff = lastMsgSeq - std::max<qint64>(0, lastReadSeq);
    return static_cast<int>(std::clamp<qint64>(diff, 0, std::numeric_limits<int>::max()));
}

void mergeChannelPreservingLocalPrefs(GuildChannel &dst, const GuildChannel &incoming) {
    const int prevUnread = dst.unreadCount;
    const qint64 prevMuteUntil = dst.muteUntilMs;
    const bool prevFollowed = dst.followed;
    const bool prevCollapsed = dst.collapsed;
    const qint64 prevLastReadSeq = dst.lastReadSeq;
    const qint64 prevLastMsgSeq = dst.lastMsgSeq;
    const QString prevLastMsgPreview = dst.lastMsgPreview;
    const qint64 prevLastMsgAtMs = dst.lastMsgAtMs;

    dst = incoming;
    dst.unreadCount = prevUnread;
    dst.muteUntilMs = prevMuteUntil;
    dst.followed = prevFollowed;
    dst.collapsed = prevCollapsed;
    dst.lastReadSeq = prevLastReadSeq;
    if (dst.lastMsgSeq < prevLastMsgSeq) {
        dst.lastMsgSeq = prevLastMsgSeq;
        dst.lastMsgPreview = prevLastMsgPreview;
        dst.lastMsgAtMs = prevLastMsgAtMs;
    }
}

} // namespace

GuildCatalogController::Backend GuildCatalogController::defaultBackend(SessionManager &session) {
    Backend b;
    b.listJoinedGuilds = [&session](ResultCallback<std::vector<GuildSnapshot>> cb) {
        session.httpClient().listJoinedGuilds(std::move(cb));
    };
    b.createGuild = [&session](const CreateGuildRequest &req, ResultCallback<GuildSnapshot> cb) {
        session.httpClient().createGuild(req, std::move(cb));
    };
    b.updateGuild = [&session](const UpdateGuildRequest &req, ResultCallback<GuildSnapshot> cb) {
        session.httpClient().updateGuild(req, std::move(cb));
    };
    b.deleteGuild = [&session](const QString &guildId, ResultCallback<bool> cb) {
        session.httpClient().deleteGuild(guildId, std::move(cb));
    };
    b.joinGuildByInvite = [&session](const QString &code, ResultCallback<GuildSnapshot> cb) {
        session.httpClient().joinGuildByInvite(code, std::move(cb));
    };
    b.leaveGuild = [&session](const QString &guildId, ResultCallback<bool> cb) {
        session.httpClient().leaveGuild(guildId, std::move(cb));
    };
    b.kickMember = [&session](const KickGuildMemberRequest &req, ResultCallback<bool> cb) {
        session.httpClient().kickGuildMember(req, std::move(cb));
    };
    b.createInvite = [&session](const CreateGuildInviteRequest &req, ResultCallback<GuildInviteResponse> cb) {
        session.httpClient().createGuildInvite(req, std::move(cb));
    };
    b.listMembers = [&session](const GuildListMembersRequest &req, ResultCallback<GuildListMembersResponse> cb) {
        session.httpClient().listGuildMembers(req, std::move(cb));
    };
    b.updateMemberRoles = [&session](const UpdateGuildMemberRolesRequest &req, ResultCallback<GuildMember> cb) {
        session.httpClient().updateGuildMemberRoles(req, std::move(cb));
    };
    b.upsertRole = [&session](const UpsertGuildRoleRequest &req, ResultCallback<UpsertGuildRoleResponse> cb) {
        session.httpClient().upsertGuildRole(req, std::move(cb));
    };
    b.deleteRole = [&session](const DeleteGuildRoleRequest &req, ResultCallback<DeleteGuildRoleResponse> cb) {
        session.httpClient().deleteGuildRole(req, std::move(cb));
    };
    b.listBans = [&session](const ListGuildBansRequest &req, ResultCallback<ListGuildBansResponse> cb) {
        session.httpClient().listGuildBans(req, std::move(cb));
    };
    b.banMember = [&session](const BanGuildMemberRequest &req, ResultCallback<GuildBan> cb) {
        session.httpClient().banGuildMember(req, std::move(cb));
    };
    b.unbanMember = [&session](const UnbanGuildMemberRequest &req, ResultCallback<bool> cb) {
        session.httpClient().unbanGuildMember(req, std::move(cb));
    };
    b.kickVoiceMember = [&session](const KickVoiceMemberRequest &req, ResultCallback<bool> cb) {
        session.httpClient().kickGuildVoiceMember(req, std::move(cb));
    };
    b.createChannel = [&session](const CreateGuildChannelRequest &req, ResultCallback<GuildChannel> cb) {
        session.httpClient().createGuildChannel(req, std::move(cb));
    };
    b.updateChannel = [&session](const UpdateGuildChannelRequest &req, ResultCallback<GuildChannel> cb) {
        session.httpClient().updateGuildChannel(req, std::move(cb));
    };
    b.deleteChannel = [&session](const QString &guildId, const QString &channelId, ResultCallback<bool> cb) {
        session.httpClient().deleteGuildChannel(guildId, channelId, std::move(cb));
    };
    b.setPreference = [&session](const SetGuildPrefRequest &req, ResultCallback<bool> cb) {
        session.httpClient().setGuildPreference(req, std::move(cb));
    };
    return b;
}

GuildCatalogController::GuildCatalogController(
    SessionManager &session,
    UserEventStreamClient &eventStream,
    QObject *parent)
    : GuildCatalogController(session, eventStream, defaultBackend(session), parent) {}

GuildCatalogController::GuildCatalogController(
    SessionManager &session,
    UserEventStreamClient &eventStream,
    Backend backend,
    QObject *parent)
    : QObject(parent)
    , _session(session)
    , _eventStream(eventStream)
    , _backend(std::move(backend)) {
    connect(&_session, &SessionManager::authenticationReset, this, [this](quint64) {
        resetForSessionChange();
    });
    connect(&_session, &SessionManager::loggedOut, this, [this] {
        resetForSessionChange();
    });
    connect(&_session, &SessionManager::sessionInvalidated, this, [this](SessionInvalidationReason) {
        resetForSessionChange();
    });

    connect(&_eventStream, &UserEventStreamClient::guildJoined,
            this, &GuildCatalogController::applyGuildJoinedEvent);
    connect(&_eventStream, &UserEventStreamClient::guildLeft,
            this, &GuildCatalogController::applyGuildLeftEvent);
    connect(&_eventStream, &UserEventStreamClient::guildStructureUpdated,
            this, &GuildCatalogController::applyGuildStructureUpdatedEvent);
    connect(&_eventStream, &UserEventStreamClient::guildMemberRoleUpdated,
            this, &GuildCatalogController::applyGuildMemberRoleUpdatedEvent);
    connect(&_eventStream, &UserEventStreamClient::guildVoiceStateUpdated,
            this, &GuildCatalogController::applyGuildVoiceStateUpdatedEvent);
    connect(&_eventStream, &UserEventStreamClient::channelMessageCreated,
            this, &GuildCatalogController::applyChannelMessageCreatedEvent);
    connect(&_eventStream, &UserEventStreamClient::presenceBatchReceived,
            this, &GuildCatalogController::applyPresenceBatchEvent);
    connect(&_eventStream, &UserEventStreamClient::helloReceived,
            this, &GuildCatalogController::handleHelloReceived);
    connect(&_eventStream, &UserEventStreamClient::syncResetRequired,
            this, &GuildCatalogController::handleSyncResetRequired);
}

std::optional<GuildCatalogController::RequestContext> GuildCatalogController::captureContext() const {
    if (!_session.isLoggedIn() || _session.isLocalOnlyGuestSession()) {
        return std::nullopt;
    }
    RequestContext ctx;
    ctx.authGeneration = _session.authGeneration();
    ctx.httpRevision = _session.httpClient().authRevision();
    ctx.serverUrl = _session.serverBaseUrl();
    ctx.userId = _session.userId();
    return ctx;
}

bool GuildCatalogController::isContextCurrent(const RequestContext &ctx) const {
    return _session.isLoggedIn() &&
        _session.authGeneration() == ctx.authGeneration &&
        _session.httpClient().authRevision() == ctx.httpRevision &&
        _session.serverBaseUrl() == ctx.serverUrl &&
        _session.userId() == ctx.userId;
}

void GuildCatalogController::resetForSessionChange() {
    ++_listGeneration;
    const bool hadGuilds = !_guilds.empty();
    decltype(_guilds){}.swap(_guilds);
    decltype(_membersByGuild){}.swap(_membersByGuild);
    decltype(_lastTextChannelByGuild){}.swap(_lastTextChannelByGuild);
    decltype(_guildPrefRevisions){}.swap(_guildPrefRevisions);
    decltype(_channelPrefRevisions){}.swap(_channelPrefRevisions);
    _nextPrefRevision = 0;
    _selectedGuildId.clear();
    _selectedTextChannelId.clear();
    _textChannelActivelyViewed = true;
    _hasSyncedOnce = false;
    _lastError.clear();
    if (_loading) {
        _loading = false;
        emit loadingStateChanged(false);
    }
    if (_totalUnreadCount != 0) {
        _totalUnreadCount = 0;
        emit unreadCountsChanged(0);
    }
    if (hadGuilds) {
        emit guildsChanged();
    }
}

void GuildCatalogController::syncGuildWatchSubscription() {
    QStringList ids;
    ids.reserve(static_cast<int>(_guilds.size()));
    for (const auto &g : _guilds) {
        if (!g.guildId.isEmpty()) {
            ids.push_back(g.guildId);
        }
    }
    _eventStream.sendGuildWatch(ids);
}

void GuildCatalogController::syncGuildMemberPresenceWatch(const QString &guildId) {
    if (guildId.isEmpty()) return;
    const auto it = _membersByGuild.constFind(guildId);
    if (it == _membersByGuild.cend() || it->empty()) return;
    QStringList watchIds;
    watchIds.reserve(std::min<int>(200, static_cast<int>(it->size())));
    QSet<QString> seen;
    for (const auto &m : *it) {
        const QString uid = m.userId.trimmed();
        if (uid.isEmpty() || seen.contains(uid)) continue;
        seen.insert(uid);
        watchIds.push_back(uid);
        if (watchIds.size() >= 200) break;
    }
    if (!watchIds.isEmpty()) {
        _eventStream.sendPresenceWatch(std::nullopt, watchIds);
    }
}

QString GuildCatalogController::firstTextChannelIdForGuild(const GuildSnapshot &guild) const {
    auto canOpenSilently = [&](const GuildChannel &ch) {
        if (!ch.isText()) return false;
        if (!hasChannelPermission(guild.guildId, ch.channelId, GuildPerm::View) &&
            !canEditChannel(guild.guildId, ch.channelId)) {
            return false;
        }
        return !ch.locked || canBypassChannelLock(guild.guildId, ch.channelId);
    };
    if (const auto remembered = _lastTextChannelByGuild.value(guild.guildId); !remembered.isEmpty()) {
        for (const auto &ch : guild.channels) {
            if (ch.channelId == remembered && canOpenSilently(ch)) {
                return remembered;
            }
        }
    }
    const GuildChannel *bestUnlocked = nullptr;
    const GuildChannel *bestFallback = nullptr;
    for (const auto &ch : guild.channels) {
        if (!ch.isText()) continue;
        if (!hasChannelPermission(guild.guildId, ch.channelId, GuildPerm::View) &&
            !canEditChannel(guild.guildId, ch.channelId)) {
            continue;
        }
        if (canOpenSilently(ch)) {
            if (!bestUnlocked || ch.position < bestUnlocked->position) {
                bestUnlocked = &ch;
            }
        } else if (!bestFallback || ch.position < bestFallback->position) {
            bestFallback = &ch;
        }
    }
    if (bestUnlocked) return bestUnlocked->channelId;
    return bestFallback ? bestFallback->channelId : QString();
}

void GuildCatalogController::ensureValidSelection() {
    if (_guilds.empty()) {
        const bool hadGuild = !_selectedGuildId.isEmpty();
        const bool hadChan = !_selectedTextChannelId.isEmpty();
        _selectedGuildId.clear();
        _selectedTextChannelId.clear();
        if (hadGuild) emit selectedGuildChanged(QString());
        if (hadChan) emit selectedTextChannelChanged(QString(), QString());
        return;
    }

    auto git = std::find_if(_guilds.begin(), _guilds.end(), [&](const GuildSnapshot &g) {
        return g.guildId == _selectedGuildId;
    });
    bool guildChanged = false;
    if (git == _guilds.end()) {
        git = _guilds.begin();
        _selectedGuildId = git->guildId;
        guildChanged = true;
    }

    bool validTextChan = false;
    for (const auto &ch : git->channels) {
        if (ch.channelId == _selectedTextChannelId && ch.isText()) {
            validTextChan = true;
            break;
        }
    }
    bool chanChanged = false;
    if (!validTextChan) {
        const QString nextChan = firstTextChannelIdForGuild(*git);
        if (_selectedTextChannelId != nextChan) {
            _selectedTextChannelId = nextChan;
            chanChanged = true;
        }
    }
    if (!_selectedTextChannelId.isEmpty()) {
        _lastTextChannelByGuild.insert(_selectedGuildId, _selectedTextChannelId);
    }
    if (guildChanged) {
        emit selectedGuildChanged(_selectedGuildId);
    }
    if (guildChanged || chanChanged) {
        emit selectedTextChannelChanged(_selectedGuildId, _selectedTextChannelId);
    }
}

void GuildCatalogController::recomputeUnreadTotals() {
    int total = 0;
    for (auto &g : _guilds) {
        int guildSum = 0;
        for (const auto &ch : g.channels) {
            if ((ch.isText() || ch.isVoice()) && ch.unreadCount > 0) {
                guildSum += ch.unreadCount;
            }
        }
        g.unreadCount = std::max(0, guildSum);
        total += g.unreadCount;
    }
    if (_totalUnreadCount != total) {
        _totalUnreadCount = total;
        emit unreadCountsChanged(_totalUnreadCount);
    }
}

void GuildCatalogController::recomputeMyGuildPermissions(
    GuildSnapshot &guild,
    const QString &selfUserId,
    bool allowEmptyRoleSetZero) {
    if (!selfUserId.isEmpty() && !guild.ownerUserId.isEmpty() && guild.ownerUserId == selfUserId) {
        guild.myPermissions = GuildPerm::All;
        return;
    }
    qint64 recomputed = 0;
    bool matchedRoleBasis = false;
    for (const auto &r : guild.roles) {
        if (r.key == QStringLiteral("member") || guild.myRoleIds.contains(r.roleId)) {
            recomputed |= r.permissions;
            matchedRoleBasis = true;
        }
    }
    if (matchedRoleBasis || allowEmptyRoleSetZero) {
        guild.myPermissions = recomputed;
    }
}

void GuildCatalogController::bumpGuildPreferenceRevisions(const GuildSnapshot &guild) {
    const quint64 rev = ++_nextPrefRevision;
    auto &gRev = _guildPrefRevisions[guild.guildId];
    gRev.muteRev = rev;
    gRev.allowDmRev = rev;
    gRev.suppressEveryoneRev = rev;
    gRev.nicknameRev = rev;
    for (const auto &ch : guild.channels) {
        auto &cRev = _channelPrefRevisions[channelPrefKey(guild.guildId, ch.channelId)];
        cRev.muteRev = rev;
        cRev.followedRev = rev;
        cRev.collapsedRev = rev;
        cRev.readSeqRev = rev;
    }
}

void GuildCatalogController::upsertGuildLocal(GuildSnapshot guild) {
    if (guild.guildId.isEmpty()) return;
    if (!_session.userId().isEmpty() && !guild.ownerUserId.isEmpty() &&
        guild.ownerUserId == _session.userId()) {
        guild.myPermissions = GuildPerm::All;
    }
    bumpGuildPreferenceRevisions(guild);
    auto it = std::find_if(_guilds.begin(), _guilds.end(), [&](const GuildSnapshot &existing) {
        return existing.guildId == guild.guildId;
    });
    if (it != _guilds.end()) {
        *it = std::move(guild);
    } else {
        _guilds.push_back(std::move(guild));
    }
    recomputeUnreadTotals();
    syncGuildWatchSubscription();
    ensureValidSelection();
}

bool GuildCatalogController::removeGuildLocal(const QString &guildId) {
    const auto it = std::remove_if(_guilds.begin(), _guilds.end(), [&](const GuildSnapshot &g) {
        return g.guildId == guildId;
    });
    if (it == _guilds.end()) {
        return false;
    }
    _guilds.erase(it, _guilds.end());
    _membersByGuild.remove(guildId);
    _lastTextChannelByGuild.remove(guildId);
    _guildPrefRevisions.remove(guildId);
    const QString prefix = guildId + QLatin1Char('\n');
    for (auto cit = _channelPrefRevisions.begin(); cit != _channelPrefRevisions.end();) {
        if (cit.key().startsWith(prefix)) {
            cit = _channelPrefRevisions.erase(cit);
        } else {
            ++cit;
        }
    }
    recomputeUnreadTotals();
    syncGuildWatchSubscription();
    ensureValidSelection();
    return true;
}

std::optional<GuildSnapshot> GuildCatalogController::findGuild(const QString &guildId) const {
    for (const auto &g : _guilds) {
        if (g.guildId == guildId) return g;
    }
    return std::nullopt;
}

std::optional<GuildChannel> GuildCatalogController::findChannel(
    const QString &guildId,
    const QString &channelId) const {
    for (const auto &g : _guilds) {
        if (!guildId.isEmpty() && g.guildId != guildId) continue;
        for (const auto &ch : g.channels) {
            if (ch.channelId == channelId) return ch;
        }
    }
    return std::nullopt;
}

std::vector<GuildMember> GuildCatalogController::membersForGuild(const QString &guildId) const {
    return _membersByGuild.value(guildId);
}

std::vector<VoiceMemberState> GuildCatalogController::voiceStatesForChannel(
    const QString &guildId,
    const QString &channelId) const {
    std::vector<VoiceMemberState> out;
    for (const auto &g : _guilds) {
        if (g.guildId != guildId) continue;
        for (const auto &vs : g.voiceStates) {
            if (vs.channelId == channelId) {
                out.push_back(vs);
            }
        }
        break;
    }
    return out;
}

std::optional<VoiceMemberState> GuildCatalogController::findVoiceMemberState(
    const QString &guildId,
    const QString &userId) const {
    for (const auto &g : _guilds) {
        if (!guildId.isEmpty() && g.guildId != guildId) continue;
        for (const auto &vs : g.voiceStates) {
            if (vs.userId == userId && !vs.channelId.isEmpty()) {
                return vs;
            }
        }
    }
    return std::nullopt;
}

void GuildCatalogController::setSelectedGuildId(const QString &guildId) {
    if (guildId == _selectedGuildId) return;
    const auto it = std::find_if(_guilds.begin(), _guilds.end(), [&](const GuildSnapshot &g) {
        return g.guildId == guildId;
    });
    if (it == _guilds.end()) return;
    _selectedGuildId = guildId;
    const QString nextChan = firstTextChannelIdForGuild(*it);
    _selectedTextChannelId = nextChan;
    if (!nextChan.isEmpty()) {
        _lastTextChannelByGuild.insert(_selectedGuildId, nextChan);
    }
    emit selectedGuildChanged(_selectedGuildId);
    emit selectedTextChannelChanged(_selectedGuildId, _selectedTextChannelId);
    syncGuildMemberPresenceWatch(_selectedGuildId);
}

void GuildCatalogController::setSelectedTextChannelId(const QString &channelId) {
    if (channelId == _selectedTextChannelId) return;
    for (const auto &g : _guilds) {
        if (g.guildId != _selectedGuildId) continue;
        for (const auto &ch : g.channels) {
            if (ch.channelId == channelId && ch.isText()) {
                _selectedTextChannelId = channelId;
                _lastTextChannelByGuild.insert(_selectedGuildId, channelId);
                emit selectedTextChannelChanged(_selectedGuildId, _selectedTextChannelId);
                return;
            }
        }
    }
}

void GuildCatalogController::setTextChannelActivelyViewed(bool activelyViewed) {
    if (_textChannelActivelyViewed == activelyViewed) {
        return;
    }
    _textChannelActivelyViewed = activelyViewed;
    if (_textChannelActivelyViewed && !_selectedGuildId.isEmpty() && !_selectedTextChannelId.isEmpty()) {
        if (const auto ch = findChannel(_selectedGuildId, _selectedTextChannelId)) {
            if ((ch->unreadCount > 0 || ch->lastReadSeq < ch->lastMsgSeq) && ch->lastMsgSeq > 0) {
                markChannelReadLocal(_selectedGuildId, _selectedTextChannelId, ch->lastMsgSeq);
            }
        }
    }
}

bool GuildCatalogController::hasPermission(const QString &guildId, qint64 requiredFlag) const {
    const auto g = findGuild(guildId);
    if (!g) return false;
    if (!g->ownerUserId.isEmpty() && g->ownerUserId == _session.userId()) {
        return true;
    }
    return GuildPerm::hasPermission(g->myPermissions, requiredFlag);
}

qint64 GuildCatalogController::effectiveChannelPermissions(
    const QString &guildId,
    const QString &channelId) const {
    const auto g = findGuild(guildId);
    if (!g) return 0;
    const QString selfId = _session.userId();
    if ((!g->ownerUserId.isEmpty() && g->ownerUserId == selfId) ||
        (g->myPermissions & GuildPerm::Admin) != 0) {
        return GuildPerm::All;
    }
    qint64 eff = g->myPermissions;
    if (eff > 0 && eff < (1LL << 12)) {
        eff |= GuildPerm::ExtendedMemberDefaults;
    }
    const GuildChannel *target = nullptr;
    for (const auto &ch : g->channels) {
        if (ch.channelId == channelId) {
            target = &ch;
            break;
        }
    }
    if (!target) {
        return eff;
    }
    const GuildChannel *parentCat = nullptr;
    if (!target->parentId.isEmpty()) {
        for (const auto &ch : g->channels) {
            if (ch.channelId == target->parentId && ch.isCategory()) {
                parentCat = &ch;
                break;
            }
        }
    }
    const QSet<QString> myRoleSet(g->myRoleIds.cbegin(), g->myRoleIds.cend());
    auto applyOvs = [&](qint64 mask, const std::vector<ChannelPermOverwrite> &ovs) -> qint64 {
        if (ovs.empty()) return mask;
        for (const auto &ov : ovs) {
            if (ov.targetType == QStringLiteral("everyone")) {
                mask = (mask & ~ov.deny) | (ov.allow & ~GuildPerm::Admin);
            }
        }
        qint64 roleAllow = 0;
        qint64 roleDeny = 0;
        for (const auto &ov : ovs) {
            if (ov.targetType == QStringLiteral("role") && myRoleSet.contains(ov.targetId)) {
                roleAllow |= (ov.allow & ~GuildPerm::Admin);
                roleDeny |= ov.deny;
            }
        }
        mask = (mask & ~roleDeny) | roleAllow;
        if (!selfId.isEmpty()) {
            for (const auto &ov : ovs) {
                if (ov.targetType == QStringLiteral("member") && ov.targetId == selfId) {
                    mask = (mask & ~ov.deny) | (ov.allow & ~GuildPerm::Admin);
                }
            }
        }
        return mask & ~GuildPerm::Admin;
    };
    if (parentCat) {
        eff = applyOvs(eff, parentCat->overwrites);
    }
    eff = applyOvs(eff, target->overwrites);
    return eff;
}

bool GuildCatalogController::hasChannelPermission(
    const QString &guildId,
    const QString &channelId,
    qint64 requiredFlag) const {
    const qint64 eff = effectiveChannelPermissions(guildId, channelId);
    return GuildPerm::hasPermission(eff, requiredFlag);
}

bool GuildCatalogController::canEditChannel(
    const QString &guildId,
    const QString &channelId) const {
    const auto g = findGuild(guildId);
    if (!g) return false;
    const QString selfId = _session.userId();
    if ((!g->ownerUserId.isEmpty() && g->ownerUserId == selfId) ||
        (g->myPermissions & GuildPerm::Admin) != 0) {
        return true;
    }
    const auto ch = findChannel(guildId, channelId);
    if (!ch) return false;
    const qint64 eff = effectiveChannelPermissions(guildId, channelId);
    if (GuildPerm::hasPermission(eff, GuildPerm::ManageRoles)) {
        return true;
    }
    if (ch->isVoice()) {
        return GuildPerm::hasPermission(eff, GuildPerm::ManageVoiceCh);
    }
    if (ch->isText()) {
        return GuildPerm::hasPermission(eff, GuildPerm::ManageTextCh);
    }
    return GuildPerm::hasPermission(eff, GuildPerm::ManageTextCh) ||
        GuildPerm::hasPermission(eff, GuildPerm::ManageVoiceCh);
}

bool GuildCatalogController::canBypassChannelLock(
    const QString &guildId,
    const QString &channelId) const {
    const auto g = findGuild(guildId);
    if (!g) return false;
    const QString selfId = _session.userId();
    if ((!g->ownerUserId.isEmpty() && g->ownerUserId == selfId) ||
        (g->myPermissions & GuildPerm::Admin) != 0) {
        return true;
    }
    const auto ch = findChannel(guildId, channelId);
    if (!ch) return false;
    const qint64 eff = effectiveChannelPermissions(guildId, channelId);
    if (ch->isVoice()) {
        return GuildPerm::hasPermission(eff, GuildPerm::ManageVoiceCh);
    }
    if (ch->isText()) {
        return GuildPerm::hasPermission(eff, GuildPerm::ManageTextCh);
    }
    return false;
}

bool GuildCatalogController::isGuildMutedAt(const QString &guildId, qint64 nowMs) const {
    const auto g = findGuild(guildId);
    return g ? cohavora::guild::IsDndMutedAt(g->muteUntilMs, nowMs) : false;
}

bool GuildCatalogController::isChannelMutedAt(
    const QString &guildId,
    const QString &channelId,
    qint64 nowMs) const {
    if (isGuildMutedAt(guildId, nowMs)) return true;
    const auto ch = findChannel(guildId, channelId);
    return ch ? cohavora::guild::IsDndMutedAt(ch->muteUntilMs, nowMs) : false;
}

QString GuildCatalogController::templatesCatalogJson(const QString &langCode) {
    return QString::fromStdString(
        cohavora::guild::BuildGuildTemplatesCatalogJson(langCode.toUtf8().toStdString()));
}

bool GuildCatalogController::refreshJoinedGuilds(
    ResultCallback<std::vector<GuildSnapshot>> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.listJoinedGuilds) return false;
    const quint64 gen = ++_listGeneration;
    if (!_loading) {
        _loading = true;
        emit loadingStateChanged(true);
    }
    const QPointer<GuildCatalogController> self(this);
    _backend.listJoinedGuilds([self, ctx = *ctx, gen, callback](
                                  bool ok,
                                  const std::vector<GuildSnapshot> &guilds,
                                  const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx) || self->_listGeneration != gen) {
            return;
        }
        if (self->_loading) {
            self->_loading = false;
            emit self->loadingStateChanged(false);
        }
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, {}, err);
            return;
        }
        self->_hasSyncedOnce = true;
        self->_guilds = guilds;
        for (const auto &g : self->_guilds) {
            self->bumpGuildPreferenceRevisions(g);
        }
        self->recomputeUnreadTotals();
        self->syncGuildWatchSubscription();
        self->ensureValidSelection();
        emit self->guildsChanged();
        if (callback) callback(true, self->_guilds, err);
    });
    return true;
}

bool GuildCatalogController::createGuild(
    const CreateGuildRequest &request,
    ResultCallback<GuildSnapshot> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.createGuild || request.name.trimmed().isEmpty()) return false;
    const QPointer<GuildCatalogController> self(this);
    _backend.createGuild(request, [self, ctx = *ctx, callback](
                                      bool ok,
                                      const GuildSnapshot &guild,
                                      const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, GuildSnapshot{}, err);
            return;
        }
        const QString newId = guild.guildId;
        self->upsertGuildLocal(guild);
        if (!newId.isEmpty()) {
            self->setSelectedGuildId(newId);
        }
        emit self->guildsChanged();
        if (callback) callback(true, guild, err);
    });
    return true;
}

bool GuildCatalogController::joinGuildByInvite(
    const QString &inviteCode,
    ResultCallback<GuildSnapshot> callback) {
    const auto ctx = captureContext();
    QString normalized = inviteCode.trimmed();
    if (normalized.contains(QLatin1Char('/'))) {
        // Strip query/fragment and trailing slashes so "<origin>/i/<code>" joins cleanly.
        const int qPos = normalized.indexOf(QLatin1Char('?'));
        if (qPos >= 0) normalized = normalized.left(qPos);
        const int hPos = normalized.indexOf(QLatin1Char('#'));
        if (hPos >= 0) normalized = normalized.left(hPos);
        while (normalized.endsWith(QLatin1Char('/'))) normalized.chop(1);
        const int slashPos = normalized.lastIndexOf(QLatin1Char('/'));
        if (slashPos >= 0 && slashPos + 1 < normalized.size()) {
            normalized = normalized.mid(slashPos + 1).trimmed();
        }
    }
    if (!ctx || !_backend.joinGuildByInvite || normalized.isEmpty()) return false;
    const QPointer<GuildCatalogController> self(this);
    _backend.joinGuildByInvite(normalized, [self, ctx = *ctx, callback](
                                                         bool ok,
                                                         const GuildSnapshot &guild,
                                                         const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, GuildSnapshot{}, err);
            return;
        }
        const QString joinedId = guild.guildId;
        self->upsertGuildLocal(guild);
        if (!joinedId.isEmpty()) {
            self->setSelectedGuildId(joinedId);
        }
        emit self->guildsChanged();
        if (callback) callback(true, guild, err);
    });
    return true;
}

bool GuildCatalogController::leaveGuild(
    const QString &guildId,
    ResultCallback<bool> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.leaveGuild || guildId.trimmed().isEmpty()) return false;
    const QPointer<GuildCatalogController> self(this);
    _backend.leaveGuild(guildId, [self, ctx = *ctx, guildId, callback](
                                     bool ok,
                                     bool result,
                                     const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, false, err);
            return;
        }
        if (self->removeGuildLocal(guildId)) {
            emit self->guildsChanged();
        }
        if (callback) callback(true, result, err);
    });
    return true;
}

bool GuildCatalogController::updateGuild(
    const UpdateGuildRequest &request,
    ResultCallback<GuildSnapshot> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.updateGuild || request.guildId.trimmed().isEmpty()) return false;
    const QPointer<GuildCatalogController> self(this);
    _backend.updateGuild(request, [self, ctx = *ctx, request, callback](
                                      bool ok,
                                      const GuildSnapshot &guild,
                                      const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, GuildSnapshot{}, err);
            return;
        }
        if (!guild.guildId.isEmpty()) {
            self->upsertGuildLocal(guild);
            emit self->guildUpdated(guild.guildId);
            emit self->guildsChanged();
        }
        if (callback) callback(true, guild, err);
    });
    return true;
}

bool GuildCatalogController::deleteGuild(
    const QString &guildId,
    ResultCallback<bool> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.deleteGuild || guildId.trimmed().isEmpty()) return false;
    const QPointer<GuildCatalogController> self(this);
    _backend.deleteGuild(guildId, [self, ctx = *ctx, guildId, callback](
                                      bool ok,
                                      bool result,
                                      const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, false, err);
            return;
        }
        if (self->removeGuildLocal(guildId)) {
            emit self->guildsChanged();
        }
        if (callback) callback(true, result, err);
    });
    return true;
}

bool GuildCatalogController::kickGuildMember(
    const KickGuildMemberRequest &request,
    ResultCallback<bool> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.kickMember || request.guildId.isEmpty() ||
        request.targetUserId.isEmpty()) {
        return false;
    }
    const QPointer<GuildCatalogController> self(this);
    _backend.kickMember(request, [self, ctx = *ctx, request, callback](
                                     bool ok,
                                     bool result,
                                     const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, false, err);
            return;
        }
        if (self->_membersByGuild.contains(request.guildId)) {
            auto &members = self->_membersByGuild[request.guildId];
            members.erase(
                std::remove_if(members.begin(), members.end(),
                               [&](const GuildMember &m) { return m.userId == request.targetUserId; }),
                members.end());
            emit self->guildMembersChanged(request.guildId);
        }
        VoiceMemberState removed;
        removed.guildId = request.guildId;
        removed.userId = request.targetUserId;
        self->applyOptimisticVoiceState(removed, /*leftChannel=*/true);
        if (callback) callback(true, result, err);
    });
    return true;
}

bool GuildCatalogController::upsertGuildRole(
    const UpsertGuildRoleRequest &request,
    ResultCallback<UpsertGuildRoleResponse> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.upsertRole || request.guildId.trimmed().isEmpty() ||
        request.name.trimmed().isEmpty()) {
        return false;
    }
    const QPointer<GuildCatalogController> self(this);
    _backend.upsertRole(request, [self, ctx = *ctx, guildId = request.guildId, callback](
                                     bool ok,
                                     const UpsertGuildRoleResponse &resp,
                                     const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, UpsertGuildRoleResponse{}, err);
            return;
        }
        for (auto &g : self->_guilds) {
            if (g.guildId != guildId) continue;
            if (!resp.roles.empty()) {
                g.roles = resp.roles;
            } else if (!resp.role.roleId.isEmpty()) {
                auto it = std::find_if(g.roles.begin(), g.roles.end(),
                                       [&](const GuildRole &r) { return r.roleId == resp.role.roleId; });
                if (it != g.roles.end()) {
                    *it = resp.role;
                } else {
                    g.roles.push_back(resp.role);
                }
            }
            recomputeMyGuildPermissions(g, ctx.userId);
            emit self->guildUpdated(guildId);
            emit self->guildsChanged();
            break;
        }
        if (callback) callback(true, resp, err);
    });
    return true;
}

bool GuildCatalogController::deleteGuildRole(
    const DeleteGuildRoleRequest &request,
    ResultCallback<DeleteGuildRoleResponse> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.deleteRole || request.guildId.trimmed().isEmpty() ||
        request.roleId.trimmed().isEmpty()) {
        return false;
    }
    const QPointer<GuildCatalogController> self(this);
    _backend.deleteRole(request, [self, ctx = *ctx, request, callback](
                                     bool ok,
                                     const DeleteGuildRoleResponse &resp,
                                     const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, DeleteGuildRoleResponse{}, err);
            return;
        }
        for (auto &g : self->_guilds) {
            if (g.guildId != request.guildId) continue;
            if (!resp.roles.empty()) {
                g.roles = resp.roles;
            } else {
                g.roles.erase(
                    std::remove_if(g.roles.begin(), g.roles.end(),
                                   [&](const GuildRole &r) { return r.roleId == request.roleId; }),
                    g.roles.end());
            }
            const bool removedSelfRole = g.myRoleIds.removeAll(request.roleId) > 0;
            for (auto &ch : g.channels) {
                ch.overwrites.erase(
                    std::remove_if(ch.overwrites.begin(), ch.overwrites.end(),
                                   [&](const ChannelPermOverwrite &ov) {
                                       return ov.targetType == QStringLiteral("role") &&
                                           ov.targetId == request.roleId;
                                   }),
                    ch.overwrites.end());
            }
            recomputeMyGuildPermissions(g, ctx.userId, removedSelfRole);
            emit self->guildUpdated(request.guildId);
            emit self->guildsChanged();
            break;
        }
        if (self->_membersByGuild.contains(request.guildId)) {
            bool membersChanged = false;
            for (auto &m : self->_membersByGuild[request.guildId]) {
                if (m.roleIds.removeAll(request.roleId) > 0) {
                    membersChanged = true;
                }
            }
            if (membersChanged) {
                emit self->guildMembersChanged(request.guildId);
            }
        }
        if (callback) callback(true, resp, err);
    });
    return true;
}

bool GuildCatalogController::listGuildBans(
    const ListGuildBansRequest &request,
    ResultCallback<ListGuildBansResponse> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.listBans || request.guildId.trimmed().isEmpty()) {
        return false;
    }
    const QPointer<GuildCatalogController> self(this);
    _backend.listBans(request, [self, ctx = *ctx, callback](
                                   bool ok,
                                   const ListGuildBansResponse &resp,
                                   const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, ListGuildBansResponse{}, err);
            return;
        }
        if (callback) callback(true, resp, err);
    });
    return true;
}

bool GuildCatalogController::banGuildMember(
    const BanGuildMemberRequest &request,
    ResultCallback<GuildBan> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.banMember || request.guildId.trimmed().isEmpty() ||
        request.targetUserId.trimmed().isEmpty()) {
        return false;
    }
    const QPointer<GuildCatalogController> self(this);
    _backend.banMember(request, [self, ctx = *ctx, request, callback](
                                    bool ok,
                                    const GuildBan &ban,
                                    const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, GuildBan{}, err);
            return;
        }
        const QString evictedUid = !ban.userId.isEmpty() ? ban.userId : request.targetUserId.trimmed();
        if (self->_membersByGuild.contains(request.guildId)) {
            auto &members = self->_membersByGuild[request.guildId];
            const size_t before = members.size();
            members.erase(
                std::remove_if(members.begin(), members.end(),
                               [&](const GuildMember &m) {
                                   return m.userId == evictedUid ||
                                       (!ban.account.isEmpty() && m.account == ban.account);
                               }),
                members.end());
            if (members.size() != before) {
                emit self->guildMembersChanged(request.guildId);
            }
        }
        if (!evictedUid.isEmpty()) {
            VoiceMemberState removed;
            removed.guildId = request.guildId;
            removed.userId = evictedUid;
            self->applyOptimisticVoiceState(removed, /*leftChannel=*/true);
        }
        if (callback) callback(true, ban, err);
    });
    return true;
}

bool GuildCatalogController::unbanGuildMember(
    const UnbanGuildMemberRequest &request,
    ResultCallback<bool> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.unbanMember || request.guildId.trimmed().isEmpty() ||
        request.targetUserId.trimmed().isEmpty()) {
        return false;
    }
    const QPointer<GuildCatalogController> self(this);
    _backend.unbanMember(request, [self, ctx = *ctx, callback](
                                      bool ok,
                                      bool result,
                                      const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, false, err);
            return;
        }
        if (callback) callback(true, result, err);
    });
    return true;
}

bool GuildCatalogController::createInvite(
    const CreateGuildInviteRequest &request,
    ResultCallback<GuildInviteResponse> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.createInvite || request.guildId.isEmpty()) return false;
    const QPointer<GuildCatalogController> self(this);
    _backend.createInvite(request, [self, ctx = *ctx, guildId = request.guildId, callback](
                                       bool ok,
                                       const GuildInviteResponse &resp,
                                       const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, GuildInviteResponse{}, err);
            return;
        }
        if (!resp.inviteCode.isEmpty()) {
            for (auto &g : self->_guilds) {
                if (g.guildId == guildId) {
                    g.inviteCode = resp.inviteCode;
                    emit self->guildUpdated(guildId);
                    break;
                }
            }
        }
        if (callback) callback(true, resp, err);
    });
    return true;
}

bool GuildCatalogController::refreshGuildMembers(
    const QString &guildId,
    const QString &keyword,
    qint64 offset,
    qint64 limit,
    ResultCallback<GuildListMembersResponse> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.listMembers || guildId.isEmpty()) return false;
    GuildListMembersRequest req;
    req.guildId = guildId;
    req.keyword = keyword;
    req.offset = offset;
    req.limit = limit;
    const QPointer<GuildCatalogController> self(this);
    _backend.listMembers(req, [self, ctx = *ctx, guildId, keyword, offset, callback](
                                  bool ok,
                                  const GuildListMembersResponse &resp,
                                  const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, GuildListMembersResponse{}, err);
            return;
        }
        if (keyword.trimmed().isEmpty() && offset == 0) {
            std::vector<GuildMember> normalized = resp.members;
            const QString selfUid = self->_session.userId();
            QSet<QString> voiceUserIds;
            QString ownerUid;
            if (const auto g = self->findGuild(guildId)) {
                ownerUid = g->ownerUserId;
                for (const auto &vs : g->voiceStates) {
                    if (!vs.userId.isEmpty() && !vs.channelId.isEmpty()) {
                        voiceUserIds.insert(vs.userId);
                    }
                }
            }
            for (auto &m : normalized) {
                if (!ownerUid.isEmpty() && m.userId == ownerUid) {
                    m.isOwner = true;
                }
                if ((!selfUid.isEmpty() && m.userId == selfUid) ||
                    voiceUserIds.contains(m.userId)) {
                    m.online = true;
                    if (m.presenceStatus.isEmpty() ||
                        m.presenceStatus.compare(QStringLiteral("offline"), Qt::CaseInsensitive) == 0) {
                        m.presenceStatus = QStringLiteral("online");
                    }
                }
            }
            self->_membersByGuild.insert(guildId, std::move(normalized));
            if (guildId == self->_selectedGuildId) {
                self->syncGuildMemberPresenceWatch(guildId);
            }
            emit self->guildMembersChanged(guildId);
        }
        if (callback) callback(true, resp, err);
    });
    return true;
}

bool GuildCatalogController::updateMemberRoles(
    const UpdateGuildMemberRolesRequest &request,
    ResultCallback<GuildMember> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.updateMemberRoles || request.guildId.isEmpty() ||
        request.targetUserId.isEmpty()) {
        return false;
    }
    const QPointer<GuildCatalogController> self(this);
    _backend.updateMemberRoles(request, [self, ctx = *ctx, request, callback](
                                            bool ok,
                                            const GuildMember &member,
                                            const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, GuildMember{}, err);
            return;
        }
        if (request.targetUserId == ctx.userId) {
            for (auto &g : self->_guilds) {
                if (g.guildId != request.guildId) continue;
                g.myRoleIds = !member.userId.isEmpty() ? member.roleIds : request.roleIds;
                recomputeMyGuildPermissions(g, ctx.userId, /*allowEmptyRoleSetZero=*/true);
                emit self->guildUpdated(request.guildId);
                break;
            }
        }
        auto &list = self->_membersByGuild[request.guildId];
        for (auto &existing : list) {
            if (existing.userId == request.targetUserId) {
                existing.roleIds = !member.userId.isEmpty() ? member.roleIds : request.roleIds;
                if (!member.highestRoleName.isEmpty()) existing.highestRoleName = member.highestRoleName;
                if (!member.highestRoleColor.isEmpty()) existing.highestRoleColor = member.highestRoleColor;
                break;
            }
        }
        emit self->guildMembersChanged(request.guildId);
        if (callback) callback(true, member, err);
    });
    return true;
}

bool GuildCatalogController::kickVoiceMember(
    const KickVoiceMemberRequest &request,
    ResultCallback<bool> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.kickVoiceMember || request.guildId.isEmpty() ||
        request.targetUserId.isEmpty()) {
        return false;
    }
    const QPointer<GuildCatalogController> self(this);
    _backend.kickVoiceMember(request, [self, ctx = *ctx, request, callback](
                                          bool ok,
                                          bool res,
                                          const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, false, err);
            return;
        }
        VoiceMemberState removed;
        removed.guildId = request.guildId;
        removed.userId = request.targetUserId;
        self->applyOptimisticVoiceState(removed, /*leftChannel=*/true);
        if (callback) callback(true, res, err);
    });
    return true;
}

bool GuildCatalogController::createChannel(
    const CreateGuildChannelRequest &request,
    ResultCallback<GuildChannel> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.createChannel || request.guildId.isEmpty() ||
        request.name.trimmed().isEmpty()) {
        return false;
    }
    const QPointer<GuildCatalogController> self(this);
    _backend.createChannel(request, [self, ctx = *ctx, guildId = request.guildId, callback](
                                        bool ok,
                                        const GuildChannel &channel,
                                        const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, GuildChannel{}, err);
            return;
        }
        if (!channel.channelId.isEmpty()) {
            for (auto &g : self->_guilds) {
                if (g.guildId == guildId) {
                    auto it = std::find_if(g.channels.begin(), g.channels.end(),
                                           [&](const GuildChannel &c) { return c.channelId == channel.channelId; });
                    if (it != g.channels.end()) *it = channel;
                    else g.channels.push_back(channel);
                    break;
                }
            }
            self->ensureValidSelection();
            emit self->guildUpdated(guildId);
            emit self->guildsChanged();
        }
        if (callback) callback(true, channel, err);
    });
    return true;
}

bool GuildCatalogController::updateChannel(
    const UpdateGuildChannelRequest &request,
    ResultCallback<GuildChannel> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.updateChannel || request.guildId.isEmpty() ||
        request.channelId.isEmpty()) {
        return false;
    }
    const QPointer<GuildCatalogController> self(this);
    _backend.updateChannel(request, [self, ctx = *ctx, request, callback](
                                        bool ok,
                                        const GuildChannel &channel,
                                        const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, GuildChannel{}, err);
            return;
        }
        for (auto &g : self->_guilds) {
            if (g.guildId != request.guildId) continue;
            for (auto &ch : g.channels) {
                if (ch.channelId != request.channelId) continue;
                if (!channel.channelId.isEmpty()) {
                    ch = channel;
                } else {
                    if (request.parentId) ch.parentId = *request.parentId;
                    if (request.name) ch.name = *request.name;
                    if (request.topic) ch.topic = *request.topic;
                    if (request.position) ch.position = *request.position;
                    if (request.userLimit) ch.userLimit = *request.userLimit;
                    if (request.bitrateKbps) ch.bitrateKbps = *request.bitrateKbps;
                }
                break;
            }
            break;
        }
        emit self->guildUpdated(request.guildId);
        emit self->guildsChanged();
        if (callback) callback(true, channel, err);
    });
    return true;
}

bool GuildCatalogController::deleteChannel(
    const QString &guildId,
    const QString &channelId,
    ResultCallback<bool> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.deleteChannel || guildId.isEmpty() || channelId.isEmpty()) {
        return false;
    }
    const QPointer<GuildCatalogController> self(this);
    _backend.deleteChannel(guildId, channelId, [self, ctx = *ctx, guildId, channelId, callback](
                                                   bool ok,
                                                   bool res,
                                                   const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, false, err);
            return;
        }
        bool removed = false;
        for (auto &g : self->_guilds) {
            if (g.guildId != guildId) continue;
            const auto oldSize = g.channels.size();
            g.channels.erase(
                std::remove_if(g.channels.begin(), g.channels.end(),
                               [&](const GuildChannel &c) { return c.channelId == channelId; }),
                g.channels.end());
            removed = (g.channels.size() != oldSize);
            for (auto &c : g.channels) {
                if (c.parentId == channelId) {
                    c.parentId.clear();
                }
            }
            g.voiceStates.erase(
                std::remove_if(g.voiceStates.begin(), g.voiceStates.end(),
                               [&](const VoiceMemberState &v) { return v.channelId == channelId; }),
                g.voiceStates.end());
            break;
        }
        self->_channelPrefRevisions.remove(channelPrefKey(guildId, channelId));
        if (self->_lastTextChannelByGuild.value(guildId) == channelId) {
            self->_lastTextChannelByGuild.remove(guildId);
        }
        self->recomputeUnreadTotals();
        self->ensureValidSelection();
        if (removed) {
            emit self->channelDeleted(guildId, channelId);
        }
        emit self->guildUpdated(guildId);
        emit self->guildsChanged();
        if (callback) callback(true, res, err);
    });
    return true;
}

bool GuildCatalogController::setGuildDndDuration(
    const QString &guildId,
    int durationMinutes,
    ResultCallback<bool> callback) {
    SetGuildPrefRequest req;
    req.guildId = guildId;
    req.muteDurationMinutes = durationMinutes;
    return setGuildPreference(req, std::move(callback));
}

bool GuildCatalogController::setChannelDndDuration(
    const QString &guildId,
    const QString &channelId,
    int durationMinutes,
    ResultCallback<bool> callback) {
    SetGuildPrefRequest req;
    req.guildId = guildId;
    req.channelId = channelId;
    req.muteDurationMinutes = durationMinutes;
    return setGuildPreference(req, std::move(callback));
}

bool GuildCatalogController::setGuildPreference(
    const SetGuildPrefRequest &request,
    ResultCallback<bool> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.setPreference || request.guildId.isEmpty()) return false;

    struct PrefRollbackSnapshot {
        bool valid = false;
        bool isChannel = false;
        quint64 rev = 0;
        qint64 muteUntilMs = 0;
        bool allowDirectMessages = true;
        bool suppressEveryone = false;
        QString myNickname;
        bool followed = false;
        bool collapsed = false;
        bool readSeqModified = false;
        qint64 prevLastReadSeq = 0;
        qint64 appliedLastReadSeq = 0;
        int prevUnreadCount = 0;
    };
    PrefRollbackSnapshot prev;

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    for (auto &g : _guilds) {
        if (g.guildId != request.guildId) continue;
        if (request.channelId.isEmpty()) {
            prev.valid = true;
            prev.isChannel = false;
            prev.rev = ++_nextPrefRevision;
            auto &gRev = _guildPrefRevisions[request.guildId];
            prev.muteUntilMs = g.muteUntilMs;
            prev.allowDirectMessages = g.allowDirectMessages;
            prev.suppressEveryone = g.suppressEveryone;
            prev.myNickname = g.myNickname;
            if (request.muteDurationMinutes) {
                g.muteUntilMs = cohavora::guild::ComputeDndMuteUntilMs(*request.muteDurationMinutes, nowMs);
                gRev.muteRev = prev.rev;
            }
            if (request.allowDirectMessages) {
                g.allowDirectMessages = *request.allowDirectMessages;
                gRev.allowDmRev = prev.rev;
            }
            if (request.suppressEveryone) {
                g.suppressEveryone = *request.suppressEveryone;
                gRev.suppressEveryoneRev = prev.rev;
            }
            if (request.nickname) {
                g.myNickname = request.nickname->trimmed();
                gRev.nicknameRev = prev.rev;
            }
        } else {
            for (auto &ch : g.channels) {
                if (ch.channelId != request.channelId) continue;
                prev.valid = true;
                prev.isChannel = true;
                prev.rev = ++_nextPrefRevision;
                auto &cRev = _channelPrefRevisions[channelPrefKey(request.guildId, request.channelId)];
                prev.muteUntilMs = ch.muteUntilMs;
                prev.followed = ch.followed;
                prev.collapsed = ch.collapsed;
                prev.prevLastReadSeq = ch.lastReadSeq;
                prev.appliedLastReadSeq = ch.lastReadSeq;
                prev.prevUnreadCount = ch.unreadCount;
                if (request.muteDurationMinutes) {
                    ch.muteUntilMs = cohavora::guild::ComputeDndMuteUntilMs(*request.muteDurationMinutes, nowMs);
                    cRev.muteRev = prev.rev;
                }
                if (request.followed) {
                    ch.followed = *request.followed;
                    cRev.followedRev = prev.rev;
                }
                if (request.collapsed) {
                    ch.collapsed = *request.collapsed;
                    cRev.collapsedRev = prev.rev;
                }
                if (request.markReadSeq) {
                    const qint64 targetSeq = (*request.markReadSeq < 0)
                        ? ch.lastMsgSeq
                        : *request.markReadSeq;
                    if (targetSeq >= ch.lastReadSeq) {
                        prev.readSeqModified = (targetSeq > ch.lastReadSeq) || (ch.unreadCount > 0);
                        prev.appliedLastReadSeq = targetSeq;
                        ch.lastReadSeq = targetSeq;
                        ch.unreadCount = computeUnreadCountFromSeq(
                            ch.lastMsgSeq, ch.lastReadSeq, 0);
                        if (prev.readSeqModified) {
                            cRev.readSeqRev = prev.rev;
                        }
                    }
                }
                break;
            }
        }
        break;
    }
    recomputeUnreadTotals();
    emit guildUpdated(request.guildId);

    const QPointer<GuildCatalogController> self(this);
    _backend.setPreference(request, [self, ctx = *ctx, request, prev, callback](
                                        bool ok,
                                        bool res,
                                        const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            if (prev.valid) {
                for (auto &g : self->_guilds) {
                    if (g.guildId != request.guildId) continue;
                    if (!prev.isChannel) {
                        const auto gRev = self->_guildPrefRevisions.value(request.guildId);
                        if (request.muteDurationMinutes && gRev.muteRev == prev.rev) {
                            g.muteUntilMs = prev.muteUntilMs;
                        }
                        if (request.allowDirectMessages && gRev.allowDmRev == prev.rev) {
                            g.allowDirectMessages = prev.allowDirectMessages;
                        }
                        if (request.suppressEveryone && gRev.suppressEveryoneRev == prev.rev) {
                            g.suppressEveryone = prev.suppressEveryone;
                        }
                        if (request.nickname && gRev.nicknameRev == prev.rev) {
                            g.myNickname = prev.myNickname;
                        }
                    } else {
                        const QString cKey = channelPrefKey(request.guildId, request.channelId);
                        const auto cRev = self->_channelPrefRevisions.value(cKey);
                        for (auto &ch : g.channels) {
                            if (ch.channelId != request.channelId) continue;
                            if (request.muteDurationMinutes && cRev.muteRev == prev.rev) {
                                ch.muteUntilMs = prev.muteUntilMs;
                            }
                            if (request.followed && cRev.followedRev == prev.rev) {
                                ch.followed = prev.followed;
                            }
                            if (request.collapsed && cRev.collapsedRev == prev.rev) {
                                ch.collapsed = prev.collapsed;
                            }
                            if (request.markReadSeq && prev.readSeqModified &&
                                cRev.readSeqRev == prev.rev &&
                                ch.lastReadSeq <= prev.appliedLastReadSeq) {
                                ch.lastReadSeq = prev.prevLastReadSeq;
                                ch.unreadCount = computeUnreadCountFromSeq(
                                    ch.lastMsgSeq, ch.lastReadSeq, prev.prevUnreadCount);
                            }
                            break;
                        }
                    }
                    break;
                }
                self->recomputeUnreadTotals();
                emit self->guildUpdated(request.guildId);
            }
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, false, err);
            return;
        }
        if (callback) callback(true, res, err);
    });
    return true;
}

void GuildCatalogController::markChannelReadLocal(
    const QString &guildId,
    const QString &channelId,
    qint64 lastReadSeq) {
    if (guildId.isEmpty() || channelId.isEmpty() || lastReadSeq <= 0) return;
    bool needsAdvance = false;
    for (const auto &g : _guilds) {
        if (g.guildId != guildId) continue;
        for (const auto &ch : g.channels) {
            if (ch.channelId != channelId) continue;
            needsAdvance = (lastReadSeq > ch.lastReadSeq) ||
                (lastReadSeq >= ch.lastMsgSeq && ch.unreadCount > 0);
            break;
        }
        break;
    }
    if (!needsAdvance) return;

    SetGuildPrefRequest req;
    req.guildId = guildId;
    req.channelId = channelId;
    req.markReadSeq = lastReadSeq;
    if (setGuildPreference(req)) {
        return;
    }

    // Fallback when offline / guest / no preference backend configured:
    for (auto &g : _guilds) {
        if (g.guildId != guildId) continue;
        for (auto &ch : g.channels) {
            if (ch.channelId != channelId) continue;
            ch.lastReadSeq = std::max(ch.lastReadSeq, lastReadSeq);
            ch.unreadCount = computeUnreadCountFromSeq(ch.lastMsgSeq, ch.lastReadSeq, 0);
            _channelPrefRevisions[channelPrefKey(guildId, channelId)].readSeqRev = ++_nextPrefRevision;
            break;
        }
        break;
    }
    recomputeUnreadTotals();
    emit guildUpdated(guildId);
}

void GuildCatalogController::applyOptimisticVoiceState(
    const VoiceMemberState &state,
    bool leftChannel) {
    if (state.guildId.isEmpty() || state.userId.isEmpty()) return;
    for (auto &g : _guilds) {
        if (g.guildId != state.guildId) continue;
        g.voiceStates.erase(
            std::remove_if(g.voiceStates.begin(), g.voiceStates.end(),
                           [&](const VoiceMemberState &v) { return v.userId == state.userId; }),
            g.voiceStates.end());
        if (!leftChannel && !state.channelId.isEmpty()) {
            g.voiceStates.push_back(state);
        }
        auto &members = _membersByGuild[state.guildId];
        for (auto &m : members) {
            if (m.userId != state.userId) continue;
            if (leftChannel || state.channelId.isEmpty()) {
                m.activeChannelId.clear();
                m.activeChannelName.clear();
                m.screenSharing = false;
                m.selfMuted = false;
                m.selfDeafened = false;
            } else {
                m.activeChannelId = state.channelId;
                for (const auto &ch : g.channels) {
                    if (ch.channelId == state.channelId) {
                        m.activeChannelName = ch.name;
                        break;
                    }
                }
                m.screenSharing = state.screenSharing;
                m.selfMuted = state.selfMuted;
                m.selfDeafened = state.selfDeafened;
            }
            break;
        }
        emit guildVoiceStatesChanged(state.guildId);
        emit guildUpdated(state.guildId);
        if (_membersByGuild.contains(state.guildId)) {
            emit guildMembersChanged(state.guildId);
        }
        break;
    }
}

void GuildCatalogController::applyChannelVoiceStatesSnapshot(
    const QString &guildId,
    const QString &channelId,
    const std::vector<VoiceMemberState> &channelStates) {
    if (guildId.isEmpty() || channelId.isEmpty()) return;
    for (auto &g : _guilds) {
        if (g.guildId != guildId) continue;

        QSet<QString> incomingUsers;
        QSet<QString> newerUsers;
        QHash<QString, qint64> latestJoins;
        for (const auto &v : g.voiceStates) latestJoins.insert(v.userId, v.joinedAtMs);
        qint64 snapshotJoin = 0;
        std::vector<VoiceMemberState> normalized;
        normalized.reserve(channelStates.size());
        for (auto st : channelStates) {
            if (st.userId.isEmpty()) continue;
            if (st.guildId.isEmpty()) st.guildId = guildId;
            if (st.channelId.isEmpty()) st.channelId = channelId;
            if (st.userId == _session.userId()) snapshotJoin = st.joinedAtMs;
            // A newer presence event may have moved the user while the join
            // request was outstanding. Keep that event even for the same channel.
            const auto current = latestJoins.value(st.userId);
            if (current > st.joinedAtMs) {
                newerUsers.insert(st.userId);
                continue;
            }
            incomingUsers.insert(st.userId);
            normalized.push_back(std::move(st));
        }

        g.voiceStates.erase(
            std::remove_if(g.voiceStates.begin(), g.voiceStates.end(),
                           [&](const VoiceMemberState &v) {
                               if (incomingUsers.contains(v.userId)) return true;
                               if (v.channelId != channelId || newerUsers.contains(v.userId)) return false;
                               return snapshotJoin <= 0 || v.joinedAtMs <= snapshotJoin;
                           }),
            g.voiceStates.end());
        for (auto &st : normalized) {
            g.voiceStates.push_back(std::move(st));
        }

        if (_membersByGuild.contains(guildId)) {
            QString chName;
            for (const auto &ch : g.channels) {
                if (ch.channelId == channelId) {
                    chName = ch.name;
                    break;
                }
            }
            auto &members = _membersByGuild[guildId];
            for (auto &m : members) {
                auto it = std::find_if(g.voiceStates.begin(), g.voiceStates.end(),
                                       [&](const VoiceMemberState &v) {
                                           return v.userId == m.userId && v.channelId == channelId;
                                       });
                if (it != g.voiceStates.end()) {
                    m.activeChannelId = channelId;
                    m.activeChannelName = chName;
                    m.screenSharing = it->screenSharing;
                    m.selfMuted = it->selfMuted;
                    m.selfDeafened = it->selfDeafened;
                } else if (m.activeChannelId == channelId) {
                    m.activeChannelId.clear();
                    m.activeChannelName.clear();
                    m.screenSharing = false;
                    m.selfMuted = false;
                    m.selfDeafened = false;
                }
            }
        }

        emit guildVoiceStatesChanged(guildId);
        emit guildUpdated(guildId);
        if (_membersByGuild.contains(guildId)) {
            emit guildMembersChanged(guildId);
        }
        break;
    }
}

void GuildCatalogController::applyGuildJoinedEvent(const QJsonObject &payload) {
    const GuildSnapshot parsed = parseSingleGuildResponse(payload);
    if (!parsed.guildId.isEmpty() && !parsed.name.isEmpty()) {
        upsertGuildLocal(parsed);
        emit guildsChanged();
        return;
    }
    refreshJoinedGuilds();
}

void GuildCatalogController::applyGuildLeftEvent(const QJsonObject &payload) {
    const QString guildId = extractIdField(payload, QStringLiteral("guildId"), QStringLiteral("guildID"));
    const QString userId = extractIdField(payload, QStringLiteral("userId"), QStringLiteral("userID"));
    if (guildId.isEmpty()) return;
    if (userId.isEmpty() || userId == _session.userId()) {
        if (removeGuildLocal(guildId)) {
            emit guildsChanged();
        }
    } else if (_membersByGuild.contains(guildId)) {
        auto &members = _membersByGuild[guildId];
        members.erase(
            std::remove_if(members.begin(), members.end(),
                           [&](const GuildMember &m) { return m.userId == userId; }),
            members.end());
        emit guildMembersChanged(guildId);
    }
}

void GuildCatalogController::applyGuildStructureUpdatedEvent(const QJsonObject &payload) {
    if (payload.value(QStringLiteral("guild")).isObject()) {
        const GuildSnapshot g = parseGuildSnapshot(payload.value(QStringLiteral("guild")).toObject());
        if (!g.guildId.isEmpty()) {
            upsertGuildLocal(g);
            emit guildUpdated(g.guildId);
            emit guildsChanged();
            return;
        }
    }

    const QString guildId = extractIdField(payload, QStringLiteral("guildId"), QStringLiteral("guildID"));
    const QString action = payload.value(QStringLiteral("action")).toString().trimmed();
    const QString channelId = extractIdField(payload, QStringLiteral("channelId"), QStringLiteral("channelID"));

    if (!guildId.isEmpty() && !action.isEmpty()) {
        for (auto &g : _guilds) {
            if (g.guildId != guildId) continue;

            if (action == QStringLiteral("guild_updated")) {
                if (payload.contains(QStringLiteral("name"))) {
                    const QString nextName = payload.value(QStringLiteral("name")).toString().trimmed();
                    if (!nextName.isEmpty()) g.name = nextName;
                }
                if (payload.contains(QStringLiteral("iconText"))) {
                    g.iconText = payload.value(QStringLiteral("iconText")).toString();
                }
                if (payload.contains(QStringLiteral("iconColor"))) {
                    g.iconColor = payload.value(QStringLiteral("iconColor")).toString();
                }
                if (payload.contains(QStringLiteral("iconUrl")) ||
                    payload.contains(QStringLiteral("iconURL"))) {
                    g.iconUrl = payload.contains(QStringLiteral("iconUrl"))
                        ? payload.value(QStringLiteral("iconUrl")).toString()
                        : payload.value(QStringLiteral("iconURL")).toString();
                }
                if (payload.contains(QStringLiteral("description"))) {
                    g.description = payload.value(QStringLiteral("description")).toString();
                }
                if (payload.contains(QStringLiteral("regionTag"))) {
                    g.regionTag = payload.value(QStringLiteral("regionTag")).toString();
                }
                emit guildUpdated(guildId);
                emit guildsChanged();
                return;
            }
            if ((action == QStringLiteral("role_upserted") ||
                 action == QStringLiteral("role_deleted")) &&
                payload.value(QStringLiteral("roles")).isArray()) {
                std::vector<GuildRole> nextRoles;
                for (const auto &v : payload.value(QStringLiteral("roles")).toArray()) {
                    if (v.isObject()) nextRoles.push_back(parseGuildRole(v.toObject()));
                }
                g.roles = std::move(nextRoles);
                bool removedSelfRole = false;
                if (action == QStringLiteral("role_deleted")) {
                    const QString deletedRoleId = extractIdField(
                        payload, QStringLiteral("roleId"), QStringLiteral("roleID"));
                    if (!deletedRoleId.isEmpty()) {
                        removedSelfRole = g.myRoleIds.removeAll(deletedRoleId) > 0;
                    }
                }
                recomputeMyGuildPermissions(g, _session.userId(), removedSelfRole);
                emit guildUpdated(guildId);
                emit guildsChanged();
                return;
            }
            if (action == QStringLiteral("member_banned")) {
                const QString bannedUid = extractIdField(payload, QStringLiteral("userId"), QStringLiteral("userID"));
                if (!bannedUid.isEmpty()) {
                    if (_membersByGuild.contains(guildId)) {
                        auto &members = _membersByGuild[guildId];
                        const size_t before = members.size();
                        members.erase(
                            std::remove_if(members.begin(), members.end(),
                                           [&](const GuildMember &m) { return m.userId == bannedUid; }),
                            members.end());
                        if (members.size() != before) {
                            emit guildMembersChanged(guildId);
                        }
                    }
                    VoiceMemberState removed;
                    removed.guildId = guildId;
                    removed.userId = bannedUid;
                    applyOptimisticVoiceState(removed, /*leftChannel=*/true);
                    return;
                }
            }
            if (action == QStringLiteral("channel_created") ||
                action == QStringLiteral("channel_updated")) {
                if (payload.value(QStringLiteral("channel")).isObject()) {
                    GuildChannel incoming = parseGuildChannel(
                        payload.value(QStringLiteral("channel")).toObject());
                    if (incoming.guildId.isEmpty()) incoming.guildId = guildId;
                    if (incoming.channelId.isEmpty()) incoming.channelId = channelId;
                    if (!incoming.channelId.isEmpty()) {
                        auto it = std::find_if(
                            g.channels.begin(), g.channels.end(),
                            [&](const GuildChannel &c) { return c.channelId == incoming.channelId; });
                        if (it != g.channels.end()) {
                            mergeChannelPreservingLocalPrefs(*it, incoming);
                        } else {
                            g.channels.push_back(std::move(incoming));
                        }
                        std::stable_sort(
                            g.channels.begin(), g.channels.end(),
                            [](const GuildChannel &a, const GuildChannel &b) {
                                return a.position < b.position;
                            });
                        recomputeUnreadTotals();
                        ensureValidSelection();
                        emit guildUpdated(guildId);
                        emit guildsChanged();
                        return;
                    }
                }
            } else if (action == QStringLiteral("channel_deleted") && !channelId.isEmpty()) {
                g.channels.erase(
                    std::remove_if(g.channels.begin(), g.channels.end(),
                                   [&](const GuildChannel &c) { return c.channelId == channelId; }),
                    g.channels.end());
                for (auto &c : g.channels) {
                    if (c.parentId == channelId) {
                        c.parentId.clear();
                    }
                }
                g.voiceStates.erase(
                    std::remove_if(g.voiceStates.begin(), g.voiceStates.end(),
                                   [&](const VoiceMemberState &v) { return v.channelId == channelId; }),
                    g.voiceStates.end());
                if (_lastTextChannelByGuild.value(guildId) == channelId) {
                    _lastTextChannelByGuild.remove(guildId);
                }
                _channelPrefRevisions.remove(channelPrefKey(guildId, channelId));
                recomputeUnreadTotals();
                ensureValidSelection();
                emit channelDeleted(guildId, channelId);
                emit guildUpdated(guildId);
                emit guildsChanged();
                return;
            }
            break;
        }
    }

    if (!guildId.isEmpty() && payload.value(QStringLiteral("channels")).isArray()) {
        for (auto &g : _guilds) {
            if (g.guildId != guildId) continue;
            QHash<QString, GuildChannel> existingById;
            for (const auto &oldCh : g.channels) {
                existingById.insert(oldCh.channelId, oldCh);
            }
            std::vector<GuildChannel> nextChannels;
            for (const auto &v : payload.value(QStringLiteral("channels")).toArray()) {
                if (!v.isObject()) continue;
                GuildChannel ch = parseGuildChannel(v.toObject());
                if (const auto oldIt = existingById.constFind(ch.channelId);
                    oldIt != existingById.cend()) {
                    GuildChannel merged = oldIt.value();
                    mergeChannelPreservingLocalPrefs(merged, ch);
                    ch = std::move(merged);
                }
                nextChannels.push_back(std::move(ch));
            }
            g.channels = std::move(nextChannels);
            if (payload.value(QStringLiteral("roles")).isArray()) {
                std::vector<GuildRole> nextRoles;
                for (const auto &v : payload.value(QStringLiteral("roles")).toArray()) {
                    if (v.isObject()) nextRoles.push_back(parseGuildRole(v.toObject()));
                }
                g.roles = std::move(nextRoles);
                recomputeMyGuildPermissions(g, _session.userId());
            }
            recomputeUnreadTotals();
            ensureValidSelection();
            emit guildUpdated(guildId);
            emit guildsChanged();
            return;
        }
    }
    refreshJoinedGuilds();
}

void GuildCatalogController::applyGuildMemberRoleUpdatedEvent(const QJsonObject &payload) {
    const QString guildId = extractIdField(payload, QStringLiteral("guildId"), QStringLiteral("guildID"));
    const QString userId = extractIdField(payload, QStringLiteral("userId"), QStringLiteral("userID"));
    if (guildId.isEmpty()) return;

    QStringList roleIds;
    const QJsonValue rolesVal = payload.contains(QStringLiteral("roleIds"))
        ? payload.value(QStringLiteral("roleIds"))
        : payload.value(QStringLiteral("roleIDs"));
    if (rolesVal.isArray()) {
        for (const auto &v : rolesVal.toArray()) {
            const QString s = v.toString().trimmed();
            if (!s.isEmpty()) roleIds.push_back(s);
        }
    }

    if (!userId.isEmpty() && userId == _session.userId()) {
        for (auto &g : _guilds) {
            if (g.guildId != guildId) continue;
            if (!roleIds.isEmpty() || rolesVal.isArray()) {
                g.myRoleIds = roleIds;
            }
            const bool isOwner = !g.ownerUserId.isEmpty() && g.ownerUserId == userId;
            if (isOwner) {
                g.myPermissions = GuildPerm::All;
            } else if (payload.contains(QStringLiteral("permissions")) ||
                       payload.contains(QStringLiteral("myPermissions"))) {
                const QJsonValue pv = payload.contains(QStringLiteral("myPermissions"))
                    ? payload.value(QStringLiteral("myPermissions"))
                    : payload.value(QStringLiteral("permissions"));
                g.myPermissions = static_cast<qint64>(pv.toDouble(static_cast<double>(g.myPermissions)));
            } else {
                recomputeMyGuildPermissions(g, userId, /*allowEmptyRoleSetZero=*/true);
            }
            emit guildUpdated(guildId);
            break;
        }
    }

    if (_membersByGuild.contains(guildId)) {
        auto &members = _membersByGuild[guildId];
        for (auto &m : members) {
            if (m.userId != userId) continue;
            if (payload.value(QStringLiteral("member")).isObject()) {
                m = parseGuildMember(payload.value(QStringLiteral("member")).toObject());
            } else {
                m.roleIds = roleIds;
                if (payload.value(QStringLiteral("roleBadge")).isString()) {
                    m.highestRoleName = payload.value(QStringLiteral("roleBadge")).toString();
                } else if (payload.value(QStringLiteral("highestRoleName")).isString()) {
                    m.highestRoleName = payload.value(QStringLiteral("highestRoleName")).toString();
                }
                if (payload.value(QStringLiteral("roleColor")).isString()) {
                    m.highestRoleColor = payload.value(QStringLiteral("roleColor")).toString();
                } else if (payload.value(QStringLiteral("highestRoleColor")).isString()) {
                    m.highestRoleColor = payload.value(QStringLiteral("highestRoleColor")).toString();
                }
            }
            emit guildMembersChanged(guildId);
            break;
        }
    }
}

void GuildCatalogController::applyGuildVoiceStateUpdatedEvent(const QJsonObject &payload) {
    if (payload.value(QStringLiteral("voiceStates")).isArray()) {
        const QString guildId = extractIdField(payload, QStringLiteral("guildId"), QStringLiteral("guildID"));
        if (!guildId.isEmpty()) {
            for (auto &g : _guilds) {
                if (g.guildId != guildId) continue;
                std::vector<VoiceMemberState> list;
                for (const auto &v : payload.value(QStringLiteral("voiceStates")).toArray()) {
                    if (v.isObject()) list.push_back(parseVoiceMemberState(v.toObject()));
                }
                g.voiceStates = std::move(list);
                emit guildVoiceStatesChanged(guildId);
                emit guildUpdated(guildId);
                return;
            }
        }
    }
    const VoiceMemberState st = parseSingleVoiceStateResponse(payload);
    const bool left = payload.value(QStringLiteral("left")).toBool(false) || st.channelId.isEmpty();
    if (const auto current = findVoiceMemberState(st.guildId, st.userId)) {
        if (left && !st.channelId.isEmpty() && st.channelId != current->channelId) return;
        if (current->joinedAtMs > 0 &&
            (left ? st.joinedAtMs != current->joinedAtMs : st.joinedAtMs < current->joinedAtMs)) {
            return;
        }
    }
    applyOptimisticVoiceState(st, left);
}

void GuildCatalogController::applyChannelMessageCreatedEvent(const QJsonObject &payload) {
    const ChannelMessage msg = parseSingleChannelMessageResponse(payload);
    if (msg.guildId.isEmpty() || msg.channelId.isEmpty()) return;
    for (auto &g : _guilds) {
        if (g.guildId != msg.guildId) continue;
        for (auto &ch : g.channels) {
            if (ch.channelId != msg.channelId) continue;
            if (msg.seq > ch.lastMsgSeq) {
                ch.lastMsgSeq = msg.seq;
                if (!msg.content.isEmpty()) {
                    ch.lastMsgPreview = msg.content;
                } else if (msg.kind == QStringLiteral("image")) {
                    ch.lastMsgPreview = QStringLiteral("[Image]");
                } else if (msg.kind == QStringLiteral("sticker")) {
                    ch.lastMsgPreview = QStringLiteral("[Sticker]");
                } else {
                    ch.lastMsgPreview = msg.inviteChannelName;
                }
                ch.lastMsgAtMs = msg.createdAtMs;
            }
            const bool isMine = (!msg.senderUserId.isEmpty() && msg.senderUserId == _session.userId());
            const bool isSelectedActive = _textChannelActivelyViewed &&
                (msg.guildId == _selectedGuildId && msg.channelId == _selectedTextChannelId);
            if (!isMine && !isSelectedActive && msg.seq > ch.lastReadSeq) {
                ++ch.unreadCount;
            } else if (msg.seq > ch.lastReadSeq) {
                ch.lastReadSeq = msg.seq;
                if (ch.lastReadSeq >= ch.lastMsgSeq) {
                    ch.unreadCount = 0;
                }
                _channelPrefRevisions[channelPrefKey(msg.guildId, msg.channelId)].readSeqRev =
                    ++_nextPrefRevision;
            }
            recomputeUnreadTotals();
            emit guildUpdated(msg.guildId);
            return;
        }
    }
}

void GuildCatalogController::applyPresenceBatchEvent(const std::vector<UserPresence> &items) {
    if (items.empty() || _membersByGuild.isEmpty()) return;
    QHash<QString, UserPresence> lookup;
    lookup.reserve(static_cast<int>(items.size()));
    for (const auto &p : items) {
        if (!p.userId.isEmpty()) {
            lookup.insert(p.userId, p);
        }
    }
    if (lookup.isEmpty()) return;

    const QString selfUid = _session.isLoggedIn() ? _session.userId() : QString();
    for (auto it = _membersByGuild.begin(); it != _membersByGuild.end(); ++it) {
        const QString guildId = it.key();
        QSet<QString> voiceUserIds;
        if (const auto g = findGuild(guildId)) {
            for (const auto &vs : g->voiceStates) {
                if (!vs.userId.isEmpty() && !vs.channelId.isEmpty()) {
                    voiceUserIds.insert(vs.userId);
                }
            }
        }
        bool changed = false;
        for (auto &m : it.value()) {
            const auto pit = lookup.constFind(m.userId);
            if (pit == lookup.cend()) continue;
            const bool inVoice = voiceUserIds.contains(m.userId);
            const bool isSelf = !selfUid.isEmpty() && m.userId == selfUid;
            const bool nextOnline = (pit->status != PresenceStatus::Offline) || inVoice || isSelf;
            QString nextStatus = presenceStatusToWire(pit->status);
            if (nextOnline && nextStatus == QStringLiteral("offline")) {
                nextStatus = QStringLiteral("online");
            }
            if (m.online != nextOnline || m.presenceStatus != nextStatus) {
                m.online = nextOnline;
                m.presenceStatus = nextStatus;
                changed = true;
            }
        }
        if (changed) {
            emit guildMembersChanged(guildId);
        }
    }
}

void GuildCatalogController::handleHelloReceived(const EventStreamHello &hello) {
    if (hello.syncResetRequired) {
        return;
    }
    if (!_hasSyncedOnce && _guilds.empty()) {
        return;
    }
    syncGuildWatchSubscription();
    if (!_loading) {
        refreshJoinedGuilds();
    }
}

void GuildCatalogController::handleSyncResetRequired() {
    refreshJoinedGuilds();
}

} // namespace OpenMeeting
