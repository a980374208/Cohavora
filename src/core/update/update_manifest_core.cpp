// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/update/update_manifest_core.h"

#include "src/core/net_protocol/service_endpoint_policy.h"
#include "src/update/ed25519_signature.h"

#include <nlohmann/json.hpp>
#include <openssl/evp.h>

#include <algorithm>
#include <cctype>
#include <limits>
#include <set>
#include <string>
#include <vector>

namespace cohavora::update {
namespace {

using Json = nlohmann::json;

void SetError(std::string* out_error, std::string_view msg) {
    if (out_error) {
        out_error->assign(msg.data(), msg.size());
    }
}

bool IsAllZeroKey(std::string_view key) noexcept {
    unsigned char acc = 0;
    for (char ch : key) {
        acc |= static_cast<unsigned char>(ch);
    }
    return acc == 0;
}

bool IsLeapYear(int year) noexcept {
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

int DaysInMonth(int year, int month) noexcept {
    static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 0;
    if (month == 2 && IsLeapYear(year)) return 29;
    return kDays[month - 1];
}

// Howard Hinnant's civil-to-days algorithm (UTC proleptic Gregorian calendar).
std::int64_t DaysFromCivil(int y, unsigned m, unsigned d) noexcept {
    y -= (m <= 2) ? 1 : 0;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153u * (m + (m > 2 ? static_cast<unsigned>(-3) : 9u)) + 2u) / 5u + d - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return static_cast<std::int64_t>(era) * 146097LL + static_cast<std::int64_t>(doe) - 719468LL;
}

bool ParseFixedDigits(std::string_view text, std::size_t pos, std::size_t count, int& out) noexcept {
    if (pos + count > text.size()) return false;
    int value = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const char ch = text[pos + i];
        if (ch < '0' || ch > '9') return false;
        value = value * 10 + (ch - '0');
    }
    out = value;
    return true;
}

std::string DecodeCanonicalBase64(std::string_view text, std::size_t max_decoded_bytes) {
    if (text.empty() || (text.size() % 4u) != 0u ||
        text.size() > 4u * ((max_decoded_bytes + 2u) / 3u)) {
        return {};
    }
    for (char ch : text) {
        const unsigned char u = static_cast<unsigned char>(ch);
        const bool ok = (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') ||
                        (u >= '0' && u <= '9') || u == '+' || u == '/' || u == '=';
        if (!ok) return {};
    }
    std::string decoded((text.size() / 4u) * 3u, '\0');
    int out_len = EVP_DecodeBlock(
        reinterpret_cast<unsigned char*>(decoded.data()),
        reinterpret_cast<const unsigned char*>(text.data()),
        static_cast<int>(text.size()));
    if (out_len < 0) return {};
    if (text.back() == '=') --out_len;
    if (text.size() >= 2u && text[text.size() - 2u] == '=') --out_len;
    if (out_len <= 0 || static_cast<std::size_t>(out_len) > max_decoded_bytes) {
        return {};
    }
    decoded.resize(static_cast<std::size_t>(out_len));

    std::string reencoded(text.size() + 1u, '\0');
    const int enc_len = EVP_EncodeBlock(
        reinterpret_cast<unsigned char*>(reencoded.data()),
        reinterpret_cast<const unsigned char*>(decoded.data()),
        static_cast<int>(decoded.size()));
    if (enc_len != static_cast<int>(text.size()) ||
        std::string_view(reencoded.data(), text.size()) != text) {
        return {};
    }
    return decoded;
}

// Strict JSON scanner rejecting duplicate decoded keys at every object depth,
// unpaired UTF-16 surrogates, excessive nesting, and non-integer tokens for
// designated integer fields ("schema", "size", "version_code").
class StrictJsonStructureChecker final {
public:
    StrictJsonStructureChecker(std::string_view input, bool check_integer_fields)
        : input_(input), check_integer_fields_(check_integer_fields) {}

    bool Check() {
        if (!ReadValue(0, false)) return false;
        SkipSpace();
        return offset_ == input_.size();
    }

private:
    char Current() const noexcept {
        return offset_ < input_.size() ? input_[offset_] : '\0';
    }

    void SkipSpace() noexcept {
        while (offset_ < input_.size()) {
            const char c = input_[offset_];
            if (c == ' ' || c == '\r' || c == '\n' || c == '\t') {
                ++offset_;
            } else {
                break;
            }
        }
    }

    bool Take(char expected) noexcept {
        SkipSpace();
        if (Current() != expected) return false;
        ++offset_;
        return true;
    }

    std::optional<std::uint32_t> ReadHex16(std::size_t at) const noexcept {
        if (at + 4u > input_.size()) return std::nullopt;
        std::uint32_t value = 0;
        for (std::size_t i = 0; i < 4u; ++i) {
            const char c = input_[at + i];
            value <<= 4u;
            if (c >= '0' && c <= '9') value |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') value |= static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') value |= static_cast<std::uint32_t>(c - 'A' + 10);
            else return std::nullopt;
        }
        return value;
    }

    bool ReadString(std::string* decoded_out = nullptr) {
        if (Current() != '"') return false;
        const std::size_t start = offset_++;
        while (offset_ < input_.size()) {
            const unsigned char ch = static_cast<unsigned char>(input_[offset_++]);
            if (ch < 0x20u) return false;
            if (ch == '\\') {
                if (offset_ >= input_.size()) return false;
                const char esc = input_[offset_++];
                if (esc == 'u') {
                    const auto code = ReadHex16(offset_);
                    if (!code) return false;
                    offset_ += 4u;
                    if (*code >= 0xD800u && *code <= 0xDBFFu) {
                        if (offset_ + 6u > input_.size() || input_[offset_] != '\\' || input_[offset_ + 1u] != 'u') {
                            return false;
                        }
                        const auto low = ReadHex16(offset_ + 2u);
                        if (!low || *low < 0xDC00u || *low > 0xDFFFu) return false;
                        offset_ += 6u;
                    } else if (*code >= 0xDC00u && *code <= 0xDFFFu) {
                        return false;
                    }
                } else if (esc != '"' && esc != '\\' && esc != '/' && esc != 'b' &&
                           esc != 'f' && esc != 'n' && esc != 'r' && esc != 't') {
                    return false;
                }
            } else if (ch == '"') {
                if (decoded_out) {
                    const auto parsed = Json::parse(input_.substr(start, offset_ - start), nullptr, false);
                    if (parsed.is_discarded() || !parsed.is_string()) return false;
                    *decoded_out = parsed.get<std::string>();
                }
                return true;
            }
        }
        return false;
    }

    bool ReadValue(int depth, bool require_decimal_integer) {
        if (depth > 32) return false;
        SkipSpace();
        const char ch = Current();
        if (ch == '{') {
            if (require_decimal_integer) return false;
            ++offset_;
            SkipSpace();
            if (Current() == '}') {
                ++offset_;
                return true;
            }
            std::set<std::string> keys;
            while (true) {
                SkipSpace();
                std::string key;
                if (!ReadString(&key) || !keys.insert(key).second) return false;
                const bool child_int = check_integer_fields_ &&
                    (key == "schema" || key == "size" || key == "version_code");
                if (!Take(':') || !ReadValue(depth + 1, child_int)) return false;
                SkipSpace();
                if (Current() == '}') {
                    ++offset_;
                    return true;
                }
                if (!Take(',')) return false;
            }
        }
        if (ch == '[') {
            if (require_decimal_integer) return false;
            ++offset_;
            SkipSpace();
            if (Current() == ']') {
                ++offset_;
                return true;
            }
            while (true) {
                if (!ReadValue(depth + 1, false)) return false;
                SkipSpace();
                if (Current() == ']') {
                    ++offset_;
                    return true;
                }
                if (!Take(',')) return false;
            }
        }
        if (ch == '"') {
            if (require_decimal_integer) return false;
            return ReadString();
        }
        const std::size_t start = offset_;
        while (offset_ < input_.size()) {
            const char next = input_[offset_];
            if (next == ',' || next == ']' || next == '}' ||
                next == ' ' || next == '\r' || next == '\n' || next == '\t') {
                break;
            }
            ++offset_;
        }
        if (offset_ <= start) return false;
        if (require_decimal_integer) {
            for (std::size_t i = start; i < offset_; ++i) {
                if (input_[i] < '0' || input_[i] > '9') return false;
            }
        }
        return true;
    }

    std::string_view input_;
    bool check_integer_fields_ = false;
    std::size_t offset_ = 0;
};

std::optional<Json> ParseStrictJsonObject(
    std::string_view bytes,
    bool check_integer_fields) {
    if (bytes.empty() || !IsValidUtf8(bytes)) return std::nullopt;
    if (!StrictJsonStructureChecker(bytes, check_integer_fields).Check()) {
        return std::nullopt;
    }
    Json parsed = Json::parse(bytes, nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) {
        return std::nullopt;
    }
    return std::optional<Json>(std::in_place, std::move(parsed));
}

bool HasSafeAsciiUrlChars(std::string_view raw) noexcept {
    if (raw.empty() || raw.size() > kMaxUpdateUrlBytes) return false;
    for (char ch : raw) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (u <= 32u || u >= 127u || u == '\\' || u == '#') return false;
    }
    return true;
}

} // namespace

