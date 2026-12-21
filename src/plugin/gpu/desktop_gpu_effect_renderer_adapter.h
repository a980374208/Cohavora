// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/plugin/video/video_effect_pipeline.h"
#if defined(_WIN32)
#include "src/plugin/gpu/dx11_effect_renderer.h"
#elif defined(__linux__)
#include "src/plugin/gpu/gl_desktop_effect_renderer.h"
#endif

#include <atomic>
#include <mutex>

namespace cohavora::plugin {

class DesktopGpuEffectRendererAdapter final : public IVideoEffectRenderer {
public:
    bool SupportsNativeFrameKind(uint32_t frame_kind) const noexcept override {
#if defined(_WIN32)
        return frame_kind == LK_NATIVE_FRAME_DX11_SHARED_NV12;
#elif defined(__linux__)
        return frame_kind == LK_NATIVE_FRAME_LINUX_DMABUF;
#else
        (void)frame_kind;
        return false;
#endif
    }

    bool SupportsCpuToNative() const noexcept override {
#if defined(_WIN32)
        if (dx11_.IsInitialized()) {
            return dx11_.GetDiagnostics().gpu_nv12_rtv_supported;
        }
        return !init_failed_.load(std::memory_order_acquire);
#elif defined(__linux__)
        if (gl_.IsInitialized()) {
            return gl_.GetDiagnostics().dmabuf_export_supported;
        }
        return !init_failed_.load(std::memory_order_acquire);
#else
        return false;
#endif
    }

    bool ProcessNativeFrame(
        const lk_native_frame_descriptor &in_frame,
        const VideoEffectRenderInput &input,
        lk_native_frame_descriptor *out_frame,
        std::string *out_error = nullptr) override {
#if defined(_WIN32)
        if (!EnsureInitialized(out_error)) {
            return false;
        }
        const auto params = BuildParams(input);
        return dx11_.ProcessNativeFrame(in_frame, params, out_frame, out_error);
#elif defined(__linux__)
        if (!EnsureInitialized(out_error)) {
            return false;
        }
        const auto params = BuildParams(input);
        return gl_.ProcessNativeFrame(in_frame, params, out_frame, nullptr, out_error);
#else
        (void)in_frame;
        (void)input;
        (void)out_frame;
        if (out_error) *out_error = "unsupported";
        return false;
#endif
    }

    bool ProcessCpuToNative(
        const cohavora_video_cpu_frame_v1 &in_frame,
        const VideoEffectRenderInput &input,
        lk_native_frame_descriptor *out_frame,
        std::string *out_error = nullptr) override {
#if defined(_WIN32)
        if (!EnsureInitialized(out_error)) {
            return false;
        }
        if (!dx11_.GetDiagnostics().gpu_nv12_rtv_supported) {
            if (out_error) *out_error = "dx11_nv12_rtv_unsupported";
            return false;
        }
        const auto params = BuildParams(input);
        return dx11_.ProcessCpuToNative(in_frame, params, out_frame, out_error);
#elif defined(__linux__)
        if (!EnsureInitialized(out_error)) {
            return false;
        }
        if (!gl_.GetDiagnostics().dmabuf_export_supported) {
            if (out_error) *out_error = "linux_dmabuf_export_unsupported";
            return false;
        }
        const auto params = BuildParams(input);
        return gl_.ProcessCpuToNative(in_frame, params, out_frame, nullptr, out_error);
#else
        (void)in_frame;
        (void)input;
        (void)out_frame;
        if (out_error) *out_error = "unsupported";
        return false;
#endif
    }

    bool ProcessCpuFrame(
        const cohavora_video_cpu_frame_v1 &in_frame,
        const VideoEffectRenderInput &input,
        cohavora_video_cpu_frame_v1 *out_frame,
        std::string *out_error = nullptr) override {
#if defined(_WIN32)
        if (!EnsureInitialized(out_error)) {
            return false;
        }
        const auto params = BuildParams(input);
        return dx11_.ProcessCpuToCpuFallback(in_frame, params, out_frame, out_error);
#elif defined(__linux__)
        if (!EnsureInitialized(out_error)) {
            return false;
        }
        const auto params = BuildParams(input);
        return gl_.ProcessCpuToCpuFallback(in_frame, params, out_frame, out_error);
#else
        (void)in_frame;
        (void)input;
        (void)out_frame;
        if (out_error) *out_error = "unsupported";
        return false;
#endif
    }

