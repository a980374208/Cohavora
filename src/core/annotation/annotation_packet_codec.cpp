// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/annotation/annotation_packet_codec.h"

#include "src/core/json/fast_json.h"
#include "src/core/security/safe_log_redactor.h"

#if !defined(COHAVORA_HAS_YYJSON)
#include <nlohmann/json.hpp>
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>

namespace cohavora::annotation {
namespace {

bool IsBlankOrContainsNul(std::string_view s) noexcept {
    if (s.find('\0') != std::string_view::npos) return true;
    return s.find_first_not_of(" \t\r\n") == std::string_view::npos;
}

bool IsValidIdentifier(std::string_view s, size_t max_len = 128) noexcept {
    return !s.empty() && s.size() <= max_len && !IsBlankOrContainsNul(s);
}

bool EqualsIgnoreCaseAscii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[i]);
        const auto la = (ca >= 'A' && ca <= 'Z') ? static_cast<unsigned char>(ca - 'A' + 'a') : ca;
        const auto lb = (cb >= 'A' && cb <= 'Z') ? static_cast<unsigned char>(cb - 'A' + 'a') : cb;
        if (la != lb) return false;
    }
    return true;
}

std::string_view TrimAscii(std::string_view s) noexcept {
    size_t start = 0;
    while (start < s.size() &&
           (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start &&
           (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n')) {
        --end;
    }
    return s.substr(start, end - start);
}

bool IsNormalizedPointValid(const NormalizedPoint& pt) noexcept {
    return std::isfinite(pt.x) && std::isfinite(pt.y) &&
           pt.x >= 0.0f && pt.x <= 1.0f &&
           pt.y >= 0.0f && pt.y <= 1.0f;
}

#if defined(COHAVORA_HAS_YYJSON)
std::optional<NormalizedPoint> ParsePointPair(yyjson_val* arr) noexcept {
    if (!arr || !yyjson_is_arr(arr) || yyjson_arr_size(arr) < 2) {
        return std::nullopt;
    }
    yyjson_val* v0 = yyjson_arr_get(arr, 0);
    yyjson_val* v1 = yyjson_arr_get(arr, 1);
    if (!v0 || !v1 || !yyjson_is_num(v0) || !yyjson_is_num(v1)) {
        return std::nullopt;
    }
    const double dx = yyjson_get_num(v0);
    const double dy = yyjson_get_num(v1);
    if (!std::isfinite(dx) || !std::isfinite(dy)) {
        return std::nullopt;
    }
    const NormalizedPoint pt{static_cast<float>(dx), static_cast<float>(dy)};
    if (!IsNormalizedPointValid(pt)) {
        return std::nullopt;
    }
    return pt;
}

std::optional<uint64_t> ParsePositiveUint64(yyjson_val* val) noexcept {
    if (!val) return std::nullopt;
    if (yyjson_is_uint(val)) {
        const uint64_t v = yyjson_get_uint(val);
        return v > 0 ? std::optional<uint64_t>(v) : std::nullopt;
    }
    if (yyjson_is_sint(val)) {
        const int64_t v = yyjson_get_sint(val);
        return v > 0 ? std::optional<uint64_t>(static_cast<uint64_t>(v)) : std::nullopt;
    }
    if (yyjson_is_real(val)) {
        const double d = yyjson_get_real(val);
        if (!std::isfinite(d) || d <= 0.0 || d > 9007199254740991.0) {
            return std::nullopt;
        }
        const uint64_t v = static_cast<uint64_t>(d);
        if (static_cast<double>(v) == d) {
            return v;
        }
    }
    return std::nullopt;
}

yyjson_mut_val* MakePointPairVal(yyjson_mut_doc* doc, const NormalizedPoint& pt) noexcept {
    yyjson_mut_val* arr = yyjson_mut_arr(doc);
    yyjson_mut_arr_add_real(doc, arr, static_cast<double>(pt.x));
    yyjson_mut_arr_add_real(doc, arr, static_cast<double>(pt.y));
    return arr;
}
#else
std::optional<NormalizedPoint> ParsePointPair(const nlohmann::json& arr) {
    if (!arr.is_array() || arr.size() < 2) {
        return std::nullopt;
    }
    if (!arr[0].is_number() || !arr[1].is_number()) {
        return std::nullopt;
    }
    const double dx = arr[0].get<double>();
    const double dy = arr[1].get<double>();
    if (!std::isfinite(dx) || !std::isfinite(dy)) {
        return std::nullopt;
    }
    const NormalizedPoint pt{static_cast<float>(dx), static_cast<float>(dy)};
    if (!IsNormalizedPointValid(pt)) {
        return std::nullopt;
    }
    return pt;
}

std::optional<uint64_t> ParsePositiveUint64(const nlohmann::json& val) noexcept {
    if (val.is_number_unsigned()) {
        const uint64_t v = val.get<uint64_t>();
        return v > 0 ? std::optional<uint64_t>(v) : std::nullopt;
    }
    if (val.is_number_integer()) {
        const int64_t v = val.get<int64_t>();
        return v > 0 ? std::optional<uint64_t>(static_cast<uint64_t>(v)) : std::nullopt;
    }
    if (val.is_number_float()) {
        const double d = val.get<double>();
        if (!std::isfinite(d) || d <= 0.0 || d > 9007199254740991.0) {
            return std::nullopt;
        }
        const uint64_t v = static_cast<uint64_t>(d);
        if (static_cast<double>(v) == d) {
            return v;
        }
    }
    return std::nullopt;
}
#endif

} // namespace

std::string_view AnnotationActionToWire(AnnotationAction action) noexcept {
    switch (action) {
    case AnnotationAction::Add: return "add";
    case AnnotationAction::Undo: return "undo";
    case AnnotationAction::Clear: return "clear";
    case AnnotationAction::ClearAuthor: return "clear_author";
    case AnnotationAction::Laser: return "laser";
    }
    return "add";
}

std::optional<AnnotationAction> ParseAnnotationAction(std::string_view wire) noexcept {
    const std::string_view trimmed = TrimAscii(wire);
    if (EqualsIgnoreCaseAscii(trimmed, "add")) return AnnotationAction::Add;
    if (EqualsIgnoreCaseAscii(trimmed, "undo")) return AnnotationAction::Undo;
    if (EqualsIgnoreCaseAscii(trimmed, "clear")) return AnnotationAction::Clear;
    if (EqualsIgnoreCaseAscii(trimmed, "clear_author")) return AnnotationAction::ClearAuthor;
    if (EqualsIgnoreCaseAscii(trimmed, "laser")) return AnnotationAction::Laser;
    return std::nullopt;
}

std::string_view AnnotationToolToWire(AnnotationTool tool) noexcept {
    switch (tool) {
    case AnnotationTool::Pen: return "Pen";
    case AnnotationTool::Highlighter: return "Highlighter";
    case AnnotationTool::Line: return "Line";
    case AnnotationTool::Rectangle: return "Rectangle";
    case AnnotationTool::Ellipse: return "Ellipse";
    case AnnotationTool::Arrow: return "Arrow";
    case AnnotationTool::Text: return "Text";
    case AnnotationTool::Eraser: return "Eraser";
    case AnnotationTool::Laser: return "Laser";
    case AnnotationTool::Pan: return "Pan";
    }
    return "Pen";
}

AnnotationTool ParseAnnotationTool(std::string_view raw) noexcept {
    const std::string_view t = TrimAscii(raw);
    if (EqualsIgnoreCaseAscii(t, "Pen")) return AnnotationTool::Pen;
    if (EqualsIgnoreCaseAscii(t, "Highlighter") || EqualsIgnoreCaseAscii(t, "highlight")) {
        return AnnotationTool::Highlighter;
    }
    if (EqualsIgnoreCaseAscii(t, "Line")) return AnnotationTool::Line;
    if (EqualsIgnoreCaseAscii(t, "Rectangle") || EqualsIgnoreCaseAscii(t, "rect")) {
        return AnnotationTool::Rectangle;
    }
    if (EqualsIgnoreCaseAscii(t, "Ellipse") || EqualsIgnoreCaseAscii(t, "circle")) {
        return AnnotationTool::Ellipse;
    }
    if (EqualsIgnoreCaseAscii(t, "Arrow")) return AnnotationTool::Arrow;
    if (EqualsIgnoreCaseAscii(t, "Text")) return AnnotationTool::Text;
    if (EqualsIgnoreCaseAscii(t, "Eraser")) return AnnotationTool::Eraser;
    if (EqualsIgnoreCaseAscii(t, "Laser")) return AnnotationTool::Laser;
    if (EqualsIgnoreCaseAscii(t, "Pan")) return AnnotationTool::Pan;
    return AnnotationTool::Pen;
}

std::optional<std::string> EncodeAnnotationPacket(const AnnotationPacket& packet) {
    if (!IsValidIdentifier(packet.share_owner) ||
        !IsValidIdentifier(packet.share_track_sid) ||
        packet.revision == 0) {
        return std::nullopt;
    }
    if (packet.action == AnnotationAction::Add) {
        if (!packet.has_stroke || !IsValidIdentifier(packet.stroke.id, kMaxStrokeIdBytes)) {
            return std::nullopt;
        }
        if (packet.stroke.points.size() > kMaxPoints) {
            return std::nullopt;
        }
        for (const auto& pt : packet.stroke.points) {
            if (!IsNormalizedPointValid(pt)) return std::nullopt;
        }
        if (packet.stroke.has_start && !IsNormalizedPointValid(packet.stroke.start)) {
            return std::nullopt;
        }
        if (packet.stroke.has_end && !IsNormalizedPointValid(packet.stroke.end)) {
            return std::nullopt;
        }
    }
    if (packet.has_laser_point && !IsNormalizedPointValid(packet.laser_point)) {
        return std::nullopt;
    }

#if defined(COHAVORA_HAS_YYJSON)
    auto doc = cohavora::json::NewMutDoc();
    if (!doc) return std::nullopt;
    yyjson_mut_val* root = yyjson_mut_obj(doc.get());
    yyjson_mut_doc_set_root(doc.get(), root);

    const std::string_view action_wire = AnnotationActionToWire(packet.action);
    yyjson_mut_obj_add_strn(doc.get(), root, "action", action_wire.data(), action_wire.size());
    yyjson_mut_obj_add_strn(doc.get(), root, "shareOwner", packet.share_owner.data(), packet.share_owner.size());
    yyjson_mut_obj_add_strn(doc.get(), root, "shareTrackSid", packet.share_track_sid.data(), packet.share_track_sid.size());
    yyjson_mut_obj_add_uint(doc.get(), root, "revision", packet.revision);
    yyjson_mut_obj_add_bool(doc.get(), root, "inVideo", packet.in_video);
    if (!packet.author_id.empty()) {
        yyjson_mut_obj_add_strn(doc.get(), root, "authorId", packet.author_id.data(), packet.author_id.size());
    }
    if (packet.has_stroke) {
        yyjson_mut_val* s = yyjson_mut_obj(doc.get());
        yyjson_mut_obj_add_strn(doc.get(), s, "id", packet.stroke.id.data(), packet.stroke.id.size());
        const std::string_view tool_wire = AnnotationToolToWire(packet.stroke.tool);
        yyjson_mut_obj_add_strn(doc.get(), s, "tool", tool_wire.data(), tool_wire.size());
        yyjson_mut_obj_add_uint(doc.get(), s, "color", packet.stroke.color_argb);
        const double raw_w = std::isfinite(packet.stroke.width) ? packet.stroke.width : kDefaultWidth;
        yyjson_mut_obj_add_real(doc.get(), s, "width", std::clamp(raw_w, kMinWidth, kMaxWidth));
        if (!packet.stroke.author_id.empty()) {
            yyjson_mut_obj_add_strn(doc.get(), s, "authorId", packet.stroke.author_id.data(), packet.stroke.author_id.size());
        }
        if (!packet.stroke.points.empty()) {
            yyjson_mut_val* pts = yyjson_mut_arr(doc.get());
            for (const auto& pt : packet.stroke.points) {
                yyjson_mut_arr_append(pts, MakePointPairVal(doc.get(), pt));
            }
            yyjson_mut_obj_add_val(doc.get(), s, "points", pts);
        }
        if (packet.stroke.has_start) {
            yyjson_mut_obj_add_val(doc.get(), s, "start", MakePointPairVal(doc.get(), packet.stroke.start));
        }
        if (packet.stroke.has_end) {
            yyjson_mut_obj_add_val(doc.get(), s, "end", MakePointPairVal(doc.get(), packet.stroke.end));
        }
        if (!packet.stroke.text.empty()) {
            const std::string truncated = security::TruncateUtf8Bytes(packet.stroke.text, kMaxTextBytes);
            yyjson_mut_obj_add_strncpy(doc.get(), s, "text", truncated.data(), truncated.size());
        }
        yyjson_mut_obj_add_val(doc.get(), root, "stroke", s);
    }
    if (packet.has_laser_point) {
        yyjson_mut_obj_add_val(doc.get(), root, "laser", MakePointPairVal(doc.get(), packet.laser_point));
    }

    auto encoded = cohavora::json::WriteMutDoc(doc.get());
    if (!encoded || encoded->size() > MaxPacketBytes) {
        return std::nullopt;
    }
    return encoded;
#else
    nlohmann::json root = nlohmann::json::object();
    root["action"] = AnnotationActionToWire(packet.action);
    root["shareOwner"] = packet.share_owner;
    root["shareTrackSid"] = packet.share_track_sid;
    root["revision"] = packet.revision;
    root["inVideo"] = packet.in_video;
    if (!packet.author_id.empty()) {
        root["authorId"] = packet.author_id;
    }
    if (packet.has_stroke) {
        nlohmann::json s = nlohmann::json::object();
        s["id"] = packet.stroke.id;
        s["tool"] = AnnotationToolToWire(packet.stroke.tool);
        s["color"] = packet.stroke.color_argb;
        const double raw_w = std::isfinite(packet.stroke.width) ? packet.stroke.width : kDefaultWidth;
        s["width"] = std::clamp(raw_w, kMinWidth, kMaxWidth);
        if (!packet.stroke.author_id.empty()) {
            s["authorId"] = packet.stroke.author_id;
        }
        if (!packet.stroke.points.empty()) {
            nlohmann::json pts = nlohmann::json::array();
            for (const auto& pt : packet.stroke.points) {
                pts.push_back(nlohmann::json::array({pt.x, pt.y}));
            }
            s["points"] = std::move(pts);
        }
        if (packet.stroke.has_start) {
            s["start"] = nlohmann::json::array({packet.stroke.start.x, packet.stroke.start.y});
        }
        if (packet.stroke.has_end) {
            s["end"] = nlohmann::json::array({packet.stroke.end.x, packet.stroke.end.y});
        }
        if (!packet.stroke.text.empty()) {
            s["text"] = security::TruncateUtf8Bytes(packet.stroke.text, kMaxTextBytes);
        }
        root["stroke"] = std::move(s);
    }
    if (packet.has_laser_point) {
        root["laser"] = nlohmann::json::array({packet.laser_point.x, packet.laser_point.y});
    }

    std::string encoded = root.dump();
    if (encoded.size() > MaxPacketBytes) {
        return std::nullopt;
    }
    return encoded;
#endif
}

std::optional<AnnotationPacket> DecodeAnnotationPacket(
    std::string_view sender_identity,
    std::string_view raw_json) {
    if (!IsValidIdentifier(sender_identity) ||
        raw_json.empty() ||
        raw_json.size() > MaxPacketBytes) {
        return std::nullopt;
    }

#if defined(COHAVORA_HAS_YYJSON)
    auto doc = cohavora::json::ParseReadOnly(raw_json);
    yyjson_val* root = doc ? yyjson_doc_get_root(doc.get()) : nullptr;
    if (!root || !yyjson_is_obj(root)) {
        return std::nullopt;
    }
    const auto action_sv = cohavora::json::GetStringView(root, "action");
    if (!action_sv) {
        return std::nullopt;
    }
    const auto action = ParseAnnotationAction(*action_sv);
    if (!action) {
        return std::nullopt;
    }

    std::string share_owner;
    if (const auto sv = cohavora::json::GetStringView(root, "shareOwner")) {
        share_owner.assign(sv->data(), sv->size());
    }
    std::string share_track;
    if (const auto sv = cohavora::json::GetStringView(root, "shareTrackSid")) {
        share_track.assign(sv->data(), sv->size());
    }
    uint64_t revision = 0;
    if (yyjson_val* rev_v = yyjson_obj_get(root, "revision")) {
        if (const auto parsed_rev = ParsePositiveUint64(rev_v)) {
            revision = *parsed_rev;
        }
    }
    bool in_video = false;
    if (yyjson_val* in_video_v = yyjson_obj_get(root, "inVideo")) {
        if (yyjson_is_bool(in_video_v)) {
            in_video = yyjson_get_bool(in_video_v);
        } else {
            return std::nullopt;
        }
    }

    if (!validEnvelope(sender_identity, share_owner, share_track, revision, in_video)) {
        return std::nullopt;
    }

    AnnotationPacket out;
    out.action = *action;
    out.sender_identity = std::string(sender_identity);
    out.share_owner = std::move(share_owner);
    out.share_track_sid = std::move(share_track);
    out.revision = revision;
    out.in_video = in_video;
    if (const auto sv = cohavora::json::GetStringView(root, "authorId")) {
        out.author_id.assign(sv->data(), sv->size());
    }

    if (yyjson_val* s_obj = yyjson_obj_get(root, "stroke"); s_obj && !yyjson_is_null(s_obj)) {
        if (!yyjson_is_obj(s_obj)) {
            return std::nullopt;
        }
        const auto id_sv = cohavora::json::GetStringView(s_obj, "id");
        if (!id_sv || !IsValidIdentifier(*id_sv, kMaxStrokeIdBytes)) {
            return std::nullopt;
        }
        AnnotationStroke stroke;
        stroke.id.assign(id_sv->data(), id_sv->size());
        if (const auto author_sv = cohavora::json::GetStringView(s_obj, "authorId")) {
            stroke.author_id.assign(author_sv->data(), author_sv->size());
        } else {
            stroke.author_id = out.author_id;
        }
        if (const auto tool_sv = cohavora::json::GetStringView(s_obj, "tool")) {
            stroke.tool = ParseAnnotationTool(*tool_sv);
        }
        if (yyjson_val* color_v = yyjson_obj_get(s_obj, "color"); color_v && yyjson_is_num(color_v)) {
            if (yyjson_is_uint(color_v)) {
                stroke.color_argb = static_cast<uint32_t>(yyjson_get_uint(color_v) & 0xFFFFFFFFull);
            } else if (yyjson_is_sint(color_v)) {
                stroke.color_argb = static_cast<uint32_t>(yyjson_get_sint(color_v) & 0xFFFFFFFFll);
            }
        }
        if (const auto w = cohavora::json::GetNumber(s_obj, "width")) {
            stroke.width = std::isfinite(*w) ? std::clamp(*w, kMinWidth, kMaxWidth) : kDefaultWidth;
        }
        if (yyjson_val* pts_v = yyjson_obj_get(s_obj, "points"); pts_v && !yyjson_is_null(pts_v)) {
            if (!yyjson_is_arr(pts_v) || yyjson_arr_size(pts_v) > kMaxPoints) {
                return std::nullopt;
            }
            stroke.points.reserve(yyjson_arr_size(pts_v));
            size_t idx = 0, max_n = 0;
            yyjson_val* item = nullptr;
            yyjson_arr_foreach(pts_v, idx, max_n, item) {
                const auto pt = ParsePointPair(item);
                if (!pt) return std::nullopt;
                stroke.points.push_back(*pt);
            }
        }
        if (yyjson_val* st_v = yyjson_obj_get(s_obj, "start"); st_v && !yyjson_is_null(st_v)) {
            const auto st = ParsePointPair(st_v);
            if (!st) return std::nullopt;
            stroke.has_start = true;
            stroke.start = *st;
        }
        if (yyjson_val* ed_v = yyjson_obj_get(s_obj, "end"); ed_v && !yyjson_is_null(ed_v)) {
            const auto ed = ParsePointPair(ed_v);
            if (!ed) return std::nullopt;
            stroke.has_end = true;
            stroke.end = *ed;
        }
        if (stroke.points.empty() && stroke.has_start && stroke.has_end) {
            stroke.points.push_back(stroke.start);
            stroke.points.push_back(stroke.end);
        }
        if (const auto text_sv = cohavora::json::GetStringView(s_obj, "text")) {
            stroke.text = security::TruncateUtf8Bytes(*text_sv, kMaxTextBytes);
        }
        out.has_stroke = true;
        out.stroke = std::move(stroke);
    }

    if (out.action == AnnotationAction::Add && !out.has_stroke) {
        return std::nullopt;
    }

    if (yyjson_val* laser_v = yyjson_obj_get(root, "laser"); laser_v && !yyjson_is_null(laser_v)) {
        const auto laser = ParsePointPair(laser_v);
        if (!laser) {
            return std::nullopt;
        }
        out.has_laser_point = true;
        out.laser_point = *laser;
    }

    return out;
#else
    auto root = nlohmann::json::parse(raw_json, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        return std::nullopt;
    }
    if (!root.contains("action") || !root["action"].is_string()) {
        return std::nullopt;
    }
    const auto action = ParseAnnotationAction(root["action"].get<std::string>());
    if (!action) {
        return std::nullopt;
    }

    std::string share_owner;
    if (root.contains("shareOwner") && root["shareOwner"].is_string()) {
        share_owner = root["shareOwner"].get<std::string>();
    }
    std::string share_track;
    if (root.contains("shareTrackSid") && root["shareTrackSid"].is_string()) {
        share_track = root["shareTrackSid"].get<std::string>();
    }
    uint64_t revision = 0;
    if (root.contains("revision")) {
        if (const auto parsed_rev = ParsePositiveUint64(root["revision"])) {
            revision = *parsed_rev;
        }
    }
    bool in_video = false;
    if (root.contains("inVideo")) {
        if (root["inVideo"].is_boolean()) {
            in_video = root["inVideo"].get<bool>();
        } else {
            return std::nullopt;
        }
    }

    if (!validEnvelope(sender_identity, share_owner, share_track, revision, in_video)) {
        return std::nullopt;
    }

    AnnotationPacket out;
    out.action = *action;
    out.sender_identity = std::string(sender_identity);
    out.share_owner = std::move(share_owner);
    out.share_track_sid = std::move(share_track);
    out.revision = revision;
    out.in_video = in_video;
    if (root.contains("authorId") && root["authorId"].is_string()) {
        out.author_id = root["authorId"].get<std::string>();
    }

    if (root.contains("stroke") && !root["stroke"].is_null()) {
        if (!root["stroke"].is_object()) {
            return std::nullopt;
        }
        const auto& s_obj = root["stroke"];
        if (!s_obj.contains("id") || !s_obj["id"].is_string()) {
            return std::nullopt;
        }
        const std::string stroke_id = s_obj["id"].get<std::string>();
        if (!IsValidIdentifier(stroke_id, kMaxStrokeIdBytes)) {
            return std::nullopt;
        }
        AnnotationStroke stroke;
        stroke.id = stroke_id;
        if (s_obj.contains("authorId") && s_obj["authorId"].is_string()) {
            stroke.author_id = s_obj["authorId"].get<std::string>();
        } else {
            stroke.author_id = out.author_id;
        }
        if (s_obj.contains("tool") && s_obj["tool"].is_string()) {
            stroke.tool = ParseAnnotationTool(s_obj["tool"].get<std::string>());
        }
        if (s_obj.contains("color") && s_obj["color"].is_number()) {
            if (s_obj["color"].is_number_unsigned()) {
                stroke.color_argb = static_cast<uint32_t>(s_obj["color"].get<uint64_t>() & 0xFFFFFFFFull);
            } else if (s_obj["color"].is_number_integer()) {
                stroke.color_argb = static_cast<uint32_t>(s_obj["color"].get<int64_t>() & 0xFFFFFFFFll);
            }
        }
        if (s_obj.contains("width") && s_obj["width"].is_number()) {
            const double w = s_obj["width"].get<double>();
            stroke.width = std::isfinite(w) ? std::clamp(w, kMinWidth, kMaxWidth) : kDefaultWidth;
        }
        if (s_obj.contains("points") && !s_obj["points"].is_null()) {
            if (!s_obj["points"].is_array() || s_obj["points"].size() > kMaxPoints) {
                return std::nullopt;
            }
            stroke.points.reserve(s_obj["points"].size());
            for (const auto& item : s_obj["points"]) {
                const auto pt = ParsePointPair(item);
                if (!pt) return std::nullopt;
                stroke.points.push_back(*pt);
            }
        }
        if (s_obj.contains("start") && !s_obj["start"].is_null()) {
            const auto st = ParsePointPair(s_obj["start"]);
            if (!st) return std::nullopt;
            stroke.has_start = true;
            stroke.start = *st;
        }
        if (s_obj.contains("end") && !s_obj["end"].is_null()) {
            const auto ed = ParsePointPair(s_obj["end"]);
            if (!ed) return std::nullopt;
            stroke.has_end = true;
            stroke.end = *ed;
        }
        if (stroke.points.empty() && stroke.has_start && stroke.has_end) {
            stroke.points.push_back(stroke.start);
            stroke.points.push_back(stroke.end);
        }
        if (s_obj.contains("text") && s_obj["text"].is_string()) {
            stroke.text = security::TruncateUtf8Bytes(s_obj["text"].get<std::string>(), kMaxTextBytes);
        }
        out.has_stroke = true;
        out.stroke = std::move(stroke);
    }

    if (out.action == AnnotationAction::Add && !out.has_stroke) {
        return std::nullopt;
    }

    if (root.contains("laser") && !root["laser"].is_null()) {
        const auto laser = ParsePointPair(root["laser"]);
        if (!laser) {
            return std::nullopt;
        }
        out.has_laser_point = true;
        out.laser_point = *laser;
    }

    return out;
#endif
}

bool AnnotationRevisionTracker::CheckAndAdvance(
    std::string_view selected_owner,
    std::string_view selected_track,
    const AnnotationPacket& packet) {
    if (!validEnvelope(
            packet.sender_identity,
            packet.share_owner,
            packet.share_track_sid,
            packet.revision,
            packet.in_video)) {
        return false;
    }
    const bool is_laser = (packet.action == AnnotationAction::Laser);

    size_t idx = entries_.size();
    for (size_t i = 0; i < entries_.size(); ++i) {
        const auto& e = entries_[i];
        if (e.is_laser == is_laser &&
            e.share_owner == packet.share_owner &&
            e.share_track_sid == packet.share_track_sid &&
            e.sender_identity == packet.sender_identity) {
            idx = i;
            break;
        }
    }

    const uint64_t previous = (idx < entries_.size()) ? entries_[idx].last_revision : 0;
    if (!shouldProject(
            selected_owner,
            selected_track,
            packet.share_owner,
            packet.share_track_sid,
            previous,
            packet.revision,
            packet.in_video)) {
        return false;
    }

    const uint64_t seq = ++use_seq_;
    if (idx < entries_.size()) {
        entries_[idx].last_revision = packet.revision;
        entries_[idx].last_used_seq = seq;
        return true;
    }

    Entry next_entry;
    next_entry.share_owner = packet.share_owner;
    next_entry.share_track_sid = packet.share_track_sid;
    next_entry.sender_identity = packet.sender_identity;
    next_entry.is_laser = is_laser;
    next_entry.last_revision = packet.revision;
    next_entry.last_used_seq = seq;

    if (entries_.size() < kMaxRevisionTrackers) {
        entries_.push_back(std::move(next_entry));
        return true;
    }

    size_t victim = 0;
    uint64_t oldest_seq = (std::numeric_limits<uint64_t>::max)();
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].last_used_seq < oldest_seq) {
            oldest_seq = entries_[i].last_used_seq;
            victim = i;
        }
    }
    entries_[victim] = std::move(next_entry);
    return true;
}

void AnnotationRevisionTracker::Clear() {
    std::vector<Entry>{}.swap(entries_);
    use_seq_ = 0;
}

} // namespace cohavora::annotation
