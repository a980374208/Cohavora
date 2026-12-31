// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace cohavora::auth {

enum class CredentialRejection { None, Expired, Invalid, Replaced };

enum class CredentialRejectionV2 : int32_t {
    None = 0,
    RecoverableAccessExpired = 1,
    TerminalDuplicatedLogin = 2,
    TerminalPasswordChanged = 3,
    TerminalAccountDisabled = 4,
    TerminalSessionRevoked = 5,
    TerminalRefreshExpired = 6,
    TransientBackendUnavailable = 7,
};

enum class SessionRecoveryAction : int32_t {
    Ignore = 0,
    SilentRefreshAndReplay = 1,
    KeepSessionBackoff = 2,
    ForceLogoutWithReason = 3,
};

namespace detail {

constexpr unsigned char ToLowerAscii(unsigned char ch) noexcept {
    return (ch >= 'A' && ch <= 'Z') ? static_cast<unsigned char>(ch - 'A' + 'a') : ch;
}

constexpr bool ContainsInsensitive(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty()) return true;
    if (haystack.size() < needle.size()) return false;
    for (size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            if (ToLowerAscii(static_cast<unsigned char>(haystack[i + j])) !=
                ToLowerAscii(static_cast<unsigned char>(needle[j]))) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

constexpr std::string_view StripQuery(std::string_view path) noexcept {
    const size_t q = path.find('?');
    return (q == std::string_view::npos) ? path : path.substr(0, q);
}

} // namespace detail

constexpr CredentialRejection ClassifyCredentialRejection(int businessCode) noexcept {
    if (businessCode == 1501) return CredentialRejection::Expired;
    if (businessCode == 1506 || businessCode == 100010) return CredentialRejection::Replaced;
    if ((businessCode >= 1502 && businessCode <= 1507) || businessCode == 100004 ||
        (businessCode >= 100011 && businessCode <= 100016)) {
        return CredentialRejection::Invalid;
    }
    return CredentialRejection::None;
}

constexpr CredentialRejectionV2 ClassifyCredentialRejectionV2(
    int httpStatus,
    int businessCode,
    std::string_view wsOrHeaderReason = {}) noexcept {
    if (businessCode == 1501) {
        return CredentialRejectionV2::RecoverableAccessExpired;
    }
    if (businessCode == 1506 || businessCode == 100010) {
        return CredentialRejectionV2::TerminalDuplicatedLogin;
    }
    if (businessCode == 100013) {
        return CredentialRejectionV2::TerminalPasswordChanged;
    }
    if (businessCode == 100012) {
        return CredentialRejectionV2::TerminalAccountDisabled;
    }
    if (businessCode == 100015) {
        return CredentialRejectionV2::TerminalRefreshExpired;
    }
    if (businessCode == 100011 || businessCode == 100014 || businessCode == 100016 ||
        (businessCode >= 1502 && businessCode <= 1507) || businessCode == 100004) {
        return CredentialRejectionV2::TerminalSessionRevoked;
    }

    if (!wsOrHeaderReason.empty()) {
        if (detail::ContainsInsensitive(wsOrHeaderReason, "token_expired")) {
            return CredentialRejectionV2::RecoverableAccessExpired;
        }
        if (detail::ContainsInsensitive(wsOrHeaderReason, "duplicated_login") ||
            detail::ContainsInsensitive(wsOrHeaderReason, "session_kicked") ||
            detail::ContainsInsensitive(wsOrHeaderReason, "kickoffmeeting")) {
            return CredentialRejectionV2::TerminalDuplicatedLogin;
        }
        if (detail::ContainsInsensitive(wsOrHeaderReason, "password_changed")) {
            return CredentialRejectionV2::TerminalPasswordChanged;
        }
        if (detail::ContainsInsensitive(wsOrHeaderReason, "account_disabled")) {
            return CredentialRejectionV2::TerminalAccountDisabled;
        }
        if (detail::ContainsInsensitive(wsOrHeaderReason, "refresh_expired")) {
            return CredentialRejectionV2::TerminalRefreshExpired;
        }
        if (detail::ContainsInsensitive(wsOrHeaderReason, "token_revoked") ||
            detail::ContainsInsensitive(wsOrHeaderReason, "token_invalid") ||
            detail::ContainsInsensitive(wsOrHeaderReason, "reuse_detected") ||
            detail::ContainsInsensitive(wsOrHeaderReason, "admin_kick") ||
            detail::ContainsInsensitive(wsOrHeaderReason, "logout")) {
            return CredentialRejectionV2::TerminalSessionRevoked;
        }
        if (detail::ContainsInsensitive(wsOrHeaderReason, "service_unavailable")) {
            return CredentialRejectionV2::TransientBackendUnavailable;
        }
    }

    if (httpStatus == 503 || httpStatus == 502 || httpStatus == 504 || httpStatus >= 500 ||
        businessCode == 500 || businessCode == 900002 || businessCode == 900004) {
        return CredentialRejectionV2::TransientBackendUnavailable;
    }
    if (httpStatus == 401) {
        return CredentialRejectionV2::RecoverableAccessExpired;
    }
    return CredentialRejectionV2::None;
}

constexpr bool CanRetryWithoutResponse(std::string_view path) noexcept {
    // Join retains the existing admission retry contract. Login/logout and
    // meeting mutations may already have taken effect when the socket closes.
    const auto p = detail::StripQuery(path);
    return p == "/meeting/join_meeting" || p == "/meeting/get_meeting_token" ||
        p == "/meeting/get_meetings" || p == "/meeting/get_meeting" ||
        p == "/user/get_profile" || p == "/user/sessions" || p == "/directory/search" ||
        p == "/directory/get_org_tree" || p == "/directory/get_dept_members" ||
        p == "/contact/sync_snapshot" || p == "/contact/list_requests" ||
        p == "/call/active" || p == "/user/register_push_token" ||
        p == "/user/unregister_push_token" ||
        p == "/guild/list_joined" || p == "/guild/list_members" || p == "/guild/list_bans" ||
        p == "/channel_msg/history" || p == "/channel_msg/search" ||
        p == "/dm/list_threads" || p == "/dm/history";
}

constexpr bool CanReplayAfterTokenRefresh(std::string_view path) noexcept {
    const auto p = detail::StripQuery(path);
    if (p.empty()) return false;
    return p != "/user/login" &&
        p != "/user/refresh_token" &&
        p != "/user/logout" &&
        p != "/user/register" &&
        p != "/admin/user/register" &&
        p != "/admin/login" &&
        p != "/webhook/livekit";
}

constexpr int64_t NextProactiveRefreshDelayMs(
    int64_t clientNowMs,
    int64_t serverClockOffsetMs,
    int64_t accessIssuedAtMs,
    int64_t accessExpiresAtMs,
    int32_t jitterPermille) noexcept {
    if (accessExpiresAtMs <= 0) {
        return 60000;
    }
    int64_t ttlMs = accessExpiresAtMs - accessIssuedAtMs;
    if (accessIssuedAtMs <= 0 || ttlMs <= 0) {
        ttlMs = 7200LL * 1000LL;
    }
    const int64_t pctLeadMs = (ttlMs * 15) / 100;
    const int64_t minLeadMs = 10LL * 60LL * 1000LL;
    const int64_t leadMs = (pctLeadMs > minLeadMs) ? pctLeadMs : minLeadMs;
    const int64_t clampedJitter = std::clamp<int64_t>(jitterPermille, 0, 1000);
    const int64_t jitterMs = clampedJitter * 30; // 0..30,000 ms
    const int64_t estServerNowMs = clientNowMs + serverClockOffsetMs;
    const int64_t triggerServerMs = accessExpiresAtMs - leadMs + jitterMs;
    const int64_t delayMs = triggerServerMs - estServerNowMs;
    return (delayMs < 1000) ? 1000 : delayMs;
}

constexpr SessionRecoveryAction DecideSessionRecoveryAction(
    CredentialRejectionV2 rejection,
    bool refreshTransportFailed,
    bool hasRefreshToken) noexcept {
    if (rejection == CredentialRejectionV2::TransientBackendUnavailable || refreshTransportFailed) {
        return SessionRecoveryAction::KeepSessionBackoff;
    }
    if (rejection == CredentialRejectionV2::RecoverableAccessExpired) {
        return hasRefreshToken
            ? SessionRecoveryAction::SilentRefreshAndReplay
            : SessionRecoveryAction::ForceLogoutWithReason;
    }
    if (rejection == CredentialRejectionV2::None) {
        return SessionRecoveryAction::Ignore;
    }
    return SessionRecoveryAction::ForceLogoutWithReason;
}

} // namespace cohavora::auth
