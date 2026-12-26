// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "annotation_view_json.h"
#include "business_c_common.h"

#include "src/core/annotation/annotation_packet_codec.h"
#include "src/core/moderation/meeting_moderation_codec.h"
#include "src/core/transcript/live_transcript_aggregator.h"

#include <nlohmann/json.hpp>

#include <cstring>
#include <mutex>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace cohavora::business_c;

cohavora_annotation_point ToCPoint(const cohavora::annotation::NormalizedPoint& p) noexcept {
    cohavora_annotation_point out{};
    out.x = p.x;
    out.y = p.y;
    return out;
}

cohavora::annotation::NormalizedPoint FromCPoint(const cohavora_annotation_point& p) noexcept {
    return cohavora::annotation::NormalizedPoint{p.x, p.y};
}

cohavora_annotation_packet_view BuildAnnotationView(
    const cohavora::annotation::AnnotationPacket& pkt,
    std::vector<cohavora_annotation_point>& pts_buf) noexcept {
    pts_buf.clear();
    if (pkt.has_stroke && !pkt.stroke.points.empty()) {
        pts_buf.reserve(pkt.stroke.points.size());
        for (const auto& pt : pkt.stroke.points) {
            pts_buf.push_back(ToCPoint(pt));
        }
    }
    cohavora_annotation_packet_view view{};
    view.struct_size = sizeof(view);
    view.action = static_cast<int32_t>(pkt.action);
    view.tool = pkt.has_stroke
        ? static_cast<int32_t>(pkt.stroke.tool)
        : COHAVORA_ANNOTATION_TOOL_PEN;
    view.color_argb = pkt.has_stroke
        ? pkt.stroke.color_argb
        : cohavora::annotation::kDefaultColorArgb;
    view.width = pkt.has_stroke
        ? pkt.stroke.width
        : cohavora::annotation::kDefaultWidth;
    view.revision = pkt.revision;
    view.sender_identity = pkt.sender_identity.c_str();
    view.share_owner = pkt.share_owner.c_str();
    view.share_track_sid = pkt.share_track_sid.c_str();
    view.author_id = pkt.has_stroke && !pkt.stroke.author_id.empty()
        ? pkt.stroke.author_id.c_str()
        : pkt.author_id.c_str();
    view.stroke_id = pkt.has_stroke ? pkt.stroke.id.c_str() : "";
    view.text = pkt.has_stroke ? pkt.stroke.text.c_str() : "";
    view.points = pts_buf.empty() ? nullptr : pts_buf.data();
    view.point_count = pts_buf.size();
    view.start = pkt.has_stroke && pkt.stroke.has_start
        ? ToCPoint(pkt.stroke.start)
        : cohavora_annotation_point{0.0f, 0.0f};
    view.end = pkt.has_stroke && pkt.stroke.has_end
        ? ToCPoint(pkt.stroke.end)
        : cohavora_annotation_point{0.0f, 0.0f};
    view.laser_point = pkt.has_laser_point
        ? ToCPoint(pkt.laser_point)
        : cohavora_annotation_point{0.0f, 0.0f};
    view.in_video = pkt.in_video ? 1u : 0u;
    view.has_stroke = pkt.has_stroke ? 1u : 0u;
    view.has_start = pkt.has_stroke && pkt.stroke.has_start ? 1u : 0u;
    view.has_end = pkt.has_stroke && pkt.stroke.has_end ? 1u : 0u;
    view.has_laser_point = pkt.has_laser_point ? 1u : 0u;
    return view;
}

cohavora_business_status WriteBinaryBuffer(
    const std::vector<uint8_t>& bytes,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len) noexcept {
    if (out_len) {
        *out_len = bytes.size();
    }
    if (!out_buf || out_cap < bytes.size()) {
        return COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL;
    }
    if (!bytes.empty()) {
        std::memcpy(out_buf, bytes.data(), bytes.size());
    }
    return COHAVORA_BIZ_STATUS_OK;
}

} // namespace

