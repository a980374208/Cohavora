// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/dm/direct_message_controller.h"

#include "src/net/server_error_messages.h"
#include "src/net/session_manager.h"
#include "src/net/user_event_stream_client.h"

#include <QtCore/QPointer>
#include <QtCore/QUuid>

#include <algorithm>

namespace OpenMeeting {

DirectMessageController::Backend DirectMessageController::defaultBackend(SessionManager &session) {
    Backend b;
    b.listThreads = [&session](ResultCallback<std::vector<DmThread>> cb) {
        session.httpClient().listDmThreads(std::move(cb));
    };
    b.openThread = [&session](const QString &peerUserId,
                              std::optional<qint64> markReadSeq,
                              ResultCallback<DmThread> cb) {
        session.httpClient().openDmThread(peerUserId, markReadSeq, std::move(cb));
    };
    b.getHistory = [&session](const DmHistoryRequest &req, ResultCallback<DmHistoryResponse> cb) {
        session.httpClient().getDmHistory(req, std::move(cb));
    };
    b.sendMessage = [&session](const SendDmMessageRequest &req, ResultCallback<DmMessage> cb) {
        session.httpClient().sendDmMessage(req, std::move(cb));
    };
    b.sendMessageWithThread = [&session](const SendDmMessageRequest &req,
                                         ResultCallback<SendDmMessageResponse> cb) {
        session.httpClient().sendDmMessageWithThread(req, std::move(cb));
    };
    return b;
}

DirectMessageController::DirectMessageController(
    SessionManager &session,
    UserEventStreamClient &eventStream,
    QObject *parent)
    : DirectMessageController(session, eventStream, defaultBackend(session), parent) {}

DirectMessageController::DirectMessageController(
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

    connect(&_eventStream, &UserEventStreamClient::dmMessageCreated,
            this, &DirectMessageController::applyDmMessageCreatedEvent);
    connect(&_eventStream, &UserEventStreamClient::presenceBatchReceived,
            this, &DirectMessageController::applyPresenceBatch);
    connect(&_eventStream, &UserEventStreamClient::syncResetRequired,
            this, &DirectMessageController::handleSyncResetRequired);
}

std::optional<DirectMessageController::RequestContext> DirectMessageController::captureContext() const {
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

bool DirectMessageController::isContextCurrent(const RequestContext &ctx) const {
    return _session.isLoggedIn() &&
        _session.authGeneration() == ctx.authGeneration &&
        _session.httpClient().authRevision() == ctx.httpRevision &&
        _session.serverBaseUrl() == ctx.serverUrl &&
        _session.userId() == ctx.userId;
}

void DirectMessageController::resetForSessionChange() {
    ++_syncEpoch;
    ++_listGeneration;
    const bool hadThreads = !_threads.empty();
    decltype(_threads){}.swap(_threads);
    _activeThreadId.clear();
    decltype(_timelines){}.swap(_timelines);
    decltype(_lastSyncedReadSeq){}.swap(_lastSyncedReadSeq);
    _lastError.clear();
    if (_loading) {
        _loading = false;
        emit loadingStateChanged(false);
    }
    if (_totalUnreadCount != 0) {
        _totalUnreadCount = 0;
        emit totalUnreadCountChanged(0);
    }
    if (hadThreads) {
        emit threadsChanged();
    }
}

void DirectMessageController::pruneInactiveTimelines() {
    const size_t activeSlot =
        (!_activeThreadId.isEmpty() && _timelines.contains(_activeThreadId)) ? 1 : 0;
    while (static_cast<size_t>(_timelines.size()) > kMaxCachedInactiveTimelines + activeSlot) {
        auto victim = _timelines.end();
        for (auto it = _timelines.begin(); it != _timelines.end(); ++it) {
            if (!_activeThreadId.isEmpty() && it.key() == _activeThreadId) continue;
            if (victim == _timelines.end() || it->lastAccessTick < victim->lastAccessTick) {
                victim = it;
            }
        }
        if (victim == _timelines.end()) break;
        _timelines.erase(victim);
    }
}

void DirectMessageController::sortThreads() {
    std::stable_sort(_threads.begin(), _threads.end(),
                     [](const DmThread &a, const DmThread &b) {
                         if (a.isSystem != b.isSystem) return a.isSystem > b.isSystem;
                         return a.lastMsgAtMs > b.lastMsgAtMs;
                     });
}

void DirectMessageController::recomputeUnreadTotal() {
    int sum = 0;
    for (const auto &t : _threads) {
        if (t.unreadCount > 0) sum += t.unreadCount;
    }
    if (_totalUnreadCount != sum) {
        _totalUnreadCount = sum;
        emit totalUnreadCountChanged(_totalUnreadCount);
    }
}

void DirectMessageController::upsertThreadLocal(DmThread thread) {
    if (thread.threadId.isEmpty()) return;
    auto it = std::find_if(_threads.begin(), _threads.end(),
                           [&](const DmThread &existing) {
                               return existing.threadId == thread.threadId;
                           });
    if (it != _threads.end()) {
        *it = std::move(thread);
    } else {
        _threads.push_back(std::move(thread));
    }
    sortThreads();
    recomputeUnreadTotal();
}

std::optional<DmThread> DirectMessageController::findThread(const QString &threadId) const {
    for (const auto &t : _threads) {
        if (t.threadId == threadId) return t;
    }
    return std::nullopt;
}

std::optional<DmThread> DirectMessageController::findThreadByPeer(const QString &peerUserId) const {
    for (const auto &t : _threads) {
        if (t.peerUserId == peerUserId) return t;
    }
    return std::nullopt;
}

void DirectMessageController::setActiveThread(const QString &threadId, bool autoLoadHistory) {
    if (_activeThreadId == threadId) {
        if (autoLoadHistory && !threadId.isEmpty()) {
            if (auto it = _timelines.find(threadId); it != _timelines.end()) {
                it->lastAccessTick = ++_timelineAccessClock;
                if (!it->initialized) {
                    loadInitialHistory(threadId);
                }
            } else {
                loadInitialHistory(threadId);
            }
        }
        return;
    }
    _activeThreadId = threadId;
    emit activeThreadChanged(_activeThreadId);
    if (_activeThreadId.isEmpty()) return;

    markThreadReadLocal(_activeThreadId);
    if (auto it = _timelines.find(_activeThreadId); it != _timelines.end()) {
        it->lastAccessTick = ++_timelineAccessClock;
        if (autoLoadHistory && !it->initialized) {
            loadInitialHistory(_activeThreadId);
        }
    } else if (autoLoadHistory) {
        loadInitialHistory(_activeThreadId);
    }
    pruneInactiveTimelines();
}

std::vector<DmMessage> DirectMessageController::messagesForThread(const QString &threadId) const {
    return _timelines.value(threadId).messages;
}

const std::vector<DmMessage> &DirectMessageController::activeMessages() const {
    static const std::vector<DmMessage> kEmpty;
    if (_activeThreadId.isEmpty()) return kEmpty;
    const auto it = _timelines.constFind(_activeThreadId);
    return it != _timelines.cend() ? it->messages : kEmpty;
}

bool DirectMessageController::hasMoreHistory(const QString &threadId) const {
    const auto it = _timelines.constFind(threadId);
    return it == _timelines.cend() ? true : it->hasMore;
}

void DirectMessageController::mergeMessagesIntoTimeline(
    ThreadTimeline &timeline,
    const std::vector<DmMessage> &incoming,
    bool trimOldestWhenOverCap) {
    for (const auto &msg : incoming) {
        if (msg.messageId.isEmpty() && msg.seq <= 0) continue;
        auto it = std::find_if(timeline.messages.begin(), timeline.messages.end(),
                               [&](const DmMessage &existing) {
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
              [](const DmMessage &a, const DmMessage &b) {
                  if (a.seq != b.seq) return a.seq < b.seq;
                  return a.createdAtMs < b.createdAtMs;
              });
    if (timeline.messages.size() > kMaxCachedMessagesPerThread) {
        if (trimOldestWhenOverCap) {
            const size_t excess = timeline.messages.size() - kMaxCachedMessagesPerThread;
            timeline.messages.erase(
                timeline.messages.begin(),
                timeline.messages.begin() + static_cast<std::ptrdiff_t>(excess));
            timeline.hasMore = true;
        } else {
            timeline.messages.resize(kMaxCachedMessagesPerThread);
        }
    }
}

bool DirectMessageController::upsertSingleMessage(const DmMessage &msg, bool *outInserted) {
    if (outInserted) *outInserted = false;
    if (msg.threadId.isEmpty()) return false;
    ThreadTimeline &timeline = _timelines[msg.threadId];
    timeline.lastAccessTick = ++_timelineAccessClock;
    auto it = std::find_if(timeline.messages.begin(), timeline.messages.end(),
                           [&](const DmMessage &existing) {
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
            [](const DmMessage &a, const DmMessage &b) {
                if (a.seq != b.seq) return a.seq < b.seq;
                return a.createdAtMs < b.createdAtMs;
            });
        timeline.messages.insert(pos, msg);
        if (timeline.messages.size() > kMaxCachedMessagesPerThread) {
            timeline.messages.erase(timeline.messages.begin());
            timeline.hasMore = true;
        }
    }
    pruneInactiveTimelines();
    return true;
}

void DirectMessageController::syncThreadReadSeqToServer(
    const QString &threadId,
    const QString &peerUserId,
    qint64 readSeq) {
    if (threadId.isEmpty() || peerUserId.isEmpty() || readSeq <= 0 || !_backend.openThread) {
        return;
    }
    const qint64 alreadySynced = _lastSyncedReadSeq.value(threadId, 0);
    if (readSeq <= alreadySynced) {
        return;
    }
    const auto ctx = captureContext();
    if (!ctx) return;

    _lastSyncedReadSeq.insert(threadId, readSeq);
    const QPointer<DirectMessageController> self(this);
    _backend.openThread(
        peerUserId,
        readSeq,
        [self, ctx = *ctx, threadId, readSeq, alreadySynced](
            bool ok,
            const DmThread &thread,
            const HttpError &) {
            if (!self || !self->isContextCurrent(ctx)) return;
            if (!ok) {
                if (self->_lastSyncedReadSeq.value(threadId, 0) == readSeq) {
                    if (alreadySynced > 0) {
                        self->_lastSyncedReadSeq.insert(threadId, alreadySynced);
                    } else {
                        self->_lastSyncedReadSeq.remove(threadId);
                    }
                }
                return;
            }
            if (!thread.threadId.isEmpty()) {
                const qint64 synced = std::max(readSeq, thread.lastReadSeq);
                if (synced > self->_lastSyncedReadSeq.value(thread.threadId, 0)) {
                    self->_lastSyncedReadSeq.insert(thread.threadId, synced);
                }
            }
        });
}

void DirectMessageController::applySentDmMessage(
    const DmMessage &msg,
    const std::optional<DmThread> &serverThread) {
    const bool hasServerThread = serverThread && !serverThread->threadId.isEmpty();
    if (hasServerThread) {
        upsertThreadLocal(*serverThread);
        if (serverThread->lastReadSeq > _lastSyncedReadSeq.value(serverThread->threadId, 0)) {
            _lastSyncedReadSeq.insert(serverThread->threadId, serverThread->lastReadSeq);
        }
    }
    const bool msgChanged = !msg.threadId.isEmpty() && upsertSingleMessage(msg);
    if (!hasServerThread && !msg.threadId.isEmpty()) {
        for (auto &t : _threads) {
            if (t.threadId == msg.threadId && msg.seq >= t.lastSeq) {
                t.lastSeq = msg.seq;
                t.lastReadSeq = std::max(t.lastReadSeq, msg.seq);
                t.lastPreview = !msg.content.isEmpty()
                    ? msg.content
                    : (msg.kind == QStringLiteral("image")
                           ? QStringLiteral("[Image]")
                           : (msg.kind == QStringLiteral("sticker")
                                  ? QStringLiteral("[Sticker]")
                                  : msg.inviteChannelName));
                t.lastMsgAtMs = msg.createdAtMs;
                if (t.lastReadSeq > _lastSyncedReadSeq.value(t.threadId, 0)) {
                    _lastSyncedReadSeq.insert(t.threadId, t.lastReadSeq);
                }
                break;
            }
        }
        sortThreads();
        recomputeUnreadTotal();
    }
    if (msgChanged) {
        emit messagesChanged(msg.threadId);
    }
    if (hasServerThread || msgChanged) {
        emit threadsChanged();
    }
}

bool DirectMessageController::refreshThreads(ResultCallback<std::vector<DmThread>> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.listThreads) return false;
    const quint64 gen = ++_listGeneration;
    if (!_loading) {
        _loading = true;
        emit loadingStateChanged(true);
    }
    const QPointer<DirectMessageController> self(this);
    _backend.listThreads([self, ctx = *ctx, gen, callback](
                             bool ok,
                             const std::vector<DmThread> &threads,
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
        self->_threads = threads;
        for (const auto &t : self->_threads) {
            if (!t.threadId.isEmpty() && t.lastReadSeq > 0) {
                self->_lastSyncedReadSeq.insert(t.threadId, t.lastReadSeq);
            }
        }
        self->sortThreads();
        self->recomputeUnreadTotal();
        emit self->threadsChanged();
        if (callback) callback(true, self->_threads, err);
    });
    return true;
}

bool DirectMessageController::openThreadWithPeer(
    const QString &peerUserId,
    bool selectOnSuccess,
    ResultCallback<DmThread> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.openThread || peerUserId.trimmed().isEmpty()) return false;
    if (const auto existing = findThreadByPeer(peerUserId.trimmed())) {
        if (selectOnSuccess) {
            setActiveThread(existing->threadId);
        }
        if (callback) callback(true, *existing, HttpError{});
        return true;
    }
    const QPointer<DirectMessageController> self(this);
    _backend.openThread(peerUserId.trimmed(), std::nullopt, [self, ctx = *ctx, selectOnSuccess, callback](
                                                                bool ok,
                                                                const DmThread &thread,
                                                                const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx)) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, DmThread{}, err);
            return;
        }
        if (!thread.threadId.isEmpty() &&
            thread.lastReadSeq > self->_lastSyncedReadSeq.value(thread.threadId, 0)) {
            self->_lastSyncedReadSeq.insert(thread.threadId, thread.lastReadSeq);
        }
        self->upsertThreadLocal(thread);
        emit self->threadsChanged();
        if (selectOnSuccess && !thread.threadId.isEmpty()) {
            self->setActiveThread(thread.threadId);
        }
        if (callback) callback(true, thread, err);
    });
    return true;
}

