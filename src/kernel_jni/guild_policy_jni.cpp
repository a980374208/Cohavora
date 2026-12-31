// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "jni_room.h"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {
using cohavora::jni::ClearPendingJavaException;
using cohavora::jni::FetchBusinessString;
using cohavora::jni::JniBoundary;
using cohavora::jni::JStringArrayToVector;
using cohavora::jni::JStringToUtf8;
using cohavora::jni::SafeNewStringUtf;

jint PackVoiceStateBits(const cohavora_voice_self_audio_state& s) noexcept {
    jint mask = 0;
    if (s.self_muted != 0) mask |= (1 << 0);
    if (s.self_deafened != 0) mask |= (1 << 1);
    if (s.pre_deafen_muted != 0) mask |= (1 << 2);
    return mask;
}

std::string VoiceStateToJson(const cohavora_voice_self_audio_state& s) {
    nlohmann::json obj = {
        {"selfMuted", s.self_muted != 0},
        {"selfDeafened", s.self_deafened != 0},
        {"preDeafenMuted", s.pre_deafen_muted != 0},
    };
    return obj.dump();
}

} // namespace

extern "C" {

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_workspaceModeFromString(
    JNIEnv* env, jclass, jstring modeStr) {
    return JniBoundary<jint>(env, COHAVORA_WORKSPACE_MODE_MEETING, [&]() -> jint {
        const std::string raw = JStringToUtf8(env, modeStr);
        return static_cast<jint>(cohavora_workspace_mode_from_string(raw.c_str()));
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_workspaceModeToString(
    JNIEnv* env, jclass, jint mode) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        std::string out;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_workspace_mode_to_string(
                    static_cast<int32_t>(mode), buf, cap, out_len);
            }, out)) {
            return SafeNewStringUtf(env, "meeting");
        }
        return SafeNewStringUtf(env, out);
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_needsWorkspaceModeRestart(
    JNIEnv* env, jclass, jint activeMode, jint configuredMode) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        return cohavora_workspace_mode_needs_restart(
                   static_cast<int32_t>(activeMode),
                   static_cast<int32_t>(configuredMode)) != 0
            ? JNI_TRUE
            : JNI_FALSE;
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_buildGuildTemplatesCatalogJson(
    JNIEnv* env, jclass, jstring langCode) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::string lang = JStringToUtf8(env, langCode);
        std::string out;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_guild_build_templates_catalog_json(
                    lang.c_str(), buf, cap, out_len);
            }, out)) {
            return SafeNewStringUtf(env, "{}");
        }
        return SafeNewStringUtf(env, out);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_buildGuildWatchFrameJson(
    JNIEnv* env, jclass, jobjectArray guildIds) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::vector<std::string> ids = JStringArrayToVector(env, guildIds);
        std::vector<const char*> ptrs;
        ptrs.reserve(ids.size());
        for (const auto& id : ids) {
            ptrs.push_back(id.c_str());
        }
        std::string out;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_guild_build_ws_watch_frame_json(
                    ptrs.empty() ? nullptr : ptrs.data(),
                    ptrs.size(),
                    buf,
                    cap,
                    out_len);
            }, out)) {
            return SafeNewStringUtf(env, "");
        }
        return SafeNewStringUtf(env, out);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_planMessageHistoryJson(
    JNIEnv* env, jclass, jstring requestJson) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::string request = JStringToUtf8(env, requestJson);
        std::string out;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* len) {
                return cohavora_guild_plan_message_history_json(request.c_str(), buf, cap, len);
            }, out)) {
            return SafeNewStringUtf(env, "");
        }
        return SafeNewStringUtf(env, out);
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_toggleVoiceMicMute(
    JNIEnv* env,
    jclass,
    jboolean selfMuted,
    jboolean selfDeafened,
    jboolean preDeafenMuted) {
    return JniBoundary<jint>(env, 0, [&]() -> jint {
        cohavora_voice_self_audio_state cur{};
        cur.struct_size = sizeof(cur);
        cur.self_muted = selfMuted == JNI_TRUE ? 1u : 0u;
        cur.self_deafened = selfDeafened == JNI_TRUE ? 1u : 0u;
        cur.pre_deafen_muted = preDeafenMuted == JNI_TRUE ? 1u : 0u;
        cohavora_voice_self_audio_state next{};
        next.struct_size = sizeof(next);
        if (cohavora_guild_voice_toggle_mic_mute(&cur, &next) != COHAVORA_BIZ_STATUS_OK) {
            return PackVoiceStateBits(cur);
        }
        return PackVoiceStateBits(next);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_toggleVoiceMicMuteJson(
    JNIEnv* env,
    jclass,
    jboolean selfMuted,
    jboolean selfDeafened,
    jboolean preDeafenMuted) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        cohavora_voice_self_audio_state cur{};
        cur.struct_size = sizeof(cur);
        cur.self_muted = selfMuted == JNI_TRUE ? 1u : 0u;
        cur.self_deafened = selfDeafened == JNI_TRUE ? 1u : 0u;
        cur.pre_deafen_muted = preDeafenMuted == JNI_TRUE ? 1u : 0u;
        cohavora_voice_self_audio_state next = cur;
        (void)cohavora_guild_voice_toggle_mic_mute(&cur, &next);
        return SafeNewStringUtf(env, VoiceStateToJson(next));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_toggleVoiceDeafen(
    JNIEnv* env,
    jclass,
    jboolean selfMuted,
    jboolean selfDeafened,
    jboolean preDeafenMuted) {
    return JniBoundary<jint>(env, 0, [&]() -> jint {
        cohavora_voice_self_audio_state cur{};
        cur.struct_size = sizeof(cur);
        cur.self_muted = selfMuted == JNI_TRUE ? 1u : 0u;
        cur.self_deafened = selfDeafened == JNI_TRUE ? 1u : 0u;
        cur.pre_deafen_muted = preDeafenMuted == JNI_TRUE ? 1u : 0u;
        cohavora_voice_self_audio_state next{};
        next.struct_size = sizeof(next);
        if (cohavora_guild_voice_toggle_deafen(&cur, &next) != COHAVORA_BIZ_STATUS_OK) {
            return PackVoiceStateBits(cur);
        }
        return PackVoiceStateBits(next);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_toggleVoiceDeafenJson(
    JNIEnv* env,
    jclass,
    jboolean selfMuted,
    jboolean selfDeafened,
    jboolean preDeafenMuted) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        cohavora_voice_self_audio_state cur{};
        cur.struct_size = sizeof(cur);
        cur.self_muted = selfMuted == JNI_TRUE ? 1u : 0u;
        cur.self_deafened = selfDeafened == JNI_TRUE ? 1u : 0u;
        cur.pre_deafen_muted = preDeafenMuted == JNI_TRUE ? 1u : 0u;
        cohavora_voice_self_audio_state next = cur;
        (void)cohavora_guild_voice_toggle_deafen(&cur, &next);
        return SafeNewStringUtf(env, VoiceStateToJson(next));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_clampParticipantVolumePercent(
    JNIEnv* env, jclass, jint volumePercent) {
    return JniBoundary<jint>(env, 100, [&]() -> jint {
        return static_cast<jint>(
            cohavora_guild_clamp_participant_volume_percent(static_cast<int32_t>(volumePercent)));
    });
}

JNIEXPORT jfloat JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_participantVolumeToLinearGain(
    JNIEnv* env, jclass, jint volumePercent) {
    return JniBoundary<jfloat>(env, 1.0f, [&]() -> jfloat {
        return static_cast<jfloat>(
            cohavora_guild_participant_volume_to_linear_gain(static_cast<int32_t>(volumePercent)));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_linearGainToParticipantVolumePercent(
    JNIEnv* env, jclass, jfloat linearGain) {
    return JniBoundary<jint>(env, 100, [&]() -> jint {
        return static_cast<jint>(
            cohavora_guild_linear_gain_to_participant_volume(static_cast<float>(linearGain)));
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_applyParticipantGainPcm16(
    JNIEnv* env,
    jclass,
    jshortArray samples,
    jint sampleCount,
    jint volumePercent,
    jboolean locallyMuted) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        if (!env || !samples || sampleCount < 0 || env->ExceptionCheck()) {
            return JNI_FALSE;
        }
        const jsize arr_len = env->GetArrayLength(samples);
        if (env->ExceptionCheck() || sampleCount > arr_len) {
            ClearPendingJavaException(env);
            return JNI_FALSE;
        }
        if (sampleCount == 0) {
            return JNI_TRUE;
        }
        const int32_t clampedPercent =
            cohavora_guild_clamp_participant_volume_percent(static_cast<int32_t>(volumePercent));
        if (locallyMuted != JNI_TRUE && clampedPercent == 100) {
            return JNI_TRUE;
        }
        constexpr jint kStackSampleCapacity = 1920;
        int16_t stackBuf[kStackSampleCapacity];
        std::vector<int16_t> heapBuf;
        int16_t* pcmData = stackBuf;
        if (sampleCount > kStackSampleCapacity) {
            heapBuf.resize(static_cast<size_t>(sampleCount));
            pcmData = heapBuf.data();
        }
        env->GetShortArrayRegion(samples, 0, sampleCount, reinterpret_cast<jshort*>(pcmData));
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return JNI_FALSE;
        }
        if (cohavora_guild_apply_participant_gain_pcm16(
                pcmData,
                static_cast<size_t>(sampleCount),
                clampedPercent,
                locallyMuted == JNI_TRUE ? 1u : 0u) != COHAVORA_BIZ_STATUS_OK) {
            return JNI_FALSE;
        }
        env->SetShortArrayRegion(samples, 0, sampleCount, reinterpret_cast<const jshort*>(pcmData));
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return JNI_FALSE;
        }
        return JNI_TRUE;
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_isSupportedDndDuration(
    JNIEnv* env, jclass, jint durationMinutes) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        return cohavora_guild_is_supported_dnd_duration(static_cast<int32_t>(durationMinutes)) != 0
            ? JNI_TRUE
            : JNI_FALSE;
    });
}

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_computeDndMuteUntilMs(
    JNIEnv* env, jclass, jint durationMinutes, jlong nowMs) {
    return JniBoundary<jlong>(env, 0, [&]() -> jlong {
        return static_cast<jlong>(cohavora_guild_compute_dnd_mute_until_ms(
            static_cast<int32_t>(durationMinutes),
            static_cast<int64_t>(nowMs)));
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_isDndMutedAt(
    JNIEnv* env, jclass, jlong muteUntilMs, jlong nowMs) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        return cohavora_guild_is_dnd_muted_at(
                   static_cast<int64_t>(muteUntilMs),
                   static_cast<int64_t>(nowMs)) != 0
            ? JNI_TRUE
            : JNI_FALSE;
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_GuildPolicyNative_classifyEventStreamFrameType(
    JNIEnv* env, jclass, jstring typeName) {
    return JniBoundary<jint>(env, COHAVORA_EVENT_FRAME_UNKNOWN, [&]() -> jint {
        const std::string raw = JStringToUtf8(env, typeName);
        return static_cast<jint>(cohavora_event_stream_classify_frame_type(raw.c_str()));
    });
}

} // extern "C"
