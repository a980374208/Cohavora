// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/call_invite_controller.h"

#include "src/net/openmeeting_http_client.h"
#include "src/net/server_error_messages.h"
#include "src/net/session_manager.h"
#include "src/net/user_event_stream_client.h"
#include "src/telemetry/log_redaction.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QPointer>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <utility>

namespace OpenMeeting {

namespace {

cohavora::call::CallSessionMeta toCoreSession(const CallSession &s) {
    cohavora::call::CallSessionMeta out;
    out.call_id = s.callId.toStdString();
    out.meeting_id = s.meetingId.toStdString();
    out.meeting_title = s.meetingTitle.toStdString();
    out.mode = (s.mode == CallMode::MeetingInvite) ? "meeting_invite" : "direct";
    out.media_type = (s.mediaType == CallMediaType::Audio) ? "audio" : "video";
    out.caller_user_id = s.callerUserId.toStdString();
    out.caller_nickname = s.callerNickname.toStdString();
    out.callee_user_id = s.calleeUserId.toStdString();
    out.callee_nickname = s.calleeNickname.toStdString();
    out.e2ee_required = s.e2eeRequired;
    out.encryption_policy_known = s.encryptionPolicyKnown;
    out.expires_at_ms = s.expiresAtMs;
    if (s.state == CallSessionState::Ringing) out.state = "ringing";
    else if (s.state == CallSessionState::Accepted) out.state = "accepted";
    else if (s.state == CallSessionState::Rejected) out.state = "rejected";
    else if (s.state == CallSessionState::Cancelled) out.state = "cancelled";
    else if (s.state == CallSessionState::Timeout) out.state = "timeout";
    else if (s.state == CallSessionState::Busy) out.state = "busy";
    return out;
}

CallControllerState toQtCallState(cohavora::call::CallPhase phase) noexcept {
    switch (phase) {
    case cohavora::call::CallPhase::OutgoingStarting: return CallControllerState::OutgoingStarting;
    case cohavora::call::CallPhase::OutgoingRinging: return CallControllerState::OutgoingRinging;
    case cohavora::call::CallPhase::Cancelling: return CallControllerState::Cancelling;
    case cohavora::call::CallPhase::IncomingRinging: return CallControllerState::IncomingRinging;
    case cohavora::call::CallPhase::Accepting: return CallControllerState::Accepting;
    case cohavora::call::CallPhase::HandingOffToMeeting: return CallControllerState::HandingOffToMeeting;
    case cohavora::call::CallPhase::Idle:
    default: return CallControllerState::Idle;
    }
}

} // namespace

CallInviteController::Backend CallInviteController::defaultBackend(SessionManager &session) {
    Backend b;
    b.startCall = [&session](const StartCallRequest &req, ResultCallback<CallSession> cb) {
        session.httpClient().startCall(req, std::move(cb));
    };
    b.acceptCall = [&session](const QString &callId, ResultCallback<AcceptCallResponse> cb) {
        session.httpClient().acceptCall(callId, std::move(cb));
    };
    b.rejectCall = [&session](const QString &callId, const QString &reason, ResultCallback<QString> cb) {
        session.httpClient().rejectCall(callId, reason, std::move(cb));
    };
    b.cancelCall = [&session](const QString &callId, const QString &reason, ResultCallback<QString> cb) {
        session.httpClient().cancelCall(callId, reason, std::move(cb));
    };
    return b;
}

CallInviteController::CallInviteController(
        SessionManager &session, UserEventStreamClient &eventStream, QObject *parent)
    : CallInviteController(session, eventStream, defaultBackend(session), true, parent) {
}

CallInviteController::CallInviteController(
        SessionManager &session, UserEventStreamClient &eventStream,
        Backend backend, bool enableAudioRingtone, QObject *parent)
    : QObject(parent)
    , _session(session)
    , _eventStream(eventStream)
    , _backend(std::move(backend))
    , _enableAudioRingtone(enableAudioRingtone) {
    qRegisterMetaType<CallControllerState>();
    qRegisterMetaType<CallEndReason>();
    _countdownTimer.setInterval(1000);
    connect(&_countdownTimer, &QTimer::timeout, this, &CallInviteController::handleCountdownTimer);

    connect(&_eventStream, &UserEventStreamClient::callIncoming, this, &CallInviteController::handleIncomingCallEvent);
    connect(&_eventStream, &UserEventStreamClient::callAccepted, this, &CallInviteController::handleCallAcceptedEvent);
    connect(&_eventStream, &UserEventStreamClient::callRejected, this, &CallInviteController::handleCallRejectedEvent);
    connect(&_eventStream, &UserEventStreamClient::callCancelled, this, &CallInviteController::handleCallCancelledEvent);
    connect(&_eventStream, &UserEventStreamClient::callTimeout, this, &CallInviteController::handleCallTimeoutEvent);

    connect(&_session, &SessionManager::authenticationReset, this, [this](quint64) { resetForAuthChange(); });
    connect(&_session, &SessionManager::loggedIn, this, [this](const UserInfo &) {
        if (_coordinator.authGeneration() != _session.authGeneration()) {
            resetForAuthChange();
        }
    });
    connect(&_session, &SessionManager::loggedOut, this, [this]() { resetForAuthChange(); });
    connect(&_session, &SessionManager::sessionInvalidated, this, [this](SessionInvalidationReason) { resetForAuthChange(); });
    _coordinator.SetAuthGeneration(_session.authGeneration());
}

CallInviteController::~CallInviteController() {
    _ringtone.stop();
    stopCountdown();
}

void CallInviteController::setEntryArbitrationHooks(
        std::function<std::unique_ptr<QObject>()> tryAcquireMeetingEntry,
        std::function<bool()> isLocalInMeeting,
        std::function<QString()> activeMeetingId,
        std::function<bool()> isActiveMeetingE2ee,
        std::function<void(CallJoinHandoff &&)> joinCallMeeting) {
    _backend.tryAcquireMeetingEntry = std::move(tryAcquireMeetingEntry);
    _backend.isLocalInMeeting = std::move(isLocalInMeeting);
    _backend.activeMeetingId = std::move(activeMeetingId);
    _backend.isActiveMeetingE2ee = std::move(isActiveMeetingE2ee);
    _backend.joinCallMeeting = std::move(joinCallMeeting);
}

int CallInviteController::remainingSeconds() const {
    if (_countdownDeadlineMs <= 0) return 0;
    const qint64 diff = _countdownDeadlineMs - QDateTime::currentMSecsSinceEpoch();
    return diff > 0 ? static_cast<int>((diff + 999) / 1000) : 0;
}

bool CallInviteController::startDirectCall(const QString &calleeUserId, CallMediaType mediaType) {
    const QString calleeId = calleeUserId.trimmed();
    if (!_session.isLoggedIn() || calleeId.isEmpty() || calleeId == _session.userId()) {
        return false;
    }
    if (_backend.isLocalInMeeting && _backend.isLocalInMeeting()) {
        // Redirect to in-meeting invitation if already in an active meeting.
        return inviteToActiveMeeting(calleeId);
    }
    if (_state != CallControllerState::Idle) {
        emit errorMessage(QCoreApplication::translate("MeetingUI", "Another call or meeting entry is already in progress."));
        return false;
    }
    const bool requireE2ee = _session.meetingSecurityPreferences().allMeetingsE2ee;
    if (requireE2ee && !_session.hasMeetingEncryptionKey()) {
        emit errorMessage(QCoreApplication::translate("MeetingUI",
            "Set an encryption key in Settings > Security before joining."));
        return false;
    }
    if (_backend.tryAcquireMeetingEntry) {
        auto reservation = _backend.tryAcquireMeetingEntry();
        if (!reservation) {
            emit errorMessage(QCoreApplication::translate("MeetingUI", "A meeting entry is already in progress."));
            return false;
        }
        _entryReservation = std::move(reservation);
    }

    if (_coordinator.authGeneration() != _session.authGeneration()) {
        _coordinator.SetAuthGeneration(_session.authGeneration());
    }
    const quint64 authGen = _session.authGeneration();
    const auto beginRes = _coordinator.BeginOutgoing(
        authGen,
        _session.userId().toStdString(),
        calleeId.toStdString(),
        /*local_in_meeting=*/false);
    if (!beginRes.accepted) {
        _entryReservation.reset();
        return false;
    }
    const quint64 callGen = beginRes.call_generation;
    _callGeneration = callGen;
    _state = toQtCallState(beginRes.phase);
    CallSession placeholder;
    placeholder.mode = CallMode::Direct;
    placeholder.mediaType = mediaType;
    placeholder.callerUserId = _session.userId();
    placeholder.calleeUserId = calleeId;
    placeholder.e2eeRequired = requireE2ee;
    placeholder.encryptionPolicyKnown = true;
    _activeCall = placeholder;
    const QPointer<CallInviteController> self(this);
    emit stateChanged(_state, _activeCall);
    if (!self || self->_callGeneration != callGen || self->_session.authGeneration() != authGen) return false;

    StartCallRequest req;
    req.calleeUserId = calleeId;
    req.mode = CallMode::Direct;
    req.mediaType = mediaType;
    req.e2eeRequired = requireE2ee;

    _backend.startCall(req, [self, authGen, callGen](bool ok, const CallSession &sess, const HttpError &err) {
        if (!self) return;
        const auto startRes = self->_coordinator.OnOutgoingStarted(
            authGen,
            callGen,
            ok && !sess.callId.isEmpty(),
            toCoreSession(sess),
            QDateTime::currentMSecsSinceEpoch(),
            err.message.toStdString());
        if (startRes.ignored_stale) return;
        if (!ok || sess.callId.isEmpty()) {
            if (self->_state == CallControllerState::Cancelling) {
                self->transitionToIdle({}, CallEndReason::Dismissed);
                return;
            }
            QString msg;
            if (err.businessCode == kCallBusyCode || err.code == kCallBusyCode) {
                msg = QCoreApplication::translate("MeetingUI", "The contact is currently busy or in another meeting.");
            } else if (err.businessCode == kContactBlockedCode || err.code == kContactBlockedCode) {
                msg = QCoreApplication::translate("MeetingUI", "Unable to reach this user right now.");
            } else {
                msg = OpenMeeting::localizedServerErrorMessage(
                    err, QCoreApplication::translate("MeetingUI", "Failed to start call."));
            }
            spdlog::warn("[CallInvite] startDirectCall failed {}",
                         livekit::secure_log::ErrorCodeSummary("call_start", err.code, "http"));
            self->transitionToIdle({});
            if (self) emit self->errorMessage(msg);
            return;
        }
        if (!startRes.send_cancel_call_id.empty()) {
            const QString cancelId = QString::fromStdString(startRes.send_cancel_call_id);
            self->_activeCall = sess;
            const auto early = self->_earlyTerminalEvents.take(cancelId);
            if (const auto *reason = std::get_if<CallEndReason>(&early)) {
                self->transitionToIdle(cancelId, *reason);
                return;
            }
            self->finishOutgoingCancellation(cancelId, authGen, startRes.call_generation);
            return;
        }
        if (startRes.emit_ended) {
            auto reason = CallEndReason::Cancelled;
            if (startRes.terminal_reason == cohavora::call::CallTerminalReason::Rejected) {
                reason = CallEndReason::Rejected;
            } else if (startRes.terminal_reason == cohavora::call::CallTerminalReason::Timeout) {
                reason = CallEndReason::Timeout;
            }
            self->transitionToIdle(sess.callId, reason);
            return;
        }
        self->_activeCall = sess;
        self->_state = toQtCallState(startRes.phase);
        // The event stream and the start response can arrive in either order.
        auto early = self->_earlyTerminalEvents.take(sess.callId);
        self->_earlyTerminalEvents.clear();
        if (const auto *accepted = std::get_if<CallAcceptedEvent>(&early)) {
            self->handleCallAcceptedEvent(*accepted);
            return;
        }
        if (const auto *reason = std::get_if<CallEndReason>(&early)) {
            self->transitionToIdle(sess.callId, *reason);
            return;
        }
        self->startCountdown(sess.expiresAtMs > 0 ? sess.expiresAtMs : QDateTime::currentMSecsSinceEpoch() + kDefaultRingTimeoutMs);
        if (!self || self->_callGeneration != callGen || self->_state != CallControllerState::OutgoingRinging) return;
        emit self->stateChanged(self->_state, self->_activeCall);
        if (self && self->_callGeneration == callGen && self->_state == CallControllerState::OutgoingRinging) {
            emit self->outgoingCallRinging(sess);
        }
    });
    return true;
}

bool CallInviteController::inviteToActiveMeeting(const QString &calleeUserId, ResultCallback<CallSession> callback) {
    if (!_session.isLoggedIn() || calleeUserId.trimmed().isEmpty()) return false;
    const QString meetingId = _backend.activeMeetingId ? _backend.activeMeetingId() : QString();
    if (meetingId.isEmpty()) {
        if (callback) {
            HttpError err;
            err.message = QCoreApplication::translate("MeetingUI", "No active meeting to invite into.");
            callback(false, CallSession{}, err);
        }
        return false;
    }
    StartCallRequest req;
    req.calleeUserId = calleeUserId;
    req.mode = CallMode::MeetingInvite;
    req.mediaType = CallMediaType::Video;
    req.meetingId = meetingId;
    req.e2eeRequired = _backend.isActiveMeetingE2ee && _backend.isActiveMeetingE2ee();

    const quint64 authGen = _session.authGeneration();
    const QPointer<CallInviteController> self(this);
    _backend.startCall(req, [self, authGen, cb = std::move(callback)](bool ok, const CallSession &sess, const HttpError &err) {
        if (!self || self->_session.authGeneration() != authGen) return;
        if (cb) cb(ok, sess, err);
    });
    return true;
}

bool CallInviteController::acceptIncomingCall() {
    if (_state != CallControllerState::IncomingRinging || !_activeCall) return false;
    // Always stop ringtone synchronously BEFORE acquiring audio hardware for the meeting.
    _ringtone.stop();
    stopCountdown();

    if (_backend.tryAcquireMeetingEntry && !_entryReservation) {
        auto reservation = _backend.tryAcquireMeetingEntry();
        if (!reservation) {
            const QString id = _activeCall->callId;
            if (_backend.rejectCall) _backend.rejectCall(id, QStringLiteral("busy"), {});
            transitionToIdle(id);
            return false;
        }
        _entryReservation = std::move(reservation);
    }

    const QString callId = _activeCall->callId;
    const quint64 authGen = _session.authGeneration();
    const auto acceptRes = _coordinator.BeginAcceptIncoming(authGen);
    if (!acceptRes.accepted) return false;
    const quint64 callGen = acceptRes.call_generation;
    _callGeneration = callGen;
    _state = toQtCallState(acceptRes.phase);
    emit stateChanged(_state, _activeCall);

    const QPointer<CallInviteController> self(this);
    _backend.acceptCall(callId, [self, authGen, callGen, callId](bool ok, const AcceptCallResponse &resp, const HttpError &err) {
        if (!self) return;
        const bool validResp = ok && !resp.liveKit.url.isEmpty() && !resp.liveKit.token.isEmpty();
        const auto doneRes = self->_coordinator.OnIncomingAccepted(
            authGen,
            callGen,
            validResp,
            toCoreSession(resp.session),
            {resp.liveKit.url.toStdString(), resp.liveKit.token.toStdString(), resp.session.meetingId.toStdString(), resp.session.e2eeRequired},
            err.message.toStdString());
        if (doneRes.ignored_stale) return;
        if (!validResp) {
            const QString msg = (err.businessCode == kCallAlreadyEndedCode || err.code == kCallAlreadyEndedCode)
                ? QCoreApplication::translate("MeetingUI", "The caller cancelled or the call timed out.")
                : OpenMeeting::localizedServerErrorMessage(
                    err, QCoreApplication::translate("MeetingUI", "Unable to accept call."));
            self->transitionToIdle(callId);
            if (self) emit self->errorMessage(msg);
            return;
        }
        CallJoinHandoff handoff;
        handoff.session = resp.session;
        handoff.liveKit = resp.liveKit;
        handoff.entryReservation = std::move(self->_entryReservation);
        handoff.audioOnly = (resp.session.mediaType == CallMediaType::Audio);
        self->_coordinator.CompleteMeetingHandoff(authGen, callGen);
        self->_activeCall.reset();
        self->_state = CallControllerState::Idle;
        emit self->stateChanged(self->_state, std::nullopt);
        if (self->_backend.joinCallMeeting) {
            self->_backend.joinCallMeeting(std::move(handoff));
        }
    });
    return true;
}

bool CallInviteController::rejectIncomingCall(const QString &reason) {
    const auto rejectRes = _coordinator.RejectIncoming(_session.authGeneration());
    if (!rejectRes.accepted) return false;
    const QString callId = QString::fromStdString(rejectRes.send_reject_call_id);
    _ringtone.stop();
    stopCountdown();
    if (_backend.rejectCall && !callId.isEmpty()) {
        _backend.rejectCall(callId, reason, {});
    }
    transitionToIdle(callId);
    return true;
}

bool CallInviteController::cancelOutgoingCall() {
    if (_state == CallControllerState::Cancelling) return false;
    const quint64 authGen = _session.authGeneration();
    const auto cancelRes = _coordinator.BeginCancelOutgoing(authGen);
    if (!cancelRes.accepted) {
        return false;
    }
    stopCountdown();
    _ringtone.stop();
    const bool waitingForStart = cancelRes.phase == cohavora::call::CallPhase::OutgoingStarting;
    const QString callId = QString::fromStdString(cancelRes.send_cancel_call_id);
    _state = CallControllerState::Cancelling;
    const QPointer<CallInviteController> self(this);
    emit stateChanged(_state, _activeCall);
    if (!waitingForStart && self && self->_session.authGeneration() == authGen &&
        self->_callGeneration == cancelRes.call_generation)
        self->finishOutgoingCancellation(callId, authGen, cancelRes.call_generation);
    return true;
}

void CallInviteController::finishOutgoingCancellation(const QString &callId, quint64 authGen, quint64 callGen) {
    const QPointer<CallInviteController> self(this);
    const auto finished = [self, callId, authGen, callGen](bool ok, const QString &, const HttpError &) {
        if (!self) return;
        const auto result = self->_coordinator.OnCancelOutgoingFinished(authGen, callGen, ok);
        if (result.ignored_stale) return;
        self->transitionToIdle(callId, ok ? CallEndReason::Cancelled : CallEndReason::Dismissed);
        if (!ok && self) emit self->errorMessage(QCoreApplication::translate("MeetingUI", "Could not confirm call cancellation."));
    };
    if (_backend.cancelCall && !callId.isEmpty()) _backend.cancelCall(callId, QStringLiteral("cancelled"), finished);
    else finished(false, {}, {});
}

void CallInviteController::handleIncomingCallEvent(const CallSession &session) {
    if (!_session.isLoggedIn() || session.callId.isEmpty()) return;
    if (session.calleeUserId != _session.userId()) return;
    if (_coordinator.authGeneration() != _session.authGeneration()) {
        _coordinator.SetAuthGeneration(_session.authGeneration());
    }

    const bool localInMeeting = _backend.isLocalInMeeting && _backend.isLocalInMeeting();
    if (localInMeeting) {
        const QString curMeeting = _backend.activeMeetingId ? _backend.activeMeetingId() : QString();
        if (!curMeeting.isEmpty() && curMeeting == session.meetingId) {
            return;
        }
    }

    const auto res = _coordinator.ApplyStreamEvent(
        _session.authGeneration(),
        cohavora::call::CallStreamEventKind::Incoming,
        toCoreSession(session),
        {},
        QDateTime::currentMSecsSinceEpoch(),
        localInMeeting);
    if (!res.accepted) return;
    if (res.emit_silent_missed) {
        if (_backend.rejectCall && !res.send_reject_call_id.empty()) {
            _backend.rejectCall(QString::fromStdString(res.send_reject_call_id), QStringLiteral("busy"), {});
        }
        emit silentMissedCallWhileInMeeting(session);
        return;
    }
    if (!res.send_reject_call_id.empty()) {
        if (_backend.rejectCall) {
            _backend.rejectCall(QString::fromStdString(res.send_reject_call_id), QStringLiteral("busy"), {});
        }
        return;
    }

    _callGeneration = res.call_generation;
    _activeCall = session;
    _state = toQtCallState(res.phase);
    startCountdown(session.expiresAtMs > 0 ? session.expiresAtMs : QDateTime::currentMSecsSinceEpoch() + kDefaultRingTimeoutMs);
    if (_enableAudioRingtone) {
        const auto &prefs = _session.mediaPreferences();
        _ringtone.start(prefs.speakerDeviceId, prefs.enableSpeaker);
    }
    emit stateChanged(_state, _activeCall);
    emit incomingCallRinging(session);
}

void CallInviteController::handleCallAcceptedEvent(const CallAcceptedEvent &event) {
    if (_state == CallControllerState::OutgoingStarting) {
        rememberEarlyTerminalEvent(event.session, event);
        return;
    }
    const quint64 authGen = _session.authGeneration();
    if (_state != CallControllerState::OutgoingRinging || !_activeCall) return;
    if (event.session.callId != _activeCall->callId) return;
    stopCountdown();

    if (!event.liveKit || event.liveKit->url.isEmpty() || event.liveKit->token.isEmpty()) {
        const QPointer<CallInviteController> self(this);
        transitionToIdle(event.session.callId);
        if (self) emit self->errorMessage(QCoreApplication::translate("MeetingUI", "Call accepted but credentials missing."));
        return;
    }

    const auto res = _coordinator.ApplyStreamEvent(
        authGen,
        cohavora::call::CallStreamEventKind::Accepted,
        toCoreSession(event.session),
        {event.liveKit->url.toStdString(), event.liveKit->token.toStdString(), event.session.meetingId.toStdString(), event.session.e2eeRequired},
        QDateTime::currentMSecsSinceEpoch());
    if (!res.emit_accepted_handoff) return;

    _state = toQtCallState(res.phase);
    CallJoinHandoff handoff;
    handoff.session = event.session;
    handoff.liveKit = *event.liveKit;
    handoff.entryReservation = std::move(_entryReservation);
    handoff.audioOnly = (event.session.mediaType == CallMediaType::Audio);
    _coordinator.CompleteMeetingHandoff(authGen, res.call_generation);
    _activeCall.reset();
    _state = CallControllerState::Idle;
    const QPointer<CallInviteController> self(this);
    const quint64 generation = _callGeneration;
    emit stateChanged(_state, std::nullopt);
    if (self && self->_callGeneration == generation && self->_backend.joinCallMeeting) {
        self->_backend.joinCallMeeting(std::move(handoff));
    }
}

void CallInviteController::handleCallRejectedEvent(const CallSession &session) {
    handleCallEndedEvent(session, session.state == CallSessionState::Busy ? CallEndReason::Busy : CallEndReason::Rejected);
}

void CallInviteController::handleCallCancelledEvent(const CallSession &session) {
    handleCallEndedEvent(session, CallEndReason::Cancelled);
}

void CallInviteController::handleCallTimeoutEvent(const CallSession &session) {
    handleCallEndedEvent(session, CallEndReason::Timeout);
}

void CallInviteController::rememberEarlyTerminalEvent(const CallSession &session, TerminalEvent event) {
    if (!_activeCall || session.callId.isEmpty() || session.mode != CallMode::Direct ||
        session.callerUserId != _activeCall->callerUserId || session.calleeUserId != _activeCall->calleeUserId) return;
    constexpr qsizetype kMaxEarlyTerminalEvents = 16;
    if (_earlyTerminalEvents.size() < kMaxEarlyTerminalEvents && !_earlyTerminalEvents.contains(session.callId)) {
        _earlyTerminalEvents.insert(session.callId, std::move(event));
    }
}

void CallInviteController::handleCallEndedEvent(const CallSession &session, CallEndReason reason) {
    if (_state == CallControllerState::OutgoingStarting ||
        (_state == CallControllerState::Cancelling && _activeCall && _activeCall->callId.isEmpty())) {
        rememberEarlyTerminalEvent(session, reason);
        return;
    }
    if (session.callId.isEmpty() || !_activeCall || _activeCall->callId != session.callId) return;
    const bool wasOutgoing = _state == CallControllerState::OutgoingRinging || _state == CallControllerState::Cancelling;
    const auto kind = (reason == CallEndReason::Timeout)
        ? cohavora::call::CallStreamEventKind::Timeout
        : (reason == CallEndReason::Rejected || reason == CallEndReason::Busy)
            ? cohavora::call::CallStreamEventKind::Rejected
            : cohavora::call::CallStreamEventKind::Cancelled;
    _coordinator.ApplyStreamEvent(
        _session.authGeneration(),
        kind,
        toCoreSession(session),
        {},
        QDateTime::currentMSecsSinceEpoch());
    transitionToIdle(session.callId, wasOutgoing ? reason : CallEndReason::Dismissed);
}

void CallInviteController::handleCountdownTimer() {
    const int rem = remainingSeconds();
    emit countdownTick(rem);
    if (rem <= 0 && _activeCall) {
        const QString callId = _activeCall->callId;
        const bool outgoing = _state == CallControllerState::OutgoingRinging;
        if (outgoing) {
            _coordinator.OnOutgoingTimeout(_session.authGeneration(), _callGeneration);
            if (_backend.cancelCall) _backend.cancelCall(callId, QStringLiteral("timeout"), {});
        } else if (_state == CallControllerState::IncomingRinging) {
            _coordinator.OnIncomingTimeout(_session.authGeneration(), _callGeneration);
            if (_backend.rejectCall) _backend.rejectCall(callId, QStringLiteral("timeout"), {});
        }
        transitionToIdle(callId, outgoing ? CallEndReason::Timeout : CallEndReason::Dismissed);
    }
}

void CallInviteController::resetForAuthChange() {
    const auto resetRes = _coordinator.SetAuthGeneration(_session.authGeneration());
    _callGeneration = resetRes.call_generation;
    _earlyTerminalEvents.clear();
    _ringtone.stop();
    stopCountdown();
    _entryReservation.reset();
    const QString oldId = _activeCall ? _activeCall->callId : QString();
    _activeCall.reset();
    if (_state != CallControllerState::Idle) {
        _state = CallControllerState::Idle;
        emit stateChanged(_state, std::nullopt);
        emit callEnded(oldId, CallEndReason::Dismissed);
    }
}

void CallInviteController::transitionToIdle(const QString &endedCallId, CallEndReason reason) {
    const QString endedId = endedCallId;
    const auto resetRes = _coordinator.SetAuthGeneration(_session.authGeneration());
    _callGeneration = resetRes.call_generation;
    _earlyTerminalEvents.clear();
    _ringtone.stop();
    stopCountdown();
    _entryReservation.reset();
    _activeCall.reset();
    _state = CallControllerState::Idle;
    const QPointer<CallInviteController> self(this);
    emit stateChanged(_state, std::nullopt);
    if (self) emit self->callEnded(endedId, reason);
}

void CallInviteController::startCountdown(qint64 expiresAtMs) {
    _countdownDeadlineMs = expiresAtMs;
    _countdownTimer.start();
    emit countdownTick(remainingSeconds());
}

void CallInviteController::stopCountdown() {
    _countdownTimer.stop();
    _countdownDeadlineMs = 0;
}

} // namespace OpenMeeting