bool DirectMessageController::loadInitialHistory(
    const QString &threadId,
    int limit,
    ResultCallback<DmHistoryResponse> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.getHistory || threadId.isEmpty()) return false;
    DmHistoryRequest req;
    req.threadId = threadId;
    req.beforeSeq = 0;
    req.limit = std::clamp(limit, 1, 100);

    const quint64 syncEpoch = _syncEpoch;
    const QPointer<DirectMessageController> self(this);
    _backend.getHistory(req, [self, ctx = *ctx, syncEpoch, threadId, callback](
                                 bool ok,
                                 const DmHistoryResponse &resp,
                                 const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx) || self->_syncEpoch != syncEpoch) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, DmHistoryResponse{}, err);
            return;
        }
        ThreadTimeline &timeline = self->_timelines[threadId];
        timeline.initialized = true;
        timeline.hasMore = resp.hasMore;
        timeline.lastAccessTick = ++self->_timelineAccessClock;
        self->mergeMessagesIntoTimeline(timeline, resp.messages, /*trimOldestWhenOverCap=*/true);
        self->pruneInactiveTimelines();
        if (threadId == self->_activeThreadId) {
            self->markThreadReadLocal(threadId);
        }
        emit self->messagesChanged(threadId);
        if (callback) callback(true, resp, err);
    });
    return true;
}

