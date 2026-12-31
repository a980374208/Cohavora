// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <QtCore/QCoreApplication>
#include "src/core/meeting_chat_store.h"
#include "src/core/danmaku/danmaku_session_controller.h"
#include "src/core/detail/meeting_coordinator_internal.h"
#include "src/core/moderation/meeting_moderation_codec.h"
#include "src/ui/meeting_log_console.h"
#include "src/telemetry/log_redaction.h"
#include "src/telemetry/diagnostic_pipeline.h"

#include <QtCore/QDateTime>
#include <QtCore/QPointer>

#include <algorithm>
#include <exception>
#include <set>
#include <string_view>
#include <utility>

namespace OpenMeeting {
using namespace mc_detail;

namespace {

std::vector<uint8_t> ToBytes(std::string_view text) {
    return std::vector<uint8_t>(text.begin(), text.end());
}

cohavora::chat::ParticipantIdentityKey ToCoreParticipantKey(const livekit::ParticipantKey &key) {
    cohavora::chat::ParticipantIdentityKey out;
    out.native_room_generation = key.native_room_generation;
    out.incarnation = key.incarnation;
    out.sid = key.sid;
    out.identity = key.identity;
    return out;
}

livekit::ParticipantKey FromCoreParticipantKey(const cohavora::chat::ParticipantIdentityKey &key) {
    livekit::ParticipantKey out;
    out.native_room_generation = key.native_room_generation;
    out.incarnation = key.incarnation;
    out.sid = key.sid;
    out.identity = key.identity;
    return out;
}

QString InboundFailureReason(cohavora::chat::InboundFailureCode code) {
    using Code = cohavora::chat::InboundFailureCode;
    switch (code) {
    case Code::MissingOrInvalidHash:
        return QCoreApplication::translate("MeetingUI", "The received file hash is missing or invalid.");
    case Code::DecodeError:
    case Code::SizeMismatch:
        return QCoreApplication::translate("MeetingUI", "The received file is incomplete. Ask the sender to send it again.");
    case Code::HashMismatch:
        return QCoreApplication::translate("MeetingUI", "The received file failed SHA-256 verification. Ask the sender to send it again.");
    case Code::Unavailable:
        return QCoreApplication::translate("MeetingUI", "File recovery is unavailable. Ask the sender to send it again.");
    case Code::Timeout:
        return QCoreApplication::translate("MeetingUI", "File recovery timed out. Ask the sender to send it again.");
    case Code::SenderLeft:
        return QCoreApplication::translate("MeetingUI", "The sender has left the meeting");
    case Code::Cancelled:
        return QCoreApplication::translate("MeetingUI", "Transfer cancelled");
    case Code::EncryptionChanged:
        return QCoreApplication::translate("MeetingUI", "Encryption changed; send the file again");
    case Code::None:
    case Code::InvalidPacket:
        break;
    }
    return QCoreApplication::translate("MeetingUI", "File transfer failed.");
}

void EmitChatSendTerminal(livekit::diagnostic::Context context,
                          livekit::diagnostic::Outcome outcome,
                          std::uint64_t bytes) noexcept {
    livekit::diagnostic::Event event;
    event.kind = livekit::diagnostic::EventKind::ChatSendTerminal;
    event.thread_role = livekit::diagnostic::ThreadRole::Ui;
    event.context = context;
    event.chat_kind = livekit::diagnostic::ChatKind::Text;
    event.outcome = outcome;
    event.bytes = bytes;
    livekit::diagnostic::EmitBusinessEvent(event);
}

} // namespace

void MeetingCoordinator::sendNotifyData(const openmeeting::meeting::NotifyMeetingData &data, bool reliable) {
    if (!_room || _state != MeetingState::InMeeting) return;
    std::string bytes;
    if (!data.SerializeToString(&bytes)) return;
    _room->PublishData(ToBytes(bytes), reliable);
}

int64_t MeetingCoordinator::nextSequenceNumber() {
    int64_t now = QDateTime::currentMSecsSinceEpoch() * 1000;
    int64_t previous = _msgSequenceCounter.load(std::memory_order_relaxed);
    for (;;) {
        const auto next = (std::max)(now, previous + 1);
        if (_msgSequenceCounter.compare_exchange_weak(previous, next, std::memory_order_relaxed)) return next;
    }
}

QString MeetingCoordinator::chatAccountScopeKey() const {
    return MeetingChatStore::accountScopeKey(
        _sessionManager.isLoggedIn(),
        _sessionManager.userId(),
        _sessionManager.serverBaseUrl());
}

void MeetingCoordinator::sendChatMessage(
    const QString &content,
    const QString &messageId,
    int64_t seq,
    const QString &recipientIdentity) {
    if (content.isEmpty()) return;
    if (!_room || _state != MeetingState::InMeeting) {
        EmitChatSendTerminal(diagnosticContext(), livekit::diagnostic::Outcome::Failure,
                             static_cast<std::uint64_t>(content.toUtf8().size()));
        if (!messageId.isEmpty()) {
            emit chatMessageSendFailed(messageId, QCoreApplication::translate("MeetingUI", "Not connected to a meeting room"));
        }
        return;
    }
    if (seq <= 0) {
        seq = nextSequenceNumber();
    }

    const QString target = recipientIdentity.trimmed();
    const std::string targetUtf8 = target.toStdString();
    const std::string json = cohavora::chat::BuildChatTextJson(
        messageId.toStdString(),
        content.toStdString(),
        seq,
        !targetUtf8.empty(),
        targetUtf8);
    std::vector<std::string> destinations;
    if (!targetUtf8.empty()) {
        destinations.push_back(targetUtf8);
    }

    try {
        const bool ok = _room->PublishData(ToBytes(json), true, destinations, "chat");
        EmitChatSendTerminal(diagnosticContext(), ok
            ? livekit::diagnostic::Outcome::Success
            : livekit::diagnostic::Outcome::Failure,
            static_cast<std::uint64_t>(content.toUtf8().size()));
        if (ok) {
            if (targetUtf8.empty() && _collaboration.danmaku) {
                _collaboration.danmaku->OnLocalPublicChat(
                    messageId.toStdString(),
                    content.toStdString());
            }
            if (!messageId.isEmpty()) {
                _sessionUiGate->Post([messageId](MeetingCoordinator* self) {
                    emit self->chatMessageSendProgress(messageId, 100);
                    emit self->chatMessageSendSuccess(messageId);
                });
            }
        } else {
            if (!messageId.isEmpty()) {
                emit chatMessageSendFailed(messageId, QCoreApplication::translate("MeetingUI", "Data channel congested. Send failed."));
            }
        }
    } catch (const std::exception &) {
        EmitChatSendTerminal(diagnosticContext(), livekit::diagnostic::Outcome::Failure,
                             static_cast<std::uint64_t>(content.toUtf8().size()));
        if (!messageId.isEmpty()) {
            emit chatMessageSendFailed(
                messageId,
                QString::fromStdString(
                    livekit::secure_log::ExceptionSummary("chat_send")));
        }
    } catch (...) {
        EmitChatSendTerminal(diagnosticContext(), livekit::diagnostic::Outcome::Failure,
                             static_cast<std::uint64_t>(content.toUtf8().size()));
        if (!messageId.isEmpty()) {
            emit chatMessageSendFailed(messageId, QCoreApplication::translate("MeetingUI", "An unknown error occurred while sending"));
        }
    }
}

bool MeetingCoordinator::recallChatMessage(const QString &messageId, const QString &recipientIdentity,
                                           const QString &localAttachmentId) {
    const QString cleanId = messageId.trimmed();
    if (cleanId.isEmpty() || _pendingEncryptionRecovery || !_room || _state != MeetingState::InMeeting) {
        return false;
    }
    const QString target = recipientIdentity.trimmed();
    const std::string targetUtf8 = target.toStdString();
    const std::string json = cohavora::chat::BuildChatRecallJson(
        cleanId.toStdString(),
        !targetUtf8.empty(),
        targetUtf8);
    std::vector<std::string> destinations;
    if (!targetUtf8.empty()) {
        destinations.push_back(targetUtf8);
    }
    // Only the interoperable attachment-seq/<seq> goes on the wire. Freeze the local
    // queue's attempt before PublishData can synchronously trigger a new send.
    const auto wireId = _attachments.outbound.ResolveRecallTransferId(localAttachmentId.toStdString(), targetUtf8);
    QPointer<MeetingCoordinator> owner(this);
    const auto generation = _nextSessionGeneration;
    const auto room = _room;
    try {
        if (!room->PublishData(ToBytes(json), true, destinations, "chat")) return false;
        if (wireId && owner && owner->isCurrentSessionGenerationOnUiThread(generation)) {
            owner->_attachments.outbound.RecallByTransferId(*wireId);
            owner->_attachments.privateRecipients.erase(*wireId);
        }
        return true;
    } catch (...) {
        return false;
    }
}

void MeetingCoordinator::sendChatMediaMessage(
    const QString &messageId,
    const QString &mediaType,
    const QString &fileName,
    const QByteArray &data,
    int64_t seq,
    const QString &recipientIdentity) {
    _attachments.send(messageId, mediaType, fileName, data, seq, recipientIdentity);
}

void MeetingCoordinator::AttachmentTransfers::initialize() {
    sendTimer = new QTimer(&meeting);
    QObject::connect(sendTimer, &QTimer::timeout, &meeting, [this] { dispatchNext(); });
    auto *recovery = new QTimer(&meeting);
    QObject::connect(recovery, &QTimer::timeout, &meeting, [this] { recover(); });
    recovery->start(1000);
}

void MeetingCoordinator::AttachmentTransfers::scheduleSend() {
    if (!outbound.empty() && !sendTimer->isActive()) sendTimer->start(20);
}

std::vector<cohavora::chat::OutboundCancelledItem>
MeetingCoordinator::AttachmentTransfers::retireOutbound() {
    sendTimer->stop();
    replaySenders.clear();
    privateRecipients.clear();
    return outbound.ClearAll();
}

void MeetingCoordinator::AttachmentTransfers::retirePrivate(const std::string &transferId) {
    const auto recipient = privateRecipients.find(transferId);
    if (recipient == privateRecipients.end()) return;
    const auto cancelled = outbound.RecallByTransferId(transferId);
    const bool pending = recipient->second.cacheUntil == 0;
    const auto identity = std::move(recipient->second.key.identity);
    privateRecipients.erase(recipient);
    if (!pending || !cancelled) return;

    EmitTransferTerminal(meeting.diagnosticContext(), QString::fromStdString(cancelled->media_type),
        livekit::diagnostic::TransferDirection::Send, livekit::diagnostic::Outcome::Failure,
        static_cast<std::uint64_t>((std::max)(std::int64_t{0}, cancelled->total_size)));
    // Peer retirement runs inside roster mutation. Deliver failure after that mutation,
    // unless the user already retried the same message against a new recipient.
    if (cancelled->message_id.empty()) return;
    meeting._sessionUiGate->Post([generation = meeting._nextSessionGeneration, identity,
                                  id = cancelled->message_id](MeetingCoordinator *self) {
        if (!self->isCurrentSessionGenerationOnUiThread(generation) ||
            self->_attachments.outbound.ResolveRecallTransferId(id, identity)) return;
        emit self->chatMessageSendFailed(QString::fromStdString(id),
            QCoreApplication::translate("MeetingUI", "The recipient has left the meeting"));
    });
}

void MeetingCoordinator::AttachmentTransfers::pruneCache(qint64 now) {
    outbound.PruneCache(now);
    std::erase_if(privateRecipients, [&](const auto &item) {
        const auto expiry = item.second.cacheUntil;
        return expiry && (expiry <= now || !outbound.cacheCount());
    });
    // Shared cache eviction may also be size-based. Keep at most one binding per
    // possible queued or cached transfer and evict the oldest cached attempt first.
    while (privateRecipients.size() > outbound.pendingCount() + outbound.cacheCount()) {
        auto oldest = privateRecipients.end();
        for (auto it = privateRecipients.begin(); it != privateRecipients.end(); ++it) {
            if (!it->second.cacheUntil) continue;
            if (oldest == privateRecipients.end() || it->second.cacheUntil < oldest->second.cacheUntil)
                oldest = it;
        }
        if (oldest == privateRecipients.end()) break;
        retirePrivate(oldest->first);
    }
}

std::vector<QString> MeetingCoordinator::AttachmentTransfers::retireInbound() {
    std::vector<QString> pending;
    for (const auto &[id, entry] : inbound) {
        if (!entry.second) pending.push_back(id);
    }
    inbound.clear();
    return pending;
}

bool MeetingCoordinator::AttachmentTransfers::matches(
    const QString &uiId, const InboundTransferKey &key, bool terminal) const {
    const auto it = inbound.find(uiId);
    return it != inbound.end() && it->second.second == terminal &&
        !(it->second.first < key) && !(key < it->second.first);
}

void MeetingCoordinator::AttachmentTransfers::send(
    const QString &messageId,
    const QString &mediaType,
    const QString &fileName,
    const QByteArray &data,
    int64_t seq,
    const QString &recipientIdentity) {
    if (meeting._pendingEncryptionRecovery) {
        emit meeting.chatMessageSendFailed(messageId, tr("Encryption recovery in progress; send the file again"));
        return;
    }
    if (data.isEmpty()) {
        EmitTransferTerminal(meeting.diagnosticContext(), mediaType,
            livekit::diagnostic::TransferDirection::Send,
            livekit::diagnostic::Outcome::Failure, 0);
        if (!messageId.isEmpty()) {
            emit meeting.chatMessageSendFailed(messageId, QCoreApplication::translate("MeetingUI", "No data to send"));
        }
        return;
    }
    if (!meeting._room || meeting._state != MeetingState::InMeeting) {
        EmitTransferTerminal(meeting.diagnosticContext(), mediaType,
            livekit::diagnostic::TransferDirection::Send,
            livekit::diagnostic::Outcome::Failure,
            static_cast<std::uint64_t>(data.size()));
        if (!messageId.isEmpty()) {
            emit meeting.chatMessageSendFailed(messageId, QCoreApplication::translate("MeetingUI", "Not connected to a meeting room"));
        }
        return;
    }
    if (seq <= 0) {
        seq = meeting.nextSequenceNumber();
    }

    const QString target = recipientIdentity.trimmed();
    const std::string targetUtf8 = target.toStdString();
    std::vector<std::string> destinations;
    std::set<std::string> authorizedRecipients;
    livekit::ParticipantKey recipientKey;
    livekit::ParticipantTicket recipientTicket;
    if (!targetUtf8.empty()) {
        const auto peer = meeting._roster.participants.find(target);
        if (peer == meeting._roster.participants.end() || peer->second.isLocal ||
            peer->second.participantKey.identity != targetUtf8 || peer->second.participantKey.sid.empty() ||
            !livekit::IsParticipantTicketActive(peer->second.participantTicket, peer->second.participantKey)) {
            EmitTransferTerminal(meeting.diagnosticContext(), mediaType,
                livekit::diagnostic::TransferDirection::Send, livekit::diagnostic::Outcome::Failure,
                static_cast<std::uint64_t>(data.size()));
            if (!messageId.isEmpty()) emit meeting.chatMessageSendFailed(messageId,
                QCoreApplication::translate("MeetingUI", "The recipient has left the meeting"));
            return;
        }
        recipientKey = peer->second.participantKey;
        recipientTicket = peer->second.participantTicket;
        destinations.push_back(targetUtf8);
        authorizedRecipients.insert(targetUtf8);
    } else {
        for (const auto &[identity, participant] : meeting._roster.participants) {
            if (!participant.isLocal && !identity.isEmpty() &&
                livekit::IsParticipantTicketActive(participant.participantTicket, participant.participantKey)) {
                authorizedRecipients.insert(identity.toStdString());
            }
        }
    }

    const auto nowMs = QDateTime::currentMSecsSinceEpoch();
    const auto enq = outbound.Enqueue(
        messageId.toStdString(),
        mediaType.toStdString(),
        fileName.toStdString(),
        reinterpret_cast<const std::uint8_t *>(data.constData()),
        static_cast<std::size_t>(data.size()),
        seq,
        targetUtf8,
        std::move(authorizedRecipients),
        nowMs);
    if (!enq.accepted) {
        EmitTransferTerminal(meeting.diagnosticContext(), mediaType,
            livekit::diagnostic::TransferDirection::Send,
            livekit::diagnostic::Outcome::Failure,
            static_cast<std::uint64_t>(data.size()));
        if (!messageId.isEmpty()) {
            emit meeting.chatMessageSendFailed(
                messageId,
                enq.error_code == "queue_full"
                    ? QCoreApplication::translate("MeetingUI", "Attachment queue is full. Try again later.")
                    : QCoreApplication::translate("MeetingUI", "Attachment exceeds size limit or is invalid."));
        }
        return;
    }
    if (!targetUtf8.empty()) {
        privateRecipients.emplace(enq.transfer_id, PrivateRecipient{recipientKey});
        // Encoding can outlast the participant ticket. Even the start packet contains private metadata.
        const auto native = meeting._room->remote_participant(recipientKey.identity);
        if (!native || native->sid() != recipientKey.sid ||
            !livekit::IsParticipantTicketActive(recipientTicket, recipientKey)) {
            retirePrivate(enq.transfer_id);
            return;
        }
    }
    QPointer<MeetingCoordinator> owner(&meeting);
    const auto room = meeting._room;
    try {
        room->PublishData(ToBytes(enq.start_packet_json), true, destinations, "chat");
    } catch (...) {
        // First chunk still establishes receiver state if start packet drops.
    }
    if (owner && owner->_room == room) scheduleSend();
}

void MeetingCoordinator::AttachmentTransfers::dispatchNext() {
    if (dispatching) return;
    QPointer<MeetingCoordinator> owner(&meeting);
    dispatching = true;
    struct DispatchReset {
        QPointer<MeetingCoordinator> owner;
        ~DispatchReset() {
            if (owner) owner->_attachments.dispatching = false;
        }
    } dispatchReset{owner};

    const auto room = meeting._room;
    const auto generation = meeting._nextSessionGeneration;
    if (room && (meeting._state == MeetingState::Reconnecting ||
                 meeting._sessionLifecycle.snapshot().reconnect_pending)) return;
    if (outbound.empty()) {
        replaySenders.clear();
        sendTimer->stop();
        return;
    }
    if (!room || meeting._state != MeetingState::InMeeting) {
        for (const auto &task : retireOutbound()) {
            EmitTransferTerminal(meeting.diagnosticContext(), QString::fromStdString(task.media_type),
                livekit::diagnostic::TransferDirection::Send,
                livekit::diagnostic::Outcome::Failure,
                static_cast<std::uint64_t>((std::max)(std::int64_t{0}, task.total_size)));
            if (!task.message_id.empty()) {
                emit meeting.chatMessageSendFailed(
                    QString::fromStdString(task.message_id),
                    QCoreApplication::translate("MeetingUI", "Network disconnected"));
                if (!owner || owner->_nextSessionGeneration != generation) return;
            }
        }
        return;
    }

    std::set<std::string> activePeers;
    for (auto it = replaySenders.begin(); it != replaySenders.end();) {
        if (!meeting.isSenderContextCurrentOnUiThread(it->second)) {
            outbound.ClearPeerReplays(it->first);
            it = replaySenders.erase(it);
        } else {
            activePeers.insert(it->first);
            ++it;
        }
    }

    const auto now = QDateTime::currentMSecsSinceEpoch();
    const auto step = outbound.PollNextPacket(now, room->GetDataChannelBufferedAmount(true), activePeers);
    using Action = cohavora::chat::OutboundSendStep::Action;
    if (step.action == Action::Idle || step.action == Action::WaitBackpressure) return;

    const bool primary = step.action == Action::SendPrimaryPacket;
    if (const auto binding = privateRecipients.find(step.transfer_id); binding != privateRecipients.end()) {
        const auto &key = binding->second.key;
        const auto peer = meeting._roster.participants.find(QString::fromStdString(key.identity));
        const auto native = room->remote_participant(key.identity);
        if (!native || native->sid() != key.sid) {
            retirePrivate(step.transfer_id);
            return;
        }
        if (peer == meeting._roster.participants.end() || peer->second.participantKey != key ||
            !livekit::IsParticipantTicketActive(peer->second.participantTicket, key)) {
            // A full restart may install the same PA in Room before its new ticket reaches the UI.
            return;
        }
    }
    const auto current = [&] {
        return owner && owner->isCurrentSessionGenerationOnUiThread(generation) && owner->_room == room &&
            (!primary || owner->_attachments.outbound.HasPendingPrimaryCommit(step.transfer_id));
    };
    bool accepted = false;
    QString failure;
    try {
        accepted = room->PublishData(ToBytes(step.packet_json), true, step.destinations, "chat");
    } catch (const std::exception &) {
        failure = QString::fromStdString(livekit::secure_log::ExceptionSummary("data_packet_send"));
    } catch (...) {
        failure = QCoreApplication::translate("MeetingUI", "An unknown error occurred while delivering the packet");
    }
    // PublishData and progress signals can synchronously cancel, replace the session, or destroy us.
    if (!current()) return;
    if (!primary) {
        if (accepted) outbound.MarkCurrentPacketSent(now);
        return;
    }

    const QString msgId = QString::fromStdString(step.message_id);
    const QString mediaType = QString::fromStdString(step.media_type);
    if (!failure.isEmpty()) {
        outbound.RecallByTransferId(step.transfer_id);
        privateRecipients.erase(step.transfer_id);
        EmitTransferTerminal(meeting.diagnosticContext(), mediaType,
            livekit::diagnostic::TransferDirection::Send,
            livekit::diagnostic::Outcome::Failure,
            static_cast<std::uint64_t>((std::max)(std::int64_t{0}, step.total_size)));
        if (!msgId.isEmpty()) emit meeting.chatMessageSendFailed(msgId, failure);
        return;
    }
    if (!accepted) return;
    if (!step.completed) outbound.MarkCurrentPacketSent(now);
    if (!msgId.isEmpty()) emit meeting.chatMessageSendProgress(msgId, step.progress);
    if (!step.completed || !current()) return;

    const auto committedAt = QDateTime::currentMSecsSinceEpoch();
    outbound.MarkCurrentPacketSent(committedAt);
    if (auto bound = privateRecipients.find(step.transfer_id); bound != privateRecipients.end())
        bound->second.cacheUntil = committedAt + cohavora::chat::kRecoveryCacheLifetimeMs;
    if (privateRecipients.size() > outbound.pendingCount() + outbound.cacheCount()) pruneCache(committedAt);
    EmitTransferTerminal(meeting.diagnosticContext(), mediaType,
        livekit::diagnostic::TransferDirection::Send,
        livekit::diagnostic::Outcome::Success,
        static_cast<std::uint64_t>((std::max)(std::int64_t{0}, step.total_size)));
    if (!msgId.isEmpty()) emit meeting.chatMessageSendSuccess(msgId);
}

void MeetingCoordinator::AttachmentTransfers::resume(
    const cohavora::chat::ParsedChatPacket &packet,
    const livekit::SenderContext &sender) {
    if (!meeting._room || meeting._state != MeetingState::InMeeting || meeting._pendingEncryptionRecovery ||
        sender.origin != livekit::SenderOrigin::Remote || sender.key.identity.empty() ||
        !meeting.isSenderContextCurrentOnUiThread(sender)) {
        return;
    }

    if (const auto binding = privateRecipients.find(packet.transfer_id); binding != privateRecipients.end()) {
        if (binding->second.key.identity != sender.key.identity) return;
        if (binding->second.key != sender.key) {
            retirePrivate(packet.transfer_id);
            return;
        }
    }
    if (const auto existingSender = replaySenders.find(sender.key.identity);
        existingSender != replaySenders.end() &&
        existingSender->second.key != sender.key) {
        outbound.ClearPeerReplays(sender.key.identity);
    }

    const auto now = QDateTime::currentMSecsSinceEpoch();
    const auto res = outbound.HandleResumeRequest(sender.key.identity, packet, now);
    if (res.emit_unavailable) {
        try {
            meeting._room->PublishData(
                ToBytes(res.unavailable_packet_json),
                true,
                {res.destination_identity},
                "chat");
        } catch (...) {}
        return;
    }
    if (res.queued_replay) {
        replaySenders[sender.key.identity] = sender;
        scheduleSend();
    }
}

void MeetingCoordinator::enqueueDataReceived(const std::shared_ptr<MeetingSessionRuntime> &session,
                                             const std::vector<uint8_t> &data,
                                             const livekit::SenderContext &sender) {
    if (!session || !_sessionRunning.load(std::memory_order_acquire)) {
        return;
    }

    session->post([gate = _sessionUiGate, session, data, sender]() {
        handleDataReceivedOnSessionStrand(gate, session, data, sender);
    });
}

bool MeetingCoordinator::cancelChatMediaMessage(const QString &messageId) {
    return _attachments.cancelSend(messageId);
}

bool MeetingCoordinator::AttachmentTransfers::cancelSend(const QString &messageId) {
    if (messageId.isEmpty()) return false;
    const auto cancelled = outbound.CancelById(messageId.toStdString());
    if (!cancelled) {
        return false;
    }
    privateRecipients.erase(cancelled->transfer_id);
    EmitTransferTerminal(meeting.diagnosticContext(), QString::fromStdString(cancelled->media_type),
        livekit::diagnostic::TransferDirection::Send,
        livekit::diagnostic::Outcome::Cancelled,
        static_cast<std::uint64_t>((std::max)(std::int64_t{0}, cancelled->total_size)));
    emit meeting.chatMessageSendFailed(QString::fromStdString(cancelled->message_id), QCoreApplication::translate("MeetingUI", "Transfer cancelled"));
    return true;
}

void MeetingCoordinator::AttachmentTransfers::postInboundFailureToUi(
    const std::shared_ptr<QtCallbackGate<MeetingCoordinator>> &gate,
    uint64_t generation,
    const InboundTransferKey &key,
    const QString &uiId,
    const QString &mediaType,
    qint64 size,
    const QString &reason) {
    gate->Post([generation, key, uiId, mediaType, size, reason](MeetingCoordinator *self) {
        if (!self->isCurrentSessionGenerationOnUiThread(generation)) return;
        if (!self->_attachments.matches(uiId, key)) return;
        self->_attachments.inbound.erase(uiId);
        EmitTransferTerminal(self->diagnosticContext(), mediaType,
            livekit::diagnostic::TransferDirection::Receive,
            livekit::diagnostic::Outcome::Failure,
            static_cast<std::uint64_t>((std::max)(qint64{0}, size)));
        emit self->chatMediaReceivingFailed(uiId, reason);
    });
}

void MeetingCoordinator::cancelChatMediaReceiving(const QString &uiTransferId) {
    _attachments.cancelReceive(uiTransferId);
}

void MeetingCoordinator::AttachmentTransfers::cancelReceive(const QString &uiId) {
    const auto session = meeting._sessionRuntime;
    if (!session || !meeting._sessionRunning || uiId.isEmpty()) return;
    const auto it = inbound.find(uiId);
    if (it == inbound.end() || it->second.second) return;

    // Retain a terminal receipt until the strand has drained prior start/restore events.
    // The stable UI id follows this transfer across a same-sender reconnect.
    const auto key = it->second.first;
    it->second.second = true;
    const bool posted = session->post([gate = meeting._sessionUiGate, session, uiId, key] {
        if (!session->acceptsDataOnStrand()) return;
        const auto cancelled = session->inboundAssemblerOnStrand().CancelTransfer(
            uiId.toStdString(), QDateTime::currentMSecsSinceEpoch());
        if (cancelled.status == cohavora::chat::InboundStatus::Failed)
            session->inboundTransferTicketsOnStrand().erase(cancelled.key);
        gate->Post([generation = session->generation(), uiId, key](MeetingCoordinator *self) {
            if (self->isCurrentSessionGenerationOnUiThread(generation) &&
                self->_attachments.matches(uiId, key, true)) self->_attachments.inbound.erase(uiId);
        });
    });
    if (!posted) inbound.erase(it);
    EmitTransferTerminal(meeting.diagnosticContext(), {},
        livekit::diagnostic::TransferDirection::Receive, livekit::diagnostic::Outcome::Cancelled, 0);
    emit meeting.chatMediaReceivingFailed(uiId, InboundFailureReason(cohavora::chat::InboundFailureCode::Cancelled));
}

void MeetingCoordinator::AttachmentTransfers::restorePeer(
    const livekit::ParticipantKey &participantKey, const livekit::ParticipantTicket &ticket) {
    const auto session = meeting._sessionRuntime;
    const auto previous = meeting._roster.recoveryPeer(participantKey);
    for (auto it = privateRecipients.begin(); it != privateRecipients.end();) {
        auto current = it++;
        auto &key = current->second.key;
        if (key.identity != participantKey.identity || key == participantKey) continue;
        if (previous && key == *previous) key = participantKey;
        else retirePrivate(current->first);
    }
    if (!session || !meeting._sessionRunning || !previous) return;
    session->post([gate = meeting._sessionUiGate, session, participantKey, ticket, previousKey = *previous] {
        if (!session->acceptsDataOnStrand() ||
            !livekit::IsParticipantTicketActive(ticket, participantKey)) return;
        const auto now = QDateTime::currentMSecsSinceEpoch();
        const auto restored = session->inboundAssemblerOnStrand().RestoreParticipantTransfers(
            ToCoreParticipantKey(previousKey),
            ToCoreParticipantKey(participantKey),
            now);
        auto &tickets = session->inboundTransferTicketsOnStrand();
        for (const auto &item : restored) {
            tickets.erase(item.previous_key);
            tickets[item.key] = ticket;
            const InboundTransferKey oldKey = item.previous_key;
            const InboundTransferKey newKey = item.key;
            const QString uiId = QString::fromStdString(item.ui_transfer_id);
            const QString senderIdentity = QString::fromStdString(item.sender_identity);
            const QString senderName = QString::fromStdString(item.sender_name);
            const QString mediaType = QString::fromStdString(item.media_type);
            const QString fileName = QString::fromStdString(item.file_name);
            const qint64 totalSize = item.total_size;
            const int64_t seq = item.seq;
            const bool isPrivate = item.is_private;
            const QString recipientIdentity = QString::fromStdString(item.recipient_identity);
            gate->Post([generation = session->generation(), oldKey, newKey, uiId,
                        participantKey, ticket, senderIdentity, senderName, mediaType,
                        fileName, totalSize, seq, isPrivate, recipientIdentity](MeetingCoordinator *self) {
                if (!self->isCurrentSessionGenerationOnUiThread(generation) ||
                    self->_pendingEncryptionRecovery ||
                    !self->_roster.contains(senderIdentity, participantKey) ||
                    !livekit::IsParticipantTicketActive(ticket, participantKey)) return;
                auto &receipts = self->_attachments;
                if (receipts.matches(uiId, oldKey)) {
                    receipts.inbound.at(uiId).first = newKey;
                } else if (!receipts.inbound.count(uiId)) {
                    receipts.inbound[uiId] = {newKey, false};
                    QPointer<MeetingCoordinator> owner(self);
                    emit self->chatMediaReceivingStarted(uiId, senderIdentity, senderName,
                        mediaType, fileName, totalSize, seq, isPrivate, recipientIdentity);
                    if (!owner || !owner->isCurrentSessionGenerationOnUiThread(generation)) return;
                }
                if (receipts.matches(uiId, newKey)) receipts.recover(true);
            });
        }
    });
}

void MeetingCoordinator::AttachmentTransfers::recover(bool force) {
    const auto now = QDateTime::currentMSecsSinceEpoch();
    pruneCache(now);
    const auto session = meeting._sessionRuntime;
    if (!session || !meeting._room || !meeting._sessionRunning || meeting._pendingEncryptionRecovery ||
        (!force && (meeting._state != MeetingState::InMeeting || meeting._sessionLifecycle.snapshot().reconnect_pending)) ||
        (force && meeting._state != MeetingState::InMeeting && meeting._state != MeetingState::Reconnecting)) return;
    std::map<std::string, std::string> nativePeers;
    for (const auto &[_, participant] : meeting._room->remote_participants()) {
        if (participant) nativePeers[participant->identity()] = participant->sid();
    }
    if (force) {
        for (auto it = privateRecipients.begin(); it != privateRecipients.end();) {
            const auto current = it++;
            const auto &key = current->second.key;
            const auto native = nativePeers.find(key.identity);
            if (native == nativePeers.end() || native->second != key.sid) retirePrivate(current->first);
        }
    }
    session->post([gate = meeting._sessionUiGate, session, force, now, nativePeers = std::move(nativePeers)] {
        if (!session->acceptsDataOnStrand()) return;
        auto &assembler = session->inboundAssemblerOnStrand();
        auto &tickets = session->inboundTransferTicketsOnStrand();
        const auto tickResult = assembler.TickRecovery(
            now,
            force,
            nativePeers,
            {},
            [&](const InboundTransferKey &key,
                const cohavora::chat::ParticipantIdentityKey &senderKey) {
                const auto tIt = tickets.find(key);
                return tIt != tickets.end() &&
                    livekit::IsParticipantTicketActive(tIt->second, FromCoreParticipantKey(senderKey));
            });
        for (const auto &fail : tickResult.failures) {
            tickets.erase(fail.key);
            postInboundFailureToUi(
                gate,
                session->generation(),
                fail.key,
                QString::fromStdString(fail.ui_transfer_id),
                QString::fromStdString(fail.media_type),
                fail.total_size,
                InboundFailureReason(fail.failure_code));
        }
        for (const auto &req : tickResult.resume_requests) {
            const auto tIt = tickets.find(req.key);
            if (tIt == tickets.end()) continue;
            const livekit::ParticipantTicket ticket = tIt->second;
            const livekit::ParticipantKey senderKey = FromCoreParticipantKey(req.sender_key);
            const QString uiId = QString::fromStdString(req.ui_transfer_id);
            const InboundTransferKey key = req.key;
            std::vector<uint8_t> payload = ToBytes(req.request_json);
            gate->Post([generation = session->generation(), key, uiId, senderKey, ticket,
                        payload = std::move(payload)](MeetingCoordinator *self) {
                if (!self->isCurrentSessionGenerationOnUiThread(generation) || !self->_room ||
                    self->_state != MeetingState::InMeeting || self->_pendingEncryptionRecovery ||
                    !livekit::IsParticipantTicketActive(ticket, senderKey)) return;
                if (!self->_attachments.matches(uiId, key) ||
                    !self->_roster.contains(QString::fromStdString(senderKey.identity), senderKey)) return;
                try { self->_room->PublishData(payload, true, {senderKey.identity}, "chat"); }
                catch (...) { /* Retried by the recovery timer. */ }
            });
        }
    });
}

void MeetingCoordinator::AttachmentTransfers::retirePeer(
    const livekit::ParticipantKey &participantKey) {
    for (auto it = privateRecipients.begin(); it != privateRecipients.end();) {
        const auto current = it++;
        if (current->second.key == participantKey) retirePrivate(current->first);
    }
    if (const auto replay = replaySenders.find(participantKey.identity);
        replay != replaySenders.end() && replay->second.key == participantKey) {
        outbound.ClearPeerReplays(participantKey.identity);
        replaySenders.erase(replay);
    }
    auto session = meeting._sessionRuntime;
    if (!session || !meeting._sessionRunning.load(std::memory_order_acquire)) {
        return;
    }
    const uint64_t sessionGeneration = session->generation();

    session->post([gate = meeting._sessionUiGate, session, sessionGeneration, participantKey]() {
        if (!session->acceptsDataOnStrand()) {
            return;
        }

        const auto cancelled = session->inboundAssemblerOnStrand().CancelParticipantTransfers(
            ToCoreParticipantKey(participantKey),
            QDateTime::currentMSecsSinceEpoch());
        auto &tickets = session->inboundTransferTicketsOnStrand();
        std::map<QString, std::pair<QString, std::uint64_t>> failedDetails;
        for (const auto &item : cancelled) {
            tickets.erase(item.key);
            failedDetails.emplace(
                QString::fromStdString(item.ui_transfer_id),
                std::make_pair(
                    QString::fromStdString(item.media_type),
                    static_cast<std::uint64_t>((std::max)(std::int64_t{0}, item.total_size))));
        }

        gate->Post([sessionGeneration, participantKey,
                    failedDetails = std::move(failedDetails)](MeetingCoordinator* self) mutable {
            if (!self->isCurrentSessionGenerationOnUiThread(sessionGeneration)) {
                return;
            }
            QPointer<MeetingCoordinator> owner(self);
            std::vector<QString> failedTransfers;
            for (auto it = self->_attachments.inbound.begin();
                 it != self->_attachments.inbound.end();) {
                if (it->second.first.native_room_generation == participantKey.native_room_generation &&
                    it->second.first.participant_incarnation == participantKey.incarnation &&
                    it->second.first.coordinator_session == sessionGeneration) {
                    if (!it->second.second) failedTransfers.push_back(it->first);
                    it = self->_attachments.inbound.erase(it);
                } else {
                    ++it;
                }
            }
            for (const auto &transferId : failedTransfers) {
                const auto detail = failedDetails.find(transferId);
                EmitTransferTerminal(owner->diagnosticContext(),
                    detail == failedDetails.end() ? QString{} : detail->second.first,
                    livekit::diagnostic::TransferDirection::Receive,
                    livekit::diagnostic::Outcome::Failure,
                    detail == failedDetails.end() ? 0 : detail->second.second);
                emit owner->chatMediaReceivingFailed(transferId, QCoreApplication::translate("MeetingUI", "The sender has left the meeting"));
                if (!owner || !owner->isCurrentSessionGenerationOnUiThread(sessionGeneration)) return;
            }
        });
    });
}

void MeetingCoordinator::AttachmentTransfers::applyPacketOnStrand(
    const std::shared_ptr<QtCallbackGate<MeetingCoordinator>> &gate,
    const std::shared_ptr<MeetingSessionRuntime> &session,
    const livekit::SenderContext &sender, const cohavora::chat::ParsedChatPacket &packet,
    const QString &id, const QString &name) {
    session->assertOnStrand();
    const auto sessionGeneration = session->generation();
    using Kind = cohavora::chat::ChatPacketKind;
    switch (packet.kind) {
    case Kind::MediaResume: {
        gate->Post([sessionGeneration, sender, packet](MeetingCoordinator *self) {
            if (self->isCurrentSessionGenerationOnUiThread(sessionGeneration)) {
                self->_attachments.resume(packet, sender);
            }
        });
        return;
    }
    case Kind::MediaUnavailable: {
        const auto now = QDateTime::currentMSecsSinceEpoch();
        const auto res = session->inboundAssemblerOnStrand().OnMediaUnavailable(
            sessionGeneration,
            sender.encryption_revision,
            ToCoreParticipantKey(sender.key),
            packet.transfer_id,
            now);
        if (res.status == cohavora::chat::InboundStatus::Failed) {
            session->inboundTransferTicketsOnStrand().erase(res.key);
            postInboundFailureToUi(
                gate,
                sessionGeneration,
                res.key,
                QString::fromStdString(res.ui_transfer_id),
                QString::fromStdString(res.media_type),
                res.total_size,
                InboundFailureReason(res.failure_code));
        }
        return;
    }
    case Kind::MediaStart:
    case Kind::MediaChunk: {
        const InboundTransferKey expectedKey{
            sessionGeneration,
            sender.key.native_room_generation,
            sender.key.incarnation,
            sender.encryption_revision,
            packet.transfer_id};
        auto &tickets = session->inboundTransferTicketsOnStrand();
        if (const auto tIt = tickets.find(expectedKey);
            tIt != tickets.end() && !livekit::IsParticipantTicketActive(tIt->second, sender.key)) {
            return;
        }
        const auto now = QDateTime::currentMSecsSinceEpoch();
        auto res = session->inboundAssemblerOnStrand().OnMediaPacket(
            sessionGeneration,
            sender.encryption_revision,
            ToCoreParticipantKey(sender.key),
            name.toStdString(),
            packet,
            now);
        using Status = cohavora::chat::InboundStatus;
        if (res.status == Status::Ignored) {
            return;
        }
        if (res.started_now) {
            tickets[res.key] = sender.ticket;
        }
        if (res.status == Status::Failed) {
            tickets.erase(res.key);
            const QString uiId = QString::fromStdString(res.ui_transfer_id);
            const QString mType = QString::fromStdString(res.media_type);
            const QString reason = InboundFailureReason(res.failure_code);
            if (!res.had_active_transfer) {
                const qint64 size = res.total_size;
                gate->Post([sessionGeneration, sender, uiId, mType, size, reason](MeetingCoordinator *self) {
                    if (!self->isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
                        !self->isSenderContextCurrentOnUiThread(sender)) return;
                    EmitTransferTerminal(self->diagnosticContext(), mType,
                        livekit::diagnostic::TransferDirection::Receive,
                        livekit::diagnostic::Outcome::Failure,
                        static_cast<std::uint64_t>((std::max)(qint64{0}, size)));
                    emit self->chatMediaReceivingFailed(uiId, reason);
                });
                return;
            }
            if (res.started_now) {
                const QString fName = QString::fromStdString(res.file_name);
                gate->Post([sessionGeneration, sender, transferKey = res.key, uiId,
                            id, name, mType, fName, totalSize = res.total_size,
                            seq = res.seq, isPrivate = res.is_private,
                            recipientId = QString::fromStdString(res.recipient_identity)](MeetingCoordinator *self) {
                    if (!self->isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
                        !self->isSenderContextCurrentOnUiThread(sender)) return;
                    if (self->_attachments.inbound.count(uiId)) return;
                    self->_attachments.inbound[uiId] = {transferKey, false};
                    emit self->chatMediaReceivingStarted(
                        uiId, id, name, mType, fName, totalSize, seq, isPrivate, recipientId);
                });
            }
            postInboundFailureToUi(gate, sessionGeneration, res.key, uiId, mType, res.total_size, reason);
            return;
        }

        const QString uiTransferId = QString::fromStdString(res.ui_transfer_id);
        const QString mType = QString::fromStdString(res.media_type);
        const QString fName = QString::fromStdString(res.file_name);
        const qint64 totalSize = res.total_size;
        const int64_t seq = res.seq;
        const bool isPrivateMedia = res.is_private;
        const QString recipientMediaId = QString::fromStdString(res.recipient_identity);
        const InboundTransferKey transferKey = res.key;

        // Ensure UI placeholder exists even if an earlier start event was revoked across reconnect.
        gate->Post([sessionGeneration, sender, transferKey, uiTransferId,
                    id, name, mType, fName, totalSize, seq, isPrivateMedia, recipientMediaId](MeetingCoordinator *self) {
            if (!self->isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
                !self->isSenderContextCurrentOnUiThread(sender)) return;
            if (self->_attachments.inbound.count(uiTransferId)) return;
            self->_attachments.inbound[uiTransferId] = {transferKey, false};
            emit self->chatMediaReceivingStarted(
                uiTransferId, id, name, mType, fName, totalSize, seq, isPrivateMedia, recipientMediaId);
        });

        if (res.status == Status::Started) {
            return;
        }

        if (res.status == Status::Progress) {
            const int progress = res.progress;
            gate->Post([sessionGeneration, sender, transferKey, uiTransferId, progress](MeetingCoordinator *self) {
                if (!self->isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
                    !self->isSenderContextCurrentOnUiThread(sender)) return;
                if (!self->_attachments.matches(uiTransferId, transferKey)) return;
                emit self->chatMediaReceivingProgress(uiTransferId, progress);
            });
            return;
        }

        // Status::Completed
        // Emit pre-completion 99% progress so UI/reentry observers see the
        // same Started -> Progress(99) -> Progress(100) -> Completed contract.
        gate->Post([sessionGeneration, sender, transferKey, uiTransferId](MeetingCoordinator *self) {
            if (!self->isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
                !self->isSenderContextCurrentOnUiThread(sender)) return;
            if (!self->_attachments.matches(uiTransferId, transferKey)) return;
            emit self->chatMediaReceivingProgress(uiTransferId, 99);
        });
        const QByteArray completeData(
            reinterpret_cast<const char *>(res.completed_bytes.data()),
            static_cast<int>(res.completed_bytes.size()));
        std::vector<std::uint8_t>{}.swap(res.completed_bytes);

        gate->Post([gate, weakSession = std::weak_ptr<MeetingSessionRuntime>(session),
                    sessionGeneration, sender, transferKey, uiTransferId,
                    id, name, mType, fName, completeData, isPrivateMedia](MeetingCoordinator *self) {
            QPointer<MeetingCoordinator> owner(self);
            auto valid = [&](bool terminal) {
                if (!owner || !owner->isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
                    !owner->isSenderContextCurrentOnUiThread(sender)) return false;
                return owner->_attachments.matches(uiTransferId, transferKey, terminal);
            };
            const auto retryDelivery = [&] {
                if (auto runtime = weakSession.lock()) {
                    runtime->post([runtime, transferKey] {
                        if (!runtime->acceptsDataOnStrand()) return;
                        runtime->inboundAssemblerOnStrand().ResetCompletionQueued(transferKey);
                    });
                }
            };
            if (!valid(false)) { retryDelivery(); return; }
            emit owner->chatMediaReceivingProgress(uiTransferId, 100);
            if (!valid(false)) { retryDelivery(); return; }
            owner->_attachments.inbound.at(uiTransferId).second = true;
            if (auto runtime = weakSession.lock()) {
                const bool committed = runtime->post([gate, runtime, transferKey, uiTransferId] {
                    if (!runtime->acceptsDataOnStrand()) return;
                    runtime->inboundTransferTicketsOnStrand().erase(transferKey);
                    runtime->inboundAssemblerOnStrand().CommitCompletedTransfer(
                        transferKey, QDateTime::currentMSecsSinceEpoch());
                    gate->Post([generation = runtime->generation(), transferKey, uiTransferId](MeetingCoordinator *current) {
                        if (!current->isCurrentSessionGenerationOnUiThread(generation)) return;
                        if (current->_attachments.matches(uiTransferId, transferKey, true))
                            current->_attachments.inbound.erase(uiTransferId);
                    });
                });
                if (!committed) {
                    if (owner->_attachments.matches(uiTransferId, transferKey, true))
                        owner->_attachments.inbound.erase(uiTransferId);
                }
            }
            EmitTransferTerminal(owner->diagnosticContext(), mType,
                livekit::diagnostic::TransferDirection::Receive, livekit::diagnostic::Outcome::Success,
                static_cast<std::uint64_t>(completeData.size()));
            emit owner->chatMediaReceivingCompleted(uiTransferId, id, name, mType, fName, completeData);
            if (isPrivateMedia || !valid(true)) return;
            emit owner->chatMediaMessageReceived(id, name, mType, fName, completeData);
        });
        return;
    }
    default:
        return;
    }
}

void MeetingCoordinator::handleDataReceivedOnSessionStrand(
    const std::shared_ptr<QtCallbackGate<MeetingCoordinator>>& gate,
    const std::shared_ptr<MeetingSessionRuntime> &session,
    const std::vector<uint8_t> &data,
    const livekit::SenderContext &sender) {
    session->assertOnStrand();
    if (!session->acceptsDataOnStrand() || !sender.encryptionCurrent()) {
        return;
    }
    const uint64_t sessionGeneration = session->generation();
    if (sender.origin == livekit::SenderOrigin::Unresolved ||
        (sender.origin != livekit::SenderOrigin::Server &&
         !livekit::IsParticipantTicketActive(sender.ticket, sender.key))) {
        return;
    }
    const std::string participantSid = sender.key.sid.empty()
        ? sender.transport_sid
        : sender.key.sid;
    const std::string participantIdentity = sender.key.identity.empty()
        ? sender.transport_identity
        : sender.key.identity;
    const QString participantName = QString::fromStdString(sender.display_name);

    openmeeting::meeting::NotifyMeetingData notify;
    if (!notify.ParseFromArray(data.data(), static_cast<int>(data.size()))) {
        const QString id = !participantIdentity.empty()
            ? QString::fromStdString(participantIdentity)
            : QString::fromStdString(participantSid);
        QString name = participantName;
        if (name.isEmpty() || name == id) {
            name = id;
        }

        const auto packet = cohavora::chat::ParseChatPacket(
            std::string_view(reinterpret_cast<const char *>(data.data()), data.size()),
            session->localUserId().toStdString());

        using Kind = cohavora::chat::ChatPacketKind;
        switch (packet.kind) {
        case Kind::Ignore:
            return;
        case Kind::PlainText: {
            const QString text = QString::fromUtf8(
                packet.text.data(), static_cast<int>(packet.text.size()));
            const int64_t seq = QDateTime::currentMSecsSinceEpoch() * 1000;
            gate->Post([sessionGeneration, sender, id, name, text, seq](MeetingCoordinator* self) {
                if (!self->isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
                    !self->isSenderContextCurrentOnUiThread(sender)) return;
                emit self->chatMessageReceived(id, name, text, seq);
            });
            return;
        }
        case Kind::ChatText: {
            if (!session->inboundTextDedupOnStrand().tryAdmit(
                    sessionGeneration,
                    sender.key.native_room_generation,
                    sender.key.incarnation,
                    sender.encryption_revision,
                    std::string_view{},
                    participantIdentity,
                    packet.message_id,
                    QDateTime::currentMSecsSinceEpoch())) {
                return;
            }
            const QString msgId = QString::fromStdString(packet.message_id);
            const QString text = QString::fromStdString(packet.text);
            const QString toIdentity = QString::fromStdString(packet.to_identity);
            const bool isPrivate = packet.is_private;
            const int64_t seq = packet.seq > 0
                ? packet.seq
                : QDateTime::currentMSecsSinceEpoch() * 1000;
            gate->Post([sessionGeneration, sender, msgId, id, name, text, seq, isPrivate, toIdentity](MeetingCoordinator* self) {
                if (!self->isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
                    !self->isSenderContextCurrentOnUiThread(sender)) return;
                QPointer<MeetingCoordinator> owner(self);
                emit self->chatTextEnvelopeReceived(msgId, id, name, text, seq, isPrivate, toIdentity);
                if (!isPrivate && owner && owner->isCurrentSessionGenerationOnUiThread(sessionGeneration) &&
                    owner->isSenderContextCurrentOnUiThread(sender)) {
                    emit owner->chatMessageReceived(id, name, text, seq);
                }
            });
            return;
        }
        case Kind::ChatRecall: {
            const QString msgId = QString::fromStdString(packet.message_id);
            const QString toIdentity = QString::fromStdString(packet.to_identity);
            const bool isPrivate = packet.is_private;
            gate->Post([sessionGeneration, sender, msgId, id, name, isPrivate, toIdentity](MeetingCoordinator* self) {
                if (!self->isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
                    !self->isSenderContextCurrentOnUiThread(sender)) return;
                emit self->chatMessageRecalled(msgId, id, name, isPrivate, toIdentity);
            });
            return;
        }
        case Kind::MediaResume:
        case Kind::MediaUnavailable:
        case Kind::MediaStart:
        case Kind::MediaChunk:
            AttachmentTransfers::applyPacketOnStrand(gate, session, sender, packet, id, name);
            return;
        }
        return;
    }

    const QString &localUserId = session->localUserId();
    const bool isServerOrigin = sender.origin == livekit::SenderOrigin::Server;
    const QString senderIdentity = QString::fromStdString(participantIdentity).trimmed();
    const bool trustedRemoteTransport =
        !isServerOrigin &&
        sender.origin == livekit::SenderOrigin::Remote &&
        !senderIdentity.isEmpty() &&
        sender.encryptionCurrent() &&
        livekit::IsParticipantTicketActive(sender.ticket, sender.key);

    // 1. KickOff removal signaling (strictly server-only for ALL reason codes)
    if (notify.has_kickoffmeetingdata()) {
        if (!isServerOrigin) {
            gate->Post([sessionGeneration](MeetingCoordinator* self) {
                if (!self->isCurrentSessionGenerationOnUiThread(sessionGeneration)) return;
                MeetingUI::LogToConsole(
                    MeetingUI::LogCategory::Error,
                    "UNTRUSTED_KICK_OFF",
                    "[Coordinator] Ignored KickOffMeetingData from non-server participant");
            });
            return;
        }
        const auto &kick = notify.kickoffmeetingdata();
        const bool hasReasonCode = kick.has_reasoncode();
        QString targetUser = QString::fromStdString(kick.userid());
        if (!hasReasonCode && kick.reason().empty() && targetUser != localUserId) {
            return;
        }
        if (targetUser == localUserId) {
            const bool isDuplicatedLogin = hasReasonCode &&
                kick.reasoncode() == openmeeting::meeting::KickOffReason::DuplicatedLogin;
            QString reason = QString::fromStdString(kick.reason());
            const QString safeReason = reason.isEmpty()
                ? QCoreApplication::translate("MeetingUI", "No additional details")
                : QString::fromStdString(
                    livekit::secure_log::OpaqueSummary("kick_reason"));
            const int code = hasReasonCode ? static_cast<int>(kick.reasoncode()) : -1;
            gate->Post([sessionGeneration, sender, reason, safeReason, code, isDuplicatedLogin](MeetingCoordinator* self) {
                QPointer<MeetingCoordinator> owner(self);
                const auto valid = [&] {
                    return owner && owner->isCurrentSessionGenerationOnUiThread(sessionGeneration) &&
                        owner->isSenderContextCurrentOnUiThread(sender);
                };
                if (!valid()) return;
                if (owner->_state == MeetingState::Leaving || owner->_state == MeetingState::Idle) {
                    return;
                }
                MeetingUI::LogToConsole(
                    MeetingUI::LogCategory::Participant,
                    "KICK_OFF",
                    QCoreApplication::translate("MeetingUI", "Removal signal received: %1 (code: %2)").arg(safeReason).arg(code));
                if (!valid()) return;
                if (isDuplicatedLogin) {
                    return;
                }
                emit owner->kickedOff(reason, code);
                if (!valid()) return;
                owner->leaveMeetingAsync(false);
                });
            return;
        }
    }

    // 2. MeetingHostData role update signaling (strictly server-only)
    if (notify.has_meetinghostdata()) {
        if (!isServerOrigin) {
            gate->Post([sessionGeneration](MeetingCoordinator* self) {
                if (!self->isCurrentSessionGenerationOnUiThread(sessionGeneration)) return;
                MeetingUI::LogToConsole(
                    MeetingUI::LogCategory::Error,
                    "UNTRUSTED_HOST_NOTIFY",
                    "[Coordinator] Ignored MeetingHostData from non-server participant");
            });
            return;
        }
        const auto &hostData = notify.meetinghostdata();
        const QString targetUser = QString::fromStdString(hostData.userid()).trimmed();
        const QString hostType = QString::fromStdString(hostData.hosttype()).trimmed();
        const QString opNickname = QString::fromStdString(hostData.operatornickname()).trimmed();
        if (!targetUser.isEmpty() && !hostType.isEmpty()) {
            gate->Post([sessionGeneration, targetUser, hostType, opNickname](MeetingCoordinator* self) {
                if (!self->isCurrentSessionGenerationOnUiThread(sessionGeneration)) return;
                if (hostType == QLatin1String("host")) {
                    self->applyMeetingHost(targetUser, opNickname);
                } else if (hostType == QLatin1String("coHost")) {
                    self->applyMeetingCoHostChangeOnUiThread(targetUser, true);
                } else if (hostType == QLatin1String("cancelCoHost")) {
                    self->applyMeetingCoHostChangeOnUiThread(targetUser, false);
                }
            });
        }
        return;
    }

    // 3. StreamOperateData remote stream control signaling (server OR authorized host/co-host via role matrix)
    if (notify.has_streamoperatedata()) {
        if (!isServerOrigin && !trustedRemoteTransport) {
            return;
        }
        const auto &streamData = notify.streamoperatedata();
        const QString claimedOpUser = QString::fromStdString(notify.operatoruserid()).trimmed();
        const QString trustedOpDisplay = isServerOrigin ? claimedOpUser : senderIdentity;
        for (int i = 0; i < streamData.operation_size(); ++i) {
            const auto &op = streamData.operation(i);
            if (QString::fromStdString(op.userid()) == localUserId) {
                if (op.has_cameraonentry()) {
                    const bool camEnable = op.cameraonentry().value();
                    gate->Post([sessionGeneration, sender, isServerOrigin, senderIdentity, claimedOpUser,
                                trustedOpDisplay, localUserId, camEnable](MeetingCoordinator* self) {
                        if (!self->isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
                            !self->isSenderContextCurrentOnUiThread(sender)) return;
                        if (!self->authorizeInboundModerationOnUiThread(
                                isServerOrigin,
                                senderIdentity,
                                claimedOpUser,
                                localUserId,
                                static_cast<int>(cohavora::moderation::ModerationActionKind::StreamOperate))) {
                            MeetingUI::LogToConsole(
                                MeetingUI::LogCategory::Error,
                                "UNTRUSTED_STREAM_OPERATE",
                                "[Coordinator] Rejected unauthorized remote camera StreamOperateData");
                            return;
                        }
                        emit self->remoteMuteRequested(true, !camEnable, trustedOpDisplay);
                    });
                }

                if (op.has_microphoneonentry()) {
                    const bool micEnable = op.microphoneonentry().value();
                    gate->Post([sessionGeneration, sender, isServerOrigin, senderIdentity, claimedOpUser,
                                trustedOpDisplay, localUserId, micEnable](MeetingCoordinator* self) {
                        if (!self->isCurrentSessionGenerationOnUiThread(sessionGeneration) ||
                            !self->isSenderContextCurrentOnUiThread(sender)) return;
                        if (!self->authorizeInboundModerationOnUiThread(
                                isServerOrigin,
                                senderIdentity,
                                claimedOpUser,
                                localUserId,
                                static_cast<int>(cohavora::moderation::ModerationActionKind::StreamOperate))) {
                            MeetingUI::LogToConsole(
                                MeetingUI::LogCategory::Error,
                                "UNTRUSTED_STREAM_OPERATE",
                                "[Coordinator] Rejected unauthorized remote microphone StreamOperateData");
                            return;
                        }
                        emit self->remoteMuteRequested(false, !micEnable, trustedOpDisplay);
                    });
                }
            }
        }
    }
}

} // namespace OpenMeeting
