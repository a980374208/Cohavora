// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "../telemetry/live_resources.h"

#include <string>
#include <memory>
#include <cstdint>
#include <cstddef>
#include <map>
#include <set>
#include <unordered_map>
#include <vector>
#include <deque>
#include <mutex>
#include <chrono>
#include <array>
#include <atomic>
#include <functional>
#include <optional>
#include <tuple>
#include <asio.hpp>
#include "executor_lifetime.h"
#include "signal_client.h"
#include "participant.h"
#include "participant_event.h"
#include "video_demand_types.h"
#include "video_send_layer_controller.h"
#include "crash_handler.h"
#include "safe_spawn.h"
#include "chat_message.h"
#include "rpc_types.h"
#include "frame_cryptor.h"
#include "data_stream_assembler.h"
#include "data_stream.h"
#include "data_track.h"
#include "data_track/dtp_packet.h"
#include "operation.h"
#include "screen_share_quality.h"
#include "telemetry/diagnostic_event.h"
#include "telemetry/pipeline_latency.h"
#include "telemetry/sdp_negotiation_trace.h"
#include "telemetry/received_frame_diagnostic.h"
#include "livekit_rtc.pb.h"
#include "livekit_models.pb.h"
#include "api/peer_connection_interface.h"
#include "api/data_channel_interface.h"

namespace livekit {

namespace telemetry {
class SessionTelemetry;
struct VideoActivityProbe;
struct AudioActivityProbe;
struct RenderActivityProbe;
struct FrameTraceConfig;
struct FramePresentationReport;
enum class OperationOutcome;
}

namespace render {
class RenderSubmitObserver;
class RemoteVideoFramePipeline;
}

struct RoomStatsReport;
class LocalVideoTrack;
class RemoteTrackPublication;
struct RemotePublicationControlRequest;
class SubscriptionTelemetryOperation;
enum class RemotePublicationControlDispatch;

struct SenderNegotiationReadback {
    std::string negotiated_codec;
    std::string negotiated_scalability_mode;
    bool dd_offered = false;
    bool dd_negotiated = false;
    bool vla_offered = false;
    bool vla_negotiated = false;
};

struct PublishedSenderBundle {
    webrtc::scoped_refptr<webrtc::RtpSenderInterface> primary;
    std::vector<webrtc::scoped_refptr<webrtc::RtpSenderInterface>> senders;
    std::vector<std::string> scalability_modes;
    std::vector<std::string> expected_codecs;
    std::vector<std::string> track_ids;
    std::vector<std::function<void()>> retire_cryptors;
    std::optional<DegradationPreference> degradation_preference;
    bool screen_share = false;
    bool require_av1_svc_dd = true;

    bool empty() const { return senders.empty(); }
};

struct PublisherMediaObjectCounts {
    std::size_t transceivers = 0;
    std::size_t senders_with_track = 0;
    std::size_t senders_without_track = 0;
};

enum class ConnectionState {
    Disconnected,
    Connecting,
    Connected,
    Reconnecting
};

// Snapshot of the server's room state. This is intentionally a native value
// type instead of a protobuf message so callers do not depend on signaling
// generated headers or retain mutable protocol state.
struct RoomInfo {
    std::string sid;
    std::string name;
    std::string metadata;
    uint32_t empty_timeout = 0;
    uint32_t departure_timeout = 0;
    uint32_t max_participants = 0;
    int64_t creation_time_ms = 0;
    uint32_t num_participants = 0;
    uint32_t num_publishers = 0;
    bool active_recording = false;

    bool operator==(const RoomInfo& other) const {
        return sid == other.sid &&
            name == other.name &&
            metadata == other.metadata &&
            empty_timeout == other.empty_timeout &&
            departure_timeout == other.departure_timeout &&
            max_participants == other.max_participants &&
            creation_time_ms == other.creation_time_ms &&
            num_participants == other.num_participants &&
            num_publishers == other.num_publishers &&
            active_recording == other.active_recording;
    }

    bool operator!=(const RoomInfo& other) const { return !(*this == other); }
};

struct TrackSubscriptionPermission {
    std::string participant_sid;
    std::string track_sid;
    bool allowed = true;
};

enum class SimulateScenarioType {
    SignalReconnect,
    FullReconnect,
    SpeakerUpdate,
    NodeFailure,
    Migration,
    ServerLeave,
    SwitchCandidate,
    E2eeKeyRatchet,
    ParticipantName,
    ParticipantMetadata,
    Clear,
};

// Immutable notification data; native sender ids and publication SIDs are distinct.
struct MediaEncryptionEvent {
    std::string participant_identity;
    std::string track_sid;
    std::string native_track_id;
    uint64_t generation = 0;
    bool receiving = false;
    bool video = false;
    EncryptionState state = EncryptionState::NEW;
};

class RoomListener {
public:
    virtual ~RoomListener() = default;

    virtual void OnConnected() {}
    virtual void OnDisconnected(RoomDisconnectReason, const std::string&) {}
    virtual void OnReconnecting() {}
    virtual void OnReconnected() {}
    virtual void OnConnectionStateChanged(ConnectionState state) {
        (void)state;
    }
    virtual void OnRoomEos() {}

    virtual void OnRoomMetadataChanged(const RoomInfo& room,
                                       const std::string& old_metadata,
                                       const std::string& new_metadata) {}
    virtual void OnRoomSidChanged(const std::string& sid) {
        (void)sid;
    }
    virtual void OnRoomUpdated(const RoomInfo& room) {}
    virtual void OnRoomMoved(const RoomInfo& room, const std::string& token) {
        (void)room;
        (void)token;
    }
    virtual void OnTokenRefreshed(const std::string& token) {
        (void)token;
    }

    virtual void OnParticipantConnected(std::shared_ptr<RemoteParticipant> participant) {}
    virtual void OnParticipantDisconnected(std::shared_ptr<RemoteParticipant> participant) {}
    virtual void OnParticipantAttributesChanged(const std::map<std::string, std::string>& changed_attributes, std::shared_ptr<Participant> participant) {}
    virtual void OnParticipantPermissionsChanged(const ParticipantPermission& old_permission, const ParticipantPermission& new_permission, std::shared_ptr<Participant> participant) {}
    virtual void OnParticipantMetadataChanged(std::shared_ptr<Participant> participant, const std::string& old_metadata, const std::string& new_metadata) {}
    virtual void OnParticipantNameChanged(std::shared_ptr<Participant> participant,
                                          const std::string& old_name,
                                          const std::string& new_name) {
        (void)participant;
        (void)old_name;
        (void)new_name;
    }

    virtual void OnTrackPublished(std::shared_ptr<RemoteParticipant> participant, std::shared_ptr<TrackPublication> publication) {}
    virtual void OnTrackUnpublished(std::shared_ptr<RemoteParticipant> participant, std::shared_ptr<TrackPublication> publication) {}
    virtual void OnLocalTrackPublished(std::shared_ptr<TrackPublication> publication) {
        (void)publication;
    }
    virtual void OnLocalTrackUnpublished(std::shared_ptr<TrackPublication> publication) {}
    virtual void OnLocalTrackSubscribed(std::shared_ptr<TrackPublication> publication) {
        (void)publication;
    }
    virtual void OnTrackSubscribed(std::shared_ptr<Track> track, std::shared_ptr<TrackPublication> publication, std::shared_ptr<RemoteParticipant> participant) {}
    virtual void OnTrackUnsubscribed(std::shared_ptr<Track> track, std::shared_ptr<TrackPublication> publication, std::shared_ptr<RemoteParticipant> participant) {}
    virtual void OnTrackMuted(std::shared_ptr<Participant> participant, std::shared_ptr<TrackPublication> publication, bool muted) {}
    virtual void OnTrackStreamStateChanged(std::shared_ptr<Participant> participant,
                                           std::shared_ptr<TrackPublication> publication,
                                           TrackPublication::StreamState state) {}
    virtual void OnTrackSubscriptionFailed(
        const std::string& track_sid,
        TrackPublication::SubscriptionError error,
        std::shared_ptr<RemoteParticipant> participant,
        std::shared_ptr<TrackPublication> publication) {
        (void)track_sid;
        (void)error;
        (void)participant;
        (void)publication;
    }

    virtual void OnTrackSubscriptionPermissionChanged(
        const TrackSubscriptionPermission& permission,
        std::shared_ptr<Participant> participant,
        std::shared_ptr<TrackPublication> publication) {}

    virtual void OnConnectionQualityChanged(std::shared_ptr<Participant> participant,
                                            ConnectionQuality quality,
                                            float score) {}

    virtual void OnLocalTrackRepublished(const std::string& previous_sid, std::shared_ptr<TrackPublication> publication) {}

    virtual void OnDataReceived(const std::vector<uint8_t>& payload, std::shared_ptr<RemoteParticipant> participant, const std::string& topic) {}
    virtual void OnChatMessage(const ChatMessage& message, std::shared_ptr<Participant> participant) {}
    virtual void OnDataChannelBufferedAmountLowThresholdChanged(uint64_t amount, bool reliable) {}
    virtual void OnTextStreamOpened(std::shared_ptr<TextStreamReader> reader, std::shared_ptr<Participant> participant) {}
    virtual void OnByteStreamOpened(std::shared_ptr<ByteStreamReader> reader, std::shared_ptr<Participant> participant) {}
    virtual void OnDataTrackPublished(std::shared_ptr<RemoteParticipant> participant,
                                      std::shared_ptr<RemoteDataTrack> track) {
        (void)participant;
        (void)track;
    }
    virtual void OnDataTrackUnpublished(std::shared_ptr<RemoteParticipant> participant,
                                        const std::string& sid) {
        (void)participant;
        (void)sid;
    }
    virtual void OnTranscriptionReceived(
        const TranscriptionEvent& event,
        std::shared_ptr<Participant> transcribed_participant,
        std::shared_ptr<TrackPublication> publication) {
        (void)event;
        (void)transcribed_participant;
        (void)publication;
    }
    virtual void OnSipDtmfReceived(
        uint32_t code,
        const std::string& digit,
        std::shared_ptr<RemoteParticipant> participant) {
        (void)code;
        (void)digit;
        (void)participant;
    }

    virtual void OnActiveSpeakersChanged(const std::vector<std::shared_ptr<Participant>>& speakers) {}
    virtual void OnParticipantEvent(const ParticipantEvent& event) {}
    virtual bool ConsumesParticipantEvents() const { return false; }

    virtual void OnMediaEncryptionStateChanged(const MediaEncryptionEvent& event) {}
    virtual void OnE2eeStateChanged(const std::string& participant_identity, const std::string& track_sid, EncryptionState state) {}
    virtual void OnParticipantEncryptionStatusChanged(
        std::shared_ptr<Participant> participant,
        bool is_encrypted) {
        (void)participant;
        (void)is_encrypted;
    }

