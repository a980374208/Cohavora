// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/contact_types.h"
#include "src/net/guild_types.h"
#include "src/net/http_types.h"

#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QString>

#include <functional>
#include <optional>
#include <vector>

namespace OpenMeeting {

class SessionManager;
class UserEventStreamClient;

class DirectMessageController final : public QObject {
    Q_OBJECT
public:
    static constexpr size_t kMaxCachedMessagesPerThread = 400;
    static constexpr size_t kMaxCachedInactiveTimelines = 32;

    struct Backend {
        std::function<void(ResultCallback<std::vector<DmThread>>)> listThreads;
        std::function<void(const QString &, std::optional<qint64>, ResultCallback<DmThread>)> openThread;
        std::function<void(const DmHistoryRequest &, ResultCallback<DmHistoryResponse>)> getHistory;
        std::function<void(const SendDmMessageRequest &, ResultCallback<DmMessage>)> sendMessage;
        std::function<void(const SendDmMessageRequest &, ResultCallback<SendDmMessageResponse>)> sendMessageWithThread;
    };

    DirectMessageController(SessionManager &session,
                            UserEventStreamClient &eventStream,
                            QObject *parent = nullptr);
    DirectMessageController(SessionManager &session,
                            UserEventStreamClient &eventStream,
                            Backend backend,
                            QObject *parent = nullptr);
    ~DirectMessageController() override = default;

    const std::vector<DmThread> &threads() const { return _threads; }
    std::optional<DmThread> findThread(const QString &threadId) const;
    std::optional<DmThread> findThreadByPeer(const QString &peerUserId) const;

    const QString &activeThreadId() const { return _activeThreadId; }
    void setActiveThread(const QString &threadId, bool autoLoadHistory = true);

    std::vector<DmMessage> messagesForThread(const QString &threadId) const;
    const std::vector<DmMessage> &activeMessages() const;
    bool hasMoreHistory(const QString &threadId) const;
    int totalUnreadCount() const { return _totalUnreadCount; }
    bool isLoading() const { return _loading; }
    const QString &lastError() const { return _lastError; }

    // Actions
    bool refreshThreads(ResultCallback<std::vector<DmThread>> callback = {});
    bool openThreadWithPeer(const QString &peerUserId,
                            bool selectOnSuccess = true,
                            ResultCallback<DmThread> callback = {});
    bool loadInitialHistory(const QString &threadId,
                            int limit = 50,
                            ResultCallback<DmHistoryResponse> callback = {});
    bool loadOlderHistory(const QString &threadId,
                          int limit = 50,
                          ResultCallback<DmHistoryResponse> callback = {});
    bool sendTextMessage(const QString &threadId,
                         const QString &content,
                         const QString &replyToId = {},
                         ResultCallback<DmMessage> callback = {});
    bool sendImageMessage(const QString &threadId,
                          const QString &imageUrl,
                          int imageWidth,
                          int imageHeight,
                          const QString &caption = {},
                          const QString &replyToId = {},
                          ResultCallback<DmMessage> callback = {});
    bool sendStickerMessage(const QString &threadId,
                            const QString &stickerId,
                            const QString &replyToId = {},
                            ResultCallback<DmMessage> callback = {});
    bool sendVoiceInvite(const QString &threadId,
                         const QString &inviteGuildId,
                         const QString &inviteChannelId,
                         const QString &inviteChannelName,
                         const QString &content = {},
                         ResultCallback<DmMessage> callback = {});
    void markThreadReadLocal(const QString &threadId);

    // Real-time WS event ingestion
    void applyDmMessageCreatedEvent(const QJsonObject &payload);
    void applyPresenceBatch(const std::vector<UserPresence> &items);
    void handleSyncResetRequired();

signals:
    void threadsChanged();
    void activeThreadChanged(const QString &threadId);
    void messagesChanged(const QString &threadId);
    void dmMessageReceived(const OpenMeeting::DmMessage &message);
    void totalUnreadCountChanged(int totalUnread);
    void loadingStateChanged(bool loading);
    void errorOccurred(const QString &message);

private:
    struct ThreadTimeline {
        std::vector<DmMessage> messages;
        bool initialized = false;
        bool hasMore = true;
        quint64 lastAccessTick = 0;
    };

    struct RequestContext {
        quint64 authGeneration = 0;
        quint64 httpRevision = 0;
        QString serverUrl;
        QString userId;
    };

    static Backend defaultBackend(SessionManager &session);
    std::optional<RequestContext> captureContext() const;
    bool isContextCurrent(const RequestContext &ctx) const;
    void resetForSessionChange();
    void pruneInactiveTimelines();
    void sortThreads();
    void recomputeUnreadTotal();
    void upsertThreadLocal(DmThread thread);
    void syncThreadReadSeqToServer(const QString &threadId,
                                   const QString &peerUserId,
                                   qint64 readSeq);
    void applySentDmMessage(const DmMessage &msg,
                            const std::optional<DmThread> &serverThread);
    void mergeMessagesIntoTimeline(ThreadTimeline &timeline,
                                   const std::vector<DmMessage> &incoming,
                                   bool trimOldestWhenOverCap);
    bool upsertSingleMessage(const DmMessage &msg, bool *outInserted = nullptr);

    SessionManager &_session;
    UserEventStreamClient &_eventStream;
    Backend _backend;

    std::vector<DmThread> _threads;
    QString _activeThreadId;
    QHash<QString, ThreadTimeline> _timelines;
    QHash<QString, qint64> _lastSyncedReadSeq;
    int _totalUnreadCount = 0;
    bool _loading = false;
    QString _lastError;
    quint64 _listGeneration = 0;
    quint64 _syncEpoch = 0;
    quint64 _timelineAccessClock = 0;
};

} // namespace OpenMeeting
