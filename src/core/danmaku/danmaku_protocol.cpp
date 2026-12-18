// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/danmaku/danmaku_protocol.h"

#include "../wire_compatibility.h"

#include <array>
#include <limits>

namespace cohavora::danmaku {
namespace {

using Json = nlohmann::json;

constexpr std::array<std::string_view, kPaletteSize> kPaletteHex = {
    "#FFFFFF", // 0: Pure White
    "#2DD4BF", // 1: Teal Accent
    "#FBBF24", // 2: Warm Amber
    "#FB7185", // 3: Coral Orange/Rose
    "#38BDF8", // 4: Sky Blue
    "#4ADE80", // 5: Mint Green
    "#C084FC", // 6: Soft Purple
    "#F472B6", // 7: Soft Pink
};

bool DecodeNextUtf8(std::string_view input, std::size_t& pos, std::uint32_t& out_cp) noexcept {
    if (pos >= input.size()) {
        return false;
    }
    const auto b0 = static_cast<std::uint8_t>(input[pos]);
    if (b0 < 0x80u) {
        out_cp = b0;
        pos += 1;
        return true;
    }
    if ((b0 & 0xE0u) == 0xC0u) {
        if (pos + 1 >= input.size()) return false;
        const auto b1 = static_cast<std::uint8_t>(input[pos + 1]);
        if ((b1 & 0xC0u) != 0x80u) return false;
        const std::uint32_t cp = ((b0 & 0x1Fu) << 6) | (b1 & 0x3Fu);
        if (cp < 0x80u) return false; // overlong
        out_cp = cp;
        pos += 2;
        return true;
    }
    if ((b0 & 0xF0u) == 0xE0u) {
        if (pos + 2 >= input.size()) return false;
        const auto b1 = static_cast<std::uint8_t>(input[pos + 1]);
        const auto b2 = static_cast<std::uint8_t>(input[pos + 2]);
        if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u) return false;
        const std::uint32_t cp =
            ((b0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu);
        if (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu)) return false; // overlong or surrogate
        out_cp = cp;
        pos += 3;
        return true;
    }
    if ((b0 & 0xF8u) == 0xF0u) {
        if (pos + 3 >= input.size()) return false;
        const auto b1 = static_cast<std::uint8_t>(input[pos + 1]);
        const auto b2 = static_cast<std::uint8_t>(input[pos + 2]);
        const auto b3 = static_cast<std::uint8_t>(input[pos + 3]);
        if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u || (b3 & 0xC0u) != 0x80u) {
            return false;
        }
        const std::uint32_t cp =
            ((b0 & 0x07u) << 18) | ((b1 & 0x3Fu) << 12) | ((b2 & 0x3Fu) << 6) | (b3 & 0x3Fu);
        if (cp < 0x10000u || cp > 0x10FFFFu) return false;
        out_cp = cp;
        pos += 4;
        return true;
    }
    return false;
}

void AppendUtf8Codepoint(std::string& out, std::uint32_t cp) {
    if (cp < 0x80u) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800u) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp < 0x10000u) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

bool IsStrippedCodepoint(std::uint32_t cp) noexcept {
    // ASCII control characters (except space 0x20; note \r \n \t are stripped)
    if (cp < 0x20u || cp == 0x7Fu) {
        return true;
    }
    // C1 control characters
    if (cp >= 0x80u && cp <= 0x9Fu) {
        return true;
    }
    // Bidi embedding / override / isolate controls (Trojan Source / layout spoofing)
    if ((cp >= 0x202Au && cp <= 0x202Eu) || (cp >= 0x2066u && cp <= 0x2069u)) {
        return true;
    }
    // Explicit directional marks / BOM / zero-width non-printing isolates
    if (cp == 0x061Cu || cp == 0x200Eu || cp == 0x200Fu || cp == 0xFEFFu) {
        return true;
    }
    return false;
}

bool IsWhitespaceCodepoint(std::uint32_t cp) noexcept {
    return cp == 0x20u || cp == 0x00A0u || cp == 0x1680u ||
           (cp >= 0x2000u && cp <= 0x200Au) || cp == 0x2028u || cp == 0x2029u ||
           cp == 0x202Fu || cp == 0x205Fu || cp == 0x3000u;
}

bool ReadInt32Field(const Json& obj, const char* key, std::int32_t& out) noexcept {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_number_integer()) {
        return false;
    }
    const auto v = it->get<std::int64_t>();
    if (v < (std::numeric_limits<std::int32_t>::min)() ||
        v > (std::numeric_limits<std::int32_t>::max)()) {
        return false;
    }
    out = static_cast<std::int32_t>(v);
    return true;
}

bool ReadUInt64Field(const Json& obj, const char* key, std::uint64_t& out) noexcept {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_number_integer()) {
        return false;
    }
    if (it->is_number_unsigned()) {
        out = it->get<std::uint64_t>();
        return true;
    }
    const auto v = it->get<std::int64_t>();
    if (v < 0) {
        return false;
    }
    out = static_cast<std::uint64_t>(v);
    return true;
}

