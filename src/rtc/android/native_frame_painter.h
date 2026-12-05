// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "native_image_reader.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <memory>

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
    EGLDisplay display_;
    GLuint program_ = 0;
    GLint position_ = -1;
    GLint uv_scale_ = -1;
    PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC native_client_buffer_ = nullptr;
    PFNEGLCREATEIMAGEKHRPROC create_image_ = nullptr;
    PFNEGLDESTROYIMAGEKHRPROC destroy_image_ = nullptr;
    PFNEGLCREATESYNCKHRPROC create_sync_ = nullptr;
    PFNEGLDESTROYSYNCKHRPROC destroy_sync_ = nullptr;
    PFNEGLWAITSYNCKHRPROC wait_sync_ = nullptr;
    PFNEGLDUPNATIVEFENCEFDANDROIDPROC dup_fence_ = nullptr;
    using FnGetSyncAttribKhr = EGLBoolean(EGLAPIENTRYP)(EGLDisplay, EGLSyncKHR, EGLint, EGLint*);
    FnGetSyncAttribKhr get_sync_attrib_ = nullptr;
    uint64_t completed_on_cpu_ = 0;
};

} // namespace livekit::android
