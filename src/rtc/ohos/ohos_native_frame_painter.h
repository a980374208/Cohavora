// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "kernel_c/cohavora_kernel_c.h"
#include "ohos_native_image_reader.h"
#include "render/api/render_native_frame_contract.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

typedef struct NativeWindowBuffer OHNativeWindowBuffer;

namespace livekit::ohos {

// The renderer and encoder share the process default display, with separate contexts.
EGLDisplay AcquireOhosEglDisplay();
void ReleaseOhosEglDisplay(EGLDisplay display);

// Dual-path GLES2 video frame painter for a single host-owned EGL context/thread:
// (a) Hardware zero-copy path for LK_NATIVE_FRAME_OHOS_NATIVEBUFFER via EGLImageKHR + GL_TEXTURE_EXTERNAL_OES;
// (b) CPU I420 / NV12 / RGBA / BGRA path uploaded via glTexSubImage2D on the GLES2 thread (zero NAPI pixel copies).
class OhosNativeFramePainter {
public:
    static std::unique_ptr<OhosNativeFramePainter> Create(EGLDisplay display);
    ~OhosNativeFramePainter();

    OhosNativeFramePainter(const OhosNativeFramePainter&) = delete;
    OhosNativeFramePainter& operator=(const OhosNativeFramePainter&) = delete;

    // Draws a cohavora_video_frame_view (choosing hardware native path if present, otherwise CPU planar/packed path).
    bool DrawFrameView(const cohavora_video_frame_view& view,
                       int viewport_width,
                       int viewport_height,
                       bool mirror_horizontal = false,
                       bool fit_contain = true);

    bool DrawNativeDescriptor(const lk_native_frame_descriptor& frame,
                              int viewport_width,
                              int viewport_height,
                              bool mirror_horizontal = false,
                              bool fit_contain = true);

    bool DrawCpuView(const cohavora_video_frame_view& view,
                     int viewport_width,
                     int viewport_height,
                     bool mirror_horizontal = false,
                     bool fit_contain = true);

    // Exports an EGL native fence covering submitted GPU draw calls.
    SyncFd ExportRetirementFence();

    // Releases temporary stride-unpack CPU staging buffer capacity when stream stops.
    void ReleaseScratchBuffers();

    uint64_t completed_on_cpu() const noexcept { return completed_on_cpu_; }
    uint64_t hw_frames_drawn() const noexcept { return hw_frames_drawn_; }
    uint64_t cpu_frames_drawn() const noexcept { return cpu_frames_drawn_; }
    bool is_emulator_dgles() const noexcept { return is_emulator_dgles_; }

private:
    explicit OhosNativeFramePainter(EGLDisplay display) : display_(display) {}
    bool EnsureI420Program();
    bool EnsureNv12Program();
    bool EnsureRgbaProgram();
    void EnsureCpuTextureStorage(int tex_index, int w, int h, GLenum internal_fmt, GLenum fmt);
    bool UploadPlane2D(int tex_index, const uint8_t* data, uint32_t stride_bytes,
                       int width_px, int height_px, int bytes_per_pixel,
                       GLenum internal_fmt, GLenum fmt);
    void ComputeGeometry(int src_w, int src_h, int dst_w, int dst_h,
                         uint32_t rotation_deg, bool mirror, bool fit_contain,
                         float out_pos[8], float out_uv[8]) const;

    struct EglImageCacheEntry {
        uint64_t allocation_id = 0;
        OH_NativeBuffer* nb = nullptr;
        OHNativeWindowBuffer* nw_buf = nullptr;
        EGLImageKHR image = EGL_NO_IMAGE_KHR;
        uint64_t last_used_seq = 0;
    };

    void DestroyEglImageEntry(EglImageCacheEntry& entry);
    void ClearEglImageCache();

    struct CpuTextureBucket {
        GLuint tex = 0;
        int w = 0;
        int h = 0;
        GLenum internal_fmt = 0;
        uint64_t last_used_seq = 0;
    };

    static constexpr size_t kMaxEglImageCache = 8;
    static constexpr size_t kMaxCpuTexBuckets = 4;

    EGLDisplay display_ = EGL_NO_DISPLAY;
    bool is_gles3_ = false;
    bool is_emulator_dgles_ = false;

    GLuint oes_program_ = 0;
    GLuint oes_texture_ = 0;
    EGLImageKHR last_oes_image_ = EGL_NO_IMAGE_KHR;
    GLint oes_pos_ = -1;
    GLint oes_tex_coord_ = -1;
    GLint oes_tex_uniform_ = -1;

    GLuint i420_program_ = 0;
    GLint i420_pos_ = -1;
    GLint i420_tex_coord_ = -1;
    GLint i420_y_uniform_ = -1;
    GLint i420_u_uniform_ = -1;
    GLint i420_v_uniform_ = -1;
    GLint i420_bt709_uniform_ = -1;
    GLint i420_full_range_uniform_ = -1;

    GLuint nv12_program_ = 0;
    GLint nv12_pos_ = -1;
    GLint nv12_tex_coord_ = -1;
    GLint nv12_y_uniform_ = -1;
    GLint nv12_uv_uniform_ = -1;
    GLint nv12_bt709_uniform_ = -1;
    GLint nv12_full_range_uniform_ = -1;

    GLuint rgba_program_ = 0;
    GLint rgba_pos_ = -1;
    GLint rgba_tex_coord_ = -1;
    GLint rgba_tex_uniform_ = -1;
    GLint rgba_swap_rb_uniform_ = -1;

    CpuTextureBucket cpu_tex_buckets_[3][kMaxCpuTexBuckets]{};
    uint64_t cpu_tex_use_seq_ = 0;

    // Lazily allocated ONLY when source stride != packed row bytes (GLES2 fallback).
    std::vector<uint8_t> unpack_scratch_;
    std::vector<EglImageCacheEntry> egl_image_cache_;
    uint64_t egl_image_use_seq_ = 0;

    PFNEGLCREATEIMAGEKHRPROC create_image_ = nullptr;
    PFNEGLDESTROYIMAGEKHRPROC destroy_image_ = nullptr;
    PFNEGLCREATESYNCKHRPROC create_sync_ = nullptr;
    PFNEGLDESTROYSYNCKHRPROC destroy_sync_ = nullptr;
    PFNEGLWAITSYNCKHRPROC wait_sync_ = nullptr;
    PFNEGLDUPNATIVEFENCEFDANDROIDPROC dup_fence_ = nullptr;
    using FnGetSyncAttribKhr = EGLBoolean(EGLAPIENTRYP)(EGLDisplay, EGLSyncKHR, EGLint, EGLint*);
    FnGetSyncAttribKhr get_sync_attrib_ = nullptr;
    using FnEglImageTargetTex2D = void(GL_APIENTRYP)(GLenum, GLeglImageOES);
    FnEglImageTargetTex2D image_target_tex2d_ = nullptr;
    using FnGetNativeClientBufferOhos = EGLClientBuffer(EGLAPIENTRYP)(const struct OH_NativeBuffer*);
    FnGetNativeClientBufferOhos native_client_buffer_ohos_ = nullptr;

    uint64_t completed_on_cpu_ = 0;
    uint64_t hw_frames_drawn_ = 0;
    uint64_t cpu_frames_drawn_ = 0;
};

} // namespace livekit::ohos
