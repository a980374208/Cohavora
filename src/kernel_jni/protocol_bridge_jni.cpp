// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "annotation_view_json.h"
#include "jni_room.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {
using cohavora::jni::ClearPendingJavaException;
using cohavora::jni::FetchBusinessString;
using cohavora::jni::JniBoundary;
using cohavora::jni::JniBoundaryVoid;
using cohavora::jni::JStringArrayToVector;
using cohavora::jni::JStringToUtf8;
using cohavora::jni::SafeNewStringUtf;

std::vector<uint8_t> JByteArrayToBytes(JNIEnv* env, jbyteArray arr) {
    std::vector<uint8_t> out;
    if (!env || !arr || env->ExceptionCheck()) {
        return out;
    }
    const jsize len = env->GetArrayLength(arr);
    if (env->ExceptionCheck() || len <= 0) {
        ClearPendingJavaException(env);
        return out;
    }
    out.resize(static_cast<size_t>(len));
    env->GetByteArrayRegion(arr, 0, len, reinterpret_cast<jbyte*>(out.data()));
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        out.clear();
    }
    return out;
}

jbyteArray BytesToJByteArray(JNIEnv* env, const uint8_t* data, size_t len) {
    if (!env || env->ExceptionCheck()) {
        return nullptr;
    }
    jbyteArray out = env->NewByteArray(static_cast<jsize>(len));
    if (!out || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return nullptr;
    }
    if (len > 0 && data) {
        env->SetByteArrayRegion(
            out, 0, static_cast<jsize>(len), reinterpret_cast<const jbyte*>(data));
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(out);
            return nullptr;
        }
    }
    return out;
}

} // namespace