    virtual void OnRoomStats(const RoomStatsReport& report) {}
};

class RoomDataChannelObserver;
class RoomStreamDeliveryInspectionAccess;
class RoomDataTrackInspectionAccess;

enum class RoomDataChannelRole {
    Reliable,
    Lossy,
    DataTrack,
};

class KernelRuntime;

class Room : public std::enable_shared_from_this<Room> {
private:
    // First-declared, last-destroyed: instrumentation hooks may retain timer owners.
    const std::shared_ptr<void> executor_lifetime_;
#if defined(COHAVORA_LIVE_RESOURCE_DIAGNOSTICS)
    telemetry::LiveResource<telemetry::Resource::Room> live_room_;
#endif
    std::shared_ptr<KernelRuntime> media_runtime_;
    std::mutex media_runtime_mutex_;
    bool EnsureMediaRuntime();
    std::shared_ptr<KernelRuntime> RetainMediaRuntime() {
        std::lock_guard lock(media_runtime_mutex_);
        return media_runtime_;
    }
    const std::shared_ptr<ExecutorCallbackGate> callback_gate_;
public:
    static std::shared_ptr<Room> Create(asio::any_io_executor executor,
                                       std::shared_ptr<void> executor_lifetime = {}) {
        return std::make_shared<Room>(executor, std::move(executor_lifetime));
    }

    Room(asio::any_io_executor executor, std::shared_ptr<void> executor_lifetime = {});
    ~Room();

    asio::awaitable<bool> Connect(std::string url, std::string token, SignalOptions opts);
    asio::awaitable<void> ConnectAsync(std::string url, std::string token, SignalOptions opts);
    void Disconnect(RoomDisconnectReason reason = RoomDisconnectReason::UserLeave);
    asio::awaitable<void> DisconnectAsync(RoomDisconnectReason reason = RoomDisconnectReason::UserLeave);
    // Permanent shutdown, called only by a shutdown worker while I/O is running.
    // Cancels native completion bridges and drains admitted callback/listener
    // invocations. The owner must then finalize telemetry, release its work
    // guard and join the naturally drained I/O runner before releasing context.
    void Retire();
    bool retired() const noexcept { return retired_.load(std::memory_order_acquire); }

    ConnectionState connection_state() const;
    RoomDisconnectReason disconnect_reason() const;
    std::shared_ptr<LocalParticipant> local_participant() const;
    std::map<std::string, std::shared_ptr<RemoteParticipant>> remote_participants() const;
    std::shared_ptr<RemoteParticipant> remote_participant(const std::string& identity) const;
    // Capture the exact callback object, never a replacement with the same identity.
    ParticipantTicket remote_participant_ticket(const std::shared_ptr<RemoteParticipant>& participant) const;
    bool has_remote_participant(const std::string& identity, const std::string& sid) const;
    // After full restart, find the publication to which this exact stream was restored.
    std::shared_ptr<RemoteDataTrack> remote_data_track_for_stream(
        const std::shared_ptr<DataTrackStream>& stream) const;
    std::shared_ptr<const proto::JoinResponse> join_response() const;
    std::vector<std::string> enabled_publish_codecs() const;
    RoomInfo room_info() const;
    std::optional<TrackSubscriptionPermission> track_subscription_permission(
        const std::string& participant_sid,
        const std::string& track_sid) const;
    void ReplaceLocalParticipantForDiagnostics(std::shared_ptr<LocalParticipant> local) {
        std::lock_guard lock(room_mutex_);
        RetireParticipantLocked(local_participant_);
        local_participant_ = local;
        if (local_participant_) {
            EnsureMembershipLocked(local_participant_, true);
            BindLocalStreamWriterHandlersLocked();
            BindLocalRpcHandlerLocked();
            const auto gen = session_generation_.load(std::memory_order_acquire);
            if (gen != 0) {
                BindLocalDataTrackHandlersLocked(gen);
            }
        }
    }
    void InjectParticipantUpdate(const proto::ParticipantUpdate& update);
    void InjectActiveSpeakerUpdate(const proto::SpeakersChanged& update);
    // Deterministic state-event injection for diagnostics. Production events
    // still enter through the generation-checked SignalClient callback.
    void InjectSignalMessage(const proto::SignalResponse& message);

    void AddListener(std::shared_ptr<RoomListener> listener);
    void RemoveListener(std::shared_ptr<RoomListener> listener);
    void SetSessionTelemetry(std::weak_ptr<telemetry::SessionTelemetry> telemetry);
    void SetDiagnosticContext(diagnostic::Context context);
    using RemoteMediaRecoveryHandler =
        std::function<void(const RemoteMediaRecoveryRequest&)>;
    ControlApplyResult ApplyRemoteMediaPlan(const RemoteMediaPlan& plan);
    void SetRemoteMediaRecoveryHandler(RemoteMediaRecoveryHandler handler);
    std::optional<RemoteMediaRecoveryRequest> remote_media_recovery_request() const;

    // Dispatch work without exposing the executor beyond the room lifetime.
    bool Post(std::function<void()> task) {
        if (retired()) return false;
        asio::post(executor_, std::move(task));
        return true;
    }

    // === Simulate Scenario (aligned with Flutter sendSimulateScenario) ===
    void SimulateScenario(SimulateScenarioType scenario);
    asio::awaitable<void> SimulateScenarioAsync(SimulateScenarioType scenario);

    // === Advanced messaging and DataChannel backpressure flow control ===
    static constexpr std::chrono::milliseconds kDefaultDtmfMinInterval{70};
    enum class PublishDtmfStatus {
        Accepted,
        InvalidArgument,
        EncryptionUnsupported,
        Unavailable,
    };
    bool PublishData(const std::vector<uint8_t>& payload, bool reliable = true,
                     const std::vector<std::string>& destination_identities = {}, const std::string& topic = "");
    bool PublishDataPacket(const proto::DataPacket& packet, bool reliable = true);
    PublishDtmfStatus PublishDtmfDetailed(
        uint32_t code,
        const std::string& digit = "",
        const std::vector<std::string>& destination_identities = {});
    bool PublishDtmf(
        uint32_t code,
        const std::string& digit = "",
        const std::vector<std::string>& destination_identities = {});
    asio::awaitable<bool> PublishDtmfAsync(
        uint32_t code,
        std::string digit = "",
        std::vector<std::string> destination_identities = {},
        std::chrono::milliseconds min_interval = kDefaultDtmfMinInterval);
    void SetDataChannelBufferedAmountLowThreshold(uint64_t threshold, bool reliable = true);
    uint64_t GetDataChannelBufferedAmount(bool reliable = true) const;

    // === Modern streaming data senders and factories (Text / Byte Streams) ===
    std::shared_ptr<TextStreamWriter> CreateTextStreamWriter(
        const std::string& topic = "",
        const std::map<std::string, std::string>& attributes = {},
        const std::string& stream_id = "",
        std::optional<std::size_t> total_size = std::nullopt,
        const std::string& reply_to_id = "",
        const std::vector<std::string>& destination_identities = {});

    std::shared_ptr<ByteStreamWriter> CreateByteStreamWriter(
        const std::string& name,
        const std::string& topic = "",
        const std::map<std::string, std::string>& attributes = {},
        const std::string& stream_id = "",
        std::optional<std::size_t> total_size = std::nullopt,
        const std::string& mime_type = "application/octet-stream",
        const std::vector<std::string>& destination_identities = {});

    bool RegisterTextStreamHandler(const std::string& topic, TextStreamHandler handler);
    void UnregisterTextStreamHandler(const std::string& topic);
    bool RegisterByteStreamHandler(const std::string& topic, ByteStreamHandler handler);
    void UnregisterByteStreamHandler(const std::string& topic);

    // === Added: RPC message unpacking and dispatch management ===
    asio::awaitable<std::string> SendRpcRequest(const RpcPacket& packet);
    void OnIncomingRpcPacket(const RpcPacket& packet);

    // === Added: RTCStats real-time quality and statistics collection ===
    asio::awaitable<RoomStatsReport> GetStats(
        std::function<void()> late_completion = {});
    RoomStatsReport GetStatsSync();
    std::string PipelineLatencyStructuredJson() const;
    // Live UI only. Never include names in snapshots, history or exports.
    struct PipelineDisplayInfo {
        std::string name;
        TrackSource source = TrackSource::Unknown;
    };
    std::unordered_map<uint64_t, PipelineDisplayInfo> PipelineDisplayNames(uint64_t generation) const;
    void ResetPipelineSampling();
    bool SetFrameTraceConfig(const telemetry::FrameTraceConfig& config);
    std::string FrameTraceSnapshotJson() const;
    bool ReportFramePresentation(const telemetry::FramePresentationReport& report);

    static webrtc::PeerConnectionInterface::RTCConfiguration BuildRtcConfiguration(
        const std::optional<RtcConfig>& user_cfg,
        const proto::ClientConfiguration* server_client_cfg,
        const google::protobuf::RepeatedPtrField<proto::ICEServer>* server_ice_servers,
        bool disable_ice_tcp);
    // Object-lifetime diagnostics; sampled on the WebRTC signaling thread.
    PublisherMediaObjectCounts GetPublisherMediaObjectCounts() const;
    // Backup codec and dual-encoder activity diagnostics for a committed local video track.
    std::optional<LocalVideoBackupDiagnostics> GetLocalVideoBackupDiagnostics(
        const std::string& track_sid) const;

    // === Unified video send-layer controls (SFU ∩ UserCap ∩ ThermalCap ∩ HwBudgetCap) ===
    void SetVideoQualityCeiling(cohavora::core::VideoQualityCeiling ceiling);
    cohavora::core::VideoQualityCeiling video_quality_ceiling() const noexcept;
    void SetVideoThermalPowerLevel(cohavora::core::VideoThermalPowerLevel level);
    cohavora::core::VideoThermalPowerLevel video_thermal_power_level() const noexcept;
    void SetMaxConcurrentHardwareH264Sessions(int max_sessions);
    int max_concurrent_hardware_h264_sessions() const noexcept;

    // === Per-remote-participant volume and mute management ===
    void SetParticipantVolume(const std::string& identity_or_sid, double volume);
    void SetParticipantMuted(const std::string& identity_or_sid, bool muted);
    void SetAudioOutputMuted(bool muted);
    bool IsAudioOutputMuted() const;

    // === Added: E2EE end-to-end encryption manager ===
    void EnableE2ee(const E2eeOptions& options);
    uint64_t session_generation() const;
    bool RecoverE2eeSharedKey(const std::shared_ptr<MeetingSecretHandle>& secret,
                              uint64_t expected_generation);
    std::shared_ptr<E2eeManager> e2ee_manager() const { return e2ee_manager_; }
    // Call from the session owner, then project a value-only snapshot to UI.
    std::optional<MediaEncryptionStatus> ReadMediaEncryptionStatus(uint64_t expected_generation) const;

    asio::awaitable<ScreenShareFrameProfile> ConstrainScreenShareProfileAsync(
        std::shared_ptr<LocalVideoTrack> track, ScreenShareFrameProfile profile);
    asio::awaitable<ResolvedScreenShareQuality> ConstrainScreenShareProfileWithDetailAsync(
        std::shared_ptr<LocalVideoTrack> track, ScreenShareFrameProfile profile);
    asio::awaitable<void> ApplyScreenShareSenderParametersAsync(
        std::shared_ptr<LocalVideoTrack> track, ScreenShareFrameProfile profile);
    asio::awaitable<void> SyncScreenShareMetadataAsync(
        std::shared_ptr<LocalVideoTrack> track, ScreenShareFrameProfile profile);
    void AddTrackToPublisher(std::shared_ptr<Track> track);
    std::shared_ptr<void> AcquireMediaPublishPolicy();
    asio::awaitable<PublishedSenderBundle> AddTrackToPublisherAsync(
        std::shared_ptr<Track> track,
        uint64_t generation,
        std::optional<VideoPublishOptions> video_publish_options = std::nullopt,
        std::optional<AudioPublishPolicy> audio_publish_policy = std::nullopt,
        bool require_encryption = false,
        std::shared_ptr<webrtc::VideoEncoderFactory> encoder_factory = {});
    asio::awaitable<std::shared_ptr<TrackPublication>> PublishLocalTrackAsync(
        std::shared_ptr<Track> track,
        const proto::SignalRequest& request);
    asio::awaitable<std::vector<std::shared_ptr<TrackPublication>>> PublishLocalTracksBatchAsync(
        std::vector<LocalParticipant::BatchTrackItem> items);
    asio::awaitable<std::shared_ptr<TrackPublication>> UnpublishLocalTrackAsync(
        std::string track_sid);
    void SendPublishOffer();
    void NegotiatePublisher();
    asio::awaitable<void> NegotiatePublisherAsync(
        std::chrono::milliseconds timeout,
        uint64_t generation,
        bool ice_restart = false);
    void ExecuteNegotiatePublisher(
        uint64_t generation = 0,
        bool allow_stale_offer_retry = true);
    void OnNegotiationFailed(uint64_t generation = 0);

