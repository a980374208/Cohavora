// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "render/native_video_frame_contract.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>

namespace livekit::render {

namespace {

bool IsValidRotation(uint32_t rotation_degrees) noexcept {
    return rotation_degrees == 0 ||
           rotation_degrees == 90 ||
           rotation_degrees == 180 ||
           rotation_degrees == 270;
}

bool IsNativeGpuKind(uint32_t frame_kind) noexcept {
    return frame_kind == LK_NATIVE_FRAME_DX11_SHARED_NV12 ||
           frame_kind == LK_NATIVE_FRAME_METAL_CVPIXELBUFFER ||
           frame_kind == LK_NATIVE_FRAME_LINUX_DMABUF ||
           frame_kind == LK_NATIVE_FRAME_ANDROID_AHARDWAREBUFFER;
}

bool IsKnownFrameKind(uint32_t frame_kind) noexcept {
    return frame_kind >= LK_NATIVE_FRAME_CPU_I420 &&
           frame_kind <= LK_NATIVE_FRAME_ANDROID_AHARDWAREBUFFER;
}

bool IsKnownSyncKind(uint32_t sync_kind) noexcept {
    return sync_kind <= LK_NATIVE_SYNC_EGL_SYNC;
}

bool IsKnownPath(uint32_t path) noexcept {
    return path >= LK_NATIVE_PATH_LOCAL_PREVIEW &&
           path <= LK_NATIVE_PATH_REMOTE_DECODE;
}

std::string NormalizeAsciiLower(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (unsigned char ch : input) {
        if (!std::isspace(ch)) {
            out.push_back(static_cast<char>(std::tolower(ch)));
        }
    }
    return out;
}

} // namespace

lk_native_frame_budget_contract NativeFrameBudgetForPath(
    lk_native_frame_path path) noexcept {
    lk_native_frame_budget_contract budget{};
    budget.struct_size = sizeof(budget);
    budget.path = static_cast<uint32_t>(path);
    budget.cpu_map_on_worker_only = 1;
    budget.allows_gpu_readback_on_normal_path = 0;

    switch (path) {
    case LK_NATIVE_PATH_LOCAL_PREVIEW:
        budget.max_pool_slots = 4;
        budget.max_retained_per_binding = 2;
        budget.max_concurrent_leases = 2;
        budget.max_global_retained_bytes = 0;
        break;
    case LK_NATIVE_PATH_ENCODE_INPUT:
        budget.max_pool_slots = 4;
        budget.max_retained_per_binding = 1;
        budget.max_concurrent_leases = 1;
        budget.max_global_retained_bytes = 0;
        break;
    case LK_NATIVE_PATH_REMOTE_DECODE:
        budget.max_pool_slots = 0;
        budget.max_retained_per_binding = 3;
        budget.max_concurrent_leases = 257;
        budget.max_global_retained_bytes = 128ull * 1024ull * 1024ull;
        break;
    }
    return budget;
}

bool ValidateNativeFrameDescriptor(
    const lk_native_frame_descriptor& desc) noexcept {
    if (desc.struct_size != sizeof(lk_native_frame_descriptor)) {
        return false;
    }
    if (!IsKnownFrameKind(desc.frame_kind) || !IsKnownPath(desc.path)) {
        return false;
    }
    if (desc.width == 0 || desc.height == 0 ||
        !IsValidRotation(desc.rotation_degrees)) {
        return false;
    }
    if (!IsKnownSyncKind(desc.ready_sync.sync_kind)) {
        return false;
    }
    if (desc.ready_sync.sync_kind != LK_NATIVE_SYNC_NONE &&
        desc.ready_sync.struct_size != sizeof(lk_native_sync_token)) {
        return false;
    }
    if (IsNativeGpuKind(desc.frame_kind)) {
        if (desc.native_handle == 0 || desc.release_fn == nullptr) {
            return false;
        }
        if (desc.ready_sync.sync_kind == LK_NATIVE_SYNC_POSIX_SYNC_FD &&
            desc.ready_sync.fd < 0) {
            return false;
        }
        if ((desc.ready_sync.sync_kind == LK_NATIVE_SYNC_DX11_FENCE ||
             desc.ready_sync.sync_kind == LK_NATIVE_SYNC_METAL_SHARED_EVENT ||
             desc.ready_sync.sync_kind == LK_NATIVE_SYNC_EGL_SYNC) &&
            desc.ready_sync.handle == 0) {
            return false;
        }
    }
    return true;
}

lk_native_frame_descriptor FromDx11TextureView(
    const lk_render_dx11_texture_view& view,
    int64_t timestamp_us,
    lk_native_frame_release_fn release_fn,
    void* release_owner,
    uint32_t rotation_degrees,
    uint32_t color_matrix,
    uint32_t color_range) noexcept {
    lk_native_frame_descriptor desc{};
    desc.struct_size = sizeof(desc);
    desc.frame_kind = LK_NATIVE_FRAME_DX11_SHARED_NV12;
    desc.path = LK_NATIVE_PATH_LOCAL_PREVIEW;
    desc.width = view.width;
    desc.height = view.height;
    desc.rotation_degrees = rotation_degrees;
    desc.color_matrix = color_matrix;
    desc.color_range = color_range;
    desc.timestamp_us = timestamp_us;
    desc.allocation_id = view.allocation_id;
    desc.adapter_luid_low = view.adapter_low;
    desc.adapter_luid_high = view.adapter_high;
    desc.native_handle = view.texture_handle;
    desc.ready_sync.struct_size = sizeof(desc.ready_sync);
    desc.ready_sync.sync_kind = view.ready_fence_handle != 0
        ? LK_NATIVE_SYNC_DX11_FENCE
        : LK_NATIVE_SYNC_NONE;
    desc.ready_sync.handle = view.ready_fence_handle;
    desc.ready_sync.value = view.ready_value;
    desc.ready_sync.fd = -1;
    desc.release_fn = release_fn;
    desc.release_owner = release_owner;
    return desc;
}

bool ToDx11Retirement(
    const lk_native_sync_token& token,
    lk_render_dx11_retirement& out) noexcept {
    if (token.struct_size != sizeof(lk_native_sync_token) ||
        token.sync_kind != LK_NATIVE_SYNC_DX11_FENCE ||
        token.handle == 0 || token.value == 0) {
        return false;
    }
    out.fence = token.handle;
    out.value = token.value;
    return true;
}

HardwareEncoderFailureAction EvaluateHardwareEncoderFailurePolicy(
    std::string_view preference,
    bool hardware_retirement_failed) noexcept {
    if (hardware_retirement_failed) {
        return HardwareEncoderFailureAction::FailClosedHardwareRetired;
    }
    const std::string normalized = NormalizeAsciiLower(preference);
    if (normalized.empty() || normalized == "auto" || normalized == "software") {
        return HardwareEncoderFailureAction::FallbackToSoftware;
    }
    if (normalized == "amf" || normalized == "nvenc" || normalized == "qsv" ||
        normalized == "vaapi" || normalized == "videotoolbox" ||
        normalized == "mediacodec") {
        return HardwareEncoderFailureAction::FailClosedExplicitHardware;
    }
    // Unknown values match SetVideoEncoderPreference() semantics -> "auto".
    return HardwareEncoderFailureAction::FallbackToSoftware;
}

} // namespace livekit::render
