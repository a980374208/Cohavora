// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "annotation_view_json.h"
#include "business_c/cohavora_business_c.h"
#include "napi_common.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace cohavora::ohos_napi {
namespace {

std::string JsonStringOr(const nlohmann::json& j,
                         const char* key,
                         const std::string& def_val = {}) {
    if (!key || !j.is_object()) return def_val;
    const auto it = j.find(key);
    if (it == j.end() || it->is_null()) return def_val;
    if (it->is_string()) return it->get<std::string>();
    return def_val;
}

int32_t JsonInt32Or(const nlohmann::json& j, const char* key, int32_t def_val = 0) {
    if (!key || !j.is_object()) return def_val;
    const auto it = j.find(key);
    if (it == j.end() || it->is_null()) return def_val;
    if (it->is_number_integer()) return static_cast<int32_t>(it->get<int64_t>());
    if (it->is_number_unsigned()) return static_cast<int32_t>(it->get<uint64_t>());
    if (it->is_number_float()) {
        const double d = it->get<double>();
        if (std::isfinite(d) && d >= -2147483648.0 && d <= 2147483647.0) {
            return static_cast<int32_t>(d);
        }
    }
    return def_val;
}

int64_t JsonInt64Or(const nlohmann::json& j, const char* key, int64_t def_val = 0) {
    if (!key || !j.is_object()) return def_val;
    const auto it = j.find(key);
    if (it == j.end() || it->is_null()) return def_val;
    if (it->is_number_integer()) return it->get<int64_t>();
    if (it->is_number_unsigned()) {
        const uint64_t u = it->get<uint64_t>();
        return u <= 9223372036854775807ULL ? static_cast<int64_t>(u) : def_val;
    }
    if (it->is_number_float()) {
        const double d = it->get<double>();
        if (std::isfinite(d) && d >= -9223372036854775808.0 && d < 9223372036854775808.0) {
            return static_cast<int64_t>(d);
        }
    }
    return def_val;
}

double JsonDoubleOr(const nlohmann::json& j, const char* key, double def_val = 0.0) {
    if (!key || !j.is_object()) return def_val;
    const auto it = j.find(key);
    if (it == j.end() || it->is_null()) return def_val;
    if (it->is_number()) {
        const double d = it->get<double>();
        return std::isfinite(d) ? d : def_val;
    }
    return def_val;
}

bool JsonBoolOr(const nlohmann::json& j, const char* key, bool def_val = false) {
    if (!key || !j.is_object()) return def_val;
    const auto it = j.find(key);
    if (it == j.end() || it->is_null()) return def_val;
    if (it->is_boolean()) return it->get<bool>();
    if (it->is_number_integer()) return it->get<int64_t>() != 0;
    if (it->is_number_unsigned()) return it->get<uint64_t>() != 0;
    return def_val;
}

template <typename Fn>
bool FetchBizStr(Fn&& fn, std::string& out) {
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

napi_value MakeArrayBuffer(napi_env env, const uint8_t* data, size_t len) {
    void* dst = nullptr;
    napi_value ab = nullptr;
    if (napi_create_arraybuffer(env, len, &dst, &ab) != napi_ok || !ab) {
        return nullptr;
    }
    if (len > 0 && data && dst) {
        std::memcpy(dst, data, len);
    }
    return ab;
}

napi_value NapiEndpointEvaluate(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string raw_url;
    bool debug_http = false;
    if (argc >= 1) GetUtf8(env, argv[0], &raw_url);
    if (argc >= 2) GetBool(env, argv[1], &debug_http);

    int32_t status = COHAVORA_ENDPOINT_INVALID_URL;
    std::string canonical;
    const bool ok = FetchBizStr([&](char* buf, size_t cap, size_t* out_len) {
        return cohavora_endpoint_evaluate(
            raw_url.c_str(), debug_http ? 1u : 0u, &status, buf, cap, out_len);
    }, canonical);

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, ok ? status : COHAVORA_ENDPOINT_INVALID_URL));
    SetProp(env, obj, "canonicalUrl", ok && !canonical.empty()
        ? MakeStringView(env, canonical)
        : MakeString(env, ""));
    return obj;
}

napi_value NapiEndpointIsSameOrigin(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string base_url;
    std::string target_url;
    if (argc < 2 || !GetUtf8(env, argv[0], &base_url) || !GetUtf8(env, argv[1], &target_url)) {
        return MakeBool(env, false);
    }
    return MakeBool(env, cohavora_endpoint_is_same_origin(base_url.c_str(), target_url.c_str()) != 0);
}

napi_value NapiEndpointBuildWsUrl(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string base_url;
    int64_t since_seq = 0;
    if (argc < 2 || !GetUtf8(env, argv[0], &base_url) || !GetInt64(env, argv[1], &since_seq)) {
        return MakeString(env, "");
    }
    std::string out;
    if (!FetchBizStr([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_endpoint_build_ws_url(base_url.c_str(), since_seq, buf, cap, out_len);
        }, out)) {
        return MakeString(env, "");
    }
    return out.empty() ? MakeString(env, "") : MakeStringView(env, out);
}