bool DirectMessageController::loadOlderHistory(
    const QString &threadId,
    int limit,
    ResultCallback<DmHistoryResponse> callback) {
    const auto ctx = captureContext();
    if (!ctx || !_backend.getHistory || threadId.isEmpty()) return false;
    const auto it = _timelines.constFind(threadId);
    if (it != _timelines.cend() && !it->hasMore) return false;
    qint64 oldestSeq = 0;
    if (it != _timelines.cend() && !it->messages.empty()) {
        oldestSeq = it->messages.front().seq;
    }
    if (oldestSeq <= 1 && it != _timelines.cend() && it->initialized) {
        _timelines[threadId].hasMore = false;
        return false;
    }

    DmHistoryRequest req;
    req.threadId = threadId;
    req.beforeSeq = oldestSeq;
    req.limit = std::clamp(limit, 1, 100);

    const quint64 syncEpoch = _syncEpoch;
    const QPointer<DirectMessageController> self(this);
    _backend.getHistory(req, [self, ctx = *ctx, syncEpoch, threadId, callback](
                                 bool ok,
                                 const DmHistoryResponse &resp,
                                 const HttpError &err) {
        if (!self || !self->isContextCurrent(ctx) || self->_syncEpoch != syncEpoch) return;
        if (!ok) {
            self->_lastError = localizedServerErrorMessage(err);
            emit self->errorOccurred(self->_lastError);
            if (callback) callback(false, DmHistoryResponse{}, err);
            return;
        }
        ThreadTimeline &timeline = self->_timelines[threadId];
        timeline.initialized = true;
        timeline.hasMore = resp.hasMore && !resp.messages.empty();
        timeline.lastAccessTick = ++self->_timelineAccessClock;
        self->mergeMessagesIntoTimeline(timeline, resp.messages, /*trimOldestWhenOverCap=*/false);
        self->pruneInactiveTimelines();
        emit self->messagesChanged(threadId);
        if (callback) callback(true, resp, err);
    });
    return true;
}

