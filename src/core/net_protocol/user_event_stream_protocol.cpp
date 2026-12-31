// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/net_protocol/user_event_stream_protocol.h"

#include "src/core/json/fast_json.h"
#include "src/core/net_protocol/service_endpoint_policy.h"
#include "src/core/security/safe_log_redactor.h"
#include "src/core/user_event_retry_policy.h"

#if !defined(COHAVORA_HAS_YYJSON)
#include <nlohmann/json.hpp>
#endif

#include <algorithm>
#include <cctype>
#include <charconv>
#include <limits>

namespace cohavora::net_protocol {
namespace {

std::string TrimAscii(std::string_view s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])) != 0) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])) != 0) --end;
    return std::string(s.substr(start, end - start));
}

#if defined(COHAVORA_HAS_YYJSON)
int64_t ReadFrameInt64(yyjson_val* obj, const char* key) noexcept {
    if (!obj || !yyjson_is_obj(obj)) {
        return 0;
    }
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || yyjson_is_null(v)) {
        return 0;
    }
    if (yyjson_is_str(v)) {
        const char* s = yyjson_get_str(v);
        const size_t len = yyjson_get_len(v);
        int64_t val = 0;
        const auto [ptr, ec] = std::from_chars(s, s + len, val, 10);
        return (ec == std::errc{} && ptr == s + len) ? val : 0;
    }
    if (yyjson_is_sint(v)) return yyjson_get_sint(v);
    if (yyjson_is_uint(v)) {
        const uint64_t u = yyjson_get_uint(v);
        return u <= static_cast<uint64_t>((std::numeric_limits<int64_t>::max)())
                   ? static_cast<int64_t>(u)
                   : 0;
    }
    if (yyjson_is_real(v)) {
        return static_cast<int64_t>(yyjson_get_real(v));
    }
    return 0;
}

std::optional<ParsedEventFrame> ParseEventObject(yyjson_val* root) {
    if (!root || !yyjson_is_obj(root)) {
        return std::nullopt;
    }
    const auto type_sv = cohavora::json::GetStringView(root, "type");
    if (!type_sv) {
        return std::nullopt;
    }
    const std::string type = TrimAscii(*type_sv);
    if (type.empty()) {
        return std::nullopt;
    }
    ParsedEventFrame frame;
    frame.type = type;
    frame.kind = ClassifyEventStreamFrameType(type);
    frame.seq = ReadFrameInt64(root, "seq");
    frame.timestamp_ms = ReadFrameInt64(root, "timestampMs");
    if (yyjson_val* payload = yyjson_obj_get(root, "payload"); payload && yyjson_is_obj(payload)) {
        if (auto serialized = cohavora::json::WriteVal(payload)) {
            frame.payload_json = std::move(*serialized);
        } else {
            frame.payload_json = "{}";
        }
    } else {
        frame.payload_json = "{}";
    }
    return frame;
}
#else
int64_t ReadFrameInt64(const nlohmann::json& obj, const char* key) {
    if (!obj.is_object() || !obj.contains(key) || obj[key].is_null()) {
        return 0;
    }
    const auto& v = obj[key];
    if (v.is_string()) {
        try {
            size_t pos = 0;
            const std::string s = v.get<std::string>();
            const long long val = std::stoll(s, &pos, 10);
            return pos == s.size() ? static_cast<int64_t>(val) : 0;
        } catch (...) {
            return 0;
        }
    }
    if (v.is_number_integer()) return v.get<int64_t>();
    if (v.is_number_unsigned()) {
        const uint64_t u = v.get<uint64_t>();
        return u <= static_cast<uint64_t>((std::numeric_limits<int64_t>::max)())
                   ? static_cast<int64_t>(u)
                   : 0;
    }
    if (v.is_number_float()) {
        return static_cast<int64_t>(v.get<double>());
    }
    return 0;
}

std::optional<ParsedEventFrame> ParseEventObject(const nlohmann::json& root) {
    if (!root.is_object() || !root.contains("type") || !root["type"].is_string()) {
        return std::nullopt;
    }
    const std::string type = TrimAscii(root["type"].get<std::string>());
    if (type.empty()) {
        return std::nullopt;
    }
    ParsedEventFrame frame;
    frame.type = type;
    frame.kind = ClassifyEventStreamFrameType(type);
    frame.seq = ReadFrameInt64(root, "seq");
    frame.timestamp_ms = ReadFrameInt64(root, "timestampMs");
    if (root.contains("payload") && root["payload"].is_object()) {
        frame.payload_json = root["payload"].dump();
    } else {
        frame.payload_json = "{}";
    }
    return frame;
}
#endif