napi_value NapiRedactUrl(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string raw_url;
    if (argc >= 1) GetUtf8(env, argv[0], &raw_url);
    std::string out;
    if (!FetchBizStr([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_redact_url(raw_url.c_str(), buf, cap, out_len);
        }, out)) {
        return MakeString(env, "");
    }
    return out.empty() ? MakeString(env, "") : MakeStringView(env, out);
}

napi_value NapiRedactLogText(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string raw_text;
    if (argc >= 1) GetUtf8(env, argv[0], &raw_text);
    std::string out;
    if (!FetchBizStr([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_redact_log_text(raw_text.data(), raw_text.size(), buf, cap, out_len);
        }, out)) {
        return MakeString(env, "");
    }
    return out.empty() ? MakeString(env, "") : MakeStringView(env, out);
}

napi_value NapiAccountValidatePasswordUpdate(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string current_pwd;
    std::string new_pwd;
    std::string confirm_pwd;
    if (argc >= 1) GetUtf8(env, argv[0], &current_pwd);
    if (argc >= 2) GetUtf8(env, argv[1], &new_pwd);
    if (argc >= 3) GetUtf8(env, argv[2], &confirm_pwd);
    const int32_t rc = cohavora_account_validate_password_update(
        current_pwd.c_str(), new_pwd.c_str(), confirm_pwd.c_str());
    auto cleanse = [](std::string& s) {
        volatile char* p = s.empty() ? nullptr : s.data();
        for (size_t i = 0; i < s.size(); ++i) {
            p[i] = '\0';
        }
        s.clear();
    };
    cleanse(current_pwd);
    cleanse(new_pwd);
    cleanse(confirm_pwd);
    return MakeInt32(env, rc);
}

napi_value NapiOmClassifyError(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t layer = 0;
    int32_t client_code = 0;
    int32_t biz_code = 0;
    std::string raw_msg;
    bool force_expired = false;
    if (argc >= 1) GetInt32(env, argv[0], &layer);
    if (argc >= 2) GetInt32(env, argv[1], &client_code);
    if (argc >= 3) GetInt32(env, argv[2], &biz_code);
    if (argc >= 4) GetUtf8(env, argv[3], &raw_msg);
    if (argc >= 5) GetBool(env, argv[4], &force_expired);
    return MakeInt32(env, cohavora_om_classify_error(
        layer, client_code, biz_code, raw_msg.c_str(), force_expired ? 1u : 0u));
}

napi_value NapiAnnotationPacketEncodeJson(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string input_json;
    if (argc < 1 || !GetUtf8(env, argv[0], &input_json) || input_json.empty()) {
        return MakeString(env, "");
    }
    auto obj = nlohmann::json::parse(input_json, nullptr, false);
    if (obj.is_discarded() || !obj.is_object()) {
        return MakeString(env, "");
    }

    const std::string share_owner = JsonStringOr(obj, "shareOwner");
    const std::string share_track = JsonStringOr(obj, "shareTrackSid");
    const std::string author_id = JsonStringOr(obj, "authorId");
    const std::string stroke_id = JsonStringOr(obj, "strokeId");
    const std::string text = JsonStringOr(obj, "text");

    std::vector<cohavora_annotation_point> pts;
    if (obj.contains("points") && obj["points"].is_array()) {
        for (const auto& pair : obj["points"]) {
            if (pair.is_array() && pair.size() >= 2 && pair[0].is_number() && pair[1].is_number()) {
                pts.push_back(cohavora_annotation_point{
                    static_cast<float>(pair[0].get<double>()),
                    static_cast<float>(pair[1].get<double>()),
                });
            }
        }
    }

    uint32_t color_argb = 0xFFE11D48u;
    if (obj.contains("colorArgb") && obj["colorArgb"].is_number()) {
        if (obj["colorArgb"].is_number_unsigned()) {
            color_argb = static_cast<uint32_t>(obj["colorArgb"].get<uint64_t>());
        } else if (obj["colorArgb"].is_number_integer()) {
            color_argb = static_cast<uint32_t>(obj["colorArgb"].get<int64_t>());
        } else {
            color_argb = static_cast<uint32_t>(static_cast<int64_t>(obj["colorArgb"].get<double>()));
        }
    }

    cohavora_annotation_packet_input input{};
    input.struct_size = sizeof(input);
    input.action = JsonInt32Or(obj, "action", static_cast<int32_t>(COHAVORA_ANNOTATION_ACTION_ADD));
    input.tool = JsonInt32Or(obj, "tool", static_cast<int32_t>(COHAVORA_ANNOTATION_TOOL_PEN));
    input.color_argb = color_argb;
    input.width = JsonDoubleOr(obj, "width", 3.5);
    const int64_t rev_i64 = JsonInt64Or(obj, "revision", 0);
    input.revision = rev_i64 > 0 ? static_cast<uint64_t>(rev_i64) : 0u;
    input.share_owner = share_owner.c_str();
    input.share_track_sid = share_track.c_str();
    input.author_id = author_id.c_str();
    input.stroke_id = stroke_id.c_str();
    input.text = text.c_str();
    input.points = pts.empty() ? nullptr : pts.data();
    input.point_count = pts.size();
    input.in_video = JsonBoolOr(obj, "inVideo", false) ? 1u : 0u;
    input.has_stroke = JsonBoolOr(obj, "hasStroke", false) ? 1u : 0u;

    if (JsonBoolOr(obj, "hasStart", false) && obj.contains("start") && obj["start"].is_array() &&
        obj["start"].size() >= 2 && obj["start"][0].is_number() && obj["start"][1].is_number()) {
        input.has_start = 1u;
        input.start = cohavora_annotation_point{
            static_cast<float>(obj["start"][0].get<double>()),
            static_cast<float>(obj["start"][1].get<double>()),
        };
    }
    if (JsonBoolOr(obj, "hasEnd", false) && obj.contains("end") && obj["end"].is_array() &&
        obj["end"].size() >= 2 && obj["end"][0].is_number() && obj["end"][1].is_number()) {
        input.has_end = 1u;
        input.end = cohavora_annotation_point{
            static_cast<float>(obj["end"][0].get<double>()),
            static_cast<float>(obj["end"][1].get<double>()),
        };
    }
    if (JsonBoolOr(obj, "hasLaser", false) && obj.contains("laser") && obj["laser"].is_array() &&
        obj["laser"].size() >= 2 && obj["laser"][0].is_number() && obj["laser"][1].is_number()) {
        input.has_laser_point = 1u;
        input.laser_point = cohavora_annotation_point{
            static_cast<float>(obj["laser"][0].get<double>()),
            static_cast<float>(obj["laser"][1].get<double>()),
        };
    }

    std::string encoded;
    if (!FetchBizStr([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_annotation_packet_encode_json(&input, buf, cap, out_len);
        }, encoded)) {
        return MakeString(env, "");
    }
    return encoded.empty() ? MakeString(env, "") : MakeStringView(env, encoded);
}

