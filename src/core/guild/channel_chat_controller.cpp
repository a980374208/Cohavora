// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/guild/channel_chat_controller.h"

#include "src/core/guild/guild_catalog_controller.h"
#include "src/net/server_error_messages.h"
#include "src/net/session_manager.h"
#include "src/net/user_event_stream_client.h"

#include <QtCore/QPointer>
#include <QtCore/QUuid>

#include <algorithm>

namespace OpenMeeting {

ChannelChatController::Backend ChannelChatController::defaultBackend(SessionManager &session) {
    Backend b;
    b.getHistory = [&session](const ChannelMessageHistoryRequest &req,
                              ResultCallback<ChannelMessageHistoryResponse> cb) {
        session.httpClient().getChannelMessageHistory(req, std::move(cb));
    };
    b.searchMessages = [&session](const ChannelMessageSearchRequest &req,
                                  ResultCallback<ChannelMessageSearchResponse> cb) {
        session.httpClient().searchChannelMessages(req, std::move(cb));
    };
    b.sendMessage = [&session](const SendChannelMessageRequest &req,
                               ResultCallback<ChannelMessage> cb) {
        session.httpClient().sendChannelMessage(req, std::move(cb));
    };
    b.reactMessage = [&session](const ReactChannelMessageRequest &req,
                                ResultCallback<ChannelMessage> cb) {
        session.httpClient().reactChannelMessage(req, std::move(cb));
    };
    b.pinMessage = [&session](const PinChannelMessageRequest &req,
                              ResultCallback<ChannelMessage> cb) {
        session.httpClient().pinChannelMessage(req, std::move(cb));
    };
    b.deleteMessage = [&session](const DeleteChannelMessageRequest &req,
                                 ResultCallback<bool> cb) {
        session.httpClient().deleteChannelMessage(req, std::move(cb));
    };
    return b;
}

ChannelChatController::ChannelChatController(
    SessionManager &session,
    UserEventStreamClient &eventStream,
    GuildCatalogController *guildCatalog,
    QObject *parent)
    : ChannelChatController(session, eventStream, guildCatalog, defaultBackend(session), parent) {}

ChannelChatController::ChannelChatController(
    SessionManager &session,
    UserEventStreamClient &eventStream,
    GuildCatalogController *guildCatalog,
    Backend backend,
    QObject *parent)
    : QObject(parent)
    , _session(session)
    , _eventStream(eventStream)
    , _guildCatalog(guildCatalog)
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

    connect(&_eventStream, &UserEventStreamClient::channelMessageCreated,
            this, &ChannelChatController::applyChannelMessageCreatedEvent);
    connect(&_eventStream, &UserEventStreamClient::channelMessageUpdated,
            this, &ChannelChatController::applyChannelMessageUpdatedEvent);
    connect(&_eventStream, &UserEventStreamClient::channelMessageDeleted,
            this, &ChannelChatController::applyChannelMessageDeletedEvent);
    connect(&_eventStream, &UserEventStreamClient::helloReceived,
            this, &ChannelChatController::handleHelloReceived);
    connect(&_eventStream, &UserEventStreamClient::syncResetRequired,
            this, &ChannelChatController::handleSyncResetRequired);

    if (_guildCatalog) {
        connect(_guildCatalog, &GuildCatalogController::selectedTextChannelChanged,
                this, [this](const QString &guildId, const QString &channelId) {
                    setActiveChannel(guildId, channelId, /*autoLoadHistory=*/true);
                });
        connect(_guildCatalog, &GuildCatalogController::channelDeleted,
                this, [this](const QString &guildId, const QString &channelId) {
                    _timelines.remove(channelScopeKey(guildId, channelId));
                });
    }
}

QString ChannelChatController::channelScopeKey(const QString &guildId, const QString &channelId) {
    return guildId + QLatin1Char(':') + channelId;
}