bool DirectMessageController::sendTextMessage(
    const QString &threadId,
    const QString &content,
    const QString &replyToId,
    ResultCallback<DmMessage> callback) {
    const auto ctx = captureContext();
    if (!ctx || (!_backend.sendMessageWithThread && !_backend.sendMessage) ||
        threadId.isEmpty() || content.trimmed().isEmpty()) {
        return false;
    }
    SendDmMessageRequest req;
    req.threadId = threadId;
    if (const auto t = findThread(threadId)) req.peerUserId = t->peerUserId;
    req.kind = QStringLiteral("text");
    req.content = content;
    req.replyToId = replyToId;
    req.clientMsgId = QUuid::createUuid().toString(QUuid::Id128);

    const QPointer<DirectMessageController> self(this);
    if (_backend.sendMessageWithThread) {
        _backend.sendMessageWithThread(
            req,
            [self, ctx = *ctx, callback](
                bool ok,
                const SendDmMessageResponse &resp,
                const HttpError &err) {
                if (!self || !self->isContextCurrent(ctx)) return;
                if (!ok) {
                    self->_lastError = localizedServerErrorMessage(err);
                    emit self->errorOccurred(self->_lastError);
                    if (callback) callback(false, DmMessage{}, err);
                    return;
                }
                const std::optional<DmThread> serverThread = !resp.thread.threadId.isEmpty()
                    ? std::optional<DmThread>(resp.thread)
                    : std::nullopt;
                self->applySentDmMessage(resp.message, serverThread);
                if (callback) callback(true, resp.message, err);
            });
    } else {
        _backend.sendMessage(
            req,
            [self, ctx = *ctx, callback](
                bool ok,
                const DmMessage &msg,
                const HttpError &err) {
                if (!self || !self->isContextCurrent(ctx)) return;
                if (!ok) {
                    self->_lastError = localizedServerErrorMessage(err);
                    emit self->errorOccurred(self->_lastError);
                    if (callback) callback(false, DmMessage{}, err);
                    return;
                }
                self->applySentDmMessage(msg, std::nullopt);
                if (callback) callback(true, msg, err);
            });
    }
    return true;
}

