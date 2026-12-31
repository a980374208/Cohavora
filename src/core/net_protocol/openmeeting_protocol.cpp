// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/net_protocol/openmeeting_protocol.h"

#include "src/core/security/safe_log_redactor.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>

namespace cohavora::net_protocol {
namespace {

unsigned char ToLowerAscii(unsigned char ch) noexcept {
    return (ch >= 'A' && ch <= 'Z') ? static_cast<unsigned char>(ch - 'A' + 'a') : ch;
}

bool ContainsInsensitive(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty()) return true;
    if (haystack.size() < needle.size()) return false;
    for (size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool eq = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            if (ToLowerAscii(static_cast<unsigned char>(haystack[i + j])) !=
                ToLowerAscii(static_cast<unsigned char>(needle[j]))) {
                eq = false;
                break;
            }
        }
        if (eq) return true;
    }
    return false;
}

bool ContainsAnyInsensitive(std::string_view haystack,
                            std::initializer_list<std::string_view> needles) noexcept {
    for (const auto n : needles) {
        if (ContainsInsensitive(haystack, n)) return true;
    }
    return false;
}

std::string TrimCopy(std::string_view s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])) != 0) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])) != 0) --end;
    return std::string(s.substr(start, end - start));
}

BusinessErrorKey ErrorKeyForBusinessCode(int32_t code) noexcept {
    switch (code) {
    case 100001:
    case 1102:
        return BusinessErrorKey::AlreadyRegistered;
    case 100002:
        return BusinessErrorKey::WrongPassword;
    case 100003:
    case 1101:
        return BusinessErrorKey::AccountNotFound;
    case 100010:
        return BusinessErrorKey::SessionReplaced;
    case 100012:
        return BusinessErrorKey::AccountDisabled;
    case 100013:
        return BusinessErrorKey::PasswordChanged;
    case 100011:
    case 100014:
    case 100016:
        return BusinessErrorKey::SessionRevoked;
    case 100015:
        return BusinessErrorKey::RefreshTokenExpired;
    case 100004:
    case 1501:
    case 1502:
    case 1503:
    case 1504:
    case 1505:
    case 1506:
    case 1507:
        return BusinessErrorKey::TokenExpired;
    case 200001:
        return BusinessErrorKey::MeetingUserLimit;
    case 200002:
        return BusinessErrorKey::MeetingPassword;
    case 200003:
        return BusinessErrorKey::MeetingPermissionDenied;
    case 200004:
        return BusinessErrorKey::MeetingUnavailable;
    case 200005:
        return BusinessErrorKey::MeetingAgentAlreadyOnline;
    case 200006:
        return BusinessErrorKey::MeetingAgentBusy;
    case 300001:
        return BusinessErrorKey::ContactBlocked;
    case 300002:
        return BusinessErrorKey::ContactRequestNotFound;
    case 300003:
        return BusinessErrorKey::ContactRequestAlreadyHandled;
    case 300004:
        return BusinessErrorKey::ContactNotFound;
    case 300005:
        return BusinessErrorKey::DepartmentNotFound;
    case 310001:
        return BusinessErrorKey::CallBusy;
    case 310002:
        return BusinessErrorKey::CallNotFound;
    case 310003:
        return BusinessErrorKey::CallAlreadyEnded;
    case 310004:
        return BusinessErrorKey::CallPermissionDenied;
    case 320001:
        return BusinessErrorKey::GuildNotFound;
    case 320002:
        return BusinessErrorKey::GuildInviteInvalid;
    case 320003:
        return BusinessErrorKey::GuildPermissionDenied;
    case 320004:
        return BusinessErrorKey::ChannelNotFound;
    case 320005:
        return BusinessErrorKey::VoiceChannelFull;
    case 320006:
        return BusinessErrorKey::DmBlockedByPrivacy;
    case 320007:
        return BusinessErrorKey::GuildOwnerCannotLeave;
    case 320008:
        return BusinessErrorKey::ChannelPassword;
    case 1004:
        return BusinessErrorKey::RecordNotFound;
    case 500:
        return BusinessErrorKey::ServerInternal;
    case 900002:
        return BusinessErrorKey::ServerDatabase;
    case 900004:
        return BusinessErrorKey::ServerNetwork;
    case 900007:
        return BusinessErrorKey::ServerData;
    default:
        return BusinessErrorKey::None;
    }
}

