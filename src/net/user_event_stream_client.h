// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/call_types.h"
#include "src/net/contact_types.h"
#include "src/net/http_types.h"

#include <QtCore/QJsonObject>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include <memory>
#include <optional>
#include <vector>

namespace OpenMeeting {

class SessionManager;

enum class EventStreamState {
    Disconnected = 0,
    Connecting = 1,
    Connected = 2,
    Reconnecting = 3,
};

struct EventStreamHello {
    qint64 serverTimeMs = 0;
    qint64 latestSeq = 0;
    bool syncResetRequired = false;
    std::vector<QJsonObject> missedEvents;
    std::optional<CallSession> activeIncomingCall;
    std::optional<UserPresence> selfPresence;
    QList<ActiveSessionInfo> activeSessions;
};

struct ParsedEventFrame {
    QString type;
    qint64 seq = 0;
    qint64 timestampMs = 0;
    QJsonObject payload;
    bool sessionContractValid = true;
    std::vector<bool> missedSessionContractValid;
};

// Pure parser exposed for deterministic unit tests.
std::optional<ParsedEventFrame> parseEventStreamFrame(const QString &jsonText);
EventStreamHello parseEventStreamHelloPayload(const QJsonObject &payload);
QString buildUserEventsWebSocketUrl(const QString &httpBaseUrl, qint64 sinceSeq);

enum class EventStreamAuthFailureKind {
    None = 0,
    DuplicatedLogin = 1,
    TokenInvalid = 2,
};
EventStreamAuthFailureKind classifyEventStreamAuthFailure(
    unsigned int httpStatus, const std::string &handshakeDetail);

// Owns a dedicated single-thread ASIO io_context + strand wrapping livekit::WebSocketClient.
// Strictly bound to SessionManager authentication generations; never shares MeetingCoordinator's io_context.
class UserEventStreamClient final : public QObject {
    Q_OBJECT
public:
    explicit UserEventStreamClient(SessionManager &session, QObject *parent = nullptr);
    ~UserEventStreamClient() override;

    EventStreamState state() const { return _state; }
    qint64 lastSeq() const { return _lastSeq; }
    void setInitialSinceSeq(qint64 seq, bool forceReset = false);
    void setManualPresenceStatus(PresenceStatus status); // Online or Away

    void start();
    void stop();

    void sendPresenceWatch(const std::optional<QStringList> &fixedUserIds,
                           const std::optional<QStringList> &viewportUserIds);
    void sendGuildWatch(const QStringList &guildIds);

    // Exposed for deterministic testing without live sockets.
    void ingestRawTextFrameForTesting(const QString &text, quint64 expectedAuthGeneration);

signals:
    void stateChanged(OpenMeeting::EventStreamState state);
    void helloReceived(const OpenMeeting::EventStreamHello &hello);
    void syncSeqAdvanced(qint64 seq);
    void syncResetRequired();
    void sessionKicked(const QString &reason);
    void sessionAuthRejected(const QString &reason);
    void sessionDevicesChanged(const QList<OpenMeeting::ActiveSessionInfo> &sessions);
    void callHandledElsewhere(const QString &callId,
                              const QString &action,
                              const QString &handledSessionId);
    void contactRelationUpdated(const QJsonObject &payload);
    void contactRequestReceived(const QJsonObject &payload);
    void contactRequestHandled(const QJsonObject &payload);
    void orgTreeUpdated(qint64 treeVersion);
    void meetingInvited(const QJsonObject &payload);
    void presenceBatchReceived(const std::vector<OpenMeeting::UserPresence> &items);
    void callIncoming(const OpenMeeting::CallSession &session);
    void callAccepted(const OpenMeeting::CallAcceptedEvent &event);
    void callRejected(const OpenMeeting::CallSession &session);
    void callCancelled(const OpenMeeting::CallSession &session);
    void callTimeout(const OpenMeeting::CallSession &session);

    // Guild / Channel / DM real-time events (Oopz Channel Mode)
    void guildJoined(const QJsonObject &payload);
    void guildLeft(const QJsonObject &payload);
    void guildStructureUpdated(const QJsonObject &payload);
    void guildMemberRoleUpdated(const QJsonObject &payload);
    void guildVoiceStateUpdated(const QJsonObject &payload);
    void channelMessageCreated(const QJsonObject &payload);
    void channelMessageUpdated(const QJsonObject &payload);
    void channelMessageDeleted(const QJsonObject &payload);
    void dmMessageCreated(const QJsonObject &payload);

private:
    friend class UserEventStreamInspectionAccess;
    struct TransportImpl;

    void handleSessionReset();
    void handleSessionLoggedIn();
    void handleRecoverableWsAuthExpired(quint64 authGen,
                                        uint64_t serial,
                                        std::weak_ptr<TransportImpl> transport,
                                        const QString &usedToken);
    void setState(EventStreamState next);
    void dispatchFrameOnUiThread(const QString &text, quint64 authGen);
    void dispatchSingleEvent(const ParsedEventFrame &frame, quint64 authGen);
    void deliverEvent(const ParsedEventFrame &frame);
    void sendJsonFrame(const QJsonObject &frame);
    void sendCachedGuildWatchIfConnected();

    SessionManager &_session;
    std::shared_ptr<TransportImpl> _transport;
    EventStreamState _state = EventStreamState::Disconnected;
    qint64 _lastSeq = 0;
    PresenceStatus _manualStatus = PresenceStatus::Online;
    QStringList _cachedFixedWatch;
    QStringList _cachedViewportWatch;
    QStringList _cachedGuildWatch;
    bool _hasFixedWatch = false;
    bool _hasViewportWatch = false;
    bool _hasGuildWatch = false;
    bool _started = false;
    quint64 _startedAuthGen = 0;
};

} // namespace OpenMeeting

Q_DECLARE_METATYPE(OpenMeeting::EventStreamState)
Q_DECLARE_METATYPE(OpenMeeting::EventStreamHello)
Q_DECLARE_METATYPE(std::vector<OpenMeeting::UserPresence>)