bool ReadInt64Field(const Json& obj, const char* key, std::int64_t& out) noexcept {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_number_integer()) {
        return false;
    }
    if (it->is_number_unsigned()) {
        const auto u = it->get<std::uint64_t>();
        if (u > static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)())) {
            return false;
        }
        out = static_cast<std::int64_t>(u);
        return true;
    }
    out = it->get<std::int64_t>();
    return true;
}

} // namespace

SanitizedTextResult SanitizeDanmakuText(std::string_view raw) {
    SanitizedTextResult result;
    if (raw.empty() || raw.size() > kMaxFirePacketBytes) {
        return result;
    }

    std::string cleaned;
    cleaned.reserve(raw.size());

    std::size_t pos = 0;
    bool pending_space = false;
    bool has_non_space = false;
    std::size_t codepoints = 0;
    std::size_t ascii_count = 0;
    std::size_t wide_count = 0;

    while (pos < raw.size()) {
        std::uint32_t cp = 0;
        if (!DecodeNextUtf8(raw, pos, cp)) {
            return SanitizedTextResult{};
        }
        if (IsStrippedCodepoint(cp)) {
            // Treat \r/\n/\t as word separator if we already saw content so "a\nb" -> "a b"
            if ((cp == '\r' || cp == '\n' || cp == '\t') && has_non_space) {
                pending_space = true;
            }
            continue;
        }
        if (IsWhitespaceCodepoint(cp)) {
            if (has_non_space) {
                pending_space = true;
            }
            continue;
        }
        if (pending_space) {
            cleaned.push_back(' ');
            ++codepoints;
            ++ascii_count;
            pending_space = false;
        }
        AppendUtf8Codepoint(cleaned, cp);
        ++codepoints;
        if (cp < 0x80u) {
            ++ascii_count;
        } else {
            ++wide_count;
        }
        has_non_space = true;

        if (codepoints > kMaxTextCodepoints) {
            return SanitizedTextResult{};
        }
    }

    if (!has_non_space || codepoints < kMinTextCodepoints || codepoints > kMaxTextCodepoints) {
        return SanitizedTextResult{};
    }

    result.ok = true;
    result.text = std::move(cleaned);
    result.codepoints = codepoints;
    result.ascii_count = ascii_count;
    result.wide_count = wide_count;
    return result;
}

bool IsValidDanmakuId(std::string_view id) noexcept {
    if (id.empty() || id.size() > kMaxItemIdBytes) {
        return false;
    }
    for (const char ch : id) {
        const auto uch = static_cast<std::uint8_t>(ch);
        if (uch < 0x21u || uch > 0x7Eu) {
            return false;
        }
    }
    return true;
}

float EstimateTextWidthPx(
    std::string_view clean_utf8,
    DanmakuSizeTier size_tier) noexcept {
    const float font_px = FontPixelSizeForTier(size_tier);
    constexpr float kHorizontalPaddingPx = 16.0f;
    std::size_t pos = 0;
    float width = kHorizontalPaddingPx;
    while (pos < clean_utf8.size()) {
        std::uint32_t cp = 0;
        if (!DecodeNextUtf8(clean_utf8, pos, cp)) {
            // Fallback per-byte if caller passed unvalidated bytes.
            width += 0.58f * font_px;
            ++pos;
            continue;
        }
        if (cp < 0x80u) {
            width += 0.58f * font_px;
        } else {
            width += 1.05f * font_px;
        }
    }
    return width;
}

std::string_view PaletteHexColor(std::int32_t color_index) noexcept {
    if (color_index < kMinColorIndex || color_index > kMaxColorIndex) {
        return kPaletteHex[0];
    }
    return kPaletteHex[static_cast<std::size_t>(color_index)];
}

std::optional<std::string> EncodeDanmakuFire(const DanmakuFirePacket& packet) {
    if (packet.version != kProtocolVersion) {
        return std::nullopt;
    }
    if (!IsValidDanmakuId(packet.id)) {
        return std::nullopt;
    }
    if (packet.color_index < kMinColorIndex || packet.color_index > kMaxColorIndex) {
        return std::nullopt;
    }
    if (packet.style != DanmakuStyle::Scroll && packet.style != DanmakuStyle::TopPinned) {
        return std::nullopt;
    }
    if (packet.size_tier != DanmakuSizeTier::Normal && packet.size_tier != DanmakuSizeTier::Large) {
        return std::nullopt;
    }
    const SanitizedTextResult sanitized = SanitizeDanmakuText(packet.text);
    if (!sanitized.ok) {
        return std::nullopt;
    }

    Json obj = Json::object();
    obj["v"] = kProtocolVersion;
    obj["id"] = packet.id;
    obj["seq"] = packet.seq;
    obj["ts"] = packet.ts_ms;
    obj["text"] = sanitized.text;
    obj["style"] = static_cast<std::int32_t>(packet.style);
    obj["color"] = packet.color_index;
    obj["size"] = static_cast<std::int32_t>(packet.size_tier);

    std::string dumped = obj.dump();
    if (dumped.size() > kMaxFirePacketBytes) {
        return std::nullopt;
    }
    return dumped;
}

