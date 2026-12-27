// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/agent_core/meeting_tool_specs.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <optional>
#include <unordered_set>

namespace cohavora::agent_core {

namespace {

using json = nlohmann::json;

constexpr size_t kMaxRawArgumentsBytes = 4096;
constexpr int64_t kMaxSafeJsInt = 9007199254740991LL;

std::string ToLowerAscii(std::string_view s) {
    std::string out(s);
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

std::string TrimAscii(std::string_view s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return std::string(s.substr(start, end - start));
}

bool HasIsoControl(std::string_view s, bool allow_newline = false) {
    for (unsigned char c : s) {
        if ((c < 0x20 && !(allow_newline && c == '\n')) || c == 0x7F) {
            return true;
        }
    }
    return false;
}

bool IsValidCallId(std::string_view id) {
    if (id.empty() || id.size() > 128) {
        return false;
    }
    for (unsigned char c : id) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

std::optional<int64_t> ParseExactInt64(const json& val) {
    if (val.is_boolean()) {
        return std::nullopt;
    }
    if (val.is_number_integer()) {
        return val.get<int64_t>();
    }
    if (val.is_number_unsigned()) {
        const uint64_t u = val.get<uint64_t>();
        if (u > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
            return std::nullopt;
        }
        return static_cast<int64_t>(u);
    }
    if (val.is_number_float()) {
        const double d = val.get<double>();
        if (!std::isfinite(d) || std::floor(d) != d ||
            d < static_cast<double>(-kMaxSafeJsInt) ||
            d > static_cast<double>(kMaxSafeJsInt)) {
            return std::nullopt;
        }
        return static_cast<int64_t>(d);
    }
    return std::nullopt;
}

bool OnlyKeys(const json& args, std::initializer_list<const char*> allowed, std::string* out_err) {
    for (auto it = args.begin(); it != args.end(); ++it) {
        bool found = false;
        for (const char* key : allowed) {
            if (it.key() == key) {
                found = true;
                break;
            }
        }
        if (!found) {
            if (out_err) {
                *out_err = "Unexpected parameter: " + it.key();
            }
            return false;
        }
    }
    return true;
}

bool OnlyKeysVec(const json& args, const std::vector<const char*>& allowed, std::string* out_err) {
    for (auto it = args.begin(); it != args.end(); ++it) {
        bool found = false;
        for (const char* key : allowed) {
            if (it.key() == key) {
                found = true;
                break;
            }
        }
        if (!found) {
            if (out_err) {
                *out_err = "Unexpected parameter: " + it.key();
            }
            return false;
        }
    }
    return true;
}

bool HasNonNull(const json& obj, const char* key) {
    auto it = obj.find(key);
    return it != obj.end() && !it->is_null();
}

bool ReadRequiredBool(const json& obj, const char* key, bool& out, std::string* err) {
    auto it = obj.find(key);
    if (it == obj.end() || !it->is_boolean()) {
        if (err) *err = std::string("Parameter '") + key + "' must be a boolean.";
        return false;
    }
    out = it->get<bool>();
    return true;
}

bool ReadOptionalBool(const json& obj, const char* key, bool& has_value, bool& out, std::string* err) {
    has_value = false;
    auto it = obj.find(key);
    if (it == obj.end() || it->is_null()) {
        return true;
    }
    if (!it->is_boolean()) {
        if (err) *err = std::string("Parameter '") + key + "' must be a boolean.";
        return false;
    }
    has_value = true;
    out = it->get<bool>();
    return true;
}

bool ReadRequiredText(const json& obj,
                      const char* key,
                      size_t max_len,
                      bool allow_empty,
                      bool allow_newline,
                      std::string& out,
                      std::string* err) {
    auto it = obj.find(key);
    if (it == obj.end() || !it->is_string()) {
        if (err) *err = std::string("Parameter '") + key + "' must be a string.";
        return false;
    }
    out = TrimAscii(it->get_ref<const std::string&>());
    if ((!allow_empty && out.empty()) || out.size() > max_len || HasIsoControl(out, allow_newline)) {
        if (err) *err = std::string("Invalid string value for parameter '") + key + "'.";
        return false;
    }
    return true;
}

bool ReadOptionalText(const json& obj,
                      const char* key,
                      size_t max_len,
                      bool& has_value,
                      std::string& out,
                      std::string* err) {
    has_value = false;
    out.clear();
    auto it = obj.find(key);
    if (it == obj.end() || it->is_null()) {
        return true;
    }
    if (!it->is_string()) {
        if (err) *err = std::string("Parameter '") + key + "' must be a string.";
        return false;
    }
    has_value = true;
    out = TrimAscii(it->get_ref<const std::string&>());
    if (out.size() > max_len || HasIsoControl(out, false)) {
        if (err) *err = std::string("Invalid string value for parameter '") + key + "'.";
        return false;
    }
    return true;
}

std::string NormalizeMeetingId(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char c : raw) {
        if (!std::isspace(c) && c != '-') {
            out.push_back(static_cast<char>(c));
        }
    }
    return out;
}

json MakeProp(const char* type, const char* desc) {
    return json{{"type", type}, {"description", desc}};
}

json MakeArrayProp(const char* item_type, const char* desc) {
    return json{{"type", "array"}, {"items", json{{"type", item_type}}}, {"description", desc}};
}

std::string MakeSchema(json props, std::initializer_list<const char*> required = {}) {
    json s{{"type", "object"}, {"properties", std::move(props)}, {"additionalProperties", false}};
    if (required.size() > 0) {
        json req = json::array();
        for (const char* k : required) {
            req.push_back(k);
        }
        s["required"] = std::move(req);
    }
    return s.dump();
}

std::vector<MeetingToolSpec> BuildCatalog() {
    std::vector<MeetingToolSpec> v;
    v.reserve(33);

    auto add = [&](std::string id,
                   std::string desc,
                   bool write,
                   bool acct,
                   bool host,
                   ToolAvailability avail,
                   ToolScope scope,
                   std::string schema) {
        v.push_back(MeetingToolSpec{
            std::move(id), std::move(desc), write, acct, host, avail, scope, std::move(schema)});
    };

    // 1-5: In-meeting read-only tools
    add("get_meeting_overview",
        "Read current meeting status",
        false, false, false, ToolAvailability::InMeeting, ToolScope::ActiveMeeting,
        MakeSchema(json::object()));

    add("list_participants",
        "List current meeting participants",
        false, false, false, ToolAvailability::InMeeting, ToolScope::ActiveMeeting,
        MakeSchema(json::object()));

    add("get_recent_chat",
        "Read recent public meeting chat",
        false, false, false, ToolAvailability::InMeeting, ToolScope::ActiveMeeting,
        MakeSchema(json{{"limit", MakeProp("integer", "Maximum recent chat messages to return (1-50, default 20).")}}));

    add("get_recent_transcripts",
        "Read recent meeting captions",
        false, false, false, ToolAvailability::InMeeting, ToolScope::ActiveMeeting,
        MakeSchema(json{{"limit", MakeProp("integer", "Maximum recent transcript segments to return (1-50, default 30).")}}));

    add("get_telemetry_snapshot",
        "Read projected network diagnostics",
        false, false, false, ToolAvailability::InMeeting, ToolScope::ActiveMeeting,
        MakeSchema(json::object()));

    // 6-9: Client settings & update read-only tools
    add("get_client_preferences",
        "Read supported client preferences",
        false, false, false, ToolAvailability::Always, ToolScope::ClientGlobal,
        MakeSchema(json::object()));

    add("list_media_devices",
        "List available camera, microphone, and speaker devices along with the currently selected preferences",
        false, false, false, ToolAvailability::Always, ToolScope::ClientGlobal,
        MakeSchema(json::object()));

    add("get_app_update_status",
        "Read the application name, current version, update channel support, and current software update status",
        false, false, false, ToolAvailability::Always, ToolScope::ClientGlobal,
        MakeSchema(json::object()));

    add("check_for_updates",
        "Trigger a software update check and return the current update status",
        false, false, false, ToolAvailability::Always, ToolScope::ClientGlobal,
        MakeSchema(json::object()));

    // 11-17: Account catalog & contacts read-only tools
    add("list_scheduled_meetings",
        "List cached scheduled and ongoing meetings (call only when the user explicitly asks about meetings or schedule; never call for current clock time or date)",
        false, true, false, ToolAvailability::Always, ToolScope::AccountCatalog,
        MakeSchema(json{{"limit", MakeProp("integer", "Maximum meetings to return (1-50, default 20).")}}));

    add("get_scheduled_meeting_detail",
        "Read a cached meeting by meeting_id",
        false, true, false, ToolAvailability::Always, ToolScope::AccountCatalog,
        MakeSchema(json{{"meeting_id", MakeProp("string", "Meeting ID or meeting code.")}}, {"meeting_id"}));

    add("search_contacts",
        "Search synced personal contacts and org members",
        false, true, false, ToolAvailability::Always, ToolScope::AccountContacts,
        MakeSchema(json{
            {"query", MakeProp("string", "Optional keyword matching name, department, remark, account, email, phone, or ID.")},
            {"favorites_only", MakeProp("boolean", "Filter to starred contacts only.")},
            {"group_id", MakeProp("string", "Filter by contact group ID.")},
            {"group_name", MakeProp("string", "Filter by contact group name.")},
            {"dept_id", MakeProp("string", "Filter cached members of an organization department.")},
            {"limit", MakeProp("integer", "Maximum contacts to return (1-50, default 20).")}
        }));

    add("list_contact_groups",
        "List synced contact groups",
        false, true, false, ToolAvailability::Always, ToolScope::AccountContacts,
        MakeSchema(json{{"include_members", MakeProp("boolean", "Include up to 15 member summaries per group.")}}));

    add("list_org_departments",
        "List enterprise organization departments and cached members",
        false, true, false, ToolAvailability::Always, ToolScope::AccountContacts,
        MakeSchema(json{
            {"dept_id", MakeProp("string", "Optional department ID to inspect.")},
            {"dept_name", MakeProp("string", "Optional department name to inspect.")}
        }));

    add("list_contact_requests",
        "List incoming or outgoing contact requests",
        false, true, false, ToolAvailability::Always, ToolScope::AccountContacts,
        MakeSchema(json{
            {"status", MakeProp("string", "Filter request status: 'all', 'pending', 'accepted', or 'rejected'.")},
            {"direction", MakeProp("string", "Filter direction: 'all', 'incoming', or 'outgoing'.")},
            {"refresh", MakeProp("boolean", "Refresh requests from server if possible.")}
        }));

    add("get_my_profile",
        "Read the signed-in user's personal profile and edit rules",
        false, true, false, ToolAvailability::Always, ToolScope::AccountContacts,
        MakeSchema(json{{"refresh", MakeProp("boolean", "Refresh profile from server if possible.")}}));

    // 18-23: In-meeting write tools
    add("set_microphone_muted",
        "Set your microphone mute state (requires user confirmation)",
        true, false, false, ToolAvailability::InMeeting, ToolScope::ActiveMeeting,
        MakeSchema(json{{"muted", MakeProp("boolean", "True to mute microphone, false to unmute.")}}, {"muted"}));

    add("set_camera_enabled",
        "Set your camera state (requires user confirmation)",
        true, false, false, ToolAvailability::InMeeting, ToolScope::ActiveMeeting,
        MakeSchema(json{{"enabled", MakeProp("boolean", "True to enable camera, false to disable.")}}, {"enabled"}));

    add("send_meeting_chat",
        "Send public meeting chat (requires user confirmation)",
        true, false, false, ToolAvailability::InMeeting, ToolScope::ActiveMeeting,
        MakeSchema(json{{"message", MakeProp("string", "Public meeting chat message text (1-1000 chars).")}}, {"message"}));

    add("control_collaboration_state",
        "Stop sharing, set supported share quality, or open whiteboard (requires user confirmation)",
        true, false, false, ToolAvailability::InMeeting, ToolScope::ActiveMeeting,
        MakeSchema(json{
            {"action", MakeProp("string", "Collaboration action: 'stop_screen_share', 'set_screen_share_quality', or 'activate_whiteboard'.")},
            {"resolution", MakeProp("string", "Target resolution ('auto', '720p', '1080p', '1440p', 'native', or '2160p').")},
            {"fps", MakeProp("integer", "Target frame rate (15, 20, or 30).")}
        }, {"action"}));

    add("leave_meeting",
        "Leave the meeting or, for the host, end it for all (requires user confirmation)",
        true, false, false, ToolAvailability::InMeeting, ToolScope::ActiveMeeting,
        MakeSchema(json{{"end_for_all", MakeProp("boolean", "Host-only: true to end meeting for all participants.")}}));

    add("moderate_participants",
        "Host only. Mute all, request participant mic/camera, transfer host, remove participant, or update whiteboard permissions (requires user confirmation)",
        true, false, true, ToolAvailability::InMeeting, ToolScope::MeetingHost,
        MakeSchema(json{
            {"action", MakeProp("string", "Host moderation action: 'mute_all', 'set_participant_mic', 'set_participant_camera', 'transfer_host', 'kick_participant', or 'whiteboard_access'.")},
            {"target_user_id", MakeProp("string", "Target participant userId.")},
            {"enabled", MakeProp("boolean", "True to request unmute/enable, false to mute/disable.")},
            {"muted", MakeProp("boolean", "For 'mute_all': true to mute all (default true).")},
            {"allow_self_unmute", MakeProp("boolean", "For 'mute_all': whether participants may unmute themselves.")},
            {"reason", MakeProp("string", "Optional reason for 'kick_participant'.")},
            {"whiteboard_locked", MakeProp("boolean", "True to lock whiteboard editing.")},
            {"whiteboard_writers_open", MakeProp("boolean", "True to allow participants to draw.")}
        }, {"action"}));

    // 24-27: Client global & lobby write tools
    add("update_client_preferences",
        "Update supported client preferences (requires user confirmation)",
        true, false, false, ToolAvailability::Always, ToolScope::ClientGlobal,
        MakeSchema(json{
            {"enable_microphone_on_join", MakeProp("boolean", "Enable microphone when joining a meeting.")},
            {"enable_camera_on_join", MakeProp("boolean", "Enable camera when joining a meeting.")},
            {"enable_speaker_on_join", MakeProp("boolean", "Use computer audio when joining.")},
            {"echo_cancellation", MakeProp("boolean", "Enable acoustic echo cancellation (AEC).")},
            {"noise_suppression", MakeProp("boolean", "Enable noise suppression (ANS).")},
            {"auto_gain_control", MakeProp("boolean", "Enable automatic gain control (AGC).")},
            {"push_to_talk_when_muted", MakeProp("boolean", "Hold Space to temporarily unmute.")},
            {"mirror_mode", MakeProp("string", "Mirror mode ('off', 'local_only', 'local_and_remote').")},
            {"receive_resolution_match", MakeProp("string", "Remote video resolution match ('auto', 'up', 'down', 'nearest').")},
            {"video_encoder_preference", MakeProp("string", "Encoder preference ('auto', 'software', 'nvenc', 'qsv', 'amf', 'vaapi').")},
            {"camera_video_codec", MakeProp("string", "Camera video codec ('auto', 'vp8', 'h264', 'vp9', 'av1', 'h265').")},
            {"screen_share_video_codec", MakeProp("string", "Screen share video codec.")},
            {"video_capture_width", MakeProp("integer", "Camera capture width (0 or positive pixels).")},
            {"video_capture_height", MakeProp("integer", "Camera capture height (0 or positive pixels).")},
            {"video_capture_fps", MakeProp("integer", "Camera capture fps (15, 24, 30, 60).")},
            {"screen_share_resolution", MakeProp("string", "Screen share resolution preset.")},
            {"screen_share_fps", MakeProp("integer", "Screen share fps (15, 20, 30).")},
            {"show_active_speaker", MakeProp("boolean", "Highlight active speaker.")},
            {"show_danmaku", MakeProp("boolean", "Show floating room danmaku overlays.")},
            {"participant_name_display", MakeProp("string", "Participant name display ('auto', 'always', 'on_hover').")},
            {"stay_in_meeting_when_locked", MakeProp("boolean", "Stay in meeting when screen locked.")},
            {"quit_on_main_window_close", MakeProp("boolean", "Quit on main window close.")},
            {"screen_share_presentation_mode", MakeProp("string", "Local share presentation ('smart', 'floating', 'keep').")},
            {"screen_share_exclude_self_windows", MakeProp("boolean", "Exclude app windows from screen share.")},
            {"screen_share_show_region_border", MakeProp("boolean", "Show shared region border.")},
            {"screen_share_auto_collapse_toolbar", MakeProp("boolean", "Auto-collapse floating toolbar.")},
            {"screen_share_show_floating_video", MakeProp("boolean", "Show floating video while minimized.")},
            {"screen_share_floating_video_mode", MakeProp("string", "Floating video mode ('thumbnail', 'speaker', 'hidden').")},
            {"quick_meetings_e2ee", MakeProp("boolean", "Enable E2EE by default for quick meetings.")},
            {"screen_share_e2ee", MakeProp("boolean", "Enable E2EE by default for screen share.")},
            {"meeting_details_e2ee", MakeProp("boolean", "Enable E2EE for scheduled meeting details.")},
            {"all_meetings_e2ee", MakeProp("boolean", "Require E2EE for all meetings.")},
            {"clear_e2ee_key", MakeProp("boolean", "Clear in-memory E2EE key.")},
            {"theme", MakeProp("string", "UI theme (Desktop: 'system', 'light', 'dark', 'teal'; Mobile: 'system', 'obsidian', 'teal', 'business_light', 'dark', 'light').")},
            {"visual_effect_mode", MakeProp("string", "Background effect mode ('off', 'nebula', 'tide', 'aurora', 'orbit', 'bokeh', 'contours').")},
            {"panel_opacity_percent", MakeProp("integer", "Glass panel opacity percent (40-100).")},
            {"language", MakeProp("string", "UI language ('system', 'en_US', 'zh_CN', 'zh_TW', 'ja_JP', 'de_DE', 'es_ES', 'fr_FR', 'it_IT', 'ko_KR', 'pt_BR', 'ru_RU', 'tr_TR', 'pl_PL', 'cs_CZ', 'ar_SA', 'vi_VN', 'id_ID').")},
            {"audio_route", MakeProp("string", "Audio output route ('speaker', 'bluetooth', 'earpiece', 'system', 'wired_headset', 'nearlink', 'usb_audio').")},
            {"keep_screen_on", MakeProp("boolean", "Keep screen awake during meetings.")},
            {"prefer_front_camera", MakeProp("boolean", "Prefer front camera on mobile.")},
            {"share_privacy_shield", MakeProp("boolean", "Enable privacy shield during mobile screen sharing.")},
            {"copilot_auto_captions", MakeProp("boolean", "Automatically start captions.")},
            {"copilot_translate", MakeProp("boolean", "Automatically translate captions.")},
            {"copilot_auto_minutes", MakeProp("boolean", "Generate minutes after meeting.")},
            {"camera_device_id", MakeProp("string", "Preferred camera device ID.")},
            {"microphone_device_id", MakeProp("string", "Preferred microphone device ID.")},
            {"speaker_device_id", MakeProp("string", "Preferred speaker device ID.")},
            {"copilot_profile_name", MakeProp("string", "Copilot profile display name.")},
            {"copilot_temperature", MakeProp("number", "Copilot sampling temperature (0.0-2.0).")},
            {"copilot_max_context_messages", MakeProp("integer", "Maximum history messages (2-64).")},
            {"copilot_send_context_by_default", MakeProp("boolean", "Attach context on meeting join.")}
        }));

    add("control_app_update",
        "Download, install, or cancel a client software update (requires user confirmation)",
        true, false, false, ToolAvailability::Always, ToolScope::ClientGlobal,
        MakeSchema(json{{"action", MakeProp("string", "Update action: 'download', 'install', or 'cancel'.")}}, {"action"}));

    add("join_or_start_meeting",
        "Join an existing meeting by ID or start an instant quick meeting when not currently in a meeting (requires user confirmation)",
        true, false, false, ToolAvailability::LobbyOnly, ToolScope::ClientGlobal,
        MakeSchema(json{
            {"mode", MakeProp("string", "'join' or 'quick_meeting'.")},
            {"meeting_id", MakeProp("string", "Meeting ID or meeting code when mode='join'.")},
            {"password", MakeProp("string", "Optional meeting password when mode='join'.")},
            {"display_name", MakeProp("string", "Optional display name override.")},
            {"title", MakeProp("string", "Optional meeting title when mode='quick_meeting'.")},
            {"duration_minutes", MakeProp("integer", "Duration in minutes (15-480) for 'quick_meeting'.")},
            {"enable_microphone_on_join", MakeProp("boolean", "Enable microphone when joining.")},
            {"enable_camera_on_join", MakeProp("boolean", "Enable camera when joining.")}
        }, {"mode"}));

    // 28-35: Account schedule & contact write tools
    json schedProps{
        {"title", MakeProp("string", "Meeting title (1-128 chars).")},
        {"start_time", MakeProp("string", "ISO-8601 datetime or Unix timestamp.")},
        {"duration_minutes", MakeProp("integer", "Duration in minutes (1-10080, default 60).")},
        {"time_zone", MakeProp("string", "IANA time zone ID (e.g. 'Asia/Shanghai').")},
        {"password", MakeProp("string", "Optional meeting password (<=64 chars; empty string clears on update).")},
        {"repeat_type", MakeProp("string", "'None', 'Daily', 'Weekly', 'WeekDay', 'Monthly', or 'Custom'.")},
        {"repeat_unit", MakeProp("string", "'Day', 'Week', or 'Month'.")},
        {"repeat_interval", MakeProp("integer", "Custom repeat interval (1-365).")},
        {"repeat_days_of_week", MakeArrayProp("integer", "Days of week (0=Sunday..6=Saturday).")},
        {"repeat_end_time", MakeProp("string", "Repeat end timestamp/ISO string.")},
        {"repeat_times", MakeProp("integer", "Repeat count (1-1000).")},
        {"disable_camera_on_join", MakeProp("boolean", "Disable participants' cameras on join.")},
        {"disable_microphone_on_join", MakeProp("boolean", "Mute participants on join.")},
        {"allow_early_join", MakeProp("boolean", "Allow joining before host.")},
        {"invitee_user_ids", MakeArrayProp("string", "Optional invitee user IDs (up to 100).")}
    };

    add("schedule_meeting",
        "Schedule a new one-time or recurring meeting (requires user confirmation)",
        true, true, false, ToolAvailability::Always, ToolScope::AccountCatalog,
        MakeSchema(schedProps, {"title", "start_time"}));

    json updSchedProps = schedProps;
    updSchedProps["meeting_id"] = MakeProp("string", "Target scheduled meeting ID.");
    add("update_scheduled_meeting",
        "Update an existing scheduled meeting (requires user confirmation)",
        true, true, false, ToolAvailability::Always, ToolScope::AccountCatalog,
        MakeSchema(std::move(updSchedProps), {"meeting_id"}));

    add("cancel_scheduled_meeting",
        "Cancel a scheduled meeting by meeting_id (requires user confirmation)",
        true, true, false, ToolAvailability::Always, ToolScope::AccountCatalog,
        MakeSchema(json{
            {"meeting_id", MakeProp("string", "Target scheduled meeting ID.")},
            {"title", MakeProp("string", "Optional meeting title for display preview.")}
        }, {"meeting_id"}));

    add("manage_contact_group",
        "Create, rename, reorder, or delete a contact group (requires user confirmation)",
        true, true, false, ToolAvailability::Always, ToolScope::AccountContacts,
        MakeSchema(json{
            {"action", MakeProp("string", "'create', 'rename', 'reorder', or 'delete'.")},
            {"name", MakeProp("string", "Group name or new group name (1-32 chars).")},
            {"group_id", MakeProp("string", "Existing group ID.")},
            {"current_name", MakeProp("string", "Existing group name lookup.")},
            {"sort_order", MakeProp("integer", "Non-negative sort order for 'reorder'.")}
        }, {"action"}));

    add("update_contact_relation",
        "Update a contact's star, remark, block state, groups, or remove contact (requires user confirmation)",
        true, true, false, ToolAvailability::Always, ToolScope::AccountContacts,
        MakeSchema(json{
            {"target_user_id", MakeProp("string", "Target contact user ID.")},
            {"action", MakeProp("string", "'update' (default) or 'remove'.")},
            {"is_favorite", MakeProp("boolean", "Star or unstar contact.")},
            {"remark", MakeProp("string", "Contact remark (empty string clears).")},
            {"is_blocked", MakeProp("boolean", "Block or unblock contact.")},
            {"group_ids", MakeArrayProp("string", "Replace contact groups by ID.")},
            {"group_names", MakeArrayProp("string", "Replace contact groups by name.")},
            {"add_group_ids", MakeArrayProp("string", "Add contact to group IDs.")},
            {"add_group_names", MakeArrayProp("string", "Add contact to group names.")},
            {"remove_group_ids", MakeArrayProp("string", "Remove contact from group IDs.")},
            {"remove_group_names", MakeArrayProp("string", "Remove contact from group names.")}
        }, {"target_user_id"}));

    add("manage_contact_request",
        "Send, accept, or reject a contact request (requires user confirmation)",
        true, true, false, ToolAvailability::Always, ToolScope::AccountContacts,
        MakeSchema(json{
            {"action", MakeProp("string", "'send', 'accept', or 'reject'.")},
            {"target_user_id", MakeProp("string", "Target user ID for 'send'.")},
            {"account_or_keyword", MakeProp("string", "Target account or search keyword for 'send'.")},
            {"greeting", MakeProp("string", "Optional greeting message (<=120 chars).")},
            {"request_id", MakeProp("string", "Contact request ID for 'accept'/'reject'.")},
            {"from_user_id", MakeProp("string", "Sender user ID for 'accept'/'reject'.")},
        }, {"action"}));

    add("update_my_profile",
        "Update your personal profile (nickname, email, phone, signature) (requires user confirmation)",
        true, true, false, ToolAvailability::Always, ToolScope::AccountContacts,
        MakeSchema(json{
            {"nickname", MakeProp("string", "New display nickname (1-64 chars).")},
            {"email", MakeProp("string", "Email address (empty string clears).")},
            {"phone", MakeProp("string", "Phone number (empty string clears).")},
            {"signature", MakeProp("string", "Personal signature/bio (empty string clears).")},
            {"bio", MakeProp("string", "Alias for signature.")}
        }));

    add("call_contact",
        "Call a contact directly in the lobby or invite a contact into the active meeting (requires user confirmation)",
        true, true, false, ToolAvailability::Always, ToolScope::AccountContacts,
        MakeSchema(json{
            {"target_user_id", MakeProp("string", "Target contact user ID.")},
            {"media_type", MakeProp("string", "'video' (default) or 'audio'.")},
        }, {"target_user_id"}));

    return v;
}

const std::vector<const char*>& MobilePrefKeys() {
    static const std::vector<const char*> kMobileKeys{
        "enable_microphone_on_join", "enable_camera_on_join", "mirror_mode",
        "camera_video_codec", "screen_share_resolution", "screen_share_fps",
        "all_meetings_e2ee", "quick_meetings_e2ee", "theme", "visual_effect_mode",
        "panel_opacity_percent", "audio_route",
        "keep_screen_on", "prefer_front_camera", "share_privacy_shield",
        "copilot_auto_captions", "copilot_translate", "copilot_auto_minutes",
    };
    return kMobileKeys;
}

bool ValidateStringArray(const json& args,
                         const char* key,
                         size_t max_items,
                         size_t max_item_len,
                         std::vector<std::string>& out_items,
                         std::string* err) {
    out_items.clear();
    auto it = args.find(key);
    if (it == args.end() || it->is_null()) {
        return true;
    }
    if (!it->is_array()) {
        if (err) *err = std::string("Parameter '") + key + "' must be an array.";
        return false;
    }
    if (it->size() > max_items) {
        if (err) *err = std::string("Parameter '") + key + "' exceeds max item count.";
        return false;
    }
    std::unordered_set<std::string> seen;
    for (const auto& elem : *it) {
        if (!elem.is_string()) {
            if (err) *err = std::string("All items in '") + key + "' must be strings.";
            return false;
        }
        std::string item = TrimAscii(elem.get_ref<const std::string&>());
        if (item.size() > max_item_len || HasIsoControl(item, false)) {
            if (err) *err = std::string("Invalid item in parameter '") + key + "'.";
            return false;
        }
        if (!item.empty() && seen.insert(item).second) {
            out_items.push_back(std::move(item));
        }
    }
    return true;
}

bool ValidateRepeatFields(const json& args, json& norm, std::string* err) {
    std::string raw_type;
    bool has_type = false;
    if (!ReadOptionalText(args, "repeat_type", 32, has_type, raw_type, err)) return false;
    const std::string low_type = ToLowerAscii(raw_type);
    std::string type;
    if (low_type.empty() || low_type == "none" || low_type == "once") type = "None";
    else if (low_type == "daily" || low_type == "everyday") type = "Daily";
    else if (low_type == "weekly") type = "Weekly";
    else if (low_type == "weekday" || low_type == "weekdays" || low_type == "workday") type = "WeekDay";
    else if (low_type == "monthly") type = "Monthly";
    else if (low_type == "custom") type = "Custom";
    else {
        if (err) *err = "Unsupported repeat_type.";
        return false;
    }

    const bool has_unit = HasNonNull(args, "repeat_unit");
    const bool has_interval = HasNonNull(args, "repeat_interval");
    const bool has_days = HasNonNull(args, "repeat_days_of_week");
    const bool has_times = HasNonNull(args, "repeat_times");
    const bool has_end = HasNonNull(args, "repeat_end_time");

    int req_interval = 0;
    if (has_interval) {
        auto parsed = ParseExactInt64(args.at("repeat_interval"));
        if (!parsed.has_value()) {
            if (err) *err = "Parameter 'repeat_interval' must be an integer.";
            return false;
        }
        if (*parsed < 1 || *parsed > 365) {
            if (err) *err = "Parameter 'repeat_interval' must be in 1..365.";
            return false;
        }
        req_interval = static_cast<int>(*parsed);
    }

    std::string unit;
    if (type != "Custom" && (has_unit || has_days || has_times || req_interval > 1)) {
        if (!has_unit) {
            if (type == "Daily") unit = "Day";
            else if (type == "Monthly") unit = "Month";
            else unit = "Week";
        }
        type = "Custom";
    }

    int interval = (type == "None") ? 0 : 1;
    int times = 0;
    std::vector<int> days;
    if (type == "Custom") {
        if (unit.empty()) {
            std::string raw_unit;
            bool dummy = false;
            if (!ReadOptionalText(args, "repeat_unit", 16, dummy, raw_unit, err)) return false;
            const std::string low_unit = ToLowerAscii(raw_unit);
            if (low_unit.empty()) unit = has_days ? "Week" : "Day";
            else if (low_unit == "day" || low_unit == "days" || low_unit == "daily") unit = "Day";
            else if (low_unit == "week" || low_unit == "weeks" || low_unit == "weekly") unit = "Week";
            else if (low_unit == "month" || low_unit == "months" || low_unit == "monthly") unit = "Month";
            else {
                if (err) *err = "Unsupported repeat_unit.";
                return false;
            }
        }
        interval = has_interval ? req_interval : 1;
        if (interval < 1 || interval > 365) {
            if (err) *err = "Parameter 'repeat_interval' must be in 1..365.";
            return false;
        }
        if (has_times) {
            auto parsed = ParseExactInt64(args.at("repeat_times"));
            if (!parsed.has_value() || *parsed < 1 || *parsed > 1000) {
                if (err) *err = "Parameter 'repeat_times' must be an integer in 1..1000.";
                return false;
            }
            times = static_cast<int>(*parsed);
        }
        if (has_days) {
            const auto& arr = args.at("repeat_days_of_week");
            if (!arr.is_array()) {
                if (err) *err = "Parameter 'repeat_days_of_week' must be an array.";
                return false;
            }
            for (const auto& dval : arr) {
                auto parsed = ParseExactInt64(dval);
                if (!parsed.has_value() || *parsed < 0 || *parsed > 7) {
                    if (err) *err = "repeat_days_of_week entries must be 0..7.";
                    return false;
                }
                int day = (*parsed == 7) ? 0 : static_cast<int>(*parsed);
                if (std::find(days.begin(), days.end(), day) == days.end()) {
                    days.push_back(day);
                }
            }
            std::sort(days.begin(), days.end());
        }
    }
    if (has_end) {
        const auto& end_val = args.at("repeat_end_time");
        if (end_val.is_string()) {
            std::string s = TrimAscii(end_val.get_ref<const std::string&>());
            if (s.empty() || s.size() > 64 || HasIsoControl(s, false)) {
                if (err) *err = "Invalid repeat_end_time.";
                return false;
            }
            norm["repeat_end_time"] = s;
        } else {
            auto parsed = ParseExactInt64(end_val);
            if (!parsed.has_value() || *parsed <= 0) {
                if (err) *err = "Invalid repeat_end_time.";
                return false;
            }
            norm["repeat_end_time"] = *parsed;
        }
    }
    norm["repeat_type"] = type;
    if (!unit.empty()) norm["repeat_unit"] = unit;
    if (interval > 0) norm["repeat_interval"] = interval;
    if (times > 0) norm["repeat_times"] = times;
    if (!days.empty()) norm["repeat_days_of_week"] = days;
    return true;
}

bool ValidateToolArgs(const MeetingToolSpec& spec,
                      const json& args,
                      const MeetingToolFilter& filter,
                      json& norm,
                      std::string* err) {
    norm = json::object();
    const std::string& id = spec.id;

    if (id == "get_meeting_overview" || id == "list_participants" ||
        id == "get_telemetry_snapshot" || id == "get_client_preferences" ||
        id == "list_media_devices" || id == "get_app_update_status" ||
        id == "check_for_updates") {
        return OnlyKeys(args, {}, err);
    }

    if (id == "get_recent_chat" || id == "get_recent_transcripts" || id == "list_scheduled_meetings") {
        if (!OnlyKeys(args, {"limit"}, err)) return false;
        const int def_limit = (id == "get_recent_transcripts") ? 30 : 20;
        if (!HasNonNull(args, "limit")) {
            norm["limit"] = def_limit;
            return true;
        }
        auto lim = ParseExactInt64(args.at("limit"));
        if (!lim.has_value()) {
            if (err) *err = "Parameter 'limit' must be an integer.";
            return false;
        }
        norm["limit"] = static_cast<int>(std::clamp<int64_t>(*lim, 1, 50));
        return true;
    }

    if (id == "get_scheduled_meeting_detail") {
        if (!OnlyKeys(args, {"meeting_id"}, err)) return false;
        std::string mid;
        if (!ReadRequiredText(args, "meeting_id", 128, false, false, mid, err)) return false;
        norm["meeting_id"] = mid;
        return true;
    }

    if (id == "search_contacts") {
        if (!OnlyKeys(args, {"limit", "query", "favorites_only", "group_id", "group_name", "dept_id"}, err)) return false;
        int limit = 20;
        if (HasNonNull(args, "limit")) {
            auto lim = ParseExactInt64(args.at("limit"));
            if (!lim.has_value()) {
                if (err) *err = "Parameter 'limit' must be an integer.";
                return false;
            }
            limit = static_cast<int>(std::clamp<int64_t>(*lim, 1, 50));
        }
        norm["limit"] = limit;
        for (const char* key : {"query", "group_id", "group_name", "dept_id"}) {
            bool has = false;
            std::string val;
            if (!ReadOptionalText(args, key, 128, has, val, err)) return false;
            if (has && !val.empty()) norm[key] = val;
        }
        bool has_fav = false, fav = false;
        if (!ReadOptionalBool(args, "favorites_only", has_fav, fav, err)) return false;
        norm["favorites_only"] = has_fav ? fav : false;
        return true;
    }

    if (id == "list_contact_groups") {
        if (!OnlyKeys(args, {"include_members"}, err)) return false;
        bool has = false, inc = true;
        if (!ReadOptionalBool(args, "include_members", has, inc, err)) return false;
        norm["include_members"] = has ? inc : true;
        return true;
    }

    if (id == "list_org_departments") {
        if (!OnlyKeys(args, {"dept_id", "dept_name"}, err)) return false;
        for (const char* key : {"dept_id", "dept_name"}) {
            bool has = false;
            std::string val;
            if (!ReadOptionalText(args, key, 128, has, val, err)) return false;
            if (has && !val.empty()) norm[key] = val;
        }
        return true;
    }

    if (id == "list_contact_requests") {
        if (!OnlyKeys(args, {"status", "direction", "refresh"}, err)) return false;
        bool has_st = false, has_dir = false, has_ref = false, ref = false;
        std::string st, dir;
        if (!ReadOptionalText(args, "status", 32, has_st, st, err)) return false;
        if (!ReadOptionalText(args, "direction", 32, has_dir, dir, err)) return false;
        if (!ReadOptionalBool(args, "refresh", has_ref, ref, err)) return false;
        st = st.empty() ? "all" : ToLowerAscii(st);
        dir = dir.empty() ? "all" : ToLowerAscii(dir);
        if (st != "all" && st != "pending" && st != "accepted" && st != "rejected") {
            if (err) *err = "Parameter 'status' must be all, pending, accepted, or rejected.";
            return false;
        }
        if (dir != "all" && dir != "incoming" && dir != "outgoing") {
            if (err) *err = "Parameter 'direction' must be all, incoming, or outgoing.";
            return false;
        }
        norm["status"] = st;
        norm["direction"] = dir;
        if (has_ref) norm["refresh"] = ref;
        return true;
    }

    if (id == "get_my_profile") {
        if (!OnlyKeys(args, {"refresh"}, err)) return false;
        bool has = false, ref = false;
        if (!ReadOptionalBool(args, "refresh", has, ref, err)) return false;
        norm["refresh"] = has ? ref : false;
        return true;
    }

    if (id == "set_microphone_muted") {
        if (!OnlyKeys(args, {"muted"}, err)) return false;
        bool muted = false;
        if (!ReadRequiredBool(args, "muted", muted, err)) return false;
        norm["muted"] = muted;
        return true;
    }

    if (id == "set_camera_enabled") {
        if (!OnlyKeys(args, {"enabled"}, err)) return false;
        bool enabled = false;
        if (!ReadRequiredBool(args, "enabled", enabled, err)) return false;
        norm["enabled"] = enabled;
        return true;
    }

    if (id == "send_meeting_chat") {
        if (!OnlyKeys(args, {"message"}, err)) return false;
        std::string msg;
        if (!ReadRequiredText(args, "message", 1000, false, true, msg, err)) return false;
        norm["message"] = msg;
        return true;
    }

    if (id == "control_collaboration_state") {
        std::string act;
        if (!ReadRequiredText(args, "action", 32, false, false, act, err)) return false;
        act = ToLowerAscii(act);
        if (act == "stop_screen_share" || act == "activate_whiteboard") {
            if (!OnlyKeys(args, {"action"}, err)) return false;
            norm["action"] = act;
            return true;
        }
        if (act == "set_screen_share_quality") {
            if (!OnlyKeys(args, {"action", "resolution", "fps"}, err)) return false;
            bool has_res = false;
            std::string res;
            if (!ReadOptionalText(args, "resolution", 16, has_res, res, err)) return false;
            res = ToLowerAscii(res);
            std::optional<int64_t> fps;
            if (HasNonNull(args, "fps")) {
                fps = ParseExactInt64(args.at("fps"));
                if (!fps.has_value()) {
                    if (err) *err = "Parameter 'fps' must be an integer.";
                    return false;
                }
            }
            if (filter.platform == ToolPlatformProfile::Mobile) {
                const bool ok = (res == "1080p" && fps == 30) || (res == "1440p" && fps == 20);
                if (!ok) {
                    if (err) *err = "Screen share preset unavailable on mobile.";
                    return false;
                }
            } else {
                const std::string eff_res = res.empty() ? "auto" : res;
                const int64_t eff_fps = fps.value_or(20);
                const bool ok_res = (eff_res == "auto" || eff_res == "720p" || eff_res == "1080p" ||
                                     eff_res == "1440p" || eff_res == "native" || eff_res == "2160p");
                const bool ok_fps = (eff_fps == 15 || eff_fps == 20 || eff_fps == 30);
                if (!ok_res || !ok_fps) {
                    if (err) *err = "Invalid screen share resolution or fps.";
                    return false;
                }
                res = eff_res;
                fps = eff_fps;
            }
            norm["action"] = act;
            norm["resolution"] = res;
            norm["fps"] = *fps;
            return true;
        }
        if (err) *err = "Unsupported collaboration action.";
        return false;
    }

    if (id == "leave_meeting") {
        if (!OnlyKeys(args, {"end_for_all"}, err)) return false;
        bool has = false, end_all = false;
        if (!ReadOptionalBool(args, "end_for_all", has, end_all, err)) return false;
        if (end_all && !filter.is_host) {
            if (err) *err = "Host permission required to end meeting for all.";
            return false;
        }
        norm["end_for_all"] = end_all;
        return true;
    }

    if (id == "moderate_participants") {
        std::string act;
        if (!ReadRequiredText(args, "action", 32, false, false, act, err)) return false;
        act = ToLowerAscii(act);
        norm["action"] = act;
        if (act == "mute_all") {
            if (!OnlyKeys(args, {"action", "muted", "allow_self_unmute"}, err)) return false;
            bool hm = false, muted = true, ha = false, allow_self = true;
            if (!ReadOptionalBool(args, "muted", hm, muted, err)) return false;
            if (!ReadOptionalBool(args, "allow_self_unmute", ha, allow_self, err)) return false;
            norm["muted"] = hm ? muted : true;
            norm["allow_self_unmute"] = ha ? allow_self : true;
            return true;
        }
        if (act == "whiteboard_access") {
            if (!OnlyKeys(args, {"action", "whiteboard_locked", "whiteboard_writers_open"}, err)) return false;
            bool hl = false, locked = false, ho = false, open = false;
            if (!ReadOptionalBool(args, "whiteboard_locked", hl, locked, err)) return false;
            if (!ReadOptionalBool(args, "whiteboard_writers_open", ho, open, err)) return false;
            if (!hl && !ho) {
                if (err) *err = "Specify whiteboard_locked or whiteboard_writers_open.";
                return false;
            }
            if (hl) norm["whiteboard_locked"] = locked;
            if (ho) norm["whiteboard_writers_open"] = open;
            return true;
        }
        if (act == "set_participant_mic" || act == "set_participant_camera" ||
            act == "transfer_host" || act == "kick_participant") {
            std::string target_id;
            if (!ReadRequiredText(args, "target_user_id", 128, false, false, target_id, err)) return false;
            if (target_id.rfind("lk-agent-", 0) == 0) {
                if (err) *err = "Cannot moderate agent participant.";
                return false;
            }
            norm["target_user_id"] = target_id;
            if (act == "set_participant_mic" || act == "set_participant_camera") {
                if (!OnlyKeys(args, {"action", "target_user_id", "enabled"}, err)) return false;
                bool enabled = false;
                if (!ReadRequiredBool(args, "enabled", enabled, err)) return false;
                norm["enabled"] = enabled;
                return true;
            }
            if (act == "transfer_host") {
                return OnlyKeys(args, {"action", "target_user_id"}, err);
            }
            if (!OnlyKeys(args, {"action", "target_user_id", "reason"}, err)) return false;
            bool hr = false;
            std::string reason;
            if (!ReadOptionalText(args, "reason", 128, hr, reason, err)) return false;
            if (hr && !reason.empty()) norm["reason"] = reason;
            return true;
        }
        if (err) *err = "Unsupported moderation action.";
        return false;
    }

    if (id == "update_client_preferences") {
        static const std::vector<const char*> kAllKeys{
            "enable_microphone_on_join", "enable_camera_on_join", "enable_speaker_on_join",
            "echo_cancellation", "noise_suppression", "auto_gain_control",
            "push_to_talk_when_muted", "mirror_mode", "receive_resolution_match",
            "video_encoder_preference", "camera_video_codec", "screen_share_video_codec",
            "video_capture_width", "video_capture_height", "video_capture_fps",
            "screen_share_resolution", "screen_share_fps", "show_active_speaker",
            "show_danmaku", "participant_name_display", "stay_in_meeting_when_locked",
            "quit_on_main_window_close", "screen_share_presentation_mode",
            "screen_share_exclude_self_windows", "screen_share_show_region_border",
            "screen_share_auto_collapse_toolbar", "screen_share_show_floating_video",
            "screen_share_floating_video_mode", "quick_meetings_e2ee", "screen_share_e2ee",
            "meeting_details_e2ee", "all_meetings_e2ee", "clear_e2ee_key", "theme",
            "visual_effect_mode", "panel_opacity_percent",
            "language", "audio_route", "keep_screen_on", "prefer_front_camera",
            "share_privacy_shield", "copilot_auto_captions", "copilot_translate",
            "copilot_auto_minutes", "camera_device_id", "microphone_device_id",
            "speaker_device_id", "copilot_profile_name", "copilot_temperature",
            "copilot_max_context_messages", "copilot_send_context_by_default",
        };
        const auto& allowed = (filter.platform == ToolPlatformProfile::Mobile) ? MobilePrefKeys() : kAllKeys;
        if (!OnlyKeysVec(args, allowed, err)) return false;

        for (const char* bkey : {
                 "enable_microphone_on_join", "enable_camera_on_join", "enable_speaker_on_join",
                 "echo_cancellation", "noise_suppression", "auto_gain_control",
                 "push_to_talk_when_muted", "show_active_speaker", "show_danmaku", "stay_in_meeting_when_locked",
                 "quit_on_main_window_close", "screen_share_exclude_self_windows",
                 "screen_share_show_region_border", "screen_share_auto_collapse_toolbar",
                 "screen_share_show_floating_video", "quick_meetings_e2ee", "screen_share_e2ee",
                 "meeting_details_e2ee", "all_meetings_e2ee", "clear_e2ee_key",
                 "keep_screen_on", "prefer_front_camera", "share_privacy_shield",
                 "copilot_auto_captions", "copilot_translate", "copilot_auto_minutes",
                 "copilot_send_context_by_default"}) {
            bool has = false, val = false;
            if (!ReadOptionalBool(args, bkey, has, val, err)) return false;
            if (has) norm[bkey] = val;
        }
        if (HasNonNull(args, "mirror_mode")) {
            std::string raw;
            bool has = false;
            if (!ReadOptionalText(args, "mirror_mode", 32, has, raw, err)) return false;
            raw = ToLowerAscii(raw);
            if (raw != "off" && raw != "none" && raw != "local_only" && raw != "local" &&
                raw != "local_and_remote" && raw != "all" && raw != "both") {
                if (err) *err = "Invalid mirror_mode.";
                return false;
            }
            norm["mirror_mode"] = raw;
        }
        if (HasNonNull(args, "theme")) {
            std::string raw;
            bool has = false;
            if (!ReadOptionalText(args, "theme", 32, has, raw, err)) return false;
            raw = ToLowerAscii(raw);
            if (raw == "auto" || raw == "follow_system") raw = "system";
            const bool valid = (filter.platform == ToolPlatformProfile::Mobile)
                ? (raw == "system" || raw == "dark" || raw == "obsidian" || raw == "teal" ||
                   raw == "light" || raw == "business_light")
                : (raw == "system" || raw == "light" || raw == "dark" || raw == "teal");
            if (!valid) {
                if (err) *err = "Unsupported theme.";
                return false;
            }
            norm["theme"] = raw;
        }
        if (HasNonNull(args, "visual_effect_mode")) {
            std::string raw;
            bool has = false;
            if (!ReadOptionalText(args, "visual_effect_mode", 32, has, raw, err)) return false;
            raw = ToLowerAscii(raw);
            if (raw == "simple") raw = "off";
            if (raw != "off" && raw != "nebula" && raw != "tide" && raw != "aurora" &&
                raw != "orbit" && raw != "bokeh" && raw != "contours") {
                if (err) *err = "Unsupported visual_effect_mode.";
                return false;
            }
            norm["visual_effect_mode"] = raw;
        }
        if (HasNonNull(args, "panel_opacity_percent")) {
            auto pct = ParseExactInt64(args.at("panel_opacity_percent"));
            if (!pct.has_value() || *pct < 40 || *pct > 100) {
                if (err) *err = "Parameter 'panel_opacity_percent' must be an integer in 40..100.";
                return false;
            }
            norm["panel_opacity_percent"] = *pct;
        }
        if (HasNonNull(args, "audio_route")) {
            std::string raw;
            bool has = false;
            if (!ReadOptionalText(args, "audio_route", 32, has, raw, err)) return false;
            raw = ToLowerAscii(raw);
            if (raw != "speaker" && raw != "bluetooth" && raw != "bluetooth_sco" &&
                raw != "earpiece" && raw != "system" && raw != "system_default" &&
                raw != "wired" && raw != "wired_headset" && raw != "nearlink" &&
                raw != "usb" && raw != "usb_audio") {
                if (err) *err = "Unsupported audio_route.";
                return false;
            }
            norm["audio_route"] = raw;
        }
        if (HasNonNull(args, "camera_video_codec")) {
            std::string raw;
            bool has = false;
            if (!ReadOptionalText(args, "camera_video_codec", 32, has, raw, err)) return false;
            raw = ToLowerAscii(raw);
            if (raw != "auto" && raw != "h264" && raw != "h.264" && raw != "avc" &&
                raw != "h265" && raw != "h.265" && raw != "hevc" &&
                raw != "av1" && raw != "vp8" && raw != "vp9") {
                if (err) *err = "Unsupported camera_video_codec.";
                return false;
            }
            norm["camera_video_codec"] = raw;
        }
        if (HasNonNull(args, "screen_share_resolution") || HasNonNull(args, "screen_share_fps")) {
            std::string res;
            bool has_res = false;
            if (!ReadOptionalText(args, "screen_share_resolution", 16, has_res, res, err)) return false;
            res = ToLowerAscii(res);
            std::optional<int64_t> fps;
            if (HasNonNull(args, "screen_share_fps")) {
                fps = ParseExactInt64(args.at("screen_share_fps"));
                if (!fps.has_value()) {
                    if (err) *err = "Parameter 'screen_share_fps' must be an integer.";
                    return false;
                }
            }
            if (filter.platform == ToolPlatformProfile::Mobile) {
                const bool ok =
                    (res == "1080p" && (!fps.has_value() || *fps == 30)) ||
                    (res == "1440p" && (!fps.has_value() || *fps == 20)) ||
                    (res.empty() && (fps == 30 || fps == 20));
                if (!ok) {
                    if (err) *err = "Unsupported mobile share preset.";
                    return false;
                }
            } else {
                if (has_res && res != "auto" && res != "720p" && res != "1080p" &&
                    res != "1440p" && res != "native" && res != "2160p") {
                    if (err) *err = "Unsupported screen_share_resolution.";
                    return false;
                }
                if (fps.has_value() && *fps != 15 && *fps != 20 && *fps != 30) {
                    if (err) *err = "Parameter 'screen_share_fps' must be 15, 20, or 30.";
                    return false;
                }
            }
            if (has_res) norm["screen_share_resolution"] = res;
            if (fps.has_value()) norm["screen_share_fps"] = *fps;
        }
        if (HasNonNull(args, "copilot_temperature")) {
            const auto& tv = args.at("copilot_temperature");
            if (!tv.is_number() || tv.get<double>() < 0.0 || tv.get<double>() > 2.0) {
                if (err) *err = "Parameter 'copilot_temperature' must be between 0.0 and 2.0.";
                return false;
            }
            norm["copilot_temperature"] = tv.get<double>();
        }
        if (HasNonNull(args, "copilot_max_context_messages")) {
            auto cnt = ParseExactInt64(args.at("copilot_max_context_messages"));
            if (!cnt.has_value() || *cnt < 2 || *cnt > 64) {
                if (err) *err = "Parameter 'copilot_max_context_messages' must be 2..64.";
                return false;
            }
            norm["copilot_max_context_messages"] = *cnt;
        }
        if (HasNonNull(args, "video_capture_fps")) {
            auto fps = ParseExactInt64(args.at("video_capture_fps"));
            if (!fps.has_value() || (*fps != 15 && *fps != 24 && *fps != 30 && *fps != 60)) {
                if (err) *err = "Parameter 'video_capture_fps' must be 15, 24, 30, or 60.";
                return false;
            }
            norm["video_capture_fps"] = *fps;
        }
        for (const char* ikey : {"video_capture_width", "video_capture_height"}) {
            if (HasNonNull(args, ikey)) {
                auto val = ParseExactInt64(args.at(ikey));
                if (!val.has_value() || *val < 0 || *val > 7680) {
                    if (err) *err = std::string("Invalid ") + ikey;
                    return false;
                }
                norm[ikey] = *val;
            }
        }
        for (const char* skey : {
                 "receive_resolution_match", "video_encoder_preference", "screen_share_video_codec",
                 "participant_name_display", "screen_share_presentation_mode",
                 "screen_share_floating_video_mode", "language", "camera_device_id",
                 "microphone_device_id", "speaker_device_id", "copilot_profile_name"}) {
            bool has = false;
            std::string val;
            if (!ReadOptionalText(args, skey, 256, has, val, err)) return false;
            if (has) norm[skey] = val;
        }
        if (norm.empty()) {
            if (err) *err = "Specify at least one preference to update.";
            return false;
        }
        return true;
    }

    if (id == "control_app_update") {
        if (!OnlyKeys(args, {"action"}, err)) return false;
        std::string act;
        if (!ReadRequiredText(args, "action", 16, false, false, act, err)) return false;
        act = ToLowerAscii(act);
        if (act != "download" && act != "install" && act != "cancel") {
            if (err) *err = "Parameter 'action' must be download, install, or cancel.";
            return false;
        }
        if (act == "install" && filter.in_meeting) {
            if (err) *err = "Cannot install software update while in an active meeting.";
            return false;
        }
        norm["action"] = act;
        return true;
    }

    if (id == "join_or_start_meeting") {
        if (!OnlyKeys(args,
                      {"mode", "meeting_id", "password", "display_name", "title",
                       "duration_minutes", "enable_microphone_on_join", "enable_camera_on_join"},
                      err)) {
            return false;
        }
        std::string mode;
        if (!ReadRequiredText(args, "mode", 24, false, false, mode, err)) return false;
        mode = ToLowerAscii(mode);
        norm["mode"] = mode;

        bool has_dn = false;
        std::string dn;
        if (!ReadOptionalText(args, "display_name", 64, has_dn, dn, err)) return false;
        if (has_dn && !dn.empty()) norm["display_name"] = dn;

        for (const char* bkey : {"enable_microphone_on_join", "enable_camera_on_join"}) {
            bool has = false, val = false;
            if (!ReadOptionalBool(args, bkey, has, val, err)) return false;
            if (has) norm[bkey] = val;
        }

        if (mode == "join") {
            if (HasNonNull(args, "duration_minutes")) {
                if (err) *err = "duration_minutes is not valid for mode='join'.";
                return false;
            }
            std::string raw_mid;
            if (!ReadRequiredText(args, "meeting_id", 64, false, false, raw_mid, err)) return false;
            std::string mid = NormalizeMeetingId(raw_mid);
            if (mid.empty()) {
                if (err) *err = "Invalid meeting_id.";
                return false;
            }
            norm["meeting_id"] = mid;
            bool ht = false, hp = false;
            std::string title, pwd;
            if (!ReadOptionalText(args, "title", 128, ht, title, err)) return false;
            if (!ReadOptionalText(args, "password", 64, hp, pwd, err)) return false;
            if (ht && !title.empty()) norm["title"] = title;
            if (hp && !pwd.empty()) norm["password"] = pwd;
            return true;
        }
        if (mode == "quick_meeting") {
            if (HasNonNull(args, "meeting_id") || HasNonNull(args, "password")) {
                if (err) *err = "meeting_id/password are not valid for mode='quick_meeting'.";
                return false;
            }
            bool ht = false;
            std::string title;
            if (!ReadOptionalText(args, "title", 128, ht, title, err)) return false;
            if (ht && !title.empty()) norm["title"] = title;
            int mins = 60;
            if (HasNonNull(args, "duration_minutes")) {
                auto parsed = ParseExactInt64(args.at("duration_minutes"));
                if (!parsed.has_value() || *parsed < 15 || *parsed > 480) {
                    if (err) *err = "duration_minutes must be 15..480.";
                    return false;
                }
                mins = static_cast<int>(*parsed);
            }
            norm["duration_minutes"] = mins;
            return true;
        }
        if (err) *err = "Unsupported join_or_start_meeting mode.";
        return false;
    }

    if (id == "schedule_meeting" || id == "update_scheduled_meeting") {
        const bool is_update = (id == "update_scheduled_meeting");
        static const std::vector<const char*> kSchedKeys{
            "title", "start_time", "duration_minutes", "time_zone", "password",
            "repeat_type", "repeat_unit", "repeat_interval", "repeat_days_of_week",
            "repeat_end_time", "repeat_times", "disable_camera_on_join",
            "disable_microphone_on_join", "allow_early_join", "invitee_user_ids",
            "meeting_id",
        };
        if (!OnlyKeysVec(args, kSchedKeys, err)) return false;
        if (!is_update && args.contains("meeting_id")) {
            if (err) *err = "Unexpected parameter: meeting_id";
            return false;
        }
        if (is_update) {
            std::string mid;
            if (!ReadRequiredText(args, "meeting_id", 64, false, false, mid, err)) return false;
            norm["meeting_id"] = mid;
        }
        bool has_tz = false;
        std::string tz;
        if (!ReadOptionalText(args, "time_zone", 64, has_tz, tz, err)) return false;
        if (has_tz && !tz.empty()) norm["time_zone"] = tz;

        if (is_update) {
            if (HasNonNull(args, "title")) {
                std::string title;
                if (!ReadRequiredText(args, "title", 128, false, false, title, err)) return false;
                norm["title"] = title;
            }
        } else {
            bool ht = false;
            std::string title;
            if (!ReadOptionalText(args, "title", 128, ht, title, err)) return false;
            if (ht && !title.empty()) norm["title"] = title;
            if (!HasNonNull(args, "start_time")) {
                if (err) *err = "Missing required parameter 'start_time'.";
                return false;
            }
        }
        if (HasNonNull(args, "start_time")) {
            const auto& st = args.at("start_time");
            if (st.is_string()) {
                std::string s = TrimAscii(st.get_ref<const std::string&>());
                if (s.empty() || s.size() > 64 || HasIsoControl(s, false)) {
                    if (err) *err = "Invalid start_time string.";
                    return false;
                }
                norm["start_time"] = s;
            } else {
                auto parsed = ParseExactInt64(st);
                if (!parsed.has_value() || *parsed <= 0) {
                    if (err) *err = "Invalid start_time timestamp.";
                    return false;
                }
                norm["start_time"] = *parsed;
            }
        }
        if (!is_update || HasNonNull(args, "duration_minutes")) {
            int mins = 60;
            if (HasNonNull(args, "duration_minutes")) {
                auto parsed = ParseExactInt64(args.at("duration_minutes"));
                if (!parsed.has_value() || *parsed < 1 || *parsed > 10080) {
                    if (err) *err = "duration_minutes must be 1..10080.";
                    return false;
                }
                mins = static_cast<int>(*parsed);
            }
            norm["duration_minutes"] = mins;
        }
        if (HasNonNull(args, "password")) {
            std::string pwd;
            bool hp = false;
            if (!ReadOptionalText(args, "password", 64, hp, pwd, err)) return false;
            norm["password"] = pwd;
        }
        for (const char* bkey : {"disable_camera_on_join", "disable_microphone_on_join", "allow_early_join"}) {
            bool has = false, val = false;
            if (!ReadOptionalBool(args, bkey, has, val, err)) return false;
            if (has) norm[bkey] = val;
        }
        if (HasNonNull(args, "invitee_user_ids")) {
            std::vector<std::string> ids;
            if (!ValidateStringArray(args, "invitee_user_ids", 100, 128, ids, err)) return false;
            norm["invitee_user_ids"] = ids;
        }
        const bool repeat_present = HasNonNull(args, "repeat_type") || HasNonNull(args, "repeat_unit") ||
                                    HasNonNull(args, "repeat_interval") || HasNonNull(args, "repeat_days_of_week") ||
                                    HasNonNull(args, "repeat_end_time") || HasNonNull(args, "repeat_times");
        if (repeat_present) {
            if (!ValidateRepeatFields(args, norm, err)) return false;
        }
        if (is_update && norm.size() <= 1) {
            if (err) *err = "Specify at least one field to update.";
            return false;
        }
        return true;
    }

    if (id == "cancel_scheduled_meeting") {
        if (!OnlyKeys(args, {"meeting_id", "title"}, err)) return false;
        std::string mid;
        if (!ReadRequiredText(args, "meeting_id", 64, false, false, mid, err)) return false;
        norm["meeting_id"] = mid;
        bool ht = false;
        std::string title;
        if (!ReadOptionalText(args, "title", 128, ht, title, err)) return false;
        if (ht && !title.empty()) norm["title"] = title;
        return true;
    }

    if (id == "manage_contact_group") {
        if (!OnlyKeys(args, {"action", "name", "group_id", "current_name", "sort_order"}, err)) return false;
        std::string act;
        if (!ReadRequiredText(args, "action", 16, false, false, act, err)) return false;
        act = ToLowerAscii(act);
        norm["action"] = act;
        if (act == "create") {
            std::string name;
            if (!ReadRequiredText(args, "name", 32, false, false, name, err)) return false;
            norm["name"] = name;
            return true;
        }
        if (act == "rename") {
            std::string new_name;
            if (!ReadRequiredText(args, "name", 32, false, false, new_name, err)) return false;
            bool hgid = false, hcur = false;
            std::string gid, cur;
            if (!ReadOptionalText(args, "group_id", 64, hgid, gid, err)) return false;
            if (!ReadOptionalText(args, "current_name", 32, hcur, cur, err)) return false;
            if (gid.empty() && cur.empty()) {
                if (err) *err = "Specify group_id or current_name.";
                return false;
            }
            if (!gid.empty()) norm["group_id"] = gid;
            if (!cur.empty()) norm["current_name"] = cur;
            norm["name"] = new_name;
            return true;
        }
        if (act == "reorder" || act == "delete") {
            bool hgid = false, hcur = false, hname = false;
            std::string gid, cur, name;
            if (!ReadOptionalText(args, "group_id", 64, hgid, gid, err)) return false;
            if (!ReadOptionalText(args, "current_name", 32, hcur, cur, err)) return false;
            if (!ReadOptionalText(args, "name", 32, hname, name, err)) return false;
            if (gid.empty() && cur.empty() && name.empty()) {
                if (err) *err = "Specify group_id or group name.";
                return false;
            }
            if (!gid.empty()) norm["group_id"] = gid;
            if (!cur.empty()) norm["current_name"] = cur;
            if (!name.empty()) norm["name"] = name;
            if (act == "reorder") {
                if (!HasNonNull(args, "sort_order")) {
                    if (err) *err = "Missing sort_order.";
                    return false;
                }
                auto ord = ParseExactInt64(args.at("sort_order"));
                if (!ord.has_value() || *ord < 0) {
                    if (err) *err = "sort_order must be >= 0.";
                    return false;
                }
                norm["sort_order"] = *ord;
            }
            return true;
        }
        if (err) *err = "Unsupported group action.";
        return false;
    }

    if (id == "update_contact_relation") {
        if (!OnlyKeys(args,
                      {"target_user_id", "action", "is_favorite", "remark", "is_blocked",
                       "group_ids", "group_names", "add_group_ids", "add_group_names",
                       "remove_group_ids", "remove_group_names"},
                      err)) {
            return false;
        }
        std::string uid;
        if (!ReadRequiredText(args, "target_user_id", 128, false, false, uid, err)) return false;
        bool hact = false;
        std::string act;
        if (!ReadOptionalText(args, "action", 16, hact, act, err)) return false;
        act = act.empty() ? "update" : ToLowerAscii(act);
        if (act != "update" && act != "remove") {
            if (err) *err = "Unsupported contact action.";
            return false;
        }
        norm["action"] = act;
        norm["target_user_id"] = uid;
        if (act == "remove") {
            return OnlyKeys(args, {"target_user_id", "action"}, err);
        }
        for (const char* bkey : {"is_favorite", "is_blocked"}) {
            bool has = false, val = false;
            if (!ReadOptionalBool(args, bkey, has, val, err)) return false;
            if (has) norm[bkey] = val;
        }
        if (HasNonNull(args, "remark")) {
            std::string r;
            bool hr = false;
            if (!ReadOptionalText(args, "remark", 64, hr, r, err)) return false;
            norm["remark"] = r;
        }
        const bool has_replace = HasNonNull(args, "group_ids") || HasNonNull(args, "group_names");
        const bool has_delta = HasNonNull(args, "add_group_ids") || HasNonNull(args, "add_group_names") ||
                               HasNonNull(args, "remove_group_ids") || HasNonNull(args, "remove_group_names");
        if (has_replace && has_delta) {
            if (err) *err = "Cannot mix group replacement with add/remove group deltas.";
            return false;
        }
        for (const char* akey : {"group_ids", "group_names", "add_group_ids",
                                 "add_group_names", "remove_group_ids", "remove_group_names"}) {
            if (HasNonNull(args, akey)) {
                std::vector<std::string> items;
                if (!ValidateStringArray(args, akey, 100, 128, items, err)) return false;
                norm[akey] = items;
            }
        }
        if (norm.size() <= 2) {
            if (err) *err = "Specify at least one contact relation change.";
            return false;
        }
        return true;
    }

    if (id == "manage_contact_request") {
        if (!OnlyKeys(args,
                      {"action", "target_user_id", "account_or_keyword",
                       "greeting", "request_id", "from_user_id"},
                      err)) {
            return false;
        }
        std::string act;
        if (!ReadRequiredText(args, "action", 16, false, false, act, err)) return false;
        act = ToLowerAscii(act);
        norm["action"] = act;
        if (act == "send") {
            bool ht = false, hk = false, hg = false;
            std::string uid, kw, greet;
            if (!ReadOptionalText(args, "target_user_id", 128, ht, uid, err)) return false;
            if (!ReadOptionalText(args, "account_or_keyword", 128, hk, kw, err)) return false;
            if (!ReadOptionalText(args, "greeting", 120, hg, greet, err)) return false;
            if (uid.empty() && kw.empty()) {
                if (err) *err = "Specify target_user_id or account_or_keyword.";
                return false;
            }
            if (!uid.empty()) norm["target_user_id"] = uid;
            if (!kw.empty()) norm["account_or_keyword"] = kw;
            if (!greet.empty()) norm["greeting"] = greet;
            return true;
        }
        if (act == "accept" || act == "reject") {
            bool hr = false, hf = false;
            std::string rid, fid;
            if (!ReadOptionalText(args, "request_id", 128, hr, rid, err)) return false;
            if (!ReadOptionalText(args, "from_user_id", 128, hf, fid, err)) return false;
            if (rid.empty() && fid.empty()) {
                if (err) *err = "Specify request_id or from_user_id.";
                return false;
            }
            if (!rid.empty()) norm["request_id"] = rid;
            if (!fid.empty()) norm["from_user_id"] = fid;
            return true;
        }
        if (err) *err = "Unsupported contact request action.";
        return false;
    }

    if (id == "update_my_profile") {
        if (args.contains("employee_no") || args.contains("employeeNo") ||
            args.contains("job_title") || args.contains("jobTitle")) {
            if (err) *err = "employee_no and job_title are not editable by self.";
            return false;
        }
        if (!OnlyKeys(args, {"nickname", "email", "phone", "signature", "bio"}, err)) return false;
        if (HasNonNull(args, "nickname")) {
            std::string nick;
            if (!ReadRequiredText(args, "nickname", 64, false, false, nick, err)) return false;
            norm["nickname"] = nick;
        }
        if (HasNonNull(args, "email")) {
            bool has = false;
            std::string email;
            if (!ReadOptionalText(args, "email", 128, has, email, err)) return false;
            norm["email"] = email;
        }
        if (HasNonNull(args, "phone")) {
            bool has = false;
            std::string phone;
            if (!ReadOptionalText(args, "phone", 32, has, phone, err)) return false;
            norm["phone"] = phone;
        }
        const char* sig_key = HasNonNull(args, "signature") ? "signature"
                                                            : (HasNonNull(args, "bio") ? "bio" : nullptr);
        if (sig_key != nullptr) {
            bool has = false;
            std::string sig;
            if (!ReadOptionalText(args, sig_key, 128, has, sig, err)) return false;
            norm["signature"] = sig;
        }
        if (norm.empty()) {
            if (err) *err = "Specify at least one profile field to update.";
            return false;
        }
        return true;
    }

    if (id == "call_contact") {
        if (!OnlyKeys(args, {"target_user_id", "media_type"}, err)) return false;
        std::string uid;
        if (!ReadRequiredText(args, "target_user_id", 128, false, false, uid, err)) return false;
        bool hm = false;
        std::string media;
        if (!ReadOptionalText(args, "media_type", 16, hm, media, err)) return false;
        media = media.empty() ? "video" : ToLowerAscii(media);
        if (media != "audio" && media != "video") {
            if (err) *err = "Parameter 'media_type' must be audio or video.";
            return false;
        }
        norm["target_user_id"] = uid;
        norm["media_type"] = media;
        return true;
    }

    if (err) *err = "Unhandled tool specification.";
    return false;
}

} // namespace

const std::vector<MeetingToolSpec>& AllMeetingToolSpecs() {
    static const std::vector<MeetingToolSpec> kCatalog = BuildCatalog();
    return kCatalog;
}

const MeetingToolSpec* FindMeetingToolSpec(std::string_view tool_id) {
    for (const auto& spec : AllMeetingToolSpecs()) {
        if (spec.id == tool_id) {
            return &spec;
        }
    }
    return nullptr;
}

bool IsToolAvailable(const MeetingToolSpec& spec,
                     const MeetingToolFilter& filter,
                     std::string* out_block_code,
                     std::string* out_error) {
    auto fail = [&](const char* code, const char* msg) {
        if (out_block_code) *out_block_code = code;
        if (out_error) *out_error = msg;
        return false;
    };

    if (spec.availability == ToolAvailability::InMeeting) {
        if (!filter.in_meeting) {
            return fail("not_in_meeting", "Tool is only available during an active meeting.");
        }
        if (filter.encrypted_meeting && !filter.e2ee_context_authorized) {
            return fail("e2ee_authorization_required",
                        "End-to-end encrypted meeting: authorize AI context sharing first.");
        }
        if (!filter.allow_in_meeting_tools) {
            return fail("in_meeting_tools_disabled", "In-meeting assistant tools are disabled.");
        }
    } else if (spec.availability == ToolAvailability::LobbyOnly && filter.in_meeting) {
        return fail("already_in_meeting", "Tool is only available outside an active meeting.");
    }

    if (spec.is_write && !filter.writes_enabled) {
        return fail("write_disabled", "Write tools are disabled.");
    }
    if (spec.host_only && !filter.is_host) {
        return fail("host_required", "Host permission is required.");
    }
    if (spec.requires_account && !filter.account_directory_allowed) {
        return fail("account_required", "Signed-in Cohavora account is required.");
    }
    if (spec.scope == ToolScope::ClientGlobal && !filter.client_prefs_allowed) {
        return fail("client_prefs_disabled", "Client preference tools are disabled.");
    }
    return true;
}

std::string ListMeetingToolsJson(const MeetingToolFilter& filter) {
    json arr = json::array();
    for (const auto& spec : AllMeetingToolSpecs()) {
        if (!IsToolAvailable(spec, filter)) {
            continue;
        }
        json params = json::parse(spec.parameters_json, nullptr, false);
        if (params.is_discarded()) {
            params = json::object();
        } else if (filter.platform == ToolPlatformProfile::Mobile &&
                   spec.id == "update_client_preferences" &&
                   params.contains("properties") &&
                   params["properties"].is_object()) {
            json filtered_props = json::object();
            const auto& src_props = params["properties"];
            for (const char* key : MobilePrefKeys()) {
                if (src_props.contains(key)) {
                    filtered_props[key] = src_props[key];
                }
            }
            params["properties"] = std::move(filtered_props);
        }
        arr.push_back(json{
            {"type", "function"},
            {"function", json{
                {"name", spec.id},
                {"description", spec.description},
                {"parameters", std::move(params)},
            }},
        });
    }
    return arr.dump();
}

ToolCallValidationResult ValidateMeetingToolCall(std::string_view tool_name,
                                                 std::string_view arguments_json,
                                                 const MeetingToolFilter& filter) {
    ToolCallValidationResult res;
    res.tool_id = std::string(tool_name);
    const MeetingToolSpec* spec = FindMeetingToolSpec(tool_name);
    if (!spec) {
        res.block_code = "unknown_tool";
        res.error_message = "Tool unavailable.";
        return res;
    }
    res.is_write = spec->is_write;
    if (!IsToolAvailable(*spec, filter, &res.block_code, &res.error_message)) {
        return res;
    }
    if (arguments_json.size() > kMaxRawArgumentsBytes) {
        res.block_code = "invalid_arguments";
        res.error_message = "Arguments exceed 4096-byte limit.";
        return res;
    }
    json args = arguments_json.empty()
                    ? json::object()
                    : json::parse(arguments_json.begin(), arguments_json.end(), nullptr, false);
    if (args.is_discarded() || !args.is_object()) {
        res.block_code = "invalid_arguments";
        res.error_message = "Arguments must be a JSON object.";
        return res;
    }
    json norm;
    std::string err;
    if (!ValidateToolArgs(*spec, args, filter, norm, &err)) {
        res.block_code = "invalid_arguments";
        res.error_message = std::move(err);
        return res;
    }
    res.valid = true;
    res.normalized_args_json = norm.dump();
    return res;
}

ToolCallValidationResult ValidateRawToolInvocationJson(std::string_view invocation_json,
                                                       const MeetingToolFilter& filter) {
    ToolCallValidationResult res;
    if (invocation_json.empty() || invocation_json.size() > 16384) {
        res.block_code = "invalid_arguments";
        res.error_message = "Invocation JSON is empty or exceeds size limit.";
        return res;
    }
    json call = json::parse(invocation_json.begin(), invocation_json.end(), nullptr, false);
    if (call.is_discarded() || !call.is_object()) {
        res.block_code = "invalid_arguments";
        res.error_message = "Invocation must be a JSON object.";
        return res;
    }
    auto id_it = call.find("id");
    if (id_it == call.end() || !id_it->is_string() ||
        !IsValidCallId(id_it->get_ref<const std::string&>())) {
        res.block_code = "invalid_arguments";
        res.error_message = "Invalid tool call id.";
        return res;
    }
    const std::string call_id = id_it->get<std::string>();
    auto fn_it = call.find("function");
    if (fn_it == call.end() || !fn_it->is_object()) {
        res.block_code = "invalid_arguments";
        res.error_message = "Missing function object.";
        return res;
    }
    auto name_it = fn_it->find("name");
    if (name_it == fn_it->end() || !name_it->is_string()) {
        res.block_code = "invalid_arguments";
        res.error_message = "Missing function.name.";
        return res;
    }
    auto args_it = fn_it->find("arguments");
    std::string raw_args;
    if (args_it == fn_it->end()) {
        res.block_code = "invalid_arguments";
        res.error_message = "Missing function.arguments.";
        return res;
    }
    if (args_it->is_string()) {
        raw_args = args_it->get<std::string>();
    } else if (args_it->is_object()) {
        raw_args = args_it->dump();
    } else {
        res.block_code = "invalid_arguments";
        res.error_message = "function.arguments must be a string or object.";
        return res;
    }
    res = ValidateMeetingToolCall(name_it->get_ref<const std::string&>(), raw_args, filter);
    res.call_id = call_id;
    return res;
}

bool CheckE2eeAttachmentAllowed(bool in_meeting,
                                bool encrypted_meeting,
                                bool e2ee_authorized,
                                bool has_images,
                                bool has_meeting_context_chips,
                                std::string* out_error) {
    if (!in_meeting || !encrypted_meeting || e2ee_authorized) {
        return true;
    }
    if (has_images) {
        if (out_error) {
            *out_error = "End-to-end encrypted meeting: authorize AI sharing before sending images.";
        }
        return false;
    }
    if (has_meeting_context_chips) {
        if (out_error) {
            *out_error = "End-to-end encrypted meeting: authorize AI sharing before attaching meeting context.";
        }
        return false;
    }
    return true;
}

} // namespace cohavora::agent_core
