// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/agent_core/followup_stream_filter.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>

namespace cohavora::agent_core {
namespace {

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

std::string StripOptionalCodeFence(std::string_view sv) {
    std::string s = TrimWhitespace(sv);
    if (s.size() >= 6 && (s.rfind("```", 0) == 0 || s.rfind("~~~", 0) == 0)) {
        const std::string fence = s.substr(0, 3);
        const size_t first_nl = s.find('\n');
        if (first_nl != std::string::npos) {
            const size_t close_pos = s.rfind(fence);
            if (close_pos != std::string::npos && close_pos > first_nl) {
                return TrimWhitespace(std::string_view(s).substr(first_nl + 1, close_pos - first_nl - 1));
            }
        }
    }
    return s;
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

std::string ReadStringField(const nlohmann::json& obj, std::initializer_list<const char*> keys) {
    if (!obj.is_object()) {
        return {};
    }
    for (const char* k : keys) {
        auto it = obj.find(k);
        if (it != obj.end() && it->is_string()) {
            return TrimWhitespace(it->get<std::string>());
        }
    }
    return {};
}

std::string ToLowerAscii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (unsigned char c : sv) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

} // namespace

std::string BuildFollowupProtocolSystemPrompt() {
    return "[Follow-up Suggestions Protocol]\n"
           "Never output <cohavora_followups> when invoking tools or inside code blocks.\n"
           "At the very end of a final user-facing answer, append:\n"
           "<cohavora_followups>{\"suggestions\":[{\"intent\":\"snake_case\",\"category\":\"understand|transform|advance|recover\",\"label\":\"short button label\",\"prompt\":\"full next question\",\"submit_mode\":\"send|prefill\"}]}</cohavora_followups>\n"
           "Rules: 0 to 3 items in the configured [Response Language] (the application language setting, unless the user explicitly requested another language); keep label concise (<=14 CJK chars or <=5 English words); use submit_mode=\"prefill\" when user must fill missing details; prefer canonical intents when fitting (extract_action_items, group_tasks_by_owner, prioritize_tasks, extract_open_questions, draft_followup_notice, inspect_schedule_conflict, find_free_slot, schedule_new_meeting, view_week_schedule, mitigate_network_issue, check_av_devices, recheck_telemetry, compare_details, summarize_table).\n"
           "When asking the user to confirm a proposed action or choose between concrete alternatives (e.g. a rescheduled time vs starting an instant meeting), ALWAYS emit each concrete option as a clickable suggestion with submit_mode=\"send\" and a clear self-contained confirmation prompt so confirmation buttons appear.\n"
           "If the user says thanks/acknowledged/goodbye or no high-value next step exists, output <cohavora_followups>{\"suggestions\":[]}</cohavora_followups>.";
}

FollowupParseResult ParseFollowupPayloadJson(std::string_view raw_json) {
    FollowupParseResult out;
    const std::string cleaned = StripOptionalCodeFence(raw_json);
    if (cleaned.empty() || cleaned.size() > kMaxFollowupPayloadBytes) {
        out.status = FollowupParseStatus::MalformedOrOverflow;
        return out;
    }

    const nlohmann::json parsed = nlohmann::json::parse(cleaned, nullptr, false);
    if (parsed.is_discarded()) {
        out.status = FollowupParseStatus::MalformedOrOverflow;
        return out;
    }

    const nlohmann::json* arr = nullptr;
    if (parsed.is_array()) {
        arr = &parsed;
    } else if (parsed.is_object()) {
        auto it = parsed.find("suggestions");
        if (it != parsed.end() && it->is_array()) {
            arr = &(*it);
        }
    }

    if (!arr) {
        out.status = FollowupParseStatus::MalformedOrOverflow;
        return out;
    }

    if (arr->empty()) {
        out.status = FollowupParseStatus::ExplicitEmpty;
        out.raw_json = cleaned;
        return out;
    }

    constexpr size_t kMaxRawCandidates = 6u;
    for (const auto& item : *arr) {
        if (!item.is_object()) {
            continue;
        }
        RawModelFollowupCandidate cand;
        cand.label = ReadStringField(item, {"label", "title"});
        cand.prompt = ReadStringField(item, {"prompt", "query"});
        cand.intent = ToLowerAscii(ReadStringField(item, {"intent"}));
        cand.category = ToLowerAscii(ReadStringField(item, {"category"}));
        cand.submit_mode = ToLowerAscii(ReadStringField(item, {"submit_mode", "submitMode"}));
        cand.target_tool = ToLowerAscii(ReadStringField(item, {"target_tool", "targetTool"}));
        cand.context_source = ToLowerAscii(ReadStringField(item, {"context_source", "contextSource"}));

        if (cand.label.empty() || cand.prompt.empty()) {
            continue;
        }
        if (CountUtf8Codepoints(cand.label) > kMaxFollowupLabelCodepoints ||
            cand.prompt.size() > kMaxFollowupPromptBytes) {
            continue;
        }
        out.candidates.push_back(std::move(cand));
        if (out.candidates.size() >= kMaxRawCandidates) {
            break;
        }
    }

    if (out.candidates.empty()) {
        out.status = FollowupParseStatus::MalformedOrOverflow;
        return out;
    }
    out.status = FollowupParseStatus::ValidList;
    out.raw_json = cleaned;
    return out;
}

void FollowupTagStreamFilter::Reset() {
    at_line_start_ = true;
    leading_spaces_ = 0;
    line_fence_char_ = '\0';
    line_fence_len_ = 0;
    line_fence_only_spaces_after_ = true;
    in_code_fence_ = false;
    active_fence_char_ = '\0';
    active_fence_len_ = 0;

    prefix_buf_.clear();
    in_tag_ = false;
    payload_buf_.clear();
    payload_overflowed_ = false;
    close_match_buf_.clear();

    has_valid_or_empty_block_ = false;
    saw_malformed_ = false;
    latest_result_ = FollowupParseResult{};
}

void FollowupTagStreamFilter::UpdateFenceStateOnCleanByte(char ch) {
    if (ch == '\r') {
        return;
    }
    if (ch == '\n') {
        if (line_fence_len_ >= 3) {
            if (!in_code_fence_) {
                in_code_fence_ = true;
                active_fence_char_ = line_fence_char_;
                active_fence_len_ = line_fence_len_;
            } else if (line_fence_char_ == active_fence_char_ &&
                       line_fence_len_ >= active_fence_len_ &&
                       line_fence_only_spaces_after_) {
                in_code_fence_ = false;
                active_fence_char_ = '\0';
                active_fence_len_ = 0;
            }
        }
        at_line_start_ = true;
        leading_spaces_ = 0;
        line_fence_char_ = '\0';
        line_fence_len_ = 0;
        line_fence_only_spaces_after_ = true;
        return;
    }

    if (at_line_start_) {
        if (line_fence_len_ == 0 && ch == ' ' && leading_spaces_ < 3) {
            ++leading_spaces_;
            return;
        }
        if ((ch == '`' || ch == '~') && (line_fence_char_ == '\0' || line_fence_char_ == ch)) {
            line_fence_char_ = ch;
            ++line_fence_len_;
            return;
        }
        // First character after fence run (or non-fence line start)
        at_line_start_ = false;
        if (line_fence_len_ >= 3) {
            if (!in_code_fence_) {
                // Opening backtick fence info string cannot contain backticks
                if (line_fence_char_ == '`' && ch == '`') {
                    line_fence_len_ = 0;
                    line_fence_char_ = '\0';
                }
            } else if (ch != ' ' && ch != '\t') {
                line_fence_only_spaces_after_ = false;
            }
        }
        return;
    }

    if (line_fence_len_ >= 3) {
        if (!in_code_fence_) {
            if (line_fence_char_ == '`' && ch == '`') {
                line_fence_len_ = 0;
                line_fence_char_ = '\0';
            }
        } else if (ch != ' ' && ch != '\t') {
            line_fence_only_spaces_after_ = false;
        }
    }
}

void FollowupTagStreamFilter::EmitCleanByte(char ch, std::string& out_clean_delta) {
    out_clean_delta.push_back(ch);
    UpdateFenceStateOnCleanByte(ch);
}

void FollowupTagStreamFilter::ProcessOutsideTagByte(char ch, std::string& out_clean_delta) {
    if (in_code_fence_) {
        if (!prefix_buf_.empty()) {
            for (char p : prefix_buf_) {
                EmitCleanByte(p, out_clean_delta);
            }
            prefix_buf_.clear();
        }
        EmitCleanByte(ch, out_clean_delta);
        return;
    }

    if (prefix_buf_.empty()) {
        if (ch == '<') {
            prefix_buf_.push_back('<');
        } else {
            EmitCleanByte(ch, out_clean_delta);
        }
        return;
    }

    const size_t idx = prefix_buf_.size();
    if (idx < kFollowupOpenTag.size() && ch == kFollowupOpenTag[idx]) {
        prefix_buf_.push_back(ch);
        if (prefix_buf_.size() == kFollowupOpenTag.size()) {
            prefix_buf_.clear();
            in_tag_ = true;
            payload_buf_.clear();
            payload_overflowed_ = false;
            close_match_buf_.clear();
        }
        return;
    }

    // Mismatch: flush held prefix as normal body text, then reprocess current byte.
    const std::string held = std::move(prefix_buf_);
    prefix_buf_.clear();
    for (char p : held) {
        EmitCleanByte(p, out_clean_delta);
    }
    if (ch == '<' && !in_code_fence_) {
        prefix_buf_.push_back('<');
    } else {
        EmitCleanByte(ch, out_clean_delta);
    }
}

void FollowupTagStreamFilter::AppendPayloadByte(char ch) {
    if (payload_overflowed_) {
        return;
    }
    if (payload_buf_.size() >= kMaxFollowupPayloadBytes) {
        payload_overflowed_ = true;
        payload_buf_.clear();
        return;
    }
    payload_buf_.push_back(ch);
}

void FollowupTagStreamFilter::FinalizeClosedTagBlock() {
    if (payload_overflowed_) {
        saw_malformed_ = true;
        payload_buf_.clear();
        payload_overflowed_ = false;
        return;
    }
    FollowupParseResult parsed = ParseFollowupPayloadJson(payload_buf_);
    payload_buf_.clear();
    payload_overflowed_ = false;
    if (parsed.status == FollowupParseStatus::ValidList ||
        parsed.status == FollowupParseStatus::ExplicitEmpty) {
        latest_result_ = std::move(parsed);
        has_valid_or_empty_block_ = true;
    } else {
        saw_malformed_ = true;
    }
}

void FollowupTagStreamFilter::ProcessInsideTagByte(char ch) {
    if (close_match_buf_.empty()) {
        if (ch == '<') {
            close_match_buf_.push_back('<');
        } else {
            AppendPayloadByte(ch);
        }
        return;
    }

    const size_t idx = close_match_buf_.size();
    if (idx < kFollowupCloseTag.size() && ch == kFollowupCloseTag[idx]) {
        close_match_buf_.push_back(ch);
        if (close_match_buf_.size() == kFollowupCloseTag.size()) {
            close_match_buf_.clear();
            in_tag_ = false;
            FinalizeClosedTagBlock();
        }
        return;
    }

    const std::string held = std::move(close_match_buf_);
    close_match_buf_.clear();
    for (char p : held) {
        AppendPayloadByte(p);
    }
    if (ch == '<') {
        close_match_buf_.push_back('<');
    } else {
        AppendPayloadByte(ch);
    }
}

void FollowupTagStreamFilter::Feed(std::string_view utf8_delta, std::string& out_clean_delta) {
    if (utf8_delta.empty()) {
        return;
    }
    out_clean_delta.reserve(out_clean_delta.size() + utf8_delta.size());
    for (char ch : utf8_delta) {
        if (in_tag_) {
            ProcessInsideTagByte(ch);
        } else {
            ProcessOutsideTagByte(ch, out_clean_delta);
        }
    }
}

void FollowupTagStreamFilter::Flush(std::string& out_clean_tail, FollowupParseResult& out_result) {
    if (!prefix_buf_.empty()) {
        // Drop truncated "<cohavora..." open tag prefixes (>=9 chars) so protocol remnants never leak.
        if (prefix_buf_.size() >= 9u) {
            saw_malformed_ = true;
        } else {
            for (char p : prefix_buf_) {
                EmitCleanByte(p, out_clean_tail);
            }
        }
        prefix_buf_.clear();
    }

    if (in_tag_) {
        // Truncated / canceled inside unclosed tag: discard payload buffer completely.
        in_tag_ = false;
        payload_buf_.clear();
        payload_overflowed_ = false;
        close_match_buf_.clear();
        saw_malformed_ = true;
    }

    if (has_valid_or_empty_block_) {
        out_result = latest_result_;
    } else if (saw_malformed_) {
        out_result = FollowupParseResult{};
        out_result.status = FollowupParseStatus::MalformedOrOverflow;
    } else {
        out_result = FollowupParseResult{};
        out_result.status = FollowupParseStatus::Absent;
    }
}

} // namespace cohavora::agent_core
