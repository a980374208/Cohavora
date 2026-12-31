// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::net_protocol {

inline constexpr uint16_t kWsCloseCodeSessionKicked = 4001;
inline constexpr int32_t kWsConnectTimeoutMs = 10000;
inline constexpr int32_t kWsHeartbeatIntervalMs = 20000;
inline constexpr int32_t kWsSilenceTimeoutMs = 50000;
inline constexpr int32_t kWsForegroundProbeTimeoutMs = 4000;
inline constexpr int64_t kWsRetryInitialMs = 500;
inline constexpr int64_t kWsRetryMaximumMs = 30000;
inline constexpr size_t kMaxFixedPresenceWatchIds = 500;
inline constexpr size_t kMaxViewportPresenceWatchIds = 200;
inline constexpr size_t kMaxGuildWatchIds = 200;

enum class EventStreamState : int32_t {
    Disconnected = 0,
    Connecting = 1,
    Connected = 2,
    Reconnecting = 3,
};

enum class EventStreamAuthFailureKind : int32_t {
    None = 0,
    DuplicatedLogin = 1,
    TokenInvalid = 2,
    PasswordChanged = 3,
    AccountDisabled = 4,
    TokenRevoked = 5,
    ServiceUnavailable = 6,
};

enum class ManualPresenceStatus : int32_t {
    Online = 0,
    Away = 1,
};

enum class EventStreamFrameType : int32_t {
    Unknown = 0,
    HelloOk = 1,
    Pong = 2,
    SessionKicked = 3,
    ContactRelationUpdated = 4,
    ContactRequestReceived = 5,
    ContactRequestHandled = 6,
    OrgTreeUpdated = 7,
    MeetingInvited = 8,
    PresenceChangedBatch = 9,
    CallIncoming = 10,
    CallAccepted = 11,
    CallRejected = 12,
    CallCancelled = 13,
    CallTimeout = 14,
    SessionDevicesChanged = 15,
    CallHandledElsewhere = 16,
    GuildJoined = 17,
    GuildLeft = 18,
    GuildStructureUpdated = 19,
    GuildMemberRoleUpdated = 20,
    GuildVoiceStateUpdated = 21,
    ChannelMessageCreated = 22,
    ChannelMessageUpdated = 23,
    ChannelMessageDeleted = 24,
    DmMessageCreated = 25,
};

struct ParsedEventFrame {
    EventStreamFrameType kind = EventStreamFrameType::Unknown;
    std::string type;
    int64_t seq = 0;
    int64_t timestamp_ms = 0;
    std::string payload_json;
};

struct EventStreamHello {
    int64_t server_time_ms = 0;
    int64_t latest_seq = 0;
    bool sync_reset_required = false;
    std::vector<ParsedEventFrame> missed_events;
    bool has_active_incoming_call = false;
    std::string active_incoming_call_json;
    bool has_self_presence = false;
    std::string self_presence_json;
    bool has_active_sessions = false;
    std::string active_sessions_json;
};

std::optional<ParsedEventFrame> ParseEventStreamFrame(std::string_view json_text);
EventStreamHello ParseEventStreamHelloPayload(std::string_view payload_json);
EventStreamFrameType ClassifyEventStreamFrameType(std::string_view type_name) noexcept;
EventStreamAuthFailureKind ClassifyEventStreamAuthFailure(
    uint32_t http_status,
    std::string_view handshake_detail) noexcept;
std::string BuildCallAcceptedAckFrameJson(std::string_view call_id);
std::string BuildGuildWatchFrameJson(const std::vector<std::string>& guild_ids);

struct WsConnectRequest {
    uint64_t connection_id = 0;
    std::string url;
    std::string token;
    std::string operation_id;
    bool allow_insecure_ws = false;
    int32_t connect_timeout_ms = kWsConnectTimeoutMs;
};

struct WsTransportHooks {
    std::function<void(const WsConnectRequest& req)> ws_connect;
    std::function<void(uint64_t connection_id, std::string_view text)> ws_send_text;
    std::function<void(uint64_t connection_id, uint16_t code, std::string_view reason)> ws_close;
    std::function<void(uint64_t timer_id, int32_t delay_ms)> schedule_timer;
    std::function<void(uint64_t timer_id)> cancel_timer;
    std::function<int64_t()> now_ms;
    std::function<int32_t()> jitter_permille; // optional 0..999