std::optional<ChannelChatController::RequestContext> ChannelChatController::captureContext() const {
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

bool ChannelChatController::isContextCurrent(const RequestContext &ctx) const {
    return _session.isLoggedIn() &&
        _session.authGeneration() == ctx.authGeneration &&
        _session.httpClient().authRevision() == ctx.httpRevision &&
        _session.serverBaseUrl() == ctx.serverUrl &&
        _session.userId() == ctx.userId;
}

void ChannelChatController::resetForSessionChange() {
    ++_syncEpoch;
    ++_historyGeneration;
    ++_searchGeneration;
    _activeGuildId.clear();
    _activeChannelId.clear();
    decltype(_timelines){}.swap(_timelines);
    decltype(_channelPasswords){}.swap(_channelPasswords);
    decltype(_searchResults){}.swap(_searchResults);
    _searchTotal = 0;
    _lastError.clear();
    if (_loadingHistory) {
        _loadingHistory = false;
        emit historyLoadingChanged(false);
    }
    if (_searching) {
        _searching = false;
        emit searchingChanged(false);
    }
}

void ChannelChatController::pruneInactiveTimelines() {
    const QString activeKey = (!_activeGuildId.isEmpty() && !_activeChannelId.isEmpty())
        ? channelScopeKey(_activeGuildId, _activeChannelId)
        : QString();
    const size_t activeSlot = (!activeKey.isEmpty() && _timelines.contains(activeKey)) ? 1 : 0;
    while (static_cast<size_t>(_timelines.size()) > kMaxCachedInactiveTimelines + activeSlot) {
        auto victim = _timelines.end();
        for (auto it = _timelines.begin(); it != _timelines.end(); ++it) {
            if (!activeKey.isEmpty() && it.key() == activeKey) continue;
            if (victim == _timelines.end() || it->lastAccessTick < victim->lastAccessTick) {
                victim = it;
            }
        }
        if (victim == _timelines.end()) break;
        _timelines.erase(victim);
    }
}

void ChannelChatController::setChannelAccessPassword(
    const QString &guildId,
    const QString &channelId,
    const QString &password) {
    if (guildId.isEmpty() || channelId.isEmpty()) return;
    const QString key = channelScopeKey(guildId, channelId);
    const QString trimmed = password.trimmed();
    if (trimmed.isEmpty()) {
        _channelPasswords.remove(key);
    } else {
        _channelPasswords.insert(key, trimmed);
    }
}

bool ChannelChatController::hasChannelAccessPassword(
    const QString &guildId,
    const QString &channelId) const {
    if (guildId.isEmpty() || channelId.isEmpty()) return false;
    return _channelPasswords.contains(channelScopeKey(guildId, channelId));
}

void ChannelChatController::clearChannelAccessPassword(
    const QString &guildId,
    const QString &channelId) {
    if (guildId.isEmpty() || channelId.isEmpty()) return;
    _channelPasswords.remove(channelScopeKey(guildId, channelId));
}

void ChannelChatController::setActiveChannel(
    const QString &guildId,
    const QString &channelId,
    bool autoLoadHistory) {
    if (_activeGuildId == guildId && _activeChannelId == channelId) {
        if (autoLoadHistory && !guildId.isEmpty() && !channelId.isEmpty()) {
            const auto key = channelScopeKey(guildId, channelId);
            if (auto it = _timelines.find(key); it != _timelines.end()) {
                it->lastAccessTick = ++_timelineAccessClock;
                if (!it->initialized) {
                    loadInitialHistory(guildId, channelId);
                }
            } else {
                loadInitialHistory(guildId, channelId);
            }
        }
        return;
    }
    _activeGuildId = guildId;
    _activeChannelId = channelId;
    emit activeChannelChanged(_activeGuildId, _activeChannelId);

    if (_activeGuildId.isEmpty() || _activeChannelId.isEmpty()) {
        return;
    }
    const QString key = channelScopeKey(_activeGuildId, _activeChannelId);
    const auto it = _timelines.find(key);
    if (it == _timelines.end() || !it->initialized) {
        if (it != _timelines.end()) {
            it->lastAccessTick = ++_timelineAccessClock;
        }
        if (autoLoadHistory) {
            loadInitialHistory(_activeGuildId, _activeChannelId);
        }
    } else {
        it->lastAccessTick = ++_timelineAccessClock;
        if (!_guildCatalog || _guildCatalog->isTextChannelActivelyViewed()) {
            acknowledgeActiveChannelRead();
        }
    }
    pruneInactiveTimelines();
}

std::vector<ChannelMessage> ChannelChatController::messagesForChannel(
    const QString &guildId,
    const QString &channelId) const {
    return _timelines.value(channelScopeKey(guildId, channelId)).messages;
}

const std::vector<ChannelMessage> &ChannelChatController::activeMessages() const {
    static const std::vector<ChannelMessage> kEmpty;
    if (_activeGuildId.isEmpty() || _activeChannelId.isEmpty()) {
        return kEmpty;
    }
    const auto it = _timelines.constFind(channelScopeKey(_activeGuildId, _activeChannelId));
    return it != _timelines.cend() ? it->messages : kEmpty;
}

std::vector<ChannelMessage> ChannelChatController::pinnedMessagesForChannel(
    const QString &guildId,
    const QString &channelId) const {
    return _timelines.value(channelScopeKey(guildId, channelId)).pinned;
}

bool ChannelChatController::hasMoreHistory(const QString &guildId, const QString &channelId) const {
    const auto it = _timelines.constFind(channelScopeKey(guildId, channelId));
    return it == _timelines.cend() ? true : it->hasMore;
}

void ChannelChatController::mergeMessagesIntoTimeline(
    ChannelTimeline &timeline,
    const std::vector<ChannelMessage> &incoming,
    bool trimOldestWhenOverCap) {
    for (const auto &msg : incoming) {
        if (msg.messageId.isEmpty() && msg.seq <= 0) continue;
        auto it = std::find_if(timeline.messages.begin(), timeline.messages.end(),
                               [&](const ChannelMessage &existing) {
                                   if (!msg.messageId.isEmpty() && !existing.messageId.isEmpty()) {
                                       return existing.messageId == msg.messageId;
                                   }
                                   return msg.seq > 0 && existing.seq == msg.seq;
                               });
        if (it != timeline.messages.end()) {
            *it = msg;
        } else {
            timeline.messages.push_back(msg);
        }
    }
    std::sort(timeline.messages.begin(), timeline.messages.end(),
              [](const ChannelMessage &a, const ChannelMessage &b) {
                  if (a.seq != b.seq) return a.seq < b.seq;
                  return a.createdAtMs < b.createdAtMs;
              });
    if (timeline.messages.size() > kMaxCachedMessagesPerChannel) {
        if (trimOldestWhenOverCap) {
            const size_t excess = timeline.messages.size() - kMaxCachedMessagesPerChannel;
            timeline.messages.erase(
                timeline.messages.begin(),
                timeline.messages.begin() + static_cast<std::ptrdiff_t>(excess));
            timeline.hasMore = true;
        } else {
            timeline.messages.resize(kMaxCachedMessagesPerChannel);
        }
    }
}

bool ChannelChatController::upsertSingleMessage(const ChannelMessage &msg, bool *outInserted) {
    if (outInserted) *outInserted = false;
    if (msg.guildId.isEmpty() || msg.channelId.isEmpty()) return false;
    ChannelTimeline &timeline = _timelines[channelScopeKey(msg.guildId, msg.channelId)];
    timeline.lastAccessTick = ++_timelineAccessClock;
    auto it = std::find_if(timeline.messages.begin(), timeline.messages.end(),
                           [&](const ChannelMessage &existing) {
                               if (!msg.messageId.isEmpty() && !existing.messageId.isEmpty()) {
                                   return existing.messageId == msg.messageId;
                               }
                               return msg.seq > 0 && existing.seq == msg.seq;
                           });
    if (it != timeline.messages.end()) {
        if (*it == msg) return false;
        *it = msg;
    } else {
        if (outInserted) *outInserted = true;
        const auto pos = std::lower_bound(
            timeline.messages.begin(), timeline.messages.end(), msg,
            [](const ChannelMessage &a, const ChannelMessage &b) {
                if (a.seq != b.seq) return a.seq < b.seq;
                return a.createdAtMs < b.createdAtMs;
            });
        timeline.messages.insert(pos, msg);
        if (timeline.messages.size() > kMaxCachedMessagesPerChannel) {
            timeline.messages.erase(timeline.messages.begin());
            timeline.hasMore = true;
        }
    }

    auto pit = std::find_if(timeline.pinned.begin(), timeline.pinned.end(),
                            [&](const ChannelMessage &p) { return p.messageId == msg.messageId; });
    if (msg.pinned && !msg.deleted) {
        if (pit != timeline.pinned.end()) *pit = msg;
        else timeline.pinned.push_back(msg);
    } else if (pit != timeline.pinned.end()) {
        timeline.pinned.erase(pit);
    }
    pruneInactiveTimelines();
    return true;
}

bool ChannelChatController::loadInitialHistory(
    const QString &guildId,
    const QString &channelId,
    int limit,
    ResultCallback<ChannelMessageHistoryResponse> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.getHistory || guildId.isEmpty() || channelId.isEmpty()) {
        return false;
    }
    ChannelMessageHistoryRequest req;
    req.guildId = guildId;
    req.channelId = channelId;
    req.beforeSeq = 0;
    req.limit = std::clamp(limit, 1, 100);
    req.password = _channelPasswords.value(channelScopeKey(guildId, channelId));

    const quint64 gen = ++_historyGeneration;
    const quint64 syncEpoch = _syncEpoch;
    if (!_loadingHistory) {
        _loadingHistory = true;
        emit historyLoadingChanged(true);
    }
    const QPointer<ChannelChatController> self(this);
    _backend.getHistory(req, [self, ctx = *ctx, gen, syncEpoch, guildId, channelId, callback](
                                 bool ok,
                                 const ChannelMessageHistoryResponse &resp,
                                 const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx) || self->_syncEpoch != syncEpoch) return;
        if (self->_historyGeneration == gen && self->_loadingHistory) {
            self->_loadingHistory = false;
            emit self->historyLoadingChanged(false);
        }
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, ChannelMessageHistoryResponse{}, err);
            return;
        }
        ChannelTimeline &timeline = self->_timelines[channelScopeKey(guildId, channelId)];
        timeline.initialized = true;
        timeline.hasMore = resp.hasMore;
        timeline.lastAccessTick = ++self->_timelineAccessClock;
        self->mergeMessagesIntoTimeline(timeline, resp.messages, /*trimOldestWhenOverCap=*/true);
        self->pruneInactiveTimelines();
        emit self->messagesChanged(guildId, channelId);
        if (guildId == self->_activeGuildId && channelId == self->_activeChannelId &&
            (!self->_guildCatalog || self->_guildCatalog->isTextChannelActivelyViewed())) {
            self->acknowledgeActiveChannelRead();
        }
        if (callback) callback(true, resp, err);
    });
    return true;
}