bool DirectMessageController::sendImageMessage(
    const QString &threadId,
    const QString &imageUrl,
    int imageWidth,
    int imageHeight,
    const QString &caption,
    const QString &replyToId,
    ResultCallback<DmMessage> callback) {
    const auto ctx = captureContext();
    if (!ctx || (!_backend.sendMessageWithThread && !_backend.sendMessage) ||
        threadId.isEmpty() || imageUrl.trimmed().isEmpty()) {
        return false;
    }
    SendDmMessageRequest req;
    req.threadId = threadId;
    if (const auto t = findThread(threadId)) req.peerUserId = t->peerUserId;
    req.kind = QStringLiteral("image");
    req.content = caption;
    req.imageUrl = imageUrl.trimmed();
    req.imageWidth = imageWidth;
    req.imageHeight = imageHeight;
    req.replyToId = replyToId;
    req.clientMsgId = QUuid::createUuid().toString(QUuid::Id128);

    const QPointer<DirectMessageController> self(this);
    if (_backend.sendMessageWithThread) {
        _backend.sendMessageWithThread(
            req,
            [self, ctx = *ctx, callback](
                bool ok,
                const SendDmMessageResponse &resp,
                const HttpError &err) {
                if (!self || !self->isContextCurrent(ctx)) return;
                if (!ok) {
                    self->_lastError = localizedServerErrorMessage(err);
                    emit self->errorOccurred(self->_lastError);
                    if (callback) callback(false, DmMessage{}, err);
                    return;
                }
                const std::optional<DmThread> serverThread = !resp.thread.threadId.isEmpty()
                    ? std::optional<DmThread>(resp.thread)
                    : std::nullopt;
                self->applySentDmMessage(resp.message, serverThread);
                if (callback) callback(true, resp.message, err);
            });
    } else {
        _backend.sendMessage(
            req,
            [self, ctx = *ctx, callback](
                bool ok,
                const DmMessage &msg,
                const HttpError &err) {
                if (!self || !self->isContextCurrent(ctx)) return;
                if (!ok) {
                    self->_lastError = localizedServerErrorMessage(err);
                    emit self->errorOccurred(self->_lastError);
                    if (callback) callback(false, DmMessage{}, err);
                    return;
                }
                self->applySentDmMessage(msg, std::nullopt);
                if (callback) callback(true, msg, err);
            });
    }
    return true;
}