namespace cohavora::business_c {

void SerializeAnnotationView(const cohavora_annotation_packet_view* view, void* ud) {
    if (!view || !ud) return;
    nlohmann::json obj = {
        {"action", view->action},
        {"shareOwner", view->share_owner ? view->share_owner : ""},
        {"shareTrackSid", view->share_track_sid ? view->share_track_sid : ""},
        {"revision", view->revision},
        {"inVideo", view->in_video != 0},
        {"authorId", view->author_id ? view->author_id : ""},
        {"hasStroke", view->has_stroke != 0},
        {"hasLaser", view->has_laser_point != 0},
    };
    if (view->has_stroke != 0) {
        nlohmann::json pts = nlohmann::json::array();
        if (view->points) {
            for (size_t i = 0; i < view->point_count; ++i) {
                pts.push_back(nlohmann::json::array({view->points[i].x, view->points[i].y}));
            }
        }
        nlohmann::json stroke = {
            {"id", view->stroke_id ? view->stroke_id : ""},
            {"tool", view->tool},
            {"colorArgb", view->color_argb},
            {"width", view->width},
            {"points", std::move(pts)},
            {"hasStart", view->has_start != 0},
            {"hasEnd", view->has_end != 0},
            {"text", view->text ? view->text : ""},
        };
        if (view->has_start != 0) {
            stroke["start"] = nlohmann::json::array({view->start.x, view->start.y});
        }
        if (view->has_end != 0) {
            stroke["end"] = nlohmann::json::array({view->end.x, view->end.y});
        }
        obj["stroke"] = std::move(stroke);
    }
    if (view->has_laser_point != 0) {
        obj["laser"] = nlohmann::json::array({view->laser_point.x, view->laser_point.y});
    }
    *static_cast<std::string*>(ud) = obj.dump();
}

} // namespace cohavora::business_c

struct cohavora_annotation_tracker {
    std::mutex mutex;
    cohavora::annotation::AnnotationRevisionTracker impl;
};

struct cohavora_transcript_aggregator {
    std::mutex mutex;
    cohavora::transcript::LiveTranscriptAggregator impl;

    explicit cohavora_transcript_aggregator(size_t max_entries)
        : impl(max_entries) {}
};