bool ChannelChatController::loadOlderHistory(
    const QString &guildId,
    const QString &channelId,
    int limit,
    ResultCallback<ChannelMessageHistoryResponse> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.getHistory || guildId.isEmpty() || channelId.isEmpty()) {
        return false;
    }
    const QString key = channelScopeKey(guildId, channelId);
    const auto it = _timelines.constFind(key);
    if (it != _timelines.cend() && !it->hasMore) {
        return false;
    }
    qint64 oldestSeq = 0;
    if (it != _timelines.cend() && !it->messages.empty()) {
        oldestSeq = it->messages.front().seq;
    }
    if (oldestSeq <= 1 && it != _timelines.cend() && it->initialized) {
        _timelines[key].hasMore = false;
        return false;
    }

    ChannelMessageHistoryRequest req;
    req.guildId = guildId;
    req.channelId = channelId;
    req.beforeSeq = oldestSeq;
    req.limit = std::clamp(limit, 1, 100);
    req.password = _channelPasswords.value(key);

    if (!_loadingHistory) {
        _loadingHistory = true;
        emit historyLoadingChanged(true);
    }
    const quint64 gen = ++_historyGeneration;
    const quint64 syncEpoch = _syncEpoch;
    const QPointer<ChannelChatController> self(this);
    _backend.getHistory(req, [self, ctx = *ctx, gen, syncEpoch, guildId, channelId, callback](
                                 bool ok,
                                 const ChannelMessageHistoryResponse &resp,
                                 const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx) || self->_syncEpoch != syncEpoch) return;
        if (self->_historyGeneration == gen && self->_loadingHistory) {
            self->_loadingHistory = false;
            emit self->historyLoadingChanged(false);
        }
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, ChannelMessageHistoryResponse{}, err);
            return;
        }
        ChannelTimeline &timeline = self->_timelines[channelScopeKey(guildId, channelId)];
        timeline.initialized = true;
        timeline.hasMore = resp.hasMore && !resp.messages.empty();
        timeline.lastAccessTick = ++self->_timelineAccessClock;
        self->mergeMessagesIntoTimeline(timeline, resp.messages, /*trimOldestWhenOverCap=*/false);
        self->pruneInactiveTimelines();
        emit self->messagesChanged(guildId, channelId);
        if (callback) callback(true, resp, err);
    });
    return true;
}