constexpr std::array<HttpRouteSpec, 73> kRoutes = {{
    // Auth / User
    {"/user/login", false, false, false, false},
    {"/user/guest_login", false, false, false, false},
    {"/user/refresh_token", false, false, false, false},
    {"/user/sessions", true, true, false, false},
    {"/user/revoke_session", true, false, false, false},
    {"/admin/user/register", false, false, true, false},
    {"/user/logout", true, false, false, true},
    {"/user/get_profile", true, true, false, false},
    {"/user/update_profile", true, false, false, false},
    {"/user/update_user_password", true, false, false, false},
    {"/user/register_push_token", true, true, false, false},
    {"/user/unregister_push_token", true, true, false, true},
    // Meeting
    {"/meeting/create_immediate_meeting", true, false, false, false},
    {"/meeting/join_meeting", true, true, false, false},
    {"/meeting/get_meeting_token", true, true, false, false},
    {"/meeting/get_meetings", true, true, false, false},
    {"/meeting/get_meeting", true, true, false, false},
    {"/meeting/book_meeting", true, false, false, false},
    {"/meeting/update_meeting", true, false, false, false},
    {"/meeting/leave_meeting", true, false, false, false},
    {"/meeting/end_meeting", true, false, false, false},
    {"/meeting/set_meeting_host_info", true, false, false, false},
    {"/meeting/remove_participants", true, false, false, false},
    // AI Agent
    {"/meeting/request_agent_token", true, false, false, false},
    {"/meeting/get_agent_status", true, false, false, false},
    // Directory
    {"/directory/search", true, true, false, false},
    {"/directory/get_org_tree", true, true, false, false},
    {"/directory/get_dept_members", true, true, false, false},
    // Contact
    {"/contact/sync_snapshot", true, true, false, false},
    {"/contact/upsert_relation", true, false, false, false},
    {"/contact/remove_relation", true, false, false, false},
    {"/contact/manage_group", true, false, false, false},
    {"/contact/send_request", true, false, false, false},
    {"/contact/handle_request", true, false, false, false},
    {"/contact/list_requests", true, true, false, false},
    // Call
    {"/call/start", true, false, false, false},
    {"/call/accept", true, false, false, false},
    {"/call/reject", true, false, false, false},
    {"/call/cancel", true, false, false, false},
    // Guild / Channel / Voice (Oopz Channel Mode)
    {"/guild/list_joined", true, true, false, false},
    {"/guild/list_members", true, true, false, false},
    {"/guild/create", true, false, false, false},
    {"/guild/update", true, false, false, false},
    {"/guild/delete", true, false, false, false},
    {"/guild/join_by_invite", true, false, false, false},
    {"/guild/leave", true, false, false, false},
    {"/guild/kick_member", true, false, false, false},
    {"/guild/create_invite", true, false, false, false},
    {"/guild/update_member_roles", true, false, false, false},
    {"/guild/upsert_role", true, false, false, false},
    {"/guild/delete_role", true, false, false, false},
    {"/guild/list_bans", true, true, false, false},
    {"/guild/ban_member", true, false, false, false},
    {"/guild/unban_member", true, false, false, false},
    {"/guild/kick_voice_member", true, false, false, false},
    {"/guild/create_channel", true, false, false, false},
    {"/guild/update_channel", true, false, false, false},
    {"/guild/delete_channel", true, false, false, false},
    {"/guild/set_pref", true, false, false, false},
    {"/guild/join_voice", true, false, false, false},
    {"/guild/update_voice_state", true, false, false, false},
    {"/guild/leave_voice", true, false, false, false},
    // Channel Text Messages
    {"/channel_msg/history", true, true, false, false},
    {"/channel_msg/search", true, true, false, false},
    {"/channel_msg/send", true, false, false, false},
    {"/channel_msg/react", true, false, false, false},
    {"/channel_msg/pin", true, false, false, false},
    {"/channel_msg/delete", true, false, false, false},
    // Direct Messages (DM)
    {"/dm/list_threads", true, true, false, false},
    {"/dm/history", true, true, false, false},
    {"/dm/open_thread", true, false, false, false},
    {"/dm/send", true, false, false, false},
    // Media Upload
    {"/media/upload", true, false, false, false},
}};

// Special case /call/active kept in FindHttpRouteSpec alongside kRoutes (35 total!)
inline constexpr HttpRouteSpec kCallActiveRoute{"/call/active", true, true, false, false};

bool ReadInt32Field(const nlohmann::json& obj, const char* key, int32_t def, int32_t& out) {
    if (!obj.contains(key) || obj[key].is_null()) {
        out = def;
        return true;
    }
    int64_t v = 0;
    if (!ParseStrictSafeInt64(obj[key], def, v)) return false;
    if (v < (std::numeric_limits<int32_t>::min)() || v > (std::numeric_limits<int32_t>::max)()) {
        return false;
    }
    out = static_cast<int32_t>(v);
    return true;
}

} // namespace

std::optional<HttpRouteSpec> FindHttpRouteSpec(std::string_view path) noexcept {
    if (path == kCallActiveRoute.path) {
        return kCallActiveRoute;
    }
    for (const auto& route : kRoutes) {
        if (route.path == path) {
            HttpRouteSpec copy = route;
            copy.retryable_without_response =
                route.retryable_without_response || cohavora::auth::CanRetryWithoutResponse(path);
            return copy;
        }
    }
    return std::nullopt;
}

