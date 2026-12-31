// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/call_invite_controller.h"

#include "src/net/openmeeting_http_client.h"
#include "src/core/room.h"
#include "src/e2ee/frame_cryptor.h"
#include "src/e2ee/meeting_encryption.h"
#include "src/net/server_error_messages.h"
#include "src/net/session_manager.h"
#include "src/net/user_event_stream_client.h"
#include "src/telemetry/log_redaction.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QPointer>
#include <QtCore/qscopeguard.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <utility>

namespace OpenMeeting {

namespace {

using KeyMessage = livekit::InviteKeyConfirmation::Message;

QString encodeKeyMessage(const KeyMessage& bytes) {
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(bytes.data()), bytes.size()).toBase64());
}

std::optional<KeyMessage> decodeKeyMessage(const QString &value) {
    const auto text = value.toLatin1();
    const auto bytes = QByteArray::fromBase64(text);
    KeyMessage decoded{};
    if (bytes.size() != decoded.size() || bytes.toBase64() != text) return std::nullopt;
    std::copy(bytes.begin(), bytes.end(), decoded.begin());
    return decoded;
}

std::string inviteBinding(const CallSession &session) {
    return livekit::InviteKeyConfirmation::Binding({session.callId.toStdString(), session.meetingId.toStdString(),
        session.keyRoomSid.toStdString(), session.callerUserId.toStdString(), session.calleeUserId.toStdString()});
}

HttpError inviteKeyFailure() {
    HttpError failure;
    failure.message = QCoreApplication::translate("MeetingUI", "Meeting encryption key confirmation failed.");
    return failure;
}

