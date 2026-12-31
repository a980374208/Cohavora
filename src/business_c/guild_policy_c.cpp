// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "business_c_common.h"

#include "src/core/guild/dnd_schedule_policy.h"
#include "src/core/guild/guild_templates.h"
#include "src/core/guild/message_history_policy.h"
#include "src/core/guild/participant_audio_gain.h"
#include "src/core/guild/voice_mute_deafen_policy.h"
#include "src/core/guild/workspace_mode_policy.h"
#include "src/core/net_protocol/user_event_stream_protocol.h"

#include <nlohmann/json.hpp>
#include <string>
#include <unordered_set>
#include <vector>

namespace {
using namespace cohavora::business_c;
using namespace cohavora::guild;

VoiceSelfAudioState ToCoreVoiceState(const cohavora_voice_self_audio_state& c_state) noexcept {
    VoiceSelfAudioState s;
    s.self_muted = c_state.self_muted != 0;
    s.self_deafened = c_state.self_deafened != 0;
    s.pre_deafen_muted = c_state.pre_deafen_muted != 0;
    return s;
}

void FillCVoiceState(
    const VoiceSelfAudioState& src,
    cohavora_voice_self_audio_state* dst) noexcept {
    dst->struct_size = sizeof(*dst);
    dst->self_muted = src.self_muted ? 1u : 0u;
    dst->self_deafened = src.self_deafened ? 1u : 0u;
    dst->pre_deafen_muted = src.pre_deafen_muted ? 1u : 0u;
    dst->reserved = 0u;
}

} // namespace

int32_t cohavora_workspace_mode_from_string(const char* mode_str) {
    return GuardValue<int32_t>(
        static_cast<int32_t>(COHAVORA_WORKSPACE_MODE_MEETING),
        [&]() -> int32_t {
            return static_cast<int32_t>(WorkspaceModeFromString(SafeStringView(mode_str)));
        });
}

cohavora_business_status cohavora_workspace_mode_to_string(
    int32_t mode,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        const std::string_view sv = WorkspaceModeToString(NormalizeWorkspaceMode(mode));
        return WriteStringBuffer(sv, out_buf, out_cap, out_len);
    });
}

uint8_t cohavora_workspace_mode_needs_restart(
    int32_t active_mode,
    int32_t configured_mode) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        return NeedsWorkspaceModeRestart(
                   NormalizeWorkspaceMode(active_mode),
                   NormalizeWorkspaceMode(configured_mode))
            ? 1u
            : 0u;
    });
}

cohavora_business_status cohavora_guild_build_templates_catalog_json(
    const char* lang_code,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        const std::string json = BuildGuildTemplatesCatalogJson(SafeStringView(lang_code));
        return WriteStringBuffer(json, out_buf, out_cap, out_len);
    });
}

cohavora_business_status cohavora_guild_build_ws_watch_frame_json(
    const char* const* guild_ids,
    size_t guild_count,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!guild_ids && guild_count > 0) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        std::vector<std::string> ids;
        ids.reserve(guild_count);
        for (size_t i = 0; i < guild_count; ++i) {
            ids.push_back(SafeString(guild_ids[i]));
        }
        const std::string json = cohavora::net_protocol::BuildGuildWatchFrameJson(ids);
        return WriteStringBuffer(json, out_buf, out_cap, out_len);
    });
}

cohavora_business_status cohavora_guild_plan_message_history_json(
    const char* request_json,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        const auto data = nlohmann::json::parse(SafeStringView(request_json), nullptr, false);
        if (!data.is_object() || !data.contains("current") || !data.contains("page")
            || !data.contains("changed") || !data["changed"].is_array()
            || !data.contains("hasMore") || !data["hasMore"].is_boolean()) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        auto read = [](const nlohmann::json& list, std::vector<HistoryEntry>& entries) {
            if (!list.is_array()) return false;
            entries.reserve(list.size());
            for (const auto& row : list) {
                if (!row.is_object() || !row.contains("id") || !row["id"].is_string()
                    || row["id"].get_ref<const std::string&>().empty()
                    || !row.contains("seq") || !row["seq"].is_number_integer()
                    || row["seq"].get<std::int64_t>() < 0
                    || !row.contains("deleted") || !row["deleted"].is_boolean()) return false;
                entries.push_back({row["id"].get<std::string>(), row["seq"].get<std::int64_t>(),
                                   row["deleted"].get<bool>()});
            }
            return true;
        };
        std::vector<HistoryEntry> current, page;
        if (!read(data["current"], current) || !read(data["page"], page)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        std::unordered_set<std::string> changed;
        for (const auto& id : data["changed"]) {
            if (!id.is_string()) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
            changed.insert(id.get<std::string>());
        }
        const auto plan = PlanMessageHistory(current, page, changed, data["hasMore"].get<bool>());
        return WriteStringBuffer(nlohmann::json(plan).dump(), out_buf, out_cap, out_len);
    });
}

cohavora_business_status cohavora_guild_voice_toggle_mic_mute(
    const cohavora_voice_self_audio_state* current_state,
    cohavora_voice_self_audio_state* out_next_state) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!HasValidStructSize(current_state) || !HasValidStructSize(out_next_state)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto next = ToggleVoiceMicMute(ToCoreVoiceState(*current_state));
        FillCVoiceState(next, out_next_state);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_guild_voice_toggle_deafen(
    const cohavora_voice_self_audio_state* current_state,
    cohavora_voice_self_audio_state* out_next_state) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!HasValidStructSize(current_state) || !HasValidStructSize(out_next_state)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto next = ToggleVoiceDeafen(ToCoreVoiceState(*current_state));
        FillCVoiceState(next, out_next_state);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

int32_t cohavora_guild_clamp_participant_volume_percent(int32_t volume_percent) {
    return GuardValue<int32_t>(kDefaultParticipantVolumePercent, [&]() -> int32_t {
        return ClampParticipantVolumePercent(volume_percent);
    });
}

float cohavora_guild_participant_volume_to_linear_gain(int32_t volume_percent) {
    return GuardValue<float>(1.0f, [&]() -> float {
        return ParticipantVolumePercentToLinearGain(volume_percent);
    });
}

int32_t cohavora_guild_linear_gain_to_participant_volume(float linear_gain) {
    return GuardValue<int32_t>(kDefaultParticipantVolumePercent, [&]() -> int32_t {
        return LinearGainToParticipantVolumePercent(linear_gain);
    });
}

cohavora_business_status cohavora_guild_apply_participant_gain_pcm16(
    int16_t* samples,
    size_t sample_count,
    int32_t volume_percent,
    uint8_t locally_muted) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!samples && sample_count > 0) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        ApplyParticipantGainPcm16(samples, sample_count, volume_percent, locally_muted != 0);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

uint8_t cohavora_guild_is_supported_dnd_duration(int32_t duration_minutes) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        return IsSupportedDndDurationMinutes(duration_minutes) ? 1u : 0u;
    });
}

int64_t cohavora_guild_compute_dnd_mute_until_ms(
    int32_t duration_minutes,
    int64_t now_ms) {
    return GuardValue<int64_t>(0, [&]() -> int64_t {
        return ComputeDndMuteUntilMs(duration_minutes, now_ms);
    });
}

uint8_t cohavora_guild_is_dnd_muted_at(
    int64_t mute_until_ms,
    int64_t now_ms) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        return IsDndMutedAt(mute_until_ms, now_ms) ? 1u : 0u;
    });
}
