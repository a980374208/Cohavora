// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "render/api/render_native_frame_contract.h"
#include "src/plugin/api/cohavora_video_effect_api.h"
#include "src/plugin/builtin/face_reshape_mesh_solver.h"
#include "src/plugin/video/video_effect_controller.h"

namespace cohavora::plugin {

inline constexpr uint32_t kGles3MaxPoolSlots = 4;
inline constexpr uint32_t kGles3MaxInputImageCache = 8;

struct Gles3SegmentationMaskView {
    const uint8_t* data = nullptr; // Single-channel uint8 alpha/confidence [0..255]
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride_bytes = 0;
    uint64_t revision = 0;

    [[nodiscard]] bool IsValid() const noexcept {
        return data != nullptr && width > 0 && height > 0 &&
               (stride_bytes == 0 || stride_bytes >= width);
    }
};

struct Gles3RgbaImageView {
    const uint8_t* data = nullptr; // Tightly or strided RGBA8888
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride_bytes = 0;
    uint64_t revision = 0;

    [[nodiscard]] bool IsValid() const noexcept {
        return data != nullptr && width > 0 && height > 0 &&
               (stride_bytes == 0 || stride_bytes >= width * 4u);
    }
};

struct Gles3RenderParams {
    VideoEffectConfig config{};
    const FaceReshapeMeshOutput* reshape_mesh = nullptr;
    Gles3SegmentationMaskView segmentation_mask{};
    Gles3RgbaImageView semantic_face_mask{};
    Gles3RgbaImageView virtual_bg_image{};
    Gles3RgbaImageView hald_clut_image{}; // Optional 512x512 2D Hald CLUT (64x64x64 cube)
    bool apply_input_rotation = false;
    bool mirror_horizontal = false;
    float mask_temporal_alpha = 0.68f; // [0.0, 1.0]; 1.0 disables temporal EMA
    float tracking_confidence_fade = 1.0f;
    float backlight_lift = 0.0f;
    float estimated_noise = 0.0f;
    bool virtual_bg_privacy_shield = false;
    bool request_async_inference_sample = false;
};

struct Gles3RendererOptions {
    bool use_current_egl_context = false;
    bool restore_previous_egl_context = false;
    EGLDisplay external_display = EGL_NO_DISPLAY;
    uint32_t max_pool_slots = kGles3MaxPoolSlots; // Clamped to [1, kGles3MaxPoolSlots]
};

struct Gles3RenderDiagnostics {
    uint64_t pass1_us = 0;
    uint64_t pass2_us = 0;
    uint64_t pass3_us = 0;
    uint64_t total_us = 0;
    bool used_zero_copy_input = false;
    bool used_zero_copy_output = false;
    bool bypassed_pass2 = false;
    bool bypassed_pass3 = false;
};

struct Gles3RendererStats {
    uint64_t frames_rendered = 0;
    uint64_t zero_copy_frames = 0;
    uint64_t cpu_fence_fallbacks = 0;
    uint64_t pool_exhausted_count = 0;
    uint32_t pool_slots_allocated = 0;
    uint32_t pool_slots_in_use = 0;
    uint32_t max_pool_slots = kGles3MaxPoolSlots;
};

struct Gles3ImportedTexture {
    GLuint texture_id = 0;
    GLenum target = 0; // GL_TEXTURE_EXTERNAL_OES (0x8D65)
    uint32_t buffer_width = 0;
    uint32_t buffer_height = 0;
    float uv_scale_x = 1.0f;
    float uv_scale_y = 1.0f;
};

struct Gles3OutputRenderTarget {
    uint32_t slot_index = 0;
    GLuint fbo = 0;
    GLuint color_attachment = 0;
    bool is_renderbuffer = false;
    uint32_t width = 0;
    uint32_t height = 0;
    uint64_t allocation_id = 0;
};

// Platform-specific native buffer <-> EGLImageKHR / Fence bridge implemented by
// gles3_surface_bridge_android.cpp and gles3_surface_bridge_ohos.cpp.
class IGles3SurfaceBridge {
public:
    virtual ~IGles3SurfaceBridge() = default;

