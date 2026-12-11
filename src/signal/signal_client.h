// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "coro_allocator.h"
#include <memory>
#include <string>
#include <vector>
#include <chrono>
#include <functional>
#include <system_error>
#include <atomic>
#include <mutex>
#include <shared_mutex>
#include <queue>
#include <thread>
#include <optional>
#include "websocket_client.h"
#include "signal_stream.h"
#include "livekit_models.pb.h"
#include "operation.h"

// Forward declare generated protobuf messages
namespace livekit {
namespace diagnostic { class SdpNegotiationTrace; }
namespace proto {
class JoinRequest;
class JoinResponse;
class ReconnectResponse;
class SignalRequest;
class SignalResponse;
}
}

namespace livekit {

inline constexpr int kLiveKitSignalProtocolVersion = 17;

struct IceServer {
    std::vector<std::string> urls;
    std::string username;
    std::string password;
};

enum class IceTransportType {
    All = 0,
    Relay = 1,
    NoHost = 2,
};

enum class ContinualGatheringPolicy {
    GatherOnce = 0,
    GatherContinually = 1,
};

struct RtcConfig {
    IceTransportType ice_transport_type = IceTransportType::All;
    ContinualGatheringPolicy continual_gathering_policy = ContinualGatheringPolicy::GatherContinually;
    std::vector<IceServer> ice_servers;
    bool force_relay = false;
};

struct SignalEvent {
    enum Type {
        Message,
        Close
    } type;
    std::shared_ptr<proto::SignalResponse> message;
    std::string close_reason;
};

using SignalEventHandler = std::function<void(const SignalEvent&)>;

struct SignalSdkOptions {
    std::string sdk = "cpp";
    std::optional<std::string> sdk_version = "0.1.0";
};

struct SignalOptions {
    bool auto_subscribe = true;
    bool adaptive_stream = false;
    std::optional<bool> auto_subscribe_data_track;
    SignalSdkOptions sdk_options;
    bool single_peer_connection = true;
    bool create_webrtc_pc = true; // Toggle actual creation of WebRTC PC instances
    bool eager_publish_data_channel = false; // Eagerly negotiate publisher PC for data-only sessions
    // Plaintext signaling is an explicit application policy (for example --debug).
    // The native SDK fails closed unless its owner opts in for this session.
    bool allow_insecure_transport = false;
    bool enable_packet_trailer = false;
    std::optional<RtcConfig> rtc_config;
    std::chrono::milliseconds connect_timeout = std::chrono::seconds(5);
    std::chrono::milliseconds reconnect_timeout = std::chrono::seconds(5);
    OperationTimeouts timeouts;
    std::optional<std::function<bool(asio::ssl::context&)>> tls_trust_policy;
    size_t initial_connect_retries = 0;
    std::chrono::milliseconds initial_connect_retry_delay{std::chrono::milliseconds(300)};
};

class SignalClient;

struct ConnectResult {
    std::shared_ptr<SignalClient> client;
    std::shared_ptr<proto::JoinResponse> join_response;
    std::error_code error;
};

struct RestartResult {
    std::shared_ptr<proto::ReconnectResponse> reconnect_response;
    std::error_code error;
};

class SignalClient : public std::enable_shared_from_this<SignalClient> {
public:
    static asio::awaitable<ConnectResult> Connect(
                        std::string url_str,
                        std::string token,
                        SignalOptions options,
                        std::optional<std::vector<uint8_t>> publisher_offer_sdp, // serialized SessionDescription
                        SignalEventHandler event_handler);
    static proto::JoinRequest BuildJoinRequest(
        const SignalOptions& options,
        bool reconnect = false,
        const std::string& participant_sid = "",
        const std::optional<std::vector<uint8_t>>& publisher_offer_sdp = std::nullopt);

    SignalClient(const std::string& url_str,
                 const std::string& token,
                 const SignalOptions& options,
                 bool single_pc_mode_active,
                 std::shared_ptr<proto::JoinResponse> join_response,
                 SignalEventHandler event_handler,
                 asio::any_io_executor executor);
    ~SignalClient();

    // Restart connection, returns awaitable RestartResult
    asio::awaitable<RestartResult> Restart(
        std::optional<std::chrono::milliseconds> attempt_timeout = std::nullopt);

    // Call by engine once fully connected
    void SetReconnected();

    // Update JWT / reconnect base URL cleanly (e.g. token refresh or RoomMoved).
    void UpdateToken(const std::string& token);
    bool SetOverrideUrl(const std::string& url_str);

    // Set signaling events ready and dispatch buffered events
    void SetEventReady();

    // Send a message
    void Send(const proto::SignalRequest& req,
              std::shared_ptr<diagnostic::SdpNegotiationTrace> trace = {});

    // Transactional send. Unlike Send(), this does not silently queue or drop
    // the request and only completes after the active stream accepted it.
    asio::awaitable<void> SendAsync(const proto::SignalRequest& req,
        std::shared_ptr<diagnostic::SdpNegotiationTrace> trace = {});

    // Send update track settings request to server for Adaptive Stream
    void SendUpdateTrackSettings(const std::string& track_sid,
                                 bool disabled,
                                 proto::VideoQuality quality = proto::VideoQuality::HIGH,
                                 uint32_t width = 0,
                                 uint32_t height = 0,
                                 uint32_t fps = 0,
                                 uint32_t priority = 0);

