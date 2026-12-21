// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>
#include <memory>
#include <map>
#include <unordered_map>
#include <vector>
#include <functional>
#include <mutex>
#include <optional>
#include <string_view>
#include <asio.hpp>
#include "track.h"
#include "chat_message.h"
#include "data_stream.h"
#include "data_track.h"
#include "rpc_types.h"
#include "operation.h"

// Forward declare generated protobuf messages
namespace livekit {

class RemoteTrackPublication;
namespace proto {
class SignalRequest;
}
}

namespace livekit {

// Client-facing connection quality. Keep this independent from the protobuf
// enum so business/UI layers do not need to include the signaling schema.
enum class ConnectionQuality {
    Unknown,
    Poor,
    Good,
    Excellent,
    Lost,
};

enum class ParticipantKind {
    Standard = 0,
    Ingress = 1,
    Egress = 2,
    Sip = 3,
    Agent = 4,
    Connector = 7,
    Bridge = 8,
    Unknown = -1,
};

// Client-facing disconnect semantics. Keep this independent of the protobuf
// enum so application/UI layers do not need to depend on the signaling schema.
enum class RoomDisconnectReason {
    Unknown,
    UserLeave,
    NetworkError,
    ServerShutdown,
    DuplicateIdentity,
    ParticipantRemoved,
    RoomDeleted,
    RoomClosed,
    StateMismatch,
    JoinFailure,
    Migration,
    SignalClose,
    UserUnavailable,
    UserRejected,
    SipTrunkFailure,
    ConnectionTimeout,
    MediaFailure,
    AgentError,
};

const char* ToString(RoomDisconnectReason reason);

struct ParticipantPermission {
    bool can_subscribe = true;
    bool can_publish = true;
    bool can_publish_data = true;
    bool can_update_metadata = true;
    bool hidden = false;
    std::vector<TrackSource> can_publish_sources;

    bool AllowsTrackSource(TrackSource source) const noexcept {
        if (!can_publish) {
            return false;
        }
        if (can_publish_sources.empty() || source == TrackSource::Unknown) {
            return true;
        }
        return std::find(can_publish_sources.begin(), can_publish_sources.end(), source) !=
            can_publish_sources.end();
    }

    bool operator==(const ParticipantPermission& other) const noexcept {
        return can_subscribe == other.can_subscribe &&
            can_publish == other.can_publish &&
            can_publish_data == other.can_publish_data &&
            can_update_metadata == other.can_update_metadata &&
            hidden == other.hidden &&
            can_publish_sources == other.can_publish_sources;
    }

    bool operator!=(const ParticipantPermission& other) const noexcept {
        return !(*this == other);
    }
};

struct ParticipantTrackPermission {
    std::string participant_identity;
    std::string participant_sid;
    bool allow_all = false;
    std::vector<std::string> allowed_track_sids;
};

struct ParticipantStateSnapshot {
    std::string sid;
    std::string identity;
    std::string name;
    std::string metadata;
    ParticipantKind kind = ParticipantKind::Standard;
    RoomDisconnectReason disconnect_reason = RoomDisconnectReason::Unknown;
    bool is_encrypted = false;
    bool speaking = false;
    float audio_level = 0.0f;
    ConnectionQuality connection_quality = ConnectionQuality::Unknown;
    float connection_quality_score = 0.0f;
    std::map<std::string, std::string> attributes;
    ParticipantPermission permission;
    std::vector<TrackPublication::StateSnapshot> publications;
};

std::string ResolveParticipantDisplayName(const ParticipantStateSnapshot& state);

inline bool IsRoomAgentParticipant(const ParticipantStateSnapshot& state) {
    const auto publish_on_behalf = state.attributes.find("lk.publish_on_behalf");
    if (publish_on_behalf != state.attributes.end() &&
        !publish_on_behalf->second.empty()) {
        return false;
    }
    if (state.kind == ParticipantKind::Agent) {
        return true;
    }
    const auto agent_state = state.attributes.find("lk.agent.state");
    if (agent_state != state.attributes.end() && !agent_state->second.empty()) {
        return true;
    }
    const auto agent_role = state.attributes.find("cohavora.agent_role");
    return agent_role != state.attributes.end() && !agent_role->second.empty();
}

/// Validates and normalizes an RFC 4733 SIP DTMF event code (`0..15`) and digit
/// (`0-9`, `*`, `#`, `A-D`). Returns canonical uppercase digit, or nullopt if invalid.
std::optional<std::string> NormalizeSipDtmfDigit(uint32_t code, std::string_view digit);

class Participant {
public:
    Participant(const std::string& sid, const std::string& identity)
        : sid_(sid), identity_(identity) {}
    Participant(const Participant& other);
    Participant& operator=(const Participant& other);
    virtual ~Participant() = default;