bool ChannelChatController::loadPinnedMessages(
    const QString &guildId,
    const QString &channelId,
    ResultCallback<ChannelMessageHistoryResponse> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.getHistory || guildId.isEmpty() || channelId.isEmpty()) {
        return false;
    }
    ChannelMessageHistoryRequest req;
    req.guildId = guildId;
    req.channelId = channelId;
    req.pinnedOnly = true;
    req.limit = 100;
    req.password = _channelPasswords.value(channelScopeKey(guildId, channelId));

    const quint64 syncEpoch = _syncEpoch;
    const QPointer<ChannelChatController> self(this);
    _backend.getHistory(req, [self, ctx = *ctx, syncEpoch, guildId, channelId, callback](
                                 bool ok,
                                 const ChannelMessageHistoryResponse &resp,
                                 const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx) || self->_syncEpoch != syncEpoch) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, ChannelMessageHistoryResponse{}, err);
            return;
        }
        ChannelTimeline &timeline = self->_timelines[channelScopeKey(guildId, channelId)];
        timeline.pinned = resp.messages;
        timeline.lastAccessTick = ++self->_timelineAccessClock;
        self->pruneInactiveTimelines();
        emit self->pinnedMessagesChanged(guildId, channelId);
        if (callback) callback(true, resp, err);
    });
    return true;
}