    // Send update subscription request to server for subscribing / unsubscribing tracks
    void SendUpdateSubscription(const std::vector<std::string>& track_sids, bool subscribe, const std::string& participant_sid = "");

    // Send data track lifecycle and subscription signaling
    void SendPublishDataTrackRequest(uint16_t pub_handle,
                                     const std::string& name,
                                     proto::Encryption::Type encryption = proto::Encryption::NONE);
    void SendUnpublishDataTrackRequest(uint16_t pub_handle);
    void SendUpdateDataSubscription(const std::string& track_sid,
                                    bool subscribe,
                                    std::optional<uint32_t> target_fps = std::nullopt);

    // Close signaling connection
    void Close();

    // Accessors
    std::shared_ptr<proto::JoinResponse> join_response() const { return join_response_; }
    SignalOptions options() const { return options_; }
    std::string url() const;
    std::string token() const;
    uint32_t next_request_id() { return request_id_.fetch_add(1); }
    bool is_single_pc_mode_active() const { return single_pc_mode_active_; }
    bool is_connected() const;

private:
    friend class SignalClientSecurityInspectionAccess;
    friend class RoomConnectAttemptInspectionAccess;
    void StartHeartbeat();
    void StopHeartbeat();
    void EnqueueRequestLocked(proto::SignalRequest req);
    void FlushQueue();
    void HandleIncomingMessage(std::shared_ptr<proto::SignalResponse> msg);
    bool CommitAttemptEventsOrOverflow(
        std::vector<std::shared_ptr<proto::SignalResponse>>&& events);
    void EnqueueOrDispatchSignalMessage(std::shared_ptr<proto::SignalResponse> msg);
    void HandleClose(const std::string& reason);
    void HandleHeartbeatFailure(const std::error_code& error);
    
    // Coroutine internals
    asio::awaitable<void> HeartbeatLoop(
        uint32_t interval_sec,
        uint32_t timeout_sec,
        uint64_t generation);
    asio::awaitable<std::shared_ptr<proto::JoinResponse>> ConnectInternal(
        const std::optional<std::vector<uint8_t>>& publisher_offer_sdp);
    asio::awaitable<std::shared_ptr<proto::ReconnectResponse>> ReconnectInternal(
        std::optional<std::chrono::milliseconds> attempt_timeout);
    asio::awaitable<std::shared_ptr<proto::JoinResponse>> ConnectAtUrlInternal(
        const std::string& base_url,
        const std::optional<std::vector<uint8_t>>& publisher_offer_sdp,
        bool allow_redirect = true);
    asio::awaitable<std::shared_ptr<proto::JoinResponse>> TryConnectInternal(const std::string& connect_url);
    asio::awaitable<std::shared_ptr<proto::JoinResponse>> FallbackRegionsInternal(
        const std::error_code& last_error,
        const std::optional<std::vector<uint8_t>>& publisher_offer_sdp);
    asio::awaitable<void> ValidateInternal(const std::string& url_str, const std::string& token);

private:
    // Network resources
    asio::any_io_executor executor_;
    std::unique_ptr<asio::ssl::context> ssl_ctx_;

    // Connection states
    std::shared_ptr<SignalStream> stream_;
    mutable std::shared_mutex stream_mutex_; // Protects stream_ swaps

    mutable std::mutex url_mutex_;
    std::string url_;
    SignalOptions options_;
    bool single_pc_mode_active_ = false;
    std::shared_ptr<proto::JoinResponse> join_response_;
    mutable std::mutex event_handler_mutex_;
    SignalEventHandler event_handler_;
    std::atomic<bool> closed_{false};

    std::atomic<bool> reconnecting_{false};
    std::atomic<uint32_t> request_id_{1};

    mutable std::mutex token_mutex_;
    std::string token_;
    bool secure_transport_required_ = false;

    // Queued mutations during reconnect
    static constexpr size_t kMaxQueuedRequests = 256;
    std::mutex queue_mutex_;
    std::vector<proto::SignalRequest> queued_requests_;
    bool flush_in_progress_{false};
    asio::strand<asio::any_io_executor> send_strand_;

    // Heartbeats
    std::atomic<bool> heartbeat_active_{false};
    std::atomic<uint64_t> heartbeat_generation_{0};
    asio::strand<asio::any_io_executor> heartbeat_strand_;
    mutable std::mutex heartbeat_timer_mutex_;
    std::shared_ptr<asio::steady_timer> heartbeat_timer_;
    std::atomic<std::chrono::steady_clock::time_point> last_received_time_;
    std::atomic<int64_t> last_rtt_{0};

    // Event Buffering
    static constexpr size_t kMaxPreReadyBufferedEvents = 2048;
    enum class EventDeliveryPhase : uint8_t {
        Buffering = 0,
        Draining = 1,
        Ready = 2,
    };
    std::mutex event_buffer_mutex_;
    std::vector<std::shared_ptr<proto::SignalResponse>> buffered_events_;
    EventDeliveryPhase event_phase_{EventDeliveryPhase::Buffering};
};

} // namespace livekit
