// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/video_send_layer_controller.h"

#include <algorithm>
#include <numeric>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace cohavora::core {

namespace {

VideoSendLayerControlConfig SanitizeConfig(VideoSendLayerControlConfig cfg) noexcept {
    if (cfg.thermal_recovery_hysteresis_ms < 0) cfg.thermal_recovery_hysteresis_ms = 0;
    if (cfg.hw_budget_recovery_hysteresis_ms < 0) cfg.hw_budget_recovery_hysteresis_ms = 0;
    return cfg;
}

bool IsHwCapMoreRestrictive(int a, int b) noexcept {
    // 0 means unconstrained (least restrictive); smaller positive integer is more restrictive.
    if (a == b) return false;
    if (a == 0) return false;
    if (b == 0) return true;
    return a < b;
}

} // namespace

VideoSendLayerController::VideoSendLayerController(
    VideoSendLayerControlConfig config) noexcept
    : config_(SanitizeConfig(config)) {}

void VideoSendLayerController::Reset() noexcept {
    effective_thermal_level_ = VideoThermalPowerLevel::Normal;
    thermal_recovery_started_ms_.reset();
    pending_thermal_target_ = VideoThermalPowerLevel::Normal;
    effective_hw_layer_cap_ = 0;
    hw_recovery_started_ms_.reset();
    pending_hw_cap_target_ = 0;
}

int VideoSendLayerController::NormalizeHwCap(int raw_cap) noexcept {
    if (raw_cap <= 0 || raw_cap >= 3) return 0;
    return raw_cap;
}

int VideoSendLayerController::RidTierRank(const std::string& rid) noexcept {
    if (rid.empty() || rid == "q") return 0;
    if (rid == "h") return 1;
    if (rid == "f") return 2;
    return 3;
}

