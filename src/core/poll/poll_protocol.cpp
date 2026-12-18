// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/poll/poll_protocol.h"

#include "../wire_compatibility.h"
#include <openssl/evp.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace cohavora::poll {
namespace {

using Json = nlohmann::json;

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
        if (cp < 0x80u) return false;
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
        if (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu)) return false;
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
    if (cp < 0x20u || cp == 0x7Fu) return true;
    if (cp >= 0x80u && cp <= 0x9Fu) return true;
    if ((cp >= 0x202Au && cp <= 0x202Eu) || (cp >= 0x2066u && cp <= 0x2069u)) return true;
    if (cp == 0x061Cu || cp == 0x200Eu || cp == 0x200Fu || cp == 0xFEFFu) return true;
    return false;
}

bool IsWhitespaceCodepoint(std::uint32_t cp) noexcept {
    return cp == 0x20u || cp == 0x00A0u || cp == 0x1680u ||
           (cp >= 0x2000u && cp <= 0x200Au) || cp == 0x2028u || cp == 0x2029u ||
           cp == 0x202Fu || cp == 0x205Fu || cp == 0x3000u;
}

bool ReadInt32(const Json& obj, const char* key, std::int32_t& out) noexcept {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_number_integer()) return false;
    const auto v = it->get<std::int64_t>();
    if (v < (std::numeric_limits<std::int32_t>::min)() ||
        v > (std::numeric_limits<std::int32_t>::max)()) {
        return false;
    }
    out = static_cast<std::int32_t>(v);
    return true;
}

bool ReadInt64(const Json& obj, const char* key, std::int64_t& out) noexcept {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_number_integer()) return false;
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

bool ReadUInt64(const Json& obj, const char* key, std::uint64_t& out) noexcept {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_number_integer()) return false;
    if (it->is_number_unsigned()) {
        out = it->get<std::uint64_t>();
        return true;
    }
    const auto v = it->get<std::int64_t>();
    if (v < 0) return false;
    out = static_cast<std::uint64_t>(v);
    return true;
}

std::string ReadStringOr(const Json& obj, const char* key, std::string fallback = {}) {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_string()) return fallback;
    return it->get<std::string>();
}

bool ReadBoolOr(const Json& obj, const char* key, bool fallback = false) noexcept {
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_boolean()) return fallback;
    return it->get<bool>();
}

double RoundPercent(double value) noexcept {
    return std::round(value * 10.0) / 10.0;
}

Json PollViewToJson(const PollView& view, bool for_wire_broadcast) {
    Json obj = Json::object();
    obj["poll_id"] = view.poll_id;
    obj["rev"] = view.revision;
    obj["title"] = view.title;
    obj["status"] = static_cast<std::int32_t>(view.status);
    obj["choice_mode"] = static_cast<std::int32_t>(view.choice_mode);
    obj["min_choices"] = view.min_choices;
    obj["max_choices"] = view.max_choices;
    obj["anonymous"] = view.anonymous;
    obj["allow_change_vote"] = view.allow_change_vote;
    obj["visibility"] = static_cast<std::int32_t>(view.visibility);
    obj["publish_on_close"] = view.publish_on_close;
    obj["created_at_ms"] = view.created_at_ms;
    obj["deadline_ms"] = view.deadline_ms;
    if (!view.anonymous && !view.creator_identity.empty()) {
        obj["creator_identity"] = view.creator_identity;
    }
    obj["total_voters"] = view.total_voters;
    obj["counts_visible"] = view.counts_visible;

    if (view.counts_visible) {
        obj["total_votes"] = view.total_votes;
    } else {
        obj["total_votes"] = 0;
    }

    if (!for_wire_broadcast && !view.my_options.empty()) {
        obj["my_options"] = view.my_options;
    }

    Json opts = Json::array();
    for (const auto& opt : view.options) {
        Json o = Json::object();
        o["index"] = opt.index;
        o["text"] = opt.text;
        if (view.counts_visible) {
            o["count"] = opt.count;
            o["percentage"] = RoundPercent(opt.percentage);
            if (!view.anonymous && !opt.voters.empty()) {
                o["voters"] = opt.voters;
            }
        }
        opts.push_back(std::move(o));
    }
    obj["options"] = std::move(opts);
    return obj;
}

