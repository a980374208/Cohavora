// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

namespace livekit {
// Values are persisted as media/screenShareResolution; append new modes.
enum class ScreenShareResolution { Auto = 0, P720 = 1, P1080 = 2, P1440 = 3, Native = 4, P2160 = 5 };

enum class ScreenShareConstraintReason {
    None = 0,
    H264SoftwareLevel,
    H264HardwareLevel,
    H264NegotiatedLevel,
    H265Level,
};

struct ScreenShareQualityConstraint {
    ScreenShareConstraintReason reason = ScreenShareConstraintReason::None;
    std::string codec; // normalized lowercase: "h264", "h265", "vp9", "vp8", "av1"
    int level_idc = 0; // H.264 level*10 (e.g. 31, 40, 50) or H.265 level_idc (e.g. 93, 120, 150)
    std::optional<ScreenShareResolution> max_resolution;
    int max_width = 0;
    int max_height = 0;

    bool has_cap() const {
        return reason != ScreenShareConstraintReason::None &&
            max_resolution.has_value() && max_width > 0 && max_height > 0;
    }
    bool operator==(const ScreenShareQualityConstraint&) const = default;
};

struct ScreenShareQuality {
    ScreenShareResolution resolution = ScreenShareResolution::Auto;
    int fps = 20;
    bool operator==(const ScreenShareQuality&) const = default;
    bool valid() const {
        return resolution >= ScreenShareResolution::Auto && resolution <= ScreenShareResolution::P2160 &&
            (fps == 15 || fps == 20 || fps == 30);
    }
};

struct ScreenShareFrameProfile {
    ScreenShareQuality quality;
    int source_width = 0, source_height = 0;
    int width = 0, height = 0;
    uint64_t revision = 0;
    bool operator==(const ScreenShareFrameProfile&) const = default;
};

struct ResolvedScreenShareQuality {
    ScreenShareFrameProfile profile;
    ScreenShareQualityConstraint constraint;
    bool operator==(const ResolvedScreenShareQuality&) const = default;
};

inline std::optional<ScreenShareFrameProfile> ResolveScreenShareProfile(
        int width, int height, ScreenShareQuality quality, uint64_t revision = 0) {
    if (!quality.valid() || width < 2 || height < 2 || width > 16384 || height > 16384) return {};
    int bound_width = 2560, bound_height = 1440;
    switch (quality.resolution) {
    case ScreenShareResolution::P720: bound_width = 1280; bound_height = 720; break;
    case ScreenShareResolution::P1080: bound_width = 1920; bound_height = 1080; break;
    case ScreenShareResolution::P2160:
    case ScreenShareResolution::Native: bound_width = 3840; bound_height = 2160; break;
    default: break;
    }
    if (height > width) std::swap(bound_width, bound_height);
    if (quality.resolution == ScreenShareResolution::Native &&
        (width > bound_width || height > bound_height)) return {};
    int out_width = width, out_height = height;
    if (width > bound_width || height > bound_height) {
        if (int64_t(bound_width) * height <= int64_t(bound_height) * width) {
            out_width = bound_width;
            out_height = int(int64_t(height) * bound_width / width);
        } else {
            out_height = bound_height;
            out_width = int(int64_t(width) * bound_height / height);
        }
    }
    out_width &= ~1; out_height &= ~1;
    if (out_width < 2 || out_height < 2) return {};
    return ScreenShareFrameProfile{quality, width, height, out_width, out_height, revision};
}

// Absolute capture deadlines exclude capture/conversion time from the period.
// Missed slots are dropped; no burst is scheduled to catch up with old slots.
class ScreenCaptureDeadline {
public:
    using Clock = std::chrono::steady_clock;
    void Reset(Clock::time_point now, int fps) {
        next_ = now;
        period_ = std::chrono::nanoseconds(1000000000 / fps);
    }
    Clock::time_point Advance(Clock::time_point now) {
        next_ += period_;
        if (next_ < now) next_ = now + period_;
        return next_;
    }
private:
    Clock::time_point next_{};
    std::chrono::nanoseconds period_{50000000};
};
} // namespace livekit
