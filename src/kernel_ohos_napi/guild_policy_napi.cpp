// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "napi_common.h"

#include "business_c/cohavora_business_c.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace cohavora::ohos_napi {
namespace {

template <typename Fn>
bool FetchGuildBizStr(Fn&& fn, std::string& out) {
    out.clear();
    char stack_buf[1024];
    size_t len = 0;
    cohavora_business_status st = fn(stack_buf, sizeof(stack_buf), &len);
    if (st == COHAVORA_BIZ_STATUS_OK) {
        out.assign(stack_buf, len);
        return true;
    }
    if (st != COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL || len == 0) {
        return st == COHAVORA_BIZ_STATUS_OK;
    }
    std::string heap(len + 1u, '\0');
    size_t len2 = 0;
    st = fn(heap.data(), heap.size(), &len2);
    if (st != COHAVORA_BIZ_STATUS_OK) {
        return false;
    }
    out.assign(heap.data(), len2);
    return true;
}

cohavora_voice_self_audio_state ReadVoiceStateArgs(
    napi_env env,
    size_t argc,
    napi_value* argv) {
    cohavora_voice_self_audio_state state{};
    state.struct_size = sizeof(state);
    if (argc == 0 || !argv) {
        return state;
    }
    napi_valuetype vt = napi_undefined;
    if (napi_typeof(env, argv[0], &vt) == napi_ok && vt == napi_object) {
        state.self_muted = GetPropBool(env, argv[0], "selfMuted", false) ? 1u : 0u;
        state.self_deafened = GetPropBool(env, argv[0], "selfDeafened", false) ? 1u : 0u;
        state.pre_deafen_muted = GetPropBool(env, argv[0], "preDeafenMuted", false) ? 1u : 0u;
        return state;
    }
    bool b = false;
    if (argc >= 1 && GetBool(env, argv[0], &b)) state.self_muted = b ? 1u : 0u;
    if (argc >= 2 && GetBool(env, argv[1], &b)) state.self_deafened = b ? 1u : 0u;
    if (argc >= 3 && GetBool(env, argv[2], &b)) state.pre_deafen_muted = b ? 1u : 0u;
    return state;
}

napi_value VoiceStateToNapiObject(
    napi_env env,
    const cohavora_voice_self_audio_state& state) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "selfMuted", MakeBool(env, state.self_muted != 0));
    SetProp(env, obj, "selfDeafened", MakeBool(env, state.self_deafened != 0));
    SetProp(env, obj, "preDeafenMuted", MakeBool(env, state.pre_deafen_muted != 0));
    return obj;
}

napi_value NapiWorkspaceModeFromString(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string raw;
    if (argc >= 1) GetUtf8(env, argv[0], &raw);
    return MakeInt32(env, cohavora_workspace_mode_from_string(raw.c_str()));
}

napi_value NapiWorkspaceModeToString(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t mode = COHAVORA_WORKSPACE_MODE_MEETING;
    if (argc >= 1) GetInt32(env, argv[0], &mode);
    std::string out;
    if (!FetchGuildBizStr([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_workspace_mode_to_string(mode, buf, cap, out_len);
        }, out)) {
        return MakeString(env, "meeting");
    }
    return MakeStringView(env, out);
}

napi_value NapiWorkspaceModeNeedsRestart(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t active_mode = COHAVORA_WORKSPACE_MODE_MEETING;
    int32_t configured_mode = COHAVORA_WORKSPACE_MODE_MEETING;
    if (argc >= 1) GetInt32(env, argv[0], &active_mode);
    if (argc >= 2) GetInt32(env, argv[1], &configured_mode);
    return MakeBool(
        env,
        cohavora_workspace_mode_needs_restart(active_mode, configured_mode) != 0);
}

napi_value NapiGuildBuildTemplatesCatalogJson(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string lang;
    if (argc >= 1) GetUtf8(env, argv[0], &lang);
    std::string out;
    if (!FetchGuildBizStr([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_guild_build_templates_catalog_json(lang.c_str(), buf, cap, out_len);
        }, out)) {
        return MakeString(env, "{}");
    }
    return MakeStringView(env, out);
}