cohavora_business_status cohavora_annotation_packet_encode_json(
    const cohavora_annotation_packet_input* input,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    if (!HasValidStructSize(input)) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    }
    if (input->action < COHAVORA_ANNOTATION_ACTION_ADD ||
        input->action > COHAVORA_ANNOTATION_ACTION_LASER ||
        input->tool < COHAVORA_ANNOTATION_TOOL_PEN ||
        input->tool > COHAVORA_ANNOTATION_TOOL_PAN) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    }
    if (input->point_count > 0 && !input->points) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    }
    try {
        cohavora::annotation::AnnotationPacket pkt;
        pkt.action = static_cast<cohavora::annotation::AnnotationAction>(input->action);
        pkt.share_owner = SafeString(input->share_owner);
        pkt.share_track_sid = SafeString(input->share_track_sid);
        pkt.revision = input->revision;
        pkt.in_video = input->in_video != 0;
        pkt.author_id = SafeString(input->author_id);
        pkt.has_stroke = input->has_stroke != 0;
        if (pkt.has_stroke) {
            pkt.stroke.id = SafeString(input->stroke_id);
            pkt.stroke.author_id = pkt.author_id;
            pkt.stroke.tool = static_cast<cohavora::annotation::AnnotationTool>(input->tool);
            pkt.stroke.color_argb = input->color_argb;
            pkt.stroke.width = input->width;
            pkt.stroke.points.reserve(input->point_count);
            for (size_t i = 0; i < input->point_count; ++i) {
                pkt.stroke.points.push_back(FromCPoint(input->points[i]));
            }
            pkt.stroke.has_start = input->has_start != 0;
            pkt.stroke.start = FromCPoint(input->start);
            pkt.stroke.has_end = input->has_end != 0;
            pkt.stroke.end = FromCPoint(input->end);
            pkt.stroke.text = SafeString(input->text);
        }
        pkt.has_laser_point = input->has_laser_point != 0;
        pkt.laser_point = FromCPoint(input->laser_point);

        const auto encoded = cohavora::annotation::EncodeAnnotationPacket(pkt);
        if (!encoded) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        return WriteStringBuffer(*encoded, out_buf, out_cap, out_len);
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_annotation_packet_decode_json(
    const char* sender_identity,
    const char* raw_json,
    cohavora_annotation_packet_fn visitor,
    void* user_data) {
    if (!sender_identity || !raw_json) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    }
    try {
        const auto decoded = cohavora::annotation::DecodeAnnotationPacket(
            SafeStringView(sender_identity), SafeStringView(raw_json));
        if (!decoded) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        if (visitor) {
            std::vector<cohavora_annotation_point> pts;
            const auto view = BuildAnnotationView(*decoded, pts);
            visitor(&view, user_data);
        }
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_annotation_tracker* cohavora_annotation_tracker_create(void) {
    return GuardValue<cohavora_annotation_tracker*>(nullptr, []() {
        return new cohavora_annotation_tracker();
    });
}

void cohavora_annotation_tracker_destroy(cohavora_annotation_tracker* tracker) {
    GuardVoid([&]() {
        delete tracker;
    });
}

void cohavora_annotation_tracker_clear(cohavora_annotation_tracker* tracker) {
    GuardVoid([&]() {
        if (!tracker) return;
        std::lock_guard<std::mutex> lock(tracker->mutex);
        tracker->impl.Clear();
    });
}

size_t cohavora_annotation_tracker_size(const cohavora_annotation_tracker* tracker) {
    return GuardValue<size_t>(0u, [&]() -> size_t {
        if (!tracker) return 0u;
        auto* mut = const_cast<cohavora_annotation_tracker*>(tracker);
        std::lock_guard<std::mutex> lock(mut->mutex);
        return mut->impl.Size();
    });
}

uint8_t cohavora_annotation_tracker_check_and_project(
    cohavora_annotation_tracker* tracker,
    const char* selected_owner,
    const char* selected_track,
    const char* sender_identity,
    const char* raw_json,
    cohavora_annotation_packet_fn visitor,
    void* user_data) {
    if (!tracker || !selected_owner || !selected_track || !sender_identity || !raw_json) {
        return 0u;
    }
    try {
        const auto decoded = cohavora::annotation::DecodeAnnotationPacket(
            SafeStringView(sender_identity), SafeStringView(raw_json));
        if (!decoded) {
            return 0u;
        }
        {
            std::lock_guard<std::mutex> lock(tracker->mutex);
            if (!tracker->impl.CheckAndAdvance(
                    SafeStringView(selected_owner),
                    SafeStringView(selected_track),
                    *decoded)) {
                return 0u;
            }
        }
        if (visitor) {
            std::vector<cohavora_annotation_point> pts;
            const auto view = BuildAnnotationView(*decoded, pts);
            visitor(&view, user_data);
        }
        return 1u;
    } catch (const std::bad_alloc&) {
        return 0u;
    } catch (const std::exception&) {
        return 0u;
    } catch (...) {
        return 0u;
    }
}

cohavora_business_status cohavora_moderation_encode_stream_operate(
    const char* operator_user_id,
    const char* const* target_user_ids,
    size_t target_count,
    uint8_t has_camera_on_entry,
    uint8_t camera_on_entry,
    uint8_t has_microphone_on_entry,
    uint8_t microphone_on_entry,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len) {
    if (!target_user_ids || target_count == 0) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    }
    try {
        std::vector<std::string> targets;
        targets.reserve(target_count);
        for (size_t i = 0; i < target_count; ++i) {
            targets.push_back(SafeString(target_user_ids[i]));
        }
        const std::optional<bool> cam = has_camera_on_entry != 0
            ? std::optional<bool>(camera_on_entry != 0)
            : std::nullopt;
        const std::optional<bool> mic = has_microphone_on_entry != 0
            ? std::optional<bool>(microphone_on_entry != 0)
            : std::nullopt;
        const auto bytes = cohavora::moderation::EncodeStreamOperate(
            SafeStringView(operator_user_id), targets, cam, mic);
        if (!bytes) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        return WriteBinaryBuffer(*bytes, out_buf, out_cap, out_len);
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_moderation_encode_kick_off(
    const char* operator_user_id,
    const char* target_user_id,
    const char* nickname,
    int32_t reason_code,
    const char* reason,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len) {
    if (IsNullOrEmpty(target_user_id)) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    }
    try {
        cohavora::moderation::NotifyMeetingData msg;
        msg.operator_user_id = SafeString(operator_user_id);
        msg.type = cohavora::moderation::NotifyMessageType::KickOffMeeting;
        msg.kick_off.user_id = SafeString(target_user_id);
        msg.kick_off.nickname = SafeString(nickname);
        msg.kick_off.reason_code = reason_code;
        msg.kick_off.reason = SafeString(reason);
        const auto bytes = cohavora::moderation::EncodeNotifyMeetingData(msg);
        if (!bytes) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        return WriteBinaryBuffer(*bytes, out_buf, out_cap, out_len);
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_moderation_encode_meeting_host(
    const char* operator_user_id,
    const char* operator_nickname,
    const char* target_user_id,
    const char* host_type,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len) {
    if (IsNullOrEmpty(target_user_id)) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    }
    try {
        cohavora::moderation::NotifyMeetingData msg;
        msg.operator_user_id = SafeString(operator_user_id);
        msg.type = cohavora::moderation::NotifyMessageType::MeetingHost;
        msg.meeting_host.operator_nickname = SafeString(operator_nickname);
        msg.meeting_host.user_id = SafeString(target_user_id);
        msg.meeting_host.host_type = SafeString(host_type);
        const auto bytes = cohavora::moderation::EncodeNotifyMeetingData(msg);
        if (!bytes) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        return WriteBinaryBuffer(*bytes, out_buf, out_cap, out_len);
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_moderation_decode_notify_pb(
    const uint8_t* data,
    size_t len,
    cohavora_moderation_notify_fn visitor,
    void* user_data) {
    if (!data || len == 0) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    }
    try {
        const auto decoded = cohavora::moderation::DecodeNotifyMeetingData(data, len);
        if (!decoded) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        if (visitor) {
            std::vector<cohavora_moderation_stream_op_item> ops;
            ops.reserve(decoded->stream_operate.operations.size());
            for (const auto& op : decoded->stream_operate.operations) {
                cohavora_moderation_stream_op_item item{};
                item.user_id = op.user_id.c_str();
                item.has_camera_on_entry = op.camera_on_entry.has_value() ? 1u : 0u;
                item.camera_on_entry = op.camera_on_entry.value_or(false) ? 1u : 0u;
                item.has_microphone_on_entry = op.microphone_on_entry.has_value() ? 1u : 0u;
                item.microphone_on_entry = op.microphone_on_entry.value_or(false) ? 1u : 0u;
                ops.push_back(item);
            }
            cohavora_moderation_notify_view view{};
            view.struct_size = sizeof(view);
            view.message_type = static_cast<int32_t>(decoded->type);
            view.operator_user_id = decoded->operator_user_id.c_str();
            view.stream_operations = ops.empty() ? nullptr : ops.data();
            view.stream_operation_count = ops.size();
            view.target_user_id = decoded->type == cohavora::moderation::NotifyMessageType::MeetingHost
                ? decoded->meeting_host.user_id.c_str()
                : decoded->kick_off.user_id.c_str();
            view.nickname = decoded->type == cohavora::moderation::NotifyMessageType::MeetingHost
                ? decoded->meeting_host.operator_nickname.c_str()
                : decoded->kick_off.nickname.c_str();
            view.host_type = decoded->meeting_host.host_type.c_str();
            view.reason_code = decoded->kick_off.reason_code.value_or(-1);
            view.reason = decoded->kick_off.reason.c_str();
            visitor(&view, user_data);
        }
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_moderation_decode_stream_operate_local(
    const uint8_t* data,
    size_t len,
    const char* local_user_id,
    cohavora_moderation_local_stream_operate* out_event,
    char* out_operator_buf,
    size_t out_operator_cap) {
    if (!data || len == 0 || IsNullOrEmpty(local_user_id) || !HasValidStructSize(out_event)) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    }
    try {
        const auto parsed = cohavora::moderation::DecodeNotifyMeetingData(data, len);
        if (!parsed || parsed->type != cohavora::moderation::NotifyMessageType::StreamOperate) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto matched = cohavora::moderation::DecodeStreamOperateForLocal(
            data, len, SafeStringView(local_user_id));
        if (!matched) {
            return COHAVORA_BIZ_STATUS_NOT_FOUND;
        }
        std::memset(out_event, 0, sizeof(*out_event));
        out_event->struct_size = sizeof(*out_event);
        out_event->has_camera_on_entry = matched->camera_on_entry.has_value() ? 1u : 0u;
        out_event->camera_on_entry = matched->camera_on_entry.value_or(false) ? 1u : 0u;
        out_event->has_microphone_on_entry = matched->microphone_on_entry.has_value() ? 1u : 0u;
        out_event->microphone_on_entry = matched->microphone_on_entry.value_or(false) ? 1u : 0u;
        if (out_operator_buf && out_operator_cap > 0) {
            CopyStringTruncated(out_operator_buf, out_operator_cap, matched->operator_user_id);
        }
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_moderation_encode_hand_json(
    uint8_t raised,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    try {
        const std::string encoded = cohavora::moderation::EncodeHandControlJson(raised != 0);
        return WriteStringBuffer(encoded, out_buf, out_cap, out_len);
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_moderation_decode_hand_json(
    const char* raw_json,
    uint8_t* out_raised) {
    if (!raw_json || !out_raised) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    }
    try {
        const auto raised = cohavora::moderation::DecodeHandControlJson(SafeStringView(raw_json));
        if (!raised) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        *out_raised = *raised ? 1u : 0u;
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_moderation_encode_json(
    const cohavora_moderation_json_packet* packet,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    if (!HasValidStructSize(packet) ||
        packet->command < COHAVORA_MODERATION_CMD_MUTE_ALL ||
        packet->command > COHAVORA_MODERATION_CMD_SPOTLIGHT) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    }
    try {
        cohavora::moderation::ModerationJsonPacket core;
        core.command = static_cast<cohavora::moderation::ModerationJsonCommand>(packet->command);
        core.sender_identity = SafeString(packet->sender_identity);
        core.target_identity = SafeString(packet->target_identity);
        core.value_bool = packet->value_bool != 0;
        core.timestamp_ms = packet->timestamp_ms;
        const auto encoded = cohavora::moderation::EncodeModerationJson(core);
        if (!encoded) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        return WriteStringBuffer(*encoded, out_buf, out_cap, out_len);
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_moderation_decode_json(
    const char* raw_json,
    int64_t fallback_timestamp_ms,
    cohavora_moderation_json_fn visitor,
    void* user_data) {
    if (!raw_json) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    }
    try {
        const auto decoded = cohavora::moderation::DecodeModerationJson(
            SafeStringView(raw_json), fallback_timestamp_ms);
        if (!decoded) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        if (visitor) {
            cohavora_moderation_json_packet view{};
            view.struct_size = sizeof(view);
            view.command = static_cast<int32_t>(decoded->command);
            view.value_bool = decoded->value_bool ? 1u : 0u;
            view.timestamp_ms = decoded->timestamp_ms;
            view.sender_identity = decoded->sender_identity.c_str();
            view.target_identity = decoded->target_identity.c_str();
            visitor(&view, user_data);
        }
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_moderation_parse_room_authority_json(
    const char* raw_metadata_json,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    if (!raw_metadata_json) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    }
    try {
        const auto parsed = cohavora::moderation::ParseRoomAuthorityMetadata(
            SafeStringView(raw_metadata_json));
        const std::string serialized =
            cohavora::moderation::SerializeRoomAuthorityMetadataJson(parsed);
        return WriteStringBuffer(serialized, out_buf, out_cap, out_len);
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

uint8_t cohavora_moderation_authorize_action(
    uint8_t origin_is_server,
    const char* sender_identity,
    const char* claimed_operator_id,
    const char* target_identity,
    const char* effective_host_id,
    const char* const* cohost_ids,
    size_t cohost_count,
    int32_t action_kind) {
    if (action_kind < COHAVORA_MODERATION_ACTION_KICK_OFF_NOTIFY ||
        action_kind > COHAVORA_MODERATION_ACTION_SPOTLIGHT) {
        return 0u;
    }
    if (cohost_count > 0 && !cohost_ids) {
        return 0u;
    }
    try {
        std::vector<std::string> cohosts;
        const size_t capped = (std::min)(cohost_count, static_cast<size_t>(COHAVORA_MODERATION_MAX_TARGETS));
        cohosts.reserve(capped);
        for (size_t i = 0; i < capped; ++i) {
            if (cohost_ids[i] && cohost_ids[i][0] != '\0') {
                cohosts.emplace_back(cohost_ids[i]);
            }
        }
        const bool allowed = cohavora::moderation::AuthorizeModerationAction(
            origin_is_server != 0u,
            SafeStringView(sender_identity),
            SafeStringView(claimed_operator_id),
            SafeStringView(target_identity),
            SafeStringView(effective_host_id),
            cohosts,
            static_cast<cohavora::moderation::ModerationActionKind>(action_kind));
        return allowed ? 1u : 0u;
    } catch (...) {
        return 0u;
    }
}

cohavora_business_status cohavora_moderation_decode_notify_json(
    const uint8_t* data,
    size_t len,
    const char* local_user_id,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    if (!data || len == 0) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    }
    try {
        const auto serialized = cohavora::moderation::DecodeNotifyMeetingDataToJson(
            data, len, SafeStringView(local_user_id));
        if (!serialized) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        return WriteStringBuffer(*serialized, out_buf, out_cap, out_len);
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_moderation_classify_disconnect_json(
    int32_t raw_reason_code,
    const char* raw_message,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        const auto classified = cohavora::moderation::ClassifyRoomDisconnect(
            raw_reason_code, SafeStringView(raw_message));
        const std::string json =
            cohavora::moderation::SerializeRoomDisconnectClassificationJson(classified);
        return WriteStringBuffer(json, out_buf, out_cap, out_len);
    });
}

cohavora_transcript_aggregator* cohavora_transcript_aggregator_create(size_t max_entries) {
    return GuardValue<cohavora_transcript_aggregator*>(nullptr, [&]() {
        const size_t effective = max_entries == 0
            ? cohavora::transcript::kDefaultMaxEntries
            : max_entries;
        return new cohavora_transcript_aggregator(effective);
    });
}

void cohavora_transcript_aggregator_destroy(cohavora_transcript_aggregator* agg) {
    GuardVoid([&]() {
        delete agg;
    });
}

void cohavora_transcript_aggregator_clear(cohavora_transcript_aggregator* agg) {
    GuardVoid([&]() {
        if (!agg) return;
        std::lock_guard<std::mutex> lock(agg->mutex);
        agg->impl.Clear();
    });
}

size_t cohavora_transcript_aggregator_count(const cohavora_transcript_aggregator* agg) {
    return GuardValue<size_t>(0u, [&]() -> size_t {
        if (!agg) return 0u;
        auto* mut = const_cast<cohavora_transcript_aggregator*>(agg);
        std::lock_guard<std::mutex> lock(mut->mutex);
        return mut->impl.Count();
    });
}

uint8_t cohavora_transcript_aggregator_ingest_native(
    cohavora_transcript_aggregator* agg,
    const char* speaker_identity,
    const char* segment_id,
    const char* text,
    const char* source_text,
    const char* source_language,
    const char* language,
    const char* track_sid,
    int64_t timestamp_ms,
    int64_t end_time_ms,
    uint8_t is_final,
    uint8_t is_translated,
    uint8_t is_local_speaker,
    uint8_t is_agent_generated,
    const char* resolved_speaker_name) {
    if (!agg) return 0u;
    try {
        std::lock_guard<std::mutex> lock(agg->mutex);
        const std::string fallback_name = SafeString(resolved_speaker_name);
        const auto resolver = [&](std::string_view) -> std::string {
            return fallback_name;
        };
        return agg->impl.IngestNativeSegment(
                   SafeStringView(speaker_identity),
                   SafeStringView(segment_id),
                   SafeStringView(text),
                   SafeStringView(source_text),
                   SafeStringView(source_language),
                   SafeStringView(language),
                   SafeStringView(track_sid),
                   timestamp_ms,
                   end_time_ms,
                   is_final != 0,
                   is_translated != 0,
                   is_local_speaker != 0,
                   is_agent_generated != 0,
                   resolver)
                   ? 1u
                   : 0u;
    } catch (const std::bad_alloc&) {
        return 0u;
    } catch (const std::exception&) {
        return 0u;
    } catch (...) {
        return 0u;
    }
}

uint8_t cohavora_transcript_aggregator_ingest_raw(
    cohavora_transcript_aggregator* agg,
    const char* participant_identity,
    const char* default_segment_id,
    const char* raw_payload,
    size_t raw_len,
    uint8_t is_local_speaker,
    int64_t now_ms,
    const char* resolved_speaker_name) {
    if (!agg || !raw_payload) return 0u;
    try {
        std::lock_guard<std::mutex> lock(agg->mutex);
        const std::string fallback_name = SafeString(resolved_speaker_name);
        const auto resolver = [&](std::string_view) -> std::string {
            return fallback_name;
        };
        return agg->impl.IngestRawPayload(
                   SafeStringView(participant_identity),
                   SafeStringView(default_segment_id),
                   std::string_view(raw_payload, raw_len),
                   is_local_speaker != 0,
                   now_ms,
                   resolver)
                   ? 1u
                   : 0u;
    } catch (const std::bad_alloc&) {
        return 0u;
    } catch (const std::exception&) {
        return 0u;
    } catch (...) {
        return 0u;
    }
}

cohavora_business_status cohavora_transcript_aggregator_for_each(
    const cohavora_transcript_aggregator* agg,
    cohavora_transcript_segment_fn visitor,
    void* user_data) {
    if (!agg || !visitor) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    }
    try {
        std::vector<cohavora::transcript::TranscriptSegment> snapshot;
        {
            auto* mut = const_cast<cohavora_transcript_aggregator*>(agg);
            std::lock_guard<std::mutex> lock(mut->mutex);
            snapshot = mut->impl.Entries();
        }
        for (const auto& s : snapshot) {
            cohavora_transcript_segment_view view{};
            view.struct_size = sizeof(view);
            view.timestamp_ms = s.timestamp_ms;
            view.end_time_ms = s.end_time_ms;
            view.segment_id = s.segment_id.c_str();
            view.speaker_identity = s.speaker_identity.c_str();
            view.speaker_name = s.speaker_name.c_str();
            view.track_sid = s.track_sid.c_str();
            view.text = s.text.c_str();
            view.translated_text = s.translated_text.c_str();
            view.source_language = s.source_language.c_str();
            view.language = s.language.c_str();
            view.is_final = s.is_final ? 1u : 0u;
            view.is_local_speaker = s.is_local_speaker ? 1u : 0u;
            view.is_translated = s.is_translated ? 1u : 0u;
            view.is_agent_generated = s.is_agent_generated ? 1u : 0u;
            visitor(&view, user_data);
        }
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_transcript_aggregator_export_markdown(
    const cohavora_transcript_aggregator* agg,
    const char* meeting_title,
    const char* meeting_code,
    int64_t generated_at_ms,
    uint8_t is_ai_generated,
    const char* overview,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    if (!agg) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    }
    try {
        std::string md;
        {
            auto* mut = const_cast<cohavora_transcript_aggregator*>(agg);
            std::lock_guard<std::mutex> lock(mut->mutex);
            cohavora::transcript::MarkdownExportOptions opts;
            opts.meeting_title = SafeString(meeting_title);
            opts.meeting_code = SafeString(meeting_code);
            opts.generated_at_ms = generated_at_ms;
            opts.is_ai_generated = is_ai_generated != 0;
            opts.overview = SafeString(overview);
            md = mut->impl.ExportMarkdown(opts);
        }
        return WriteStringBuffer(md, out_buf, out_cap, out_len);
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}