std::vector<std::string> ClampIds(const std::vector<std::string>& ids, size_t max_count) {
    std::vector<std::string> out;
    out.reserve((std::min)(ids.size(), max_count));
    for (const auto& raw : ids) {
        std::string trimmed = TrimAscii(raw);
        if (trimmed.empty()) continue;
        if (std::find(out.begin(), out.end(), trimmed) != out.end()) continue;
        out.push_back(std::move(trimmed));
        if (out.size() >= max_count) break;
    }
    return out;
}

std::string ExtractCallIdFromAcceptedPayload(std::string_view payload_json) {
#if defined(COHAVORA_HAS_YYJSON)
    auto doc = cohavora::json::ParseReadOnly(payload_json);
    yyjson_val* root = doc ? yyjson_doc_get_root(doc.get()) : nullptr;
    if (!root || !yyjson_is_obj(root)) {
        return {};
    }
    if (yyjson_val* session = yyjson_obj_get(root, "session"); session && yyjson_is_obj(session)) {
        if (const auto id = cohavora::json::GetStringView(session, "callID")) {
            std::string trimmed = TrimAscii(*id);
            if (!trimmed.empty()) return trimmed;
        }
    }
    if (const auto id = cohavora::json::GetStringView(root, "callID")) {
        return TrimAscii(*id);
    }
    return {};
#else
    auto root = nlohmann::json::parse(payload_json, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        return {};
    }
    if (root.contains("session") && root["session"].is_object()) {
        const auto& session = root["session"];
        if (session.contains("callID") && session["callID"].is_string()) {
            std::string trimmed = TrimAscii(session["callID"].get<std::string>());
            if (!trimmed.empty()) return trimmed;
        }
    }
    if (root.contains("callID") && root["callID"].is_string()) {
        return TrimAscii(root["callID"].get<std::string>());
    }
    return {};
#endif
}

} // namespace

std::string BuildCallAcceptedAckFrameJson(std::string_view call_id) {
    const std::string trimmed = TrimAscii(call_id);
    if (trimmed.empty()) {
        return {};
    }
#if defined(COHAVORA_HAS_YYJSON)
    auto doc = cohavora::json::NewMutDoc();
    if (!doc) return {};
    yyjson_mut_val* frame = yyjson_mut_obj(doc.get());
    yyjson_mut_doc_set_root(doc.get(), frame);
    yyjson_mut_obj_add_str(doc.get(), frame, "type", "call.accepted.ack");
    yyjson_mut_obj_add_strn(doc.get(), frame, "callID", trimmed.data(), trimmed.size());
    if (auto serialized = cohavora::json::WriteMutDoc(doc.get())) {
        return std::move(*serialized);
    }
    return {};
#else
    return std::string("{\"type\":\"call.accepted.ack\",\"callID\":") +
           nlohmann::json(trimmed).dump() + "}";
#endif
}

std::string BuildGuildWatchFrameJson(const std::vector<std::string>& guild_ids) {
    const auto clamped = ClampIds(guild_ids, kMaxGuildWatchIds);
#if defined(COHAVORA_HAS_YYJSON)
    auto doc = cohavora::json::NewMutDoc();
    if (!doc) return {};
    yyjson_mut_val* frame = yyjson_mut_obj(doc.get());
    yyjson_mut_doc_set_root(doc.get(), frame);
    yyjson_mut_obj_add_str(doc.get(), frame, "type", "guild.watch");
    yyjson_mut_val* arr = yyjson_mut_arr(doc.get());
    for (const auto& id : clamped) {
        yyjson_mut_arr_add_strn(doc.get(), arr, id.data(), id.size());
    }
    yyjson_mut_obj_add_val(doc.get(), frame, "guildIDs", arr);
    if (auto serialized = cohavora::json::WriteMutDoc(doc.get())) {
        return std::move(*serialized);
    }
    return {};
#else
    nlohmann::json frame = nlohmann::json::object();
    frame["type"] = "guild.watch";
    frame["guildIDs"] = clamped;
    return frame.dump();
#endif
}

