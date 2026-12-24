// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/agent_core/followup_engine.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <limits>
#include <unordered_set>

namespace cohavora::agent_core {
namespace {

using json = nlohmann::json;

std::string ToLowerAscii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (unsigned char c : sv) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

std::string TrimWhitespace(std::string_view sv) {
    size_t start = 0;
    while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start])) != 0) {
        ++start;
    }
    size_t end = sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1])) != 0) {
        --end;
    }
    return std::string(sv.substr(start, end - start));
}

size_t CountUtf8Codepoints(std::string_view sv) noexcept {
    size_t count = 0;
    for (unsigned char c : sv) {
        if ((c & 0xC0u) != 0x80u) {
            ++count;
        }
    }
    return count;
}

std::vector<uint32_t> DecodeUtf8Codepoints(std::string_view sv) {
    std::vector<uint32_t> out;
    out.reserve(sv.size());
    size_t i = 0;
    while (i < sv.size()) {
        unsigned char c = static_cast<unsigned char>(sv[i]);
        uint32_t cp = 0;
        size_t len = 1;
        if ((c & 0x80u) == 0u) {
            cp = c;
            len = 1;
        } else if ((c & 0xE0u) == 0xC0u && i + 1 < sv.size()) {
            cp = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(sv[i + 1]) & 0x3Fu);
            len = 2;
        } else if ((c & 0xF0u) == 0xE0u && i + 2 < sv.size()) {
            cp = ((c & 0x0Fu) << 12) |
                 ((static_cast<unsigned char>(sv[i + 1]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(sv[i + 2]) & 0x3Fu);
            len = 3;
        } else if ((c & 0xF8u) == 0xF0u && i + 3 < sv.size()) {
            cp = ((c & 0x07u) << 18) |
                 ((static_cast<unsigned char>(sv[i + 1]) & 0x3Fu) << 12) |
                 ((static_cast<unsigned char>(sv[i + 2]) & 0x3Fu) << 6) |
                 (static_cast<unsigned char>(sv[i + 3]) & 0x3Fu);
            len = 4;
        } else {
            cp = c;
            len = 1;
        }
        if (cp < 128u) {
            cp = static_cast<uint32_t>(std::tolower(static_cast<unsigned char>(cp)));
        }
        out.push_back(cp);
        i += len;
    }
    return out;
}

bool IsStripPunctOrSpace(uint32_t cp) noexcept {
    if (cp <= 0x20u) return true;
    switch (cp) {
    case '.': case ',': case '!': case '?': case ';': case ':':
    case '~': case '-': case '_': case '"': case '\'': case '`':
    case '*': case '/': case '(': case ')': case '[': case ']':
    case 0x3000u: // fullwidth space
    case 0x3001u: // 、
    case 0x3002u: // 。
    case 0xFF01u: // ！
    case 0xFF0Cu: // ，
    case 0xFF1Fu: // ？
    case 0xFF1Au: // ：
    case 0xFF1Bu: // ；
    case 0xFF5Eu: // ～
    case 0x201Cu: case 0x201Du: // “ ”
    case 0x300Cu: case 0x300Du: // 「 」
        return true;
    default:
        return false;
    }
}

std::string NormalizePromptForMatch(std::string_view sv) {
    const auto cps = DecodeUtf8Codepoints(sv);
    std::string out;
    out.reserve(sv.size());
    for (uint32_t cp : cps) {
        if (IsStripPunctOrSpace(cp)) {
            continue;
        }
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
    return out;
}

double BigramDiceSimilarity(std::string_view a, std::string_view b) {
    const auto ca = DecodeUtf8Codepoints(NormalizePromptForMatch(a));
    const auto cb = DecodeUtf8Codepoints(NormalizePromptForMatch(b));
    if (ca.size() < 2 || cb.size() < 2) {
        return (!ca.empty() && ca == cb) ? 1.0 : 0.0;
    }
    std::vector<uint64_t> ga;
    std::vector<uint64_t> gb;
    ga.reserve(ca.size() - 1);
    gb.reserve(cb.size() - 1);
    for (size_t i = 0; i + 1 < ca.size(); ++i) {
        ga.push_back((static_cast<uint64_t>(ca[i]) << 32) | ca[i + 1]);
    }
    for (size_t i = 0; i + 1 < cb.size(); ++i) {
        gb.push_back((static_cast<uint64_t>(cb[i]) << 32) | cb[i + 1]);
    }
    std::sort(ga.begin(), ga.end());
    ga.erase(std::unique(ga.begin(), ga.end()), ga.end());
    std::sort(gb.begin(), gb.end());
    gb.erase(std::unique(gb.begin(), gb.end()), gb.end());
    size_t inter = 0;
    size_t i = 0, j = 0;
    while (i < ga.size() && j < gb.size()) {
        if (ga[i] == gb[j]) {
            ++inter;
            ++i;
            ++j;
        } else if (ga[i] < gb[j]) {
            ++i;
        } else {
            ++j;
        }
    }
    const size_t denom = ga.size() + gb.size();
    return denom > 0 ? (2.0 * static_cast<double>(inter)) / static_cast<double>(denom) : 0.0;
}

bool ContainsAny(std::string_view haystack, std::initializer_list<std::string_view> needles) {
    for (std::string_view n : needles) {
        if (!n.empty() && haystack.find(n) != std::string_view::npos) {
            return true;
        }
    }
    return false;
}

bool StartsWithAny(std::string_view s, std::initializer_list<std::string_view> prefixes) {
    for (std::string_view p : prefixes) {
        if (s.size() >= p.size() && s.compare(0, p.size(), p) == 0) {
            return true;
        }
    }
    return false;
}

const json* FindKey(const json& obj, std::initializer_list<const char*> keys) {
    if (!obj.is_object()) return nullptr;
    for (const char* k : keys) {
        auto it = obj.find(k);
        if (it != obj.end() && !it->is_null()) {
            return &(*it);
        }
    }
    return nullptr;
}

std::string ReadStr(const json& obj, std::initializer_list<const char*> keys) {
    const json* v = FindKey(obj, keys);
    if (v && v->is_string()) {
        return v->get<std::string>();
    }
    return {};
}

bool ReadDouble(const json& obj, std::initializer_list<const char*> keys, double& out) {
    const json* v = FindKey(obj, keys);
    if (!v) return false;
    if (v->is_number()) {
        const double d = v->get<double>();
        if (std::isfinite(d) && d >= 0.0) {
            out = d;
            return true;
        }
    }
    return false;
}

bool ReadInt64(const json& obj, std::initializer_list<const char*> keys, int64_t& out) {
    const json* v = FindKey(obj, keys);
    if (!v) return false;
    if (v->is_number_integer()) {
        out = v->get<int64_t>();
        return true;
    }
    if (v->is_number_unsigned()) {
        const uint64_t u = v->get<uint64_t>();
        constexpr uint64_t kMax = static_cast<uint64_t>((std::numeric_limits<int64_t>::max)());
        out = u > kMax ? (std::numeric_limits<int64_t>::max)() : static_cast<int64_t>(u);
        return true;
    }
    if (v->is_number_float()) {
        const double d = v->get<double>();
        if (std::isfinite(d)) {
            out = static_cast<int64_t>(d);
            return true;
        }
    }
    return false;
}

bool ReadBool(const json& obj, std::initializer_list<const char*> keys, bool& out) {
    const json* v = FindKey(obj, keys);
    if (v && v->is_boolean()) {
        out = v->get<bool>();
        return true;
    }
    return false;
}

// Parses epoch ms, epoch seconds (< 1e11 -> *1000), or ISO-8601 "YYYY-MM-DD[T ]HH:MM[:SS]".
bool ParseTimestampMs(const json& val, int64_t& out_ms) {
    if (val.is_number()) {
        const double d = val.get<double>();
        if (!std::isfinite(d) || d <= 0.0) return false;
        if (d < 1.0e11) {
            out_ms = static_cast<int64_t>(d * 1000.0);
        } else {
            out_ms = static_cast<int64_t>(d);
        }
        return true;
    }
    if (val.is_string()) {
        const std::string s = TrimWhitespace(val.get<std::string>());
        if (s.empty()) return false;
        // Pure digits string
        bool all_digits = true;
        for (unsigned char c : s) {
            if (!std::isdigit(c)) {
                all_digits = false;
                break;
            }
        }
        if (all_digits && s.size() >= 9 && s.size() <= 15) {
            try {
                int64_t raw = std::stoll(s);
                out_ms = raw < 100000000000LL ? raw * 1000LL : raw;
                return out_ms > 0;
            } catch (...) {
                return false;
            }
        }
        int y = 0, mo = 0, d = 0, h = 0, mi = 0, sec = 0;
        if (std::sscanf(s.c_str(), "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &sec) >= 5 ||
            std::sscanf(s.c_str(), "%d-%d-%d %d:%d:%d", &y, &mo, &d, &h, &mi, &sec) >= 5) {
            if (y >= 1970 && mo >= 1 && mo <= 12 && d >= 1 && d <= 31 &&
                h >= 0 && h <= 23 && mi >= 0 && mi <= 59 && sec >= 0 && sec <= 60) {
                // Convert civil date to days since 1970-01-01 (Howard Hinnant algorithm)
                const int64_t yr = static_cast<int64_t>(y) - (mo <= 2 ? 1 : 0);
                const int64_t era = (yr >= 0 ? yr : yr - 399) / 400;
                const int64_t yoe = yr - era * 400;
                const int64_t doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
                const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
                const int64_t days = era * 146097 + doe - 719468;
                const int64_t total_sec = days * 86400LL + h * 3600LL + mi * 60LL + sec;
                out_ms = total_sec * 1000LL;
                return true;
            }
        }
    }
    return false;
}

int32_t CountScheduleConflicts(const json& meetings_arr) {
    if (!meetings_arr.is_array() || meetings_arr.size() < 2) {
        return 0;
    }
    struct Interval {
        int64_t start = 0;
        int64_t end = 0;
    };
    std::vector<Interval> intervals;
    intervals.reserve(meetings_arr.size());

    for (const auto& m : meetings_arr) {
        if (!m.is_object()) continue;
        const std::string st = ToLowerAscii(ReadStr(m, {"status", "state"}));
        if (st == "canceled" || st == "cancelled" || st == "ended" || st == "completed") {
            continue;
        }
        int64_t start_ms = 0;
        const json* start_v = FindKey(m, {
            "startTimeMs", "startAtMs", "start_time_ms", "scheduledStartMs",
            "scheduledStartAtMs", "startTime", "start_time", "startAt", "beginTime"
        });
        if (!start_v || !ParseTimestampMs(*start_v, start_ms)) {
            continue;
        }
        int64_t end_ms = 0;
        const json* end_v = FindKey(m, {
            "endTimeMs", "endAtMs", "end_time_ms", "scheduledEndMs",
            "scheduledEndAtMs", "endTime", "end_time", "endAt"
        });
        if (end_v && ParseTimestampMs(*end_v, end_ms) && end_ms > start_ms) {
            // parsed directly
        } else {
            int64_t dur_min = 0;
            int64_t dur_sec = 0;
            if (ReadInt64(m, {"durationMinutes", "durationMin", "duration_minutes"}, dur_min) && dur_min > 0) {
                end_ms = start_ms + dur_min * 60000LL;
            } else if (ReadInt64(m, {"durationSeconds", "durationSec", "duration_seconds", "duration"}, dur_sec) && dur_sec > 0) {
                end_ms = start_ms + (dur_sec > 360000LL ? dur_sec : dur_sec * 1000LL);
            } else {
                // Default 30-minute slot if only start time exists
                end_ms = start_ms + 30LL * 60000LL;
            }
        }
        if (end_ms > start_ms) {
            intervals.push_back({start_ms, end_ms});
        }
    }

    if (intervals.size() < 2) {
        return 0;
    }
    std::sort(intervals.begin(), intervals.end(), [](const Interval& a, const Interval& b) {
        if (a.start != b.start) return a.start < b.start;
        return a.end < b.end;
    });

    int32_t conflicts = 0;
    int64_t active_end = intervals[0].end;
    for (size_t i = 1; i < intervals.size(); ++i) {
        if (intervals[i].start < active_end) {
            ++conflicts;
            if (intervals[i].end > active_end) {
                active_end = intervals[i].end;
            }
        } else {
            active_end = intervals[i].end;
        }
    }
    return conflicts;
}

FollowupFacts::Source SourceForTool(std::string_view tool_id) noexcept {
    if (tool_id == "list_scheduled_meetings" || tool_id == "schedule_meeting" ||
        tool_id == "update_scheduled_meeting" || tool_id == "cancel_scheduled_meeting") {
        return FollowupFacts::Source::Schedule;
    }
    if (tool_id == "get_telemetry_snapshot") return FollowupFacts::Source::Telemetry;
    if (tool_id == "get_recent_chat") return FollowupFacts::Source::Chat;
    if (tool_id == "get_recent_transcripts") return FollowupFacts::Source::Transcript;
    if (tool_id == "list_participants") return FollowupFacts::Source::Participants;
    if (tool_id == "get_client_preferences" || tool_id == "list_media_devices" ||
        tool_id == "update_client_preferences") {
        return FollowupFacts::Source::Preferences;
    }
    return FollowupFacts::Source::None;
}

std::string InferBlockCodeFromError(std::string_view lower_err) {
    if (ContainsAny(lower_err, {"e2ee", "end-to-end encrypted", "authorize ai context"})) {
        return "e2ee_authorization_required";
    }
    if (ContainsAny(lower_err, {"host permission", "host required", "only host"})) {
        return "host_required";
    }
    if (ContainsAny(lower_err, {"signed-in", "account required", "not logged in"})) {
        return "account_required";
    }
    if (ContainsAny(lower_err, {"no active meeting", "only available during an active meeting"})) {
        return "not_in_meeting";
    }
    if (ContainsAny(lower_err, {"not loaded", "catalog is unavailable", "unavailable"})) {
        return "not_loaded";
    }
    return {};
}

bool IsPermissionBlockCode(std::string_view code) noexcept {
    return code == "e2ee_authorization_required" ||
           code == "host_required" ||
           code == "account_required" ||
           code == "write_disabled" ||
           code == "not_in_meeting" ||
           code == "in_meeting_tools_disabled" ||
           code == "client_prefs_disabled";
}

FollowupCategory ParseCategory(std::string_view raw) noexcept {
    const std::string s = ToLowerAscii(raw);
    if (s == "recover" || s == "recovery" || s == "retry") return FollowupCategory::Recover;
    if (s == "understand" || s == "clarify" || s == "analyze" || s == "explain") return FollowupCategory::Understand;
    if (s == "transform" || s == "organize" || s == "summarize") return FollowupCategory::Transform;
    return FollowupCategory::Advance;
}

FollowupSubmitMode ParseSubmitMode(std::string_view raw) noexcept {
    const std::string s = ToLowerAscii(raw);
    if (s == "prefill" || s == "fill" || s == "draft") return FollowupSubmitMode::Prefill;
    if (s == "continue_turn" || s == "continue") return FollowupSubmitMode::ContinueTurn;
    return FollowupSubmitMode::Send;
}

struct IntentToolMapping {
    std::string tool_id;
    std::string required_args_json;
    std::string context_source;
};

IntentToolMapping ResolveToolMappingForIntent(std::string_view intent,
                                              std::string_view explicit_tool,
                                              std::string_view explicit_args,
                                              std::string_view explicit_context) {
    IntentToolMapping m;
    m.tool_id = ToLowerAscii(explicit_tool);
    m.required_args_json = std::string(explicit_args);
    m.context_source = ToLowerAscii(explicit_context);

    const std::string in = ToLowerAscii(intent);
    // Always enforce canonical argument payloads for host-/privilege-gated intents,
    // even when the model also explicitly supplied target_tool.
    if (in == "end_meeting_for_all" || in == "end_for_all") {
        m.tool_id = "leave_meeting";
        if (m.required_args_json.empty()) m.required_args_json = R"({"end_for_all":true})";
    } else if (in == "leave_meeting" || in == "leave_current_meeting") {
        m.tool_id = "leave_meeting";
        if (m.required_args_json.empty()) m.required_args_json = R"({"end_for_all":false})";
    } else if (in == "mute_all_participants" || in == "mute_all") {
        m.tool_id = "moderate_participants";
        if (m.required_args_json.empty()) m.required_args_json = R"({"action":"mute_all"})";
    } else if (in == "lock_whiteboard") {
        m.tool_id = "moderate_participants";
        if (m.required_args_json.empty()) m.required_args_json = R"({"action":"whiteboard_access","whiteboard_locked":true})";
    } else if (m.tool_id.empty()) {
        if (in == "schedule_new_meeting" || in == "book_meeting" || in == "schedule_meeting") {
            m.tool_id = "schedule_meeting";
        } else if (in == "start_instant_meeting" || in == "start_quick_meeting" ||
                   in == "start_meeting" || in == "join_meeting" ||
                   in == "join_or_start_meeting") {
            m.tool_id = "join_or_start_meeting";
        } else if (in == "update_scheduled_meeting" || in == "reschedule_meeting") {
            m.tool_id = "update_scheduled_meeting";
        } else if (in == "cancel_scheduled_meeting") {
            m.tool_id = "cancel_scheduled_meeting";
        } else if (in == "view_week_schedule" || in == "inspect_schedule_conflict" ||
                   in == "find_free_slot" || in == "check_tomorrow_after_schedule" ||
                   in == "load_more_schedule" || in == "check_schedule") {
            m.tool_id = "list_scheduled_meetings";
        } else if (in == "recheck_telemetry" || in == "diagnose_network") {
            m.tool_id = "get_telemetry_snapshot";
        } else if (in == "check_participants" || in == "check_participants_media") {
            m.tool_id = "list_participants";
        } else if (in == "check_av_devices" || in == "check_av_settings" || in == "check_client_preferences") {
            m.tool_id = "get_client_preferences";
        } else if (in == "adjust_client_preferences" || in == "adjust_join_media") {
            m.tool_id = "update_client_preferences";
        } else if (in == "summarize_chat" || in == "extract_chat_actions") {
            m.tool_id = "get_recent_chat";
        } else if (in == "summarize_transcript" || in == "extract_transcript_actions") {
            m.tool_id = "get_recent_transcripts";
        }
    }

    if (m.context_source.empty()) {
        if (m.tool_id == "get_recent_chat") m.context_source = "chat";
        else if (m.tool_id == "get_recent_transcripts") m.context_source = "transcript";
        else if (m.tool_id == "get_telemetry_snapshot") m.context_source = "telemetry";
        else if (m.tool_id == "list_participants" || m.tool_id == "moderate_participants" || m.tool_id == "leave_meeting") m.context_source = "meeting";
        else if (m.tool_id == "list_scheduled_meetings" || m.tool_id == "schedule_meeting" ||
                 m.tool_id == "update_scheduled_meeting" || m.tool_id == "cancel_scheduled_meeting") {
            m.context_source = "schedule";
        } else if (m.tool_id == "get_client_preferences" || m.tool_id == "update_client_preferences") {
            m.context_source = "preferences";
        } else if (in == "draft_reschedule_notice" || in == "summarize_schedule_priorities" ||
                   StartsWithAny(in, {"reschedule_", "schedule_", "draft_reschedule"})) {
            m.context_source = "schedule";
        } else if (in == "mitigate_packet_loss" || in == "explain_telemetry_metrics" ||
                   ContainsAny(in, {"telemetry", "packet_loss", "network_loss"})) {
            m.context_source = "telemetry";
        }
    }
    return m;
}

bool IsStaleCrossTopicModelCandidate(const FollowupDescriptor& d,
                                     const std::vector<FollowupFacts>& turn_facts,
                                     std::string_view user_prompt,
                                     std::string_view assistant_content) {
    if (d.origin != FollowupOrigin::ModelSemantic || turn_facts.empty()) {
        return false;
    }

    bool has_schedule_fact = false;
    bool has_telemetry_fact = false;
    bool has_meeting_content_fact = false;
    for (const auto& f : turn_facts) {
        if (f.source == FollowupFacts::Source::Schedule) {
            has_schedule_fact = true;
        } else if (f.source == FollowupFacts::Source::Telemetry) {
            has_telemetry_fact = true;
        } else if (f.source == FollowupFacts::Source::Chat ||
                   f.source == FollowupFacts::Source::Transcript ||
                   f.source == FollowupFacts::Source::Participants) {
            has_meeting_content_fact = true;
        }
    }

    std::string combined_turn;
    combined_turn.reserve(user_prompt.size() + 1 + assistant_content.size());
    combined_turn.append(user_prompt);
    combined_turn.push_back('\n');
    combined_turn.append(assistant_content);
    const std::string turn_text = ToLowerAscii(combined_turn);

    const std::string intent_low = ToLowerAscii(d.canonical_intent);
    const std::string cand_text = ToLowerAscii(d.label + " " + d.prompt);

    const bool is_schedule_cand =
        d.context_source == "schedule" ||
        ContainsAny(intent_low, {"schedule", "reschedule", "free_slot"}) ||
        ContainsAny(cand_text, {"改期", "日程冲突", "空闲时段", "空闲时间", "reschedule", "schedule conflict", "free slot"});
    if (is_schedule_cand && !has_schedule_fact &&
        !ContainsAny(turn_text, {"日程", "改期", "预约", "排期", "时间冲突", "会议冲突", "空闲时", "下周", "明天",
                                 "schedule", "reschedule", "calendar", "free slot", "book a meeting"})) {
        return true;
    }

    const bool is_telemetry_cand =
        d.context_source == "telemetry" ||
        ContainsAny(intent_low, {"telemetry", "packet_loss", "diagnose_network", "recheck_telemetry"}) ||
        ContainsAny(cand_text, {"丢包", "遥测", "往返时延", "packet loss", "telemetry", "rtt"});
    if (is_telemetry_cand && !has_telemetry_fact && (has_schedule_fact || has_meeting_content_fact) &&
        !ContainsAny(turn_text, {"丢包", "网络", "延迟", "卡顿", "带宽", "码率", "弱网", "遥测",
                                 "packet loss", "network", "latency", "rtt", "jitter", "bitrate", "stutter", "telemetry"})) {
        return true;
    }

    return false;
}

bool LooksLikeMutatingIntent(std::string_view intent) noexcept {
    const std::string s = ToLowerAscii(intent);
    return StartsWithAny(s, {
        "schedule_", "book_", "create_meeting", "cancel_", "delete_", "remove_",
        "kick_", "mute_", "unmute_", "lock_", "unlock_", "update_", "change_",
        "set_", "end_meeting", "leave_meeting", "send_chat", "start_recording",
        "stop_recording", "start_instant", "start_quick", "start_meeting",
        "join_meeting", "call_contact", "toggle_", "adjust_client_", "adjust_join_"
    });
}

// Performs Levels 1 & 2 permission verification and enforces client-authoritative effect.
bool CheckPermissionsAndSetEffect(FollowupDescriptor& desc, const MeetingToolFilter& filter) {
    const IntentToolMapping map = ResolveToolMappingForIntent(
        desc.canonical_intent, desc.target_tool_id, desc.required_args_json, desc.context_source);
    desc.target_tool_id = map.tool_id;
    desc.required_args_json = map.required_args_json;
    if (desc.context_source.empty()) {
        desc.context_source = map.context_source;
    }

    // Check context_source data availability / authorization guards even when no tool is explicitly mapped.
    if (desc.context_source == "chat" || desc.context_source == "transcript" ||
        desc.context_source == "telemetry" || desc.context_source == "participants" ||
        desc.context_source == "meeting") {
        if (!filter.in_meeting || !filter.allow_in_meeting_tools) {
            return false;
        }
        if (filter.encrypted_meeting && !filter.e2ee_context_authorized) {
            return false;
        }
    } else if (desc.context_source == "schedule" || desc.context_source == "contacts") {
        if (!filter.account_directory_allowed) {
            return false;
        }
    } else if (desc.context_source == "preferences") {
        if (!filter.client_prefs_allowed) {
            return false;
        }
    }

    // Level 1 & Level 2: Built-in tool availability + argument-level permission check.
    if (!desc.target_tool_id.empty()) {
        const MeetingToolSpec* spec = FindMeetingToolSpec(desc.target_tool_id);
        if (!spec) {
            return false;
        }
        if (!IsToolAvailable(*spec, filter)) {
            return false;
        }
        if (!desc.required_args_json.empty()) {
            const ToolCallValidationResult val = ValidateMeetingToolCall(
                spec->id, desc.required_args_json, filter);
            if (!val.valid) {
                return false;
            }
        }
        // Client determines effect; model cannot forge Read on a Write tool.
        if (desc.effect != FollowupEffect::ConfirmContinue) {
            desc.effect = spec->is_write ? FollowupEffect::WriteProposal : FollowupEffect::Read;
        }
    } else {
        // Ask mode: reject unmapped model intents that propose mutating state.
        if (!filter.writes_enabled && LooksLikeMutatingIntent(desc.canonical_intent)) {
            return false;
        }
        if (desc.effect != FollowupEffect::ConfirmContinue) {
            desc.effect = LooksLikeMutatingIntent(desc.canonical_intent)
                              ? FollowupEffect::WriteProposal
                              : FollowupEffect::Read;
        }
    }

    if (desc.effect == FollowupEffect::ConfirmContinue && !filter.writes_enabled) {
        return false;
    }
    return true;
}

std::string InferIntentFromUserPrompt(std::string_view prompt) {
    const std::string lower = ToLowerAscii(prompt);
    if (ContainsAny(lower, {"行动项", "待办", "action item", "todo", "to-do", "task list"})) {
        return "extract_action_items";
    }
    if (ContainsAny(lower, {"负责人", "by owner", "assignee", "who owns"})) {
        return "group_tasks_by_owner";
    }
    if (ContainsAny(lower, {"优先级", "priorit"})) {
        return "prioritize_tasks";
    }
    if (ContainsAny(lower, {"截止时间", "deadline", "due date"})) {
        return "organize_deadlines";
    }
    if (ContainsAny(lower, {"通知草稿", "会后通知", "follow-up notice", "draft notice", "改期通知", "reschedule notice"})) {
        return "draft_followup_notice";
    }
    if (ContainsAny(lower, {"未决", "尚未解决", "open question", "unresolved"})) {
        return "extract_open_questions";
    }
    if (ContainsAny(lower, {"冲突", "conflict"})) {
        return "inspect_schedule_conflict";
    }
    if (ContainsAny(lower, {"空闲时间", "free slot", "available time"})) {
        return "find_free_slot";
    }
    return {};
}

std::string BuildFactsFingerprint(const std::vector<FollowupFacts>& facts) {
    std::string fp;
    for (const auto& f : facts) {
        if (!fp.empty()) fp.push_back('|');
        fp.append(f.tool_id);
        fp.push_back(':');
        fp.append(std::to_string(static_cast<int>(f.outcome)));
        if (f.source == FollowupFacts::Source::Schedule) {
            fp.append(",n=" + std::to_string(f.item_count));
            fp.append(",c=" + std::to_string(f.conflict_count));
            fp.append(f.truncated ? ",t=1" : ",t=0");
        } else if (f.source == FollowupFacts::Source::Telemetry) {
            const int loss_bucket = f.loss_percent >= 5.0 ? 2 : (f.loss_percent >= 1.0 ? 1 : 0);
            const int rtt_bucket = f.rtt_ms >= 220.0 ? 2 : (f.rtt_ms >= 100.0 ? 1 : 0);
            fp.append(",q=" + std::to_string(f.qos_tier));
            fp.append(",l=" + std::to_string(loss_bucket));
            fp.append(",r=" + std::to_string(rtt_bucket));
            fp.append(f.uplink_limited ? ",u=1" : ",u=0");
        } else if (f.source == FollowupFacts::Source::Chat || f.source == FollowupFacts::Source::Transcript) {
            fp.append(",n=" + std::to_string(f.item_count));
        }
    }
    return fp;
}

bool IsTelemetryDegraded(const FollowupFacts& f) noexcept {
    if (!f.data_available) return false;
    if (f.qos_tier >= 3) return true; // POOR / CRITICAL
    if (f.loss_percent >= 5.0) return true;
    if (f.rtt_ms >= 220.0) return true;
    if (f.uplink_limited) return true;
    return false;
}

json SerializeStamp(const FollowupGenerationStamp& s) {
    return json{
        {"sessionId", s.session_id},
        {"assistantMessageId", s.assistant_message_id},
        {"turnGen", s.turn_generation},
        {"meetingGen", s.meeting_generation},
        {"authGen", s.auth_generation},
    };
}

FollowupGenerationStamp ParseStamp(const json& obj) {
    FollowupGenerationStamp s;
    if (!obj.is_object()) return s;
    s.session_id = ReadStr(obj, {"sessionId", "session_id"});
    s.assistant_message_id = ReadStr(obj, {"assistantMessageId", "assistant_message_id"});
    int64_t v = 0;
    if (ReadInt64(obj, {"turnGen", "turn_generation"}, v) && v >= 0) s.turn_generation = static_cast<uint64_t>(v);
    if (ReadInt64(obj, {"meetingGen", "meeting_generation"}, v) && v >= 0) s.meeting_generation = static_cast<uint64_t>(v);
    if (ReadInt64(obj, {"authGen", "auth_generation"}, v) && v >= 0) s.auth_generation = static_cast<uint64_t>(v);
    return s;
}

bool IsConfirmationExcludedText(std::string_view text, std::string_view lower) {
    if (ContainsAny(text, {"\"", "\xE2\x80\x9C", "\xE2\x80\x9D", "\xE3\x80\x8C", "\xE3\x80\x8D", "`"})) {
        return true;
    }
    return ContainsAny(lower, {
        "\xE5\xA6\x82\xE6\x9E\x9C\xE4\xBD\xA0\xE6\x83\xB3", // 如果你想
        "\xE5\xA6\x82\xE6\x9E\x9C\xE7\x94\xA8\xE6\x88\xB7", // 如果用户
        "\xE7\xB3\xBB\xE7\xBB\x9F\xE9\x80\x9A\xE5\xB8\xB8", // 系统通常
        "\xE9\x80\x9A\xE5\xB8\xB8\xE4\xBC\x9A\xE8\xAF\xA2\xE9\x97\xAE", // 通常会询问
        "\xE4\xB8\x80\xE8\x88\xAC\xE4\xBC\x9A\xE6\x8F\x90\xE7\xA4\xBA", // 一般会提示
        "\xE4\xBE\x8B\xE5\xA6\x82", // 例如
        "\xE6\xAF\x94\xE5\xA6\x82", // 比如
        "for example", "usually asks", "typically asks", "if you want to"
    });
}

bool HasTrailingQuestionPunctuation(std::string_view text) {
    std::string check_end(text);
    while (!check_end.empty() && (check_end.back() == '*' || check_end.back() == '_' || check_end.back() == ' ')) {
        check_end.pop_back();
    }
    return (!check_end.empty() && check_end.back() == '?') ||
           (check_end.size() >= 3 && check_end.compare(check_end.size() - 3, 3, "\xEF\xBC\x9F") == 0); // ？
}

bool IsNumberedOrBulletedListItem(std::string_view line) {
    if (line.size() >= 3 &&
        ((line[0] == '-' || line[0] == '*') && (line[1] == ' ' || line[1] == '\t'))) {
        return true;
    }
    if (line.size() >= 4 && line.compare(0, 3, "\xE2\x80\xA2") == 0 && line[3] == ' ') { // •
        return true;
    }
    size_t i = 0;
    while (i < line.size() && std::isdigit(static_cast<unsigned char>(line[i])) != 0) {
        ++i;
    }
    if (i > 0 && i < line.size() && (line[i] == '.' || line[i] == ')')) {
        return true;
    }
    return false;
}

bool LooksLikeTrailingOptionListConfirmation(std::string_view trimmed) {
    std::vector<std::string> lines;
    lines.reserve(5);
    size_t pos = trimmed.size();
    while (pos > 0 && lines.size() < 5) {
        const size_t nl = trimmed.rfind('\n', pos - 1);
        const size_t line_start = (nl == std::string_view::npos) ? 0 : nl + 1;
        const std::string line = TrimWhitespace(trimmed.substr(line_start, pos - line_start));
        if (!line.empty()) {
            lines.push_back(line);
        }
        if (nl == std::string_view::npos) {
            break;
        }
        pos = nl;
    }
    if (lines.size() < 2) {
        return false;
    }
    std::reverse(lines.begin(), lines.end());

    // Keep only a short trailing block starting from the intro line before the trailing options.
    size_t start_idx = lines.size();
    size_t list_count = 0;
    for (size_t i = lines.size(); i > 0; --i) {
        if (IsNumberedOrBulletedListItem(lines[i - 1])) {
            ++list_count;
            start_idx = i - 1;
        } else if (list_count > 0) {
            start_idx = i - 1;
            break;
        } else {
            break;
        }
    }
    if (list_count < 2) {
        return false;
    }
    if (!HasTrailingQuestionPunctuation(lines.back())) {
        return false;
    }
    std::string combined;
    for (size_t i = start_idx; i < lines.size(); ++i) {
        if (!combined.empty()) {
            combined.push_back('\n');
        }
        combined.append(lines[i]);
    }
    if (CountUtf8Codepoints(combined) > 240u) {
        return false;
    }
    const std::string lower = ToLowerAscii(combined);
    if (IsConfirmationExcludedText(combined, lower)) {
        return false;
    }
    return ContainsAny(lower, {
        "\xE6\x82\xA8\xE6\x98\xAF\xE5\x90\xA6\xE6\x83\xB3", // 您是否想
        "\xE6\x98\xAF\xE5\x90\xA6\xE6\x83\xB3", // 是否想
        "\xE6\x82\xA8\xE5\xB8\x8C\xE6\x9C\x9B", // 您希望
        "\xE9\x9C\x80\xE8\xA6\x81\xE6\x88\x91", // 需要我
        "\xE8\xA6\x81\xE6\x88\x91", // 要我
        "\xE8\xAF\xB7\xE9\x97\xAE", // 请问
        "\xE8\xAF\xB7\xE9\x80\x89\xE6\x8B\xA9", // 请选择
        "\xE8\xAF\xB7\xE7\xA1\xAE\xE8\xAE\xA4", // 请确认
        "which option", "which would you prefer", "which one would you like",
        "would you like", "do you want me to", "shall i", "should i",
        "please choose", "please select", "please confirm"
    });
}

} // namespace

FollowupFacts ExtractFollowupFacts(std::string_view tool_id,
                                   std::string_view /*args_json*/,
                                   std::string_view result_json) {
    FollowupFacts f;
    f.tool_id = std::string(tool_id);
    f.source = SourceForTool(tool_id);

    const std::string trimmed = TrimWhitespace(result_json);
    if (trimmed.empty()) {
        f.outcome = FollowupFacts::Outcome::Empty;
        return f;
    }

    const json parsed = json::parse(trimmed, nullptr, false);
    if (parsed.is_discarded()) {
        f.outcome = FollowupFacts::Outcome::Failed;
        return f;
    }

    // Detect errors/denials across all three platform wrappers
    if (parsed.is_object()) {
        bool ok_val = true;
        const bool has_ok = ReadBool(parsed, {"ok", "success"}, ok_val);
        const std::string status_str = ToLowerAscii(ReadStr(parsed, {"status"}));
        const std::string err_str = ReadStr(parsed, {"error", "errorMessage", "message", "reason"});
        std::string block_code = ToLowerAscii(ReadStr(parsed, {"blockCode", "block_code", "code"}));

        const bool is_error_status = (status_str == "error" || status_str == "failed" ||
                                      status_str == "rejected" || status_str == "expired" ||
                                      status_str == "blocked");
        const bool has_error_obj = parsed.contains("error") && !parsed["error"].is_null() &&
                                   (!parsed["error"].is_string() || !parsed["error"].get<std::string>().empty());

        if ((has_ok && !ok_val) || is_error_status || has_error_obj) {
            if (block_code.empty()) {
                block_code = InferBlockCodeFromError(ToLowerAscii(err_str));
            }
            f.block_code = block_code;
            if (block_code == "not_loaded") {
                f.outcome = FollowupFacts::Outcome::NotLoaded;
            } else if (IsPermissionBlockCode(block_code)) {
                f.outcome = FollowupFacts::Outcome::Denied;
            } else {
                f.outcome = FollowupFacts::Outcome::Failed;
            }
            return f;
        }
    }

    // Unwrap optional payload/data envelope used by Windows makeOkResult
    const json* body = &parsed;
    if (parsed.is_object()) {
        if (const json* p = FindKey(parsed, {"payload", "data", "result"}); p && (p->is_object() || p->is_array())) {
            body = p;
        }
    }

    if (tool_id == "list_scheduled_meetings") {
        f.source = FollowupFacts::Source::Schedule;
        const json* arr = nullptr;
        if (body->is_array()) {
            arr = body;
        } else if (body->is_object()) {
            bool not_loaded = false;
            bool loading = false;
            if ((ReadBool(*body, {"notLoaded", "not_loaded"}, not_loaded) && not_loaded) ||
                (ReadBool(*body, {"loading"}, loading) && loading)) {
                f.outcome = FollowupFacts::Outcome::NotLoaded;
                return f;
            }
            arr = FindKey(*body, {"meetings", "items", "list"});
            bool trunc = false;
            if (ReadBool(*body, {"truncated"}, trunc)) {
                f.truncated = trunc;
            }
            int64_t total_count = -1;
            if (ReadInt64(*body, {"totalCount", "total_count", "total"}, total_count) && total_count >= 0) {
                f.item_count = static_cast<int32_t>(total_count);
            }
        }
        if (arr && arr->is_array()) {
            const int32_t arr_size = static_cast<int32_t>(arr->size());
            if (f.item_count < 0) {
                f.item_count = arr_size;
            } else if (f.item_count > arr_size) {
                f.truncated = true;
            }
            f.conflict_count = CountScheduleConflicts(*arr);
            if (f.item_count == 0) {
                f.outcome = FollowupFacts::Outcome::Empty;
                f.data_available = false;
            } else {
                f.outcome = FollowupFacts::Outcome::Ok;
                f.data_available = true;
            }
        } else {
            f.outcome = FollowupFacts::Outcome::Empty;
            f.item_count = 0;
            f.conflict_count = 0;
        }
        return f;
    }

    if (tool_id == "get_telemetry_snapshot") {
        f.source = FollowupFacts::Source::Telemetry;
        if (!body->is_object()) {
            f.outcome = FollowupFacts::Outcome::Empty;
            return f;
        }
        bool avail = true;
        const bool has_avail = ReadBool(*body, {"available"}, avail);
        const json* snap = FindKey(*body, {"snapshot", "metrics", "qos"});
        const json& src = (snap && snap->is_object()) ? *snap : *body;

        if (has_avail && !avail) {
            f.outcome = FollowupFacts::Outcome::Empty;
            f.data_available = false;
            return f;
        }

        double loss = -1.0;
        if (ReadDouble(src, {"packetLossPercent", "packetLossPct", "packet_loss_percent", "lossPct", "packetLoss"}, loss)) {
            f.loss_percent = loss;
        }
        double rtt = -1.0;
        if (ReadDouble(src, {"rttMs", "rtt_ms", "rtt"}, rtt)) {
            f.rtt_ms = rtt;
        }
        int64_t tier = -1;
        if (ReadInt64(src, {"qosTier", "qos_tier"}, tier)) {
            f.qos_tier = static_cast<int32_t>(tier);
        } else {
            const std::string tier_str = ToLowerAscii(ReadStr(src, {"qosTier", "qos_tier", "networkQuality", "quality"}));
            if (tier_str == "poor" || tier_str == "bad" || tier_str == "critical") f.qos_tier = 3;
            else if (tier_str == "fair" || tier_str == "moderate") f.qos_tier = 2;
            else if (tier_str == "good") f.qos_tier = 1;
            else if (tier_str == "excellent") f.qos_tier = 0;
        }
        bool up_lim = false;
        if (ReadBool(src, {"uplinkLimited", "uplink_limited"}, up_lim) && up_lim) {
            f.uplink_limited = true;
        } else {
            double avail_out = -1.0;
            if (ReadDouble(src, {"availableOutgoingKbps", "availableSendBitrateKbps", "outboundBitrateKbps"}, avail_out) &&
                avail_out > 0.0 && avail_out < 350.0) {
                f.uplink_limited = true;
            }
        }
        f.data_available = true;
        f.outcome = FollowupFacts::Outcome::Ok;
        return f;
    }

    if (tool_id == "get_recent_chat") {
        f.source = FollowupFacts::Source::Chat;
        const json* arr = body->is_array() ? body : FindKey(*body, {"messages", "items", "chat"});
        int64_t total = -1;
        if (body->is_object()) ReadInt64(*body, {"totalCount", "total_count", "count"}, total);
        const int32_t arr_sz = (arr && arr->is_array()) ? static_cast<int32_t>(arr->size()) : 0;
        f.item_count = total >= 0 ? static_cast<int32_t>(total) : arr_sz;
        f.data_available = f.item_count > 0;
        f.outcome = f.data_available ? FollowupFacts::Outcome::Ok : FollowupFacts::Outcome::Empty;
        return f;
    }

    if (tool_id == "get_recent_transcripts") {
        f.source = FollowupFacts::Source::Transcript;
        const json* arr = body->is_array() ? body : FindKey(*body, {"transcripts", "entries", "captions", "items"});
        int64_t total = -1;
        if (body->is_object()) ReadInt64(*body, {"totalCount", "total_count", "count"}, total);
        const int32_t arr_sz = (arr && arr->is_array()) ? static_cast<int32_t>(arr->size()) : 0;
        f.item_count = total >= 0 ? static_cast<int32_t>(total) : arr_sz;
        f.data_available = f.item_count > 0;
        f.outcome = f.data_available ? FollowupFacts::Outcome::Ok : FollowupFacts::Outcome::Empty;
        return f;
    }

    if (tool_id == "list_participants") {
        f.source = FollowupFacts::Source::Participants;
        const json* arr = body->is_array() ? body : FindKey(*body, {"participants", "members", "items"});
        f.item_count = (arr && arr->is_array()) ? static_cast<int32_t>(arr->size()) : 0;
        f.data_available = f.item_count > 0;
        f.outcome = f.data_available ? FollowupFacts::Outcome::Ok : FollowupFacts::Outcome::Empty;
        return f;
    }

    f.outcome = FollowupFacts::Outcome::Ok;
    f.data_available = true;
    return f;
}

bool LooksLikeDirectConfirmationQuestion(std::string_view assistant_content) {
    const std::string trimmed = TrimWhitespace(assistant_content);
    if (trimmed.empty()) {
        return false;
    }

    // Extract the final non-empty paragraph/line.
    std::string_view sv(trimmed);
    size_t pos = sv.size();
    while (pos > 0) {
        const size_t nl = sv.rfind('\n', pos - 1);
        const size_t line_start = (nl == std::string_view::npos) ? 0 : nl + 1;
        const std::string line = TrimWhitespace(sv.substr(line_start, pos - line_start));
        if (!line.empty()) {
            sv = sv.substr(line_start, pos - line_start);
            break;
        }
        if (nl == std::string_view::npos) return false;
        pos = nl;
    }

    std::string final_para = TrimWhitespace(sv);
    if (final_para.empty() || CountUtf8Codepoints(final_para) > 180u) {
        return LooksLikeTrailingOptionListConfirmation(trimmed);
    }

    // Strip trailing markdown bold/italic wrappers (* or _) to check sentence punctuation.
    std::string check_end = final_para;
    while (!check_end.empty() && (check_end.back() == '*' || check_end.back() == '_' || check_end.back() == ' ')) {
        check_end.pop_back();
    }
    const bool ends_with_q =
        (!check_end.empty() && check_end.back() == '?') ||
        (check_end.size() >= 3 && check_end.compare(check_end.size() - 3, 3, "\xEF\xBC\x9F") == 0); // ？
    const bool ends_with_stmt =
        (!check_end.empty() && (check_end.back() == '.' || check_end.back() == '!')) ||
        (check_end.size() >= 3 && (check_end.compare(check_end.size() - 3, 3, "\xE3\x80\x82") == 0 || // 。
                                   check_end.compare(check_end.size() - 3, 3, "\xEF\xBC\x81") == 0)); // ！
    if (!ends_with_q && !ends_with_stmt) {
        return LooksLikeTrailingOptionListConfirmation(trimmed);
    }

    // Exclude quoted examples or explanatory tutorials.
    const std::string lower = ToLowerAscii(final_para);
    if (IsConfirmationExcludedText(final_para, lower)) {
        return false;
    }

    if (ends_with_q) {
        if (ContainsAny(lower, {
                "\xE6\x98\xAF\xE5\x90\xA6\xE7\xA1\xAE\xE8\xAE\xA4", // 是否确认
                "\xE7\xA1\xAE\xE8\xAE\xA4\xE6\x89\xA7\xE8\xA1\x8C", // 确认执行
                "\xE7\xA1\xAE\xE8\xAE\xA4\xE5\x88\x9B\xE5\xBB\xBA", // 确认创建
                "\xE7\xA1\xAE\xE8\xAE\xA4\xE4\xBF\xAE\xE6\x94\xB9", // 确认修改
                "\xE7\xA1\xAE\xE8\xAE\xA4\xE5\x8F\x96\xE6\xB6\x88", // 确认取消
                "\xE7\xA1\xAE\xE8\xAE\xA4\xE9\xA2\x84\xE7\xBA\xA6", // 确认预约
                "\xE9\x9C\x80\xE8\xA6\x81\xE6\x88\x91\xE7\xAB\x8B\xE5\x8D\xB3", // 需要我立即
                "\xE8\xA6\x81\xE6\x88\x91\xE7\x8E\xB0\xE5\x9C\xA8", // 要我现在
                "\xE8\xA6\x81\xE6\x88\x91\xE7\x9B\xB4\xE6\x8E\xA5", // 要我直接
                "\xE8\xAF\xB7\xE7\xA1\xAE\xE8\xAE\xA4\xE4\xBB\xA5\xE4\xB8\x8A", // 请确认以上
                "\xE6\x98\xAF\xE5\x90\xA6\xE7\xBB\xA7\xE7\xBB\xAD\xE6\x89\xA7\xE8\xA1\x8C", // 是否继续执行
                "\xE6\x98\xAF\xE5\x90\xA6\xE9\x9C\x80\xE8\xA6\x81\xE6\x88\x91", // 是否需要我
                "\xE6\x98\xAF\xE5\x90\xA6\xE8\xA6\x81\xE6\x88\x91", // 是否要我
                "\xE9\x9C\x80\xE8\xA6\x81\xE4\xB8\xBA\xE6\x82\xA8", // 需要为您
                "\xE9\x9C\x80\xE8\xA6\x81\xE4\xB8\xBA\xE4\xBD\xA0", // 需要为你
                "\xE8\xA6\x81\xE4\xB8\xBA\xE6\x82\xA8", // 要为您
                "\xE8\xA6\x81\xE4\xB8\xBA\xE4\xBD\xA0", // 要为你
                "\xE8\xA6\x81\xE6\x88\x91\xE5\xB8\xAE\xE6\x82\xA8", // 要我帮您
                "\xE8\xA6\x81\xE6\x88\x91\xE5\xB8\xAE\xE4\xBD\xA0", // 要我帮你
                "\xE9\x9C\x80\xE8\xA6\x81\xE6\x88\x91\xE5\xB8\xAE\xE6\x82\xA8", // 需要我帮您
                "\xE9\x9C\x80\xE8\xA6\x81\xE6\x88\x91\xE5\xB8\xAE\xE4\xBD\xA0", // 需要我帮你
                "\xE6\x82\xA8\xE6\x98\xAF\xE5\x90\xA6\xE6\x83\xB3", // 您是否想
                "\xE8\xAF\xB7\xE7\xA1\xAE\xE8\xAE\xA4", // 请确认
                "\xE8\xAF\xB7\xE6\x82\xA8\xE7\xA1\xAE\xE8\xAE\xA4", // 请您确认
                "\xE6\x98\xAF\xE5\x90\xA6\xE7\xBB\xA7\xE7\xBB\xAD", // 是否继续
                "\xE6\x98\xAF\xE5\x90\xA6\xE5\xAE\x89\xE6\x8E\x92", // 是否安排
                "\xE6\x98\xAF\xE5\x90\xA6\xE9\xA2\x84\xE7\xBA\xA6", // 是否预约
                "\xE6\x98\xAF\xE5\x90\xA6\xE5\x88\x9B\xE5\xBB\xBA", // 是否创建
                "\xE6\x98\xAF\xE5\x90\xA6\xE5\x8F\x91\xE8\xB5\xB7", // 是否发起
                "\xE6\x98\xAF\xE5\x90\xA6\xE7\xAB\x8B\xE5\x8D\xB3", // 是否立即
                "shall i proceed", "shall i schedule", "shall i create", "shall i start",
                "shall i update", "shall i cancel", "shall i go ahead",
                "would you like me to", "would you like to", "do you want me to",
                "should i proceed", "should i schedule", "should i create",
                "should i start", "should i update", "should i cancel", "should i go ahead",
                "confirm these details", "please confirm", "which option",
                "which would you prefer", "which one would you like", "confirm to proceed"
            })) {
            return true;
        }
        return LooksLikeTrailingOptionListConfirmation(trimmed);
    }

    // Direct imperative confirmation sentences ending in '.' / '。' / '!' / '！'
    if (ContainsAny(lower, {
            "\xE8\xAF\xB7\xE7\xA1\xAE\xE8\xAE\xA4\xE4\xBB\xA5\xE4\xB8\x8A", // 请确认以上
            "\xE8\xAF\xB7\xE6\x82\xA8\xE7\xA1\xAE\xE8\xAE\xA4\xE4\xBB\xA5\xE4\xB8\x8A", // 请您确认以上
            "\xE7\xA1\xAE\xE8\xAE\xA4\xE5\x90\x8E\xE6\x88\x91\xE7\xAB\x8B\xE5\x8D\xB3", // 确认后我立即
            "\xE7\xA1\xAE\xE8\xAE\xA4\xE5\x90\x8E\xE6\x88\x91\xE5\xB0\x86", // 确认后我将
            "\xE7\xA1\xAE\xE8\xAE\xA4\xE6\x97\xA0\xE8\xAF\xAF\xE5\x90\x8E\xE6\x88\x91", // 确认无误后我
            "please confirm the above",
            "please confirm these details",
            "confirm the above details so i can",
            "confirm these details so i can",
            "once you confirm, i will"
        })) {
        return true;
    }

    const bool zh_confirm_cue = ContainsAny(lower, {
        "\xE8\xAF\xB7\xE7\xA1\xAE\xE8\xAE\xA4", // 请确认
        "\xE8\xAF\xB7\xE6\x82\xA8\xE7\xA1\xAE\xE8\xAE\xA4", // 请您确认
        "\xE8\xAF\xB7\xE5\x9B\x9E\xE5\xA4\x8D\xE7\xA1\xAE\xE8\xAE\xA4", // 请回复确认
        "\xE7\xA1\xAE\xE8\xAE\xA4\xE5\x90\x8E\xE8\xAF\xB7", // 确认后请
        "\xE8\xAF\xB7\xE9\x80\x89\xE6\x8B\xA9", // 请选择
        "\xE8\xAF\xB7\xE5\x91\x8A\xE7\x9F\xA5", // 请告知
        "\xE8\xAF\xB7\xE5\x91\x8A\xE8\xAF\x89\xE6\x88\x91" // 请告诉我
    });
    const bool zh_action_cue = ContainsAny(lower, {
        "\xE6\x88\x91\xE5\xB0\x86", // 我将
        "\xE6\x88\x91\xE4\xBC\x9A", // 我会
        "\xE6\x88\x91\xE7\xAB\x8B\xE5\x8D\xB3", // 我立即
        "\xE6\x88\x91\xE9\xA9\xAC\xE4\xB8\x8A", // 我马上
        "\xE4\xB8\xBA\xE6\x82\xA8", // 为您
        "\xE4\xB8\xBA\xE4\xBD\xA0", // 为你
        "\xE5\xB8\xAE\xE6\x82\xA8", // 帮您
        "\xE5\xB8\xAE\xE4\xBD\xA0", // 帮你
        "\xE6\x84\x8F\xE6\x84\xBF", // 意愿
        "\xE6\x84\x8F\xE5\x90\x91", // 意向
        "\xE6\x96\xB9\xE6\xA1\x88", // 方案
        "\xE9\x80\x89\xE9\xA1\xB9", // 选项
        "\xE9\x80\x89\xE6\x8B\xA9", // 选择
        "\xE7\xBB\xA7\xE7\xBB\xAD", // 继续
        "\xE6\x89\xA7\xE8\xA1\x8C", // 执行
        "\xE5\xAE\x89\xE6\x8E\x92", // 安排
        "\xE9\xA2\x84\xE7\xBA\xA6", // 预约
        "\xE5\x88\x9B\xE5\xBB\xBA", // 创建
        "\xE4\xBF\xAE\xE6\x94\xB9", // 修改
        "\xE5\x8F\x96\xE6\xB6\x88", // 取消
        "\xE5\x8F\x91\xE8\xB5\xB7", // 发起
        "\xE5\xA4\x84\xE7\x90\x86" // 处理
    });
    if (zh_confirm_cue && zh_action_cue) {
        return true;
    }

    const bool en_confirm_cue = ContainsAny(lower, {
        "please confirm", "once you confirm", "once confirmed",
        "let me know", "please choose", "please select"
    });
    const bool en_action_cue = ContainsAny(lower, {
        "i will", "i'll", "i can", "proceed", "schedule", "create",
        "start", "update", "cancel", "handle", "process", "go ahead",
        "preference", "option", "choice", "above", "details"
    });
    return en_confirm_cue && en_action_cue;
}

bool IsClosingUtterance(std::string_view user_prompt) {
    const std::string norm = NormalizePromptForMatch(user_prompt);
    if (norm.empty() || CountUtf8Codepoints(norm) > 20u) {
        return false;
    }
    static constexpr std::array<std::string_view, 32> kExactClosings = {
        "\xE8\xB0\xA2\xE8\xB0\xA2", // 谢谢
        "\xE8\xB0\xA2\xE8\xB0\xA2\xE4\xBD\xA0", // 谢谢你
        "\xE6\x84\x9F\xE8\xB0\xA2", // 感谢
        "\xE5\xA4\x9A\xE8\xB0\xA2", // 多谢
        "\xE5\xA5\xBD\xE7\x9A\x84", // 好的
        "\xE5\xA5\xBD", // 好
        "\xE8\xA1\x8C", // 行
        "\xE7\x9F\xA5\xE9\x81\x93\xE4\xBA\x86", // 知道了
        "\xE6\x98\x8E\xE7\x99\xBD\xE4\xBA\x86", // 明白了
        "\xE4\xBA\x86\xE8\xA7\xA3\xE4\xBA\x86", // 了解了
        "\xE6\x94\xB6\xE5\x88\xB0", // 收到
        "\xE6\xB2\xA1\xE9\x97\xAE\xE9\xA2\x98", // 没问题
        "\xE4\xB8\x8D\xE7\x94\xA8\xE4\xBA\x86", // 不用了
        "\xE4\xB8\x8D\xE9\x9C\x80\xE8\xA6\x81\xE4\xBA\x86", // 不需要了
        "\xE5\x86\x8D\xE8\xA7\x81", // 再见
        "\xE6\x8B\x9C\xE6\x8B\x9C", // 拜拜
        "\xE8\xB0\xA2\xE8\xB0\xA2\xE7\x9F\xA5\xE9\x81\x93\xE4\xBA\x86", // 谢谢知道了
        "\xE5\xA5\xBD\xE7\x9A\x84\xE8\xB0\xA2\xE8\xB0\xA2", // 好的谢谢
        "\xE6\x98\x8E\xE7\x99\xBD\xE4\xBA\x86\xE8\xB0\xA2\xE8\xB0\xA2", // 明白了谢谢
        "\xE6\x94\xB6\xE5\x88\xB0\xE8\xB0\xA2\xE8\xB0\xA2", // 收到谢谢
        "\xE7\x9F\xA5\xE9\x81\x93\xE4\xBA\x86\xE8\xB0\xA2\xE8\xB0\xA2", // 知道了谢谢
        "thanks", "thankyou", "thx", "gotit", "ok", "okay",
        "soundsgood", "allgood", "nothanks", "bye", "goodbye"
    };
    for (std::string_view c : kExactClosings) {
        if (norm == c) return true;
    }
    return false;
}

void FollowupEngine::ClearSession() {
    for (auto& slot : ring_) {
        slot = TurnMemorySlot{};
    }
    ring_head_ = 0;
    ring_count_ = 0;
    active_facts_turn_gen_ = 0;
    active_turn_facts_count_ = 0;
}

void FollowupEngine::RecordToolResult(uint64_t turn_generation,
                                      std::string_view tool_id,
                                      std::string_view args_json,
                                      std::string_view result_json) {
    if (tool_id.empty()) {
        return;
    }
    if (turn_generation != active_facts_turn_gen_) {
        active_facts_turn_gen_ = turn_generation;
        active_turn_facts_count_ = 0;
    }
    FollowupFacts facts = ExtractFollowupFacts(tool_id, args_json, result_json);
    if (active_turn_facts_count_ < kMaxFactsPerTurn) {
        active_turn_facts_[active_turn_facts_count_++] = std::move(facts);
    } else {
        active_turn_facts_[kMaxFactsPerTurn - 1] = std::move(facts);
    }
}

void FollowupEngine::RecordInteraction(std::string_view item_id, FollowupInteractionEvent event) {
    if (item_id.empty()) return;
    for (size_t i = 0; i < ring_count_; ++i) {
        const size_t idx = (ring_head_ + kMemoryWindow - 1 - i) % kMemoryWindow;
        auto& slot = ring_[idx];
        if (!slot.occupied) continue;
        for (size_t k = 0; k < slot.shown_count; ++k) {
            if (slot.shown_items[k].id == item_id) {
                if (event == FollowupInteractionEvent::Clicked) {
                    slot.shown_items[k].clicked = true;
                    slot.any_clicked = true;
                } else if (event == FollowupInteractionEvent::Completed) {
                    slot.shown_items[k].completed = true;
                }
                return;
            }
        }
    }
}

void FollowupEngine::MarkPreviousClickedAsCompleted(bool current_turn_had_failure) {
    if (ring_count_ == 0 || current_turn_had_failure) {
        return;
    }
    const size_t prev_idx = (ring_head_ + kMemoryWindow - 1) % kMemoryWindow;
    auto& prev = ring_[prev_idx];
    if (!prev.occupied) return;
    for (size_t k = 0; k < prev.shown_count; ++k) {
        if (prev.shown_items[k].clicked) {
            prev.shown_items[k].completed = true;
        }
    }
}

bool FollowupEngine::WasCompletedUnchanged(std::string_view intent,
                                           std::string_view target_key,
                                           std::string_view current_fingerprint) const {
    if (intent.empty()) return false;
    for (size_t i = 0; i < ring_count_; ++i) {
        const size_t idx = (ring_head_ + kMemoryWindow - 1 - i) % kMemoryWindow;
        const auto& slot = ring_[idx];
        if (!slot.occupied) continue;
        // Also check inferred direct user intent
        if (!slot.inferred_user_intent.empty() && slot.inferred_user_intent == intent &&
            !slot.had_tool_failure &&
            (current_fingerprint.empty() || slot.facts_fingerprint == current_fingerprint)) {
            return true;
        }
        for (size_t k = 0; k < slot.shown_count; ++k) {
            const auto& rec = slot.shown_items[k];
            if (rec.completed && rec.canonical_intent == intent &&
                (target_key.empty() || rec.target_key.empty() || rec.target_key == target_key)) {
                // If business facts changed since completion (e.g., network quality changed), allow re-suggesting!
                if (!current_fingerprint.empty() && !rec.facts_fingerprint.empty() &&
                    rec.facts_fingerprint != current_fingerprint) {
                    return false;
                }
                return true;
            }
        }
    }
    return false;
}

bool FollowupEngine::WasClickedInLastTurn(std::string_view intent,
                                          std::string_view target_key) const {
    if (ring_count_ == 0 || intent.empty()) return false;
    const size_t prev_idx = (ring_head_ + kMemoryWindow - 1) % kMemoryWindow;
    const auto& slot = ring_[prev_idx];
    if (!slot.occupied) return false;
    for (size_t k = 0; k < slot.shown_count; ++k) {
        const auto& rec = slot.shown_items[k];
        if (rec.clicked && rec.canonical_intent == intent &&
            (target_key.empty() || rec.target_key.empty() || rec.target_key == target_key)) {
            return true;
        }
    }
    return false;
}

bool FollowupEngine::MatchesRecentUserPrompt(std::string_view normalized_prompt) const {
    if (normalized_prompt.empty()) return false;
    for (size_t i = 0; i < ring_count_; ++i) {
        const size_t idx = (ring_head_ + kMemoryWindow - 1 - i) % kMemoryWindow;
        const auto& slot = ring_[idx];
        if (slot.occupied && slot.normalized_user_prompt == normalized_prompt) {
            return true;
        }
    }
    return false;
}

int FollowupEngine::CountIgnoredShows(std::string_view intent) const {
    if (intent.empty()) return 0;
    int ignored = 0;
    for (size_t i = 0; i < ring_count_; ++i) {
        const size_t idx = (ring_head_ + kMemoryWindow - 1 - i) % kMemoryWindow;
        const auto& slot = ring_[idx];
        if (!slot.occupied) continue;
        for (size_t k = 0; k < slot.shown_count; ++k) {
            if (slot.shown_items[k].canonical_intent == intent && !slot.shown_items[k].clicked) {
                ++ignored;
            }
        }
    }
    return ignored;
}

bool FollowupEngine::ShouldSuppressRoutineDueToFatigue() const {
    int consecutive_ignored_turns = 0;
    for (size_t i = 0; i < ring_count_; ++i) {
        const size_t idx = (ring_head_ + kMemoryWindow - 1 - i) % kMemoryWindow;
        const auto& slot = ring_[idx];
        if (!slot.occupied || slot.shown_count == 0) continue;
        if (slot.any_clicked) {
            break;
        }
        ++consecutive_ignored_turns;
        if (consecutive_ignored_turns >= 3) {
            return true;
        }
    }
    return false;
}

bool FollowupEngine::HasCompletedIntentForSource(std::string_view intent,
                                                 std::string_view target_key) const {
    for (size_t i = 0; i < ring_count_; ++i) {
        const size_t idx = (ring_head_ + kMemoryWindow - 1 - i) % kMemoryWindow;
        const auto& slot = ring_[idx];
        if (!slot.occupied || slot.had_tool_failure) continue;
        if (slot.inferred_user_intent == intent) return true;
        for (size_t k = 0; k < slot.shown_count; ++k) {
            const auto& rec = slot.shown_items[k];
            if ((rec.completed || rec.clicked) && rec.canonical_intent == intent &&
                (target_key.empty() || rec.target_key.empty() || rec.target_key == target_key)) {
                return true;
            }
        }
    }
    return false;
}

std::vector<FollowupDescriptor> FollowupEngine::Evaluate(const FollowupEvaluateRequest& req,
                                                         const MeetingToolFilter& filter) {
    // Assemble facts for this turn
    std::vector<FollowupFacts> turn_facts;
    if (req.stamp.turn_generation == active_facts_turn_gen_) {
        for (size_t i = 0; i < active_turn_facts_count_; ++i) {
            turn_facts.push_back(active_turn_facts_[i]);
        }
    }
    for (const auto& ef : req.explicit_facts) {
        turn_facts.push_back(ef);
    }

    bool had_failure = false;
    for (const auto& f : turn_facts) {
        if (f.outcome == FollowupFacts::Outcome::Failed ||
            f.outcome == FollowupFacts::Outcome::Denied ||
            f.outcome == FollowupFacts::Outcome::NotLoaded) {
            had_failure = true;
            break;
        }
    }

    // Complete previous turn's clicked suggestion if current turn succeeded
    MarkPreviousClickedAsCompleted(had_failure);

    const std::string norm_user_prompt = NormalizePromptForMatch(req.user_prompt);
    const std::string inferred_user_intent = InferIntentFromUserPrompt(req.user_prompt);
    const std::string facts_fp = BuildFactsFingerprint(turn_facts);

    auto commitTurnToMemory = [&](const std::vector<FollowupDescriptor>& final_out) {
        TurnMemorySlot slot;
        slot.occupied = true;
        slot.turn_generation = req.stamp.turn_generation;
        slot.normalized_user_prompt = norm_user_prompt;
        slot.inferred_user_intent = inferred_user_intent;
        slot.facts_fingerprint = facts_fp;
        slot.had_tool_failure = had_failure;
        slot.shown_count = (std::min)(final_out.size(), kMaxOutputSuggestions);
        for (size_t i = 0; i < slot.shown_count; ++i) {
            slot.shown_items[i].id = final_out[i].id;
            slot.shown_items[i].canonical_intent = final_out[i].canonical_intent;
            slot.shown_items[i].target_key = final_out[i].target_key;
            slot.shown_items[i].normalized_prompt = NormalizePromptForMatch(final_out[i].prompt);
            slot.shown_items[i].facts_fingerprint = facts_fp;
        }
        ring_[ring_head_] = std::move(slot);
        ring_head_ = (ring_head_ + 1) % kMemoryWindow;
        if (ring_count_ < kMemoryWindow) {
            ++ring_count_;
        }
    };

    // Pending structured confirmation card always takes priority -> show 0 follow-up suggestions.
    if (req.has_pending_confirmation) {
        commitTurnToMemory({});
        return {};
    }

    // Empty assistant response -> 0 suggestions.
    if (TrimWhitespace(req.assistant_content).empty()) {
        commitTurnToMemory({});
        return {};
    }

    // Respect closing/grateful user utterance -> always 0 suggestions.
    if (IsClosingUtterance(req.user_prompt)) {
        commitTurnToMemory({});
        return {};
    }

    // Detect direct plain-text confirmation questions BEFORE respecting ExplicitEmpty,
    // so confirmation buttons are never dropped when the model emits {"suggestions":[]}.
    const bool is_direct_confirmation =
        filter.writes_enabled &&
        !req.has_pending_confirmation &&
        LooksLikeDirectConfirmationQuestion(req.assistant_content);

    // Respect explicit empty array {"suggestions":[]} returned by model -> 0 suggestions
    // (unless tool failed or assistant asked a direct confirmation question).
    if (req.model_parse.status == FollowupParseStatus::ExplicitEmpty &&
        !had_failure && !is_direct_confirmation) {
        commitTurnToMemory({});
        return {};
    }

    std::vector<ScoredCandidate> pool;
    size_t seq = 0;
    auto pushRule = [&](int tier,
                        std::string intent,
                        std::string target_key,
                        FollowupCategory cat,
                        FollowupSubmitMode submit_mode,
                        FollowupEffect effect,
                        std::string template_id,
                        std::string template_arg,
                        std::string tool_id,
                        std::string context_source,
                        bool primary = false) {
        FollowupDescriptor d;
        d.canonical_intent = std::move(intent);
        d.target_key = std::move(target_key);
        d.category = cat;
        d.submit_mode = submit_mode;
        d.effect = effect;
        d.origin = FollowupOrigin::RuleTemplate;
        d.primary = primary;
        d.template_id = std::move(template_id);
        d.template_arg = std::move(template_arg);
        d.target_tool_id = std::move(tool_id);
        d.context_source = std::move(context_source);
        d.stamp = req.stamp;
        pool.push_back({std::move(d), tier, seq++});
    };

    // Special high-priority confirmation controls in Agent mode.
    if (is_direct_confirmation) {
        std::vector<FollowupDescriptor> confirm_items;
        if (req.model_parse.status == FollowupParseStatus::ValidList) {
            for (const auto& mc : req.model_parse.candidates) {
                if (confirm_items.size() >= kMaxOutputSuggestions) {
                    break;
                }
                FollowupDescriptor d;
                d.canonical_intent = mc.intent.empty() ? NormalizePromptForMatch(mc.label) : mc.intent;
                d.target_key = mc.context_source.empty() ? "" : ("source:" + mc.context_source);
                d.category = ParseCategory(mc.category);
                d.submit_mode = ParseSubmitMode(mc.submit_mode);
                d.effect = FollowupEffect::Read;
                d.origin = FollowupOrigin::ModelSemantic;
                d.label = mc.label;
                d.prompt = mc.prompt;
                d.target_tool_id = mc.target_tool;
                d.context_source = mc.context_source;
                d.stamp = req.stamp;
                if (!CheckPermissionsAndSetEffect(d, filter)) {
                    continue;
                }
                const std::string norm_p = NormalizePromptForMatch(d.prompt);
                if (!norm_p.empty() && (norm_p == norm_user_prompt || MatchesRecentUserPrompt(norm_p))) {
                    continue;
                }
                bool dup = false;
                for (const auto& ex : confirm_items) {
                    if (!d.canonical_intent.empty() && ex.canonical_intent == d.canonical_intent) {
                        dup = true;
                        break;
                    }
                    if (!d.label.empty() && !ex.label.empty() &&
                        BigramDiceSimilarity(d.label, ex.label) >= 0.72 &&
                        BigramDiceSimilarity(d.prompt, ex.prompt) >= 0.72) {
                        dup = true;
                        break;
                    }
                }
                if (dup) {
                    continue;
                }
                confirm_items.push_back(std::move(d));
            }
        }

        if (!confirm_items.empty()) {
            size_t primary_idx = 0;
            for (size_t i = 0; i < confirm_items.size(); ++i) {
                if (confirm_items[i].submit_mode != FollowupSubmitMode::Prefill) {
                    primary_idx = i;
                    break;
                }
            }
            confirm_items[primary_idx].primary = true;
            if (confirm_items[primary_idx].submit_mode == FollowupSubmitMode::Send) {
                confirm_items[primary_idx].submit_mode = FollowupSubmitMode::ContinueTurn;
                confirm_items[primary_idx].effect = FollowupEffect::ConfirmContinue;
            }
            bool has_prefill = false;
            for (const auto& item : confirm_items) {
                if (item.submit_mode == FollowupSubmitMode::Prefill) {
                    has_prefill = true;
                    break;
                }
            }
            if (!has_prefill && confirm_items.size() < kMaxOutputSuggestions) {
                FollowupDescriptor modify_item;
                modify_item.canonical_intent = "modify_action_details";
                modify_item.target_key = "turn:" + std::to_string(req.stamp.turn_generation);
                modify_item.category = FollowupCategory::Transform;
                modify_item.submit_mode = FollowupSubmitMode::Prefill;
                modify_item.effect = FollowupEffect::Read;
                modify_item.origin = FollowupOrigin::RuleTemplate;
                modify_item.primary = false;
                modify_item.template_id = "tpl_continue_modify_details";
                modify_item.stamp = req.stamp;
                confirm_items.push_back(std::move(modify_item));
            }
            for (auto& item : confirm_items) {
                item.id = "fu_" + std::to_string(++item_seq_);
            }
            commitTurnToMemory(confirm_items);
            return confirm_items;
        }

        std::vector<FollowupDescriptor> confirm_pair;
        FollowupDescriptor c1;
        c1.id = "fu_" + std::to_string(++item_seq_);
        c1.canonical_intent = "confirm_continue_action";
        c1.target_key = "turn:" + std::to_string(req.stamp.turn_generation);
        c1.category = FollowupCategory::Advance;
        c1.submit_mode = FollowupSubmitMode::ContinueTurn;
        c1.effect = FollowupEffect::ConfirmContinue;
        c1.origin = FollowupOrigin::RuleTemplate;
        c1.primary = true;
        c1.template_id = "tpl_continue_confirm";
        c1.stamp = req.stamp;

        FollowupDescriptor c2;
        c2.id = "fu_" + std::to_string(++item_seq_);
        c2.canonical_intent = "modify_action_details";
        c2.target_key = c1.target_key;
        c2.category = FollowupCategory::Transform;
        c2.submit_mode = FollowupSubmitMode::Prefill;
        c2.effect = FollowupEffect::Read;
        c2.origin = FollowupOrigin::RuleTemplate;
        c2.primary = false;
        c2.template_id = "tpl_continue_modify_details";
        c2.stamp = req.stamp;

        confirm_pair.push_back(std::move(c1));
        confirm_pair.push_back(std::move(c2));
        commitTurnToMemory(confirm_pair);
        return confirm_pair;
    }

    // Tier 0: Recovery suggestions when a tool failed / denied / truncated.
    for (const auto& f : turn_facts) {
        if (f.outcome == FollowupFacts::Outcome::Failed || f.outcome == FollowupFacts::Outcome::NotLoaded) {
            pushRule(0, "retry_" + f.tool_id, "tool:" + f.tool_id,
                     FollowupCategory::Recover, FollowupSubmitMode::Send, FollowupEffect::Read,
                     "tpl_recover_retry_tool", f.tool_id, f.tool_id, "");
        } else if (f.outcome == FollowupFacts::Outcome::Denied && f.block_code == "e2ee_authorization_required") {
            pushRule(0, "explain_e2ee_authorization", "e2ee",
                     FollowupCategory::Recover, FollowupSubmitMode::Send, FollowupEffect::Read,
                     "tpl_recover_e2ee_help", "", "", "");
        } else if (f.source == FollowupFacts::Source::Schedule && f.truncated) {
            pushRule(0, "load_more_schedule", "source:schedule",
                     FollowupCategory::Recover, FollowupSubmitMode::Send, FollowupEffect::Read,
                     "tpl_recover_load_more_schedule", "", "list_scheduled_meetings", "schedule");
        }
    }

    // Tier 1: Model semantic candidates (preserving model order).
    if (req.model_parse.status == FollowupParseStatus::ValidList) {
        for (const auto& mc : req.model_parse.candidates) {
            FollowupDescriptor d;
            d.canonical_intent = mc.intent.empty() ? NormalizePromptForMatch(mc.label) : mc.intent;
            d.target_key = mc.context_source.empty() ? "" : ("source:" + mc.context_source);
            d.category = ParseCategory(mc.category);
            d.submit_mode = ParseSubmitMode(mc.submit_mode);
            d.effect = FollowupEffect::Read; // Authoritatively set by CheckPermissionsAndSetEffect
            d.origin = FollowupOrigin::ModelSemantic;
            d.label = mc.label;
            d.prompt = mc.prompt;
            d.target_tool_id = mc.target_tool;
            d.context_source = mc.context_source;
            d.stamp = req.stamp;
            pool.push_back({std::move(d), 1, seq++});
        }
    }

    // Tier 2 & Tier 3: Structured FollowupFacts-driven local rules (no unrelated fallback!).
    const bool already_extracted_actions =
        inferred_user_intent == "extract_action_items" ||
        HasCompletedIntentForSource("extract_action_items", "");

    for (const auto& f : turn_facts) {
        if (f.source == FollowupFacts::Source::Schedule) {
            if (f.outcome == FollowupFacts::Outcome::Ok && f.conflict_count > 0) {
                pushRule(2, "inspect_schedule_conflict", "source:schedule",
                         FollowupCategory::Understand, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_schedule_view_conflicts", std::to_string(f.conflict_count),
                         "list_scheduled_meetings", "schedule");
                pushRule(2, "find_free_slot", "source:schedule",
                         FollowupCategory::Transform, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_schedule_find_free_slot", "", "list_scheduled_meetings", "schedule");
                pushRule(2, "draft_reschedule_notice", "source:schedule",
                         FollowupCategory::Advance, FollowupSubmitMode::Prefill, FollowupEffect::Read,
                         "tpl_schedule_draft_reschedule", "", "", "schedule");
            } else if (f.outcome == FollowupFacts::Outcome::Empty) {
                pushRule(2, "schedule_new_meeting", "source:schedule",
                         FollowupCategory::Advance, FollowupSubmitMode::Prefill, FollowupEffect::WriteProposal,
                         "tpl_schedule_book_meeting", "", "schedule_meeting", "schedule");
                pushRule(2, "view_week_schedule", "source:schedule",
                         FollowupCategory::Understand, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_schedule_view_week", "", "list_scheduled_meetings", "schedule");
                pushRule(2, "check_tomorrow_after_schedule", "source:schedule",
                         FollowupCategory::Transform, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_schedule_check_after_tomorrow", "", "list_scheduled_meetings", "schedule");
            } else if (f.outcome == FollowupFacts::Outcome::Ok && f.data_available) {
                pushRule(3, "summarize_schedule_priorities", "source:schedule",
                         FollowupCategory::Transform, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_schedule_summarize_priorities", "", "", "schedule");
                pushRule(3, "find_free_slot", "source:schedule",
                         FollowupCategory::Understand, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_schedule_find_free_slot", "", "list_scheduled_meetings", "schedule");
            }
        } else if (f.source == FollowupFacts::Source::Telemetry && f.outcome == FollowupFacts::Outcome::Ok) {
            if (IsTelemetryDegraded(f)) {
                pushRule(2, "mitigate_network_issue", "source:telemetry",
                         FollowupCategory::Understand, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_net_mitigate_loss", "", "", "telemetry");
                pushRule(2, "check_av_settings", "source:preferences",
                         FollowupCategory::Advance, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_net_check_av_settings", "", "get_client_preferences", "preferences");
                pushRule(2, "recheck_telemetry", "source:telemetry",
                         FollowupCategory::Recover, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_net_recheck_telemetry", "", "get_telemetry_snapshot", "telemetry");
            } else if (f.data_available) {
                pushRule(3, "check_participants_media", "source:participants",
                         FollowupCategory::Understand, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_net_check_participants_media", "", "list_participants", "participants");
                pushRule(3, "explain_telemetry_metrics", "source:telemetry",
                         FollowupCategory::Transform, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_net_explain_metrics", "", "", "telemetry");
            }
        } else if (f.source == FollowupFacts::Source::Transcript && f.outcome == FollowupFacts::Outcome::Ok && f.data_available) {
            if (!already_extracted_actions) {
                pushRule(2, "extract_action_items", "source:transcript",
                         FollowupCategory::Transform, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_transcript_extract_actions", "", "", "transcript");
                pushRule(2, "group_tasks_by_owner", "source:transcript",
                         FollowupCategory::Advance, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_transcript_group_by_owner", "", "", "transcript");
                pushRule(2, "extract_open_questions", "source:transcript",
                         FollowupCategory::Understand, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_transcript_open_questions", "", "", "transcript");
            } else {
                pushRule(2, "prioritize_tasks", "source:transcript",
                         FollowupCategory::Transform, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_tasks_prioritize", "", "", "transcript");
                pushRule(2, "organize_deadlines", "source:transcript",
                         FollowupCategory::Understand, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_tasks_deadlines", "", "", "transcript");
                pushRule(2, "draft_followup_notice", "source:transcript",
                         FollowupCategory::Advance, FollowupSubmitMode::Prefill, FollowupEffect::Read,
                         "tpl_tasks_draft_notice", "", "", "transcript");
            }
        } else if (f.source == FollowupFacts::Source::Chat && f.outcome == FollowupFacts::Outcome::Ok && f.data_available) {
            if (!already_extracted_actions) {
                pushRule(2, "extract_action_items", "source:chat",
                         FollowupCategory::Transform, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_chat_extract_actions", "", "", "chat");
                pushRule(2, "extract_open_questions", "source:chat",
                         FollowupCategory::Understand, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_chat_unresolved_questions", "", "", "chat");
            } else {
                pushRule(2, "group_tasks_by_owner", "source:chat",
                         FollowupCategory::Transform, FollowupSubmitMode::Send, FollowupEffect::Read,
                         "tpl_tasks_group_by_owner", "", "", "chat");
                pushRule(2, "draft_followup_notice", "source:chat",
                         FollowupCategory::Advance, FollowupSubmitMode::Prefill, FollowupEffect::Read,
                         "tpl_tasks_draft_notice", "", "", "chat");
            }
        } else if (f.source == FollowupFacts::Source::Preferences && f.outcome == FollowupFacts::Outcome::Ok) {
            pushRule(3, "explain_preference_options", "source:preferences",
                     FollowupCategory::Understand, FollowupSubmitMode::Send, FollowupEffect::Read,
                     "tpl_prefs_explain_options", "", "", "preferences");
            pushRule(3, "adjust_client_preferences", "source:preferences",
                     FollowupCategory::Advance, FollowupSubmitMode::Prefill, FollowupEffect::WriteProposal,
                     "tpl_prefs_adjust_join_media", "", "update_client_preferences", "preferences");
        } else if (f.source == FollowupFacts::Source::Participants && f.outcome == FollowupFacts::Outcome::Ok && f.data_available) {
            pushRule(3, "diagnose_network", "source:telemetry",
                     FollowupCategory::Understand, FollowupSubmitMode::Send, FollowupEffect::Read,
                     "tpl_participants_diagnose_av", "", "get_telemetry_snapshot", "telemetry");
            pushRule(3, "summarize_chat", "source:chat",
                     FollowupCategory::Transform, FollowupSubmitMode::Send, FollowupEffect::Read,
                     "tpl_participants_summarize_chat", "", "get_recent_chat", "chat");
        }
    }

    // Progression when user explicitly asked to extract action items in a follow-up turn without re-calling tools.
    if (turn_facts.empty() && req.model_parse.status != FollowupParseStatus::ValidList &&
        inferred_user_intent == "extract_action_items" &&
        (HasCompletedIntentForSource("summarize_transcript", "") ||
         HasCompletedIntentForSource("extract_action_items", "") ||
         ring_count_ > 0)) {
        pushRule(3, "prioritize_tasks", "",
                 FollowupCategory::Transform, FollowupSubmitMode::Send, FollowupEffect::Read,
                 "tpl_tasks_prioritize", "", "", "");
        pushRule(3, "organize_deadlines", "",
                 FollowupCategory::Understand, FollowupSubmitMode::Send, FollowupEffect::Read,
                 "tpl_tasks_deadlines", "", "", "");
        pushRule(3, "draft_followup_notice", "",
                 FollowupCategory::Advance, FollowupSubmitMode::Prefill, FollowupEffect::Read,
                 "tpl_tasks_draft_notice", "", "", "");
    }

    const bool suppress_routine = ShouldSuppressRoutineDueToFatigue();

    // Filter by permissions, memory deduplication, and apply fatigue demotion
    std::vector<ScoredCandidate> valid_pool;
    valid_pool.reserve(pool.size());
    for (auto& sc : pool) {
        if (!CheckPermissionsAndSetEffect(sc.desc, filter)) {
            continue;
        }
        if (IsStaleCrossTopicModelCandidate(sc.desc, turn_facts, req.user_prompt, req.assistant_content)) {
            continue;
        }
        const std::string norm_p = NormalizePromptForMatch(sc.desc.prompt);
        if (!norm_p.empty() && (norm_p == norm_user_prompt || MatchesRecentUserPrompt(norm_p))) {
            continue;
        }
        if (sc.tier > 0) {
            if (WasClickedInLastTurn(sc.desc.canonical_intent, sc.desc.target_key)) {
                continue;
            }
            if (WasCompletedUnchanged(sc.desc.canonical_intent, sc.desc.target_key, facts_fp)) {
                continue;
            }
        }
        int effective_tier = sc.tier;
        if (effective_tier > 0) {
            const int ignored_shows = CountIgnoredShows(sc.desc.canonical_intent);
            if (ignored_shows >= 2) {
                ++effective_tier;
                if (effective_tier > 3) {
                    continue;
                }
            }
        }
        if (suppress_routine && effective_tier >= 2) {
            continue;
        }
        sc.tier = effective_tier;
        valid_pool.push_back(std::move(sc));
    }

    std::stable_sort(valid_pool.begin(), valid_pool.end(),
                     [](const ScoredCandidate& a, const ScoredCandidate& b) {
                         if (a.tier != b.tier) return a.tier < b.tier;
                         return a.original_order < b.original_order;
                     });

    // Select up to 3 suggestions enforcing unique canonical_intent, high-similarity guard, and category <= 1.
    std::vector<FollowupDescriptor> selected;
    selected.reserve(kMaxOutputSuggestions);
    std::array<bool, 4> used_category{false, false, false, false};

    for (auto& sc : valid_pool) {
        if (selected.size() >= kMaxOutputSuggestions) break;
        const int cat_idx = static_cast<int>(sc.desc.category);
        if (cat_idx >= 0 && cat_idx < 4 && used_category[static_cast<size_t>(cat_idx)]) {
            continue;
        }
        bool dup = false;
        for (const auto& ex : selected) {
            if (!sc.desc.canonical_intent.empty() && ex.canonical_intent == sc.desc.canonical_intent) {
                dup = true;
                break;
            }
            if (!sc.desc.label.empty() && !ex.label.empty() &&
                BigramDiceSimilarity(sc.desc.label, ex.label) >= 0.72 &&
                BigramDiceSimilarity(sc.desc.prompt, ex.prompt) >= 0.72) {
                dup = true;
                break;
            }
        }
        if (dup) continue;

        if (cat_idx >= 0 && cat_idx < 4) {
            used_category[static_cast<size_t>(cat_idx)] = true;
        }
        sc.desc.id = "fu_" + std::to_string(++item_seq_);
        selected.push_back(std::move(sc.desc));
    }

    commitTurnToMemory(selected);
    return selected;
}

bool FollowupEngine::ValidateClick(const FollowupClickValidationRequest& req,
                                   const MeetingToolFilter& live_filter) const {
    if (!(req.item_stamp == req.current_stamp)) {
        return false;
    }
    FollowupDescriptor probe;
    probe.canonical_intent = req.canonical_intent;
    probe.target_tool_id = req.target_tool_id;
    probe.required_args_json = req.required_args_json;
    probe.context_source = req.context_source;
    probe.effect = req.effect;
    return CheckPermissionsAndSetEffect(probe, live_filter);
}

std::string FollowupEngine::EvaluateJson(std::string_view request_json,
                                         const MeetingToolFilter& filter) {
    const json root = json::parse(request_json, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        return "[]";
    }

    FollowupEvaluateRequest req;
    req.user_prompt = ReadStr(root, {"userPrompt", "user_prompt"});
    req.assistant_content = ReadStr(root, {"assistantContent", "assistant_content"});
    ReadBool(root, {"hasPendingConfirmation", "has_pending_confirmation"}, req.has_pending_confirmation);

    int64_t parse_status = 0;
    ReadInt64(root, {"modelParseStatus", "model_parse_status"}, parse_status);
    const std::string raw_model_json = ReadStr(root, {"modelRawJson", "model_raw_json"});
    if (parse_status == static_cast<int64_t>(FollowupParseStatus::ValidList) && !raw_model_json.empty()) {
        req.model_parse = ParseFollowupPayloadJson(raw_model_json);
    } else if (parse_status == static_cast<int64_t>(FollowupParseStatus::ExplicitEmpty)) {
        req.model_parse.status = FollowupParseStatus::ExplicitEmpty;
    } else if (parse_status == static_cast<int64_t>(FollowupParseStatus::MalformedOrOverflow)) {
        req.model_parse.status = FollowupParseStatus::MalformedOrOverflow;
    } else {
        req.model_parse.status = FollowupParseStatus::Absent;
    }

    if (const json* st = FindKey(root, {"stamp"}); st && st->is_object()) {
        req.stamp = ParseStamp(*st);
    }

    const std::vector<FollowupDescriptor> res = Evaluate(req, filter);
    json out = json::array();
    for (const auto& d : res) {
        out.push_back(json{
            {"id", d.id},
            {"intent", d.canonical_intent},
            {"targetKey", d.target_key},
            {"category", static_cast<int32_t>(d.category)},
            {"submitMode", static_cast<int32_t>(d.submit_mode)},
            {"effect", static_cast<int32_t>(d.effect)},
            {"origin", static_cast<int32_t>(d.origin)},
            {"primary", d.primary},
            {"templateId", d.template_id},
            {"templateArg", d.template_arg},
            {"label", d.label},
            {"prompt", d.prompt},
            {"targetToolId", d.target_tool_id},
            {"requiredArgsJson", d.required_args_json},
            {"contextSource", d.context_source},
            {"stamp", SerializeStamp(d.stamp)},
        });
    }
    return out.dump();
}

bool FollowupEngine::ValidateClickJson(std::string_view click_json,
                                       const MeetingToolFilter& live_filter) const {
    const json root = json::parse(click_json, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        return false;
    }
    FollowupClickValidationRequest req;
    if (const json* ist = FindKey(root, {"itemStamp", "item_stamp"}); ist && ist->is_object()) {
        req.item_stamp = ParseStamp(*ist);
    }
    if (const json* cst = FindKey(root, {"currentStamp", "current_stamp"}); cst && cst->is_object()) {
        req.current_stamp = ParseStamp(*cst);
    }
    req.target_tool_id = ReadStr(root, {"targetToolId", "target_tool_id"});
    req.required_args_json = ReadStr(root, {"requiredArgsJson", "required_args_json"});
    req.context_source = ReadStr(root, {"contextSource", "context_source"});
    req.canonical_intent = ReadStr(root, {"intent", "canonicalIntent", "canonical_intent"});
    int64_t eff = 0;
    if (ReadInt64(root, {"effect"}, eff)) {
        req.effect = static_cast<FollowupEffect>(eff);
    }
    return ValidateClick(req, live_filter);
}

} // namespace cohavora::agent_core