extern "C" {

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_evaluateEndpointJson(
    JNIEnv* env, jclass, jstring rawUrl, jboolean allowInsecureHttp) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::string raw = JStringToUtf8(env, rawUrl);
        int32_t status = COHAVORA_ENDPOINT_INVALID_URL;
        std::string canonical;
        const bool ok = FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_endpoint_evaluate(
                raw.c_str(),
                allowInsecureHttp == JNI_TRUE ? 1u : 0u,
                &status,
                buf,
                cap,
                out_len);
        }, canonical);
        nlohmann::json res = {
            {"status", ok ? status : static_cast<int32_t>(COHAVORA_ENDPOINT_INVALID_URL)},
            {"canonicalUrl", ok ? canonical : std::string()},
        };
        return SafeNewStringUtf(env, res.dump());
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_ProtocolNative_isSameOrigin(
    JNIEnv* env, jclass, jstring baseUrl, jstring targetUrl) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        const std::string base = JStringToUtf8(env, baseUrl);
        const std::string target = JStringToUtf8(env, targetUrl);
        return cohavora_endpoint_is_same_origin(base.c_str(), target.c_str()) != 0
            ? JNI_TRUE
            : JNI_FALSE;
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_buildUserEventsWebSocketUrl(
    JNIEnv* env, jclass, jstring baseUrl, jlong sinceSeq) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::string base = JStringToUtf8(env, baseUrl);
        std::string ws_url;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_endpoint_build_ws_url(
                    base.c_str(), static_cast<int64_t>(sinceSeq), buf, cap, out_len);
            }, ws_url)) {
            return SafeNewStringUtf(env, "");
        }
        return SafeNewStringUtf(env, ws_url);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_redactUrl(
    JNIEnv* env, jclass, jstring rawUrl) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::string raw = JStringToUtf8(env, rawUrl);
        std::string out;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_redact_url(raw.c_str(), buf, cap, out_len);
            }, out)) {
            return SafeNewStringUtf(env, "");
        }
        return SafeNewStringUtf(env, out);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_redactLogText(
    JNIEnv* env, jclass, jstring rawText) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::string raw = JStringToUtf8(env, rawText);
        std::string out;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_redact_log_text(raw.data(), raw.size(), buf, cap, out_len);
            }, out)) {
            return SafeNewStringUtf(env, "");
        }
        return SafeNewStringUtf(env, out);
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_ProtocolNative_validatePasswordUpdate(
    JNIEnv* env,
    jclass,
    jstring currentPassword,
    jstring newPassword,
    jstring confirmPassword) {
    return JniBoundary<jint>(env, 2, [&]() -> jint {
        std::string current = JStringToUtf8(env, currentPassword);
        std::string next = JStringToUtf8(env, newPassword);
        std::string confirm = JStringToUtf8(env, confirmPassword);
        const int32_t rc = cohavora_account_validate_password_update(
            current.c_str(), next.c_str(), confirm.c_str());
        auto cleanse = [](std::string& s) {
            volatile char* p = s.empty() ? nullptr : s.data();
            for (size_t i = 0; i < s.size(); ++i) {
                p[i] = '\0';
            }
            s.clear();
        };
        cleanse(current);
        cleanse(next);
        cleanse(confirm);
        return static_cast<jint>(rc);
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_ProtocolNative_classifyOpenMeetingError(
    JNIEnv* env,
    jclass,
    jint failureLayer,
    jint clientCode,
    jint businessCode,
    jstring rawMessage,
    jboolean forceTokenExpired) {
    return JniBoundary<jint>(env, COHAVORA_OM_ERR_UNKNOWN, [&]() -> jint {
        const std::string msg = JStringToUtf8(env, rawMessage);
        return static_cast<jint>(cohavora_om_classify_error(
            static_cast<int32_t>(failureLayer),
            static_cast<int32_t>(clientCode),
            static_cast<int32_t>(businessCode),
            msg.c_str(),
            forceTokenExpired == JNI_TRUE ? 1u : 0u));
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_annotationEncodeJson(
    JNIEnv* env,
    jclass,
    jint action,
    jstring shareOwner,
    jstring shareTrackSid,
    jlong revision,
    jboolean inVideo,
    jstring authorId,
    jboolean hasStroke,
    jstring strokeId,
    jint tool,
    jlong colorArgb,
    jdouble width,
    jfloatArray pointsXy,
    jboolean hasStart,
    jfloat startX,
    jfloat startY,
    jboolean hasEnd,
    jfloat endX,
    jfloat endY,
    jstring text,
    jboolean hasLaser,
    jfloat laserX,
    jfloat laserY) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::string owner_str = JStringToUtf8(env, shareOwner);
        const std::string track_str = JStringToUtf8(env, shareTrackSid);
        const std::string author_str = JStringToUtf8(env, authorId);
        const std::string stroke_id_str = JStringToUtf8(env, strokeId);
        const std::string text_str = JStringToUtf8(env, text);

        std::vector<cohavora_annotation_point> pts;
        if (pointsXy && !env->ExceptionCheck()) {
            const jsize flen = env->GetArrayLength(pointsXy);
            if (!env->ExceptionCheck() && flen >= 2) {
                std::vector<jfloat> raw(static_cast<size_t>(flen));
                env->GetFloatArrayRegion(pointsXy, 0, flen, raw.data());
                if (!env->ExceptionCheck()) {
                    const size_t pair_count = static_cast<size_t>(flen) / 2u;
                    pts.reserve(pair_count);
                    for (size_t i = 0; i < pair_count; ++i) {
                        pts.push_back(cohavora_annotation_point{raw[i * 2u], raw[i * 2u + 1u]});
                    }
                } else {
                    ClearPendingJavaException(env);
                    return nullptr;
                }
            } else if (env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                return nullptr;
            }
        }

        cohavora_annotation_packet_input input{};
        input.struct_size = sizeof(input);
        input.action = static_cast<int32_t>(action);
        input.tool = static_cast<int32_t>(tool);
        input.color_argb = static_cast<uint32_t>(colorArgb);
        input.width = static_cast<double>(width);
        input.revision = revision > 0 ? static_cast<uint64_t>(revision) : 0u;
        input.share_owner = owner_str.c_str();
        input.share_track_sid = track_str.c_str();
        input.author_id = author_str.c_str();
        input.stroke_id = stroke_id_str.c_str();
        input.text = text_str.c_str();
        input.points = pts.empty() ? nullptr : pts.data();
        input.point_count = pts.size();
        input.start = cohavora_annotation_point{startX, startY};
        input.end = cohavora_annotation_point{endX, endY};
        input.laser_point = cohavora_annotation_point{laserX, laserY};
        input.in_video = inVideo == JNI_TRUE ? 1u : 0u;
        input.has_stroke = hasStroke == JNI_TRUE ? 1u : 0u;
        input.has_start = hasStart == JNI_TRUE ? 1u : 0u;
        input.has_end = hasEnd == JNI_TRUE ? 1u : 0u;
        input.has_laser_point = hasLaser == JNI_TRUE ? 1u : 0u;

        std::string encoded;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_annotation_packet_encode_json(&input, buf, cap, out_len);
            }, encoded)) {
            return nullptr;
        }
        return SafeNewStringUtf(env, encoded);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_annotationDecodeJson(
    JNIEnv* env, jclass, jstring senderIdentity, jbyteArray payload) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::string sender = JStringToUtf8(env, senderIdentity);
        const auto bytes = JByteArrayToBytes(env, payload);
        if (bytes.empty() ||
            std::find(bytes.begin(), bytes.end(), static_cast<uint8_t>(0)) != bytes.end()) {
            return nullptr;
        }
        const std::string raw_json(bytes.begin(), bytes.end());
        std::string serialized;
        const cohavora_business_status st = cohavora_annotation_packet_decode_json(
            sender.c_str(),
            raw_json.c_str(),
            cohavora::business_c::SerializeAnnotationView,
            &serialized);
        if (st != COHAVORA_BIZ_STATUS_OK || serialized.empty()) {
            return nullptr;
        }
        return SafeNewStringUtf(env, serialized);
    });
}

