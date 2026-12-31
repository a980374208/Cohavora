// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/auth_request_policy.h"
#include "src/core/net_protocol/service_endpoint_policy.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cohavora::net_protocol {

inline constexpr size_t kMaxHttpResponseBytes = 4u * 1024u * 1024u;
inline constexpr int32_t kDefaultHttpTimeoutMs = 15000;
inline constexpr int32_t kDefaultRetryDelayMs = 120;
inline constexpr int64_t kMaxSafeJsonInteger = 9007199254740991LL;
inline constexpr size_t kMaxInFlightHttpRequests = 128;

enum class HttpFailureLayer : int32_t {
    None = 0,
    Policy = 1,
    Http = 2,
    Network = 3,
    Business = 4,
    Parse = 5,
};

enum class ClientErrorCode : int32_t {
    Success = 0,
    NetworkError = -1,
    ParseError = -2,
    InvalidServiceUrl = -3,
    InsecureTransport = -4,
    RedirectRejected = -5,
    InvalidCredentials = -6,
    RequestSuperseded = -7,
    ResponseTooLarge = -8,
    UnknownError = -999,
};

enum class BusinessErrorKey : int32_t {
    None = 0,
    AlreadyRegistered = 1,
    WrongPassword = 2,
    AccountNotFound = 3,
    SessionReplaced = 4,
    TokenExpired = 5,
    MeetingUserLimit = 6,
    MeetingPassword = 7,
    MeetingPermissionDenied = 8,
    MeetingUnavailable = 9,
    MeetingAgentAlreadyOnline = 10,
    MeetingAgentBusy = 11,
    ContactBlocked = 12,
    ContactRequestNotFound = 13,
    ContactRequestAlreadyHandled = 14,
    ContactNotFound = 15,
    DepartmentNotFound = 16,
    CallBusy = 17,
    CallNotFound = 18,
    CallAlreadyEnded = 19,
    CallPermissionDenied = 20,
    RecordNotFound = 21,
    InvalidParams = 22,
    ServerInternal = 23,
    ServerDatabase = 24,
    ServerNetwork = 25,
    ServerData = 26,
    ParseFailed = 27,
    PolicyBlocked = 28,
    Unknown = 29,
    AccountDisabled = 30,
    PasswordChanged = 31,
    SessionRevoked = 32,
    RefreshTokenExpired = 33,
    GuildNotFound = 34,
    GuildInviteInvalid = 35,
    GuildPermissionDenied = 36,
    ChannelNotFound = 37,
    VoiceChannelFull = 38,
    DmBlockedByPrivacy = 39,
    GuildOwnerCannotLeave = 40,
    ChannelPassword = 41,
};

enum class HttpTransportErrorKind : int32_t {
    None = 0,
    TransientNetwork = 1, // timeout, socket reset/EOF, remote host closed
    FatalNetwork = 2,     // DNS failure, connect refused, TLS verify error
    RedirectRejected = 3, // HTTP 3xx forbidden
    ResponseTooLarge = 4, // Exceeded kMaxHttpResponseBytes
    Cancelled = 5,
};

struct HttpRouteSpec {
    std::string_view path;
    bool requires_auth = true;
    bool retryable_without_response = false;
    bool allow_custom_origin = false;
    bool allow_stale_response = false;
};

inline constexpr std::string_view kGuestUserIdPrefix = "guest_";
inline constexpr std::string_view kLocalGuestTokenPrefix = "guest_token_";

constexpr bool IsGuestUserId(std::string_view user_id) noexcept {
    return user_id.size() > kGuestUserIdPrefix.size() &&
        user_id.substr(0, kGuestUserIdPrefix.size()) == kGuestUserIdPrefix;
}

constexpr bool IsLocalOnlyGuestToken(std::string_view token) noexcept {
    return token.size() >= kLocalGuestTokenPrefix.size() &&
        token.substr(0, kLocalGuestTokenPrefix.size()) == kLocalGuestTokenPrefix;
}

// Looks up one of the canonical Cohavora business POST routes (incl. /user/guest_login & /call/active).
std::optional<HttpRouteSpec> FindHttpRouteSpec(std::string_view path) noexcept;

// Aligns 100% with Desktop server_error_messages.h + cohavora-server error table.
BusinessErrorKey ClassifyOpenMeetingError(
    HttpFailureLayer layer,
    int32_t client_code,
    int32_t business_code,
    std::string_view raw_message,
    bool force_token_expired = false) noexcept;

struct ParsedOpenMeetingEnvelope {
    bool ok = false;
    HttpFailureLayer failure_layer = HttpFailureLayer::None;
    int32_t client_code = 0;
    int32_t business_code = 0;
    int32_t http_status = 0;
    BusinessErrorKey error_key = BusinessErrorKey::None;
    cohavora::auth::CredentialRejection credential_rejection =
        cohavora::auth::CredentialRejection::None;
    std::string error_message;
    std::string data_json;
};

// Enforces 4 MiB limit, HTTP 3xx rejection, explicit errCode == 0 on HTTP 2xx,
// business error prioritization even on non-2xx JSON payloads, and safe redaction.
ParsedOpenMeetingEnvelope ParseOpenMeetingEnvelope(
    int32_t http_status,
    const uint8_t* body,
    size_t body_len,
    HttpTransportErrorKind transport_error = HttpTransportErrorKind::None);

// Strict safe-int64 parser (rejects non-integral floats, out-of-range > 2^53-1,
// leading zeroes or '+' strings).
bool ParseStrictSafeInt64(const nlohmann::json& value, int64_t default_value, int64_t& out);

