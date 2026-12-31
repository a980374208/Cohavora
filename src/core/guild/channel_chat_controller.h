// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/guild_types.h"
#include "src/net/http_types.h"

#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include <functional>
#include <optional>
#include <vector>

namespace OpenMeeting {

class GuildCatalogController;
class SessionManager;
class UserEventStreamClient;
struct EventStreamHello;

class ChannelChatController final : public QObject {
    Q_OBJECT
public:
    static constexpr size_t kMaxCachedMessagesPerChannel = 400;
    static constexpr size_t kMaxCachedInactiveTimelines = 32;

    struct Backend {
        std::function<void(const ChannelMessageHistoryRequest &, ResultCallback<ChannelMessageHistoryResponse>)> getHistory;
        std::function<void(const ChannelMessageSearchRequest &, ResultCallback<ChannelMessageSearchResponse>)> searchMessages;
        std::function<void(const SendChannelMessageRequest &, ResultCallback<ChannelMessage>)> sendMessage;
        std::function<void(const ReactChannelMessageRequest &, ResultCallback<ChannelMessage>)> reactMessage;
        std::function<void(const PinChannelMessageRequest &, ResultCallback<ChannelMessage>)> pinMessage;
        std::function<void(const DeleteChannelMessageRequest &, ResultCallback<bool>)> deleteMessage;
    };

    ChannelChatController(SessionManager &session,
                          UserEventStreamClient &eventStream,
                          GuildCatalogController *guildCatalog = nullptr,
                          QObject *parent = nullptr);
    ChannelChatController(SessionManager &session,
                          UserEventStreamClient &eventStream,
                          GuildCatalogController *guildCatalog,
                          Backend backend,
                          QObject *parent = nullptr);
    ~ChannelChatController() override = default;

    const QString &activeGuildId() const { return _activeGuildId; }
    const QString &activeChannelId() const { return _activeChannelId; }
    void setActiveChannel(const QString &guildId,
                          const QString &channelId,
                          bool autoLoadHistory = true);
    void setChannelAccessPassword(const QString &guildId,
                                  const QString &channelId,
                                  const QString &password);
    bool hasChannelAccessPassword(const QString &guildId,
                                  const QString &channelId) const;
    void clearChannelAccessPassword(const QString &guildId,
                                    const QString &channelId);

    std::vector<ChannelMessage> messagesForChannel(const QString &guildId,
                                                   const QString &channelId) const;
    const std::vector<ChannelMessage> &activeMessages() const;
    std::vector<ChannelMessage> pinnedMessagesForChannel(const QString &guildId,
                                                         const QString &channelId) const;
    const std::vector<ChannelMessage> &searchResults() const { return _searchResults; }
    qint64 searchTotal() const { return _searchTotal; }
    bool hasMoreHistory(const QString &guildId, const QString &channelId) const;
    bool isLoadingHistory() const { return _loadingHistory; }
    bool isSearching() const { return _searching; }
    const QString &lastError() const { return _lastError; }

    // Actions
    bool loadInitialHistory(const QString &guildId,
                            const QString &channelId,
                            int limit = 50,
                            ResultCallback<ChannelMessageHistoryResponse> callback = {});
    bool loadOlderHistory(const QString &guildId,
                          const QString &channelId,
                          int limit = 50,
                          ResultCallback<ChannelMessageHistoryResponse> callback = {});
    bool loadPinnedMessages(const QString &guildId,
                            const QString &channelId,
                            ResultCallback<ChannelMessageHistoryResponse> callback = {});
    bool searchMessages(const ChannelMessageSearchRequest &request,
                        ResultCallback<ChannelMessageSearchResponse> callback = {});
    void clearSearchResults();