napi_value NapiAnnotationPacketDecodeJson(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string sender;
    std::string raw_json;
    if (argc < 2 || !GetUtf8(env, argv[0], &sender) || !GetUtf8(env, argv[1], &raw_json)) {
        return MakeString(env, "");
    }
    if (raw_json.empty() || raw_json.find('\0') != std::string::npos) {
        return MakeString(env, "");
    }

    std::string serialized;
    const cohavora_business_status st = cohavora_annotation_packet_decode_json(
        sender.c_str(),
        raw_json.c_str(),
        cohavora::business_c::SerializeAnnotationView,
        &serialized);
    if (st != COHAVORA_BIZ_STATUS_OK || serialized.empty()) {
        return MakeString(env, "");
    }
    return MakeStringView(env, serialized);
}

napi_value NapiModerationEncodeJson(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t command = 0;
    std::string sender;
    std::string target;
    bool value_bool = false;
    int64_t timestamp_ms = 0;
    if (argc < 5 || !GetInt32(env, argv[0], &command) || !GetUtf8(env, argv[1], &sender) ||
        !GetUtf8(env, argv[2], &target) || !GetBool(env, argv[3], &value_bool) ||
        !GetInt64(env, argv[4], &timestamp_ms)) {
        return MakeString(env, "");
    }
    cohavora_moderation_json_packet pkt{};
    pkt.struct_size = sizeof(pkt);
    pkt.command = command;
    pkt.sender_identity = sender.c_str();
    pkt.target_identity = target.c_str();
    pkt.value_bool = value_bool ? 1u : 0u;
    pkt.timestamp_ms = timestamp_ms;

    std::string encoded;
    if (!FetchBizStr([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_moderation_encode_json(&pkt, buf, cap, out_len);
        }, encoded)) {
        return MakeString(env, "");
    }
    return encoded.empty() ? MakeString(env, "") : MakeStringView(env, encoded);
}

napi_value NapiModerationDecodeJson(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string raw_json;
    int64_t fallback_ts = 0;
    if (argc < 2 || !GetUtf8(env, argv[0], &raw_json) || !GetInt64(env, argv[1], &fallback_ts)) {
        return MakeString(env, "");
    }
    if (raw_json.empty() || raw_json.find('\0') != std::string::npos) {
        return MakeString(env, "");
    }
    std::string serialized;
    const cohavora_business_status st = cohavora_moderation_decode_json(
        raw_json.c_str(),
        fallback_ts,
        [](const cohavora_moderation_json_packet* pkt, void* ud) {
            if (!pkt || !ud) return;
            nlohmann::json obj = {
                {"command", pkt->command},
                {"senderIdentity", pkt->sender_identity ? pkt->sender_identity : ""},
                {"targetIdentity", pkt->target_identity ? pkt->target_identity : ""},
                {"valueBool", pkt->value_bool != 0},
                {"timestampMs", pkt->timestamp_ms},
            };
            *static_cast<std::string*>(ud) =
                obj.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        },
        &serialized);
    if (st != COHAVORA_BIZ_STATUS_OK || serialized.empty()) {
        return MakeString(env, "");
    }
    return MakeStringView(env, serialized);
}