bool DirectMessageController::sendStickerMessage(
    const QString &threadId,
    const QString &stickerId,
    const QString &replyToId,
    ResultCallback<DmMessage> callback) {
    const auto ctx = captureContext();
    if (!ctx || (!_backend.sendMessageWithThread && !_backend.sendMessage) ||
        threadId.isEmpty() || stickerId.trimmed().isEmpty()) {
        return false;
    }
    SendDmMessageRequest req;
    req.threadId = threadId;
    if (const auto t = findThread(threadId)) req.peerUserId = t->peerUserId;
    req.kind = QStringLiteral("sticker");
    req.content = stickerId.trimmed();
    req.replyToId = replyToId;
    req.clientMsgId = QUuid::createUuid().toString(QUuid::Id128);

    const QPointer<DirectMessageController> self(this);
    if (_backend.sendMessageWithThread) {
        _backend.sendMessageWithThread(
            req,
            [self, ctx = *ctx, callback](
                bool ok,
                const SendDmMessageResponse &resp,
                const HttpError &err) {
                if (!self || !self->isContextCurrent(ctx)) return;
                if (!ok) {
                    self->_lastError = localizedServerErrorMessage(err);
                    emit self->errorOccurred(self->_lastError);
                    if (callback) callback(false, DmMessage{}, err);
                    return;
                }
                const std::optional<DmThread> serverThread = !resp.thread.threadId.isEmpty()
                    ? std::optional<DmThread>(resp.thread)
                    : std::nullopt;
                self->applySentDmMessage(resp.message, serverThread);
                if (callback) callback(true, resp.message, err);
            });
    } else {
        _backend.sendMessage(
            req,
            [self, ctx = *ctx, callback](
                bool ok,
                const DmMessage &msg,
                const HttpError &err) {
                if (!self || !self->isContextCurrent(ctx)) return;
                if (!ok) {
                    self->_lastError = localizedServerErrorMessage(err);
                    emit self->errorOccurred(self->_lastError);
                    if (callback) callback(false, DmMessage{}, err);
                    return;
                }
                self->applySentDmMessage(msg, std::nullopt);
                if (callback) callback(true, msg, err);
            });
    }
    return true;
}