    std::string sid() const;
    std::string identity() const;
    std::string name() const;
    std::string metadata() const;
    ParticipantKind kind() const;
    int32_t client_protocol() const;
    bool is_speaking() const;
    float audio_level() const;
    ConnectionQuality connection_quality() const;
    float connection_quality_score() const;
    RoomDisconnectReason disconnect_reason() const;
    bool is_encrypted() const;

    void set_name(const std::string& name);
    void set_metadata(const std::string& metadata);
    void set_kind(ParticipantKind kind);
    void set_client_protocol(int32_t protocol);
    void set_sid(const std::string& sid);
    void set_speaking(bool speaking);
    void set_audio_level(float level);
    void set_connection_quality(ConnectionQuality quality, float score);
    void set_disconnect_reason(RoomDisconnectReason reason);
    void set_is_encrypted(bool encrypted);

    std::map<std::string, std::string> attributes() const;
    std::string get_attribute(const std::string& key) const;
    void set_attributes(const std::map<std::string, std::string>& attrs);
    void set_attribute(const std::string& key, const std::string& val);

    ParticipantPermission permission() const;
    void set_permission(const ParticipantPermission& perm);

    std::map<std::string, std::shared_ptr<TrackPublication>> tracks() const;

    void add_publication(std::shared_ptr<TrackPublication> pub);

    std::shared_ptr<TrackPublication> get_publication(const std::string& sid);
    std::shared_ptr<TrackPublication> get_publication(const std::string& sid) const;

    void remove_publication(const std::string& sid);
    ParticipantStateSnapshot SnapshotState() const;

    using TrackPublicationCallback = std::function<void(
        const std::shared_ptr<TrackPublication>&,
        const std::shared_ptr<Track>&)>;

private:
    struct TrackPublicationRegistry {
        std::mutex mutex;
        uint64_t next_id = 1;
        std::unordered_map<uint64_t, TrackPublicationCallback> callbacks;
    };

public:
    class TrackPublicationSubscription {
    public:
        TrackPublicationSubscription() = default;
        ~TrackPublicationSubscription() { reset(); }

        TrackPublicationSubscription(const TrackPublicationSubscription&) = delete;
        TrackPublicationSubscription& operator=(const TrackPublicationSubscription&) = delete;

        TrackPublicationSubscription(TrackPublicationSubscription&& other) noexcept
            : registry_(std::move(other.registry_)), id_(std::exchange(other.id_, 0)) {}

        TrackPublicationSubscription& operator=(TrackPublicationSubscription&& other) noexcept {
            if (this != &other) {
                reset();
                registry_ = std::move(other.registry_);
                id_ = std::exchange(other.id_, 0);
            }
            return *this;
        }

        void reset() noexcept {
            const uint64_t id = std::exchange(id_, 0);
            if (auto reg = registry_.lock()) {
                std::lock_guard<std::mutex> lock(reg->mutex);
                reg->callbacks.erase(id);
            }
            registry_.reset();
        }

        bool active() const noexcept { return id_ != 0 && !registry_.expired(); }

    private:
        friend class Participant;
        TrackPublicationSubscription(std::weak_ptr<TrackPublicationRegistry> registry, uint64_t id)
            : registry_(std::move(registry)), id_(id) {}

        std::weak_ptr<TrackPublicationRegistry> registry_;
        uint64_t id_ = 0;
    };

    TrackPublicationSubscription subscribeTrackPublications(TrackPublicationCallback callback);

protected:
    void NotifyTrackPublicationReady(
        const std::shared_ptr<TrackPublication>& pub,
        const std::shared_ptr<Track>& track);

