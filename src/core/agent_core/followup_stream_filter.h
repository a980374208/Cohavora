// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::agent_core {

inline constexpr std::string_view kFollowupOpenTag = "<cohavora_followups>";
inline constexpr std::string_view kFollowupCloseTag = "</cohavora_followups>";
inline constexpr size_t kMaxFollowupPayloadBytes = 4096u;
inline constexpr size_t kMaxFollowupLabelCodepoints = 64u;
inline constexpr size_t kMaxFollowupPromptBytes = 1000u;

enum class FollowupParseStatus : int32_t {
    Absent = 0,
    ValidList = 1,
    ExplicitEmpty = 2,
    MalformedOrOverflow = 3,
};

struct RawModelFollowupCandidate {
    std::string intent;
    std::string category;
    std::string label;
    std::string prompt;
    std::string submit_mode;
    std::string target_tool;
    std::string context_source;

    bool operator==(const RawModelFollowupCandidate& other) const = default;
};

struct FollowupParseResult {
    FollowupParseStatus status = FollowupParseStatus::Absent;
    std::vector<RawModelFollowupCandidate> candidates;
    std::string raw_json;
};

// Returns the concise system prompt protocol instructions for primary chat turns.
// Do NOT inject this into MeetingMinutesService, MeetingTranslatorService, or title generation.
std::string BuildFollowupProtocolSystemPrompt();

// Parses a previously extracted JSON payload string into a FollowupParseResult.
FollowupParseResult ParseFollowupPayloadJson(std::string_view raw_json);

// Stateful UTF-8 stream filter placed AFTER ThinkTagStreamFilter on primary chat text deltas.
// Intercepts <cohavora_followups>...</cohavora_followups> across chunk boundaries while:
// - Passing through occurrences inside Markdown ``` or ~~~ code fences verbatim;
// - Enforcing a 4 KB payload cap with zero leakage on overflow or unclosed truncation;
// - Preserving any trailing body text emitted after </cohavora_followups>.
class FollowupTagStreamFilter {
public:
    void Feed(std::string_view utf8_delta, std::string& out_clean_delta);
    void Flush(std::string& out_clean_tail, FollowupParseResult& out_result);
    void Reset();

private:
    void EmitCleanByte(char ch, std::string& out_clean_delta);
    void UpdateFenceStateOnCleanByte(char ch);
    void ProcessOutsideTagByte(char ch, std::string& out_clean_delta);
    void ProcessInsideTagByte(char ch);
    void AppendPayloadByte(char ch);
    void FinalizeClosedTagBlock();

    // Markdown fence tracker (updated strictly on emitted clean body bytes)
    bool at_line_start_ = true;
    int leading_spaces_ = 0;
    char line_fence_char_ = '\0';
    int line_fence_len_ = 0;
    bool line_fence_only_spaces_after_ = true;
    bool in_code_fence_ = false;
    char active_fence_char_ = '\0';
    int active_fence_len_ = 0;

    // Tag framing state
    std::string prefix_buf_;
    bool in_tag_ = false;
    std::string payload_buf_;
    bool payload_overflowed_ = false;
    std::string close_match_buf_;

    // Parsed outcome
    bool has_valid_or_empty_block_ = false;
    bool saw_malformed_ = false;
    FollowupParseResult latest_result_;
};

} // namespace cohavora::agent_core