EventStreamFrameType ClassifyEventStreamFrameType(std::string_view type_name) noexcept {
    if (type_name == "hello_ok") return EventStreamFrameType::HelloOk;
    if (type_name == "pong") return EventStreamFrameType::Pong;
    if (type_name == "session.kicked") return EventStreamFrameType::SessionKicked;
    if (type_name == "contact.relation_updated") return EventStreamFrameType::ContactRelationUpdated;
    if (type_name == "contact.request_received") return EventStreamFrameType::ContactRequestReceived;
    if (type_name == "contact.request_handled") return EventStreamFrameType::ContactRequestHandled;
    if (type_name == "org.tree_updated") return EventStreamFrameType::OrgTreeUpdated;
    if (type_name == "meeting.invited") return EventStreamFrameType::MeetingInvited;
    if (type_name == "presence.changed_batch") return EventStreamFrameType::PresenceChangedBatch;
    if (type_name == "call.incoming") return EventStreamFrameType::CallIncoming;
    if (type_name == "call.accepted") return EventStreamFrameType::CallAccepted;
    if (type_name == "call.rejected") return EventStreamFrameType::CallRejected;
    if (type_name == "call.cancelled") return EventStreamFrameType::CallCancelled;
    if (type_name == "call.timeout") return EventStreamFrameType::CallTimeout;
    if (type_name == "session.devices_changed") return EventStreamFrameType::SessionDevicesChanged;
    if (type_name == "call.handled_elsewhere") return EventStreamFrameType::CallHandledElsewhere;
    if (type_name == "guild.joined") return EventStreamFrameType::GuildJoined;
    if (type_name == "guild.left") return EventStreamFrameType::GuildLeft;
    if (type_name == "guild.structure_updated") return EventStreamFrameType::GuildStructureUpdated;
    if (type_name == "guild.member_role_updated") return EventStreamFrameType::GuildMemberRoleUpdated;
    if (type_name == "guild.voice_state_updated") return EventStreamFrameType::GuildVoiceStateUpdated;
    if (type_name == "channel.message_created") return EventStreamFrameType::ChannelMessageCreated;
    if (type_name == "channel.message_updated") return EventStreamFrameType::ChannelMessageUpdated;
    if (type_name == "channel.message_deleted") return EventStreamFrameType::ChannelMessageDeleted;
    if (type_name == "dm.message_created") return EventStreamFrameType::DmMessageCreated;
    return EventStreamFrameType::Unknown;
}

std::optional<ParsedEventFrame> ParseEventStreamFrame(std::string_view json_text) {
    if (json_text.empty()) {
        return std::nullopt;
    }
#if defined(COHAVORA_HAS_YYJSON)
    auto doc = cohavora::json::ParseReadOnly(json_text);
    yyjson_val* root = doc ? yyjson_doc_get_root(doc.get()) : nullptr;
    if (!root || !yyjson_is_obj(root)) {
        return std::nullopt;
    }
    return ParseEventObject(root);
#else
    auto root = nlohmann::json::parse(json_text, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        return std::nullopt;
    }
    return ParseEventObject(root);
#endif
}

