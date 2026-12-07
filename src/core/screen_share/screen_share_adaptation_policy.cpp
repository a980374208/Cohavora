// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/screen_share/screen_share_adaptation_policy.h"

#include <algorithm>
#include <array>

namespace cohavora::screen_share {
namespace {

struct ResolutionTier {
    int32_t max_long;
    int32_t max_short;
    int32_t base_bitrate_kbps;
    ResolutionPreset preset;
};

// Ordered from highest quality (index 0) to lowest floor (index 4).
constexpr std::array<ResolutionTier, 5> kTiers{{
    {3840, 2160, 6000, ResolutionPreset::P2160},
    {2560, 1440, 4000, ResolutionPreset::P1440},
    {1920, 1080, 2500, ResolutionPreset::P1080},
    {1280, 720,  1500, ResolutionPreset::P720},
    {960,  540,  900,  ResolutionPreset::P720},
}};

// Ordered from lowest FPS (index 0) to highest (index 2).
constexpr std::array<int32_t, 3> kFpsLadder{{15, 20, 30}};

constexpr int64_t kStepDownSustainMs = 2000;
constexpr int64_t kStepDownCooldownMs = 3000;
constexpr int64_t kRecoveryHoldMs = 10000;
constexpr int32_t kDropStepDownPermille = 150;
constexpr int32_t kDropHealthyMaxPermille = 30;

bool IsValidPreset(ResolutionPreset preset) noexcept {
    return preset >= ResolutionPreset::Auto && preset <= ResolutionPreset::P2160;
}

bool IsValidFps(int32_t fps) noexcept {
    return fps == 15 || fps == 20 || fps == 30;
}

int32_t FpsToIndex(int32_t fps) noexcept {
    if (fps <= 15) return 0;
    if (fps <= 20) return 1;
    return 2;
}

int32_t PresetToTierIndex(ResolutionPreset preset) noexcept {
    switch (preset) {
    case ResolutionPreset::P2160:
    case ResolutionPreset::Native:
        return 0;
    case ResolutionPreset::Auto:
    case ResolutionPreset::P1440:
        return 1;
    case ResolutionPreset::P1080:
        return 2;
    case ResolutionPreset::P720:
        return 3;
    }
    return 1;
}

std::pair<int32_t, int32_t> FitBoundsEven(
    int32_t src_w,
    int32_t src_h,
    int32_t bound_long,
    int32_t bound_short) noexcept {
    int32_t bw = bound_long;
    int32_t bh = bound_short;
    if (src_h > src_w) {
        std::swap(bw, bh);
    }
    int32_t out_w = src_w;
    int32_t out_h = src_h;
    if (src_w > bw || src_h > bh) {
        if (static_cast<int64_t>(bw) * src_h <= static_cast<int64_t>(bh) * src_w) {
            out_w = bw;
            out_h = static_cast<int32_t>(static_cast<int64_t>(src_h) * bw / src_w);
        } else {
            out_h = bh;
            out_w = static_cast<int32_t>(static_cast<int64_t>(src_w) * bh / src_h);
        }
    }
    out_w &= ~1;
    out_h &= ~1;
    return {out_w, out_h};
}

int32_t TierForCapBounds(int32_t cap_w, int32_t cap_h) noexcept {
    if (cap_w <= 0 || cap_h <= 0) return 0;
    const int32_t cap_long = (std::max)(cap_w, cap_h);
    const int32_t cap_short = (std::min)(cap_w, cap_h);
    for (int32_t i = 0; i < static_cast<int32_t>(kTiers.size()); ++i) {
        if (kTiers[i].max_long <= cap_long && kTiers[i].max_short <= cap_short) {
            return i;
        }
    }
    return static_cast<int32_t>(kTiers.size()) - 1;
}

} // namespace

std::optional<ScreenShareProfile> ResolveScreenShareProfile(
    int32_t source_width,
    int32_t source_height,
    ResolutionPreset preset,
    int32_t fps,
    int32_t cap_max_width,
    int32_t cap_max_height) noexcept {
    if (!IsValidPreset(preset) || !IsValidFps(fps) ||
        source_width < 2 || source_height < 2 ||
        source_width > 16384 || source_height > 16384) {
        return std::nullopt;
    }

    int32_t bound_long = 2560;
    int32_t bound_short = 1440;
    switch (preset) {
    case ResolutionPreset::P720:
        bound_long = 1280;
        bound_short = 720;
        break;
    case ResolutionPreset::P1080:
        bound_long = 1920;
        bound_short = 1080;
        break;
    case ResolutionPreset::P2160:
    case ResolutionPreset::Native:
        bound_long = 3840;
        bound_short = 2160;
        break;
    case ResolutionPreset::Auto:
    case ResolutionPreset::P1440:
        break;
    }

    if (preset == ResolutionPreset::Native) {
        int32_t bw = bound_long;
        int32_t bh = bound_short;
        if (source_height > source_width) std::swap(bw, bh);
        if (source_width > bw || source_height > bh) {
            return std::nullopt;
        }
    }

    bool capped = false;
    if (cap_max_width > 0 && cap_max_height > 0) {
        const int32_t cap_long = (std::max)(cap_max_width, cap_max_height);
        const int32_t cap_short = (std::min)(cap_max_width, cap_max_height);
        if (cap_long < 2 || cap_short < 2) return std::nullopt;
        if (cap_long < bound_long || cap_short < bound_short) {
            bound_long = (std::min)(bound_long, cap_long);
            bound_short = (std::min)(bound_short, cap_short);
            capped = true;
        }
    }

    const auto [out_w, out_h] = FitBoundsEven(source_width, source_height, bound_long, bound_short);
    if (out_w < 2 || out_h < 2) {
        return std::nullopt;
    }

    const int32_t base_tier = PresetToTierIndex(preset);
    const int32_t tier_idx = capped ? (std::max)(base_tier, TierForCapBounds(bound_long, bound_short)) : base_tier;
    const int32_t base_kbps = kTiers[tier_idx].base_bitrate_kbps;

    ScreenShareProfile out;
    out.preset = preset;
    out.fps = fps;
    out.source_width = source_width;
    out.source_height = source_height;
    out.target_width = out_w;
    out.target_height = out_h;
    out.target_bitrate_kbps = (std::max)(300, (base_kbps * fps) / 20);
    out.tier_index = tier_idx;
    out.degraded = capped;
    out.reason = capped ? PressureReason::CodecCap : PressureReason::None;
    return out;
}

void ScreenShareAdaptationPolicy::Reset() noexcept {
    configured_ = false;
    source_width_ = 0;
    source_height_ = 0;
    requested_preset_ = ResolutionPreset::Auto;
    requested_fps_ = 20;
    max_tier_index_ = 1;
    current_tier_index_ = 1;
    max_fps_index_ = 1;
    current_fps_index_ = 1;
    cap_max_width_ = 0;
    cap_max_height_ = 0;
    cap_reason_ = PressureReason::None;
    pressure_since_ms_ = -1;
    pressure_samples_ = 0;
    last_step_down_ms_ = -1;
    healthy_since_ms_ = -1;
    last_step_up_ms_ = -1;
    current_ = {};
}

bool ScreenShareAdaptationPolicy::Configure(
    int32_t source_width,
    int32_t source_height,
    ResolutionPreset requested_preset,
    int32_t requested_fps,
    int32_t cap_max_width,
    int32_t cap_max_height,
    int32_t cap_max_fps) noexcept {
    const auto resolved = ResolveScreenShareProfile(
        source_width, source_height, requested_preset, requested_fps,
        cap_max_width, cap_max_height);
    if (!resolved) {
        return false;
    }

    int32_t eff_max_fps_idx = FpsToIndex(requested_fps);
    bool fps_capped = false;
    if (cap_max_fps > 0 && cap_max_fps < kFpsLadder[eff_max_fps_idx]) {
        eff_max_fps_idx = FpsToIndex(cap_max_fps);
        fps_capped = true;
    }

    configured_ = true;
    source_width_ = source_width;
    source_height_ = source_height;
    requested_preset_ = requested_preset;
    requested_fps_ = requested_fps;
    cap_max_width_ = cap_max_width;
    cap_max_height_ = cap_max_height;
    max_tier_index_ = resolved->tier_index;
    current_tier_index_ = max_tier_index_;
    max_fps_index_ = eff_max_fps_idx;
    current_fps_index_ = max_fps_index_;
    cap_reason_ = (resolved->degraded || fps_capped) ? PressureReason::CodecCap : PressureReason::None;

    pressure_since_ms_ = -1;
    pressure_samples_ = 0;
    last_step_down_ms_ = -1;
    healthy_since_ms_ = -1;
    last_step_up_ms_ = -1;

    RebuildCurrentProfile(cap_reason_ != PressureReason::None, cap_reason_);
    return true;
}

void ScreenShareAdaptationPolicy::RebuildCurrentProfile(bool degraded, PressureReason reason) noexcept {
    const auto& tier = kTiers[current_tier_index_];
    int32_t bound_long = tier.max_long;
    int32_t bound_short = tier.max_short;
    if (cap_max_width_ > 0 && cap_max_height_ > 0) {
        bound_long = (std::min)(bound_long, (std::max)(cap_max_width_, cap_max_height_));
        bound_short = (std::min)(bound_short, (std::min)(cap_max_width_, cap_max_height_));
    }
    const auto [out_w, out_h] = FitBoundsEven(source_width_, source_height_, bound_long, bound_short);
    const int32_t fps = kFpsLadder[current_fps_index_];

    current_.preset = current_tier_index_ == max_tier_index_ ? requested_preset_ : tier.preset;
    current_.fps = fps;
    current_.source_width = source_width_;
    current_.source_height = source_height_;
    current_.target_width = (std::max)(2, out_w);
    current_.target_height = (std::max)(2, out_h);
    current_.target_bitrate_kbps = (std::max)(300, (tier.base_bitrate_kbps * fps) / 20);
    current_.tier_index = current_tier_index_;
    current_.degraded = degraded;
    current_.reason = reason;
}

bool ScreenShareAdaptationPolicy::StepDown(PressureReason reason, int64_t now_ms) noexcept {
    const int32_t max_tier = static_cast<int32_t>(kTiers.size()) - 1;
    if (reason == PressureReason::MemoryPressure) {
        // Memory pressure (e.g., iOS ReplayKit <12MB Jetsam guard) lowers resolution or FPS immediately.
        if (current_tier_index_ < max_tier) {
            ++current_tier_index_;
        } else if (current_fps_index_ > 0) {
            --current_fps_index_;
        } else {
            return false;
        }
    } else if (current_fps_index_ > 0) {
        --current_fps_index_;
    } else if (current_tier_index_ < max_tier) {
        ++current_tier_index_;
    } else {
        return false;
    }

    last_step_down_ms_ = now_ms;
    pressure_since_ms_ = -1;
    pressure_samples_ = 0;
    healthy_since_ms_ = -1;
    RebuildCurrentProfile(true, reason);
    return true;
}

bool ScreenShareAdaptationPolicy::StepUp(int64_t now_ms) noexcept {
    if (current_tier_index_ > max_tier_index_) {
        --current_tier_index_;
    } else if (current_fps_index_ < max_fps_index_) {
        ++current_fps_index_;
    } else {
        return false;
    }

    last_step_up_ms_ = now_ms;
    healthy_since_ms_ = now_ms;
    const bool still_degraded =
        current_tier_index_ > max_tier_index_ ||
        current_fps_index_ < max_fps_index_ ||
        cap_reason_ != PressureReason::None;
    RebuildCurrentProfile(still_degraded, still_degraded ? cap_reason_ : PressureReason::None);
    return true;
}

bool ScreenShareAdaptationPolicy::Observe(const PressureSample& sample) noexcept {
    if (!configured_ || sample.now_ms < 0 || sample.encode_drop_permille < 0) {
        return false;
    }

    if (sample.memory_pressure_low) {
        return StepDown(PressureReason::MemoryPressure, sample.now_ms);
    }

    PressureReason reason = PressureReason::None;
    if (sample.bandwidth_limited) {
        reason = PressureReason::Bandwidth;
    } else if (sample.cpu_limited) {
        reason = PressureReason::Cpu;
    } else if (sample.encode_drop_permille >= kDropStepDownPermille) {
        reason = PressureReason::EncoderDrops;
    }

    if (reason != PressureReason::None) {
        healthy_since_ms_ = -1;
        if (pressure_since_ms_ < 0) {
            pressure_since_ms_ = sample.now_ms;
        }
        ++pressure_samples_;
        const bool cooldown_elapsed =
            last_step_down_ms_ < 0 || (sample.now_ms - last_step_down_ms_) >= kStepDownCooldownMs;
        const bool sustained =
            pressure_samples_ >= 2 || (sample.now_ms - pressure_since_ms_) >= kStepDownSustainMs;
        if (cooldown_elapsed && sustained) {
            return StepDown(reason, sample.now_ms);
        }
        return false;
    }

    pressure_since_ms_ = -1;
    pressure_samples_ = 0;

    if (sample.encode_drop_permille < kDropHealthyMaxPermille &&
        (current_tier_index_ > max_tier_index_ || current_fps_index_ < max_fps_index_)) {
        if (healthy_since_ms_ < 0) {
            healthy_since_ms_ = sample.now_ms;
            return false;
        }
        const bool hold_elapsed = (sample.now_ms - healthy_since_ms_) >= kRecoveryHoldMs;
        const bool up_cooldown =
            last_step_up_ms_ < 0 || (sample.now_ms - last_step_up_ms_) >= kRecoveryHoldMs;
        if (hold_elapsed && up_cooldown) {
            return StepUp(sample.now_ms);
        }
    } else {
        healthy_since_ms_ = -1;
    }

    return false;
}

} // namespace cohavora::screen_share