bool IsValidUtf8(std::string_view bytes) noexcept {
    std::size_t i = 0;
    while (i < bytes.size()) {
        const unsigned char c0 = static_cast<unsigned char>(bytes[i]);
        if (c0 <= 0x7Fu) {
            ++i;
        } else if (c0 >= 0xC2u && c0 <= 0xDFu) {
            if (i + 1u >= bytes.size()) return false;
            const unsigned char c1 = static_cast<unsigned char>(bytes[i + 1u]);
            if ((c1 & 0xC0u) != 0x80u) return false;
            i += 2u;
        } else if (c0 >= 0xE0u && c0 <= 0xEFu) {
            if (i + 2u >= bytes.size()) return false;
            const unsigned char c1 = static_cast<unsigned char>(bytes[i + 1u]);
            const unsigned char c2 = static_cast<unsigned char>(bytes[i + 2u]);
            if ((c1 & 0xC0u) != 0x80u || (c2 & 0xC0u) != 0x80u) return false;
            if (c0 == 0xE0u && c1 < 0xA0u) return false; // Overlong
            if (c0 == 0xEDu && c1 >= 0xA0u) return false; // UTF-16 surrogate
            i += 3u;
        } else if (c0 >= 0xF0u && c0 <= 0xF4u) {
            if (i + 3u >= bytes.size()) return false;
            const unsigned char c1 = static_cast<unsigned char>(bytes[i + 1u]);
            const unsigned char c2 = static_cast<unsigned char>(bytes[i + 2u]);
            const unsigned char c3 = static_cast<unsigned char>(bytes[i + 3u]);
            if ((c1 & 0xC0u) != 0x80u || (c2 & 0xC0u) != 0x80u || (c3 & 0xC0u) != 0x80u) {
                return false;
            }
            if (c0 == 0xF0u && c1 < 0x90u) return false; // Overlong
            if (c0 == 0xF4u && c1 > 0x8Fu) return false; // > U+10FFFF
            i += 4u;
        } else {
            return false;
        }
    }
    return true;
}

