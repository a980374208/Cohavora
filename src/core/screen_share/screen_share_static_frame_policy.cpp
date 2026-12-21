// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/screen_share/screen_share_static_frame_policy.h"

#include <algorithm>
#include <cstring>

namespace cohavora::core::screen_share {

namespace {

constexpr std::int64_t kMicrosPerMilli = 1000;
constexpr std::int64_t kMicrosPerSecond = 1'000'000;

StaticFramePolicyConfig SanitizeConfig(StaticFramePolicyConfig cfg) noexcept {
    if (cfg.enter_cooldown_after_ms < 0) cfg.enter_cooldown_after_ms = 0;
    if (cfg.enter_deep_static_after_ms < cfg.enter_cooldown_after_ms) {
        cfg.enter_deep_static_after_ms = cfg.enter_cooldown_after_ms;
    }
    if (cfg.cooldown_max_fps < 1) cfg.cooldown_max_fps = 1;
    if (cfg.deep_static_max_fps < 1) cfg.deep_static_max_fps = 1;
    return cfg;
}

} // namespace

ScreenShareStaticFramePolicy::ScreenShareStaticFramePolicy(
    StaticFramePolicyConfig config) noexcept
    : config_(SanitizeConfig(config)) {}

void ScreenShareStaticFramePolicy::Reset() noexcept {
    has_emitted_ = false;
    last_damage_us_ = 0;
    last_emit_us_ = 0;
    stage_ = StaticCadenceStage::Active;
    emitted_fresh_frames_ = 0;
    emitted_repeat_frames_ = 0;
    suppressed_static_frames_ = 0;
}

StaticFrameDecision ScreenShareStaticFramePolicy::Evaluate(
    std::int64_t now_us,
    bool has_damage,
    bool force_fresh) noexcept {
    StaticFrameDecision out;
    if (!has_emitted_ || force_fresh || has_damage) {
        has_emitted_ = true;
        last_damage_us_ = now_us;
        last_emit_us_ = now_us;
        stage_ = StaticCadenceStage::Active;
        ++emitted_fresh_frames_;
        out.should_emit = true;
        out.is_repeat_frame = false;
        out.stage = StaticCadenceStage::Active;
        out.next_keepalive_delay_us = 0;
        return out;
    }

    if (now_us < last_damage_us_) {
        now_us = last_damage_us_;
    }
    if (now_us < last_emit_us_) {
        now_us = last_emit_us_;
    }

    const std::int64_t idle_us = now_us - last_damage_us_;
    const std::int64_t cooldown_enter_us = config_.enter_cooldown_after_ms * kMicrosPerMilli;
    const std::int64_t deep_enter_us = config_.enter_deep_static_after_ms * kMicrosPerMilli;

    if (idle_us < cooldown_enter_us) {
        stage_ = StaticCadenceStage::Active;
        ++suppressed_static_frames_;
        out.should_emit = false;
        out.is_repeat_frame = true;
        out.stage = StaticCadenceStage::Active;
        out.next_keepalive_delay_us = cooldown_enter_us - idle_us;
        return out;
    }

    const bool deep = idle_us >= deep_enter_us;
    stage_ = deep ? StaticCadenceStage::DeepStatic : StaticCadenceStage::Cooldown;
    const int target_fps = deep ? config_.deep_static_max_fps : config_.cooldown_max_fps;
    const std::int64_t keepalive_interval_us = kMicrosPerSecond / target_fps;
    const std::int64_t since_last_emit_us = now_us - last_emit_us_;

    if (since_last_emit_us >= keepalive_interval_us) {
        last_emit_us_ = now_us;
        ++emitted_repeat_frames_;
        out.should_emit = true;
        out.is_repeat_frame = true;
        out.stage = stage_;
        out.next_keepalive_delay_us = keepalive_interval_us;
        return out;
    }

    ++suppressed_static_frames_;
    out.should_emit = false;
    out.is_repeat_frame = true;
    out.stage = stage_;
    out.next_keepalive_delay_us = keepalive_interval_us - since_last_emit_us;
    return out;
}

bool CompareAndUpdateBgraFrame(
    const std::uint8_t* src_bgra,
    int src_stride,
    int width,
    int height,
    std::vector<std::uint8_t>& prev_bgra,
    int& prev_width,
    int& prev_height) noexcept {
    if (!src_bgra || width <= 0 || height <= 0 ||
        static_cast<std::int64_t>(src_stride) < static_cast<std::int64_t>(width) * 4) {
        return true;
    }

    const std::size_t row_bytes = static_cast<std::size_t>(width) * 4u;
    const std::size_t total_bytes = row_bytes * static_cast<std::size_t>(height);
    const std::size_t stride_bytes = static_cast<std::size_t>(src_stride);

    auto copy_from_row = [&](int start_row) noexcept {
        for (int r = start_row; r < height; ++r) {
            std::memcpy(
                prev_bgra.data() + static_cast<std::size_t>(r) * row_bytes,
                src_bgra + static_cast<std::size_t>(r) * stride_bytes,
                row_bytes);
        }
    };

    if (prev_width != width || prev_height != height || prev_bgra.size() != total_bytes) {
        try {
            prev_bgra.resize(total_bytes);
        } catch (...) {
            prev_width = 0;
            prev_height = 0;
            return true;
        }
        copy_from_row(0);
        prev_width = width;
        prev_height = height;
        return true;
    }

    // Stage 1: fast 16-row evenly spaced probe for instant motion detection.
    constexpr int kSampleRows = 16;
    const int step = std::max(1, height / kSampleRows);
    for (int r = 0; r < height; r += step) {
        const auto* src_row = src_bgra + static_cast<std::size_t>(r) * stride_bytes;
        const auto* dst_row = prev_bgra.data() + static_cast<std::size_t>(r) * row_bytes;
        if (std::memcmp(src_row, dst_row, row_bytes) != 0) {
            copy_from_row(0);
            return true;
        }
    }

    // Stage 2: lossless verification of all remaining rows.
    for (int r = 0; r < height; ++r) {
        if (r % step == 0) continue;
        const auto* src_row = src_bgra + static_cast<std::size_t>(r) * stride_bytes;
        const auto* dst_row = prev_bgra.data() + static_cast<std::size_t>(r) * row_bytes;
        if (std::memcmp(src_row, dst_row, row_bytes) != 0) {
            copy_from_row(r);
            return true;
        }
    }

    return false;
}

} // namespace cohavora::core::screen_share
