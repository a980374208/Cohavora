// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace cohavora::core {

enum class VideoQualityCeiling : std::uint8_t {
    Low = 0,
    Medium = 1,
    High = 2,
};

enum class VideoThermalPowerLevel : std::uint8_t {
    Normal = 0,
    Elevated = 1,
    Critical = 2,
};

struct VideoEncodingSlot {
    std::string rid;
    std::optional<std::string> scalability_mode;
    bool current_active = true;
    int width = 0;
    int height = 0;
};

struct VideoSendLayerControlConfig {
    std::int64_t thermal_recovery_hysteresis_ms = 5000;
    std::int64_t hw_budget_recovery_hysteresis_ms = 1500;
};

struct VideoSendLayerInputs {
    bool has_sfu_subscription = false;
    bool sfu_low_enabled = true;
    bool sfu_medium_enabled = true;
    bool sfu_high_enabled = true;
    VideoQualityCeiling user_ceiling = VideoQualityCeiling::High;
    VideoThermalPowerLevel thermal_level = VideoThermalPowerLevel::Normal;
    // Active hardware encoder session cap for this sender (<= 0 or >= 3 means unconstrained).
    int max_active_hardware_layers = 3;
    bool is_hardware_encoder = false;
};

struct VideoSendLayerDecision {
    std::vector<bool> target_active;
    bool changed = false;
    bool thermal_hysteresis_holding = false;
    bool hw_budget_hysteresis_holding = false;
    std::int64_t next_recheck_after_ms = 0;
};

// Single authority computing final RTP encoding `active` states from:
//   SFU Dynacast subscription ∩ UserQualityCeiling ∩ ThermalPowerCap ∩ HwSessionCap.
// Step-downs apply immediately (0 ms); recoveries enforce hysteresis so transient
// thermal/hardware fluctuations do not oscillate active layers.
class VideoSendLayerController final {
public:
    explicit VideoSendLayerController(
        VideoSendLayerControlConfig config = {}) noexcept;

    void Reset() noexcept;

    [[nodiscard]] VideoSendLayerDecision Evaluate(
        std::int64_t now_ms,
        const std::vector<VideoEncodingSlot>& slots,
        const VideoSendLayerInputs& inputs);

    [[nodiscard]] VideoThermalPowerLevel effective_thermal_level() const noexcept {
        return effective_thermal_level_;
    }
    [[nodiscard]] int effective_hw_layer_cap() const noexcept {
        return effective_hw_layer_cap_;
    }

private:
    static int NormalizeHwCap(int raw_cap) noexcept;
    static int RidTierRank(const std::string& rid) noexcept;

    VideoSendLayerControlConfig config_;
    VideoThermalPowerLevel effective_thermal_level_ = VideoThermalPowerLevel::Normal;
    std::optional<std::int64_t> thermal_recovery_started_ms_;
    VideoThermalPowerLevel pending_thermal_target_ = VideoThermalPowerLevel::Normal;

    // 0 means unconstrained.
    int effective_hw_layer_cap_ = 0;
    std::optional<std::int64_t> hw_recovery_started_ms_;
    int pending_hw_cap_target_ = 0;
};

struct ConcurrentHwH264TrackDemand {
    std::string track_key;
    bool is_screen_share = false;
    int configured_layers = 1;
};

struct ConcurrentHwH264BudgetPlan {
    int max_total_sessions = 3;
    int candidate_max_layers = 3;
    std::vector<std::pair<std::string, int>> active_track_layer_caps;
};

[[nodiscard]] int DefaultPlatformMaxConcurrentHwH264Sessions() noexcept;

[[nodiscard]] ConcurrentHwH264BudgetPlan EvaluateConcurrentHwH264Budget(
    int max_total_sessions,
    const std::vector<ConcurrentHwH264TrackDemand>& existing_hw_tracks,
    std::optional<ConcurrentHwH264TrackDemand> new_candidate = std::nullopt);

} // namespace cohavora::core