napi_value NapiModerationEncodeStreamOperate(napi_env env, napi_callback_info info) {
    size_t argc = 6;
    napi_value argv[6]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string op_id;
    std::vector<std::string> targets;
    bool has_cam = false;
    bool cam_on = false;
    bool has_mic = false;
    bool mic_on = false;
    if (argc < 6 || !GetUtf8(env, argv[0], &op_id) || !GetStringArray(env, argv[1], &targets) ||
        !GetBool(env, argv[2], &has_cam) || !GetBool(env, argv[3], &cam_on) ||
        !GetBool(env, argv[4], &has_mic) || !GetBool(env, argv[5], &mic_on) ||
        targets.empty()) {
        return MakeArrayBuffer(env, nullptr, 0);
    }
    std::vector<const char*> ptrs;
    ptrs.reserve(targets.size());
    for (const auto& t : targets) {
        ptrs.push_back(t.c_str());
    }
    size_t out_len = 0;
    cohavora_business_status st = cohavora_moderation_encode_stream_operate(
        op_id.c_str(), ptrs.data(), ptrs.size(),
        has_cam ? 1u : 0u, cam_on ? 1u : 0u,
        has_mic ? 1u : 0u, mic_on ? 1u : 0u,
        nullptr, 0u, &out_len);
    if ((st != COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL && st != COHAVORA_BIZ_STATUS_OK) || out_len == 0) {
        return MakeArrayBuffer(env, nullptr, 0);
    }
    std::vector<uint8_t> buf(out_len);
    st = cohavora_moderation_encode_stream_operate(
        op_id.c_str(), ptrs.data(), ptrs.size(),
        has_cam ? 1u : 0u, cam_on ? 1u : 0u,
        has_mic ? 1u : 0u, mic_on ? 1u : 0u,
        buf.data(), buf.size(), &out_len);
    if (st != COHAVORA_BIZ_STATUS_OK) {
        return MakeArrayBuffer(env, nullptr, 0);
    }
    return MakeArrayBuffer(env, buf.data(), out_len);
}

