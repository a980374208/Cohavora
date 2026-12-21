// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace cohavora::core::screen_share {

enum class StaticCadenceStage : std::uint8_t {
    Active = 0,
    Cooldown = 1,
    DeepStatic = 2,
};

struct StaticFramePolicyConfig {
    std::int64_t enter_cooldown_after_ms = 400;
    std::int64_t enter_deep_static_after_ms = 1500;
    int cooldown_max_fps = 3;
    int deep_static_max_fps = 1;
};

struct StaticFrameDecision {
    bool should_emit = true;
    bool is_repeat_frame = false;
    StaticCadenceStage stage = StaticCadenceStage::Active;
    std::int64_t next_keepalive_delay_us = 0;
};

class ScreenShareStaticFramePolicy final {
public:
    explicit ScreenShareStaticFramePolicy(
        StaticFramePolicyConfig config = {}) noexcept;

    void Reset() noexcept;

    [[nodiscard]] StaticFrameDecision Evaluate(
        std::int64_t now_us,
        bool has_damage,
        bool force_fresh = false) noexcept;

    [[nodiscard]] const StaticFramePolicyConfig& config() const noexcept {
        return config_;
    }
    [[nodiscard]] StaticCadenceStage stage() const noexcept { return stage_; }
    [[nodiscard]] std::uint64_t emitted_fresh_frames() const noexcept {
        return emitted_fresh_frames_;
    }
    [[nodiscard]] std::uint64_t emitted_repeat_frames() const noexcept {
        return emitted_repeat_frames_;
    }
    [[nodiscard]] std::uint64_t suppressed_static_frames() const noexcept {
        return suppressed_static_frames_;
    }

private:
    StaticFramePolicyConfig config_;
    bool has_emitted_ = false;
    std::int64_t last_damage_us_ = 0;
    std::int64_t last_emit_us_ = 0;
    StaticCadenceStage stage_ = StaticCadenceStage::Active;
    std::uint64_t emitted_fresh_frames_ = 0;
    std::uint64_t emitted_repeat_frames_ = 0;
    std::uint64_t suppressed_static_frames_ = 0;
};

// Two-stage lossless BGRA frame comparison for CPU backends (Windows GDI / Linux X11)
// whose capturer does not expose trustworthy empty damage rects. Compares 16 evenly
// spaced sample rows first for O(1) motion early-exit, then verifies all remaining
// rows losslessly (comparing width * 4 bytes per row and ignoring stride padding).
// Returns true when any pixel or dimension changed (and updates prev_bgra in place),
// or false when the frame is byte-for-byte identical.
[[nodiscard]] bool CompareAndUpdateBgraFrame(
    const std::uint8_t* src_bgra,
    int src_stride,
    int width,
    int height,
    std::vector<std::uint8_t>& prev_bgra,
    int& prev_width,
    int& prev_height) noexcept;

} // namespace cohavora::core::screen_share