bool IsValidNotesText(std::string_view text) noexcept {
    if (text.size() > kMaxReleaseNotesBytes || !IsValidUtf8(text)) {
        return false;
    }
    std::size_t i = 0;
    while (i < text.size()) {
        const unsigned char c0 = static_cast<unsigned char>(text[i]);
        if (c0 <= 0x7Fu) {
            if (c0 == 0x7Fu || (c0 < 0x20u && c0 != '\n' && c0 != '\r' && c0 != '\t')) {
                return false;
            }
            ++i;
        } else if (c0 >= 0xC2u && c0 <= 0xDFu) {
            const unsigned char c1 = static_cast<unsigned char>(text[i + 1u]);
            const std::uint32_t cp = ((static_cast<std::uint32_t>(c0 & 0x1Fu)) << 6u) |
                                     static_cast<std::uint32_t>(c1 & 0x3Fu);
            if (cp >= 0x80u && cp <= 0x9Fu) return false; // C1 control characters
            i += 2u;
        } else if (c0 >= 0xE0u && c0 <= 0xEFu) {
            i += 3u;
        } else {
            i += 4u;
        }
    }
    return true;
}

std::optional<std::array<int, 3>> ParseStrictSemver(std::string_view version) noexcept {
    std::array<int, 3> parts{};
    std::size_t offset = 0;
    for (int part = 0; part < 3; ++part) {
        const std::size_t start = offset;
        int value = 0;
        while (offset < version.size() && version[offset] != '.') {
            const char ch = version[offset];
            if (ch < '0' || ch > '9') return std::nullopt;
            const int digit = ch - '0';
            if (value > (std::numeric_limits<int>::max() - digit) / 10) {
                return std::nullopt;
            }
            value = value * 10 + digit;
            ++offset;
        }
        if (offset == start || (offset - start > 1u && version[start] == '0')) {
            return std::nullopt;
        }
        parts[static_cast<std::size_t>(part)] = value;
        if (part < 2) {
            if (offset >= version.size() || version[offset] != '.') return std::nullopt;
            ++offset;
        } else if (offset != version.size()) {
            return std::nullopt;
        }
    }
    return parts;
}