    // Internal WebRTC observer callbacks
    void OnLocalIceCandidate(const std::string& sdp, const std::string& sdp_mid, int sdp_mline_index, int pc_type);
    void OnIceConnected();
    void OnPeerConnectionStateChanged(
        int pc_type,
        webrtc::PeerConnectionInterface::PeerConnectionState state);
    void OnRemoteTrackAdded(webrtc::scoped_refptr<webrtc::RtpReceiverInterface> receiver, webrtc::scoped_refptr<webrtc::MediaStreamTrackInterface> track);
    void OnRenegotiationNeeded(int pc_type);
    void OnDataChannelBufferedAmountLow(uint64_t previous_amount, bool reliable);
    void OnIncomingDataPacket(const std::vector<uint8_t>& payload, const std::string& participant_sid, const std::string& topic);
    void OnRemoteDataChannel(webrtc::scoped_refptr<webrtc::DataChannelInterface> data_channel);

    using LogHandler = std::function<void(const std::string& cat, const std::string& tag, const std::string& msg)>;
    void SetLogHandler(LogHandler handler) {
        LogHandler previous;
        {
            std::lock_guard lock(log_handler_mutex_);
            if (retired() && handler) return;
            previous = std::move(log_handler_);
            log_handler_ = std::move(handler);
        }
    }
    void Log(const std::string& cat, const std::string& tag, const std::string& msg);

private:
    ExecutorCallbackGate::Ticket AdmitOperation(OperationKind kind, const char* stage) {
        auto admission = callback_gate_->Enter();
        if (!admission) {
            throw OperationError(kind, OperationErrorCode::SessionClosed,
                                 stage, "room is retired");
        }
        return admission;
    }
    void SchedulePublisherMediaDiagnostic(uint64_t generation);
    void EmitPublisherVideoFormat(
        diagnostic::VideoFormatDiagnosticRow format,
        uint64_t generation,
        const std::shared_ptr<diagnostic::SdpNegotiationTrace>& trace = {},
        diagnostic::ThreadRole thread = diagnostic::ThreadRole::Session) const noexcept;
    void TracePublisherSdpFormats(
        const std::string& sdp,
        bool answer,
        uint64_t generation,
        const std::shared_ptr<diagnostic::SdpNegotiationTrace>& trace) const noexcept;
    void TracePublisherSenderFormats(
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc,
        uint64_t generation,
        std::shared_ptr<diagnostic::SdpNegotiationTrace> trace) noexcept;
    void EmitDiagnostic(diagnostic::Event event) const noexcept;
    friend class RoomPeerConnectionObserver;
    friend class RoomDataChannelObserver;
    friend class RoomUnpublishInspectionAccess;
    friend class ParticipantSnapshotRoomInspectionAccess;
    friend class RoomSecurityInspectionAccess;
    friend class RoomConnectAttemptInspectionAccess;
    friend class RoomStreamDeliveryInspectionAccess;
    friend class RoomDataTrackInspectionAccess;
    friend class RoomSinglePcInspectionAccess;
    friend class RoomEncryptionInteropInspectionAccess;
    // Only the named inspection friend can install these two transport-boundary
    // hooks. Production keeps them null and uses the existing native methods.
    struct LocalUnpublishOverrides {
        std::function<asio::awaitable<void>(std::shared_ptr<Track>, uint64_t)> remove_sender;
        std::function<asio::awaitable<void>(std::chrono::milliseconds, uint64_t)> negotiate;
    };
    std::shared_ptr<LocalUnpublishOverrides> local_unpublish_overrides_;
    struct ConnectAttemptInstrumentation {
        bool require_native_media_guard_without_cryptors = false;
        std::function<asio::awaitable<void>(uint64_t)> before_join_commit;
        std::function<asio::awaitable<void>(bool, uint64_t)> before_subscription_send;
        std::function<asio::awaitable<void>(const proto::SyncState&)> before_subscription_sync_send;
        std::function<void(uint64_t)> before_signal_event_commit;
        std::function<void(uint64_t, ConnectionState)> before_lifecycle_listener_delivery;
        std::function<void(uint64_t)> before_native_event_commit;
        std::function<void(uint64_t)> before_republish_listener_delivery;
        std::function<void(bool)> on_remote_track_duplicate;
        // Opt-in, read-only timing after the complete native video callback.
        // A probe must own its state and must not block or access Qt here.
        std::function<void(std::chrono::nanoseconds)> on_native_video_callback_duration;
        std::function<void(std::chrono::nanoseconds, std::chrono::nanoseconds)>
            on_native_video_callback_phase_durations;
    };
    std::shared_ptr<ConnectAttemptInstrumentation> connect_attempt_instrumentation_;
    // Set by the private runtime fixture before Connect; preserved for ICE restarts.
    bool disable_ice_tcp_for_inspection_ = false;
    struct StreamDeliveryInstrumentation {
        std::function<void()> after_decrypt_before_commit;
        std::function<void()> after_encrypt_before_commit;
        std::function<void()> before_admission;
        std::function<void()> after_admission;
        std::function<void(uint64_t)> before_full_restart_data_channel_wait;
        std::function<asio::awaitable<void>(std::chrono::milliseconds, uint64_t)>
            negotiate_full_restart_publisher;
    };
    std::shared_ptr<StreamDeliveryInstrumentation> stream_delivery_instrumentation_;
    void BindLocalUnpublishHandler();