napi_value NapiModerationDecodeStreamOperateLocal(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    const uint8_t* ptr = nullptr;
    size_t len = 0;
    std::string local_id;
    if (argc < 2 || !BorrowByteSpan(env, argv[0], &ptr, &len) || len == 0 ||
        !GetUtf8(env, argv[1], &local_id) || local_id.empty()) {
        return MakeString(env, "");
    }
    cohavora_moderation_local_stream_operate ev{};
    ev.struct_size = sizeof(ev);
    char op_buf[256]{};
    const cohavora_business_status st = cohavora_moderation_decode_stream_operate_local(
        ptr, len, local_id.c_str(), &ev, op_buf, sizeof(op_buf));
    if (st != COHAVORA_BIZ_STATUS_OK) {
        return MakeString(env, "");
    }
    nlohmann::json obj = {
        {"operatorUserId", std::string(op_buf)},
        {"hasCameraOnEntry", ev.has_camera_on_entry != 0},
        {"cameraOnEntry", ev.camera_on_entry != 0},
        {"hasMicrophoneOnEntry", ev.has_microphone_on_entry != 0},
        {"microphoneOnEntry", ev.microphone_on_entry != 0},
    };
    return MakeStringView(
        env, obj.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
}

napi_value NapiModerationEncodeHandJson(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    bool raised = false;
    if (argc < 1 || !GetBool(env, argv[0], &raised)) {
        return MakeString(env, "");
    }
    std::string encoded;
    if (!FetchBizStr([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_moderation_encode_hand_json(raised ? 1u : 0u, buf, cap, out_len);
        }, encoded)) {
        return MakeString(env, "");
    }
    return encoded.empty() ? MakeString(env, "") : MakeStringView(env, encoded);
}

napi_value NapiModerationDecodeHandJson(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string raw_json;
    if (argc < 1 || !GetUtf8(env, argv[0], &raw_json) ||
        raw_json.empty() || raw_json.find('\0') != std::string::npos) {
        return MakeInt32(env, -1);
    }
    uint8_t raised = 0;
    const cohavora_business_status st = cohavora_moderation_decode_hand_json(
        raw_json.c_str(), &raised);
    if (st != COHAVORA_BIZ_STATUS_OK) {
        return MakeInt32(env, -1);
    }
    return MakeInt32(env, raised != 0 ? 1 : 0);
}

napi_value NapiModerationParseRoomAuthorityJson(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string raw_json;
    if (argc < 1 || !GetUtf8(env, argv[0], &raw_json)) {
        return MakeString(env, "");
    }
    std::string out;
    if (!FetchBizStr([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_moderation_parse_room_authority_json(raw_json.c_str(), buf, cap, out_len);
        }, out)) {
        return MakeString(env, "");
    }
    return out.empty() ? MakeString(env, "") : MakeStringView(env, out);
}

napi_value NapiModerationAuthorizeAction(napi_env env, napi_callback_info info) {
    size_t argc = 7;
    napi_value argv[7]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    bool origin_is_server = false;
    std::string sender;
    std::string claimed;
    std::string target;
    std::string host;
    std::vector<std::string> cohosts;
    int32_t action_kind = -1;
    if (argc < 7 ||
        !GetBool(env, argv[0], &origin_is_server) ||
        !GetUtf8(env, argv[1], &sender) ||
        !GetUtf8(env, argv[2], &claimed) ||
        !GetUtf8(env, argv[3], &target) ||
        !GetUtf8(env, argv[4], &host) ||
        !GetStringArray(env, argv[5], &cohosts) ||
        !GetInt32(env, argv[6], &action_kind)) {
        return MakeBool(env, false);
    }
    std::vector<const char*> ptrs;
    ptrs.reserve(cohosts.size());
    for (const auto& cid : cohosts) {
        ptrs.push_back(cid.c_str());
    }
    const uint8_t allowed = cohavora_moderation_authorize_action(
        origin_is_server ? 1u : 0u,
        sender.c_str(),
        claimed.c_str(),
        target.c_str(),
        host.c_str(),
        ptrs.empty() ? nullptr : ptrs.data(),
        ptrs.size(),
        action_kind);
    return MakeBool(env, allowed != 0u);
}

napi_value NapiModerationDecodeNotifyJson(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    const uint8_t* ptr = nullptr;
    size_t len = 0;
    std::string local_id;
    if (argc < 2 || !BorrowByteSpan(env, argv[0], &ptr, &len) || len == 0) {
        return MakeString(env, "");
    }
    GetUtf8(env, argv[1], &local_id);
    std::string out;
    if (!FetchBizStr([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_moderation_decode_notify_json(ptr, len, local_id.c_str(), buf, cap, out_len);
        }, out)) {
        return MakeString(env, "");
    }
    return out.empty() ? MakeString(env, "") : MakeStringView(env, out);
}

napi_value NapiTranscriptAggregatorCreate(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t max_entries = 0;
    if (argc >= 1) GetInt32(env, argv[0], &max_entries);
    auto* agg = cohavora_transcript_aggregator_create(
        max_entries > 0 ? static_cast<size_t>(max_entries) : 0u);
    if (!agg) {
        return MakeNull(env);
    }
    return WrapHandle(env, HandleMagic::kTranscriptAggregator, agg, [](void* p) {
        cohavora_transcript_aggregator_destroy(static_cast<cohavora_transcript_aggregator*>(p));
    });
}

napi_value NapiTranscriptAggregatorDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* agg = static_cast<cohavora_transcript_aggregator*>(
            ClearHandle(env, argv[0], HandleMagic::kTranscriptAggregator));
        if (agg) {
            cohavora_transcript_aggregator_destroy(agg);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiTranscriptAggregatorClear(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* agg = UnwrapHandle<cohavora_transcript_aggregator>(
            env, argv[0], HandleMagic::kTranscriptAggregator);
        if (agg) {
            cohavora_transcript_aggregator_clear(agg);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiTranscriptAggregatorIngestNative(napi_env env, napi_callback_info info) {
    size_t argc = 15;
    napi_value argv[15]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 15) {
        return MakeBool(env, false);
    }
    auto* agg = UnwrapHandle<cohavora_transcript_aggregator>(
        env, argv[0], HandleMagic::kTranscriptAggregator);
    if (!agg) {
        return MakeBool(env, false);
    }
    std::string spk;
    std::string seg;
    std::string txt;
    std::string src_txt;
    std::string src_lang;
    std::string lang;
    std::string track;
    std::string res_name;
    int64_t ts_ms = 0;
    int64_t end_ms = 0;
    bool is_final = false;
    bool is_translated = false;
    bool is_local = false;
    bool is_agent = false;

    GetUtf8(env, argv[1], &spk);
    GetUtf8(env, argv[2], &seg);
    GetUtf8(env, argv[3], &txt);
    GetUtf8(env, argv[4], &src_txt);
    GetUtf8(env, argv[5], &src_lang);
    GetUtf8(env, argv[6], &lang);
    GetUtf8(env, argv[7], &track);
    GetInt64(env, argv[8], &ts_ms);
    GetInt64(env, argv[9], &end_ms);
    GetBool(env, argv[10], &is_final);
    GetBool(env, argv[11], &is_translated);
    GetBool(env, argv[12], &is_local);
    GetBool(env, argv[13], &is_agent);
    GetUtf8(env, argv[14], &res_name);

    const uint8_t changed = cohavora_transcript_aggregator_ingest_native(
        agg,
        spk.c_str(),
        seg.c_str(),
        txt.c_str(),
        src_txt.c_str(),
        src_lang.c_str(),
        lang.c_str(),
        track.c_str(),
        ts_ms,
        end_ms,
        is_final ? 1u : 0u,
        is_translated ? 1u : 0u,
        is_local ? 1u : 0u,
        is_agent ? 1u : 0u,
        res_name.c_str());
    return MakeBool(env, changed != 0);
}

napi_value NapiTranscriptAggregatorEntriesJson(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) {
        return MakeString(env, "[]");
    }
    auto* agg = UnwrapHandle<cohavora_transcript_aggregator>(
        env, argv[0], HandleMagic::kTranscriptAggregator);
    if (!agg) {
        return MakeString(env, "[]");
    }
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
                {"sourceLanguage", seg->source_language ? seg->source_language : ""},
                {"language", seg->language ? seg->language : ""},
                {"trackSid", seg->track_sid ? seg->track_sid : ""},
                {"isFinal", seg->is_final != 0},
                {"isTranslated", seg->is_translated != 0},
                {"isLocalSpeaker", seg->is_local_speaker != 0},
                {"timestampMs", seg->timestamp_ms},
                {"endTimeMs", seg->end_time_ms},
            });
        },
        &arr);
    const std::string dumped =
        arr.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    return dumped.empty() ? MakeString(env, "[]") : MakeStringView(env, dumped);
}