    [[nodiscard]] virtual const char* PlatformName() const noexcept = 0;
    [[nodiscard]] virtual lk_native_frame_kind NativeFrameKind() const noexcept = 0;

    // Imports an incoming native buffer descriptor, queuing GPU wait on ready_sync,
    // and binds the resulting EGLImageKHR to a managed GL_TEXTURE_EXTERNAL_OES texture.
    virtual bool ImportInputFrame(const lk_native_frame_descriptor& desc,
                                  Gles3ImportedTexture& out_tex) = 0;

    // Acquires a bounded pool slot (<= max_slots) backed by a platform native buffer
    // attached to an FBO ready for GPU rendering (waits on prior retirement_sync if any).
    virtual bool AcquireOutputTarget(uint32_t width,
                                     uint32_t height,
                                     uint32_t max_slots,
                                     Gles3OutputRenderTarget& out_target) = 0;

    // Exports an EGL/POSIX native fence covering submitted GL work and populates
    // out_desc with native_handle, ready_sync, and deterministic release_fn/release_owner.
    virtual bool FinalizeOutputTarget(const Gles3OutputRenderTarget& target,
                                      const lk_native_frame_descriptor& src_template,
                                      bool rotation_applied,
                                      lk_native_frame_descriptor* out_desc) = 0;

    // Returns an unused acquired target to the pool on render failure.
    virtual void CancelOutputTarget(const Gles3OutputRenderTarget& target) noexcept = 0;

    // Exports an explicit EGL/POSIX sync token covering all previously submitted GL commands.
    virtual bool ExportSyncToken(lk_native_sync_token* out_token) = 0;

    virtual EGLSyncKHR CreateEglFenceSync() = 0;
    virtual void DestroyEglSync(EGLSyncKHR sync) noexcept = 0;
    virtual int DupNativeFenceFd(EGLSyncKHR sync) = 0;

    // Releases GL/EGL resources and retires the bounded output pool safely.
    virtual void ReleaseAll() noexcept = 0;

    [[nodiscard]] virtual uint32_t AllocatedSlotCount() const noexcept = 0;
    [[nodiscard]] virtual uint32_t InUseSlotCount() const noexcept = 0;
    [[nodiscard]] virtual uint64_t CpuFenceFallbackCount() const noexcept = 0;
};

[[nodiscard]] std::unique_ptr<IGles3SurfaceBridge> CreatePlatformGles3SurfaceBridge(
    EGLDisplay display);

// Shared Android & HarmonyOS GLES 3.0 3-Pass Zero-Copy GPU Effect Renderer:
//   Pass 1: Skin smooth / whiten / rosiness / sharpen + 512x512 Hald CLUT with FaceProtectionRegions
//   Pass 2: 264-triangle 2D facial reshape mesh warp + radial eye enlargement + sync mask warp
//   Pass 3: Synchronized mask joint bilateral feathering + Dual-Kawase blur / virtual BG composite
// Zero glReadPixels on the normal GPU path; bounded FBO/texture pool (max_pool_slots = 4).
class Gles3EffectRenderer {
public:
    static std::unique_ptr<Gles3EffectRenderer> Create(const Gles3RendererOptions& options = {});
    ~Gles3EffectRenderer();

    Gles3EffectRenderer(const Gles3EffectRenderer&) = delete;
    Gles3EffectRenderer& operator=(const Gles3EffectRenderer&) = delete;

    [[nodiscard]] bool IsValid() const noexcept;
    [[nodiscard]] bool SupportsExternalEssl3() const noexcept { return supports_external_essl3_; }
    [[nodiscard]] EGLDisplay egl_display() const noexcept { return display_; }
    [[nodiscard]] EGLContext egl_context() const noexcept { return context_; }

