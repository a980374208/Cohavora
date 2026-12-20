// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "native_image_reader.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <array>
#include <cstdint>
#include <memory>

struct AHardwareBuffer;

namespace livekit::android {

// Draws an opaque decoder/capture AHardwareBuffer into the current GLES2
// framebuffer. EGL context and surfaces are host-owned, and all calls
// (including destruction) belong to the same GLES context and render thread.
class NativeFramePainter {
public:
    static std::unique_ptr<NativeFramePainter> Create(EGLDisplay display);
    ~NativeFramePainter();
    bool Draw(const lk_native_frame_descriptor& frame, int output_width, int output_height);
    // Finish a sequence of Draw calls before releasing their input buffers.
    // If fence export fails, the exceptional path drains GL before returning.
    SyncFd ExportRetirementFence();
    uint64_t completed_on_cpu() const noexcept { return completed_on_cpu_; }

private:
    explicit NativeFramePainter(EGLDisplay display) : display_(display) {}
    struct CachedImage {
        AHardwareBuffer* buffer = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
        EGLImageKHR image = EGL_NO_IMAGE_KHR;
        uint64_t last_used = 0;
    };
    static constexpr size_t kImageCacheCapacity = 12;
    EGLImageKHR AcquireOrCreateImage(AHardwareBuffer* buffer, uint32_t width, uint32_t height, bool& cached);
    void ClearImageCache();

    EGLDisplay display_;
    GLuint program_ = 0;
    GLuint oes_texture_ = 0;
    GLint position_ = -1;
    GLint uv_scale_ = -1;
    PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC native_client_buffer_ = nullptr;
    PFNEGLCREATEIMAGEKHRPROC create_image_ = nullptr;
    PFNEGLDESTROYIMAGEKHRPROC destroy_image_ = nullptr;
    PFNEGLCREATESYNCKHRPROC create_sync_ = nullptr;
    PFNEGLDESTROYSYNCKHRPROC destroy_sync_ = nullptr;
    PFNEGLWAITSYNCKHRPROC wait_sync_ = nullptr;
    PFNEGLDUPNATIVEFENCEFDANDROIDPROC dup_fence_ = nullptr;
    PFNGLEGLIMAGETARGETTEXTURE2DOESPROC image_target_ = nullptr;
    using FnGetSyncAttribKhr = EGLBoolean(EGLAPIENTRYP)(EGLDisplay, EGLSyncKHR, EGLint, EGLint*);
    FnGetSyncAttribKhr get_sync_attrib_ = nullptr;
    using FnAhbRef = void (*)(AHardwareBuffer*);
    FnAhbRef ahb_acquire_ = nullptr;
    FnAhbRef ahb_release_ = nullptr;
    std::array<CachedImage, kImageCacheCapacity> image_cache_{};
    uint64_t lru_clock_ = 0;
    uint64_t completed_on_cpu_ = 0;
};

} // namespace livekit::android