    bool sendTextMessage(const QString &guildId,
                         const QString &channelId,
                         const QString &content,
                         const QString &replyToId = {},
                         const QStringList &mentions = {},
                         ResultCallback<ChannelMessage> callback = {});
    bool sendImageMessage(const QString &guildId,
                          const QString &channelId,
                          const QString &imageUrl,
                          int imageWidth,
                          int imageHeight,
                          const QString &caption = {},
                          const QString &replyToId = {},
                          ResultCallback<ChannelMessage> callback = {});
    bool sendStickerMessage(const QString &guildId,
                            const QString &channelId,
                            const QString &stickerId,
                            const QString &replyToId = {},
                            ResultCallback<ChannelMessage> callback = {});
    bool sendVoiceInviteMessage(const QString &guildId,
                                const QString &channelId,
                                const QString &inviteChannelId,
                                const QString &inviteChannelName,
                                const QString &content = {},
                                ResultCallback<ChannelMessage> callback = {});
    bool toggleReaction(const QString &guildId,
                        const QString &channelId,
                        const QString &messageId,
                        const QString &emoji,
                        std::optional<bool> add = std::nullopt,
                        ResultCallback<ChannelMessage> callback = {});
    bool setMessagePinned(const QString &guildId,
                          const QString &channelId,
                          const QString &messageId,
                          bool pinned,
                          ResultCallback<ChannelMessage> callback = {});
    bool deleteMessage(const QString &guildId,
                       const QString &channelId,
                       const QString &messageId,
                       ResultCallback<bool> callback = {});
    void acknowledgeActiveChannelRead();

    // Real-time WS event ingestion
    void applyChannelMessageCreatedEvent(const QJsonObject &payload);
    void applyChannelMessageUpdatedEvent(const QJsonObject &payload);
    void applyChannelMessageDeletedEvent(const QJsonObject &payload);
    void handleHelloReceived(const EventStreamHello &hello);
    void handleSyncResetRequired();

signals:
    void activeChannelChanged(const QString &guildId, const QString &channelId);
    void messagesChanged(const QString &guildId, const QString &channelId);
    void messageAppended(const QString &guildId,
                         const QString &channelId,
                         const OpenMeeting::ChannelMessage &message);
    void messageUpdated(const QString &guildId,
                        const QString &channelId,
                        const OpenMeeting::ChannelMessage &message);
    void messageDeleted(const QString &guildId,
                        const QString &channelId,
                        const QString &messageId);
    void pinnedMessagesChanged(const QString &guildId, const QString &channelId);
    void searchResultsChanged();
    void historyLoadingChanged(bool loading);
    void searchingChanged(bool searching);
    void errorOccurred(const QString &message);

private:
    struct ChannelTimeline {
        std::vector<ChannelMessage> messages;
        std::vector<ChannelMessage> pinned;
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
    static QString channelScopeKey(const QString &guildId, const QString &channelId);
    std::optional<RequestContext> captureContext() const;
    bool isContextCurrent(const RequestContext &ctx) const;
    void resetForSessionChange();
    void pruneInactiveTimelines();
    void mergeMessagesIntoTimeline(ChannelTimeline &timeline,
                                   const std::vector<ChannelMessage> &incoming,
                                   bool trimOldestWhenOverCap);
    bool upsertSingleMessage(const ChannelMessage &msg, bool *outInserted = nullptr);

    SessionManager &_session;
    UserEventStreamClient &_eventStream;
    GuildCatalogController *_guildCatalog = nullptr;
    Backend _backend;

    QString _activeGuildId;
    QString _activeChannelId;
    QHash<QString, ChannelTimeline> _timelines;
    QHash<QString, QString> _channelPasswords;
    std::vector<ChannelMessage> _searchResults;
    qint64 _searchTotal = 0;
    bool _loadingHistory = false;
    bool _searching = false;
    QString _lastError;
    quint64 _historyGeneration = 0;
    quint64 _searchGeneration = 0;
    quint64 _syncEpoch = 0;
    quint64 _timelineAccessClock = 0;
};

} // namespace OpenMeeting