BusinessErrorKey ClassifyOpenMeetingError(
    HttpFailureLayer layer,
    int32_t client_code,
    int32_t business_code,
    std::string_view raw_message,
    bool force_token_expired) noexcept {
    const std::string trimmed = TrimCopy(raw_message);
    if (layer == HttpFailureLayer::Policy && !trimmed.empty()) {
        return BusinessErrorKey::PolicyBlocked;
    }

    const int32_t code = (business_code != 0) ? business_code : client_code;
    if (const auto by_code = ErrorKeyForBusinessCode(code); by_code != BusinessErrorKey::None) {
        return by_code;
    }

    const bool token_rejected = force_token_expired ||
        cohavora::auth::ClassifyCredentialRejection(code) !=
            cohavora::auth::CredentialRejection::None ||
        ContainsAnyInsensitive(trimmed, {
            "TokenExpiredError", "TokenInvalidError", "TokenMalformedError",
            "TokenNotValidYetError", "TokenUnknownError", "TokenKickedError",
            "TokenNotExistError", "NotFoundUserTokenErr"});
    if (token_rejected) {
        return BusinessErrorKey::TokenExpired;
    }

    // Match longer meeting-specific identifiers before shorter auth ones.
    if (ContainsAnyInsensitive(trimmed, {"MeetingUserLimitError", "user already in meeting"})) {
        return BusinessErrorKey::MeetingUserLimit;
    }
    if (ContainsInsensitive(trimmed, "MeetingPasswordError")) {
        return BusinessErrorKey::MeetingPassword;
    }
    if (ContainsInsensitive(trimmed, "ChannelPasswordError")) {
        return BusinessErrorKey::ChannelPassword;
    }
    if (ContainsInsensitive(trimmed, "MeetingAuthCheckError")) {
        return BusinessErrorKey::MeetingPermissionDenied;
    }
    if (ContainsAnyInsensitive(trimmed, {"MeetingCompleteError", "can not start meeting"})) {
        return BusinessErrorKey::MeetingUnavailable;
    }
    if (ContainsInsensitive(trimmed, "MeetingAgentAlreadyOnlineError")) {
        return BusinessErrorKey::MeetingAgentAlreadyOnline;
    }
    if (ContainsInsensitive(trimmed, "MeetingAgentClaimBusyError")) {
        return BusinessErrorKey::MeetingAgentBusy;
    }

    if (ContainsAnyInsensitive(trimmed, {"RegisteredAlreadyError", "userID repeated", "already registered"})) {
        return BusinessErrorKey::AlreadyRegistered;
    }
    if (ContainsAnyInsensitive(trimmed, {"PasswordErr", "wrong password"})) {
        return BusinessErrorKey::WrongPassword;
    }
    if (ContainsAnyInsensitive(trimmed, {"NotFoundAccountErr", "UserIDNotFoundError", "not found user"})) {
        return BusinessErrorKey::AccountNotFound;
    }
    if (ContainsInsensitive(trimmed, "KickOffMeetingError")) {
        return BusinessErrorKey::SessionReplaced;
    }
    if (ContainsInsensitive(trimmed, "AccountDisabledError")) {
        return BusinessErrorKey::AccountDisabled;
    }
    if (ContainsInsensitive(trimmed, "PasswordChangedError")) {
        return BusinessErrorKey::PasswordChanged;
    }
    if (ContainsAnyInsensitive(trimmed, {"SessionRevokedError", "RefreshTokenReuseError", "RefreshTokenInvalidError"})) {
        return BusinessErrorKey::SessionRevoked;
    }
    if (ContainsInsensitive(trimmed, "RefreshTokenExpiredError")) {
        return BusinessErrorKey::RefreshTokenExpired;
    }

    if (ContainsInsensitive(trimmed, "ContactBlockedError")) {
        return BusinessErrorKey::ContactBlocked;
    }
    if (ContainsInsensitive(trimmed, "ContactRequestNotFoundError")) {
        return BusinessErrorKey::ContactRequestNotFound;
    }
    if (ContainsInsensitive(trimmed, "ContactRequestAlreadyHandledError")) {
        return BusinessErrorKey::ContactRequestAlreadyHandled;
    }
    if (ContainsInsensitive(trimmed, "ContactNotFoundError")) {
        return BusinessErrorKey::ContactNotFound;
    }
    if (ContainsInsensitive(trimmed, "DepartmentNotFoundError")) {
        return BusinessErrorKey::DepartmentNotFound;
    }

    if (ContainsInsensitive(trimmed, "CallBusyError")) {
        return BusinessErrorKey::CallBusy;
    }
    if (ContainsInsensitive(trimmed, "CallNotFoundError")) {
        return BusinessErrorKey::CallNotFound;
    }
    if (ContainsInsensitive(trimmed, "CallAlreadyEndedError")) {
        return BusinessErrorKey::CallAlreadyEnded;
    }
    if (ContainsInsensitive(trimmed, "CallPermissionDeniedError")) {
        return BusinessErrorKey::CallPermissionDenied;
    }

    if (ContainsInsensitive(trimmed, "GuildNotFoundError")) {
        return BusinessErrorKey::GuildNotFound;
    }
    if (ContainsInsensitive(trimmed, "GuildInviteInvalidError")) {
        return BusinessErrorKey::GuildInviteInvalid;
    }
    if (ContainsInsensitive(trimmed, "GuildPermissionDeniedError")) {
        return BusinessErrorKey::GuildPermissionDenied;
    }
    if (ContainsInsensitive(trimmed, "ChannelNotFoundError")) {
        return BusinessErrorKey::ChannelNotFound;
    }
    if (ContainsInsensitive(trimmed, "VoiceChannelFullError")) {
        return BusinessErrorKey::VoiceChannelFull;
    }
    if (ContainsInsensitive(trimmed, "DmBlockedByPrivacyError")) {
        return BusinessErrorKey::DmBlockedByPrivacy;
    }
    if (ContainsInsensitive(trimmed, "GuildOwnerCannotLeaveError")) {
        return BusinessErrorKey::GuildOwnerCannotLeave;
    }

    if (ContainsAnyInsensitive(trimmed, {"RecordNotFoundError", "not found room"})) {
        return BusinessErrorKey::RecordNotFound;
    }
    if ((code == 1001 && trimmed.empty()) || ContainsInsensitive(trimmed, "ArgsError")) {
        return BusinessErrorKey::InvalidParams;
    }
    if (ContainsInsensitive(trimmed, "ServerInternalError")) {
        return BusinessErrorKey::ServerInternal;
    }
    if (ContainsInsensitive(trimmed, "DatabaseError")) {
        return BusinessErrorKey::ServerDatabase;
    }
    if (layer == HttpFailureLayer::Business && ContainsInsensitive(trimmed, "NetworkError")) {
        return BusinessErrorKey::ServerNetwork;
    }
    if (ContainsInsensitive(trimmed, "DataError")) {
        return BusinessErrorKey::ServerData;
    }
    if (layer == HttpFailureLayer::Parse) {
        return BusinessErrorKey::ParseFailed;
    }
    return BusinessErrorKey::Unknown;
}

