// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/meeting_coordinator.h"
#include "src/core/moderation/meeting_moderation_codec.h"
#include "src/core/remote_control/share_annotation.h"

#include <QtCore/QPointer>

#include <utility>

namespace OpenMeeting {

// One synchronous Qt delivery. The event belongs to the caller and no handler
// may retain this object across a queued hop or a session replacement.
class MeetingCoordinator::ParticipantDataDelivery {
public:
    ParticipantDataDelivery(MeetingCoordinator& owner, uint64_t generation,
                            const livekit::ParticipantEvent& event)
        : owner_(&owner), generation_(generation), event_(event),
          senderId_(QString::fromStdString(event.sender.key.identity.empty()
              ? event.sender.key.sid : event.sender.key.identity)) {}

    void deliver() const {
        using Kind = livekit::ParticipantEventKind;
        const auto& sender = event_.sender;
        const bool server = sender.origin == livekit::SenderOrigin::Server;
        if (!current()) return;
        if (server) {
            if (event_.kind != Kind::DataReceived || event_.participant.key.incarnation) return;
        } else {
            // Data is never a roster update. Reject a mismatched snapshot before
            // it can advance the room generation, sequence or attachment ledger.
            if (event_.participant.key != sender.key ||
                event_.participant.ticket.lock() != sender.ticket.lock() ||
                !owner_->_roster.acceptEvent(senderId_, event_)) return;
        }

        if (event_.kind == Kind::TextStreamOpened) {
            if (event_.text_reader) emit owner_->textStreamReceived(event_.text_reader, senderId_);
            return;
        }
        if (event_.kind == Kind::ByteStreamOpened) {
            if (event_.byte_reader) emit owner_->byteStreamReceived(event_.byte_reader, senderId_);
            return;
        }
        if (event_.topic == cohavora::annotation::Topic) {
            if (sender.origin == livekit::SenderOrigin::Remote &&
                event_.data.size() <= cohavora::annotation::MaxPacketBytes) {
                emit owner_->shareAnnotationReceived(senderId_,
                    QByteArray(reinterpret_cast<const char*>(event_.data.data()), qsizetype(event_.data.size())));
            }
            return;
        }
        if (event_.topic == cohavora::moderation::TopicHandControl ||
            event_.topic == cohavora::moderation::TopicModerationJson) {
            if (sender.origin == livekit::SenderOrigin::Remote) deliverModeration();
            return;
        }
        // Preserve empty-topic legacy chat and the separate server notification path.
        if (!server && !event_.topic.empty() && event_.topic != "chat") return;
        if (auto session = owner_->_sessionRuntime)
            owner_->enqueueDataReceived(session, event_.data, sender);
    }

private:
    bool current() const {
        return owner_ && owner_->isCurrentSessionGenerationOnUiThread(generation_) &&
            owner_->isSenderContextCurrentOnUiThread(event_.sender);
    }

    void deliverModeration() const {
        using namespace cohavora::moderation;
        if (event_.data.empty() || event_.data.size() > kMaxPayloadBytes || senderId_.isEmpty()) return;
        const std::string_view raw(reinterpret_cast<const char*>(event_.data.data()), event_.data.size());
        if (event_.topic == TopicHandControl) {
            if (const auto raised = DecodeHandControlJson(raw)) setRaised(*raised);
            return;
        }
        const auto packet = DecodeModerationJson(raw);
        if (!packet) return;
        const auto claimed = QString::fromStdString(packet->sender_identity).trimmed();
        if (!claimed.isEmpty() && claimed != senderId_) return;
        if (packet->command == ModerationJsonCommand::RaiseHand) {
            setRaised(packet->value_bool);
        } else if (packet->command == ModerationJsonCommand::LowerHand) {
            lowerHands(claimed, QString::fromStdString(packet->target_identity).trimmed());
        }
    }

    void setRaised(bool raised) const {
        const auto it = owner_->_roster.participants.find(senderId_);
        if (it == owner_->_roster.participants.end() || it->second.participantKey != event_.sender.key) return;
        it->second.isHandRaised = raised;
        owner_->updateParticipantListAndNotify();
        // A direct slot can lower this hand without advancing the inbound
        // sequence. Conversely, a nested chat advances it without changing hands.
        if (!current()) return;
        const auto peer = owner_->_roster.participants.find(senderId_);
        if (peer == owner_->_roster.participants.end() || peer->second.isHandRaised != raised) return;
        emit owner_->participantHandRaisedChanged(senderId_, raised);
    }

    void lowerHands(const QString& claimed, const QString& target) const {
        const auto allowed = [&](const QString& id) {
            return owner_->authorizeInboundModerationOnUiThread(false, senderId_, claimed, id,
                static_cast<int>(cohavora::moderation::ModerationActionKind::LowerHand));
        };
        if (!allowed(target)) return;
        QString local = owner_->_sessionManager.userId();
        if (local.isEmpty() && owner_->_room) {
            if (const auto participant = owner_->_room->local_participant())
                local = QString::fromStdString(participant->identity());
        }

        // Mutate before notifying. Direct slots can retire the owner, replace a
        // participant with the same identity, or raise a hand again.
        std::vector<std::pair<QString, livekit::ParticipantKey>> changed;
        for (auto& [id, info] : owner_->_roster.participants) {
            if (target.isEmpty()) {
                if (!info.isHandRaised || (id != senderId_ && !allowed(id))) continue;
            } else if (id != target) {
                continue;
            }
            info.isHandRaised = false;
            changed.emplace_back(id, info.participantKey);
        }
        const bool clearLocal = target.isEmpty() ? local == senderId_ || allowed(local) : target == local;
        const bool localCleared = clearLocal && std::exchange(owner_->_localHandRaised, false);
        if (changed.empty() && !localCleared) return;
        owner_->updateParticipantListAndNotify();
        if (localCleared && current() && !owner_->_localHandRaised)
            emit owner_->localHandRaisedChanged(false);
        for (const auto& [id, key] : changed) {
            if (!current()) return;
            const auto& roster = owner_->_roster.participants;
            const auto peer = roster.find(id);
            if (peer == roster.end() || peer->second.participantKey != key || peer->second.isHandRaised ||
                !livekit::IsParticipantTicketActive(peer->second.participantTicket, key)) continue;
            emit owner_->participantHandRaisedChanged(id, false);
        }
    }

    QPointer<MeetingCoordinator> owner_;
    const uint64_t generation_;
    const livekit::ParticipantEvent& event_;
    const QString senderId_;
};

} // namespace OpenMeeting