EventStreamHello ParseEventStreamHelloPayload(std::string_view payload_json) {
    EventStreamHello hello;
#if defined(COHAVORA_HAS_YYJSON)
    auto doc = cohavora::json::ParseReadOnly(payload_json);
    yyjson_val* payload = doc ? yyjson_doc_get_root(doc.get()) : nullptr;
    if (!payload || !yyjson_is_obj(payload)) {
        return hello;
    }
    hello.server_time_ms = ReadFrameInt64(payload, "serverTimeMs");
    hello.latest_seq = ReadFrameInt64(payload, "latestSeq");
    if (yyjson_val* reset_v = yyjson_obj_get(payload, "syncResetRequired"); reset_v && yyjson_is_bool(reset_v)) {
        hello.sync_reset_required = yyjson_get_bool(reset_v);
    }
    if (yyjson_val* missed_v = yyjson_obj_get(payload, "missedEvents"); missed_v && yyjson_is_arr(missed_v)) {
        hello.missed_events.reserve(yyjson_arr_size(missed_v));
        size_t idx = 0, max_n = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(missed_v, idx, max_n, item) {
            if (auto frame = ParseEventObject(item)) {
                hello.missed_events.push_back(std::move(*frame));
            }
        }
    }
    if (yyjson_val* call_v = yyjson_obj_get(payload, "activeIncomingCall"); call_v && yyjson_is_obj(call_v)) {
        hello.has_active_incoming_call = true;
        if (auto s = cohavora::json::WriteVal(call_v)) {
            hello.active_incoming_call_json = std::move(*s);
        }
    }
    if (yyjson_val* self_v = yyjson_obj_get(payload, "selfPresence"); self_v && yyjson_is_obj(self_v)) {
        hello.has_self_presence = true;
        if (auto s = cohavora::json::WriteVal(self_v)) {
            hello.self_presence_json = std::move(*s);
        }
    }
    if (yyjson_val* sess_v = yyjson_obj_get(payload, "activeSessions"); sess_v && yyjson_is_arr(sess_v)) {
        hello.has_active_sessions = true;
        if (auto s = cohavora::json::WriteVal(sess_v)) {
            hello.active_sessions_json = std::move(*s);
        }
    }
    return hello;
#else
    auto payload = nlohmann::json::parse(payload_json, nullptr, false);
    if (payload.is_discarded() || !payload.is_object()) {
        return hello;
    }
    hello.server_time_ms = ReadFrameInt64(payload, "serverTimeMs");
    hello.latest_seq = ReadFrameInt64(payload, "latestSeq");
    if (payload.contains("syncResetRequired") && payload["syncResetRequired"].is_boolean()) {
        hello.sync_reset_required = payload["syncResetRequired"].get<bool>();
    }
    if (payload.contains("missedEvents") && payload["missedEvents"].is_array()) {
        for (const auto& item : payload["missedEvents"]) {
            if (auto frame = ParseEventObject(item)) {
                hello.missed_events.push_back(std::move(*frame));
            }
        }
    }
    if (payload.contains("activeIncomingCall") && payload["activeIncomingCall"].is_object()) {
        hello.has_active_incoming_call = true;
        hello.active_incoming_call_json = payload["activeIncomingCall"].dump();
    }
    if (payload.contains("selfPresence") && payload["selfPresence"].is_object()) {
        hello.has_self_presence = true;
        hello.self_presence_json = payload["selfPresence"].dump();
    }
    if (payload.contains("activeSessions") && payload["activeSessions"].is_array()) {
        hello.has_active_sessions = true;
        hello.active_sessions_json = payload["activeSessions"].dump();
    }
    return hello;
#endif
}

EventStreamAuthFailureKind ClassifyEventStreamAuthFailure(
    uint32_t http_status,
    std::string_view handshake_detail) noexcept {
    if (http_status != 401u && http_status != 403u) {
        return EventStreamAuthFailureKind::None;
    }
    std::string lower;
    lower.reserve(handshake_detail.size());
    for (unsigned char ch : handshake_detail) {
        lower.push_back(static_cast<char>(std::tolower(ch)));
    }
    if (lower.find("service_unavailable") != std::string::npos) {
        return EventStreamAuthFailureKind::ServiceUnavailable;
    }
    if (lower.find("duplicated_login") != std::string::npos ||
        lower.find("session_kicked") != std::string::npos ||
        lower.find("kickoffmeeting") != std::string::npos) {
        return EventStreamAuthFailureKind::DuplicatedLogin;
    }
    if (lower.find("password_changed") != std::string::npos) {
        return EventStreamAuthFailureKind::PasswordChanged;
    }
    if (lower.find("account_disabled") != std::string::npos) {
        return EventStreamAuthFailureKind::AccountDisabled;
    }
    if (lower.find("token_revoked") != std::string::npos ||
        lower.find("refresh_expired") != std::string::npos ||
        lower.find("reuse_detected") != std::string::npos) {
        return EventStreamAuthFailureKind::TokenRevoked;
    }
    return EventStreamAuthFailureKind::TokenInvalid;
}

UserEventStreamEngine::UserEventStreamEngine(WsTransportHooks hooks)
    : hooks_(std::move(hooks)) {}

UserEventStreamEngine::~UserEventStreamEngine() {
    Stop();
}

void UserEventStreamEngine::SetEndpoint(std::string_view http_base_url) {
    http_base_url_ = CanonicalServiceUrl(http_base_url);
}

void UserEventStreamEngine::SetCredentials(std::string_view token, uint64_t auth_generation) {
    token_ = std::string(token);
    auth_generation_ = auth_generation;
}

void UserEventStreamEngine::ClearCredentials() {
    Stop();
    token_.clear();
    last_seq_ = 0;
    has_fixed_watch_ = false;
    cached_fixed_watch_.clear();
    has_viewport_watch_ = false;
    cached_viewport_watch_.clear();
    has_guild_watch_ = false;
    cached_guild_watch_.clear();
}

void UserEventStreamEngine::SetInitialSinceSeq(int64_t seq, bool force_reset) {
    if (force_reset || seq > last_seq_) {
        last_seq_ = (std::max<int64_t>)(0, seq);
    }
}