ParsedOpenMeetingEnvelope ParseOpenMeetingEnvelope(
    int32_t http_status,
    const uint8_t* body,
    size_t body_len,
    HttpTransportErrorKind transport_error) {
    ParsedOpenMeetingEnvelope out;
    out.http_status = http_status;

    if (transport_error == HttpTransportErrorKind::ResponseTooLarge ||
        body_len > kMaxHttpResponseBytes) {
        out.failure_layer = HttpFailureLayer::Http;
        out.client_code = static_cast<int32_t>(ClientErrorCode::ResponseTooLarge);
        out.error_key = BusinessErrorKey::ParseFailed;
        out.error_message = "Response body exceeded 4 MiB limit.";
        return out;
    }
    if (transport_error == HttpTransportErrorKind::RedirectRejected ||
        (http_status >= 300 && http_status < 400)) {
        out.failure_layer = HttpFailureLayer::Http;
        out.client_code = static_cast<int32_t>(ClientErrorCode::RedirectRejected);
        out.error_key = BusinessErrorKey::PolicyBlocked;
        out.error_message = "HTTP redirect is forbidden.";
        return out;
    }

    if (body && body_len > 0) {
        const std::string_view raw_sv(reinterpret_cast<const char*>(body), body_len);
        auto doc = nlohmann::json::parse(raw_sv, nullptr, false);
        if (!doc.is_discarded() && doc.is_object()) {
            const bool has_err_code = doc.contains("errCode") && doc["errCode"].is_number();
            int32_t err_code = 0;
            if (has_err_code) {
                int64_t code_val = 0;
                if (ParseStrictSafeInt64(doc["errCode"], 0, code_val)) {
                    err_code = static_cast<int32_t>(code_val);
                } else {
                    out.failure_layer = HttpFailureLayer::Parse;
                    out.client_code = static_cast<int32_t>(ClientErrorCode::ParseError);
                    out.error_key = BusinessErrorKey::ParseFailed;
                    out.error_message = "Invalid errCode field type in response JSON.";
                    return out;
                }
            }

            std::string err_msg;
            if (doc.contains("errMsg") && doc["errMsg"].is_string()) {
                err_msg = TrimCopy(doc["errMsg"].get<std::string>());
            }
            if (err_msg.empty() && doc.contains("errDlt") && doc["errDlt"].is_string()) {
                err_msg = TrimCopy(doc["errDlt"].get<std::string>());
            }
            const std::string safe_err_msg = security::RedactLogText(err_msg);

            if (has_err_code && err_code != 0) {
                out.failure_layer = HttpFailureLayer::Business;
                out.client_code = err_code;
                out.business_code = err_code;
                out.credential_rejection = cohavora::auth::ClassifyCredentialRejection(err_code);
                out.error_key = ClassifyOpenMeetingError(
                    HttpFailureLayer::Business, err_code, err_code, safe_err_msg);
                out.error_message = safe_err_msg;
                if (doc.contains("data")) {
                    out.data_json = doc["data"].dump();
                }
                return out;
            }

            if (transport_error == HttpTransportErrorKind::None &&
                http_status >= 200 && http_status < 300) {
                if (!has_err_code) {
                    out.failure_layer = HttpFailureLayer::Parse;
                    out.client_code = static_cast<int32_t>(ClientErrorCode::ParseError);
                    out.error_key = BusinessErrorKey::ParseFailed;
                    out.error_message = "Missing numeric errCode in response JSON.";
                    return out;
                }
                out.ok = true;
                out.data_json = doc.contains("data") ? doc["data"].dump() : std::string("null");
                return out;
            }

            // Non-2xx HTTP with JSON body (e.g. gateway error message without errCode)
            out.failure_layer = !safe_err_msg.empty() ? HttpFailureLayer::Business : HttpFailureLayer::Http;
            out.client_code = static_cast<int32_t>(ClientErrorCode::NetworkError);
            out.error_key = ClassifyOpenMeetingError(
                out.failure_layer, out.client_code, 0, safe_err_msg,
                http_status == 401);
            out.error_message = safe_err_msg;
            return out;
        }
    }

    if (transport_error != HttpTransportErrorKind::None) {
        out.failure_layer = HttpFailureLayer::Network;
        out.client_code = static_cast<int32_t>(ClientErrorCode::NetworkError);
        out.error_key = BusinessErrorKey::ServerNetwork;
        out.error_message = "Network transport failed.";
        return out;
    }

    if (http_status < 200 || http_status >= 300) {
        out.failure_layer = HttpFailureLayer::Http;
        out.client_code = static_cast<int32_t>(ClientErrorCode::NetworkError);
        out.error_key = (http_status == 401) ? BusinessErrorKey::TokenExpired : BusinessErrorKey::Unknown;
        out.error_message = "HTTP request failed.";
        return out;
    }

    out.failure_layer = HttpFailureLayer::Parse;
    out.client_code = static_cast<int32_t>(ClientErrorCode::ParseError);
    out.error_key = BusinessErrorKey::ParseFailed;
    out.error_message = "Empty or malformed JSON response body.";
    return out;
}