std::optional<PollView> PollViewFromJson(const Json& obj) {
    if (!obj.is_object()) return std::nullopt;
    PollView view;
    view.poll_id = ReadStringOr(obj, "poll_id");
    if (view.poll_id.empty()) return std::nullopt;
    if (!ReadUInt64(obj, "rev", view.revision)) return std::nullopt;

    const auto title_opt = SanitizePollText(
        ReadStringOr(obj, "title"), kMinTitleCodepoints, kMaxTitleCodepoints);
    if (!title_opt.has_value()) return std::nullopt;
    view.title = *title_opt;

    std::int32_t status_raw = 0;
    std::int32_t mode_raw = 0;
    std::int32_t vis_raw = 0;
    if (!ReadInt32(obj, "status", status_raw) || status_raw < 0 || status_raw > 4) return std::nullopt;
    if (!ReadInt32(obj, "choice_mode", mode_raw) || mode_raw < 0 || mode_raw > 1) return std::nullopt;
    if (!ReadInt32(obj, "visibility", vis_raw) || vis_raw < 0 || vis_raw > 2) return std::nullopt;
    view.status = static_cast<PollStatus>(status_raw);
    view.choice_mode = static_cast<PollChoiceMode>(mode_raw);
    view.visibility = static_cast<PollResultVisibility>(vis_raw);

    if (!ReadInt32(obj, "min_choices", view.min_choices)) view.min_choices = 1;
    if (!ReadInt32(obj, "max_choices", view.max_choices)) view.max_choices = 1;
    view.anonymous = ReadBoolOr(obj, "anonymous", false);
    view.allow_change_vote = ReadBoolOr(obj, "allow_change_vote", false);
    view.publish_on_close = ReadBoolOr(obj, "publish_on_close", false);
    (void)ReadInt64(obj, "created_at_ms", view.created_at_ms);
    (void)ReadInt64(obj, "deadline_ms", view.deadline_ms);
    if (!view.anonymous) {
        view.creator_identity = ReadStringOr(obj, "creator_identity");
    }
    if (!ReadInt32(obj, "total_voters", view.total_voters) || view.total_voters < 0) {
        view.total_voters = 0;
    }
    view.counts_visible = ReadBoolOr(obj, "counts_visible", true);
    if (view.counts_visible) {
        if (!ReadInt32(obj, "total_votes", view.total_votes) || view.total_votes < 0) {
            view.total_votes = 0;
        }
    } else {
        view.total_votes = 0;
    }

    if (const auto my_it = obj.find("my_options"); my_it != obj.end() && my_it->is_array()) {
        for (const auto& idx_val : *my_it) {
            if (idx_val.is_number_integer()) {
                view.my_options.push_back(idx_val.get<std::int32_t>());
            }
        }
    }

    const auto opts_it = obj.find("options");
    if (opts_it == obj.end() || !opts_it->is_array() ||
        opts_it->size() < kMinOptions || opts_it->size() > kMaxOptions) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < opts_it->size(); ++i) {
        const Json& o = (*opts_it)[i];
        if (!o.is_object()) return std::nullopt;
        PollOptionView ov;
        if (!ReadInt32(o, "index", ov.index)) {
            ov.index = static_cast<std::int32_t>(i);
        }
        const auto text_opt = SanitizePollText(
            ReadStringOr(o, "text"), kMinOptionCodepoints, kMaxOptionCodepoints);
        if (!text_opt.has_value()) return std::nullopt;
        ov.text = *text_opt;
        if (view.counts_visible) {
            if (!ReadInt32(o, "count", ov.count) || ov.count < 0) {
                ov.count = 0;
            }
            if (const auto pct_it = o.find("percentage"); pct_it != o.end() && pct_it->is_number()) {
                ov.percentage = pct_it->get<double>();
            }
            if (!view.anonymous) {
                if (const auto v_it = o.find("voters"); v_it != o.end() && v_it->is_array()) {
                    for (const auto& item : *v_it) {
                        if (item.is_string()) {
                            ov.voters.push_back(item.get<std::string>());
                        }
                    }
                }
            }
        }
        view.options.push_back(std::move(ov));
    }
    return view;
}

Json CreateSpecToJson(const PollCreateSpec& spec) {
    Json obj = Json::object();
    obj["title"] = spec.title;
    obj["options"] = spec.options;
    obj["choice_mode"] = static_cast<std::int32_t>(spec.choice_mode);
    obj["min_choices"] = spec.min_choices;
    obj["max_choices"] = spec.max_choices;
    obj["anonymous"] = spec.anonymous;
    obj["allow_change_vote"] = spec.allow_change_vote;
    obj["visibility"] = static_cast<std::int32_t>(spec.visibility);
    obj["duration_sec"] = spec.duration_sec;
    obj["publish_on_close"] = spec.publish_on_close;
    return obj;
}

} // namespace

std::optional<std::string> SanitizePollText(
    std::string_view raw,
    std::size_t min_codepoints,
    std::size_t max_codepoints) {
    if (raw.empty() || raw.size() > max_codepoints * 4 + 64) {
        return std::nullopt;
    }

    std::string cleaned;
    cleaned.reserve(raw.size());
    std::size_t pos = 0;
    bool pending_space = false;
    bool has_non_space = false;
    std::size_t codepoints = 0;

    while (pos < raw.size()) {
        std::uint32_t cp = 0;
        if (!DecodeNextUtf8(raw, pos, cp)) {
            return std::nullopt;
        }
        if (IsStrippedCodepoint(cp)) {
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
            pending_space = false;
        }
        AppendUtf8Codepoint(cleaned, cp);
        ++codepoints;
        has_non_space = true;
        if (codepoints > max_codepoints) {
            return std::nullopt;
        }
    }

    if (!has_non_space || codepoints < min_codepoints || codepoints > max_codepoints) {
        return std::nullopt;
    }
    return cleaned;
}

bool ValidateAndNormalizeCreateSpec(PollCreateSpec& spec, std::string* out_error) {
    const auto fail = [&](const char* code) {
        if (out_error) *out_error = code;
        return false;
    };

    const auto title_opt = SanitizePollText(spec.title, kMinTitleCodepoints, kMaxTitleCodepoints);
    if (!title_opt.has_value()) {
        return fail("invalid_title");
    }
    spec.title = *title_opt;

    if (spec.options.size() < kMinOptions || spec.options.size() > kMaxOptions) {
        return fail("invalid_option_count");
    }
    for (auto& opt : spec.options) {
        const auto opt_clean = SanitizePollText(opt, kMinOptionCodepoints, kMaxOptionCodepoints);
        if (!opt_clean.has_value()) {
            return fail("invalid_option_text");
        }
        opt = *opt_clean;
    }

    const auto opt_count = static_cast<std::int32_t>(spec.options.size());
    if (spec.choice_mode == PollChoiceMode::SingleChoice) {
        spec.min_choices = 1;
        spec.max_choices = 1;
    } else if (spec.choice_mode == PollChoiceMode::MultipleChoice) {
        if (spec.min_choices < 1) {
            spec.min_choices = 1;
        }
        if (spec.max_choices <= 0 || spec.max_choices > opt_count) {
            spec.max_choices = opt_count;
        }
        if (spec.min_choices > spec.max_choices) {
            return fail("invalid_choice_bounds");
        }
    } else {
        return fail("invalid_choice_mode");
    }

    if (spec.visibility != PollResultVisibility::LivePublic &&
        spec.visibility != PollResultVisibility::AfterVote &&
        spec.visibility != PollResultVisibility::HostOnlyUntilPublished) {
        return fail("invalid_visibility");
    }

    if (spec.duration_sec != 0 &&
        (spec.duration_sec < kMinDurationSec || spec.duration_sec > kMaxDurationSec)) {
        return fail("invalid_duration");
    }

    return true;
}