napi_value NapiGuildBuildWatchFrameJson(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::vector<std::string> ids;
    if (argc >= 1) {
        GetStringArray(env, argv[0], &ids);
    }
    std::vector<const char*> ptrs;
    ptrs.reserve(ids.size());
    for (const auto& s : ids) {
        ptrs.push_back(s.c_str());
    }
    std::string out;
    if (!FetchGuildBizStr([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_guild_build_ws_watch_frame_json(
                ptrs.empty() ? nullptr : ptrs.data(),
                ptrs.size(),
                buf,
                cap,
                out_len);
        }, out)) {
        return MakeString(env, "");
    }
    return MakeStringView(env, out);
}

napi_value NapiGuildPlanMessageHistoryJson(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    std::string request;
    std::string out;
    if (napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr) != napi_ok
        || argc != 1 || !GetUtf8(env, argv[0], &request)
        || !FetchGuildBizStr([&](char* buf, size_t cap, size_t* len) {
            return cohavora_guild_plan_message_history_json(request.c_str(), buf, cap, len);
        }, out)) {
        return MakeString(env, "");
    }
    return MakeStringView(env, out);
}

napi_value NapiGuildVoiceToggleMicMute(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    const cohavora_voice_self_audio_state cur = ReadVoiceStateArgs(env, argc, argv);
    cohavora_voice_self_audio_state next = cur;
    (void)cohavora_guild_voice_toggle_mic_mute(&cur, &next);
    return VoiceStateToNapiObject(env, next);
}

napi_value NapiGuildVoiceToggleDeafen(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    const cohavora_voice_self_audio_state cur = ReadVoiceStateArgs(env, argc, argv);
    cohavora_voice_self_audio_state next = cur;
    (void)cohavora_guild_voice_toggle_deafen(&cur, &next);
    return VoiceStateToNapiObject(env, next);
}

napi_value NapiGuildClampParticipantVolumePercent(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t pct = 100;
    if (argc >= 1) GetInt32(env, argv[0], &pct);
    return MakeInt32(env, cohavora_guild_clamp_participant_volume_percent(pct));
}

napi_value NapiGuildParticipantVolumeToLinearGain(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t pct = 100;
    if (argc >= 1) GetInt32(env, argv[0], &pct);
    return MakeDouble(env, static_cast<double>(cohavora_guild_participant_volume_to_linear_gain(pct)));
}

napi_value NapiGuildLinearGainToParticipantVolume(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    double gain = 1.0;
    if (argc >= 1) GetDouble(env, argv[0], &gain);
    return MakeInt32(
        env,
        cohavora_guild_linear_gain_to_participant_volume(static_cast<float>(gain)));
}

napi_value NapiGuildApplyParticipantGainPcm16(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) {
        return MakeBool(env, false);
    }
    const uint8_t* raw_bytes = nullptr;
    size_t byte_len = 0;
    if (!BorrowByteSpan(env, argv[0], &raw_bytes, &byte_len) || (byte_len % sizeof(int16_t)) != 0) {
        return MakeBool(env, false);
    }
    int32_t pct = 100;
    bool locally_muted = false;
    GetInt32(env, argv[1], &pct);
    if (argc >= 3) GetBool(env, argv[2], &locally_muted);

    auto* mutable_bytes = const_cast<uint8_t*>(raw_bytes);
    const size_t sample_count = byte_len / sizeof(int16_t);
    if (sample_count > 0 && (reinterpret_cast<uintptr_t>(mutable_bytes) % alignof(int16_t)) != 0) {
        std::vector<int16_t> aligned(sample_count);
        std::memcpy(aligned.data(), mutable_bytes, byte_len);
        const cohavora_business_status st = cohavora_guild_apply_participant_gain_pcm16(
            aligned.data(), sample_count, pct, locally_muted ? 1u : 0u);
        if (st == COHAVORA_BIZ_STATUS_OK) {
            std::memcpy(mutable_bytes, aligned.data(), byte_len);
        }
        return MakeBool(env, st == COHAVORA_BIZ_STATUS_OK);
    }
    auto* pcm = reinterpret_cast<int16_t*>(mutable_bytes);
    const cohavora_business_status st = cohavora_guild_apply_participant_gain_pcm16(
        pcm, sample_count, pct, locally_muted ? 1u : 0u);
    return MakeBool(env, st == COHAVORA_BIZ_STATUS_OK);
}

