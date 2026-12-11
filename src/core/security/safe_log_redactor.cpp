// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/security/safe_log_redactor.h"

#include <algorithm>
#include <array>
#include <cctype>

namespace cohavora::security {
namespace {

unsigned char ToLowerAscii(unsigned char ch) noexcept {
    return (ch >= 'A' && ch <= 'Z') ? static_cast<unsigned char>(ch - 'A' + 'a') : ch;
}

bool EqualsIgnoreCase(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (ToLowerAscii(static_cast<unsigned char>(a[i])) !=
            ToLowerAscii(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

bool ContainsIgnoreCase(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty()) return true;
    if (haystack.size() < needle.size()) return false;
    for (size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        if (EqualsIgnoreCase(haystack.substr(i, needle.size()), needle)) {
            return true;
        }
    }
    return false;
}

bool IsWordChar(unsigned char ch) noexcept {
    return std::isalnum(ch) != 0 || ch == '_';
}

bool IsJwtChar(unsigned char ch) noexcept {
    return std::isalnum(ch) != 0 || ch == '_' || ch == '-';
}

bool IsBearerTokenChar(unsigned char ch) noexcept {
    return std::isalnum(ch) != 0 || ch == '.' || ch == '_' || ch == '-' || ch == '+' || ch == '=' || ch == '/';
}

bool IsApiKeyTokenChar(unsigned char ch) noexcept {
    return std::isalnum(ch) != 0 || ch == '_' || ch == '-' || ch == '.';
}

bool IsSensitiveJsonKey(std::string_view key) noexcept {
    static constexpr std::array<std::string_view, 15> kNeedles = {
        "password",
        "passcode",
        "passphrase",
        "token",
        "registration_id",
        "secret",
        "apikey",
        "api_key",
        "sharedkey",
        "meetingkey",
        "e2eekey",
        "roomkey",
        "privatekey",
        "credential",
        "authorization",
    };
    for (const auto needle : kNeedles) {
        if (ContainsIgnoreCase(key, needle)) {
            return true;
        }
    }
    return false;
}

bool IsSensitiveAssignmentKey(std::string_view key) noexcept {
    return IsSensitiveJsonKey(key);
}

bool HasWordBoundaryBefore(std::string_view s, size_t pos) noexcept {
    if (pos == 0) return true;
    return !IsWordChar(static_cast<unsigned char>(s[pos - 1]));
}

bool LooksLikeSignalingPayload(std::string_view text) noexcept {
    static constexpr std::array<std::string_view, 7> kAttrPrefixes = {
        "a=candidate:",
        "a=ice-pwd:",
        "a=ice-ufrag:",
        "a=fingerprint:",
        "a=rtpmap:",
        "a=ssrc:",
        "candidate:",
    };
    for (const auto prefix : kAttrPrefixes) {
        size_t pos = 0;
        while (pos < text.size()) {
            const size_t hit = [&]() -> size_t {
                for (size_t i = pos; i + prefix.size() <= text.size(); ++i) {
                    if (EqualsIgnoreCase(text.substr(i, prefix.size()), prefix)) {
                        return i;
                    }
                }
                return std::string_view::npos;
            }();
            if (hit == std::string_view::npos) break;
            if (HasWordBoundaryBefore(text, hit)) {
                return true;
            }
            pos = hit + 1;
        }
    }

    // Check SDP session/origin/connection/media markers.
    for (size_t i = 0; i < text.size(); ++i) {
        if (!HasWordBoundaryBefore(text, i)) continue;
        const std::string_view tail = text.substr(i);
        if (tail.size() >= 3 && EqualsIgnoreCase(tail.substr(0, 3), "v=0") &&
            (tail.size() == 3 || !IsWordChar(static_cast<unsigned char>(tail[3])))) {
            return true;
        }
        if (tail.size() >= 6 &&
            (EqualsIgnoreCase(tail.substr(0, 5), "c=in ") &&
             (EqualsIgnoreCase(tail.substr(5, 3), "ip4") ||
              EqualsIgnoreCase(tail.substr(5, 3), "ip6")))) {
            return true;
        }
        for (std::string_view media : {"m=audio", "m=video", "m=application"}) {
            if (tail.size() > media.size() && EqualsIgnoreCase(tail.substr(0, media.size()), media) &&
                std::isspace(static_cast<unsigned char>(tail[media.size()])) != 0) {
                return true;
            }
        }
        if (tail.size() >= 2 && (tail[0] == 'o' || tail[0] == 'O') && tail[1] == '=') {
            const size_t line_end = tail.find_first_of("\r\n");
            const std::string_view line = line_end == std::string_view::npos ? tail : tail.substr(0, line_end);
            if (line.find(" IN ") != std::string_view::npos) {
                return true;
            }
        }
        if (tail[0] == '"' &&
            (EqualsIgnoreCase(tail.substr(0, std::min<size_t>(tail.size(), 5)), "\"sdp\"") ||
             EqualsIgnoreCase(tail.substr(0, std::min<size_t>(tail.size(), 11)), "\"candidate\""))) {
            const size_t key_len = (tail[1] == 's' || tail[1] == 'S') ? 5u : 11u;
            size_t j = key_len;
            while (j < tail.size() && (tail[j] == ' ' || tail[j] == '\t')) ++j;
            if (j < tail.size() && tail[j] == ':') return true;
        }
    }
    return false;
}

std::string RedactJsonSecrets(std::string_view in) {
    std::string out;
    out.reserve(in.size());
    size_t i = 0;
    while (i < in.size()) {
        if (in[i] == '"') {
            const size_t key_start = i + 1;
            size_t key_end = key_start;
            while (key_end < in.size() && in[key_end] != '"' && in[key_end] != '\n' && in[key_end] != '\r') {
                if (in[key_end] == '\\' && key_end + 1 < in.size()) {
                    key_end += 2;
                    continue;
                }
                ++key_end;
            }
            if (key_end < in.size() && in[key_end] == '"') {
                const std::string_view key = in.substr(key_start, key_end - key_start);
                size_t cur = key_end + 1;
                while (cur < in.size() && (in[cur] == ' ' || in[cur] == '\t' || in[cur] == '\r' || in[cur] == '\n')) {
                    ++cur;
                }
                if (cur < in.size() && in[cur] == ':') {
                    ++cur;
                    while (cur < in.size() && (in[cur] == ' ' || in[cur] == '\t' || in[cur] == '\r' || in[cur] == '\n')) {
                        ++cur;
                    }
                    if (cur < in.size() && in[cur] == '"' && IsSensitiveJsonKey(key)) {
                        size_t val_end = cur + 1;
                        while (val_end < in.size() && in[val_end] != '"') {
                            if (in[val_end] == '\\' && val_end + 1 < in.size()) {
                                val_end += 2;
                                continue;
                            }
                            ++val_end;
                        }
                        if (val_end < in.size() && in[val_end] == '"') {
                            out.append(in.substr(i, (cur + 1) - i));
                            out.append("***\"");
                            i = val_end + 1;
                            continue;
                        }
                    }
                }
            }
        }
        out.push_back(in[i]);
        ++i;
    }
    return out;
}

std::string RedactBearerAndHeaders(std::string_view in) {
    static constexpr std::array<std::string_view, 7> kSensitiveHeaders = {
        "Proxy-Authorization",
        "Authorization",
        "Set-Cookie",
        "Cookie",
        "X-Auth-Token",
        "X-Automation-Secret",
        "token",
    };

    std::string out;
    out.reserve(in.size());
    size_t i = 0;
    while (i < in.size()) {
        // Bearer <token>
        if (i + 7 <= in.size() && EqualsIgnoreCase(in.substr(i, 6), "Bearer") &&
            HasWordBoundaryBefore(in, i) &&
            (in[i + 6] == ' ' || in[i + 6] == '\t')) {
            size_t tok_start = i + 6;
            while (tok_start < in.size() && (in[tok_start] == ' ' || in[tok_start] == '\t')) {
                ++tok_start;
            }
            size_t tok_end = tok_start;
            while (tok_end < in.size() && IsBearerTokenChar(static_cast<unsigned char>(in[tok_end]))) {
                ++tok_end;
            }
            if (tok_end > tok_start) {
                out.append(in.substr(i, tok_start - i));
                out.append("***");
                i = tok_end;
                continue;
            }
        }

        // HTTP headers: Authorization: ...
        if (HasWordBoundaryBefore(in, i)) {
            bool matched_header = false;
            for (const auto hdr : kSensitiveHeaders) {
                if (i + hdr.size() < in.size() && EqualsIgnoreCase(in.substr(i, hdr.size()), hdr)) {
                    size_t cur = i + hdr.size();
                    while (cur < in.size() && (in[cur] == ' ' || in[cur] == '\t')) {
                        ++cur;
                    }
                    if (cur < in.size() && in[cur] == ':') {
                        // Avoid rewriting JSON object key `"token":` (already handled/preserved by JSON check)
                        const bool is_json_quoted =
                            (i > 0 && in[i - 1] == '"' && i + hdr.size() < in.size() && in[i + hdr.size()] == '"');
                        if (!is_json_quoted) {
                            ++cur;
                            while (cur < in.size() && (in[cur] == ' ' || in[cur] == '\t')) {
                                ++cur;
                            }
                            size_t line_end = cur;
                            while (line_end < in.size() && in[line_end] != '\r' && in[line_end] != '\n') {
                                ++line_end;
                            }
                            out.append(in.substr(i, cur - i));
                            out.append("<redacted>");
                            i = line_end;
                            matched_header = true;
                            break;
                        }
                    }
                }
            }
            if (matched_header) continue;
        }

        out.push_back(in[i]);
        ++i;
    }
    return out;
}

std::string RedactJwtAndUrls(std::string_view in) {
    std::string out;
    out.reserve(in.size());
    size_t i = 0;
    while (i < in.size()) {
        // Inline URL query/fragment
        bool is_url = false;
        for (std::string_view scheme : {"https://", "http://", "wss://", "ws://"}) {
            if (i + scheme.size() < in.size() && EqualsIgnoreCase(in.substr(i, scheme.size()), scheme)) {
                size_t cur = i + scheme.size();
                while (cur < in.size()) {
                    const char ch = in[cur];
                    if (std::isspace(static_cast<unsigned char>(ch)) != 0 ||
                        ch == '"' || ch == '\'' || ch == '<' || ch == '>') {
                        break;
                    }
                    if (ch == '?' || ch == '#') {
                        size_t q_end = cur + 1;
                        while (q_end < in.size()) {
                            const char qch = in[q_end];
                            if (std::isspace(static_cast<unsigned char>(qch)) != 0 ||
                                qch == '"' || qch == '\'' || qch == '<' || qch == '>') {
                                break;
                            }
                            ++q_end;
                        }
                        if (q_end > cur + 1) {
                            out.append(in.substr(i, cur - i));
                            out.append("?<redacted>");
                            i = q_end;
                            is_url = true;
                        }
                        break;
                    }
                    ++cur;
                }
                if (is_url) break;
            }
        }
        if (is_url) continue;

        // JWT eyJxxxx.eyJyyyy.zzzz
        if (HasWordBoundaryBefore(in, i) && i + 16 < in.size() && in.substr(i, 3) == "eyJ") {
            size_t p1 = i + 3;
            while (p1 < in.size() && IsJwtChar(static_cast<unsigned char>(in[p1]))) ++p1;
            if ((p1 - i) >= 7 && p1 + 8 < in.size() && in[p1] == '.' && in.substr(p1 + 1, 3) == "eyJ") {
                size_t p2 = p1 + 4;
                while (p2 < in.size() && IsJwtChar(static_cast<unsigned char>(in[p2]))) ++p2;
                if ((p2 - (p1 + 1)) >= 7 && p2 + 5 <= in.size() && in[p2] == '.') {
                    size_t p3 = p2 + 1;
                    while (p3 < in.size() && IsJwtChar(static_cast<unsigned char>(in[p3]))) ++p3;
                    if ((p3 - (p2 + 1)) >= 4 &&
                        (p3 == in.size() || !IsWordChar(static_cast<unsigned char>(in[p3])))) {
                        out.append("<jwt-redacted>");
                        i = p3;
                        continue;
                    }
                }
            }
        }

        out.push_back(in[i]);
        ++i;
    }
    return out;
}

std::string RedactApiKeysAndAssignments(std::string_view in) {
    static constexpr std::array<std::string_view, 7> kApiPrefixes = {
        "sutkn_",
        "rt_",
        "AIza",
        "gsk_",
        "xai-",
        "sk-",
        "sk_",
    };

    std::string out;
    out.reserve(in.size());
    size_t i = 0;
    while (i < in.size()) {
        // Standalone API keys with well-known provider prefixes
        if (HasWordBoundaryBefore(in, i)) {
            bool matched_api_key = false;
            for (const auto prefix : kApiPrefixes) {
                if (i + prefix.size() + 8 <= in.size() &&
                    in.substr(i, prefix.size()) == prefix) {
                    size_t tok_end = i + prefix.size();
                    while (tok_end < in.size() &&
                           IsApiKeyTokenChar(static_cast<unsigned char>(in[tok_end]))) {
                        ++tok_end;
                    }
                    if (tok_end - (i + prefix.size()) >= 8) {
                        out.append(prefix);
                        out.append("***");
                        i = tok_end;
                        matched_api_key = true;
                        break;
                    }
                }
            }
            if (matched_api_key) continue;
        }

        // key=value assignments
        if (HasWordBoundaryBefore(in, i) && IsWordChar(static_cast<unsigned char>(in[i]))) {
            size_t key_end = i;
            while (key_end < in.size() && IsWordChar(static_cast<unsigned char>(in[key_end]))) {
                ++key_end;
            }
            const std::string_view key = in.substr(i, key_end - i);
            size_t cur = key_end;
            while (cur < in.size() && (in[cur] == ' ' || in[cur] == '\t')) ++cur;
            if (cur < in.size() && in[cur] == '=' && IsSensitiveAssignmentKey(key)) {
                ++cur;
                while (cur < in.size() && (in[cur] == ' ' || in[cur] == '\t')) ++cur;
                if (cur < in.size()) {
                    size_t val_end = cur;
                    if (in[cur] == '"' || in[cur] == '\'') {
                        const char quote = in[cur];
                        ++val_end;
                        while (val_end < in.size() && in[val_end] != quote) {
                            if (in[val_end] == '\\' && val_end + 1 < in.size()) {
                                val_end += 2;
                                continue;
                            }
                            ++val_end;
                        }
                        if (val_end < in.size() && in[val_end] == quote) {
                            ++val_end;
                        }
                    } else {
                        while (val_end < in.size()) {
                            const char ch = in[val_end];
                            if (std::isspace(static_cast<unsigned char>(ch)) != 0 ||
                                ch == ',' || ch == ';' || ch == '&' ||
                                ch == '<' || ch == '>' || ch == '{' || ch == '}') {
                                break;
                            }
                            ++val_end;
                        }
                    }
                    if (val_end > cur) {
                        out.append(in.substr(i, cur - i));
                        out.append("***");
                        i = val_end;
                        continue;
                    }
                }
            }
        }

        out.push_back(in[i]);
        ++i;
    }
    return out;
}

} // namespace

std::string TruncateUtf8Bytes(std::string_view text, size_t max_bytes) {
    if (text.size() <= max_bytes) {
        return std::string(text);
    }
    size_t len = max_bytes;
    while (len > 0 && (static_cast<unsigned char>(text[len]) & 0xC0u) == 0x80u) {
        --len;
    }
    return std::string(text.substr(0, len));
}

std::string RedactUrl(std::string_view raw_url) {
    size_t start = 0;
    size_t end = raw_url.size();
    while (start < end && std::isspace(static_cast<unsigned char>(raw_url[start])) != 0) ++start;
    while (end > start && std::isspace(static_cast<unsigned char>(raw_url[end - 1])) != 0) --end;
    const std::string_view trimmed = raw_url.substr(start, end - start);
    const size_t q = trimmed.find('?');
    const size_t f = trimmed.find('#');
    const size_t cut = (std::min)(q, f);
    const std::string_view base = (cut == std::string_view::npos) ? trimmed : trimmed.substr(0, cut);

    std::string out;
    const size_t scheme_sep = base.find("://");
    if (scheme_sep != std::string_view::npos) {
        const size_t auth_start = scheme_sep + 3;
        const size_t auth_end = base.find('/', auth_start);
        const std::string_view auth = (auth_end == std::string_view::npos)
            ? base.substr(auth_start)
            : base.substr(auth_start, auth_end - auth_start);
        const size_t at_pos = auth.rfind('@');
        if (at_pos != std::string_view::npos) {
            out.append(base.substr(0, auth_start));
            out.append("<redacted>@");
            out.append(auth.substr(at_pos + 1));
            if (auth_end != std::string_view::npos) {
                out.append(base.substr(auth_end));
            }
        } else {
            out.assign(base);
        }
    } else {
        out.assign(base);
    }

    if (cut != std::string_view::npos) {
        out.append("?<redacted>");
    }
    return out;
}

std::string RedactLogText(std::string_view raw_text) {
    if (raw_text.empty()) {
        return {};
    }
    const std::string clamped_in = TruncateUtf8Bytes(raw_text, kMaxRedactorInputBytes);
    if (LooksLikeSignalingPayload(clamped_in)) {
        return "<signaling-redacted>";
    }
    std::string s = RedactJsonSecrets(clamped_in);
    s = RedactBearerAndHeaders(s);
    s = RedactJwtAndUrls(s);
    s = RedactApiKeysAndAssignments(s);
    if (s.size() > kMaxRedactorOutputBytes) {
        return TruncateUtf8Bytes(s, kMaxRedactorOutputBytes);
    }
    return s;
}

} // namespace cohavora::security