bool ParseStrictSafeInt64(const nlohmann::json& value, int64_t default_value, int64_t& out) {
    if (value.is_null()) {
        out = default_value;
        return true;
    }
    if (value.is_string()) {
        const std::string text = value.get<std::string>();
        if (text.empty() || text.front() == '+' ||
            (text.size() > 1 && text.front() == '0') ||
            (text.size() > 2 && text[0] == '-' && text[1] == '0')) {
            return false;
        }
        size_t idx = (text[0] == '-') ? 1u : 0u;
        if (idx >= text.size()) return false;
        for (; idx < text.size(); ++idx) {
            if (text[idx] < '0' || text[idx] > '9') return false;
        }
        try {
            size_t pos = 0;
            const long long parsed = std::stoll(text, &pos, 10);
            if (pos != text.size()) return false;
            out = static_cast<int64_t>(parsed);
            return true;
        } catch (...) {
            return false;
        }
    }
    if (value.is_number_integer()) {
        const int64_t v = value.get<int64_t>();
        if (v > kMaxSafeJsonInteger || v < -kMaxSafeJsonInteger) {
            return false;
        }
        out = v;
        return true;
    }
    if (value.is_number_unsigned()) {
        const uint64_t u = value.get<uint64_t>();
        if (u > static_cast<uint64_t>(kMaxSafeJsonInteger)) {
            return false;
        }
        out = static_cast<int64_t>(u);
        return true;
    }
    if (value.is_number_float()) {
        const double d = value.get<double>();
        if (!std::isfinite(d) || std::floor(d) != d ||
            std::abs(d) > static_cast<double>(kMaxSafeJsonInteger)) {
            return false;
        }
        out = static_cast<int64_t>(d);
        return true;
    }
    return false;
}

