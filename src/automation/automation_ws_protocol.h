// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::automation {

inline constexpr int kProtocolRpcVersion = 1;
inline constexpr std::size_t kMaxInboundFrameBytes = 64 * 1024;
inline constexpr std::size_t kMaxInboundHttpHeaderBytes = 16 * 1024;
inline constexpr std::size_t kMaxOutboundQueueMessages = 256;
inline constexpr std::size_t kMaxOutboundQueueBytes = 1024 * 1024;
inline constexpr std::size_t kMaxConcurrentClients = 2;
inline constexpr std::uint32_t kDefaultAuthTimeoutMs = 3000;
inline constexpr std::size_t kMaxBatchRequests = 64;

enum class OpCode : int {
    Hello = 0,
    Identify = 1,
    Identified = 2,
    Reidentify = 3,
    Event = 5,
    Request = 6,
    RequestResponse = 7,
    RequestBatch = 8,
    RequestBatchResponse = 9,
};

enum class EventSubscription : std::uint32_t {
    None = 0,
    General = 1u << 0,
    Auth = 1u << 1,
    SessionLifecycle = 1u << 2,
    Participants = 1u << 3,
    Tracks = 1u << 4,
    MediaPlan = 1u << 5,
    E2ee = 1u << 6,
    UiHealth = 1u << 7,
    HighVolumeStats = 1u << 16,
    DefaultLowVolume = 0xFFu,
};

inline constexpr EventSubscription operator|(EventSubscription lhs, EventSubscription rhs) noexcept {
    return static_cast<EventSubscription>(
        static_cast<std::uint32_t>(lhs) | static_cast<std::uint32_t>(rhs));
}

inline constexpr EventSubscription operator&(EventSubscription lhs, EventSubscription rhs) noexcept {
    return static_cast<EventSubscription>(
        static_cast<std::uint32_t>(lhs) & static_cast<std::uint32_t>(rhs));
}

enum class RequestStatusCode : int {
    Success = 100,
    MissingRequestType = 203,
    UnsupportedRequestType = 204,
    InvalidRequestField = 205,
    InvalidRequestState = 206,
    Unauthorized = 401,
    Timeout = 408,
    InternalError = 500,
    ShuttingDown = 503,
};

inline constexpr std::uint16_t kWsCloseNormal = 1000;
inline constexpr std::uint16_t kWsCloseGoingAway = 1001;
inline constexpr std::uint16_t kWsCloseProtocolError = 1002;
inline constexpr std::uint16_t kWsCloseUnsupportedData = 1003;
inline constexpr std::uint16_t kWsClosePolicyViolation = 1008;
inline constexpr std::uint16_t kWsCloseMessageTooBig = 1009;
inline constexpr std::uint16_t kWsCloseInternalError = 1011;

inline constexpr std::uint16_t kObsCloseUnsupportedRpc = 4006;
inline constexpr std::uint16_t kObsCloseNotIdentified = 4007;
inline constexpr std::uint16_t kObsCloseAlreadyIdentified = 4008;
inline constexpr std::uint16_t kObsCloseAuthFailed = 4009;

[[nodiscard]] std::string Base64Encode(const std::uint8_t* data, std::size_t len);
[[nodiscard]] std::string Base64Encode(std::string_view bytes);
[[nodiscard]] std::string ComputeWebSocketAcceptKey(std::string_view client_key);
[[nodiscard]] std::string GenerateRandomBase64(std::size_t num_bytes);
[[nodiscard]] std::string ComputeObsAuthResponse(
    std::string_view secret,
    std::string_view salt,
    std::string_view challenge);
[[nodiscard]] bool ConstantTimeEquals(std::string_view a, std::string_view b) noexcept;
void ScrubString(std::string& value) noexcept;
[[nodiscard]] bool ValidateLoopbackBindAddress(std::string_view bind_address) noexcept;

struct HttpUpgradeRequest {
    bool valid = false;
    std::string method;
    std::string target;
    std::string host;
    std::string origin;
    std::string sec_websocket_key;
    std::string sec_websocket_version;
    std::string upgrade;
    std::string connection;
    std::string error_reason;
};

[[nodiscard]] bool IsLoopbackWebSocketRequest(const HttpUpgradeRequest& req) noexcept;

[[nodiscard]] HttpUpgradeRequest ParseHttpUpgradeRequest(std::string_view raw_http_headers);
[[nodiscard]] std::string BuildHttpUpgradeResponse(std::string_view sec_websocket_key);
[[nodiscard]] std::string BuildHttpErrorResponse(int status_code, std::string_view reason);

struct DecodedWsMessage {
    std::uint8_t opcode = 0;
    std::string payload;
};

enum class FrameFeedStatus {
    Ok,
    ProtocolError,
    MessageTooBig,
};

class WsFrameDecoder final {
public:
    FrameFeedStatus Feed(
        const std::uint8_t* data,
        std::size_t size,
        std::vector<DecodedWsMessage>& out_messages,
        bool require_masked = true,
        std::size_t max_frame_bytes = kMaxInboundFrameBytes);

    void ReleaseMemory() noexcept;

private:
    std::vector<std::uint8_t> buffer_;
    bool in_fragment_ = false;
    std::uint8_t fragment_opcode_ = 0;
    std::string fragment_payload_;
};

[[nodiscard]] std::string EncodeServerFrame(std::uint8_t opcode, std::string_view payload);
[[nodiscard]] std::string EncodeCloseFrame(std::uint16_t code, std::string_view reason = {});

[[nodiscard]] nlohmann::json MakeHelloEnvelope(
    std::string_view salt,
    std::string_view challenge);
[[nodiscard]] nlohmann::json MakeIdentifiedEnvelope(
    int negotiated_rpc_version = kProtocolRpcVersion);
[[nodiscard]] nlohmann::json MakeEventEnvelope(
    std::string_view event_type,
    std::uint32_t event_intent,
    const nlohmann::json& event_data);
[[nodiscard]] nlohmann::json MakeRequestResponseEnvelope(
    std::string_view request_type,
    std::string_view request_id,
    RequestStatusCode code,
    bool result,
    std::string_view comment,
    const nlohmann::json& response_data);
[[nodiscard]] nlohmann::json MakeRequestBatchResponseEnvelope(
    std::string_view request_id,
    const nlohmann::json& results_array);

} // namespace cohavora::automation