    mutable std::mutex log_handler_mutex_;
    LogHandler log_handler_;
    enum class LifecycleListenerEventKind {
        Connected,
        Disconnected,
        Reconnecting,
        Reconnected
    };
    struct LifecycleListenerDelivery {
        LifecycleListenerEventKind kind = LifecycleListenerEventKind::Connected;
        uint64_t generation = 0;
        ConnectionState required_state = ConnectionState::Disconnected;
        RoomDisconnectReason reason = RoomDisconnectReason::Unknown;
        std::string detail;
        std::vector<std::shared_ptr<RoomListener>> listeners;
    };
    void DeliverLifecycleListenerEvent(LifecycleListenerDelivery delivery);
    void DeliverConnectionStateChanged(uint64_t generation, ConnectionState state);
    void DeliverRepublishedTrack(uint64_t generation, const std::string& previous_sid,
                                std::shared_ptr<TrackPublication> publication);
    bool IsNativeGenerationCurrentLocked(uint64_t generation) const;
    struct ListenerDeliveryContext {
        uint64_t generation;
        std::optional<ConnectionState> required_state = std::nullopt;
        bool require_installed_owner = false;
        bool require_reconnect = false;
        std::shared_ptr<E2eeManager> e2ee_owner;
        std::shared_ptr<const E2eeManager::MediaObservation> media_encryption_binding;
        std::optional<uint64_t> encryption_revision;
    };
    void PostMediaEncryptionState(std::weak_ptr<E2eeManager> manager,
        std::shared_ptr<const E2eeManager::MediaObservation> binding, EncryptionState state);
    bool AdmitListener(const ListenerDeliveryContext& context,
                       const std::shared_ptr<RoomListener>& listener) const;
    bool AdmitStreamHandler(const ListenerDeliveryContext& context) const;
    void BindLocalStreamWriterHandlersLocked();
    void BindLocalRpcHandlerLocked();
    StreamPacketPublisher MakeStreamPublisher(std::string& sender_id,
        uint64_t expected_generation = 0, const LocalParticipant* expected_sender = nullptr);
    void DispatchStreamHandler(const ListenerDeliveryContext& context, std::function<void()> callback,
                               std::function<void(const char*)> reject);
    template <typename Callback>
    void DeliverListener(const ListenerDeliveryContext& context,
                         const std::shared_ptr<RoomListener>& listener,
                         Callback&& callback, bool legacy_only = false) {
        auto admission = callback_gate_->Enter();
        if (!admission || !AdmitListener(context, listener)) return;
        // This virtual query is also application code: never hold room_mutex_,
        // and re-admit after it in case it removed a listener or replaced Room.
        if (legacy_only) {
            if (listener->ConsumesParticipantEvents()) return;
            if (!AdmitListener(context, listener)) return;
        }
        // Admission is the linearization point. An admitted invocation may
        // finish; replacement suppresses every subsequent admission.
        callback(*listener);
    }
    template <typename Callback>
    void NotifyCommittedPublication(const ListenerDeliveryContext& context,
                                    const std::shared_ptr<RoomListener>& listener,
                                    Callback&& callback) noexcept {
        try {
            DeliverListener(context, listener, std::forward<Callback>(callback));
        } catch (...) {
            // Application observers cannot roll back an already committed publication.
        }
    }
    std::shared_ptr<RemoteParticipant> RemoteParticipantByIdentityLocked(const std::string& identity) const;
    void BeforeNativeEventCommit(uint64_t generation);
    std::shared_ptr<webrtc::PeerConnectionObserver> CreatePeerConnectionObserver(int pc_type, uint64_t generation);
    static void InitializePeerConnectionCapabilities(
        webrtc::PeerConnectionInterface* publisher, bool single_pc_mode,
        bool video_enabled = true);
    std::shared_ptr<webrtc::DataChannelObserver> CreateDataChannelObserver(
        RoomDataChannelRole role,
        uint64_t generation,
        webrtc::DataChannelInterface* channel = nullptr);
    void PostRemoteTrack(webrtc::scoped_refptr<webrtc::RtpReceiverInterface> receiver,
                         webrtc::scoped_refptr<webrtc::MediaStreamTrackInterface> track, uint64_t generation);
    std::shared_ptr<MediaReceiverGate> EnsureReceiverCryptoGate(
        webrtc::scoped_refptr<webrtc::RtpReceiverInterface> receiver, uint64_t generation);
    std::map<std::pair<uint64_t, const webrtc::RtpReceiverInterface*>,
        std::weak_ptr<MediaReceiverGate>> receiver_crypto_gates_;
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    // The fixture opts in before Connect. The receiver owns the stable hook;
    // duplicate/rebound tracks replace only its per-binding observation target.
    bool received_frame_diagnostics_enabled_ = false;
    std::map<std::pair<uint64_t, const webrtc::RtpReceiverInterface*>,
        std::weak_ptr<MediaReceiverGate>> receiver_diagnostic_gates_;
#endif
    void OnRemoteTrackAdded(webrtc::scoped_refptr<webrtc::RtpReceiverInterface> receiver,
                            webrtc::scoped_refptr<webrtc::MediaStreamTrackInterface> track, uint64_t generation);
    struct OutputBinding {
        std::shared_ptr<Track> track;
        webrtc::scoped_refptr<webrtc::MediaStreamTrackInterface> native;
    };
    void ApplyRemoteOutput(const OutputBinding& binding, bool apply_volume);
    void OnRemoteTrackResolved(webrtc::scoped_refptr<webrtc::RtpReceiverInterface> receiver,
                               webrtc::scoped_refptr<webrtc::MediaStreamTrackInterface> track,
                               std::string participant_sid, std::string track_sid,
                               uint64_t generation);
    void ReconcileRemoteReceivers(
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc,
        uint64_t generation);
    void OnRemoteDataChannel(webrtc::scoped_refptr<webrtc::DataChannelInterface> channel, uint64_t generation);
    void OnLocalIceCandidate(const std::string& sdp, const std::string& mid, int index, int pc_type, uint64_t generation);
    void OnIceConnected(uint64_t generation, int pc_type = -1);
    void OnIceConnectionDisconnected(int pc_type, uint64_t generation);
    void OnIceConnectionFailed(int pc_type, uint64_t generation);
    void TriggerMediaReconnect(uint64_t generation, const char* reason);
    void CancelIceDisconnectWatchLocked(int pc_type = -1);
    void OnPeerConnectionStateChanged(int pc_type, webrtc::PeerConnectionInterface::PeerConnectionState state, uint64_t generation);
    void OnRenegotiationNeeded(int pc_type, uint64_t generation);
    void OnDataChannelStateChanged(bool reliable,
                                   webrtc::DataChannelInterface::DataState state,
                                   uint64_t generation,
                                   const webrtc::DataChannelInterface* channel);
    void OnDataChannelBufferedAmountLow(uint64_t previous_amount, bool reliable, uint64_t generation);
    void OnDataTrackChannelStateChanged(webrtc::DataChannelInterface::DataState state,
                                        uint64_t generation,
                                        const webrtc::DataChannelInterface* channel);
    void OnDataTrackChannelBufferedAmountLow(uint64_t generation);
    void OnIncomingDataTrackPacket(const std::vector<uint8_t>& payload, uint64_t generation);
    void OnIncomingDataPacket(const std::vector<uint8_t>& payload, const std::string& sid, const std::string& topic, uint64_t generation);
    void OnIncomingDataPacketAt(
        const std::vector<uint8_t>& payload,
        const std::string& sid,
        const std::string& topic,
        uint64_t generation,
        IncomingDataStreamAssembler::TimePoint now);
    void ScheduleIncomingStreamCleanupLocked(uint64_t generation);
    size_t PurgeIncomingStreamsLocked(
        IncomingDataStreamAssembler::TimePoint now,
        uint64_t generation);
    void RetireIncomingReaderLocked(const std::string& stream_id,
                                    const std::string& reason);
    size_t RetireIncomingReadersForParticipantLocked(
        const std::shared_ptr<Participant>& participant,
        const std::string& reason);
    void OnIncomingRpcPacket(const RpcPacket& packet, uint64_t generation,
        std::shared_ptr<E2eeManager> encryption_owner = {},
        std::optional<SenderContext> sender = std::nullopt, uint64_t encryption_revision = 0);
    bool PublishData(const std::vector<uint8_t>& payload, bool reliable,
                     const std::vector<std::string>& destinations, const std::string& topic, uint64_t generation,
                     const LocalParticipant* expected_sender = nullptr);
    PublishDtmfStatus DispatchSipDtmfPacket(
        uint32_t code,
        const std::string& canonical_digit,
        const std::vector<std::string>& destinations,
        uint64_t generation,
        const LocalParticipant* expected_sender,
        bool advance_throttle);
    PublishDtmfStatus PublishDtmfDetailed(
        uint32_t code,
        const std::string& digit,
        const std::vector<std::string>& destinations,
        uint64_t generation,
        const LocalParticipant* expected_sender = nullptr);
    asio::awaitable<bool> PublishDtmfAsync(
        uint32_t code,
        std::string digit,
        std::vector<std::string> destinations,
        std::chrono::milliseconds min_interval,
        uint64_t generation,
        const LocalParticipant* expected_sender = nullptr);
    enum class DataPacketSendResult {
        Accepted,
        SessionInvalid,
        ChannelUnavailable,
        SerializationFailed,
        ChannelRejected,
        EncryptionFailed,
        EncryptionContextChanged,
        SenderContextChanged,
    };
    struct OutgoingStreamContext {
        std::shared_ptr<E2eeManager> manager;
        std::weak_ptr<LocalParticipant> sender;
        uint64_t policy_revision = 0;
    };
    bool PublishRpcPacket(const RpcPacket& packet, uint64_t generation,
                          const OutgoingStreamContext& context);
    asio::awaitable<std::string> SendRpcRequest(
        const RpcPacket& packet,
        uint64_t expected_generation,
        const LocalParticipant* expected_sender);
    DataPacketSendResult PublishDataPacket(const proto::DataPacket& packet,
                                          bool reliable,
                                          uint64_t expected_generation,
                                          const OutgoingStreamContext* stream_context = nullptr);
    void ResetReliableDataStateLocked();
    void RetransmitReliablePacketsFrom(uint32_t last_message_seq, uint64_t expected_generation);
    void CancelPendingRpcsForParticipant(const std::string& identity);
    void NegotiatePublisher(uint64_t generation);
    asio::awaitable<std::shared_ptr<TrackPublication>> PublishLocalTrackAsync(
        std::shared_ptr<Track> track, const proto::SignalRequest& request, uint64_t generation);
    asio::awaitable<std::vector<std::shared_ptr<TrackPublication>>> PublishLocalTracksBatchAsync(
        std::vector<LocalParticipant::BatchTrackItem> items,
        uint64_t expected_generation,
        const LocalParticipant* expected_sender);
    asio::awaitable<std::shared_ptr<TrackPublication>> UnpublishLocalTrackAsync(
        std::string track_sid,
        uint64_t expected_generation,
        const LocalParticipant* expected_sender);
    struct PreflightedVideoPublishPlan {
        ResolvedVideoPublishPlan plan;
        std::function<void()> validate_current;
        std::shared_ptr<webrtc::VideoEncoderFactory> encoder_factory;
    };
    asio::awaitable<PreflightedVideoPublishPlan> PreflightVideoPublishPlanAsync(
        std::shared_ptr<LocalVideoTrack> track,
        ResolvedVideoPublishPlan plan,
        std::vector<std::string> enabled_codecs,
        uint64_t generation,
        std::vector<cohavora::core::ConcurrentHwH264TrackDemand> extra_hw_demands = {});
    void RollbackPublishedSenderBundle(
        const webrtc::scoped_refptr<webrtc::PeerConnectionInterface>& pc,
        const PublishedSenderBundle& bundle);
    static void RetireSenderBundleControls(
        const std::shared_ptr<E2eeManager>& e2ee,
        const std::string& identity,
        const PublishedSenderBundle& bundle,
        uint64_t generation,
        const std::string& track_sid = {});
    asio::awaitable<void> ApplyPublishedSenderScalabilityModesAsync(
        PublishedSenderBundle bundle,
        uint64_t generation);
    asio::awaitable<std::vector<SenderNegotiationReadback>>
    ApplyAndVerifyPublishedSenderModesAsync(
        PublishedSenderBundle bundle,
        uint64_t generation);
    enum class SvcDdGateVerdict {
        Ok,
        Vp9FallbackNativeDescriptor,
        OfferMissingDd,
        Av1MissingNegotiatedDd,
    };
    static SvcDdGateVerdict EvaluateSvcHeaderExtensionGate(
        std::string_view codec,
        std::string_view scalability_mode,
        bool dd_offered,
        bool dd_negotiated,
        bool has_negotiated_extensions,
        bool require_av1_svc_dd) noexcept;
    asio::awaitable<void> ReconcileNegotiatedVideoSendersAsync(
        PublishedSenderBundle bundle,
        VideoPublishOptions options,
        uint64_t generation,
        std::shared_ptr<LocalVideoTrack> track);
    asio::awaitable<void> ValidateFinalVideoSendersAsync(
        PublishedSenderBundle bundle,
        VideoPublishOptions options,
        uint64_t generation,
        std::shared_ptr<LocalVideoTrack> track);
    asio::awaitable<void> ReconcileAndValidateVideoSendersAsync(
        PublishedSenderBundle bundle,
        VideoPublishOptions options,
        uint64_t generation,
        std::shared_ptr<LocalVideoTrack> track,
        std::function<void()> validate_preflight);
    void HandleSignalEvent(const SignalEvent& event, uint64_t event_generation = 0);
    void HandleSignalMessage(
        std::shared_ptr<proto::SignalResponse> msg,
        uint64_t event_generation = 0);
    bool IsSignalGenerationCurrentLocked(uint64_t event_generation) const;
    void UpdateParticipants(
        const google::protobuf::RepeatedPtrField<proto::ParticipantInfo>& participants,
        uint64_t event_generation = 0);
    void UpdateParticipants(
        const proto::ParticipantUpdate& update,
        uint64_t event_generation = 0);
    void UpdateTrackMute(
        const proto::MuteTrackRequest& mute,
        uint64_t event_generation = 0);
    void HandleActiveSpeakerUpdate(
        const proto::SpeakersChanged& speakers_changed,
        uint64_t event_generation = 0);
    void UpdateRoomInfo(const proto::Room& room, uint64_t event_generation = 0);
    void UpdateConnectionQuality(
        const proto::ConnectionQualityUpdate& update,
        uint64_t event_generation = 0);
    void UpdateTrackStreamStates(
        const proto::StreamStateUpdate& update,
        uint64_t event_generation = 0);
    void UpdateTrackSubscriptionPermission(
        const proto::SubscriptionPermissionUpdate& update,
        uint64_t event_generation = 0);
    void UpdateTrackSubscriptionError(
        const proto::SubscriptionResponse& response,
        uint64_t event_generation);
    void ClearTrackSubscriptionErrorLocked(
        const std::shared_ptr<RemoteParticipant>& participant,
        const std::shared_ptr<RemoteTrackPublication>& publication);
    struct SubscriptionIntentKey {
        std::string participant_sid;
        std::string participant_identity;
        std::string track_sid;