bool ValidateRepeatRuleJson(
    const nlohmann::json& repeat_obj,
    bool allow_custom_rule,
    std::string* out_error_reason) {
    auto fail = [&](std::string msg) {
        if (out_error_reason) *out_error_reason = std::move(msg);
        return false;
    };
    if (!repeat_obj.is_object()) {
        return fail("repeatInfo must be an object");
    }
    std::string raw_type = "None";
    if (repeat_obj.contains("repeatType") && !repeat_obj["repeatType"].is_null()) {
        if (!repeat_obj["repeatType"].is_string()) return fail("repeatType must be a string");
        raw_type = repeat_obj["repeatType"].get<std::string>();
        if (raw_type.empty()) raw_type = "None";
    }
    int64_t end_date = 0;
    if (repeat_obj.contains("endDate") && !ParseStrictSafeInt64(repeat_obj["endDate"], 0, end_date)) {
        return fail("repeatInfo.endDate is invalid");
    }
    int32_t repeat_times = 0;
    if (!ReadInt32Field(repeat_obj, "repeatTimes", 0, repeat_times)) {
        return fail("repeatInfo.repeatTimes is invalid");
    }
    std::string uint_type;
    if (repeat_obj.contains("uintType") && !repeat_obj["uintType"].is_null()) {
        if (!repeat_obj["uintType"].is_string()) return fail("repeatInfo.uintType must be a string");
        uint_type = repeat_obj["uintType"].get<std::string>();
    }
    int32_t interval = 0;
    if (!ReadInt32Field(repeat_obj, "interval", 0, interval)) {
        return fail("repeatInfo.interval is invalid");
    }

    const bool is_none = (raw_type == "None");
    const bool is_standard = (raw_type == "Daily" || raw_type == "Weekly" ||
                              raw_type == "WeekDay" || raw_type == "Monthly");
    const bool is_custom = (raw_type == "Custom");
    if (!is_none && !is_standard && !is_custom) {
        return fail("unsupported repeatType");
    }
    if (repeat_obj.contains("repeatDaysOfWeek") && !repeat_obj["repeatDaysOfWeek"].is_null()) {
        if (!repeat_obj["repeatDaysOfWeek"].is_array()) {
            return fail("repeatDaysOfWeek must be an array");
        }
        for (const auto& item : repeat_obj["repeatDaysOfWeek"]) {
            int64_t day = -1;
            if (!ParseStrictSafeInt64(item, -1, day) || day < 0 || day > 6) {
                return fail("repeatDaysOfWeek element must be 0..6");
            }
        }
    }
    if (is_none) {
        if (end_date != 0 || repeat_times != 0 || !uint_type.empty() || interval != 0) {
            return fail("repeatType=None must not set endDate/repeatTimes/uintType/interval");
        }
        return true;
    }
    if (is_standard) {
        if (end_date < 0 || repeat_times != 0 || !uint_type.empty() || interval != 0) {
            return fail("standard repeatType cannot set repeatTimes/uintType/interval");
        }
        return true;
    }
    if (!allow_custom_rule) {
        return fail("Custom repeatType is not allowed");
    }
    if (uint_type != "Day" && uint_type != "Week" && uint_type != "Month") {
        return fail("Custom repeat requires uintType Day/Week/Month");
    }
    if (interval < 1 || interval > 365) {
        return fail("Custom repeat interval must be 1..365");
    }
    if (repeat_times < 0 || repeat_times > 1000) {
        return fail("Custom repeat repeatTimes must be 0..1000");
    }
    return true;
}

bool ValidateMeetingCatalogDetailJson(const nlohmann::json& detail_obj) {
    if (!detail_obj.is_object()) return false;
    if (!detail_obj.contains("info") || !detail_obj["info"].is_object()) return false;
    const auto& info = detail_obj["info"];
    if (!info.contains("systemGenerated") || !info["systemGenerated"].is_object()) return false;
    const auto& sys_gen = info["systemGenerated"];
    if (!sys_gen.contains("meetingID") || !sys_gen["meetingID"].is_string() ||
        sys_gen["meetingID"].get<std::string>().empty()) {
        return false;
    }
    if (info.contains("creatorDefinedMeeting") && info["creatorDefinedMeeting"].is_object()) {
        const auto& cdef = info["creatorDefinedMeeting"];
        if (cdef.contains("scheduledTime") && !cdef["scheduledTime"].is_null()) {
            int64_t ts = 0;
            if (!ParseStrictSafeInt64(cdef["scheduledTime"], 0, ts)) return false;
        }
        if (cdef.contains("meetingDuration") && !cdef["meetingDuration"].is_null()) {
            int64_t dur = 0;
            if (!ParseStrictSafeInt64(cdef["meetingDuration"], 0, dur)) return false;
        }
        if (cdef.contains("repeatInfo") && !cdef["repeatInfo"].is_null()) {
            if (!ValidateRepeatRuleJson(cdef["repeatInfo"], true)) return false;
        }
        if (cdef.contains("hasPassword") && !cdef["hasPassword"].is_null() && !cdef["hasPassword"].is_boolean()) {
            return false;
        }
    }
    return true;
}

OpenMeetingHttpSessionEngine::OpenMeetingHttpSessionEngine(HttpTransportHooks hooks)
    : hooks_(std::move(hooks)) {}

OpenMeetingHttpSessionEngine::~OpenMeetingHttpSessionEngine() {
    CancelPendingRetryTimers();
}

void OpenMeetingHttpSessionEngine::SetDebugHttpEnabled(bool enabled) noexcept {
    debug_http_enabled_ = enabled;
}

ServiceEndpointPolicyResult OpenMeetingHttpSessionEngine::SetBaseUrl(std::string_view url) {
    CancelPendingRetryTimers();
    auto policy = EvaluateServiceEndpoint(url, debug_http_enabled_);
    if (policy.canonical_url != base_url_) {
        ++auth_revision_;
        ++auth_state_revision_;
    }
    base_url_ = policy.canonical_url;
    return policy;
}

ServiceEndpointPolicyResult OpenMeetingHttpSessionEngine::SetRegistrationBaseUrl(std::string_view url) {
    auto policy = EvaluateServiceEndpoint(url, debug_http_enabled_);
    registration_base_url_ = policy.canonical_url;
    return policy;
}

void OpenMeetingHttpSessionEngine::SetSessionCredentials(
    std::string_view token,
    std::string_view user_id) {
    token_ = std::string(token);
    user_id_ = std::string(user_id);
    ++auth_revision_;
    ++auth_state_revision_;
}

