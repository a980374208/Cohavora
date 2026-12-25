// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/security/safe_log_redactor.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <optional>

namespace cohavora::security {
namespace {

constexpr std::array<uint8_t, 256> MakeCharClassTable() noexcept {
    // Bit 0: word char [A-Za-z0-9_]
    // Bit 1: jwt char [A-Za-z0-9_-]
    // Bit 2: bearer token char [A-Za-z0-9._-+= /]
    // Bit 3: api key token char [A-Za-z0-9_-.]
    // Bit 4: ascii whitespace
    std::array<uint8_t, 256> t{};
    for (int c = 0; c < 256; ++c) {
        uint8_t m = 0;
        const bool alnum = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        if (alnum || c == '_') m |= 1u;
        if (alnum || c == '_' || c == '-') m |= 2u;
        if (alnum || c == '.' || c == '_' || c == '-' || c == '+' || c == '=' || c == '/') m |= 4u;
        if (alnum || c == '_' || c == '-' || c == '.') m |= 8u;
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f') m |= 16u;
        t[static_cast<size_t>(c)] = m;
    }
    return t;
}

constexpr std::array<unsigned char, 256> MakeLowerTable() noexcept {
    std::array<unsigned char, 256> t{};
    for (int c = 0; c < 256; ++c) {
        t[static_cast<size_t>(c)] =
            (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c - 'A' + 'a') : static_cast<unsigned char>(c);
    }
    return t;
}

inline constexpr auto kCharClass = MakeCharClassTable();
inline constexpr auto kLowerTable = MakeLowerTable();

inline unsigned char ToLowerAscii(unsigned char ch) noexcept {
    return kLowerTable[ch];
}

inline bool IsWordChar(unsigned char ch) noexcept {
    return (kCharClass[ch] & 1u) != 0;
}

inline bool IsJwtChar(unsigned char ch) noexcept {
    return (kCharClass[ch] & 2u) != 0;
}

inline bool IsBearerTokenChar(unsigned char ch) noexcept {
    return (kCharClass[ch] & 4u) != 0;
}

inline bool IsApiKeyTokenChar(unsigned char ch) noexcept {
    return (kCharClass[ch] & 8u) != 0;
}

inline bool IsAsciiSpace(unsigned char ch) noexcept {
    return (kCharClass[ch] & 16u) != 0;
}

inline bool EqualsIgnoreCase(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (kLowerTable[static_cast<unsigned char>(a[i])] !=
            kLowerTable[static_cast<unsigned char>(b[i])]) {
            return false;
        }
    }
    return true;
}

inline bool EqualsLower(const char* lower_a, size_t n, std::string_view lower_b) noexcept {
    return n == lower_b.size() && std::memcmp(lower_a, lower_b.data(), n) == 0;
}

bool ContainsLower(std::string_view lower_haystack, std::string_view lower_needle) noexcept {
    return lower_haystack.find(lower_needle) != std::string_view::npos;
}

bool IsSensitiveJsonKey(std::string_view key) noexcept {
    // Shortest exact sensitive keys are "pwd", "pin", "jwt" (3 chars).
    if (key.size() < 3) return false;
    char stack_buf[96];
    std::string heap_buf;
    char* dst = stack_buf;
    if (key.size() > sizeof(stack_buf)) {
        heap_buf.resize(key.size());
        dst = heap_buf.data();
    }
    bool has_e = false, has_a = false, has_o = false, has_k = false;
    for (size_t i = 0; i < key.size(); ++i) {
        const char lc = static_cast<char>(kLowerTable[static_cast<unsigned char>(key[i])]);
        dst[i] = lc;
        if (lc == 'e') has_e = true;
        else if (lc == 'a') has_a = true;
        else if (lc == 'o') has_o = true;
        else if (lc == 'k') has_k = true;
    }
    const std::string_view lkey(dst, key.size());
    if (key.size() == 3) {
        return EqualsLower(dst, 3, "pwd") || EqualsLower(dst, 3, "pin") || EqualsLower(dst, 3, "jwt");
    }
    if (key.size() == 4) {
        return EqualsLower(dst, 4, "pass");
    }
    if (!has_e && !has_a && !has_o && !has_k) return false;
    if (has_a) {
        if (ContainsLower(lkey, "pass")) {
            if (ContainsLower(lkey, "password") || ContainsLower(lkey, "passwd") ||
                ContainsLower(lkey, "passcode") || ContainsLower(lkey, "passphrase")) return true;
        }
        if (ContainsLower(lkey, "authorization")) return true;
        if (ContainsLower(lkey, "registration_id")) return true;
        if (ContainsLower(lkey, "ufrag")) return true;
    }
    if (has_o && (ContainsLower(lkey, "token") || ContainsLower(lkey, "cookie"))) return true;
    if (has_e) {
        if (ContainsLower(lkey, "secret") || ContainsLower(lkey, "credential") ||
            ContainsLower(lkey, "ice_pwd") || ContainsLower(lkey, "ice-pwd") ||
            ContainsLower(lkey, "session_id") || ContainsLower(lkey, "sessionid") ||
            ContainsLower(lkey, "sec-websocket-protocol")) return true;
    }
    if (has_k && ContainsLower(lkey, "key")) {
        if (ContainsLower(lkey, "apikey") || ContainsLower(lkey, "api_key") ||
            ContainsLower(lkey, "sharedkey") || ContainsLower(lkey, "shared_key") ||
            ContainsLower(lkey, "meetingkey") || ContainsLower(lkey, "meeting_key") ||
            ContainsLower(lkey, "e2eekey") || ContainsLower(lkey, "e2ee_key") ||
            ContainsLower(lkey, "roomkey") || ContainsLower(lkey, "room_key") ||
            ContainsLower(lkey, "privatekey") || ContainsLower(lkey, "private_key")) return true;
    }
    return false;
}

inline bool IsSensitiveAssignmentKey(std::string_view key) noexcept {
    return IsSensitiveJsonKey(key);
}

inline bool HasWordBoundaryBefore(std::string_view s, size_t pos) noexcept {
    return pos == 0 || !IsWordChar(static_cast<unsigned char>(s[pos - 1]));
}

inline std::string_view ClampUtf8View(std::string_view text, size_t max_bytes) noexcept {
    if (text.size() <= max_bytes) return text;
    size_t len = max_bytes;
    while (len > 0 && (static_cast<unsigned char>(text[len]) & 0xC0u) == 0x80u) {
        --len;
    }
    return text.substr(0, len);
}

struct TriggerMask {
    bool has_quote = false;
    bool has_colon = false;
    bool has_equal = false;
    bool has_url_query = false;
    bool has_url_authority = false;
    bool has_eyj = false;
    bool has_bearer = false;
    bool has_api_hint = false;
};

TriggerMask ScanTriggers(std::string_view in) noexcept {
    TriggerMask m{};
    const char* p = in.data();
    const size_t n = in.size();
    bool has_q_or_hash = false;
    bool has_slash_slash = false;
    bool has_at = false;
    for (size_t i = 0; i < n; ++i) {
        const unsigned char ch = static_cast<unsigned char>(p[i]);
        switch (ch) {
        case '"':
            m.has_quote = true;
            break;
        case ':':
            m.has_colon = true;
            if (i + 2 < n && p[i + 1] == '/' && p[i + 2] == '/') {
                has_slash_slash = true;
            }
            break;
        case '=':
            m.has_equal = true;
            break;
        case '%':
            if (i + 2 < n && p[i + 1] == '3' && (p[i + 2] == 'D' || p[i + 2] == 'd')) {
                m.has_equal = true;
            }
            break;
        case '?':
        case '#':
            has_q_or_hash = true;
            break;
        case '@':
            has_at = true;
            break;
        case 'e':
            if (i + 2 < n && p[i + 1] == 'y' && p[i + 2] == 'J') {
                m.has_eyj = true;
            }
            break;
        case 'B':
        case 'b':
            if ((i + 6 < n && (p[i + 1] == 'e' || p[i + 1] == 'E') &&
                 (p[i + 2] == 'a' || p[i + 2] == 'A')) ||
                (i + 5 < n && (p[i + 1] == 'a' || p[i + 1] == 'A') &&
                 (p[i + 2] == 's' || p[i + 2] == 'S'))) {
                m.has_bearer = true;
            }
            break;
        case '_':
            if (i >= 2) {
                const char prev = p[i - 1];
                if (prev == 'n' || prev == 't' || prev == 'k' || prev == 'p') m.has_api_hint = true;
            }
            break;
        case '-':
            if (i >= 2) {
                const char prev = p[i - 1];
                if (prev == 'i' || prev == 'k' || prev == 't') m.has_api_hint = true;
            }
            break;
        case 'A':
            if (i + 3 < n &&
                ((p[i + 1] == 'I' && p[i + 2] == 'z' && p[i + 3] == 'a') ||
                 (p[i + 1] == 'K' && p[i + 2] == 'I' && p[i + 3] == 'A'))) {
                m.has_api_hint = true;
            }
            break;
        default:
            break;
        }
    }
    m.has_url_query = has_slash_slash && has_q_or_hash;
    m.has_url_authority = has_slash_slash && has_at;
    return m;
}

bool LooksLikeSignalingPayload(std::string_view text, const TriggerMask& mask) noexcept {
    if (!mask.has_equal && !mask.has_colon) return false;
    const char* p = text.data();
    const size_t n = text.size();

    if (mask.has_equal) {
        size_t pos = 0;
        while (pos < n) {
            const void* found = std::memchr(p + pos, '=', n - pos);
            if (!found) break;
            const size_t eq = static_cast<const char*>(found) - p;
            if (eq >= 1 && HasWordBoundaryBefore(text, eq - 1)) {
                const unsigned char lead = kLowerTable[static_cast<unsigned char>(p[eq - 1])];
                const std::string_view tail = text.substr(eq - 1);
                if (lead == 'a') {
                    static constexpr std::array<std::string_view, 6> kSdpAttrs = {
                        "a=candidate:", "a=ice-pwd:", "a=ice-ufrag:",
                        "a=fingerprint:", "a=rtpmap:", "a=ssrc:",
                    };
                    for (const auto attr : kSdpAttrs) {
                        if (tail.size() >= attr.size() && EqualsIgnoreCase(tail.substr(0, attr.size()), attr)) {
                            return true;
                        }
                    }
                } else if (lead == 'v') {
                    if (tail.size() >= 3 && tail[2] == '0' &&
                        (tail.size() == 3 || !IsWordChar(static_cast<unsigned char>(tail[3])))) {
                        return true;
                    }
                } else if (lead == 'c') {
                    if (tail.size() >= 8 && EqualsIgnoreCase(tail.substr(0, 5), "c=in ") &&
                        (EqualsIgnoreCase(tail.substr(5, 3), "ip4") ||
                         EqualsIgnoreCase(tail.substr(5, 3), "ip6"))) {
                        return true;
                    }
                } else if (lead == 'm') {
                    for (std::string_view media : {"m=audio", "m=video", "m=application"}) {
                        if (tail.size() > media.size() && EqualsIgnoreCase(tail.substr(0, media.size()), media) &&
                            IsAsciiSpace(static_cast<unsigned char>(tail[media.size()]))) {
                            return true;
                        }
                    }
                } else if (lead == 'o') {
                    const size_t line_end = tail.find_first_of("\r\n");
                    const std::string_view line = line_end == std::string_view::npos ? tail : tail.substr(0, line_end);
                    if (line.find(" IN ") != std::string_view::npos) {
                        return true;
                    }
                }
            }
            pos = eq + 1;
        }
    }

    if (mask.has_colon) {
        size_t pos = 0;
        while (pos < n) {
            const void* found = std::memchr(p + pos, ':', n - pos);
            if (!found) break;
            const size_t col = static_cast<const char*>(found) - p;
            if (col >= 9 && HasWordBoundaryBefore(text, col - 9) &&
                EqualsIgnoreCase(text.substr(col - 9, 10), "candidate:")) {
                return true;
            }
            if (mask.has_quote) {
                size_t back = col;
                while (back > 0 && (p[back - 1] == ' ' || p[back - 1] == '\t')) --back;
                if (back >= 5 && p[back - 1] == '"') {
                    if (back >= 5 && p[back - 5] == '"' && HasWordBoundaryBefore(text, back - 5) &&
                        EqualsIgnoreCase(text.substr(back - 5, 5), "\"sdp\"")) {
                        return true;
                    }
                    if (back >= 11 && p[back - 11] == '"' && HasWordBoundaryBefore(text, back - 11) &&
                        EqualsIgnoreCase(text.substr(back - 11, 11), "\"candidate\"")) {
                        return true;
                    }
                }
            }
            pos = col + 1;
        }
    }
    return false;
}

std::optional<std::string> TryRedactJsonSecrets(std::string_view in) {
    std::string out;
    bool mutated = false;
    size_t copied = 0;
    const char* p = in.data();
    const size_t n = in.size();
    const auto count_backslashes_before = [&](size_t idx, size_t floor_idx) noexcept -> size_t {
        size_t cnt = 0;
        while (idx > floor_idx && p[idx - 1] == '\\') {
            --idx;
            ++cnt;
        }
        return cnt;
    };
    const auto has_n_backslashes_at = [&](size_t idx, size_t cnt) noexcept -> bool {
        if (idx + cnt > n) return false;
        for (size_t k = 0; k < cnt; ++k) {
            if (p[idx + k] != '\\') return false;
        }
        return true;
    };
    const auto ensure_out = [&]() {
        if (!mutated) {
            out.reserve(n);
            mutated = true;
        }
    };

    size_t i = 0;
    while (i < n) {
        const void* found = std::memchr(p + i, '"', n - i);
        if (!found) break;
        const size_t qpos = static_cast<const char*>(found) - p;
        const size_t esc_len = count_backslashes_before(qpos, 0);
        const size_t key_start = qpos + 1;

        size_t key_char_end = key_start;
        size_t close_q = n;
        bool had_inner_backslash = false;
        if (esc_len == 0) {
            while (key_char_end < n && p[key_char_end] != '"' &&
                   p[key_char_end] != '\n' && p[key_char_end] != '\r') {
                if (p[key_char_end] == '\\') {
                    had_inner_backslash = true;
                    break;
                }
                ++key_char_end;
            }
            if (!had_inner_backslash && key_char_end < n && p[key_char_end] == '"') {
                close_q = key_char_end;
            }
        } else {
            size_t scan = key_start;
            while (scan < n && p[scan] != '\n' && p[scan] != '\r') {
                if (p[scan] == '"') {
                    const size_t bs = count_backslashes_before(scan, key_start);
                    if (bs == 0) {
                        break;
                    }
                    if (bs == esc_len) {
                        key_char_end = scan - esc_len;
                        close_q = scan;
                        break;
                    }
                }
                ++scan;
            }
        }

        if (close_q >= n) {
            i = qpos + 1;
            continue;
        }

        const std::string_view key = in.substr(key_start, key_char_end - key_start);
        size_t cur = close_q + 1;
        while (cur < n && (p[cur] == ' ' || p[cur] == '\t' || p[cur] == '\r' || p[cur] == '\n')) ++cur;
        if (cur >= n || p[cur] != ':') {
            i = (esc_len == 0 && !had_inner_backslash) ? (close_q + 1) : (qpos + 1);
            continue;
        }

        ++cur;
        while (cur < n && (p[cur] == ' ' || p[cur] == '\t' || p[cur] == '\r' || p[cur] == '\n')) ++cur;
        if (!IsSensitiveJsonKey(key) || cur >= n) {
            i = close_q + 1;
            continue;
        }

        // 1. String value: normal `"val"` or escaped `\"val\"` matching key escape depth.
        if (esc_len == 0 && p[cur] == '"') {
            size_t val_end = cur + 1;
            while (val_end < n && p[val_end] != '"') {
                if (p[val_end] == '\\' && val_end + 1 < n) {
                    val_end += 2;
                    continue;
                }
                ++val_end;
            }
            ensure_out();
            out.append(in.substr(copied, (cur + 1) - copied));
            if (val_end < n && p[val_end] == '"') {
                out.append("***\"");
                copied = val_end + 1;
            } else {
                out.append("***");
                copied = n;
            }
            i = copied;
            continue;
        }
        if (esc_len > 0 && cur + esc_len < n &&
            has_n_backslashes_at(cur, esc_len) && p[cur + esc_len] == '"') {
            const size_t val_start = cur + esc_len + 1;
            size_t pos = val_start;
            size_t matched_close_q = n;
            size_t outer_unclosed_end = n;
            while (pos < n) {
                if (p[pos] == '"') {
                    const size_t bs = count_backslashes_before(pos, val_start);
                    if (bs == 0) {
                        outer_unclosed_end = pos;
                        break;
                    }
                    if (bs == esc_len) {
                        matched_close_q = pos;
                        break;
                    }
                }
                ++pos;
            }
            ensure_out();
            out.append(in.substr(copied, val_start - copied));
            out.append("***");
            if (matched_close_q < n) {
                out.append(in.substr(matched_close_q - esc_len, esc_len + 1));
                copied = matched_close_q + 1;
            } else {
                copied = outer_unclosed_end;
            }
            i = copied;
            continue;
        }

        // 2. Numeric value: `123456`, `-42`, `3.14e5`
        if (p[cur] == '-' || (p[cur] >= '0' && p[cur] <= '9')) {
            size_t val_end = cur;
            bool has_digit = false;
            while (val_end < n) {
                const char ch = p[val_end];
                if (ch >= '0' && ch <= '9') {
                    has_digit = true;
                    ++val_end;
                } else if (ch == '-' || ch == '+' || ch == '.' || ch == 'e' || ch == 'E') {
                    ++val_end;
                } else {
                    break;
                }
            }
            if (has_digit) {
                ensure_out();
                out.append(in.substr(copied, cur - copied));
                out.append("***");
                copied = val_end;
                i = copied;
                continue;
            }
        }

        // 3. Array value: `[...]` (with string-literal awareness for both normal & escaped JSON)
        if (p[cur] == '[') {
            size_t depth = 1;
            size_t pos = cur + 1;
            while (pos < n && depth > 0) {
                const char ch = p[pos];
                if (ch == '[') {
                    ++depth;
                    ++pos;
                    continue;
                }
                if (ch == ']') {
                    --depth;
                    ++pos;
                    continue;
                }
                if (esc_len == 0 && ch == '"') {
                    ++pos;
                    while (pos < n && p[pos] != '"') {
                        if (p[pos] == '\\' && pos + 1 < n) {
                            pos += 2;
                            continue;
                        }
                        ++pos;
                    }
                    if (pos < n) ++pos;
                    continue;
                }
                if (esc_len > 0 && ch == '"') {
                    const size_t bs = count_backslashes_before(pos, cur + 1);
                    if (bs == 0) {
                        // Outer enclosing JSON string ended before inner array closed.
                        break;
                    }
                    if (bs == esc_len) {
                        const size_t inner_str_start = pos + 1;
                        ++pos;
                        while (pos < n) {
                            if (p[pos] == '"') {
                                const size_t inner_bs = count_backslashes_before(pos, inner_str_start);
                                if (inner_bs == 0 || inner_bs == esc_len) {
                                    break;
                                }
                            }
                            ++pos;
                        }
                        if (pos < n && p[pos] == '"' &&
                            count_backslashes_before(pos, inner_str_start) == esc_len) {
                            ++pos;
                        }
                        continue;
                    }
                }
                ++pos;
            }
            ensure_out();
            out.append(in.substr(copied, (cur + 1) - copied));
            if (depth == 0) {
                out.append("***]");
            } else {
                out.append("***");
            }
            copied = pos;
            i = copied;
            continue;
        }

        i = close_q + 1;
    }
    if (!mutated) return std::nullopt;
    out.append(in.substr(copied));
    return out;
}

std::optional<std::string> TryRedactBearerAndHeaders(std::string_view in, bool has_bearer, bool has_colon) {
    if (!has_bearer && !has_colon) return std::nullopt;
    static constexpr std::array<std::string_view, 9> kSensitiveHeaders = {
        "Proxy-Authorization",
        "Authorization",
        "Set-Cookie",
        "Cookie",
        "Sec-WebSocket-Protocol",
        "X-Cohavora-Push-Secret",
        "X-Auth-Token",
        "X-Automation-Secret",
        "token",
    };

    std::string out;
    bool mutated = false;
    size_t copied = 0;
    const char* p = in.data();
    const size_t n = in.size();
    size_t i = 0;
    while (i < n) {
        if (has_bearer && (p[i] == 'B' || p[i] == 'b') && HasWordBoundaryBefore(in, i)) {
            size_t scheme_len = 0;
            if (i + 7 <= n && EqualsIgnoreCase(in.substr(i, 6), "Bearer") &&
                (p[i + 6] == ' ' || p[i + 6] == '\t')) {
                scheme_len = 6;
            } else if (i + 6 <= n && EqualsIgnoreCase(in.substr(i, 5), "Basic") &&
                (p[i + 5] == ' ' || p[i + 5] == '\t')) {
                scheme_len = 5;
            }
            if (scheme_len > 0) {
                size_t tok_start = i + scheme_len;
                while (tok_start < n && (p[tok_start] == ' ' || p[tok_start] == '\t')) ++tok_start;
                size_t tok_end = tok_start;
                while (tok_end < n && IsBearerTokenChar(static_cast<unsigned char>(p[tok_end]))) ++tok_end;
                if (tok_end > tok_start) {
                    if (!mutated) { out.reserve(n); mutated = true; }
                    out.append(in.substr(copied, tok_start - copied));
                    out.append("***");
                    copied = tok_end;
                    i = tok_end;
                    continue;
                }
            }
        }
        if (has_colon && HasWordBoundaryBefore(in, i)) {
            const unsigned char lc = kLowerTable[static_cast<unsigned char>(p[i])];
            if (lc == 'p' || lc == 'a' || lc == 's' || lc == 'c' || lc == 'x' || lc == 't') {
                bool matched_header = false;
                for (const auto hdr : kSensitiveHeaders) {
                    if (kLowerTable[static_cast<unsigned char>(hdr[0])] != lc) continue;
                    if (i + hdr.size() < n && EqualsIgnoreCase(in.substr(i, hdr.size()), hdr)) {
                        size_t cur = i + hdr.size();
                        while (cur < n && (p[cur] == ' ' || p[cur] == '\t')) ++cur;
                        if (cur < n && p[cur] == ':') {
                            const bool is_json_quoted =
                                (i > 0 && p[i - 1] == '"' && i + hdr.size() < n && p[i + hdr.size()] == '"');
                            if (!is_json_quoted) {
                                ++cur;
                                while (cur < n && (p[cur] == ' ' || p[cur] == '\t')) ++cur;
                                size_t line_end = cur;
                                while (line_end < n && p[line_end] != '\r' && p[line_end] != '\n') ++line_end;
                                if (!mutated) { out.reserve(n); mutated = true; }
                                out.append(in.substr(copied, cur - copied));
                                out.append("<redacted>");
                                copied = line_end;
                                i = line_end;
                                matched_header = true;
                                break;
                            }
                        }
                    }
                }
                if (matched_header) continue;
            }
        }
        ++i;
    }
    if (!mutated) return std::nullopt;
    out.append(in.substr(copied));
    return out;
}

bool IsAsciiAlpha(unsigned char ch) noexcept {
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z');
}

bool IsSchemeChar(unsigned char ch) noexcept {
    return IsAsciiAlpha(ch) || (ch >= '0' && ch <= '9') || ch == '+' || ch == '.' || ch == '-';
}

std::optional<std::string> TryRedactJwtAndUrls(std::string_view in, bool has_url_query, bool has_url_authority, bool has_eyj) {
    if (!has_url_query && !has_url_authority && !has_eyj) return std::nullopt;
    std::string out;
    bool mutated = false;
    size_t copied = 0;
    const char* p = in.data();
    const size_t n = in.size();
    size_t i = 0;
    while (i < n) {
        if ((has_url_query || has_url_authority) &&
            p[i] == ':' && i + 2 < n && p[i + 1] == '/' && p[i + 2] == '/') {
            size_t scheme_start = i;
            while (scheme_start > copied && (i - scheme_start) < 16 &&
                   IsSchemeChar(static_cast<unsigned char>(p[scheme_start - 1]))) {
                --scheme_start;
            }
            if (scheme_start < i && IsAsciiAlpha(static_cast<unsigned char>(p[scheme_start])) &&
                HasWordBoundaryBefore(in, scheme_start)) {
                const std::string_view scheme = in.substr(scheme_start, i - scheme_start);
                if (!EqualsIgnoreCase(scheme, "file")) {
                    const size_t auth_start = i + 3;
                    size_t auth_end = auth_start;
                    size_t auth_at = std::string_view::npos;
                    while (auth_end < n) {
                        const char ch = p[auth_end];
                        if (IsAsciiSpace(static_cast<unsigned char>(ch)) ||
                            ch == '"' || ch == '\'' || ch == '<' || ch == '>' ||
                            ch == '/' || ch == '?' || ch == '#') {
                            break;
                        }
                        if (ch == '@') {
                            auth_at = auth_end;
                        }
                        ++auth_end;
                    }
                    bool url_mutated = false;
                    if (has_url_authority && auth_at != std::string_view::npos && auth_end > auth_start) {
                        if (!mutated) { out.reserve(n); mutated = true; }
                        out.append(in.substr(copied, auth_start - copied));
                        out.append("<redacted>@");
                        copied = auth_at + 1;
                        url_mutated = true;
                    }
                    const bool redact_query_for_scheme =
                        EqualsIgnoreCase(scheme, "https") || EqualsIgnoreCase(scheme, "http") ||
                        EqualsIgnoreCase(scheme, "wss") || EqualsIgnoreCase(scheme, "ws");
                    if (has_url_query && redact_query_for_scheme) {
                        size_t cur = auth_end;
                        while (cur < n) {
                            const char ch = p[cur];
                            if (IsAsciiSpace(static_cast<unsigned char>(ch)) ||
                                ch == '"' || ch == '\'' || ch == '<' || ch == '>') {
                                break;
                            }
                            if (ch == '?' || ch == '#') {
                                size_t q_end = cur + 1;
                                while (q_end < n) {
                                    const char qch = p[q_end];
                                    if (IsAsciiSpace(static_cast<unsigned char>(qch)) ||
                                        qch == '"' || qch == '\'' || qch == '<' || qch == '>') {
                                        break;
                                    }
                                    ++q_end;
                                }
                                if (q_end > cur + 1) {
                                    if (!mutated) { out.reserve(n); mutated = true; }
                                    out.append(in.substr(copied, cur - copied));
                                    out.append("?<redacted>");
                                    copied = q_end;
                                    i = q_end;
                                    url_mutated = true;
                                }
                                break;
                            }
                            ++cur;
                        }
                    }
                    if (url_mutated) {
                        if (i < auth_end) {
                            i = auth_end;
                        }
                        continue;
                    }
                }
            }
        }
        if (has_eyj && p[i] == 'e' && HasWordBoundaryBefore(in, i) && i + 16 < n &&
            p[i + 1] == 'y' && p[i + 2] == 'J') {
            size_t p1 = i + 3;
            while (p1 < n && IsJwtChar(static_cast<unsigned char>(p[p1]))) ++p1;
            if ((p1 - i) >= 7 && p1 + 8 < n && p[p1] == '.' && in.substr(p1 + 1, 3) == "eyJ") {
                size_t p2 = p1 + 4;
                while (p2 < n && IsJwtChar(static_cast<unsigned char>(p[p2]))) ++p2;
                if ((p2 - (p1 + 1)) >= 7 && p2 + 5 <= n && p[p2] == '.') {
                    size_t p3 = p2 + 1;
                    while (p3 < n && IsJwtChar(static_cast<unsigned char>(p[p3]))) ++p3;
                    if ((p3 - (p2 + 1)) >= 4 &&
                        (p3 == n || !IsWordChar(static_cast<unsigned char>(p[p3])))) {
                        if (!mutated) { out.reserve(n); mutated = true; }
                        out.append(in.substr(copied, i - copied));
                        out.append("<jwt-redacted>");
                        copied = p3;
                        i = p3;
                        continue;
                    }
                }
            }
        }
        ++i;
    }
    if (!mutated) return std::nullopt;
    out.append(in.substr(copied));
    return out;
}

std::optional<std::string> TryRedactApiKeysAndAssignments(std::string_view in, bool has_api_hint, bool has_equal) {
    if (!has_api_hint && !has_equal) return std::nullopt;
    static constexpr std::array<std::string_view, 10> kApiPrefixes = {
        "sutkn_",
        "rt_",
        "AIza",
        "AKIA",
        "gsk_",
        "ghp_",
        "glpat-",
        "xai-",
        "sk-",
        "sk_",
    };

    std::string out;
    bool mutated = false;
    size_t copied = 0;
    const char* p = in.data();
    const size_t n = in.size();
    size_t i = 0;
    while (i < n) {
        if (has_api_hint && HasWordBoundaryBefore(in, i)) {
            const char c = p[i];
            if (c == 's' || c == 'r' || c == 'A' || c == 'g' || c == 'x') {
                bool matched_api_key = false;
                for (const auto prefix : kApiPrefixes) {
                    if (prefix[0] != c) continue;
                    if (i + prefix.size() + 8 <= n &&
                        std::memcmp(p + i, prefix.data(), prefix.size()) == 0) {
                        size_t tok_end = i + prefix.size();
                        while (tok_end < n && IsApiKeyTokenChar(static_cast<unsigned char>(p[tok_end]))) ++tok_end;
                        if (tok_end - (i + prefix.size()) >= 8) {
                            if (!mutated) { out.reserve(n); mutated = true; }
                            out.append(in.substr(copied, i - copied));
                            out.append(prefix);
                            out.append("***");
                            copied = tok_end;
                            i = tok_end;
                            matched_api_key = true;
                            break;
                        }
                    }
                }
                if (matched_api_key) continue;
            }
        }
        size_t sep_len = 0;
        if (has_equal && i > copied) {
            if (p[i] == '=') {
                sep_len = 1;
            } else if (p[i] == '%' && i + 2 < n && p[i + 1] == '3' && (p[i + 2] == 'D' || p[i + 2] == 'd')) {
                sep_len = 3;
            }
        }
        if (sep_len > 0) {
            size_t key_end = i;
            while (key_end > copied && (p[key_end - 1] == ' ' || p[key_end - 1] == '\t')) --key_end;
            size_t key_start = key_end;
            while (key_start > copied &&
                   (IsWordChar(static_cast<unsigned char>(p[key_start - 1])) || p[key_start - 1] == '-')) {
                --key_start;
            }
            while (key_start < key_end && p[key_start] == '-') ++key_start;
            if (key_end > key_start && HasWordBoundaryBefore(in, key_start)) {
                const std::string_view key = in.substr(key_start, key_end - key_start);
                if (IsSensitiveAssignmentKey(key)) {
                    size_t cur = i + sep_len;
                    while (cur < n && (p[cur] == ' ' || p[cur] == '\t')) ++cur;
                    if (cur < n) {
                        size_t val_end = cur;
                        if (p[cur] == '"' || p[cur] == '\'') {
                            const char quote = p[cur];
                            ++val_end;
                            while (val_end < n && p[val_end] != quote) {
                                if (p[val_end] == '\\' && val_end + 1 < n) {
                                    val_end += 2;
                                    continue;
                                }
                                ++val_end;
                            }
                            if (val_end < n && p[val_end] == quote) ++val_end;
                        } else {
                            while (val_end < n) {
                                const char ch = p[val_end];
                                if (IsAsciiSpace(static_cast<unsigned char>(ch)) ||
                                    ch == ',' || ch == ';' || ch == '&' ||
                                    ch == '<' || ch == '>' || ch == '{' || ch == '}') {
                                    break;
                                }
                                if (sep_len == 3 && ch == '%' && val_end + 2 < n &&
                                    ((p[val_end + 1] == '2' && (p[val_end + 2] == '6' || p[val_end + 2] == '0')) ||
                                     (p[val_end + 1] == '3' && (p[val_end + 2] == 'B' || p[val_end + 2] == 'b')))) {
                                    break;
                                }
                                ++val_end;
                            }
                        }
                        if (val_end > cur) {
                            if (!mutated) { out.reserve(n); mutated = true; }
                            out.append(in.substr(copied, cur - copied));
                            out.append("***");
                            copied = val_end;
                            i = val_end;
                            continue;
                        }
                    }
                }
            }
        }
        ++i;
    }
    if (!mutated) return std::nullopt;
    out.append(in.substr(copied));
    return out;
}

} // namespace