        bool operator<(const SubscriptionIntentKey& other) const {
            return std::tie(participant_sid, participant_identity, track_sid) <
                std::tie(other.participant_sid, other.participant_identity, other.track_sid);
        }
    };
    struct RemoteSubscriptionIntent {
        bool subscribed = true;
        bool enabled = true;
        proto::VideoQuality quality = proto::VideoQuality::HIGH;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t max_fps = 0;
        uint32_t priority = 0;
        uint64_t revision = 0;
        uint64_t policy_revision = 0;
        uint64_t last_request_sequence = 0;
        std::optional<bool> sent_subscribed;
        bool subscription_dirty = false;
        bool settings_dirty = false;
        std::chrono::steady_clock::time_point accepted_at{};
    };
    struct PendingSubscriptionUpdate {
        bool subscribed = true;
        bool enabled = true;
        proto::VideoQuality quality = proto::VideoQuality::HIGH;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t max_fps = 0;
        uint32_t priority = 0;
        uint64_t revision = 0;
        uint64_t policy_revision = 0;
        bool subscription_dirty = false;
        bool settings_dirty = false;
        bool in_flight = false;
        std::shared_ptr<SubscriptionTelemetryOperation> telemetry_operation;
        MediaBindingTicket resized_camera;
    };
    struct SubscriptionSyncSnapshot {
        uint64_t logical_session = 0;
        std::map<SubscriptionIntentKey, uint64_t> revisions;
    };
    struct ActiveRemoteTrackRef {
        std::string stream_id;
        std::string track_id;
    };
    static std::vector<ActiveRemoteTrackRef> SnapshotActiveRemoteTracks(
        const webrtc::scoped_refptr<webrtc::PeerConnectionInterface>& pc);
    void ReconcileUnsubscribedActiveRemoteTracksLocked(
        const std::vector<ActiveRemoteTrackRef>& active_tracks);
    SubscriptionIntentKey MakeSubscriptionIntentKeyLocked(
        const std::string& participant_sid,
        const std::string& participant_identity,
        const std::string& track_sid) const;
    RemoteSubscriptionIntent& EnsureSubscriptionIntentLocked(
        const SubscriptionIntentKey& key);
    const RemoteSubscriptionIntent* FindSubscriptionIntentLocked(
        const SubscriptionIntentKey& key) const;
    static proto::VideoQuality VideoQualityForTier(VideoQualityTier quality);
    static bool IsVideoSettingsEqual(
        const RemoteSubscriptionIntent& intent,
        bool enabled,
        proto::VideoQuality quality,
        uint32_t width,
        uint32_t height,
        uint32_t max_fps,
        uint32_t priority);
    void QueueSubscriptionUpdateLocked(const SubscriptionIntentKey& key);
    void FinishSubscriptionOperationLocked(
        const PendingSubscriptionUpdate& update,
        telemetry::OperationOutcome outcome);
    void CancelPendingSubscriptionUpdateLocked(const SubscriptionIntentKey& key);
    void ScheduleSubscriptionDrainLocked();
    void ScheduleCameraKeyFrameLocked(const SubscriptionIntentKey& key,
                                      const PendingSubscriptionUpdate& update);
    asio::awaitable<void> DrainSubscriptionUpdates(
        uint64_t logical_session,
        uint64_t sender_operation,
        std::shared_ptr<SignalClient> signal);
    void PauseSubscriptionSendingLocked();
    void FinishSubscriptionRecoveryLocked(
        const SubscriptionSyncSnapshot& snapshot,
        const std::shared_ptr<SignalClient>& signal);
    void ResetSubscriptionSessionLocked(bool auto_subscribe);
    void ClearSubscriptionSessionLocked();
    void PruneSubscriptionIntentsLocked();
    RemoteMediaRecoveryRequest BeginRemoteMediaRecoveryLocked();
    void CompleteRemoteMediaRecoveryLocked();
    std::shared_ptr<MediaBindingState> FindMediaBindingLocked(
        uint64_t binding_serial) const;
    std::shared_ptr<RemoteTrackPublication> CreateRemoteTrackPublication(
        std::shared_ptr<Track> track,
        const std::string& participant_sid,
        const std::string& participant_identity,
        const std::string& track_sid,
        const std::string& name,
        proto::TrackType type);
    RemotePublicationControlDispatch QueueRemotePublicationControl(
        RemoteTrackPublication* publication,
        const std::string& participant_sid,
        uint64_t generation,
        const RemotePublicationControlRequest& request);
    void DetachRemotePublicationMedia(RemoteTrackPublication* publication,
                                      bool notify_listener,
                                      uint64_t binding_serial);
    void RemoveRemoteMediaTrackReferences(
        const std::vector<std::shared_ptr<Track>>& tracks);
    // Called while room_mutex_ is held immediately before the canonical
    // participant map is discarded by disconnect/recovery teardown.
    void ClearRemotePublicationMediaBindingsLocked();
    std::shared_ptr<MembershipState> EnsureMembershipLocked(
        const std::shared_ptr<Participant>& participant,
        bool is_local);
    std::shared_ptr<MembershipState> FindMembershipLocked(
        const std::shared_ptr<Participant>& participant) const;
    std::shared_ptr<TrackMembershipState> EnsureTrackMembershipLocked(
        const std::shared_ptr<Participant>& participant,
        const std::shared_ptr<TrackPublication>& publication);
    void RetireTrackMembershipLocked(const std::shared_ptr<TrackPublication>& publication);
    ParticipantEvent MakeParticipantEventLocked(
        ParticipantEventKind kind,
        const std::shared_ptr<Participant>& participant,
        bool is_local);
    ParticipantEvent MakeTrackEventLocked(
        ParticipantEventKind kind,
        const std::shared_ptr<Participant>& participant,
        const std::shared_ptr<TrackPublication>& publication,
        bool is_local);
    void RetireParticipantLocked(const std::shared_ptr<Participant>& participant);
    // Delivery metadata stays private; the public ParticipantEvent DTO is unchanged.
    struct QueuedParticipantEvent : ParticipantEvent {
        std::shared_ptr<E2eeManager> e2ee_owner;
        std::optional<uint64_t> encryption_revision;
        std::chrono::steady_clock::time_point enqueued_at{std::chrono::steady_clock::now()};
        QueuedParticipantEvent(ParticipantEvent event, std::shared_ptr<E2eeManager> owner,
                               std::optional<uint64_t> revision)
            : ParticipantEvent(std::move(event)), e2ee_owner(std::move(owner)), encryption_revision(revision) {}
    };
    static constexpr std::size_t kParticipantEventQueueWarnDepth = 512;
    static constexpr std::chrono::milliseconds kParticipantEventDwellWarnThreshold{500};
    void RetireAllMembershipsLocked(std::deque<QueuedParticipantEvent>& retired_events);
    void EnqueueParticipantEventLocked(ParticipantEvent event,
                                      std::shared_ptr<E2eeManager> e2ee_owner = {},
                                      std::optional<uint64_t> encryption_revision = std::nullopt);
    void EnqueueRosterLocked();
    void DrainParticipantEvents();
    SenderContext ResolveSenderContextLocked(
        const std::string& participant_sid,
        const std::string& participant_identity,
        std::shared_ptr<Participant>* participant);
    std::pair<std::shared_ptr<Participant>, std::shared_ptr<TrackPublication>>
    ResolveTranscriptionTargetLocked(
        const std::string& track_sid,
        const std::string& participant_identity) const;
    asio::awaitable<void> RemoveLocalTrackFromPublisherAsync(
        std::shared_ptr<Track> track,
        uint64_t generation);

    // Negotiation and Trickle signaling dispatch
    void SendTrickleCandidate(const std::string& sdp, const std::string& sdp_mid, int sdp_mline_index, int pc_type, uint64_t generation);
    void HandleOfferSignal(
        const proto::SessionDescription& offer,
        uint64_t event_generation = 0);
    void HandleAnswerSignal(
        const proto::SessionDescription& answer,
        uint64_t event_generation = 0);
    void HandleTrickleSignal(
        const proto::TrickleRequest& trickle,
        uint64_t event_generation = 0);
    void HandleMediaSectionsRequirement(
        const proto::MediaSectionsRequirement& req,
        uint64_t event_generation = 0);
    proto::SyncState BuildSyncState(SubscriptionSyncSnapshot* snapshot = nullptr) const;
    static RoomDisconnectReason ToRoomDisconnectReason(proto::DisconnectReason reason);
    static proto::DisconnectReason ToProtoDisconnectReason(RoomDisconnectReason reason);
    void BeginServerDisconnect(
        RoomDisconnectReason reason,
        std::string detail,
        uint64_t event_generation);
    asio::awaitable<void> FinalizeServerDisconnectAsync(
        RoomDisconnectReason reason,
        std::string detail,
        uint64_t event_generation,
        std::shared_ptr<telemetry::SessionTelemetry> telemetry_owner,
        std::string telemetry_operation_id);
    asio::awaitable<void> WaitForPrimaryPeerConnection(
        std::chrono::milliseconds timeout,
        uint64_t generation);
    asio::awaitable<void> WaitForReliableDataChannel(
        std::chrono::milliseconds timeout,
        uint64_t generation);
    asio::awaitable<void> WaitForDataTrackChannelOpen(
        std::chrono::milliseconds timeout,
        uint64_t generation);
    void CompleteNegotiation(
        const std::string& error,
        uint64_t generation = 0);
    class PublisherMutationGuard {
    public:
        PublisherMutationGuard() = default;
        PublisherMutationGuard(std::weak_ptr<Room> room, uint64_t generation);
        ~PublisherMutationGuard();
        PublisherMutationGuard(PublisherMutationGuard&& other) noexcept;
        PublisherMutationGuard& operator=(PublisherMutationGuard&& other) noexcept;
        PublisherMutationGuard(const PublisherMutationGuard&) = delete;
        PublisherMutationGuard& operator=(const PublisherMutationGuard&) = delete;
    private:
        std::weak_ptr<Room> room_;
        uint64_t generation_ = 0;
    };
    asio::awaitable<PublisherMutationGuard> AcquirePublisherMutationGuardAsync(
        std::chrono::milliseconds timeout,
        uint64_t generation,
        OperationKind op_kind,
        OperationErrorCode timeout_code,
        const char* stage);
    void ReleasePublisherMutationGuard(uint64_t generation);

    // === 2026 Dedicated DataTrack lifecycle and transport scheduling ===
    static constexpr uint64_t kDataTrackLowBufferThresholdBytes = 8 * 1024;
    static constexpr size_t kDefaultDataTrackStreamBufferSize = 16;

    struct DataTrackInstrumentation {
        std::function<void(const proto::SignalRequest&)> on_signal_send;
        std::function<void(const std::vector<uint8_t>&)> on_wire_packet_send;
        bool bypass_webrtc_data_channel_wait = false;
    };

    struct LocalDataTrackEntry {
        uint16_t pub_handle = 0;
        DataTrackInfo info;
        bool republishing = false;
        bool unpublished = false;
        std::weak_ptr<LocalDataTrack> track;
        std::mutex pipeline_mutex;
        std::unique_ptr<data_track::DtpPacketizer> packetizer;
        DataTrackSendQueue send_queue{1};
        std::deque<std::vector<uint8_t>> in_flight_packets;
    };

    struct RemoteDataTrackEntry {
        DataTrackInfo info;
        std::string publisher_sid;
        std::string publisher_identity;
        bool published = true;
        enum class SubState { None, Pending, Active } sub_state = SubState::None;
        uint16_t assigned_sub_handle = 0;
        std::optional<uint32_t> target_fps;
        size_t stream_buffer_size = kDefaultDataTrackStreamBufferSize;
        std::atomic<size_t> max_partial_frames{1};
        std::mutex depacketizer_mutex;
        data_track::DtpDepacketizer depacketizer;
        std::weak_ptr<RemoteDataTrack> track;
        std::vector<std::shared_ptr<AwaitableState<
            DataTrackResult<std::shared_ptr<DataTrackStream>, SubscribeDataTrackError>>>>
            pending_subscribes;
        std::vector<std::weak_ptr<DataTrackStream>> active_streams;
    };

    struct PendingDataTrackPublish {
        std::shared_ptr<AwaitableState<
            DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>>>
            state;
        std::optional<DataTrackSchemaId> schema;
        std::optional<DataTrackFrameEncoding> frame_encoding;
    };

    struct ReconnectLocalDataTrackRecord {
        uint16_t pub_handle = 0;
        std::string name;
        bool uses_e2ee = false;
        std::optional<DataTrackSchemaId> schema;
        std::optional<DataTrackFrameEncoding> frame_encoding;
        std::weak_ptr<LocalDataTrack> track;
    };