uint64_t OpenMeetingHttpSessionEngine::BeginLoginTransition() {
    ++auth_revision_;
    return auth_revision_;
}

void OpenMeetingHttpSessionEngine::ClearSessionCredentials() {
    CancelPendingRetryTimers();
    token_.clear();
    user_id_.clear();
    ++auth_revision_;
    ++auth_state_revision_;
}

void OpenMeetingHttpSessionEngine::CancelPendingRetryTimers() {
    for (auto& req : in_flight_) {
        if (req.waiting_retry_timer && req.retry_timer_id != 0 && hooks_.cancel_timer) {
            hooks_.cancel_timer(req.retry_timer_id);
        }
        req.waiting_retry_timer = false;
    }
}

std::string OpenMeetingHttpSessionEngine::NextOperationId() {
    const int64_t ts = hooks_.now_ms ? hooks_.now_ms() : 0;
    const uint64_t seq = ++op_serial_;
    return std::to_string(ts) + "-" + std::to_string(seq);
}

void OpenMeetingHttpSessionEngine::FailImmediate(
    HttpCompletionCallback& cb,
    HttpFailureLayer layer,
    ClientErrorCode code,
    BusinessErrorKey key,
    std::string msg,
    std::string op_id) {
    if (!cb) return;
    HttpSessionResponse resp;
    resp.ok = false;
    resp.failure_layer = layer;
    resp.client_code = static_cast<int32_t>(code);
    resp.error_key = key;
    resp.error_message = std::move(msg);
    resp.operation_id = std::move(op_id);
    cb(resp);
}

uint64_t OpenMeetingHttpSessionEngine::SubmitPost(
    std::string_view route_path,
    std::string_view body_json,
    const HttpSubmitOptions& options,
    HttpCompletionCallback on_complete) {
    const std::string op_id = NextOperationId();
    const auto route = FindHttpRouteSpec(route_path);
    if (!route) {
        FailImmediate(on_complete, HttpFailureLayer::Policy, ClientErrorCode::InvalidServiceUrl,
                      BusinessErrorKey::InvalidParams, "Unknown route.", op_id);
        return 0;
    }
    if (route->requires_auth && token_.empty()) {
        FailImmediate(on_complete, HttpFailureLayer::Policy, ClientErrorCode::InvalidCredentials,
                      BusinessErrorKey::TokenExpired, "Missing user auth token.", op_id);
        return 0;
    }

    const std::string_view custom_base =
        !options.custom_base_url.empty() ? std::string_view(options.custom_base_url)
                                         : (route->allow_custom_origin
                                                ? std::string_view(registration_base_url_)
                                                : std::string_view());
    const auto resolved = ResolveServiceRequestUrl(
        base_url_, route_path, debug_http_enabled_, route->allow_custom_origin, custom_base);
    if (!resolved.allowed) {
        const ClientErrorCode code =
            (resolved.status == ServiceEndpointStatus::InsecureTransportBlocked)
                ? ClientErrorCode::InsecureTransport
                : ClientErrorCode::InvalidServiceUrl;
        FailImmediate(on_complete, HttpFailureLayer::Policy, code,
                      BusinessErrorKey::PolicyBlocked,
                      "Request URL blocked by endpoint policy.", op_id);
        return 0;
    }

    if (in_flight_.size() >= kMaxInFlightHttpRequests) {
        FailImmediate(on_complete, HttpFailureLayer::Network, ClientErrorCode::NetworkError,
                      BusinessErrorKey::ServerNetwork,
                      "Too many in-flight HTTP requests.", op_id);
        return 0;
    }

    InFlightRequest req;
    req.request_id = ++next_request_id_;
    req.captured_auth_revision = auth_revision_;
    req.captured_state_revision = auth_state_revision_;
    req.captured_base_url = custom_base.empty() ? base_url_ : std::string(custom_base);
    req.route_path = std::string(route_path);
    req.resolved_url = resolved.target_url;
    req.body_json = std::string(body_json);
    req.operation_id = op_id;
    req.timeout_ms = options.timeout_ms > 0 ? options.timeout_ms : kDefaultHttpTimeoutMs;
    req.attempt = 1;
    req.max_attempts = route->retryable_without_response ? 2 : 1;
    req.requires_auth = route->requires_auth;
    req.allow_stale_response = route->allow_stale_response || options.detached;
    req.detached = options.detached;
    req.on_complete = std::move(on_complete);

    req.headers.push_back({"Content-Type", "application/json; charset=utf-8"});
    req.headers.push_back({"operationID", req.operation_id});
    if (route->requires_auth) {
        req.headers.push_back({"token", token_});
    }
    if (options.creation_encryption.has_value() &&
        (route_path == "/meeting/create_immediate_meeting" ||
         route_path == "/meeting/book_meeting")) {
        req.headers.push_back(
            {"X-Meeting-E2EE-Required", *options.creation_encryption ? "true" : "false"});
    }

    const uint64_t req_id = req.request_id;
    in_flight_.push_back(std::move(req));
    DispatchAttempt(in_flight_.back());
    return req_id;
}