bool ChannelChatController::searchMessages(
    const ChannelMessageSearchRequest &request,
    ResultCallback<ChannelMessageSearchResponse> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.searchMessages || request.guildId.isEmpty()) {
        return false;
    }
    ChannelMessageSearchRequest effectiveRequest = request;
    if (effectiveRequest.password.isEmpty() && !effectiveRequest.channelId.isEmpty()) {
        effectiveRequest.password = _channelPasswords.value(
            channelScopeKey(effectiveRequest.guildId, effectiveRequest.channelId));
    }
    const quint64 gen = ++_searchGeneration;
    if (!_searching) {
        _searching = true;
        emit searchingChanged(true);
    }
    const QPointer<ChannelChatController> self(this);
    _backend.searchMessages(effectiveRequest, [self, ctx = *ctx, gen, callback](
                                         bool ok,
                                         const ChannelMessageSearchResponse &resp,
                                         const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx) || self->_searchGeneration != gen) {
            return;
        }
        if (self->_searching) {
            self->_searching = false;
            emit self->searchingChanged(false);
        }
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, ChannelMessageSearchResponse{}, err);
            return;
        }
        self->_searchResults = resp.messages;
        self->_searchTotal = resp.total;
        emit self->searchResultsChanged();
        if (callback) callback(true, resp, err);
    });
    return true;
}

void ChannelChatController::clearSearchResults() {
    ++_searchGeneration;
    const bool hadResults = !_searchResults.empty() || _searchTotal != 0;
    _searchResults.clear();
    _searchTotal = 0;
    if (_searching) {
        _searching = false;
        emit searchingChanged(false);
    }
    if (hadResults) {
        emit searchResultsChanged();
    }
}

bool ChannelChatController::sendTextMessage(
    const QString &guildId,
    const QString &channelId,
    const QString &content,
    const QString &replyToId,
    const QStringList &mentions,
    ResultCallback<ChannelMessage> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.sendMessage || guildId.isEmpty() || channelId.isEmpty() ||
        content.trimmed().isEmpty()) {
        return false;
    }
    SendChannelMessageRequest req;
    req.guildId = guildId;
    req.channelId = channelId;
    req.kind = QStringLiteral("text");
    req.content = content;
    req.replyToId = replyToId;
    req.mentions = mentions;
    req.clientMsgId = QUuid::createUuid().toString(QUuid::Id128);
    req.password = _channelPasswords.value(channelScopeKey(guildId, channelId));

    const QPointer<ChannelChatController> self(this);
    _backend.sendMessage(req, [self, ctx = *ctx, guildId, channelId, callback](
                                  bool ok,
                                  const ChannelMessage &msg,
                                  const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, ChannelMessage{}, err);
            return;
        }
        bool inserted = false;
        if (self->upsertSingleMessage(msg, &inserted)) {
            if (inserted) emit self->messageAppended(guildId, channelId, msg);
            else emit self->messageUpdated(guildId, channelId, msg);
            emit self->messagesChanged(guildId, channelId);
        }
        if (self->_guildCatalog && msg.seq > 0) {
            self->_guildCatalog->markChannelReadLocal(guildId, channelId, msg.seq);
        }
        if (callback) callback(true, msg, err);
    });
    return true;
}

bool ChannelChatController::sendImageMessage(
    const QString &guildId,
    const QString &channelId,
    const QString &imageUrl,
    int imageWidth,
    int imageHeight,
    const QString &caption,
    const QString &replyToId,
    ResultCallback<ChannelMessage> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.sendMessage || guildId.isEmpty() || channelId.isEmpty() ||
        imageUrl.trimmed().isEmpty()) {
        return false;
    }
    SendChannelMessageRequest req;
    req.guildId = guildId;
    req.channelId = channelId;
    req.kind = QStringLiteral("image");
    req.content = caption;
    req.imageUrl = imageUrl.trimmed();
    req.imageWidth = imageWidth;
    req.imageHeight = imageHeight;
    req.replyToId = replyToId;
    req.clientMsgId = QUuid::createUuid().toString(QUuid::Id128);
    req.password = _channelPasswords.value(channelScopeKey(guildId, channelId));

    const QPointer<ChannelChatController> self(this);
    _backend.sendMessage(req, [self, ctx = *ctx, guildId, channelId, callback](
                                  bool ok,
                                  const ChannelMessage &msg,
                                  const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, ChannelMessage{}, err);
            return;
        }
        bool inserted = false;
        if (self->upsertSingleMessage(msg, &inserted)) {
            if (inserted) emit self->messageAppended(guildId, channelId, msg);
            else emit self->messageUpdated(guildId, channelId, msg);
            emit self->messagesChanged(guildId, channelId);
        }
        if (self->_guildCatalog && msg.seq > 0) {
            self->_guildCatalog->markChannelReadLocal(guildId, channelId, msg.seq);
        }
        if (callback) callback(true, msg, err);
    });
    return true;
}