VideoSendLayerDecision VideoSendLayerController::Evaluate(
    std::int64_t now_ms,
    const std::vector<VideoEncodingSlot>& slots,
    const VideoSendLayerInputs& inputs) {
    VideoSendLayerDecision decision;
    decision.target_active.assign(slots.size(), false);

    // 1. Update thermal state (0 ms step-down, continuous dwell hysteresis on step-up recovery).
    if (inputs.thermal_level >= effective_thermal_level_) {
        effective_thermal_level_ = inputs.thermal_level;
        thermal_recovery_started_ms_.reset();
        pending_thermal_target_ = effective_thermal_level_;
    } else {
        if (!thermal_recovery_started_ms_.has_value() ||
            inputs.thermal_level != pending_thermal_target_) {
            thermal_recovery_started_ms_ = now_ms;
            pending_thermal_target_ = inputs.thermal_level;
        }
        const std::int64_t elapsed_ms =
            now_ms >= *thermal_recovery_started_ms_ ? (now_ms - *thermal_recovery_started_ms_) : 0;
        if (elapsed_ms >= config_.thermal_recovery_hysteresis_ms) {
            effective_thermal_level_ = pending_thermal_target_;
            thermal_recovery_started_ms_.reset();
            pending_thermal_target_ = effective_thermal_level_;
        } else {
            decision.thermal_hysteresis_holding = true;
            const std::int64_t remaining = config_.thermal_recovery_hysteresis_ms - elapsed_ms;
            if (remaining > 0) {
                decision.next_recheck_after_ms = decision.next_recheck_after_ms == 0
                    ? remaining
                    : std::min(decision.next_recheck_after_ms, remaining);
            }
        }
    }

    // 2. Update hardware session cap (0 ms step-down, continuous dwell hysteresis on step-up recovery).
    const int desired_hw_cap = inputs.is_hardware_encoder
        ? NormalizeHwCap(inputs.max_active_hardware_layers)
        : 0;
    if (desired_hw_cap == effective_hw_layer_cap_ ||
        IsHwCapMoreRestrictive(desired_hw_cap, effective_hw_layer_cap_)) {
        effective_hw_layer_cap_ = desired_hw_cap;
        hw_recovery_started_ms_.reset();
        pending_hw_cap_target_ = effective_hw_layer_cap_;
    } else {
        if (!hw_recovery_started_ms_.has_value() ||
            desired_hw_cap != pending_hw_cap_target_) {
            hw_recovery_started_ms_ = now_ms;
            pending_hw_cap_target_ = desired_hw_cap;
        }
        const std::int64_t elapsed_ms =
            now_ms >= *hw_recovery_started_ms_ ? (now_ms - *hw_recovery_started_ms_) : 0;
        if (elapsed_ms >= config_.hw_budget_recovery_hysteresis_ms) {
            effective_hw_layer_cap_ = pending_hw_cap_target_;
            hw_recovery_started_ms_.reset();
            pending_hw_cap_target_ = effective_hw_layer_cap_;
        } else {
            decision.hw_budget_hysteresis_holding = true;
            const std::int64_t remaining = config_.hw_budget_recovery_hysteresis_ms - elapsed_ms;
            if (remaining > 0) {
                decision.next_recheck_after_ms = decision.next_recheck_after_ms == 0
                    ? remaining
                    : std::min(decision.next_recheck_after_ms, remaining);
            }
        }
    }

    if (slots.empty()) {
        return decision;
    }

    // Single-stream SVC or single non-SVC stream: never split RIDs or rewrite
    // scalability_mode; pause whole stream only when SFU indicates zero demand.
    if (slots.size() == 1) {
        const bool sfu_any = !inputs.has_sfu_subscription ||
            inputs.sfu_low_enabled || inputs.sfu_medium_enabled || inputs.sfu_high_enabled;
        decision.target_active[0] = sfu_any;
        decision.changed = (slots[0].current_active != sfu_any);
        decision.thermal_hysteresis_holding = false;
        decision.hw_budget_hysteresis_holding = false;
        decision.next_recheck_after_ms = 0;
        return decision;
    }

    // Multi-RID Simulcast: sort indices ascending from lowest tier ('q') to highest ('f').
    std::vector<std::size_t> order(slots.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        const int rank_a = RidTierRank(slots[a].rid);
        const int rank_b = RidTierRank(slots[b].rid);
        if (rank_a != rank_b) return rank_a < rank_b;
        const std::int64_t area_a = static_cast<std::int64_t>(slots[a].width) * slots[a].height;
        const std::int64_t area_b = static_cast<std::int64_t>(slots[b].width) * slots[b].height;
        return area_a < area_b;
    });

    const std::size_t count = order.size();
    int active_count = 0;
    const int hw_cap = (inputs.is_hardware_encoder && effective_hw_layer_cap_ > 0)
        ? effective_hw_layer_cap_
        : 0;

    for (std::size_t tier_pos = 0; tier_pos < count; ++tier_pos) {
        const std::size_t idx = order[tier_pos];
        const auto& slot = slots[idx];
        const int rid_rank = RidTierRank(slot.rid);

        // SFU Dynacast subscription intersection.
        bool allowed = true;
        if (inputs.has_sfu_subscription) {
            if (rid_rank == 0) allowed = inputs.sfu_low_enabled;
            else if (rid_rank == 1) allowed = inputs.sfu_medium_enabled;
            else allowed = inputs.sfu_high_enabled;
        }

        // User quality ceiling intersection.
        if (allowed) {
            if (inputs.user_ceiling == VideoQualityCeiling::Low && rid_rank > 0) {
                allowed = false;
            } else if (inputs.user_ceiling == VideoQualityCeiling::Medium && rid_rank > 1) {
                allowed = false;
            }
        }

        // Thermal / power ceiling intersection.
        if (allowed) {
            if (effective_thermal_level_ == VideoThermalPowerLevel::Critical) {
                if (tier_pos > 0) allowed = false;
            } else if (effective_thermal_level_ == VideoThermalPowerLevel::Elevated) {
                if (tier_pos + 1 == count) allowed = false;
            }
        }

        // Concurrent hardware encoder session ceiling intersection.
        if (allowed && hw_cap > 0 && active_count >= hw_cap) {
            allowed = false;
        }

        decision.target_active[idx] = allowed;
        if (allowed) {
            ++active_count;
        }
        if (slots[idx].current_active != allowed) {
            decision.changed = true;
        }
    }

    return decision;
}