void OpenMeetingHttpSessionEngine::DispatchAttempt(InFlightRequest& req) {
    if (!hooks_.send_http_post) {
        return;
    }
    HttpDispatchRequest dispatch;
    dispatch.request_id = req.request_id;
    dispatch.url = req.resolved_url;
    dispatch.route_path = req.route_path;
    dispatch.body_json = req.body_json;
    dispatch.operation_id = req.operation_id;
    dispatch.headers = req.headers;
    dispatch.timeout_ms = req.timeout_ms;
    dispatch.max_response_bytes = kMaxHttpResponseBytes;
    dispatch.detached = req.detached;
    hooks_.send_http_post(dispatch);
}

void OpenMeetingHttpSessionEngine::OnHttpResponse(
    uint64_t request_id,
    int32_t http_status,
    HttpTransportErrorKind transport_error,
    bool response_started,
    const uint8_t* body,
    size_t body_len) {
    size_t idx = in_flight_.size();
    for (size_t i = 0; i < in_flight_.size(); ++i) {
        if (in_flight_[i].request_id == request_id) {
            idx = i;
            break;
        }
    }
    if (idx >= in_flight_.size()) {
        return;
    }

    const bool superseded =
        !in_flight_[idx].allow_stale_response &&
        (in_flight_[idx].captured_auth_revision != auth_revision_);
    if (superseded) {
        auto req = std::move(in_flight_[idx]);
        in_flight_.erase(in_flight_.begin() + static_cast<ptrdiff_t>(idx));
        FailImmediate(req.on_complete, HttpFailureLayer::Policy, ClientErrorCode::RequestSuperseded,
                      BusinessErrorKey::PolicyBlocked,
                      "The request was superseded by a session change.",
                      req.operation_id);
        return;
    }

    // Retry transient network failure before any HTTP response headers arrive.
    if (transport_error == HttpTransportErrorKind::TransientNetwork &&
        !response_started &&
        http_status == 0 &&
        in_flight_[idx].attempt < in_flight_[idx].max_attempts) {
        ++in_flight_[idx].attempt;
        if (hooks_.evict_idle_connections) {
            hooks_.evict_idle_connections();
        }
        if (hooks_.schedule_timer) {
            const uint64_t timer_id = ++next_timer_id_;
            in_flight_[idx].retry_timer_id = timer_id;
            in_flight_[idx].waiting_retry_timer = true;
            hooks_.schedule_timer(timer_id, kDefaultRetryDelayMs);
            return;
        }
        DispatchAttempt(in_flight_[idx]);
        return;
    }

    auto req = std::move(in_flight_[idx]);
    in_flight_.erase(in_flight_.begin() + static_cast<ptrdiff_t>(idx));

    const auto env = ParseOpenMeetingEnvelope(http_status, body, body_len, transport_error);
    HttpSessionResponse resp;
    resp.ok = env.ok;
    resp.failure_layer = env.failure_layer;
    resp.client_code = env.client_code;
    resp.business_code = env.business_code;
    resp.http_status = env.http_status;
    resp.error_key = env.error_key;
    resp.credential_rejection = env.credential_rejection;
    resp.error_message = env.error_message;
    resp.data_json = env.data_json;
    resp.operation_id = req.operation_id;

    if (!resp.ok &&
        req.requires_auth &&
        !req.allow_stale_response &&
        resp.credential_rejection != cohavora::auth::CredentialRejection::None &&
        req.captured_state_revision == auth_state_revision_) {
        const bool already_rejected =
            (last_rejected_state_revision_ == req.captured_state_revision &&
             last_rejected_base_url_ == req.captured_base_url);
        if (!already_rejected) {
            last_rejected_state_revision_ = req.captured_state_revision;
            last_rejected_base_url_ = req.captured_base_url;
            if (hooks_.on_credential_rejected) {
                hooks_.on_credential_rejected(req.captured_auth_revision, resp.credential_rejection);
            }
        }
    }

    if (req.on_complete) {
        req.on_complete(resp);
    }
}

void OpenMeetingHttpSessionEngine::OnTimerFired(uint64_t timer_id) {
    for (size_t i = 0; i < in_flight_.size(); ++i) {
        auto& req = in_flight_[i];
        if (req.waiting_retry_timer && req.retry_timer_id == timer_id) {
            req.waiting_retry_timer = false;
            req.retry_timer_id = 0;
            if (!req.allow_stale_response && req.captured_auth_revision != auth_revision_) {
                auto stale = std::move(req);
                in_flight_.erase(in_flight_.begin() + static_cast<ptrdiff_t>(i));
                FailImmediate(stale.on_complete, HttpFailureLayer::Policy,
                              ClientErrorCode::RequestSuperseded,
                              BusinessErrorKey::PolicyBlocked,
                              "The request was superseded by a session change.",
                              stale.operation_id);
                return;
            }
            DispatchAttempt(req);
            return;
        }
    }
}

} // namespace cohavora::net_protocol