napi_value NapiBuildUiNavigationGuide(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t platform = COHAVORA_UI_PLATFORM_HARMONYOS;
    std::string labels_json = "{}";
    bool show_console_button = false;
    if (argc >= 1) {
        GetInt32(env, argv[0], &platform);
    }
    if (argc >= 2) {
        GetUtf8(env, argv[1], &labels_json);
    }
    if (argc >= 3) {
        GetBool(env, argv[2], &show_console_button);
    }
    std::string out;
    if (!FetchBizStr([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_agent_build_ui_navigation_guide(
                platform,
                labels_json.empty() ? "{}" : labels_json.c_str(),
                show_console_button ? 1u : 0u,
                buf,
                cap,
                out_len);
        }, out)) {
        return MakeString(env, "");
    }
    return out.empty() ? MakeString(env, "") : MakeStringView(env, out);
}

napi_value NapiBuildClientPreferencesUiDetails(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    int32_t platform = COHAVORA_UI_PLATFORM_HARMONYOS;
    std::string raw_prefs = "{}";
    std::string labels_json = "{}";
    if (argc >= 1) {
        GetInt32(env, argv[0], &platform);
    }
    if (argc >= 2) {
        GetUtf8(env, argv[1], &raw_prefs);
    }
    if (argc >= 3) {
        GetUtf8(env, argv[2], &labels_json);
    }
    std::string out;
    if (!FetchBizStr([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_agent_build_client_preferences_ui_details(
                platform,
                raw_prefs.empty() ? "{}" : raw_prefs.c_str(),
                labels_json.empty() ? "{}" : labels_json.c_str(),
                buf,
                cap,
                out_len);
        }, out)) {
        return MakeString(env, "{}");
    }
    return out.empty() ? MakeString(env, "{}") : MakeStringView(env, out);
}

cohavora_meeting_tool_filter ReadNapiToolFilter(napi_env env, napi_value* argv, size_t start_idx, size_t argc) {
    cohavora_meeting_tool_filter f{};
    f.struct_size = sizeof(f);
    int32_t plat = COHAVORA_TOOL_PLATFORM_MOBILE;
    bool in_meeting = false;
    bool allow_in_meeting = true;
    bool writes = true;
    bool is_host = false;
    bool account_dir = false;
    bool client_prefs = true;
    bool encrypted = false;
    bool e2ee_auth = true;
    if (argc > start_idx + 0) GetInt32(env, argv[start_idx + 0], &plat);
    if (argc > start_idx + 1) GetBool(env, argv[start_idx + 1], &in_meeting);
    if (argc > start_idx + 2) GetBool(env, argv[start_idx + 2], &allow_in_meeting);
    if (argc > start_idx + 3) GetBool(env, argv[start_idx + 3], &writes);
    if (argc > start_idx + 4) GetBool(env, argv[start_idx + 4], &is_host);
    if (argc > start_idx + 5) GetBool(env, argv[start_idx + 5], &account_dir);
    if (argc > start_idx + 6) GetBool(env, argv[start_idx + 6], &client_prefs);
    if (argc > start_idx + 7) GetBool(env, argv[start_idx + 7], &encrypted);
    if (argc > start_idx + 8) GetBool(env, argv[start_idx + 8], &e2ee_auth);
    f.platform = plat;
    f.in_meeting = in_meeting ? 1u : 0u;
    f.allow_in_meeting_tools = allow_in_meeting ? 1u : 0u;
    f.writes_enabled = writes ? 1u : 0u;
    f.is_host = is_host ? 1u : 0u;
    f.account_directory_allowed = account_dir ? 1u : 0u;
    f.client_prefs_allowed = client_prefs ? 1u : 0u;
    f.encrypted_meeting = encrypted ? 1u : 0u;
    f.e2ee_context_authorized = e2ee_auth ? 1u : 0u;
    return f;
}

napi_value NapiFollowupBuildSystemPrompt(napi_env env, napi_callback_info) {
    std::string out;
    if (!FetchBizStr([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_agent_build_followup_system_prompt(buf, cap, out_len);
        }, out)) {
        return MakeString(env, "");
    }
    return out.empty() ? MakeString(env, "") : MakeStringView(env, out);
}

napi_value NapiFollowupFilterCreate(napi_env env, napi_callback_info) {
    auto* f = cohavora_followup_filter_create();
    if (!f) return MakeNull(env);
    return WrapHandle(env, HandleMagic::kFollowupStreamFilter, f, [](void* p) {
        cohavora_followup_filter_destroy(static_cast<cohavora_followup_stream_filter*>(p));
    });
}