// Validates repeatInfo rule aligned with Desktop meeting_types.cpp (preserving `uintType`
// server field spelling).
bool ValidateRepeatRuleJson(
    const nlohmann::json& repeat_obj,
    bool allow_custom_rule,
    std::string* out_error_reason = nullptr);

// Validates high-sensitivity meeting catalog response schema fields (preserving
// `coHostUSerID` / `uintType` quirks).
bool ValidateMeetingCatalogDetailJson(const nlohmann::json& detail_obj);

struct HttpSubmitOptions {
    std::string custom_base_url;
    std::string anonymous_session_id;
    std::string parent_operation_id;
    std::optional<bool> creation_encryption;
    bool detached = false;
    int32_t timeout_ms = kDefaultHttpTimeoutMs;
};

struct HttpHeaderPair {
    std::string name;
    std::string value;
};

struct HttpDispatchRequest {
    uint64_t request_id = 0;
    std::string url;
    std::string route_path;
    std::string body_json;
    std::string operation_id;
    std::vector<HttpHeaderPair> headers;
    int32_t timeout_ms = kDefaultHttpTimeoutMs;
    size_t max_response_bytes = kMaxHttpResponseBytes;
    bool detached = false;
};

struct HttpSessionResponse {
    bool ok = false;
    HttpFailureLayer failure_layer = HttpFailureLayer::None;
    int32_t client_code = 0;
    int32_t business_code = 0;
    int32_t http_status = 0;
    BusinessErrorKey error_key = BusinessErrorKey::None;
    cohavora::auth::CredentialRejection credential_rejection =
        cohavora::auth::CredentialRejection::None;
    std::string error_message;
    std::string data_json;
    std::string operation_id;
};

struct HttpTransportHooks {
    std::function<void(const HttpDispatchRequest& req)> send_http_post;
    std::function<void()> evict_idle_connections;
    std::function<void(uint64_t timer_id, int32_t delay_ms)> schedule_timer;
    std::function<void(uint64_t timer_id)> cancel_timer;
    std::function<int64_t()> now_ms;
    std::function<void(uint64_t auth_revision, cohavora::auth::CredentialRejection rejection)>
        on_credential_rejected;
};

using HttpCompletionCallback = std::function<void(const HttpSessionResponse& response)>;

// Option B pure C++ stateful HTTP session orchestration engine (zero socket/Qt deps).
class OpenMeetingHttpSessionEngine {
public:
    explicit OpenMeetingHttpSessionEngine(HttpTransportHooks hooks = {});
    ~OpenMeetingHttpSessionEngine();

    void SetDebugHttpEnabled(bool enabled) noexcept;
    [[nodiscard]] bool DebugHttpEnabled() const noexcept { return debug_http_enabled_; }

    ServiceEndpointPolicyResult SetBaseUrl(std::string_view url);
    ServiceEndpointPolicyResult SetRegistrationBaseUrl(std::string_view url);

    void SetSessionCredentials(std::string_view token, std::string_view user_id);
    uint64_t BeginLoginTransition();
    void ClearSessionCredentials();

    [[nodiscard]] uint64_t AuthRevision() const noexcept { return auth_revision_; }
    [[nodiscard]] uint64_t AuthStateRevision() const noexcept { return auth_state_revision_; }
    [[nodiscard]] const std::string& BaseUrl() const noexcept { return base_url_; }
    [[nodiscard]] const std::string& CurrentUserId() const noexcept { return user_id_; }
    [[nodiscard]] size_t InFlightCount() const noexcept { return in_flight_.size(); }

    uint64_t SubmitPost(std::string_view route_path,
                        std::string_view body_json,
                        const HttpSubmitOptions& options,
                        HttpCompletionCallback on_complete);

    void OnHttpResponse(uint64_t request_id,
                        int32_t http_status,
                        HttpTransportErrorKind transport_error,
                        bool response_started,
                        const uint8_t* body,
                        size_t body_len);

    void OnTimerFired(uint64_t timer_id);

private:
    struct InFlightRequest {
        uint64_t request_id = 0;
        uint64_t retry_timer_id = 0;
        uint64_t captured_auth_revision = 0;
        uint64_t captured_state_revision = 0;
        std::string captured_base_url;
        std::string route_path;
        std::string resolved_url;
        std::string body_json;
        std::string operation_id;
        std::vector<HttpHeaderPair> headers;
        int32_t timeout_ms = kDefaultHttpTimeoutMs;
        int32_t attempt = 1;
        int32_t max_attempts = 1;
        bool requires_auth = true;
        bool allow_stale_response = false;
        bool detached = false;
        bool waiting_retry_timer = false;
        HttpCompletionCallback on_complete;
    };

    void CancelPendingRetryTimers();
    std::string NextOperationId();
    void DispatchAttempt(InFlightRequest& req);
    void FailImmediate(HttpCompletionCallback& cb,
                       HttpFailureLayer layer,
                       ClientErrorCode code,
                       BusinessErrorKey key,
                       std::string msg,
                       std::string op_id);

    HttpTransportHooks hooks_;
    bool debug_http_enabled_ = false;
    std::string base_url_;
    std::string registration_base_url_;
    std::string token_;
    std::string user_id_;
    uint64_t auth_revision_ = 1;
    uint64_t auth_state_revision_ = 1;
    uint64_t last_rejected_state_revision_ = 0;
    std::string last_rejected_base_url_;
    uint64_t next_request_id_ = 0;
    uint64_t next_timer_id_ = 0;
    uint64_t op_serial_ = 0;
    std::vector<InFlightRequest> in_flight_;
};

} // namespace cohavora::net_protocol