void UserEventStreamEngine::SetManualPresenceStatus(ManualPresenceStatus status) {
    manual_status_ = status;
    if (state_ == EventStreamState::Connected && active_connection_id_ != 0) {
        SendPingFrame();
    }
}

void UserEventStreamEngine::Start() {
    started_ = true;
    retry_attempt_ = 0;
    BeginConnectAttempt();
}

void UserEventStreamEngine::Stop() {
    started_ = false;
    CancelAllTimers();
    if (active_connection_id_ != 0 && hooks_.ws_close) {
        hooks_.ws_close(active_connection_id_, 1000, "client_stop");
    }
    ++active_connection_id_;
    SetState(EventStreamState::Disconnected);
}

void UserEventStreamEngine::BeginConnectAttempt() {
    if (!started_) {
        SetState(EventStreamState::Disconnected);
        return;
    }
    const auto endpoint = EvaluateServiceEndpoint(http_base_url_, debug_http_enabled_);
    if (!endpoint.RequestAllowed() || token_.empty()) {
        SetState(EventStreamState::Disconnected);
        return;
    }
    const std::string ws_url = BuildUserEventsWebSocketUrl(endpoint.canonical_url, last_seq_);
    if (ws_url.empty()) {
        SetState(EventStreamState::Disconnected);
        return;
    }

    CancelAllTimers();
    if (active_connection_id_ != 0 && hooks_.ws_close) {
        hooks_.ws_close(active_connection_id_, 1000, "reconnect");
    }
    const uint64_t conn_id = ++active_connection_id_;
    SetState(retry_attempt_ > 0 ? EventStreamState::Reconnecting : EventStreamState::Connecting);

    if (hooks_.ws_connect) {
        WsConnectRequest req;
        req.connection_id = conn_id;
        req.url = ws_url;
        req.token = token_;
        req.operation_id = NextOperationId();
        req.allow_insecure_ws = endpoint.IsDebugHttp();
        req.connect_timeout_ms = kWsConnectTimeoutMs;
        hooks_.ws_connect(req);
    }
}

void UserEventStreamEngine::SetState(EventStreamState next) {
    if (state_ == next) return;
    state_ = next;
    if (hooks_.on_state_changed) {
        hooks_.on_state_changed(state_);
    }
}

std::string UserEventStreamEngine::NextOperationId() {
    const int64_t ts = hooks_.now_ms ? hooks_.now_ms() : 0;
    const uint64_t seq = ++op_serial_;
    return "ws-" + std::to_string(ts) + "-" + std::to_string(seq);
}

void UserEventStreamEngine::ArmTimer(TimerKind kind, int32_t delay_ms) {
    CancelTimerKind(kind);
    if (!hooks_.schedule_timer) return;
    const uint64_t id = ++next_timer_id_;
    switch (kind) {
    case TimerKind::Reconnect: reconnect_timer_id_ = id; break;
    case TimerKind::Heartbeat: heartbeat_timer_id_ = id; break;
    case TimerKind::SilenceWatchdog: silence_timer_id_ = id; break;
    case TimerKind::ForegroundProbe: fg_probe_timer_id_ = id; break;
    }
    hooks_.schedule_timer(id, delay_ms);
}

void UserEventStreamEngine::CancelTimerKind(TimerKind kind) {
    uint64_t* slot = nullptr;
    switch (kind) {
    case TimerKind::Reconnect: slot = &reconnect_timer_id_; break;
    case TimerKind::Heartbeat: slot = &heartbeat_timer_id_; break;
    case TimerKind::SilenceWatchdog: slot = &silence_timer_id_; break;
    case TimerKind::ForegroundProbe: slot = &fg_probe_timer_id_; break;
    }
    if (slot && *slot != 0) {
        const uint64_t old = *slot;
        *slot = 0;
        if (hooks_.cancel_timer) {
            hooks_.cancel_timer(old);
        }
    }
}

void UserEventStreamEngine::CancelAllTimers() {
    CancelTimerKind(TimerKind::Reconnect);
    CancelTimerKind(TimerKind::Heartbeat);
    CancelTimerKind(TimerKind::SilenceWatchdog);
    CancelTimerKind(TimerKind::ForegroundProbe);
}