napi_value NapiFollowupFilterDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* f = static_cast<cohavora_followup_stream_filter*>(
            ClearHandle(env, argv[0], HandleMagic::kFollowupStreamFilter));
        if (f) cohavora_followup_filter_destroy(f);
    }
    return MakeUndefined(env);
}

napi_value NapiFollowupFilterReset(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* f = UnwrapHandle<cohavora_followup_stream_filter>(
            env, argv[0], HandleMagic::kFollowupStreamFilter);
        if (f) cohavora_followup_filter_reset(f);
    }
    return MakeUndefined(env);
}

napi_value NapiFollowupFilterFeed(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeString(env, "");
    auto* f = UnwrapHandle<cohavora_followup_stream_filter>(
        env, argv[0], HandleMagic::kFollowupStreamFilter);
    if (!f) return MakeString(env, "");
    std::string input;
    GetUtf8(env, argv[1], &input);
    std::string out;
    if (!FetchBizStr([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_followup_filter_feed(f, input.data(), input.size(), buf, cap, out_len);
        }, out)) {
        return MakeString(env, "");
    }
    return out.empty() ? MakeString(env, "") : MakeStringView(env, out);
}

napi_value NapiFollowupFilterFlushJson(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeString(env, R"({"cleanTail":"","status":0,"rawJson":""})");
    auto* f = UnwrapHandle<cohavora_followup_stream_filter>(
        env, argv[0], HandleMagic::kFollowupStreamFilter);
    if (!f) return MakeString(env, R"({"cleanTail":"","status":0,"rawJson":""})");
    std::string out;
    if (!FetchBizStr([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_followup_filter_flush(f, buf, cap, out_len);
        }, out)) {
        return MakeString(env, R"({"cleanTail":"","status":0,"rawJson":""})");
    }
    return out.empty() ? MakeString(env, R"({"cleanTail":"","status":0,"rawJson":""})") : MakeStringView(env, out);
}

napi_value NapiFollowupEngineCreate(napi_env env, napi_callback_info) {
    auto* eng = cohavora_followup_engine_create();
    if (!eng) return MakeNull(env);
    return WrapHandle(env, HandleMagic::kFollowupEngine, eng, [](void* p) {
        cohavora_followup_engine_destroy(static_cast<cohavora_followup_engine*>(p));
    });
}

napi_value NapiFollowupEngineDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* eng = static_cast<cohavora_followup_engine*>(
            ClearHandle(env, argv[0], HandleMagic::kFollowupEngine));
        if (eng) cohavora_followup_engine_destroy(eng);
    }
    return MakeUndefined(env);
}

napi_value NapiFollowupEngineClear(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* eng = UnwrapHandle<cohavora_followup_engine>(
            env, argv[0], HandleMagic::kFollowupEngine);
        if (eng) cohavora_followup_engine_clear(eng);
    }
    return MakeUndefined(env);
}

napi_value NapiFollowupEngineRecordTool(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 5) return MakeUndefined(env);
    auto* eng = UnwrapHandle<cohavora_followup_engine>(
        env, argv[0], HandleMagic::kFollowupEngine);
    if (!eng) return MakeUndefined(env);
    int64_t turn_gen = 0;
    std::string tool_id;
    std::string args_json;
    std::string res_json;
    GetInt64(env, argv[1], &turn_gen);
    GetUtf8(env, argv[2], &tool_id);
    GetUtf8(env, argv[3], &args_json);
    GetUtf8(env, argv[4], &res_json);
    cohavora_followup_engine_record_tool(
        eng,
        turn_gen >= 0 ? static_cast<uint64_t>(turn_gen) : 0u,
        tool_id.c_str(),
        args_json.c_str(),
        res_json.c_str());
    return MakeUndefined(env);
}

napi_value NapiFollowupEngineEvaluateJson(napi_env env, napi_callback_info info) {
    size_t argc = 11;
    napi_value argv[11]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 11) return MakeString(env, "[]");
    auto* eng = UnwrapHandle<cohavora_followup_engine>(
        env, argv[0], HandleMagic::kFollowupEngine);
    if (!eng) return MakeString(env, "[]");
    std::string req_json;
    GetUtf8(env, argv[1], &req_json);
    const cohavora_meeting_tool_filter filter = ReadNapiToolFilter(env, argv, 2, argc);
    std::string out;
    if (!FetchBizStr([&](char* buf, size_t cap, size_t* out_len) {
            return cohavora_followup_engine_evaluate(eng, req_json.c_str(), &filter, buf, cap, out_len);
        }, out)) {
        return MakeString(env, "[]");
    }
    return out.empty() ? MakeString(env, "[]") : MakeStringView(env, out);
}

napi_value NapiFollowupEngineRecordEvent(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeUndefined(env);
    auto* eng = UnwrapHandle<cohavora_followup_engine>(
        env, argv[0], HandleMagic::kFollowupEngine);
    if (!eng) return MakeUndefined(env);
    std::string item_id;
    int32_t event_kind = 0;
    GetUtf8(env, argv[1], &item_id);
    GetInt32(env, argv[2], &event_kind);
    cohavora_followup_engine_record_event(eng, item_id.c_str(), event_kind);
    return MakeUndefined(env);
}

