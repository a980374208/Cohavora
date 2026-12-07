// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/remote_control/share_annotation.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::annotation {

inline constexpr std::string_view LegacyTopicV1 = "cohavora.annotation.v1";
inline constexpr size_t kMaxPoints = 512;
inline constexpr size_t kMaxStrokeIdBytes = 128;
inline constexpr size_t kMaxTextBytes = 512;
inline constexpr size_t kMaxRevisionTrackers = 256;
inline constexpr double kMinWidth = 1.0;
inline constexpr double kMaxWidth = 32.0;
inline constexpr double kDefaultWidth = 3.5;
inline constexpr uint32_t kDefaultColorArgb = 0xFFE11D48u;

enum class AnnotationAction : int32_t {
    Add = 0,
    Undo = 1,
    Clear = 2,
    ClearAuthor = 3,
    Laser = 4,
};

enum class AnnotationTool : int32_t {
    Pen = 0,
    Highlighter = 1,
    Line = 2,
    Rectangle = 3,
    Ellipse = 4,
    Arrow = 5,
    Text = 6,
    Eraser = 7,
    Laser = 8,
    Pan = 9,
};

struct NormalizedPoint {
    float x = 0.0f;
    float y = 0.0f;
};

struct AnnotationStroke {
    std::string id;
    std::string author_id;
    AnnotationTool tool = AnnotationTool::Pen;
    uint32_t color_argb = kDefaultColorArgb;
    double width = kDefaultWidth;
    std::vector<NormalizedPoint> points;
    bool has_start = false;
    NormalizedPoint start;
    bool has_end = false;
    NormalizedPoint end;
    std::string text;
};

struct AnnotationPacket {
    AnnotationAction action = AnnotationAction::Add;
    std::string sender_identity;
    std::string share_owner;
    std::string share_track_sid;
    uint64_t revision = 0;
    bool in_video = false;
    std::string author_id;
    bool has_stroke = false;
    AnnotationStroke stroke;
    bool has_laser_point = false;
    NormalizedPoint laser_point;
};

std::string_view AnnotationActionToWire(AnnotationAction action) noexcept;
std::optional<AnnotationAction> ParseAnnotationAction(std::string_view wire) noexcept;

std::string_view AnnotationToolToWire(AnnotationTool tool) noexcept;
AnnotationTool ParseAnnotationTool(std::string_view raw) noexcept;

// Encodes an AnnotationPacket to UTF-8 JSON for "cohavora.annotation.v2" (or v1
// when scoped=false). Enforces packet byte limits, normalized [0,1] coordinates,
// clamped widths, valid stroke ids, and inVideo defaulting to false.
std::optional<std::string> EncodeAnnotationPacket(
    const AnnotationPacket& packet,
    bool scoped = true);

// Decodes and strictly validates an incoming JSON packet. When scoped=true,
// validates share_annotation::validEnvelope(sender_identity, share_owner, ...).
std::optional<AnnotationPacket> DecodeAnnotationPacket(
    std::string_view sender_identity,
    std::string_view raw_json,
    bool scoped = true);

// Bounded (256-slot continuous array) LRU revision tracker enforcing monotonic
// per-(share_owner, share_track_sid, sender_identity, is_laser) progression and
// projection rules.
class AnnotationRevisionTracker {
public:
    bool CheckAndAdvance(std::string_view selected_owner,
                         std::string_view selected_track,
                         const AnnotationPacket& packet);
    void Clear();
    [[nodiscard]] size_t Size() const noexcept { return entries_.size(); }

private:
    struct Entry {
        std::string share_owner;
        std::string share_track_sid;
        std::string sender_identity;
        bool is_laser = false;
        uint64_t last_revision = 0;
        uint64_t last_used_seq = 0;
    };

    std::vector<Entry> entries_;
    uint64_t use_seq_ = 0;
};

} // namespace cohavora::annotation
