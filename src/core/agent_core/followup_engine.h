// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/agent_core/followup_stream_filter.h"
#include "src/core/agent_core/meeting_tool_specs.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::agent_core {

enum class FollowupCategory : int32_t {
    Recover = 0,
    Understand = 1,
    Transform = 2,
    Advance = 3,
};

enum class FollowupSubmitMode : int32_t {
    Send = 0,
    Prefill = 1,
    ContinueTurn = 2,
};

enum class FollowupEffect : int32_t {
    Read = 0,
    WriteProposal = 1,
    ConfirmContinue = 2,
};

enum class FollowupOrigin : int32_t {
    RuleTemplate = 0,
    ModelSemantic = 1,
};

enum class FollowupInteractionEvent : int32_t {
    Shown = 0,
    Clicked = 1,
    Completed = 2,
};

struct FollowupGenerationStamp {
    std::string session_id;
    std::string assistant_message_id;
    uint64_t turn_generation = 0;
    uint64_t meeting_generation = 0;
    uint64_t auth_generation = 0;

    bool operator==(const FollowupGenerationStamp& other) const = default;
};

struct FollowupFacts {
    enum class Outcome : int32_t {
        None = 0,
        Ok = 1,
        Empty = 2,
        NotLoaded = 3,
        Failed = 4,
        Denied = 5,
    };
    enum class Source : int32_t {
        None = 0,
        Schedule = 1,
        Telemetry = 2,
        Chat = 3,
        Transcript = 4,
        Participants = 5,
        Preferences = 6,
    };

    std::string tool_id;
    Outcome outcome = Outcome::None;
    Source source = Source::None;
    std::string block_code;

    int32_t item_count = -1;
    int32_t conflict_count = -1;
    double loss_percent = -1.0;
    double rtt_ms = -1.0;
    int32_t qos_tier = -1;
    bool uplink_limited = false;
    bool truncated = false;
    bool data_available = false;
};

struct FollowupDescriptor {
    std::string id;
    std::string canonical_intent;
    std::string target_key;
    FollowupCategory category = FollowupCategory::Advance;
    FollowupSubmitMode submit_mode = FollowupSubmitMode::Send;
    FollowupEffect effect = FollowupEffect::Read;
    FollowupOrigin origin = FollowupOrigin::RuleTemplate;
    bool primary = false;

    std::string template_id;
    std::string template_arg;
    std::string label;
    std::string prompt;

    std::string target_tool_id;
    std::string required_args_json;
    std::string context_source;
    FollowupGenerationStamp stamp;
};

struct FollowupEvaluateRequest {
    std::string user_prompt;
    std::string assistant_content;
    bool has_pending_confirmation = false;
    FollowupParseResult model_parse;
    FollowupGenerationStamp stamp;
    std::vector<FollowupFacts> explicit_facts; // Optional override/supplement to recorded turn facts
};

struct FollowupClickValidationRequest {
    FollowupGenerationStamp item_stamp;
    std::string target_tool_id;
    std::string required_args_json;
    std::string context_source;
    std::string canonical_intent;
    FollowupEffect effect = FollowupEffect::Read;
    FollowupGenerationStamp current_stamp;
};

// Extracts normalized cross-platform business facts from heterogeneous Windows/Android/HarmonyOS
// tool execution JSON results.
FollowupFacts ExtractFollowupFacts(std::string_view tool_id,
                                   std::string_view args_json,
                                   std::string_view result_json);

// Strict detector for direct plain-text confirmation questions (final paragraph only,
// excluding quoted examples and explanatory tutorials).
bool LooksLikeDirectConfirmationQuestion(std::string_view assistant_content);

// Detects short closing / gratitude / acknowledgment turns where 0 suggestions should be shown.
bool IsClosingUtterance(std::string_view user_prompt);

// Stateful per-session follow-up engine with bounded 5-turn ring memory (no std::list/std::map),
// 3-level permission checks via MeetingToolFilter + ValidateMeetingToolCall, and deterministic
// Tier 0..3 + category-diversity ranking.
class FollowupEngine {
public:
    static constexpr size_t kMemoryWindow = 5u;
    static constexpr size_t kMaxOutputSuggestions = 3u;
    static constexpr size_t kMaxFactsPerTurn = 8u;

    void ClearSession();

    void RecordToolResult(uint64_t turn_generation,
                          std::string_view tool_id,
                          std::string_view args_json,
                          std::string_view result_json);

    std::vector<FollowupDescriptor> Evaluate(const FollowupEvaluateRequest& req,
                                             const MeetingToolFilter& filter);

    void RecordInteraction(std::string_view item_id, FollowupInteractionEvent event);

    [[nodiscard]] bool ValidateClick(const FollowupClickValidationRequest& req,
                                     const MeetingToolFilter& live_filter) const;

    // JSON bridge helpers shared by C ABI / Android JNI / HarmonyOS NAPI.
    std::string EvaluateJson(std::string_view request_json, const MeetingToolFilter& filter);
    [[nodiscard]] bool ValidateClickJson(std::string_view click_json,
                                         const MeetingToolFilter& live_filter) const;

private:
    struct MemoryItemRecord {
        std::string id;
        std::string canonical_intent;
        std::string target_key;
        std::string normalized_prompt;
        std::string facts_fingerprint;
        bool clicked = false;
        bool completed = false;
    };

    struct TurnMemorySlot {
        bool occupied = false;
        uint64_t turn_generation = 0;
        std::string normalized_user_prompt;
        std::string inferred_user_intent;
        std::string facts_fingerprint;
        std::array<MemoryItemRecord, kMaxOutputSuggestions> shown_items{};
        size_t shown_count = 0;
        bool any_clicked = false;
        bool had_tool_failure = false;
    };

    struct ScoredCandidate {
        FollowupDescriptor desc;
        int tier = 3;
        size_t original_order = 0;
    };

    void MarkPreviousClickedAsCompleted(bool current_turn_had_failure);
    [[nodiscard]] bool WasCompletedUnchanged(std::string_view intent,
                                             std::string_view target_key,
                                             std::string_view current_fingerprint) const;
    [[nodiscard]] bool WasClickedInLastTurn(std::string_view intent,
                                            std::string_view target_key) const;
    [[nodiscard]] bool MatchesRecentUserPrompt(std::string_view normalized_prompt) const;
    [[nodiscard]] int CountIgnoredShows(std::string_view intent) const;
    [[nodiscard]] bool ShouldSuppressRoutineDueToFatigue() const;
    [[nodiscard]] bool HasCompletedIntentForSource(std::string_view intent,
                                                   std::string_view target_key) const;

    std::array<TurnMemorySlot, kMemoryWindow> ring_{};
    size_t ring_head_ = 0;
    size_t ring_count_ = 0;

    uint64_t active_facts_turn_gen_ = 0;
    std::array<FollowupFacts, kMaxFactsPerTurn> active_turn_facts_{};
    size_t active_turn_facts_count_ = 0;
    uint64_t item_seq_ = 0;
};

} // namespace cohavora::agent_core
