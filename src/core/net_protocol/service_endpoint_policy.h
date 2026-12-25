// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace cohavora::net_protocol {

inline constexpr int32_t kMinAccountLength = 5;
inline constexpr int32_t kMaxAccountLength = 12;
inline constexpr int32_t kMinPasswordLength = 6;
inline constexpr int32_t kMaxPasswordLength = 16;

enum class CredentialValidationError : int32_t {
    None = 0,
    AccountLength = 1,
    PasswordLength = 2,
};

enum class PasswordUpdateValidationError : int32_t {
    None = 0,
    CurrentPasswordRequired = 1,
    NewPasswordLength = 2,
    ConfirmMismatch = 3,
    SameAsCurrent = 4,
};

enum class ServiceEndpointStatus : int32_t {
    Unconfigured = 0,
    InvalidUrl = 1,
    HttpsAllowed = 2,
    DebugHttpAllowed = 3,
    InsecureTransportBlocked = 4,
};

struct ParsedServiceEndpoint {
    bool valid = false;
    std::string scheme;
    std::string host;
    int32_t explicit_port = -1;
    int32_t effective_port = 0;
    std::string path;
    std::string canonical_url;
};

struct ServiceEndpointPolicyResult {
    ServiceEndpointStatus status = ServiceEndpointStatus::Unconfigured;
    std::string canonical_url;

    [[nodiscard]] bool RequestAllowed() const noexcept {
        return status == ServiceEndpointStatus::HttpsAllowed ||
               status == ServiceEndpointStatus::DebugHttpAllowed;
    }

    [[nodiscard]] bool PersistenceAllowed() const noexcept {
        return RequestAllowed();
    }

    [[nodiscard]] bool IsDebugHttp() const noexcept {
        return status == ServiceEndpointStatus::DebugHttpAllowed;
    }
};

// Process-wide debug HTTP policy state (fail-closed until initialized).
// Returns false only if called again with a conflicting mode.
bool InitializeGlobalTransportMode(bool debug_http_enabled) noexcept;
bool IsStartupDebugHttpForced() noexcept;
void SetRuntimeDebugHttpEnabled(bool enabled) noexcept;
bool IsRuntimeDebugHttpEnabled() noexcept;
bool IsGlobalDebugHttpEnabled() noexcept;

CredentialValidationError ValidateAccountCredentials(
    std::string_view account,
    std::string_view password) noexcept;

PasswordUpdateValidationError ValidatePasswordUpdate(
    std::string_view current_password,
    std::string_view new_password,
    std::string_view confirm_password) noexcept;

// Multi-round percent-decode check preventing encoded slash/backslash/dot traversal.
bool HasSafeServicePath(std::string_view encoded_path) noexcept;

// Strictly parses and canonicalizes an HTTP(S) base service URL (lowercases scheme/host,
// folds default ports :443/:80, trims single trailing slash, preserves path case, rejects
// userInfo, query, fragment, port 0, control chars, or unsafe path segments).
ParsedServiceEndpoint ParseAndCanonicalizeServiceUrl(std::string_view raw_url);

std::string CanonicalServiceUrl(std::string_view raw_url);

ServiceEndpointPolicyResult EvaluateServiceEndpoint(
    std::string_view input,
    bool debug_http_enabled);

ServiceEndpointPolicyResult EvaluateServiceEndpoint(std::string_view input);

bool IsSameOrigin(std::string_view base_url, std::string_view target_url);

struct ResolvedRequestUrl {
    ServiceEndpointStatus status = ServiceEndpointStatus::Unconfigured;
    bool allowed = false;
    bool same_origin_ok = false;
    std::string target_url;
};

// Resolves base_url (or custom_base_url when allow_custom_origin is true) + path,
// re-evaluates endpoint policy and enforces origin boundaries.
ResolvedRequestUrl ResolveServiceRequestUrl(
    std::string_view base_url,
    std::string_view path,
    bool debug_http_enabled,
    bool allow_custom_origin = false,
    std::string_view custom_base_url = {});

// Builds wss://.../ws/events[?since_seq=N] from an HTTP(S)/WS(S) base URL.
std::string BuildUserEventsWebSocketUrl(
    std::string_view http_or_ws_base_url,
    int64_t since_seq);

} // namespace cohavora::net_protocol