    struct ReconnectRemoteDataSubRecord {
        std::string publisher_identity;
        std::string publisher_sid;
        std::string track_name;
        std::string previous_sid;
        std::optional<uint32_t> target_fps;
        size_t max_partial_frames = 1;
        std::vector<std::weak_ptr<DataTrackStream>> streams;
    };

    struct DataTrackCleanupBatch {
        std::vector<std::shared_ptr<AwaitableState<
            DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>>>>
            publish_states;
        std::vector<std::shared_ptr<AwaitableState<
            DataTrackResult<std::shared_ptr<DataTrackStream>, SubscribeDataTrackError>>>>
            subscribe_states;
        std::vector<std::shared_ptr<LocalDataTrack>> local_tracks;
        std::vector<std::shared_ptr<RemoteDataTrack>> remote_tracks;
        std::vector<std::shared_ptr<DataTrackStream>> streams;
        std::vector<std::shared_ptr<AwaitableState<void>>> dc_waits;
    };

    struct PendingOperationCleanup {
        std::vector<std::function<void(const RpcPacket&)>> rpc_completions;
        std::vector<std::shared_ptr<AwaitableState<void>>> void_states;
        std::vector<std::shared_ptr<AwaitableState<proto::TrackPublishedResponse>>> publish_states;
        DataTrackCleanupBatch data_tracks;
    };
    PendingOperationCleanup TakePendingOperationsLocked();
    static void FailPendingOperations(
        PendingOperationCleanup pending,
        OperationErrorCode code,
        const std::string& stage,
        const std::string& message);
    void CancelPendingOperations(OperationErrorCode code, const std::string& stage, const std::string& message);
    void FlushDeferredRoomMessages(uint64_t generation);

    // Must be declared before every member that owns an executor/timer/bridge.
    // External retired Room/participant references may outlive the I/O runner.
    std::atomic<bool> retired_{false};
    std::mutex retirement_mutex_;
    asio::any_io_executor executor_;
    std::shared_ptr<SignalClient> signal_client_;
    std::function<void()> cancel_pending_join_;
    std::shared_ptr<proto::JoinResponse> join_response_;
    std::vector<std::string> enabled_publish_codecs_;
    RoomInfo room_info_;
    std::map<std::pair<std::string, std::string>, bool> track_subscription_permissions_;
    ConnectionState connection_state_ = ConnectionState::Disconnected;
    std::shared_ptr<LocalParticipant> local_participant_;
    std::map<std::string, std::shared_ptr<RemoteParticipant>> remote_participants_;
    std::map<std::string, std::int64_t> remote_participant_joined_at_ms_;
    std::vector<std::shared_ptr<RoomListener>> listeners_;
    uint64_t next_participant_incarnation_ = 1;
    uint64_t next_publication_incarnation_ = 1;
    uint64_t next_participant_event_sequence_ = 1;
    std::unordered_map<const Participant*, std::shared_ptr<MembershipState>> participant_memberships_;
    std::unordered_map<const TrackPublication*, std::shared_ptr<TrackMembershipState>> track_memberships_;
    std::deque<QueuedParticipantEvent> participant_events_;
    bool participant_event_drain_scheduled_ = false;
    std::chrono::steady_clock::time_point last_event_queue_depth_warn_at_{};
    std::chrono::steady_clock::time_point last_event_queue_depth_log_at_{};
    std::chrono::steady_clock::time_point last_event_queue_dwell_warn_at_{};
    // Private deterministic inspection seam: delay taking a native batch without
    // blocking the session worker or changing queue/retirement decisions.
    bool participant_event_drain_paused_ = false;
    std::size_t participant_event_paused_attempts_ = 0;
    bool audio_output_muted_ = false;
    std::shared_ptr<E2eeManager> e2ee_manager_;
    std::shared_ptr<void> native_e2ee_policy_;

    // WebRTC PeerConnection resources
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> publisher_pc_;
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> subscriber_pc_;
    std::shared_ptr<webrtc::PeerConnectionObserver> publisher_observer_;
    std::shared_ptr<webrtc::PeerConnectionObserver> subscriber_observer_;
    enum class NegotiationState {
        Idle,
        InProgress,
        PendingRetry
    };
    NegotiationState negotiation_state_ = NegotiationState::Idle;
    std::shared_ptr<diagnostic::SdpNegotiationTrace> publisher_sdp_trace_;
    std::shared_ptr<diagnostic::SdpNegotiationTrace> subscriber_sdp_trace_;
    std::shared_ptr<diagnostic::SdpNegotiationTrace> SdpTraceLocked(
        diagnostic::SdpRole role, uint64_t generation, bool new_round = false,
        bool ice_restart = false);
    // The negotiation round is shared, while each caller owns its own timeout.
    std::vector<std::shared_ptr<AwaitableState<void>>> negotiation_waiters_;
    std::size_t publisher_mutations_in_flight_ = 0;
    std::vector<std::shared_ptr<AwaitableState<void>>> publisher_mutation_waiters_;
    bool negotiation_ice_restart_requested_ = false;

    // Subscriber PC negotiation state used by the legacy dual-PC answer router.
    bool subscriber_negotiating_ = false;

    // Early ICE Candidate staging queue entry (bound to ICE epoch + 4-dimension limits)
    static constexpr std::size_t kMaxPendingIceCandidates = 128;
    static constexpr std::size_t kMaxPendingIceCandidateBytes = 2048;
    static constexpr std::size_t kMaxPendingIceBufferBytes = 64 * 1024;
    static constexpr std::chrono::seconds kPendingIceCandidateTtl{30};
    struct PendingIceCandidate {
        std::string sdp_mid;
        int sdp_mline_index = 0;
        std::string sdp;
        uint64_t epoch = 0;
        std::size_t byte_size = 0;
        std::chrono::steady_clock::time_point enqueued_at{};
    };
    std::deque<PendingIceCandidate> pending_sub_ice_candidates_;
    std::deque<PendingIceCandidate> pending_pub_ice_candidates_;
    std::size_t pending_sub_ice_bytes_ = 0;
    std::size_t pending_pub_ice_bytes_ = 0;
    uint64_t pub_ice_epoch_ = 1;
    uint64_t sub_ice_epoch_ = 1;
    std::string last_sub_remote_ice_ufrag_;
    void ResetIceCandidateStateLocked(bool bump_pub = true, bool bump_sub = true);
    static void PurgeExpiredPendingIceLocked(
        std::deque<PendingIceCandidate>& queue,
        std::size_t& total_bytes,
        uint64_t current_epoch,
        std::chrono::steady_clock::time_point now);
    bool EnqueuePendingIceCandidateLocked(
        bool is_publisher,
        uint64_t expected_epoch,
        std::string sdp_mid,
        int sdp_mline_index,
        std::string sdp,
        std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());
    void ReplayPendingIceCandidates(
        const webrtc::scoped_refptr<webrtc::PeerConnectionInterface>& pc,
        bool is_publisher,
        uint64_t expected_epoch,
        uint64_t generation,
        const char* log_tag);

    // DataChannel handles and backpressure watermarks
    webrtc::scoped_refptr<webrtc::DataChannelInterface> reliable_dc_;
    webrtc::scoped_refptr<webrtc::DataChannelInterface> lossy_dc_;
    webrtc::scoped_refptr<webrtc::DataChannelInterface> data_track_dc_;
    std::vector<webrtc::scoped_refptr<webrtc::DataChannelInterface>> remote_data_channels_;
    std::vector<std::shared_ptr<webrtc::DataChannelObserver>> data_channel_observers_;
    enum class RemoteTrackSinkThread {
        Signaling,
        MediaWorker,
    };
    struct RemoteTrackSinkBinding {
        TrackKey track_key;
        uint64_t binding_serial = 0;
        std::shared_ptr<MediaBindingState> media_binding;
        std::shared_ptr<telemetry::VideoActivityProbe> telemetry_probe;
        std::shared_ptr<telemetry::AudioActivityProbe> audio_telemetry_probe;
        std::shared_ptr<telemetry::RenderActivityProbe> render_telemetry_probe;
        std::shared_ptr<render::RenderSubmitObserver> render_telemetry_observer;
        std::string rtc_track_id;
        RemoteTrackSinkThread detach_thread;
        // Keeps both the WebRTC track and its native sink alive. Calling this
        // unregisters the raw sink pointer before those owners are released.
        std::function<void()> detach;
        std::function<void()> retire_crypto;
        webrtc::scoped_refptr<webrtc::RtpReceiverInterface> receiver;
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
        std::shared_ptr<telemetry::ReceivedFrameDiagnostic> received_frame_diagnostic;
#endif
    };
    void InvalidatePipelineSamplingLocked();
    bool SamplePipelineLatency(RoomStatsReport& report, uint64_t generation,
                               std::chrono::steady_clock::time_point requested_at);
    void ReceivePipelineLatency(std::shared_ptr<RemoteParticipant> sender,
                                const std::vector<uint8_t>& payload, uint64_t generation);
    using PipelineCounters = std::array<telemetry::PipelineCounter, 6>;
    struct PublisherLatency {
        std::array<double, 4> metrics;
        std::string participant_sid;
        uint64_t sequence = 0;
        std::chrono::steady_clock::time_point received_at;
    };
    mutable std::mutex pipeline_latency_mutex_;
    uint64_t pipeline_latency_generation_ = 0;
    std::chrono::steady_clock::time_point pipeline_not_before_{};
    std::chrono::steady_clock::time_point pipeline_sample_at_{};
    unsigned pipeline_peer_coverage_ = 0;
    std::unordered_map<std::string, PipelineCounters> pipeline_baselines_;
    std::unordered_map<std::string, PublisherLatency> pipeline_publishers_;
    std::chrono::steady_clock::time_point pipeline_origin_at_{};
    uint64_t pipeline_revision_ = 0;
    uint64_t pipeline_next_track_ = 0;
    std::unordered_map<std::string, uint64_t> pipeline_tracks_;
    std::vector<std::string> pipeline_sids_;
    telemetry::PipelineWindowPtr pipeline_window_;
    struct FrameTraceState;
    void ReceiveFrameTrace(std::shared_ptr<RemoteParticipant> sender,
                           const std::vector<uint8_t>& payload, uint64_t generation);
    void OnFrameTraceSessionConnectedLocked(uint64_t generation);
    void ResetFrameTraceForReconnectLocked();
    std::shared_ptr<void> DetachFrameTraceSessionLocked(bool stop_mode);
    void OnFrameTraceParticipantDisconnected(const std::string& participant_sid);
    void ScheduleFrameTraceTickLocked(const std::shared_ptr<FrameTraceState>& state,
                                      uint64_t generation,
                                      std::chrono::milliseconds delay);
    void RunFrameTraceTick(std::weak_ptr<FrameTraceState> weak_state, uint64_t generation);
    std::shared_ptr<FrameTraceState> frame_trace_;
    std::shared_ptr<std::atomic<bool>> frame_trace_active_ =
        std::make_shared<std::atomic<bool>>(false);
    std::vector<RemoteTrackSinkBinding> remote_track_sinks_;
    std::weak_ptr<render::RemoteVideoFramePipeline> remote_video_pipeline_;
    std::unordered_map<const RemoteTrackPublication*, uint64_t>
        current_remote_binding_serials_;
    uint64_t next_remote_track_binding_serial_ = 1;
    static void DetachRemoteTrackSinks(std::vector<RemoteTrackSinkBinding> bindings) noexcept;
    std::vector<RemoteTrackSinkBinding> TakeRemoteTrackSinksForTrackKeys(
        const std::vector<TrackKey>& track_keys);
    std::vector<RemoteTrackSinkBinding> TakeRemoteTrackSinkForBindingSerial(
        uint64_t binding_serial);
    uint64_t reliable_buffered_low_threshold_ = 16384;
    uint64_t lossy_buffered_low_threshold_ = 16384;