bool ChannelChatController::sendStickerMessage(
    const QString &guildId,
    const QString &channelId,
    const QString &stickerId,
    const QString &replyToId,
    ResultCallback<ChannelMessage> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.sendMessage || guildId.isEmpty() || channelId.isEmpty() ||
        stickerId.trimmed().isEmpty()) {
        return false;
    }
    SendChannelMessageRequest req;
    req.guildId = guildId;
    req.channelId = channelId;
    req.kind = QStringLiteral("sticker");
    req.content = stickerId.trimmed();
    req.replyToId = replyToId;
    req.clientMsgId = QUuid::createUuid().toString(QUuid::Id128);
    req.password = _channelPasswords.value(channelScopeKey(guildId, channelId));

    const QPointer<ChannelChatController> self(this);
    _backend.sendMessage(req, [self, ctx = *ctx, guildId, channelId, callback](
                                  bool ok,
                                  const ChannelMessage &msg,
                                  const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, ChannelMessage{}, err);
            return;
        }
        bool inserted = false;
        if (self->upsertSingleMessage(msg, &inserted)) {
            if (inserted) emit self->messageAppended(guildId, channelId, msg);
            else emit self->messageUpdated(guildId, channelId, msg);
            emit self->messagesChanged(guildId, channelId);
        }
        if (self->_guildCatalog && msg.seq > 0) {
            self->_guildCatalog->markChannelReadLocal(guildId, channelId, msg.seq);
        }
        if (callback) callback(true, msg, err);
    });
    return true;
}

bool ChannelChatController::sendVoiceInviteMessage(
    const QString &guildId,
    const QString &channelId,
    const QString &inviteChannelId,
    const QString &inviteChannelName,
    const QString &content,
    ResultCallback<ChannelMessage> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.sendMessage || guildId.isEmpty() || channelId.isEmpty() ||
        inviteChannelId.isEmpty()) {
        return false;
    }
    SendChannelMessageRequest req;
    req.guildId = guildId;
    req.channelId = channelId;
    req.kind = QStringLiteral("voice_invite");
    req.inviteChannelId = inviteChannelId;
    req.inviteChannelName = inviteChannelName;
    req.content = content;
    req.clientMsgId = QUuid::createUuid().toString(QUuid::Id128);
    req.password = _channelPasswords.value(channelScopeKey(guildId, channelId));

    const QPointer<ChannelChatController> self(this);
    _backend.sendMessage(req, [self, ctx = *ctx, guildId, channelId, callback](
                                  bool ok,
                                  const ChannelMessage &msg,
                                  const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, ChannelMessage{}, err);
            return;
        }
        bool inserted = false;
        if (self->upsertSingleMessage(msg, &inserted)) {
            if (inserted) emit self->messageAppended(guildId, channelId, msg);
            else emit self->messageUpdated(guildId, channelId, msg);
            emit self->messagesChanged(guildId, channelId);
        }
        if (callback) callback(true, msg, err);
    });
    return true;
}

bool ChannelChatController::toggleReaction(
    const QString &guildId,
    const QString &channelId,
    const QString &messageId,
    const QString &emoji,
    std::optional<bool> add,
    ResultCallback<ChannelMessage> callback) {
    const auto ctx = captureContext();
    const QString trimmedEmoji = emoji.trimmed();
    if (!ctx || !_backend.reactMessage || guildId.isEmpty() || channelId.isEmpty() ||
        messageId.isEmpty() || trimmedEmoji.isEmpty()) {
        return false;
    }

    bool effectiveAdd = true;
    if (add.has_value()) {
        effectiveAdd = *add;
    } else {
        const auto findMessage = [&]() -> const ChannelMessage * {
            const auto tit = _timelines.constFind(channelScopeKey(guildId, channelId));
            if (tit != _timelines.cend()) {
                for (const auto &m : tit->messages) {
                    if (m.messageId == messageId) return &m;
                }
                for (const auto &m : tit->pinned) {
                    if (m.messageId == messageId) return &m;
                }
            }
            for (const auto &m : _searchResults) {
                if (m.messageId == messageId &&
                    (m.guildId.isEmpty() || m.guildId == guildId) &&
                    (m.channelId.isEmpty() || m.channelId == channelId)) {
                    return &m;
                }
            }
            return nullptr;
        };
        if (const ChannelMessage *found = findMessage()) {
            const QString selfUserId = _session.userId();
            bool alreadyReacted = false;
            if (!selfUserId.isEmpty()) {
                for (const auto &r : found->reactions) {
                    if (r.emoji == trimmedEmoji) {
                        alreadyReacted = r.userIds.contains(selfUserId);
                        break;
                    }
                }
            }
            effectiveAdd = !alreadyReacted;
        }
    }

    ReactChannelMessageRequest req;
    req.guildId = guildId;
    req.channelId = channelId;
    req.messageId = messageId;
    req.emoji = trimmedEmoji;
    req.add = effectiveAdd;
    req.password = _channelPasswords.value(channelScopeKey(guildId, channelId));

    const QPointer<ChannelChatController> self(this);
    _backend.reactMessage(req, [self, ctx = *ctx, guildId, channelId, callback](
                                   bool ok,
                                   const ChannelMessage &msg,
                                   const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, ChannelMessage{}, err);
            return;
        }
        if (!msg.messageId.isEmpty()) {
            if (self->upsertSingleMessage(msg)) {
                emit self->messageUpdated(guildId, channelId, msg);
                emit self->messagesChanged(guildId, channelId);
            }
            for (auto &sr : self->_searchResults) {
                if (sr.messageId == msg.messageId) {
                    sr = msg;
                    emit self->searchResultsChanged();
                    break;
                }
            }
        }
        if (callback) callback(true, msg, err);
    });
    return true;
}