    bool PollAsyncInferenceCpuFrame(
        cohavora_video_cpu_frame_v1 *out_lowres_frame,
        std::vector<uint8_t> &out_storage) override {
#if defined(_WIN32)
        if (!dx11_.IsInitialized()) {
            return false;
        }
        return dx11_.PollAsyncInferenceCpuFrame(out_lowres_frame, out_storage);
#elif defined(__linux__)
        if (!gl_.IsInitialized()) {
            return false;
        }
        return gl_.PollAsyncInferenceCpuFrame(out_lowres_frame, out_storage);
#else
        (void)out_lowres_frame;
        (void)out_storage;
        return false;
#endif
    }

    void ResetTemporalState() noexcept override {
#if defined(_WIN32)
        dx11_.ResetTemporalState();
#elif defined(__linux__)
        gl_.ResetTemporalState();
#endif
    }

    void ReleaseResources() noexcept override {
        std::lock_guard<std::mutex> lock(init_mutex_);
#if defined(_WIN32)
        dx11_.ReleaseFallbackBuffers();
        dx11_.Shutdown();
#elif defined(__linux__)
        gl_.ReleaseFallbackBuffers();
        gl_.Shutdown();
#endif
        init_attempted_ = false;
        init_failed_.store(false, std::memory_order_release);
    }

    bool EnsureInitialized(std::string *out_error = nullptr) override {
        std::lock_guard<std::mutex> lock(init_mutex_);
#if defined(_WIN32)
        if (dx11_.IsInitialized()) {
            return true;
        }
        if (init_attempted_) {
            return false;
        }
        init_attempted_ = true;
        const bool ok = dx11_.Initialize(0, 0, out_error);
        init_failed_.store(!ok, std::memory_order_release);
        return ok;
#elif defined(__linux__)
        if (gl_.IsInitialized()) {
            return true;
        }
        if (init_attempted_) {
            return false;
        }
        init_attempted_ = true;
        const bool ok = gl_.Initialize(out_error);
        init_failed_.store(!ok, std::memory_order_release);
        return ok;
#else
        (void)out_error;
        return false;
#endif
    }

private:
#if defined(_WIN32) || defined(__linux__)
    static EffectFrameParams BuildParams(
        const VideoEffectRenderInput &input) {
        EffectFrameParams params;
        params.config = input.config;
        params.reshape_mesh = input.reshape_mesh;
        params.segmentation_mask = {
            input.segmentation_mask.data,
            input.segmentation_mask.width,
            input.segmentation_mask.height,
            input.segmentation_mask.stride_bytes,
            input.segmentation_mask.revision,
        };
        params.semantic_face_mask = {
            input.semantic_face_mask.rgba_data,
            input.semantic_face_mask.width,
            input.semantic_face_mask.height,
            input.semantic_face_mask.stride_bytes,
            input.semantic_face_mask.revision,
            0,
        };
        params.background_image = {
            input.background_image.rgba_data,
            input.background_image.width,
            input.background_image.height,
            input.background_image.stride_bytes,
            input.background_image.revision,
            0,
        };
        params.lut_image = {
            input.lut_image.rgba_data,
            input.lut_image.width,
            input.lut_image.height,
            input.lut_image.stride_bytes,
            input.lut_image.revision,
            0,
        };
        params.tracking_confidence_fade = input.tracking_confidence_fade;
        params.backlight_lift = input.backlight_lift;
        params.estimated_noise = input.estimated_noise;
        params.virtual_bg_privacy_shield = input.virtual_bg_privacy_shield;
        params.request_async_inference_sample = input.request_async_inference_sample;
        return params;
    }
#endif

    std::mutex init_mutex_;
#if defined(_WIN32)
    Dx11EffectRenderer dx11_;
#elif defined(__linux__)
    GlDesktopEffectRenderer gl_;
#endif
    bool init_attempted_ = false;
    std::atomic<bool> init_failed_{false};
};

} // namespace cohavora::plugin