void UserEventStreamEngine::SendPingFrame() {
    if (!hooks_.ws_send_text || active_connection_id_ == 0 ||
        state_ != EventStreamState::Connected) {
        return;
    }
#if defined(COHAVORA_HAS_YYJSON)
    hooks_.ws_send_text(
        active_connection_id_,
        (manual_status_ == ManualPresenceStatus::Away)
            ? std::string("{\"manualStatus\":\"away\",\"type\":\"ping\"}")
            : std::string("{\"manualStatus\":\"online\",\"type\":\"ping\"}"));
#else
    nlohmann::json ping = nlohmann::json::object();
    ping["type"] = "ping";
    ping["manualStatus"] = (manual_status_ == ManualPresenceStatus::Away) ? "away" : "online";
    hooks_.ws_send_text(active_connection_id_, ping.dump());
#endif
}

void UserEventStreamEngine::SendPresenceWatch(
    const std::vector<std::string>* fixed_user_ids,
    const std::vector<std::string>* viewport_user_ids) {
    if (fixed_user_ids) {
        has_fixed_watch_ = true;
        cached_fixed_watch_ = ClampIds(*fixed_user_ids, kMaxFixedPresenceWatchIds);
    }
    if (viewport_user_ids) {
        has_viewport_watch_ = true;
        cached_viewport_watch_ = ClampIds(*viewport_user_ids, kMaxViewportPresenceWatchIds);
    }
    if (state_ == EventStreamState::Connected) {
        SendCachedPresenceWatch();
    }
}

void UserEventStreamEngine::SendCachedPresenceWatch() {
    if ((!has_fixed_watch_ && !has_viewport_watch_) ||
        !hooks_.ws_send_text || active_connection_id_ == 0 ||
        state_ != EventStreamState::Connected) {
        return;
    }
#if defined(COHAVORA_HAS_YYJSON)
    auto doc = cohavora::json::NewMutDoc();
    if (!doc) return;
    yyjson_mut_val* frame = yyjson_mut_obj(doc.get());
    yyjson_mut_doc_set_root(doc.get(), frame);
    if (has_fixed_watch_) {
        yyjson_mut_val* arr = yyjson_mut_arr(doc.get());
        for (const auto& id : cached_fixed_watch_) {
            yyjson_mut_arr_add_strn(doc.get(), arr, id.data(), id.size());
        }
        yyjson_mut_obj_add_val(doc.get(), frame, "fixedUserIDs", arr);
    }
    yyjson_mut_obj_add_str(doc.get(), frame, "type", "presence.watch");
    if (has_viewport_watch_) {
        yyjson_mut_val* arr = yyjson_mut_arr(doc.get());
        for (const auto& id : cached_viewport_watch_) {
            yyjson_mut_arr_add_strn(doc.get(), arr, id.data(), id.size());
        }
        yyjson_mut_obj_add_val(doc.get(), frame, "userIDs", arr);
    }
    if (auto serialized = cohavora::json::WriteMutDoc(doc.get())) {
        hooks_.ws_send_text(active_connection_id_, *serialized);
    }
#else
    nlohmann::json frame = nlohmann::json::object();
    frame["type"] = "presence.watch";
    if (has_fixed_watch_) {
        frame["fixedUserIDs"] = cached_fixed_watch_;
    }
    if (has_viewport_watch_) {
        frame["userIDs"] = cached_viewport_watch_;
    }
    hooks_.ws_send_text(active_connection_id_, frame.dump());
#endif
}

void UserEventStreamEngine::SendGuildWatch(const std::vector<std::string>& guild_ids) {
    has_guild_watch_ = true;
    cached_guild_watch_ = ClampIds(guild_ids, kMaxGuildWatchIds);
    if (state_ == EventStreamState::Connected) {
        SendCachedGuildWatch();
    }
}

void UserEventStreamEngine::SendCachedGuildWatch() {
    if (!has_guild_watch_ || !hooks_.ws_send_text || active_connection_id_ == 0 ||
        state_ != EventStreamState::Connected) {
        return;
    }
    const std::string payload = BuildGuildWatchFrameJson(cached_guild_watch_);
    if (!payload.empty()) {
        hooks_.ws_send_text(active_connection_id_, payload);
    }
}

void UserEventStreamEngine::NotifyForegroundResume() {
    if (!started_) return;
    if (state_ == EventStreamState::Connected) {
        SendPingFrame();
        ArmTimer(TimerKind::ForegroundProbe, kWsForegroundProbeTimeoutMs);
    } else if (state_ == EventStreamState::Disconnected || state_ == EventStreamState::Reconnecting) {
        CancelTimerKind(TimerKind::Reconnect);
        retry_attempt_ = 0;
        BeginConnectAttempt();
    }
}

