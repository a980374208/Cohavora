// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "participant.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace livekit {

class TextStreamReader;
class ByteStreamReader;
class RemoteDataTrack;
namespace detail { class CameraReceiveFeedback; }

struct TranscriptionSegment {
    std::string id;
    std::string text;
    std::string source_text;
    std::string source_language;
    bool is_translated = false;
    uint64_t start_time_ms = 0;
    uint64_t end_time_ms = 0;
    bool is_final = false;
    std::string language;
    int64_t first_received_time_ms = 0;
    int64_t last_received_time_ms = 0;
};

struct TranscriptionEvent {
    std::string sender_identity;
    std::string transcribed_participant_identity;
    std::string track_sid;
    std::vector<TranscriptionSegment> segments;
    bool generated = false;
};

struct ParticipantKey {
    uint64_t native_room_generation = 0;
    uint64_t incarnation = 0;
    std::string sid;
    std::string identity;

    bool operator==(const ParticipantKey& other) const {
        return native_room_generation == other.native_room_generation &&
            incarnation == other.incarnation && sid == other.sid && identity == other.identity;
    }
    bool operator!=(const ParticipantKey& other) const { return !(*this == other); }
};

struct MembershipState {
    explicit MembershipState(ParticipantKey value) : key(std::move(value)) {}
    const ParticipantKey key;
    std::atomic<bool> active{true};
};

using ParticipantTicket = std::weak_ptr<const MembershipState>;

struct TrackKey {
    ParticipantKey participant;
    uint64_t publication_incarnation = 0;
    std::string publication_sid;

    bool operator==(const TrackKey& other) const {
        return participant == other.participant &&
            publication_incarnation == other.publication_incarnation &&
            publication_sid == other.publication_sid;
    }
    bool operator!=(const TrackKey& other) const { return !(*this == other); }
};

struct TrackMembershipState {
    explicit TrackMembershipState(TrackKey value) : key(std::move(value)) {}
    const TrackKey key;
    std::atomic<bool> active{true};
};

using TrackTicket = std::weak_ptr<const TrackMembershipState>;

struct PublicationSnapshotEvent {
    TrackKey key;
    TrackTicket ticket;
    TrackPublication::StateSnapshot state;
};

struct MediaBindingKey {
    TrackKey track;
    uint64_t serial = 0;

    bool operator==(const MediaBindingKey& other) const {
        return track == other.track && serial == other.serial;
    }
    bool operator!=(const MediaBindingKey& other) const { return !(*this == other); }
};

struct MediaBindingState {
    explicit MediaBindingState(MediaBindingKey value) : key(std::move(value)) {}
    const MediaBindingKey key;
    std::atomic<bool> active{false};
    // Set before activation. Observers borrow the sink's decoded-arrival
    // clock without keeping a retired receiver or its telemetry alive.
    std::weak_ptr<const std::atomic<std::int64_t>> decoded_frame_ns;
    std::shared_ptr<detail::CameraReceiveFeedback> camera_feedback;
};

using MediaBindingTicket = std::weak_ptr<const MediaBindingState>;

inline bool IsParticipantTicketActive(const ParticipantTicket& ticket,
                                      const ParticipantKey& expected) {
    const auto state = ticket.lock();
    return state && state->key == expected && state->active.load(std::memory_order_acquire);
}

inline bool IsTrackTicketActive(const TrackTicket& ticket, const TrackKey& expected) {
    const auto state = ticket.lock();
    return state && state->key == expected && state->active.load(std::memory_order_acquire);
}

inline bool IsMediaBindingTicketActive(const MediaBindingTicket& ticket,
                                       const MediaBindingKey& expected) {
    const auto state = ticket.lock();
    return state && state->key == expected &&
        state->active.load(std::memory_order_acquire);
}

enum class ParticipantEventKind {
    Upsert,
    Departure,
    TrackAvailable,
    TrackUnavailable,
    TrackMuted,
    TrackStreamState,
    TrackSubscriptionPermission,
    TrackSubscriptionError,
    ConnectionQuality,
    ActiveSpeakers,
    DataReceived,
    TranscriptionReceived,
    TextStreamOpened,
    ByteStreamOpened,
    DataTrackPublished,
    DataTrackUnpublished,
};

struct ParticipantSnapshotEvent {
    ParticipantKey key;
    ParticipantTicket ticket;
    ParticipantStateSnapshot state;
    std::vector<PublicationSnapshotEvent> publications;
    bool is_local = false;
};

struct ActiveSpeakerInfo {
    ParticipantKey key;
    ParticipantTicket ticket;
    std::string sid;
    std::string identity;
    bool is_local = false;
    bool speaking = false;
    float audio_level = 0.0f;
};

enum class SenderOrigin {
    Server,
    Remote,
    Local,
    Unresolved,
};

struct SenderContext {
    SenderOrigin origin = SenderOrigin::Unresolved;
    std::string transport_sid;
    std::string transport_identity;
    ParticipantKey key;
    ParticipantTicket ticket;
    std::string display_name;
    // Local receipt policy, never a wire field or key fingerprint. Consumers
    // must recheck after every async hop, including the final UI delivery.
    uint64_t encryption_revision = 0;
    std::function<bool()> encryption_current;
    bool encryptionCurrent() const {
        return !encryption_current || encryption_current();
    }
};

struct ParticipantEvent {
    ParticipantEventKind kind = ParticipantEventKind::Upsert;
    uint64_t native_room_generation = 0;
    uint64_t event_sequence = 0;
    ParticipantSnapshotEvent participant;
    TrackKey track_key;
    TrackTicket track_ticket;
    MediaBindingKey media_binding_key;
    MediaBindingTicket media_binding_ticket;
    TrackPublication::StateSnapshot publication;
    std::vector<ActiveSpeakerInfo> speakers;
    SenderContext sender;
    std::vector<uint8_t> data;
    std::string topic;
    std::optional<TranscriptionEvent> transcription;
    std::shared_ptr<TextStreamReader> text_reader;
    std::shared_ptr<ByteStreamReader> byte_reader;
    std::shared_ptr<RemoteDataTrack> data_track;
    std::string data_track_sid;
};

} // namespace livekit
