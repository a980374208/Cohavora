// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "detail/data_track_metadata.h"
#include "detail/camera_receive_feedback.h"
#include "detail/room_internal.h"
#include "webrtc_manager.h"
#include "kernel/kernel_runtime.h"
#include "stats_collector.h"
#include "local_audio_track.h"
#include "local_video_track.h"
#include "render/remote_video_frame_pipeline.h"
#include "platform/memory_trim.h"
#include "livekit_rtc.pb.h"
#include "livekit_models.pb.h"
#include <asio/experimental/awaitable_operators.hpp>
#include "api/jsep.h"
#include "pc/session_description.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
#include "telemetry/diagnostic_publisher_pacing.h"
#include <cstdlib>
#endif
#include <future>
#include <limits>
#if __has_include(<spdlog/spdlog.h>)
#include <spdlog/spdlog.h>
#define COHAVORA_ROOM_HAS_SPDLOG 1
#else
#define COHAVORA_ROOM_HAS_SPDLOG 0
#endif

namespace livekit {

namespace {

std::string ExtractSdpIceUfrag(std::string_view sdp) {
    std::size_t pos = 0;
    while (pos < sdp.size()) {
        const std::size_t end = sdp.find('\n', pos);
        std::string_view line = (end == std::string_view::npos)
            ? sdp.substr(pos)
            : sdp.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        constexpr std::string_view kPrefix = "a=ice-ufrag:";
        if (line.starts_with(kPrefix)) {
            return std::string(line.substr(kPrefix.size()));
        }
        if (end == std::string_view::npos) break;
        pos = end + 1;
    }
    return {};
}

TrackSource TrackSourceFromProto(proto::TrackSource source) {
    switch (source) {
    case proto::TrackSource::CAMERA: return TrackSource::Camera;
    case proto::TrackSource::MICROPHONE: return TrackSource::Microphone;
    case proto::TrackSource::SCREEN_SHARE: return TrackSource::ScreenShareVideo;
    case proto::TrackSource::SCREEN_SHARE_AUDIO: return TrackSource::ScreenShareAudio;
    default: return TrackSource::Unknown;
    }
}

ParticipantKind ParticipantKindFromProto(proto::ParticipantInfo::Kind kind) {
    switch (kind) {
    case proto::ParticipantInfo::INGRESS: return ParticipantKind::Ingress;
    case proto::ParticipantInfo::EGRESS: return ParticipantKind::Egress;
    case proto::ParticipantInfo::SIP: return ParticipantKind::Sip;
    case proto::ParticipantInfo::AGENT: return ParticipantKind::Agent;
    case proto::ParticipantInfo::CONNECTOR: return ParticipantKind::Connector;
    case proto::ParticipantInfo::BRIDGE: return ParticipantKind::Bridge;
    case proto::ParticipantInfo::STANDARD:
        return ParticipantKind::Standard;
    default: return ParticipantKind::Unknown;
    }
}

std::vector<PublishedVideoLayer> PublishedVideoLayersFromProto(
    const proto::TrackInfo& track) {
    const auto convert = [](const auto& advertised_layers) {
        std::vector<PublishedVideoLayer> layers;
        layers.reserve(advertised_layers.size());
        for (const auto& advertised : advertised_layers) {
            PublishedVideoQuality quality;
            switch (advertised.quality()) {
            case proto::VideoQuality::LOW: quality = PublishedVideoQuality::Low; break;
            case proto::VideoQuality::MEDIUM: quality = PublishedVideoQuality::Medium; break;
            case proto::VideoQuality::HIGH: quality = PublishedVideoQuality::High; break;
            default: continue;
            }
            if (!advertised.width() || !advertised.height()) continue;
            layers.push_back({quality, advertised.width(), advertised.height(),
                              advertised.rid(), advertised.bitrate()});
        }
        return layers;
    };
    // Use one codec's advertised layers. Backup-codec layers may have different
    // dimensions and quality labels and must not enter the same candidate set.
    for (const auto& codec : track.codecs()) {
        const auto& expected = track.mime_type();
        const auto& actual = codec.mime_type();
        if (expected.empty() || expected.size() != actual.size() ||
            !std::equal(expected.begin(), expected.end(), actual.begin(),
                [](unsigned char left, unsigned char right) {
                    return std::tolower(left) == std::tolower(right);
                })) continue;
        auto layers = convert(codec.layers());
        if (!layers.empty()) return layers;
    }
    return convert(track.layers());
}

RoomInfo RoomInfoFromProto(const proto::Room& room) {
    RoomInfo info;
    info.sid = room.sid();
    info.name = room.name();
    info.metadata = room.metadata();
    info.empty_timeout = room.empty_timeout();
    info.departure_timeout = room.departure_timeout();
    info.max_participants = room.max_participants();
    info.creation_time_ms = room.creation_time_ms();
    info.num_participants = room.num_participants();
    info.num_publishers = room.num_publishers();
    info.active_recording = room.active_recording();
    return info;
}

ConnectionQuality ConnectionQualityFromProto(proto::ConnectionQuality quality) {
    switch (quality) {
    case proto::ConnectionQuality::POOR:
        return ConnectionQuality::Poor;
    case proto::ConnectionQuality::GOOD:
        return ConnectionQuality::Good;
    case proto::ConnectionQuality::EXCELLENT:
        return ConnectionQuality::Excellent;
    case proto::ConnectionQuality::LOST:
        return ConnectionQuality::Lost;
    default:
        return ConnectionQuality::Unknown;
    }
}

TrackPublication::StreamState StreamStateFromProto(proto::StreamState state) {
    switch (state) {
    case proto::StreamState::PAUSED:
        return TrackPublication::StreamState::Paused;
    case proto::StreamState::ACTIVE:
        return TrackPublication::StreamState::Active;
    default:
        return TrackPublication::StreamState::Unknown;
    }
}

} // namespace

class RoomPeerConnectionObserver : public webrtc::PeerConnectionObserver {
public:
    RoomPeerConnectionObserver(std::shared_ptr<Room> room, int pc_type, uint64_t generation)
        : room_(room), pc_type_(pc_type), generation_(generation) {}

#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    // Only Room::CreatePeerConnectionObserver populates the publisher slot.
    // Write the readback before native commit, then only read it under room_mutex_.
    static telemetry::PublisherPacing& Pacing(webrtc::PeerConnectionObserver& observer) {
        return static_cast<RoomPeerConnectionObserver&>(observer).pacing_;
    }
    static std::optional<telemetry::PublisherPacing> CurrentPacing(Room& room, uint64_t generation) {
        std::lock_guard lock(room.room_mutex_);
        if (!generation || !room.IsNativeGenerationCurrentLocked(generation) ||
            room.connection_state_ != ConnectionState::Connected ||
            !room.publisher_pc_ || !room.publisher_observer_) return std::nullopt;
        return Pacing(*room.publisher_observer_);
    }
#endif

    void OnSignalingChange(webrtc::PeerConnectionInterface::SignalingState) override {}
    void OnAddStream(webrtc::scoped_refptr<webrtc::MediaStreamInterface>) override {}
    void OnRemoveStream(webrtc::scoped_refptr<webrtc::MediaStreamInterface>) override {}
    void OnDataChannel(webrtc::scoped_refptr<webrtc::DataChannelInterface> data_channel) override {
        if (!data_channel) return;
        if (auto room = room_.lock()) {
            room->callback_gate_->Post([room, data_channel, generation = generation_]() {
                room->OnRemoteDataChannel(data_channel, generation);
            });
        }
    }
    
    void OnRenegotiationNeeded() override {
        if (auto room = room_.lock()) {
            room->callback_gate_->Post([room, type = pc_type_, generation = generation_]() {
                room->OnRenegotiationNeeded(type, generation);
            });
        }
    }

    void OnIceConnectionChange(webrtc::PeerConnectionInterface::IceConnectionState new_state) override {
        if (auto room = room_.lock()) {
            std::string state_str = "Unknown";
            switch (new_state) {
                case webrtc::PeerConnectionInterface::kIceConnectionNew: state_str = "New"; break;
                case webrtc::PeerConnectionInterface::kIceConnectionChecking: state_str = "Checking"; break;
                case webrtc::PeerConnectionInterface::kIceConnectionConnected: state_str = "Connected"; break;
                case webrtc::PeerConnectionInterface::kIceConnectionCompleted: state_str = "Completed"; break;
                case webrtc::PeerConnectionInterface::kIceConnectionFailed: state_str = "Failed"; break;
                case webrtc::PeerConnectionInterface::kIceConnectionDisconnected: state_str = "Disconnected"; break;
                case webrtc::PeerConnectionInterface::kIceConnectionClosed: state_str = "Closed"; break;
                default: break;
            }
            room->Log("WEBRTC", "ICE_STATE", "PC (" + std::string(pc_type_ == 0 ? "Publisher" : "Subscriber") + ") ICE state changed to: " + state_str);
            if (new_state == webrtc::PeerConnectionInterface::kIceConnectionConnected ||
                new_state == webrtc::PeerConnectionInterface::kIceConnectionCompleted) {
                room->callback_gate_->Post([room, type = pc_type_, generation = generation_]() {
                    room->OnIceConnected(generation, type);
                });
            } else if (new_state == webrtc::PeerConnectionInterface::kIceConnectionDisconnected) {
                room->callback_gate_->Post([room, type = pc_type_, generation = generation_]() {
                    room->OnIceConnectionDisconnected(type, generation);
                });
            } else if (new_state == webrtc::PeerConnectionInterface::kIceConnectionFailed) {
                room->callback_gate_->Post([room, type = pc_type_, generation = generation_]() {
                    room->OnIceConnectionFailed(type, generation);
                });
            }
        }
    }
    void OnConnectionChange(webrtc::PeerConnectionInterface::PeerConnectionState new_state) override {
        if (auto room = room_.lock()) {
            std::string state_str = "Unknown";
            switch (new_state) {
                case webrtc::PeerConnectionInterface::PeerConnectionState::kNew: state_str = "New"; break;
                case webrtc::PeerConnectionInterface::PeerConnectionState::kConnecting: state_str = "Connecting"; break;
                case webrtc::PeerConnectionInterface::PeerConnectionState::kConnected: state_str = "Connected"; break;
                case webrtc::PeerConnectionInterface::PeerConnectionState::kDisconnected: state_str = "Disconnected"; break;
                case webrtc::PeerConnectionInterface::PeerConnectionState::kFailed: state_str = "Failed"; break;
                case webrtc::PeerConnectionInterface::PeerConnectionState::kClosed: state_str = "Closed"; break;
                default: break;
            }
            room->Log("WEBRTC", "PC_STATE", "PC (" + std::string(pc_type_ == 0 ? "Publisher" : "Subscriber") + ") transport state changed to: " + state_str);
            room->callback_gate_->Post([room, type = pc_type_, new_state, generation = generation_]() {
                room->OnPeerConnectionStateChanged(type, new_state, generation);
            });
        }
    }

    void OnIceGatheringChange(webrtc::PeerConnectionInterface::IceGatheringState) override {}
    
    void OnIceCandidate(const webrtc::IceCandidateInterface* candidate) override {
        std::string sdp;
        candidate->ToString(&sdp);
        std::string sdp_mid = candidate->sdp_mid();
        int sdp_mline_index = candidate->sdp_mline_index();

        if (auto room = room_.lock()) {
            room->Log("SIGNAL", "LOCAL_ICE", "Local ICE candidate collected: target=" +
                std::string(pc_type_ == 0 ? "Publisher" : "Subscriber") +
                ", detail=[omitted]");
            room->callback_gate_->Post([room, sdp, sdp_mid, sdp_mline_index, type = pc_type_, generation = generation_]() {
                room->OnLocalIceCandidate(sdp, sdp_mid, sdp_mline_index, type, generation);
            });
        }
    }

    void OnTrack(webrtc::scoped_refptr<webrtc::RtpTransceiverInterface> transceiver) override {
        if (auto room = room_.lock()) {
            if (transceiver && transceiver->receiver()) {
                auto receiver = transceiver->receiver();
                auto track = receiver->track();
                room->Log("WEBRTC", "ON_TRACK", "WebRTC Transceiver OnTrack (Kind: " + (track ? std::string(track->kind()) : "null") + ", ID: " + (track ? track->id() : "null") + ")");
                room->PostRemoteTrack(receiver, track, generation_);
            }
        }
    }

    void OnAddTrack(webrtc::scoped_refptr<webrtc::RtpReceiverInterface> receiver,
                    const std::vector<webrtc::scoped_refptr<webrtc::MediaStreamInterface>>& streams) override {
        if (auto room = room_.lock()) {
            if (receiver) {
                auto track = receiver->track();
                room->Log("WEBRTC", "ON_ADD_TRACK", "WebRTC Receiver OnAddTrack (Kind: " + (track ? std::string(track->kind()) : "null") + ", ID: " + (track ? track->id() : "null") + ")");
                room->PostRemoteTrack(receiver, track, generation_);
            }
        }
    }

private:
    std::weak_ptr<Room> room_;
    int pc_type_; // 0 = Publisher, 1 = Subscriber
    const uint64_t generation_;
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    telemetry::PublisherPacing pacing_;
#endif
};

#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
std::optional<telemetry::PublisherPacing> telemetry::ReadPublisherPacing(Room& room, uint64_t generation) {
    return RoomPeerConnectionObserver::CurrentPacing(room, generation);
}
#endif

class RoomDataChannelObserver : public webrtc::DataChannelObserver {
public:
    RoomDataChannelObserver(std::shared_ptr<Room> room,
                            RoomDataChannelRole role,
                            uint64_t generation,
                            webrtc::DataChannelInterface* channel)
        : room_(room), role_(role), generation_(generation), channel_(channel) {}

    void OnStateChange() override {
        if (!channel_) return;
        const auto state = channel_->state();
        if (auto room = room_.lock()) {
            room->callback_gate_->Post(
                [room, role = role_, state, generation = generation_,
                 channel = channel_]() {
                    if (role == RoomDataChannelRole::DataTrack) {
                        room->OnDataTrackChannelStateChanged(state, generation, channel);
                    } else {
                        room->OnDataChannelStateChanged(
                            role == RoomDataChannelRole::Reliable, state, generation, channel);
                    }
                });
        }
    }

    void OnMessage(const webrtc::DataBuffer& buffer) override {
        if (auto room = room_.lock()) {
            if (role_ == RoomDataChannelRole::DataTrack) {
                if (!buffer.binary) {
                    return;
                }
                std::vector<uint8_t> payload(buffer.data.data(), buffer.data.data() + buffer.data.size());
                room->callback_gate_->Post([room, payload = std::move(payload), generation = generation_]() {
                    room->OnIncomingDataTrackPacket(payload, generation);
                });
                return;
            }
            std::vector<uint8_t> payload(buffer.data.data(), buffer.data.data() + buffer.data.size());
            room->callback_gate_->Post([room, payload = std::move(payload), generation = generation_]() {
                room->OnIncomingDataPacket(payload, "", "", generation);
            });
        }
    }

    void OnBufferedAmountChange(uint64_t previous_amount) override {
        if (auto room = room_.lock()) {
            room->callback_gate_->Post([room, previous_amount, role = role_, generation = generation_]() {
                if (role == RoomDataChannelRole::DataTrack) {
                    room->OnDataTrackChannelBufferedAmountLow(generation);
                } else {
                    room->OnDataChannelBufferedAmountLow(
                        previous_amount, role == RoomDataChannelRole::Reliable, generation);
                }
            });
        }
    }

private:
    std::weak_ptr<Room> room_;
    RoomDataChannelRole role_;
    const uint64_t generation_;
    webrtc::DataChannelInterface* const channel_;
};

std::shared_ptr<webrtc::PeerConnectionObserver> Room::CreatePeerConnectionObserver(int pc_type, uint64_t generation) {
    return std::make_shared<RoomPeerConnectionObserver>(shared_from_this(), pc_type, generation);
}

void Room::InitializePeerConnectionCapabilities(
    webrtc::PeerConnectionInterface* publisher, bool single_pc_mode, bool video_enabled) {
    if (!single_pc_mode || !video_enabled) return;

    // LiveKit 1.13.6's Pion MediaEngine keeps the codecs from the first video
    // m-line when MediaEngine copying is disabled. Advertise the complete
    // capability set before any strictly codec-limited local publication.
    // Inactive avoids allocating a downstream track without an MSID; Pion also
    // excludes a remote-inactive transceiver from AddTrack reuse. Actual media
    // keeps its own sendonly/recvonly transceivers and publication preferences.
    webrtc::RtpTransceiverInit init;
    init.direction = webrtc::RtpTransceiverDirection::kInactive;
    const auto result = publisher->AddTransceiver(webrtc::MediaType::VIDEO, init);
    if (!result.ok()) {
        throw OperationError(OperationKind::Connect,
                             OperationErrorCode::PeerConnectionCreateFailed,
                             "create_video_capability_transceiver",
                             result.error().message());
    }
}

std::shared_ptr<webrtc::DataChannelObserver> Room::CreateDataChannelObserver(
    RoomDataChannelRole role,
    uint64_t generation,
    webrtc::DataChannelInterface* channel) {
    return std::make_shared<RoomDataChannelObserver>(
        shared_from_this(), role, generation, channel);
}

void Room::PostRemoteTrack(webrtc::scoped_refptr<webrtc::RtpReceiverInterface> receiver,
                           webrtc::scoped_refptr<webrtc::MediaStreamTrackInterface> track, uint64_t generation) {
    // Protect asynchronous metadata resolution; duplicates reuse the same hook.
    EnsureReceiverCryptoGate(receiver, generation);
    callback_gate_->Post([weak = weak_from_this(), receiver, track, generation]() {
        if (auto room = weak.lock()) room->OnRemoteTrackAdded(receiver, track, generation);
    });
}

std::shared_ptr<MediaReceiverGate> Room::EnsureReceiverCryptoGate(
    webrtc::scoped_refptr<webrtc::RtpReceiverInterface> receiver, uint64_t generation) {
    if (!receiver) return {};
    std::shared_ptr<MediaReceiverGate> gate;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsNativeGenerationCurrentLocked(generation) ||
            !e2ee_manager_ || !e2ee_manager_->enabled()) return {};
        std::erase_if(receiver_crypto_gates_, [](const auto& entry) { return entry.second.expired(); });
        auto& slot = receiver_crypto_gates_[{generation, receiver.get()}];
        if (auto existing = slot.lock()) return existing;
        gate = CreateMediaReceiverGate();
        slot = gate;
    }
    // RtpReceiver dispatches to its worker; never hold room_mutex_ here.
    receiver->SetFrameTransformer(gate->Hook());
    return gate;
}

bool Room::IsNativeGenerationCurrentLocked(uint64_t generation) const {
    // Zero is retained only for legacy synchronous API callers before Connect.
    return !retired() && generation == session_generation_.load(std::memory_order_acquire) &&
        generation == installed_session_generation_;
}

bool Room::AdmitListener(const ListenerDeliveryContext& context,
                         const std::shared_ptr<RoomListener>& listener) const {
    std::lock_guard lock(room_mutex_);
    // Zero is an actual pre-Connect generation here, never a wildcard.
    return !retired() && listener &&
        context.generation == session_generation_.load(std::memory_order_acquire) &&
        (!context.require_installed_owner || context.generation == installed_session_generation_) &&
        (!context.required_state || connection_state_ == *context.required_state) &&
        (!context.require_reconnect || (reconnect_active_ && !reconnect_disabled_)) &&
        (!context.e2ee_owner || context.e2ee_owner == e2ee_manager_) &&
        (!context.encryption_revision ||
            (context.e2ee_owner == e2ee_manager_ && (!context.e2ee_owner ||
             context.e2ee_owner->data_packet_state().policy_revision == *context.encryption_revision))) &&
        (!context.media_encryption_binding ||
            (!context.media_encryption_binding->retired.load(std::memory_order_acquire) &&
             (!context.media_encryption_binding->binding_active ||
              context.media_encryption_binding->binding_active->load(std::memory_order_acquire)))) &&
        std::find(listeners_.begin(), listeners_.end(), listener) != listeners_.end();
}

bool Room::AdmitStreamHandler(const ListenerDeliveryContext& context) const {
    std::lock_guard lock(room_mutex_);
    return !retired() &&
        context.generation == session_generation_.load(std::memory_order_acquire) &&
        (!context.require_installed_owner || context.generation == installed_session_generation_) &&
        (!context.required_state || connection_state_ == *context.required_state) &&
        (!context.require_reconnect || (reconnect_active_ && !reconnect_disabled_)) &&
        (!context.e2ee_owner || context.e2ee_owner == e2ee_manager_) &&
        (!context.encryption_revision ||
            (context.e2ee_owner == e2ee_manager_ && (!context.e2ee_owner ||
             context.e2ee_owner->data_packet_state().policy_revision == *context.encryption_revision))) &&
        (!context.media_encryption_binding ||
            (!context.media_encryption_binding->retired.load(std::memory_order_acquire) &&
             (!context.media_encryption_binding->binding_active ||
              context.media_encryption_binding->binding_active->load(std::memory_order_acquire))));
}

void Room::BeforeNativeEventCommit(uint64_t generation) {
    std::shared_ptr<ConnectAttemptInstrumentation> hooks;
    {
        std::lock_guard lock(room_mutex_);
        hooks = connect_attempt_instrumentation_;
    }
    if (hooks && hooks->before_native_event_commit) hooks->before_native_event_commit(generation);
}

void Room::DeliverRepublishedTrack(uint64_t generation, const std::string& previous_sid,
                                   std::shared_ptr<TrackPublication> publication) {
    std::vector<std::shared_ptr<RoomListener>> listeners;
    std::shared_ptr<ConnectAttemptInstrumentation> hooks;
    {
        std::lock_guard lock(room_mutex_);
        hooks = connect_attempt_instrumentation_;
        listeners = listeners_;
    }
    if (hooks && hooks->before_republish_listener_delivery) hooks->before_republish_listener_delivery(generation);
    for (const auto& listener : listeners) {
        try {
            DeliverListener({generation, ConnectionState::Connected, true, true}, listener,
                [&](RoomListener& target) { target.OnLocalTrackRepublished(previous_sid, publication); });
        } catch (...) {
            // An application listener cannot strand reconnect ownership cleanup.
        }
    }
}

const char* ToString(RoomDisconnectReason reason) {
    switch (reason) {
    case RoomDisconnectReason::UserLeave: return "USER_LEAVE";
    case RoomDisconnectReason::NetworkError: return "NETWORK_ERROR";
    case RoomDisconnectReason::ServerShutdown: return "SERVER_SHUTDOWN";
    case RoomDisconnectReason::DuplicateIdentity: return "DUPLICATE_IDENTITY";
    case RoomDisconnectReason::ParticipantRemoved: return "PARTICIPANT_REMOVED";
    case RoomDisconnectReason::RoomDeleted: return "ROOM_DELETED";
    case RoomDisconnectReason::RoomClosed: return "ROOM_CLOSED";
    case RoomDisconnectReason::StateMismatch: return "STATE_MISMATCH";
    case RoomDisconnectReason::JoinFailure: return "JOIN_FAILURE";
    case RoomDisconnectReason::Migration: return "MIGRATION";
    case RoomDisconnectReason::SignalClose: return "SIGNAL_CLOSE";
    case RoomDisconnectReason::UserUnavailable: return "USER_UNAVAILABLE";
    case RoomDisconnectReason::UserRejected: return "USER_REJECTED";
    case RoomDisconnectReason::SipTrunkFailure: return "SIP_TRUNK_FAILURE";
    case RoomDisconnectReason::ConnectionTimeout: return "CONNECTION_TIMEOUT";
    case RoomDisconnectReason::MediaFailure: return "MEDIA_FAILURE";
    case RoomDisconnectReason::AgentError: return "AGENT_ERROR";
    case RoomDisconnectReason::Unknown: return "UNKNOWN";
    }
    return "UNKNOWN";
}

RoomDisconnectReason Room::ToRoomDisconnectReason(proto::DisconnectReason reason) {
    switch (reason) {
    case proto::CLIENT_INITIATED:
        return RoomDisconnectReason::UserLeave;
    case proto::DUPLICATE_IDENTITY:
        return RoomDisconnectReason::DuplicateIdentity;
    case proto::SERVER_SHUTDOWN:
        return RoomDisconnectReason::ServerShutdown;
    case proto::PARTICIPANT_REMOVED:
        return RoomDisconnectReason::ParticipantRemoved;
    case proto::ROOM_DELETED:
        return RoomDisconnectReason::RoomDeleted;
    case proto::ROOM_CLOSED:
        return RoomDisconnectReason::RoomClosed;
    case proto::STATE_MISMATCH:
        return RoomDisconnectReason::StateMismatch;
    case proto::JOIN_FAILURE:
        return RoomDisconnectReason::JoinFailure;
    case proto::MIGRATION:
        return RoomDisconnectReason::Migration;
    case proto::SIGNAL_CLOSE:
        return RoomDisconnectReason::SignalClose;
    case proto::USER_UNAVAILABLE:
        return RoomDisconnectReason::UserUnavailable;
    case proto::USER_REJECTED:
        return RoomDisconnectReason::UserRejected;
    case proto::SIP_TRUNK_FAILURE:
        return RoomDisconnectReason::SipTrunkFailure;
    case proto::CONNECTION_TIMEOUT:
        return RoomDisconnectReason::ConnectionTimeout;
    case proto::MEDIA_FAILURE:
        return RoomDisconnectReason::MediaFailure;
    case proto::AGENT_ERROR:
        return RoomDisconnectReason::AgentError;
    default:
        return RoomDisconnectReason::Unknown;
    }
}

proto::DisconnectReason Room::ToProtoDisconnectReason(RoomDisconnectReason reason) {
    switch (reason) {
    case RoomDisconnectReason::UserLeave:
        return proto::CLIENT_INITIATED;
    case RoomDisconnectReason::DuplicateIdentity:
        return proto::DUPLICATE_IDENTITY;
    case RoomDisconnectReason::ServerShutdown:
        return proto::SERVER_SHUTDOWN;
    case RoomDisconnectReason::ParticipantRemoved:
        return proto::PARTICIPANT_REMOVED;
    case RoomDisconnectReason::RoomDeleted:
        return proto::ROOM_DELETED;
    case RoomDisconnectReason::StateMismatch:
        return proto::STATE_MISMATCH;
    case RoomDisconnectReason::JoinFailure:
        return proto::JOIN_FAILURE;
    case RoomDisconnectReason::Migration:
        return proto::MIGRATION;
    case RoomDisconnectReason::SignalClose:
        return proto::SIGNAL_CLOSE;
    case RoomDisconnectReason::RoomClosed:
        return proto::ROOM_CLOSED;
    case RoomDisconnectReason::UserUnavailable:
        return proto::USER_UNAVAILABLE;
    case RoomDisconnectReason::UserRejected:
        return proto::USER_REJECTED;
    case RoomDisconnectReason::SipTrunkFailure:
        return proto::SIP_TRUNK_FAILURE;
    case RoomDisconnectReason::ConnectionTimeout:
        return proto::CONNECTION_TIMEOUT;
    case RoomDisconnectReason::MediaFailure:
        return proto::MEDIA_FAILURE;
    case RoomDisconnectReason::AgentError:
        return proto::AGENT_ERROR;
    case RoomDisconnectReason::NetworkError:
    case RoomDisconnectReason::Unknown:
    default:
        return proto::UNKNOWN_REASON;
    }
}

Room::Room(asio::any_io_executor executor, std::shared_ptr<void> executor_lifetime)
    : executor_lifetime_(std::move(executor_lifetime))
    , callback_gate_(std::make_shared<ExecutorCallbackGate>(executor, executor_lifetime_))
    , executor_(executor)
    , send_layer_strand_(asio::make_strand(executor)) {
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    const char* receive_probe = std::getenv("COHAVORA_RECEIVED_FRAME_DIAGNOSTIC");
    received_frame_diagnostics_enabled_ = receive_probe &&
        receive_probe[0] == '1' && receive_probe[1] == '\0';
#endif
    CrashHandler::InstallSignalHandlers();
}

void Room::Log(const std::string& cat, const std::string& tag, const std::string& msg) {
    auto admission = callback_gate_->Enter();
    if (!admission) return;
    LogHandler h;
    {
        std::lock_guard lock(log_handler_mutex_);
        h = log_handler_;
    }
    if (h) {
        h(secure_log::SanitizeForOutput(cat),
          secure_log::SanitizeForOutput(tag),
          secure_log::SanitizeForOutput(msg));
    }
}

void Room::DeliverConnectionStateChanged(uint64_t generation, ConnectionState state) {
    std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
    {
        std::lock_guard lock(room_mutex_);
        if (retired_.load(std::memory_order_acquire) ||
            generation != session_generation_.load(std::memory_order_acquire) ||
            connection_state_ != state) {
            return;
        }
        listeners_snapshot = listeners_;
    }

    for (const auto& listener : listeners_snapshot) {
        try {
            DeliverListener({generation, state}, listener, [&](RoomListener& target) {
                target.OnConnectionStateChanged(state);
            });
        } catch (...) {
            // Listener failures cannot interrupt lifecycle ownership cleanup.
        }
    }
}

void Room::DeliverLifecycleListenerEvent(LifecycleListenerDelivery delivery) {
    std::shared_ptr<ConnectAttemptInstrumentation> instrumentation_hooks;
    {
        std::lock_guard lock(room_mutex_);
        instrumentation_hooks = connect_attempt_instrumentation_;
    }

    // Instrumentation can stop an accepted event after its state commit. Replacement
    // invalidation still happens in the production validation below.
    if (instrumentation_hooks && instrumentation_hooks->before_lifecycle_listener_delivery) {
        instrumentation_hooks->before_lifecycle_listener_delivery(
            delivery.generation, delivery.required_state);
    }

    for (const auto& listener : delivery.listeners) {
        try {
            DeliverListener({delivery.generation, delivery.required_state}, listener, [&](RoomListener& target) {
                target.OnConnectionStateChanged(delivery.required_state);
            });
        } catch (...) {
            // Listener failures cannot interrupt lifecycle ownership cleanup.
        }
    }

    for (const auto& listener : delivery.listeners) {
        try {
            DeliverListener({delivery.generation, delivery.required_state}, listener, [&](RoomListener& target) {
                switch (delivery.kind) {
                case LifecycleListenerEventKind::Connected:
                    target.OnConnected();
                    break;
                case LifecycleListenerEventKind::Disconnected:
                    target.OnDisconnected(delivery.reason, delivery.detail);
                    break;
                case LifecycleListenerEventKind::Reconnecting:
                    target.OnReconnecting();
                    break;
                case LifecycleListenerEventKind::Reconnected:
                    target.OnReconnected();
                    break;
                }
            });
        } catch (...) {
            // Listener failures cannot interrupt lifecycle ownership cleanup.
        }
    }
}

bool Room::EnsureMediaRuntime() {
    std::lock_guard lock(media_runtime_mutex_);
    if (!media_runtime_) media_runtime_ = KernelRuntime::Acquire();
    return static_cast<bool>(media_runtime_);
}

Room::~Room() {
    Disconnect();
}

void Room::Retire() {
    // Serialize repeated worker requests, but never hold room_mutex_ while
    // waiting for I/O callbacks or WebRTC proxy/owner-thread operations.
    std::unique_lock retire_lock(retirement_mutex_);
    retired_.store(true, std::memory_order_release);
    callback_gate_->Close();
    Disconnect();
    // Also cover a pre-connect Room whose Disconnect fast path has no
    // installed transport but still owns pending timers or receive buffers.
    CancelPendingOperations(OperationErrorCode::Cancelled, "retire", "room is retired");
    callback_gate_->WaitForDrain();
    std::vector<std::shared_ptr<RoomListener>> listeners;
    std::unordered_map<std::string, TextStreamHandler> text_handlers;
    std::unordered_map<std::string, ByteStreamHandler> byte_handlers;
    LogHandler log;
    {
        std::lock_guard lock(room_mutex_);
        CancelIceDisconnectWatchLocked(-1);
        listeners.swap(listeners_);
        text_handlers.swap(text_stream_handlers_);
        byte_handlers.swap(byte_stream_handlers_);
        local_data_track_schemas_.clear();
        remote_data_track_schemas_.clear();
    }
    {
        std::lock_guard log_lock(log_handler_mutex_);
        log = std::move(log_handler_);
    }
    retire_lock.unlock(); // Application-owned callback destructors run unlocked.
    for (const auto& listener : listeners) {
        if (!listener) continue;
        try {
            listener->OnRoomEos();
        } catch (...) {
            // Listener failures cannot interrupt retirement cleanup.
        }
    }
}

ConnectionState Room::connection_state() const {
    std::lock_guard lock(room_mutex_);
    return connection_state_;
}

RoomDisconnectReason Room::disconnect_reason() const {
    std::lock_guard lock(room_mutex_);
    return disconnect_reason_;
}

std::shared_ptr<LocalParticipant> Room::local_participant() const {
    std::lock_guard lock(room_mutex_);
    return local_participant_;
}

std::map<std::string, std::shared_ptr<RemoteParticipant>> Room::remote_participants() const {
    std::lock_guard lock(room_mutex_);
    return remote_participants_;
}

std::shared_ptr<RemoteParticipant> Room::remote_participant(const std::string& identity) const {
    if (identity.empty()) return nullptr;
    std::lock_guard lock(room_mutex_);
    return RemoteParticipantByIdentityLocked(identity);
}

ParticipantTicket Room::remote_participant_ticket(const std::shared_ptr<RemoteParticipant>& participant) const {
    std::lock_guard lock(room_mutex_);
    return FindMembershipLocked(participant);
}

bool Room::has_remote_participant(const std::string& identity, const std::string& sid) const {
    if (identity.empty() || sid.empty()) return false;
    std::lock_guard lock(room_mutex_);
    const auto it = remote_participants_.find(sid);
    if (it == remote_participants_.end()) return false;
    const auto member = FindMembershipLocked(it->second);
    return member && member->key.sid == sid && member->key.identity == identity &&
        member->active.load(std::memory_order_acquire);
}

std::shared_ptr<RemoteParticipant> Room::RemoteParticipantByIdentityLocked(const std::string& identity) const {
    for (const auto& [sid, participant] : remote_participants_) {
        (void)sid;
        if (participant && participant->identity() == identity) {
            return participant;
        }
    }
    return nullptr;
}

bool Room::ComputeParticipantEncryptedLocked(
    const std::shared_ptr<Participant>& participant) const {
    if (!participant) return false;
    size_t total_count = 0;
    size_t encrypted_count = 0;
    for (const auto& [sid, pub] : participant->tracks()) {
        (void)sid;
        if (!pub) continue;
        ++total_count;
        const auto enc = pub->encryption();
        if (enc == TrackEncryption::Gcm || enc == TrackEncryption::Custom) {
            ++encrypted_count;
        }
    }
    if (participant.get() == local_participant_.get()) {
        for (const auto& [handle, entry] : local_data_tracks_) {
            (void)handle;
            if (!entry || entry->unpublished) continue;
            ++total_count;
            if (entry->info.uses_e2ee) {
                ++encrypted_count;
            }
        }
    } else if (const auto remote = std::dynamic_pointer_cast<const RemoteParticipant>(participant)) {
        for (const auto& [sid, dt] : remote->data_tracks()) {
            (void)sid;
            if (!dt || !dt->IsPublished()) continue;
            ++total_count;
            if (dt->uses_e2ee()) {
                ++encrypted_count;
            }
        }
    }
    return total_count > 0 && encrypted_count == total_count;
}

bool Room::RefreshParticipantEncryptionStatusLocked(
    const std::shared_ptr<Participant>& participant,
    bool* new_status) {
    if (!participant) {
        if (new_status) *new_status = false;
        return false;
    }
    const bool next = ComputeParticipantEncryptedLocked(participant);
    if (new_status) *new_status = next;
    if (participant->is_encrypted() == next) {
        return false;
    }
    participant->set_is_encrypted(next);
    return true;
}

void Room::BindLocalStreamWriterHandlersLocked() {
    if (!local_participant_) return;
    std::weak_ptr<Room> weak_self = weak_from_this();
    const auto generation = installed_session_generation_;
    const auto sender = local_participant_.get(); // Handler is owned by this participant.
    local_participant_->SetCreateTextStreamWriterHandler(
        [weak_self, generation, sender](const std::string& topic,
                    const std::map<std::string, std::string>& attributes,
                    const std::string& stream_id,
                    std::optional<std::size_t> total_size,
                    const std::string& reply_to_id,
                    const std::vector<std::string>& destination_identities)
            -> std::shared_ptr<TextStreamWriter> {
            if (auto self = weak_self.lock()) {
                std::string sender_id;
                auto publish = self->MakeStreamPublisher(sender_id, generation, sender);
                return std::make_shared<TextStreamWriter>(std::move(publish),
                    topic, attributes, stream_id, total_size, reply_to_id, destination_identities, sender_id);
            }
            return nullptr;
        });
    local_participant_->SetCreateByteStreamWriterHandler(
        [weak_self, generation, sender](const std::string& name,
                    const std::string& topic,
                    const std::map<std::string, std::string>& attributes,
                    const std::string& stream_id,
                    std::optional<std::size_t> total_size,
                    const std::string& mime_type,
                    const std::vector<std::string>& destination_identities)
            -> std::shared_ptr<ByteStreamWriter> {
            if (auto self = weak_self.lock()) {
                std::string sender_id;
                auto publish = self->MakeStreamPublisher(sender_id, generation, sender);
                return std::make_shared<ByteStreamWriter>(std::move(publish),
                    name, topic, attributes, stream_id, total_size, mime_type, destination_identities, sender_id);
            }
            return nullptr;
        });
}

void Room::BindLocalRpcHandlerLocked() {
    if (!local_participant_) return;
    std::weak_ptr<Room> weak_self = weak_from_this();
    const auto generation = installed_session_generation_;
    const auto sender = local_participant_.get();
    local_participant_->SetSendRpcHandler(
        [weak_self, generation, sender](const RpcPacket& packet)
            -> asio::awaitable<std::string> {
            auto self = weak_self.lock();
            if (!self) {
                throw RpcError(RpcErrorCode::NETWORK_ERROR,
                               "local participant session expired");
            }
            co_return co_await self->SendRpcRequest(packet, generation, sender);
        });
}

std::shared_ptr<const proto::JoinResponse> Room::join_response() const {
    std::lock_guard lock(room_mutex_);
    return join_response_;
}

std::vector<std::string> Room::enabled_publish_codecs() const {
    std::lock_guard lock(room_mutex_);
    return enabled_publish_codecs_;
}

RoomInfo Room::room_info() const {
    std::lock_guard lock(room_mutex_);
    return room_info_;
}

std::optional<TrackSubscriptionPermission> Room::track_subscription_permission(
    const std::string& participant_sid,
    const std::string& track_sid) const {
    std::lock_guard lock(room_mutex_);
    const auto it = track_subscription_permissions_.find({participant_sid, track_sid});
    if (it == track_subscription_permissions_.end()) {
        return std::nullopt;
    }
    return TrackSubscriptionPermission{participant_sid, track_sid, it->second};
}

std::vector<std::shared_ptr<RoomListener>> Room::GetListenersSnapshot() const {
    std::lock_guard lock(room_mutex_);
    return listeners_;
}

void Room::AddListener(std::shared_ptr<RoomListener> listener) {
    std::lock_guard lock(room_mutex_);
    if (!retired() && listener) {
        listeners_.push_back(listener);
    }
}

void Room::RemoveListener(std::shared_ptr<RoomListener> listener) {
    std::lock_guard lock(room_mutex_);
    listeners_.erase(std::remove(listeners_.begin(), listeners_.end(), listener), listeners_.end());
}

void Room::SetSessionTelemetry(
    std::weak_ptr<telemetry::SessionTelemetry> telemetry) {
    std::lock_guard lock(room_mutex_);
    session_telemetry_ = std::move(telemetry);
}


void Room::SetDiagnosticContext(diagnostic::Context context) {
    std::lock_guard lock(room_mutex_);
    diagnostic_context_ = context;
}

std::shared_ptr<diagnostic::SdpNegotiationTrace> Room::SdpTraceLocked(
    diagnostic::SdpRole role, uint64_t generation, bool new_round, bool ice_restart) {
    auto& current = role == diagnostic::SdpRole::Publisher
        ? publisher_sdp_trace_ : subscriber_sdp_trace_;
    if (current && !new_round) return current;
    if (current) current->Finish(diagnostic::Outcome::Cancelled, diagnostic::SdpReason::Superseded);
    static std::atomic<uint64_t> next_round{0};
    auto context = diagnostic_context_;
    if (context.parent_operation_id.View().empty()) context.parent_operation_id = context.operation_id;
    context.operation_id.Assign("sdp_" + std::to_string(++next_round));
    context.room_generation = generation;
    context.has_room_generation = true;
    current = std::make_shared<diagnostic::SdpNegotiationTrace>(context, role, ice_restart);
    if (!new_round) current->Finish(diagnostic::Outcome::Failure, diagnostic::SdpReason::UnexpectedMessage);
    return current;
}

void Room::EmitDiagnostic(diagnostic::Event event) const noexcept {
    {
        std::lock_guard lock(room_mutex_);
        event.context.anonymous_session_id =
            diagnostic_context_.anonymous_session_id;
        if (event.context.parent_operation_id.View().empty())
            event.context.parent_operation_id =
                diagnostic_context_.parent_operation_id;
        event.context.session_generation =
            diagnostic_context_.session_generation;
        event.context.has_session_generation =
            diagnostic_context_.has_session_generation;
    }
    event.thread_role = diagnostic::ThreadRole::Session;
    diagnostic::EmitBusinessEvent(event);
}

void Room::EmitPublisherVideoFormat(
    diagnostic::VideoFormatDiagnosticRow format,
    uint64_t generation,
    const std::shared_ptr<diagnostic::SdpNegotiationTrace>& trace,
    diagnostic::ThreadRole thread) const noexcept {
    diagnostic::Context context;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsNativeGenerationCurrentLocked(generation) ||
            (trace && publisher_sdp_trace_ != trace)) return;
        context = diagnostic_context_;
    }
    if (trace) {
        trace->RecordVideoFormat(format, thread);
        return;
    }
    // Preferences and preflight precede CreateOffer, so there is no SDP round
    // yet. Zero sequence deliberately avoids inventing a negotiation round.
    diagnostic::Event event;
    event.SetVideoFormat(format);
    event.context = context;
    event.context.room_generation = generation;
    event.context.has_room_generation = true;
    event.sdp_role = diagnostic::SdpRole::Publisher;
    event.thread_role = thread;
    event.media_kind = diagnostic::MediaKind::Video;
    event.outcome = format.valid ? diagnostic::Outcome::Success : diagnostic::Outcome::Failure;
    diagnostic::EmitBusinessEvent(event);
}

void Room::TracePublisherSdpFormats(
    const std::string& sdp,
    bool answer,
    uint64_t generation,
    const std::shared_ptr<diagnostic::SdpNegotiationTrace>& trace) const noexcept {
    try {
        webrtc::SdpParseError ignored;
        const auto description = webrtc::CreateSessionDescription(
            answer ? webrtc::SdpType::kAnswer : webrtc::SdpType::kOffer, sdp, &ignored);
        if (!description || !description->description()) return;
        const auto& contents = description->description()->contents();
        for (std::size_t index = 0; index < contents.size(); ++index) {
            const auto& content = contents[index];
            const auto* media = content.media_description();
            if (content.rejected || !media || !media->as_video()) continue;
            const auto direction = media->direction();
            // An answer's recv direction describes the publisher's sending
            // section. Single-PC incoming-only video belongs to subscribers.
            const bool sending = direction == webrtc::RtpTransceiverDirection::kSendRecv ||
                direction == (answer ? webrtc::RtpTransceiverDirection::kRecvOnly
                                     : webrtc::RtpTransceiverDirection::kSendOnly);
            if (!sending) continue;
            for (const auto& codec : media->codecs()) {
                if (auto row = VideoFormatRow(codec.name, codec.params,
                    answer ? diagnostic::VideoFormatSource::RemoteAnswer : diagnostic::VideoFormatSource::LocalOffer,
                    codec.id, index)) {
                    EmitPublisherVideoFormat(*row, generation, trace);
                }
            }
        }
    } catch (...) {
        // Diagnostic extraction cannot reject or mutate a business SDP.
    }
}

void Room::TracePublisherSenderFormats(
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc,
    uint64_t generation,
    std::shared_ptr<diagnostic::SdpNegotiationTrace> trace) noexcept {
    try {
        auto* signaling = WebRTCManager::Instance().signaling_thread();
        auto ticket = callback_gate_->Enter();
        if (!pc || !signaling || signaling->IsQuitting() || !ticket) return;
        struct Task {
            std::shared_ptr<Room> room;
            webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc;
            std::shared_ptr<diagnostic::SdpNegotiationTrace> trace;
            uint64_t generation;
            ExecutorCallbackGate::Ticket ticket;
        };
        auto* task = new Task{shared_from_this(), std::move(pc), std::move(trace), generation, std::move(ticket)};
        try {
            // Trivial closure: the owned task is destroyed in this translation
            // unit across the product/WebRTC CRT boundary.
            signaling->PostTask([task] {
                std::unique_ptr<Task> owned(task);
                try {
                    {
                        std::lock_guard lock(task->room->room_mutex_);
                        if (!task->room->IsNativeGenerationCurrentLocked(task->generation) ||
                            task->room->publisher_pc_ != task->pc ||
                            task->room->publisher_sdp_trace_ != task->trace) return;
                    }
                    const auto* remote = task->pc->remote_description();
                    for (const auto& transceiver : task->pc->GetTransceivers()) {
                        if (!transceiver) continue;
                        const auto sender = transceiver->sender();
                        const auto track = sender ? sender->track() : nullptr;
                        const auto direction = transceiver->current_direction();
                        if (!track || track->kind() != webrtc::MediaStreamTrackInterface::kVideoKind ||
                            !direction || (*direction != webrtc::RtpTransceiverDirection::kSendOnly &&
                                           *direction != webrtc::RtpTransceiverDirection::kSendRecv)) continue;
                        std::size_t media_index = 65535;
                        const auto mid = transceiver->mid();
                        if (mid && remote && remote->description()) {
                            const auto& contents = remote->description()->contents();
                            for (std::size_t index = 0; index < contents.size(); ++index) {
                                if (contents[index].mid() == *mid) { media_index = index; break; }
                            }
                        }
                        // Follow the same configured selection as the final
                        // Level check; actual emitted RTP still requires stats.
                        const auto parameters = sender->GetParameters();
                        std::set<std::tuple<int, std::uint32_t, int, int>> emitted;
                        for (const auto& encoding : parameters.encodings) {
                            const webrtc::RtpCodec* selected = encoding.codec ? &*encoding.codec :
                                (parameters.codecs.empty() ? nullptr : &parameters.codecs.front());
                            if (!selected) continue;
                            int payload = -1;
                            for (const auto& codec : parameters.codecs) {
                                if (CompareCodecName(codec.name.c_str(), selected->name.c_str()) == 0 &&
                                    codec.parameters == selected->parameters) { payload = codec.payload_type; break; }
                            }
                            if (auto row = VideoFormatRow(selected->name, selected->parameters,
                                diagnostic::VideoFormatSource::SenderParameters, payload, media_index)) {
                                if (!emitted.emplace(row->payload_type, row->profile_level_id,
                                    row->packetization_mode, row->level_asymmetry).second) continue;
                                task->room->EmitPublisherVideoFormat(*row, task->generation,
                                    task->trace, diagnostic::ThreadRole::Rtc);
                            }
                        }
                    }
                } catch (...) {}
            });
        } catch (...) {
            delete task;
        }
    } catch (...) {}
}

std::shared_ptr<MembershipState> Room::EnsureMembershipLocked(
    const std::shared_ptr<Participant>& participant,
    bool is_local) {
    if (!participant) return nullptr;

    const bool canonical = is_local
        ? local_participant_.get() == participant.get()
        : [&] {
            const auto it = remote_participants_.find(participant->sid());
            return it != remote_participants_.end() && it->second.get() == participant.get();
        }();
    if (!canonical) return nullptr;

    const auto existing = participant_memberships_.find(participant.get());
    if (existing != participant_memberships_.end() &&
        existing->second->active.load(std::memory_order_acquire)) {
        return existing->second;
    }

    ParticipantKey key;
    key.native_room_generation = session_generation_.load(std::memory_order_acquire);
    key.incarnation = next_participant_incarnation_++;
    key.sid = participant->sid();
    key.identity = participant->identity();
    auto state = std::make_shared<MembershipState>(std::move(key));
    participant_memberships_[participant.get()] = state;
    return state;
}

std::shared_ptr<MembershipState> Room::FindMembershipLocked(
    const std::shared_ptr<Participant>& participant) const {
    if (!participant) return nullptr;
    const auto it = participant_memberships_.find(participant.get());
    if (it == participant_memberships_.end()) return nullptr;
    return it->second;
}

std::shared_ptr<TrackMembershipState> Room::EnsureTrackMembershipLocked(
    const std::shared_ptr<Participant>& participant,
    const std::shared_ptr<TrackPublication>& publication) {
    if (!participant || !publication) return nullptr;
    auto participant_state = FindMembershipLocked(participant);
    if (!participant_state ||
        !participant_state->active.load(std::memory_order_acquire) ||
        participant->get_publication(publication->sid()).get() != publication.get()) {
        return nullptr;
    }

    const auto existing = track_memberships_.find(publication.get());
    if (existing != track_memberships_.end() &&
        existing->second->active.load(std::memory_order_acquire)) {
        return existing->second;
    }

    TrackKey key;
    key.participant = participant_state->key;
    key.publication_incarnation = next_publication_incarnation_++;
    key.publication_sid = publication->sid();
    auto state = std::make_shared<TrackMembershipState>(std::move(key));
    track_memberships_[publication.get()] = state;
    return state;
}

void Room::RetireTrackMembershipLocked(
    const std::shared_ptr<TrackPublication>& publication) {
    if (!publication) return;
    const auto it = track_memberships_.find(publication.get());
    if (it == track_memberships_.end()) return;
    it->second->active.store(false, std::memory_order_release);
    track_memberships_.erase(it);
}

ParticipantEvent Room::MakeParticipantEventLocked(
    ParticipantEventKind kind,
    const std::shared_ptr<Participant>& participant,
    bool is_local) {
    ParticipantEvent event;
    event.kind = kind;
    auto state = EnsureMembershipLocked(participant, is_local);
    if (!state) return event;
    event.native_room_generation = state->key.native_room_generation;
    event.participant.key = state->key;
    event.participant.ticket = state;
    event.participant.state = participant->SnapshotState();
    const auto publications = participant->tracks();
    event.participant.publications.reserve(publications.size());
    for (const auto& [_, publication] : publications) {
        auto publication_state = EnsureTrackMembershipLocked(participant, publication);
        if (!publication_state || !publication) continue;
        event.participant.publications.push_back({
            publication_state->key,
            publication_state,
            publication->SnapshotState()});
    }
    event.participant.is_local = is_local;
    return event;
}

ParticipantEvent Room::MakeTrackEventLocked(
    ParticipantEventKind kind,
    const std::shared_ptr<Participant>& participant,
    const std::shared_ptr<TrackPublication>& publication,
    bool is_local) {
    auto event = MakeParticipantEventLocked(kind, participant, is_local);
    auto track_state = EnsureTrackMembershipLocked(participant, publication);
    if (!track_state) return event;
    event.track_key = track_state->key;
    event.track_ticket = track_state;
    event.publication = publication->SnapshotState();
    return event;
}

void Room::RetireParticipantLocked(const std::shared_ptr<Participant>& participant) {
    if (!participant) return;
    const auto membership = participant_memberships_.find(participant.get());
    if (membership == participant_memberships_.end()) return;
    const auto key = membership->second->key;
    membership->second->active.store(false, std::memory_order_release);
    participant_memberships_.erase(membership);

    for (auto it = track_memberships_.begin(); it != track_memberships_.end();) {
        if (it->second->key.participant == key) {
            it->second->active.store(false, std::memory_order_release);
            it = track_memberships_.erase(it);
        } else {
            ++it;
        }
    }
}

void Room::RetireAllMembershipsLocked(std::deque<QueuedParticipantEvent>& retired_events) {
    for (auto& [participant, state] : participant_memberships_) {
        state->active.store(false, std::memory_order_release);
    }
    for (auto& [publication, state] : track_memberships_) {
        state->active.store(false, std::memory_order_release);
    }
    participant_memberships_.clear();
    track_memberships_.clear();
    active_transcription_segments_.clear();
    active_transcription_streams_.clear();
    // The caller supplies an empty local queue and releases its payloads after
    // the Room transaction. Keep the scheduled flag: a posted/running drainer
    // still owns dispatch, including any successor events added before it ends.
    retired_events.swap(participant_events_);
}

void Room::EnqueueParticipantEventLocked(ParticipantEvent event,
                                        std::shared_ptr<E2eeManager> e2ee_owner,
                                        std::optional<uint64_t> encryption_revision) {
    event.native_room_generation = session_generation_.load(std::memory_order_acquire);
    event.event_sequence = next_participant_event_sequence_++;
    if (encryption_revision) {
        event.sender.encryption_revision = *encryption_revision;
        event.sender.encryption_current = [weak = weak_from_this(),
            owner = std::weak_ptr<E2eeManager>(e2ee_owner),
            had_owner = bool(e2ee_owner), revision = *encryption_revision,
            generation = event.native_room_generation] {
            auto room = weak.lock();
            if (!room) return false;
            std::lock_guard lock(room->room_mutex_);
            auto policy = owner.lock();
            return room->IsNativeGenerationCurrentLocked(generation) &&
                (!had_owner || policy) && policy == room->e2ee_manager_ &&
                (!policy || policy->data_packet_state().policy_revision == revision);
        };
    }
    participant_events_.emplace_back(std::move(event), std::move(e2ee_owner), encryption_revision);
    const std::size_t queue_depth = participant_events_.size();
    if (queue_depth > kParticipantEventQueueWarnDepth) {
        const auto now = std::chrono::steady_clock::now();
        if (last_event_queue_depth_warn_at_.time_since_epoch().count() == 0 ||
            (now - last_event_queue_depth_warn_at_) >= std::chrono::seconds(1)) {
            last_event_queue_depth_warn_at_ = now;
#if COHAVORA_ROOM_HAS_SPDLOG
            spdlog::warn(
                "[Room] participant_events_ queue depth {} exceeded threshold {}",
                queue_depth,
                kParticipantEventQueueWarnDepth);
#endif
        }
    }
    if (participant_event_drain_scheduled_) return;

    participant_event_drain_scheduled_ = true;
    std::weak_ptr<Room> weak = weak_from_this();
    callback_gate_->Post([weak] {
        if (auto room = weak.lock()) room->DrainParticipantEvents();
    });
}

void Room::EnqueueRosterLocked() {
    if (local_participant_) {
        EnqueueParticipantEventLocked(MakeParticipantEventLocked(
            ParticipantEventKind::Upsert, local_participant_, true));
    }
    for (const auto& [sid, participant] : remote_participants_) {
        EnqueueParticipantEventLocked(MakeParticipantEventLocked(
            ParticipantEventKind::Upsert, participant, false));
        for (const auto& [track_sid, publication] : participant->tracks()) {
            const auto track = publication ? publication->track() : nullptr;
            const auto remote_publication =
                std::dynamic_pointer_cast<RemoteTrackPublication>(publication);
            if (!track || !track->rtc_track() || !remote_publication ||
                !remote_publication->is_subscribed()) {
                continue;
            }
            const auto current =
                current_remote_binding_serials_.find(remote_publication.get());
            const auto media_binding = current == current_remote_binding_serials_.end()
                ? nullptr : FindMediaBindingLocked(current->second);
            if (!media_binding ||
                !media_binding->active.load(std::memory_order_acquire)) {
                continue;
            }
            auto available = MakeTrackEventLocked(
                ParticipantEventKind::TrackAvailable,
                participant,
                publication,
                false);
            available.media_binding_key = media_binding->key;
            available.media_binding_ticket = media_binding;
            EnqueueParticipantEventLocked(std::move(available));
        }
        for (const auto& [dt_sid, dt] : participant->data_tracks()) {
            if (!dt) continue;
            auto dt_evt = MakeParticipantEventLocked(
                ParticipantEventKind::DataTrackPublished, participant, false);
            dt_evt.data_track = dt;
            dt_evt.data_track_sid = dt_sid;
            EnqueueParticipantEventLocked(std::move(dt_evt));
        }
    }
}

void Room::DrainParticipantEvents() {
    std::vector<QueuedParticipantEvent> batch;
    std::vector<std::shared_ptr<RoomListener>> listeners;
    std::size_t queue_depth_before_pop = 0;
    std::chrono::milliseconds max_dwell_ms{0};
    bool warn_depth = false;
    bool warn_dwell = false;
    {
        std::lock_guard lock(room_mutex_);
        if (participant_event_drain_paused_) {
            ++participant_event_paused_attempts_;
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        queue_depth_before_pop = participant_events_.size();
        const auto count = std::min<std::size_t>(64, participant_events_.size());
        batch.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            auto& front = participant_events_.front();
            const auto dwell = std::chrono::duration_cast<std::chrono::milliseconds>(
                now - front.enqueued_at);
            if (dwell > max_dwell_ms) {
                max_dwell_ms = dwell;
            }
            batch.push_back(std::move(front));
            participant_events_.pop_front();
        }
        if (queue_depth_before_pop > kParticipantEventQueueWarnDepth &&
            (last_event_queue_depth_log_at_.time_since_epoch().count() == 0 ||
             (now - last_event_queue_depth_log_at_) >= std::chrono::seconds(1))) {
            last_event_queue_depth_log_at_ = now;
            warn_depth = true;
        }
        if (max_dwell_ms > kParticipantEventDwellWarnThreshold &&
            (last_event_queue_dwell_warn_at_.time_since_epoch().count() == 0 ||
             (now - last_event_queue_dwell_warn_at_) >= std::chrono::seconds(1))) {
            last_event_queue_dwell_warn_at_ = now;
            warn_dwell = true;
        }
        listeners = listeners_;
    }

    if (warn_depth) {
        Log("WARNING", "EVENT_QUEUE_DEPTH",
            "Room participant event queue depth=" + std::to_string(queue_depth_before_pop) +
            " exceeded threshold=" + std::to_string(kParticipantEventQueueWarnDepth));
    }
    if (warn_dwell) {
#if COHAVORA_ROOM_HAS_SPDLOG
        spdlog::warn(
            "[Room] participant_events_ item dwell {}ms exceeded threshold {}ms (queue_depth={})",
            max_dwell_ms.count(),
            kParticipantEventDwellWarnThreshold.count(),
            queue_depth_before_pop);
#endif
        Log("WARNING", "EVENT_QUEUE_DWELL",
            "Room participant event dwell_ms=" + std::to_string(max_dwell_ms.count()) +
            " exceeded threshold_ms=" + std::to_string(kParticipantEventDwellWarnThreshold.count()) +
            " (queue_depth=" + std::to_string(queue_depth_before_pop) + ")");
    }

    for (const auto& event : batch) {
        for (const auto& listener : listeners) {
            if (!listener) continue;
            if (event.kind == ParticipantEventKind::TrackAvailable &&
                !IsMediaBindingTicketActive(
                    event.media_binding_ticket, event.media_binding_key)) {
                break;
            }
            try {
                DeliverListener({event.native_room_generation, {}, false, false,
                                 event.e2ee_owner, {}, event.encryption_revision}, listener,
                    [&](RoomListener& target) {
                        if (event.kind != ParticipantEventKind::TrackAvailable ||
                            IsMediaBindingTicketActive(
                                event.media_binding_ticket, event.media_binding_key)) {
                            target.OnParticipantEvent(event);
                        }
                    });
            } catch (...) {
                // A listener cannot strand the single dispatcher.
            }
        }
    }

    std::lock_guard lock(room_mutex_);
    if (participant_events_.empty()) {
        participant_event_drain_scheduled_ = false;
        return;
    }
    std::weak_ptr<Room> weak = weak_from_this();
    callback_gate_->Post([weak] {
        if (auto room = weak.lock()) room->DrainParticipantEvents();
    });
}

SenderContext Room::ResolveSenderContextLocked(
    const std::string& participant_sid,
    const std::string& participant_identity,
    std::shared_ptr<Participant>* participant) {
    SenderContext sender;
    sender.transport_sid = participant_sid;
    sender.transport_identity = participant_identity;
    sender.key.native_room_generation =
        session_generation_.load(std::memory_order_acquire);
    sender.key.sid = participant_sid;
    sender.key.identity = participant_identity;
    std::shared_ptr<Participant> resolved;
    bool is_local = false;

    if (!participant_sid.empty()) {
        if (local_participant_ && local_participant_->sid() == participant_sid) {
            resolved = local_participant_;
            is_local = true;
        } else {
            const auto remote = remote_participants_.find(participant_sid);
            if (remote != remote_participants_.end()) resolved = remote->second;
        }
    } else if (!participant_identity.empty()) {
        if (local_participant_ && local_participant_->identity() == participant_identity) {
            resolved = local_participant_;
            is_local = true;
        } else {
            for (const auto& [sid, candidate] : remote_participants_) {
                if (candidate && candidate->identity() == participant_identity) {
                    resolved = candidate;
                    break;
                }
            }
        }
    }

    if (resolved) {
        sender.origin = is_local ? SenderOrigin::Local : SenderOrigin::Remote;
        if (auto membership = EnsureMembershipLocked(resolved, is_local)) {
            sender.key = membership->key;
            sender.ticket = membership;
            const auto snapshot = resolved->SnapshotState();
            sender.display_name = ResolveParticipantDisplayName(snapshot);
        }
    } else if (participant_sid.empty() && participant_identity.empty()) {
        sender.origin = SenderOrigin::Server;
    } else {
        sender.origin = SenderOrigin::Unresolved;
    }
    if (participant) *participant = std::move(resolved);
    return sender;
}

std::pair<std::shared_ptr<Participant>, std::shared_ptr<TrackPublication>>
Room::ResolveTranscriptionTargetLocked(
    const std::string& track_sid,
    const std::string& participant_identity) const {
    auto find_in_participant = [&](const std::shared_ptr<Participant>& p)
        -> std::pair<std::shared_ptr<Participant>, std::shared_ptr<TrackPublication>> {
        if (!p) return {nullptr, nullptr};
        if (!track_sid.empty()) {
            if (auto pub = p->get_publication(track_sid)) {
                return {p, std::move(pub)};
            }
        }
        return {nullptr, nullptr};
    };

    if (!track_sid.empty()) {
        if (auto match = find_in_participant(local_participant_); match.first) {
            return match;
        }
        for (const auto& [sid, candidate] : remote_participants_) {
            (void)sid;
            if (auto match = find_in_participant(candidate); match.first) {
                return match;
            }
        }
    }

    if (!participant_identity.empty()) {
        std::shared_ptr<Participant> matched_participant;
        if (local_participant_ && local_participant_->identity() == participant_identity) {
            matched_participant = local_participant_;
        } else {
            for (const auto& [sid, candidate] : remote_participants_) {
                (void)sid;
                if (candidate && candidate->identity() == participant_identity) {
                    matched_participant = candidate;
                    break;
                }
            }
        }
        if (matched_participant) {
            std::shared_ptr<TrackPublication> matched_pub =
                track_sid.empty() ? nullptr : matched_participant->get_publication(track_sid);
            return {std::move(matched_participant), std::move(matched_pub)};
        }
    }

    return {nullptr, nullptr};
}

asio::awaitable<bool> Room::Connect(std::string url, std::string token, SignalOptions opts) {
    try {
        co_await ConnectAsync(std::move(url), std::move(token), std::move(opts));
        co_return true;
    } catch (const std::exception&) {
        Log("ERROR", "CONNECT_FAILED", secure_log::ExceptionSummary("room_connect"));
        co_return false;
    }
}

asio::awaitable<void> Room::ConnectAsync(std::string url, std::string token, SignalOptions opts) {
    auto operation_admission = AdmitOperation(OperationKind::Connect, "ConnectAsync");
    auto self = shared_from_this();
    std::chrono::steady_clock::time_point connect_accepted_at;
    const std::string attempt_url = url;
    const std::string attempt_token = token;
    const SignalOptions attempt_options = opts;
    uint64_t generation = 0;
    bool notify_connected = true;
    bool restart_connect = false;
    std::shared_ptr<SignalClient> attempt_signal;
    std::shared_ptr<ConnectAttemptInstrumentation> instrumentation_hooks;
    std::shared_ptr<telemetry::SessionTelemetry> telemetry_owner;
    {
        std::lock_guard lock(room_mutex_);
        if (retired()) {
            throw OperationError(OperationKind::Connect, OperationErrorCode::SessionClosed,
                                 "connect_start", "room is retired");
        }
        if (connection_state_ != ConnectionState::Disconnected ||
            installed_session_generation_ != 0) {
            throw OperationError(OperationKind::Connect,
                                 OperationErrorCode::InvalidState,
                                 "connect_start",
                                 "room is not disconnected");
        }
        // AttemptReconnect() reuses ConnectAsync for a full rebuild. If a terminal
        // server LeaveRequest arrives in the meantime, never reset reconnect_disabled_
        // or rejoin the room here; an explicit new Connect call may start a new session.
        restart_connect = reconnect_active_;
        if (restart_connect && reconnect_disabled_) {
            throw OperationError(OperationKind::Reconnect,
                                 OperationErrorCode::Cancelled,
                                 "connect_start",
                                 "reconnect was cancelled by server leave");
        }
        connection_state_ = ConnectionState::Connecting;
        disconnect_reason_ = RoomDisconnectReason::Unknown;
        room_info_ = RoomInfo{};
        track_subscription_permissions_.clear();
        if (!reconnect_active_) {
            full_reconnect_requested_ = false;
            reconnect_disabled_ = false;
            server_disconnect_finalizing_ = false;
            ResetSubscriptionSessionLocked(attempt_options.auto_subscribe);
            ResetReliableDataStateLocked();
        }
        generation = session_generation_.fetch_add(1, std::memory_order_acq_rel) + 1;
        if (e2ee_manager_) {
            e2ee_manager_->RetireStaleGenerationControls(generation);
        }
        connect_accepted_at = std::chrono::steady_clock::now();
        operation_timeouts_ = attempt_options.timeouts;
        session_rtc_config_ = attempt_options.rtc_config;
        session_signal_url_ = attempt_url;
        session_enable_packet_trailer_ = attempt_options.enable_packet_trailer;
        require_media_connection_ = attempt_options.create_webrtc_pc;
        instrumentation_hooks = connect_attempt_instrumentation_;
        telemetry_owner = session_telemetry_.lock();
    }
    if (!restart_connect) {
        DeliverConnectionStateChanged(generation, ConnectionState::Connecting);
    }
    if (telemetry_owner) {
        telemetry_owner->RecordRoomConnectAccepted(generation, connect_accepted_at);
    }
    TelemetryOperationSpan connect_operation(
        restart_connect ? nullptr : std::move(telemetry_owner),
        telemetry::OperationKind::Connect);
    diagnostic::Event connect_event;
    connect_event.kind = diagnostic::EventKind::RoomConnectStarted;
    connect_event.context.room_generation = generation;
    connect_event.context.has_room_generation = true;
    connect_event.context.operation_id.Assign(connect_operation.id().empty()
        ? "room_connect_" + std::to_string(generation) : connect_operation.id());
    connect_event.stage = diagnostic::Stage::ConnectingRoom;
    EmitDiagnostic(connect_event);

    struct ConnectNativeAttempt {
        std::shared_ptr<void> encryption_policy;
        std::shared_ptr<E2eeManager> e2ee_owner;
        std::shared_ptr<webrtc::PeerConnectionObserver> publisher_observer;
        std::shared_ptr<webrtc::PeerConnectionObserver> subscriber_observer;
        std::vector<std::shared_ptr<webrtc::DataChannelObserver>> dc_observers;
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> publisher;
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> subscriber;
        webrtc::scoped_refptr<webrtc::DataChannelInterface> reliable;
        webrtc::scoped_refptr<webrtc::DataChannelInterface> lossy;
        webrtc::scoped_refptr<webrtc::DataChannelInterface> data_track;
        ~ConnectNativeAttempt() {
            if (reliable) { reliable->UnregisterObserver(); reliable->Close(); }
            if (lossy) { lossy->UnregisterObserver(); lossy->Close(); }
            if (data_track) { data_track->UnregisterObserver(); data_track->Close(); }
            if (publisher) publisher->Close();
            if (subscriber && subscriber != publisher) subscriber->Close();
        }
    };

    auto create_publisher_bundle = [&](ConnectNativeAttempt& attempt,
                                       const webrtc::PeerConnectionInterface::RTCConfiguration& config,
                                       bool single_pc_mode,
                                       bool video_enabled) {
        attempt.publisher_observer = CreatePeerConnectionObserver(0, generation);
        attempt.subscriber_observer = CreatePeerConnectionObserver(1, generation);
        webrtc::PeerConnectionDependencies pub_deps(attempt.publisher_observer.get());
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
        auto& pacing = RoomPeerConnectionObserver::Pacing(*attempt.publisher_observer);
        pacing.requested = telemetry::diagnostic_smooth_pacing.load();
        auto pub_res = pacing.WithConfiguration(config, [&](const auto& publisher_config) {
            return WebRTCManager::Instance().factory()->CreatePeerConnectionOrError(
                publisher_config, std::move(pub_deps));
        });
#else
        auto pub_res = WebRTCManager::Instance().factory()->CreatePeerConnectionOrError(
            config, std::move(pub_deps));
#endif
        if (!pub_res.ok()) {
            throw OperationError(OperationKind::Connect,
                                 OperationErrorCode::PeerConnectionCreateFailed,
                                 "create_publisher_pc",
                                 pub_res.error().message());
        }
        attempt.publisher = pub_res.MoveValue();
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
        pacing.Created(*attempt.publisher);
#endif
        InitializePeerConnectionCapabilities(attempt.publisher.get(), single_pc_mode, video_enabled);

        webrtc::DataChannelInit rel_init;
        rel_init.ordered = true;
        attempt.reliable = attempt.publisher->CreateDataChannel("_reliable", &rel_init);
        if (attempt.reliable) {
            auto obs = CreateDataChannelObserver(
                RoomDataChannelRole::Reliable, generation, attempt.reliable.get());
            attempt.reliable->RegisterObserver(obs.get());
            attempt.dc_observers.push_back(obs);
        }

        webrtc::DataChannelInit lossy_init;
        lossy_init.ordered = false;
        lossy_init.maxRetransmits = 0;
        attempt.lossy = attempt.publisher->CreateDataChannel("_lossy", &lossy_init);
        if (attempt.lossy) {
            auto obs = CreateDataChannelObserver(
                RoomDataChannelRole::Lossy, generation, attempt.lossy.get());
            attempt.lossy->RegisterObserver(obs.get());
            attempt.dc_observers.push_back(obs);
        }

        webrtc::DataChannelInit dt_init;
        dt_init.ordered = false;
        dt_init.maxRetransmits = 0;
        attempt.data_track = attempt.publisher->CreateDataChannel("_data_track", &dt_init);
        if (attempt.data_track) {
            auto obs = CreateDataChannelObserver(
                RoomDataChannelRole::DataTrack, generation, attempt.data_track.get());
            attempt.data_track->RegisterObserver(obs.get());
            attempt.dc_observers.push_back(obs);
        }
    };

    auto build_base_rtc_config = [&](const std::shared_ptr<E2eeManager>& e2ee_owner) {
        bool disable_ice_tcp = false;
        std::optional<RtcConfig> user_cfg;
        {
            std::lock_guard lock(room_mutex_);
            disable_ice_tcp = disable_ice_tcp_for_inspection_;
            user_cfg = session_rtc_config_;
        }
        auto cfg = BuildRtcConfiguration(user_cfg, nullptr, nullptr, disable_ice_tcp);
#if defined(COHAVORA_E2EE_MEDIA_GUARD)
        {
            std::lock_guard lock(room_mutex_);
            if ((e2ee_owner && e2ee_owner->enabled()) ||
                (connect_attempt_instrumentation_ &&
                 connect_attempt_instrumentation_->require_native_media_guard_without_cryptors)) {
                auto crypto = webrtc::CryptoOptions::NoGcm();
                crypto.sframe.require_frame_encryption = true;
                cfg.crypto_options = crypto;
            }
        }
#else
        (void)e2ee_owner;
#endif
        return cfg;
    };

    std::unique_ptr<ConnectNativeAttempt> early_native;
    std::optional<std::string> early_offer_sdp;
    std::optional<std::vector<uint8_t>> early_offer_bytes;
    bool used_early_offer = false;

    try {
        if (attempt_options.single_peer_connection && attempt_options.create_webrtc_pc &&
            EnsureMediaRuntime()) {
            try {
                auto candidate = std::make_unique<ConnectNativeAttempt>();
                {
                    std::lock_guard lock(room_mutex_);
                    candidate->e2ee_owner = e2ee_manager_;
                    if (e2ee_manager_) {
                        candidate->encryption_policy = e2ee_manager_->AcquireMediaPublishPolicy();
                    }
                }
                auto base_config = build_base_rtc_config(candidate->e2ee_owner);
                create_publisher_bundle(*candidate, base_config, /*single_pc_mode=*/true, /*video_enabled=*/true);

                auto offer_state = std::make_shared<AwaitableState<std::pair<std::string, std::string>>>(executor_);
                WebRTCManager::Instance().CreateOffer(
                    candidate->publisher, executor_,
                    [offer_state](const std::string& sdp, const std::string& err) {
                        CompleteAwaitable(offer_state, std::make_pair(sdp, err));
                    },
                    /*ice_restart=*/false, callback_gate_);
                const auto early_offer_budget = std::min(
                    attempt_options.timeouts.negotiation,
                    std::chrono::milliseconds(std::chrono::seconds(2)));
                auto offer_res = co_await WaitAwaitable<std::pair<std::string, std::string>>(
                    offer_state, early_offer_budget,
                    OperationKind::Negotiate, OperationErrorCode::NegotiationFailed, "zero_rtt_create_offer");
                if (offer_res.second.empty() && !offer_res.first.empty()) {
                    std::vector<webrtc::RtpCodecCapability> receive_video_codecs;
                    if (auto factory = WebRTCManager::Instance().factory()) {
                        receive_video_codecs =
                            factory->GetRtpReceiverCapabilities(webrtc::MediaType::VIDEO).codecs;
                    }
                    const std::string munged_early = MungePublisherOfferSdp(
                        offer_res.first, true, {}, receive_video_codecs);
                    proto::SessionDescription offer_proto;
                    offer_proto.set_type("offer");
                    offer_proto.set_sdp(munged_early);
                    std::vector<uint8_t> serialized(offer_proto.ByteSizeLong());
                    if (offer_proto.SerializeToArray(serialized.data(), static_cast<int>(serialized.size()))) {
                        early_offer_sdp = munged_early;
                        early_offer_bytes = std::move(serialized);
                        early_native = std::move(candidate);
                    }
                }
            } catch (...) {
                // Early 0-RTT offer is an optimization; fall back cleanly to normal connect if unsupported.
                early_native.reset();
                early_offer_sdp.reset();
                early_offer_bytes.reset();
            }
        }

        // Before Join commits there is no installed signal client to close.
        // Register cancellation on the same strand as this attempt's waits.
        auto join_strand = asio::make_strand(co_await asio::this_coro::executor);
        auto cancel = std::make_shared<asio::cancellation_signal>();
        auto join = [&]() -> asio::awaitable<ConnectResult> {
            {
                std::lock_guard lock(room_mutex_);
                if (generation != session_generation_.load(std::memory_order_acquire)) {
                    throw OperationError(OperationKind::Connect, OperationErrorCode::Cancelled,
                                         "signal_join", "connect operation was cancelled");
                }
                cancel_pending_join_ = [join_strand, cancel] {
                    asio::post(join_strand, [cancel] {
                        cancel->emit(asio::cancellation_type::terminal);
                    });
                };
            }
            co_return co_await SignalClient::Connect(
                attempt_url, attempt_token, attempt_options, early_offer_bytes,
                [self, generation](const SignalEvent& event) {
                    self->HandleSignalEvent(event, generation);
                });
        };
        auto conn_res = co_await asio::co_spawn(join_strand, join(),
            asio::bind_cancellation_slot(cancel->slot(), asio::use_awaitable));
        attempt_signal = conn_res.client;

        if (conn_res.error || !conn_res.join_response) {
            throw OperationError(OperationKind::Connect,
                                 OperationErrorCode::SignalConnectFailed,
                                 "signal_join",
                                 conn_res.error ? conn_res.error.message() : "JoinResponse is missing",
                                 true);
        }

        auto join_res = conn_res.join_response;

        if (!join_res->has_participant() || join_res->participant().sid().empty()) {
            throw OperationError(OperationKind::Connect,
                                 OperationErrorCode::JoinRejected,
                                 "consume_join_response",
                                 "JoinResponse is missing the local participant",
                                 true);
        }

        if (instrumentation_hooks && instrumentation_hooks->before_join_commit) {
            co_await instrumentation_hooks->before_join_commit(generation);
        }

        DataTrackCleanupBatch cross_room_cleanup;
        {
            std::lock_guard lock(room_mutex_);
            if (generation != session_generation_.load(std::memory_order_acquire) ||
                connection_state_ != ConnectionState::Connecting ||
                installed_session_generation_ != 0) {
                throw OperationError(OperationKind::Connect,
                                     OperationErrorCode::Cancelled,
                                     "join_commit",
                                     "connect operation was cancelled");
            }
        cancel_pending_join_ = {};
        signal_client_ = attempt_signal;
        installed_session_generation_ = generation;
        join_response_ = join_res;
        if (e2ee_manager_ && e2ee_manager_->enabled()) {
            if (e2ee_manager_->allow_sif_passthrough()) {
                const auto& trailer = join_res->sif_trailer();
                e2ee_manager_->PrepareMediaSession({trailer.begin(), trailer.end()});
            } else {
                e2ee_manager_->PrepareMediaSession({});
            }
        }
        const std::string joined_room_sid = join_res->has_room()
            ? join_res->room().sid()
            : std::string{};
        if (restart_connect) {
            const bool room_changed = (subscription_room_sid_ != joined_room_sid);
            if (room_changed) {
                ResetSubscriptionSessionLocked(attempt_options.auto_subscribe);
                // This Connect is still owned by the active recovery transaction.
                // Default/new-room intents must wait for its final commit.
                subscription_recovery_barrier_ = true;
                // Reconnect records belong to the previous room only; discard cleanly
                // after releasing room_mutex_.
                TakeDataTrackCleanupLocked(/*clear_reconnect_records=*/true, cross_room_cleanup);
            } else {
                session_auto_subscribe_ = attempt_options.auto_subscribe;
                subscription_recovery_barrier_ = true;
                for (auto& [key, intent] : subscription_intents_) {
                    intent.sent_subscribed = session_auto_subscribe_;
                    intent.subscription_dirty =
                        (intent.subscribed != session_auto_subscribe_);
                    if (!intent.subscribed) {
                        intent.settings_dirty = false;
                        intent.accepted_at = {};
                    } else {
                        intent.accepted_at = connect_accepted_at;
                    }
                    if (!intent.subscription_dirty && !intent.settings_dirty) {
                        CancelPendingSubscriptionUpdateLocked(key);
                    } else {
                        QueueSubscriptionUpdateLocked(key);
                    }
                }
            }
        }
        subscription_room_sid_ = joined_room_sid;
        if (join_res->has_room()) {
            room_info_ = RoomInfoFromProto(join_res->room());
        }
        enabled_publish_codecs_.clear();
        for (const auto& codec : join_res->enabled_publish_codecs()) {
            std::string mime = codec.mime();
            std::transform(mime.begin(), mime.end(), mime.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            if (!mime.empty()) enabled_publish_codecs_.push_back(std::move(mime));
        }
        local_participant_ = std::make_shared<LocalParticipant>(
            join_res->participant().sid(),
            join_res->participant().identity(),
            [self, generation](const proto::SignalRequest& req) {
                std::shared_ptr<SignalClient> signal;
                {
                    std::lock_guard lock(self->room_mutex_);
                    if (self->installed_session_generation_ != generation) return;
                    signal = self->signal_client_;
                }
                if (signal) signal->Send(req);
            }
        );

        ParticipantPermission local_permission;
        if (join_res->participant().has_permission()) {
            const auto& permission = join_res->participant().permission();
            local_permission.can_subscribe = permission.can_subscribe();
            local_permission.can_publish = permission.can_publish();
            local_permission.can_publish_data = permission.can_publish_data();
            local_permission.can_update_metadata = permission.can_update_metadata();
            local_permission.hidden = permission.hidden();
            local_permission.can_publish_sources.reserve(
                static_cast<size_t>(permission.can_publish_sources_size()));
            for (int s = 0; s < permission.can_publish_sources_size(); ++s) {
                const auto src = TrackSourceFromProto(permission.can_publish_sources(s));
                if (src != TrackSource::Unknown &&
                    std::find(local_permission.can_publish_sources.begin(),
                              local_permission.can_publish_sources.end(), src) ==
                        local_permission.can_publish_sources.end()) {
                    local_permission.can_publish_sources.push_back(src);
                }
            }
            std::sort(local_permission.can_publish_sources.begin(),
                      local_permission.can_publish_sources.end());
        }
        local_participant_->set_permission(local_permission);
        local_participant_->set_name(join_res->participant().name());
        local_participant_->set_metadata(join_res->participant().metadata());
        local_participant_->set_kind(ParticipantKindFromProto(join_res->participant().kind()));
        local_participant_->set_client_protocol(join_res->participant().client_protocol());
        local_participant_->set_attributes(std::map<std::string, std::string>(
            join_res->participant().attributes().begin(),
            join_res->participant().attributes().end()));

        // Bind LocalParticipant DataChannel packet publish handler
        std::weak_ptr<Room> weak_local_owner = weak_from_this();
        const auto local_sender = local_participant_.get();
        local_participant_->SetPublishDataHandler(
            [weak_local_owner, generation, local_sender](
                   const std::vector<uint8_t>& payload, bool reliable,
                   const std::vector<std::string>& destination_identities, const std::string& topic) {
                if (auto owner = weak_local_owner.lock()) {
                    owner->PublishData(payload, reliable, destination_identities, topic,
                                       generation, local_sender);
                }
            }
        );
        local_participant_->SetPublishDtmfHandler(
            [weak_local_owner, generation, local_sender](
                uint32_t code, const std::string& digit,
                const std::vector<std::string>& destination_identities) -> bool {
                if (auto owner = weak_local_owner.lock()) {
                    return owner->PublishDtmfDetailed(
                               code, digit, destination_identities, generation, local_sender) ==
                        Room::PublishDtmfStatus::Accepted;
                }
                return false;
            }
        );
        local_participant_->SetAsyncPublishDtmfHandler(
            [weak_local_owner, generation, local_sender](
                uint32_t code, std::string digit,
                std::vector<std::string> destination_identities) -> asio::awaitable<bool> {
                auto owner = weak_local_owner.lock();
                if (!owner) {
                    co_return false;
                }
                co_return co_await owner->PublishDtmfAsync(
                    code, std::move(digit), std::move(destination_identities),
                    Room::kDefaultDtmfMinInterval, generation, local_sender);
            }
        );

        // Bind LocalParticipant native track publish handler
        local_participant_->SetAsyncPublishTrackHandler(
            [weak_local_owner, generation](std::shared_ptr<Track> track,
                   const proto::SignalRequest& request)
                -> asio::awaitable<std::shared_ptr<TrackPublication>> {
                auto owner = weak_local_owner.lock();
                if (!owner) {
                    throw OperationError(OperationKind::PublishTrack,
                                         OperationErrorCode::SessionInvalid,
                                         "publish_validate",
                                         "local participant session expired");
                }
                co_return co_await owner->PublishLocalTrackAsync(std::move(track), request, generation);
            }
        );

        local_participant_->SetAsyncPublishTracksBatchHandler(
            [weak_local_owner, generation, local_sender](std::vector<LocalParticipant::BatchTrackItem> items)
                -> asio::awaitable<std::vector<std::shared_ptr<TrackPublication>>> {
                auto owner = weak_local_owner.lock();
                if (!owner) {
                    throw OperationError(OperationKind::PublishTrack,
                                         OperationErrorCode::SessionInvalid,
                                         "publish_validate",
                                         "local participant session expired");
                }
                co_return co_await owner->PublishLocalTracksBatchAsync(
                    std::move(items), generation, local_sender);
            }
        );

        BindLocalUnpublishHandler();
        BindLocalDataTrackHandlersLocked(generation);

        // Bind LocalParticipant RPC request send handler
        BindLocalRpcHandlerLocked();
        BindLocalStreamWriterHandlersLocked();
        }

        FinalizeDataTrackCleanup(
            std::move(cross_room_cleanup),
            OperationErrorCode::Cancelled,
            "reconnect switched room");

        if (attempt_options.create_webrtc_pc) {
            // Pin configuration while native creation runs outside room_mutex_.
            auto native_policy_admission = AcquireMediaPublishPolicy();
            ConnectNativeAttempt native;
            std::shared_ptr<E2eeManager> current_e2ee;
            {
                std::lock_guard lock(room_mutex_);
                current_e2ee = e2ee_manager_;
                if (e2ee_manager_) native.encryption_policy = e2ee_manager_->AcquireMediaPublishPolicy();
                native.e2ee_owner = current_e2ee;
            }
            if (EnsureMediaRuntime()) {
                bool disable_ice_tcp = false;
                std::optional<RtcConfig> user_cfg;
                {
                    std::lock_guard lock(room_mutex_);
                    disable_ice_tcp = disable_ice_tcp_for_inspection_;
                    user_cfg = session_rtc_config_;
                }
                const auto* server_client_cfg = join_res->has_client_configuration()
                    ? &join_res->client_configuration()
                    : nullptr;
                auto config = BuildRtcConfiguration(
                    user_cfg, server_client_cfg, &join_res->ice_servers(), disable_ice_tcp);
#if defined(COHAVORA_E2EE_MEDIA_GUARD)
                {
                    std::lock_guard lock(room_mutex_);
                    if ((current_e2ee && current_e2ee->enabled()) ||
                        (connect_attempt_instrumentation_ &&
                         connect_attempt_instrumentation_->require_native_media_guard_without_cryptors)) {
                        auto crypto = webrtc::CryptoOptions::NoGcm();
                        crypto.sframe.require_frame_encryption = true;
                        config.crypto_options = crypto;
                    }
                }
#endif

                // An explicit audio-only allow-list cannot answer a video
                // capability section. The data transport must still join
                // so publish admission can reject video without side effects.
                const bool video_enabled = join_res->enabled_publish_codecs().empty() ||
                    std::any_of(join_res->enabled_publish_codecs().begin(),
                                join_res->enabled_publish_codecs().end(), [](const auto& codec) {
                        std::string mime = codec.mime();
                        std::transform(mime.begin(), mime.end(), mime.begin(),
                            [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                        return mime.rfind("video/", 0) == 0;
                    });

                if (early_native && early_native->publisher && early_offer_sdp &&
                    attempt_signal->is_single_pc_mode_active() && video_enabled &&
                    early_native->e2ee_owner == current_e2ee) {
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
                    const auto& pacing = RoomPeerConnectionObserver::Pacing(*early_native->publisher_observer);
                    auto cfg_err = pacing.WithConfiguration(config, [&](const auto& publisher_config) {
                        return early_native->publisher->SetConfiguration(publisher_config);
                    });
#else
                    auto cfg_err = early_native->publisher->SetConfiguration(config);
#endif
                    if (cfg_err.ok()) {
                        native.publisher_observer = std::move(early_native->publisher_observer);
                        native.subscriber_observer = std::move(early_native->subscriber_observer);
                        native.dc_observers = std::move(early_native->dc_observers);
                        native.publisher = std::move(early_native->publisher);
                        native.subscriber = native.publisher;
                        native.reliable = std::move(early_native->reliable);
                        native.lossy = std::move(early_native->lossy);
                        native.data_track = std::move(early_native->data_track);
                        early_native.reset();
                        used_early_offer = true;
                        Log("WEBRTC", "SINGLE_PC_0RTT", "Reusing pre-created Single PC from 0-RTT publisher_offer");
                    } else {
                        early_native.reset();
                    }
                } else {
                    early_native.reset();
                }

                if (!used_early_offer) {
                    create_publisher_bundle(native, config, attempt_signal->is_single_pc_mode_active(), video_enabled);

                    if (attempt_signal->is_single_pc_mode_active()) {
                        native.subscriber = native.publisher;
                        Log("WEBRTC", "SINGLE_PC", "Single PC mode enabled; subscriber_pc_ shares publisher_pc_");
                    } else {
                        webrtc::PeerConnectionDependencies sub_deps(native.subscriber_observer.get());
                        auto sub_res = WebRTCManager::Instance().factory()->CreatePeerConnectionOrError(config, std::move(sub_deps));
                        if (sub_res.ok()) {
                            native.subscriber = sub_res.MoveValue();
                            Log("WEBRTC", "SUB_PC_CREATED", "Subscriber PeerConnection created");
                        } else {
                            Log("ERROR", "SUB_PC_FAIL",
                                secure_log::OpaqueSummary("create_subscriber_pc"));
                            throw OperationError(OperationKind::Connect,
                                                 OperationErrorCode::PeerConnectionCreateFailed,
                                                 "create_subscriber_pc",
                                                 sub_res.error().message());
                        }
                    }
                }
            } else {
                throw OperationError(OperationKind::Connect,
                                     OperationErrorCode::PeerConnectionCreateFailed,
                                     "initialize_webrtc",
                                     "WebRTCManager initialization failed");
            }
            std::lock_guard lock(room_mutex_);
            if (!IsNativeGenerationCurrentLocked(generation)) {
                throw OperationError(OperationKind::Connect, OperationErrorCode::Cancelled,
                                     "native_commit", "connect was replaced during native creation");
            }
            publisher_observer_ = std::move(native.publisher_observer);
            subscriber_observer_ = std::move(native.subscriber_observer);
            publisher_pc_ = std::move(native.publisher);
            subscriber_pc_ = std::move(native.subscriber);
            ResetIceCandidateStateLocked(true, true);
            native_e2ee_policy_ = std::move(native.encryption_policy);
            reliable_dc_ = std::move(native.reliable);
            lossy_dc_ = std::move(native.lossy);
            data_track_dc_ = std::move(native.data_track);
            data_channel_observers_.insert(data_channel_observers_.end(),
                native.dc_observers.begin(), native.dc_observers.end());
            const bool data_publish_only_pc =
                join_res->participant().has_permission() &&
                join_res->participant().permission().can_publish_data() &&
                !join_res->participant().permission().can_subscribe();
            primary_pc_type_ = (attempt_signal->is_single_pc_mode_active() ||
                                data_publish_only_pc ||
                                attempt_options.eager_publish_data_channel)
                ? 0 : (join_res->subscriber_primary() ? 1 : 0);
        }

        UpdateParticipants(join_res->other_participants(), generation);
        {
            std::lock_guard lock(room_mutex_);
            if (IsNativeGenerationCurrentLocked(generation)) {
                PruneSubscriptionIntentsLocked();
            }
        }

    if (attempt_signal) {
        if (used_early_offer && attempt_options.create_webrtc_pc && early_offer_sdp) {
            webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pub_pc;
            std::shared_ptr<diagnostic::SdpNegotiationTrace> trace;
            auto completion = std::make_shared<AwaitableState<void>>(executor_);
            {
                std::lock_guard lock(room_mutex_);
                if (!IsSignalGenerationCurrentLocked(generation) || !publisher_pc_) {
                    throw OperationError(OperationKind::Negotiate,
                                         OperationErrorCode::Cancelled,
                                         "zero_rtt_negotiate",
                                         "session changed before 0-RTT local offer commit");
                }
                pub_pc = publisher_pc_;
                negotiation_waiters_.push_back(completion);
                negotiation_state_ = NegotiationState::InProgress;
                trace = SdpTraceLocked(diagnostic::SdpRole::Publisher, generation, true, false);
            }
            TracePublisherSdpFormats(*early_offer_sdp, false, generation, trace);
            auto set_local_state = std::make_shared<AwaitableState<std::string>>(executor_);
            WebRTCManager::Instance().SetLocalDescription(
                pub_pc, "offer", *early_offer_sdp, executor_,
                [set_local_state](const std::string& err) {
                    CompleteAwaitable(set_local_state, err);
                },
                callback_gate_, trace);
            std::string set_local_err;
            try {
                set_local_err = co_await WaitAwaitable<std::string>(
                    set_local_state, attempt_options.timeouts.negotiation,
                    OperationKind::Negotiate, OperationErrorCode::NegotiationFailed, "zero_rtt_set_local");
            } catch (...) {
                CompleteNegotiation("0-RTT SetLocalDescription failed", generation);
                throw;
            }
            if (!set_local_err.empty()) {
                CompleteNegotiation(set_local_err, generation);
                throw OperationError(OperationKind::Negotiate,
                                     OperationErrorCode::NegotiationFailed,
                                     "zero_rtt_set_local",
                                     set_local_err,
                                     true);
            }

            attempt_signal->SetEventReady();
            proto::SignalRequest perm_req;
            auto* perm = perm_req.mutable_subscription_permission();
            perm->set_all_participants(true);
            attempt_signal->Send(perm_req);
            Log("SIGNAL", "SUB_PERM", "Sent SubscriptionPermission to LiveKit (all_participants=true)");

            try {
                co_await WaitAwaitable<void>(
                    completion, attempt_options.timeouts.negotiation,
                    OperationKind::Negotiate, OperationErrorCode::NegotiationFailed, "publisher_negotiation");
            } catch (...) {
                std::lock_guard lock(room_mutex_);
                negotiation_waiters_.erase(
                    std::remove(negotiation_waiters_.begin(), negotiation_waiters_.end(), completion),
                    negotiation_waiters_.end());
                throw;
            }
        } else {
            attempt_signal->SetEventReady();
            proto::SignalRequest perm_req;
            auto* perm = perm_req.mutable_subscription_permission();
            perm->set_all_participants(true);
            attempt_signal->Send(perm_req);
            Log("SIGNAL", "SUB_PERM", "Sent SubscriptionPermission to LiveKit (all_participants=true)");

            // JoinResponse determines which transport must be established eagerly.
            // subscriber-primary is lazy unless the server explicitly requests
            // fast_publish, the caller requests eager_publish_data_channel, or the
            // grant is data-publish-only (e.g. an Agent transcription publisher).
            const bool data_publish_only =
                join_res->participant().has_permission() &&
                join_res->participant().permission().can_publish_data() &&
                !join_res->participant().permission().can_subscribe();
            if (attempt_options.create_webrtc_pc &&
                (attempt_signal->is_single_pc_mode_active() ||
                 !join_res->subscriber_primary() ||
                 join_res->fast_publish() ||
                 attempt_options.eager_publish_data_channel ||
                 data_publish_only)) {
                co_await NegotiatePublisherAsync(attempt_options.timeouts.negotiation, generation);
            }
        }
    }

    if (attempt_options.create_webrtc_pc) {
        co_await WaitForPrimaryPeerConnection(attempt_options.timeouts.peer_connection, generation);
    }

    {
        std::lock_guard lock(room_mutex_);
        if (generation != session_generation_.load(std::memory_order_acquire) ||
            connection_state_ != ConnectionState::Connecting ||
            installed_session_generation_ != generation) {
            throw OperationError(OperationKind::Connect,
                                 OperationErrorCode::Cancelled,
                                 "connect_commit",
                                 "connect operation was cancelled before commit");
        }
        connection_state_ = ConnectionState::Connected;
        notify_connected = !suppress_next_connected_event_;
        suppress_next_connected_event_ = false;
        EnqueueRosterLocked();
        ScheduleSubscriptionDrainLocked();
        OnFrameTraceSessionConnectedLocked(generation);
    }

    if (notify_connected) {
        LifecycleListenerDelivery delivery;
        delivery.kind = LifecycleListenerEventKind::Connected;
        delivery.generation = generation;
        delivery.required_state = ConnectionState::Connected;
        delivery.listeners = GetListenersSnapshot();
        DeliverLifecycleListenerEvent(std::move(delivery));
    }

    // Deliver initially discovered remote data tracks from JoinResponse after OnConnected.
    {
        std::vector<std::pair<std::shared_ptr<RemoteParticipant>, std::shared_ptr<RemoteDataTrack>>>
            initial_data_tracks;
        std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
        {
            std::lock_guard lock(room_mutex_);
            if (IsNativeGenerationCurrentLocked(generation) &&
                connection_state_ == ConnectionState::Connected) {
                listeners_snapshot = listeners_;
                for (const auto& [sid, participant] : remote_participants_) {
                    (void)sid;
                    if (!participant) continue;
                    for (const auto& [dt_sid, dt] : participant->data_tracks()) {
                        (void)dt_sid;
                        if (dt) initial_data_tracks.emplace_back(participant, dt);
                    }
                }
            }
        }
        for (const auto& entry : initial_data_tracks) {
            const auto& p = entry.first;
            const auto& dt = entry.second;
            for (const auto& listener : listeners_snapshot) {
                DeliverListener({generation}, listener, [&](RoomListener& target) {
                    target.OnDataTrackPublished(p, dt);
                }, true);
            }
        }
    }

    // The Room is externally connected before any delta accumulated during the
    // handshake is delivered. This prevents participant/track callbacks from
    // racing ahead of OnConnected while still preserving real post-Join deltas.
    FlushDeferredRoomMessages(generation);

        connect_operation.Finish(telemetry::OperationOutcome::Success);
        connect_event.kind = diagnostic::EventKind::RoomConnectTerminal;
        connect_event.outcome = diagnostic::Outcome::Success;
        connect_event.duration_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - connect_accepted_at).count();
        EmitDiagnostic(connect_event);
        co_return;
    } catch (...) {
        const auto operation_outcome = TelemetryOutcome(std::current_exception());
        std::shared_ptr<SignalClient> signal;
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> publisher;
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> subscriber;
        std::shared_ptr<webrtc::PeerConnectionObserver> publisher_observer;
        std::shared_ptr<webrtc::PeerConnectionObserver> subscriber_observer;
        std::vector<webrtc::scoped_refptr<webrtc::DataChannelInterface>> data_channels;
        std::vector<std::shared_ptr<webrtc::DataChannelObserver>> data_channel_observers;
        std::vector<RemoteTrackSinkBinding> track_sinks;
        std::deque<QueuedParticipantEvent> retired_events;
        PendingOperationCleanup pending;
        bool cleanup_shared_state = false;
        ConnectionState previous_state = ConnectionState::Disconnected;
        bool emit_disconnected = false;
        uint64_t rollback_generation = 0;
        std::shared_ptr<E2eeManager> rollback_e2ee;
        std::vector<std::string> rollback_identities;
        {
            std::lock_guard lock(room_mutex_);
            previous_state = connection_state_;
            const bool is_current =
                generation == session_generation_.load(std::memory_order_acquire);
            const bool owns_installed_session =
                installed_session_generation_ == generation;
            cleanup_shared_state = is_current || owns_installed_session;
            if (is_current) {
                rollback_generation =
                    session_generation_.fetch_add(1, std::memory_order_acq_rel) + 1;
                emit_disconnected =
                    !restart_connect && previous_state != ConnectionState::Disconnected;
            }
            if (owns_installed_session) {
                rollback_e2ee = e2ee_manager_;
                if (local_participant_ && !local_participant_->identity().empty()) {
                    rollback_identities.push_back(local_participant_->identity());
                }
                for (const auto& [_, remote] : remote_participants_) {
                    if (remote && !remote->identity().empty()) {
                        rollback_identities.push_back(remote->identity());
                    }
                }
                installed_session_generation_ = 0;
                signal = std::move(signal_client_);
                join_response_.reset();
                enabled_publish_codecs_.clear();
        session_rtc_config_.reset();
        session_signal_url_.clear();
                RetireAllMembershipsLocked(retired_events);
                local_participant_.reset();
                pending_local_unpublishes_.clear();
                ClearRemotePublicationMediaBindingsLocked();
                remote_participants_.clear();
                remote_participant_joined_at_ms_.clear();
                publisher = std::move(publisher_pc_);
                subscriber = std::move(subscriber_pc_);
                publisher_observer = std::move(publisher_observer_);
                subscriber_observer = std::move(subscriber_observer_);
                ResetIceCandidateStateLocked(true, true);
                if (reliable_dc_) {
                    data_channels.push_back(reliable_dc_);
                    reliable_dc_ = nullptr;
                }
                if (lossy_dc_) {
                    data_channels.push_back(lossy_dc_);
                    lossy_dc_ = nullptr;
                }
                if (data_track_dc_) {
                    data_channels.push_back(data_track_dc_);
                    data_track_dc_ = nullptr;
                }
                for (auto& dc : remote_data_channels_) {
                    if (dc) data_channels.push_back(dc);
                }
                remote_data_channels_.clear();
                data_channel_observers = std::move(data_channel_observers_);
                track_sinks = std::move(remote_track_sinks_);
                processed_remote_track_ids_.clear();
                pending_track_queue_.clear();
            }
            if (cleanup_shared_state) {
                deferred_room_messages_.clear();
                suppress_next_connected_event_ = false;
                connection_state_ = ConnectionState::Disconnected;
                pending = TakePendingOperationsLocked();
                if (!restart_connect) {
                    ClearSubscriptionSessionLocked();
                    ResetReliableDataStateLocked();
                }
            }
        }
        retired_events.clear();
        FailPendingOperations(std::move(pending),
                              OperationErrorCode::Cancelled,
                              "connect_rollback",
                              "connect transaction rolled back");
        if (signal) {
            signal->Close();
        } else if (attempt_signal) {
            // A stale attempt still owns the SignalClient that was never
            // installed (or was already detached by Disconnect). It must be
            // terminated even though it may no longer mutate Room state.
            attempt_signal->Close();
        }
        for (auto& dc : data_channels) {
            if (dc) {
                dc->UnregisterObserver();
                dc->Close();
            }
        }
        data_channels.clear();
        if (publisher) publisher->Close();
        if (subscriber && subscriber != publisher) subscriber->Close();
        if (cleanup_shared_state && !rollback_e2ee) {
            std::lock_guard lock(room_mutex_);
            rollback_e2ee = e2ee_manager_;
        }
        DetachRemoteTrackSinks(std::move(track_sinks));
        if (rollback_e2ee) {
            const uint64_t cutoff = rollback_generation != 0 ? rollback_generation : (generation + 1);
            for (const auto& id : rollback_identities) {
                rollback_e2ee->RetireParticipantControls(id, generation);
            }
            rollback_e2ee->RetireStaleGenerationControls(cutoff);
        }
        publisher = nullptr;
        subscriber = nullptr;
        publisher_observer.reset();
        subscriber_observer.reset();
        data_channel_observers.clear();
        connect_operation.Finish(operation_outcome);
        connect_event.kind = diagnostic::EventKind::RoomConnectTerminal;
        connect_event.outcome = DiagnosticOutcome(operation_outcome);
        connect_event.duration_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - connect_accepted_at).count();
        ProjectOperationError(std::current_exception(), connect_event);
        EmitDiagnostic(connect_event);
        if (emit_disconnected) {
            DeliverConnectionStateChanged(rollback_generation, ConnectionState::Disconnected);
        }
        throw;
    }
}

void Room::Disconnect(RoomDisconnectReason reason) {
    const auto disconnect_accepted_at = std::chrono::steady_clock::now();
    std::deque<QueuedParticipantEvent> retired_events;
    std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
    std::shared_ptr<SignalClient> signal;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> publisher;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> subscriber;
    std::shared_ptr<webrtc::PeerConnectionObserver> publisher_observer;
    std::shared_ptr<webrtc::PeerConnectionObserver> subscriber_observer;
    std::vector<webrtc::scoped_refptr<webrtc::DataChannelInterface>> data_channels;
    std::vector<std::shared_ptr<webrtc::DataChannelObserver>> data_channel_observers;
    std::vector<RemoteTrackSinkBinding> track_sinks;
    PendingOperationCleanup pending;
    std::shared_ptr<telemetry::SessionTelemetry> telemetry_owner;
    std::shared_ptr<E2eeManager> disconnect_e2ee;
    std::shared_ptr<void> frame_trace_cleanup;
    std::vector<std::string> session_identities;
    uint64_t disconnected_generation = 0;
    {
        std::lock_guard lock(room_mutex_);
        if (connection_state_ == ConnectionState::Disconnected &&
            installed_session_generation_ == 0 &&
            !reconnect_active_) {
            CancelPendingDtmfLocked();
            frame_trace_cleanup = DetachFrameTraceSessionLocked(true);
            retired_events.swap(participant_events_);
            return; // The lock is destroyed before the local payload queue.
        }
        connection_state_ = ConnectionState::Disconnected;
        disconnect_reason_ = reason;
        reconnect_disabled_ = true;
        reconnect_active_ = false;
        disconnected_generation =
            session_generation_.fetch_add(1, std::memory_order_acq_rel) + 1;
        installed_session_generation_ = 0;
        disconnect_e2ee = e2ee_manager_;
        if (local_participant_ && !local_participant_->identity().empty()) {
            session_identities.push_back(local_participant_->identity());
        }
        for (const auto& [_, remote] : remote_participants_) {
            if (remote && !remote->identity().empty()) {
                session_identities.push_back(remote->identity());
            }
        }
        listeners_snapshot = listeners_;
        signal = std::move(signal_client_);
        join_response_.reset();
        enabled_publish_codecs_.clear();
        session_rtc_config_.reset();
        session_signal_url_.clear();
        publisher = std::move(publisher_pc_);
        subscriber = std::move(subscriber_pc_);
        publisher_observer = std::move(publisher_observer_);
        subscriber_observer = std::move(subscriber_observer_);
        ResetIceCandidateStateLocked(true, true);
        if (local_participant_) {
            local_participant_->set_disconnect_reason(reason);
        }
        RetireAllMembershipsLocked(retired_events);
        local_participant_.reset();
        pending_local_unpublishes_.clear();
        ClearRemotePublicationMediaBindingsLocked();
        remote_participants_.clear();
        remote_participant_joined_at_ms_.clear();
        if (reliable_dc_) {
            data_channels.push_back(reliable_dc_);
            reliable_dc_ = nullptr;
        }
        if (lossy_dc_) {
            data_channels.push_back(lossy_dc_);
            lossy_dc_ = nullptr;
        }
        if (data_track_dc_) {
            data_channels.push_back(data_track_dc_);
            data_track_dc_ = nullptr;
        }
        for (auto& dc : remote_data_channels_) {
            if (dc) data_channels.push_back(dc);
        }
        remote_data_channels_.clear();
        data_channel_observers = std::move(data_channel_observers_);
        track_sinks = std::move(remote_track_sinks_);
        processed_remote_track_ids_.clear();
        pending_track_queue_.clear();
        deferred_room_messages_.clear();
        ClearSubscriptionSessionLocked();
        ResetReliableDataStateLocked();
        CancelIceDisconnectWatchLocked(-1);
        frame_trace_cleanup = DetachFrameTraceSessionLocked(true);
        pending = TakePendingOperationsLocked();
        telemetry_owner = session_telemetry_.lock();
    }

    const auto telemetry_operation_id = telemetry_owner
        ? telemetry_owner->StartOperation(
              telemetry::OperationKind::Disconnect,
              "disconnect",
              disconnect_accepted_at)
        : std::string{};
    TelemetryOperationSpan disconnect_operation(
        telemetry_owner,
        telemetry::OperationKind::Disconnect,
        telemetry_operation_id,
        true);

    retired_events.clear();
    frame_trace_cleanup.reset();

    FailPendingOperations(std::move(pending),
                          OperationErrorCode::Cancelled,
                          "disconnect",
                          "room disconnected");

    if (signal && signal->is_connected()) {
        proto::SignalRequest request;
        auto* leave = request.mutable_leave();
        leave->set_reason(ToProtoDisconnectReason(reason));
        leave->set_action(proto::LeaveRequest_Action_DISCONNECT);

        auto promise = std::make_shared<std::promise<void>>();
        auto future = promise->get_future();
        livekit::safe_co_spawn(executor_, [signal, request = std::move(request), promise]() -> asio::awaitable<void> {
            try {
                co_await signal->SendAsync(request);
                promise->set_value();
            } catch (...) {
                try { promise->set_exception(std::current_exception()); } catch (...) {}
            }
        });
        future.wait_for(std::chrono::milliseconds(300));
    }

    if (signal) signal->Close();

    for (auto& dc : data_channels) {
        if (dc) {
            dc->UnregisterObserver();
            dc->Close();
        }
    }
    data_channels.clear();

    if (publisher) publisher->Close();
    if (subscriber && subscriber != publisher) subscriber->Close();
    DetachRemoteTrackSinks(std::move(track_sinks));
    if (disconnect_e2ee) {
        for (const auto& id : session_identities) {
            disconnect_e2ee->RetireParticipantControls(id, disconnected_generation);
        }
        disconnect_e2ee->RetireStaleGenerationControls(disconnected_generation);
    }

    publisher = nullptr;
    subscriber = nullptr;
    publisher_observer.reset();
    subscriber_observer.reset();
    data_channel_observers.clear();

    LifecycleListenerDelivery delivery;
    delivery.kind = LifecycleListenerEventKind::Disconnected;
    delivery.generation = disconnected_generation;
    delivery.required_state = ConnectionState::Disconnected;
    delivery.reason = reason;
    delivery.detail = (reason == RoomDisconnectReason::UserLeave)
        ? "Client Initiated Disconnect"
        : ToString(reason);
    delivery.listeners = std::move(listeners_snapshot);
    DeliverLifecycleListenerEvent(std::move(delivery));
    disconnect_operation.Finish(telemetry::OperationOutcome::Success);
    cohavora::platform::TrimProcessHeap();
    WebRTCManager::Instance().TrimThreadHeaps();
}

asio::awaitable<void> Room::DisconnectAsync(RoomDisconnectReason reason) {
    const auto disconnect_accepted_at = std::chrono::steady_clock::now();
    std::deque<QueuedParticipantEvent> retired_events;
    std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
    std::shared_ptr<SignalClient> signal;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> publisher;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> subscriber;
    std::shared_ptr<webrtc::PeerConnectionObserver> publisher_observer;
    std::shared_ptr<webrtc::PeerConnectionObserver> subscriber_observer;
    std::vector<webrtc::scoped_refptr<webrtc::DataChannelInterface>> data_channels;
    std::vector<std::shared_ptr<webrtc::DataChannelObserver>> data_channel_observers;
    std::vector<RemoteTrackSinkBinding> track_sinks;
    PendingOperationCleanup pending;
    std::shared_ptr<telemetry::SessionTelemetry> telemetry_owner;
    std::shared_ptr<E2eeManager> disconnect_e2ee;
    std::shared_ptr<void> frame_trace_cleanup;
    std::vector<std::string> session_identities;
    uint64_t disconnected_generation = 0;
    {
        std::lock_guard lock(room_mutex_);
        if (connection_state_ == ConnectionState::Disconnected &&
            installed_session_generation_ == 0 &&
            !reconnect_active_) {
            CancelPendingDtmfLocked();
            frame_trace_cleanup = DetachFrameTraceSessionLocked(true);
            retired_events.swap(participant_events_);
            co_return; // Payloads outlive the lock, including this early exit.
        }
        connection_state_ = ConnectionState::Disconnected;
        disconnect_reason_ = reason;
        reconnect_disabled_ = true;
        reconnect_active_ = false;
        disconnected_generation =
            session_generation_.fetch_add(1, std::memory_order_acq_rel) + 1;
        installed_session_generation_ = 0;
        disconnect_e2ee = e2ee_manager_;
        if (local_participant_ && !local_participant_->identity().empty()) {
            session_identities.push_back(local_participant_->identity());
        }
        for (const auto& [_, remote] : remote_participants_) {
            if (remote && !remote->identity().empty()) {
                session_identities.push_back(remote->identity());
            }
        }
        listeners_snapshot = listeners_;
        signal = std::move(signal_client_);
        join_response_.reset();
        enabled_publish_codecs_.clear();
        session_rtc_config_.reset();
        session_signal_url_.clear();
        publisher = std::move(publisher_pc_);
        subscriber = std::move(subscriber_pc_);
        publisher_observer = std::move(publisher_observer_);
        subscriber_observer = std::move(subscriber_observer_);
        ResetIceCandidateStateLocked(true, true);
        if (local_participant_) {
            local_participant_->set_disconnect_reason(reason);
        }
        RetireAllMembershipsLocked(retired_events);
        local_participant_.reset();
        pending_local_unpublishes_.clear();
        ClearRemotePublicationMediaBindingsLocked();
        remote_participants_.clear();
        remote_participant_joined_at_ms_.clear();
        if (reliable_dc_) {
            data_channels.push_back(reliable_dc_);
            reliable_dc_ = nullptr;
        }
        if (lossy_dc_) {
            data_channels.push_back(lossy_dc_);
            lossy_dc_ = nullptr;
        }
        if (data_track_dc_) {
            data_channels.push_back(data_track_dc_);
            data_track_dc_ = nullptr;
        }
        for (auto& dc : remote_data_channels_) {
            if (dc) data_channels.push_back(dc);
        }
        remote_data_channels_.clear();
        data_channel_observers = std::move(data_channel_observers_);
        track_sinks = std::move(remote_track_sinks_);
        processed_remote_track_ids_.clear();
        pending_track_queue_.clear();
        deferred_room_messages_.clear();
        ClearSubscriptionSessionLocked();
        ResetReliableDataStateLocked();
        CancelIceDisconnectWatchLocked(-1);
        frame_trace_cleanup = DetachFrameTraceSessionLocked(true);
        pending = TakePendingOperationsLocked();
        telemetry_owner = session_telemetry_.lock();
    }

    const auto telemetry_operation_id = telemetry_owner
        ? telemetry_owner->StartOperation(
              telemetry::OperationKind::Disconnect,
              "disconnect",
              disconnect_accepted_at)
        : std::string{};
    TelemetryOperationSpan disconnect_operation(
        telemetry_owner,
        telemetry::OperationKind::Disconnect,
        telemetry_operation_id,
        true);

    retired_events.clear();
    frame_trace_cleanup.reset();

    FailPendingOperations(std::move(pending),
                          OperationErrorCode::Cancelled,
                          "disconnect",
                          "room disconnected");

    if (signal && signal->is_connected()) {
        proto::SignalRequest request;
        auto* leave = request.mutable_leave();
        leave->set_reason(ToProtoDisconnectReason(reason));
        leave->set_action(proto::LeaveRequest_Action_DISCONNECT);
        auto sent = std::make_shared<AwaitableState<void>>(executor_);
        livekit::safe_co_spawn(executor_, [signal, request = std::move(request), sent]() -> asio::awaitable<void> {
            try {
                co_await signal->SendAsync(request);
                CompleteAwaitable(sent);
            } catch (...) {
                FailAwaitable(sent, std::current_exception());
            }
        });
        try {
            co_await WaitAwaitable<void>(sent,
                                         operation_timeouts_.disconnect_grace,
                                         OperationKind::Disconnect,
                                         OperationErrorCode::SessionClosed,
                                         "send_leave");
        } catch (const std::exception&) {
            Log("WARNING", "LEAVE_SEND", secure_log::ExceptionSummary("send_leave"));
        }
    }

    if (signal) signal->Close();

    for (auto& dc : data_channels) {
        if (dc) {
            dc->UnregisterObserver();
            dc->Close();
        }
    }
    data_channels.clear();

    if (publisher) publisher->Close();
    if (subscriber && subscriber != publisher) subscriber->Close();
    DetachRemoteTrackSinks(std::move(track_sinks));
    if (disconnect_e2ee) {
        for (const auto& id : session_identities) {
            disconnect_e2ee->RetireParticipantControls(id, disconnected_generation);
        }
        disconnect_e2ee->RetireStaleGenerationControls(disconnected_generation);
    }

    publisher = nullptr;
    subscriber = nullptr;
    publisher_observer.reset();
    subscriber_observer.reset();
    data_channel_observers.clear();

    LifecycleListenerDelivery delivery;
    delivery.kind = LifecycleListenerEventKind::Disconnected;
    delivery.generation = disconnected_generation;
    delivery.required_state = ConnectionState::Disconnected;
    delivery.reason = reason;
    delivery.detail = (reason == RoomDisconnectReason::UserLeave)
        ? "Client Initiated Disconnect"
        : ToString(reason);
    delivery.listeners = std::move(listeners_snapshot);
    DeliverLifecycleListenerEvent(std::move(delivery));
    disconnect_operation.Finish(telemetry::OperationOutcome::Success);
    cohavora::platform::TrimProcessHeap();
    WebRTCManager::Instance().TrimThreadHeaps();
}

void Room::BeginServerDisconnect(
    RoomDisconnectReason reason,
    std::string detail,
    uint64_t event_generation) {
    bool should_finalize = false;
    std::shared_ptr<telemetry::SessionTelemetry> telemetry_owner;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(event_generation) ||
            connection_state_ == ConnectionState::Disconnected ||
            server_disconnect_finalizing_) {
            return;
        }
        disconnect_reason_ = reason;
        reconnect_disabled_ = true;
        server_disconnect_finalizing_ = true;
        telemetry_owner = session_telemetry_.lock();
        should_finalize = true;
    }

    if (!should_finalize) return;

    Log("SIGNAL", "LEAVE_DISCONNECT",
        "[Room] Server requested leave: reason=" + std::string(ToString(reason)) +
        ", detail=" + detail);
    const auto telemetry_operation_id = telemetry_owner
        ? telemetry_owner->StartOperation(
              telemetry::OperationKind::Disconnect, "server_disconnect")
        : std::string{};
    livekit::safe_co_spawn(executor_,
        [self = shared_from_this(), reason, detail = std::move(detail), event_generation,
         telemetry_owner = std::move(telemetry_owner),
         telemetry_operation_id]()
            -> asio::awaitable<void> {
            co_await self->FinalizeServerDisconnectAsync(
                reason, detail, event_generation,
                std::move(telemetry_owner), telemetry_operation_id);
        });
}

asio::awaitable<void> Room::FinalizeServerDisconnectAsync(
    RoomDisconnectReason reason,
    std::string detail,
    uint64_t event_generation,
    std::shared_ptr<telemetry::SessionTelemetry> telemetry_owner,
    std::string telemetry_operation_id) {
    TelemetryOperationSpan disconnect_operation(
        std::move(telemetry_owner),
        telemetry::OperationKind::Disconnect,
        std::move(telemetry_operation_id),
        true);
    std::deque<QueuedParticipantEvent> retired_events;
    std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
    std::shared_ptr<SignalClient> signal;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> publisher;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> subscriber;
    std::shared_ptr<webrtc::PeerConnectionObserver> publisher_observer;
    std::shared_ptr<webrtc::PeerConnectionObserver> subscriber_observer;
    std::vector<webrtc::scoped_refptr<webrtc::DataChannelInterface>> data_channels;
    std::vector<std::shared_ptr<webrtc::DataChannelObserver>> data_channel_observers;
    std::vector<RemoteTrackSinkBinding> track_sinks;
    PendingOperationCleanup pending;
    std::shared_ptr<E2eeManager> disconnect_e2ee;
    std::shared_ptr<void> frame_trace_cleanup;
    std::vector<std::string> session_identities;
    uint64_t disconnected_generation = 0;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(event_generation)) co_return;
        if (connection_state_ == ConnectionState::Disconnected &&
            installed_session_generation_ == 0) {
            server_disconnect_finalizing_ = false;
            CancelPendingDtmfLocked();
            frame_trace_cleanup = DetachFrameTraceSessionLocked(true);
            retired_events.swap(participant_events_);
            co_return;
        }
        connection_state_ = ConnectionState::Disconnected;
        disconnect_reason_ = reason;
        reconnect_attempts_ = 0;
        reconnect_active_ = false;
        server_disconnect_finalizing_ = false;
        disconnected_generation =
            session_generation_.fetch_add(1, std::memory_order_acq_rel) + 1;
        installed_session_generation_ = 0;
        disconnect_e2ee = e2ee_manager_;
        if (local_participant_ && !local_participant_->identity().empty()) {
            session_identities.push_back(local_participant_->identity());
        }
        for (const auto& [_, remote] : remote_participants_) {
            if (remote && !remote->identity().empty()) {
                session_identities.push_back(remote->identity());
            }
        }
        listeners_snapshot = listeners_;
        signal = std::move(signal_client_);
        join_response_.reset();
        enabled_publish_codecs_.clear();
        session_rtc_config_.reset();
        session_signal_url_.clear();
        publisher = std::move(publisher_pc_);
        subscriber = std::move(subscriber_pc_);
        publisher_observer = std::move(publisher_observer_);
        subscriber_observer = std::move(subscriber_observer_);
        ResetIceCandidateStateLocked(true, true);
        if (local_participant_) {
            local_participant_->set_disconnect_reason(reason);
        }
        RetireAllMembershipsLocked(retired_events);
        local_participant_.reset();
        pending_local_unpublishes_.clear();
        ClearRemotePublicationMediaBindingsLocked();
        remote_participants_.clear();
        remote_participant_joined_at_ms_.clear();
        if (reliable_dc_) {
            data_channels.push_back(reliable_dc_);
            reliable_dc_ = nullptr;
        }
        if (lossy_dc_) {
            data_channels.push_back(lossy_dc_);
            lossy_dc_ = nullptr;
        }
        if (data_track_dc_) {
            data_channels.push_back(data_track_dc_);
            data_track_dc_ = nullptr;
        }
        for (auto& dc : remote_data_channels_) {
            if (dc) data_channels.push_back(dc);
        }
        remote_data_channels_.clear();
        data_channel_observers = std::move(data_channel_observers_);
        track_sinks = std::move(remote_track_sinks_);
        processed_remote_track_ids_.clear();
        pending_track_queue_.clear();
        deferred_room_messages_.clear();
        ClearSubscriptionSessionLocked();
        ResetReliableDataStateLocked();
        CancelIceDisconnectWatchLocked(-1);
        frame_trace_cleanup = DetachFrameTraceSessionLocked(true);
        suppress_next_connected_event_ = false;
        pending = TakePendingOperationsLocked();
    }

    retired_events.clear();
    frame_trace_cleanup.reset();

    FailPendingOperations(std::move(pending),
                          OperationErrorCode::SessionClosed,
                          "server_leave",
                          detail);
    if (signal) signal->Close();
    for (auto& dc : data_channels) {
        if (dc) {
            dc->UnregisterObserver();
            dc->Close();
        }
    }
    if (publisher) publisher->Close();
    if (subscriber && subscriber != publisher) subscriber->Close();
    DetachRemoteTrackSinks(std::move(track_sinks));
    if (disconnect_e2ee) {
        for (const auto& id : session_identities) {
            disconnect_e2ee->RetireParticipantControls(id, disconnected_generation);
        }
        disconnect_e2ee->RetireStaleGenerationControls(disconnected_generation);
    }
    data_channels.clear();
    publisher = nullptr;
    subscriber = nullptr;
    publisher_observer.reset();
    subscriber_observer.reset();
    data_channel_observers.clear();
    LifecycleListenerDelivery delivery;
    delivery.kind = LifecycleListenerEventKind::Disconnected;
    delivery.generation = disconnected_generation;
    delivery.required_state = ConnectionState::Disconnected;
    delivery.reason = reason;
    delivery.detail = std::move(detail);
    delivery.listeners = std::move(listeners_snapshot);
    DeliverLifecycleListenerEvent(std::move(delivery));
    disconnect_operation.Finish(telemetry::OperationOutcome::Success);
    cohavora::platform::TrimProcessHeap();
    WebRTCManager::Instance().TrimThreadHeaps();
}


void Room::OnIceConnected() {
    OnIceConnected(session_generation_.load(std::memory_order_acquire), -1);
}

void Room::OnIceConnected(uint64_t generation, int pc_type) {
    BeforeNativeEventCommit(generation);
    {
        std::lock_guard lock(room_mutex_);
        if (!IsNativeGenerationCurrentLocked(generation)) return;
        CancelIceDisconnectWatchLocked(pc_type);
        for (const auto& kv : remote_participants_) {
            if (kv.second) {
                for (const auto& pub_kv : kv.second->tracks()) {
                    if (!pub_kv.second || !pub_kv.second->track() ||
                        pub_kv.second->track()->kind() != TrackKind::Video) {
                        continue;
                    }
                    const auto key = MakeSubscriptionIntentKeyLocked(
                        kv.first, kv.second->identity(), pub_kv.first);
                    auto& intent = EnsureSubscriptionIntentLocked(key);
                    if (intent.subscribed) {
                        if (remote_media_plan_active_) intent.settings_dirty = true;
                        QueueSubscriptionUpdateLocked(key);
                    }
                }
            }
        }
    }
}

void Room::CancelIceDisconnectWatchLocked(int pc_type) {
    const auto cancelSlot = [this](int idx) {
        ice_disconnect_watch_seq_[idx]++;
        if (ice_disconnect_timers_[idx]) {
            std::error_code ec;
            ice_disconnect_timers_[idx]->cancel(ec);
            ice_disconnect_timers_[idx].reset();
        }
    };
    if (pc_type == 0 || pc_type == 1) {
        cancelSlot(pc_type);
    } else {
        cancelSlot(0);
        cancelSlot(1);
    }
}

void Room::TriggerMediaReconnect(uint64_t generation, const char* reason) {
    auto operation_admission = callback_gate_->Enter();
    if (!operation_admission) return;
    bool should_reconnect = false;
    uint64_t reconnect_generation = 0;
    std::optional<RemoteMediaRecoveryRequest> media_recovery_request;
    RemoteMediaRecoveryHandler media_recovery_handler;
    std::shared_ptr<telemetry::SessionTelemetry> reconnect_telemetry;
    std::string reconnect_episode_id;
    std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsNativeGenerationCurrentLocked(generation) ||
            installed_session_generation_ != generation ||
            server_disconnect_finalizing_ || reconnect_disabled_ ||
            reconnect_active_ ||
            connection_state_ != ConnectionState::Connected ||
            reconnect_attempts_ >= kMaxReconnectAttempts) {
            return;
        }
        connection_state_ = ConnectionState::Reconnecting;
        InvalidatePipelineSamplingLocked();
        reconnect_attempts_++;
        CancelIceDisconnectWatchLocked(-1);
        PauseSubscriptionSendingLocked();
        if (remote_media_plan_active_ && remote_media_recovery_handler_) {
            media_recovery_request = BeginRemoteMediaRecoveryLocked();
            media_recovery_handler = remote_media_recovery_handler_;
        }
        reconnect_telemetry = session_telemetry_.lock();
        if (reconnect_telemetry) {
            reconnect_episode_id = reconnect_telemetry->StartOperation(
                telemetry::OperationKind::ReconnectEpisode,
                "reconnect_episode");
        }
        should_reconnect = true;
        reconnect_generation = session_generation_.load(std::memory_order_acquire);
        listeners_snapshot = listeners_;
    }
    if (!should_reconnect) return;

    Log("WEBRTC", "MEDIA_RECONNECT",
        std::string("Triggering reconnect after media disconnect: ") +
        (reason ? reason : "unknown"));
    LifecycleListenerDelivery delivery;
    delivery.kind = LifecycleListenerEventKind::Reconnecting;
    delivery.generation = reconnect_generation;
    delivery.required_state = ConnectionState::Reconnecting;
    delivery.listeners = std::move(listeners_snapshot);
    DeliverLifecycleListenerEvent(std::move(delivery));
    if (media_recovery_request && media_recovery_handler) {
        try {
            media_recovery_handler(*media_recovery_request);
        } catch (...) {
            Log("WARNING", "MEDIA_RECOVERY_HANDLER",
                "Remote media recovery handler failed; waiting for timeout");
        }
    }
    livekit::safe_co_spawn(executor_,
        [self = shared_from_this(), reconnect_generation,
         reconnect_telemetry = std::move(reconnect_telemetry),
         reconnect_episode_id = std::move(reconnect_episode_id)]()
            -> asio::awaitable<void> {
        co_await self->AttemptReconnect(
            reconnect_generation,
            reconnect_telemetry,
            reconnect_episode_id);
    });
}

void Room::OnIceConnectionDisconnected(int pc_type, uint64_t generation) {
    BeforeNativeEventCommit(generation);
    const int idx = (pc_type == 1) ? 1 : 0;
    std::shared_ptr<asio::steady_timer> timer;
    uint64_t watch_seq = 0;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsNativeGenerationCurrentLocked(generation) ||
            server_disconnect_finalizing_ || reconnect_disabled_ ||
            reconnect_active_ ||
            connection_state_ != ConnectionState::Connected) {
            return;
        }
        CancelIceDisconnectWatchLocked(idx);
        watch_seq = ice_disconnect_watch_seq_[idx];
        timer = std::make_shared<asio::steady_timer>(executor_, kIceDisconnectGracePeriod);
        ice_disconnect_timers_[idx] = timer;
    }
    livekit::safe_co_spawn(executor_,
        [weak = weak_from_this(), idx, pc_type, generation, watch_seq, timer]() -> asio::awaitable<void> {
            std::error_code ec;
            co_await timer->async_wait(asio::redirect_error(asio::use_awaitable, ec));
            if (ec == asio::error::operation_aborted) {
                co_return;
            }
            const auto room = weak.lock();
            if (!room) co_return;
            webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc;
            {
                std::lock_guard lock(room->room_mutex_);
                if (!room->IsNativeGenerationCurrentLocked(generation) ||
                    room->server_disconnect_finalizing_ || room->reconnect_disabled_ ||
                    room->reconnect_active_ ||
                    room->connection_state_ != ConnectionState::Connected ||
                    room->ice_disconnect_watch_seq_[idx] != watch_seq) {
                    co_return;
                }
                pc = (pc_type == 1) ? room->subscriber_pc_ : room->publisher_pc_;
            }
            if (!pc) co_return;
            const auto ice_state = pc->ice_connection_state();
            if (ice_state == webrtc::PeerConnectionInterface::kIceConnectionDisconnected ||
                ice_state == webrtc::PeerConnectionInterface::kIceConnectionFailed) {
                room->TriggerMediaReconnect(generation, "ice_disconnected_timeout");
            }
        });
}

void Room::OnIceConnectionFailed(int pc_type, uint64_t generation) {
    BeforeNativeEventCommit(generation);
    {
        std::lock_guard lock(room_mutex_);
        if (!IsNativeGenerationCurrentLocked(generation)) return;
        CancelIceDisconnectWatchLocked(pc_type);
    }
    TriggerMediaReconnect(generation, "ice_failed");
}

void Room::OnPeerConnectionStateChanged(
    int pc_type,
    webrtc::PeerConnectionInterface::PeerConnectionState state) {
    OnPeerConnectionStateChanged(pc_type, state, session_generation_.load(std::memory_order_acquire));
}

void Room::OnPeerConnectionStateChanged(int pc_type,
    webrtc::PeerConnectionInterface::PeerConnectionState state, uint64_t generation) {
    BeforeNativeEventCommit(generation);
    std::vector<std::shared_ptr<AwaitableState<void>>> success;
    std::vector<std::shared_ptr<AwaitableState<void>>> failure;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsNativeGenerationCurrentLocked(generation)) return;
        for (const auto& waiter : pending_pc_waits_) {
            if (waiter.generation != generation || waiter.pc_type != pc_type) continue;
            if (state == webrtc::PeerConnectionInterface::PeerConnectionState::kConnected) {
                success.push_back(waiter.completion);
            } else if (state == webrtc::PeerConnectionInterface::PeerConnectionState::kFailed ||
                       state == webrtc::PeerConnectionInterface::PeerConnectionState::kClosed) {
                failure.push_back(waiter.completion);
            }
        }
    }
    for (const auto& completion : success) CompleteAwaitable(completion);
    for (const auto& completion : failure) {
        FailAwaitable(completion, std::make_exception_ptr(OperationError(
            OperationKind::Connect,
            OperationErrorCode::PeerConnectionCreateFailed,
            "peer_connection_state",
            "primary peer connection failed before becoming connected",
            true)));
    }
    if (state == webrtc::PeerConnectionInterface::PeerConnectionState::kFailed) {
        TriggerMediaReconnect(generation, "pc_failed");
    }
}

asio::awaitable<void> Room::WaitForPrimaryPeerConnection(
    std::chrono::milliseconds timeout,
    uint64_t generation) {
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc;
    int pc_type = 0;
    auto completion = std::make_shared<AwaitableState<void>>(executor_);
    {
        std::lock_guard lock(room_mutex_);
        if (generation != session_generation_.load(std::memory_order_acquire)) {
            throw OperationError(OperationKind::Connect,
                                 OperationErrorCode::Cancelled,
                                 "wait_primary_pc",
                                 "session was replaced while waiting for peer connection");
        }
        pc_type = primary_pc_type_;
        pc = pc_type == 1 ? subscriber_pc_ : publisher_pc_;
        if (!pc) {
            throw OperationError(OperationKind::Connect,
                                 OperationErrorCode::PeerConnectionCreateFailed,
                                 "wait_primary_pc",
                                 "primary peer connection is null");
        }
        pending_pc_waits_.push_back({generation, pc_type, completion});
    }

    auto state = pc->peer_connection_state();
    if (state == webrtc::PeerConnectionInterface::PeerConnectionState::kConnected) {
        CompleteAwaitable(completion);
    } else if (state == webrtc::PeerConnectionInterface::PeerConnectionState::kFailed ||
               state == webrtc::PeerConnectionInterface::PeerConnectionState::kClosed) {
        FailAwaitable(completion, std::make_exception_ptr(OperationError(
            OperationKind::Connect,
            OperationErrorCode::PeerConnectionCreateFailed,
            "wait_primary_pc",
            "primary peer connection is already failed",
            true)));
    }

    try {
        co_await WaitAwaitable<void>(completion, timeout,
                                     OperationKind::Connect,
                                     OperationErrorCode::PeerConnectionTimeout,
                                     "wait_primary_pc");
    } catch (...) {
        std::lock_guard lock(room_mutex_);
        pending_pc_waits_.erase(std::remove_if(pending_pc_waits_.begin(), pending_pc_waits_.end(),
            [&](const PendingPeerConnectionWait& item) { return item.completion == completion; }),
            pending_pc_waits_.end());
        throw;
    }

    std::lock_guard lock(room_mutex_);
    pending_pc_waits_.erase(std::remove_if(pending_pc_waits_.begin(), pending_pc_waits_.end(),
        [&](const PendingPeerConnectionWait& item) { return item.completion == completion; }),
        pending_pc_waits_.end());
}

void Room::OnDataChannelStateChanged(
    bool reliable,
    webrtc::DataChannelInterface::DataState state,
    uint64_t generation,
    const webrtc::DataChannelInterface* channel) {
    if (!reliable || !channel) return;
    BeforeNativeEventCommit(generation);

    std::vector<std::shared_ptr<AwaitableState<void>>> success;
    std::vector<std::shared_ptr<AwaitableState<void>>> failure;
    bool flush_retransmit = false;
    uint32_t retransmit_from_seq = 0;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsNativeGenerationCurrentLocked(generation) ||
            reliable_dc_.get() != channel) {
            return;
        }
        if (state == webrtc::DataChannelInterface::kOpen && pending_reliable_retransmit_) {
            flush_retransmit = true;
            retransmit_from_seq = pending_reliable_retransmit_from_seq_;
        }
        for (const auto& waiter : pending_reliable_dc_waits_) {
            if (waiter.generation != generation) continue;
            if (state == webrtc::DataChannelInterface::kOpen) {
                success.push_back(waiter.completion);
            } else if (state == webrtc::DataChannelInterface::kClosing ||
                       state == webrtc::DataChannelInterface::kClosed) {
                failure.push_back(waiter.completion);
            }
        }
    }
    for (const auto& completion : success) CompleteAwaitable(completion);
    for (const auto& completion : failure) {
        FailAwaitable(completion, std::make_exception_ptr(OperationError(
            OperationKind::Reconnect,
            OperationErrorCode::DataChannelUnavailable,
            "reliable_data_channel_state",
            "reliable data channel closed before becoming ready",
            true)));
    }
    if (flush_retransmit) {
        RetransmitReliablePacketsFrom(retransmit_from_seq, generation);
    }
}

asio::awaitable<void> Room::WaitForReliableDataChannel(
    std::chrono::milliseconds timeout,
    uint64_t generation) {
    webrtc::scoped_refptr<webrtc::DataChannelInterface> channel;
    auto completion = std::make_shared<AwaitableState<void>>(executor_);
    {
        std::lock_guard lock(room_mutex_);
        if (!IsNativeGenerationCurrentLocked(generation)) {
            throw OperationError(OperationKind::Reconnect,
                                 OperationErrorCode::Cancelled,
                                 "wait_reliable_data_channel",
                                 "session was replaced while waiting for data transport");
        }
        channel = reliable_dc_;
        if (!channel) {
            throw OperationError(OperationKind::Reconnect,
                                 OperationErrorCode::DataChannelUnavailable,
                                 "wait_reliable_data_channel",
                                 "reliable data channel is missing",
                                 true);
        }
        pending_reliable_dc_waits_.push_back({generation, completion});
    }

    OnDataChannelStateChanged(true, channel->state(), generation, channel.get());

    try {
        co_await WaitAwaitable<void>(completion, timeout,
                                     OperationKind::Reconnect,
                                     OperationErrorCode::DataChannelUnavailable,
                                     "wait_reliable_data_channel");
    } catch (...) {
        std::lock_guard lock(room_mutex_);
        pending_reliable_dc_waits_.erase(
            std::remove_if(pending_reliable_dc_waits_.begin(),
                           pending_reliable_dc_waits_.end(),
                [&](const PendingDataChannelWait& item) {
                    return item.completion == completion;
                }),
            pending_reliable_dc_waits_.end());
        throw;
    }

    std::lock_guard lock(room_mutex_);
    pending_reliable_dc_waits_.erase(
        std::remove_if(pending_reliable_dc_waits_.begin(),
                       pending_reliable_dc_waits_.end(),
            [&](const PendingDataChannelWait& item) {
                return item.completion == completion;
            }),
        pending_reliable_dc_waits_.end());
}

Room::PendingOperationCleanup Room::TakePendingOperationsLocked() {
    if (auto cancel = std::exchange(cancel_pending_join_, {})) cancel();
    // Retire only this bundle's streams, under the same lock as DC commits.
    for (auto& [id, entry] : active_text_readers_) entry.reader->OnStreamError("session closed");
    for (auto& [id, entry] : active_byte_readers_) entry.reader->OnStreamError("session closed");
    active_text_readers_.clear();
    active_byte_readers_.clear();
    incoming_stream_deadlines_.clear();
    if (incoming_stream_cleanup_timer_) {
        std::error_code ignored;
        incoming_stream_cleanup_timer_->cancel(ignored);
        incoming_stream_cleanup_timer_.reset();
    }
    incoming_reader_budget_ = std::make_shared<DataStreamReaderBudget>();
    incoming_data_streams_ = std::make_unique<IncomingDataStreamAssembler>(
        IncomingDataStreamAssembler::Limits{}, incoming_reader_budget_);
    PendingOperationCleanup pending;
    if (inbound_rpc_admission_) {
        inbound_rpc_admission_->ResetDedup();
    }
    {
        std::lock_guard lock(pending_rpc_mutex_);
        for (auto& [id, call] : pending_rpc_calls_) {
            call->finished = true;
            if (call->completion_cb) pending.rpc_completions.push_back(std::move(call->completion_cb));
        }
        pending_rpc_calls_.clear();
    }
    for (const auto& waiter : pending_pc_waits_) {
        pending.void_states.push_back(waiter.completion);
    }
    pending_pc_waits_.clear();
    for (const auto& waiter : pending_reliable_dc_waits_) {
        pending.void_states.push_back(waiter.completion);
    }
    pending_reliable_dc_waits_.clear();
    TakeDataTrackCleanupLocked(!reconnect_active_, pending.data_tracks);
    pending.void_states.insert(pending.void_states.end(),
                               negotiation_waiters_.begin(),
                               negotiation_waiters_.end());
    negotiation_waiters_.clear();
    pending.void_states.insert(pending.void_states.end(),
                               publisher_mutation_waiters_.begin(),
                               publisher_mutation_waiters_.end());
    publisher_mutation_waiters_.clear();
    if (publisher_sdp_trace_) publisher_sdp_trace_->Finish(diagnostic::Outcome::Cancelled, diagnostic::SdpReason::Stopped);
    if (subscriber_sdp_trace_) subscriber_sdp_trace_->Finish(diagnostic::Outcome::Cancelled, diagnostic::SdpReason::Stopped);
    publisher_sdp_trace_.reset();
    subscriber_sdp_trace_.reset();
    negotiation_state_ = NegotiationState::Idle;
    for (const auto& [cid, state] : pending_track_publishes_) {
        pending.publish_states.push_back(state);
    }
    pending_track_publishes_.clear();
    published_sender_track_ids_.clear();
    published_video_sender_activity_.clear();
    CancelVideoSendLayerHysteresisTimerLocked();
    ++send_layer_reconcile_epoch_;
    send_layer_reconcile_dirty_ = false;
    send_layer_reconcile_generation_ = 0;
    auto sender_crypto_retires = std::move(published_sender_crypto_retires_);
    published_sender_crypto_retires_.clear();
    CancelPendingDtmfLocked();
    if (!reconnect_active_) {
        media_publication_policies_.clear();
        if (!publisher_pc_ && !subscriber_pc_) native_e2ee_policy_.reset();
    }
    for (auto& [_, retire_list] : sender_crypto_retires) {
        for (auto& retire_fn : retire_list) {
            if (retire_fn) {
                try { retire_fn(); } catch (...) {}
            }
        }
    }
    return pending;
}

void Room::FailPendingOperations(PendingOperationCleanup pending,
                                 OperationErrorCode code,
                                 const std::string& stage,
                                 const std::string& message) {
    RpcPacket rpc_failure;
    rpc_failure.has_error = true;
    rpc_failure.error_code = static_cast<int>(RpcErrorCode::NETWORK_ERROR);
    rpc_failure.error_message = "RPC session retired";
    for (auto& complete : pending.rpc_completions) complete(rpc_failure);
    for (const auto& state : pending.void_states) {
        FailAwaitable(state, std::make_exception_ptr(OperationError(
            OperationKind::Connect, code, stage, message, true)));
    }
    for (const auto& state : pending.publish_states) {
        FailAwaitable(state, std::make_exception_ptr(OperationError(
            OperationKind::PublishTrack, code, stage, message, true)));
    }
    FinalizeDataTrackCleanup(std::move(pending.data_tracks), code, message);
}

void Room::CancelPendingOperations(OperationErrorCode code,
                                   const std::string& stage,
                                   const std::string& message) {
    PendingOperationCleanup pending;
    {
        std::lock_guard lock(room_mutex_);
        pending = TakePendingOperationsLocked();
    }
    FailPendingOperations(std::move(pending), code, stage, message);
}

void Room::FlushDeferredRoomMessages(uint64_t generation) {
    std::vector<std::shared_ptr<proto::SignalResponse>> messages;
    {
        std::lock_guard lock(room_mutex_);
        if (generation != session_generation_.load(std::memory_order_acquire) ||
            installed_session_generation_ != generation ||
            connection_state_ != ConnectionState::Connected) {
            return;
        }
        messages.swap(deferred_room_messages_);
    }
    for (auto& message : messages) {
        HandleSignalMessage(std::move(message), generation);
    }
}

void Room::OnLocalIceCandidate(const std::string& sdp, const std::string& sdp_mid, int sdp_mline_index, int pc_type) {
    OnLocalIceCandidate(sdp, sdp_mid, sdp_mline_index, pc_type, session_generation_.load(std::memory_order_acquire));
}

void Room::OnLocalIceCandidate(const std::string& sdp, const std::string& sdp_mid, int sdp_mline_index, int pc_type, uint64_t generation) {
    BeforeNativeEventCommit(generation);
    SendTrickleCandidate(sdp, sdp_mid, sdp_mline_index, pc_type, generation);
}

void Room::OnRemoteDataChannel(webrtc::scoped_refptr<webrtc::DataChannelInterface> data_channel) {
    OnRemoteDataChannel(data_channel, session_generation_.load(std::memory_order_acquire));
}

void Room::OnRemoteDataChannel(webrtc::scoped_refptr<webrtc::DataChannelInterface> data_channel, uint64_t generation) {
    if (!data_channel) return;
    const std::string label = data_channel->label();
    RoomDataChannelRole role = RoomDataChannelRole::Lossy;
    if (label == "_reliable" || label == "reliable") {
        role = RoomDataChannelRole::Reliable;
    } else if (label == "_data_track") {
        role = RoomDataChannelRole::DataTrack;
    }
    auto obs = CreateDataChannelObserver(role, generation, data_channel.get());
    // Until the commit below, registration belongs solely to this callback.
    data_channel->RegisterObserver(obs.get());
    BeforeNativeEventCommit(generation);
    {
        std::lock_guard lock(room_mutex_);
        if (IsNativeGenerationCurrentLocked(generation)) {
            data_channel_observers_.push_back(obs);
            remote_data_channels_.push_back(data_channel);
            return;
        }
    }
    data_channel->UnregisterObserver();
    data_channel->Close();
}

void Room::OnRenegotiationNeeded(int pc_type) {
    OnRenegotiationNeeded(pc_type, session_generation_.load(std::memory_order_acquire));
}

void Room::OnRenegotiationNeeded(int pc_type, uint64_t generation) {
    if (pc_type != 0) return; // Only the Publisher PC sends client-initiated Offers
    BeforeNativeEventCommit(generation);
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pub_pc;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsNativeGenerationCurrentLocked(generation)) return;
        pub_pc = publisher_pc_;
        if (negotiation_state_ != NegotiationState::Idle ||
            publisher_mutations_in_flight_ > 0) {
            return; // Already negotiating or mutating published tracks; avoid redundant renegotiation storms
        }
    }
    if (pub_pc && pub_pc->signaling_state() == webrtc::PeerConnectionInterface::SignalingState::kStable) {
        NegotiatePublisher(generation);
    }
}

void Room::HandleSignalEvent(const SignalEvent& event, uint64_t event_generation) {
    auto operation_admission = callback_gate_->Enter();
    if (!operation_admission) return;
    std::shared_ptr<ConnectAttemptInstrumentation> instrumentation_hooks;
    bool stale_event_at_admission = false;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(event_generation)) {
            stale_event_at_admission = true;
        } else {
            instrumentation_hooks = connect_attempt_instrumentation_;
        }
    }
    if (stale_event_at_admission) {
        Log("SIGNAL", "STALE_EVENT", "Ignoring signaling event from a replaced session");
        return;
    }

    // Instrumentation pauses here after admission and before the mutation boundary. The
    // production path is a no-op and still revalidates under room_mutex_.
    if (instrumentation_hooks && instrumentation_hooks->before_signal_event_commit) {
        instrumentation_hooks->before_signal_event_commit(event_generation);
    }

    if (event.type == SignalEvent::Close) {
        bool stale_event = false;
        bool should_reconnect = false;
        bool connect_failed = false;
        bool connect_failed_was_restart = false;
        bool server_disconnect_finalizing = false;
        uint64_t reconnect_generation = 0;
        uint64_t connect_failed_generation = 0;
        std::optional<RemoteMediaRecoveryRequest> media_recovery_request;
        RemoteMediaRecoveryHandler media_recovery_handler;
        std::shared_ptr<telemetry::SessionTelemetry> reconnect_telemetry;
        std::string reconnect_episode_id;
        std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
        PendingOperationCleanup connect_pending;
        {
            std::lock_guard lock(room_mutex_);
            if (!IsSignalGenerationCurrentLocked(event_generation)) {
                stale_event = true;
            } else {
                server_disconnect_finalizing = server_disconnect_finalizing_;
                if (server_disconnect_finalizing) {
                    // LeaveRequest cleanup owns the final notification. A following
                    // websocket close is expected and must not start a reconnect.
                } else if (!reconnect_disabled_ &&
                           connection_state_ == ConnectionState::Connected &&
                           reconnect_attempts_ < kMaxReconnectAttempts) {
                    connection_state_ = ConnectionState::Reconnecting;
                    InvalidatePipelineSamplingLocked();
                    reconnect_attempts_++;
                    PauseSubscriptionSendingLocked();
                    CancelIceDisconnectWatchLocked(-1);
                    if (remote_media_plan_active_ &&
                        remote_media_recovery_handler_) {
                        media_recovery_request = BeginRemoteMediaRecoveryLocked();
                        media_recovery_handler = remote_media_recovery_handler_;
                    }
                    reconnect_telemetry = session_telemetry_.lock();
                    if (reconnect_telemetry) {
                        reconnect_episode_id = reconnect_telemetry->StartOperation(
                            telemetry::OperationKind::ReconnectEpisode,
                            "reconnect_episode");
                    }
                    should_reconnect = true;
                    reconnect_generation = session_generation_.load(std::memory_order_acquire);
                } else if (connection_state_ == ConnectionState::Connecting) {
                    connection_state_ = ConnectionState::Disconnected;
                    connect_failed_generation =
                        session_generation_.fetch_add(1, std::memory_order_acq_rel) + 1;
                    connect_failed_was_restart = reconnect_active_;
                    connect_pending = TakePendingOperationsLocked();
                    connect_failed = true;
                }
                listeners_snapshot = listeners_;
            }
        }

        if (stale_event) {
            Log("SIGNAL", "STALE_EVENT", "Ignoring signaling event from a replaced session");
            return;
        }

        if (server_disconnect_finalizing) {
            return;
        } else if (connect_failed) {
            FailPendingOperations(
                std::move(connect_pending),
                OperationErrorCode::SessionClosed,
                "signal_close_during_connect",
                event.close_reason.empty() ? "signal closed during connect" : event.close_reason);
            if (!connect_failed_was_restart) {
                DeliverConnectionStateChanged(connect_failed_generation, ConnectionState::Disconnected);
            }
        } else if (should_reconnect) {
            LifecycleListenerDelivery delivery;
            delivery.kind = LifecycleListenerEventKind::Reconnecting;
            delivery.generation = reconnect_generation;
            delivery.required_state = ConnectionState::Reconnecting;
            delivery.listeners = listeners_snapshot;
            DeliverLifecycleListenerEvent(std::move(delivery));
            if (media_recovery_request && media_recovery_handler) {
                try {
                    media_recovery_handler(*media_recovery_request);
                } catch (...) {
                    Log("WARNING", "MEDIA_RECOVERY_HANDLER",
                        "Remote media recovery handler failed; waiting for timeout");
                }
            }
            livekit::safe_co_spawn(executor_,
                [self = shared_from_this(), reconnect_generation,
                 reconnect_telemetry = std::move(reconnect_telemetry),
                 reconnect_episode_id = std::move(reconnect_episode_id)]()
                    -> asio::awaitable<void> {
                co_await self->AttemptReconnect(
                    reconnect_generation,
                    reconnect_telemetry,
                    reconnect_episode_id);
            });
        } else {
            bool notify_disconnect = false;
            uint64_t disconnected_generation = 0;
            {
                std::lock_guard lock(room_mutex_);
                if (IsSignalGenerationCurrentLocked(event_generation) &&
                    connection_state_ != ConnectionState::Disconnected &&
                    connection_state_ != ConnectionState::Reconnecting) {
                    connection_state_ = ConnectionState::Disconnected;
                    disconnect_reason_ = RoomDisconnectReason::NetworkError;
                    if (local_participant_) {
                        local_participant_->set_disconnect_reason(RoomDisconnectReason::NetworkError);
                    }
                    disconnected_generation =
                        session_generation_.load(std::memory_order_acquire);
                    notify_disconnect = true;
                }
            }
            if (notify_disconnect) {
                LifecycleListenerDelivery delivery;
                delivery.kind = LifecycleListenerEventKind::Disconnected;
                delivery.generation = disconnected_generation;
                delivery.required_state = ConnectionState::Disconnected;
                delivery.reason = RoomDisconnectReason::NetworkError;
                delivery.detail = event.close_reason;
                delivery.listeners = std::move(listeners_snapshot);
                DeliverLifecycleListenerEvent(std::move(delivery));
            }
        }
    } else if (event.type == SignalEvent::Message) {
        HandleSignalMessage(event.message, event_generation);
    }
}

bool Room::IsSignalGenerationCurrentLocked(uint64_t event_generation) const {
    return !retired() && (event_generation == 0 ||
        event_generation == session_generation_.load(std::memory_order_acquire));
}

void Room::HandleSignalMessage(
    std::shared_ptr<proto::SignalResponse> msg,
    uint64_t event_generation) {
    if (!msg) return;

    // Internal control messages must always reach their transaction waiters.
    // User-visible room updates stay buffered until Connect commits.
    const bool internal_control = msg->has_answer() || msg->has_offer() ||
        msg->has_trickle() || msg->has_track_published() ||
        msg->has_media_sections_requirement() || msg->has_reconnect() ||
        msg->has_leave() ||
        msg->has_pong_resp() ||
        msg->has_publish_data_track_response() ||
        msg->has_unpublish_data_track_response() ||
        msg->has_data_track_subscriber_handles() ||
        msg->has_request_response();
    bool stale_message_at_admission = false;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(event_generation)) {
            stale_message_at_admission = true;
        } else if (!internal_control &&
                   connection_state_ == ConnectionState::Connecting) {
            deferred_room_messages_.push_back(std::move(msg));
            return;
        }
    }
    if (stale_message_at_admission) {
        Log("SIGNAL", "STALE_EVENT", "Ignoring signaling message from a replaced session");
        return;
    }
    // --- Full raw message type diagnostics ---
    {
        std::string type_tag = "UNKNOWN";
        if (msg->has_join())                         type_tag = "JOIN";
        else if (msg->has_answer())                  type_tag = "ANSWER";
        else if (msg->has_offer())                   type_tag = "OFFER";
        else if (msg->has_trickle())                 type_tag = "TRICKLE";
        else if (msg->has_update())                  type_tag = "PARTICIPANT_UPDATE";
        else if (msg->has_track_published())         type_tag = "TRACK_PUBLISHED";
        else if (msg->has_leave())                   type_tag = "LEAVE";
        else if (msg->has_mute())                    type_tag = "MUTE";
        else if (msg->has_speakers_changed())        type_tag = "SPEAKERS_CHANGED";
        else if (msg->has_room_update())             type_tag = "ROOM_UPDATE";
        else if (msg->has_connection_quality())      type_tag = "CONN_QUALITY";
        else if (msg->has_stream_state_update())     type_tag = "STREAM_STATE";
        else if (msg->has_subscribed_quality_update()) type_tag = "QUALITY_UPDATE";
        else if (msg->has_subscription_permission_update()) type_tag = "SUB_PERM_UPDATE";
        else if (msg->has_track_unpublished())       type_tag = "TRACK_UNPUBLISHED";
        else if (msg->has_reconnect())               type_tag = "RECONNECT";
        else if (msg->has_subscription_response())   type_tag = "SUB_RESP";
        else if (msg->has_request_response())        type_tag = "REQUEST_RESP";
        else if (msg->has_publish_data_track_response()) type_tag = "PUB_DATA_TRACK_RESP";
        else if (msg->has_unpublish_data_track_response()) type_tag = "UNPUB_DATA_TRACK_RESP";
        else if (msg->has_data_track_subscriber_handles()) type_tag = "DATA_TRACK_SUB_HANDLES";
        else if (msg->has_track_subscribed())        type_tag = "TRACK_SUBSCRIBED";
        else if (msg->has_media_sections_requirement()) type_tag = "MEDIA_SECTIONS_REQ";
        else if (msg->has_pong_resp()) type_tag = "PONG";
        else if (msg->has_refresh_token())           type_tag = "REFRESH_TOKEN";
        else if (msg->has_room_moved())              type_tag = "ROOM_MOVED";

        const auto category =
            msg->has_pong_resp() ||
            msg->has_speakers_changed() || msg->has_connection_quality() ||
            msg->has_stream_state_update()
                ? diagnostic::SignalCategory::Periodic
                : msg->has_track_published() || msg->has_track_unpublished() ||
                    msg->has_track_subscribed() || msg->has_subscribed_quality_update()
                    ? diagnostic::SignalCategory::Media
                    : type_tag == "UNKNOWN"
                        ? diagnostic::SignalCategory::Unknown
                        : diagnostic::SignalCategory::Control;
        const auto count = signal_message_counts_[static_cast<std::size_t>(
            category)].fetch_add(1, std::memory_order_relaxed) + 1;
        const bool window_sample = count % 16 == 0 && count % 64 != 0 &&
            diagnostic::DiagnosticWindowActive();
        if (count == 1 || count % 64 == 0 || window_sample) {
            diagnostic::Event summary;
            summary.kind = diagnostic::EventKind::SignalMessageSummary;
            summary.context.room_generation = event_generation;
            summary.context.has_room_generation = true;
            summary.signal_category = category;
            summary.signal_message_count = count;
            summary.window_sample = window_sample;
            EmitDiagnostic(summary);
        }

        if (type_tag == "UNKNOWN") {
            Log("SIGNAL", "RAW_MSG", "[Signal] Unknown server message received (Case=" +
                std::to_string(msg->message_case()) + ", detail=[omitted])");
        } else if (type_tag != "PONG") {
            Log("SIGNAL", "RAW_MSG", "[Signal] Server message received: " + type_tag);
        }
    }

    if (msg->has_leave()) {
        const auto& leave = msg->leave();
        const auto reason = ToRoomDisconnectReason(leave.reason());
        std::string action_name = "UNKNOWN";
        switch (leave.action()) {
        case proto::LeaveRequest_Action_DISCONNECT: action_name = "DISCONNECT"; break;
        case proto::LeaveRequest_Action_RESUME: action_name = "RESUME"; break;
        case proto::LeaveRequest_Action_RECONNECT: action_name = "RECONNECT"; break;
        default: break;
        }
        const std::string detail = "LeaveRequest reason=" +
            std::string(ToString(reason)) + "(" +
            std::to_string(static_cast<int>(leave.reason())) + ")" +
            ", action=" + action_name + "(" +
            std::to_string(static_cast<int>(leave.action())) + ")";
        Log("SIGNAL", "LEAVE_RECEIVED", "[Room] Receive " + detail);

        // DUPLICATE_IDENTITY is an explicit, terminal server decision. Do not
        // wait for the websocket to close and accidentally enter the network
        // reconnect path. Other explicit DISCONNECT actions are terminal too;
        // Actions this client cannot interpret are ignored below.
        const bool server_requests_disconnect =
            leave.action() == proto::LeaveRequest_Action_DISCONNECT;
        const bool known_action = server_requests_disconnect ||
            leave.action() == proto::LeaveRequest_Action_RESUME ||
            leave.action() == proto::LeaveRequest_Action_RECONNECT;
        if (reason == RoomDisconnectReason::DuplicateIdentity ||
            server_requests_disconnect) {
            BeginServerDisconnect(reason, detail, event_generation);
        } else if (!known_action) {
            // A newer server may introduce actions this client cannot interpret.
            // Do not apply its region override or force a reconnect; a transport
            // close, if any, is handled by the normal signal-close path.
            Log("SIGNAL", "LEAVE_ACTION_UNSUPPORTED",
                "[Room] Ignoring unsupported " + detail);
        } else {
            if (leave.has_regions() && leave.regions().regions_size() > 0) {
                std::vector<proto::RegionInfo> sorted_regions(
                    leave.regions().regions().begin(),
                    leave.regions().regions().end());
                std::stable_sort(sorted_regions.begin(), sorted_regions.end(),
                    [](const proto::RegionInfo& a, const proto::RegionInfo& b) {
                        return a.distance() < b.distance();
                    });
                std::shared_ptr<SignalClient> signal;
                {
                    std::lock_guard lock(room_mutex_);
                    if (IsSignalGenerationCurrentLocked(event_generation)) {
                        signal = signal_client_;
                    }
                }
                if (signal) {
                    for (const auto& reg : sorted_regions) {
                        if (!reg.url().empty() && signal->SetOverrideUrl(reg.url())) {
                            break;
                        }
                    }
                }
            }

            if (leave.action() == proto::LeaveRequest_Action_RECONNECT) {
                bool start_reconnect = false;
                {
                    std::lock_guard lock(room_mutex_);
                    if (IsSignalGenerationCurrentLocked(event_generation) &&
                        !reconnect_disabled_ &&
                        (connection_state_ == ConnectionState::Connected ||
                         connection_state_ == ConnectionState::Reconnecting)) {
                        full_reconnect_requested_ = true;
                        start_reconnect = connection_state_ == ConnectionState::Connected;
                    }
                }
                if (start_reconnect) {
                    asio::post(executor_, [self = shared_from_this(), event_generation] {
                        self->HandleSignalEvent(
                            SignalEvent{SignalEvent::Close, nullptr, "server requested full reconnect"},
                            event_generation);
                    });
                }
            } else if (leave.action() == proto::LeaveRequest_Action_RESUME) {
                bool start_resume = false;
                {
                    std::lock_guard lock(room_mutex_);
                    if (IsSignalGenerationCurrentLocked(event_generation) &&
                        !reconnect_disabled_ &&
                        connection_state_ == ConnectionState::Connected) {
                        start_resume = true;
                    }
                }
                if (start_resume) {
                    asio::post(executor_, [self = shared_from_this(), event_generation] {
                        self->HandleSignalEvent(
                            SignalEvent{SignalEvent::Close, nullptr, "server requested signal resume"},
                            event_generation);
                    });
                }
            }
        }
        return;
    }

    if (msg->has_update()) {
        Log("SIGNAL", "PARTICIPANT_UPDATE", "ParticipantUpdate received (updated participants: " + std::to_string(msg->update().participants_size()) + ")");
        UpdateParticipants(msg->update().participants(), event_generation);
    } else if (msg->has_mute()) {
        Log("SIGNAL", "MUTE_UPDATE", "Track mute update received");
        UpdateTrackMute(msg->mute(), event_generation);
    } else if (msg->has_speakers_changed()) {
        HandleActiveSpeakerUpdate(msg->speakers_changed(), event_generation);
    } else if (msg->has_offer()) {
        HandleOfferSignal(msg->offer(), event_generation);
    } else if (msg->has_answer()) {
        HandleAnswerSignal(msg->answer(), event_generation);
    } else if (msg->has_trickle()) {
        HandleTrickleSignal(msg->trickle(), event_generation);
    } else if (msg->has_track_published()) {
        const auto& tp = msg->track_published();
        Log("SIGNAL", "TRACK_PUB_ACK", "TrackPublished ACK received");
        std::shared_ptr<AwaitableState<proto::TrackPublishedResponse>> pending;
        {
            std::lock_guard lock(room_mutex_);
            if (!IsSignalGenerationCurrentLocked(event_generation)) return;
            auto it = pending_track_publishes_.find(tp.cid());
            if (it != pending_track_publishes_.end()) pending = it->second;
        }
        if (pending) CompleteAwaitable(pending, tp);
    } else if (msg->has_publish_data_track_response()) {
        HandlePublishDataTrackResponse(msg->publish_data_track_response(), event_generation);
    } else if (msg->has_unpublish_data_track_response()) {
        HandleUnpublishDataTrackResponse(msg->unpublish_data_track_response(), event_generation);
    } else if (msg->has_data_track_subscriber_handles()) {
        HandleDataTrackSubscriberHandles(msg->data_track_subscriber_handles(), event_generation);
    } else if (msg->has_request_response()) {
        (void)HandleDataTrackRequestResponse(msg->request_response(), event_generation);
    } else if (msg->has_subscription_response()) {
        const auto& sr = msg->subscription_response();
        std::string err_str;
        switch (sr.err()) {
            case proto::SE_TRACK_NOTFOUND: err_str = "SE_TRACK_NOTFOUND (2)"; break;
            case proto::SE_CODEC_UNSUPPORTED: err_str = "SE_CODEC_UNSUPPORTED (1)"; break;
            default: err_str = "SE_UNKNOWN - subscription failed"; break;
        }
        Log("SIGNAL", "SUB_RESP", "SubscriptionResponse received: Err=" + err_str);
        UpdateTrackSubscriptionError(sr, event_generation);
    } else if (msg->has_subscription_permission_update()) {
        Log("SIGNAL", "SUB_PERM_UPDATE", "SubscriptionPermissionUpdate received (Allowed: " + std::string(msg->subscription_permission_update().allowed() ? "YES" : "NO") + ")");
        UpdateTrackSubscriptionPermission(
            msg->subscription_permission_update(), event_generation);
    } else if (msg->has_stream_state_update()) {
        Log("SIGNAL", "STREAM_STATE", "StreamStateUpdate received");
        UpdateTrackStreamStates(msg->stream_state_update(), event_generation);
    } else if (msg->has_room_update()) {
        Log("SIGNAL", "ROOM_UPDATE", "RoomUpdate received");
        UpdateRoomInfo(msg->room_update().room(), event_generation);
    } else if (msg->has_connection_quality()) {
        Log("SIGNAL", "CONN_QUALITY", "ConnectionQualityUpdate received");
        UpdateConnectionQuality(msg->connection_quality(), event_generation);
    } else if (msg->has_subscribed_quality_update()) {
        const auto& squ = msg->subscribed_quality_update();
        std::string track_sid = squ.track_sid();
        Log("SIGNAL", "QUALITY_UPDATE", "SFU Dynacast quality request received");

        std::map<std::string, std::map<livekit::proto::VideoQuality, bool>> codec_quality_map;
        std::map<livekit::proto::VideoQuality, bool> fallback_quality_states;
        const bool has_codec_map = !squ.subscribed_codecs().empty();

        for (const auto& sc : squ.subscribed_codecs()) {
            std::string c_lower = sc.codec();
            std::transform(c_lower.begin(), c_lower.end(), c_lower.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            // SFU sends MIME names (video/vp9), WebRTC uses codec names (VP9).
            if (c_lower.starts_with("video/")) c_lower.erase(0, 6);
            for (const auto& q : sc.qualities()) {
                codec_quality_map[c_lower][q.quality()] = q.enabled();
            }
        }
        if (!has_codec_map) {
            for (const auto& q : squ.subscribed_qualities()) {
                fallback_quality_states[q.quality()] = q.enabled();
            }
        }

        std::shared_ptr<Track> quality_local_track;
        {
            std::lock_guard lock(room_mutex_);
            if (!IsSignalGenerationCurrentLocked(event_generation)) return;
            if (pending_local_unpublishes_.contains(track_sid)) return;
            auto quality_publication =
                local_participant_ ? local_participant_->get_publication(track_sid) : nullptr;
            quality_local_track = quality_publication ? quality_publication->track() : nullptr;
            if (quality_local_track && quality_local_track->kind() == TrackKind::Video) {
                auto [act_it, inserted] = published_video_sender_activity_.try_emplace(quality_local_track.get());
                auto& activity = act_it->second;
                if (inserted) {
                    activity.track_sid = track_sid;
                    activity.is_screen_share =
                        (quality_local_track->source() == TrackSource::ScreenShareVideo);
                }
                if (has_codec_map) {
                    if (!activity.has_codec_sfu_map) {
                        activity.codec_sfu_qualities.clear();
                    }
                    activity.has_codec_sfu_map = true;
                    for (const auto& [codec_name, qmap] : codec_quality_map) {
                        PublishedVideoSenderActivity::CodecSfuQualityState st;
                        st.has_update = !qmap.empty();
                        if (const auto q_it = qmap.find(proto::VideoQuality::LOW); q_it != qmap.end())
                            st.low = q_it->second;
                        if (const auto q_it = qmap.find(proto::VideoQuality::MEDIUM); q_it != qmap.end())
                            st.medium = q_it->second;
                        if (const auto q_it = qmap.find(proto::VideoQuality::HIGH); q_it != qmap.end())
                            st.high = q_it->second;
                        activity.codec_sfu_qualities[codec_name] = st;
                    }
                } else {
                    activity.has_codec_sfu_map = false;
                    PublishedVideoSenderActivity::CodecSfuQualityState st;
                    st.has_update = !fallback_quality_states.empty();
                    if (const auto q_it = fallback_quality_states.find(proto::VideoQuality::LOW);
                        q_it != fallback_quality_states.end()) st.low = q_it->second;
                    if (const auto q_it = fallback_quality_states.find(proto::VideoQuality::MEDIUM);
                        q_it != fallback_quality_states.end()) st.medium = q_it->second;
                    if (const auto q_it = fallback_quality_states.find(proto::VideoQuality::HIGH);
                        q_it != fallback_quality_states.end()) st.high = q_it->second;
                    activity.fallback_sfu_quality = st;
                }
            } else {
                quality_local_track.reset();
            }
        }
        if (quality_local_track) {
            ReconcilePublishedVideoSenderLayers(event_generation, quality_local_track.get());
        }
    } else if (msg->has_media_sections_requirement()) {
        const auto& msr = msg->media_sections_requirement();
        Log("SIGNAL", "MEDIA_SEC_REQ", "MediaSectionsRequirement received: audio=" + std::to_string(msr.num_audios()) + ", video=" + std::to_string(msr.num_videos()));
        HandleMediaSectionsRequirement(msr, event_generation);
    } else if (msg->has_refresh_token()) {
        const std::string& token = msg->refresh_token();
        std::shared_ptr<SignalClient> signal;
        std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
        {
            std::lock_guard lock(room_mutex_);
            if (!IsSignalGenerationCurrentLocked(event_generation)) return;
            event_generation = session_generation_.load(std::memory_order_acquire);
            signal = signal_client_;
            listeners_snapshot = listeners_;
        }
        if (signal && !token.empty()) {
            signal->UpdateToken(token);
        }
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnTokenRefreshed(token);
            });
        }
    } else if (msg->has_track_subscribed()) {
        const std::string& track_sid = msg->track_subscribed().track_sid();
        std::shared_ptr<TrackPublication> pub;
        std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
        {
            std::lock_guard lock(room_mutex_);
            if (!IsSignalGenerationCurrentLocked(event_generation)) return;
            event_generation = session_generation_.load(std::memory_order_acquire);
            if (local_participant_) {
                pub = local_participant_->get_publication(track_sid);
            }
            listeners_snapshot = listeners_;
        }
        if (pub) {
            for (const auto& listener : listeners_snapshot) {
                DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                    target.OnLocalTrackSubscribed(pub);
                });
            }
        }
    } else if (msg->has_track_unpublished()) {
        const std::string& track_sid = msg->track_unpublished().track_sid();
        std::shared_ptr<TrackPublication> pub;
        std::shared_ptr<Track> track;
        std::shared_ptr<LocalParticipant> local_snapshot;
        bool encryption_changed = false;
        bool local_encrypted = false;
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pub_pc;
        std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
        std::shared_ptr<telemetry::SessionTelemetry> telemetry_owner;
        std::string telemetry_key;
        std::shared_ptr<E2eeManager> unpub_e2ee;
        std::string unpub_identity;
        std::vector<std::string> unpub_sender_ids;
        std::vector<std::function<void()>> unpub_retire_cryptors;
        bool unpub_erased_video_activity = false;
        {
            std::lock_guard lock(room_mutex_);
            if (!IsSignalGenerationCurrentLocked(event_generation)) return;
            event_generation = session_generation_.load(std::memory_order_acquire);
            unpub_e2ee = e2ee_manager_;
            if (local_participant_) {
                local_snapshot = local_participant_;
                unpub_identity = local_participant_->identity();
                pub = local_participant_->get_publication(track_sid);
                if (pub) {
                    track = pub->track();
                    local_participant_->remove_publication(track_sid);
                    encryption_changed =
                        RefreshParticipantEncryptionStatusLocked(local_participant_, &local_encrypted);
                }
            }
            published_track_records_.erase(
                std::remove_if(published_track_records_.begin(),
                               published_track_records_.end(),
                               [&track_sid, &track](const PublishedTrackRecord& record) {
                                   return record.previous_sid == track_sid || (track && record.track == track);
                               }),
                published_track_records_.end());
            pub_pc = publisher_pc_;
            pending_local_unpublishes_.erase(track_sid);
            if (track) {
                media_publication_policies_.erase(track.get());
                if (const auto ids_it = published_sender_track_ids_.find(track.get());
                    ids_it != published_sender_track_ids_.end()) {
                    unpub_sender_ids = ids_it->second;
                }
                if (!pub_pc || !pub) {
                    if (const auto ret_it = published_sender_crypto_retires_.find(track.get());
                        ret_it != published_sender_crypto_retires_.end()) {
                        unpub_retire_cryptors = std::move(ret_it->second);
                        published_sender_crypto_retires_.erase(ret_it);
                    }
                    published_sender_track_ids_.erase(track.get());
                }
                unpub_erased_video_activity = published_video_sender_activity_.erase(track.get()) > 0;
                if (track->rtc_track()) {
                    telemetry_key = LocalPublishTelemetryKey(track->rtc_track()->id());
                    unpub_sender_ids.push_back(track->rtc_track()->id());
                }
            }
            telemetry_owner = session_telemetry_.lock();
            listeners_snapshot = listeners_;
        }
        if (unpub_erased_video_activity) {
            ScheduleVideoSendLayerReconcile(event_generation);
        }
        for (auto& retire_fn : unpub_retire_cryptors) {
            if (retire_fn) {
                try { retire_fn(); } catch (...) {}
            }
        }
        if (unpub_e2ee && !unpub_identity.empty()) {
            for (const auto& sender_id : unpub_sender_ids) {
                unpub_e2ee->RetireTrackControl(unpub_identity, sender_id, event_generation);
            }
            unpub_e2ee->RetireTrackControl(unpub_identity, track_sid, event_generation);
        }
        if (pub) {
            if (pub_pc && track) {
                livekit::safe_co_spawn(executor_, [self = shared_from_this(), track, event_generation]() -> asio::awaitable<void> {
                    try {
                        co_await self->RemoveLocalTrackFromPublisherAsync(track, event_generation);
                    } catch (...) {}
                });
            }
            for (const auto& listener : listeners_snapshot) {
                NotifyCommittedPublication({event_generation}, listener, [&](RoomListener& target) {
                    target.OnLocalTrackUnpublished(pub);
                });
            }
            if (encryption_changed && local_snapshot) {
                for (const auto& listener : listeners_snapshot) {
                    NotifyCommittedPublication({event_generation}, listener, [&](RoomListener& target) {
                        target.OnParticipantEncryptionStatusChanged(local_snapshot, local_encrypted);
                    });
                }
            }
            pub->set_track(nullptr);
            if (telemetry_owner && !telemetry_key.empty()) {
                const auto video = std::dynamic_pointer_cast<LocalVideoTrack>(track);
                telemetry_owner->EndLocalPublication(
                    telemetry_key,
                    std::chrono::steady_clock::now(),
                    video ? std::optional{SampleLocalVideoPipeline(video)} : std::nullopt);
            }
            if (auto video = std::dynamic_pointer_cast<LocalVideoTrack>(track)) {
                video->set_publish_telemetry_probe({});
            }
            if (track) track->set_sid("");
        }
    } else if (msg->has_room_moved()) {
        const auto& rm = msg->room_moved();
        std::shared_ptr<SignalClient> signal;
        RoomInfo updated_room;
        std::string old_sid;
        std::string old_metadata;
        bool room_changed = false;
        bool sid_changed = false;
        bool metadata_changed = false;
        google::protobuf::RepeatedPtrField<proto::ParticipantInfo> combined_participants;
        std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
        {
            std::lock_guard lock(room_mutex_);
            if (!IsSignalGenerationCurrentLocked(event_generation)) return;
            event_generation = session_generation_.load(std::memory_order_acquire);
            signal = signal_client_;
            old_sid = room_info_.sid;
            old_metadata = room_info_.metadata;
            if (rm.has_room()) {
                updated_room = RoomInfoFromProto(rm.room());
                if (updated_room.sid.empty()) {
                    updated_room.sid = old_sid;
                }
                sid_changed = !updated_room.sid.empty() && updated_room.sid != old_sid;
                room_changed = (updated_room.sid != room_info_.sid ||
                                updated_room.name != room_info_.name ||
                                updated_room.metadata != room_info_.metadata ||
                                updated_room.num_participants != room_info_.num_participants);
                metadata_changed = (old_metadata != updated_room.metadata);
                room_info_ = updated_room;
                if (!updated_room.sid.empty()) {
                    subscription_room_sid_ = updated_room.sid;
                }
            } else {
                updated_room = room_info_;
            }
            if (rm.has_participant()) {
                if (local_participant_ && !rm.participant().sid().empty()) {
                    local_participant_->set_sid(rm.participant().sid());
                }
                *combined_participants.Add() = rm.participant();
            }
            std::set<std::string> moved_remote_sids;
            for (const auto& p : rm.other_participants()) {
                if (!p.sid().empty()) {
                    moved_remote_sids.insert(p.sid());
                }
                *combined_participants.Add() = p;
            }
            for (const auto& [existing_sid, _] : remote_participants_) {
                if (moved_remote_sids.find(existing_sid) == moved_remote_sids.end()) {
                    auto* departed = combined_participants.Add();
                    departed->set_sid(existing_sid);
                    departed->set_state(proto::ParticipantInfo::DISCONNECTED);
                }
            }
            listeners_snapshot = listeners_;
        }
        if (signal && !rm.token().empty()) {
            signal->UpdateToken(rm.token());
        }
        if (!combined_participants.empty()) {
            UpdateParticipants(combined_participants, event_generation);
        }
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnRoomMoved(updated_room, rm.token());
            });
            if (sid_changed) {
                DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                    target.OnRoomSidChanged(updated_room.sid);
                });
            }
            if (metadata_changed) {
                DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                    target.OnRoomMetadataChanged(updated_room, old_metadata, updated_room.metadata);
                });
            }
            if (room_changed) {
                DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                    target.OnRoomUpdated(updated_room);
                });
            }
        }
    }
}

void Room::UpdateParticipants(
    const google::protobuf::RepeatedPtrField<proto::ParticipantInfo>& participants,
    uint64_t event_generation) {
    std::vector<std::shared_ptr<RemoteParticipant>> newly_connected;
    std::vector<std::pair<std::shared_ptr<RemoteParticipant>, std::shared_ptr<TrackPublication>>> newly_published_tracks;
    std::set<std::string> encryption_metadata_ready;
    bool encryption_resume = false;
    std::vector<std::pair<std::shared_ptr<RemoteTrackPublication>, uint64_t>> encryption_rejected_bindings;
    std::vector<std::pair<std::shared_ptr<RemoteParticipant>, std::shared_ptr<TrackPublication>>> unpublished_tracks;
    std::vector<std::pair<std::shared_ptr<RemoteParticipant>, std::shared_ptr<RemoteDataTrack>>>
        newly_published_data_tracks;
    std::vector<std::pair<std::shared_ptr<RemoteParticipant>, std::string>>
        unpublished_data_tracks;
    DataTrackCleanupBatch retired_data_track_cleanup;
    std::vector<std::shared_ptr<RemoteParticipant>> disconnected;
    struct AttrChange {
        std::shared_ptr<Participant> participant;
        std::map<std::string, std::string> attrs;
    };
    std::vector<AttrChange> changed_attributes_events;

    struct PermChange {
        std::shared_ptr<Participant> participant;
        ParticipantPermission old_perm;
        ParticipantPermission new_perm;
    };
    std::vector<PermChange> changed_permissions_events;

    struct MetadataChange {
        std::shared_ptr<Participant> participant;
        std::string old_metadata;
        std::string new_metadata;
    };
    std::vector<MetadataChange> changed_metadata_events;

    struct TrackSubscriptionFailureEvent {
        std::string track_sid;
        TrackPublication::SubscriptionError error = TrackPublication::SubscriptionError::None;
        std::shared_ptr<RemoteParticipant> participant;
        std::shared_ptr<TrackPublication> publication;
    };
    std::vector<TrackSubscriptionFailureEvent> subscription_failed_events;

    struct NameChange {
        std::shared_ptr<Participant> participant;
        std::string old_name;
        std::string new_name;
    };
    std::vector<NameChange> changed_name_events;

    struct MuteChange {
        std::shared_ptr<Participant> participant;
        std::shared_ptr<TrackPublication> publication;
        bool muted;
    };
    std::vector<MuteChange> changed_mute_events;

    struct EncryptionStatusChange {
        std::shared_ptr<Participant> participant;
        bool is_encrypted = false;
    };
    std::vector<EncryptionStatusChange> changed_encryption_events;

    std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
    std::shared_ptr<SignalClient> signal_snapshot;
    std::shared_ptr<E2eeManager> e2ee_snapshot;
    std::vector<std::pair<std::string, std::string>> retired_remote_track_controls;
    std::vector<std::string> departed_identities;
    std::vector<TrackKey> removed_track_keys;
    std::vector<std::string> removed_video_telemetry_keys;
    std::vector<std::string> removed_audio_telemetry_keys;
    std::vector<std::shared_ptr<Track>> removed_tracks;
    std::vector<OutputBinding> mute_output_bindings;

    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(event_generation)) return;
        event_generation = session_generation_.load(std::memory_order_acquire);
        signal_snapshot = signal_client_;
        e2ee_snapshot = e2ee_manager_;
        const bool emit_events = (connection_state_ != ConnectionState::Connecting);
        if (emit_events) {
            listeners_snapshot = listeners_;
        }

        const auto retire_remote_data_track_locked =
            [&](const std::shared_ptr<RemoteParticipant>& remote, const std::string& dt_sid) {
                remote->remove_data_track(dt_sid);
                const auto dt_it = remote_data_tracks_.find(dt_sid);
                if (dt_it != remote_data_tracks_.end()) {
                    auto entry = dt_it->second;
                    remote_data_tracks_.erase(dt_it);
                    if (entry) {
                        entry->published = false;
                        if (entry->assigned_sub_handle != 0) {
                            data_track_sub_handles_.erase(entry->assigned_sub_handle);
                            entry->assigned_sub_handle = 0;
                        }
                        if (auto live = entry->track.lock()) {
                            retired_data_track_cleanup.remote_tracks.push_back(std::move(live));
                        }
                        for (auto& pending_sub : entry->pending_subscribes) {
                            if (pending_sub) {
                                retired_data_track_cleanup.subscribe_states.push_back(
                                    std::move(pending_sub));
                            }
                        }
                        entry->pending_subscribes.clear();
                        for (const auto& weak_stream : entry->active_streams) {
                            if (auto stream = weak_stream.lock()) {
                                retired_data_track_cleanup.streams.push_back(std::move(stream));
                            }
                        }
                        entry->active_streams.clear();
                    }
                }
                if (emit_events) {
                    auto evt = MakeParticipantEventLocked(
                        ParticipantEventKind::DataTrackUnpublished, remote, false);
                    evt.data_track_sid = dt_sid;
                    EnqueueParticipantEventLocked(std::move(evt));
                }
                unpublished_data_tracks.emplace_back(remote, dt_sid);
            };

        const auto retire_remote = [&](auto it) {
            const auto remote = it->second;
            std::erase_if(remote_data_track_schemas_, [&](const auto& schema) {
                return schema.first.first == remote->sid();
            });
            for (const auto& [dt_sid, dt] : remote->data_tracks()) {
                (void)dt;
                retire_remote_data_track_locked(remote, dt_sid);
            }
            for (const auto& [sid, publication] : remote->tracks()) {
                if (!remote->identity().empty() && !sid.empty()) {
                    retired_remote_track_controls.emplace_back(remote->identity(), sid);
                }
                const auto intent_key = MakeSubscriptionIntentKeyLocked(
                    remote->sid(), remote->identity(), sid);
                subscription_intents_.erase(intent_key);
                CancelPendingSubscriptionUpdateLocked(intent_key);
                if (publication) {
                    if (const auto track = publication->track()) {
                        removed_tracks.push_back(track);
                        if (track->kind() == TrackKind::Video) {
                            removed_video_telemetry_keys.push_back(
                                RemoteVideoTelemetryKey(remote->sid(), sid));
                        } else if (track->kind() == TrackKind::Audio) {
                            removed_audio_telemetry_keys.push_back(
                                RemoteAudioTelemetryKey(remote->sid(), sid));
                        }
                    }
                    const auto track_membership = track_memberships_.find(publication.get());
                    if (track_membership != track_memberships_.end()) {
                        removed_track_keys.push_back(track_membership->second->key);
                    }
                }
                if (const auto remote_publication =
                        std::dynamic_pointer_cast<RemoteTrackPublication>(publication)) {
                    const auto current =
                        current_remote_binding_serials_.find(remote_publication.get());
                    if (current != current_remote_binding_serials_.end()) {
                        if (const auto media_binding = FindMediaBindingLocked(current->second)) {
                            media_binding->active.store(false, std::memory_order_release);
                        }
                    }
                    current_remote_binding_serials_.erase(remote_publication.get());
                    remote_publication->ClearMediaBinding();
                }
            }
            auto departure = MakeParticipantEventLocked(
                ParticipantEventKind::Departure, remote, false);
            disconnected.push_back(remote);
            if (RetireIncomingReadersForParticipantLocked(
                    remote, kDataStreamSenderDisconnected) != 0) {
                ScheduleIncomingStreamCleanupLocked(event_generation);
            }
            RetireParticipantLocked(remote);
            reliable_rx_states_.erase(remote->sid());
            remote_participant_joined_at_ms_.erase(it->first);
            remote_participants_.erase(it);
            if (emit_events) {
                EnqueueParticipantEventLocked(std::move(departure));
            }
        };

        for (const auto& p_info : participants) {
            std::map<std::string, std::string> new_attrs(p_info.attributes().begin(), p_info.attributes().end());
            ParticipantPermission new_perm;
            if (p_info.has_permission()) {
                const auto& pb_perm = p_info.permission();
                new_perm.can_subscribe = pb_perm.can_subscribe();
                new_perm.can_publish = pb_perm.can_publish();
                new_perm.can_publish_data = pb_perm.can_publish_data();
                new_perm.can_update_metadata = pb_perm.can_update_metadata();
                new_perm.hidden = pb_perm.hidden();
                new_perm.can_publish_sources.reserve(
                    static_cast<size_t>(pb_perm.can_publish_sources_size()));
                for (int s = 0; s < pb_perm.can_publish_sources_size(); ++s) {
                    const auto src = TrackSourceFromProto(pb_perm.can_publish_sources(s));
                    if (src != TrackSource::Unknown &&
                        std::find(new_perm.can_publish_sources.begin(),
                                  new_perm.can_publish_sources.end(), src) ==
                            new_perm.can_publish_sources.end()) {
                        new_perm.can_publish_sources.push_back(src);
                    }
                }
                std::sort(new_perm.can_publish_sources.begin(), new_perm.can_publish_sources.end());
            }

            if (local_participant_ && p_info.sid() == local_participant_->sid()) {
                local_participant_->set_kind(ParticipantKindFromProto(p_info.kind()));
                const std::string old_name = local_participant_->name();
                if (!p_info.name().empty() && old_name != p_info.name()) {
                    local_participant_->set_name(p_info.name());
                    changed_name_events.push_back({local_participant_, old_name, p_info.name()});
                }
                std::string old_meta = local_participant_->metadata();
                if (old_meta != p_info.metadata()) {
                    local_participant_->set_metadata(p_info.metadata());
                    changed_metadata_events.push_back({local_participant_, old_meta, p_info.metadata()});
                }

                auto old_attrs = local_participant_->attributes();
                if (old_attrs != new_attrs) {
                    local_participant_->set_attributes(new_attrs);
                    changed_attributes_events.push_back({local_participant_, new_attrs});
                }
                auto old_perm = local_participant_->permission();
                if (old_perm != new_perm) {
                    local_participant_->set_permission(new_perm);
                    changed_permissions_events.push_back({local_participant_, old_perm, new_perm});
                }
                for (int t = 0; t < p_info.tracks_size(); ++t) {
                    const auto& t_info = p_info.tracks(t);
                    if (auto local_pub = local_participant_->get_publication(t_info.sid())) {
                        const auto encryption = t_info.encryption() == proto::Encryption::GCM
                            ? TrackEncryption::Gcm : t_info.encryption() == proto::Encryption::NONE
                            ? TrackEncryption::None : t_info.encryption() == proto::Encryption::CUSTOM
                            ? TrackEncryption::Custom : TrackEncryption::Unknown;
                        local_pub->set_encryption(encryption);
                    }
                }
                bool local_encrypted = false;
                if (RefreshParticipantEncryptionStatusLocked(local_participant_, &local_encrypted)) {
                    changed_encryption_events.push_back({local_participant_, local_encrypted});
                }
                if (emit_events) {
                    EnqueueParticipantEventLocked(MakeParticipantEventLocked(
                        ParticipantEventKind::Upsert, local_participant_, true));
                }
                continue;
            }

            auto it = remote_participants_.find(p_info.sid());
            if (p_info.state() == proto::ParticipantInfo::DISCONNECTED) {
                if (it != remote_participants_.end()) {
                    if (it->second) {
                        it->second->set_disconnect_reason(
                            ToRoomDisconnectReason(p_info.disconnect_reason()));
                    }
                    retire_remote(it);
                }
            } else {
                const std::int64_t joined_at_ms = p_info.joined_at_ms() > 0
                    ? p_info.joined_at_ms() : p_info.joined_at() * 1000;
                if (!p_info.identity().empty()) {
                    bool stale_instance = false;
                    for (const auto& [sid, existing] : remote_participants_) {
                        if (sid == p_info.sid() || !existing ||
                            existing->identity() != p_info.identity()) continue;
                        const auto joined = remote_participant_joined_at_ms_.find(sid);
                        if (joined != remote_participant_joined_at_ms_.end() &&
                            joined->second > 0 && joined_at_ms > 0 &&
                            joined_at_ms < joined->second) {
                            stale_instance = true;
                            break;
                        }
                    }
                    if (stale_instance) continue;
                    for (auto previous = remote_participants_.begin();
                         previous != remote_participants_.end();) {
                        if (previous->first != p_info.sid() && previous->second &&
                            previous->second->identity() == p_info.identity()) {
                            retire_remote(previous++);
                        } else {
                            ++previous;
                        }
                    }
                }
                if (joined_at_ms > 0) {
                    auto& recorded = remote_participant_joined_at_ms_[p_info.sid()];
                    recorded = std::max(recorded, joined_at_ms);
                }
                std::shared_ptr<RemoteParticipant> remote;
                if (it == remote_participants_.end()) {
                    remote = std::make_shared<RemoteParticipant>(p_info.sid(), p_info.identity());
                    remote->set_name(p_info.name());
                    remote->set_metadata(p_info.metadata());
                    remote->set_kind(ParticipantKindFromProto(p_info.kind()));
                    remote->set_client_protocol(p_info.client_protocol());
                    remote->set_attributes(new_attrs);
                    remote->set_permission(new_perm);
                    remote_participants_[p_info.sid()] = remote;
                    // Initial roster events are suppressed while connecting, but
                    // an OnTrack for this participant can already bind its receiver.
                    EnsureMembershipLocked(remote, false);
                    newly_connected.push_back(remote);
                } else {
                    remote = it->second;
                    remote->set_kind(ParticipantKindFromProto(p_info.kind()));
                    remote->set_client_protocol(p_info.client_protocol());
                    const std::string old_name = remote->name();
                    if (!p_info.name().empty() && old_name != p_info.name()) {
                        remote->set_name(p_info.name());
                        changed_name_events.push_back({remote, old_name, p_info.name()});
                    }
                    std::string old_meta = remote->metadata();
                    if (old_meta != p_info.metadata()) {
                        remote->set_metadata(p_info.metadata());
                        changed_metadata_events.push_back({remote, old_meta, p_info.metadata()});
                    }

                    auto old_attrs = remote->attributes();
                    if (old_attrs != new_attrs) {
                        remote->set_attributes(new_attrs);
                        changed_attributes_events.push_back({remote, new_attrs});
                    }
                    auto old_perm = remote->permission();
                    if (old_perm != new_perm) {
                        remote->set_permission(new_perm);
                        changed_permissions_events.push_back({remote, old_perm, new_perm});
                    }
                }

                // Synchronize remote participant Track list (handles additions, mute state changes, and unpublish detection)
                std::set<std::string> current_track_sids;
                for (int t = 0; t < p_info.tracks_size(); ++t) {
                    const auto& t_info = p_info.tracks(t);
                    // Signaling declaration only; never an authentication verdict.
                    const auto encryption = t_info.encryption() == proto::Encryption::GCM
                        ? TrackEncryption::Gcm : t_info.encryption() == proto::Encryption::NONE
                        ? TrackEncryption::None : t_info.encryption() == proto::Encryption::CUSTOM
                        ? TrackEncryption::Custom : TrackEncryption::Unknown;
                    current_track_sids.insert(t_info.sid());
                    auto pub = remote->get_publication(t_info.sid());
                    if (!pub) {
                        TrackKind kind = (t_info.type() == proto::TrackType::AUDIO) ? TrackKind::Audio : TrackKind::Video;
                        auto remote_track = std::make_shared<Track>(t_info.sid(), t_info.name(), kind,
                            TrackSourceFromProto(t_info.source()));
                        remote_track->set_muted(t_info.muted());
                        if (kind == TrackKind::Audio && audio_output_muted_) {
                            remote_track->set_output_muted(true);
                        }
                        // RemoteParticipant owns the actual controllable
                        // publication. Do not create a parallel controller by
                        // SID: subscription/quality settings must target this
                        // exact object and its eventual sink binding.
                        pub = CreateRemoteTrackPublication(remote_track,
                                                           p_info.sid(),
                                                           p_info.identity(),
                                                           t_info.sid(),
                                                           t_info.name(),
                                                           t_info.type());
                        pub->set_encryption(encryption);
                        pub->set_source_video_info(t_info.width(), t_info.height(),
                            PublishedVideoLayersFromProto(t_info));
                        remote->add_publication(pub);
                        const auto intent_key = MakeSubscriptionIntentKeyLocked(
                            remote->sid(), remote->identity(), t_info.sid());
                        EnsureSubscriptionIntentLocked(intent_key);
                        QueueSubscriptionUpdateLocked(intent_key);
                        newly_published_tracks.push_back({remote, pub});
                        Log("TRACK", "NEW_TRACK", "Remote track published: kind=" +
                            std::string(kind == TrackKind::Video ? "video" : "audio") +
                            ", muted=" + (t_info.muted() ? "true" : "false"));
                    } else {
                        // Metadata can arrive after an early RTC binding. Its
                        pub->set_encryption(encryption);
                        pub->set_source_video_info(t_info.width(), t_info.height(),
                            PublishedVideoLayersFromProto(t_info));
                        // source is projected to the same track read by render.
                        if (pub->track()) pub->track()->set_source(TrackSourceFromProto(t_info.source()));
                        // Detect mute / video toggle state changes
                        if (const auto track = pub->track(); track && track->muted() != t_info.muted()) {
                            track->muted_.store(t_info.muted(), std::memory_order_relaxed);
                            if (auto native = track->rtc_track()) {
                                mute_output_bindings.push_back({track, std::move(native)});
                            }
                            changed_mute_events.push_back({remote, pub, t_info.muted()});
                            if (emit_events) {
                                EnqueueParticipantEventLocked(MakeTrackEventLocked(
                                    ParticipantEventKind::TrackMuted,
                                    remote,
                                    pub,
                                    false));
                            }
                            Log("TRACK", "MUTE_CHANGED", "Remote track state changed to: " +
                                std::string(t_info.muted() ? "muted/off" : "on"));
                        }
                    }
                    if (e2ee_manager_ && e2ee_manager_->enabled()) {
                        encryption_metadata_ready.insert(remote->sid());
                        if (encryption != TrackEncryption::Gcm) {
                            const bool error_changed =
                                pub->subscription_error() != TrackPublication::SubscriptionError::EncryptionRequired;
                            pub->set_subscription_error(TrackPublication::SubscriptionError::EncryptionRequired);
                            if (auto remote_pub = std::dynamic_pointer_cast<RemoteTrackPublication>(pub)) {
                                const auto current = current_remote_binding_serials_.find(remote_pub.get());
                                if (current != current_remote_binding_serials_.end()) {
                                    if (auto binding = FindMediaBindingLocked(current->second)) binding->active.store(false);
                                    encryption_rejected_bindings.emplace_back(remote_pub, current->second);
                                }
                            }
                            if (emit_events && error_changed) {
                                EnqueueParticipantEventLocked(MakeTrackEventLocked(
                                    ParticipantEventKind::TrackSubscriptionError, remote, pub, false));
                                subscription_failed_events.push_back({
                                    pub->sid(),
                                    TrackPublication::SubscriptionError::EncryptionRequired,
                                    remote,
                                    pub});
                            }
                        } else if (pub->subscription_error() == TrackPublication::SubscriptionError::EncryptionRequired) {
                            encryption_resume = true;
                            pub->set_subscription_error(TrackPublication::SubscriptionError::None);
                            if (emit_events) {
                                EnqueueParticipantEventLocked(MakeTrackEventLocked(
                                    ParticipantEventKind::TrackSubscriptionError, remote, pub, false));
                            }
                        }
                    }
                }

                // Detect remote unpublished tracks
                auto existing_tracks = remote->tracks();
                for (const auto& [sid, pub] : existing_tracks) {
                    if (current_track_sids.find(sid) == current_track_sids.end()) {
                        const auto intent_key = MakeSubscriptionIntentKeyLocked(
                            remote->sid(), remote->identity(), sid);
                        subscription_intents_.erase(intent_key);
                        CancelPendingSubscriptionUpdateLocked(intent_key);
                        if (pub && pub->track()) removed_tracks.push_back(pub->track());
                        if (pub && pub->track() &&
                            pub->track()->kind() == TrackKind::Video) {
                            removed_video_telemetry_keys.push_back(
                                RemoteVideoTelemetryKey(remote->sid(), sid));
                        } else if (pub && pub->track() &&
                                   pub->track()->kind() == TrackKind::Audio) {
                            removed_audio_telemetry_keys.push_back(
                                RemoteAudioTelemetryKey(remote->sid(), sid));
                        }
                        if (const auto remote_publication =
                                std::dynamic_pointer_cast<RemoteTrackPublication>(pub)) {
                            const auto current =
                                current_remote_binding_serials_.find(remote_publication.get());
                            if (current != current_remote_binding_serials_.end()) {
                                if (const auto media_binding = FindMediaBindingLocked(current->second)) {
                                    media_binding->active.store(false, std::memory_order_release);
                                }
                            }
                            current_remote_binding_serials_.erase(remote_publication.get());
                            remote_publication->ClearMediaBinding();
                        }
                        auto unavailable = MakeTrackEventLocked(
                            ParticipantEventKind::TrackUnavailable,
                            remote,
                            pub,
                            false);
                        if (unavailable.track_key.publication_incarnation != 0) {
                            removed_track_keys.push_back(unavailable.track_key);
                        }
                        RetireTrackMembershipLocked(pub);
                        remote->remove_publication(sid);
                        if (emit_events) {
                            EnqueueParticipantEventLocked(std::move(unavailable));
                        }
                        unpublished_tracks.push_back({remote, pub});
                        Log("TRACK", "UNPUBLISHED", "Remote track unpublished");
                    }
                }

                // Synchronize 2026 Dedicated DataTracks published by remote participants
                std::set<std::string> current_data_track_sids;
                for (int dt_idx = 0; dt_idx < p_info.data_tracks_size(); ++dt_idx) {
                    const auto& dt_proto = p_info.data_tracks(dt_idx);
                    if (dt_proto.sid().empty() || dt_proto.pub_handle() == 0 ||
                        dt_proto.pub_handle() > 0xFFFFu) {
                        continue;
                    }
                    if (dt_proto.encryption() != proto::Encryption::NONE &&
                        dt_proto.encryption() != proto::Encryption::GCM) {
                        Log("DATA_TRACK", "UNSUPPORTED_E2EE",
                            "Skipping remote data track with unsupported encryption type");
                        continue;
                    }
                    current_data_track_sids.insert(dt_proto.sid());
                    if (remote_data_tracks_.find(dt_proto.sid()) != remote_data_tracks_.end()) {
                        continue;
                    }
                    auto entry = std::make_shared<RemoteDataTrackEntry>();
                    entry->info.pub_handle = static_cast<uint16_t>(dt_proto.pub_handle());
                    entry->info.sid = dt_proto.sid();
                    entry->info.name = dt_proto.name();
                    data_track::ReadMetadata(dt_proto, entry->info);
                    entry->info.uses_e2ee = (dt_proto.encryption() == proto::Encryption::GCM);
                    entry->publisher_sid = remote->sid();
                    entry->publisher_identity = remote->identity();
                    auto dt_obj = BuildRemoteDataTrackObjectLocked(entry, event_generation);
                    entry->track = dt_obj;
                    remote_data_tracks_[entry->info.sid] = entry;
                    remote->add_data_track(dt_obj);

                    if (emit_events) {
                        auto dt_evt = MakeParticipantEventLocked(
                            ParticipantEventKind::DataTrackPublished, remote, false);
                        dt_evt.data_track = dt_obj;
                        dt_evt.data_track_sid = entry->info.sid;
                        EnqueueParticipantEventLocked(std::move(dt_evt));
                    }
                    newly_published_data_tracks.emplace_back(remote, std::move(dt_obj));
                }

                for (const auto& [existing_dt_sid, existing_dt] : remote->data_tracks()) {
                    (void)existing_dt;
                    if (current_data_track_sids.find(existing_dt_sid) == current_data_track_sids.end()) {
                        retire_remote_data_track_locked(remote, existing_dt_sid);
                    }
                }

                bool remote_encrypted = false;
                if (RefreshParticipantEncryptionStatusLocked(remote, &remote_encrypted)) {
                    changed_encryption_events.push_back({remote, remote_encrypted});
                }

                if (emit_events) {
                    EnqueueParticipantEventLocked(MakeParticipantEventLocked(
                        ParticipantEventKind::Upsert, remote, false));
                }
            }
        }
        for (const auto& departed : disconnected) {
            if (!departed || departed->identity().empty()) continue;
            if (local_participant_ && local_participant_->identity() == departed->identity()) {
                continue;
            }
            if (!RemoteParticipantByIdentityLocked(departed->identity())) {
                departed_identities.push_back(departed->identity());
            }
        }
    }

    if (const auto telemetry_owner = session_telemetry_.lock()) {
        for (const auto& key : removed_video_telemetry_keys) {
            telemetry_owner->SetRemoteVideoExpected(
                key,
                false,
                telemetry::MediaExpectationReason::PublicationEnded);
        }
        for (const auto& key : removed_audio_telemetry_keys) {
            telemetry_owner->SetRemoteAudioExpected(
                key,
                false,
                telemetry::MediaExpectationReason::PublicationEnded);
        }
        for (const auto& change : changed_mute_events) {
            if (!change.publication || !change.publication->track()) {
                continue;
            }
            const auto snapshot = change.publication->SnapshotState();
            const auto track = change.publication->track();
            SetRemoteMediaExpected(
                telemetry_owner,
                track->kind(),
                change.participant->sid(), change.publication->sid(),
                IsRemoteMediaExpected(
                    snapshot, IsRemotePublicationSubscribed(change.publication)),
                change.muted
                    ? telemetry::MediaExpectationReason::Muted
                    : telemetry::MediaExpectationReason::Unmuted);
        }
    }
    DetachRemoteTrackSinks(TakeRemoteTrackSinksForTrackKeys(removed_track_keys));
    if (e2ee_snapshot) {
        for (const auto& [remote_p, pub] : unpublished_tracks) {
            if (remote_p && pub) {
                e2ee_snapshot->RetireTrackControl(remote_p->identity(), pub->sid(), event_generation);
            }
        }
        for (const auto& [identity, track_sid] : retired_remote_track_controls) {
            e2ee_snapshot->RetireTrackControl(identity, track_sid, event_generation);
        }
        for (const auto& identity : departed_identities) {
            e2ee_snapshot->RetireParticipantControls(identity, event_generation);
        }
    }
    RemoveRemoteMediaTrackReferences(removed_tracks);
    for (const auto& binding : mute_output_bindings) {
        ApplyRemoteOutput(binding, false);
    }

    for (const auto& [publication, serial] : encryption_rejected_bindings)
        DetachRemotePublicationMedia(publication.get(), true, serial);
    for (const auto& sid : encryption_metadata_ready) FlushPendingTracks(sid, event_generation);
    if (encryption_resume) {
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> publisher, subscriber;
        {
            std::lock_guard lock(room_mutex_);
            if (IsNativeGenerationCurrentLocked(event_generation)) {
                publisher = publisher_pc_; subscriber = subscriber_pc_;
            }
        }
        if (subscriber) ReconcileRemoteReceivers(subscriber, event_generation);
        if (publisher && publisher != subscriber) ReconcileRemoteReceivers(publisher, event_generation);
    }

    for (const auto& p : newly_connected) {
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnParticipantConnected(p);
            }, true);
        }
        FlushPendingTracks(p->sid(), event_generation);
    }

    for (const auto& entry : newly_published_tracks) {
        const auto& p = entry.first;
        const auto& pub = entry.second;
        FlushPendingTracks(p->sid(), event_generation);
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnTrackPublished(p, pub);
            }, true);
            if (pub && pub->track() && pub->track()->rtc_track()) {
                DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                    target.OnTrackSubscribed(pub->track(), pub, p);
                }, true);
            }
        }
    }

    // In single-PC mode the SFU's MediaSectionsRequirement is authoritative.
    // Offering here races that request before its recvonly sections exist.

    for (const auto& evt : changed_mute_events) {
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnTrackMuted(evt.participant, evt.publication, evt.muted);
            }, true);
        }
    }

    for (const auto& entry : unpublished_tracks) {
        const auto& p = entry.first;
        const auto& pub = entry.second;
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnTrackUnpublished(p, pub);
            }, true);
            if (pub && pub->track()) {
                DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                    target.OnTrackUnsubscribed(pub->track(), pub, p);
                }, true);
            }
        }
    }

    for (const auto& evt : changed_attributes_events) {
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnParticipantAttributesChanged(evt.attrs, evt.participant);
            }, true);
        }
    }

    for (const auto& evt : changed_permissions_events) {
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnParticipantPermissionsChanged(evt.old_perm, evt.new_perm, evt.participant);
            }, true);
        }
    }

    for (const auto& evt : changed_metadata_events) {
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnParticipantMetadataChanged(evt.participant, evt.old_metadata, evt.new_metadata);
            }, true);
        }
    }

    for (const auto& evt : changed_name_events) {
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnParticipantNameChanged(evt.participant, evt.old_name, evt.new_name);
            }, true);
        }
    }

    for (const auto& evt : subscription_failed_events) {
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnTrackSubscriptionFailed(
                    evt.track_sid, evt.error, evt.participant, evt.publication);
            }, true);
        }
    }

    for (const auto& entry : newly_published_data_tracks) {
        const auto& p = entry.first;
        const auto& dt = entry.second;
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnDataTrackPublished(p, dt);
            }, true);
        }
    }

    // Deliver normal EOS to streams whose remote data tracks were unpublished or departed.
    for (const auto& live : retired_data_track_cleanup.remote_tracks) {
        if (live) live->MarkUnpublishedInternal();
    }
    for (const auto& pending_sub : retired_data_track_cleanup.subscribe_states) {
        CompleteAwaitable(pending_sub,
            DataTrackResult<std::shared_ptr<DataTrackStream>, SubscribeDataTrackError>::Failure({
                SubscribeDataTrackErrorCode::Unpublished,
                "Remote data track was unpublished before subscription completed",
            }));
    }
    for (const auto& stream : retired_data_track_cleanup.streams) {
        if (stream) stream->PushEos(std::nullopt);
    }
    for (const auto& entry : unpublished_data_tracks) {
        const auto& p = entry.first;
        const auto& dt_sid = entry.second;
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnDataTrackUnpublished(p, dt_sid);
            }, true);
        }
    }

    for (const auto& evt : changed_encryption_events) {
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnParticipantEncryptionStatusChanged(evt.participant, evt.is_encrypted);
            });
        }
    }

    for (const auto& p : disconnected) {
        CancelPendingRpcsForParticipant(p->identity());
        if (frame_trace_active_->load(std::memory_order_acquire)) {
            OnFrameTraceParticipantDisconnected(p->sid());
        }
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnParticipantDisconnected(p);
            }, true);
        }
    }
}

void Room::UpdateParticipants(
    const proto::ParticipantUpdate& update,
    uint64_t event_generation) {
    UpdateParticipants(update.participants(), event_generation);
}

void Room::UpdateTrackMute(
    const proto::MuteTrackRequest& mute,
    uint64_t event_generation) {
    std::shared_ptr<Participant> target_participant;
    std::shared_ptr<TrackPublication> target_pub;
    std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
    std::optional<OutputBinding> mute_output_binding;

    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(event_generation)) return;
        event_generation = session_generation_.load(std::memory_order_acquire);
        listeners_snapshot = listeners_;

        if (local_participant_) {
            target_pub = local_participant_->get_publication(mute.sid());
            if (target_pub) {
                target_participant = local_participant_;
            }
        }

        if (!target_participant) {
            for (const auto& kv : remote_participants_) {
                target_pub = kv.second->get_publication(mute.sid());
                if (target_pub) {
                    target_participant = kv.second;
                    break;
                }
            }
        }
        if (target_participant && target_pub) {
            if (const auto track = target_pub->track()) {
                track->muted_.store(mute.muted(), std::memory_order_relaxed);
                if (auto native = track->rtc_track()) {
                    mute_output_binding = OutputBinding{track, std::move(native)};
                }
            }
            EnqueueParticipantEventLocked(MakeTrackEventLocked(
                ParticipantEventKind::TrackMuted,
                target_participant,
                target_pub,
                target_participant.get() == local_participant_.get()));
            EnqueueParticipantEventLocked(MakeParticipantEventLocked(
                ParticipantEventKind::Upsert,
                target_participant,
                target_participant.get() == local_participant_.get()));
        }
    }

    if (mute_output_binding) {
        ApplyRemoteOutput(*mute_output_binding, false);
    }

    if (target_participant && target_pub) {
        if (target_participant != local_participant_ && target_pub->track()) {
            const auto snapshot = target_pub->SnapshotState();
            if (const auto telemetry_owner = session_telemetry_.lock()) {
                SetRemoteMediaExpected(
                    telemetry_owner,
                    snapshot.kind,
                    target_participant->sid(), target_pub->sid(),
                    IsRemoteMediaExpected(
                        snapshot, IsRemotePublicationSubscribed(target_pub)),
                    mute.muted()
                        ? telemetry::MediaExpectationReason::Muted
                        : telemetry::MediaExpectationReason::Unmuted);
            }
        }
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnTrackMuted(target_participant, target_pub, mute.muted());
            }, true);
        }
    }
}

void Room::InjectParticipantUpdate(const proto::ParticipantUpdate& update) {
    UpdateParticipants(update.participants());
}

void Room::InjectSignalMessage(const proto::SignalResponse& message) {
    HandleSignalMessage(std::make_shared<proto::SignalResponse>(message));
}

std::shared_ptr<void> Room::AcquireMediaPublishPolicy() {
    std::lock_guard lock(room_mutex_);
    auto manager_lease = e2ee_manager_ ? e2ee_manager_->AcquireMediaPublishPolicy() : nullptr;
    auto self = shared_from_this();
    media_publish_admissions_.fetch_add(1);
    return std::shared_ptr<void>(nullptr, [self, manager_lease](void*) {
        self->media_publish_admissions_.fetch_sub(1);
    });
}

std::optional<MediaEncryptionStatus> Room::ReadMediaEncryptionStatus(uint64_t expected_generation) const {
    std::lock_guard lock(room_mutex_);
    if (!IsNativeGenerationCurrentLocked(expected_generation) ||
        connection_state_ != ConnectionState::Connected || !e2ee_manager_) return std::nullopt;
    return e2ee_manager_->ReadMediaStatus(expected_generation);
}

void Room::PostMediaEncryptionState(std::weak_ptr<E2eeManager> manager,
    std::shared_ptr<const E2eeManager::MediaObservation> binding, EncryptionState state) {
    if (!binding) return;
    callback_gate_->Post([weak = weak_from_this(), manager, binding = std::move(binding), state] {
        auto self = weak.lock();
        if (!self) return;
        ListenerDeliveryContext context{};
        context.generation = binding->generation;
        context.require_installed_owner = true;
        context.media_encryption_binding = binding;
        context.e2ee_owner = manager.lock();
        if (!context.e2ee_owner) return;
        MediaEncryptionEvent event;
        event.participant_identity = binding->identity;
        event.generation = binding->generation;
        event.receiving = binding->receiving;
        event.video = binding->video;
        event.state = state;
        if (binding->receiving) event.track_sid = binding->track;
        else event.native_track_id = binding->track;
        std::vector<std::shared_ptr<RoomListener>> listeners;
        {
            std::lock_guard lock(self->room_mutex_);
            if (self->e2ee_manager_ != context.e2ee_owner ||
                !self->IsNativeGenerationCurrentLocked(binding->generation)) return;
            listeners = self->listeners_;
        }
        for (const auto& listener : listeners) {
            self->DeliverListener(context, listener, [&](RoomListener& target) {
                target.OnMediaEncryptionStateChanged(event);
                target.OnE2eeStateChanged(event.participant_identity, event.track_sid, event.state);
            });
        }
    });
}

uint64_t Room::session_generation() const {
    std::lock_guard lock(room_mutex_);
    if (retired() || installed_session_generation_ == 0 ||
        installed_session_generation_ != session_generation_.load(std::memory_order_acquire)) {
        return 0;
    }
    return installed_session_generation_;
}

bool Room::RecoverE2eeSharedKey(const std::shared_ptr<MeetingSecretHandle>& secret,
                              uint64_t expected_generation) {
    std::lock_guard lock(room_mutex_);
    if (!secret) return false;
    if (!IsNativeGenerationCurrentLocked(expected_generation) ||
        connection_state_ != ConnectionState::Connected || !e2ee_manager_) {
        secret->Revoke();
        return false;
    }
    return e2ee_manager_->InstallRecoveryKey(secret);
}

void Room::EnableE2ee(const E2eeOptions& options) {
#if defined(COHAVORA_E2EE_MEDIA_GUARD)
    constexpr bool backendAvailable = true;
#else
    constexpr bool backendAvailable = false;
#endif
    // The packaged SDK alone lacks the pre-OnTrack media guard and the
    // conditional key-epoch repair. Reject before allocating a manager or
    // connecting, rather than exposing a partially protected Required room.
    if (!backendAvailable && options.encryption_type != EncryptionType::NONE) {
        throw OperationError(OperationKind::Connect, OperationErrorCode::EncryptionFailed,
            "e2ee_backend_unavailable", "this build does not include the required E2EE backend");
    }
    std::lock_guard lock(room_mutex_);
    if (publisher_pc_ || subscriber_pc_ || native_e2ee_policy_.use_count() != 0 ||
        media_publish_admissions_.load() != 0 || !published_sender_track_ids_.empty() ||
        !published_video_sender_activity_.empty() ||
        !media_publication_policies_.empty() ||
        (e2ee_manager_ && e2ee_manager_->HasActiveMediaBindings())) {
        throw std::logic_error("retire media publications before replacing encryption policy");
    }
    if (options.encryption_type != EncryptionType::NONE) {
        CancelPendingDtmfLocked();
    }
    e2ee_manager_ = std::make_shared<E2eeManager>(options);
    std::weak_ptr<E2eeManager> manager = e2ee_manager_;
    e2ee_manager_->SetMediaStateChangedHandler([weak = weak_from_this(), manager](
        std::shared_ptr<const E2eeManager::MediaObservation> binding, EncryptionState state) {
        if (auto self = weak.lock()) self->PostMediaEncryptionState(manager, std::move(binding), state);
    });
}

void Room::InjectActiveSpeakerUpdate(const proto::SpeakersChanged& update) {
    HandleActiveSpeakerUpdate(update);
}

void Room::HandleActiveSpeakerUpdate(
    const proto::SpeakersChanged& update,
    uint64_t event_generation) {
    std::vector<std::shared_ptr<Participant>> active_speakers;
    std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
    ParticipantEvent value_event;
    value_event.kind = ParticipantEventKind::ActiveSpeakers;

    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(event_generation)) return;
        event_generation = session_generation_.load(std::memory_order_acquire);
        listeners_snapshot = listeners_;

        for (int i = 0; i < update.speakers_size(); ++i) {
            const auto& speaker = update.speakers(i);
            std::shared_ptr<Participant> target_p;

            if (local_participant_ && local_participant_->sid() == speaker.sid()) {
                target_p = local_participant_;
            } else {
                auto it = remote_participants_.find(speaker.sid());
                if (it != remote_participants_.end()) {
                    target_p = it->second;
                }
            }

            if (target_p) {
                target_p->set_speaking(speaker.active());
                target_p->set_audio_level(speaker.level());

                if (speaker.active()) {
                    active_speakers.push_back(target_p);
                    const bool is_local = target_p.get() == local_participant_.get();
                    if (auto membership = EnsureMembershipLocked(target_p, is_local)) {
                        ActiveSpeakerInfo info;
                        info.key = membership->key;
                        info.ticket = membership;
                        info.sid = membership->key.sid;
                        info.identity = membership->key.identity;
                        info.is_local = is_local;
                        info.speaking = true;
                        info.audio_level = speaker.level();
                        value_event.speakers.push_back(std::move(info));
                    }
                }
            }
        }
        std::sort(value_event.speakers.begin(), value_event.speakers.end(),
                  [](const ActiveSpeakerInfo& a, const ActiveSpeakerInfo& b) {
                      return a.audio_level > b.audio_level;
                  });
        EnqueueParticipantEventLocked(std::move(value_event));
    }

    std::sort(active_speakers.begin(), active_speakers.end(), [](const std::shared_ptr<Participant>& a, const std::shared_ptr<Participant>& b) {
        return a->audio_level() > b->audio_level();
    });

    for (const auto& listener : listeners_snapshot) {
        DeliverListener({event_generation}, listener, [&](RoomListener& target) {
            target.OnActiveSpeakersChanged(active_speakers);
        }, true);
    }
}

void Room::SendTrickleCandidate(const std::string& sdp, const std::string& sdp_mid, int sdp_mline_index, int pc_type, uint64_t generation) {
    proto::SignalRequest req;
    auto* trickle = req.mutable_trickle();
    
    nlohmann::json candidate_json;
    candidate_json["candidate"] = sdp;
    candidate_json["sdpMid"] = sdp_mid;
    candidate_json["sdp_mid"] = sdp_mid;
    candidate_json["sdpMLineIndex"] = sdp_mline_index;
    candidate_json["sdp_m_line_index"] = sdp_mline_index;
    
    trickle->set_candidateinit(candidate_json.dump());
    trickle->set_target(pc_type == 0 ? proto::SignalTarget::PUBLISHER : proto::SignalTarget::SUBSCRIBER);

    std::shared_ptr<SignalClient> signal;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsNativeGenerationCurrentLocked(generation)) return;
        signal = signal_client_;
    }
    if (signal) signal->Send(req);
}

void Room::ResetIceCandidateStateLocked(bool bump_pub, bool bump_sub) {
    if (bump_pub) {
        ++pub_ice_epoch_;
        pending_pub_ice_candidates_.clear();
        pending_pub_ice_bytes_ = 0;
    }
    if (bump_sub) {
        ++sub_ice_epoch_;
        pending_sub_ice_candidates_.clear();
        pending_sub_ice_bytes_ = 0;
        last_sub_remote_ice_ufrag_.clear();
    }
}

void Room::PurgeExpiredPendingIceLocked(
    std::deque<PendingIceCandidate>& queue,
    std::size_t& total_bytes,
    uint64_t current_epoch,
    std::chrono::steady_clock::time_point now) {
    for (auto it = queue.begin(); it != queue.end();) {
        const bool stale_epoch = (it->epoch != current_epoch);
        const bool expired = (now >= it->enqueued_at &&
                              (now - it->enqueued_at) > kPendingIceCandidateTtl);
        if (stale_epoch || expired) {
            total_bytes = total_bytes >= it->byte_size ? (total_bytes - it->byte_size) : 0;
            it = queue.erase(it);
        } else {
            ++it;
        }
    }
}

bool Room::EnqueuePendingIceCandidateLocked(
    bool is_publisher,
    uint64_t expected_epoch,
    std::string sdp_mid,
    int sdp_mline_index,
    std::string sdp,
    std::chrono::steady_clock::time_point now) {
    const uint64_t current_epoch = is_publisher ? pub_ice_epoch_ : sub_ice_epoch_;
    if (expected_epoch == 0 || expected_epoch != current_epoch) {
        return false;
    }
    const std::size_t candidate_bytes = sdp_mid.size() + sdp.size();
    if (candidate_bytes > kMaxPendingIceCandidateBytes) {
        return false;
    }
    auto& queue = is_publisher ? pending_pub_ice_candidates_ : pending_sub_ice_candidates_;
    auto& total_bytes = is_publisher ? pending_pub_ice_bytes_ : pending_sub_ice_bytes_;
    PurgeExpiredPendingIceLocked(queue, total_bytes, current_epoch, now);
    while (!queue.empty() &&
           (queue.size() >= kMaxPendingIceCandidates ||
            total_bytes + candidate_bytes > kMaxPendingIceBufferBytes)) {
        total_bytes = total_bytes >= queue.front().byte_size
            ? (total_bytes - queue.front().byte_size)
            : 0;
        queue.pop_front();
    }
    PendingIceCandidate entry;
    entry.sdp_mid = std::move(sdp_mid);
    entry.sdp_mline_index = sdp_mline_index;
    entry.sdp = std::move(sdp);
    entry.epoch = current_epoch;
    entry.byte_size = candidate_bytes;
    entry.enqueued_at = now;
    total_bytes += candidate_bytes;
    queue.push_back(std::move(entry));
    return true;
}

void Room::ReplayPendingIceCandidates(
    const webrtc::scoped_refptr<webrtc::PeerConnectionInterface>& pc,
    bool is_publisher,
    uint64_t expected_epoch,
    uint64_t generation,
    const char* log_tag) {
    if (!pc) return;
    std::deque<PendingIceCandidate> pending_cands;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(generation)) {
            return;
        }
        const uint64_t current_epoch = is_publisher ? pub_ice_epoch_ : sub_ice_epoch_;
        if (expected_epoch == 0 || expected_epoch != current_epoch) {
            return;
        }
        auto& queue = is_publisher ? pending_pub_ice_candidates_ : pending_sub_ice_candidates_;
        auto& total_bytes = is_publisher ? pending_pub_ice_bytes_ : pending_sub_ice_bytes_;
        PurgeExpiredPendingIceLocked(
            queue, total_bytes, current_epoch, std::chrono::steady_clock::now());
        pending_cands = std::move(queue);
        queue.clear();
        total_bytes = 0;
    }
    if (pending_cands.empty()) return;

    Log("SIGNAL", "ICE_FLUSH",
        "Replaying " + std::to_string(pending_cands.size()) + " buffered early " +
        (is_publisher ? "Publisher" : "Subscriber") + " candidates...");
    std::vector<bool> results;
    results.reserve(pending_cands.size());
    WebRTCManager::Instance().signaling_thread()->BlockingCall([pc, &pending_cands, &results]() {
        for (const auto& pcand : pending_cands) {
            webrtc::SdpParseError p_err;
            std::unique_ptr<webrtc::IceCandidateInterface> cand(
                webrtc::CreateIceCandidate(
                    pcand.sdp_mid, pcand.sdp_mline_index, pcand.sdp, &p_err));
            bool ok = false;
            if (cand && pc) {
                ok = pc->AddIceCandidate(cand.get());
            }
            results.push_back(ok);
        }
    });
    const char* tag = (log_tag && log_tag[0] != '\0')
        ? log_tag
        : (is_publisher ? "ICE_PUB_REPLAY" : "ICE_SUB_REPLAY");
    for (bool ok : results) {
        Log("SIGNAL", tag,
            std::string("Early candidate replay result=") + (ok ? "success" : "failure"));
    }
}

void Room::HandleOfferSignal(
    const proto::SessionDescription& offer,
    uint64_t event_generation) {
    // Earliest entry log - confirm this function was invoked
    Log("SIGNAL", "OFFER_CALLED",
        secure_log::SdpSummary("remote_offer_received", offer.sdp()));
    LogSdpNegotiationDetails(
        *this, "SDP_OFFER_DETAIL", "subscriber_offer_received", offer.sdp());
    std::shared_ptr<diagnostic::SdpNegotiationTrace> trace;
    std::shared_ptr<SignalClient> client;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc;
    uint64_t expected_sub_epoch = 0;
    const std::string offer_ufrag = ExtractSdpIceUfrag(offer.sdp());
    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(event_generation)) return;
        client = signal_client_;
        pc = (offer.type() == "offer" && subscriber_pc_) ? subscriber_pc_ : publisher_pc_;
        trace = SdpTraceLocked(pc == subscriber_pc_ ? diagnostic::SdpRole::Subscriber
            : diagnostic::SdpRole::Publisher, event_generation, true);
        trace->Record(diagnostic::SdpAction::ReceiveOffer, diagnostic::SdpPhase::Completed);
        
        if (client && client->is_single_pc_mode_active()) {
            trace->Finish(diagnostic::Outcome::Failure, diagnostic::SdpReason::UnexpectedMessage);
            Log("WARNING", "UNEXPECTED_OFFER", "Ignoring server Offer in Single PC mode");
            return;
        }
        if (!last_sub_remote_ice_ufrag_.empty() && !offer_ufrag.empty() &&
            offer_ufrag != last_sub_remote_ice_ufrag_) {
            ResetIceCandidateStateLocked(/*bump_pub=*/false, /*bump_sub=*/true);
        }
        if (!offer_ufrag.empty()) {
            last_sub_remote_ice_ufrag_ = offer_ufrag;
        }
        expected_sub_epoch = sub_ice_epoch_;
    }

    if (!pc || !client) {
        trace->Finish(diagnostic::Outcome::Failure, diagnostic::SdpReason::Stopped);
        Log("ERROR", "SDP_ERR", "HandleOfferSignal: PeerConnection or SignalClient is null");
        return;
    }

    Log("SIGNAL", "SDP_OFFER_RECV",
        secure_log::SdpSummary("subscriber_offer_received", offer.sdp()));
    auto self = shared_from_this();
    WebRTCManager::Instance().SetRemoteDescription(pc, offer.type(), offer.sdp(), executor_,
        [self, client, pc, event_generation, expected_sub_epoch, trace](const std::string& set_remote_err) {
            {
                std::lock_guard lock(self->room_mutex_);
                if (!self->IsSignalGenerationCurrentLocked(event_generation)) {
                    trace->Record(diagnostic::SdpAction::Callback, diagnostic::SdpPhase::Rejected,
                        diagnostic::SdpState::Unknown, diagnostic::SdpState::Unknown, diagnostic::SdpReason::GenerationExpired);
                    trace->Finish(diagnostic::Outcome::Cancelled, diagnostic::SdpReason::GenerationExpired);
                    return;
                }
            }
            if (!set_remote_err.empty()) {
                self->Log("ERROR", "SET_REMOTE_ERR",
                          secure_log::OpaqueSummary("set_remote_offer"));
                return;
            }

            self->Log("SIGNAL", "OFFER_APPLIED", "Server Offer applied. Generating SDP Answer...");
            self->ReconcileRemoteReceivers(pc, event_generation);
            WebRTCManager::Instance().CreateAnswer(pc, self->executor_,
                [self, client, pc, event_generation, expected_sub_epoch, trace](
                    const std::string& sdp,
                    const std::string& create_ans_err) {
                    {
                        std::lock_guard lock(self->room_mutex_);
                        if (!self->IsSignalGenerationCurrentLocked(event_generation)) {
                            trace->Record(diagnostic::SdpAction::Callback, diagnostic::SdpPhase::Rejected,
                                diagnostic::SdpState::Unknown, diagnostic::SdpState::Unknown, diagnostic::SdpReason::GenerationExpired);
                            trace->Finish(diagnostic::Outcome::Cancelled, diagnostic::SdpReason::GenerationExpired);
                            return;
                        }
                    }
                    if (!create_ans_err.empty()) {
                        self->Log("ERROR", "CREATE_ANS_ERR",
                                  secure_log::OpaqueSummary("create_answer"));
                        return;
                    }

                    WebRTCManager::Instance().SetLocalDescription(pc, "answer", sdp, self->executor_,
                        [self, client, pc, sdp, event_generation, expected_sub_epoch, trace](
                            const std::string& set_local_err) {
                            {
                                std::lock_guard lock(self->room_mutex_);
                                if (!self->IsSignalGenerationCurrentLocked(event_generation)) {
                                    trace->Record(diagnostic::SdpAction::Callback, diagnostic::SdpPhase::Rejected,
                                        diagnostic::SdpState::Unknown, diagnostic::SdpState::Unknown, diagnostic::SdpReason::GenerationExpired);
                                    trace->Finish(diagnostic::Outcome::Cancelled, diagnostic::SdpReason::GenerationExpired);
                                    return;
                                }
                            }
                            if (!set_local_err.empty()) {
                                self->Log("ERROR", "SET_LOCAL_ANS_ERR",
                                          secure_log::OpaqueSummary("set_local_answer"));
                                return;
                            }

                            proto::SignalRequest req;
                            auto* answer_msg = req.mutable_answer();
                            answer_msg->set_type("answer");
                            answer_msg->set_sdp(sdp);
                            client->Send(req, trace);
                            LogSdpNegotiationDetails(
                                *self, "SDP_ANSWER_DETAIL", "subscriber_answer_prepared", sdp);

                            // Replay buffered early Subscriber ICE candidates
                            self->ReplayPendingIceCandidates(
                                pc, /*is_publisher=*/false, expected_sub_epoch,
                                event_generation, "ICE_SUB_REPLAY");

                            // Scan Receiver Tracks on Subscriber Transceivers so late-joining participant tracks are attached promptly;
                            // do not unconditionally call set_enabled(true) here, as track enablement is governed uniformly by Room/Track mute and speaker mute states.
                            auto transceivers = pc->GetTransceivers();
                            for (const auto& t : transceivers) {
                                if (t && t->receiver() && t->receiver()->track()) {
                                    auto r_track = t->receiver()->track();
                                    self->PostRemoteTrack(t->receiver(), r_track, event_generation);
                                }
                            }
                        }, self->callback_gate_, trace);
                }, self->callback_gate_, trace);
        }, callback_gate_, trace);
}

static std::vector<std::string> ExtractSdpMLines(const std::string& sdp) {
    std::vector<std::string> mlines;
    std::istringstream stream(sdp);
    std::string line;
    while (std::getline(stream, line)) {
        if (line.rfind("m=", 0) == 0) {
            auto space_pos = line.find(' ');
            if (space_pos != std::string::npos) {
                mlines.push_back(line.substr(2, space_pos - 2));
            } else {
                mlines.push_back(line.substr(2));
            }
        }
    }
    return mlines;
}

void Room::HandleAnswerSignal(
    const proto::SessionDescription& answer,
    uint64_t event_generation) {
    Log("SIGNAL", "SDP_ANSWER_RECV",
        secure_log::SdpSummary("remote_answer_received", answer.sdp()));
    LogSdpNegotiationDetails(
        *this, "SDP_ANSWER_DETAIL", "remote_answer_received", answer.sdp());
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pub_pc;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> sub_pc;
    bool pub_negotiating = false;
    bool sub_negotiating = false;
    bool single_pc = false;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(event_generation)) return;
        pub_pc = publisher_pc_;
        sub_pc = subscriber_pc_;
        pub_negotiating = (negotiation_state_ != NegotiationState::Idle);
        sub_negotiating = subscriber_negotiating_;
        single_pc = signal_client_ && signal_client_->is_single_pc_mode_active();
    }

    if (single_pc) {
        Log("SIGNAL", "SDP_ANS_ROUTING", "Single PC mode: routing Answer to publisher_pc_");
        auto self = shared_from_this();
        std::shared_ptr<diagnostic::SdpNegotiationTrace> trace;
        uint64_t expected_pub_epoch = 0;
        {
            std::lock_guard lock(room_mutex_);
            if (!IsSignalGenerationCurrentLocked(event_generation)) return;
            trace = SdpTraceLocked(diagnostic::SdpRole::Publisher, event_generation);
            trace->Record(diagnostic::SdpAction::ReceiveAnswer, diagnostic::SdpPhase::Completed);
            expected_pub_epoch = pub_ice_epoch_;
        }
        TracePublisherSdpFormats(answer.sdp(), true, event_generation, trace);
        WebRTCManager::Instance().SetRemoteDescription(pub_pc, "answer", answer.sdp(), executor_,
            [self, pub_pc, event_generation, expected_pub_epoch, trace](const std::string& err) {
                {
                    std::lock_guard lock(self->room_mutex_);
                    if (!self->IsSignalGenerationCurrentLocked(event_generation)) {
                        trace->Record(diagnostic::SdpAction::Callback, diagnostic::SdpPhase::Rejected,
                            diagnostic::SdpState::Unknown, diagnostic::SdpState::Unknown, diagnostic::SdpReason::GenerationExpired);
                        trace->Finish(diagnostic::Outcome::Cancelled, diagnostic::SdpReason::GenerationExpired);
                        return;
                    }
                    if (err.empty()) trace->Finish(diagnostic::Outcome::Success);
                }
                if (!err.empty()) {
                    self->Log("ERROR", "PUB_REMOTE_ERR",
                              secure_log::OpaqueSummary("set_publisher_remote_answer"));
                    self->CompleteNegotiation(err, event_generation);
                } else {
                    self->TracePublisherSenderFormats(pub_pc, event_generation, trace);
                    self->Log("SIGNAL", "PUB_STABLE", "Publisher PC negotiation completed (Answer applied)");
                    self->ReconcileRemoteReceivers(pub_pc, event_generation);

                    // In single-PC mode, locally initiated recvonly transceivers do not fire OnTrack and must be extracted manually
                    auto transceivers = pub_pc->GetTransceivers();
                    self->Log("SIGNAL", "TRANS_SCAN", "Single PC Answer negotiation completed; scanning " + std::to_string(transceivers.size()) + " transceivers");
                    for (const auto& t : transceivers) {
                        if (t && (t->direction() == webrtc::RtpTransceiverDirection::kRecvOnly ||
                            (t->current_direction().has_value() && *t->current_direction() == webrtc::RtpTransceiverDirection::kRecvOnly))) {
                            if (t->receiver() && t->receiver()->track()) {
                                self->PostRemoteTrack(t->receiver(), t->receiver()->track(), event_generation);
                            }
                        }
                    }

                    self->ReplayPendingIceCandidates(
                        pub_pc, /*is_publisher=*/true, expected_pub_epoch,
                        event_generation, "ICE_PUB_REPLAY");

                    bool need_retry = false;
                    bool defer_for_mutation = false;
                    {
                        std::lock_guard lock(self->room_mutex_);
                        if (!self->IsSignalGenerationCurrentLocked(event_generation)) {
                            trace->Record(diagnostic::SdpAction::Callback, diagnostic::SdpPhase::Rejected,
                                diagnostic::SdpState::Unknown, diagnostic::SdpState::Unknown, diagnostic::SdpReason::GenerationExpired);
                            trace->Finish(diagnostic::Outcome::Cancelled, diagnostic::SdpReason::GenerationExpired);
                            return;
                        }
                        self->subscriber_negotiating_ = false;
                        if (self->negotiation_state_ == NegotiationState::PendingRetry) {
                            if (self->publisher_mutations_in_flight_ == 0) {
                                self->negotiation_state_ = NegotiationState::InProgress;
                                need_retry = true;
                            } else {
                                defer_for_mutation = true;
                            }
                        }
                    }
                    if (need_retry) {
                        self->Log("SIGNAL", "NEG_RETRY", "Pending negotiation detected; starting another attempt");
                        self->ExecuteNegotiatePublisher(event_generation);
                    } else if (!defer_for_mutation) {
                        self->CompleteNegotiation("", event_generation);
                    }
                }
            }, callback_gate_, trace);
        return;
    }

    auto answer_mlines = ExtractSdpMLines(answer.sdp());
    
    // Extract m-lines from the current local descriptions of Publisher and Subscriber for signature matching
    std::vector<std::string> pub_mlines;
    std::vector<std::string> sub_mlines;
    std::string pub_desc_str, sub_desc_str;
    if (pub_pc) {
        WebRTCManager::Instance().signaling_thread()->BlockingCall([&pub_pc, &pub_mlines, &pub_desc_str]() {
            auto desc = pub_pc->pending_local_description();
            if (!desc) desc = pub_pc->local_description();
            if (desc) {
                desc->ToString(&pub_desc_str);
                pub_mlines = ExtractSdpMLines(pub_desc_str);
            }
        });
    }
    if (sub_pc) {
        WebRTCManager::Instance().signaling_thread()->BlockingCall([&sub_pc, &sub_mlines, &sub_desc_str]() {
            auto desc = sub_pc->pending_local_description();
            if (!desc) desc = sub_pc->local_description();
            if (desc) {
                desc->ToString(&sub_desc_str);
                sub_mlines = ExtractSdpMLines(sub_desc_str);
            }
        });
    }

    Log("SIGNAL", "SDP_ANS_ROUTING",
        secure_log::SdpSummary("answer_route_remote", answer.sdp()) + ", " +
        secure_log::SdpSummary("answer_route_publisher", pub_desc_str) + ", " +
        secure_log::SdpSummary("answer_route_subscriber", sub_desc_str) +
        ", publisher_negotiating=" + std::to_string(pub_negotiating) +
        ", subscriber_negotiating=" + std::to_string(sub_negotiating));

    bool has_application = false;
    for (const auto& m : answer_mlines) {
        if (m == "application") {
            has_application = true;
            break;
        }
    }

    bool route_to_sub = false;
    if (has_application) {
        // Answers containing a DataChannel always belong to Publisher
        route_to_sub = false;
    } else if (sub_negotiating) {
        // Answers without a DataChannel while Subscriber negotiation is active belong to Subscriber
        route_to_sub = true;
    } else if (answer_mlines == sub_mlines && !sub_mlines.empty()) {
        route_to_sub = true;
    } else {
        route_to_sub = false;
    }

    if (route_to_sub && sub_pc) {
        // Subscriber Answer: server response to our Subscriber Offer
        Log("SIGNAL", "SUB_ANS_RECV", "Subscriber SDP Answer received (" + std::to_string(answer.sdp().length()) + " bytes, m-lines=" + std::to_string(answer_mlines.size()) + "); applying to Subscriber PC...");
        auto self = shared_from_this();
        std::shared_ptr<diagnostic::SdpNegotiationTrace> trace;
        uint64_t expected_sub_epoch = 0;
        {
            std::lock_guard lock(room_mutex_);
            if (!IsSignalGenerationCurrentLocked(event_generation)) return;
            trace = SdpTraceLocked(diagnostic::SdpRole::Subscriber, event_generation);
            trace->Record(diagnostic::SdpAction::ReceiveAnswer, diagnostic::SdpPhase::Completed);
            expected_sub_epoch = sub_ice_epoch_;
        }
        WebRTCManager::Instance().SetRemoteDescription(sub_pc, answer.type(), answer.sdp(), executor_,
            [self, sub_pc, answer_sdp = answer.sdp(), event_generation, expected_sub_epoch, trace](const std::string& err) {
                {
                    std::lock_guard lock(self->room_mutex_);
                    if (!self->IsSignalGenerationCurrentLocked(event_generation)) {
                        trace->Record(diagnostic::SdpAction::Callback, diagnostic::SdpPhase::Rejected,
                            diagnostic::SdpState::Unknown, diagnostic::SdpState::Unknown, diagnostic::SdpReason::GenerationExpired);
                        trace->Finish(diagnostic::Outcome::Cancelled, diagnostic::SdpReason::GenerationExpired);
                        return;
                    }
                    if (err.empty()) trace->Finish(diagnostic::Outcome::Success);
                    self->subscriber_negotiating_ = false;
                }

                if (!err.empty()) {
                    self->Log("ERROR", "SUB_ANS_ERR",
                              secure_log::OpaqueSummary("set_subscriber_remote_answer"));
                    self->Log("ERROR", "SUB_ANS_LINES",
                              secure_log::SdpSummary("failed_subscriber_answer", answer_sdp));
                } else {
                    self->Log("WEBRTC", "SUB_STABLE", "Subscriber RemoteDescription (Answer) applied; signaling state is STABLE");
                    self->ReconcileRemoteReceivers(sub_pc, event_generation);

                    // Safely replay early candidates outside the lock to prevent deadlocks
                    self->ReplayPendingIceCandidates(
                        sub_pc, /*is_publisher=*/false, expected_sub_epoch,
                        event_generation, "ICE_SUB_REPLAY");
                }
            }, callback_gate_, trace);
        return;
    }

    // Publisher Answer
    Log("SIGNAL", "SDP_ANSWER_RECV", "Remote Publisher SDP Answer received (" + std::to_string(answer.sdp().length()) + " bytes, m-lines=" + std::to_string(answer_mlines.size()) + ")");
    auto self = shared_from_this();
    std::shared_ptr<diagnostic::SdpNegotiationTrace> trace;
    uint64_t expected_pub_epoch = 0;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(event_generation)) return;
        trace = SdpTraceLocked(diagnostic::SdpRole::Publisher, event_generation);
        trace->Record(diagnostic::SdpAction::ReceiveAnswer, diagnostic::SdpPhase::Completed);
        expected_pub_epoch = pub_ice_epoch_;
    }
    TracePublisherSdpFormats(answer.sdp(), true, event_generation, trace);
    WebRTCManager::Instance().SetRemoteDescription(pub_pc, answer.type(), answer.sdp(), executor_,
        [self, pub_pc, event_generation, expected_pub_epoch, trace](const std::string& err) {
            {
                std::lock_guard lock(self->room_mutex_);
                if (!self->IsSignalGenerationCurrentLocked(event_generation)) {
                    trace->Record(diagnostic::SdpAction::Callback, diagnostic::SdpPhase::Rejected,
                        diagnostic::SdpState::Unknown, diagnostic::SdpState::Unknown, diagnostic::SdpReason::GenerationExpired);
                    trace->Finish(diagnostic::Outcome::Cancelled, diagnostic::SdpReason::GenerationExpired);
                    return;
                }
                if (err.empty()) {
                    trace->Finish(diagnostic::Outcome::Success);
                }
            }

            if (!err.empty()) {
                self->Log("ERROR", "ANS_ERR",
                          secure_log::OpaqueSummary("set_publisher_remote_answer"));
                self->CompleteNegotiation(err, event_generation);
                return;
            }

            self->TracePublisherSenderFormats(pub_pc, event_generation, trace);
            self->Log("WEBRTC", "PUB_STABLE", "Publisher RemoteDescription applied; signaling state is STABLE");

            // Safely replay early candidates outside the lock
            self->ReplayPendingIceCandidates(
                pub_pc, /*is_publisher=*/true, expected_pub_epoch,
                event_generation, "ICE_PUB_REPLAY");

            bool need_retry = false;
            bool defer_for_mutation = false;
            {
                std::lock_guard lock(self->room_mutex_);
                if (!self->IsSignalGenerationCurrentLocked(event_generation)) {
                    return;
                }
                if (self->negotiation_state_ == NegotiationState::PendingRetry) {
                    if (self->publisher_mutations_in_flight_ == 0) {
                        self->negotiation_state_ = NegotiationState::InProgress;
                        need_retry = true;
                    } else {
                        defer_for_mutation = true;
                    }
                }
            }

            if (need_retry) {
                self->Log("SIGNAL", "NEG_RETRY", "Publisher Answer applied, scheduling pending negotiation retry");
                self->ExecuteNegotiatePublisher(event_generation);
            } else if (!defer_for_mutation) {
                self->CompleteNegotiation("", event_generation);
            }
        }, callback_gate_, trace);
}

void Room::HandleTrickleSignal(
    const proto::TrickleRequest& trickle,
    uint64_t event_generation) {
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pub_pc;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> sub_pc;
    uint64_t pub_epoch = 0;
    uint64_t sub_epoch = 0;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(event_generation)) return;
        pub_pc = publisher_pc_;
        sub_pc = subscriber_pc_;
        pub_epoch = pub_ice_epoch_;
        sub_epoch = sub_ice_epoch_;
    }

    try {
        auto json_cand = nlohmann::json::parse(trickle.candidateinit());
        std::string sdp = json_cand.value("candidate", "");
        std::string sdp_mid = json_cand.value("sdpMid", "");
        if (sdp_mid.empty()) sdp_mid = json_cand.value("sdp_mid", "");
        int sdp_mline_index = json_cand.value("sdpMLineIndex", 0);

        Log("SIGNAL", "TRICKLE_RECV", "Server ICE candidate received: target=" +
            std::string(trickle.target() == proto::SignalTarget::PUBLISHER ? "PUBLISHER" : "SUBSCRIBER") +
            ", detail=[omitted]");

        auto self = shared_from_this();
        WebRTCManager::Instance().signaling_thread()->BlockingCall([self, pub_pc, sub_pc, pub_epoch, sub_epoch, trickle_target = trickle.target(), sdp_mid, sdp_mline_index, sdp, event_generation]() {
            webrtc::SdpParseError err;
            std::unique_ptr<webrtc::IceCandidateInterface> cand(webrtc::CreateIceCandidate(sdp_mid, sdp_mline_index, sdp, &err));
            if (!cand) {
                self->Log("ERROR", "ICE_PARSE_FAIL",
                          secure_log::OpaqueSummary("parse_ice_candidate"));
                return;
            }

            bool is_single = false;
            {
                std::lock_guard lock(self->room_mutex_);
                if (!self->IsSignalGenerationCurrentLocked(event_generation)) return;
                is_single = self->signal_client_ && self->signal_client_->is_single_pc_mode_active();
            }

            if (is_single) {
                if (pub_pc) {
                    bool ok = pub_pc->AddIceCandidate(cand.get());
                    if (!ok) {
                        bool buffered = false;
                        {
                            std::lock_guard lock(self->room_mutex_);
                            if (!self->IsSignalGenerationCurrentLocked(event_generation) ||
                                self->publisher_pc_ != pub_pc) {
                                return;
                            }
                            buffered = self->EnqueuePendingIceCandidateLocked(
                                /*is_publisher=*/true, pub_epoch, sdp_mid, sdp_mline_index, sdp);
                        }
                        if (buffered) {
                            self->Log("SIGNAL", "ICE_PUB_QUEUE",
                                      "Publisher PC not ready; early ICE candidate buffered: detail=[omitted]");
                        } else {
                            self->Log("WARNING", "ICE_PUB_DROP",
                                      "Early Publisher ICE candidate dropped (epoch mismatch or size limit)");
                        }
                    } else {
                        self->Log("SIGNAL", "ICE_PUB_ADD",
                                  "Added ICE candidate to Publisher PC: success (Single PC)");
                    }
                }
                return;
            }

            if (trickle_target == proto::SignalTarget::SUBSCRIBER) {
                if (sub_pc) {
                    bool ok = sub_pc->AddIceCandidate(cand.get());
                    if (!ok) {
                        bool buffered = false;
                        {
                            std::lock_guard lock(self->room_mutex_);
                            if (!self->IsSignalGenerationCurrentLocked(event_generation) ||
                                self->subscriber_pc_ != sub_pc) {
                                return;
                            }
                            buffered = self->EnqueuePendingIceCandidateLocked(
                                /*is_publisher=*/false, sub_epoch, sdp_mid, sdp_mline_index, sdp);
                        }
                        if (buffered) {
                            self->Log("SIGNAL", "ICE_SUB_QUEUE",
                                      "Subscriber PC not ready; early ICE candidate buffered: detail=[omitted]");
                        } else {
                            self->Log("WARNING", "ICE_SUB_DROP",
                                      "Early Subscriber ICE candidate dropped (epoch mismatch or size limit)");
                        }
                    } else {
                        self->Log("SIGNAL", "ICE_SUB_ADD",
                                  "Added ICE candidate to Subscriber PC: success");
                    }
                }
            } else {
                if (pub_pc) {
                    bool ok = pub_pc->AddIceCandidate(cand.get());
                    if (!ok) {
                        std::lock_guard lock(self->room_mutex_);
                        if (!self->IsSignalGenerationCurrentLocked(event_generation) ||
                            self->publisher_pc_ != pub_pc) {
                            return;
                        }
                        (void)self->EnqueuePendingIceCandidateLocked(
                            /*is_publisher=*/true, pub_epoch, sdp_mid, sdp_mline_index, sdp);
                    }
                }
                // Also try adding to sub_pc in case the server leaves target defaulted to 0 and Subscriber misses candidates
                if (sub_pc) {
                    bool ok = sub_pc->AddIceCandidate(cand.get());
                    if (!ok) {
                        bool buffered = false;
                        {
                            std::lock_guard lock(self->room_mutex_);
                            if (!self->IsSignalGenerationCurrentLocked(event_generation) ||
                                self->subscriber_pc_ != sub_pc) {
                                return;
                            }
                            buffered = self->EnqueuePendingIceCandidateLocked(
                                /*is_publisher=*/false, sub_epoch, sdp_mid, sdp_mline_index, sdp);
                        }
                        if (buffered) {
                            self->Log("SIGNAL", "ICE_SUB_QUEUE",
                                      "Subscriber PC not ready; early ICE candidate buffered: detail=[omitted]");
                        }
                    } else {
                        self->Log("SIGNAL", "ICE_SUB_ADD",
                                  "Attempted to add ICE candidate to Subscriber PC: success");
                    }
                }
            }
        });
    } catch (...) {
        diagnostic::Event issue;
        issue.kind = diagnostic::EventKind::SignalIssue;
        issue.context.room_generation = event_generation;
        issue.context.has_room_generation = true;
        issue.error_layer = diagnostic::ErrorLayer::Parse;
        issue.error_code = diagnostic::ErrorCode::InvalidResponse;
        EmitDiagnostic(issue);
    }
}

// The SFU sends this only for the client-offer/single-PC flow. The counts are
// additional media sections required by the server, not desired totals.
void Room::HandleMediaSectionsRequirement(
    const proto::MediaSectionsRequirement& req,
    uint64_t event_generation) {
    const uint32_t num_audios = req.num_audios();
    const uint32_t num_videos = req.num_videos();
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> publisher;
    bool single_pc = false;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(event_generation)) return;
        single_pc = signal_client_ && signal_client_->is_single_pc_mode_active();
        publisher = publisher_pc_;
    }

    if (!single_pc) {
        Log("SIGNAL", "MEDIA_SEC_SKIP",
            "Ignoring MediaSectionsRequirement in dual-PC mode; the server initiates Subscriber SDP");
        return;
    }
    if (!publisher) {
        Log("SIGNAL", "MEDIA_SEC_SKIP", "MediaSectionsRequirement has no active Publisher PC");
        return;
    }

    std::string add_error;
    WebRTCManager::Instance().signaling_thread()->BlockingCall(
        [publisher, num_audios, num_videos, &add_error]() {
        for (uint32_t i = 0; i < num_audios; ++i) {
            webrtc::RtpTransceiverInit init;
            init.direction = webrtc::RtpTransceiverDirection::kRecvOnly;
            auto result = publisher->AddTransceiver(webrtc::MediaType::AUDIO, init);
            if (!result.ok() && add_error.empty()) add_error = result.error().message();
        }
        for (uint32_t i = 0; i < num_videos; ++i) {
            webrtc::RtpTransceiverInit init;
            init.direction = webrtc::RtpTransceiverDirection::kRecvOnly;
            auto result = publisher->AddTransceiver(webrtc::MediaType::VIDEO, init);
            if (!result.ok() && add_error.empty()) add_error = result.error().message();
        }
    });

    if (!add_error.empty()) {
        Log("ERROR", "MEDIA_SEC_ADD_FAIL",
            secure_log::OpaqueSummary("add_recvonly_media_section"));
        return;
    }

    Log("SIGNAL", "MEDIA_SEC_NEGOTIATE",
        "Server requested downstream negotiation: added_audio=" + std::to_string(num_audios) +
        ", added_video=" + std::to_string(num_videos));
    // Match rtc_session.rs::handle_media_sections_requirement: zero additional
    // sections still requests an offer to bind/rebind tracks on existing MIDs.
    // NegotiatePublisher coalesces repeated requirements received while an
    // offer is in flight, so no server request is dropped.
    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(event_generation)) return;
        NegotiatePublisher(event_generation);
    }
}

proto::SyncState Room::BuildSyncState(SubscriptionSyncSnapshot* snapshot) const {
    proto::SyncState state;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> sync_pc;
    webrtc::scoped_refptr<webrtc::DataChannelInterface> reliable;
    webrtc::scoped_refptr<webrtc::DataChannelInterface> lossy;
    std::vector<webrtc::scoped_refptr<webrtc::DataChannelInterface>> remote_channels;
    std::shared_ptr<LocalParticipant> local;
    bool single_pc = false;
    bool auto_subscribe = true;
    std::map<std::string, std::vector<std::string>> subscription_exceptions;
    std::vector<std::string> disabled_track_sids;
    std::vector<std::pair<std::string, uint32_t>> rx_states;
    {
        std::lock_guard lock(room_mutex_);
        if (snapshot) {
            snapshot->logical_session = subscription_session_generation_;
            snapshot->revisions.clear();
        }
        single_pc = signal_client_ && signal_client_->is_single_pc_mode_active();
        auto_subscribe = session_auto_subscribe_;
        sync_pc = single_pc ? publisher_pc_ : subscriber_pc_;
        reliable = reliable_dc_;
        lossy = lossy_dc_;
        remote_channels = remote_data_channels_;
        local = local_participant_;
        for (const auto& [key, intent] : subscription_intents_) {
            const auto participant = remote_participants_.find(key.participant_sid);
            const bool live_pub = participant != remote_participants_.end() && participant->second &&
                participant->second->identity() == key.participant_identity &&
                participant->second->get_publication(key.track_sid);
            if (!live_pub) continue;
            if (intent.subscribed && !intent.enabled) {
                disabled_track_sids.push_back(key.track_sid);
            }
            if (intent.subscribed == auto_subscribe) continue;
            if (snapshot) snapshot->revisions[key] = intent.revision;
            subscription_exceptions[key.participant_sid].push_back(key.track_sid);
        }
        for (const auto& [publisher_sid, last_seq] : reliable_rx_states_) {
            if (!publisher_sid.empty() && last_seq > 0) {
                rx_states.emplace_back(publisher_sid, last_seq);
            }
        }
    }

    auto* subscription = state.mutable_subscription();
    subscription->set_subscribe(!auto_subscribe);
    for (const auto& [participant_sid, track_sids] : subscription_exceptions) {
        auto* participant_tracks = subscription->add_participant_tracks();
        participant_tracks->set_participant_sid(participant_sid);
        for (const auto& track_sid : track_sids) {
            subscription->add_track_sids(track_sid);
            participant_tracks->add_track_sids(track_sid);
        }
    }
    for (const auto& track_sid : disabled_track_sids) {
        state.add_track_sids_disabled(track_sid);
    }
    for (const auto& [publisher_sid, last_seq] : rx_states) {
        auto* rx_state = state.add_datachannel_receive_states();
        rx_state->set_publisher_sid(publisher_sid);
        rx_state->set_last_seq(last_seq);
    }

    if (local) {
        for (const auto& [sid, publication] : local->tracks()) {
            if (!publication || !publication->track()) continue;
            auto* published = state.add_publish_tracks();
            published->set_cid(publication->track()->name());
            auto* info = published->mutable_track();
            info->set_sid(publication->sid());
            info->set_name(publication->name());
            info->set_muted(publication->track()->muted());
            info->set_type(publication->track()->kind() == TrackKind::Audio
                ? proto::TrackType::AUDIO : proto::TrackType::VIDEO);
            switch (publication->track()->source()) {
                case TrackSource::Microphone:
                    info->set_source(proto::TrackSource::MICROPHONE);
                    break;
                case TrackSource::ScreenShareVideo:
                    info->set_source(proto::TrackSource::SCREEN_SHARE);
                    break;
                case TrackSource::ScreenShareAudio:
                    info->set_source(proto::TrackSource::SCREEN_SHARE_AUDIO);
                    break;
                default:
                    info->set_source(publication->track()->kind() == TrackKind::Audio
                        ? proto::TrackSource::MICROPHONE : proto::TrackSource::CAMERA);
                    break;
            }
        }
    }

    auto add_data_channel = [&state](
        const webrtc::scoped_refptr<webrtc::DataChannelInterface>& channel,
        proto::SignalTarget target) {
        if (!channel || channel->id() < 0) return;
        auto* info = state.add_data_channels();
        info->set_label(channel->label());
        info->set_id(static_cast<uint32_t>(channel->id()));
        info->set_target(target);
    };
    add_data_channel(reliable, proto::SignalTarget::PUBLISHER);
    add_data_channel(lossy, proto::SignalTarget::PUBLISHER);
    {
        webrtc::scoped_refptr<webrtc::DataChannelInterface> dt_dc;
        {
            std::lock_guard lock(room_mutex_);
            dt_dc = data_track_dc_;
            for (const auto& [pub_handle, entry] : local_data_tracks_) {
                (void)pub_handle;
                if (!entry || entry->unpublished) continue;
                const auto live = entry->track.lock();
                if (!live || !live->IsPublished()) continue;
                auto* resp = state.add_publish_data_tracks();
                auto* info = resp->mutable_info();
                const auto snapshot = live->info();
                info->set_pub_handle(entry->pub_handle);
                info->set_sid(snapshot.sid);
                data_track::WriteMetadata(snapshot.schema, snapshot.frame_encoding, *info);
                info->set_name(snapshot.name);
                info->set_encryption(snapshot.uses_e2ee
                    ? proto::Encryption::GCM
                    : proto::Encryption::NONE);
            }
        }
        add_data_channel(dt_dc, proto::SignalTarget::PUBLISHER);
    }
    for (const auto& channel : remote_channels) {
        add_data_channel(channel, proto::SignalTarget::SUBSCRIBER);
    }

    if (!sync_pc || !WebRTCManager::Instance().signaling_thread()) {
        return state;
    }

    WebRTCManager::Instance().signaling_thread()->BlockingCall([sync_pc, single_pc, &state]() {
        const auto* local_desc = sync_pc->current_local_description();
        const auto* remote_desc = sync_pc->current_remote_description();
        if (!local_desc) local_desc = sync_pc->local_description();
        if (!remote_desc) remote_desc = sync_pc->remote_description();

        auto copy_description = [](const webrtc::SessionDescriptionInterface* source,
                                   proto::SessionDescription* destination) {
            if (!source || !destination) return;
            std::string sdp;
            if (!source->ToString(&sdp)) return;
            destination->set_type(source->type());
            destination->set_sdp(std::move(sdp));
        };

        if (single_pc) {
            // Client offered on the publisher transport; SFU answered.
            if (local_desc) copy_description(local_desc, state.mutable_offer());
            if (remote_desc) copy_description(remote_desc, state.mutable_answer());
        } else {
            // SFU offered on the subscriber transport; client answered.
            if (remote_desc) copy_description(remote_desc, state.mutable_offer());
            if (local_desc) copy_description(local_desc, state.mutable_answer());
        }
    });
    return state;
}

asio::awaitable<void> Room::WaitForRemoteMediaRecoveryHandshake(
    uint64_t owner_generation,
    std::chrono::steady_clock::time_point deadline) {
    for (;;) {
        {
            std::lock_guard lock(room_mutex_);
            if (!IsSignalGenerationCurrentLocked(owner_generation) ||
                installed_session_generation_ != owner_generation ||
                !remote_media_recovery_pending_) {
                co_return;
            }
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            std::vector<std::pair<std::shared_ptr<RemoteTrackPublication>, uint64_t>>
                detach;
            {
                std::lock_guard lock(room_mutex_);
                if (IsSignalGenerationCurrentLocked(owner_generation) &&
                    installed_session_generation_ == owner_generation &&
                    remote_media_recovery_pending_) {
                    for (const auto& [participant_sid, participant] :
                         remote_participants_) {
                        if (!participant) continue;
                        for (const auto& [track_sid, base_publication] :
                             participant->tracks()) {
                            const auto publication =
                                std::dynamic_pointer_cast<RemoteTrackPublication>(
                                    base_publication);
                            if (!publication || !publication->track() ||
                                publication->track()->kind() != TrackKind::Video) {
                                continue;
                            }
                            const auto key = MakeSubscriptionIntentKeyLocked(
                                participant_sid, participant->identity(), track_sid);
                            auto& intent = EnsureSubscriptionIntentLocked(key);
                            const bool subscription_changed = intent.subscribed;
                            const bool settings_changed = intent.enabled ||
                                intent.quality != proto::VideoQuality::OFF ||
                                intent.width != 0 || intent.height != 0 ||
                                intent.max_fps != 0 || intent.priority != 0;
                            if (!subscription_changed && !settings_changed) continue;
                            intent.subscribed = false;
                            intent.enabled = false;
                            intent.quality = proto::VideoQuality::OFF;
                            intent.width = intent.height = 0;
                            intent.max_fps = intent.priority = 0;
                            intent.revision = next_subscription_revision_++;
                            intent.subscription_dirty =
                                intent.subscription_dirty ||
                                !intent.sent_subscribed.has_value() ||
                                *intent.sent_subscribed;
                            intent.settings_dirty = true;
                            intent.accepted_at = {};
                            QueueSubscriptionUpdateLocked(key);

                            RemotePublicationControlRequest control;
                            control.kind =
                                RemotePublicationControlRequest::Kind::Subscription;
                            control.subscribed = false;
                            control.enabled = false;
                            control.quality = proto::VideoQuality::OFF;
                            control.width = control.height = control.priority = 0;
                            publication->CommitControl(control);
                            if (publication->track()) {
                                SetRemoteMediaExpected(
                                    session_telemetry_.lock(), publication->track()->kind(),
                                    key.participant_sid, publication->sid(), false,
                                    telemetry::MediaExpectationReason::Unsubscribed);
                            }
                            const auto binding =
                                current_remote_binding_serials_.find(publication.get());
                            if (binding != current_remote_binding_serials_.end()) {
                                if (const auto media =
                                        FindMediaBindingLocked(binding->second)) {
                                    media->active.store(false,
                                        std::memory_order_release);
                                }
                                detach.push_back({publication, binding->second});
                            }
                        }
                    }
                    CompleteRemoteMediaRecoveryLocked();
                }
            }
            for (const auto& [publication, binding] : detach) {
                DetachRemotePublicationMedia(
                    publication.get(), /*notify_listener=*/true, binding);
            }
            Log("WARNING", "MEDIA_RECOVERY_TIMEOUT",
                "Remote media plan recovery timed out; video demand is held empty");
            co_return;
        }
        asio::steady_timer timer(executor_, std::chrono::milliseconds(5));
        std::error_code error;
        co_await timer.async_wait(
            asio::redirect_error(asio::use_awaitable, error));
        if (error && error != asio::error::operation_aborted) co_return;
    }
}

asio::awaitable<void> Room::AttemptReconnect(
    uint64_t owner_generation,
    std::shared_ptr<telemetry::SessionTelemetry> telemetry_owner,
    std::string reconnect_episode_id) {
    auto operation_admission = callback_gate_->Enter();
    TelemetryOperationSpan reconnect_episode(
        telemetry_owner, telemetry::OperationKind::ReconnectEpisode,
        std::move(reconnect_episode_id), true);
    // The episode was accepted by HandleSignalEvent before this coroutine was
    // scheduled. Even a retirement-time rejection must close that old span.
    if (!operation_admission) co_return;
    std::string reconnect_url;
    std::string reconnect_token;
    SignalOptions reconnect_options;
    uint64_t reconnect_generation = owner_generation;
    {
        std::lock_guard lock(room_mutex_);
        if (reconnect_generation == 0) {
            reconnect_generation = session_generation_.load(std::memory_order_acquire);
        }
        if (!IsSignalGenerationCurrentLocked(reconnect_generation) ||
            installed_session_generation_ != reconnect_generation ||
            connection_state_ != ConnectionState::Reconnecting ||
            reconnect_active_ || reconnect_disabled_) {
            co_return;
        }
        reconnect_active_ = true;
        if (signal_client_) {
            reconnect_url = signal_client_->url();
            reconnect_token = signal_client_->token();
            reconnect_options = signal_client_->options();
        }
    }

    const auto episode_started_at = std::chrono::steady_clock::now();
    diagnostic::Event episode_event;
    episode_event.kind = diagnostic::EventKind::ReconnectEpisodeStarted;
    episode_event.context.room_generation = reconnect_generation;
    episode_event.context.has_room_generation = true;
    episode_event.context.operation_id.Assign(reconnect_episode.id().empty()
        ? "reconnect_" + std::to_string(reconnect_generation) + "_" +
            std::to_string(episode_started_at.time_since_epoch().count())
        : reconnect_episode.id());
    EmitDiagnostic(episode_event);
    reconnect_episode.OnTerminal(
        [weak = weak_from_this(), episode_event, episode_started_at](
            telemetry::OperationOutcome outcome) mutable {
            if (const auto room = weak.lock()) {
                episode_event.kind = diagnostic::EventKind::ReconnectEpisodeTerminal;
                episode_event.outcome = DiagnosticOutcome(outcome);
                episode_event.duration_ms =
                    std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - episode_started_at).count();
                if (outcome == telemetry::OperationOutcome::Failure ||
                    outcome == telemetry::OperationOutcome::Timeout) {
                    episode_event.error_layer = diagnostic::ErrorLayer::Native;
                    episode_event.error_code = diagnostic::ErrorCode::ReconnectExhausted;
                }
                room->EmitDiagnostic(episode_event);
            }
        });

    RecordPublishedTracks();

    std::uint32_t attempts = 0;
    bool full_restart = false;
    {
        std::lock_guard lock(room_mutex_);
        full_restart = full_reconnect_requested_ ||
            (join_response_ && join_response_->has_client_configuration() &&
             join_response_->client_configuration().resume_connection() ==
                 proto::ClientConfigSetting::DISABLED);
        full_reconnect_requested_ = false;
    }
    std::string last_error = "reconnect attempts exhausted";
    const auto reconnect_deadline = std::chrono::steady_clock::now() +
        operation_timeouts_.reconnect_total;

    while (attempts < (std::numeric_limits<std::uint32_t>::max)() &&
           std::chrono::steady_clock::now() < reconnect_deadline) {
        attempts++;
        auto delay = kBaseReconnectDelay * (1 << (std::min)(attempts - 1, 4u));
        if (delay > kMaxReconnectDelay) delay = kMaxReconnectDelay;
        // Deterministic operation id based jitter avoids synchronized reconnect storms.
        delay += std::chrono::milliseconds(
            static_cast<int>(operation_sequence_.fetch_add(1, std::memory_order_relaxed) % 75));

        delay = (std::min)(delay,
            std::chrono::duration_cast<std::chrono::milliseconds>(
                reconnect_deadline - std::chrono::steady_clock::now()));
        if (delay <= std::chrono::milliseconds::zero()) break;

        asio::steady_timer timer(executor_, delay);
        std::error_code ec;
        co_await timer.async_wait(asio::redirect_error(asio::use_awaitable, ec));

        {
            std::lock_guard lock(room_mutex_);
            if (!IsSignalGenerationCurrentLocked(reconnect_generation) ||
                (installed_session_generation_ != 0 &&
                 installed_session_generation_ != reconnect_generation)) {
                co_return;
            }
            if (reconnect_disabled_ ||
                (connection_state_ == ConnectionState::Disconnected && !full_restart)) {
                reconnect_active_ = false;
                co_return;
            }
        }

        const auto remaining_total = std::chrono::duration_cast<std::chrono::milliseconds>(
            reconnect_deadline - std::chrono::steady_clock::now());
        if (remaining_total <= std::chrono::milliseconds::zero()) break;
        const auto attempt_budget = std::min(
            operation_timeouts_.reconnect_attempt, remaining_total);
        const auto attempt_deadline = std::chrono::steady_clock::now() + attempt_budget;
        TelemetryOperationSpan reconnect_attempt(
            telemetry_owner, telemetry::OperationKind::ReconnectAttempt);
        const auto attempt_started_at = std::chrono::steady_clock::now();
        auto attempt_mode = std::make_shared<diagnostic::Stage>(
            full_restart ? diagnostic::Stage::FullRestart : diagnostic::Stage::Resume);
        auto attempt_error = std::make_shared<diagnostic::Event>();
        diagnostic::Event attempt_event;
        attempt_event.kind = diagnostic::EventKind::ReconnectAttemptStarted;
        attempt_event.context.room_generation = reconnect_generation;
        attempt_event.context.has_room_generation = true;
        attempt_event.context.operation_id.Assign(reconnect_attempt.id().empty()
            ? "reconnect_attempt_" + std::to_string(reconnect_generation) + "_" +
                std::to_string(attempts) : reconnect_attempt.id());
        attempt_event.context.parent_operation_id = episode_event.context.operation_id;
        attempt_event.attempt = attempts;
        attempt_event.stage = *attempt_mode;
        EmitDiagnostic(attempt_event);
        reconnect_attempt.OnTerminal(
            [weak = weak_from_this(), attempt_event, attempt_mode, attempt_error,
             attempt_started_at](telemetry::OperationOutcome outcome) mutable {
                if (const auto room = weak.lock()) {
                    attempt_event.kind = diagnostic::EventKind::ReconnectAttemptTerminal;
                    attempt_event.stage = *attempt_mode;
                    attempt_event.outcome = DiagnosticOutcome(outcome);
                    if (outcome != telemetry::OperationOutcome::Success) {
                        attempt_event.error_layer = diagnostic::ErrorLayer::Native;
                        attempt_event.error_code = attempt_error->error_code ==
                            diagnostic::ErrorCode::None
                            ? diagnostic::ErrorCode::Cancelled
                            : attempt_error->error_code;
                        attempt_event.retryable = attempt_error->retryable;
                    }
                    attempt_event.duration_ms =
                        std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - attempt_started_at).count();
                    room->EmitDiagnostic(attempt_event);
                }
            });

        if (!full_restart) {
            try {
                std::shared_ptr<SignalClient> signal;
                webrtc::scoped_refptr<webrtc::PeerConnectionInterface> negotiating_publisher;
                {
                    std::lock_guard lock(room_mutex_);
                    if (!IsSignalGenerationCurrentLocked(reconnect_generation) ||
                        installed_session_generation_ != reconnect_generation) {
                        co_return;
                    }
                    signal = signal_client_;
                    // A failed SendAsync resets negotiation_state_ to Idle even
                    // though WebRTC still has the unsent local offer.
                    if (require_media_connection_) {
                        negotiating_publisher = publisher_pc_;
                    }
                }
                if (!signal) {
                    throw OperationError(OperationKind::Reconnect,
                                         OperationErrorCode::SessionClosed,
                                         "signal_resume",
                                         "signal client is missing");
                }

                // If the old stream lost the answer, ICE restart would queue behind
                // the outstanding offer until the reconnect attempt times out.
                if (negotiating_publisher && negotiating_publisher->signaling_state() ==
                        webrtc::PeerConnectionInterface::SignalingState::kHaveLocalOffer) {
                    throw OperationError(OperationKind::Reconnect,
                                         OperationErrorCode::NegotiationFailed,
                                         "signal_resume",
                                         "publisher offer outstanding on disconnected signal stream",
                                         true);
                }
                negotiating_publisher = nullptr;
                auto restart_res = co_await signal->Restart(attempt_budget);
                if (restart_res.error || !restart_res.reconnect_response) {
                    throw OperationError(OperationKind::Reconnect,
                                         OperationErrorCode::SignalConnectFailed,
                                         "signal_resume",
                                         restart_res.error ? restart_res.error.message()
                                                           : "ReconnectResponse is missing",
                                         true);
                }

                co_await WaitForRemoteMediaRecoveryHandshake(
                    reconnect_generation,
                    std::min(attempt_deadline,
                        std::chrono::steady_clock::now() +
                            std::chrono::milliseconds(250)));

                SubscriptionSyncSnapshot subscription_snapshot;
                proto::SignalRequest sync_request;
                *sync_request.mutable_sync_state() =
                    BuildSyncState(&subscription_snapshot);
                std::shared_ptr<ConnectAttemptInstrumentation> instrumentation_hooks;
                {
                    std::lock_guard lock(room_mutex_);
                    if (!IsSignalGenerationCurrentLocked(reconnect_generation) ||
                        installed_session_generation_ != reconnect_generation ||
                        signal_client_ != signal ||
                        subscription_snapshot.logical_session !=
                            subscription_session_generation_) {
                        throw OperationError(OperationKind::Reconnect,
                                             OperationErrorCode::Cancelled,
                                             "sync_state_admission",
                                             "reconnect was replaced before SyncState");
                    }
                    instrumentation_hooks = connect_attempt_instrumentation_;
                }
                if (instrumentation_hooks && instrumentation_hooks->before_subscription_sync_send) {
                    co_await instrumentation_hooks->before_subscription_sync_send(
                        sync_request.sync_state());
                }
                {
                    std::lock_guard lock(room_mutex_);
                    if (!IsSignalGenerationCurrentLocked(reconnect_generation) ||
                        installed_session_generation_ != reconnect_generation ||
                        signal_client_ != signal ||
                        subscription_snapshot.logical_session !=
                            subscription_session_generation_) {
                        throw OperationError(OperationKind::Reconnect,
                                             OperationErrorCode::Cancelled,
                                             "sync_state_send",
                                             "reconnect was replaced before SyncState send");
                    }
                }
                co_await signal->SendAsync(sync_request);
                {
                    std::lock_guard lock(room_mutex_);
                    if (IsSignalGenerationCurrentLocked(reconnect_generation) &&
                        installed_session_generation_ == reconnect_generation) {
                        ResetIceCandidateStateLocked(true, true);
                    }
                }
                signal->SetReconnected();
                signal->SetEventReady();
                const auto media_budget = std::chrono::duration_cast<std::chrono::milliseconds>(
                    attempt_deadline - std::chrono::steady_clock::now());
                if (media_budget <= std::chrono::milliseconds::zero()) {
                    throw OperationError(OperationKind::Reconnect,
                                         OperationErrorCode::PeerConnectionTimeout,
                                         "resume_media",
                                         "reconnect attempt timed out before media recovery",
                                         true);
                }
                co_await RestartIceConnections(restart_res.reconnect_response, media_budget);

                webrtc::scoped_refptr<webrtc::PeerConnectionInterface> reconcile_pc;
                {
                    std::lock_guard lock(room_mutex_);
                    if (IsSignalGenerationCurrentLocked(reconnect_generation) &&
                        installed_session_generation_ == reconnect_generation &&
                        connection_state_ == ConnectionState::Reconnecting &&
                        !reconnect_disabled_) {
                        const bool single_pc =
                            signal_client_ && signal_client_->is_single_pc_mode_active();
                        reconcile_pc = single_pc ? publisher_pc_ : subscriber_pc_;
                    }
                }
                const auto active_remote_tracks =
                    SnapshotActiveRemoteTracks(reconcile_pc);

                bool need_data_track_recovery = false;
                LifecycleListenerDelivery reconnected_delivery;
                {
                    std::lock_guard lock(room_mutex_);
                    if (!IsSignalGenerationCurrentLocked(reconnect_generation) ||
                        installed_session_generation_ != reconnect_generation ||
                        connection_state_ != ConnectionState::Reconnecting ||
                        reconnect_disabled_) {
                        throw OperationError(OperationKind::Reconnect,
                                             OperationErrorCode::Cancelled,
                                             "resume_commit",
                                             "reconnect was cancelled before commit");
                    }
                    connection_state_ = ConnectionState::Connected;
                    reconnect_attempts_ = 0;
                    reconnect_active_ = false;
                    need_data_track_recovery =
                        !reconnect_data_track_records_.empty() ||
                        !reconnect_data_sub_records_.empty();
                    FinishSubscriptionRecoveryLocked(subscription_snapshot, signal);
                    ReconcileUnsubscribedActiveRemoteTracksLocked(active_remote_tracks);
                    EnqueueRosterLocked();
                    ScheduleSubscriptionDrainLocked();
                    OnFrameTraceSessionConnectedLocked(reconnect_generation);
                    reconnected_delivery.kind = LifecycleListenerEventKind::Reconnected;
                    reconnected_delivery.generation = reconnect_generation;
                    reconnected_delivery.required_state = ConnectionState::Connected;
                    reconnected_delivery.listeners = listeners_;
                }
                if (need_data_track_recovery) {
                    co_await RecoverDataTracksAfterFullRestartAsync(reconnect_generation);
                }
                DeliverLifecycleListenerEvent(std::move(reconnected_delivery));
                RetransmitReliablePacketsFrom(
                    restart_res.reconnect_response->last_message_seq(), reconnect_generation);
                reconnect_attempt.Finish(telemetry::OperationOutcome::Success);
                reconnect_episode.Finish(telemetry::OperationOutcome::Success);
                co_return;
            } catch (const std::exception& error) {
                ProjectOperationError(std::current_exception(), *attempt_error);
                last_error = error.what();
                Log("WARNING", "RESUME_FAILED",
                    secure_log::ExceptionSummary("resume_reconnect") +
                        "; switching to full restart");
                full_restart = true;
                *attempt_mode = diagnostic::Stage::FullRestart;
                auto mode_event = attempt_event;
                mode_event.kind = diagnostic::EventKind::ReconnectModeChanged;
                mode_event.stage = diagnostic::Stage::FullRestart;
                mode_event.error_layer = attempt_error->error_layer;
                mode_event.error_code = attempt_error->error_code;
                mode_event.retryable = attempt_error->retryable;
                EmitDiagnostic(mode_event);
            }
        }

        if (full_restart) {
            uint64_t restart_connect_generation = 0;
            try {
                std::deque<QueuedParticipantEvent> retired_events;
                std::shared_ptr<SignalClient> old_signal;
                webrtc::scoped_refptr<webrtc::PeerConnectionInterface> old_publisher;
                webrtc::scoped_refptr<webrtc::PeerConnectionInterface> old_subscriber;
                std::shared_ptr<webrtc::PeerConnectionObserver> old_publisher_observer;
                std::shared_ptr<webrtc::PeerConnectionObserver> old_subscriber_observer;
                std::vector<webrtc::scoped_refptr<webrtc::DataChannelInterface>> old_data_channels;
                std::vector<std::shared_ptr<webrtc::DataChannelObserver>> old_data_channel_observers;
                std::vector<RemoteTrackSinkBinding> old_track_sinks;
                std::uint64_t retired_media_generation = 0;
                PendingOperationCleanup old_pending;
                std::shared_ptr<void> frame_trace_cleanup;
                LifecycleListenerDelivery reconnected_delivery;
                {
                    std::lock_guard lock(room_mutex_);
                    if (!IsSignalGenerationCurrentLocked(reconnect_generation) ||
                        (installed_session_generation_ != 0 &&
                         installed_session_generation_ != reconnect_generation)) {
                        co_return;
                    }
                    if (reconnect_disabled_) {
                        reconnect_active_ = false;
                        co_return;
                    }
                    retired_media_generation = installed_session_generation_;
                    if (const auto telemetry_owner = session_telemetry_.lock()) {
                        std::map<std::string, std::string> recovery_identities;
                        for (const auto& [participant_sid, participant] : remote_participants_) {
                            if (!participant) continue;
                            for (const auto& [track_sid, publication] : participant->tracks()) {
                                if (!publication) continue;
                                const auto identity = RemoteMediaRecoveryIdentity(
                                    *participant, *publication);
                                if (publication->SnapshotState().kind == TrackKind::Video) {
                                    recovery_identities.emplace(
                                        RemoteVideoTelemetryKey(participant_sid, track_sid), identity);
                                    recovery_identities.emplace(
                                        RemoteVideoRenderTelemetryKey(participant_sid, track_sid), identity);
                                } else if (publication->SnapshotState().kind == TrackKind::Audio) {
                                    recovery_identities.emplace(
                                        RemoteAudioTelemetryKey(participant_sid, track_sid), identity);
                                }
                            }
                        }
                        // Enqueue before old sinks emit BindingEnded. This is
                        // transport replacement, not a logical unsubscribe.
                        telemetry_owner->RetireRemoteMediaGeneration(
                            retired_media_generation, std::chrono::steady_clock::now(),
                            std::move(recovery_identities));
                    }
                    old_signal = std::move(signal_client_);
                    installed_session_generation_ = 0;
                    old_publisher = std::move(publisher_pc_);
                    old_subscriber = std::move(subscriber_pc_);
                    old_publisher_observer = std::move(publisher_observer_);
                    old_subscriber_observer = std::move(subscriber_observer_);
                    ResetIceCandidateStateLocked(true, true);
                    auto old_e2ee = e2ee_manager_;
                    std::vector<std::string> old_identities;
                    if (local_participant_ && !local_participant_->identity().empty()) {
                        old_identities.push_back(local_participant_->identity());
                    }
                    for (const auto& [_, remote] : remote_participants_) {
                        if (remote && !remote->identity().empty()) {
                            old_identities.push_back(remote->identity());
                        }
                    }
                    PrepareDataTracksForFullRestartLocked();
                    RetireAllMembershipsLocked(retired_events);
                    local_participant_.reset();
                    pending_local_unpublishes_.clear();
                    ClearRemotePublicationMediaBindingsLocked();
                    remote_participants_.clear();
                    remote_participant_joined_at_ms_.clear();
                    if (reliable_dc_) {
                        old_data_channels.push_back(reliable_dc_);
                        reliable_dc_ = nullptr;
                    }
                    if (lossy_dc_) {
                        old_data_channels.push_back(lossy_dc_);
                        lossy_dc_ = nullptr;
                    }
                    if (data_track_dc_) {
                        old_data_channels.push_back(data_track_dc_);
                        data_track_dc_ = nullptr;
                    }
                    for (auto& dc : remote_data_channels_) {
                        if (dc) old_data_channels.push_back(dc);
                    }
                    remote_data_channels_.clear();
                    old_data_channel_observers = std::move(data_channel_observers_);
                    old_track_sinks = std::move(remote_track_sinks_);
                    processed_remote_track_ids_.clear();
                    pending_track_queue_.clear();
                    ResetReliableDataStateLocked();
                    CancelIceDisconnectWatchLocked(-1);
                    frame_trace_cleanup = DetachFrameTraceSessionLocked(false);
                    connection_state_ = ConnectionState::Disconnected;
                    suppress_next_connected_event_ = true;
                    reconnect_generation =
                        session_generation_.fetch_add(1, std::memory_order_acq_rel) + 1;
                    old_pending = TakePendingOperationsLocked();
                    if (old_e2ee) {
                        for (const auto& id : old_identities) {
                            old_e2ee->RetireParticipantControls(id, reconnect_generation);
                        }
                        old_e2ee->RetireStaleGenerationControls(reconnect_generation);
                    }
                }
                retired_events.clear();
                frame_trace_cleanup.reset();
                FailPendingOperations(std::move(old_pending),
                                      OperationErrorCode::Cancelled,
                                      "full_restart",
                                      "old session replaced by full restart");
                if (old_signal) old_signal->Close();
                for (auto& dc : old_data_channels) {
                    if (dc) {
                        dc->UnregisterObserver();
                        dc->Close();
                    }
                }
                old_data_channels.clear();
                if (old_publisher) old_publisher->Close();
                if (old_subscriber && old_subscriber != old_publisher) old_subscriber->Close();
                DetachRemoteTrackSinks(std::move(old_track_sinks));
                {
                    std::shared_ptr<E2eeManager> post_detach_e2ee;
                    {
                        std::lock_guard lock(room_mutex_);
                        post_detach_e2ee = e2ee_manager_;
                    }
                    if (post_detach_e2ee) {
                        post_detach_e2ee->RetireStaleGenerationControls(reconnect_generation);
                    }
                }
                old_publisher = nullptr;
                old_subscriber = nullptr;
                old_publisher_observer.reset();
                old_subscriber_observer.reset();
                old_data_channel_observers.clear();

                restart_connect_generation = reconnect_generation + 1;
                co_await ConnectAsync(reconnect_url, reconnect_token, reconnect_options);

                std::shared_ptr<LocalParticipant> local;
                std::vector<std::shared_ptr<RoomListener>> listeners;
                std::optional<RemoteMediaRecoveryRequest> media_recovery_request;
                RemoteMediaRecoveryHandler media_recovery_handler;
                {
                    std::lock_guard lock(room_mutex_);
                    if (!IsSignalGenerationCurrentLocked(restart_connect_generation) ||
                        installed_session_generation_ != restart_connect_generation ||
                        connection_state_ != ConnectionState::Connected ||
                        !reconnect_active_ ||
                        reconnect_disabled_) {
                        throw OperationError(OperationKind::Reconnect,
                                             OperationErrorCode::Cancelled,
                                             "full_restart_commit",
                                             "reconnect was cancelled by server leave");
                    }
                    reconnect_generation = restart_connect_generation;
                    local = local_participant_;
                    listeners = listeners_;
                    if (remote_media_plan_active_ &&
                        remote_media_recovery_handler_) {
                        media_recovery_request = BeginRemoteMediaRecoveryLocked();
                        media_recovery_handler = remote_media_recovery_handler_;
                    }
                }
                if (!local) {
                    throw OperationError(OperationKind::Reconnect,
                                         OperationErrorCode::StateUncertain,
                                         "full_restart_republish",
                                         "local participant is missing after full restart");
                }
                if (media_recovery_request && media_recovery_handler) {
                    try {
                        media_recovery_handler(*media_recovery_request);
                    } catch (...) {
                        Log("WARNING", "MEDIA_RECOVERY_HANDLER",
                            "Remote media full-restart handler failed; waiting for timeout");
                    }
                    co_await WaitForRemoteMediaRecoveryHandshake(
                        reconnect_generation,
                        std::min(attempt_deadline,
                            std::chrono::steady_clock::now() +
                                std::chrono::milliseconds(250)));
                }

                co_await RepublishLocalTracks(reconnect_generation);

                bool wait_for_reliable_data_channel = false;
                bool negotiate_lazy_publisher = false;
                std::function<void(uint64_t)> before_data_channel_wait;
                std::function<asio::awaitable<void>(std::chrono::milliseconds, uint64_t)>
                    negotiate_publisher_override;
                {
                    std::lock_guard lock(room_mutex_);
                    if (!IsSignalGenerationCurrentLocked(reconnect_generation) ||
                        installed_session_generation_ != reconnect_generation ||
                        connection_state_ != ConnectionState::Connected ||
                        !reconnect_active_ || reconnect_disabled_) {
                        co_return;
                    }
                    wait_for_reliable_data_channel = require_media_connection_;
                    // Subscriber-primary dual-PC joins may leave the publisher
                    // lazy. With no tracks to republish, explicitly negotiate
                    // its SCTP transport before waiting for the data channel.
                    negotiate_lazy_publisher = signal_client_ &&
                        !signal_client_->is_single_pc_mode_active() &&
                        join_response_ && join_response_->subscriber_primary() &&
                        !join_response_->fast_publish() && local->tracks().empty();
                    if (stream_delivery_instrumentation_) {
                        before_data_channel_wait =
                            stream_delivery_instrumentation_->before_full_restart_data_channel_wait;
                        negotiate_publisher_override =
                            stream_delivery_instrumentation_->negotiate_full_restart_publisher;
                    }
                }
                if (before_data_channel_wait) {
                    before_data_channel_wait(reconnect_generation);
                    wait_for_reliable_data_channel = true;
                }
                if (wait_for_reliable_data_channel) {
                    const auto remaining_data_budget = [&] {
                        const auto remaining =
                            std::chrono::duration_cast<std::chrono::milliseconds>(
                                attempt_deadline - std::chrono::steady_clock::now());
                        if (remaining <= std::chrono::milliseconds::zero()) {
                            throw OperationError(OperationKind::Reconnect,
                                                 OperationErrorCode::DataChannelUnavailable,
                                                 "wait_reliable_data_channel",
                                                 "reconnect attempt timed out before data transport readiness",
                                                 true);
                        }
                        return remaining;
                    };
                    if (negotiate_lazy_publisher) {
                        const auto negotiation_budget = std::min(
                            reconnect_options.timeouts.negotiation,
                            remaining_data_budget());
                        if (negotiate_publisher_override) {
                            co_await negotiate_publisher_override(
                                negotiation_budget, reconnect_generation);
                        } else {
                            co_await NegotiatePublisherAsync(
                                negotiation_budget, reconnect_generation);
                        }
                    }
                    co_await WaitForReliableDataChannel(
                        std::min(reconnect_options.timeouts.peer_connection,
                                 remaining_data_budget()),
                        reconnect_generation);
                }

                co_await RecoverDataTracksAfterFullRestartAsync(reconnect_generation);

                {
                    std::lock_guard lock(room_mutex_);
                    if (!IsSignalGenerationCurrentLocked(reconnect_generation) ||
                        installed_session_generation_ != reconnect_generation ||
                        connection_state_ != ConnectionState::Connected ||
                        !reconnect_active_ || reconnect_disabled_) {
                        co_return;
                    }
                    reconnect_attempts_ = 0;
                    reconnect_active_ = false;
                    subscription_recovery_barrier_ = false;
                    const auto resumed = std::chrono::steady_clock::now();
                    for (const auto& sink : remote_track_sinks_) {
                        if (sink.media_binding && sink.media_binding->camera_feedback)
                            sink.media_binding->camera_feedback->ResumeAfterRecovery(resumed);
                    }
                    ScheduleSubscriptionDrainLocked();
                    if (local_participant_) {
                        EnqueueParticipantEventLocked(MakeParticipantEventLocked(
                            ParticipantEventKind::Upsert,
                            local_participant_,
                            true));
                    }
                    reconnected_delivery.kind = LifecycleListenerEventKind::Reconnected;
                    reconnected_delivery.generation = reconnect_generation;
                    reconnected_delivery.required_state = ConnectionState::Connected;
                    reconnected_delivery.listeners = listeners;
                }
                DeliverLifecycleListenerEvent(std::move(reconnected_delivery));
                reconnect_attempt.Finish(telemetry::OperationOutcome::Success);
                reconnect_episode.Finish(telemetry::OperationOutcome::Success);
                co_return;
            } catch (const std::exception& error) {
                const auto operation_outcome = TelemetryOutcome(std::current_exception());
                ProjectOperationError(std::current_exception(), *attempt_error);
                last_error = error.what();
                Log("WARNING", "FULL_RESTART_FAILED",
                    secure_log::ExceptionSummary("full_restart"));
                std::lock_guard lock(room_mutex_);
                const uint64_t current_generation =
                    session_generation_.load(std::memory_order_acquire);
                const uint64_t failed_connect_cleanup_generation =
                    restart_connect_generation + 1;
                if (restart_connect_generation != 0 &&
                    current_generation == restart_connect_generation &&
                    installed_session_generation_ == restart_connect_generation &&
                    connection_state_ == ConnectionState::Connected &&
                    !reconnect_disabled_ && reconnect_active_) {
                    reconnect_generation = restart_connect_generation;
                    connection_state_ = ConnectionState::Reconnecting;
                    InvalidatePipelineSamplingLocked();
                } else if (restart_connect_generation != 0 &&
                    current_generation == failed_connect_cleanup_generation &&
                    connection_state_ == ConnectionState::Disconnected &&
                    installed_session_generation_ == 0 &&
                    !reconnect_disabled_ && reconnect_active_) {
                    reconnect_generation = failed_connect_cleanup_generation;
                    connection_state_ = ConnectionState::Reconnecting;
                } else if (restart_connect_generation == 0 &&
                           current_generation == reconnect_generation &&
                           connection_state_ == ConnectionState::Disconnected &&
                           installed_session_generation_ == 0 &&
                           !reconnect_disabled_ && reconnect_active_) {
                    connection_state_ = ConnectionState::Reconnecting;
                } else if (connection_state_ != ConnectionState::Reconnecting ||
                           !IsSignalGenerationCurrentLocked(reconnect_generation)) {
                    co_return;
                }
                suppress_next_connected_event_ = false;
                reconnect_attempt.Finish(operation_outcome);
            }
        }
    }

    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(reconnect_generation) ||
            (installed_session_generation_ != 0 &&
             installed_session_generation_ != reconnect_generation)) {
            co_return;
        }
        if (reconnect_disabled_) {
            reconnect_active_ = false;
            co_return;
        }
    }

    std::shared_ptr<SignalClient> signal;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> publisher;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> subscriber;
    std::shared_ptr<webrtc::PeerConnectionObserver> publisher_observer;
    std::shared_ptr<webrtc::PeerConnectionObserver> subscriber_observer;
    std::vector<webrtc::scoped_refptr<webrtc::DataChannelInterface>> data_channels;
    std::vector<std::shared_ptr<webrtc::DataChannelObserver>> data_channel_observers;
    std::vector<RemoteTrackSinkBinding> track_sinks;
    std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
    std::deque<QueuedParticipantEvent> retired_events;
    PendingOperationCleanup pending;
    std::shared_ptr<E2eeManager> exhausted_e2ee;
    std::vector<std::string> exhausted_identities;
    uint64_t disconnected_generation = 0;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(reconnect_generation) ||
            (installed_session_generation_ != 0 &&
             installed_session_generation_ != reconnect_generation)) {
            co_return;
        }
        exhausted_e2ee = e2ee_manager_;
        if (local_participant_ && !local_participant_->identity().empty()) {
            exhausted_identities.push_back(local_participant_->identity());
        }
        for (const auto& [_, remote] : remote_participants_) {
            if (remote && !remote->identity().empty()) {
                exhausted_identities.push_back(remote->identity());
            }
        }
        signal = std::move(signal_client_);
        installed_session_generation_ = 0;
        publisher = std::move(publisher_pc_);
        subscriber = std::move(subscriber_pc_);
        publisher_observer = std::move(publisher_observer_);
        subscriber_observer = std::move(subscriber_observer_);
        ResetIceCandidateStateLocked(true, true);
        disconnect_reason_ = RoomDisconnectReason::NetworkError;
        if (local_participant_) {
            local_participant_->set_disconnect_reason(RoomDisconnectReason::NetworkError);
        }
        RetireAllMembershipsLocked(retired_events);
        local_participant_.reset();
        pending_local_unpublishes_.clear();
        ClearRemotePublicationMediaBindingsLocked();
        remote_participants_.clear();
        remote_participant_joined_at_ms_.clear();
        if (reliable_dc_) {
            data_channels.push_back(reliable_dc_);
            reliable_dc_ = nullptr;
        }
        if (lossy_dc_) {
            data_channels.push_back(lossy_dc_);
            lossy_dc_ = nullptr;
        }
        if (data_track_dc_) {
            data_channels.push_back(data_track_dc_);
            data_track_dc_ = nullptr;
        }
        for (auto& dc : remote_data_channels_) {
            if (dc) data_channels.push_back(dc);
        }
        remote_data_channels_.clear();
        data_channel_observers = std::move(data_channel_observers_);
        track_sinks = std::move(remote_track_sinks_);
        processed_remote_track_ids_.clear();
        pending_track_queue_.clear();
        ClearSubscriptionSessionLocked();
        ResetReliableDataStateLocked();
        connection_state_ = ConnectionState::Disconnected;
        reconnect_active_ = false;
        suppress_next_connected_event_ = false;
        listeners_snapshot = listeners_;
        disconnected_generation =
            session_generation_.fetch_add(1, std::memory_order_acq_rel) + 1;
        pending = TakePendingOperationsLocked();
    }
    retired_events.clear();
    FailPendingOperations(std::move(pending),
                          OperationErrorCode::ReconnectExhausted,
                          "reconnect_exhausted",
                          last_error);
    if (signal) signal->Close();
    for (auto& dc : data_channels) {
        if (dc) {
            dc->UnregisterObserver();
            dc->Close();
        }
    }
    data_channels.clear();
    if (publisher) publisher->Close();
    if (subscriber && subscriber != publisher) subscriber->Close();
    DetachRemoteTrackSinks(std::move(track_sinks));
    if (exhausted_e2ee) {
        for (const auto& id : exhausted_identities) {
            exhausted_e2ee->RetireParticipantControls(id, disconnected_generation);
        }
        exhausted_e2ee->RetireStaleGenerationControls(disconnected_generation);
    }
    publisher = nullptr;
    subscriber = nullptr;
    publisher_observer.reset();
    subscriber_observer.reset();
    data_channel_observers.clear();
    LifecycleListenerDelivery delivery;
    delivery.kind = LifecycleListenerEventKind::Disconnected;
    delivery.generation = disconnected_generation;
    delivery.required_state = ConnectionState::Disconnected;
    delivery.reason = RoomDisconnectReason::NetworkError;
    delivery.detail = "Reconnect failed: " + last_error;
    delivery.listeners = std::move(listeners_snapshot);
    DeliverLifecycleListenerEvent(std::move(delivery));
    reconnect_episode.Finish(
        std::chrono::steady_clock::now() >= reconnect_deadline
            ? telemetry::OperationOutcome::Timeout
            : telemetry::OperationOutcome::Failure);
}

void Room::UpdateRoomInfo(const proto::Room& room, uint64_t event_generation) {
    RoomInfo updated;
    std::string old_sid;
    std::string old_metadata;
    std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
    bool sid_changed = false;
    bool metadata_changed = false;
    bool room_changed = false;

    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(event_generation)) return;
        event_generation = session_generation_.load(std::memory_order_acquire);
        updated = room_info_;
        old_sid = room_info_.sid;

        // Match the Rust SDK's treatment of an empty SID: a RoomUpdate does
        // not erase a known SID unless the server supplies a replacement.
        if (!room.sid().empty()) {
            updated.sid = room.sid();
        }
        updated.name = room.name();
        updated.metadata = room.metadata();
        updated.empty_timeout = room.empty_timeout();
        updated.departure_timeout = room.departure_timeout();
        updated.max_participants = room.max_participants();
        updated.creation_time_ms = room.creation_time_ms();
        updated.num_participants = room.num_participants();
        updated.num_publishers = room.num_publishers();
        updated.active_recording = room.active_recording();

        sid_changed = !updated.sid.empty() && old_sid != updated.sid;
        old_metadata = room_info_.metadata;
        metadata_changed = old_metadata != updated.metadata;
        room_changed = room_info_ != updated;
        if (!room_changed) {
            return;
        }

        room_info_ = updated;
        listeners_snapshot = listeners_;
    }

    // State is committed and listeners are snapshotted before callback
    // delivery. No listener can run while room_mutex_ is held.
    if (metadata_changed) {
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnRoomMetadataChanged(updated, old_metadata, updated.metadata);
            });
        }
    }
    if (sid_changed) {
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnRoomSidChanged(updated.sid);
            });
        }
    }
    for (const auto& listener : listeners_snapshot) {
        DeliverListener({event_generation}, listener, [&](RoomListener& target) {
            target.OnRoomUpdated(updated);
        });
    }
}

void Room::UpdateConnectionQuality(
    const proto::ConnectionQualityUpdate& update,
    uint64_t event_generation) {
    struct Change {
        std::shared_ptr<Participant> participant;
        ConnectionQuality quality = ConnectionQuality::Unknown;
        float score = 0.0f;
    };

    std::vector<Change> changes;
    std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(event_generation)) return;
        event_generation = session_generation_.load(std::memory_order_acquire);
        for (const auto& quality_update : update.updates()) {
            std::shared_ptr<Participant> participant;
            if (local_participant_ &&
                local_participant_->sid() == quality_update.participant_sid()) {
                participant = local_participant_;
            } else {
                const auto remote = remote_participants_.find(quality_update.participant_sid());
                if (remote != remote_participants_.end()) {
                    participant = remote->second;
                }
            }

            if (!participant) {
                Log("SIGNAL", "CONN_QUALITY_UNKNOWN_PARTICIPANT",
                    "Ignoring connection quality update for an unknown participant: " + quality_update.participant_sid());
                continue;
            }

            const auto quality = ConnectionQualityFromProto(quality_update.quality());
            const float score = quality_update.score();
            if (participant->connection_quality() == quality &&
                participant->connection_quality_score() == score) {
                continue;
            }

            participant->set_connection_quality(quality, score);
            changes.push_back({participant, quality, score});
            EnqueueParticipantEventLocked(MakeParticipantEventLocked(
                ParticipantEventKind::ConnectionQuality,
                participant,
                participant.get() == local_participant_.get()));
        }
        if (!changes.empty()) {
            listeners_snapshot = listeners_;
        }
    }

    for (const auto& change : changes) {
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnConnectionQualityChanged(change.participant,
                                                     change.quality,
                                                     change.score);
            }, true);
        }
    }
}

void Room::UpdateTrackStreamStates(
    const proto::StreamStateUpdate& update,
    uint64_t event_generation) {
    struct Change {
        std::shared_ptr<Participant> participant;
        std::shared_ptr<TrackPublication> publication;
        TrackPublication::StreamState state;
    };

    std::vector<Change> changes;
    std::vector<std::shared_ptr<RoomListener>> listeners_snapshot;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsSignalGenerationCurrentLocked(event_generation)) return;
        event_generation = session_generation_.load(std::memory_order_acquire);
        for (const auto& stream_state : update.stream_states()) {
            std::shared_ptr<Participant> participant;
            if (local_participant_ &&
                local_participant_->sid() == stream_state.participant_sid()) {
                participant = local_participant_;
            } else {
                const auto remote = remote_participants_.find(stream_state.participant_sid());
                if (remote != remote_participants_.end()) {
                    participant = remote->second;
                }
            }

            const auto publication = participant
                ? participant->get_publication(stream_state.track_sid())
                : nullptr;
            if (!participant || !publication) {
                Log("SIGNAL", "STREAM_STATE_UNKNOWN_TRACK",
                    "Ignoring stream state update for an unknown participant or track: participant=" +
                    stream_state.participant_sid() + ", track=" + stream_state.track_sid());
                continue;
            }

            const auto state = StreamStateFromProto(stream_state.state());
            if (publication->stream_state() == state) {
                continue;
            }

            publication->set_stream_state(state);
            changes.push_back({participant, publication, state});
            EnqueueParticipantEventLocked(MakeTrackEventLocked(
                ParticipantEventKind::TrackStreamState,
                participant,
                publication,
                participant.get() == local_participant_.get()));
        }
        if (!changes.empty()) {
            listeners_snapshot = listeners_;
        }
    }

    for (const auto& change : changes) {
        if (change.publication && change.publication->track() &&
            change.participant != local_participant_) {
            const auto snapshot = change.publication->SnapshotState();
            if (const auto telemetry_owner = session_telemetry_.lock()) {
                SetRemoteMediaExpected(
                    telemetry_owner,
                    snapshot.kind,
                    change.participant->sid(), change.publication->sid(),
                    IsRemoteMediaExpected(
                        snapshot, IsRemotePublicationSubscribed(change.publication)),
                    change.state != TrackPublication::StreamState::Active
                        ? telemetry::MediaExpectationReason::StreamPaused
                        : telemetry::MediaExpectationReason::StreamActive);
            }
        }
        for (const auto& listener : listeners_snapshot) {
            DeliverListener({event_generation}, listener, [&](RoomListener& target) {
                target.OnTrackStreamStateChanged(change.participant,
                                                    change.publication,
                                                    change.state);
            }, true);
        }
    }
}


void Room::RecordPublishedTracks() {
    std::lock_guard lock(room_mutex_);
    published_track_records_.clear();

    if (!local_participant_) return;

    for (const auto& kv : local_participant_->tracks()) {
        if (pending_local_unpublishes_.contains(kv.first)) {
            continue;
        }
        const auto& pub = kv.second;
        if (pub && pub->track()) {
            published_track_records_.push_back({
                pub->track(),
                pub->sid()
            });
        }
    }
}

asio::awaitable<void> Room::RepublishLocalTracks(
    uint64_t generation) {

    std::vector<PublishedTrackRecord> records;
    std::shared_ptr<LocalParticipant> local;

    {
        std::lock_guard lock(room_mutex_);
        if (!IsNativeGenerationCurrentLocked(generation)) co_return;
        records = published_track_records_;
        local = local_participant_;
    }

    if (!local) co_return;

    std::vector<PublishedTrackRecord> valid_records;
    std::vector<PublishedTrackRecord> skipped_records;
    std::vector<std::shared_ptr<Track>> tracks_to_publish;
    const auto perm = local->permission();
    for (auto& record : records) {
        if (!record.track) {
            skipped_records.push_back(record);
            continue;
        }
        if (perm.AllowsTrackSource(record.track->source())) {
            valid_records.push_back(record);
            tracks_to_publish.push_back(record.track);
        } else {
            skipped_records.push_back(record);
        }
    }
    if (!skipped_records.empty()) {
        std::vector<std::shared_ptr<Track>> tracks_to_clear_sid;
        {
            std::lock_guard lock(room_mutex_);
            if (!IsNativeGenerationCurrentLocked(generation)) co_return;
            published_track_records_.erase(
                std::remove_if(
                    published_track_records_.begin(),
                    published_track_records_.end(),
                    [&skipped_records](const PublishedTrackRecord& existing) {
                        return std::any_of(
                            skipped_records.begin(),
                            skipped_records.end(),
                            [&existing](const PublishedTrackRecord& skipped) {
                                return (skipped.track && existing.track == skipped.track) ||
                                    (!skipped.previous_sid.empty() &&
                                     existing.previous_sid == skipped.previous_sid);
                            });
                    }),
                published_track_records_.end());
            for (const auto& skipped : skipped_records) {
                if (skipped.track) {
                    tracks_to_clear_sid.push_back(skipped.track);
                }
            }
        }
        for (const auto& skipped_track : tracks_to_clear_sid) {
            bool still_published = false;
            for (const auto& [sid, pub] : local->tracks()) {
                if (!sid.empty() && pub && pub->track() == skipped_track) {
                    still_published = true;
                    break;
                }
            }
            if (!still_published) {
                skipped_track->set_sid("");
            }
        }
    }
    if (tracks_to_publish.empty()) co_return;

    {
        std::lock_guard lock(room_mutex_);
        if (!IsNativeGenerationCurrentLocked(generation) ||
            !reconnect_active_ || reconnect_disabled_) co_return;
        for (const auto& track : tracks_to_publish) {
            reconnect_republish_tracks_.insert(track.get());
        }
    }

    std::vector<std::shared_ptr<TrackPublication>> new_pubs;
    try {
        new_pubs = co_await local->PublishTracksBatchAsync(std::move(tracks_to_publish));
    } catch (...) {
        std::lock_guard lock(room_mutex_);
        for (const auto& record : valid_records) {
            reconnect_republish_tracks_.erase(record.track.get());
        }
        throw;
    }
    for (size_t i = 0; i < new_pubs.size() && i < valid_records.size(); ++i) {
        DeliverRepublishedTrack(generation, valid_records[i].previous_sid, std::move(new_pubs[i]));
    }
}

asio::awaitable<void> Room::RestartIceConnections(
    std::shared_ptr<proto::ReconnectResponse> reconnect_response,
    std::chrono::milliseconds attempt_timeout) {
    if (!reconnect_response) {
        throw OperationError(OperationKind::Reconnect,
                             OperationErrorCode::JoinRejected,
                             "reconnect_response",
                             "ReconnectResponse is missing");
    }

    // Signaling-only mode is deliberately supported by headless callers.
    // A successful reconnect transaction ends at the signaling SyncState ACK in
    // this mode; there is no media transport whose ICE state can be restarted.
    if (!require_media_connection_) {
        co_return;
    }

    const proto::ClientConfiguration* server_client_cfg =
        reconnect_response->has_client_configuration()
            ? &reconnect_response->client_configuration()
            : nullptr;

    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pub_pc;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> sub_pc;
    uint64_t generation = 0;
    std::optional<RtcConfig> user_cfg;
    bool disable_ice_tcp = false;
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    telemetry::PublisherPacing publisher_pacing;
#endif
    {
        std::lock_guard lock(room_mutex_);
        pub_pc = publisher_pc_;
        sub_pc = subscriber_pc_;
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
        if (publisher_observer_) publisher_pacing = RoomPeerConnectionObserver::Pacing(*publisher_observer_);
#endif
        generation = session_generation_.load(std::memory_order_acquire);
        user_cfg = session_rtc_config_;
        disable_ice_tcp = disable_ice_tcp_for_inspection_;
        ResetIceCandidateStateLocked(/*bump_pub=*/true, /*bump_sub=*/false);
    }

    auto new_config = BuildRtcConfiguration(
        user_cfg, server_client_cfg, &reconnect_response->ice_servers(), disable_ice_tcp);

    if (!pub_pc) {
        throw OperationError(OperationKind::Reconnect,
                             OperationErrorCode::PeerConnectionCreateFailed,
                             "restart_ice",
                             "publisher peer connection is missing");
    }

    std::string configuration_error;
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    WebRTCManager::Instance().signaling_thread()->BlockingCall([pub_pc, sub_pc, &new_config, &configuration_error, publisher_pacing]() {
        auto pub_result = publisher_pacing.WithConfiguration(new_config, [&](const auto& publisher_config) {
            return pub_pc->SetConfiguration(publisher_config);
        });
#else
    WebRTCManager::Instance().signaling_thread()->BlockingCall([pub_pc, sub_pc, &new_config, &configuration_error]() {
        auto pub_result = pub_pc->SetConfiguration(new_config);
#endif
        if (!pub_result.ok()) configuration_error = pub_result.message();
        if (sub_pc && sub_pc != pub_pc) {
            auto sub_result = sub_pc->SetConfiguration(new_config);
            if (!sub_result.ok() && configuration_error.empty()) {
                configuration_error = sub_result.message();
            }
        }
    });
    if (!configuration_error.empty()) {
        throw OperationError(OperationKind::Reconnect,
                             OperationErrorCode::PeerConnectionCreateFailed,
                             "set_reconnect_configuration",
                             configuration_error,
                             true);
    }

    const auto deadline = std::chrono::steady_clock::now() + attempt_timeout;
    co_await NegotiatePublisherAsync(attempt_timeout,
                                     generation,
                                     true);
    const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
        deadline - std::chrono::steady_clock::now());
    if (remaining <= std::chrono::milliseconds::zero()) {
        throw OperationError(OperationKind::Reconnect,
                             OperationErrorCode::PeerConnectionTimeout,
                             "restart_ice",
                             "reconnect attempt timed out before peer connection recovery",
                             true);
    }
    co_await WaitForPrimaryPeerConnection(
        std::min(operation_timeouts_.peer_connection, remaining), generation);
}

namespace {

void AppendStatsReport(RoomStatsReport& room_report,
                       const StatsReport& stats,
                       bool publisher_role,
                       bool subscriber_role) {
    for (const auto& candidate_pair : stats.candidate_pairs) {
        if (!candidate_pair.current_pair) {
            continue;
        }
        if (publisher_role) {
            room_report.publisher_rtt_ms =
                candidate_pair.current_round_trip_time * 1000.0;
            room_report.available_outgoing_bitrate =
                candidate_pair.available_outgoing_bitrate;
        }
        if (subscriber_role) {
            room_report.subscriber_rtt_ms =
                candidate_pair.current_round_trip_time * 1000.0;
        }
    }

    for (const auto& outbound : stats.outbound_rtp) {
        room_report.total_bytes_sent += outbound.bytes_sent;
    }
    for (const auto& inbound : stats.inbound_rtp) {
        room_report.total_bytes_received += inbound.bytes_received;
    }
    room_report.reports.push_back(stats);
    room_report.reports.back().peer_role = publisher_role
        ? (subscriber_role ? StatsReport::PeerRole::Shared : StatsReport::PeerRole::Publisher)
        : StatsReport::PeerRole::Subscriber;
}

void CountStatsResult(RoomStatsReport& room_report,
                      RtcStatsCollectionStatus status) {
    switch (status) {
    case RtcStatsCollectionStatus::Success:
        ++room_report.successful_peer_connection_count;
        break;
    case RtcStatsCollectionStatus::Timeout:
        ++room_report.timed_out_peer_connection_count;
        break;
    case RtcStatsCollectionStatus::Rejected:
    case RtcStatsCollectionStatus::Failed:
        ++room_report.rejected_peer_connection_count;
        break;
    }
}

} // namespace

webrtc::PeerConnectionInterface::RTCConfiguration Room::BuildRtcConfiguration(
    const std::optional<RtcConfig>& user_cfg,
    const proto::ClientConfiguration* server_client_cfg,
    const google::protobuf::RepeatedPtrField<proto::ICEServer>* server_ice_servers,
    bool disable_ice_tcp) {
    webrtc::PeerConnectionInterface::RTCConfiguration cfg;
    cfg.sdp_semantics = webrtc::SdpSemantics::kUnifiedPlan;
    cfg.bundle_policy = webrtc::PeerConnectionInterface::kBundlePolicyMaxBundle;
    cfg.continual_gathering_policy = webrtc::PeerConnectionInterface::GATHER_CONTINUALLY;
    cfg.type = webrtc::PeerConnectionInterface::kAll;
    cfg.tcp_candidate_policy = disable_ice_tcp
        ? webrtc::PeerConnectionInterface::kTcpCandidatePolicyDisabled
        : webrtc::PeerConnectionInterface::kTcpCandidatePolicyEnabled;

    if (user_cfg) {
        switch (user_cfg->ice_transport_type) {
        case IceTransportType::Relay:
            cfg.type = webrtc::PeerConnectionInterface::kRelay;
            break;
        case IceTransportType::NoHost:
            cfg.type = webrtc::PeerConnectionInterface::kNoHost;
            break;
        case IceTransportType::All:
        default:
            cfg.type = webrtc::PeerConnectionInterface::kAll;
            break;
        }
        if (user_cfg->force_relay) {
            cfg.type = webrtc::PeerConnectionInterface::kRelay;
        }
        cfg.continual_gathering_policy =
            user_cfg->continual_gathering_policy == ContinualGatheringPolicy::GatherOnce
                ? webrtc::PeerConnectionInterface::GATHER_ONCE
                : webrtc::PeerConnectionInterface::GATHER_CONTINUALLY;
        for (const auto& ice_srv : user_cfg->ice_servers) {
            if (ice_srv.urls.empty()) continue;
            webrtc::PeerConnectionInterface::IceServer server;
            server.urls = ice_srv.urls;
            server.username = ice_srv.username;
            server.password = ice_srv.password;
            cfg.servers.push_back(std::move(server));
        }
    }

    if (server_client_cfg &&
        server_client_cfg->force_relay() == proto::ClientConfigSetting::ENABLED) {
        cfg.type = webrtc::PeerConnectionInterface::kRelay;
    }
    if (server_ice_servers) {
        for (const auto& ice_srv : *server_ice_servers) {
            webrtc::PeerConnectionInterface::IceServer server;
            for (int j = 0; j < ice_srv.urls_size(); ++j) {
                server.urls.push_back(ice_srv.urls(j));
            }
            server.username = ice_srv.username();
            server.password = ice_srv.credential();
            cfg.servers.push_back(std::move(server));
        }
    }
    return cfg;
}

Track::StatsProvider Room::MakeTrackStatsProvider(
    std::string rtc_track_id,
    uint64_t generation,
    bool is_publisher) {
    if (rtc_track_id.empty()) {
        return {};
    }
    return [weak_room = weak_from_this(),
            rtc_track_id = std::move(rtc_track_id),
            generation,
            is_publisher](std::chrono::milliseconds timeout) -> std::optional<StatsReport> {
        auto room = weak_room.lock();
        if (!room || room->retired()) {
            return std::nullopt;
        }
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc;
        {
            std::lock_guard lock(room->room_mutex_);
            if (generation != 0 && !room->IsNativeGenerationCurrentLocked(generation)) {
                return std::nullopt;
            }
            if (room->connection_state_ == ConnectionState::Disconnected) {
                return std::nullopt;
            }
            pc = is_publisher ? room->publisher_pc_ : room->subscriber_pc_;
        }
        if (!pc) {
            return std::nullopt;
        }
        return is_publisher
            ? CollectRtcSenderStatsSync(std::move(pc), rtc_track_id, timeout)
            : CollectRtcReceiverStatsSync(std::move(pc), rtc_track_id, timeout);
    };
}

RoomStatsReport Room::GetStatsSync() {
    const auto generation = session_generation_.load(std::memory_order_acquire);
    RoomStatsReport room_report;
    room_report.timestamp_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pub_pc;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> sub_pc;
    std::chrono::steady_clock::time_point requested_at{};

    {
        std::lock_guard lock(room_mutex_);
        if (connection_state_ != ConnectionState::Connected) {
            return room_report;
        }
        requested_at = std::chrono::steady_clock::now();
        pub_pc = publisher_pc_;
        sub_pc = subscriber_pc_;
    }

    const auto collect = [&room_report](
        const webrtc::scoped_refptr<webrtc::PeerConnectionInterface>& peer,
        bool publisher_role,
        bool subscriber_role) {
        if (!peer) return;
        ++room_report.actual_peer_connection_count;
        auto state = std::make_shared<RtcStatsState>();
        if (RequestRtcStats(peer, state)) {
            std::unique_lock<std::mutex> lock(state->mutex);
            if (state->cv.wait_for(lock, std::chrono::milliseconds(1500), [&]() { return state->done; })) {
                const auto status = state->status;
                const auto report = state->report;
                lock.unlock();
                CountStatsResult(room_report, status);
                if (status == RtcStatsCollectionStatus::Success) {
                    AppendStatsReport(
                        room_report, report, publisher_role, subscriber_role);
                }
            } else {
                state->done = true;
                state->timed_out = true;
                state->status = RtcStatsCollectionStatus::Timeout;
                lock.unlock();
                CountStatsResult(room_report, RtcStatsCollectionStatus::Timeout);
            }
        } else {
            CountStatsResult(room_report, RtcStatsCollectionStatus::Rejected);
        }
    };

    if (pub_pc && pub_pc.get() == sub_pc.get()) {
        collect(pub_pc, true, true);
    } else {
        collect(pub_pc, true, false);
        collect(sub_pc, false, true);
    }

    if (room_report.successful_peer_connection_count != room_report.actual_peer_connection_count ||
        !SamplePipelineLatency(room_report, generation, requested_at)) {
        room_report.reports.clear();
    }
    return room_report;
}

asio::awaitable<RoomStatsReport> Room::GetStats(
    std::function<void()> late_completion) {
    const auto generation = session_generation_.load(std::memory_order_acquire);
    RoomStatsReport room_report;
    auto operation_admission = callback_gate_->Enter();
    if (!operation_admission) co_return room_report;
    room_report.timestamp_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> publisher;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> subscriber;
    std::chrono::steady_clock::time_point requested_at{};
    std::shared_ptr<detail::CameraStatsSampler> camera_sampler;
    detail::CameraStatsSampler::Request camera_request;
    uint64_t camera_epoch = 0;
    {
        std::lock_guard lock(room_mutex_);
        if (connection_state_ == ConnectionState::Connected) {
            requested_at = std::chrono::steady_clock::now();
        }
        publisher = publisher_pc_;
        subscriber = subscriber_pc_;
        if (subscriber && requested_at != std::chrono::steady_clock::time_point{} &&
            !subscription_recovery_barrier_ && !reconnect_active_) {
            for (const auto& sink : remote_track_sinks_) {
                if (sink.media_binding && sink.media_binding->camera_feedback &&
                    sink.media_binding->active.load(std::memory_order_acquire) &&
                    sink.track_key.participant.native_room_generation == generation) {
                    camera_sampler = sink.media_binding->camera_feedback->sampler;
                    camera_epoch = camera_sampler->epoch;
                    camera_sampler->last_attempt = requested_at;
                    camera_request.CaptureAudio(remote_track_sinks_);
                    break;
                }
            }
        }
    }

    const auto append = [&room_report](RtcStatsCollectionResult result,
                                      bool publisher_role,
                                      bool subscriber_role) {
        CountStatsResult(room_report, result.status);
        if (result.status == RtcStatsCollectionStatus::Success && result.report) {
            AppendStatsReport(
                room_report, *result.report, publisher_role, subscriber_role);
        }
    };

    if (publisher && publisher.get() == subscriber.get()) {
        room_report.actual_peer_connection_count = 1;
        append(co_await CollectRtcStatsDetailed(
                   publisher, executor_, std::chrono::milliseconds(1500),
                   std::move(late_completion), executor_lifetime_),
               true, true);
    } else if (publisher && subscriber) {
        room_report.actual_peer_connection_count = 2;
        using namespace asio::experimental::awaitable_operators;
        auto [publisher_result, subscriber_result] = co_await (
            CollectRtcStatsDetailed(
                publisher, executor_, std::chrono::milliseconds(1500), late_completion, executor_lifetime_) &&
            CollectRtcStatsDetailed(
                subscriber, executor_, std::chrono::milliseconds(1500), late_completion, executor_lifetime_));
        append(std::move(publisher_result), true, false);
        append(std::move(subscriber_result), false, true);
    } else if (publisher) {
        room_report.actual_peer_connection_count = 1;
        append(co_await CollectRtcStatsDetailed(
                   publisher, executor_, std::chrono::milliseconds(1500),
                   std::move(late_completion), executor_lifetime_),
               true, false);
    } else if (subscriber) {
        room_report.actual_peer_connection_count = 1;
        append(co_await CollectRtcStatsDetailed(
                   subscriber, executor_, std::chrono::milliseconds(1500),
                   std::move(late_completion), executor_lifetime_),
               false, true);
    }
    if (session_generation_.load(std::memory_order_acquire) != generation) {
        RoomStatsReport discarded;
        discarded.superseded = true;
        co_return discarded;
    }
    for (const auto& report : room_report.reports) {
        if (report.peer_role != StatsReport::PeerRole::Subscriber &&
            report.peer_role != StatsReport::PeerRole::Shared) continue;
        std::lock_guard lock(room_mutex_);
        if (!camera_sampler || camera_sampler->epoch != camera_epoch ||
            !IsNativeGenerationCurrentLocked(generation) || subscriber_pc_ != subscriber ||
            connection_state_ != ConnectionState::Connected || subscription_recovery_barrier_ ||
            reconnect_active_) break;
        detail::RecordSubscriberCameras(report, remote_track_sinks_,
            remote_participants_, *camera_sampler, requested_at, camera_request);
    }
    SamplePipelineLatency(room_report, generation, requested_at);
    co_return room_report;
}

PublisherMediaObjectCounts Room::GetPublisherMediaObjectCounts() const {
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> publisher;
    {
        std::lock_guard lock(room_mutex_);
        publisher = publisher_pc_;
    }
    PublisherMediaObjectCounts result;
    auto* signaling = WebRTCManager::Instance().signaling_thread();
    if (!publisher || !signaling) return result;
    signaling->BlockingCall([&] {
        result.transceivers = publisher->GetTransceivers().size();
        for (const auto& sender : publisher->GetSenders()) {
            if (!sender) continue;
            if (sender->track()) ++result.senders_with_track;
            else ++result.senders_without_track;
        }
    });
    return result;
}

void Room::TransitionVideoSenderActivityLocked(
    PublishedVideoSenderActivity& activity,
    bool next_primary_active,
    bool next_backup_active,
    std::chrono::steady_clock::time_point now) noexcept {
    const bool was_dual = activity.primary_active && activity.backup_active;
    const bool now_dual = next_primary_active && next_backup_active;
    const bool was_backup = activity.backup_active;
    const bool was_regressed = !activity.primary_active && activity.backup_active;
    const bool now_regressed = !next_primary_active && next_backup_active;
    if (was_dual && !now_dual) {
        if (activity.dual_active_started_at != std::chrono::steady_clock::time_point{} &&
            now > activity.dual_active_started_at) {
            activity.dual_active_accumulated += now - activity.dual_active_started_at;
        }
        activity.dual_active_started_at = std::chrono::steady_clock::time_point{};
    } else if (!was_dual && now_dual) {
        activity.dual_active_started_at = now;
        ++activity.dual_active_transitions;
    }
    if (was_backup && !next_backup_active) {
        if (activity.backup_active_started_at != std::chrono::steady_clock::time_point{} &&
            now > activity.backup_active_started_at) {
            activity.backup_active_accumulated += now - activity.backup_active_started_at;
        }
        activity.backup_active_started_at = std::chrono::steady_clock::time_point{};
    } else if (!was_backup && next_backup_active) {
        activity.backup_active_started_at = now;
    }
    if (!was_regressed && now_regressed) {
        ++activity.regression_transitions;
    }
    activity.primary_active = next_primary_active;
    activity.backup_active = next_backup_active;
}

std::optional<LocalVideoBackupDiagnostics> Room::GetLocalVideoBackupDiagnostics(
    const std::string& track_sid) const {
    std::lock_guard lock(room_mutex_);
    const auto now = std::chrono::steady_clock::now();
    for (const auto& [_, entry] : published_video_sender_activity_) {
        if (entry.track_sid != track_sid) continue;
        LocalVideoBackupDiagnostics diag;
        diag.track_sid = entry.track_sid;
        diag.primary_codec = entry.primary_codec;
        diag.backup_codec = entry.backup_codec;
        diag.backup_policy = entry.backup_policy;
        diag.backup_hardware_preflighted = entry.backup_hardware_preflighted;
        diag.primary_active = entry.primary_active;
        diag.backup_active = entry.backup_active;
        diag.dual_active = entry.primary_active && entry.backup_active;
        diag.dual_active_transitions = entry.dual_active_transitions;
        diag.regression_transitions = entry.regression_transitions;
        auto dual_ns = entry.dual_active_accumulated;
        if (diag.dual_active &&
            entry.dual_active_started_at != std::chrono::steady_clock::time_point{} &&
            now > entry.dual_active_started_at) {
            dual_ns += now - entry.dual_active_started_at;
        }
        auto backup_ns = entry.backup_active_accumulated;
        if (diag.backup_active &&
            entry.backup_active_started_at != std::chrono::steady_clock::time_point{} &&
            now > entry.backup_active_started_at) {
            backup_ns += now - entry.backup_active_started_at;
        }
        diag.dual_active_duration_ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(dual_ns).count();
        diag.backup_active_duration_ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(backup_ns).count();
        return diag;
    }
    return std::nullopt;
}

void Room::SetVideoQualityCeiling(cohavora::core::VideoQualityCeiling ceiling) {
    uint64_t gen = 0;
    bool should_reconcile = false;
    {
        std::lock_guard lock(room_mutex_);
        if (video_quality_ceiling_ != ceiling) {
            video_quality_ceiling_ = ceiling;
            gen = session_generation_.load(std::memory_order_acquire);
            should_reconcile = gen != 0 && connection_state_ == ConnectionState::Connected;
        }
    }
    if (should_reconcile) {
        ScheduleVideoSendLayerReconcile(gen);
    }
}

cohavora::core::VideoQualityCeiling Room::video_quality_ceiling() const noexcept {
    std::lock_guard lock(room_mutex_);
    return video_quality_ceiling_;
}

void Room::SetVideoThermalPowerLevel(cohavora::core::VideoThermalPowerLevel level) {
    uint64_t gen = 0;
    bool should_reconcile = false;
    {
        std::lock_guard lock(room_mutex_);
        if (video_thermal_power_level_ != level) {
            video_thermal_power_level_ = level;
            gen = session_generation_.load(std::memory_order_acquire);
            should_reconcile = gen != 0 && connection_state_ == ConnectionState::Connected;
        }
    }
    if (should_reconcile) {
        ScheduleVideoSendLayerReconcile(gen);
    }
}

cohavora::core::VideoThermalPowerLevel Room::video_thermal_power_level() const noexcept {
    std::lock_guard lock(room_mutex_);
    return video_thermal_power_level_;
}

void Room::SetMaxConcurrentHardwareH264Sessions(int max_sessions) {
    const int clamped = std::max(1, max_sessions);
    uint64_t gen = 0;
    bool should_reconcile = false;
    {
        std::lock_guard lock(room_mutex_);
        if (max_concurrent_hw_h264_sessions_ != clamped) {
            max_concurrent_hw_h264_sessions_ = clamped;
            gen = session_generation_.load(std::memory_order_acquire);
            should_reconcile = gen != 0 && connection_state_ == ConnectionState::Connected;
        }
    }
    if (should_reconcile) {
        ScheduleVideoSendLayerReconcile(gen);
    }
}

int Room::max_concurrent_hardware_h264_sessions() const noexcept {
    std::lock_guard lock(room_mutex_);
    return max_concurrent_hw_h264_sessions_;
}

void Room::CancelVideoSendLayerHysteresisTimerLocked() {
    ++send_layer_hysteresis_seq_;
    send_layer_hysteresis_deadline_ = {};
    if (send_layer_hysteresis_timer_) {
        std::error_code ec;
        send_layer_hysteresis_timer_->cancel(ec);
        send_layer_hysteresis_timer_.reset();
    }
}

void Room::ScheduleVideoSendLayerReconcile(
    uint64_t expected_generation,
    std::chrono::milliseconds delay) {
    if (expected_generation == 0) return;
    if (delay.count() <= 0) {
        if (callback_gate_) {
            callback_gate_->Post([weak = weak_from_this(), expected_generation] {
                if (auto self = weak.lock()) {
                    self->ReconcilePublishedVideoSenderLayers(expected_generation, nullptr);
                }
            });
        }
        return;
    }
    std::shared_ptr<asio::steady_timer> timer;
    uint64_t seq = 0;
    const auto desired_deadline = std::chrono::steady_clock::now() + delay;
    {
        std::lock_guard lock(room_mutex_);
        if (!IsNativeGenerationCurrentLocked(expected_generation)) return;
        // Preserve an earlier pending recovery deadline for another track/controller.
        if (send_layer_hysteresis_timer_ &&
            send_layer_hysteresis_deadline_ != std::chrono::steady_clock::time_point{} &&
            send_layer_hysteresis_deadline_ <= desired_deadline) {
            return;
        }
        CancelVideoSendLayerHysteresisTimerLocked();
        timer = std::make_shared<asio::steady_timer>(executor_, desired_deadline);
        send_layer_hysteresis_timer_ = timer;
        send_layer_hysteresis_deadline_ = desired_deadline;
        seq = send_layer_hysteresis_seq_;
    }
    timer->async_wait([weak = weak_from_this(), expected_generation, seq](const asio::error_code& ec) {
        if (ec) return;
        auto self = weak.lock();
        if (!self || !self->callback_gate_) return;
        self->callback_gate_->Post([weak, expected_generation, seq] {
            auto room = weak.lock();
            if (!room) return;
            {
                std::lock_guard lock(room->room_mutex_);
                if (seq != room->send_layer_hysteresis_seq_ ||
                    !room->IsNativeGenerationCurrentLocked(expected_generation)) {
                    return;
                }
                room->send_layer_hysteresis_timer_.reset();
                room->send_layer_hysteresis_deadline_ = {};
            }
            room->ReconcilePublishedVideoSenderLayers(expected_generation, nullptr);
        });
    });
}

bool Room::IsBackupHwH264ActiveForBudgetLocked(
    const PublishedVideoSenderActivity& entry) {
    if (!entry.backup_hardware_h264) return false;
    if (entry.backup_policy == VideoBackupPolicy::Simulcast ||
        entry.backup_policy == VideoBackupPolicy::Regression ||
        entry.backup_active) {
        return true;
    }
    if (!entry.has_codec_sfu_map) {
        return entry.fallback_sfu_quality.has_update &&
            (entry.fallback_sfu_quality.low.value_or(false) ||
             entry.fallback_sfu_quality.medium.value_or(false) ||
             entry.fallback_sfu_quality.high.value_or(false));
    }
    std::string codec = entry.backup_codec;
    std::transform(codec.begin(), codec.end(), codec.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    const auto it = entry.codec_sfu_qualities.find(codec);
    if (it == entry.codec_sfu_qualities.end() || !it->second.has_update) {
        return false;
    }
    return it->second.low.value_or(false) ||
        it->second.medium.value_or(false) ||
        it->second.high.value_or(false);
}

void Room::ReconcilePublishedVideoSenderLayers(
    uint64_t expected_generation,
    const Track* filter_track) {
    struct TargetTrackSnapshot {
        const Track* track_ptr = nullptr;
        std::string track_sid;
        std::string rtc_track_id;
        uint64_t publication_epoch = 0;
        std::shared_ptr<TrackPublication> publication;
        std::shared_ptr<Track> local_track;
        webrtc::scoped_refptr<webrtc::MediaStreamTrackInterface> rtc_track;
        std::vector<std::string> owned_track_ids;
        VideoBackupPolicy backup_policy = VideoBackupPolicy::None;
        bool primary_hardware_h264 = false;
        bool backup_hardware_h264 = false;
        int hw_layer_cap = 3;
        int backup_hw_layer_cap = 3;
        bool has_codec_sfu_map = false;
        PublishedVideoSenderActivity::CodecSfuQualityState fallback_sfu_quality;
        std::unordered_map<std::string, PublishedVideoSenderActivity::CodecSfuQualityState>
            codec_sfu_qualities;
        cohavora::core::VideoSendLayerController primary_controller;
        cohavora::core::VideoSendLayerController backup_controller;
        bool saw_primary_sender = false;
        bool saw_backup_sender = false;
        bool primary_any_active = false;
        bool backup_any_active = false;
        bool primary_set_failed = false;
        bool backup_set_failed = false;
    };
    struct QualityUpdateResult {
        bool applied;
        int error_type;
        std::string active_summary;
    };
    struct ReconcileTaskState {
        std::weak_ptr<Room> weak_room;
        ExecutorCallbackGate::Ticket ticket;
        uint64_t expected_generation = 0;
        uint64_t reconcile_epoch = 0;
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pub_pc;
        cohavora::core::VideoQualityCeiling user_ceiling =
            cohavora::core::VideoQualityCeiling::High;
        cohavora::core::VideoThermalPowerLevel thermal_level =
            cohavora::core::VideoThermalPowerLevel::Normal;
        std::vector<TargetTrackSnapshot> snapshots;
        std::vector<QualityUpdateResult> results;
        std::int64_t min_recheck_ms = 0;

        ReconcileTaskState(std::weak_ptr<Room> room,
                           ExecutorCallbackGate::Ticket t)
            : weak_room(std::move(room))
            , ticket(std::move(t)) {}
    };

    const auto build_snapshots_locked = [this](
                                            const Track* target_filter,
                                            std::vector<TargetTrackSnapshot>& out_snaps) {
        out_snaps.clear();
        std::vector<cohavora::core::ConcurrentHwH264TrackDemand> hw_demands;
        for (const auto& [t_ptr, entry] : published_video_sender_activity_) {
            const std::string key = entry.track_sid.empty()
                ? std::to_string(reinterpret_cast<std::uintptr_t>(t_ptr))
                : entry.track_sid;
            if (entry.primary_hardware_h264) {
                hw_demands.push_back({
                    key,
                    entry.is_screen_share,
                    entry.primary_configured_layers,
                });
            }
            if (IsBackupHwH264ActiveForBudgetLocked(entry)) {
                hw_demands.push_back({
                    key + ":backup",
                    entry.is_screen_share,
                    std::max(1, entry.backup_configured_layers),
                });
            }
        }
        const auto hw_budget = cohavora::core::EvaluateConcurrentHwH264Budget(
            max_concurrent_hw_h264_sessions_, hw_demands, std::nullopt);
        std::unordered_map<std::string, int> hw_cap_by_key;
        for (const auto& [k, cap] : hw_budget.active_track_layer_caps) {
            hw_cap_by_key[k] = cap;
        }

        for (const auto& [t_ptr, entry] : published_video_sender_activity_) {
            if (target_filter != nullptr && t_ptr != target_filter) continue;
            auto pub = local_participant_->get_publication(entry.track_sid);
            auto local_track = pub ? pub->track() : nullptr;
            if (!local_track || local_track.get() != t_ptr || !local_track->rtc_track()) continue;
            TargetTrackSnapshot snap;
            snap.track_ptr = t_ptr;
            snap.track_sid = entry.track_sid;
            snap.rtc_track_id = local_track->rtc_track()->id();
            snap.publication_epoch = entry.publication_epoch;
            snap.publication = std::move(pub);
            snap.local_track = std::move(local_track);
            snap.rtc_track = snap.local_track->rtc_track();
            if (const auto ids_it = published_sender_track_ids_.find(t_ptr);
                ids_it != published_sender_track_ids_.end()) {
                snap.owned_track_ids = ids_it->second;
            }
            snap.backup_policy = entry.backup_policy;
            snap.primary_hardware_h264 = entry.primary_hardware_h264;
            snap.backup_hardware_h264 = entry.backup_hardware_h264;
            const std::string key = entry.track_sid.empty()
                ? std::to_string(reinterpret_cast<std::uintptr_t>(t_ptr))
                : entry.track_sid;
            if (const auto cap_it = hw_cap_by_key.find(key); cap_it != hw_cap_by_key.end()) {
                snap.hw_layer_cap = cap_it->second;
            }
            if (const auto bcap_it = hw_cap_by_key.find(key + ":backup");
                bcap_it != hw_cap_by_key.end()) {
                snap.backup_hw_layer_cap = bcap_it->second;
            }
            snap.has_codec_sfu_map = entry.has_codec_sfu_map;
            snap.fallback_sfu_quality = entry.fallback_sfu_quality;
            snap.codec_sfu_qualities = entry.codec_sfu_qualities;
            snap.primary_controller = entry.primary_layer_controller;
            snap.backup_controller = entry.backup_layer_controller;
            out_snaps.push_back(std::move(snap));
        }
    };

    if (!callback_gate_) return;
    auto ticket = callback_gate_->Enter("send_layer_reconcile");
    if (!ticket) return;

    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pub_pc;
    cohavora::core::VideoQualityCeiling user_ceiling = cohavora::core::VideoQualityCeiling::High;
    cohavora::core::VideoThermalPowerLevel thermal_level =
        cohavora::core::VideoThermalPowerLevel::Normal;
    uint64_t reconcile_epoch = 0;
    std::vector<TargetTrackSnapshot> snapshots;
    {
        std::lock_guard lock(room_mutex_);
        if (retired() ||
            !IsSignalGenerationCurrentLocked(expected_generation) ||
            !publisher_pc_ || !local_participant_) {
            return;
        }
        if (send_layer_reconcile_in_flight_) {
            send_layer_reconcile_dirty_ = true;
            send_layer_reconcile_generation_ = expected_generation;
            return;
        }
        pub_pc = publisher_pc_;
        user_ceiling = video_quality_ceiling_;
        thermal_level = video_thermal_power_level_;
        reconcile_epoch = send_layer_reconcile_epoch_;
        build_snapshots_locked(filter_track, snapshots);
        if (snapshots.empty() || !pub_pc) return;
        send_layer_reconcile_in_flight_ = true;
        send_layer_reconcile_dirty_ = false;
    }

    auto* signaling = WebRTCManager::Instance().signaling_thread();
    if (!signaling || signaling->IsQuitting()) {
        std::lock_guard lock(room_mutex_);
        send_layer_reconcile_in_flight_ = false;
        send_layer_reconcile_dirty_ = false;
        return;
    }

    auto* state = new ReconcileTaskState(weak_from_this(), std::move(ticket));
    state->expected_generation = expected_generation;
    state->reconcile_epoch = reconcile_epoch;
    state->pub_pc = std::move(pub_pc);
    state->user_ceiling = user_ceiling;
    state->thermal_level = thermal_level;
    state->snapshots = std::move(snapshots);

    auto execute_reconcile = [](ReconcileTaskState* raw_state) {
        std::unique_ptr<ReconcileTaskState> owned(raw_state);
        auto self = owned->weak_room.lock();
        if (!self) return;

        constexpr int kMaxInlinePasses = 8;
        bool yield_rerun = false;
        uint64_t next_gen = 0;

        try {
            for (int pass = 0; pass < kMaxInlinePasses; ++pass) {
                bool valid = false;
                {
                    std::lock_guard lock(self->room_mutex_);
                    valid = !self->retired() &&
                        self->send_layer_reconcile_epoch_ == owned->reconcile_epoch &&
                        self->IsSignalGenerationCurrentLocked(owned->expected_generation) &&
                        self->publisher_pc_ == owned->pub_pc;
                }
                owned->results.clear();
                owned->min_recheck_ms = 0;
                if (valid && owned->pub_pc) {
                    const auto now_tp = std::chrono::steady_clock::now();
                    const std::int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        now_tp.time_since_epoch()).count();
                    const auto senders = owned->pub_pc->GetSenders();
                    for (auto& snap : owned->snapshots) {
                        if (!snap.rtc_track ||
                            snap.rtc_track->kind() != webrtc::MediaStreamTrackInterface::kVideoKind) {
                            continue;
                        }
                        for (const auto& sender : senders) {
                            if (!sender || !sender->track()) continue;
                            const auto& sender_track = sender->track();
                            const bool is_primary_sender = (sender_track == snap.rtc_track);
                            const bool owns_sender = is_primary_sender ||
                                std::find(snap.owned_track_ids.begin(),
                                          snap.owned_track_ids.end(),
                                          sender_track->id()) != snap.owned_track_ids.end();
                            if (!owns_sender) continue;

                            webrtc::RtpParameters parameters = sender->GetParameters();
                            if (parameters.encodings.empty()) continue;

                            const auto record_sender_activity = [&](const webrtc::RtpParameters& params) {
                                const bool any_active = std::any_of(
                                    params.encodings.begin(), params.encodings.end(),
                                    [](const auto& enc) { return enc.active; });
                                if (is_primary_sender) {
                                    snap.saw_primary_sender = true;
                                    snap.primary_any_active |= any_active;
                                } else {
                                    snap.saw_backup_sender = true;
                                    snap.backup_any_active |= any_active;
                                }
                            };

                            const PublishedVideoSenderActivity::CodecSfuQualityState* sfu_state = nullptr;
                            if (snap.has_codec_sfu_map) {
                                if (!parameters.codecs.empty()) {
                                    std::string s_codec = parameters.codecs[0].name;
                                    std::transform(s_codec.begin(), s_codec.end(), s_codec.begin(),
                                                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                                    if (const auto it = snap.codec_sfu_qualities.find(s_codec);
                                        it != snap.codec_sfu_qualities.end()) {
                                        sfu_state = &it->second;
                                    }
                                }
                                if (!sfu_state) {
                                    // Do not activate or alter a sender whose codec was omitted by SFU.
                                    record_sender_activity(parameters);
                                    continue;
                                }
                            } else if (snap.fallback_sfu_quality.has_update) {
                                sfu_state = &snap.fallback_sfu_quality;
                            } else {
                                // Before the first SFU SubscribedQualityUpdate arrives, preserve the
                                // initial paused state required by PreferRegression / Regression.
                                const bool initially_paused_by_backup_policy =
                                    (!is_primary_sender && snap.backup_policy == VideoBackupPolicy::PreferRegression) ||
                                    (is_primary_sender && snap.backup_policy == VideoBackupPolicy::Regression);
                                if (initially_paused_by_backup_policy) {
                                    record_sender_activity(parameters);
                                    continue;
                                }
                            }

                            std::vector<cohavora::core::VideoEncodingSlot> slots;
                            slots.reserve(parameters.encodings.size());
                            bool low_cur = true, med_cur = true, high_cur = true;
                            for (const auto& enc : parameters.encodings) {
                                cohavora::core::VideoEncodingSlot slot;
                                slot.rid = enc.rid;
                                if (enc.scalability_mode.has_value()) {
                                    slot.scalability_mode = *enc.scalability_mode;
                                }
                                slot.current_active = enc.active;
                                slots.push_back(std::move(slot));
                                if (enc.rid.empty() || enc.rid == "q") low_cur = enc.active;
                                else if (enc.rid == "h") med_cur = enc.active;
                                else high_cur = enc.active;
                            }

                            cohavora::core::VideoSendLayerInputs inputs;
                            inputs.user_ceiling = owned->user_ceiling;
                            inputs.thermal_level = owned->thermal_level;
                            inputs.is_hardware_encoder = is_primary_sender
                                ? snap.primary_hardware_h264
                                : snap.backup_hardware_h264;
                            inputs.max_active_hardware_layers = !inputs.is_hardware_encoder
                                ? 3
                                : (is_primary_sender ? snap.hw_layer_cap : snap.backup_hw_layer_cap);
                            if (sfu_state && sfu_state->has_update) {
                                inputs.has_sfu_subscription = true;
                                if (parameters.encodings.size() == 1) {
                                    inputs.sfu_low_enabled = sfu_state->low.value_or(false);
                                    inputs.sfu_medium_enabled = sfu_state->medium.value_or(false);
                                    inputs.sfu_high_enabled = sfu_state->high.value_or(false);
                                } else {
                                    inputs.sfu_low_enabled = sfu_state->low.value_or(low_cur);
                                    inputs.sfu_medium_enabled = sfu_state->medium.value_or(med_cur);
                                    inputs.sfu_high_enabled = sfu_state->high.value_or(high_cur);
                                }
                            }

                            auto& controller = is_primary_sender ? snap.primary_controller : snap.backup_controller;
                            const auto decision = controller.Evaluate(now_ms, slots, inputs);
                            if (decision.next_recheck_after_ms > 0) {
                                owned->min_recheck_ms = owned->min_recheck_ms == 0
                                    ? decision.next_recheck_after_ms
                                    : std::min(owned->min_recheck_ms, decision.next_recheck_after_ms);
                            }
                            if (!decision.changed) {
                                record_sender_activity(parameters);
                                continue;
                            }

                            for (std::size_t i = 0; i < parameters.encodings.size() && i < decision.target_active.size(); ++i) {
                                parameters.encodings[i].active = decision.target_active[i];
                            }
                            std::string active_summary;
                            for (const auto& enc : parameters.encodings) {
                                active_summary += (enc.rid.empty() ? "single" : enc.rid) + ":" + (enc.active ? "ON " : "OFF ");
                            }
                            const auto status = sender->SetParameters(parameters);
                            if (!status.ok()) {
                                if (is_primary_sender) snap.primary_set_failed = true;
                                else snap.backup_set_failed = true;
                            }
                            record_sender_activity(status.ok() ? parameters : sender->GetParameters());
                            owned->results.push_back({status.ok(), static_cast<int>(status.type()), std::move(active_summary)});
                        }
                    }
                }

                // Release native WebRTC refs on the signaling thread before taking room_mutex_.
                owned->pub_pc = nullptr;
                for (auto& snap : owned->snapshots) {
                    snap.rtc_track = nullptr;
                }

                const auto commit_now = std::chrono::steady_clock::now();
                std::shared_ptr<telemetry::SessionTelemetry> telemetry_owner;
                struct TelemetryEmit {
                    std::string rtc_track_id;
                    uint64_t pub_epoch = 0;
                    bool next_primary = false;
                    bool next_backup = false;
                };
                std::vector<TelemetryEmit> telemetry_updates;
                std::vector<QualityUpdateResult> results_to_log;
                const std::int64_t min_recheck_ms = owned->min_recheck_ms;
                const uint64_t pass_generation = owned->expected_generation;
                bool commit_valid = false;
                bool continue_inline = false;
                {
                    std::lock_guard lock(self->room_mutex_);
                    const bool epoch_current =
                        (self->send_layer_reconcile_epoch_ == owned->reconcile_epoch);
                    commit_valid = valid && epoch_current &&
                        !self->retired() &&
                        self->IsSignalGenerationCurrentLocked(owned->expected_generation);
                    if (commit_valid) {
                        telemetry_owner = self->session_telemetry_.lock();
                        for (const auto& snap : owned->snapshots) {
                            const auto act_it =
                                self->published_video_sender_activity_.find(snap.track_ptr);
                            if (act_it == self->published_video_sender_activity_.end()) continue;
                            if (act_it->second.publication_epoch != snap.publication_epoch) continue;
                            if (act_it->second.track_sid != snap.track_sid) continue;
                            if (!self->local_participant_) continue;
                            const auto current_pub =
                                self->local_participant_->get_publication(snap.track_sid);
                            if (current_pub != snap.publication || !current_pub ||
                                current_pub->track() != snap.local_track) {
                                continue;
                            }
                            if (!snap.primary_set_failed) {
                                act_it->second.primary_layer_controller = snap.primary_controller;
                            }
                            if (!snap.backup_set_failed) {
                                act_it->second.backup_layer_controller = snap.backup_controller;
                            }
                            if (snap.saw_primary_sender || snap.saw_backup_sender) {
                                const bool next_primary = snap.saw_primary_sender
                                    ? snap.primary_any_active : act_it->second.primary_active;
                                const bool next_backup = snap.saw_backup_sender
                                    ? snap.backup_any_active : act_it->second.backup_active;
                                TransitionVideoSenderActivityLocked(
                                    act_it->second, next_primary, next_backup, commit_now);
                                if (telemetry_owner && snap.publication_epoch != 0 &&
                                    !snap.rtc_track_id.empty()) {
                                    telemetry_updates.push_back({
                                        snap.rtc_track_id,
                                        snap.publication_epoch,
                                        next_primary,
                                        next_backup,
                                    });
                                }
                            }
                        }
                        results_to_log.swap(owned->results);
                    }

                    if (self->send_layer_reconcile_dirty_) {
                        const uint64_t dirty_gen = self->send_layer_reconcile_generation_;
                        self->send_layer_reconcile_dirty_ = false;
                        self->send_layer_reconcile_generation_ = 0;
                        if (!self->retired() &&
                            self->IsSignalGenerationCurrentLocked(dirty_gen) &&
                            self->publisher_pc_ && self->local_participant_) {
                            if (pass + 1 < kMaxInlinePasses) {
                                std::vector<TargetTrackSnapshot> next_snaps;
                                std::vector<cohavora::core::ConcurrentHwH264TrackDemand> hw_demands;
                                for (const auto& [t_ptr, entry] : self->published_video_sender_activity_) {
                                    const std::string key = entry.track_sid.empty()
                                        ? std::to_string(reinterpret_cast<std::uintptr_t>(t_ptr))
                                        : entry.track_sid;
                                    if (entry.primary_hardware_h264) {
                                        hw_demands.push_back({key, entry.is_screen_share, entry.primary_configured_layers});
                                    }
                                    if (IsBackupHwH264ActiveForBudgetLocked(entry)) {
                                        hw_demands.push_back({key + ":backup", entry.is_screen_share, std::max(1, entry.backup_configured_layers)});
                                    }
                                }
                                const auto hw_budget = cohavora::core::EvaluateConcurrentHwH264Budget(
                                    self->max_concurrent_hw_h264_sessions_, hw_demands, std::nullopt);
                                std::unordered_map<std::string, int> hw_cap_by_key;
                                for (const auto& [k, cap] : hw_budget.active_track_layer_caps) {
                                    hw_cap_by_key[k] = cap;
                                }
                                for (const auto& [t_ptr, entry] : self->published_video_sender_activity_) {
                                    auto pub = self->local_participant_->get_publication(entry.track_sid);
                                    auto local_track = pub ? pub->track() : nullptr;
                                    if (!local_track || local_track.get() != t_ptr || !local_track->rtc_track()) continue;
                                    TargetTrackSnapshot snap;
                                    snap.track_ptr = t_ptr;
                                    snap.track_sid = entry.track_sid;
                                    snap.rtc_track_id = local_track->rtc_track()->id();
                                    snap.publication_epoch = entry.publication_epoch;
                                    snap.publication = std::move(pub);
                                    snap.local_track = std::move(local_track);
                                    snap.rtc_track = snap.local_track->rtc_track();
                                    if (const auto ids_it = self->published_sender_track_ids_.find(t_ptr);
                                        ids_it != self->published_sender_track_ids_.end()) {
                                        snap.owned_track_ids = ids_it->second;
                                    }
                                    snap.backup_policy = entry.backup_policy;
                                    snap.primary_hardware_h264 = entry.primary_hardware_h264;
                                    snap.backup_hardware_h264 = entry.backup_hardware_h264;
                                    const std::string key = entry.track_sid.empty()
                                        ? std::to_string(reinterpret_cast<std::uintptr_t>(t_ptr))
                                        : entry.track_sid;
                                    if (const auto cap_it = hw_cap_by_key.find(key); cap_it != hw_cap_by_key.end()) {
                                        snap.hw_layer_cap = cap_it->second;
                                    }
                                    if (const auto bcap_it = hw_cap_by_key.find(key + ":backup");
                                        bcap_it != hw_cap_by_key.end()) {
                                        snap.backup_hw_layer_cap = bcap_it->second;
                                    }
                                    snap.has_codec_sfu_map = entry.has_codec_sfu_map;
                                    snap.fallback_sfu_quality = entry.fallback_sfu_quality;
                                    snap.codec_sfu_qualities = entry.codec_sfu_qualities;
                                    snap.primary_controller = entry.primary_layer_controller;
                                    snap.backup_controller = entry.backup_layer_controller;
                                    next_snaps.push_back(std::move(snap));
                                }
                                if (!next_snaps.empty()) {
                                    owned->expected_generation = dirty_gen;
                                    owned->reconcile_epoch = self->send_layer_reconcile_epoch_;
                                    owned->pub_pc = self->publisher_pc_;
                                    owned->user_ceiling = self->video_quality_ceiling_;
                                    owned->thermal_level = self->video_thermal_power_level_;
                                    owned->snapshots = std::move(next_snaps);
                                    continue_inline = true;
                                } else {
                                    self->send_layer_reconcile_in_flight_ = false;
                                }
                            } else {
                                self->send_layer_reconcile_in_flight_ = false;
                                next_gen = dirty_gen;
                                yield_rerun = true;
                            }
                        } else {
                            self->send_layer_reconcile_in_flight_ = false;
                        }
                    } else {
                        self->send_layer_reconcile_in_flight_ = false;
                    }
                }

                if (commit_valid) {
                    for (const auto& u : telemetry_updates) {
                        telemetry_owner->RecordLocalVideoSenderActivity(
                            LocalPublishTelemetryKey(u.rtc_track_id),
                            pass_generation,
                            u.pub_epoch,
                            u.next_primary,
                            u.next_backup,
                            commit_now);
                    }
                    for (const auto& result : results_to_log) {
                        if (result.applied) {
                            self->Log("DYNACAST", "LAYER_UPDATE",
                                      "Unified send-layer adjustment applied [" + result.active_summary + "]");
                        } else {
                            self->Log("DYNACAST", "LAYER_UPDATE_FAILED",
                                      "Dynacast adjustment failed: code=" +
                                          std::to_string(result.error_type) + ", detail=[omitted]");
                        }
                    }
                    if (min_recheck_ms > 0) {
                        self->ScheduleVideoSendLayerReconcile(
                            pass_generation,
                            std::chrono::milliseconds(min_recheck_ms + 25));
                    }
                }
                if (!continue_inline) break;
            }
        } catch (...) {
            std::lock_guard lock(self->room_mutex_);
            self->send_layer_reconcile_in_flight_ = false;
            self->send_layer_reconcile_dirty_ = false;
            self->send_layer_reconcile_generation_ = 0;
        }

        // Release native WebRTC refs on the signaling thread before destroying owned.
        owned->pub_pc = nullptr;
        for (auto& snap : owned->snapshots) {
            snap.rtc_track = nullptr;
        }
        if (yield_rerun) {
            self->ReconcilePublishedVideoSenderLayers(next_gen, nullptr);
        }
    };

    if (signaling->IsCurrent()) {
        execute_reconcile(state);
    } else {
        // Keep the WebRTC PostTask closure trivially destructible (raw pointer)
        // across the static-CRT boundary; execute_reconcile takes ownership.
        signaling->PostTask([state, execute_reconcile]() {
            execute_reconcile(state);
        });
    }
}
// for ICE. Pin the native object, then reconcile concurrent changes after each call.
void Room::ApplyRemoteOutput(const OutputBinding& binding, bool apply_volume) {
    const auto& [track, native] = binding;
    const auto& bound_track = track;
    const auto desired = [&bound_track] {
        return !bound_track->muted() && !bound_track->playout_muted() && bound_track->volume() > 0.001;
    };
    std::unique_lock lock(room_mutex_);
    while (track->rtc_track() == native) {
        if (apply_volume) {
            const double volume = track->volume();
            lock.unlock();
            static_cast<webrtc::AudioTrackInterface*>(native.get())->SetVolume(volume);
            lock.lock();
            if (track->rtc_track() != native) return;
            if (track->volume() < volume || track->volume() > volume) continue;
            apply_volume = false;
        }
        const bool enabled = desired();
        lock.unlock();
        native->set_enabled(enabled);
        lock.lock();
        if (desired() == enabled) return;
    }
}

void Room::SetParticipantVolume(const std::string& identity_or_sid, double volume) {
    std::vector<OutputBinding> bindings;
    std::string changed_identity;
    std::vector<std::pair<std::shared_ptr<Participant>,
                          std::shared_ptr<TrackPublication>>> changed;
    {
        std::lock_guard lock(room_mutex_);
        for (auto& [sid, p] : remote_participants_) {
            if (p->identity() == identity_or_sid || p->sid() == identity_or_sid) {
                for (auto& [tsid, pub] : p->tracks()) {
                    if (auto track = pub ? pub->track() : nullptr; track && track->kind() == TrackKind::Audio) {
                        if (std::fabs(track->volume_ - volume) < 1e-6) {
                            continue;
                        }
                        track->volume_ = volume;
                        if (auto native = track->rtc_track()) {
                            bindings.push_back({track, std::move(native)});
                        }
                        changed_identity = p->identity();
                        changed.emplace_back(p, pub);
                    }
                }
            }
        }
        if (volume <= 0.001 && !changed.empty()) {
            for (const auto& sink : remote_track_sinks_) {
                const auto& member = sink.track_key.participant;
                if (sink.media_binding && sink.media_binding->camera_feedback &&
                    (member.sid == identity_or_sid || member.identity == identity_or_sid))
                    sink.media_binding->camera_feedback->SilencePlayout();
            }
        }
    }
    if (bindings.empty() && changed.empty()) {
        return;
    }
    for (const auto& binding : bindings) ApplyRemoteOutput(binding, true);
    if (const auto telemetry_owner = session_telemetry_.lock()) {
        for (const auto& [participant, publication] : changed) {
            const auto snapshot = publication->SnapshotState();
            SetRemoteMediaExpected(
                telemetry_owner, TrackKind::Audio,
                participant->sid(), publication->sid(),
                IsRemoteMediaExpected(
                    snapshot, IsRemotePublicationSubscribed(publication)),
                volume > 0.001
                    ? telemetry::MediaExpectationReason::VolumeAudible
                    : telemetry::MediaExpectationReason::VolumeZero);
        }
    }
    if (!changed_identity.empty()) {
        Log("MEDIA", "VOLUME_SET", "Set remote participant volume to " +
            std::to_string(static_cast<int>(volume * 100)) + "%");
    }
}

void Room::SetParticipantMuted(const std::string& identity_or_sid, bool muted) {
    std::vector<OutputBinding> bindings;
    std::string changed_identity;
    std::vector<std::pair<std::shared_ptr<Participant>,
                          std::shared_ptr<TrackPublication>>> changed;
    {
        std::lock_guard lock(room_mutex_);
        for (auto& [sid, p] : remote_participants_) {
            if (p->identity() == identity_or_sid || p->sid() == identity_or_sid) {
                for (auto& [tsid, pub] : p->tracks()) {
                    if (auto track = pub ? pub->track() : nullptr; track && track->kind() == TrackKind::Audio) {
                        if (track->playout_muted_.load(std::memory_order_relaxed) == muted) {
                            continue;
                        }
                        track->playout_muted_.store(muted, std::memory_order_relaxed);
                        if (auto native = track->rtc_track()) {
                            bindings.push_back({track, std::move(native)});
                        }
                        changed_identity = p->identity();
                        changed.emplace_back(p, pub);
                    }
                }
            }
        }
    }
    if (bindings.empty() && changed.empty()) {
        return;
    }
    for (const auto& binding : bindings) ApplyRemoteOutput(binding, false);
    if (const auto telemetry_owner = session_telemetry_.lock()) {
        for (const auto& [participant, publication] : changed) {
            const auto snapshot = publication->SnapshotState();
            SetRemoteMediaExpected(
                telemetry_owner, TrackKind::Audio,
                participant->sid(), publication->sid(),
                IsRemoteMediaExpected(
                    snapshot, IsRemotePublicationSubscribed(publication)),
                muted ? telemetry::MediaExpectationReason::Muted
                      : telemetry::MediaExpectationReason::Unmuted);
        }
    }
    if (!changed_identity.empty()) {
        Log("MEDIA", "MUTE_SET", "Set remote participant local mute=" +
            std::string(muted ? "true" : "false"));
    }
}

void Room::SetAudioOutputMuted(bool muted) {
    std::vector<OutputBinding> bindings;
    std::vector<std::pair<std::shared_ptr<Participant>,
                          std::shared_ptr<TrackPublication>>> changed;
    bool state_changed = false;
    {
        std::lock_guard lock(room_mutex_);
        state_changed = (audio_output_muted_ != muted);
        audio_output_muted_ = muted;
        for (auto& [sid, p] : remote_participants_) {
            for (auto& [tsid, pub] : p->tracks()) {
                if (auto track = pub ? pub->track() : nullptr; track && track->kind() == TrackKind::Audio) {
                    if (track->output_muted_.load(std::memory_order_relaxed) == muted) {
                        continue;
                    }
                    track->output_muted_.store(muted, std::memory_order_relaxed);
                    if (auto native = track->rtc_track()) {
                        bindings.push_back({track, std::move(native)});
                    }
                    changed.emplace_back(p, pub);
                }
            }
        }
    }
    if (!state_changed && bindings.empty() && changed.empty()) {
        return;
    }
    for (const auto& binding : bindings) ApplyRemoteOutput(binding, false);
    if (const auto telemetry_owner = session_telemetry_.lock()) {
        for (const auto& [participant, publication] : changed) {
            const auto snapshot = publication->SnapshotState();
            SetRemoteMediaExpected(
                telemetry_owner, TrackKind::Audio,
                participant->sid(), publication->sid(),
                IsRemoteMediaExpected(
                    snapshot, IsRemotePublicationSubscribed(publication)),
                muted ? telemetry::MediaExpectationReason::OutputMuted
                      : telemetry::MediaExpectationReason::OutputUnmuted);
        }
    }
    Log("MEDIA", "SPEAKER_MUTE", "Set room audio output mute=" + std::string(muted ? "true" : "false"));
}

bool Room::IsAudioOutputMuted() const {
    std::lock_guard lock(room_mutex_);
    return audio_output_muted_;
}

void Room::SimulateScenario(SimulateScenarioType scenario) {
    auto operation_admission = callback_gate_->Enter();
    if (!operation_admission) return;
    auto self = shared_from_this();
    livekit::safe_co_spawn(executor_, [self, scenario]() -> asio::awaitable<void> {
        co_await self->SimulateScenarioAsync(scenario);
    });
}

asio::awaitable<void> Room::SimulateScenarioAsync(SimulateScenarioType scenario) {
    auto operation_admission = AdmitOperation(OperationKind::SendData, "SimulateScenarioAsync");
    std::shared_ptr<SignalClient> signal;
    std::shared_ptr<LocalParticipant> local;
    std::shared_ptr<E2eeManager> e2ee;
    {
        std::lock_guard lock(room_mutex_);
        signal = signal_client_;
        local = local_participant_;
        e2ee = e2ee_manager_;
    }

    switch (scenario) {
    case SimulateScenarioType::SignalReconnect: {
        Log("SIMULATE", "SIGNAL_RECONNECT", "Disconnecting signaling to simulate soft reconnect / resume");
        HandleSignalEvent(SignalEvent{SignalEvent::Close, nullptr, "simulated signal reconnect"});
        break;
    }
    case SimulateScenarioType::FullReconnect: {
        Log("SIMULATE", "FULL_RECONNECT", "Simulating hard reconnect / full restart");
        {
            std::lock_guard lock(room_mutex_);
            if (connection_state_ == ConnectionState::Connected && !reconnect_disabled_) {
                full_reconnect_requested_ = true;
            }
        }
        if (signal) {
            proto::SignalRequest req;
            auto* sim = req.mutable_simulate();
            sim->set_leave_request_full_reconnect(true);
            try {
                co_await signal->SendAsync(req);
            } catch (...) {
                Log("WARNING", "SIMULATE_SEND_FAILED",
                    secure_log::ExceptionSummary("simulate_full_reconnect"));
            }
        }
        HandleSignalEvent(SignalEvent{SignalEvent::Close, nullptr, "simulated full reconnect"});
        break;
    }
    case SimulateScenarioType::SpeakerUpdate: {
        Log("SIMULATE", "SPEAKER_UPDATE", "Sending SimulateScenario.speaker_update = 3");
        if (signal) {
            proto::SignalRequest req;
            auto* sim = req.mutable_simulate();
            sim->set_speaker_update(3);
            signal->Send(req);
        }
        break;
    }
    case SimulateScenarioType::NodeFailure: {
        Log("SIMULATE", "NODE_FAILURE", "Sending SimulateScenario.node_failure = true");
        if (signal) {
            proto::SignalRequest req;
            auto* sim = req.mutable_simulate();
            sim->set_node_failure(true);
            signal->Send(req);
        }
        break;
    }
    case SimulateScenarioType::Migration: {
        Log("SIMULATE", "MIGRATION", "Sending SimulateScenario.migration = true");
        if (signal) {
            proto::SignalRequest req;
            auto* sim = req.mutable_simulate();
            sim->set_migration(true);
            signal->Send(req);
        }
        break;
    }
    case SimulateScenarioType::ServerLeave: {
        Log("SIMULATE", "SERVER_LEAVE", "Sending SimulateScenario.server_leave = true");
        if (signal) {
            proto::SignalRequest req;
            auto* sim = req.mutable_simulate();
            sim->set_server_leave(true);
            signal->Send(req);
        }
        break;
    }
    case SimulateScenarioType::SwitchCandidate: {
        Log("SIMULATE", "SWITCH_CANDIDATE", "Sending SimulateScenario.switch_candidate_protocol = TCP");
        if (signal) {
            proto::SignalRequest req;
            auto* sim = req.mutable_simulate();
            sim->set_switch_candidate_protocol(proto::CandidateProtocol::TCP);
            signal->Send(req);
        }
        break;
    }
    case SimulateScenarioType::E2eeKeyRatchet: {
        Log("SIMULATE", "E2EE_RATCHET", "Triggering E2EE key ratchet");
        if (e2ee) {
            e2ee->RatchetKey();
            Log("SIMULATE", "E2EE_RATCHET", "E2EE key ratcheted");
        } else {
            Log("SIMULATE", "E2EE_RATCHET", "E2EE manager is disabled; ignoring key ratchet");
        }
        break;
    }
    case SimulateScenarioType::ParticipantName: {
        std::string new_name = "Simulated " + std::to_string(std::chrono::system_clock::now().time_since_epoch().count() % 10000);
        Log("SIMULATE", "PARTICIPANT_NAME", "Simulating local participant rename: " + new_name);
        if (local) {
            local->set_name(new_name);
            if (signal) {
                proto::SignalRequest req;
                auto* meta = req.mutable_update_metadata();
                meta->set_name(new_name);
                signal->Send(req);
            }
        }
        break;
    }
    case SimulateScenarioType::ParticipantMetadata: {
        std::string new_meta = "{\"simulated\":true,\"ts\":" + std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count()) + "}";
        Log("SIMULATE", "PARTICIPANT_METADATA", "Simulating local participant metadata update: " + new_meta);
        if (local) {
            local->set_metadata(new_meta);
            if (signal) {
                proto::SignalRequest req;
                auto* meta = req.mutable_update_metadata();
                meta->set_metadata(new_meta);
                signal->Send(req);
            }
        }
        break;
    }
    case SimulateScenarioType::Clear: {
        Log("SIMULATE", "CLEAR", "Sending SimulateScenario.subscriber_bandwidth = 0 to clear bandwidth restrictions");
        if (signal) {
            proto::SignalRequest req;
            auto* sim = req.mutable_simulate();
            sim->set_subscriber_bandwidth(0);
            signal->Send(req);
        }
        break;
    }
    }
    co_return;
}


} // namespace livekit
