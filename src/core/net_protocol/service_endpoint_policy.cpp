// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/net_protocol/service_endpoint_policy.h"

#include <atomic>
#include <cctype>

namespace cohavora::net_protocol {
namespace {

constexpr int kModeUninitialized = -1;
constexpr int kModeStrictHttps = 0;
constexpr int kModeDebugHttp = 1;

std::atomic<int> g_transport_mode{kModeUninitialized};
std::atomic<bool> g_runtime_debug_http{false};

unsigned char ToLowerAscii(unsigned char ch) noexcept {
    return (ch >= 'A' && ch <= 'Z') ? static_cast<unsigned char>(ch - 'A' + 'a') : ch;
}

std::string ToLowerCopy(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        out.push_back(static_cast<char>(ToLowerAscii(static_cast<unsigned char>(ch))));
    }
    return out;
}

std::string_view TrimAsciiWhitespace(std::string_view s) noexcept {
    size_t start = 0;
    while (start < s.size() &&
           (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start &&
           (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n')) {
        --end;
    }
    return s.substr(start, end - start);
}

bool HasControlOrWhitespace(std::string_view s) noexcept {
    for (unsigned char ch : s) {
        if (ch <= 0x20u || ch == 0x7Fu) {
            return true;
        }
    }
    return false;
}

int HexDigitValue(unsigned char ch) noexcept {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

bool PercentDecodeOnce(std::string_view input, std::string& out, bool& changed) {
    out.clear();
    out.reserve(input.size());
    changed = false;
    for (size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '%') {
            if (i + 2 >= input.size()) {
                return false;
            }
            const int hi = HexDigitValue(static_cast<unsigned char>(input[i + 1]));
            const int lo = HexDigitValue(static_cast<unsigned char>(input[i + 2]));
            if (hi < 0 || lo < 0) {
                return false;
            }
            const unsigned char byte = static_cast<unsigned char>((hi << 4) | lo);
            if (byte == 0u) {
                return false;
            }
            out.push_back(static_cast<char>(byte));
            changed = true;
            i += 2;
        } else {
            out.push_back(input[i]);
        }
    }
    return true;
}

bool ContainsEncodedSlashOrBackslash(std::string_view s) noexcept {
    for (size_t i = 0; i + 2 < s.size(); ++i) {
        if (s[i] == '%') {
            const char c1 = static_cast<char>(ToLowerAscii(static_cast<unsigned char>(s[i + 1])));
            const char c2 = static_cast<char>(ToLowerAscii(static_cast<unsigned char>(s[i + 2])));
            if ((c1 == '2' && c2 == 'f') || (c1 == '5' && c2 == 'c')) {
                return true;
            }
        }
    }
    return false;
}

bool IsValidHostName(std::string_view host) noexcept {
    if (host.empty()) return false;
    if (host.front() == '[') {
        if (host.back() != ']' || host.size() <= 2) return false;
        const std::string_view inner = host.substr(1, host.size() - 2);
        for (unsigned char ch : inner) {
            if (!(std::isxdigit(ch) || ch == ':' || ch == '.')) {
                return false;
            }
        }
        return true;
    }
    if (host.find('[') != std::string_view::npos || host.find(']') != std::string_view::npos) {
        return false;
    }
    for (unsigned char ch : host) {
        if (ch == '\\' || ch == '@' || ch == '?' || ch == '#' || ch == '/' || ch == ':') {
            return false;
        }
        if (!(std::isalnum(ch) || ch == '.' || ch == '-' || ch == '_' || ch >= 0x80u)) {
            return false;
        }
    }
    return true;
}

bool ParsePortNumber(std::string_view port_str, int32_t& out_port) noexcept {
    if (port_str.empty() || port_str.size() > 5) return false;
    uint32_t val = 0;
    for (unsigned char ch : port_str) {
        if (ch < '0' || ch > '9') return false;
        val = val * 10u + static_cast<uint32_t>(ch - '0');
    }
    if (val == 0u || val > 65535u) return false;
    out_port = static_cast<int32_t>(val);
    return true;
}

} // namespace

bool InitializeGlobalTransportMode(bool debug_http_enabled) noexcept {
    const int requested = debug_http_enabled ? kModeDebugHttp : kModeStrictHttps;
    int expected = kModeUninitialized;
    if (g_transport_mode.compare_exchange_strong(
            expected, requested, std::memory_order_release, std::memory_order_acquire)) {
        return true;
    }
    return expected == requested;
}

bool IsStartupDebugHttpForced() noexcept {
    return g_transport_mode.load(std::memory_order_acquire) == kModeDebugHttp;
}

void SetRuntimeDebugHttpEnabled(bool enabled) noexcept {
    g_runtime_debug_http.store(enabled, std::memory_order_release);
}

bool IsRuntimeDebugHttpEnabled() noexcept {
    return g_runtime_debug_http.load(std::memory_order_acquire);
}

bool IsGlobalDebugHttpEnabled() noexcept {
    const int mode = g_transport_mode.load(std::memory_order_acquire);
    if (mode == kModeUninitialized) return false;
    return mode == kModeDebugHttp || g_runtime_debug_http.load(std::memory_order_acquire);
}

CredentialValidationError ValidateAccountCredentials(
    std::string_view account,
    std::string_view password) noexcept {
    if (account.size() < static_cast<size_t>(kMinAccountLength) ||
        account.size() > static_cast<size_t>(kMaxAccountLength)) {
        return CredentialValidationError::AccountLength;
    }
    if (password.size() < static_cast<size_t>(kMinPasswordLength) ||
        password.size() > static_cast<size_t>(kMaxPasswordLength)) {
        return CredentialValidationError::PasswordLength;
    }
    return CredentialValidationError::None;
}

PasswordUpdateValidationError ValidatePasswordUpdate(
    std::string_view current_password,
    std::string_view new_password,
    std::string_view confirm_password) noexcept {
    if (current_password.empty()) {
        return PasswordUpdateValidationError::CurrentPasswordRequired;
    }
    if (TrimAsciiWhitespace(new_password).size() < static_cast<size_t>(kMinPasswordLength) ||
        new_password.size() > static_cast<size_t>(kMaxPasswordLength)) {
        return PasswordUpdateValidationError::NewPasswordLength;
    }
    if (new_password != confirm_password) {
        return PasswordUpdateValidationError::ConfirmMismatch;
    }
    if (new_password == current_password) {
        return PasswordUpdateValidationError::SameAsCurrent;
    }
    return PasswordUpdateValidationError::None;
}

bool HasSafeServicePath(std::string_view encoded_path) noexcept {
    if (encoded_path.size() >= 2 &&
        encoded_path[encoded_path.size() - 1] == '/' &&
        encoded_path[encoded_path.size() - 2] == '/') {
        return false;
    }
    std::string current(encoded_path);
    for (int round = 0; round < 8; ++round) {
        if (ContainsEncodedSlashOrBackslash(current) ||
            current.find('\\') != std::string::npos) {
            return false;
        }
        size_t pos = 0;
        while (pos <= current.size()) {
            const size_t slash = current.find('/', pos);
            const std::string_view seg = (slash == std::string::npos)
                ? std::string_view(current).substr(pos)
                : std::string_view(current).substr(pos, slash - pos);
            std::string decoded_seg;
            bool seg_changed = false;
            if (!PercentDecodeOnce(seg, decoded_seg, seg_changed)) {
                return false;
            }
            if (decoded_seg == "." || decoded_seg == ".." ||
                decoded_seg.find('/') != std::string::npos ||
                decoded_seg.find('\\') != std::string::npos) {
                return false;
            }
            if (slash == std::string::npos) break;
            pos = slash + 1;
        }

        std::string next;
        bool changed = false;
        if (!PercentDecodeOnce(current, next, changed)) {
            return false;
        }
        if (!changed || next == current) {
            return true;
        }
        if (next.size() >= current.size()) {
            return false;
        }
        current = std::move(next);
    }
    return false;
}

ParsedServiceEndpoint ParseAndCanonicalizeServiceUrl(std::string_view raw_url) {
    const std::string_view trimmed = TrimAsciiWhitespace(raw_url);
    if (trimmed.empty() || HasControlOrWhitespace(trimmed)) {
        return {};
    }
    if (trimmed.find('?') != std::string_view::npos ||
        trimmed.find('#') != std::string_view::npos) {
        return {};
    }

    const size_t scheme_sep = trimmed.find("://");
    if (scheme_sep == std::string_view::npos || scheme_sep == 0) {
        return {};
    }
    const std::string scheme = ToLowerCopy(trimmed.substr(0, scheme_sep));
    if (scheme != "http" && scheme != "https") {
        return {};
    }
    const std::string_view rest = trimmed.substr(scheme_sep + 3);
    const size_t path_start = rest.find('/');
    const std::string_view authority = (path_start == std::string_view::npos)
        ? rest
        : rest.substr(0, path_start);
    const std::string_view raw_path = (path_start == std::string_view::npos)
        ? std::string_view()
        : rest.substr(path_start);

    if (authority.empty() || authority.find('@') != std::string_view::npos) {
        return {};
    }

    std::string_view raw_host = authority;
    int32_t explicit_port = -1;
    if (authority.front() == '[') {
        const size_t close_bracket = authority.find(']');
        if (close_bracket == std::string_view::npos) return {};
        raw_host = authority.substr(0, close_bracket + 1);
        if (close_bracket + 1 < authority.size()) {
            if (authority[close_bracket + 1] != ':') return {};
            if (!ParsePortNumber(authority.substr(close_bracket + 2), explicit_port)) {
                return {};
            }
        }
    } else {
        const size_t colon = authority.find(':');
        if (colon != std::string_view::npos) {
            if (authority.find(':', colon + 1) != std::string_view::npos) {
                return {}; // unbracketed colons invalid in host:port
            }
            raw_host = authority.substr(0, colon);
            if (!ParsePortNumber(authority.substr(colon + 1), explicit_port)) {
                return {};
            }
        }
    }

    if (!IsValidHostName(raw_host)) {
        return {};
    }
    const std::string host = ToLowerCopy(raw_host);
    const int32_t default_port = (scheme == "https") ? 443 : 80;
    const int32_t effective_port = (explicit_port > 0) ? explicit_port : default_port;
    const bool keep_port = (explicit_port > 0 && explicit_port != default_port);

    if (!raw_path.empty()) {
        if (!HasSafeServicePath(raw_path)) {
            return {};
        }
    }
    std::string path(raw_path);
    if (path.size() >= 2 && path[path.size() - 1] == '/' && path[path.size() - 2] == '/') {
        return {};
    }
    if (!path.empty() && path.back() == '/') {
        path.pop_back();
    }

    std::string canonical;
    canonical.reserve(scheme.size() + 3 + host.size() + 6 + path.size());
    canonical.append(scheme);
    canonical.append("://");
    canonical.append(host);
    if (keep_port) {
        canonical.push_back(':');
        canonical.append(std::to_string(explicit_port));
    }
    canonical.append(path);

    ParsedServiceEndpoint parsed;
    parsed.valid = true;
    parsed.scheme = scheme;
    parsed.host = host;
    parsed.explicit_port = keep_port ? explicit_port : -1;
    parsed.effective_port = effective_port;
    parsed.path = path;
    parsed.canonical_url = canonical;
    return parsed;
}

std::string CanonicalServiceUrl(std::string_view raw_url) {
    const auto parsed = ParseAndCanonicalizeServiceUrl(raw_url);
    return parsed.valid ? parsed.canonical_url : std::string();
}

ServiceEndpointPolicyResult EvaluateServiceEndpoint(
    std::string_view input,
    bool debug_http_enabled) {
    const std::string_view trimmed = TrimAsciiWhitespace(input);
    if (trimmed.empty()) {
        return {ServiceEndpointStatus::Unconfigured, {}};
    }
    const auto parsed = ParseAndCanonicalizeServiceUrl(trimmed);
    if (!parsed.valid) {
        return {ServiceEndpointStatus::InvalidUrl, {}};
    }
    if (parsed.scheme == "https") {
        return {ServiceEndpointStatus::HttpsAllowed, parsed.canonical_url};
    }
    if (debug_http_enabled) {
        return {ServiceEndpointStatus::DebugHttpAllowed, parsed.canonical_url};
    }
    return {ServiceEndpointStatus::InsecureTransportBlocked, parsed.canonical_url};
}

ServiceEndpointPolicyResult EvaluateServiceEndpoint(std::string_view input) {
    return EvaluateServiceEndpoint(input, IsGlobalDebugHttpEnabled());
}

bool IsSameOrigin(std::string_view base_url, std::string_view target_url) {
    const auto a = ParseAndCanonicalizeServiceUrl(base_url);
    const auto b = ParseAndCanonicalizeServiceUrl(target_url);
    if (!a.valid || !b.valid) {
        return false;
    }
    return a.scheme == b.scheme &&
           a.host == b.host &&
           a.effective_port == b.effective_port;
}

ResolvedRequestUrl ResolveServiceRequestUrl(
    std::string_view base_url,
    std::string_view path,
    bool debug_http_enabled,
    bool allow_custom_origin,
    std::string_view custom_base_url) {
    const std::string_view effective_raw =
        (!custom_base_url.empty() && allow_custom_origin) ? custom_base_url : base_url;
    const auto base_policy = EvaluateServiceEndpoint(effective_raw, debug_http_enabled);
    if (!base_policy.RequestAllowed()) {
        return {base_policy.status, false, false, {}};
    }
    if (path.empty() || path.front() != '/' ||
        (path.size() >= 2 && path[1] == '/') ||
        path.find('?') != std::string_view::npos ||
        path.find('#') != std::string_view::npos ||
        HasControlOrWhitespace(path)) {
        return {ServiceEndpointStatus::InvalidUrl, false, false, {}};
    }

    const std::string candidate = base_policy.canonical_url + std::string(path);
    const auto target_policy = EvaluateServiceEndpoint(candidate, debug_http_enabled);
    if (!target_policy.RequestAllowed()) {
        return {target_policy.status, false, false, {}};
    }
    const bool same_origin = IsSameOrigin(base_policy.canonical_url, target_policy.canonical_url);
    if (!same_origin) {
        return {ServiceEndpointStatus::InvalidUrl, false, false, {}};
    }
    return {target_policy.status, true, true, target_policy.canonical_url};
}

std::string BuildUserEventsWebSocketUrl(
    std::string_view http_or_ws_base_url,
    int64_t since_seq) {
    const std::string_view trimmed = TrimAsciiWhitespace(http_or_ws_base_url);
    if (trimmed.empty() || HasControlOrWhitespace(trimmed)) {
        return {};
    }
    std::string normalized(trimmed);
    const size_t sep = normalized.find("://");
    if (sep == std::string::npos || sep == 0) {
        return {};
    }
    const std::string scheme = ToLowerCopy(std::string_view(normalized).substr(0, sep));
    std::string ws_scheme;
    if (scheme == "https" || scheme == "wss") {
        ws_scheme = "wss";
    } else if (scheme == "http" || scheme == "ws") {
        ws_scheme = "ws";
    } else {
        return {};
    }

    std::string http_equivalent =
        (ws_scheme == "wss" ? "https://" : "http://") + normalized.substr(sep + 3);
    const auto parsed = ParseAndCanonicalizeServiceUrl(http_equivalent);
    if (!parsed.valid) {
        return {};
    }

    std::string url = ws_scheme + "://" + parsed.host;
    if (parsed.explicit_port > 0) {
        url.push_back(':');
        url.append(std::to_string(parsed.explicit_port));
    }
    url.append(parsed.path);
    url.append("/ws/events");
    if (since_seq > 0) {
        url.append("?since_seq=");
        url.append(std::to_string(since_seq));
    }
    return url;
}

} // namespace cohavora::net_protocol
