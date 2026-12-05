// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <string_view>

#include "render/api/render_backend_dx11_texture.h"
#include "render/api/render_native_frame_contract.h"

namespace livekit::render {

enum class HardwareEncoderFailureAction {
    FallbackToSoftware = 0,
    FailClosedExplicitHardware = 1,
    FailClosedHardwareRetired = 2,
};

// Returns the normative bounded retention and threading contract for each
// video frame path across Windows, macOS, Linux, Android, and iOS.
lk_native_frame_budget_contract NativeFrameBudgetForPath(
    lk_native_frame_path path) noexcept;

// Validates structural integrity, frame/sync kind consistency, geometry, and
// ownership release requirements before handing a native frame across tiers.
bool ValidateNativeFrameDescriptor(
    const lk_native_frame_descriptor& desc) noexcept;

// Lossless bridge from the Windows DX11 texture-sharing view to the unified
// cross-platform descriptor.
lk_native_frame_descriptor FromDx11TextureView(
    const lk_render_dx11_texture_view& view,
    int64_t timestamp_us,
    lk_native_frame_release_fn release_fn,
    void* release_owner,
    uint32_t rotation_degrees = 0,
    uint32_t color_matrix = LK_RENDER_MATRIX_UNSPECIFIED,
    uint32_t color_range = LK_RENDER_RANGE_UNSPECIFIED) noexcept;

// Extracts a DX11 fence retirement ticket from a cross-platform sync token.
// Returns false if the token is not LK_NATIVE_SYNC_DX11_FENCE or lacks valid
// handle/value.
bool ToDx11Retirement(
    const lk_native_sync_token& token,
    lk_render_dx11_retirement& out) noexcept;

// Separates automatic encoder fallback policy from explicit hardware requests
// and sticky hardware retirement failures.
HardwareEncoderFailureAction EvaluateHardwareEncoderFailurePolicy(
    std::string_view preference,
    bool hardware_retirement_failed) noexcept;

} // namespace livekit::render