    std::function<void(EventStreamState state)> on_state_changed;
    std::function<void(const EventStreamHello& hello)> on_hello;
    std::function<void(const ParsedEventFrame& frame)> on_event;
    std::function<void(int64_t seq)> on_sync_seq_advanced;
    std::function<void()> on_sync_reset_required;
    std::function<void(std::string_view reason)> on_session_kicked;
    std::function<void(std::string_view reason)> on_session_auth_rejected;
    bool auto_ack_events = true;
};

// Option B pure C++ stateful WebSocket `/ws/events` protocol engine.
class UserEventStreamEngine {
public:
    explicit UserEventStreamEngine(WsTransportHooks hooks = {});
    ~UserEventStreamEngine();

    void SetDebugHttpEnabled(bool enabled) noexcept { debug_http_enabled_ = enabled; }
    void SetEndpoint(std::string_view http_base_url);
    void SetCredentials(std::string_view token, uint64_t auth_generation);
    void ClearCredentials();
    void SetInitialSinceSeq(int64_t seq, bool force_reset = false);
    void SetManualPresenceStatus(ManualPresenceStatus status);

    void Start();
    void Stop();
    void NotifyForegroundResume();

    void SendPresenceWatch(const std::vector<std::string>* fixed_user_ids,
                           const std::vector<std::string>* viewport_user_ids);
    void SendGuildWatch(const std::vector<std::string>& guild_ids);

    void AckEventDelivered(int64_t seq);

    // Host transport event ingestion
    void OnWsOpen(uint64_t connection_id);
    void OnWsTextFrame(uint64_t connection_id, std::string_view json_text);
    void OnWsClosed(uint64_t connection_id, uint16_t close_code, std::string_view reason);
    void OnWsError(uint64_t connection_id, uint32_t http_status, std::string_view detail);
    void OnTimerFired(uint64_t timer_id);

    [[nodiscard]] EventStreamState State() const noexcept { return state_; }
    [[nodiscard]] int64_t LastSeq() const noexcept { return last_seq_; }
    [[nodiscard]] uint64_t ActiveConnectionId() const noexcept { return active_connection_id_; }
    [[nodiscard]] int32_t RetryAttempt() const noexcept { return retry_attempt_; }

private:
    enum class TimerKind {
        Reconnect,
        Heartbeat,
        SilenceWatchdog,
        ForegroundProbe,
    };

    void BeginConnectAttempt();
    void SetState(EventStreamState next);
    void DispatchParsedFrame(const ParsedEventFrame& frame);
    void SendPingFrame();
    void SendCachedPresenceWatch();
    void SendCachedGuildWatch();
    void ArmTimer(TimerKind kind, int32_t delay_ms);
    void CancelTimerKind(TimerKind kind);
    void CancelAllTimers();
    void ScheduleReconnect();
    std::string NextOperationId();

    WsTransportHooks hooks_;
    bool debug_http_enabled_ = false;
    bool started_ = false;
    EventStreamState state_ = EventStreamState::Disconnected;
    std::string http_base_url_;
    std::string token_;
    uint64_t auth_generation_ = 1;
    uint64_t active_connection_id_ = 0;
    int64_t last_seq_ = 0;
    int32_t retry_attempt_ = 0;
    ManualPresenceStatus manual_status_ = ManualPresenceStatus::Online;

    bool has_fixed_watch_ = false;
    std::vector<std::string> cached_fixed_watch_;
    bool has_viewport_watch_ = false;
    std::vector<std::string> cached_viewport_watch_;
    bool has_guild_watch_ = false;
    std::vector<std::string> cached_guild_watch_;

    uint64_t next_timer_id_ = 0;
    uint64_t op_serial_ = 0;
    uint64_t reconnect_timer_id_ = 0;
    uint64_t heartbeat_timer_id_ = 0;
    uint64_t silence_timer_id_ = 0;
    uint64_t fg_probe_timer_id_ = 0;
};

} // namespace cohavora::net_protocol