    struct ReliableTxEntry {
        uint32_t seq = 0;
        std::vector<uint8_t> serialized_bytes;
    };
    static constexpr size_t kMaxReliableTxQueuePackets = 256;
    static constexpr size_t kMaxReliableTxQueueBytes = 4 * 1024 * 1024;
    uint32_t next_reliable_tx_seq_ = 1;
    std::deque<ReliableTxEntry> reliable_tx_queue_;
    size_t reliable_tx_queue_bytes_ = 0;
    std::unordered_map<std::string, uint32_t> reliable_rx_states_;
    bool pending_reliable_retransmit_ = false;
    uint32_t pending_reliable_retransmit_from_seq_ = 0;
    static constexpr std::size_t kMaxPendingDtmfQueueSize = 256;
    struct PendingDtmfSend {
        std::chrono::steady_clock::time_point scheduled_at{};
        uint32_t code = 0;
        std::string canonical_digit;
        std::vector<std::string> destinations;
        uint64_t generation = 0;
        std::weak_ptr<LocalParticipant> expected_sender;
        bool require_expected_sender = false;
    };
    std::chrono::steady_clock::time_point next_dtmf_send_at_{};
    std::deque<PendingDtmfSend> pending_dtmf_sends_;
    std::shared_ptr<asio::steady_timer> pending_dtmf_timer_;
    uint64_t pending_dtmf_timer_seq_ = 0;
    void SchedulePendingDtmfDrainLocked();
    void CancelPendingDtmfLocked();

    // === Pending RPC tracking data structures ===
    struct PendingRpcCall {
        std::string destination;
        RpcWireFormat wire_format = RpcWireFormat::ProtobufV1;
        uint64_t generation = 0;
        OutgoingStreamContext context;
        std::shared_ptr<asio::steady_timer> ack_timer;
        std::shared_ptr<asio::steady_timer> timer;
        std::function<void(const RpcPacket&)> completion_cb;
        bool finished = false;
    };
    mutable std::mutex pending_rpc_mutex_;
    std::unordered_map<std::string, std::shared_ptr<PendingRpcCall>> pending_rpc_calls_;

    // === Inbound RPC admission & fixed-capacity deduplication ===
    static constexpr std::size_t kMaxInboundRpcGlobalInFlight = 64;
    static constexpr std::size_t kMaxInboundRpcPerSenderInFlight = 8;
    static constexpr std::size_t kInboundRpcDedupSlots = 512;
    static constexpr std::chrono::milliseconds kInboundRpcDedupTtl{5 * 60 * 1000};
    struct InboundRpcDedupSlot {
        enum class State : std::uint8_t { Empty = 0, Occupied = 1, Tombstone = 2 };
        State state = State::Empty;
        std::array<std::uint8_t, 32> sender_digest{};
        std::array<std::uint8_t, 32> request_id_digest{};
        std::int64_t expires_at_ms = 0;
        std::uint64_t insert_order = 0;
    };
    struct InboundRpcSenderCount {
        std::array<std::uint8_t, 32> sender_digest{};
        std::size_t count = 0;
    };
    struct InboundRpcAdmissionState {
        std::mutex mutex;
        std::size_t global_in_flight = 0;
        std::vector<InboundRpcSenderCount> sender_in_flight;
        std::vector<InboundRpcDedupSlot> dedup_slots;
        std::uint64_t dedup_order = 0;

        void ResetDedup() noexcept {
            std::lock_guard lock(mutex);
            std::vector<InboundRpcDedupSlot>{}.swap(dedup_slots);
            dedup_order = 0;
        }
    };
    std::shared_ptr<InboundRpcAdmissionState> inbound_rpc_admission_ =
        std::make_shared<InboundRpcAdmissionState>();
    class InboundRpcAdmissionGuard;

    // Thread-safety lock
    mutable std::recursive_mutex room_mutex_;
    diagnostic::Context diagnostic_context_;
    std::array<std::atomic<std::uint32_t>, 4> signal_message_counts_{};

    struct PendingPeerConnectionWait {
        uint64_t generation = 0;
        int pc_type = 0;
        std::shared_ptr<AwaitableState<void>> completion;
    };
    std::vector<PendingPeerConnectionWait> pending_pc_waits_;
    struct PendingDataChannelWait {
        uint64_t generation = 0;
        std::shared_ptr<AwaitableState<void>> completion;
    };
    std::vector<PendingDataChannelWait> pending_reliable_dc_waits_;
    std::vector<PendingDataChannelWait> pending_data_track_dc_waits_;

    // === 2026 Dedicated DataTrack state ===
    uint16_t next_data_track_pub_handle_ = 1;
    bool data_track_drain_scheduled_ = false;
    std::shared_ptr<DataTrackInstrumentation> data_track_instrumentation_;
    std::unordered_map<uint16_t, PendingDataTrackPublish> pending_data_track_publishes_;
    std::unordered_map<uint16_t, std::shared_ptr<LocalDataTrackEntry>> local_data_tracks_;
    std::unordered_map<std::string, std::shared_ptr<RemoteDataTrackEntry>> remote_data_tracks_;
    std::unordered_map<uint16_t, std::string> data_track_sub_handles_;
    std::vector<ReconnectLocalDataTrackRecord> reconnect_data_track_records_;
    std::vector<ReconnectRemoteDataSubRecord> reconnect_data_sub_records_;
    std::map<DataTrackSchemaId, std::string> local_data_track_schemas_;
    std::map<std::pair<std::string, DataTrackSchemaId>, std::string> remote_data_track_schemas_;

    bool ComputeParticipantEncryptedLocked(const std::shared_ptr<Participant>& participant) const;
    bool RefreshParticipantEncryptionStatusLocked(
        const std::shared_ptr<Participant>& participant,
        bool* new_status = nullptr);
    bool DefineDataTrackSchema(
        const DataTrackSchemaId& id,
        const std::string& definition,
        uint64_t generation);
    asio::awaitable<std::optional<std::string>> GetDataTrackSchemaAsync(
        DataTrackSchemaId id,
        std::string participant_identity,
        uint64_t generation);
    std::optional<std::string> GetDataTrackSchemaSync(
        const DataTrackSchemaId& id,
        const std::string& participant_identity,
        uint64_t generation);

    void BindLocalDataTrackHandlersLocked(uint64_t generation);
    std::optional<uint16_t> AllocateDataTrackPubHandleLocked();
    void SendDataTrackSignal(const proto::SignalRequest& req, uint64_t generation);
    asio::awaitable<DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>>
    PublishLocalDataTrackAsync(DataTrackPublishOptions options, uint64_t generation);
    DataTrackResult<std::shared_ptr<LocalDataTrack>, PublishDataTrackError>
    PublishLocalDataTrackSync(const DataTrackPublishOptions& options, uint64_t generation);
    std::pair<LocalDataTrack::TryPushHandler, LocalDataTrack::UnpublishHandler>
    MakeLocalDataTrackHandlers(uint16_t pub_handle, uint64_t generation);
    std::shared_ptr<LocalDataTrack> BuildLocalDataTrackObjectLocked(
        const std::shared_ptr<LocalDataTrackEntry>& entry,
        uint64_t generation);
    DataTrackResult<void, LocalDataTrackTryPushError> EnqueueLocalDataTrackFrame(
        uint16_t pub_handle,
        const DataTrackFrame& frame,
        uint64_t expected_generation);
    void UnpublishLocalDataTrack(uint16_t pub_handle, uint64_t expected_generation);
    void ScheduleDataTrackDrainLocked(uint64_t generation);
    void DrainDataTrackSendQueue(uint64_t generation);
    std::shared_ptr<RemoteDataTrack> BuildRemoteDataTrackObjectLocked(
        const std::shared_ptr<RemoteDataTrackEntry>& entry,
        uint64_t generation);
    asio::awaitable<DataTrackResult<std::shared_ptr<DataTrackStream>, SubscribeDataTrackError>>
    SubscribeRemoteDataTrackAsync(std::string track_sid,
                                  DataTrackSubscribeOptions options,
                                  uint64_t generation,
                                  std::weak_ptr<RemoteDataTrackEntry> source);
    DataTrackResult<std::shared_ptr<DataTrackStream>, SubscribeDataTrackError>
    SubscribeRemoteDataTrackSync(const std::string& track_sid,
                                 const DataTrackSubscribeOptions& options,
                                 uint64_t generation,
                                 std::weak_ptr<RemoteDataTrackEntry> source);
    void OnDataTrackStreamClosed(const std::string& track_sid, uint64_t generation,
                                 const std::weak_ptr<RemoteDataTrackEntry>& source);
    void HandlePublishDataTrackResponse(const proto::PublishDataTrackResponse& resp,
                                        uint64_t event_generation);
    void HandleUnpublishDataTrackResponse(const proto::UnpublishDataTrackResponse& resp,
                                          uint64_t event_generation);
    void HandleDataTrackSubscriberHandles(const proto::DataTrackSubscriberHandles& handles,
                                          uint64_t event_generation);
    bool HandleDataTrackRequestResponse(const proto::RequestResponse& resp,
                                        uint64_t event_generation);
    void PrepareDataTracksForFullRestartLocked();
    void TakeDataTrackCleanupLocked(bool clear_reconnect_records, DataTrackCleanupBatch& batch);
    static void FinalizeDataTrackCleanup(DataTrackCleanupBatch batch,
                                         OperationErrorCode code,
                                         const std::string& message);
    asio::awaitable<void> RecoverDataTracksAfterFullRestartAsync(uint64_t generation);