std::optional<std::int64_t> ParseStrictUtcTimestampSec(std::string_view text) noexcept {
    if (text.size() != 20u) return std::nullopt;
    if (text[4] != '-' || text[7] != '-' || text[10] != 'T' ||
        text[13] != ':' || text[16] != ':' || text[19] != 'Z') {
        return std::nullopt;
    }
    int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
    if (!ParseFixedDigits(text, 0, 4, year) ||
        !ParseFixedDigits(text, 5, 2, month) ||
        !ParseFixedDigits(text, 8, 2, day) ||
        !ParseFixedDigits(text, 11, 2, hour) ||
        !ParseFixedDigits(text, 14, 2, minute) ||
        !ParseFixedDigits(text, 17, 2, second)) {
        return std::nullopt;
    }
    if (month < 1 || month > 12) return std::nullopt;
    const int max_day = DaysInMonth(year, month);
    if (day < 1 || day > max_day) return std::nullopt;
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) {
        return std::nullopt;
    }
    const std::int64_t days = DaysFromCivil(year, static_cast<unsigned>(month), static_cast<unsigned>(day));
    return days * 86400LL + static_cast<std::int64_t>(hour) * 3600LL +
           static_cast<std::int64_t>(minute) * 60LL + static_cast<std::int64_t>(second);
}

bool IsStrictHttpsUpdateUrl(std::string_view raw) noexcept {
    if (!HasSafeAsciiUrlChars(raw) || raw.size() <= 8u) return false;
    auto eq_ci = [](char a, char b) noexcept {
        return std::tolower(static_cast<unsigned char>(a)) ==
               std::tolower(static_cast<unsigned char>(b));
    };
    const std::string_view prefix = "https://";
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        if (!eq_ci(raw[i], prefix[i])) return false;
    }
    const std::size_t auth_start = 8u;
    std::size_t auth_end = raw.find_first_of("/?", auth_start);
    if (auth_end == std::string_view::npos) auth_end = raw.size();
    const std::string_view authority = raw.substr(auth_start, auth_end - auth_start);
    if (authority.empty() || authority.find('@') != std::string_view::npos) {
        return false;
    }
    std::string_view host = authority;
    std::string_view port_str;
    if (authority.front() == '[') {
        const std::size_t close = authority.find(']');
        if (close == std::string_view::npos || close <= 1u) return false;
        host = authority.substr(0, close + 1u);
        if (close + 1u < authority.size()) {
            if (authority[close + 1u] != ':') return false;
            port_str = authority.substr(close + 2u);
        }
    } else {
        const std::size_t colon = authority.find(':');
        if (colon != std::string_view::npos) {
            if (authority.find(':', colon + 1u) != std::string_view::npos) return false;
            host = authority.substr(0, colon);
            port_str = authority.substr(colon + 1u);
        }
    }
    if (host.empty()) return false;
    if (!port_str.empty() && port_str != "443") return false;
    return true;
}

