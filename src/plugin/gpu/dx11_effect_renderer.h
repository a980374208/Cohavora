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
    uint32_t lut_grid_size = 0; // 0 = auto (64 for 512x512 Hald CLUT, 16/32 for strip LUT)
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

// Windows DirectX 11 3-Pass Zero-Readback GPU Video Effect Renderer.
// - Pass 1: Skin beauty (bilateral smoothing + 6-ellipse facial feature protection +
//           whiten/rosiness/sharpen + 2D Hald/strip LUT).
// - Pass 2: 264-triangle 2D facial reshape mesh warp + radial eye enlargement,
//           simultaneously warping frame color and segmentation mask.
// - Pass 3: Temporal EMA mask stabilization + Dual-Kawase blur pyramid +
//           luma-guided bilateral feathering + virtual background compositing +
//           zero-readback GPU RGB->NV12 into a bounded 4-slot DX11_SHARED_NV12 pool.
class Dx11EffectRenderer {
public:
    static constexpr uint32_t kMaxPoolSlots = 4;

    Dx11EffectRenderer();
    ~Dx11EffectRenderer();

    Dx11EffectRenderer(const Dx11EffectRenderer&) = delete;
    Dx11EffectRenderer& operator=(const Dx11EffectRenderer&) = delete;

    // Creates a dedicated D3D11 device (optionally matching adapter_luid) and compiles shaders.
    // Allocates ZERO CPU fallback buffers at initialization.
    bool Initialize(
        uint32_t adapter_luid_low = 0,
        int32_t adapter_luid_high = 0,
        std::string* out_error = nullptr);

    // Adopts an existing caller ID3D11Device* (AddRef'd internally) instead of creating a new one.
    bool InitializeWithDevice(void* d3d11_device, std::string* out_error = nullptr);

    void Shutdown() noexcept;
    [[nodiscard]] bool IsInitialized() const noexcept;

    // Zero-copy GPU->GPU path: consumes DX11_SHARED_NV12 and outputs pooled DX11_SHARED_NV12
    // with ID3D11Fence ready_sync and retirement release_fn. Zero CPU readback.
    bool ProcessNativeFrame(
        const lk_native_frame_descriptor& in_frame,
        const EffectFrameParams& params,
        lk_native_frame_descriptor* out_frame,
        std::string* out_error = nullptr);

    // Uploads a CPU frame (I420 / NV12 / RGBA) to GPU textures, executes the 3-Pass pipeline,
    // and outputs a zero-copy pooled DX11_SHARED_NV12 descriptor (zero GPU readback).
    bool ProcessCpuToNative(
        const cohavora_video_cpu_frame_v1& in_frame,
        const EffectFrameParams& params,
        lk_native_frame_descriptor* out_frame,
        std::string* out_error = nullptr);

    // Explicit CPU fallback path (only when downstream sink requires CPU planes).
    // Staging/readback buffers are allocated lazily ONLY on first call here.
    bool ProcessCpuToCpuFallback(
        const cohavora_video_cpu_frame_v1& in_frame,
        const EffectFrameParams& params,
        cohavora_video_cpu_frame_v1* out_frame,
        std::string* out_error = nullptr);

    // Non-blocking poll of the dual-slot 640x360 ping-pong async inference staging ring.
    // Returns true and fills out_lowres_frame (RGBA8 backed by out_storage) without waiting on GPU.
    bool PollAsyncInferenceCpuFrame(
        cohavora_video_cpu_frame_v1* out_lowres_frame,
        std::vector<uint8_t>& out_storage);

    // Releases any lazily allocated CPU staging/fallback buffers via swap().
    void ReleaseFallbackBuffers() noexcept;

    // Clears temporal EMA mask state (e.g., on camera switch or virtual background toggle).
    void ResetTemporalState() noexcept;

    // Forces re-initialization after DXGI_ERROR_DEVICE_REMOVED / DEVICE_RESET.
    bool ReinitializeAfterDeviceLoss(std::string* out_error = nullptr);

    // Populates an ID3D11Fence retirement token for the most recent ProcessNativeFrame input,
    // so the caller can pass it to in_frame.release_fn(in_frame.release_owner, &token).
    bool GetLastInputRetirementToken(lk_native_sync_token* out_token) const noexcept;

    [[nodiscard]] EffectRenderDiagnostics GetDiagnostics() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cohavora::plugin