bool DirectMessageController::sendVoiceInvite(
    const QString &threadId,
    const QString &inviteGuildId,
    const QString &inviteChannelId,
    const QString &inviteChannelName,
    const QString &content,
    ResultCallback<DmMessage> callback) {
    const auto ctx = captureContext();
    if (!ctx || (!_backend.sendMessageWithThread && !_backend.sendMessage) ||
        threadId.isEmpty() || inviteGuildId.isEmpty() || inviteChannelId.isEmpty()) {
        return false;
    }
    SendDmMessageRequest req;
    req.threadId = threadId;
    if (const auto t = findThread(threadId)) req.peerUserId = t->peerUserId;
    req.kind = QStringLiteral("voice_invite");
    req.inviteGuildId = inviteGuildId;
    req.inviteChannelId = inviteChannelId;
    req.inviteChannelName = inviteChannelName;
    req.content = content;
    req.clientMsgId = QUuid::createUuid().toString(QUuid::Id128);

    const QPointer<DirectMessageController> self(this);
    if (_backend.sendMessageWithThread) {
        _backend.sendMessageWithThread(
            req,
            [self, ctx = *ctx, callback](
                bool ok,
                const SendDmMessageResponse &resp,
                const HttpError &err) {
                if (!self || !self->isContextCurrent(ctx)) return;
                if (!ok) {
                    self->_lastError = localizedServerErrorMessage(err);
                    emit self->errorOccurred(self->_lastError);
                    if (callback) callback(false, DmMessage{}, err);
                    return;
                }
                const std::optional<DmThread> serverThread = !resp.thread.threadId.isEmpty()
                    ? std::optional<DmThread>(resp.thread)
                    : std::nullopt;
                self->applySentDmMessage(resp.message, serverThread);
                if (callback) callback(true, resp.message, err);
            });
    } else {
        _backend.sendMessage(
            req,
            [self, ctx = *ctx, callback](
                bool ok,
                const DmMessage &msg,
                const HttpError &err) {
                if (!self || !self->isContextCurrent(ctx)) return;
                if (!ok) {
                    self->_lastError = localizedServerErrorMessage(err);
                    emit self->errorOccurred(self->_lastError);
                    if (callback) callback(false, DmMessage{}, err);
                    return;
                }
                self->applySentDmMessage(msg, std::nullopt);
                if (callback) callback(true, msg, err);
            });
    }
    return true;
}

void DirectMessageController::markThreadReadLocal(const QString &threadId) {
    QString peerUserId;
    qint64 targetReadSeq = 0;
    for (auto &t : _threads) {
        if (t.threadId != threadId) continue;
        qint64 maxSeq = t.lastSeq;
        if (const auto tit = _timelines.constFind(threadId);
            tit != _timelines.cend() && !tit->messages.empty()) {
            maxSeq = std::max(maxSeq, tit->messages.back().seq);
        }
        if (t.unreadCount > 0 || t.lastReadSeq < maxSeq) {
            t.lastSeq = std::max(t.lastSeq, maxSeq);
            t.lastReadSeq = std::max(t.lastReadSeq, maxSeq);
            t.unreadCount = 0;
            recomputeUnreadTotal();
            emit threadsChanged();
        }
        peerUserId = t.peerUserId;
        targetReadSeq = t.lastReadSeq;
        break;
    }
    if (!peerUserId.isEmpty() && targetReadSeq > _lastSyncedReadSeq.value(threadId, 0)) {
        syncThreadReadSeqToServer(threadId, peerUserId, targetReadSeq);
    }
}

