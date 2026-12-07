// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::agent_core {

enum class ToolAvailability : int32_t {
    Always = 0,
    InMeeting = 1,
    LobbyOnly = 2,
};

enum class ToolScope : int32_t {
    ClientGlobal = 0,
    AccountCatalog = 1,
    AccountContacts = 2,
    ActiveMeeting = 3,
    MeetingHost = 4,
};

enum class ToolPlatformProfile : int32_t {
    Unified = 0,
    Desktop = 1,
    Mobile = 2,
};

struct MeetingToolFilter {
    bool in_meeting = false;
    bool allow_in_meeting_tools = true;
    bool writes_enabled = true;
    bool is_host = false;
    bool account_directory_allowed = false;
    bool client_prefs_allowed = true;
    bool encrypted_meeting = false;
    bool e2ee_context_authorized = true;
    ToolPlatformProfile platform = ToolPlatformProfile::Unified;
};

struct MeetingToolSpec {
    std::string id;
    std::string description;
    bool is_write = false;
    bool requires_account = false;
    bool host_only = false;
    ToolAvailability availability = ToolAvailability::Always;
    ToolScope scope = ToolScope::ClientGlobal;
    std::string parameters_json;
};

struct ToolCallValidationResult {
    bool valid = false;
    bool is_write = false;
    std::string tool_id;
    std::string call_id;
    std::string normalized_args_json;
    std::string block_code;
    std::string error_message;
};

// Returns all 35 built-in meeting assistant tools across Desktop/Android/HarmonyOS.
const std::vector<MeetingToolSpec>& AllMeetingToolSpecs();

const MeetingToolSpec* FindMeetingToolSpec(std::string_view tool_id);

bool IsToolAvailable(const MeetingToolSpec& spec,
                     const MeetingToolFilter& filter,
                     std::string* out_block_code = nullptr,
                     std::string* out_error = nullptr);

// Serializes available tools in OpenAI function-calling array JSON format.
std::string ListMeetingToolsJson(const MeetingToolFilter& filter);

// Validates tool availability, policy guards, allowed keys, and parameter types/bounds.
ToolCallValidationResult ValidateMeetingToolCall(std::string_view tool_name,
                                                 std::string_view arguments_json,
                                                 const MeetingToolFilter& filter);

// Validates a complete OpenAI-style tool call object:
// { "id": "call_123", "function": { "name": "...", "arguments": "{...}" } }
ToolCallValidationResult ValidateRawToolInvocationJson(std::string_view invocation_json,
                                                       const MeetingToolFilter& filter);

bool CheckE2eeAttachmentAllowed(bool in_meeting,
                                bool encrypted_meeting,
                                bool e2ee_authorized,
                                bool has_images,
                                bool has_meeting_context_chips,
                                std::string* out_error = nullptr);

} // namespace cohavora::agent_core