std::array<std::uint8_t, 32> ComputeAnonymousVoterTokenBytes(
    std::string_view room_sid,
    std::string_view voter_identity) noexcept {
    std::array<std::uint8_t, 32> digest{};
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (!ctx) {
        return digest;
    }
    if (EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr) == 1) {
        if (!room_sid.empty()) {
            EVP_DigestUpdate(ctx, room_sid.data(), room_sid.size());
        }
        constexpr char kColon = ':';
        EVP_DigestUpdate(ctx, &kColon, 1);
        if (!voter_identity.empty()) {
            EVP_DigestUpdate(ctx, voter_identity.data(), voter_identity.size());
        }
        unsigned int out_len = 0;
        EVP_DigestFinal_ex(ctx, digest.data(), &out_len);
    }
    EVP_MD_CTX_free(ctx);
    return digest;
}

std::string FormatSha256HexLower(const std::array<std::uint8_t, 32>& digest) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.resize(digest.size() * 2);
    for (std::size_t i = 0; i < digest.size(); ++i) {
        out[i * 2] = kHex[(digest[i] >> 4) & 0x0Fu];
        out[i * 2 + 1] = kHex[digest[i] & 0x0Fu];
    }
    return out;
}

bool ParseSha256HexStrict(std::string_view hex, std::array<std::uint8_t, 32>& out) noexcept {
    if (hex.size() != out.size() * 2) {
        return false;
    }
    auto nibble = [](char ch) noexcept -> int {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
        if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < out.size(); ++i) {
        const int hi = nibble(hex[i * 2]);
        const int lo = nibble(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = static_cast<std::uint8_t>((hi << 4) | lo);
    }
    return true;
}

std::string ComputeAnonymousVoterTokenHex(
    std::string_view room_sid,
    std::string_view voter_identity) {
    return FormatSha256HexLower(ComputeAnonymousVoterTokenBytes(room_sid, voter_identity));
}

std::string NeutralizeCsvFormula(std::string_view cell) {
    std::string out(cell);
    if (!out.empty()) {
        const char ch = out.front();
        if (ch == '=' || ch == '+' || ch == '-' || ch == '@' || ch == '\t' || ch == '\r') {
            out.insert(out.begin(), '\'');
        }
    }
    return out;
}

std::string EscapeCsvCell(std::string_view cell) {
    const std::string neutralized = NeutralizeCsvFormula(cell);
    bool needs_quote = false;
    for (const char ch : neutralized) {
        if (ch == '"' || ch == ',' || ch == '\n' || ch == '\r') {
            needs_quote = true;
            break;
        }
    }
    if (!needs_quote) {
        return neutralized;
    }
    std::string quoted;
    quoted.reserve(neutralized.size() + 4);
    quoted.push_back('"');
    for (const char ch : neutralized) {
        if (ch == '"') {
            quoted.push_back('"');
        }
        quoted.push_back(ch);
    }
    quoted.push_back('"');
    return quoted;
}

std::string_view PollStatusToString(PollStatus status) noexcept {
    switch (status) {
    case PollStatus::Open: return "open";
    case PollStatus::Closed: return "closed";
    case PollStatus::Published: return "published";
    case PollStatus::Cancelled: return "cancelled";
    case PollStatus::Archived: return "archived";
    }
    return "open";
}

std::optional<PollStatus> PollStatusFromString(std::string_view s) noexcept {
    if (s == "open") return PollStatus::Open;
    if (s == "closed") return PollStatus::Closed;
    if (s == "published") return PollStatus::Published;
    if (s == "cancelled") return PollStatus::Cancelled;
    if (s == "archived") return PollStatus::Archived;
    return std::nullopt;
}

std::string_view PollManageActionToWire(PollManageAction action) noexcept {
    switch (action) {
    case PollManageAction::Close: return "close";
    case PollManageAction::Publish: return "publish";
    case PollManageAction::Unpublish: return "unpublish";
    case PollManageAction::Cancel: return "cancel";
    case PollManageAction::Archive: return "archive";
    }
    return "close";
}

std::optional<PollManageAction> PollManageActionFromWire(std::string_view s) noexcept {
    if (s == "close") return PollManageAction::Close;
    if (s == "publish") return PollManageAction::Publish;
    if (s == "unpublish") return PollManageAction::Unpublish;
    if (s == "cancel") return PollManageAction::Cancel;
    if (s == "archive") return PollManageAction::Archive;
    return std::nullopt;
}

std::string ExportPollSnapshot(const PollView& view, PollExportFormat format) {
    if (format == PollExportFormat::Json) {
        Json obj = Json::object();
        obj["v"] = kProtocolVersion;
        obj["poll_id"] = view.poll_id;
        obj["revision"] = view.revision;
        obj["title"] = view.title;
        obj["status"] = PollStatusToString(view.status);
        obj["choice_mode"] =
            view.choice_mode == PollChoiceMode::SingleChoice ? "single" : "multiple";
        switch (view.visibility) {
        case PollResultVisibility::LivePublic: obj["visibility"] = "live_public"; break;
        case PollResultVisibility::AfterVote: obj["visibility"] = "after_vote"; break;
        case PollResultVisibility::HostOnlyUntilPublished:
            obj["visibility"] = "host_only_until_published";
            break;
        }
        obj["anonymous"] = view.anonymous;
        obj["created_at_ms"] = view.created_at_ms;
        obj["deadline_ms"] = view.deadline_ms;
        obj["counts_visible"] = view.counts_visible;
        obj["total_voters"] = view.total_voters;
        obj["total_votes"] = view.counts_visible ? view.total_votes : 0;

        // Physical privacy isolation: zero identity fields emitted when anonymous == true.
        if (!view.anonymous && !view.creator_identity.empty()) {
            obj["creator_identity"] = view.creator_identity;
        }

        Json opts = Json::array();
        for (const auto& opt : view.options) {
            Json o = Json::object();
            o["index"] = opt.index;
            o["text"] = opt.text;
            o["count"] = view.counts_visible ? opt.count : 0;
            o["percentage"] = view.counts_visible ? RoundPercent(opt.percentage) : 0.0;
            if (!view.anonymous && view.counts_visible) {
                o["voters"] = opt.voters;
            }
            opts.push_back(std::move(o));
        }
        obj["options"] = std::move(opts);
        return obj.dump(2);
    }

    // RFC 4180 CSV with CRLF line endings and formula-injection neutralization.
    std::string csv;
    if (view.anonymous) {
        csv += "poll_id,title,status,anonymous,total_voters,counts_visible,option_index,option_text,count,percentage\r\n";
    } else {
        csv += "poll_id,title,status,anonymous,total_voters,counts_visible,option_index,option_text,count,percentage,voters\r\n";
    }

    const std::string status_str(PollStatusToString(view.status));
    const std::string anon_str = view.anonymous ? "true" : "false";
    const std::string total_voters_str = std::to_string(view.total_voters);
    const std::string counts_vis_str = view.counts_visible ? "true" : "false";

    for (const auto& opt : view.options) {
        csv += EscapeCsvCell(view.poll_id);
        csv.push_back(',');
        csv += EscapeCsvCell(view.title);
        csv.push_back(',');
        csv += EscapeCsvCell(status_str);
        csv.push_back(',');
        csv += anon_str;
        csv.push_back(',');
        csv += total_voters_str;
        csv.push_back(',');
        csv += counts_vis_str;
        csv.push_back(',');
        csv += std::to_string(opt.index);
        csv.push_back(',');
        csv += EscapeCsvCell(opt.text);
        csv.push_back(',');
        csv += std::to_string(view.counts_visible ? opt.count : 0);
        csv.push_back(',');
        char pct_buf[32];
        const double pct = view.counts_visible ? RoundPercent(opt.percentage) : 0.0;
        const int n = std::snprintf(pct_buf, sizeof(pct_buf), "%.1f", pct);
        if (n > 0) {
            csv.append(pct_buf, static_cast<std::size_t>(n));
        } else {
            csv += "0.0";
        }
        if (!view.anonymous) {
            csv.push_back(',');
            std::string joined;
            if (view.counts_visible) {
                for (std::size_t i = 0; i < opt.voters.size(); ++i) {
                    if (i > 0) {
                        joined += "; ";
                    }
                    joined += opt.voters[i];
                }
            }
            csv += EscapeCsvCell(joined);
        }
        csv += "\r\n";
    }
    return csv;
}

std::optional<PollCreateSpec> ParsePollCreateSpecJson(
    std::string_view raw_json,
    std::string* out_error) {
    if (raw_json.empty() || raw_json.size() > kMaxManageRpcBytes) {
        if (out_error) *out_error = "invalid_json_size";
        return std::nullopt;
    }
    Json obj = cohavora::wire::ParseEnvelope(raw_json);
    if (obj.is_discarded() || !obj.is_object()) {
        if (out_error) *out_error = "invalid_json";
        return std::nullopt;
    }

    PollCreateSpec spec;
    spec.title = ReadStringOr(obj, "title");
    const auto opts_it = obj.find("options");
    if (opts_it == obj.end() || !opts_it->is_array()) {
        if (out_error) *out_error = "missing_options";
        return std::nullopt;
    }
    for (const auto& item : *opts_it) {
        if (!item.is_string()) {
            if (out_error) *out_error = "invalid_option_type";
            return std::nullopt;
        }
        spec.options.push_back(item.get<std::string>());
    }

    std::int32_t mode_raw = 0;
    if (ReadInt32(obj, "choice_mode", mode_raw)) {
        spec.choice_mode = static_cast<PollChoiceMode>(mode_raw);
    } else if (const auto it = obj.find("multiple"); it != obj.end() && it->is_boolean() && it->get<bool>()) {
        spec.choice_mode = PollChoiceMode::MultipleChoice;
    }

    (void)ReadInt32(obj, "min_choices", spec.min_choices);
    (void)ReadInt32(obj, "max_choices", spec.max_choices);
    spec.anonymous = ReadBoolOr(obj, "anonymous", false);
    spec.allow_change_vote = ReadBoolOr(obj, "allow_change_vote", false);

    std::int32_t vis_raw = 0;
    if (ReadInt32(obj, "visibility", vis_raw)) {
        spec.visibility = static_cast<PollResultVisibility>(vis_raw);
    }
    (void)ReadInt32(obj, "duration_sec", spec.duration_sec);
    spec.publish_on_close = ReadBoolOr(obj, "publish_on_close", false);

    if (!ValidateAndNormalizeCreateSpec(spec, out_error)) {
        return std::nullopt;
    }
    return spec;
}

std::string EncodePollCreateSpecJson(const PollCreateSpec& spec) {
    return CreateSpecToJson(spec).dump();
}

std::optional<std::string> EncodeCastRpcRequest(const PollCastRpcRequest& req) {
    if (req.version != kProtocolVersion || req.poll_id.empty() || req.option_indices.empty()) {
        return std::nullopt;
    }
    Json obj = Json::object();
    obj["v"] = kProtocolVersion;
    obj["poll_id"] = req.poll_id;
    obj["option_ids"] = req.option_indices;
    if (!req.req_id.empty()) {
        obj["req_id"] = req.req_id;
    }
    std::string dumped = obj.dump();
    if (dumped.size() > kMaxCastRpcBytes) {
        return std::nullopt;
    }
    return dumped;
}

std::optional<PollCastRpcRequest> DecodeCastRpcRequest(std::string_view raw_json) {
    bool unsupported = false;
    return DecodeCastRpcRequest(raw_json, unsupported);
}

std::optional<PollCastRpcRequest> DecodeCastRpcRequest(std::string_view raw_json, bool& unsupported) {
    unsupported = false;
    if (raw_json.empty() || raw_json.size() > kMaxCastRpcBytes) {
        return std::nullopt;
    }
    Json obj = cohavora::wire::ParseEnvelope(raw_json);
    if (obj.is_discarded() || !obj.is_object()) {
        return std::nullopt;
    }
    if (cohavora::wire::Negotiate(obj, kProtocolVersion) == cohavora::wire::Compatibility::Unsupported) {
        unsupported = true;
        return std::nullopt;
    }
    PollCastRpcRequest req;
    req.version = kProtocolVersion;
    req.poll_id = ReadStringOr(obj, "poll_id");
    req.req_id = ReadStringOr(obj, "req_id");
    if (req.poll_id.empty() || req.poll_id.size() > 64 || req.req_id.size() > 64) {
        return std::nullopt;
    }
    const auto ids_it = obj.find("option_ids");
    if (ids_it == obj.end() || !ids_it->is_array() ||
        ids_it->empty() || ids_it->size() > kMaxOptions) {
        return std::nullopt;
    }
    for (const auto& val : *ids_it) {
        if (!val.is_number_integer()) return std::nullopt;
        const auto idx = val.get<std::int64_t>();
        if (idx < 0 || idx >= static_cast<std::int64_t>(kMaxOptions)) return std::nullopt;
        req.option_indices.push_back(static_cast<std::int32_t>(idx));
    }
    return req;
}

std::string EncodeCastRpcResponse(const PollCastRpcResponse& resp) {
    Json obj = Json::object();
    obj["ok"] = resp.ok;
    if (!resp.error_code.empty()) {
        obj["error"] = resp.error_code;
    }
    if (!resp.poll_id.empty()) {
        obj["poll_id"] = resp.poll_id;
    }
    obj["rev"] = resp.revision;
    if (!resp.my_options.empty()) {
        obj["my_options"] = resp.my_options;
    }
    return obj.dump();
}

std::optional<PollCastRpcResponse> DecodeCastRpcResponse(std::string_view raw_json) {
    if (raw_json.empty() || raw_json.size() > kMaxCastRpcBytes) {
        return std::nullopt;
    }
    Json obj = cohavora::wire::ParseEnvelope(raw_json);
    if (cohavora::wire::Negotiate(obj, kProtocolVersion, "v", true) ==
        cohavora::wire::Compatibility::Unsupported) {
        return std::nullopt;
    }
    PollCastRpcResponse resp;
    resp.ok = ReadBoolOr(obj, "ok", false);
    resp.error_code = ReadStringOr(obj, "error");
    resp.poll_id = ReadStringOr(obj, "poll_id");
    (void)ReadUInt64(obj, "rev", resp.revision);
    if (const auto my_it = obj.find("my_options"); my_it != obj.end() && my_it->is_array()) {
        for (const auto& idx : *my_it) {
            if (idx.is_number_integer()) {
                resp.my_options.push_back(idx.get<std::int32_t>());
            }
        }
    }
    return resp;
}

std::optional<std::string> EncodeManageRpcRequest(const PollManageRpcRequest& req) {
    if (req.version != kProtocolVersion || req.action.empty()) {
        return std::nullopt;
    }
    Json obj = Json::object();
    obj["v"] = kProtocolVersion;
    obj["action"] = req.action;
    if (!req.poll_id.empty()) {
        obj["poll_id"] = req.poll_id;
    }
    if (req.create_spec.has_value()) {
        obj["spec"] = CreateSpecToJson(*req.create_spec);
    }
    if (!req.handover_json.empty()) {
        Json parsed = Json::parse(req.handover_json, nullptr, false);
        if (parsed.is_discarded()) {
            return std::nullopt;
        }
        obj["handover"] = std::move(parsed);
    }
    std::string dumped = obj.dump();
    const std::size_t limit =
        (req.action == "handover_snapshot") ? kMaxHandoverSnapshotBytes : kMaxManageRpcBytes;
    if (dumped.size() > limit) {
        return std::nullopt;
    }
    return dumped;
}

std::optional<PollManageRpcRequest> DecodeManageRpcRequest(std::string_view raw_json) {
    bool unsupported = false;
    return DecodeManageRpcRequest(raw_json, unsupported);
}

std::optional<PollManageRpcRequest> DecodeManageRpcRequest(std::string_view raw_json, bool& unsupported) {
    unsupported = false;
    if (raw_json.empty() || raw_json.size() > kMaxHandoverSnapshotBytes) {
        return std::nullopt;
    }
    Json obj = cohavora::wire::ParseEnvelope(raw_json);
    if (obj.is_discarded() || !obj.is_object()) {
        return std::nullopt;
    }
    if (cohavora::wire::Negotiate(obj, kProtocolVersion) == cohavora::wire::Compatibility::Unsupported) {
        unsupported = true;
        return std::nullopt;
    }
    PollManageRpcRequest req;
    req.version = kProtocolVersion;
    req.action = ReadStringOr(obj, "action");
    req.poll_id = ReadStringOr(obj, "poll_id");
    if (req.action.empty()) {
        return std::nullopt;
    }
    if (req.action != "handover_snapshot" && raw_json.size() > kMaxManageRpcBytes) {
        return std::nullopt;
    }
    if (const auto spec_it = obj.find("spec"); spec_it != obj.end() && spec_it->is_object()) {
        auto parsed = ParsePollCreateSpecJson(spec_it->dump());
        if (!parsed.has_value()) {
            return std::nullopt;
        }
        req.create_spec = std::move(*parsed);
    }
    if (const auto ho_it = obj.find("handover"); ho_it != obj.end() && ho_it->is_object()) {
        req.handover_json = ho_it->dump();
    }
    return req;
}

std::string EncodeManageRpcResponse(const PollManageRpcResponse& resp) {
    Json obj = Json::object();
    obj["ok"] = resp.ok;
    if (!resp.error_code.empty()) {
        obj["error"] = resp.error_code;
    }
    if (!resp.poll_id.empty()) {
        obj["poll_id"] = resp.poll_id;
    }
    obj["rev"] = resp.revision;
    return obj.dump();
}

std::optional<PollManageRpcResponse> DecodeManageRpcResponse(std::string_view raw_json) {
    if (raw_json.empty() || raw_json.size() > kMaxManageRpcBytes) {
        return std::nullopt;
    }
    Json obj = cohavora::wire::ParseEnvelope(raw_json);
    if (cohavora::wire::Negotiate(obj, kProtocolVersion, "v", true) ==
        cohavora::wire::Compatibility::Unsupported) {
        return std::nullopt;
    }
    PollManageRpcResponse resp;
    resp.ok = ReadBoolOr(obj, "ok", false);
    resp.error_code = ReadStringOr(obj, "error");
    resp.poll_id = ReadStringOr(obj, "poll_id");
    (void)ReadUInt64(obj, "rev", resp.revision);
    return resp;
}

std::optional<std::string> EncodeSyncRpcRequest(const PollSyncRpcRequest& req) {
    if (req.version != kProtocolVersion) {
        return std::nullopt;
    }
    Json obj = Json::object();
    obj["v"] = kProtocolVersion;
    obj["known_rev"] = req.known_rev;
    if (!req.detail_poll_id.empty()) {
        obj["detail_poll_id"] = req.detail_poll_id;
        obj["detail_offset"] = req.detail_offset;
    }
    std::string dumped = obj.dump();
    if (dumped.size() > kMaxSyncRpcBytes) {
        return std::nullopt;
    }
    return dumped;
}

std::optional<PollSyncRpcRequest> DecodeSyncRpcRequest(std::string_view raw_json) {
    bool unsupported = false;
    return DecodeSyncRpcRequest(raw_json, unsupported);
}

std::optional<PollSyncRpcRequest> DecodeSyncRpcRequest(std::string_view raw_json, bool& unsupported) {
    unsupported = false;
    if (raw_json.empty() || raw_json.size() > kMaxSyncRpcBytes) {
        return std::nullopt;
    }
    Json obj = cohavora::wire::ParseEnvelope(raw_json);
    if (obj.is_discarded() || !obj.is_object()) {
        return std::nullopt;
    }
    if (cohavora::wire::Negotiate(obj, kProtocolVersion) == cohavora::wire::Compatibility::Unsupported) {
        unsupported = true;
        return std::nullopt;
    }
    PollSyncRpcRequest req;
    req.version = kProtocolVersion;
    (void)ReadUInt64(obj, "known_rev", req.known_rev);
    req.detail_poll_id = ReadStringOr(obj, "detail_poll_id");
    if (!req.detail_poll_id.empty()) {
        std::uint64_t offset = 0;
        if (!ReadUInt64(obj, "detail_offset", offset) || offset > UINT32_MAX) return std::nullopt;
        req.detail_offset = static_cast<std::uint32_t>(offset);
    }
    return req;
}

std::optional<std::string> EncodeSyncRpcResponse(const PollSyncRpcResponse& resp) {
    Json obj = Json::object();
    obj["ok"] = resp.ok;
    if (!resp.error_code.empty()) {
        obj["error"] = resp.error_code;
    }
    obj["epoch"] = resp.authority_epoch;
    obj["room_rev"] = resp.room_rev;

    Json polls_arr = Json::array();
    for (const auto& p : resp.polls) {
        polls_arr.push_back(PollViewToJson(p, true));
    }
    obj["polls"] = std::move(polls_arr);

    Json my_votes = Json::object();
    for (const auto& [pid, opts] : resp.my_votes) {
        my_votes[pid] = opts;
    }
    obj["my_votes"] = std::move(my_votes);

    if (!resp.detail_poll_id.empty()) {
        obj["detail_poll_id"] = resp.detail_poll_id;
        obj["detail_total_voters"] = resp.detail_total_voters;
        obj["detail_has_more"] = resp.detail_has_more;
        obj["detail_next_offset"] = resp.detail_next_offset;
        obj["detail_option_voters"] = resp.detail_option_voters;
    }

    std::string dumped = obj.dump();
    if (dumped.size() > kMaxSyncRpcBytes) {
        return std::nullopt;
    }
    return dumped;
}

std::optional<PollSyncRpcResponse> DecodeSyncRpcResponse(std::string_view raw_json) {
    if (raw_json.empty() || raw_json.size() > kMaxSyncRpcBytes) {
        return std::nullopt;
    }
    Json obj = cohavora::wire::ParseEnvelope(raw_json);
    if (cohavora::wire::Negotiate(obj, kProtocolVersion, "v", true) ==
        cohavora::wire::Compatibility::Unsupported) {
        return std::nullopt;
    }
    PollSyncRpcResponse resp;
    resp.ok = ReadBoolOr(obj, "ok", false);
    resp.error_code = ReadStringOr(obj, "error");
    (void)ReadUInt64(obj, "epoch", resp.authority_epoch);
    (void)ReadUInt64(obj, "room_rev", resp.room_rev);

    if (const auto polls_it = obj.find("polls"); polls_it != obj.end() && polls_it->is_array()) {
        for (const auto& p : *polls_it) {
            if (auto view = PollViewFromJson(p); view.has_value()) {
                resp.polls.push_back(std::move(*view));
            }
        }
    }

    if (const auto mv_it = obj.find("my_votes"); mv_it != obj.end() && mv_it->is_object()) {
        for (auto it = mv_it->begin(); it != mv_it->end(); ++it) {
            if (!it.value().is_array()) continue;
            std::vector<std::int32_t> opts;
            for (const auto& v : it.value()) {
                if (v.is_number_integer()) {
                    opts.push_back(v.get<std::int32_t>());
                }
            }
            resp.my_votes.emplace_back(it.key(), std::move(opts));
        }
    }

    resp.detail_poll_id = ReadStringOr(obj, "detail_poll_id");
    if (!resp.detail_poll_id.empty()) {
        std::uint64_t total = 0;
        std::uint64_t offset = 0;
        if (!ReadUInt64(obj, "detail_total_voters", total) || total > UINT32_MAX ||
            !ReadUInt64(obj, "detail_next_offset", offset) || offset > total) {
            return std::nullopt;
        }
        resp.detail_total_voters = static_cast<std::uint32_t>(total);
        resp.detail_next_offset = static_cast<std::uint32_t>(offset);
        resp.detail_has_more = ReadBoolOr(obj, "detail_has_more", false);
        if (resp.detail_has_more != (offset < total)) return std::nullopt;
        if (const auto dv_it = obj.find("detail_option_voters");
            dv_it != obj.end() && dv_it->is_array()) {
            for (const auto& arr : *dv_it) {
                std::vector<std::string> names;
                if (arr.is_array()) {
                    for (const auto& s : arr) {
                        if (s.is_string()) {
                            names.push_back(s.get<std::string>());
                        }
                    }
                }
                resp.detail_option_voters.push_back(std::move(names));
            }
        }
    }
    return resp;
}

std::optional<std::string> EncodeStateTopicPacket(const PollStatePacket& pkt) {
    if (pkt.version != kProtocolVersion) {
        return std::nullopt;
    }
    auto serialize = [&](const std::vector<PollView>& polls) {
        Json obj = Json::object();
        obj["v"] = kProtocolVersion;
        obj["epoch"] = pkt.authority_epoch;
        obj["room_rev"] = pkt.room_rev;
        Json arr = Json::array();
        for (const auto& p : polls) {
            arr.push_back(PollViewToJson(p, true));
        }
        obj["polls"] = std::move(arr);
        return obj.dump();
    };

    std::string dumped = serialize(pkt.polls);
    if (dumped.size() <= kMaxStatePacketBytes) {
        return dumped;
    }

    // Progressive compaction to honor 14 KiB Reliable topic cap:
    // 1. Strip sample_voters arrays; 2. Trim oldest archived polls if still over cap.
    std::vector<PollView> compacted = pkt.polls;
    for (auto& p : compacted) {
        for (auto& o : p.options) {
            o.voters.clear();
        }
    }
    dumped = serialize(compacted);
    if (dumped.size() <= kMaxStatePacketBytes) {
        return dumped;
    }

    while (compacted.size() > 1) {
        auto archived_it = std::find_if(compacted.begin(), compacted.end(), [](const PollView& p) {
            return p.status == PollStatus::Archived;
        });
        if (archived_it != compacted.end()) {
            compacted.erase(archived_it);
        } else {
            compacted.erase(compacted.begin());
        }
        dumped = serialize(compacted);
        if (dumped.size() <= kMaxStatePacketBytes) {
            return dumped;
        }
    }
    return std::nullopt;
}

std::optional<PollStatePacket> DecodeStateTopicPacket(std::string_view raw_json) {
    if (raw_json.empty() || raw_json.size() > kMaxStatePacketBytes) {
        return std::nullopt;
    }
    Json obj = cohavora::wire::ParseEnvelope(raw_json);
    if (obj.is_discarded() || !obj.is_object()) {
        return std::nullopt;
    }
    if (cohavora::wire::Negotiate(obj, kProtocolVersion) == cohavora::wire::Compatibility::Unsupported) {
        return std::nullopt;
    }
    PollStatePacket pkt;
    pkt.version = kProtocolVersion;
    if (!ReadUInt64(obj, "epoch", pkt.authority_epoch) ||
        !ReadUInt64(obj, "room_rev", pkt.room_rev)) {
        return std::nullopt;
    }
    const auto polls_it = obj.find("polls");
    if (polls_it == obj.end() || !polls_it->is_array() || polls_it->size() > kMaxPollsPerRoom) {
        return std::nullopt;
    }
    for (const auto& item : *polls_it) {
        auto pv = PollViewFromJson(item);
        if (!pv.has_value()) {
            return std::nullopt;
        }
        pkt.polls.push_back(std::move(*pv));
    }
    return pkt;
}

std::string EncodeDiscoverPacket() {
    Json obj = Json::object();
    obj["v"] = kProtocolVersion;
    obj["discover"] = true;
    return obj.dump();
}

bool DecodeDiscoverPacket(std::string_view raw_json) {
    if (raw_json.empty() || raw_json.size() > kMaxDiscoverPacketBytes) {
        return false;
    }
    Json obj = cohavora::wire::ParseEnvelope(raw_json);
    if (obj.is_discarded() || !obj.is_object()) {
        return false;
    }
    if (cohavora::wire::Negotiate(obj, kProtocolVersion) == cohavora::wire::Compatibility::Unsupported) {
        return false;
    }
    return ReadBoolOr(obj, "discover", false);
}

std::optional<std::string> EncodeHandoverSnapshotJson(const PollHandoverSnapshot& snap) {
    if (snap.version != kProtocolVersion) {
        return std::nullopt;
    }
    Json obj = Json::object();
    obj["v"] = kProtocolVersion;
    obj["epoch"] = snap.authority_epoch;
    obj["room_rev"] = snap.room_rev;
    obj["next_poll_seq"] = snap.next_poll_seq;

    Json polls_arr = Json::array();
    for (const auto& rec : snap.polls) {
        Json p = PollViewToJson(rec.view, false);
        if (rec.view.anonymous) {
            // Irreversible SHA-256(room_sid:voter) token ledger; zero raw identity!
            Json tokens = Json::array();
            for (const auto& av : rec.anon_votes) {
                Json e = Json::object();
                e["t"] = FormatSha256HexLower(av.voter_token);
                e["o"] = av.options;
                tokens.push_back(std::move(e));
            }
            p["anon_ledger"] = std::move(tokens);
            p.erase("creator_identity");
        } else {
            Json named = Json::array();
            for (const auto& nv : rec.named_votes) {
                Json e = Json::object();
                e["v"] = nv.voter_identity;
                e["o"] = nv.options;
                named.push_back(std::move(e));
            }
            p["named_ledger"] = std::move(named);
        }
        polls_arr.push_back(std::move(p));
    }
    obj["polls"] = std::move(polls_arr);

    std::string dumped = obj.dump();
    if (dumped.size() > kMaxHandoverSnapshotBytes) {
        return std::nullopt;
    }
    return dumped;
}

std::optional<PollHandoverSnapshot> DecodeHandoverSnapshotJson(std::string_view raw_json) {
    if (raw_json.empty() || raw_json.size() > kMaxHandoverSnapshotBytes) {
        return std::nullopt;
    }
    Json obj = cohavora::wire::ParseEnvelope(raw_json);
    if (obj.is_discarded() || !obj.is_object()) {
        return std::nullopt;
    }
    if (cohavora::wire::Negotiate(obj, kProtocolVersion) == cohavora::wire::Compatibility::Unsupported) {
        return std::nullopt;
    }
    PollHandoverSnapshot snap;
    snap.version = kProtocolVersion;
    if (!ReadUInt64(obj, "epoch", snap.authority_epoch) ||
        !ReadUInt64(obj, "room_rev", snap.room_rev)) {
        return std::nullopt;
    }
    (void)ReadUInt64(obj, "next_poll_seq", snap.next_poll_seq);

    const auto polls_it = obj.find("polls");
    if (polls_it == obj.end() || !polls_it->is_array() || polls_it->size() > kMaxPollsPerRoom) {
        return std::nullopt;
    }
    for (const auto& item : *polls_it) {
        auto pv = PollViewFromJson(item);
        if (!pv.has_value()) {
            return std::nullopt;
        }
        PollHandoverPollRecord rec;
        rec.view = std::move(*pv);
        if (rec.view.anonymous) {
            if (const auto al_it = item.find("anon_ledger");
                al_it != item.end() && al_it->is_array()) {
                for (const auto& entry : *al_it) {
                    if (!entry.is_object()) return std::nullopt;
                    const std::string hex = ReadStringOr(entry, "t");
                    PollHandoverAnonEntry av;
                    if (!ParseSha256HexStrict(hex, av.voter_token)) {
                        return std::nullopt;
                    }
                    if (const auto o_it = entry.find("o"); o_it != entry.end() && o_it->is_array()) {
                        for (const auto& idx : *o_it) {
                            if (idx.is_number_integer()) {
                                av.options.push_back(idx.get<std::int32_t>());
                            }
                        }
                    }
                    rec.anon_votes.push_back(std::move(av));
                }
            }
        } else {
            if (const auto nl_it = item.find("named_ledger");
                nl_it != item.end() && nl_it->is_array()) {
                for (const auto& entry : *nl_it) {
                    if (!entry.is_object()) return std::nullopt;
                    PollHandoverNamedEntry nv;
                    nv.voter_identity = ReadStringOr(entry, "v");
                    if (nv.voter_identity.empty()) return std::nullopt;
                    if (const auto o_it = entry.find("o"); o_it != entry.end() && o_it->is_array()) {
                        for (const auto& idx : *o_it) {
                            if (idx.is_number_integer()) {
                                nv.options.push_back(idx.get<std::int32_t>());
                            }
                        }
                    }
                    rec.named_votes.push_back(std::move(nv));
                }
            }
        }
        snap.polls.push_back(std::move(rec));
    }
    return snap;
}

} // namespace cohavora::poll