std::optional<DanmakuFirePacket> DecodeDanmakuFire(std::string_view raw_json) {
    if (raw_json.empty() || raw_json.size() > kMaxFirePacketBytes) {
        return std::nullopt;
    }
    Json obj = cohavora::wire::ParseEnvelope(raw_json);
    if (obj.is_discarded() || !obj.is_object()) {
        return std::nullopt;
    }

    if (cohavora::wire::Negotiate(obj, kProtocolVersion) == cohavora::wire::Compatibility::Unsupported) {
        return std::nullopt;
    }

    const auto id_it = obj.find("id");
    if (id_it == obj.end() || !id_it->is_string()) {
        return std::nullopt;
    }
    const std::string id = id_it->get<std::string>();
    if (!IsValidDanmakuId(id)) {
        return std::nullopt;
    }

    std::uint64_t seq = 0;
    if (!ReadUInt64Field(obj, "seq", seq)) {
        return std::nullopt;
    }

    std::int64_t ts_ms = 0;
    if (!ReadInt64Field(obj, "ts", ts_ms)) {
        return std::nullopt;
    }

    const auto text_it = obj.find("text");
    if (text_it == obj.end() || !text_it->is_string()) {
        return std::nullopt;
    }
    const SanitizedTextResult sanitized = SanitizeDanmakuText(text_it->get<std::string>());
    if (!sanitized.ok) {
        return std::nullopt;
    }

    std::int32_t style_raw = 0;
    if (!ReadInt32Field(obj, "style", style_raw) ||
        (style_raw != static_cast<std::int32_t>(DanmakuStyle::Scroll) &&
         style_raw != static_cast<std::int32_t>(DanmakuStyle::TopPinned))) {
        return std::nullopt;
    }

    std::int32_t color_index = 0;
    if (!ReadInt32Field(obj, "color", color_index) ||
        color_index < kMinColorIndex || color_index > kMaxColorIndex) {
        return std::nullopt;
    }

    std::int32_t size_raw = 0;
    if (!ReadInt32Field(obj, "size", size_raw) ||
        (size_raw != static_cast<std::int32_t>(DanmakuSizeTier::Normal) &&
         size_raw != static_cast<std::int32_t>(DanmakuSizeTier::Large))) {
        return std::nullopt;
    }

    DanmakuFirePacket out;
    out.version = kProtocolVersion;
    out.id = id;
    out.seq = seq;
    out.ts_ms = ts_ms;
    out.text = sanitized.text;
    out.style = static_cast<DanmakuStyle>(style_raw);
    out.color_index = color_index;
    out.size_tier = static_cast<DanmakuSizeTier>(size_raw);
    return out;
}

std::optional<std::string> EncodeDanmakuPolicy(const DanmakuPolicyPacket& packet) {
    if (packet.version != kProtocolVersion) {
        return std::nullopt;
    }
    Json obj = Json::object();
    obj["v"] = kProtocolVersion;
    if (packet.discover) {
        obj["discover"] = true;
    } else {
        obj["epoch"] = packet.epoch;
        obj["rev"] = packet.rev;
        obj["enabled"] = packet.enabled;
        obj["host_only"] = packet.host_only;
    }
    std::string dumped = obj.dump();
    if (dumped.size() > kMaxPolicyPacketBytes) {
        return std::nullopt;
    }
    return dumped;
}

std::optional<DanmakuPolicyPacket> DecodeDanmakuPolicy(std::string_view raw_json) {
    if (raw_json.empty() || raw_json.size() > kMaxPolicyPacketBytes) {
        return std::nullopt;
    }
    Json obj = cohavora::wire::ParseEnvelope(raw_json);
    if (obj.is_discarded() || !obj.is_object()) {
        return std::nullopt;
    }

    if (cohavora::wire::Negotiate(obj, kProtocolVersion) == cohavora::wire::Compatibility::Unsupported) {
        return std::nullopt;
    }

    DanmakuPolicyPacket out;
    out.version = kProtocolVersion;

    const auto disc_it = obj.find("discover");
    if (disc_it != obj.end()) {
        if (!disc_it->is_boolean()) {
            return std::nullopt;
        }
        out.discover = disc_it->get<bool>();
        if (out.discover) {
            return out;
        }
    }

    if (!ReadUInt64Field(obj, "epoch", out.epoch) ||
        !ReadUInt64Field(obj, "rev", out.rev)) {
        return std::nullopt;
    }

    const auto en_it = obj.find("enabled");
    const auto ho_it = obj.find("host_only");
    if (en_it == obj.end() || !en_it->is_boolean() ||
        ho_it == obj.end() || !ho_it->is_boolean()) {
        return std::nullopt;
    }
    out.enabled = en_it->get<bool>();
    out.host_only = ho_it->get<bool>();
    return out;
}

} // namespace cohavora::danmaku