bool ChannelChatController::setMessagePinned(
    const QString &guildId,
    const QString &channelId,
    const QString &messageId,
    bool pinned,
    ResultCallback<ChannelMessage> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.pinMessage || guildId.isEmpty() || channelId.isEmpty() ||
        messageId.isEmpty()) {
        return false;
    }
    PinChannelMessageRequest req;
    req.guildId = guildId;
    req.channelId = channelId;
    req.messageId = messageId;
    req.pinned = pinned;

    const QPointer<ChannelChatController> self(this);
    _backend.pinMessage(req, [self, ctx = *ctx, guildId, channelId, callback](
                                 bool ok,
                                 const ChannelMessage &msg,
                                 const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, ChannelMessage{}, err);
            return;
        }
        if (!msg.messageId.isEmpty() && self->upsertSingleMessage(msg)) {
            emit self->messageUpdated(guildId, channelId, msg);
            emit self->pinnedMessagesChanged(guildId, channelId);
            emit self->messagesChanged(guildId, channelId);
        }
        if (callback) callback(true, msg, err);
    });
    return true;
}

bool ChannelChatController::deleteMessage(
    const QString &guildId,
    const QString &channelId,
    const QString &messageId,
    ResultCallback<bool> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.deleteMessage || guildId.isEmpty() || channelId.isEmpty() ||
        messageId.isEmpty()) {
        return false;
    }
    DeleteChannelMessageRequest req;
    req.guildId = guildId;
    req.channelId = channelId;
    req.messageId = messageId;

    const QPointer<ChannelChatController> self(this);
    _backend.deleteMessage(req, [self, ctx = *ctx, guildId, channelId, messageId, callback](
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
        ChannelTimeline &timeline = self->_timelines[channelScopeKey(guildId, channelId)];
        for (auto &m : timeline.messages) {
            if (m.messageId == messageId) {
                m.deleted = true;
                m.pinned = false;
                m.content.clear();
                break;
            }
        }
        timeline.pinned.erase(
            std::remove_if(timeline.pinned.begin(), timeline.pinned.end(),
                           [&](const ChannelMessage &p) { return p.messageId == messageId; }),
            timeline.pinned.end());
        emit self->messageDeleted(guildId, channelId, messageId);
        emit self->pinnedMessagesChanged(guildId, channelId);
        emit self->messagesChanged(guildId, channelId);
        if (callback) callback(true, res, err);
    });
    return true;
}

void ChannelChatController::acknowledgeActiveChannelRead() {
    if (!_guildCatalog || _activeGuildId.isEmpty() || _activeChannelId.isEmpty()) {
        return;
    }
    qint64 latestSeq = 0;
    const auto it = _timelines.constFind(channelScopeKey(_activeGuildId, _activeChannelId));
    if (it != _timelines.cend() && !it->messages.empty()) {
        latestSeq = it->messages.back().seq;
    }
    if (const auto ch = _guildCatalog->findChannel(_activeGuildId, _activeChannelId)) {
        latestSeq = std::max(latestSeq, ch->lastMsgSeq);
    }
    if (latestSeq > 0) {
        _guildCatalog->markChannelReadLocal(_activeGuildId, _activeChannelId, latestSeq);
    }
}

