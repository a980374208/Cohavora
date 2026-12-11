// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/plugin/video/video_effect_pipeline.h"
#if defined(_WIN32)
#include "src/plugin/gpu/dx11_effect_renderer.h"
#elif defined(__linux__)
#include "src/plugin/gpu/gl_desktop_effect_renderer.h"
#endif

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
        return dx11_.Initialize(0, 0, out_error);
#elif defined(__linux__)
        if (gl_.IsInitialized()) {
            return true;
        }
        if (init_attempted_) {
            return false;
        }
        init_attempted_ = true;
        return gl_.Initialize(out_error);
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
};

} // namespace cohavora::plugin
