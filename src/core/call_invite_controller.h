// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/call_invite_policy.h"
#include "src/media/ringtone_player.h"
#include "src/net/call_types.h"
#include "src/net/http_types.h"

#include <QtCore/QObject>
#include <QtCore/QTimer>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace livekit { class Room; class MeetingSecretHandle; }

namespace OpenMeeting {

struct MediaPreferences;
class SessionManager;
class UserEventStreamClient;

enum class CallControllerState {
    Idle = 0,
    OutgoingStarting = 1,
    OutgoingRinging = 2,
    Cancelling = 3,
    IncomingRinging = 4,
    Accepting = 5,
    HandingOffToMeeting = 6,
};

enum class CallEndReason {
    Dismissed,
    Busy,
    Rejected,
    Cancelled,
    Timeout,
};

struct CallJoinHandoff {
    CallSession session;
    LiveKitAuthInfo liveKit;
    std::unique_ptr<QObject> entryReservation;
    std::shared_ptr<livekit::MeetingSecretHandle> confirmedKey;
    bool audioOnly = false;
};

MediaPreferences resolveCallJoinMediaPreferences(const MediaPreferences &userDefaults,
                                                 const CallJoinHandoff &handoff);

// Coordinates 1v1 direct calls and in-meeting invitations with MeetingEntryGuard
// and active meeting state, ensuring zero orphan rooms or double-entry races.
class CallInviteController final : public QObject {
    Q_OBJECT
public:
    static constexpr int kDefaultRingTimeoutMs = 45000;

    struct Backend {
        std::function<void(const StartCallRequest &, ResultCallback<CallSession>)> startCall;
        std::function<void(const QString &, ResultCallback<AcceptCallResponse>)> acceptCall;
        std::function<void(const QString &, const QString &, ResultCallback<QString>)> rejectCall;
        std::function<void(const QString &, const QString &, ResultCallback<QString>)> cancelCall;
        // Entry guard & meeting state arbitration hooks injected by MeetingMainWindow.
        std::function<std::unique_ptr<QObject>()> tryAcquireMeetingEntry;
        std::function<bool()> isLocalInMeeting;
        std::function<QString()> activeMeetingId;
        std::function<bool()> isActiveMeetingE2ee;
        std::function<void(CallJoinHandoff &&)> joinCallMeeting;
    };

    CallInviteController(SessionManager &session,
                         UserEventStreamClient &eventStream,
                         QObject *parent = nullptr);
    CallInviteController(SessionManager &session,
                         UserEventStreamClient &eventStream,
                         Backend backend,
                         bool enableAudioRingtone = true,
                         QObject *parent = nullptr);
    ~CallInviteController() override;

    void setEntryArbitrationHooks(
        std::function<std::unique_ptr<QObject>()> tryAcquireMeetingEntry,
        std::function<bool()> isLocalInMeeting,
        std::function<QString()> activeMeetingId,
        std::function<bool()> isActiveMeetingE2ee,
        std::function<void(CallJoinHandoff &&)> joinCallMeeting);
    void setInviteRoomProvider(std::function<std::shared_ptr<livekit::Room>()> source) {
        _inviteRoomProvider = std::move(source);
    }

    CallControllerState state() const { return _state; }
    std::optional<CallSession> activeCall() const { return _activeCall; }
    int remainingSeconds() const;

    // Actions
    bool startDirectCall(const QString &calleeUserId, CallMediaType mediaType);
    bool inviteToActiveMeeting(const QString &calleeUserId, ResultCallback<CallSession> callback = {});
    bool acceptIncomingCall();
    bool rejectIncomingCall(const QString &reason = QStringLiteral("rejected"));
    bool cancelOutgoingCall();

signals:
    void stateChanged(OpenMeeting::CallControllerState state, const std::optional<OpenMeeting::CallSession> &session);
    void incomingCallRinging(const OpenMeeting::CallSession &session);
    void outgoingCallRinging(const OpenMeeting::CallSession &session);
    void callEnded(const QString &callId, OpenMeeting::CallEndReason reason);
    void silentMissedCallWhileInMeeting(const OpenMeeting::CallSession &session);
    void countdownTick(int remainingSeconds);
    void errorMessage(const QString &message);

private:
    struct InviteHandshake;
    void pollInviteKey(const std::shared_ptr<InviteHandshake>& handshake);
    void notifyInviterHandshakeAborted(const std::shared_ptr<InviteHandshake>& handshake);
    void submitInviteKeyConfirmWithRetry(const std::shared_ptr<InviteHandshake>& handshake,
                                         QJsonObject payload,
                                         int attempt);
    struct UnconfirmedTerminal {};
    using TerminalEvent = std::variant<std::monostate, CallEndReason, CallAcceptedEvent, UnconfirmedTerminal>;
    struct EarlyTerminals {
        struct Record {
            QString id;
            qint64 createdAtMs;
            TerminalEvent event;
        };
        struct Summary {
            QString id;
            qint64 createdAtMs;
            std::optional<CallEndReason> reason;
        };
        std::vector<Record> recent;
        std::vector<Summary> evicted;
        qint64 discardedThroughMs = 0;
        bool discardedWithoutTime = false;
    };

    static Backend defaultBackend(SessionManager &session);
    void handleIncomingCallEvent(const CallSession &session);
    void handleCallAcceptedEvent(const CallAcceptedEvent &event);
    void handleCallRejectedEvent(const CallSession &session);
    void handleCallCancelledEvent(const CallSession &session);
    void handleCallTimeoutEvent(const CallSession &session);
    void handleCallHandledElsewhereEvent(const QString &callId,
                                         const QString &action,
                                         const QString &handledSessionId);
    void finishOutgoingCancellation(const QString &callId, quint64 authGen, quint64 callGen);
    void rememberEarlyTerminalEvent(const CallSession &session, TerminalEvent event);
    TerminalEvent takeEarlyTerminalEvent(const CallSession &session);
    void handleCallEndedEvent(const CallSession &session, CallEndReason reason);
    void handleCountdownTimer();
    void resetForAuthChange();
    void transitionToIdle(const QString &endedCallId, CallEndReason reason = CallEndReason::Dismissed);
    void startCountdown(int timeoutMs);
    void stopCountdown();

    SessionManager &_session;
    UserEventStreamClient &_eventStream;
    Backend _backend;
    RingtonePlayer _ringtone;
    bool _enableAudioRingtone = true;

    CallControllerState _state = CallControllerState::Idle;
    std::optional<CallSession> _activeCall;
    EarlyTerminals _earlyTerminalEvents;
    std::unique_ptr<QObject> _entryReservation;
    cohavora::call::CallInviteCoordinator _coordinator;
    quint64 _callGeneration = 0;
    std::optional<std::chrono::steady_clock::time_point> _countdownDeadline;
    QTimer _countdownTimer;
    std::function<std::shared_ptr<livekit::Room>()> _inviteRoomProvider;
};

} // namespace OpenMeeting

Q_DECLARE_METATYPE(OpenMeeting::CallControllerState)
Q_DECLARE_METATYPE(OpenMeeting::CallEndReason)
