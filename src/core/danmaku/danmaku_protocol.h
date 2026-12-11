// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace cohavora::danmaku {

inline constexpr std::string_view kTopicFire = "cohavora.danmaku.v1.fire";
inline constexpr std::string_view kTopicPolicy = "cohavora.danmaku.v1.policy";

inline constexpr std::int32_t kProtocolVersion = 1;
inline constexpr std::size_t kMaxFirePacketBytes = 1024;
inline constexpr std::size_t kMaxPolicyPacketBytes = 512;
inline constexpr std::size_t kMaxItemIdBytes = 64;

inline constexpr std::size_t kMinTextCodepoints = 1;
inline constexpr std::size_t kMaxTextCodepoints = 80;

inline constexpr std::int32_t kPaletteSize = 8;
inline constexpr std::int32_t kMinColorIndex = 0;
inline constexpr std::int32_t kMaxColorIndex = 7;

inline constexpr std::uint32_t kDefaultScrollDurationMs = 7500;
inline constexpr std::uint32_t kTopPinnedDurationMs = 4000;
inline constexpr std::uint32_t kDefaultTrackCount = 6;

enum class DanmakuStyle : std::int32_t {
    Scroll = 0,
    TopPinned = 1,
};

enum class DanmakuSizeTier : std::int32_t {
    Normal = 0,
    Large = 1,
};

struct SanitizedTextResult {
    bool ok = false;
    std::string text;
    std::size_t codepoints = 0;
    std::size_t ascii_count = 0;
    std::size_t wide_count = 0;
};

struct DanmakuFirePacket {
    std::int32_t version = kProtocolVersion;
    std::string id;
    std::uint64_t seq = 0;
    std::int64_t ts_ms = 0;
    std::string text;
    DanmakuStyle style = DanmakuStyle::Scroll;
    std::int32_t color_index = 0;
    DanmakuSizeTier size_tier = DanmakuSizeTier::Normal;
};

struct DanmakuPolicyPacket {
    std::int32_t version = kProtocolVersion;
    bool discover = false;
    std::uint64_t epoch = 0;
    std::uint64_t rev = 0;
    bool enabled = true;
    bool host_only = false;
};

// Strict UTF-8 validation, stripping control chars (ASCII/C1), Bidi overrides
// (U+202A..U+202E, U+2066..U+2069), BOM (U+FEFF), collapsing consecutive
// whitespace, trimming ends, and enforcing 1..80 Unicode codepoints.
[[nodiscard]] SanitizedTextResult SanitizeDanmakuText(std::string_view raw);

// Validates a fire item ID (1..64 ASCII printable non-whitespace chars).
[[nodiscard]] bool IsValidDanmakuId(std::string_view id) noexcept;

// Discrete pixel font size (14px Normal, 18px Large) to prevent QFontCache churn.
[[nodiscard]] constexpr float FontPixelSizeForTier(DanmakuSizeTier tier) noexcept {
    return tier == DanmakuSizeTier::Large ? 18.0f : 14.0f;
}

// Estimates pixel width for clean UTF-8 danmaku text:
// ASCII = 0.58 * font_px, non-ASCII (CJK/Emoji) = 1.05 * font_px + 16px horizontal padding.
[[nodiscard]] float EstimateTextWidthPx(
    std::string_view clean_utf8,
    DanmakuSizeTier size_tier) noexcept;

[[nodiscard]] std::string_view PaletteHexColor(std::int32_t color_index) noexcept;

[[nodiscard]] std::optional<std::string> EncodeDanmakuFire(const DanmakuFirePacket& packet);
[[nodiscard]] std::optional<DanmakuFirePacket> DecodeDanmakuFire(std::string_view raw_json);

[[nodiscard]] std::optional<std::string> EncodeDanmakuPolicy(const DanmakuPolicyPacket& packet);
[[nodiscard]] std::optional<DanmakuPolicyPacket> DecodeDanmakuPolicy(std::string_view raw_json);

} // namespace cohavora::danmaku