bool IsLowercaseHex64(std::string_view text) noexcept {
    if (text.size() != 64u) return false;
    for (char ch : text) {
        const bool ok = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
        if (!ok) return false;
    }
    return true;
}

std::optional<std::string> AuthenticateEnvelopePayload(
    std::string_view envelope_bytes,
    std::string_view public_key_32,
    std::string* out_error) {
    if (envelope_bytes.empty() || envelope_bytes.size() > kMaxManifestEnvelopeBytes) {
        SetError(out_error, "Update manifest envelope size out of bounds");
        return std::nullopt;
    }
    if (public_key_32.size() != 32u || IsAllZeroKey(public_key_32)) {
        SetError(out_error, "Invalid update verification public key");
        return std::nullopt;
    }
    const auto outer = ParseStrictJsonObject(envelope_bytes, false);
    if (!outer || outer->size() != 2u || !outer->contains("payload") || !outer->contains("signature")) {
        SetError(out_error, "Invalid update manifest envelope structure");
        return std::nullopt;
    }
    const auto& payload_val = outer->at("payload");
    const auto& sig_val = outer->at("signature");
    if (!payload_val.is_string() || !sig_val.is_string()) {
        SetError(out_error, "Update manifest envelope fields must be strings");
        return std::nullopt;
    }
    const std::string payload = DecodeCanonicalBase64(payload_val.get<std::string>(), kMaxManifestPayloadBytes);
    const std::string signature = DecodeCanonicalBase64(sig_val.get<std::string>(), 64u);
    if (payload.empty() || signature.size() != 64u) {
        SetError(out_error, "Invalid update manifest envelope base64 encoding");
        return std::nullopt;
    }
    if (!Cohavora::Update::VerifyEd25519(payload, signature, public_key_32)) {
        SetError(out_error, "Update manifest Ed25519 signature verification failed");
        return std::nullopt;
    }
    if (!ParseStrictJsonObject(payload, true).has_value()) {
        SetError(out_error, "Authenticated update manifest payload is not strict JSON");
        return std::nullopt;
    }
    return payload;
}