std::string TruncateUtf8Bytes(std::string_view text, size_t max_bytes) {
    return std::string(ClampUtf8View(text, max_bytes));
}

std::string RedactUrl(std::string_view raw_url) {
    size_t start = 0;
    size_t end = raw_url.size();
    while (start < end && IsAsciiSpace(static_cast<unsigned char>(raw_url[start]))) ++start;
    while (end > start && IsAsciiSpace(static_cast<unsigned char>(raw_url[end - 1]))) --end;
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
    const std::string_view clamped = ClampUtf8View(raw_text, kMaxRedactorInputBytes);
    const TriggerMask mask = ScanTriggers(clamped);
    if (LooksLikeSignalingPayload(clamped, mask)) {
        return "<signaling-redacted>";
    }

    std::string owned;
    std::string_view cur = clamped;
    if (mask.has_quote && mask.has_colon) {
        if (auto next = TryRedactJsonSecrets(cur)) {
            owned = std::move(*next);
            cur = owned;
        }
    }
    if (mask.has_bearer || mask.has_colon) {
        if (auto next = TryRedactBearerAndHeaders(cur, mask.has_bearer, mask.has_colon)) {
            owned = std::move(*next);
            cur = owned;
        }
    }
    if (mask.has_url_query || mask.has_url_authority || mask.has_eyj) {
        if (auto next = TryRedactJwtAndUrls(cur, mask.has_url_query, mask.has_url_authority, mask.has_eyj)) {
            owned = std::move(*next);
            cur = owned;
        }
    }
    if (mask.has_api_hint || mask.has_equal) {
        if (auto next = TryRedactApiKeysAndAssignments(cur, mask.has_api_hint, mask.has_equal)) {
            owned = std::move(*next);
            cur = owned;
        }
    }

    if (cur.size() > kMaxRedactorOutputBytes) {
        return std::string(ClampUtf8View(cur, kMaxRedactorOutputBytes));
    }
    if (owned.empty()) {
        return std::string(cur);
    }
    return owned;
}

} // namespace cohavora::security