    mutable std::mutex state_mutex_;
    std::string sid_;
    std::string identity_;
    std::string name_;
    std::string metadata_;
    ParticipantKind kind_{ParticipantKind::Standard};
    int32_t client_protocol_{0};
    RoomDisconnectReason disconnect_reason_{RoomDisconnectReason::Unknown};
    bool is_encrypted_{false};
    bool speaking_{false};
    float audio_level_{0.0f};
    ConnectionQuality connection_quality_{ConnectionQuality::Unknown};
    float connection_quality_score_{0.0f};
    std::map<std::string, std::shared_ptr<TrackPublication>> tracks_;
    std::map<std::string, std::string> attributes_;
    ParticipantPermission permission_;
    std::shared_ptr<TrackPublicationRegistry> track_pub_registry_ = std::make_shared<TrackPublicationRegistry>();
};

class LocalParticipant : public Participant {
public:
    using SendSignalHandler = std::function<void(const proto::SignalRequest&)>;
    using PublishDataHandler = std::function<void(const std::vector<uint8_t>& payload, bool reliable, const std::vector<std::string>& destination_identities, const std::string& topic)>;
    using PublishDtmfHandler = std::function<bool(uint32_t code, const std::string& digit, const std::vector<std::string>& destination_identities)>;
    using AsyncPublishDtmfHandler = std::function<asio::awaitable<bool>(uint32_t code, std::string digit, std::vector<std::string> destination_identities)>;
    using SendRpcHandler = std::function<asio::awaitable<std::string>(const RpcPacket& packet)>;
    using CreateTextStreamWriterHandler = std::function<std::shared_ptr<TextStreamWriter>(
        const std::string& topic,
        const std::map<std::string, std::string>& attributes,
        const std::string& stream_id,
        std::optional<std::size_t> total_size,
        const std::string& reply_to_id,
        const std::vector<std::string>& destination_identities)>;
    using CreateByteStreamWriterHandler = std::function<std::shared_ptr<ByteStreamWriter>(
        const std::string& name,
        const std::string& topic,
        const std::map<std::string, std::string>& attributes,
        const std::string& stream_id,
        std::optional<std::size_t> total_size,
        const std::string& mime_type,
        const std::vector<std::string>& destination_identities)>;

    LocalParticipant(const std::string& sid, const std::string& identity, SendSignalHandler send_handler)
        : Participant(sid, identity), send_handler_(send_handler) {}

    using PublishTrackHandler = std::function<void(std::shared_ptr<Track>)>;
    using AsyncPublishTrackHandler = std::function<asio::awaitable<std::shared_ptr<TrackPublication>>(
        std::shared_ptr<Track>, const proto::SignalRequest&)>;
    using AsyncUnpublishTrackHandler = std::function<asio::awaitable<std::shared_ptr<TrackPublication>>(
        std::string)>;
    struct BatchTrackItem {
        std::shared_ptr<Track> track;
        std::shared_ptr<proto::SignalRequest> request;
    };
    using AsyncPublishTracksBatchHandler = std::function<asio::awaitable<std::vector<std::shared_ptr<TrackPublication>>>(
        std::vector<BatchTrackItem>)>;
    using AsyncPublishDataTrackHandler = std::function<
        asio::awaitable<DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>>(
            DataTrackPublishOptions)>;
    using PublishDataTrackSyncHandler = std::function<
        DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>(
            const DataTrackPublishOptions&)>;
    using DefineDataTrackSchemaHandler =
        std::function<bool(const DataTrackSchemaId&, const std::string&)>;
    using AsyncGetDataTrackSchemaHandler =
        std::function<asio::awaitable<std::optional<std::string>>(DataTrackSchemaId, std::string)>;
    using GetDataTrackSchemaSyncHandler =
        std::function<std::optional<std::string>(const DataTrackSchemaId&, const std::string&)>;
    void SetPublishTrackHandler(PublishTrackHandler handler) {
        publish_track_handler_ = std::move(handler);
    }

    void SetAsyncPublishTrackHandler(AsyncPublishTrackHandler handler) {
        async_publish_track_handler_ = std::move(handler);
    }

    void SetAsyncUnpublishTrackHandler(AsyncUnpublishTrackHandler handler) {
        async_unpublish_track_handler_ = std::move(handler);
    }

    void SetAsyncPublishTracksBatchHandler(AsyncPublishTracksBatchHandler handler) {
        async_publish_tracks_batch_handler_ = std::move(handler);
    }

    void SetPublishDataHandler(PublishDataHandler handler) {
        publish_data_handler_ = std::move(handler);
    }

    void SetPublishDtmfHandler(PublishDtmfHandler handler) {
        publish_dtmf_handler_ = std::move(handler);
    }

    void SetAsyncPublishDtmfHandler(AsyncPublishDtmfHandler handler) {
        async_publish_dtmf_handler_ = std::move(handler);
    }

