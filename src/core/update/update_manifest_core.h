// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::update {

inline constexpr std::size_t kMaxManifestEnvelopeBytes = 96 * 1024;
inline constexpr std::size_t kMaxManifestPayloadBytes = 48 * 1024;
inline constexpr std::size_t kMaxReleaseNotesBytes = 8 * 1024;
inline constexpr std::size_t kMaxUpdateUrlBytes = 4096;
inline constexpr std::int64_t kMaxPackageBytes = 2LL * 1024 * 1024 * 1024;
inline constexpr std::int64_t kMaxVersionCode = 2100000000LL;
inline constexpr std::size_t kMaxMirrorUrls = 8;

struct VerifiedOhosManifest {
    std::string version;
    std::int64_t version_code = 0;
    std::string bundle_name;
    std::string abi;
    std::int64_t size = 0;
    std::string sha256_hex;
    std::string signer_sha256_hex;
    std::string notes;
    bool force_update = false;
    std::int64_t published_at_epoch_sec = 0;
    std::optional<std::int64_t> expires_at_epoch_sec;
    bool update_available = false;
    std::vector<std::string> urls;
};

[[nodiscard]] bool IsValidUtf8(std::string_view bytes) noexcept;
[[nodiscard]] bool IsValidNotesText(std::string_view text) noexcept;
[[nodiscard]] std::optional<std::array<int, 3>> ParseStrictSemver(std::string_view version) noexcept;
[[nodiscard]] std::optional<std::int64_t> ParseStrictUtcTimestampSec(std::string_view text) noexcept;
[[nodiscard]] bool IsStrictHttpsUpdateUrl(std::string_view raw) noexcept;
[[nodiscard]] bool IsLowercaseHex64(std::string_view text) noexcept;

// Verifies the outer Ed25519 {"payload","signature"} JSON envelope strictly before
// decoding or trusting any payload fields. Returns authenticated UTF-8 payload JSON.
[[nodiscard]] std::optional<std::string> AuthenticateEnvelopePayload(
    std::string_view envelope_bytes,
    std::string_view public_key_32,
    std::string* out_error = nullptr);

// Authenticates and parses a Schema 3 HarmonyOS release manifest envelope.
// Accepts both base 8-key payloads and 9-key payloads with optional "expires_at".
[[nodiscard]] std::optional<VerifiedOhosManifest> AuthenticateAndParseOhosManifest(
    std::string_view envelope_bytes,
    std::string_view public_key_32,
    std::string_view expected_bundle_name,
    std::string_view preferred_abi,
    std::int64_t current_version_code,
    std::int64_t now_epoch_sec,
    bool allow_debug_http_urls = false,
    std::string* out_error = nullptr);

} // namespace cohavora::update
