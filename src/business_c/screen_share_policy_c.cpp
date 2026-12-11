// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "business_c_common.h"

#include "src/core/screen_share/screen_share_adaptation_policy.h"

#include <cstring>
#include <mutex>
#include <new>

namespace {
using namespace cohavora::business_c;
using namespace cohavora::screen_share;

void ToCProfile(const ScreenShareProfile& in, cohavora_screen_share_profile& out) noexcept {
    std::memset(&out, 0, sizeof(out));
    out.struct_size = sizeof(out);
    out.resolution_preset = static_cast<int32_t>(in.preset);
    out.fps = in.fps;
    out.source_width = in.source_width;
    out.source_height = in.source_height;
    out.target_width = in.target_width;
    out.target_height = in.target_height;
    out.target_bitrate_kbps = in.target_bitrate_kbps;
    out.tier_index = in.tier_index;
    out.degraded = in.degraded ? 1u : 0u;
    out.reason = static_cast<int32_t>(in.reason);
}

} // namespace

struct cohavora_screen_share_adaptor {
    std::mutex mutex;
    ScreenShareAdaptationPolicy impl;
};

cohavora_business_status cohavora_screen_share_resolve_profile(
    int32_t source_width,
    int32_t source_height,
    int32_t resolution_preset,
    int32_t fps,
    int32_t cap_max_width,
    int32_t cap_max_height,
    cohavora_screen_share_profile* out_profile) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!HasValidStructSize(out_profile)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto resolved = ResolveScreenShareProfile(
            source_width,
            source_height,
            static_cast<ResolutionPreset>(resolution_preset),
            fps,
            cap_max_width,
            cap_max_height);
        if (!resolved) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        ToCProfile(*resolved, *out_profile);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_screen_share_adaptor* cohavora_screen_share_adaptor_create(void) {
    return GuardValue<cohavora_screen_share_adaptor*>(nullptr, []() {
        return new cohavora_screen_share_adaptor();
    });
}

void cohavora_screen_share_adaptor_destroy(cohavora_screen_share_adaptor* adaptor) {
    GuardVoid([&]() {
        delete adaptor;
    });
}

void cohavora_screen_share_adaptor_reset(cohavora_screen_share_adaptor* adaptor) {
    GuardVoid([&]() {
        if (!adaptor) return;
        std::lock_guard<std::mutex> lock(adaptor->mutex);
        adaptor->impl.Reset();
    });
}

cohavora_business_status cohavora_screen_share_adaptor_configure(
    cohavora_screen_share_adaptor* adaptor,
    int32_t source_width,
    int32_t source_height,
    int32_t resolution_preset,
    int32_t fps,
    int32_t cap_max_width,
    int32_t cap_max_height,
    int32_t cap_max_fps) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!adaptor) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        std::lock_guard<std::mutex> lock(adaptor->mutex);
        return adaptor->impl.Configure(
                   source_width,
                   source_height,
                   static_cast<ResolutionPreset>(resolution_preset),
                   fps,
                   cap_max_width,
                   cap_max_height,
                   cap_max_fps)
            ? COHAVORA_BIZ_STATUS_OK
            : COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    });
}

uint8_t cohavora_screen_share_adaptor_observe(
    cohavora_screen_share_adaptor* adaptor,
    const cohavora_screen_share_pressure_sample* sample,
    cohavora_screen_share_profile* out_profile) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        if (!adaptor || !HasValidStructSize(sample)) {
            return 0u;
        }
        std::lock_guard<std::mutex> lock(adaptor->mutex);
        PressureSample cpp;
        cpp.now_ms = sample->now_ms;
        cpp.encode_drop_permille = sample->encode_drop_permille;
        cpp.bandwidth_limited = sample->bandwidth_limited != 0;
        cpp.cpu_limited = sample->cpu_limited != 0;
        cpp.memory_pressure_low = sample->memory_pressure_low != 0;
        const bool changed = adaptor->impl.Observe(cpp);
        if (HasValidStructSize(out_profile)) {
            ToCProfile(adaptor->impl.CurrentProfile(), *out_profile);
        }
        return changed ? 1u : 0u;
    });
}

cohavora_business_status cohavora_screen_share_adaptor_current_profile(
    const cohavora_screen_share_adaptor* adaptor,
    cohavora_screen_share_profile* out_profile) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!adaptor || !HasValidStructSize(out_profile)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        auto* mut = const_cast<cohavora_screen_share_adaptor*>(adaptor);
        std::lock_guard<std::mutex> lock(mut->mutex);
        if (!mut->impl.configured()) {
            return COHAVORA_BIZ_STATUS_INVALID_STATE;
        }
        ToCProfile(mut->impl.CurrentProfile(), *out_profile);
        return COHAVORA_BIZ_STATUS_OK;
    });
}