    void SetSendRpcHandler(SendRpcHandler handler) {
        send_rpc_handler_ = std::move(handler);
    }

    void SetCreateTextStreamWriterHandler(CreateTextStreamWriterHandler handler) {
        create_text_stream_writer_handler_ = std::move(handler);
    }

    void SetCreateByteStreamWriterHandler(CreateByteStreamWriterHandler handler) {
        create_byte_stream_writer_handler_ = std::move(handler);
    }

    void SetAsyncPublishDataTrackHandler(AsyncPublishDataTrackHandler handler) {
        async_publish_data_track_handler_ = std::move(handler);
    }

    void SetPublishDataTrackSyncHandler(PublishDataTrackSyncHandler handler) {
        publish_data_track_sync_handler_ = std::move(handler);
    }

    void SetDefineDataTrackSchemaHandler(DefineDataTrackSchemaHandler handler) {
        define_data_track_schema_handler_ = std::move(handler);
    }

    void SetAsyncGetDataTrackSchemaHandler(AsyncGetDataTrackSchemaHandler handler) {
        async_get_data_track_schema_handler_ = std::move(handler);
    }

    void SetGetDataTrackSchemaSyncHandler(GetDataTrackSchemaSyncHandler handler) {
        get_data_track_schema_sync_handler_ = std::move(handler);
    }

    // Legacy synchronous helper for isolated/offline execution. A participant
    // attached to a Room must use PublishTrackAsync so success cannot be faked.
    proto::SignalRequest BuildTrackPublishRequest(
        const std::shared_ptr<Track>& track,
        const VideoPublishOptions* video_options = nullptr,
        const AudioPublishPolicy* audio_policy = nullptr) const;
    void PublishTrack(std::shared_ptr<Track> track);
    asio::awaitable<std::shared_ptr<TrackPublication>> PublishTrackAsync(
        std::shared_ptr<Track> track);
    // Batch publishing allows multiple local tracks to be added and negotiated
    // in a single Offer/Answer roundtrip, reducing startup latency.
    asio::awaitable<std::vector<std::shared_ptr<TrackPublication>>> PublishTracksBatchAsync(
        std::vector<std::shared_ptr<Track>> tracks);
    // The Room owns sender removal and publisher renegotiation. This entry
    // point deliberately delegates there instead of mutating the publication
    // map optimistically.
    asio::awaitable<std::shared_ptr<TrackPublication>> UnpublishTrackAsync(
        std::string track_sid);

    // Simulate local mute control logic
    void SetMuted(const std::string& track_sid, bool muted);

    // Publish custom raw data
    void PublishData(const std::vector<uint8_t>& payload, bool reliable = true,
                     const std::vector<std::string>& destination_identities = {}, const std::string& topic = "");

    // Publish RFC 4733 SIP DTMF signaling packet over reliable DataPacket
    bool PublishDtmf(uint32_t code,
                     const std::string& digit = "",
                     const std::vector<std::string>& destination_identities = {});
    asio::awaitable<bool> PublishDtmfAsync(
        uint32_t code,
        std::string digit = "",
        std::vector<std::string> destination_identities = {});

    // Convenience APIs for streaming text / bytes (aligned with client-sdk-cpp)
    std::shared_ptr<TextStreamWriter> StreamText(
        const std::string& topic = "",
        const std::map<std::string, std::string>& attributes = {},
        const std::string& stream_id = "",
        std::optional<std::size_t> total_size = std::nullopt,
        const std::string& reply_to_id = "",
        const std::vector<std::string>& destination_identities = {});
    TextStreamInfo SendText(
        const std::string& text,
        const std::string& topic = "",
        const std::map<std::string, std::string>& attributes = {},
        const std::vector<std::string>& destination_identities = {});
    std::shared_ptr<ByteStreamWriter> StreamBytes(
        const std::string& name,
        const std::string& topic = "",
        const std::map<std::string, std::string>& attributes = {},
        const std::string& stream_id = "",
        std::optional<std::size_t> total_size = std::nullopt,
        const std::string& mime_type = "application/octet-stream",
        const std::vector<std::string>& destination_identities = {});
    ByteStreamInfo SendBytes(
        const std::vector<uint8_t>& data,
        const std::string& name,
        const std::string& topic = "",
        const std::map<std::string, std::string>& attributes = {},
        const std::string& mime_type = "application/octet-stream",
        const std::vector<std::string>& destination_identities = {});