int DefaultPlatformMaxConcurrentHwH264Sessions() noexcept {
#if defined(__ANDROID__) || defined(__OHOS__) || (defined(__APPLE__) && TARGET_OS_IPHONE)
    return 2;
#else
    return 3;
#endif
}

ConcurrentHwH264BudgetPlan EvaluateConcurrentHwH264Budget(
    int max_total_sessions,
    const std::vector<ConcurrentHwH264TrackDemand>& existing_hw_tracks,
    std::optional<ConcurrentHwH264TrackDemand> new_candidate) {
    ConcurrentHwH264BudgetPlan plan;
    plan.max_total_sessions = std::max(0, max_total_sessions);
    plan.candidate_max_layers = 0;

    const auto sanitize_layers = [](int n) noexcept {
        return std::clamp(n, 1, 3);
    };

    if (plan.max_total_sessions <= 0) {
        for (const auto& t : existing_hw_tracks) {
            plan.active_track_layer_caps.emplace_back(t.track_key, 1);
        }
        return plan;
    }

    struct AllocationEntry {
        std::string key;
        bool is_screen_share = false;
        bool is_candidate = false;
        int configured = 1;
        int allocated = 1;
    };

    std::vector<AllocationEntry> entries;
    entries.reserve(existing_hw_tracks.size() + (new_candidate.has_value() ? 1 : 0));
    for (const auto& t : existing_hw_tracks) {
        entries.push_back({t.track_key, t.is_screen_share, false, sanitize_layers(t.configured_layers), 1});
    }

    const bool candidate_present = new_candidate.has_value();
    const bool candidate_exhausted = candidate_present &&
        (existing_hw_tracks.size() + 1 > static_cast<std::size_t>(plan.max_total_sessions));
    if (candidate_present && !candidate_exhausted) {
        entries.push_back({
            new_candidate->track_key,
            new_candidate->is_screen_share,
            true,
            sanitize_layers(new_candidate->configured_layers),
            1,
        });
    }

    if (entries.empty()) {
        plan.candidate_max_layers = candidate_present ? plan.max_total_sessions : 0;
        return plan;
    }

    // Reserve 1 base session for each admitted track (clamping if existing tracks
    // already exceed max_total_sessions).
    int remaining = std::max(0, plan.max_total_sessions - static_cast<int>(entries.size()));

    // Pass 1: allocate extra Simulcast layers to camera tracks first (so desktop
    // camera + screen-share under budget 3 yields camera=2 + screen=1).
    bool progressed = true;
    while (remaining > 0 && progressed) {
        progressed = false;
        for (auto& e : entries) {
            if (remaining <= 0) break;
            if (!e.is_screen_share && e.allocated < e.configured) {
                ++e.allocated;
                --remaining;
                progressed = true;
            }
        }
    }

    // Pass 2: if no camera track is active (screen-share alone) or surplus budget
    // remains after all camera tracks reached their configured layers, allocate
    // remaining sessions to screen-share tracks up to their configured layers.
    progressed = true;
    while (remaining > 0 && progressed) {
        progressed = false;
        for (auto& e : entries) {
            if (remaining <= 0) break;
            if (e.is_screen_share && e.allocated < e.configured) {
                ++e.allocated;
                --remaining;
                progressed = true;
            }
        }
    }

    for (const auto& e : entries) {
        if (e.is_candidate) {
            plan.candidate_max_layers = e.allocated;
        } else {
            plan.active_track_layer_caps.emplace_back(e.key, e.allocated);
        }
    }

    if (!candidate_present) {
        plan.candidate_max_layers = 0;
    } else if (candidate_exhausted) {
        plan.candidate_max_layers = 0;
    }

    return plan;
}

} // namespace cohavora::core
