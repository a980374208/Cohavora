// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "src/plugin/api/cohavora_video_effect_api.h"
#include "src/plugin/builtin/face_reshape_mesh_solver.h"
#include "src/plugin/video/video_effect_controller.h"
#include "src/render/api/render_native_frame_contract.h"

namespace cohavora::plugin {

#ifndef COHAVORA_PLUGIN_GPU_EFFECT_TYPES_DEFINED
#define COHAVORA_PLUGIN_GPU_EFFECT_TYPES_DEFINED

struct EffectSegmentationMaskInput {
    const uint8_t* data = nullptr;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride_bytes = 0;
    uint64_t revision = 0;
};

struct EffectImageInput {
    const uint8_t* rgba_data = nullptr;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride_bytes = 0;
    uint64_t revision = 0;
    uint32_t lut_grid_size = 0;
};

struct EffectFrameParams {
    VideoEffectConfig config{};
    const FaceReshapeMeshOutput* reshape_mesh = nullptr;
    EffectSegmentationMaskInput segmentation_mask{};
    EffectImageInput semantic_face_mask{};
    EffectImageInput background_image{};
    EffectImageInput lut_image{};
    uint32_t color_matrix = 1; // LK_RENDER_MATRIX_BT601(1), BT709(2), BT2020_NCL(3)
    uint32_t color_range = 1;  // LK_RENDER_RANGE_LIMITED(1), FULL(2)
    lk_native_frame_path output_path = LK_NATIVE_PATH_ENCODE_INPUT;
    float tracking_confidence_fade = 1.0f;
    float backlight_lift = 0.0f;
    float estimated_noise = 0.0f;
    bool virtual_bg_privacy_shield = false;
    bool request_async_inference_sample = false;
};

struct EffectRenderDiagnostics {
    uint64_t frames_rendered = 0;
    uint64_t native_zero_copy_frames = 0;
    uint64_t cpu_upload_frames = 0;
    uint64_t cpu_readback_frames = 0;
    uint64_t device_recovery_count = 0;
    uint64_t pool_exhausted_drops = 0;
    uint64_t last_total_us = 0;
    uint32_t last_error_code = 0;
    uint32_t active_pool_slots = 0;
    bool initialized = false;
    bool gpu_nv12_rtv_supported = false;
    bool dmabuf_export_supported = false;
    bool using_surfaceless_egl = false;
    bool using_es3 = false;
    bool using_precompiled_shaders = false;
    bool using_compute_guided_filter = false;
};

#endif // COHAVORA_PLUGIN_GPU_EFFECT_TYPES_DEFINED

struct LinuxDmabufImportInfo {
    int32_t fd = -1;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t fourcc = 0;     // DRM_FORMAT_ABGR8888 / ARGB8888 / XRGB8888 / NV12
    uint32_t stride_bytes = 0;
    uint32_t offset_bytes = 0;
    uint64_t modifier = 0;
    int32_t fence_fd = -1;
    uint64_t allocation_id = 0;
};

struct GlDesktopOutputSlotView {
    uint32_t gl_texture_id = 0;
    int32_t dmabuf_fd = -1;
    uint32_t dmabuf_fourcc = 0;
    uint32_t dmabuf_stride = 0;
    uint32_t dmabuf_offset = 0;
    uint64_t dmabuf_modifier = 0;
    uint64_t allocation_id = 0;
    uint32_t width = 0;
    uint32_t height = 0;
};

// Linux Desktop Offscreen EGL / OpenGL (ES 3.0 / GL 3.3 Core) 3-Pass GPU Effect Renderer.
// - Works seamlessly offscreen under BOTH X11 (xcb) and Wayland via dynamic EGL/GL loading
//   (Surfaceless EGL -> Device EGL -> 1x1 PBuffer fallback; zero Qt/X11/Wayland headers).
// - Bounded 4-slot FBO/texture pool with optional DMA-BUF / EGLImage / SyncFd zero-copy hooks.
// - Zero GPU->CPU readback on normal GPU/native paths; lazy CPU fallback only on explicit call.
class GlDesktopEffectRenderer {
public:
    static constexpr uint32_t kMaxPoolSlots = 4;

    GlDesktopEffectRenderer();
    ~GlDesktopEffectRenderer();

    GlDesktopEffectRenderer(const GlDesktopEffectRenderer&) = delete;
    GlDesktopEffectRenderer& operator=(const GlDesktopEffectRenderer&) = delete;

    bool Initialize(std::string* out_error = nullptr);
    void Shutdown() noexcept;
    [[nodiscard]] bool IsInitialized() const noexcept;

    // Zero-copy native DMA-BUF path: imports LINUX_DMABUF via EGL_EXT_image_dma_buf_import,
    // executes 3-Pass GLSL shaders, and exports pooled DMA-BUF / EGLSync output (0 readback).
    bool ProcessNativeFrame(
        const lk_native_frame_descriptor& in_frame,
        const EffectFrameParams& params,
        lk_native_frame_descriptor* out_frame,
        GlDesktopOutputSlotView* out_gpu_view = nullptr,
        std::string* out_error = nullptr);

    // Extended DMA-BUF entry point carrying explicit fourcc/stride/modifier metadata.
    bool ProcessDmabufFrame(
        const LinuxDmabufImportInfo& in_dmabuf,
        int64_t timestamp_us,
        uint32_t rotation_degrees,
        const EffectFrameParams& params,
        lk_native_frame_descriptor* out_frame,
        GlDesktopOutputSlotView* out_gpu_view = nullptr,
        std::string* out_error = nullptr);

    // Uploads CPU planes (I420 / NV12 / RGBA) to GPU textures, executes the 3-Pass pipeline,
    // and outputs a pooled GPU texture / DMA-BUF descriptor with zero GPU readback.
    bool ProcessCpuToNative(
        const cohavora_video_cpu_frame_v1& in_frame,
        const EffectFrameParams& params,
        lk_native_frame_descriptor* out_frame,
        GlDesktopOutputSlotView* out_gpu_view = nullptr,
        std::string* out_error = nullptr);

    // Explicit CPU fallback path (only when downstream sink requires CPU RGBA planes).
    // Fallback CPU buffer is allocated lazily ONLY on first call here.
    bool ProcessCpuToCpuFallback(
        const cohavora_video_cpu_frame_v1& in_frame,
        const EffectFrameParams& params,
        cohavora_video_cpu_frame_v1* out_frame,
        std::string* out_error = nullptr);

    // Non-blocking poll of the dual-slot 640x360 ping-pong async PBO downsample ring.
    // Returns true and fills out_lowres_frame (RGBA8 backed by out_storage) without GPU stall.
    bool PollAsyncInferenceCpuFrame(
        cohavora_video_cpu_frame_v1* out_lowres_frame,
        std::vector<uint8_t>& out_storage);

    void ReleaseFallbackBuffers() noexcept;
    void ResetTemporalState() noexcept;
    bool ReinitializeAfterContextLoss(std::string* out_error = nullptr);

    [[nodiscard]] EffectRenderDiagnostics GetDiagnostics() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cohavora::plugin