    // Publish 2026-spec dedicated DataTrack
    asio::awaitable<DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>>
    PublishDataTrackAsync(DataTrackPublishOptions options);
    asio::awaitable<DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>>
    PublishDataTrackAsync(std::string name);
    DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>
    PublishDataTrack(const DataTrackPublishOptions& options);
    DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>
    PublishDataTrack(const std::string& name);
    void UnpublishDataTrack(const std::shared_ptr<LocalDataTrack>& track);
    // Returns false for an empty definition or one exceeding the inline RPC response limit.
    bool DefineSchema(const DataTrackSchemaId& id, const std::string& definition);
    asio::awaitable<std::optional<std::string>> GetSchemaAsync(
        DataTrackSchemaId id,
        std::string participant_identity);
    std::optional<std::string> GetSchema(
        const DataTrackSchemaId& id,
        const std::string& participant_identity);

    // Send structured chat message (aligned with client-sdk-cpp / Rust SDK)
    ChatMessage SendChatMessage(const std::string& text, const std::vector<std::string>& destination_identities = {});

    // Edit an existing chat message (aligned with client-sdk-cpp / Rust SDK)
    ChatMessage EditChatMessage(const std::string& edit_text, const std::string& original_message_id);

    // === Added: Set and dynamically update Participant Attributes / Metadata / Name ===
    void SetAttributes(const std::map<std::string, std::string>& attributes);
    void SetAttribute(const std::string& key, const std::string& value);
    void SetMetadata(const std::string& metadata);
    void SetName(const std::string& name);

    // === Track subscription permissions (setTrackSubscriptionPermissions) ===
    void setTrackSubscriptionPermissions(
        bool allow_all_participants,
        const std::vector<ParticipantTrackPermission>& participant_permissions = {});

    // === Added: LiveKit RPC (Remote Procedure Call) ===
    void registerRpcMethod(const std::string& method_name, RpcHandler handler);
    void unregisterRpcMethod(const std::string& method_name);
    RpcHandler getRpcHandler(const std::string& method_name);

    asio::awaitable<std::string> performRpc(const std::string& destination_identity,
                                            const std::string& method,
                                            const std::string& payload,
                                            double response_timeout_sec = 15.0);

private:
    void SendMetadataUpdateSignal(const std::string& metadata,
                                  const std::string& name,
                                  const std::map<std::string, std::string>& attributes);

    SendSignalHandler send_handler_;
    PublishTrackHandler publish_track_handler_;
    AsyncPublishTrackHandler async_publish_track_handler_;
    AsyncPublishTracksBatchHandler async_publish_tracks_batch_handler_;
    AsyncUnpublishTrackHandler async_unpublish_track_handler_;
    PublishDataHandler publish_data_handler_;
    PublishDtmfHandler publish_dtmf_handler_;
    AsyncPublishDtmfHandler async_publish_dtmf_handler_;
    SendRpcHandler send_rpc_handler_;
    CreateTextStreamWriterHandler create_text_stream_writer_handler_;
    CreateByteStreamWriterHandler create_byte_stream_writer_handler_;
    AsyncPublishDataTrackHandler async_publish_data_track_handler_;
    PublishDataTrackSyncHandler publish_data_track_sync_handler_;
    DefineDataTrackSchemaHandler define_data_track_schema_handler_;
    AsyncGetDataTrackSchemaHandler async_get_data_track_schema_handler_;
    GetDataTrackSchemaSyncHandler get_data_track_schema_sync_handler_;

    mutable std::mutex rpc_mutex_;
    std::unordered_map<std::string, RpcHandler> rpc_handlers_;
};

class RemoteParticipant : public Participant {
public:
    RemoteParticipant(const std::string& sid, const std::string& identity)
        : Participant(sid, identity) {}

    // The participant map is the only authoritative owner of a remote
    // publication. Callers that need remote-only controls must resolve it
    // from here instead of constructing a parallel controller by SID.
    std::shared_ptr<RemoteTrackPublication> get_remote_publication(
        const std::string& sid) const;

    std::map<std::string, std::shared_ptr<RemoteDataTrack>> data_tracks() const;
    std::shared_ptr<RemoteDataTrack> get_data_track(const std::string& sid) const;
    void add_data_track(std::shared_ptr<RemoteDataTrack> track);
    void remove_data_track(const std::string& sid);

private:
    mutable std::mutex data_tracks_mutex_;
    std::map<std::string, std::shared_ptr<RemoteDataTrack>> data_tracks_;
};

} // namespace livekit
