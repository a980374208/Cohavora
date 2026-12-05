// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "native_frame_painter.h"
#include "render/native_video_frame_contract.h"

#include <android/hardware_buffer.h>
#include <GLES2/gl2ext.h>
#include <fcntl.h>

#ifndef EGL_SYNC_STATUS_KHR
#define EGL_SYNC_STATUS_KHR 0x30F1
#endif
#ifndef EGL_SIGNALED_KHR
#define EGL_SIGNALED_KHR 0x30F2
#endif

namespace livekit::android {
namespace {

template<typename T>
T Load(const char* name) {
    return reinterpret_cast<T>(eglGetProcAddress(name));
}

GLuint Compile(GLenum kind, const char* source) {
    const GLuint shader = glCreateShader(kind);
    if (!shader) return 0;
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint compiled = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (!compiled) {
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint CreateProgram() {
    static constexpr const char* kVertex = R"(
        attribute vec2 position;
        uniform vec2 uv_scale;
        varying vec2 uv;
        void main() { gl_Position = vec4(position, 0.0, 1.0); uv = vec2(position.x * 0.5 + 0.5, 0.5 - position.y * 0.5) * uv_scale; }
    )";
    static constexpr const char* kFragment = R"(
        #extension GL_OES_EGL_image_external : require
        precision mediump float;
        uniform samplerExternalOES frame;
        varying vec2 uv;
        void main() { gl_FragColor = texture2D(frame, uv); }
    )";
    const auto vertex = Compile(GL_VERTEX_SHADER, kVertex);
    const auto fragment = Compile(GL_FRAGMENT_SHADER, kFragment);
    GLuint program = 0;
    if (vertex && fragment) {
        program = glCreateProgram();
        if (program) {
            glAttachShader(program, vertex);
            glAttachShader(program, fragment);
            glLinkProgram(program);
            GLint linked = 0;
            glGetProgramiv(program, GL_LINK_STATUS, &linked);
            if (!linked) {
                glDeleteProgram(program);
                program = 0;
            }
        }
    }
    if (vertex) glDeleteShader(vertex);
    if (fragment) glDeleteShader(fragment);
    return program;
}

} // namespace

std::unique_ptr<NativeFramePainter> NativeFramePainter::Create(EGLDisplay display) {
    if (display == EGL_NO_DISPLAY || eglGetCurrentContext() == EGL_NO_CONTEXT) return {};
    auto out = std::unique_ptr<NativeFramePainter>(new NativeFramePainter(display));
    out->native_client_buffer_ = Load<PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC>("eglGetNativeClientBufferANDROID");
    out->create_image_ = Load<PFNEGLCREATEIMAGEKHRPROC>("eglCreateImageKHR");
    out->destroy_image_ = Load<PFNEGLDESTROYIMAGEKHRPROC>("eglDestroyImageKHR");
    out->create_sync_ = Load<PFNEGLCREATESYNCKHRPROC>("eglCreateSyncKHR");
    out->destroy_sync_ = Load<PFNEGLDESTROYSYNCKHRPROC>("eglDestroySyncKHR");
    out->wait_sync_ = Load<PFNEGLWAITSYNCKHRPROC>("eglWaitSyncKHR");
    out->dup_fence_ = Load<PFNEGLDUPNATIVEFENCEFDANDROIDPROC>("eglDupNativeFenceFDANDROID");
    out->get_sync_attrib_ = Load<FnGetSyncAttribKhr>("eglGetSyncAttribKHR");
    if (!out->native_client_buffer_ || !out->create_image_ || !out->destroy_image_ ||
        !out->create_sync_ || !out->destroy_sync_ || !out->wait_sync_ || !out->dup_fence_) return {};
    out->program_ = CreateProgram();
    if (!out->program_) return {};
    out->position_ = glGetAttribLocation(out->program_, "position");
    out->uv_scale_ = glGetUniformLocation(out->program_, "uv_scale");
    if (out->position_ < 0 || out->uv_scale_ < 0) return {};
    return out;
}

NativeFramePainter::~NativeFramePainter() { if (program_) glDeleteProgram(program_); }

bool NativeFramePainter::Draw(const lk_native_frame_descriptor& frame, int width, int height) {
    if (width <= 0 || height <= 0 || !render::ValidateNativeFrameDescriptor(frame) ||
        frame.frame_kind != LK_NATIVE_FRAME_ANDROID_AHARDWAREBUFFER) return false;
    if (frame.ready_sync.sync_kind == LK_NATIVE_SYNC_POSIX_SYNC_FD) {
        SyncFd borrowed(fcntl(frame.ready_sync.fd, F_DUPFD_CLOEXEC, 0));
        if (borrowed.get() < 0) return false;
        const EGLint attributes[] = {EGL_SYNC_NATIVE_FENCE_FD_ANDROID, borrowed.get(), EGL_NONE};
        const auto wait = create_sync_(display_, EGL_SYNC_NATIVE_FENCE_ANDROID, attributes);
        if (wait == EGL_NO_SYNC_KHR) return false;
        borrowed.take(); // EGL owns the duplicate after successful creation.
        const bool queued = wait_sync_(display_, wait, 0) == EGL_TRUE;
        destroy_sync_(display_, wait);
        if (!queued) return false;
    } else if (frame.ready_sync.sync_kind != LK_NATIVE_SYNC_NONE) return false;

    const auto image_target = Load<PFNGLEGLIMAGETARGETTEXTURE2DOESPROC>("glEGLImageTargetTexture2DOES");
    if (!image_target) return false;
    auto* hardware_buffer = reinterpret_cast<AHardwareBuffer*>(frame.native_handle);
    const auto client = native_client_buffer_(hardware_buffer);
    if (!client) return false;
    const EGLint image_attrs[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};
    const auto image = create_image_(display_, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID,
                                     client, image_attrs);
    if (image == EGL_NO_IMAGE_KHR) return false;

    GLuint texture = 0;
    glGenTextures(1, &texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_EXTERNAL_OES, texture);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    image_target(GL_TEXTURE_EXTERNAL_OES, image);
    float uv_scale_x = 1.0f;
    float uv_scale_y = 1.0f;
    if (__builtin_available(android 26, *)) {
        AHardwareBuffer_Desc buf_desc{};
        AHardwareBuffer_describe(hardware_buffer, &buf_desc);
        if (buf_desc.width > 0 && frame.width > 0 && frame.width < buf_desc.width) {
            uv_scale_x = frame.width > 1
                ? (static_cast<float>(frame.width) - 0.5f) / static_cast<float>(buf_desc.width)
                : static_cast<float>(frame.width) / static_cast<float>(buf_desc.width);
        }
        if (buf_desc.height > 0 && frame.height > 0 && frame.height < buf_desc.height) {
            uv_scale_y = frame.height > 1
                ? (static_cast<float>(frame.height) - 0.5f) / static_cast<float>(buf_desc.height)
                : static_cast<float>(frame.height) / static_cast<float>(buf_desc.height);
        }
    }
    bool ok = glGetError() == GL_NO_ERROR;
    if (ok) {
        static constexpr GLfloat vertices[] = {-1, -1, 1, -1, -1, 1, 1, 1};
        glViewport(0, 0, width, height);
        glUseProgram(program_);
        glUniform2f(uv_scale_, uv_scale_x, uv_scale_y);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glVertexAttribPointer(position_, 2, GL_FLOAT, GL_FALSE, 0, vertices);
        glEnableVertexAttribArray(position_);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDisableVertexAttribArray(position_);
        ok = glGetError() == GL_NO_ERROR;
    }
    glDeleteTextures(1, &texture);
    destroy_image_(display_, image);
    if (!ok) {
        glFinish();
        ++completed_on_cpu_;
    }
    return ok;
}

SyncFd NativeFramePainter::ExportRetirementFence() {
    const EGLint attributes[] = {EGL_NONE};
    const auto sync = create_sync_(display_, EGL_SYNC_NATIVE_FENCE_ANDROID, attributes);
    bool already_signaled = false;
    if (sync != EGL_NO_SYNC_KHR) {
        glFlush();
        SyncFd result(dup_fence_(display_, sync));
        if (result.get() < 0 && get_sync_attrib_) {
            EGLint sync_status = 0;
            if (get_sync_attrib_(display_, sync, EGL_SYNC_STATUS_KHR, &sync_status) == EGL_TRUE &&
                sync_status == EGL_SIGNALED_KHR) {
                already_signaled = true;
            }
        }
        destroy_sync_(display_, sync);
        if (result.get() >= 0 || already_signaled) return result;
    }
    glFinish();
    ++completed_on_cpu_;
    return SyncFd{};
}

} // namespace livekit::android