void UserEventStreamEngine::OnWsOpen(uint64_t connection_id) {
    if (!started_ || connection_id == 0 || connection_id != active_connection_id_) {
        return;
    }
    retry_attempt_ = 0;
    SetState(EventStreamState::Connected);
    ArmTimer(TimerKind::Heartbeat, kWsHeartbeatIntervalMs);
    ArmTimer(TimerKind::SilenceWatchdog, kWsSilenceTimeoutMs);
    SendCachedPresenceWatch();
}

void UserEventStreamEngine::OnWsTextFrame(uint64_t connection_id, std::string_view json_text) {
    if (!started_ || connection_id == 0 || connection_id != active_connection_id_) {
        return;
    }
    CancelTimerKind(TimerKind::ForegroundProbe);
    ArmTimer(TimerKind::SilenceWatchdog, kWsSilenceTimeoutMs);

    const auto parsed = ParseEventStreamFrame(json_text);
    if (!parsed) {
        return;
    }
    DispatchParsedFrame(*parsed);
}

void UserEventStreamEngine::AckEventDelivered(int64_t seq) {
    if (seq > last_seq_) {
        last_seq_ = seq;
        if (hooks_.on_sync_seq_advanced) {
            hooks_.on_sync_seq_advanced(last_seq_);
        }
    }
}

void UserEventStreamEngine::DispatchParsedFrame(const ParsedEventFrame& frame) {
    if (!started_) return;

    if (frame.kind == EventStreamFrameType::HelloOk) {
        const auto hello = ParseEventStreamHelloPayload(frame.payload_json);
        if (hooks_.on_hello) {
            hooks_.on_hello(hello);
        }
        SendCachedGuildWatch();
        if (hello.sync_reset_required) {
            last_seq_ = 0;
            if (hooks_.on_sync_reset_required) {
                hooks_.on_sync_reset_required();
            }
            const int64_t target_seq = (std::max)(frame.seq, hello.latest_seq);
            if (target_seq > last_seq_) {
                AckEventDelivered(target_seq);
            }
            return;
        }
        for (const auto& missed : hello.missed_events) {
            if (missed.kind == EventStreamFrameType::HelloOk) {
                continue;
            }
            DispatchParsedFrame(missed);
            if (!started_) return;
        }
        const int64_t target_seq = (std::max)(frame.seq, hello.latest_seq);
        if (target_seq > last_seq_) {
            AckEventDelivered(target_seq);
        }
        return;
    }

    if (frame.kind == EventStreamFrameType::SessionKicked) {
        std::string reason = "duplicated_login";
#if defined(COHAVORA_HAS_YYJSON)
        auto doc = cohavora::json::ParseReadOnly(frame.payload_json);
        yyjson_val* obj = doc ? yyjson_doc_get_root(doc.get()) : nullptr;
        if (const auto r_sv = cohavora::json::GetStringView(obj, "reason")) {
            const std::string r = TrimAscii(*r_sv);
            if (!r.empty()) reason = r;
        }
#else
        auto obj = nlohmann::json::parse(frame.payload_json, nullptr, false);
        if (!obj.is_discarded() && obj.is_object() &&
            obj.contains("reason") && obj["reason"].is_string()) {
            const std::string r = TrimAscii(obj["reason"].get<std::string>());
            if (!r.empty()) reason = r;
        }
#endif
        Stop();
        if (hooks_.on_session_kicked) {
            hooks_.on_session_kicked(security::RedactLogText(reason));
        }
        return;
    }

    if (frame.seq > 0 && frame.seq <= last_seq_) {
        return;
    }

    if (frame.kind == EventStreamFrameType::CallAccepted &&
        hooks_.ws_send_text && active_connection_id_ != 0 &&
        state_ == EventStreamState::Connected) {
        const std::string call_id = ExtractCallIdFromAcceptedPayload(frame.payload_json);
        if (!call_id.empty()) {
            const std::string ack = BuildCallAcceptedAckFrameJson(call_id);
            if (!ack.empty()) {
                hooks_.ws_send_text(active_connection_id_, ack);
            }
        }
    }

    if (hooks_.on_event) {
        hooks_.on_event(frame);
    }

    if (hooks_.auto_ack_events && frame.seq > 0) {
        AckEventDelivered(frame.seq);
    }
}