void DirectMessageController::applyDmMessageCreatedEvent(const QJsonObject &payload) {
    const bool hasThreadPayload = payload.value(QStringLiteral("thread")).isObject();
    if (hasThreadPayload) {
        DmThread incoming = parseDmThread(payload.value(QStringLiteral("thread")).toObject());
        if (!incoming.threadId.isEmpty() &&
            incoming.lastReadSeq > _lastSyncedReadSeq.value(incoming.threadId, 0)) {
            _lastSyncedReadSeq.insert(incoming.threadId, incoming.lastReadSeq);
        }
        upsertThreadLocal(std::move(incoming));
    }
    const DmMessage msg = parseSingleDmMessageResponse(payload);
    if (msg.threadId.isEmpty()) return;

    bool inserted = false;
    const bool changed = upsertSingleMessage(msg, &inserted);
    bool foundThread = false;
    QString syncPeerUserId;
    qint64 syncReadSeq = 0;
    for (auto &t : _threads) {
        if (t.threadId != msg.threadId) continue;
        foundThread = true;
        if (msg.seq >= t.lastSeq) {
            t.lastSeq = msg.seq;
            if (!msg.content.isEmpty()) {
                t.lastPreview = msg.content;
            } else if (t.lastPreview.isEmpty() && !msg.inviteChannelName.isEmpty()) {
                t.lastPreview = msg.inviteChannelName;
            }
            t.lastMsgAtMs = msg.createdAtMs;
        }
        const bool isMine = (!msg.senderUserId.isEmpty() && msg.senderUserId == _session.userId());
        const bool isActive = (msg.threadId == _activeThreadId);
        if (!isMine && !isActive && msg.seq > t.lastReadSeq) {
            if (!hasThreadPayload) {
                ++t.unreadCount;
            } else if (t.unreadCount <= 0) {
                t.unreadCount = static_cast<int>(std::max<qint64>(1, t.lastSeq - t.lastReadSeq));
            }
        } else if (msg.seq > t.lastReadSeq) {
            t.lastReadSeq = msg.seq;
            if (isActive) {
                t.unreadCount = 0;
                if (!isMine) {
                    syncPeerUserId = t.peerUserId;
                    syncReadSeq = t.lastReadSeq;
                }
            }
        } else if (isActive && t.unreadCount > 0) {
            t.unreadCount = 0;
        }
        break;
    }
    if (!foundThread) {
        refreshThreads();
    } else {
        sortThreads();
        recomputeUnreadTotal();
        emit threadsChanged();
        if (!syncPeerUserId.isEmpty() && syncReadSeq > _lastSyncedReadSeq.value(msg.threadId, 0)) {
            syncThreadReadSeqToServer(msg.threadId, syncPeerUserId, syncReadSeq);
        }
    }
    if (changed) {
        if (inserted) emit dmMessageReceived(msg);
        emit messagesChanged(msg.threadId);
    }
}

void DirectMessageController::applyPresenceBatch(const std::vector<UserPresence> &items) {
    bool changed = false;
    for (const auto &pres : items) {
        for (auto &t : _threads) {
            if (t.peerUserId != pres.userId) continue;
            const bool nextOnline = (pres.status != PresenceStatus::Offline);
            if (t.online != nextOnline) {
                t.online = nextOnline;
                changed = true;
            }
        }
    }
    if (changed) {
        emit threadsChanged();
    }
}

void DirectMessageController::handleSyncResetRequired() {
    ++_syncEpoch;
    for (auto it = _timelines.begin(); it != _timelines.end(); ++it) {
        decltype(it->messages){}.swap(it->messages);
        it->initialized = false;
        it->hasMore = true;
    }
    if (!_activeThreadId.isEmpty()) {
        emit messagesChanged(_activeThreadId);
    }
    refreshThreads();
    if (!_activeThreadId.isEmpty()) {
        loadInitialHistory(_activeThreadId);
    }
}

} // namespace OpenMeeting