std::optional<VerifiedOhosManifest> AuthenticateAndParseOhosManifest(
    std::string_view envelope_bytes,
    std::string_view public_key_32,
    std::string_view expected_bundle_name,
    std::string_view preferred_abi,
    std::int64_t current_version_code,
    std::int64_t now_epoch_sec,
    bool allow_debug_http_urls,
    std::string* out_error) {
    const auto payload_text = AuthenticateEnvelopePayload(envelope_bytes, public_key_32, out_error);
    if (!payload_text) {
        return std::nullopt;
    }
    const auto root_opt = ParseStrictJsonObject(*payload_text, true);
    if (!root_opt) {
        SetError(out_error, "Malformed HarmonyOS update manifest payload");
        return std::nullopt;
    }
    const Json& root = *root_opt;

    static const std::set<std::string> kRequiredRootKeys = {
        "schema", "product", "channel", "version", "notes", "force_update", "published_at"
    };
    static const std::set<std::string> kOptionalRootKeys = {
        "expires_at", "ohos-arm64", "ohos-x86_64"
    };
    for (const auto& req : kRequiredRootKeys) {
        if (!root.contains(req)) {
            SetError(out_error, "Missing required HarmonyOS manifest field");
            return std::nullopt;
        }
    }
    for (auto it = root.begin(); it != root.end(); ++it) {
        if (!kRequiredRootKeys.count(it.key()) && !kOptionalRootKeys.count(it.key())) {
            SetError(out_error, "Unexpected root field in HarmonyOS manifest");
            return std::nullopt;
        }
    }
    if (!root.contains("ohos-arm64") && !root.contains("ohos-x86_64")) {
        SetError(out_error, "HarmonyOS manifest is missing target artifact object");
        return std::nullopt;
    }

    if (!root.at("schema").is_number_integer() || root.at("schema").get<std::int64_t>() != 3 ||
        !root.at("product").is_string() || root.at("product").get<std::string>() != "Cohavora" ||
        !root.at("channel").is_string() || root.at("channel").get<std::string>() != "stable" ||
        !root.at("force_update").is_boolean()) {
        SetError(out_error, "Invalid HarmonyOS manifest header metadata");
        return std::nullopt;
    }

    if (!root.at("version").is_string() || !root.at("notes").is_string() ||
        !root.at("published_at").is_string()) {
        SetError(out_error, "Invalid HarmonyOS manifest field types");
        return std::nullopt;
    }
    const std::string version = root.at("version").get<std::string>();
    const std::string notes = root.at("notes").get<std::string>();
    const std::string published_at = root.at("published_at").get<std::string>();
    if (!ParseStrictSemver(version).has_value() || !IsValidNotesText(notes)) {
        SetError(out_error, "Invalid HarmonyOS manifest version or release notes");
        return std::nullopt;
    }
    const auto published_sec = ParseStrictUtcTimestampSec(published_at);
    if (!published_sec) {
        SetError(out_error, "Invalid HarmonyOS manifest published_at timestamp");
        return std::nullopt;
    }

    std::optional<std::int64_t> expires_sec;
    if (root.contains("expires_at")) {
        if (!root.at("expires_at").is_string()) {
            SetError(out_error, "HarmonyOS manifest expires_at must be a UTC timestamp string");
            return std::nullopt;
        }
        expires_sec = ParseStrictUtcTimestampSec(root.at("expires_at").get<std::string>());
        if (!expires_sec || *expires_sec <= *published_sec) {
            SetError(out_error, "Invalid HarmonyOS manifest expires_at value");
            return std::nullopt;
        }
        if (now_epoch_sec > 0 && now_epoch_sec > *expires_sec) {
            SetError(out_error, "HarmonyOS update manifest has expired");
            return std::nullopt;
        }
    }

    const char* target_key = "ohos-arm64";
    if (preferred_abi == "x86_64" && root.contains("ohos-x86_64")) {
        target_key = "ohos-x86_64";
    } else if (!root.contains("ohos-arm64") && root.contains("ohos-x86_64")) {
        target_key = "ohos-x86_64";
    }
    const Json& hap = root.at(target_key);
    static const std::set<std::string> kHapRequiredKeys = {
        "bundle_name", "version_code", "abi", "size", "sha256", "urls"
    };
    if (!hap.is_object()) {
        SetError(out_error, "Invalid HarmonyOS HAP artifact fields");
        return std::nullopt;
    }
    for (const auto& k : kHapRequiredKeys) {
        if (!hap.contains(k)) {
            SetError(out_error, "Missing required HarmonyOS HAP artifact field");
            return std::nullopt;
        }
    }
    for (auto it = hap.begin(); it != hap.end(); ++it) {
        if (!kHapRequiredKeys.count(it.key()) && it.key() != "signer_sha256") {
            SetError(out_error, "Unexpected HarmonyOS HAP artifact field");
            return std::nullopt;
        }
    }
    std::string signer_sha256;
    if (hap.contains("signer_sha256")) {
        if (!hap.at("signer_sha256").is_string()) {
            SetError(out_error, "HarmonyOS manifest signer_sha256 must be a string");
            return std::nullopt;
        }
        signer_sha256 = hap.at("signer_sha256").get<std::string>();
        if (!IsLowercaseHex64(signer_sha256) ||
            signer_sha256 == "0000000000000000000000000000000000000000000000000000000000000000") {
            SetError(out_error, "HarmonyOS manifest signer_sha256 must be 64 non-zero lowercase hex characters");
            return std::nullopt;
        }
    }

    if (!hap.at("bundle_name").is_string() ||
        !hap.at("version_code").is_number_integer() ||
        !hap.at("abi").is_string() ||
        !hap.at("size").is_number_integer() ||
        !hap.at("sha256").is_string() ||
        !hap.at("urls").is_array()) {
        SetError(out_error, "Invalid HarmonyOS HAP artifact field types");
        return std::nullopt;
    }

    const std::string bundle_name = hap.at("bundle_name").get<std::string>();
    const std::int64_t version_code = hap.at("version_code").get<std::int64_t>();
    const std::string abi = hap.at("abi").get<std::string>();
    const std::int64_t size = hap.at("size").get<std::int64_t>();
    const std::string sha256 = hap.at("sha256").get<std::string>();
    const Json& urls_arr = hap.at("urls");

    if (bundle_name.empty() ||
        (!expected_bundle_name.empty() && bundle_name != expected_bundle_name)) {
        SetError(out_error, "HarmonyOS manifest bundle_name mismatch");
        return std::nullopt;
    }
    if (version_code < 1 || version_code > kMaxVersionCode) {
        SetError(out_error, "HarmonyOS manifest version_code out of range");
        return std::nullopt;
    }
    if ((abi != "arm64-v8a" && abi != "x86_64") ||
        (!preferred_abi.empty() && abi != preferred_abi)) {
        SetError(out_error, "HarmonyOS manifest ABI mismatch");
        return std::nullopt;
    }
    if (size < 1 || size > kMaxPackageBytes) {
        SetError(out_error, "HarmonyOS manifest HAP size out of range");
        return std::nullopt;
    }
    if (!IsLowercaseHex64(sha256)) {
        SetError(out_error, "HarmonyOS manifest sha256 must be 64 lowercase hex characters");
        return std::nullopt;
    }
    if (urls_arr.empty() || urls_arr.size() > kMaxMirrorUrls) {
        SetError(out_error, "HarmonyOS manifest urls count out of range");
        return std::nullopt;
    }

    std::vector<std::string> urls;
    std::set<std::string> unique_urls;
    urls.reserve(urls_arr.size());
    for (const auto& entry : urls_arr) {
        if (!entry.is_string()) {
            SetError(out_error, "HarmonyOS manifest URL must be a string");
            return std::nullopt;
        }
        const std::string url = entry.get<std::string>();
        if (!HasSafeAsciiUrlChars(url) || !unique_urls.insert(url).second) {
            SetError(out_error, "HarmonyOS manifest URL is malformed or duplicated");
            return std::nullopt;
        }
        bool allowed = IsStrictHttpsUpdateUrl(url);
        if (!allowed && allow_debug_http_urls) {
            const auto eval = cohavora::net_protocol::EvaluateServiceEndpoint(url, true);
            allowed = eval.RequestAllowed();
        }
        if (!allowed) {
            SetError(out_error, "HarmonyOS manifest URL must use HTTPS");
            return std::nullopt;
        }
        urls.push_back(url);
    }

    VerifiedOhosManifest out;
    out.version = version;
    out.version_code = version_code;
    out.bundle_name = bundle_name;
    out.abi = abi;
    out.size = size;
    out.sha256_hex = sha256;
    out.signer_sha256_hex = std::move(signer_sha256);
    out.notes = notes;
    out.force_update = root.at("force_update").get<bool>();
    out.published_at_epoch_sec = *published_sec;
    out.expires_at_epoch_sec = expires_sec;
    out.update_available = (version_code > current_version_code);
    out.urls = std::move(urls);
    return out;
}

} // namespace cohavora::update