JNIEXPORT jbyteArray JNICALL
Java_com_cohavora_kernel_ProtocolNative_moderationEncodeStreamOperate(
    JNIEnv* env,
    jclass,
    jstring operatorUserId,
    jobjectArray targetUserIds,
    jboolean hasCamera,
    jboolean cameraOn,
    jboolean hasMic,
    jboolean micOn) {
    return JniBoundary<jbyteArray>(env, nullptr, [&]() -> jbyteArray {
        const std::string op = JStringToUtf8(env, operatorUserId);
        const std::vector<std::string> targets = JStringArrayToVector(env, targetUserIds);
        if (targets.empty()) {
            return nullptr;
        }
        std::vector<const char*> ptrs;
        ptrs.reserve(targets.size());
        for (const auto& t : targets) {
            ptrs.push_back(t.c_str());
        }
        size_t out_len = 0;
        cohavora_business_status st = cohavora_moderation_encode_stream_operate(
            op.c_str(),
            ptrs.data(),
            ptrs.size(),
            hasCamera == JNI_TRUE ? 1u : 0u,
            cameraOn == JNI_TRUE ? 1u : 0u,
            hasMic == JNI_TRUE ? 1u : 0u,
            micOn == JNI_TRUE ? 1u : 0u,
            nullptr,
            0u,
            &out_len);
        if (st != COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL && st != COHAVORA_BIZ_STATUS_OK) {
            return nullptr;
        }
        std::vector<uint8_t> buf(out_len);
        st = cohavora_moderation_encode_stream_operate(
            op.c_str(),
            ptrs.data(),
            ptrs.size(),
            hasCamera == JNI_TRUE ? 1u : 0u,
            cameraOn == JNI_TRUE ? 1u : 0u,
            hasMic == JNI_TRUE ? 1u : 0u,
            micOn == JNI_TRUE ? 1u : 0u,
            buf.data(),
            buf.size(),
            &out_len);
        if (st != COHAVORA_BIZ_STATUS_OK) {
            return nullptr;
        }
        return BytesToJByteArray(env, buf.data(), out_len);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_moderationDecodeStreamOperateLocalJson(
    JNIEnv* env, jclass, jbyteArray payload, jstring localUserId) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const auto bytes = JByteArrayToBytes(env, payload);
        const std::string local_id = JStringToUtf8(env, localUserId);
        if (bytes.empty() || local_id.empty()) {
            return nullptr;
        }
        cohavora_moderation_local_stream_operate ev{};
        ev.struct_size = sizeof(ev);
        char op_buf[256]{};
        const cohavora_business_status st = cohavora_moderation_decode_stream_operate_local(
            bytes.data(), bytes.size(), local_id.c_str(), &ev, op_buf, sizeof(op_buf));
        if (st != COHAVORA_BIZ_STATUS_OK) {
            return nullptr;
        }
        nlohmann::json obj = {
            {"operatorUserId", std::string(op_buf)},
            {"hasCameraOnEntry", ev.has_camera_on_entry != 0},
            {"cameraOnEntry", ev.camera_on_entry != 0},
            {"hasMicrophoneOnEntry", ev.has_microphone_on_entry != 0},
            {"microphoneOnEntry", ev.microphone_on_entry != 0},
        };
        return SafeNewStringUtf(env, obj.dump());
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_moderationEncodeLocalHand(
    JNIEnv* env, jclass, jstring identity, jboolean raised, jlong nowMs) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const auto id = JStringToUtf8(env, identity);
        cohavora_moderation_json_packet packet{};
        packet.struct_size = sizeof(packet);
        packet.command = raised == JNI_TRUE ? COHAVORA_MODERATION_CMD_RAISE_HAND : COHAVORA_MODERATION_CMD_LOWER_HAND;
        packet.sender_identity = id.c_str();
        packet.target_identity = id.c_str();
        packet.value_bool = raised == JNI_TRUE ? 1u : 0u;
        packet.timestamp_ms = nowMs;
        char output[2048]{};
        size_t output_len = 0;
        if (cohavora_moderation_encode_json(&packet, output, sizeof(output), &output_len) != COHAVORA_BIZ_STATUS_OK)
            return nullptr;
        return SafeNewStringUtf(env, output);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_moderationDecodeHandCommand(
    JNIEnv* env, jclass, jbyteArray payload, jlong nowMs) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        if (!payload || env->GetArrayLength(payload) > COHAVORA_MODERATION_MAX_BYTES) return nullptr;
        const auto bytes = JByteArrayToBytes(env, payload);
        if (bytes.empty() || std::find(bytes.begin(), bytes.end(), 0) != bytes.end()) return nullptr;
        const std::string raw(bytes.begin(), bytes.end());
        std::string result;
        const auto status = cohavora_moderation_decode_json(
            raw.c_str(), nowMs, [](const cohavora_moderation_json_packet* packet, void* user) {
                if (packet->command != COHAVORA_MODERATION_CMD_RAISE_HAND &&
                    packet->command != COHAVORA_MODERATION_CMD_LOWER_HAND) return;
                *static_cast<std::string*>(user) = nlohmann::json{
                    {"raise", packet->command == COHAVORA_MODERATION_CMD_RAISE_HAND},
                    {"raised", packet->value_bool != 0},
                    {"target", packet->target_identity ? packet->target_identity : ""}
                }.dump();
            }, &result);
        return status == COHAVORA_BIZ_STATUS_OK && !result.empty() ? SafeNewStringUtf(env, result) : nullptr;
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_moderationParseRoomAuthorityJson(
    JNIEnv* env, jclass, jstring rawMetadataJson) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::string raw = JStringToUtf8(env, rawMetadataJson);
        std::string out;
        const bool ok = FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_moderation_parse_room_authority_json(raw.c_str(), buf, cap, out_len);
        }, out);
        return ok && !out.empty() ? SafeNewStringUtf(env, out) : nullptr;
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_ProtocolNative_moderationAuthorizeAction(
    JNIEnv* env,
    jclass,
    jboolean originIsServer,
    jstring senderIdentity,
    jstring claimedOperatorId,
    jstring targetIdentity,
    jstring effectiveHostId,
    jobjectArray coHostIds,
    jint actionKind) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        const std::string sender = JStringToUtf8(env, senderIdentity);
        const std::string claimed = JStringToUtf8(env, claimedOperatorId);
        const std::string target = JStringToUtf8(env, targetIdentity);
        const std::string host = JStringToUtf8(env, effectiveHostId);
        const std::vector<std::string> cohosts = JStringArrayToVector(env, coHostIds);
        std::vector<const char*> ptrs;
        ptrs.reserve(cohosts.size());
        for (const auto& cid : cohosts) {
            ptrs.push_back(cid.c_str());
        }
        const uint8_t allowed = cohavora_moderation_authorize_action(
            originIsServer == JNI_TRUE ? 1u : 0u,
            sender.c_str(),
            claimed.c_str(),
            target.c_str(),
            host.c_str(),
            ptrs.empty() ? nullptr : ptrs.data(),
            ptrs.size(),
            static_cast<int32_t>(actionKind));
        return allowed != 0u ? JNI_TRUE : JNI_FALSE;
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_moderationDecodeNotifyJson(
    JNIEnv* env, jclass, jbyteArray payload, jstring localUserId) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const auto bytes = JByteArrayToBytes(env, payload);
        if (bytes.empty()) {
            return nullptr;
        }
        const std::string local_id = JStringToUtf8(env, localUserId);
        std::string out;
        const bool ok = FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_moderation_decode_notify_json(
                bytes.data(), bytes.size(), local_id.c_str(), buf, cap, out_len);
        }, out);
        return ok && !out.empty() ? SafeNewStringUtf(env, out) : nullptr;
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_moderationClassifyDisconnectJson(
    JNIEnv* env, jclass, jint rawReasonCode, jstring rawMessage) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::string msg = JStringToUtf8(env, rawMessage);
        std::string out;
        const bool ok = FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_moderation_classify_disconnect_json(
                static_cast<int32_t>(rawReasonCode), msg.c_str(), buf, cap, out_len);
        }, out);
        return ok && !out.empty() ? SafeNewStringUtf(env, out) : nullptr;
    });
}

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_ProtocolNative_transcriptCreate(
    JNIEnv* env, jclass, jint maxEntries) {
    return JniBoundary<jlong>(env, 0, [&]() -> jlong {
        auto* agg = cohavora_transcript_aggregator_create(
            maxEntries > 0 ? static_cast<size_t>(maxEntries) : 0u);
        return reinterpret_cast<jlong>(agg);
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_ProtocolNative_transcriptDestroy(
    JNIEnv* env, jclass, jlong handle) {
    JniBoundaryVoid(env, [&] {
        cohavora_transcript_aggregator_destroy(
            reinterpret_cast<cohavora_transcript_aggregator*>(handle));
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_ProtocolNative_transcriptClear(
    JNIEnv* env, jclass, jlong handle) {
    JniBoundaryVoid(env, [&] {
        cohavora_transcript_aggregator_clear(
            reinterpret_cast<cohavora_transcript_aggregator*>(handle));
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_ProtocolNative_transcriptIngestNative(
    JNIEnv* env,
    jclass,
    jlong handle,
    jstring speakerIdentity,
    jstring segmentId,
    jstring text,
    jstring sourceText,
    jstring sourceLanguage,
    jstring language,
    jstring trackSid,
    jlong timestampMs,
    jlong endTimeMs,
    jboolean isFinal,
    jboolean isTranslated,
    jboolean isLocalSpeaker,
    jboolean isAgentGenerated,
    jstring resolvedSpeakerName) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        auto* agg = reinterpret_cast<cohavora_transcript_aggregator*>(handle);
        if (!agg) return JNI_FALSE;
        const std::string spk = JStringToUtf8(env, speakerIdentity);
        const std::string seg = JStringToUtf8(env, segmentId);
        const std::string txt = JStringToUtf8(env, text);
        const std::string src_txt = JStringToUtf8(env, sourceText);
        const std::string src_lang = JStringToUtf8(env, sourceLanguage);
        const std::string lang = JStringToUtf8(env, language);
        const std::string track = JStringToUtf8(env, trackSid);
        const std::string res_name = JStringToUtf8(env, resolvedSpeakerName);
        const uint8_t changed = cohavora_transcript_aggregator_ingest_native(
            agg,
            spk.c_str(),
            seg.c_str(),
            txt.c_str(),
            src_txt.c_str(),
            src_lang.c_str(),
            lang.c_str(),
            track.c_str(),
            static_cast<int64_t>(timestampMs),
            static_cast<int64_t>(endTimeMs),
            isFinal == JNI_TRUE ? 1u : 0u,
            isTranslated == JNI_TRUE ? 1u : 0u,
            isLocalSpeaker == JNI_TRUE ? 1u : 0u,
            isAgentGenerated == JNI_TRUE ? 1u : 0u,
            res_name.c_str());
        return changed != 0 ? JNI_TRUE : JNI_FALSE;
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_ProtocolNative_transcriptIngestRaw(
    JNIEnv* env,
    jclass,
    jlong handle,
    jstring participantIdentity,
    jstring defaultSegmentId,
    jbyteArray payload,
    jboolean isLocalSpeaker,
    jlong nowMs,
    jstring resolvedSpeakerName) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        auto* agg = reinterpret_cast<cohavora_transcript_aggregator*>(handle);
        const auto bytes = JByteArrayToBytes(env, payload);
        if (!agg || bytes.empty()) return JNI_FALSE;
        const std::string pid = JStringToUtf8(env, participantIdentity);
        const std::string dseg = JStringToUtf8(env, defaultSegmentId);
        const std::string res_name = JStringToUtf8(env, resolvedSpeakerName);
        const uint8_t changed = cohavora_transcript_aggregator_ingest_raw(
            agg,
            pid.c_str(),
            dseg.c_str(),
            reinterpret_cast<const char*>(bytes.data()),
            bytes.size(),
            isLocalSpeaker == JNI_TRUE ? 1u : 0u,
            static_cast<int64_t>(nowMs),
            res_name.c_str());
        return changed != 0 ? JNI_TRUE : JNI_FALSE;
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_transcriptEntriesJson(
    JNIEnv* env, jclass, jlong handle) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        auto* agg = reinterpret_cast<cohavora_transcript_aggregator*>(handle);
        if (!agg) return SafeNewStringUtf(env, "[]");
        nlohmann::json arr = nlohmann::json::array();
        cohavora_transcript_aggregator_for_each(
            agg,
            [](const cohavora_transcript_segment_view* seg, void* ud) {
                if (!seg || !ud) return;
                auto* out_arr = static_cast<nlohmann::json*>(ud);
                out_arr->push_back({
                    {"segmentId", seg->segment_id ? seg->segment_id : ""},
                    {"speakerIdentity", seg->speaker_identity ? seg->speaker_identity : ""},
                    {"speakerName", seg->speaker_name ? seg->speaker_name : ""},
                    {"text", seg->text ? seg->text : ""},
                    {"translatedText", seg->translated_text ? seg->translated_text : ""},
                    {"language", seg->language ? seg->language : ""},
                    {"sourceLanguage", seg->source_language ? seg->source_language : ""},
                    {"trackSid", seg->track_sid ? seg->track_sid : ""},
                    {"isFinal", seg->is_final != 0},
                    {"isLocalSpeaker", seg->is_local_speaker != 0},
                    {"isTranslated", seg->is_translated != 0},
                    {"timestampMs", seg->timestamp_ms},
                    {"endTimeMs", seg->end_time_ms},
                });
            },
            &arr);
        return SafeNewStringUtf(env, arr.dump());
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_buildUiNavigationGuide(
    JNIEnv* env, jclass, jint platform, jstring labelsJson, jboolean showConsoleButton) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::string labels = JStringToUtf8(env, labelsJson);
        std::string out;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_agent_build_ui_navigation_guide(
                    static_cast<int32_t>(platform),
                    labels.empty() ? "{}" : labels.c_str(),
                    showConsoleButton == JNI_TRUE ? 1u : 0u,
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
Java_com_cohavora_kernel_ProtocolNative_buildClientPreferencesUiDetails(
    JNIEnv* env, jclass, jint platform, jstring rawPrefsJson, jstring labelsJson) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::string raw_prefs = JStringToUtf8(env, rawPrefsJson);
        const std::string labels = JStringToUtf8(env, labelsJson);
        std::string out;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_agent_build_client_preferences_ui_details(
                    static_cast<int32_t>(platform),
                    raw_prefs.empty() ? "{}" : raw_prefs.c_str(),
                    labels.empty() ? "{}" : labels.c_str(),
                    buf,
                    cap,
                    out_len);
            }, out)) {
            return SafeNewStringUtf(env, "{}");
        }
        return SafeNewStringUtf(env, out);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_followupBuildSystemPrompt(
    JNIEnv* env, jclass) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        std::string out;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_agent_build_followup_system_prompt(buf, cap, out_len);
            }, out)) {
            return SafeNewStringUtf(env, "");
        }
        return SafeNewStringUtf(env, out);
    });
}

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_ProtocolNative_followupFilterCreate(
    JNIEnv* env, jclass) {
    return JniBoundary<jlong>(env, 0, [&]() -> jlong {
        return reinterpret_cast<jlong>(cohavora_followup_filter_create());
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_ProtocolNative_followupFilterDestroy(
    JNIEnv* env, jclass, jlong handle) {
    JniBoundaryVoid(env, [&]() {
        cohavora_followup_filter_destroy(reinterpret_cast<cohavora_followup_stream_filter*>(handle));
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_ProtocolNative_followupFilterReset(
    JNIEnv* env, jclass, jlong handle) {
    JniBoundaryVoid(env, [&]() {
        cohavora_followup_filter_reset(reinterpret_cast<cohavora_followup_stream_filter*>(handle));
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_followupFilterFeed(
    JNIEnv* env, jclass, jlong handle, jstring utf8Delta) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        auto* filter = reinterpret_cast<cohavora_followup_stream_filter*>(handle);
        if (!filter) return SafeNewStringUtf(env, "");
        const std::string input = JStringToUtf8(env, utf8Delta);
        std::string out;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_followup_filter_feed(
                    filter, input.data(), input.size(), buf, cap, out_len);
            }, out)) {
            return SafeNewStringUtf(env, "");
        }
        return SafeNewStringUtf(env, out);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_followupFilterFlushJson(
    JNIEnv* env, jclass, jlong handle) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        auto* filter = reinterpret_cast<cohavora_followup_stream_filter*>(handle);
        if (!filter) return SafeNewStringUtf(env, R"({"cleanTail":"","status":0,"rawJson":""})");
        std::string out;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_followup_filter_flush(filter, buf, cap, out_len);
            }, out)) {
            return SafeNewStringUtf(env, R"({"cleanTail":"","status":0,"rawJson":""})");
        }
        return SafeNewStringUtf(env, out);
    });
}

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_ProtocolNative_followupEngineCreate(
    JNIEnv* env, jclass) {
    return JniBoundary<jlong>(env, 0, [&]() -> jlong {
        return reinterpret_cast<jlong>(cohavora_followup_engine_create());
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_ProtocolNative_followupEngineDestroy(
    JNIEnv* env, jclass, jlong handle) {
    JniBoundaryVoid(env, [&]() {
        cohavora_followup_engine_destroy(reinterpret_cast<cohavora_followup_engine*>(handle));
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_ProtocolNative_followupEngineClear(
    JNIEnv* env, jclass, jlong handle) {
    JniBoundaryVoid(env, [&]() {
        cohavora_followup_engine_clear(reinterpret_cast<cohavora_followup_engine*>(handle));
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_ProtocolNative_followupEngineRecordTool(
    JNIEnv* env, jclass, jlong handle, jlong turnGen, jstring toolId, jstring argsJson, jstring resultJson) {
    JniBoundaryVoid(env, [&]() {
        auto* engine = reinterpret_cast<cohavora_followup_engine*>(handle);
        if (!engine) return;
        const std::string tid = JStringToUtf8(env, toolId);
        const std::string args = JStringToUtf8(env, argsJson);
        const std::string res = JStringToUtf8(env, resultJson);
        cohavora_followup_engine_record_tool(
            engine,
            turnGen >= 0 ? static_cast<uint64_t>(turnGen) : 0u,
            tid.c_str(),
            args.c_str(),
            res.c_str());
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ProtocolNative_followupEngineEvaluateJson(
    JNIEnv* env,
    jclass,
    jlong handle,
    jstring evalReqJson,
    jint platform,
    jboolean inMeeting,
    jboolean allowInMeetingTools,
    jboolean writesEnabled,
    jboolean isHost,
    jboolean accountDirAllowed,
    jboolean clientPrefsAllowed,
    jboolean encryptedMeeting,
    jboolean e2eeAuthorized) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        auto* engine = reinterpret_cast<cohavora_followup_engine*>(handle);
        if (!engine) return SafeNewStringUtf(env, "[]");
        const std::string req = JStringToUtf8(env, evalReqJson);
        cohavora_meeting_tool_filter filter{};
        filter.struct_size = sizeof(filter);
        filter.platform = static_cast<int32_t>(platform);
        filter.in_meeting = inMeeting == JNI_TRUE ? 1u : 0u;
        filter.allow_in_meeting_tools = allowInMeetingTools == JNI_TRUE ? 1u : 0u;
        filter.writes_enabled = writesEnabled == JNI_TRUE ? 1u : 0u;
        filter.is_host = isHost == JNI_TRUE ? 1u : 0u;
        filter.account_directory_allowed = accountDirAllowed == JNI_TRUE ? 1u : 0u;
        filter.client_prefs_allowed = clientPrefsAllowed == JNI_TRUE ? 1u : 0u;
        filter.encrypted_meeting = encryptedMeeting == JNI_TRUE ? 1u : 0u;
        filter.e2ee_context_authorized = e2eeAuthorized == JNI_TRUE ? 1u : 0u;
        std::string out;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_followup_engine_evaluate(
                    engine, req.c_str(), &filter, buf, cap, out_len);
            }, out)) {
            return SafeNewStringUtf(env, "[]");
        }
        return SafeNewStringUtf(env, out);
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_ProtocolNative_followupEngineRecordEvent(
    JNIEnv* env, jclass, jlong handle, jstring itemId, jint eventKind) {
    JniBoundaryVoid(env, [&]() {
        auto* engine = reinterpret_cast<cohavora_followup_engine*>(handle);
        if (!engine) return;
        const std::string id = JStringToUtf8(env, itemId);
        cohavora_followup_engine_record_event(engine, id.c_str(), static_cast<int32_t>(eventKind));
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_ProtocolNative_followupEngineValidateClick(
    JNIEnv* env,
    jclass,
    jlong handle,
    jstring clickReqJson,
    jint platform,
    jboolean inMeeting,
    jboolean allowInMeetingTools,
    jboolean writesEnabled,
    jboolean isHost,
    jboolean accountDirAllowed,
    jboolean clientPrefsAllowed,
    jboolean encryptedMeeting,
    jboolean e2eeAuthorized) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        auto* engine = reinterpret_cast<cohavora_followup_engine*>(handle);
        if (!engine) return JNI_FALSE;
        const std::string req = JStringToUtf8(env, clickReqJson);
        cohavora_meeting_tool_filter filter{};
        filter.struct_size = sizeof(filter);
        filter.platform = static_cast<int32_t>(platform);
        filter.in_meeting = inMeeting == JNI_TRUE ? 1u : 0u;
        filter.allow_in_meeting_tools = allowInMeetingTools == JNI_TRUE ? 1u : 0u;
        filter.writes_enabled = writesEnabled == JNI_TRUE ? 1u : 0u;
        filter.is_host = isHost == JNI_TRUE ? 1u : 0u;
        filter.account_directory_allowed = accountDirAllowed == JNI_TRUE ? 1u : 0u;
        filter.client_prefs_allowed = clientPrefsAllowed == JNI_TRUE ? 1u : 0u;
        filter.encrypted_meeting = encryptedMeeting == JNI_TRUE ? 1u : 0u;
        filter.e2ee_context_authorized = e2eeAuthorized == JNI_TRUE ? 1u : 0u;
        uint8_t allowed = 0;
        const cohavora_business_status st = cohavora_followup_engine_validate_click(
            engine, req.c_str(), &filter, &allowed);
        return (st == COHAVORA_BIZ_STATUS_OK && allowed != 0) ? JNI_TRUE : JNI_FALSE;
    });
}

} // extern "C"