napi_value NapiFollowupEngineValidateClick(napi_env env, napi_callback_info info) {
    size_t argc = 11;
    napi_value argv[11]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 11) return MakeBool(env, false);
    auto* eng = UnwrapHandle<cohavora_followup_engine>(
        env, argv[0], HandleMagic::kFollowupEngine);
    if (!eng) return MakeBool(env, false);
    std::string click_json;
    GetUtf8(env, argv[1], &click_json);
    const cohavora_meeting_tool_filter filter = ReadNapiToolFilter(env, argv, 2, argc);
    uint8_t allowed = 0;
    const cohavora_business_status st = cohavora_followup_engine_validate_click(
        eng, click_json.c_str(), &filter, &allowed);
    return MakeBool(env, st == COHAVORA_BIZ_STATUS_OK && allowed != 0);
}

} // namespace

void RegisterProtocolBridgeNapiMethods(std::vector<napi_property_descriptor>& out) {
    out.push_back(MakeMethod("endpointEvaluate", &NapiEndpointEvaluate));
    out.push_back(MakeMethod("endpointIsSameOrigin", &NapiEndpointIsSameOrigin));
    out.push_back(MakeMethod("endpointBuildWsUrl", &NapiEndpointBuildWsUrl));
    out.push_back(MakeMethod("redactUrl", &NapiRedactUrl));
    out.push_back(MakeMethod("redactLogText", &NapiRedactLogText));
    out.push_back(MakeMethod("accountValidatePasswordUpdate", &NapiAccountValidatePasswordUpdate));
    out.push_back(MakeMethod("omClassifyError", &NapiOmClassifyError));
    out.push_back(MakeMethod("annotationPacketEncodeJson", &NapiAnnotationPacketEncodeJson));
    out.push_back(MakeMethod("annotationPacketDecodeJson", &NapiAnnotationPacketDecodeJson));
    out.push_back(MakeMethod("moderationEncodeJson", &NapiModerationEncodeJson));
    out.push_back(MakeMethod("moderationDecodeJson", &NapiModerationDecodeJson));
    out.push_back(MakeMethod("moderationEncodeStreamOperate", &NapiModerationEncodeStreamOperate));
    out.push_back(MakeMethod("moderationDecodeStreamOperateLocal", &NapiModerationDecodeStreamOperateLocal));
    out.push_back(MakeMethod("moderationEncodeHandJson", &NapiModerationEncodeHandJson));
    out.push_back(MakeMethod("moderationDecodeHandJson", &NapiModerationDecodeHandJson));
    out.push_back(MakeMethod("moderationParseRoomAuthorityJson", &NapiModerationParseRoomAuthorityJson));
    out.push_back(MakeMethod("moderationAuthorizeAction", &NapiModerationAuthorizeAction));
    out.push_back(MakeMethod("moderationDecodeNotifyJson", &NapiModerationDecodeNotifyJson));
    out.push_back(MakeMethod("transcriptAggregatorCreate", &NapiTranscriptAggregatorCreate));
    out.push_back(MakeMethod("transcriptAggregatorDestroy", &NapiTranscriptAggregatorDestroy));
    out.push_back(MakeMethod("transcriptAggregatorClear", &NapiTranscriptAggregatorClear));
    out.push_back(MakeMethod("transcriptAggregatorIngestNative", &NapiTranscriptAggregatorIngestNative));
    out.push_back(MakeMethod("transcriptAggregatorEntriesJson", &NapiTranscriptAggregatorEntriesJson));
    out.push_back(MakeMethod("buildUiNavigationGuide", &NapiBuildUiNavigationGuide));
    out.push_back(MakeMethod("buildClientPreferencesUiDetails", &NapiBuildClientPreferencesUiDetails));
    out.push_back(MakeMethod("followupBuildSystemPrompt", &NapiFollowupBuildSystemPrompt));
    out.push_back(MakeMethod("followupFilterCreate", &NapiFollowupFilterCreate));
    out.push_back(MakeMethod("followupFilterDestroy", &NapiFollowupFilterDestroy));
    out.push_back(MakeMethod("followupFilterReset", &NapiFollowupFilterReset));
    out.push_back(MakeMethod("followupFilterFeed", &NapiFollowupFilterFeed));
    out.push_back(MakeMethod("followupFilterFlushJson", &NapiFollowupFilterFlushJson));
    out.push_back(MakeMethod("followupEngineCreate", &NapiFollowupEngineCreate));
    out.push_back(MakeMethod("followupEngineDestroy", &NapiFollowupEngineDestroy));
    out.push_back(MakeMethod("followupEngineClear", &NapiFollowupEngineClear));
    out.push_back(MakeMethod("followupEngineRecordTool", &NapiFollowupEngineRecordTool));
    out.push_back(MakeMethod("followupEngineEvaluateJson", &NapiFollowupEngineEvaluateJson));
    out.push_back(MakeMethod("followupEngineRecordEvent", &NapiFollowupEngineRecordEvent));
    out.push_back(MakeMethod("followupEngineValidateClick", &NapiFollowupEngineValidateClick));
}

} // namespace cohavora::ohos_napi