void UserEventStreamEngine::OnWsClosed(
    uint64_t connection_id,
    uint16_t close_code,
    std::string_view reason) {
    if (!started_ || connection_id == 0 || connection_id != active_connection_id_) {
        return;
    }
    CancelTimerKind(TimerKind::Heartbeat);
    CancelTimerKind(TimerKind::SilenceWatchdog);
    CancelTimerKind(TimerKind::ForegroundProbe);
    ++active_connection_id_;

    if (close_code == kWsCloseCodeSessionKicked) {
        started_ = false;
        SetState(EventStreamState::Disconnected);
        const std::string safe_reason = reason.empty()
            ? std::string("duplicated_login")
            : security::RedactLogText(reason);
        if (hooks_.on_session_kicked) {
            hooks_.on_session_kicked(safe_reason);
        }
        return;
    }
    ScheduleReconnect();
}

void UserEventStreamEngine::OnWsError(
    uint64_t connection_id,
    uint32_t http_status,
    std::string_view detail) {
    if (!started_ || connection_id == 0 || connection_id != active_connection_id_) {
        return;
    }
    CancelTimerKind(TimerKind::Heartbeat);
    CancelTimerKind(TimerKind::SilenceWatchdog);
    CancelTimerKind(TimerKind::ForegroundProbe);
    ++active_connection_id_;

    const auto auth_failure = ClassifyEventStreamAuthFailure(http_status, detail);
    if (auth_failure == EventStreamAuthFailureKind::ServiceUnavailable) {
        ScheduleReconnect();
        return;
    }
    if (auth_failure == EventStreamAuthFailureKind::DuplicatedLogin) {
        started_ = false;
        SetState(EventStreamState::Disconnected);
        if (hooks_.on_session_kicked) {
            hooks_.on_session_kicked("duplicated_login");
        }
        return;
    }
    if (auth_failure == EventStreamAuthFailureKind::PasswordChanged) {
        started_ = false;
        SetState(EventStreamState::Disconnected);
        if (hooks_.on_session_kicked) {
            hooks_.on_session_kicked("password_changed");
        }
        return;
    }
    if (auth_failure == EventStreamAuthFailureKind::AccountDisabled) {
        started_ = false;
        SetState(EventStreamState::Disconnected);
        if (hooks_.on_session_kicked) {
            hooks_.on_session_kicked("account_disabled");
        }
        return;
    }
    if (auth_failure == EventStreamAuthFailureKind::TokenRevoked) {
        started_ = false;
        SetState(EventStreamState::Disconnected);
        if (hooks_.on_session_kicked) {
            hooks_.on_session_kicked("token_revoked");
        }
        return;
    }
    if (auth_failure == EventStreamAuthFailureKind::TokenInvalid) {
        started_ = false;
        SetState(EventStreamState::Disconnected);
        if (hooks_.on_session_auth_rejected) {
            hooks_.on_session_auth_rejected("token_expired");
        }
        return;
    }
    ScheduleReconnect();
}

void UserEventStreamEngine::ScheduleReconnect() {
    if (!started_) {
        SetState(EventStreamState::Disconnected);
        return;
    }
    SetState(EventStreamState::Reconnecting);
    const int32_t jitter = hooks_.jitter_permille ? hooks_.jitter_permille() : 125;
    const int64_t delay = cohavora::events::RetryDelayMs(
        kWsRetryInitialMs, kWsRetryMaximumMs, retry_attempt_, jitter);
    ++retry_attempt_;
    ArmTimer(TimerKind::Reconnect, static_cast<int32_t>(delay));
}

void UserEventStreamEngine::OnTimerFired(uint64_t timer_id) {
    if (!started_ || timer_id == 0) {
        return;
    }
    if (timer_id == reconnect_timer_id_) {
        reconnect_timer_id_ = 0;
        BeginConnectAttempt();
        return;
    }
    if (timer_id == heartbeat_timer_id_) {
        heartbeat_timer_id_ = 0;
        if (state_ == EventStreamState::Connected) {
            SendPingFrame();
            ArmTimer(TimerKind::Heartbeat, kWsHeartbeatIntervalMs);
        }
        return;
    }
    if (timer_id == silence_timer_id_ || timer_id == fg_probe_timer_id_) {
        if (timer_id == silence_timer_id_) {
            silence_timer_id_ = 0;
        } else {
            fg_probe_timer_id_ = 0;
        }
        if (state_ == EventStreamState::Connected) {
            if (active_connection_id_ != 0 && hooks_.ws_close) {
                hooks_.ws_close(active_connection_id_, 4000, "heartbeat_timeout");
            }
            CancelTimerKind(TimerKind::Heartbeat);
            CancelTimerKind(TimerKind::SilenceWatchdog);
            CancelTimerKind(TimerKind::ForegroundProbe);
            ++active_connection_id_;
            ScheduleReconnect();
        }
    }
}

} // namespace cohavora::net_protocol