void ChannelChatController::applyChannelMessageCreatedEvent(const QJsonObject &payload) {
    const ChannelMessage msg = parseSingleChannelMessageResponse(payload);
    if (msg.guildId.isEmpty() || msg.channelId.isEmpty()) return;
    bool inserted = false;
    if (upsertSingleMessage(msg, &inserted)) {
        if (inserted) emit messageAppended(msg.guildId, msg.channelId, msg);
        else emit messageUpdated(msg.guildId, msg.channelId, msg);
        emit messagesChanged(msg.guildId, msg.channelId);
    }
    const bool isSelectedText = (_guildCatalog &&
        msg.guildId == _guildCatalog->selectedGuildId() &&
        msg.channelId == _guildCatalog->selectedTextChannelId());
    const bool canAutoMarkRead = !isSelectedText || _guildCatalog->isTextChannelActivelyViewed();
    if (canAutoMarkRead && msg.guildId == _activeGuildId && msg.channelId == _activeChannelId &&
        _guildCatalog && msg.seq > 0) {
        _guildCatalog->markChannelReadLocal(msg.guildId, msg.channelId, msg.seq);
    }
}

void ChannelChatController::applyChannelMessageUpdatedEvent(const QJsonObject &payload) {
    const ChannelMessage msg = parseSingleChannelMessageResponse(payload);
    if (msg.guildId.isEmpty() || msg.channelId.isEmpty() || msg.messageId.isEmpty()) return;
    if (upsertSingleMessage(msg)) {
        emit messageUpdated(msg.guildId, msg.channelId, msg);
        emit pinnedMessagesChanged(msg.guildId, msg.channelId);
        emit messagesChanged(msg.guildId, msg.channelId);
    }
}

void ChannelChatController::applyChannelMessageDeletedEvent(const QJsonObject &payload) {
    const ChannelMessage parsed = parseSingleChannelMessageResponse(payload);
    const QString guildId = !parsed.guildId.isEmpty()
        ? parsed.guildId
        : payload.value(QStringLiteral("guildID")).toString();
    const QString channelId = !parsed.channelId.isEmpty()
        ? parsed.channelId
        : payload.value(QStringLiteral("channelID")).toString();
    const QString messageId = !parsed.messageId.isEmpty()
        ? parsed.messageId
        : payload.value(QStringLiteral("messageID")).toString();
    if (guildId.isEmpty() || channelId.isEmpty() || messageId.isEmpty()) return;

    const QString key = channelScopeKey(guildId, channelId);
    if (!_timelines.contains(key)) return;
    ChannelTimeline &timeline = _timelines[key];
    bool changed = false;
    for (auto &m : timeline.messages) {
        if (m.messageId == messageId && !m.deleted) {
            m.deleted = true;
            m.pinned = false;
            m.content.clear();
            changed = true;
            break;
        }
    }
    const auto oldPinSize = timeline.pinned.size();
    timeline.pinned.erase(
        std::remove_if(timeline.pinned.begin(), timeline.pinned.end(),
                       [&](const ChannelMessage &p) { return p.messageId == messageId; }),
        timeline.pinned.end());
    if (changed || timeline.pinned.size() != oldPinSize) {
        emit messageDeleted(guildId, channelId, messageId);
        if (timeline.pinned.size() != oldPinSize) {
            emit pinnedMessagesChanged(guildId, channelId);
        }
        emit messagesChanged(guildId, channelId);
    }
}

void ChannelChatController::handleHelloReceived(const EventStreamHello &hello) {
    if (hello.syncResetRequired || _timelines.isEmpty()) {
        return;
    }
    const QString activeKey = (!_activeGuildId.isEmpty() && !_activeChannelId.isEmpty())
        ? channelScopeKey(_activeGuildId, _activeChannelId)
        : QString();
    bool activeInitialized = false;
    for (auto it = _timelines.begin(); it != _timelines.end(); ++it) {
        if (!activeKey.isEmpty() && it.key() == activeKey) {
            activeInitialized = it->initialized;
        } else {
            it->initialized = false;
        }
    }
    if (activeInitialized) {
        loadInitialHistory(_activeGuildId, _activeChannelId);
    }
}

void ChannelChatController::handleSyncResetRequired() {
    ++_syncEpoch;
    ++_historyGeneration;
    if (_loadingHistory) {
        _loadingHistory = false;
        emit historyLoadingChanged(false);
    }
    for (auto it = _timelines.begin(); it != _timelines.end(); ++it) {
        decltype(it->messages){}.swap(it->messages);
        decltype(it->pinned){}.swap(it->pinned);
        it->initialized = false;
        it->hasMore = true;
    }
    if (!_activeGuildId.isEmpty() && !_activeChannelId.isEmpty()) {
        emit messagesChanged(_activeGuildId, _activeChannelId);
        emit pinnedMessagesChanged(_activeGuildId, _activeChannelId);
        loadInitialHistory(_activeGuildId, _activeChannelId);
    }
}

} // namespace OpenMeeting
