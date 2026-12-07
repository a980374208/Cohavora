// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string_view>

namespace cohavora::auth {

enum class CredentialRejection { None, Expired, Invalid, Replaced };

constexpr CredentialRejection ClassifyCredentialRejection(int businessCode) noexcept {
    if (businessCode == 1501) return CredentialRejection::Expired;
    if (businessCode == 1506 || businessCode == 100010) return CredentialRejection::Replaced;
    if ((businessCode >= 1502 && businessCode <= 1507) || businessCode == 100004)
        return CredentialRejection::Invalid;
    return CredentialRejection::None;
}

constexpr bool CanRetryWithoutResponse(std::string_view path) noexcept {
    // Join retains the existing admission retry contract. Login/logout and
    // meeting mutations may already have taken effect when the socket closes.
    return path == "/meeting/join_meeting" || path == "/meeting/get_meeting_token" ||
        path == "/meeting/get_meetings" || path == "/meeting/get_meeting" ||
        path == "/user/get_profile" || path == "/directory/search" ||
        path == "/directory/get_org_tree" || path == "/directory/get_dept_members" ||
        path == "/contact/sync_snapshot" || path == "/contact/list_requests" ||
        path == "/call/active" || path == "/user/register_push_token" ||
        path == "/user/unregister_push_token";
}

} // namespace cohavora::auth