cohavora::call::CallSessionMeta toCoreSession(const CallSession &s) {
    cohavora::call::CallSessionMeta out;
    if (!s.supported()) return out;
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

std::int64_t sessionClockAnchorMs(const CallSession &s) noexcept {
    if (s.createdAtMs > 0 && s.expiresAtMs > s.createdAtMs) {
        return s.createdAtMs;
    }
    return QDateTime::currentMSecsSinceEpoch();
}

int resolveClampedTimeoutMs(const CallSession &s, std::int32_t coordinatorTimeoutMs = 0) noexcept {
    if (coordinatorTimeoutMs > 0) {
        return static_cast<int>(std::clamp<std::int32_t>(
            coordinatorTimeoutMs,
            cohavora::call::CallInviteCoordinator::kMinRingingTimeoutMs,
            cohavora::call::CallInviteCoordinator::kMaxRingingTimeoutMs));
    }
    return static_cast<int>(
        cohavora::call::CallInviteCoordinator::ComputeRingingTimeoutMs(
            toCoreSession(s), sessionClockAnchorMs(s)));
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
    connect(&_eventStream, &UserEventStreamClient::callHandledElsewhere,
            this, &CallInviteController::handleCallHandledElsewhereEvent);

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
    if (!_countdownDeadline.has_value()) return 0;
    const auto now = std::chrono::steady_clock::now();
    if (now >= *_countdownDeadline) return 0;
    const auto diff = std::chrono::duration_cast<std::chrono::milliseconds>(
        *_countdownDeadline - now).count();
    return diff > 0 ? static_cast<int>((diff + 999) / 1000) : 0;
}

bool CallInviteController::startDirectCall(const QString &calleeUserId, CallMediaType mediaType) {
    if (mediaType == CallMediaType::Unknown) {
        emit errorMessage(QCoreApplication::translate("MeetingUI", "Unsupported"));
        return false;
    }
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
        const bool validSess = ok && sess.supported() && !sess.callId.isEmpty();
        const auto startRes = self->_coordinator.OnOutgoingStarted(
            authGen,
            callGen,
            validSess,
            toCoreSession(sess),
            sessionClockAnchorMs(sess),
            err.message.toStdString());
        if (startRes.ignored_stale) return;
        if (!validSess) {
            if (self->_state == CallControllerState::Cancelling) {
                self->transitionToIdle({}, CallEndReason::Dismissed);
                return;
            }
            QString msg;
            if (ok && !sess.supported()) {
                msg = QCoreApplication::translate("MeetingUI", "Unsupported");
            } else if (err.businessCode == kCallBusyCode || err.code == kCallBusyCode) {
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
            const auto early = self->takeEarlyTerminalEvent(sess);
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
        auto early = self->takeEarlyTerminalEvent(sess);
        if (const auto *accepted = std::get_if<CallAcceptedEvent>(&early)) {
            self->handleCallAcceptedEvent(*accepted);
            return;
        }
        if (const auto *reason = std::get_if<CallEndReason>(&early)) {
            self->transitionToIdle(sess.callId, *reason);
            return;
        }
        if (std::holds_alternative<UnconfirmedTerminal>(early)) {
            self->cancelOutgoingCall();
            if (self && self->_session.authGeneration() == authGen &&
                (self->_callGeneration == callGen || self->_state == CallControllerState::Idle)) {
                emit self->errorMessage(QCoreApplication::translate("MeetingUI", "Could not confirm call status."));
            }
            return;
        }
        self->startCountdown(resolveClampedTimeoutMs(sess, startRes.timeout_ms));
        if (!self || self->_callGeneration != callGen || self->_state != CallControllerState::OutgoingRinging) return;
        emit self->stateChanged(self->_state, self->_activeCall);
        if (self && self->_callGeneration == callGen && self->_state == CallControllerState::OutgoingRinging) {
            emit self->outgoingCallRinging(sess);
        }
    });
    return true;
}

struct CallInviteController::InviteHandshake {
    CallSession call;
    quint64 authGeneration = 0;
    bool inviter = false;
    bool abortNotified = false;
    std::chrono::steady_clock::time_point deadline{};
    std::unique_ptr<livekit::InviteKeyConfirmation> exchange;
    std::weak_ptr<livekit::Room> room;
    std::shared_ptr<const std::atomic<uint64_t>> mediaEpoch;
    uint64_t epoch = 0;
    ResultCallback<AcceptCallResponse> completion;
};

void CallInviteController::notifyInviterHandshakeAborted(
    const std::shared_ptr<InviteHandshake>& handshake) {
    if (!handshake || !handshake->inviter || handshake->abortNotified ||
        handshake->call.callId.isEmpty() ||
        _session.authGeneration() != handshake->authGeneration) {
        return;
    }
    handshake->abortNotified = true;
    _session.httpClient().advanceInviteKey(
        handshake->call.callId,
        QJsonObject{{QStringLiteral("keyStep"), QStringLiteral("deny")}},
        {});
    if (_backend.cancelCall) {
        _backend.cancelCall(handshake->call.callId, QStringLiteral("cancelled"), {});
    }
}

void CallInviteController::submitInviteKeyConfirmWithRetry(
    const std::shared_ptr<InviteHandshake>& handshake,
    QJsonObject payload,
    int attempt) {
    if (!handshake || _session.authGeneration() != handshake->authGeneration) {
        return;
    }
    const auto inviterContextValid = [&] {
        return _inviteRoomProvider && _inviteRoomProvider() &&
            _inviteRoomProvider() == handshake->room.lock() &&
            handshake->mediaEpoch &&
            handshake->mediaEpoch->load() == handshake->epoch;
    };
    if (!inviterContextValid() || std::chrono::steady_clock::now() >= handshake->deadline) {
        notifyInviterHandshakeAborted(handshake);
        return;
    }
    constexpr int kMaxConfirmAttempts = 3;
    const QPointer<CallInviteController> self(this);
    _session.httpClient().advanceInviteKey(
        handshake->call.callId,
        payload,
        [self, handshake, payload, attempt, kMaxConfirmAttempts](
            bool ok, const AcceptCallResponse &, const HttpError &err) {
            if (!self || self->_session.authGeneration() != handshake->authGeneration) {
                return;
            }
            if (ok) {
                return;
            }
            const bool contextStillValid =
                self->_inviteRoomProvider && self->_inviteRoomProvider() &&
                self->_inviteRoomProvider() == handshake->room.lock() &&
                handshake->mediaEpoch &&
                handshake->mediaEpoch->load() == handshake->epoch &&
                std::chrono::steady_clock::now() < handshake->deadline;
            if (!contextStillValid) {
                self->notifyInviterHandshakeAborted(handshake);
                return;
            }
            const bool transientError =
                err.businessCode == 0 && (err.httpStatus == 0 || err.httpStatus >= 500);
            if (transientError && attempt < kMaxConfirmAttempts) {
                QTimer::singleShot(300, self.data(), [self, handshake, payload, nextAttempt = attempt + 1] {
                    if (self) {
                        self->submitInviteKeyConfirmWithRetry(handshake, payload, nextAttempt);
                    }
                });
                return;
            }
            self->notifyInviterHandshakeAborted(handshake);
        });
}

void CallInviteController::pollInviteKey(const std::shared_ptr<InviteHandshake>& handshake) {
    const auto fail = [&] {
        if (handshake->completion) handshake->completion(false, {}, inviteKeyFailure());
    };
    if (_session.authGeneration() != handshake->authGeneration) return;
    if (!handshake->inviter &&
        (!_activeCall || _activeCall->callId != handshake->call.callId ||
         _state != CallControllerState::Accepting)) {
        return;
    }
    if (handshake->inviter &&
        (!_inviteRoomProvider || !_inviteRoomProvider() ||
         _inviteRoomProvider() != handshake->room.lock() ||
         !handshake->mediaEpoch ||
         handshake->mediaEpoch->load() != handshake->epoch)) {
        notifyInviterHandshakeAborted(handshake);
        return;
    }
    if (std::chrono::steady_clock::now() >= handshake->deadline) {
        if (handshake->inviter) {
            notifyInviterHandshakeAborted(handshake);
        } else {
            fail();
        }
        return;
    }
    const QPointer<CallInviteController> self(this);
    _session.httpClient().advanceInviteKey(handshake->call.callId, {{"keyStep", "status"}},
        [self, handshake](bool ok, const AcceptCallResponse &reply, const HttpError &) {
            if (!self || self->_session.authGeneration() != handshake->authGeneration) return;
            const auto fail = [&] {
                if (handshake->completion) handshake->completion(false, {}, inviteKeyFailure());
            };
            const auto step = reply.keyState.value("step").toString();
            if (!ok || step == "denied") {
                if (!handshake->inviter) {
                    fail();
                }
                return;
            }
            if (handshake->inviter && step == "proved") {
                if (!self->_inviteRoomProvider || !self->_inviteRoomProvider() ||
                    self->_inviteRoomProvider() != handshake->room.lock() ||
                    !handshake->mediaEpoch ||
                    handshake->mediaEpoch->load() != handshake->epoch ||
                    std::chrono::steady_clock::now() >= handshake->deadline) {
                    self->notifyInviterHandshakeAborted(handshake);
                    return;
                }
                const auto message = decodeKeyMessage(reply.keyState.value("message").toString());
                const auto proof = decodeKeyMessage(reply.keyState.value("proof").toString());
                const auto binding = inviteBinding(handshake->call);
                const bool matched = message && proof && handshake->exchange->Process(*message) &&
                    handshake->exchange->Verify(false, binding, *proof);
                if (!matched) {
                    self->notifyInviterHandshakeAborted(handshake);
                    return;
                }
                QJsonObject result{
                    {QStringLiteral("keyStep"), QStringLiteral("confirm")},
                    {QStringLiteral("keyProof"), encodeKeyMessage(handshake->exchange->Proof(true, binding))},
                };
                self->submitInviteKeyConfirmWithRetry(handshake, std::move(result), 1);
                return;
            }
            if (!handshake->inviter && step == "confirmed") {
                if (!self->_activeCall || self->_activeCall->callId != handshake->call.callId ||
                    self->_state != CallControllerState::Accepting) return;
                const auto proof = decodeKeyMessage(reply.keyState.value("proof").toString());
                if (!proof || !handshake->exchange->Verify(true, inviteBinding(handshake->call), *proof)) {
                    fail();
                    return;
                }
                self->_backend.acceptCall(handshake->call.callId, std::move(handshake->completion));
                return;
            }
            QTimer::singleShot(400, self.data(), [self, handshake] {
                if (self) self->pollInviteKey(handshake);
            });
        });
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
    std::shared_ptr<InviteHandshake> handshake;
    if (req.e2eeRequired) {
        auto room = _inviteRoomProvider ? _inviteRoomProvider() : nullptr;
        const auto manager = room ? room->e2ee_manager() : nullptr;
        if (!manager || !manager->enabled() || !manager->key_provider()) return false;
        auto epoch = manager->key_provider()->MediaInstallEpoch();
        const auto currentEpoch = epoch->load();
        if (currentEpoch % 2) return false;
        auto key = manager->ExportSharedKey();
        const auto wipe = qScopeGuard([&] { if (!key.empty()) OPENSSL_cleanse(key.data(), key.size()); });
        auto exchange = livekit::InviteKeyConfirmation::Create(true, key);
        if (!exchange || epoch->load() != currentEpoch) return false;
        req.keyRoomSid = QString::fromStdString(room->room_info().sid);
        req.keyOffer = encodeKeyMessage(exchange->message());
        handshake = std::make_shared<InviteHandshake>();
        handshake->authGeneration = authGen;
        handshake->inviter = true;
        handshake->exchange = std::move(exchange);
        handshake->room = room;
        handshake->mediaEpoch = std::move(epoch);
        handshake->epoch = currentEpoch;
    }
    const QPointer<CallInviteController> self(this);
    _backend.startCall(req, [self, authGen, handshake, cb = std::move(callback)](bool ok, const CallSession &sess, const HttpError &err) {
        if (!self || self->_session.authGeneration() != authGen) return;
        if (ok && handshake) {
            handshake->call = sess;
            handshake->deadline = std::chrono::steady_clock::now() +
                std::chrono::milliseconds(resolveClampedTimeoutMs(sess));
            self->pollInviteKey(handshake);
        }
        if (cb) cb(ok, sess, err);
    });
    return true;
}

bool CallInviteController::acceptIncomingCall() {
    if (_state != CallControllerState::IncomingRinging || !_activeCall) return false;
    std::shared_ptr<livekit::MeetingSecretHandle> confirmedKey;
    std::shared_ptr<InviteHandshake> handshake;
    if (_activeCall->mode == CallMode::MeetingInvite && _activeCall->e2eeRequired) {
        try {
            auto encryption = _session.meetingEncryptionRequest(MeetingEncryptionEntry::JoinMeeting);
            if (!_session.applyRoomEncryptionPolicy(true, encryption) || !encryption.secret)
                throw livekit::EncryptionRequestException(livekit::EncryptionRequestError::MissingKey);
            auto exchange = encryption.secret->ConfirmInvite();
            const auto offer = decodeKeyMessage(_activeCall->keyOffer);
            if (!exchange || !offer || !exchange->Process(*offer) || _activeCall->keyRoomSid.isEmpty()) {
                emit errorMessage(inviteKeyFailure().message);
                return false;
            }
            confirmedKey = std::move(encryption.secret);
            handshake = std::make_shared<InviteHandshake>();
            handshake->call = *_activeCall;
            handshake->authGeneration = _session.authGeneration();
            handshake->deadline = std::chrono::steady_clock::now() +
                std::chrono::milliseconds(resolveClampedTimeoutMs(*_activeCall));
            handshake->exchange = std::move(exchange);
        } catch (const livekit::EncryptionRequestException &) {
            rejectIncomingCall();
            emit errorMessage(QCoreApplication::translate("MeetingUI", "Set an encryption key in Settings > Security before joining."));
            return false;
        }
    }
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
    if (!acceptRes.accepted) {
        _entryReservation.reset();
        return false;
    }
    const quint64 callGen = acceptRes.call_generation;
    _callGeneration = callGen;
    _state = toQtCallState(acceptRes.phase);
    emit stateChanged(_state, _activeCall);

    const QPointer<CallInviteController> self(this);
    auto completed = [self, authGen, callGen, callId, confirmedKey](bool ok, const AcceptCallResponse &resp, const HttpError &err) {
        if (!self) return;
        const bool validResp = ok && resp.session.supported() && !resp.liveKit.url.isEmpty() && !resp.liveKit.token.isEmpty();
        const auto doneRes = self->_coordinator.OnIncomingAccepted(
            authGen,
            callGen,
            validResp,
            toCoreSession(resp.session),
            {resp.liveKit.url.toStdString(), resp.liveKit.token.toStdString(), resp.session.meetingId.toStdString(), resp.session.e2eeRequired},
            err.message.toStdString());
        if (doneRes.ignored_stale) return;
        if (!validResp) {
            if (confirmedKey && self->_backend.rejectCall) self->_backend.rejectCall(callId, QStringLiteral("rejected"), {});
            const QString msg = ok && !resp.session.supported()
                ? QCoreApplication::translate("MeetingUI", "Unsupported")
                : (err.businessCode == kCallAlreadyEndedCode || err.code == kCallAlreadyEndedCode)
                ? QCoreApplication::translate("MeetingUI", "The caller cancelled or the call timed out.")
                : OpenMeeting::localizedServerErrorMessage(
                    err, QCoreApplication::translate("MeetingUI", "Unable to accept call."));
            self->transitionToIdle(callId);
            if (self) emit self->errorMessage(msg);
            return;
        }
        CallJoinHandoff handoff;
        handoff.session = resp.session;
        if (self->_activeCall && self->_activeCall->mode == CallMode::MeetingInvite) {
            handoff.session.mode = CallMode::MeetingInvite;
        }
        handoff.liveKit = resp.liveKit;
        handoff.confirmedKey = confirmedKey;
        handoff.entryReservation = std::move(self->_entryReservation);
        handoff.audioOnly = (resp.session.mediaType == CallMediaType::Audio);
        self->_coordinator.CompleteMeetingHandoff(authGen, callGen);
        self->_activeCall.reset();
        self->_state = CallControllerState::Idle;
        emit self->stateChanged(self->_state, std::nullopt);
        if (self->_backend.joinCallMeeting) {
            self->_backend.joinCallMeeting(std::move(handoff));
        }
    };
    if (!handshake) {
        _backend.acceptCall(callId, std::move(completed));
        return true;
    }
    handshake->completion = std::move(completed);
    _session.httpClient().advanceInviteKey(callId, {
        {"keyStep", "prove"},
        {"keyMessage", encodeKeyMessage(handshake->exchange->message())},
        {"keyProof", encodeKeyMessage(handshake->exchange->Proof(false, inviteBinding(handshake->call)))},
    }, [self, handshake](bool ok, const AcceptCallResponse &, const HttpError &err) {
        if (!self) return;
        if (ok) self->pollInviteKey(handshake);
        else handshake->completion(false, {}, err);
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
    if (!session.supported()) {
        emit errorMessage(QCoreApplication::translate("MeetingUI", "Unsupported"));
        return;
    }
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
        sessionClockAnchorMs(session),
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
    startCountdown(resolveClampedTimeoutMs(session, res.timeout_ms));
    if (_enableAudioRingtone) {
        const auto &prefs = _session.mediaPreferences();
        _ringtone.start(prefs.speakerDeviceId, prefs.enableSpeaker);
    }
    emit stateChanged(_state, _activeCall);
    emit incomingCallRinging(session);
}

void CallInviteController::handleCallAcceptedEvent(const CallAcceptedEvent &event) {
    if (!event.session.supported()) {
        emit errorMessage(QCoreApplication::translate("MeetingUI", "Unsupported"));
        return;
    }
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
    constexpr std::size_t kMaxPerTier = 16;
    auto &buffer = _earlyTerminalEvents;
    const auto matches = [&](const auto &item) { return item.id == session.callId; };
    if (std::any_of(buffer.recent.begin(), buffer.recent.end(), matches) ||
        std::any_of(buffer.evicted.begin(), buffer.evicted.end(), matches)) return;

    // A rejection is lossless in the compact tier. Preserve the only usable join
    // credentials first, then prefer newer server creation times, with FIFO ties.
    EarlyTerminals::Record incoming{session.callId, session.createdAtMs, std::move(event)};
    if (buffer.recent.size() < kMaxPerTier) {
        buffer.recent.push_back(std::move(incoming));
        return;
    }
    const auto priority = [](const EarlyTerminals::Record &item) {
        const auto *accepted = std::get_if<CallAcceptedEvent>(&item.event);
        const bool canJoin = accepted && accepted->liveKit &&
            !accepted->liveKit->url.isEmpty() && !accepted->liveKit->token.isEmpty();
        return std::pair{canJoin, item.createdAtMs};
    };
    auto displaced = std::min_element(buffer.recent.begin(), buffer.recent.end(),
        [&](const auto &a, const auto &b) { return priority(a) < priority(b); });
    if (priority(*displaced) <= priority(incoming)) {
        std::swap(incoming, *displaced);
        std::rotate(displaced, displaced + 1, buffer.recent.end());
    }

    // Keep only an ID, timestamp and end reason for displaced calls, never extra credentials.
    // Beyond this second bound track whether a response can still be proven unrelated.
    if (buffer.evicted.size() == kMaxPerTier) {
        const auto lost = buffer.evicted.front().createdAtMs;
        if (lost <= 0) buffer.discardedWithoutTime = true;
        else buffer.discardedThroughMs = std::max(buffer.discardedThroughMs, lost);
        buffer.evicted.erase(buffer.evicted.begin());
    }
    const auto *reason = std::get_if<CallEndReason>(&incoming.event);
    buffer.evicted.push_back({std::move(incoming.id), incoming.createdAtMs,
                              reason ? std::optional(*reason) : std::nullopt});
}

CallInviteController::TerminalEvent CallInviteController::takeEarlyTerminalEvent(const CallSession &session) {
    // The start response resolves the only pending call. Discard all unrelated outcomes.
    auto events = std::exchange(_earlyTerminalEvents, {});
    for (auto &item : events.recent) {
        if (item.id == session.callId) return std::move(item.event);
    }
    for (const auto &item : events.evicted) {
        if (item.id != session.callId) continue;
        if (item.reason) return *item.reason;
        return UnconfirmedTerminal{};
    }
    if (events.discardedWithoutTime ||
        (events.discardedThroughMs > 0 && session.createdAtMs <= events.discardedThroughMs)) {
        return UnconfirmedTerminal{};
    }
    return {};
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

void CallInviteController::handleCallHandledElsewhereEvent(
    const QString &callId,
    const QString &action,
    const QString &handledSessionId) {
    Q_UNUSED(action);
    if (callId.isEmpty() || _state != CallControllerState::IncomingRinging ||
        !_activeCall || _activeCall->callId != callId) {
        return;
    }
    if (!handledSessionId.isEmpty() && !_session.currentSessionId().isEmpty() &&
        handledSessionId == _session.currentSessionId()) {
        return;
    }
    transitionToIdle(callId, CallEndReason::Dismissed);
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
    _earlyTerminalEvents = {};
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
    _earlyTerminalEvents = {};
    _ringtone.stop();
    stopCountdown();
    _entryReservation.reset();
    _activeCall.reset();
    _state = CallControllerState::Idle;
    const QPointer<CallInviteController> self(this);
    emit stateChanged(_state, std::nullopt);
    if (self) emit self->callEnded(endedId, reason);
}

void CallInviteController::startCountdown(int timeoutMs) {
    const int effectiveMs = timeoutMs > 0 ? timeoutMs : kDefaultRingTimeoutMs;
    _countdownDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(effectiveMs);
    _countdownTimer.start();
    emit countdownTick(remainingSeconds());
}

void CallInviteController::stopCountdown() {
    _countdownTimer.stop();
    _countdownDeadline.reset();
}

MediaPreferences resolveCallJoinMediaPreferences(const MediaPreferences &userDefaults,
                                                 const CallJoinHandoff &handoff) {
    if (handoff.session.mode == CallMode::MeetingInvite) {
        return userDefaults;
    }
    auto resolved = userDefaults;
    resolved.enableMicrophone = true;
    resolved.enableVideo = !handoff.audioOnly;
    return resolved;
}

} // namespace OpenMeeting