    // Executes the 3-pass pipeline from an incoming zero-copy native buffer descriptor
    // to a bounded-pool zero-copy output descriptor + ready_sync fence.
    bool ProcessNativeFrame(const lk_native_frame_descriptor& in_frame,
                            const Gles3RenderParams& params,
                            lk_native_frame_descriptor* out_frame,
                            Gles3RenderDiagnostics* out_diag = nullptr);

    // Uploads a CPU camera frame (I420 / NV12 / RGBA) to reusable GLES3 textures,
    // executes the full GPU effect pipeline, and reads back into a reusable CPU buffer.
    bool ProcessCpuFrame(const cohavora_video_cpu_frame_v1& in_frame,
                         const Gles3RenderParams& params,
                         cohavora_video_cpu_frame_v1* out_frame,
                         Gles3RenderDiagnostics* out_diag = nullptr);

    // Uploads a CPU camera frame (I420 / NV12 / RGBA) to reusable GLES3 textures,
    // executes the full GPU effect pipeline, and outputs a bounded-pool zero-copy native buffer.
    bool ProcessCpuToNative(const cohavora_video_cpu_frame_v1& in_frame,
                            const Gles3RenderParams& params,
                            lk_native_frame_descriptor* out_frame,
                            Gles3RenderDiagnostics* out_diag = nullptr);

    // Non-blocking poll of the dual-slot 640x360 PBO async inference downsample ring.
    bool PollAsyncInferenceCpuFrame(cohavora_video_cpu_frame_v1* out_lowres_frame,
                                    std::vector<uint8_t>& out_storage);

    // Executes the 3-pass pipeline from a GL texture (GL_TEXTURE_2D or GL_TEXTURE_EXTERNAL_OES)
    // into the currently bound framebuffer (e.g., for preview or test targets).
    bool ProcessTextureToCurrentFbo(GLuint input_tex,
                                    GLenum input_target,
                                    uint32_t src_width,
                                    uint32_t src_height,
                                    const Gles3RenderParams& params,
                                    uint32_t dst_width,
                                    uint32_t dst_height,
                                    float uv_scale_x = 1.0f,
                                    float uv_scale_y = 1.0f,
                                    uint32_t rotation_degrees = 0,
                                    Gles3RenderDiagnostics* out_diag = nullptr);

    bool ExportRetirementSyncToken(lk_native_sync_token* out_token);

    void ResetTemporalState() noexcept;
    void ReleaseResources() noexcept;
    [[nodiscard]] Gles3RendererStats GetStats() const noexcept;

private:
    struct Impl;
    Gles3EffectRenderer() = default;

    bool Initialize(const Gles3RendererOptions& options);
    bool EnsureShaders();
    bool EnsurePassTargets(uint32_t width,
                           uint32_t height,
                           bool need_kawase,
                           bool need_pingpong,
                           bool need_lowfreq);
    bool UploadCpuFrameToRgbaTexture(const cohavora_video_cpu_frame_v1& in_frame,
                                     GLuint& out_tex);
    bool ExecutePipelineToFbo(GLuint input_tex,
                              GLenum input_target,
                              uint32_t src_width,
                              uint32_t src_height,
                              uint32_t dst_width,
                              uint32_t dst_height,
                              float uv_scale_x,
                              float uv_scale_y,
                              uint32_t rotation_degrees,
                              GLuint final_fbo,
                              const Gles3RenderParams& params,
                              Gles3RenderDiagnostics* out_diag);

    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLContext context_ = EGL_NO_CONTEXT;
    EGLSurface surface_ = EGL_NO_SURFACE;
    bool owns_context_ = false;
    bool owns_surface_ = false;
    bool restore_prev_context_ = false;
    bool supports_external_essl3_ = false;
    uint32_t max_pool_slots_ = kGles3MaxPoolSlots;

    std::unique_ptr<IGles3SurfaceBridge> bridge_;
    std::unique_ptr<Impl> impl_;
};

} // namespace cohavora::plugin