    std::unordered_map<std::string,
        std::shared_ptr<AwaitableState<proto::TrackPublishedResponse>>> pending_track_publishes_;
    std::unordered_map<const Track*, std::vector<std::string>>
        published_sender_track_ids_;
    struct PublishedVideoSenderActivity {
        struct CodecSfuQualityState {
            bool has_update = false;
            std::optional<bool> low;
            std::optional<bool> medium;
            std::optional<bool> high;
        };
        std::string track_sid;
        std::string primary_codec;
        std::string backup_codec;
        VideoBackupPolicy backup_policy = VideoBackupPolicy::None;
        bool backup_hardware_preflighted = false;
        bool backup_hardware_h264 = false;
        bool primary_hardware_h264 = false;
        bool is_screen_share = false;
        int primary_configured_layers = 1;
        int backup_configured_layers = 0;
        uint64_t publication_epoch = 0;
        bool primary_active = false;
        bool backup_active = false;
        std::chrono::steady_clock::time_point dual_active_started_at{};
        std::chrono::nanoseconds dual_active_accumulated{0};
        std::chrono::steady_clock::time_point backup_active_started_at{};
        std::chrono::nanoseconds backup_active_accumulated{0};
        uint64_t dual_active_transitions = 0;
        uint64_t regression_transitions = 0;
        bool has_codec_sfu_map = false;
        CodecSfuQualityState fallback_sfu_quality;
        std::unordered_map<std::string, CodecSfuQualityState> codec_sfu_qualities;
        cohavora::core::VideoSendLayerController primary_layer_controller;
        cohavora::core::VideoSendLayerController backup_layer_controller;
    };
    static void TransitionVideoSenderActivityLocked(
        PublishedVideoSenderActivity& activity,
        bool next_primary_active,
        bool next_backup_active,
        std::chrono::steady_clock::time_point now) noexcept;
    static bool IsBackupHwH264ActiveForBudgetLocked(
        const PublishedVideoSenderActivity& entry);
    void ReconcilePublishedVideoSenderLayers(
        uint64_t expected_generation,
        const Track* filter_track = nullptr);
    void ScheduleVideoSendLayerReconcile(
        uint64_t expected_generation,
        std::chrono::milliseconds delay = std::chrono::milliseconds(0));
    void CancelVideoSendLayerHysteresisTimerLocked();
    cohavora::core::VideoQualityCeiling video_quality_ceiling_ =
        cohavora::core::VideoQualityCeiling::High;
    cohavora::core::VideoThermalPowerLevel video_thermal_power_level_ =
        cohavora::core::VideoThermalPowerLevel::Normal;
    int max_concurrent_hw_h264_sessions_ =
        cohavora::core::DefaultPlatformMaxConcurrentHwH264Sessions();
    asio::strand<asio::any_io_executor> send_layer_strand_;
    bool send_layer_reconcile_in_flight_ = false;
    bool send_layer_reconcile_dirty_ = false;
    uint64_t send_layer_reconcile_generation_ = 0;
    uint64_t send_layer_reconcile_epoch_ = 0;
    std::shared_ptr<asio::steady_timer> send_layer_hysteresis_timer_;
    std::chrono::steady_clock::time_point send_layer_hysteresis_deadline_{};
    uint64_t send_layer_hysteresis_seq_ = 0;
    std::unordered_map<const Track*, PublishedVideoSenderActivity>
        published_video_sender_activity_;
    std::unordered_map<const Track*, std::vector<std::function<void()>>>
        published_sender_crypto_retires_;
    std::set<const Track*> reconnect_republish_tracks_;
    std::atomic<unsigned> media_publish_admissions_{0};
    // Keep even Off publications on their admitted policy, including restart.
    std::unordered_map<const Track*, std::shared_ptr<void>> media_publication_policies_;
    // A media sender is changed before the remote SDP answer can commit the
    // public map mutation. Keep that intent through recovery so a failed
    // renegotiation never republishes a track the user removed.
    struct PendingLocalUnpublish {
        uint64_t generation = 0;
        std::shared_ptr<TrackPublication> publication;
        bool sender_removed = false;
        bool negotiation_retry_available = false;
    };
    std::unordered_map<std::string, PendingLocalUnpublish> pending_local_unpublishes_;
    std::vector<std::shared_ptr<proto::SignalResponse>> deferred_room_messages_;

    std::atomic<uint64_t> operation_sequence_{1};
    std::atomic<uint64_t> local_publication_epoch_{1};
    std::weak_ptr<telemetry::SessionTelemetry> session_telemetry_;
    std::atomic<uint64_t> session_generation_{0};
    // Identifies the Connect attempt that installed the current shared
    // Signal/Room/WebRTC bundle. Validity may advance before cleanup runs, so
    // it cannot also serve as the resource owner token.
    uint64_t installed_session_generation_ = 0;
    uint64_t subscription_session_generation_ = 0;
    uint64_t next_subscription_revision_ = 1;
    uint64_t next_subscription_sender_operation_ = 1;
    bool session_auto_subscribe_ = true;
    bool subscription_recovery_barrier_ = false;
    std::string subscription_room_sid_;
    std::map<SubscriptionIntentKey, RemoteSubscriptionIntent> subscription_intents_;
    std::map<SubscriptionIntentKey, PendingSubscriptionUpdate> pending_subscription_updates_;
    bool subscription_sender_active_ = false;
    uint64_t subscription_sender_session_ = 0;
    uint64_t subscription_sender_operation_ = 0;
    uint64_t remote_media_coordinator_session_ = 0;
    uint64_t remote_media_native_generation_ = 0;
    uint64_t remote_media_catalog_revision_ = 0;
    uint64_t remote_media_policy_revision_ = 0;
    uint64_t remote_media_recovery_epoch_ = 0;
    bool remote_media_plan_active_ = false;
    bool remote_media_recovery_pending_ = false;
    std::string remote_media_recovery_token_;
    RemoteMediaRecoveryHandler remote_media_recovery_handler_;
    OperationTimeouts operation_timeouts_;
    int primary_pc_type_ = 0;
    bool require_media_connection_ = true;
    bool suppress_next_connected_event_ = false;

    // Lightweight lock dedicated to media dispatch (decoupled from room_mutex_ to avoid AB-BA deadlocks in 60FPS callbacks)
    mutable std::mutex remote_media_mutex_;
    std::vector<std::weak_ptr<Track>> remote_video_tracks_;
    std::vector<std::weak_ptr<Track>> remote_audio_tracks_;

    // Reconnect control
    int reconnect_attempts_ = 0;
    static constexpr int kMaxReconnectAttempts = 5;
    static constexpr std::chrono::milliseconds kBaseReconnectDelay{100};
    static constexpr std::chrono::milliseconds kMaxReconnectDelay{1000};
    static constexpr std::chrono::milliseconds kIceDisconnectGracePeriod{5000};
    uint64_t ice_disconnect_watch_seq_[2]{0, 0};
    std::shared_ptr<asio::steady_timer> ice_disconnect_timers_[2];
    bool reconnect_active_ = false;
    bool full_reconnect_requested_ = false;
    // A server-issued LeaveRequest with DISCONNECT is authoritative. It must
    // not be mistaken for a transient signal socket close and retried.
    bool reconnect_disabled_ = false;
    bool server_disconnect_finalizing_ = false;
    RoomDisconnectReason disconnect_reason_ = RoomDisconnectReason::Unknown;

    // Track recovery records
    struct PublishedTrackRecord {
        std::shared_ptr<Track> track;
        std::string previous_sid;
    };
    std::vector<PublishedTrackRecord> published_track_records_;

    // Downstream Track duplicate-attachment guard
    std::set<std::string> processed_remote_track_ids_;

    // === Aligned with Flutter: PendingTrackQueue staging queue and Stream ID unpacking ===
    struct PendingTrack {
        uint64_t generation = 0;
        webrtc::scoped_refptr<webrtc::MediaStreamTrackInterface> track;
        webrtc::scoped_refptr<webrtc::RtpReceiverInterface> receiver;
        std::string participant_sid;
        std::string track_sid;
        std::chrono::steady_clock::time_point expires_at;
    };
    std::map<std::string, std::vector<PendingTrack>> pending_track_queue_;

    static std::pair<std::string, std::string> UnpackStreamId(const std::string& packed);
    void AttachRemoteTrackToParticipant(
        std::shared_ptr<RemoteParticipant> participant,
        webrtc::scoped_refptr<webrtc::MediaStreamTrackInterface> track,
        webrtc::scoped_refptr<webrtc::RtpReceiverInterface> receiver,
        const std::string& track_sid, uint64_t generation = 0);
    void FlushPendingTracks(const std::string& participant_sid, uint64_t generation);
    void RemoveExpiredPendingTracks();

    // Internal private methods
    asio::awaitable<void> AttemptReconnect(
        uint64_t owner_generation,
        std::shared_ptr<telemetry::SessionTelemetry> telemetry_owner,
        std::string telemetry_operation_id);
    asio::awaitable<void> WaitForRemoteMediaRecoveryHandshake(
        uint64_t owner_generation,
        std::chrono::steady_clock::time_point deadline);
    asio::awaitable<void> RepublishLocalTracks(uint64_t generation);
    asio::awaitable<void> RestartIceConnections(
        std::shared_ptr<proto::ReconnectResponse> reconnect_response,
        std::chrono::milliseconds attempt_timeout);
    void RecordPublishedTracks();
    std::vector<std::shared_ptr<RoomListener>> GetListenersSnapshot() const;
    Track::StatsProvider MakeTrackStatsProvider(
        std::string rtc_track_id,
        uint64_t generation,
        bool is_publisher);

    std::optional<RtcConfig> session_rtc_config_;
    std::string session_signal_url_;
    bool session_enable_packet_trailer_ = false;

private:
    // Protected by room_mutex_ together with the native generation check.
    std::shared_ptr<DataStreamReaderBudget> incoming_reader_budget_ =
        std::make_shared<DataStreamReaderBudget>();
    std::unique_ptr<IncomingDataStreamAssembler> incoming_data_streams_ =
        std::make_unique<IncomingDataStreamAssembler>(
            IncomingDataStreamAssembler::Limits{}, incoming_reader_budget_);
    template <typename Reader> struct IncomingReader {
        std::shared_ptr<Reader> reader;
        EncryptionType encryption_type;
        SenderContext sender;
        std::optional<RpcPacket> rpc;
        std::shared_ptr<E2eeManager> policy;
        uint64_t policy_revision = 0;
    };
    std::unordered_map<std::string, IncomingReader<TextStreamReader>> active_text_readers_;
    std::unordered_map<std::string, IncomingReader<ByteStreamReader>> active_byte_readers_;
    std::unordered_map<std::string, TextStreamHandler> text_stream_handlers_;
    std::unordered_map<std::string, ByteStreamHandler> byte_stream_handlers_;
    struct StreamHandlerLimiter {
        static constexpr size_t kMaxConcurrent = 64;
        std::atomic<size_t> active{0};
    };
    std::shared_ptr<StreamHandlerLimiter> stream_handler_limiter_ =
        std::make_shared<StreamHandlerLimiter>();
    struct ActiveTranscriptionSegmentEntry {
        std::string map_key;
        std::string speaker_key;
        std::string speaker_identity;
        std::string segment_id;
        std::string last_stream_id;
        std::string track_sid;
        std::string text;
        std::string source_text;
        std::string source_language;
        bool is_translated = false;
        std::string language;
        std::string emitted_final_text;
        bool pending_replace = false;
        bool generated = false;
        bool has_explicit_final = false;
        bool explicit_final_value = false;
        bool emitted_final = false;
        int64_t first_received_time_ms = 0;
        int64_t last_received_time_ms = 0;
    };
    struct ActiveTranscriptionStreamEntry {
        std::string segment_map_key;
        std::string speaker_identity;
        std::string sender_identity;
        std::string track_sid;
        SenderContext sender;
        bool generated = false;
    };
    static constexpr size_t kMaxActiveTranscriptionSegments = 128;
    std::unordered_map<std::string, ActiveTranscriptionSegmentEntry> active_transcription_segments_;
    std::unordered_map<std::string, ActiveTranscriptionStreamEntry> active_transcription_streams_;
    std::unordered_map<std::string, IncomingDataStreamAssembler::TimePoint>
        incoming_stream_deadlines_;
    std::shared_ptr<asio::steady_timer> incoming_stream_cleanup_timer_;
};

// Evaluates the effective screen-share resolution ceiling imposed by the
// selected codec/encoder preference at the target frame rate (e.g. for UI
// previews in Settings and the Start Screen Share picker).
ScreenShareQualityConstraint EvaluateScreenShareCodecCeiling(
    const std::string& requested_codec,
    const std::string& encoder_preference,
    int fps,
    const std::vector<std::string>& server_enabled_codecs = {},
    bool encrypted = false);

} // namespace livekit