napi_value NapiGuildIsSupportedDndDuration(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t mins = 0;
    if (argc >= 1) GetInt32(env, argv[0], &mins);
    return MakeBool(env, cohavora_guild_is_supported_dnd_duration(mins) != 0);
}

napi_value NapiGuildComputeDndMuteUntilMs(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t mins = 0;
    int64_t now_ms = 0;
    if (argc >= 1) GetInt32(env, argv[0], &mins);
    if (argc >= 2) GetInt64(env, argv[1], &now_ms);
    return MakeInt64Number(env, cohavora_guild_compute_dnd_mute_until_ms(mins, now_ms));
}

napi_value NapiGuildIsDndMutedAt(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int64_t mute_until_ms = 0;
    int64_t now_ms = 0;
    if (argc >= 1) GetInt64(env, argv[0], &mute_until_ms);
    if (argc >= 2) GetInt64(env, argv[1], &now_ms);
    return MakeBool(env, cohavora_guild_is_dnd_muted_at(mute_until_ms, now_ms) != 0);
}

napi_value NapiEventStreamClassifyFrameType(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string type_name;
    if (argc >= 1) GetUtf8(env, argv[0], &type_name);
    return MakeInt32(env, cohavora_event_stream_classify_frame_type(type_name.c_str()));
}

} // namespace

void RegisterGuildPolicyNapiMethods(std::vector<napi_property_descriptor>& out) {
    out.push_back(MakeMethod("workspaceModeFromString", &NapiWorkspaceModeFromString));
    out.push_back(MakeMethod("workspaceModeToString", &NapiWorkspaceModeToString));
    out.push_back(MakeMethod("workspaceModeNeedsRestart", &NapiWorkspaceModeNeedsRestart));
    out.push_back(MakeMethod("guildBuildTemplatesCatalogJson", &NapiGuildBuildTemplatesCatalogJson));
    out.push_back(MakeMethod("guildBuildWatchFrameJson", &NapiGuildBuildWatchFrameJson));
    out.push_back(MakeMethod("guildPlanMessageHistoryJson", &NapiGuildPlanMessageHistoryJson));
    out.push_back(MakeMethod("guildVoiceToggleMicMute", &NapiGuildVoiceToggleMicMute));
    out.push_back(MakeMethod("guildVoiceToggleDeafen", &NapiGuildVoiceToggleDeafen));
    out.push_back(MakeMethod("guildClampParticipantVolumePercent", &NapiGuildClampParticipantVolumePercent));
    out.push_back(MakeMethod("guildParticipantVolumeToLinearGain", &NapiGuildParticipantVolumeToLinearGain));
    out.push_back(MakeMethod("guildLinearGainToParticipantVolume", &NapiGuildLinearGainToParticipantVolume));
    out.push_back(MakeMethod("guildApplyParticipantGainPcm16", &NapiGuildApplyParticipantGainPcm16));
    out.push_back(MakeMethod("guildIsSupportedDndDuration", &NapiGuildIsSupportedDndDuration));
    out.push_back(MakeMethod("guildComputeDndMuteUntilMs", &NapiGuildComputeDndMuteUntilMs));
    out.push_back(MakeMethod("guildIsDndMutedAt", &NapiGuildIsDndMutedAt));
    out.push_back(MakeMethod("eventStreamClassifyFrameType", &NapiEventStreamClassifyFrameType));
}

} // namespace cohavora::ohos_napi
