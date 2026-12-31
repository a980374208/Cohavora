// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/gpu/gl_desktop_effect_renderer.h"
#include "src/plugin/video/video_effect_pipeline.h"

#if !defined(_WIN32)
#include <dlfcn.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace cohavora::plugin {

namespace {

// -----------------------------------------------------------------------------
// Minimal Self-Contained EGL & OpenGL/GLES3 Type & Constant Definitions
// (Zero compile-time X11 / Wayland / EGL / GL header or library dependencies)
// -----------------------------------------------------------------------------
using EGLBoolean = unsigned int;
using EGLint = int32_t;
using EGLenum = unsigned int;
using EGLDisplay = void*;
using EGLConfig = void*;
using EGLContext = void*;
using EGLSurface = void*;
using EGLClientBuffer = void*;
using EGLImageKHR = void*;
using EGLSyncKHR = void*;
using EGLDeviceEXT = void*;
using EGLNativeDisplayType = void*;
using EGLTimeKHR = uint64_t;

constexpr EGLBoolean kEglTrue = 1;
constexpr EGLint kEglNone = 0x3038;
constexpr EGLint kEglDontCare = -1;
constexpr EGLDisplay kEglNoDisplay = nullptr;
constexpr EGLContext kEglNoContext = nullptr;
constexpr EGLSurface kEglNoSurface = nullptr;
constexpr EGLConfig kEglNoConfigKhr = nullptr;
constexpr EGLImageKHR kEglNoImageKhr = nullptr;
constexpr EGLSyncKHR kEglNoSyncKhr = nullptr;

constexpr EGLint kEglSuccess = 0x3000;
constexpr EGLint kEglContextLost = 0x300E;
constexpr EGLint kEglExtensions = 0x3055;
constexpr EGLint kEglSurfaceType = 0x3033;
constexpr EGLint kEglPbufferBit = 0x0001;
constexpr EGLint kEglRenderableType = 0x3040;
constexpr EGLint kEglOpenglEs2Bit = 0x0004;
constexpr EGLint kEglOpenglBit = 0x0008;
constexpr EGLint kEglOpenglEs3Bit = 0x0040;
constexpr EGLint kEglRedSize = 0x3024;
constexpr EGLint kEglGreenSize = 0x3023;
constexpr EGLint kEglBlueSize = 0x3022;
constexpr EGLint kEglAlphaSize = 0x3021;
constexpr EGLint kEglWidth = 0x3057;
constexpr EGLint kEglHeight = 0x3056;
constexpr EGLenum kEglOpenglEsApi = 0x30A0;
constexpr EGLenum kEglOpenglApi = 0x30A2;
constexpr EGLint kEglContextClientVersion = 0x3098;
constexpr EGLint kEglContextMajorVersion = 0x3098;
constexpr EGLint kEglContextMinorVersion = 0x30FB;
constexpr EGLint kEglContextOpenglProfileMask = 0x30FD;
constexpr EGLint kEglContextOpenglCoreProfileBit = 0x00000001;

constexpr EGLenum kEglPlatformSurfacelessMesa = 0x31DD;
constexpr EGLenum kEglPlatformDeviceExt = 0x313F;

constexpr EGLenum kEglGlTexture2dKhr = 0x30B1;
constexpr EGLenum kEglLinuxDmaBufExt = 0x3270;
constexpr EGLint kEglLinuxDrmFourccExt = 0x3271;
constexpr EGLint kEglDmaBufPlane0FdExt = 0x3272;
constexpr EGLint kEglDmaBufPlane0OffsetExt = 0x3273;
constexpr EGLint kEglDmaBufPlane0PitchExt = 0x3274;
constexpr EGLint kEglDmaBufPlane0ModifierLoExt = 0x3443;
constexpr EGLint kEglDmaBufPlane0ModifierHiExt = 0x3444;

constexpr EGLenum kEglSyncFenceKhr = 0x30F9;
constexpr EGLenum kEglSyncNativeFenceAndroid = 0x3144;
constexpr EGLint kEglSyncNativeFenceFdAndroid = 0x3145;
constexpr EGLint kEglNoNativeFenceFdAndroid = -1;

constexpr uint32_t kDrmFormatAbgr8888 = 0x34324241u; // 'AB24' (RGBA8 little-endian)

using GLenum = unsigned int;
using GLuint = unsigned int;
using GLint = int;
using GLsizei = int;
using GLboolean = unsigned char;
using GLsizeiptr = ptrdiff_t;
using GLintptr = ptrdiff_t;
using GLbitfield = unsigned int;
using GLuint64 = uint64_t;
using GLsync = void*;

constexpr uint32_t kGlAsyncInferWidth = 640u;
constexpr uint32_t kGlAsyncInferHeight = 360u;
constexpr GLsizeiptr kGlAsyncInferBytes =
    static_cast<GLsizeiptr>(size_t{kGlAsyncInferWidth} * kGlAsyncInferHeight * 4u);

constexpr GLenum kGlNoError = 0;
constexpr GLenum kGlContextLost = 0x0507;
constexpr GLenum kGlVersion = 0x1F02;
constexpr GLenum kGlExtensions = 0x1F03;
constexpr GLenum kGlNumExtensions = 0x821D;
constexpr GLenum kGlMajorVersion = 0x821B;
constexpr GLenum kGlMinorVersion = 0x821C;
constexpr GLenum kGlTexture2d = 0x0DE1;
constexpr GLenum kGlTextureExternalOes = 0x8D65;
constexpr GLenum kGlTexture0 = 0x84C0;
constexpr GLenum kGlTextureMinFilter = 0x2801;
constexpr GLenum kGlTextureMagFilter = 0x2800;
constexpr GLenum kGlTextureWrapS = 0x2802;
constexpr GLenum kGlTextureWrapT = 0x2803;
constexpr GLint kGlLinear = 0x2601;
constexpr GLint kGlClampToEdge = 0x812F;
constexpr GLint kGlR8 = 0x8229;
constexpr GLint kGlRg8 = 0x822B;
constexpr GLint kGlRgba8 = 0x8058;
constexpr GLenum kGlRed = 0x1903;
constexpr GLenum kGlRg = 0x8227;
constexpr GLenum kGlRgba = 0x1908;
constexpr GLenum kGlUnsignedByte = 0x1401;
constexpr GLenum kGlUnsignedShort = 0x1403;
constexpr GLenum kGlFloat = 0x1406;
constexpr GLenum kGlUnpackAlignment = 0x0CF5;
constexpr GLenum kGlUnpackRowLength = 0x0CF2;
constexpr GLenum kGlPackAlignment = 0x0D05;
constexpr GLenum kGlPackRowLength = 0x0D02;
constexpr GLenum kGlVertexShader = 0x8B31;
constexpr GLenum kGlFragmentShader = 0x8B30;
constexpr GLenum kGlCompileStatus = 0x8B81;
constexpr GLenum kGlLinkStatus = 0x8B82;
constexpr GLenum kGlInfoLogLength = 0x8B84;
constexpr GLenum kGlFramebuffer = 0x8D40;
constexpr GLenum kGlReadFramebuffer = 0x8CA8;
constexpr GLenum kGlColorAttachment0 = 0x8CE0;
constexpr GLenum kGlColorAttachment1 = 0x8CE1;
constexpr GLenum kGlFramebufferComplete = 0x8CD5;
constexpr GLenum kGlArrayBuffer = 0x8892;
constexpr GLenum kGlElementArrayBuffer = 0x8893;
constexpr GLenum kGlPixelPackBuffer = 0x88EB;
constexpr GLenum kGlStaticDraw = 0x88E4;
constexpr GLenum kGlDynamicDraw = 0x88E8;
constexpr GLenum kGlStreamRead = 0x88E1;
constexpr GLbitfield kGlMapReadBit = 0x0001;
constexpr GLenum kGlSyncGpuCommandsComplete = 0x9117;
constexpr GLenum kGlAlreadySignaled = 0x911A;
constexpr GLenum kGlConditionSatisfied = 0x911C;
constexpr GLenum kGlTriangles = 0x0004;
constexpr GLenum kGlBlend = 0x0BE2;
constexpr GLenum kGlDepthTest = 0x0B71;
constexpr GLenum kGlStencilTest = 0x0B90;
constexpr GLenum kGlCullFace = 0x0B44;
constexpr GLenum kGlScissorTest = 0x0C11;

struct EglDispatch {
    void* lib_egl = nullptr;

    EGLint (*eglGetError)() = nullptr;
    const char* (*eglQueryString)(EGLDisplay, EGLint) = nullptr;
    void* (*eglGetProcAddress)(const char*) = nullptr;
    EGLDisplay (*eglGetDisplay)(EGLNativeDisplayType) = nullptr;
    EGLDisplay (*eglGetPlatformDisplay)(EGLenum, void*, const intptr_t*) = nullptr;
    EGLDisplay (*eglGetPlatformDisplayEXT)(EGLenum, void*, const EGLint*) = nullptr;
    EGLBoolean (*eglQueryDevicesEXT)(EGLint, EGLDeviceEXT*, EGLint*) = nullptr;
    EGLBoolean (*eglInitialize)(EGLDisplay, EGLint*, EGLint*) = nullptr;
    EGLBoolean (*eglBindAPI)(EGLenum) = nullptr;
    EGLBoolean (*eglChooseConfig)(EGLDisplay, const EGLint*, EGLConfig*, EGLint, EGLint*) = nullptr;
    EGLContext (*eglCreateContext)(EGLDisplay, EGLConfig, EGLContext, const EGLint*) = nullptr;
    EGLBoolean (*eglDestroyContext)(EGLDisplay, EGLContext) = nullptr;
    EGLSurface (*eglCreatePbufferSurface)(EGLDisplay, EGLConfig, const EGLint*) = nullptr;
    EGLBoolean (*eglDestroySurface)(EGLDisplay, EGLSurface) = nullptr;
    EGLBoolean (*eglMakeCurrent)(EGLDisplay, EGLSurface, EGLSurface, EGLContext) = nullptr;
    EGLDisplay (*eglGetCurrentDisplay)() = nullptr;
    EGLSurface (*eglGetCurrentSurface)(EGLint) = nullptr;
    EGLContext (*eglGetCurrentContext)() = nullptr;

    // Optional zero-copy DMA-BUF / Sync extensions
    EGLImageKHR (*eglCreateImageKHR)(EGLDisplay, EGLContext, EGLenum, EGLClientBuffer, const EGLint*) = nullptr;
    EGLBoolean (*eglDestroyImageKHR)(EGLDisplay, EGLImageKHR) = nullptr;
    EGLBoolean (*eglExportDMABUFImageQueryMESA)(EGLDisplay, EGLImageKHR, int*, int*, uint64_t*) = nullptr;
    EGLBoolean (*eglExportDMABUFImageMESA)(EGLDisplay, EGLImageKHR, int*, EGLint*, EGLint*) = nullptr;
    EGLSyncKHR (*eglCreateSyncKHR)(EGLDisplay, EGLenum, const EGLint*) = nullptr;
    EGLBoolean (*eglDestroySyncKHR)(EGLDisplay, EGLSyncKHR) = nullptr;
    EGLint (*eglWaitSyncKHR)(EGLDisplay, EGLSyncKHR, EGLint) = nullptr;
    EGLint (*eglClientWaitSyncKHR)(EGLDisplay, EGLSyncKHR, EGLint, EGLTimeKHR) = nullptr;
    EGLint (*eglDupNativeFenceFDANDROID)(EGLDisplay, EGLSyncKHR) = nullptr;

    bool Load() noexcept {
#if defined(_WIN32)
        return false;
#else
        if (!lib_egl) {
            lib_egl = dlopen("libEGL.so.1", RTLD_LAZY | RTLD_LOCAL);
            if (!lib_egl) {
                lib_egl = dlopen("libEGL.so", RTLD_LAZY | RTLD_LOCAL);
            }
            if (!lib_egl) {
                return false;
            }
        }
        auto load_core = [&](auto& fn, const char* name) -> bool {
            fn = reinterpret_cast<std::decay_t<decltype(fn)>>(dlsym(lib_egl, name));
            return fn != nullptr;
        };
        if (!load_core(eglGetError, "eglGetError") ||
            !load_core(eglQueryString, "eglQueryString") ||
            !load_core(eglGetProcAddress, "eglGetProcAddress") ||
            !load_core(eglGetDisplay, "eglGetDisplay") ||
            !load_core(eglInitialize, "eglInitialize") ||
            !load_core(eglBindAPI, "eglBindAPI") ||
            !load_core(eglChooseConfig, "eglChooseConfig") ||
            !load_core(eglCreateContext, "eglCreateContext") ||
            !load_core(eglDestroyContext, "eglDestroyContext") ||
            !load_core(eglCreatePbufferSurface, "eglCreatePbufferSurface") ||
            !load_core(eglDestroySurface, "eglDestroySurface") ||
            !load_core(eglMakeCurrent, "eglMakeCurrent") ||
            !load_core(eglGetCurrentDisplay, "eglGetCurrentDisplay") ||
            !load_core(eglGetCurrentSurface, "eglGetCurrentSurface") ||
            !load_core(eglGetCurrentContext, "eglGetCurrentContext")) {
            return false;
        }

        auto load_opt = [&](auto& fn, const char* name) {
            void* sym = eglGetProcAddress ? eglGetProcAddress(name) : nullptr;
            if (!sym) {
                sym = dlsym(lib_egl, name);
            }
            fn = reinterpret_cast<std::decay_t<decltype(fn)>>(sym);
        };
        load_opt(eglGetPlatformDisplay, "eglGetPlatformDisplay");
        load_opt(eglGetPlatformDisplayEXT, "eglGetPlatformDisplayEXT");
        load_opt(eglQueryDevicesEXT, "eglQueryDevicesEXT");
        load_opt(eglCreateImageKHR, "eglCreateImageKHR");
        load_opt(eglDestroyImageKHR, "eglDestroyImageKHR");
        load_opt(eglExportDMABUFImageQueryMESA, "eglExportDMABUFImageQueryMESA");
        load_opt(eglExportDMABUFImageMESA, "eglExportDMABUFImageMESA");
        load_opt(eglCreateSyncKHR, "eglCreateSyncKHR");
        load_opt(eglDestroySyncKHR, "eglDestroySyncKHR");
        load_opt(eglWaitSyncKHR, "eglWaitSyncKHR");
        load_opt(eglClientWaitSyncKHR, "eglClientWaitSyncKHR");
        load_opt(eglDupNativeFenceFDANDROID, "eglDupNativeFenceFDANDROID");
        return true;
#endif
    }

    void Unload() noexcept {
#if !defined(_WIN32)
        if (lib_egl) {
            dlclose(lib_egl);
            lib_egl = nullptr;
        }
#endif
        *this = EglDispatch{};
    }
};

struct GlDispatch {
    void* lib_gl = nullptr;

    const unsigned char* (*GetString)(GLenum) = nullptr;
    const unsigned char* (*GetStringi)(GLenum, GLuint) = nullptr;
    void (*GetIntegerv)(GLenum, GLint*) = nullptr;
    GLenum (*GetError)() = nullptr;
    void (*Disable)(GLenum) = nullptr;
    void (*Viewport)(GLint, GLint, GLsizei, GLsizei) = nullptr;
    void (*PixelStorei)(GLenum, GLint) = nullptr;
    void (*ActiveTexture)(GLenum) = nullptr;
    void (*GenTextures)(GLsizei, GLuint*) = nullptr;
    void (*DeleteTextures)(GLsizei, const GLuint*) = nullptr;
    void (*BindTexture)(GLenum, GLuint) = nullptr;
    void (*TexParameteri)(GLenum, GLenum, GLint) = nullptr;
    void (*TexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*) = nullptr;
    void (*TexSubImage2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*) = nullptr;
    void (*GenFramebuffers)(GLsizei, GLuint*) = nullptr;
    void (*DeleteFramebuffers)(GLsizei, const GLuint*) = nullptr;
    void (*BindFramebuffer)(GLenum, GLuint) = nullptr;
    void (*FramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint) = nullptr;
    GLenum (*CheckFramebufferStatus)(GLenum) = nullptr;
    void (*DrawBuffers)(GLsizei, const GLenum*) = nullptr;
    GLuint (*CreateShader)(GLenum) = nullptr;
    void (*DeleteShader)(GLuint) = nullptr;
    void (*ShaderSource)(GLuint, GLsizei, const char* const*, const GLint*) = nullptr;
    void (*CompileShader)(GLuint) = nullptr;
    void (*GetShaderiv)(GLuint, GLenum, GLint*) = nullptr;
    void (*GetShaderInfoLog)(GLuint, GLsizei, GLsizei*, char*) = nullptr;
    GLuint (*CreateProgram)() = nullptr;
    void (*DeleteProgram)(GLuint) = nullptr;
    void (*AttachShader)(GLuint, GLuint) = nullptr;
    void (*LinkProgram)(GLuint) = nullptr;
    void (*GetProgramiv)(GLuint, GLenum, GLint*) = nullptr;
    void (*GetProgramInfoLog)(GLuint, GLsizei, GLsizei*, char*) = nullptr;
    void (*UseProgram)(GLuint) = nullptr;
    GLint (*GetUniformLocation)(GLuint, const char*) = nullptr;
    void (*Uniform1i)(GLint, GLint) = nullptr;
    void (*Uniform1f)(GLint, float) = nullptr;
    void (*Uniform2f)(GLint, float, float) = nullptr;
    void (*Uniform4f)(GLint, float, float, float, float) = nullptr;
    void (*Uniform4fv)(GLint, GLsizei, const float*) = nullptr;
    void (*GenVertexArrays)(GLsizei, GLuint*) = nullptr;
    void (*DeleteVertexArrays)(GLsizei, const GLuint*) = nullptr;
    void (*BindVertexArray)(GLuint) = nullptr;
    void (*GenBuffers)(GLsizei, GLuint*) = nullptr;
    void (*DeleteBuffers)(GLsizei, const GLuint*) = nullptr;
    void (*BindBuffer)(GLenum, GLuint) = nullptr;
    void (*BufferData)(GLenum, GLsizeiptr, const void*, GLenum) = nullptr;
    void (*BufferSubData)(GLenum, GLintptr, GLsizeiptr, const void*) = nullptr;
    void (*EnableVertexAttribArray)(GLuint) = nullptr;
    void (*VertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*) = nullptr;
    void (*DrawArrays)(GLenum, GLint, GLsizei) = nullptr;
    void (*DrawElements)(GLenum, GLsizei, GLenum, const void*) = nullptr;
    void (*ReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*) = nullptr;
    void (*Flush)() = nullptr;
    void (*Finish)() = nullptr;

    // Optional extensions & async PBO / sync entry points
    void (*EGLImageTargetTexture2DOES)(GLenum, void*) = nullptr;
    GLenum (*GetGraphicsResetStatus)() = nullptr;
    void* (*MapBufferRange)(GLenum, GLintptr, GLsizeiptr, GLbitfield) = nullptr;
    GLboolean (*UnmapBuffer)(GLenum) = nullptr;
    GLsync (*FenceSync)(GLenum, GLbitfield) = nullptr;
    void (*DeleteSync)(GLsync) = nullptr;
    GLenum (*ClientWaitSync)(GLsync, GLbitfield, GLuint64) = nullptr;
    bool context_lost = false;

    bool Load(const EglDispatch& egl, bool is_es3) noexcept {
#if defined(_WIN32)
        (void)egl;
        (void)is_es3;
        return false;
#else
        if (!lib_gl) {
            if (is_es3) {
                lib_gl = dlopen("libGLESv2.so.2", RTLD_LAZY | RTLD_LOCAL);
                if (!lib_gl) lib_gl = dlopen("libGLESv2.so", RTLD_LAZY | RTLD_LOCAL);
            }
            if (!lib_gl) {
                lib_gl = dlopen("libGL.so.1", RTLD_LAZY | RTLD_LOCAL);
                if (!lib_gl) lib_gl = dlopen("libGL.so", RTLD_LAZY | RTLD_LOCAL);
            }
        }
        auto resolve = [&](auto& fn, const char* name) -> bool {
            void* sym = egl.eglGetProcAddress ? egl.eglGetProcAddress(name) : nullptr;
            if (!sym && lib_gl) {
                sym = dlsym(lib_gl, name);
            }
            fn = reinterpret_cast<std::decay_t<decltype(fn)>>(sym);
            return fn != nullptr;
        };

        if (!resolve(GetString, "glGetString") ||
            !resolve(GetStringi, "glGetStringi") ||
            !resolve(GetIntegerv, "glGetIntegerv") ||
            !resolve(GetError, "glGetError") ||
            !resolve(Disable, "glDisable") ||
            !resolve(Viewport, "glViewport") ||
            !resolve(PixelStorei, "glPixelStorei") ||
            !resolve(ActiveTexture, "glActiveTexture") ||
            !resolve(GenTextures, "glGenTextures") ||
            !resolve(DeleteTextures, "glDeleteTextures") ||
            !resolve(BindTexture, "glBindTexture") ||
            !resolve(TexParameteri, "glTexParameteri") ||
            !resolve(TexImage2D, "glTexImage2D") ||
            !resolve(TexSubImage2D, "glTexSubImage2D") ||
            !resolve(GenFramebuffers, "glGenFramebuffers") ||
            !resolve(DeleteFramebuffers, "glDeleteFramebuffers") ||
            !resolve(BindFramebuffer, "glBindFramebuffer") ||
            !resolve(FramebufferTexture2D, "glFramebufferTexture2D") ||
            !resolve(CheckFramebufferStatus, "glCheckFramebufferStatus") ||
            !resolve(DrawBuffers, "glDrawBuffers") ||
            !resolve(CreateShader, "glCreateShader") ||
            !resolve(DeleteShader, "glDeleteShader") ||
            !resolve(ShaderSource, "glShaderSource") ||
            !resolve(CompileShader, "glCompileShader") ||
            !resolve(GetShaderiv, "glGetShaderiv") ||
            !resolve(GetShaderInfoLog, "glGetShaderInfoLog") ||
            !resolve(CreateProgram, "glCreateProgram") ||
            !resolve(DeleteProgram, "glDeleteProgram") ||
            !resolve(AttachShader, "glAttachShader") ||
            !resolve(LinkProgram, "glLinkProgram") ||
            !resolve(GetProgramiv, "glGetProgramiv") ||
            !resolve(GetProgramInfoLog, "glGetProgramInfoLog") ||
            !resolve(UseProgram, "glUseProgram") ||
            !resolve(GetUniformLocation, "glGetUniformLocation") ||
            !resolve(Uniform1i, "glUniform1i") ||
            !resolve(Uniform1f, "glUniform1f") ||
            !resolve(Uniform2f, "glUniform2f") ||
            !resolve(Uniform4f, "glUniform4f") ||
            !resolve(Uniform4fv, "glUniform4fv") ||
            !resolve(GenVertexArrays, "glGenVertexArrays") ||
            !resolve(DeleteVertexArrays, "glDeleteVertexArrays") ||
            !resolve(BindVertexArray, "glBindVertexArray") ||
            !resolve(GenBuffers, "glGenBuffers") ||
            !resolve(DeleteBuffers, "glDeleteBuffers") ||
            !resolve(BindBuffer, "glBindBuffer") ||
            !resolve(BufferData, "glBufferData") ||
            !resolve(BufferSubData, "glBufferSubData") ||
            !resolve(EnableVertexAttribArray, "glEnableVertexAttribArray") ||
            !resolve(VertexAttribPointer, "glVertexAttribPointer") ||
            !resolve(DrawArrays, "glDrawArrays") ||
            !resolve(DrawElements, "glDrawElements") ||
            !resolve(ReadPixels, "glReadPixels") ||
            !resolve(Flush, "glFlush") ||
            !resolve(Finish, "glFinish")) {
            return false;
        }

        resolve(EGLImageTargetTexture2DOES, "glEGLImageTargetTexture2DOES");
        resolve(MapBufferRange, "glMapBufferRange");
        resolve(UnmapBuffer, "glUnmapBuffer");
        resolve(FenceSync, "glFenceSync");
        resolve(DeleteSync, "glDeleteSync");
        resolve(ClientWaitSync, "glClientWaitSync");
        return true;
#endif
    }

    void ProbeRobustness(const EglDispatch& egl) noexcept {
        if (!GetIntegerv || !GetStringi) return;
        GLint ext_count = 0;
        GetIntegerv(kGlNumExtensions, &ext_count);
        for (GLint i = 0; i < ext_count; ++i) {
            const auto* ext = reinterpret_cast<const char*>(GetStringi(kGlExtensions, GLuint(i)));
            if (!ext) continue;
            const char* sym_name = nullptr;
            if (std::strcmp(ext, "GL_KHR_robustness") == 0) {
                const auto* ver = reinterpret_cast<const char*>(GetString(kGlVersion));
                sym_name = (ver && std::strstr(ver, "OpenGL ES"))
                    ? "glGetGraphicsResetStatusKHR"
                    : "glGetGraphicsResetStatus";
            } else if (std::strcmp(ext, "GL_ARB_robustness") == 0) {
                sym_name = "glGetGraphicsResetStatusARB";
            } else if (std::strcmp(ext, "GL_EXT_robustness") == 0) {
                sym_name = "glGetGraphicsResetStatusEXT";
            }
            if (sym_name) {
                void* sym = egl.eglGetProcAddress ? egl.eglGetProcAddress(sym_name) : nullptr;
                if (!sym && lib_gl) {
#if !defined(_WIN32)
                    sym = dlsym(lib_gl, sym_name);
#endif
                }
                GetGraphicsResetStatus = reinterpret_cast<decltype(GetGraphicsResetStatus)>(sym);
                if (GetGraphicsResetStatus) break;
            }
        }
    }

    bool CheckReset() noexcept {
        if (!context_lost && GetGraphicsResetStatus) {
            if (GetGraphicsResetStatus() != 0) {
                context_lost = true;
            }
        }
        if (!context_lost && GetError) {
            if (GetError() == kGlContextLost) {
                context_lost = true;
            }
        }
        return context_lost;
    }

    void Unload() noexcept {
#if !defined(_WIN32)
        if (lib_gl) {
            dlclose(lib_gl);
            lib_gl = nullptr;
        }
#endif
        *this = GlDispatch{};
    }
};

bool HasExtension(const char* ext_list, const char* target) noexcept {
    if (!ext_list || !target || !*target) {
        return false;
    }
    const size_t target_len = std::strlen(target);
    const char* p = ext_list;
    while (*p) {
        while (*p == ' ') ++p;
        if (!*p) break;
        const char* end = p;
        while (*end && *end != ' ') ++end;
        if (static_cast<size_t>(end - p) == target_len &&
            std::strncmp(p, target, target_len) == 0) {
            return true;
        }
        p = end;
    }
    return false;
}

// -----------------------------------------------------------------------------
// Cross-GL3.3/ES3.0 3-Pass Shaders (Semantic Parity with DX11 HLSL)
// -----------------------------------------------------------------------------
constexpr const char kGlslVsFullscreen[] = R"GLSL(
out vec2 v_uv;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    v_uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

constexpr const char kGlslVsMeshWarp[] = R"GLSL(
layout(location = 0) in vec2 a_dst_xy;
layout(location = 1) in vec2 a_src_uv;
out vec2 v_src_uv;
out vec2 v_dst_uv;
void main() {
    gl_Position = vec4(a_dst_xy * 2.0 - 1.0, 0.0, 1.0);
    v_src_uv = a_src_uv;
    v_dst_uv = a_dst_xy;
}
)GLSL";

constexpr const char kGlslFsPrePassSkinDown[] = R"GLSL(
in vec2 v_uv;
layout(location = 0) out vec4 o_color;

uniform sampler2D u_plane0;
uniform sampler2D u_plane1;
uniform sampler2D u_plane2;
uniform vec4 u_yuv_row0;
uniform vec4 u_yuv_row1;
uniform vec4 u_yuv_row2;
uniform vec4 u_yuv_offset;
uniform vec4 u_frame_size;   // x=w, y=h, z=1/w, w=1/h
uniform int  u_input_format; // 0=RGBA, 1=NV12, 2=I420

vec3 DecodeInputRgb(vec2 uv) {
    if (u_input_format == 0) {
        return clamp(texture(u_plane0, uv).rgb, 0.0, 1.0);
    }
    vec3 yuv;
    yuv.x = texture(u_plane0, uv).r;
    if (u_input_format == 1) {
        yuv.yz = texture(u_plane1, uv).rg;
    } else {
        yuv.y = texture(u_plane1, uv).r;
        yuv.z = texture(u_plane2, uv).r;
    }
    yuv += u_yuv_offset.xyz;
    vec3 rgb = vec3(
        dot(u_yuv_row0.xyz, yuv),
        dot(u_yuv_row1.xyz, yuv),
        dot(u_yuv_row2.xyz, yuv));
    return clamp(rgb, 0.0, 1.0);
}

void main() {
    vec2 hs = 0.5 * u_frame_size.zw;
    vec3 c0 = DecodeInputRgb(clamp(v_uv + vec2(-hs.x, -hs.y), 0.0, 1.0));
    vec3 c1 = DecodeInputRgb(clamp(v_uv + vec2( hs.x, -hs.y), 0.0, 1.0));
    vec3 c2 = DecodeInputRgb(clamp(v_uv + vec2(-hs.x,  hs.y), 0.0, 1.0));
    vec3 c3 = DecodeInputRgb(clamp(v_uv + vec2( hs.x,  hs.y), 0.0, 1.0));
    o_color = vec4(0.25 * (c0 + c1 + c2 + c3), 1.0);
}
)GLSL";

constexpr const char kGlslFsPrePassSkinGuided[] = R"GLSL(
in vec2 v_uv;
layout(location = 0) out vec4 o_color;

uniform sampler2D u_src;
uniform vec4 u_kparams; // x=1/half_w, y=1/half_h, z=eps, w=radius_scale

void main() {
    vec2 uv = v_uv;
    vec2 step_uv = u_kparams.xy * max(u_kparams.w, 1.0);
    float eps = max(u_kparams.z, 0.002);

    vec3 center = texture(u_src, uv).rgb;
    vec3 mean_rgb = vec3(0.0);
    vec3 mean_sq  = vec3(0.0);

    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            float w = (dx == 0 && dy == 0) ? 0.25 : ((dx == 0 || dy == 0) ? 0.125 : 0.0625);
            vec2 suv = clamp(uv + vec2(float(dx), float(dy)) * step_uv, 0.0, 1.0);
            vec3 s = texture(u_src, suv).rgb;
            mean_rgb += s * w;
            mean_sq  += (s * s) * w;
        }
    }

    vec3 var_rgb = max(vec3(0.0), mean_sq - mean_rgb * mean_rgb);
    float var_luma = dot(var_rgb, vec3(0.299, 0.587, 0.114));
    vec3 eff_var = max(var_rgb, vec3(var_luma));
    vec3 a = eff_var / (eff_var + vec3(eps));
    vec3 guided = mix(mean_rgb, center, a);
    o_color = vec4(clamp(guided, 0.0, 1.0), 1.0);
}
)GLSL";

constexpr const char kGlslFsPass1Beauty[] = R"GLSL(
in vec2 v_uv;
layout(location = 0) out vec4 o_color;

uniform sampler2D u_plane0;
uniform sampler2D u_plane1;
uniform sampler2D u_plane2;
uniform sampler2D u_lut;
uniform sampler2D u_skin_lowfreq;
uniform sampler2D u_semantic_mask;

uniform vec4 u_yuv_row0;
uniform vec4 u_yuv_row1;
uniform vec4 u_yuv_row2;
uniform vec4 u_yuv_offset;
uniform vec4 u_beauty_params; // x=smooth, y=whiten, z=rosiness, w=sharpen
uniform vec4 u_lut_params;    // x=lut_strength, y=lut_grid_size, z=has_lut, w=input_format (0=RGBA,1=NV12,2=I420)
uniform vec4 u_frame_size;    // x=w, y=h, z=1/w, w=1/h
uniform int  u_active_faces;
uniform int  u_beauty_enabled;
uniform vec4 u_adv_params;    // x=backlight, y=under_eye_scale, z=teeth_whiten, w=eye_brighten
uniform vec4 u_adapt_params;  // x=confidence_fade, y=backlight_lift, z=estimated_noise, w=has_semantic_mask
uniform vec4 u_extra_flags;   // x=has_skin_lowfreq, y=face_area_scale, z=0, w=0
uniform vec4 u_ellipses[12];
uniform vec4 u_ellipse_trig[12];

vec3 DecodeInputRgb(vec2 uv) {
    int fmt = int(u_lut_params.w + 0.5);
    if (fmt == 0) {
        return clamp(texture(u_plane0, uv).rgb, 0.0, 1.0);
    }
    vec3 yuv;
    yuv.x = texture(u_plane0, uv).r;
    if (fmt == 1) {
        yuv.yz = texture(u_plane1, uv).rg;
    } else {
        yuv.y = texture(u_plane1, uv).r;
        yuv.z = texture(u_plane2, uv).r;
    }
    yuv += u_yuv_offset.xyz;
    vec3 rgb = vec3(
        dot(u_yuv_row0.xyz, yuv),
        dot(u_yuv_row1.xyz, yuv),
        dot(u_yuv_row2.xyz, yuv));
    return clamp(rgb, 0.0, 1.0);
}

float ComputeFeatureProtection(vec2 uv) {
    float max_prot = 0.0;
    for (int f = 0; f < 2; ++f) {
        if (f >= u_active_faces) break;
        int base_idx = f * 6;
        for (int e = 0; e < 6; ++e) {
            vec4 ell  = u_ellipses[base_idx + e];
            vec4 trig = u_ellipse_trig[base_idx + e];
            if (trig.z <= 0.0 || trig.w <= 0.0) continue;
            vec2 d = uv - ell.xy;
            float lx =  d.x * trig.x + d.y * trig.y;
            float ly = -d.x * trig.y + d.y * trig.x;
            float q  = sqrt((lx * trig.z) * (lx * trig.z) + (ly * trig.w) * (ly * trig.w));
            float prot = 1.0 - smoothstep(0.65, 1.18, q);
            max_prot = max(max_prot, prot);
        }
    }
    return max_prot;
}

float ComputeMouthRegion(vec2 uv) {
    float max_m = 0.0;
    for (int f = 0; f < 2; ++f) {
        if (f >= u_active_faces) break;
        int idx = f * 6 + 4; // mouth slot
        vec4 ell  = u_ellipses[idx];
        vec4 trig = u_ellipse_trig[idx];
        if (trig.z <= 0.0 || trig.w <= 0.0) continue;
        vec2 d = uv - ell.xy;
        float lx =  d.x * trig.x + d.y * trig.y;
        float ly = -d.x * trig.y + d.y * trig.x;
        float q  = sqrt((lx * trig.z) * (lx * trig.z) + (ly * trig.w) * (ly * trig.w));
        max_m = max(max_m, 1.0 - smoothstep(0.95, 1.85, q));
    }
    return max_m;
}

float ComputeSkinProbability(vec3 rgb) {
    float cb = 0.5 - 0.168736 * rgb.r - 0.331264 * rgb.g + 0.5 * rgb.b;
    float cr = 0.5 + 0.5 * rgb.r - 0.418688 * rgb.g - 0.081312 * rgb.b;
    float w_cb = smoothstep(70.0 / 255.0, 82.0 / 255.0, cb) *
                 (1.0 - smoothstep(125.0 / 255.0, 136.0 / 255.0, cb));
    float w_cr = smoothstep(128.0 / 255.0, 138.0 / 255.0, cr) *
                 (1.0 - smoothstep(182.0 / 255.0, 198.0 / 255.0, cr));
    return clamp(w_cb * w_cr, 0.0, 1.0);
}

vec3 Sample2DLut(vec3 rgb, float grid_size) {
    vec3 c = clamp(rgb, 0.0, 1.0);
    if (grid_size > 48.0) {
        float n = 64.0;
        float b_slice = c.b * (n - 1.0);
        float b0 = floor(b_slice);
        float b1 = min(n - 1.0, b0 + 1.0);
        float f  = b_slice - b0;

        vec2 uv_in_tile = (c.rg * (n - 1.0) + 0.5) / 512.0;
        vec2 t0 = vec2(mod(b0, 8.0), floor(b0 / 8.0)) / 8.0;
        vec2 t1 = vec2(mod(b1, 8.0), floor(b1 / 8.0)) / 8.0;

        vec3 s0 = texture(u_lut, t0 + uv_in_tile).rgb;
        vec3 s1 = texture(u_lut, t1 + uv_in_tile).rgb;
        return mix(s0, s1, f);
    } else {
        float n = max(grid_size, 16.0);
        float b_slice = c.b * (n - 1.0);
        float b0 = floor(b_slice);
        float b1 = min(n - 1.0, b0 + 1.0);
        float f  = b_slice - b0;

        float tex_w = n * n;
        float u_off = (c.r * (n - 1.0) + 0.5) / tex_w;
        float v_coord = (c.g * (n - 1.0) + 0.5) / n;

        vec3 s0 = texture(u_lut, vec2(b0 / n + u_off, v_coord)).rgb;
        vec3 s1 = texture(u_lut, vec2(b1 / n + u_off, v_coord)).rgb;
        return mix(s0, s1, f);
    }
}

void main() {
    vec2 uv = v_uv;
    vec3 orig = DecodeInputRgb(uv);

    bool beauty_on = (u_beauty_enabled != 0);
    float smooth_amt     = beauty_on ? u_beauty_params.x : 0.0;
    float whiten_amt     = beauty_on ? u_beauty_params.y : 0.0;
    float rosy_amt       = beauty_on ? u_beauty_params.z : 0.0;
    float sharp_amt      = beauty_on ? u_beauty_params.w : 0.0;
    float lut_amt        = beauty_on ? u_lut_params.x    : 0.0;
    float backlight_amt  = beauty_on ? u_adv_params.x    : 0.0;
    float under_eye_amt  = beauty_on ? u_adv_params.y    : 0.0;
    float teeth_amt      = beauty_on ? u_adv_params.z    : 0.0;
    float eye_bright_amt = beauty_on ? u_adv_params.w    : 0.0;

    if (smooth_amt <= 1e-4 && whiten_amt <= 1e-4 && rosy_amt <= 1e-4 &&
        sharp_amt <= 1e-4 && lut_amt <= 1e-4 && backlight_amt <= 1e-4 &&
        under_eye_amt <= 1e-4 && teeth_amt <= 1e-4 && eye_bright_amt <= 1e-4) {
        o_color = vec4(orig, 1.0);
        return;
    }

    float conf_fade       = clamp(u_adapt_params.x, 0.0, 1.0);
    float backlight_lift  = clamp(u_adapt_params.y, 0.0, 1.0);
    float est_noise       = clamp(u_adapt_params.z, 0.0, 1.0);
    bool  has_sem         = (u_adapt_params.w > 0.5);
    bool  has_lowfreq     = (u_extra_flags.x > 0.5);
    float face_area_scale = clamp(u_extra_flags.y, 0.25, 1.0);

    vec4 sem = has_sem ? texture(u_semantic_mask, uv) : vec4(0.0);
    vec3 low_freq = has_lowfreq ? texture(u_skin_lowfreq, uv).rgb : orig;
    vec3 mask_rgb = has_lowfreq ? low_freq : orig;
    float mask_luma = dot(mask_rgb, vec3(0.299, 0.587, 0.114));
    float feat_prot = ComputeFeatureProtection(uv);
    float mouth_region = ComputeMouthRegion(uv);
    float skin_prob = ComputeSkinProbability(mask_rgb);

    float orig_luma = dot(orig, vec3(0.299, 0.587, 0.114));
    float skin_mask = has_sem
        ? (sem.r * (0.06 + 0.94 * skin_prob) * (1.0 - 0.95 * feat_prot) * conf_fade)
        : (skin_prob * (1.0 - 0.92 * feat_prot));
    float lip_score = (mask_rgb.r - mask_rgb.g) - 1.3 * max(0.0, mask_rgb.g - mask_rgb.b);
    float lip_guard = 1.0 - 0.85 * mouth_region * smoothstep(0.145, 0.225, lip_score);
    float orig_cb = 0.5 - 0.168736 * orig.r - 0.331264 * orig.g + 0.5 * orig.b;
    float orig_cr = 0.5 + 0.5 * orig.r - 0.418688 * orig.g - 0.081312 * orig.b;
    float dark_achrom = (1.0 - smoothstep(0.18, 0.36, orig_luma)) *
                        (1.0 - smoothstep(0.08, 0.15, orig_cr - orig_cb));
    float near_black = 1.0 - smoothstep(0.10, 0.21, orig_luma);
    float dark_hair_guard = max(dark_achrom, near_black);
    float tone_skin_mask = has_sem
        ? (sem.r * (0.08 + 0.92 * skin_prob) * lip_guard * (1.0 - 0.78 * dark_hair_guard) * conf_fade)
        : (skin_prob * lip_guard * (1.0 - 0.78 * dark_hair_guard));

    vec3 result = orig;
    vec3 small_blur = orig;
    vec3 blur4 = orig;
    bool has_blur4 = false;
    vec2 px = u_frame_size.zw;

    // 1. Adaptive dual-frequency skin smoothing + micro-detail preservation
    if (smooth_amt > 1e-4 || sharp_amt > 1e-4) {
        const vec2 kInnerOffsets[4] = vec2[4](
            vec2(0.0, -1.25), vec2(-1.25, 0.0),
            vec2(1.25,  0.0), vec2(0.0,  1.25)
        );
        const vec2 kDiagOffsets[4] = vec2[4](
            vec2(-2.0, -2.0), vec2(2.0, -2.0),
            vec2(-2.0,  2.0), vec2(2.0,  2.0)
        );
        float low_light = 1.0 - smoothstep(0.12, 0.45, mask_luma);
        float noise_suppress = clamp(
            est_noise * 0.85 + low_light * est_noise * 0.35 + low_light * 0.08, 0.0, 1.0);
        float hi_noise = smoothstep(0.26, 0.40, noise_suppress);
        float smooth_curve = mix(smooth_amt * (0.48 + 0.52 * smooth_amt * smooth_amt), smooth_amt, hi_noise);
        float eff_smooth = smooth_curve * face_area_scale;
        vec3 sum_bilat = orig;
        float w_sum = 1.0;
        vec3 sum_blur4 = vec3(0.0);
        float grad_sum = 0.0;
        float inv_sigma2 = 1.0 / max(0.004, 0.018 + 0.055 * eff_smooth + 0.025 * est_noise);
        float step_scale = 1.0 + 0.65 * eff_smooth;

        for (int i = 0; i < 4; ++i) {
            vec3 s = DecodeInputRgb(clamp(uv + kInnerOffsets[i] * px * step_scale, 0.0, 1.0));
            vec3 d = s - orig;
            float w = exp(-dot(d, d) * inv_sigma2);
            sum_bilat += s * w;
            w_sum += w;
            sum_blur4 += s;
            float s_luma = dot(s, vec3(0.299, 0.587, 0.114));
            grad_sum += abs(s_luma - orig_luma);
        }
        for (int j = 0; j < 4; ++j) {
            vec3 s = DecodeInputRgb(clamp(uv + kDiagOffsets[j] * px * step_scale, 0.0, 1.0));
            vec3 d = s - orig;
            float w = 0.75 * exp(-dot(d, d) * inv_sigma2);
            sum_bilat += s * w;
            w_sum += w;
        }
        small_blur = sum_bilat / w_sum;
        blur4 = sum_blur4 * 0.25;
        has_blur4 = true;

        if (smooth_amt > 1e-4) {
            float local_grad = grad_sum * 0.25;
            float dark_factor = max(
                (1.0 - smoothstep(0.18, 0.48, orig_luma)) *
                (1.0 - smoothstep(0.13, 0.19, orig_cr - orig_cb)),
                1.0 - smoothstep(0.12, 0.23, orig_luma));
            float grad_factor = smoothstep(0.022, 0.10, local_grad);
            float hair_prot = max(dark_factor * grad_factor, dark_hair_guard * 0.85);
            float local_smooth = min(eff_smooth * skin_mask * (1.0 - 0.92 * hair_prot), 0.74);

            float hf_clamp = mix(0.065, 0.018, noise_suppress);
            float chroma_strip = clamp(local_smooth * (1.15 + 0.50 * noise_suppress), 0.0, 1.0);

            vec3 raw_hf = orig - small_blur;
            float hf_y = clamp(dot(raw_hf, vec3(0.299, 0.587, 0.114)), -hf_clamp, hf_clamp);
            vec3 high_freq = mix(raw_hf, vec3(hf_y), chroma_strip);
            vec3 lf = has_lowfreq ? low_freq : small_blur;
            vec3 raw_mf = small_blur - lf;
            float mf_y = dot(raw_mf, vec3(0.299, 0.587, 0.114));
            vec3 mid_freq = mix(raw_mf, vec3(mf_y), clamp(local_smooth * (0.75 + 0.35 * noise_suppress), 0.0, 1.0));

            float blemish_keep = 1.0 - local_smooth * 0.70;
            float max_hf_retain = mix(0.68, 0.22, noise_suppress);
            float texture_keep = mix(1.0, max_hf_retain, local_smooth);

            vec3 base = lf + mid_freq * blemish_keep + high_freq * texture_keep;
            result = clamp(base, 0.0, 1.0);
        }

        if (sharp_amt > 1e-4) {
            float raw_detail_y = dot(orig - blur4, vec3(0.299, 0.587, 0.114));
            float sharp_noise = clamp((est_noise - 0.22) / 0.55, 0.0, 1.0) * (1.0 - feat_prot);
            float sharp_clamp = mix(0.16, 0.022, sharp_noise);
            float detail_y = clamp(raw_detail_y, -sharp_clamp, sharp_clamp);
            float sharp_mask = has_sem
                ? clamp(max(sem.r * 0.55, feat_prot) * conf_fade, 0.0, 1.0)
                : clamp(max(skin_prob * 0.45, feat_prot), 0.0, 1.0);
            float noise_sharp_damp = mix(1.0, 0.35, clamp(est_noise * (1.0 - feat_prot), 0.0, 1.0));
            float detail_gain = sharp_amt * (0.45 + 0.35 * feat_prot) * sharp_mask * noise_sharp_damp;
            result = clamp(result + vec3(detail_y * detail_gain), 0.0, 1.0);
        }
    }

    // 2. Under-eye tear-trough & nasolabial shadow softening (unilateral dark lift + warm shadow fill)
    if (under_eye_amt > 1e-4 && has_sem && sem.g > 0.01) {
        vec3 lf_ref = has_lowfreq ? low_freq : small_blur;
        float low_luma = dot(lf_ref, vec3(0.299, 0.587, 0.114));
        float cur_luma = dot(result, vec3(0.299, 0.587, 0.114));
        float ue_w = sem.g * (0.45 + 0.55 * under_eye_amt) * conf_fade * (1.0 - 0.75 * feat_prot);
        float deficit = max(0.0, low_luma - cur_luma);
        float fill_w = clamp(ue_w * (0.45 + 2.4 * deficit), 0.0, 0.78);
        vec3 ref_blend = mix(result, max(result, lf_ref), fill_w);
        float dark_w = smoothstep(0.05, 0.18, cur_luma) * smoothstep(0.04, 0.60, 1.0 - cur_luma);
        vec3 warm_fill = vec3(0.062, 0.052, 0.038) * (ue_w * dark_w * (0.55 + 1.8 * deficit));
        result = clamp(max(result, ref_blend) + warm_fill, 0.0, 1.0);
    }

    // 3. Soft-knee hue-preserving face backlight exposure compensation (no global white-point drop, preserves dark pupils)
    float auto_bl = (has_sem && (smooth_amt > 1e-4 || whiten_amt > 1e-4))
        ? clamp((backlight_lift - 0.04) * 2.2, 0.0, 1.0) * 0.55
        : 0.0;
    if (backlight_amt > 1e-4 || auto_bl > 1e-4) {
        float eff_bl = max(backlight_amt * (0.58 + 0.42 * backlight_lift), auto_bl);
        float cur_luma = dot(result, vec3(0.299, 0.587, 0.114));
        float shadow_w = (1.0 - smoothstep(0.42, 0.78, cur_luma)) *
                         smoothstep(0.08, 0.22, cur_luma);
        float gain = 1.0 + eff_bl * tone_skin_mask * 0.72 * shadow_w;
        float lift_blend = clamp((gain - 1.0) * 3.0, 0.0, 1.0);
        vec3 lifted = result * gain;
        float max_ch = max(lifted.r, max(lifted.g, lifted.b));
        vec3 soft_knee = lifted / (vec3(1.0) + max(vec3(0.0), lifted - vec3(0.88)) * 1.15);
        result = clamp(mix(lifted, soft_knee, smoothstep(0.85, 1.05, max_ch) * lift_blend), 0.0, 1.0);
    }

    // 4. Whitening (tone-mapped luminance lift anchored at blacks & highlights)
    if (whiten_amt > 1e-4) {
        float w_eff = clamp(whiten_amt, 0.0, 1.0) / (1.0 + 0.15 * clamp(whiten_amt, 0.0, 1.0));
        float cur_y = dot(result, vec3(0.299, 0.587, 0.114));
        float dark_anchor = smoothstep(0.06, 0.20, cur_y);
        float hi_guard = 1.0 - smoothstep(0.68, 0.90, cur_y);
        float w_weight = w_eff * tone_skin_mask * dark_anchor * hi_guard;
        float luma_lift = w_weight * 0.190 * (1.0 - cur_y) * (0.38 + 0.62 * cur_y);
        vec3 chroma_lift = w_weight * 0.048 * (1.0 - result) * (0.35 + 0.65 * result);
        vec3 gain_dir = (result / max(cur_y, 0.08)) * 0.60 + 0.40;
        vec3 lifted = result + luma_lift * gain_dir + chroma_lift;
        result = clamp(lifted, 0.0, 1.0);
    }

    // 5. Rosiness (subtle warm cheek/skin blush)
    if (rosy_amt > 1e-4) {
        float r_weight = rosy_amt * tone_skin_mask;
        result.r = clamp(result.r + r_weight * 0.120 * (1.0 - result.r * 0.5), 0.0, 1.0);
        result.g = clamp(result.g - r_weight * 0.015, 0.0, 1.0);
        result.b = clamp(result.b - r_weight * 0.028, 0.0, 1.0);
        float lip_sel = clamp((1.0 - lip_guard) / 0.85, 0.0, 1.0);
        float face_gate = has_sem ? clamp(max(sem.r, feat_prot) * conf_fade, 0.0, 1.0) : 1.0;
        float lip_y = dot(result, vec3(0.299, 0.587, 0.114));
        float lip_v = rosy_amt * lip_sel * face_gate * smoothstep(0.14, 0.32, lip_y);
        result.r = clamp(result.r + lip_v * 0.055 * (1.0 - result.r * 0.5), 0.0, 1.0);
        result.g = clamp(result.g + lip_v * 0.004, 0.0, 1.0);
        result.b = clamp(result.b - lip_v * 0.024, 0.0, 1.0);
    }

    // 6. Unified 2D Hald/Strip LUT (applied BEFORE teeth/eye brightening so warm LUTs never yellow teeth)
    if (lut_amt > 1e-4 && u_lut_params.z > 0.5) {
        vec3 graded = Sample2DLut(result, u_lut_params.y);
        float lut_w = has_sem
            ? lut_amt * mix(0.30, 1.0, clamp(max(sem.r, feat_prot) * conf_fade, 0.0, 1.0))
            : lut_amt;
        lut_w *= (0.30 + 0.70 * lip_guard);
        result = mix(result, graded, lut_w);
    }

    // 7. Conservative teeth de-yellowing & brightening (post-LUT)
    if (teeth_amt > 1e-4 && has_sem && sem.b > 0.05) {
        float cur_luma = dot(result, vec3(0.299, 0.587, 0.114));
        float rb_diff = result.r - result.b;
        if (cur_luma > 0.25 && rb_diff < 0.34) {
            float luma_gate = smoothstep(0.25, 0.42, cur_luma);
            float red_gate = 1.0 - smoothstep(0.20, 0.34, rb_diff);
            float t_w = sem.b * (0.40 + 0.60 * teeth_amt) * conf_fade * luma_gate * red_gate;
            vec3 neutral = vec3(cur_luma);
            vec3 deyellow = mix(result, neutral, t_w * 0.65);
            deyellow.b = clamp(deyellow.b + t_w * 0.075 * (1.0 - deyellow.b), 0.0, 1.0);
            result = clamp(deyellow + t_w * 0.175 * (1.0 - deyellow), 0.0, 1.0);
        }
    }

    // 8. Subtle eye brightening (post-LUT; iris micro-contrast + sclera clarity + catchlight)
    if (eye_bright_amt > 1e-4 && has_sem && sem.a > 0.02) {
        vec3 eye_blur = blur4;
        if (!has_blur4) {
            vec3 e0 = DecodeInputRgb(clamp(uv + vec2(0.0, -1.25) * px, 0.0, 1.0));
            vec3 e1 = DecodeInputRgb(clamp(uv + vec2(-1.25, 0.0) * px, 0.0, 1.0));
            vec3 e2 = DecodeInputRgb(clamp(uv + vec2( 1.25, 0.0) * px, 0.0, 1.0));
            vec3 e3 = DecodeInputRgb(clamp(uv + vec2(0.0,  1.25) * px, 0.0, 1.0));
            eye_blur = 0.25 * (e0 + e1 + e2 + e3);
        }
        float e_w = sem.a * (0.40 + 0.60 * eye_bright_amt) * conf_fade;
        vec3 eye_detail = orig - eye_blur;
        vec3 brightened = clamp(result + eye_detail * (e_w * 0.90), 0.0, 1.0);
        float e_luma = dot(brightened, vec3(0.299, 0.587, 0.114));
        float max_c = max(brightened.r, max(brightened.g, brightened.b));
        float min_c = min(brightened.r, min(brightened.g, brightened.b));
        float sat = (max_c > 1e-4) ? ((max_c - min_c) / max_c) : 0.0;
        float sclera_w = smoothstep(0.38, 0.65, e_luma) * (1.0 - smoothstep(0.18, 0.40, sat));
        brightened = mix(brightened, vec3(e_luma), e_w * sclera_w * 0.36);
        brightened += (e_w * sclera_w * 0.125) * (1.0 - brightened);
        float catchlight = smoothstep(0.55, 0.88, e_luma);
        brightened += (e_w * catchlight * 0.14) * (1.0 - brightened);
        vec3 contrasted = (brightened - vec3(0.5)) * (1.0 + e_w * 0.24) + vec3(0.5);
        result = clamp(mix(brightened, contrasted, 0.55), 0.0, 1.0);
    }

    o_color = vec4(clamp(result, 0.0, 1.0), 1.0);
}
)GLSL";

constexpr const char kGlslFsPass2Reshape[] = R"GLSL(
in vec2 v_src_uv;
in vec2 v_dst_uv;
layout(location = 0) out vec4 o_color;
layout(location = 1) out float o_mask;

uniform sampler2D u_color;
uniform sampler2D u_mask;
uniform vec4 u_eye_warps[4];
uniform vec4 u_frame_info; // x=height/width aspect, y=has_mask

vec2 ApplyEyeRadialOffset(vec2 dst_uv, vec4 warp, float aspect_hw) {
    float radius   = warp.z;
    float strength = warp.w;
    if (radius <= 1e-5 || strength <= 1e-5) {
        return vec2(0.0);
    }
    vec2 d = dst_uv - warp.xy;
    vec2 d_iso = vec2(d.x, d.y * aspect_hw);
    float dist = length(d_iso);
    if (dist >= radius) {
        return vec2(0.0);
    }
    float rn = dist / radius;
    float t  = 1.0 - rn * rn;
    float factor = -strength * t * t;
    return d * factor;
}

void main() {
    vec2 uv = v_src_uv;
    float aspect_hw = max(0.1, u_frame_info.x);
    for (int i = 0; i < 4; ++i) {
        uv += ApplyEyeRadialOffset(v_dst_uv, u_eye_warps[i], aspect_hw);
    }
    uv = clamp(uv, 0.0, 1.0);
    o_color = texture(u_color, uv);
    o_mask  = (u_frame_info.y > 0.5) ? texture(u_mask, uv).r : 1.0;
}
)GLSL";

constexpr const char kGlslFsMaskTemporalEma[] = R"GLSL(
in vec2 v_uv;
layout(location = 0) out float o_mask;

uniform sampler2D u_curr_mask;
uniform sampler2D u_prev_mask;
uniform float u_has_prev;

void main() {
    float cur = texture(u_curr_mask, v_uv).r;
    if (u_has_prev < 0.5) {
        o_mask = cur;
        return;
    }
    float prev = texture(u_prev_mask, v_uv).r;
    float diff = abs(cur - prev);
    float alpha = clamp(0.28 + 2.4 * diff, 0.28, 0.96);
    o_mask = mix(prev, cur, alpha);
}
)GLSL";

constexpr const char kGlslFsKawaseDownBgPremul[] = R"GLSL(
in vec2 v_uv;
layout(location = 0) out vec4 o_color;

uniform sampler2D u_src;
uniform sampler2D u_mask;
uniform vec4 u_kparams; // x=1/dst_w, y=1/dst_h, z=offset_scale

vec4 SampleBgPremul(vec2 uv) {
    vec3 rgb = texture(u_src, uv).rgb;
    float fg_m = texture(u_mask, uv).r;
    float bg_w = 1.0 - smoothstep(0.02, 0.20, fg_m);
    return vec4(rgb * bg_w, bg_w);
}

void main() {
    vec2 hp = u_kparams.xy * u_kparams.z;
    vec4 sum = SampleBgPremul(v_uv) * 4.0;
    sum += SampleBgPremul(clamp(v_uv + vec2(-hp.x, -hp.y), 0.0, 1.0));
    sum += SampleBgPremul(clamp(v_uv + vec2( hp.x, -hp.y), 0.0, 1.0));
    sum += SampleBgPremul(clamp(v_uv + vec2(-hp.x,  hp.y), 0.0, 1.0));
    sum += SampleBgPremul(clamp(v_uv + vec2( hp.x,  hp.y), 0.0, 1.0));
    o_color = sum * 0.125;
}
)GLSL";

constexpr const char kGlslFsKawaseDown[] = R"GLSL(
in vec2 v_uv;
layout(location = 0) out vec4 o_color;

uniform sampler2D u_src;
uniform vec4 u_kparams; // x=1/dst_w, y=1/dst_h, z=offset_scale

void main() {
    vec2 hp = u_kparams.xy * u_kparams.z;
    vec4 sum = texture(u_src, v_uv) * 4.0;
    sum += texture(u_src, clamp(v_uv + vec2(-hp.x, -hp.y), 0.0, 1.0));
    sum += texture(u_src, clamp(v_uv + vec2( hp.x, -hp.y), 0.0, 1.0));
    sum += texture(u_src, clamp(v_uv + vec2(-hp.x,  hp.y), 0.0, 1.0));
    sum += texture(u_src, clamp(v_uv + vec2( hp.x,  hp.y), 0.0, 1.0));
    o_color = sum * 0.125;
}
)GLSL";

constexpr const char kGlslFsKawaseUp[] = R"GLSL(
in vec2 v_uv;
layout(location = 0) out vec4 o_color;

uniform sampler2D u_src;
uniform vec4 u_kparams;

void main() {
    vec2 hp = u_kparams.xy * u_kparams.z;
    vec4 sum = vec4(0.0);
    sum += texture(u_src, clamp(v_uv + vec2(-hp.x * 2.0, 0.0), 0.0, 1.0));
    sum += texture(u_src, clamp(v_uv + vec2(-hp.x,  hp.y), 0.0, 1.0)) * 2.0;
    sum += texture(u_src, clamp(v_uv + vec2( 0.0,  hp.y * 2.0), 0.0, 1.0));
    sum += texture(u_src, clamp(v_uv + vec2( hp.x,  hp.y), 0.0, 1.0)) * 2.0;
    sum += texture(u_src, clamp(v_uv + vec2( hp.x * 2.0, 0.0), 0.0, 1.0));
    sum += texture(u_src, clamp(v_uv + vec2( hp.x, -hp.y), 0.0, 1.0)) * 2.0;
    sum += texture(u_src, clamp(v_uv + vec2( 0.0, -hp.y * 2.0), 0.0, 1.0));
    sum += texture(u_src, clamp(v_uv + vec2(-hp.x, -hp.y), 0.0, 1.0)) * 2.0;
    o_color = sum / 12.0;
}
)GLSL";

constexpr const char kGlslFsPass3Composite[] = R"GLSL(
in vec2 v_uv;
layout(location = 0) out vec4 o_color;

uniform sampler2D u_fg;
uniform sampler2D u_mask;
uniform sampler2D u_blur;
uniform sampler2D u_bg_image;

uniform vec4 u_bg_params;   // x=mode, y=blur_strength, z=edge_feather, w=has_mask
uniform vec4 u_tex_info;    // x=frame_w, y=frame_h, z=mask_w, w=mask_h
uniform vec4 u_bg_uv_xform; // x=scale_x, y=scale_y, z=offset_x, w=offset_y
uniform vec4 u_flags;       // x=has_bg_image, y=0, z=privacy_shield, w=blur_premul_bg

float GuidedBilateralMask(vec2 uv, vec3 fg_rgb) {
    if (u_bg_params.w < 0.5) {
        return 1.0;
    }
    float center_luma = dot(fg_rgb, vec3(0.299, 0.587, 0.114));
    vec2 mask_step = 1.0 / max(u_tex_info.zw, vec2(64.0));

    float sum_w = 0.0;
    float sum_m = 0.0;
    float inv_sigma_luma2 = 1.0 / 0.020;

    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            vec2 off = vec2(float(dx), float(dy)) * mask_step;
            vec2 sample_uv = clamp(uv + off, 0.0, 1.0);
            float m = texture(u_mask, sample_uv).r;
            vec3 n_rgb = texture(u_fg, sample_uv).rgb;
            float n_luma = dot(n_rgb, vec3(0.299, 0.587, 0.114));
            float dl = n_luma - center_luma;
            float w_spatial = (dx == 0 && dy == 0) ? 0.25 : ((dx == 0 || dy == 0) ? 0.125 : 0.0625);
            float w = w_spatial * exp(-dl * dl * inv_sigma_luma2);
            sum_m += m * w;
            sum_w += w;
        }
    }
    float guided = (sum_w > 1e-5) ? (sum_m / sum_w) : texture(u_mask, uv).r;
    float ef = clamp(u_bg_params.z, 0.0, 1.0);
    float lo = mix(0.46, 0.28, ef);
    float hi = mix(0.66, 0.94, ef);
    return smoothstep(lo, hi, guided);
}

void main() {
    vec2 uv = v_uv;
    vec3 fg = texture(u_fg, uv).rgb;
    int mode = int(u_bg_params.x + 0.5);

    if (mode != 1 && mode != 2) {
        o_color = vec4(fg, 1.0);
        return;
    }

    bool has_mask = (u_bg_params.w > 0.5);
    bool privacy_shield = (u_flags.z > 0.5);
    float alpha = (privacy_shield && !has_mask) ? 0.0 : GuidedBilateralMask(uv, fg);
    vec3 bg = fg;
    if (mode == 1) {
        vec4 blur_s = texture(u_blur, uv);
        vec3 blurred = blur_s.rgb;
        if (u_flags.w > 0.5) {
            vec3 unpremul = clamp(blur_s.rgb / max(0.02, blur_s.a), 0.0, 1.0);
            blurred = mix(fg, unpremul, smoothstep(0.005, 0.04, blur_s.a));
        }
        float eff_blur = (privacy_shield && !has_mask) ? 1.0 : clamp(u_bg_params.y, 0.0, 1.0);
        bg = mix(fg, blurred, eff_blur);
    } else if (mode == 2) {
        if (u_flags.x > 0.5) {
            vec2 bg_uv = uv * u_bg_uv_xform.xy + u_bg_uv_xform.zw;
            bg = texture(u_bg_image, clamp(bg_uv, 0.0, 1.0)).rgb;
        } else {
            vec4 blur_s = texture(u_blur, uv);
            vec3 blurred = blur_s.rgb;
            if (u_flags.w > 0.5) {
                vec3 unpremul = clamp(blur_s.rgb / max(0.02, blur_s.a), 0.0, 1.0);
                blurred = mix(fg, unpremul, smoothstep(0.005, 0.04, blur_s.a));
            }
            bg = blurred;
        }
    }
    // 8-tap Color-Line Despill along hair/edge alpha band
    vec3 fg_clean = fg;
    if (has_mask && alpha > 0.02 && alpha < 0.992) {
        float px_scale = max(1.0, u_tex_info.y / 720.0);
        vec2 fg_px = px_scale / max(u_tex_info.xy, vec2(64.0));
        const vec2 kDecontamOffs[8] = vec2[8](
            vec2(-4.0,  0.0), vec2( 4.0,  0.0),
            vec2( 0.0, -4.0), vec2( 0.0,  4.0),
            vec2(-5.6, -5.6), vec2( 5.6, -5.6),
            vec2(-5.6,  5.6), vec2( 5.6,  5.6)
        );
        vec3 s_rgbs[8];
        float s_ms[8];
        vec3 b_sum = vec3(0.0);
        float b_w = 0.0;
        for (int i = 0; i < 8; ++i) {
            vec2 s_uv = clamp(uv + kDecontamOffs[i] * fg_px, 0.0, 1.0);
            s_ms[i] = texture(u_mask, s_uv).r;
            s_rgbs[i] = texture(u_fg, s_uv).rgb;
            float bw = 1.0 - smoothstep(0.02, 0.18, s_ms[i]);
            b_sum += s_rgbs[i] * bw;
            b_w += bw;
        }
        vec3 b_mean = (b_w > 0.15) ? (b_sum / b_w) : vec3(0.0);
        vec3 f_sum = vec3(0.0);
        float f_w = 0.0;
        for (int j = 0; j < 8; ++j) {
            float bg_sep = (b_w > 0.15)
                ? smoothstep(0.08, 0.24, length(s_rgbs[j] - b_mean))
                : 1.0;
            float fw = smoothstep(0.72, 0.95, s_ms[j]) * bg_sep;
            f_sum += s_rgbs[j] * fw;
            f_w += fw;
        }
        if (f_w > 0.15) {
            vec3 f_mean = f_sum / f_w;
            if (b_w > 0.15) {
                vec3 f_unmix = clamp((fg - (1.0 - alpha) * b_mean) / max(alpha, 0.22), 0.0, 1.0);
                vec3 despill_target = mix(f_mean, f_unmix, smoothstep(0.15, 0.55, alpha));
                float decontam_mix = (1.0 - smoothstep(0.32, 0.96, alpha)) * 0.84;
                float fg_y = dot(fg, vec3(0.299, 0.587, 0.114));
                float fm_y = dot(f_mean, vec3(0.299, 0.587, 0.114));
                float bm_y = dot(b_mean, vec3(0.299, 0.587, 0.114));
                float backlit_rim = smoothstep(0.18, 0.38, bm_y - fm_y) *
                                    smoothstep(0.04, 0.16, fg_y - fm_y) *
                                    (1.0 - smoothstep(0.18, 0.42, fm_y));
                float rim_mix = max(decontam_mix, backlit_rim * (1.0 - smoothstep(0.88, 0.992, alpha)) * 0.78);
                vec3 clean_target = mix(despill_target, f_mean, backlit_rim * 0.75);
                fg_clean = mix(fg, clean_target, rim_mix);
            } else {
                float decontam_mix = (1.0 - smoothstep(0.25, 0.92, alpha)) * 0.72;
                fg_clean = mix(fg, f_mean, decontam_mix);
            }
        }
    }
    o_color = vec4(mix(bg, fg_clean, alpha), 1.0);
}
)GLSL";

constexpr const char kGlslFsOesBlit[] = R"GLSL(
#extension GL_OES_EGL_image_external_essl3 : require
precision highp float;
in vec2 v_uv;
layout(location = 0) out vec4 o_color;
uniform samplerExternalOES u_ext;
void main() {
    o_color = texture(u_ext, v_uv);
}
)GLSL";

struct GlRenderTarget {
    GLuint fbo = 0;
    GLuint tex = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    GLint internal_fmt = 0;

    void Destroy(GlDispatch& gl) noexcept {
        if (!gl.context_lost) {
            if (fbo) gl.DeleteFramebuffers(1, &fbo);
            if (tex) gl.DeleteTextures(1, &tex);
        }
        fbo = 0;
        tex = 0;
        width = 0;
        height = 0;
        internal_fmt = 0;
    }
};

struct GlDynamicTexture {
    GLuint tex = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint64_t revision = 0;
    GLint internal_fmt = 0;

    void Destroy(GlDispatch& gl) noexcept {
        if (!gl.context_lost && tex) {
            gl.DeleteTextures(1, &tex);
        }
        tex = 0;
        width = 0;
        height = 0;
        revision = 0;
        internal_fmt = 0;
    }
};

struct GlSlotLeaseState {
    std::mutex mutex;
    bool in_use = false;
    bool discard = false;
    int retirement_fence_fd = -1;

    ~GlSlotLeaseState() noexcept {
#if !defined(_WIN32)
        if (retirement_fence_fd >= 0) {
            ::close(retirement_fence_fd);
            retirement_fence_fd = -1;
        }
#endif
    }
};

struct GlSlotReleaseProxy {
    std::shared_ptr<GlSlotLeaseState> state;
    // Own a dup()'d DMA-BUF fd closed only when refcount reaches 0, so destroying/rebuilding
    // the output pool never closes an in-flight consumer's fd.
    int32_t dmabuf_fd = -1;
    std::atomic<uint32_t> refcount{1};

    ~GlSlotReleaseProxy() noexcept {
#if !defined(_WIN32)
        if (dmabuf_fd >= 0) {
            ::close(dmabuf_fd);
            dmabuf_fd = -1;
        }
#endif
    }
};

void ReleaseGlPooledFrameCallback(void* owner, const lk_native_sync_token* retirement_sync) {
    auto* proxy = static_cast<GlSlotReleaseProxy*>(owner);
    if (!proxy) {
        return;
    }
    if (proxy->state) {
        std::lock_guard<std::mutex> lock(proxy->state->mutex);
        proxy->state->in_use = false;
        if (!retirement_sync ||
            retirement_sync->struct_size != sizeof(lk_native_sync_token) ||
            retirement_sync->sync_kind == LK_NATIVE_SYNC_NONE) {
            // Contract invariant #3: missing/NONE retirement sync marks slot for discard & recreate.
            proxy->state->discard = true;
        } else if (retirement_sync->sync_kind == LK_NATIVE_SYNC_POSIX_SYNC_FD) {
#if !defined(_WIN32)
            const int raw_fd = (retirement_sync->fd >= 0)
                ? retirement_sync->fd
                : static_cast<int>(retirement_sync->handle);
            if (raw_fd >= 0) {
                const int dup_fd = ::dup(raw_fd);
                if (dup_fd >= 0) {
                    if (proxy->state->retirement_fence_fd >= 0) {
                        ::close(proxy->state->retirement_fence_fd);
                    }
                    proxy->state->retirement_fence_fd = dup_fd;
                } else {
                    proxy->state->discard = true;
                }
            } else {
                proxy->state->discard = true;
            }
#else
            proxy->state->discard = true;
#endif
        } else {
            proxy->state->discard = true;
        }
    }
    if (proxy->refcount.fetch_sub(1u, std::memory_order_acq_rel) == 1u) {
        delete proxy;
    }
}

struct GlOutputPoolSlot {
    GLuint fbo = 0;
    GLuint tex = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint64_t allocation_id = 0;

    EGLImageKHR egl_image = kEglNoImageKhr;
    int32_t dmabuf_fd = -1;
    uint32_t dmabuf_fourcc = 0;
    uint32_t dmabuf_stride = 0;
    uint32_t dmabuf_offset = 0;
    uint64_t dmabuf_modifier = 0;

    EGLSyncKHR last_sync = kEglNoSyncKhr;

    std::shared_ptr<GlSlotLeaseState> lease_state;
    GlSlotReleaseProxy* release_proxy = nullptr;

    void Destroy(EglDispatch& egl, EGLDisplay dpy, GlDispatch& gl) noexcept {
        if (last_sync != kEglNoSyncKhr && egl.eglDestroySyncKHR && dpy != kEglNoDisplay) {
            egl.eglDestroySyncKHR(dpy, last_sync);
            last_sync = kEglNoSyncKhr;
        }
#if !defined(_WIN32)
        if (dmabuf_fd >= 0) {
            close(dmabuf_fd);
            dmabuf_fd = -1;
        }
#endif
        if (egl_image != kEglNoImageKhr && egl.eglDestroyImageKHR && dpy != kEglNoDisplay) {
            egl.eglDestroyImageKHR(dpy, egl_image);
            egl_image = kEglNoImageKhr;
        }
        if (!gl.context_lost) {
            if (fbo) gl.DeleteFramebuffers(1, &fbo);
            if (tex) gl.DeleteTextures(1, &tex);
        }
        fbo = 0;
        tex = 0;
        width = 0;
        height = 0;
        allocation_id = 0;
        dmabuf_fourcc = 0;
        dmabuf_stride = 0;
        dmabuf_offset = 0;
        dmabuf_modifier = 0;

        if (release_proxy) {
            if (release_proxy->refcount.fetch_sub(1u, std::memory_order_acq_rel) == 1u) {
                delete release_proxy;
            }
            release_proxy = nullptr;
        }
        lease_state.reset();
    }
};

std::atomic<uint64_t> g_gl_next_alloc_id{1};

void FillGlYuvMatrix(
    uint32_t color_matrix,
    uint32_t color_range,
    float row0[4],
    float row1[4],
    float row2[4],
    float offset[4]) noexcept {
    const uint32_t matrix = (color_matrix == 0) ? 1u : color_matrix;
    const bool full_range = (color_range == 2u);
    std::memset(row0, 0, sizeof(float) * 4);
    std::memset(row1, 0, sizeof(float) * 4);
    std::memset(row2, 0, sizeof(float) * 4);
    offset[0] = full_range ? 0.0f : -16.0f / 255.0f;
    offset[1] = -0.5f;
    offset[2] = -0.5f;
    offset[3] = 0.0f;

    switch (matrix) {
        case 2: // BT.709
            row0[0] = full_range ? 1.0f : 1.164383f;
            row0[2] = full_range ? 1.574800f : 1.792741f;
            row1[0] = full_range ? 1.0f : 1.164383f;
            row1[1] = full_range ? -0.187324f : -0.213249f;
            row1[2] = full_range ? -0.468124f : -0.532909f;
            row2[0] = full_range ? 1.0f : 1.164383f;
            row2[1] = full_range ? 1.855600f : 2.112402f;
            break;
        case 3: // BT.2020 NCL
            row0[0] = full_range ? 1.0f : 1.164383f;
            row0[2] = full_range ? 1.474600f : 1.678674f;
            row1[0] = full_range ? 1.0f : 1.164383f;
            row1[1] = full_range ? -0.164553f : -0.187326f;
            row1[2] = full_range ? -0.571353f : -0.650424f;
            row2[0] = full_range ? 1.0f : 1.164383f;
            row2[1] = full_range ? 1.881400f : 2.141772f;
            break;
        case 1:
        default:
            row0[0] = full_range ? 1.0f : 1.164383f;
            row0[2] = full_range ? 1.402000f : 1.596027f;
            row1[0] = full_range ? 1.0f : 1.164383f;
            row1[1] = full_range ? -0.344136f : -0.391762f;
            row1[2] = full_range ? -0.714136f : -0.812968f;
            row2[0] = full_range ? 1.0f : 1.164383f;
            row2[1] = full_range ? 1.772000f : 2.017232f;
            break;
    }
}

uint32_t InferGlLutGridSize(const EffectImageInput& lut) noexcept {
    if (lut.lut_grid_size >= 16u) return lut.lut_grid_size;
    if (lut.width == 512u && lut.height == 512u) return 64u;
    if (lut.height >= 16u && lut.width == lut.height * lut.height) return lut.height;
    return 64u;
}

float ComputeGlFaceAreaScale(const FaceReshapeMeshOutput* mesh) noexcept {
    if (!mesh || mesh->active_face_count == 0u) {
        return 1.0f;
    }
    const uint32_t n = std::min(mesh->active_face_count, kMaxReshapeFaces);
    float max_area = 0.0f;
    for (uint32_t f = 0; f < n; ++f) {
        max_area = std::max(max_area, mesh->faces[f].bounding_area);
    }
    if (max_area <= 1e-5f) {
        return 1.0f;
    }
    const float t = std::clamp((max_area - 0.003f) / (0.022f - 0.003f), 0.0f, 1.0f);
    const float smooth_t = t * t * (3.0f - 2.0f * t);
    return 0.55f + 0.45f * smooth_t;
}

class ScopedEglContext {
public:
    ScopedEglContext(
        EglDispatch& egl,
        EGLDisplay dpy,
        EGLSurface draw_surf,
        EGLSurface read_surf,
        EGLContext ctx) noexcept
        : egl_(egl), target_dpy_(dpy), target_ctx_(ctx) {
        if (!egl_.eglGetCurrentContext || !egl_.eglMakeCurrent || dpy == kEglNoDisplay || ctx == kEglNoContext) {
            return;
        }
        prev_ctx_ = egl_.eglGetCurrentContext();
        if (prev_ctx_ == target_ctx_) {
            active_ = true;
            return;
        }
        prev_dpy_ = egl_.eglGetCurrentDisplay();
        if (prev_ctx_ != kEglNoContext && egl_.eglGetCurrentSurface) {
            prev_draw_ = egl_.eglGetCurrentSurface(0x3059 /* EGL_DRAW */);
            prev_read_ = egl_.eglGetCurrentSurface(0x305A /* EGL_READ */);
        }
        if (egl_.eglMakeCurrent(dpy, draw_surf, read_surf, ctx) == kEglTrue) {
            active_ = true;
            switched_ = true;
        }
    }

    ~ScopedEglContext() {
        if (switched_ && egl_.eglMakeCurrent) {
            if (prev_ctx_ != kEglNoContext && prev_dpy_ != kEglNoDisplay) {
                egl_.eglMakeCurrent(prev_dpy_, prev_draw_, prev_read_, prev_ctx_);
            } else {
                egl_.eglMakeCurrent(target_dpy_, kEglNoSurface, kEglNoSurface, kEglNoContext);
            }
        }
    }

    [[nodiscard]] bool IsActive() const noexcept { return active_; }

private:
    EglDispatch& egl_;
    EGLDisplay target_dpy_ = kEglNoDisplay;
    EGLContext target_ctx_ = kEglNoContext;
    EGLDisplay prev_dpy_ = kEglNoDisplay;
    EGLSurface prev_draw_ = kEglNoSurface;
    EGLSurface prev_read_ = kEglNoSurface;
    EGLContext prev_ctx_ = kEglNoContext;
    bool active_ = false;
    bool switched_ = false;
};

} // namespace

struct GlDesktopEffectRenderer::Impl {
    mutable std::mutex mutex;

    bool initialized = false;
    bool using_surfaceless = false;
    bool using_es3 = false;
    bool has_dmabuf_import = false;
    bool has_dmabuf_export = false;
    bool has_fence_sync = false;
    bool has_native_fence_fd = false;
    bool has_oes_external = false;

    EglDispatch egl{};
    GlDispatch gl{};

    EGLDisplay display = kEglNoDisplay;
    EGLConfig config = kEglNoConfigKhr;
    EGLContext context = kEglNoContext;
    EGLSurface pbuffer_surface = kEglNoSurface;

    GLuint vao_empty = 0;
    GLuint vao_mesh = 0;
    GLuint vbo_mesh = 0;
    GLuint ebo_mesh = 0;

    // Programs
    GLuint prog_prepass_skin_down = 0;
    GLuint prog_prepass_skin_guided = 0;
    GLuint prog_pass1 = 0;
    GLuint prog_pass2 = 0;
    GLuint prog_mask_ema = 0;
    GLuint prog_kdown = 0;
    GLuint prog_kdown_bg_premul = 0;
    GLuint prog_kup = 0;
    GLuint prog_pass3 = 0;
    GLuint prog_oes_blit = 0;

    // Uniform locations (cached once at link)
    struct {
        GLint plane0 = -1, plane1 = -1, plane2 = -1;
        GLint yuv_row0 = -1, yuv_row1 = -1, yuv_row2 = -1, yuv_offset = -1;
        GLint frame_size = -1, input_format = -1;
    } u_pdown;

    struct {
        GLint src = -1, kparams = -1;
    } u_pguided;

    struct {
        GLint plane0 = -1, plane1 = -1, plane2 = -1, lut = -1;
        GLint skin_lowfreq = -1, semantic_mask = -1;
        GLint yuv_row0 = -1, yuv_row1 = -1, yuv_row2 = -1, yuv_offset = -1;
        GLint beauty_params = -1, lut_params = -1, frame_size = -1;
        GLint active_faces = -1, beauty_enabled = -1;
        GLint adv_params = -1, adapt_params = -1, extra_flags = -1;
        GLint ellipses = -1, ellipse_trig = -1;
    } u1;

    struct {
        GLint color = -1, mask = -1, eye_warps = -1, frame_info = -1;
    } u2;

    struct {
        GLint curr_mask = -1, prev_mask = -1, has_prev = -1;
    } u_ema;

    struct {
        GLint src = -1, kparams = -1;
    } u_kdown, u_kup;

    struct {
        GLint src = -1, mask = -1, kparams = -1;
    } u_kdown_premul;

    struct {
        GLint fg = -1, mask = -1, blur = -1, bg_image = -1;
        GLint bg_params = -1, tex_info = -1, bg_uv_xform = -1, flags = -1;
    } u3;

    // Intermediate GPU render targets
    GlRenderTarget rt_skin_down_half{};
    GlRenderTarget rt_skin_lowfreq{};
    GlRenderTarget rt_pass1{};
    GlRenderTarget rt_pass2_color{};
    GlRenderTarget rt_pass2_mask{};
    GLuint fbo_pass2_mrt = 0;
    bool fbo_pass2_mrt_has_mask = false;
    GlRenderTarget rt_pass2_alt_color{};
    GlRenderTarget rt_pass2_alt_mask{};
    GlRenderTarget rt_kawase_down1{};
    GlRenderTarget rt_kawase_down2{};
    GlRenderTarget rt_kawase_down3{};
    GlRenderTarget rt_kawase_up2{};
    GlRenderTarget rt_kawase_up1{};
    GlRenderTarget rt_oes_in{};

    // Dual-slot 640x360 FBO + PBO async inference downsample ring
    GlRenderTarget rt_infer_640x360{};
    std::array<GLuint, 2> pbo_infer{0, 0};
    std::array<GLsync, 2> pbo_infer_sync{nullptr, nullptr};
    std::array<bool, 2> pbo_infer_pending{false, false};
    std::array<int64_t, 2> pbo_infer_ts{0, 0};
    std::array<uint32_t, 2> pbo_infer_rot{0, 0};
    std::array<uint32_t, 2> pbo_infer_w{0, 0};
    std::array<uint32_t, 2> pbo_infer_h{0, 0};
    std::array<GLsizeiptr, 2> pbo_infer_bytes{0, 0};
    uint32_t infer_write_slot = 0;

    GlDynamicTexture tex_seg_raw{};
    GlDynamicTexture tex_semantic_mask{};
    std::array<GlRenderTarget, 2> rt_mask_ema{};
    uint32_t mask_ema_index = 0;
    bool mask_ema_valid = false;

    GlDynamicTexture tex_bg_image{};
    GlDynamicTexture tex_lut{};
    std::array<GlDynamicTexture, 3> cpu_upload_planes{};
    GLuint tex_dmabuf_import = 0;

    // Bounded 4-slot FBO/texture output pool
    std::array<GlOutputPoolSlot, kMaxPoolSlots> output_pool{};

    // Lazily allocated ONLY inside ProcessCpuToCpuFallback()
    std::vector<uint8_t> fallback_cpu_buf{};

    EffectRenderDiagnostics diag{};

    ~Impl() {
        ShutdownLocked();
    }

    GLuint CompileShader(GLenum type, const char* prefix, const char* body, std::string* out_error) {
        const GLuint s = gl.CreateShader(type);
        if (!s) return 0;
        const char* sources[2] = {prefix, body};
        gl.ShaderSource(s, 2, sources, nullptr);
        gl.CompileShader(s);
        GLint ok = 0;
        gl.GetShaderiv(s, kGlCompileStatus, &ok);
        if (!ok) {
            if (out_error) {
                GLint len = 0;
                gl.GetShaderiv(s, kGlInfoLogLength, &len);
                std::string log(static_cast<size_t>((std::max)(len, 1)), '\0');
                if (len > 0) gl.GetShaderInfoLog(s, len, nullptr, log.data());
                *out_error = "GLSL compile failed: " + log;
            }
            gl.DeleteShader(s);
            return 0;
        }
        return s;
    }

    GLuint LinkProgram(const char* prefix, const char* vs_body, const char* fs_body, std::string* out_error) {
        const GLuint vs = CompileShader(kGlVertexShader, prefix, vs_body, out_error);
        if (!vs) return 0;
        const GLuint fs = CompileShader(kGlFragmentShader, prefix, fs_body, out_error);
        if (!fs) {
            gl.DeleteShader(vs);
            return 0;
        }
        const GLuint prog = gl.CreateProgram();
        gl.AttachShader(prog, vs);
        gl.AttachShader(prog, fs);
        gl.LinkProgram(prog);
        gl.DeleteShader(vs);
        gl.DeleteShader(fs);

        GLint linked = 0;
        gl.GetProgramiv(prog, kGlLinkStatus, &linked);
        if (!linked) {
            if (out_error) {
                GLint len = 0;
                gl.GetProgramiv(prog, kGlInfoLogLength, &len);
                std::string log(static_cast<size_t>((std::max)(len, 1)), '\0');
                if (len > 0) gl.GetProgramInfoLog(prog, len, nullptr, log.data());
                *out_error = "GLSL link failed: " + log;
            }
            gl.DeleteProgram(prog);
            return 0;
        }
        return prog;
    }

    bool AcquireEglDisplay(std::string* out_error) {
        const char* client_exts = egl.eglQueryString ? egl.eglQueryString(kEglNoDisplay, kEglExtensions) : nullptr;

        // 1. Surfaceless Mesa (works cleanly under X11, Wayland, and headless VMs)
        if (HasExtension(client_exts, "EGL_MESA_platform_surfaceless")) {
            if (egl.eglGetPlatformDisplay) {
                display = egl.eglGetPlatformDisplay(kEglPlatformSurfacelessMesa, nullptr, nullptr);
            } else if (egl.eglGetPlatformDisplayEXT) {
                display = egl.eglGetPlatformDisplayEXT(kEglPlatformSurfacelessMesa, nullptr, nullptr);
            }
            if (display != kEglNoDisplay) {
                EGLint maj = 0, min = 0;
                if (egl.eglInitialize(display, &maj, &min) == kEglTrue) {
                    return true;
                }
                display = kEglNoDisplay;
            }
        }

        // 2. EGL_EXT_platform_device (NVIDIA / headless DRM devices)
        if (HasExtension(client_exts, "EGL_EXT_platform_device") && egl.eglQueryDevicesEXT) {
            EGLint num_devs = 0;
            if (egl.eglQueryDevicesEXT(0, nullptr, &num_devs) == kEglTrue && num_devs > 0) {
                std::vector<EGLDeviceEXT> devs(static_cast<size_t>(num_devs));
                if (egl.eglQueryDevicesEXT(num_devs, devs.data(), &num_devs) == kEglTrue) {
                    for (EGLint i = 0; i < num_devs; ++i) {
                        EGLDisplay cand = kEglNoDisplay;
                        if (egl.eglGetPlatformDisplay) {
                            cand = egl.eglGetPlatformDisplay(kEglPlatformDeviceExt, devs[static_cast<size_t>(i)], nullptr);
                        } else if (egl.eglGetPlatformDisplayEXT) {
                            cand = egl.eglGetPlatformDisplayEXT(kEglPlatformDeviceExt, devs[static_cast<size_t>(i)], nullptr);
                        }
                        if (cand != kEglNoDisplay) {
                            EGLint maj = 0, min = 0;
                            if (egl.eglInitialize(cand, &maj, &min) == kEglTrue) {
                                display = cand;
                                return true;
                            }
                        }
                    }
                }
            }
        }

        // 3. Default display fallback (with PBuffer)
        display = egl.eglGetDisplay(nullptr);
        if (display != kEglNoDisplay) {
            EGLint maj = 0, min = 0;
            if (egl.eglInitialize(display, &maj, &min) == kEglTrue) {
                return true;
            }
            display = kEglNoDisplay;
        }

        if (out_error) {
            *out_error = "Failed to initialize offscreen EGL display (X11/Wayland/headless)";
        }
        return false;
    }

    bool CreateEglContextInternal(std::string* out_error) {
        if (!egl.Load()) {
            if (out_error) *out_error = "Failed to dlopen libEGL.so.1";
            return false;
        }
        if (!AcquireEglDisplay(out_error)) {
            egl.Unload();
            return false;
        }

        const char* dpy_exts = egl.eglQueryString(display, kEglExtensions);
        const bool can_surfaceless = HasExtension(dpy_exts, "EGL_KHR_surfaceless_context");
        const bool no_config_ctx = HasExtension(dpy_exts, "EGL_KHR_no_config_context");
        has_dmabuf_import =
            HasExtension(dpy_exts, "EGL_KHR_image_base") &&
            HasExtension(dpy_exts, "EGL_EXT_image_dma_buf_import") &&
            egl.eglCreateImageKHR && egl.eglDestroyImageKHR;
        has_dmabuf_export =
            HasExtension(dpy_exts, "EGL_KHR_image_base") &&
            HasExtension(dpy_exts, "EGL_MESA_image_dma_buf_export") &&
            egl.eglCreateImageKHR && egl.eglDestroyImageKHR &&
            egl.eglExportDMABUFImageQueryMESA && egl.eglExportDMABUFImageMESA;
        has_fence_sync = HasExtension(dpy_exts, "EGL_KHR_fence_sync") && egl.eglCreateSyncKHR && egl.eglDestroySyncKHR;
        has_native_fence_fd =
            has_fence_sync &&
            HasExtension(dpy_exts, "EGL_ANDROID_native_fence_sync") &&
            egl.eglDupNativeFenceFDANDROID;

        auto try_api = [&](bool want_es3) -> bool {
            const EGLenum api = want_es3 ? kEglOpenglEsApi : kEglOpenglApi;
            if (egl.eglBindAPI(api) != kEglTrue) {
                return false;
            }

            EGLConfig chosen_cfg = kEglNoConfigKhr;
            EGLint num_cfg = 0;
            if (!can_surfaceless || !no_config_ctx) {
                const EGLint render_bit = want_es3 ? kEglOpenglEs3Bit : kEglOpenglBit;
                const EGLint attribs_pbuf[] = {
                    kEglSurfaceType, kEglPbufferBit,
                    kEglRenderableType, render_bit,
                    kEglRedSize, 8,
                    kEglGreenSize, 8,
                    kEglBlueSize, 8,
                    kEglAlphaSize, 8,
                    kEglNone
                };
                if (egl.eglChooseConfig(display, attribs_pbuf, &chosen_cfg, 1, &num_cfg) != kEglTrue || num_cfg == 0) {
                    const EGLint attribs_any[] = {
                        kEglSurfaceType, kEglDontCare,
                        kEglRenderableType, want_es3 ? kEglOpenglEs2Bit : kEglOpenglBit,
                        kEglRedSize, 8,
                        kEglGreenSize, 8,
                        kEglBlueSize, 8,
                        kEglAlphaSize, 8,
                        kEglNone
                    };
                    if (egl.eglChooseConfig(display, attribs_any, &chosen_cfg, 1, &num_cfg) != kEglTrue || num_cfg == 0) {
                        if (!no_config_ctx) return false;
                        chosen_cfg = kEglNoConfigKhr;
                    }
                }
            }

            EGLContext ctx = kEglNoContext;
            if (want_es3) {
                const EGLint ctx_es3[] = {kEglContextClientVersion, 3, kEglNone};
                ctx = egl.eglCreateContext(display, chosen_cfg, kEglNoContext, ctx_es3);
            } else {
                const EGLint ctx_gl33[] = {
                    kEglContextMajorVersion, 3,
                    kEglContextMinorVersion, 3,
                    kEglContextOpenglProfileMask, kEglContextOpenglCoreProfileBit,
                    kEglNone
                };
                ctx = egl.eglCreateContext(display, chosen_cfg, kEglNoContext, ctx_gl33);
                if (ctx == kEglNoContext) {
                    const EGLint ctx_plain[] = {kEglNone};
                    ctx = egl.eglCreateContext(display, chosen_cfg, kEglNoContext, ctx_plain);
                }
            }
            if (ctx == kEglNoContext) {
                return false;
            }

            // Surfaceless first, then 1x1 PBuffer fallback
            EGLSurface surf = kEglNoSurface;
            bool surfaceless_ok = false;
            if (can_surfaceless) {
                ScopedEglContext probe(egl, display, kEglNoSurface, kEglNoSurface, ctx);
                if (probe.IsActive()) {
                    surfaceless_ok = true;
                }
            }
            if (!surfaceless_ok) {
                if (chosen_cfg == kEglNoConfigKhr) {
                    const EGLint attribs_pbuf[] = {
                        kEglSurfaceType, kEglPbufferBit,
                        kEglRenderableType, want_es3 ? kEglOpenglEs2Bit : kEglOpenglBit,
                        kEglNone
                    };
                    egl.eglChooseConfig(display, attribs_pbuf, &chosen_cfg, 1, &num_cfg);
                }
                if (chosen_cfg != kEglNoConfigKhr) {
                    const EGLint pb_attribs[] = {kEglWidth, 1, kEglHeight, 1, kEglNone};
                    surf = egl.eglCreatePbufferSurface(display, chosen_cfg, pb_attribs);
                }
                if (surf == kEglNoSurface) {
                    egl.eglDestroyContext(display, ctx);
                    return false;
                }
            }

            config = chosen_cfg;
            context = ctx;
            pbuffer_surface = surf;
            using_surfaceless = surfaceless_ok;
            using_es3 = want_es3;
            return true;
        };

        if (!try_api(true) && !try_api(false)) {
            if (out_error) *out_error = "Failed to create EGL ES 3.0 or GL 3.3 offscreen context";
            ShutdownLocked();
            return false;
        }

        if (!gl.Load(egl, using_es3)) {
            if (out_error) *out_error = "Failed to resolve OpenGL/GLES3 entry points";
            ShutdownLocked();
            return false;
        }

        ScopedEglContext guard(egl, display, pbuffer_surface, pbuffer_surface, context);
        if (!guard.IsActive()) {
            if (out_error) *out_error = "eglMakeCurrent failed during initialization";
            ShutdownLocked();
            return false;
        }

        const auto* ver_str = reinterpret_cast<const char*>(gl.GetString(kGlVersion));
        if (!ver_str) {
            if (out_error) *out_error = "glGetString(GL_VERSION) returned null";
            ShutdownLocked();
            return false;
        }
        GLint maj = 0, min = 0;
        gl.GetIntegerv(kGlMajorVersion, &maj);
        gl.GetIntegerv(kGlMinorVersion, &min);
        if (maj < 3 || (!using_es3 && maj == 3 && min < 3)) {
            if (out_error) *out_error = std::string("GL version too old: ") + ver_str;
            ShutdownLocked();
            return false;
        }

        gl.ProbeRobustness(egl);
        has_oes_external = false;
        if (using_es3) {
            GLint ext_count = 0;
            gl.GetIntegerv(kGlNumExtensions, &ext_count);
            for (GLint i = 0; i < ext_count; ++i) {
                const auto* ext = reinterpret_cast<const char*>(gl.GetStringi(kGlExtensions, GLuint(i)));
                if (ext && std::strcmp(ext, "GL_OES_EGL_image_external_essl3") == 0) {
                    has_oes_external = true;
                    break;
                }
            }
        }

        if (!BuildShadersAndGeometry(out_error)) {
            ShutdownLocked();
            return false;
        }

        initialized = true;
        diag.initialized = true;
        diag.dmabuf_export_supported = has_dmabuf_export;
        diag.using_surfaceless_egl = using_surfaceless;
        diag.using_es3 = using_es3;
        return true;
    }

    bool BuildShadersAndGeometry(std::string* out_error) {
        const char* prefix = using_es3
            ? "#version 300 es\nprecision highp float;\nprecision highp int;\n"
            : "#version 330 core\n";

        prog_prepass_skin_down = LinkProgram(prefix, kGlslVsFullscreen, kGlslFsPrePassSkinDown, out_error);
        prog_prepass_skin_guided = LinkProgram(prefix, kGlslVsFullscreen, kGlslFsPrePassSkinGuided, out_error);
        prog_pass1 = LinkProgram(prefix, kGlslVsFullscreen, kGlslFsPass1Beauty, out_error);
        prog_pass2 = LinkProgram(prefix, kGlslVsMeshWarp, kGlslFsPass2Reshape, out_error);
        prog_mask_ema = LinkProgram(prefix, kGlslVsFullscreen, kGlslFsMaskTemporalEma, out_error);
        prog_kdown = LinkProgram(prefix, kGlslVsFullscreen, kGlslFsKawaseDown, out_error);
        prog_kdown_bg_premul = LinkProgram(prefix, kGlslVsFullscreen, kGlslFsKawaseDownBgPremul, out_error);
        prog_kup = LinkProgram(prefix, kGlslVsFullscreen, kGlslFsKawaseUp, out_error);
        prog_pass3 = LinkProgram(prefix, kGlslVsFullscreen, kGlslFsPass3Composite, out_error);
        if (!prog_prepass_skin_down || !prog_prepass_skin_guided ||
            !prog_pass1 || !prog_pass2 || !prog_mask_ema ||
            !prog_kdown || !prog_kdown_bg_premul || !prog_kup || !prog_pass3) {
            return false;
        }

        if (using_es3 && has_oes_external) {
            // Version directive must be first line; only compile OES helper if supported.
            const char* oes_prefix = "#version 300 es\n";
            const char* oes_vs = "precision highp float;\n"
                                 "out vec2 v_uv;\n"
                                 "void main() {\n"
                                 "  vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));\n"
                                 "  v_uv = p;\n"
                                 "  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
                                 "}\n";
            prog_oes_blit = LinkProgram(oes_prefix, oes_vs, kGlslFsOesBlit, nullptr);
        }

        u_pdown.plane0 = gl.GetUniformLocation(prog_prepass_skin_down, "u_plane0");
        u_pdown.plane1 = gl.GetUniformLocation(prog_prepass_skin_down, "u_plane1");
        u_pdown.plane2 = gl.GetUniformLocation(prog_prepass_skin_down, "u_plane2");
        u_pdown.yuv_row0 = gl.GetUniformLocation(prog_prepass_skin_down, "u_yuv_row0");
        u_pdown.yuv_row1 = gl.GetUniformLocation(prog_prepass_skin_down, "u_yuv_row1");
        u_pdown.yuv_row2 = gl.GetUniformLocation(prog_prepass_skin_down, "u_yuv_row2");
        u_pdown.yuv_offset = gl.GetUniformLocation(prog_prepass_skin_down, "u_yuv_offset");
        u_pdown.frame_size = gl.GetUniformLocation(prog_prepass_skin_down, "u_frame_size");
        u_pdown.input_format = gl.GetUniformLocation(prog_prepass_skin_down, "u_input_format");

        u_pguided.src = gl.GetUniformLocation(prog_prepass_skin_guided, "u_src");
        u_pguided.kparams = gl.GetUniformLocation(prog_prepass_skin_guided, "u_kparams");

        u1.plane0 = gl.GetUniformLocation(prog_pass1, "u_plane0");
        u1.plane1 = gl.GetUniformLocation(prog_pass1, "u_plane1");
        u1.plane2 = gl.GetUniformLocation(prog_pass1, "u_plane2");
        u1.lut = gl.GetUniformLocation(prog_pass1, "u_lut");
        u1.skin_lowfreq = gl.GetUniformLocation(prog_pass1, "u_skin_lowfreq");
        u1.semantic_mask = gl.GetUniformLocation(prog_pass1, "u_semantic_mask");
        u1.yuv_row0 = gl.GetUniformLocation(prog_pass1, "u_yuv_row0");
        u1.yuv_row1 = gl.GetUniformLocation(prog_pass1, "u_yuv_row1");
        u1.yuv_row2 = gl.GetUniformLocation(prog_pass1, "u_yuv_row2");
        u1.yuv_offset = gl.GetUniformLocation(prog_pass1, "u_yuv_offset");
        u1.beauty_params = gl.GetUniformLocation(prog_pass1, "u_beauty_params");
        u1.lut_params = gl.GetUniformLocation(prog_pass1, "u_lut_params");
        u1.frame_size = gl.GetUniformLocation(prog_pass1, "u_frame_size");
        u1.active_faces = gl.GetUniformLocation(prog_pass1, "u_active_faces");
        u1.beauty_enabled = gl.GetUniformLocation(prog_pass1, "u_beauty_enabled");
        u1.adv_params = gl.GetUniformLocation(prog_pass1, "u_adv_params");
        u1.adapt_params = gl.GetUniformLocation(prog_pass1, "u_adapt_params");
        u1.extra_flags = gl.GetUniformLocation(prog_pass1, "u_extra_flags");
        u1.ellipses = gl.GetUniformLocation(prog_pass1, "u_ellipses");
        u1.ellipse_trig = gl.GetUniformLocation(prog_pass1, "u_ellipse_trig");

        u2.color = gl.GetUniformLocation(prog_pass2, "u_color");
        u2.mask = gl.GetUniformLocation(prog_pass2, "u_mask");
        u2.eye_warps = gl.GetUniformLocation(prog_pass2, "u_eye_warps");
        u2.frame_info = gl.GetUniformLocation(prog_pass2, "u_frame_info");

        u_ema.curr_mask = gl.GetUniformLocation(prog_mask_ema, "u_curr_mask");
        u_ema.prev_mask = gl.GetUniformLocation(prog_mask_ema, "u_prev_mask");
        u_ema.has_prev = gl.GetUniformLocation(prog_mask_ema, "u_has_prev");

        u_kdown.src = gl.GetUniformLocation(prog_kdown, "u_src");
        u_kdown.kparams = gl.GetUniformLocation(prog_kdown, "u_kparams");
        u_kdown_premul.src = gl.GetUniformLocation(prog_kdown_bg_premul, "u_src");
        u_kdown_premul.mask = gl.GetUniformLocation(prog_kdown_bg_premul, "u_mask");
        u_kdown_premul.kparams = gl.GetUniformLocation(prog_kdown_bg_premul, "u_kparams");
        u_kup.src = gl.GetUniformLocation(prog_kup, "u_src");
        u_kup.kparams = gl.GetUniformLocation(prog_kup, "u_kparams");

        u3.fg = gl.GetUniformLocation(prog_pass3, "u_fg");
        u3.mask = gl.GetUniformLocation(prog_pass3, "u_mask");
        u3.blur = gl.GetUniformLocation(prog_pass3, "u_blur");
        u3.bg_image = gl.GetUniformLocation(prog_pass3, "u_bg_image");
        u3.bg_params = gl.GetUniformLocation(prog_pass3, "u_bg_params");
        u3.tex_info = gl.GetUniformLocation(prog_pass3, "u_tex_info");
        u3.bg_uv_xform = gl.GetUniformLocation(prog_pass3, "u_bg_uv_xform");
        u3.flags = gl.GetUniformLocation(prog_pass3, "u_flags");

        gl.GenVertexArrays(1, &vao_empty);
        gl.GenVertexArrays(1, &vao_mesh);
        gl.GenBuffers(1, &vbo_mesh);
        gl.GenBuffers(1, &ebo_mesh);

        gl.BindVertexArray(vao_mesh);
        gl.BindBuffer(kGlArrayBuffer, vbo_mesh);
        gl.BufferData(
            kGlArrayBuffer,
            static_cast<GLsizeiptr>(kReshapeMeshVertexCount * sizeof(ReshapeMeshVertex)),
            nullptr,
            kGlDynamicDraw);
        gl.EnableVertexAttribArray(0);
        gl.VertexAttribPointer(0, 2, kGlFloat, 0, sizeof(ReshapeMeshVertex), reinterpret_cast<const void*>(0));
        gl.EnableVertexAttribArray(1);
        gl.VertexAttribPointer(1, 2, kGlFloat, 0, sizeof(ReshapeMeshVertex), reinterpret_cast<const void*>(8));

        const auto& indices = FaceReshapeMeshSolver::TriangleIndices();
        gl.BindBuffer(kGlElementArrayBuffer, ebo_mesh);
        gl.BufferData(
            kGlElementArrayBuffer,
            static_cast<GLsizeiptr>(indices.size() * sizeof(uint16_t)),
            indices.data(),
            kGlStaticDraw);
        gl.BindVertexArray(0);

        return true;
    }

    void ReleaseAsyncInferResourcesLocked() noexcept {
        rt_infer_640x360.Destroy(gl);
        for (size_t i = 0; i < 2; ++i) {
            if (!gl.context_lost && pbo_infer_sync[i] && gl.DeleteSync) {
                gl.DeleteSync(pbo_infer_sync[i]);
            }
            pbo_infer_sync[i] = nullptr;
            if (!gl.context_lost && pbo_infer[i] && gl.DeleteBuffers) {
                gl.DeleteBuffers(1, &pbo_infer[i]);
            }
            pbo_infer[i] = 0;
            pbo_infer_pending[i] = false;
            pbo_infer_ts[i] = 0;
            pbo_infer_rot[i] = 0;
            pbo_infer_w[i] = 0;
            pbo_infer_h[i] = 0;
            pbo_infer_bytes[i] = 0;
        }
        infer_write_slot = 0;
    }

    bool EnsureAsyncInferPbo(uint32_t slot, GLsizeiptr req_bytes) {
        const uint32_t idx = slot & 1u;
        if (pbo_infer[idx] == 0) {
            gl.GenBuffers(1, &pbo_infer[idx]);
            if (!pbo_infer[idx]) {
                return false;
            }
            pbo_infer_bytes[idx] = 0;
        }
        if (pbo_infer_bytes[idx] != req_bytes) {
            gl.BindBuffer(kGlPixelPackBuffer, pbo_infer[idx]);
            gl.BufferData(kGlPixelPackBuffer, req_bytes, nullptr, kGlStreamRead);
            gl.BindBuffer(kGlPixelPackBuffer, 0);
            pbo_infer_bytes[idx] = req_bytes;
            pbo_infer_w[idx] = 0;
            pbo_infer_h[idx] = 0;
            pbo_infer_pending[idx] = false;
        }
        return true;
    }

    void ShutdownLocked() noexcept {
        if (display != kEglNoDisplay && context != kEglNoContext && egl.eglMakeCurrent) {
            ScopedEglContext guard(egl, display, pbuffer_surface, pbuffer_surface, context);
            if (!guard.IsActive()) {
                gl.context_lost = true;
            }
            rt_skin_down_half.Destroy(gl);
            rt_skin_lowfreq.Destroy(gl);
            rt_pass1.Destroy(gl);
            rt_pass2_color.Destroy(gl);
            rt_pass2_mask.Destroy(gl);
            if (!gl.context_lost && fbo_pass2_mrt) {
                gl.DeleteFramebuffers(1, &fbo_pass2_mrt);
            }
            fbo_pass2_mrt = 0;
            fbo_pass2_mrt_has_mask = false;
            rt_pass2_alt_color.Destroy(gl);
            rt_pass2_alt_mask.Destroy(gl);
            rt_kawase_down1.Destroy(gl);
            rt_kawase_down2.Destroy(gl);
            rt_kawase_down3.Destroy(gl);
            rt_kawase_up2.Destroy(gl);
            rt_kawase_up1.Destroy(gl);
            rt_oes_in.Destroy(gl);
            ReleaseAsyncInferResourcesLocked();
            tex_seg_raw.Destroy(gl);
            tex_semantic_mask.Destroy(gl);
            for (auto& rt : rt_mask_ema) rt.Destroy(gl);
            tex_bg_image.Destroy(gl);
            tex_lut.Destroy(gl);
            for (auto& p : cpu_upload_planes) p.Destroy(gl);
            if (!gl.context_lost && tex_dmabuf_import) {
                gl.DeleteTextures(1, &tex_dmabuf_import);
            }
            tex_dmabuf_import = 0;
            for (auto& slot : output_pool) {
                slot.Destroy(egl, display, gl);
            }

            if (!gl.context_lost) {
                if (prog_prepass_skin_down) gl.DeleteProgram(prog_prepass_skin_down);
                if (prog_prepass_skin_guided) gl.DeleteProgram(prog_prepass_skin_guided);
                if (prog_pass1) gl.DeleteProgram(prog_pass1);
                if (prog_pass2) gl.DeleteProgram(prog_pass2);
                if (prog_mask_ema) gl.DeleteProgram(prog_mask_ema);
                if (prog_kdown) gl.DeleteProgram(prog_kdown);
                if (prog_kdown_bg_premul) gl.DeleteProgram(prog_kdown_bg_premul);
                if (prog_kup) gl.DeleteProgram(prog_kup);
                if (prog_pass3) gl.DeleteProgram(prog_pass3);
                if (prog_oes_blit) gl.DeleteProgram(prog_oes_blit);
                if (vao_empty) gl.DeleteVertexArrays(1, &vao_empty);
                if (vao_mesh) gl.DeleteVertexArrays(1, &vao_mesh);
                if (vbo_mesh) gl.DeleteBuffers(1, &vbo_mesh);
                if (ebo_mesh) gl.DeleteBuffers(1, &ebo_mesh);
            }
        } else {
            gl.context_lost = true;
            ReleaseAsyncInferResourcesLocked();
            for (auto& slot : output_pool) {
                slot.Destroy(egl, display, gl);
            }
        }

        prog_prepass_skin_down = prog_prepass_skin_guided = 0;
        prog_pass1 = prog_pass2 = prog_mask_ema = prog_kdown = prog_kdown_bg_premul = prog_kup = prog_pass3 = prog_oes_blit = 0;
        vao_empty = vao_mesh = vbo_mesh = ebo_mesh = 0;
        mask_ema_index = 0;
        mask_ema_valid = false;
        std::vector<uint8_t>{}.swap(fallback_cpu_buf);

        if (display != kEglNoDisplay) {
            if (pbuffer_surface != kEglNoSurface && egl.eglDestroySurface) {
                egl.eglDestroySurface(display, pbuffer_surface);
            }
            if (context != kEglNoContext && egl.eglDestroyContext) {
                egl.eglDestroyContext(display, context);
            }
            // The EGLDisplay is shared with other renderers and potentially Qt.
            // This instance owns only its context, surface and GL objects.
        }
        pbuffer_surface = kEglNoSurface;
        context = kEglNoContext;
        display = kEglNoDisplay;

        gl.Unload();
        egl.Unload();
        initialized = false;
        diag.initialized = false;
        diag.active_pool_slots = 0;
    }

    bool AttemptContextRecoveryLocked(std::string* out_error) {
        ShutdownLocked();
        ++diag.device_recovery_count;
        return CreateEglContextInternal(out_error);
    }

    bool EnsureRenderTarget(GlRenderTarget& rt, uint32_t w, uint32_t h, GLint internal_fmt) {
        const uint32_t rw = (std::max)(1u, w);
        const uint32_t rh = (std::max)(1u, h);
        if (rt.fbo && rt.tex && rt.width == rw && rt.height == rh && rt.internal_fmt == internal_fmt) {
            return true;
        }
        rt.Destroy(gl);
        gl.GenTextures(1, &rt.tex);
        gl.BindTexture(kGlTexture2d, rt.tex);
        gl.TexParameteri(kGlTexture2d, kGlTextureMinFilter, kGlLinear);
        gl.TexParameteri(kGlTexture2d, kGlTextureMagFilter, kGlLinear);
        gl.TexParameteri(kGlTexture2d, kGlTextureWrapS, kGlClampToEdge);
        gl.TexParameteri(kGlTexture2d, kGlTextureWrapT, kGlClampToEdge);
        const GLenum ext_fmt = (internal_fmt == kGlR8) ? kGlRed : kGlRgba;
        gl.TexImage2D(kGlTexture2d, 0, internal_fmt, GLsizei(rw), GLsizei(rh), 0, ext_fmt, kGlUnsignedByte, nullptr);

        gl.GenFramebuffers(1, &rt.fbo);
        gl.BindFramebuffer(kGlFramebuffer, rt.fbo);
        gl.FramebufferTexture2D(kGlFramebuffer, kGlColorAttachment0, kGlTexture2d, rt.tex, 0);
        if (gl.CheckFramebufferStatus(kGlFramebuffer) != kGlFramebufferComplete) {
            rt.Destroy(gl);
            return false;
        }
        rt.width = rw;
        rt.height = rh;
        rt.internal_fmt = internal_fmt;
        return true;
    }

    bool EnsureAndUploadDynamicTexture(
        GlDynamicTexture& tex,
        const uint8_t* data,
        uint32_t w,
        uint32_t h,
        uint32_t stride_bytes,
        uint64_t revision,
        GLint internal_fmt,
        GLenum ext_fmt,
        uint32_t components) {
        if (!data || w == 0 || h == 0 || stride_bytes < w * components) {
            return false;
        }
        const bool recreate = !tex.tex || tex.width != w || tex.height != h || tex.internal_fmt != internal_fmt;
        if (!recreate && revision != 0 && tex.revision == revision) {
            return true;
        }
        if (recreate) {
            tex.Destroy(gl);
            gl.GenTextures(1, &tex.tex);
            if (!tex.tex) {
                if (gl.GetError() == kGlContextLost) gl.context_lost = true;
                tex.Destroy(gl);
                return false;
            }
            gl.BindTexture(kGlTexture2d, tex.tex);
            gl.TexParameteri(kGlTexture2d, kGlTextureMinFilter, kGlLinear);
            gl.TexParameteri(kGlTexture2d, kGlTextureMagFilter, kGlLinear);
            gl.TexParameteri(kGlTexture2d, kGlTextureWrapS, kGlClampToEdge);
            gl.TexParameteri(kGlTexture2d, kGlTextureWrapT, kGlClampToEdge);
            gl.TexImage2D(kGlTexture2d, 0, internal_fmt, GLsizei(w), GLsizei(h), 0, ext_fmt, kGlUnsignedByte, nullptr);
            tex.width = w;
            tex.height = h;
            tex.internal_fmt = internal_fmt;
        } else {
            gl.BindTexture(kGlTexture2d, tex.tex);
        }

        gl.PixelStorei(kGlUnpackAlignment, 1);
        if (stride_bytes % components == 0) {
            gl.PixelStorei(kGlUnpackRowLength, GLint(stride_bytes / components));
            gl.TexSubImage2D(kGlTexture2d, 0, 0, 0, GLsizei(w), GLsizei(h), ext_fmt, kGlUnsignedByte, data);
        } else {
            gl.PixelStorei(kGlUnpackRowLength, 0);
            for (uint32_t y = 0; y < h; ++y) {
                gl.TexSubImage2D(
                    kGlTexture2d, 0, 0, GLint(y), GLsizei(w), 1, ext_fmt, kGlUnsignedByte,
                    data + size_t{y} * stride_bytes);
            }
        }
        gl.PixelStorei(kGlUnpackRowLength, 0);
        // Never mark a failed or partially updated texture current. The
        // same revision must be eligible for a full upload on the next frame.
        if (const auto error = gl.GetError(); error != kGlNoError) {
            if (error == kGlContextLost) gl.context_lost = true;
            tex.Destroy(gl);
            return false;
        }
        tex.revision = revision;
        return true;
    }

    GlOutputPoolSlot* AcquirePoolSlot(uint32_t w, uint32_t h) {
        for (auto& slot : output_pool) {
            bool slot_discarded = false;
            int wait_fence_fd = -1;
            if (slot.lease_state) {
                std::lock_guard<std::mutex> lock(slot.lease_state->mutex);
                if (slot.lease_state->in_use) {
                    continue;
                }
                if (slot.lease_state->discard) {
                    slot_discarded = true;
                    slot.lease_state->discard = false;
                }
                wait_fence_fd = slot.lease_state->retirement_fence_fd;
                slot.lease_state->retirement_fence_fd = -1;
            }
#if !defined(_WIN32)
            if (wait_fence_fd >= 0) {
                if (!slot_discarded && has_native_fence_fd && egl.eglCreateSyncKHR &&
                    egl.eglWaitSyncKHR && egl.eglDestroySyncKHR) {
                    const EGLint sync_attrs[] = {kEglSyncNativeFenceFdAndroid, wait_fence_fd, kEglNone};
                    EGLSyncKHR ret_sync = egl.eglCreateSyncKHR(
                        display, kEglSyncNativeFenceAndroid, sync_attrs);
                    if (ret_sync != kEglNoSyncKhr) {
                        egl.eglWaitSyncKHR(display, ret_sync, 0);
                        egl.eglDestroySyncKHR(display, ret_sync);
                        wait_fence_fd = -1;
                    } else {
                        ::close(wait_fence_fd);
                        wait_fence_fd = -1;
                        slot_discarded = true;
                    }
                } else {
                    ::close(wait_fence_fd);
                    wait_fence_fd = -1;
                }
            }
#endif

            if (!slot.tex || !slot.fbo || slot.width != w || slot.height != h || slot_discarded) {
                slot.Destroy(egl, display, gl);
                gl.GenTextures(1, &slot.tex);
                gl.BindTexture(kGlTexture2d, slot.tex);
                gl.TexParameteri(kGlTexture2d, kGlTextureMinFilter, kGlLinear);
                gl.TexParameteri(kGlTexture2d, kGlTextureMagFilter, kGlLinear);
                gl.TexParameteri(kGlTexture2d, kGlTextureWrapS, kGlClampToEdge);
                gl.TexParameteri(kGlTexture2d, kGlTextureWrapT, kGlClampToEdge);
                gl.TexImage2D(kGlTexture2d, 0, kGlRgba8, GLsizei(w), GLsizei(h), 0, kGlRgba, kGlUnsignedByte, nullptr);

                gl.GenFramebuffers(1, &slot.fbo);
                gl.BindFramebuffer(kGlFramebuffer, slot.fbo);
                gl.FramebufferTexture2D(kGlFramebuffer, kGlColorAttachment0, kGlTexture2d, slot.tex, 0);
                if (gl.CheckFramebufferStatus(kGlFramebuffer) != kGlFramebufferComplete) {
                    slot.Destroy(egl, display, gl);
                    return nullptr;
                }

                // Optional zero-copy DMA-BUF export hook
                if (has_dmabuf_export) {
                    const EGLint img_attrs[] = {kEglNone};
                    slot.egl_image = egl.eglCreateImageKHR(
                        display,
                        context,
                        kEglGlTexture2dKhr,
                        reinterpret_cast<EGLClientBuffer>(uintptr_t(slot.tex)),
                        img_attrs);
                    if (slot.egl_image != kEglNoImageKhr) {
                        int fourcc = 0;
                        int num_planes = 0;
                        uint64_t mod = 0;
                        int fd = -1;
                        EGLint stride = 0;
                        EGLint offset = 0;
                        if (egl.eglExportDMABUFImageQueryMESA(
                                display, slot.egl_image, &fourcc, &num_planes, &mod) == kEglTrue &&
                            num_planes >= 1 &&
                            egl.eglExportDMABUFImageMESA(
                                display, slot.egl_image, &fd, &stride, &offset) == kEglTrue &&
                            fd >= 0) {
                            slot.dmabuf_fd = fd;
                            slot.dmabuf_fourcc = static_cast<uint32_t>(fourcc);
                            slot.dmabuf_stride = static_cast<uint32_t>(stride);
                            slot.dmabuf_offset = static_cast<uint32_t>(offset);
                            slot.dmabuf_modifier = mod;
                        } else {
                            egl.eglDestroyImageKHR(display, slot.egl_image);
                            slot.egl_image = kEglNoImageKhr;
                        }
                    }
                }

                slot.width = w;
                slot.height = h;
                slot.allocation_id = g_gl_next_alloc_id.fetch_add(1u, std::memory_order_relaxed);
                slot.lease_state = std::make_shared<GlSlotLeaseState>();
                int32_t proxy_dmabuf_fd = -1;
#if !defined(_WIN32)
                if (slot.dmabuf_fd >= 0) {
                    proxy_dmabuf_fd = ::dup(slot.dmabuf_fd);
                }
#endif
                slot.release_proxy = new GlSlotReleaseProxy();
                slot.release_proxy->state = slot.lease_state;
                slot.release_proxy->dmabuf_fd = proxy_dmabuf_fd;
                slot.release_proxy->refcount.store(1u, std::memory_order_relaxed);
            }

            {
                std::lock_guard<std::mutex> lock(slot.lease_state->mutex);
                slot.lease_state->in_use = true;
            }
            uint32_t cnt = 0;
            for (const auto& s : output_pool) {
                if (s.tex) ++cnt;
            }
            diag.active_pool_slots = cnt;
            return &slot;
        }
        ++diag.pool_exhausted_drops;
        return nullptr;
    }

    bool ExecuteThreePassPipeline(
        GLuint in_tex0,
        GLuint in_tex1,
        GLuint in_tex2,
        uint32_t input_format,
        uint32_t width,
        uint32_t height,
        int64_t frame_timestamp_us,
        uint32_t frame_rotation_degrees,
        const EffectFrameParams& params,
        GlRenderTarget*& out_final_rt,
        GlRenderTarget*& out_final_mask,
        bool& out_blur_premul_bg,
        std::string* out_error) {
        out_final_rt = nullptr;
        out_final_mask = nullptr;
        out_blur_premul_bg = false;

        gl.Disable(kGlBlend);
        gl.Disable(kGlDepthTest);
        gl.Disable(kGlStencilTest);
        gl.Disable(kGlCullFace);
        gl.Disable(kGlScissorTest);

        if (!EnsureRenderTarget(rt_pass1, width, height, kGlRgba8)) {
            if (out_error) *out_error = "Failed to allocate GL Pass 1 RT";
            return false;
        }

        bool has_lut = false;
        uint32_t lut_grid = 64u;
        if (params.lut_image.rgba_data &&
            params.lut_image.width > 0 &&
            params.lut_image.height > 0 &&
            params.lut_image.stride_bytes >= params.lut_image.width * 4u) {
            if (EnsureAndUploadDynamicTexture(
                    tex_lut,
                    params.lut_image.rgba_data,
                    params.lut_image.width,
                    params.lut_image.height,
                    params.lut_image.stride_bytes,
                    params.lut_image.revision,
                    kGlRgba8,
                    kGlRgba,
                    4u)) {
                has_lut = true;
                lut_grid = InferGlLutGridSize(params.lut_image);
            }
        }

        bool has_semantic_mask = false;
        if (params.semantic_face_mask.rgba_data &&
            params.semantic_face_mask.width > 0 &&
            params.semantic_face_mask.height > 0 &&
            params.semantic_face_mask.stride_bytes >= params.semantic_face_mask.width * 4u) {
            if (EnsureAndUploadDynamicTexture(
                    tex_semantic_mask,
                    params.semantic_face_mask.rgba_data,
                    params.semantic_face_mask.width,
                    params.semantic_face_mask.height,
                    params.semantic_face_mask.stride_bytes,
                    params.semantic_face_mask.revision,
                    kGlRgba8,
                    kGlRgba,
                    4u)) {
                has_semantic_mask = true;
            } else {
                if (out_error) *out_error = "Failed to upload GL semantic mask";
                return false;
            }
        }

        float row0[4], row1[4], row2[4], offset[4];
        FillGlYuvMatrix(params.color_matrix, params.color_range, row0, row1, row2, offset);

        const auto& beauty = params.config.beauty;
        const float smooth_amt = std::clamp(beauty.smooth, 0.0f, 1.0f);
        const float whiten_amt = std::clamp(beauty.whiten, 0.0f, 1.0f);
        const float rosy_amt = std::clamp(beauty.rosiness, 0.0f, 1.0f);
        const float sharp_amt = std::clamp(beauty.sharpen, 0.0f, 1.0f);
        const float backlight_amt = std::clamp(beauty.backlight, 0.0f, 1.0f);
        const float under_eye_amt = std::clamp(beauty.under_eye, 0.0f, 1.0f);
        const float nasolabial_amt = std::clamp(beauty.nasolabial, 0.0f, 1.0f);
        const float under_eye_scale = std::max(under_eye_amt, nasolabial_amt);
        const float teeth_amt = std::clamp(beauty.teeth_whiten, 0.0f, 1.0f);
        const float eye_bright_amt = std::clamp(beauty.eye_brighten, 0.0f, 1.0f);
        const float est_noise = std::clamp(params.estimated_noise, 0.0f, 1.0f);

        auto draw_skin_down_to = [&](GlRenderTarget& dst_rt) {
            gl.BindFramebuffer(kGlFramebuffer, dst_rt.fbo);
            gl.Viewport(0, 0, GLsizei(dst_rt.width), GLsizei(dst_rt.height));
            gl.UseProgram(prog_prepass_skin_down);
            gl.ActiveTexture(kGlTexture0);
            gl.BindTexture(kGlTexture2d, in_tex0);
            gl.Uniform1i(u_pdown.plane0, 0);
            gl.ActiveTexture(kGlTexture0 + 1);
            gl.BindTexture(kGlTexture2d, in_tex1);
            gl.Uniform1i(u_pdown.plane1, 1);
            gl.ActiveTexture(kGlTexture0 + 2);
            gl.BindTexture(kGlTexture2d, in_tex2);
            gl.Uniform1i(u_pdown.plane2, 2);
            gl.Uniform4fv(u_pdown.yuv_row0, 1, row0);
            gl.Uniform4fv(u_pdown.yuv_row1, 1, row1);
            gl.Uniform4fv(u_pdown.yuv_row2, 1, row2);
            gl.Uniform4fv(u_pdown.yuv_offset, 1, offset);
            gl.Uniform4f(
                u_pdown.frame_size,
                static_cast<float>(width),
                static_cast<float>(height),
                1.0f / static_cast<float>(width),
                1.0f / static_cast<float>(height));
            gl.Uniform1i(u_pdown.input_format, GLint(input_format));
            gl.BindVertexArray(vao_empty);
            gl.DrawArrays(kGlTriangles, 0, 3);
        };

        // Optional dual-slot aspect-preserving FBO + PBO async inference downsample (raw pre-effect frame)
        if (params.request_async_inference_sample &&
            gl.MapBufferRange && gl.UnmapBuffer) {
            uint32_t inf_w = kGlAsyncInferWidth;
            uint32_t inf_h = kGlAsyncInferHeight;
            ComputeAspectPreservingInferenceSize(width, height, kGlAsyncInferWidth, &inf_w, &inf_h);
            const GLsizeiptr req_bytes = static_cast<GLsizeiptr>(size_t{inf_w} * inf_h * 4u);
            const uint32_t wslot = infer_write_slot & 1u;
            if (EnsureRenderTarget(rt_infer_640x360, inf_w, inf_h, kGlRgba8) &&
                EnsureAsyncInferPbo(wslot, req_bytes)) {
                draw_skin_down_to(rt_infer_640x360);

                gl.BindFramebuffer(kGlReadFramebuffer, rt_infer_640x360.fbo);
                gl.BindBuffer(kGlPixelPackBuffer, pbo_infer[wslot]);
                gl.PixelStorei(kGlPackAlignment, 1);
                gl.PixelStorei(kGlPackRowLength, 0);
                gl.ReadPixels(
                    0, 0, GLsizei(inf_w), GLsizei(inf_h),
                    kGlRgba, kGlUnsignedByte, nullptr);
                gl.BindBuffer(kGlPixelPackBuffer, 0);

                if (pbo_infer_sync[wslot] && gl.DeleteSync) {
                    gl.DeleteSync(pbo_infer_sync[wslot]);
                    pbo_infer_sync[wslot] = nullptr;
                }
                if (gl.FenceSync) {
                    pbo_infer_sync[wslot] = gl.FenceSync(kGlSyncGpuCommandsComplete, 0);
                }
                pbo_infer_pending[wslot] = true;
                pbo_infer_ts[wslot] = frame_timestamp_us;
                pbo_infer_rot[wslot] = frame_rotation_degrees;
                pbo_infer_w[wslot] = inf_w;
                pbo_infer_h[wslot] = inf_h;
                infer_write_slot = wslot ^ 1u;
            }
        }

        // On-demand PrePass low-frequency variance-guided skin base (W/2 -> W/4, pre-reshape raw input)
        bool has_skin_lowfreq = false;
        const bool need_skin_lowfreq =
            beauty.enabled &&
            (smooth_amt > 1e-4f || beauty.whiten > 1e-4f || beauty.rosiness > 1e-4f ||
             backlight_amt > 1e-4f || under_eye_amt > 1e-4f || nasolabial_amt > 1e-4f);
        if (need_skin_lowfreq) {
            const uint32_t w2 = std::max(1u, width / 2u);
            const uint32_t h2 = std::max(1u, height / 2u);
            const uint32_t w4 = std::max(1u, width / 4u);
            const uint32_t h4 = std::max(1u, height / 4u);
            if (!EnsureRenderTarget(rt_skin_down_half, w2, h2, kGlRgba8) ||
                !EnsureRenderTarget(rt_skin_lowfreq, w4, h4, kGlRgba8)) {
                if (out_error) *out_error = "Failed to allocate GL skin PrePass RTs";
                return false;
            }
            draw_skin_down_to(rt_skin_down_half);

            gl.BindFramebuffer(kGlFramebuffer, rt_skin_lowfreq.fbo);
            gl.Viewport(0, 0, GLsizei(w4), GLsizei(h4));
            gl.UseProgram(prog_prepass_skin_guided);
            gl.ActiveTexture(kGlTexture0);
            gl.BindTexture(kGlTexture2d, rt_skin_down_half.tex);
            gl.Uniform1i(u_pguided.src, 0);
            gl.Uniform4f(
                u_pguided.kparams,
                1.0f / static_cast<float>(w2),
                1.0f / static_cast<float>(h2),
                0.008f + 0.022f * smooth_amt + 0.015f * est_noise,
                1.75f);
            gl.BindVertexArray(vao_empty);
            gl.DrawArrays(kGlTriangles, 0, 3);
            has_skin_lowfreq = true;
        }

        // ---------------------------------------------------------------------
        // Pass 1: Skin Beauty + Semantic Mask + Adaptive Dual-Freq + Backlight + LUT
        // ---------------------------------------------------------------------
        {
            gl.BindFramebuffer(kGlFramebuffer, rt_pass1.fbo);
            gl.Viewport(0, 0, GLsizei(width), GLsizei(height));
            gl.UseProgram(prog_pass1);

            gl.ActiveTexture(kGlTexture0);
            gl.BindTexture(kGlTexture2d, in_tex0);
            gl.Uniform1i(u1.plane0, 0);
            gl.ActiveTexture(kGlTexture0 + 1);
            gl.BindTexture(kGlTexture2d, in_tex1);
            gl.Uniform1i(u1.plane1, 1);
            gl.ActiveTexture(kGlTexture0 + 2);
            gl.BindTexture(kGlTexture2d, in_tex2);
            gl.Uniform1i(u1.plane2, 2);
            gl.ActiveTexture(kGlTexture0 + 3);
            gl.BindTexture(kGlTexture2d, has_lut ? tex_lut.tex : 0);
            gl.Uniform1i(u1.lut, 3);
            gl.ActiveTexture(kGlTexture0 + 4);
            gl.BindTexture(kGlTexture2d, has_skin_lowfreq ? rt_skin_lowfreq.tex : 0);
            gl.Uniform1i(u1.skin_lowfreq, 4);
            gl.ActiveTexture(kGlTexture0 + 5);
            gl.BindTexture(kGlTexture2d, has_semantic_mask ? tex_semantic_mask.tex : 0);
            gl.Uniform1i(u1.semantic_mask, 5);

            gl.Uniform4fv(u1.yuv_row0, 1, row0);
            gl.Uniform4fv(u1.yuv_row1, 1, row1);
            gl.Uniform4fv(u1.yuv_row2, 1, row2);
            gl.Uniform4fv(u1.yuv_offset, 1, offset);

            gl.Uniform4f(u1.beauty_params, smooth_amt, whiten_amt, rosy_amt, sharp_amt);
            gl.Uniform4f(
                u1.lut_params,
                std::clamp(beauty.lut_strength, 0.0f, 1.0f),
                static_cast<float>(lut_grid),
                has_lut ? 1.0f : 0.0f,
                static_cast<float>(input_format));
            gl.Uniform4f(
                u1.frame_size,
                static_cast<float>(width),
                static_cast<float>(height),
                1.0f / static_cast<float>(width),
                1.0f / static_cast<float>(height));
            gl.Uniform4f(u1.adv_params, backlight_amt, under_eye_scale, teeth_amt, eye_bright_amt);
            gl.Uniform4f(
                u1.adapt_params,
                std::clamp(params.tracking_confidence_fade, 0.0f, 1.0f),
                std::clamp(params.backlight_lift, 0.0f, 1.0f),
                est_noise,
                has_semantic_mask ? 1.0f : 0.0f);
            gl.Uniform4f(
                u1.extra_flags,
                has_skin_lowfreq ? 1.0f : 0.0f,
                ComputeGlFaceAreaScale(params.reshape_mesh),
                0.0f,
                0.0f);

            float ellipses[12 * 4]{};
            float trig[12 * 4]{};
            uint32_t active_faces = 0;
            if (params.reshape_mesh) {
                active_faces = std::min(params.reshape_mesh->active_face_count, kMaxReshapeFaces);
                auto pack_ell = [&](uint32_t idx, const FeatureProtectionEllipse& e) {
                    ellipses[idx * 4 + 0] = e.center_x;
                    ellipses[idx * 4 + 1] = e.center_y;
                    ellipses[idx * 4 + 2] = e.radius_x;
                    ellipses[idx * 4 + 3] = e.radius_y;
                    if (e.radius_x > 1e-5f && e.radius_y > 1e-5f) {
                        trig[idx * 4 + 0] = std::cos(e.angle_rad);
                        trig[idx * 4 + 1] = std::sin(e.angle_rad);
                        trig[idx * 4 + 2] = 1.0f / e.radius_x;
                        trig[idx * 4 + 3] = 1.0f / e.radius_y;
                    }
                };
                for (uint32_t f = 0; f < active_faces; ++f) {
                    const auto& prot = params.reshape_mesh->faces[f].protection;
                    const uint32_t b = f * 6u;
                    pack_ell(b + 0, prot.left_eye);
                    pack_ell(b + 1, prot.right_eye);
                    pack_ell(b + 2, prot.left_brow);
                    pack_ell(b + 3, prot.right_brow);
                    pack_ell(b + 4, prot.mouth);
                    pack_ell(b + 5, prot.nostrils);
                }
            }
            gl.Uniform1i(u1.active_faces, GLint(active_faces));
            gl.Uniform1i(u1.beauty_enabled, beauty.enabled ? 1 : 0);
            gl.Uniform4fv(u1.ellipses, 12, ellipses);
            gl.Uniform4fv(u1.ellipse_trig, 12, trig);

            gl.BindVertexArray(vao_empty);
            gl.DrawArrays(kGlTriangles, 0, 3);
        }

        // ---------------------------------------------------------------------
        // Segmentation Mask Upload & Temporal EMA Stabilization
        // ---------------------------------------------------------------------
        const bool need_bg =
            (params.config.virtual_background.mode == VirtualBackgroundMode::Blur ||
             params.config.virtual_background.mode == VirtualBackgroundMode::Image);
        bool has_mask = false;
        GlRenderTarget* active_mask_rt = nullptr;
        if (need_bg &&
            params.segmentation_mask.data &&
            params.segmentation_mask.width > 0 &&
            params.segmentation_mask.height > 0 &&
            params.segmentation_mask.stride_bytes >= params.segmentation_mask.width) {
            if (EnsureAndUploadDynamicTexture(
                    tex_seg_raw,
                    params.segmentation_mask.data,
                    params.segmentation_mask.width,
                    params.segmentation_mask.height,
                    params.segmentation_mask.stride_bytes,
                    params.segmentation_mask.revision,
                    kGlR8,
                    kGlRed,
                    1u)) {
                const uint32_t mw = params.segmentation_mask.width;
                const uint32_t mh = params.segmentation_mask.height;
                if (!EnsureRenderTarget(rt_mask_ema[0], mw, mh, kGlR8) ||
                    !EnsureRenderTarget(rt_mask_ema[1], mw, mh, kGlR8)) {
                    if (out_error) *out_error = "Failed to allocate GL mask EMA RT";
                    return false;
                }
                const uint32_t curr_idx = mask_ema_index & 1u;
                const uint32_t prev_idx = curr_idx ^ 1u;
                const bool prev_valid =
                    mask_ema_valid &&
                    rt_mask_ema[prev_idx].width == mw &&
                    rt_mask_ema[prev_idx].height == mh;

                gl.BindFramebuffer(kGlFramebuffer, rt_mask_ema[curr_idx].fbo);
                gl.Viewport(0, 0, GLsizei(mw), GLsizei(mh));
                gl.UseProgram(prog_mask_ema);
                gl.ActiveTexture(kGlTexture0);
                gl.BindTexture(kGlTexture2d, tex_seg_raw.tex);
                gl.Uniform1i(u_ema.curr_mask, 0);
                gl.ActiveTexture(kGlTexture0 + 1);
                gl.BindTexture(kGlTexture2d, prev_valid ? rt_mask_ema[prev_idx].tex : 0);
                gl.Uniform1i(u_ema.prev_mask, 1);
                gl.Uniform1f(u_ema.has_prev, prev_valid ? 1.0f : 0.0f);
                gl.BindVertexArray(vao_empty);
                gl.DrawArrays(kGlTriangles, 0, 3);

                active_mask_rt = &rt_mask_ema[curr_idx];
                mask_ema_index = prev_idx;
                mask_ema_valid = true;
                has_mask = true;
            } else {
                if (out_error) *out_error = "Failed to upload GL segmentation mask";
                return false;
            }
        } else if (!need_bg || params.virtual_bg_privacy_shield) {
            mask_ema_valid = false;
        }

        // ---------------------------------------------------------------------
        // Pass 2: 264-Triangle Facial Reshape Mesh + Radial Eye Enlargement (MRT)
        // ---------------------------------------------------------------------
        GlRenderTarget* post_pass2_color = &rt_pass1;
        GlRenderTarget* post_pass2_mask = active_mask_rt;

        const bool run_reshape =
            params.config.reshape.enabled &&
            params.reshape_mesh != nullptr &&
            params.reshape_mesh->active_face_count > 0 &&
            params.reshape_mesh->has_any_deformation;

        if (run_reshape) {
            const bool need_rebuild_mrt =
                !fbo_pass2_mrt ||
                (fbo_pass2_mrt_has_mask != has_mask) ||
                rt_pass2_color.width != width || rt_pass2_color.height != height ||
                (has_mask && (rt_pass2_mask.width != width || rt_pass2_mask.height != height));
            if (!EnsureRenderTarget(rt_pass2_color, width, height, kGlRgba8)) {
                return false;
            }
            if (has_mask && !EnsureRenderTarget(rt_pass2_mask, width, height, kGlR8)) {
                return false;
            }
            if (need_rebuild_mrt || !fbo_pass2_mrt) {
                if (!fbo_pass2_mrt) gl.GenFramebuffers(1, &fbo_pass2_mrt);
                gl.BindFramebuffer(kGlFramebuffer, fbo_pass2_mrt);
                gl.FramebufferTexture2D(kGlFramebuffer, kGlColorAttachment0, kGlTexture2d, rt_pass2_color.tex, 0);
                if (has_mask) {
                    gl.FramebufferTexture2D(kGlFramebuffer, kGlColorAttachment1, kGlTexture2d, rt_pass2_mask.tex, 0);
                    const GLenum bufs[2] = {kGlColorAttachment0, kGlColorAttachment1};
                    gl.DrawBuffers(2, bufs);
                } else {
                    gl.FramebufferTexture2D(kGlFramebuffer, kGlColorAttachment1, kGlTexture2d, 0, 0);
                    const GLenum bufs[1] = {kGlColorAttachment0};
                    gl.DrawBuffers(1, bufs);
                }
                if (gl.CheckFramebufferStatus(kGlFramebuffer) != kGlFramebufferComplete) {
                    fbo_pass2_mrt_has_mask = false;
                    if (out_error) *out_error = "GL Pass 2 MRT FBO incomplete";
                    return false;
                }
                fbo_pass2_mrt_has_mask = has_mask;
            }

            auto draw_face_mesh = [&](
                const SolvedFaceMesh& face,
                GLsizei index_count,
                GLuint src_color_tex,
                GLuint src_mask_tex) {
                gl.BindFramebuffer(kGlFramebuffer, fbo_pass2_mrt);
                gl.Viewport(0, 0, GLsizei(width), GLsizei(height));
                gl.UseProgram(prog_pass2);

                float eye_warps[4 * 4]{};
                eye_warps[0] = face.left_eye.center_x;
                eye_warps[1] = face.left_eye.center_y;
                eye_warps[2] = face.left_eye.radius;
                eye_warps[3] = face.left_eye.strength;
                eye_warps[4] = face.right_eye.center_x;
                eye_warps[5] = face.right_eye.center_y;
                eye_warps[6] = face.right_eye.radius;
                eye_warps[7] = face.right_eye.strength;
                gl.Uniform4fv(u2.eye_warps, 4, eye_warps);
                gl.Uniform4f(
                    u2.frame_info,
                    static_cast<float>(height) / static_cast<float>(width),
                    has_mask ? 1.0f : 0.0f,
                    0.0f,
                    0.0f);

                gl.ActiveTexture(kGlTexture0);
                gl.BindTexture(kGlTexture2d, src_color_tex);
                gl.Uniform1i(u2.color, 0);
                gl.ActiveTexture(kGlTexture0 + 1);
                gl.BindTexture(kGlTexture2d, src_mask_tex);
                gl.Uniform1i(u2.mask, 1);

                gl.BindVertexArray(vao_mesh);
                gl.BindBuffer(kGlArrayBuffer, vbo_mesh);
                gl.BufferSubData(
                    kGlArrayBuffer,
                    0,
                    static_cast<GLsizeiptr>(kReshapeMeshVertexCount * sizeof(ReshapeMeshVertex)),
                    face.vertices.data());
                gl.DrawElements(kGlTriangles, index_count, kGlUnsignedShort, nullptr);
            };

            draw_face_mesh(
                params.reshape_mesh->faces[0],
                GLsizei(kReshapeMeshIndexCount),
                rt_pass1.tex,
                has_mask ? active_mask_rt->tex : 0);

            const uint32_t active_faces =
                std::min(params.reshape_mesh->active_face_count, kMaxReshapeFaces);
            if (active_faces > 1u && params.reshape_mesh->faces[1].has_deformation) {
                if (!EnsureRenderTarget(rt_pass2_alt_color, width, height, kGlRgba8)) {
                    return false;
                }
                // GPU-to-GPU copy via texture/FBO blit using kdown shader at scale 0 or ReadPixels? No!
                // Simply draw fullscreen pass1-like copy via prog_kdown with scale=0 (wait: scale=0 samples center *4 + 4*center = 8*center/8 = exact copy!)
                gl.BindFramebuffer(kGlFramebuffer, rt_pass2_alt_color.fbo);
                gl.Viewport(0, 0, GLsizei(width), GLsizei(height));
                gl.UseProgram(prog_kdown);
                gl.ActiveTexture(kGlTexture0);
                gl.BindTexture(kGlTexture2d, rt_pass2_color.tex);
                gl.Uniform1i(u_kdown.src, 0);
                gl.Uniform4f(u_kdown.kparams, 0.0f, 0.0f, 0.0f, 0.0f);
                gl.BindVertexArray(vao_empty);
                gl.DrawArrays(kGlTriangles, 0, 3);

                if (has_mask) {
                    if (!EnsureRenderTarget(rt_pass2_alt_mask, width, height, kGlR8)) {
                        return false;
                    }
                    gl.BindFramebuffer(kGlFramebuffer, rt_pass2_alt_mask.fbo);
                    gl.Viewport(0, 0, GLsizei(width), GLsizei(height));
                    gl.UseProgram(prog_mask_ema);
                    gl.ActiveTexture(kGlTexture0);
                    gl.BindTexture(kGlTexture2d, rt_pass2_mask.tex);
                    gl.Uniform1i(u_ema.curr_mask, 0);
                    gl.Uniform1f(u_ema.has_prev, 0.0f);
                    gl.DrawArrays(kGlTriangles, 0, 3);
                }

                constexpr GLsizei kInnerRingsIndexCount =
                    GLsizei((kReshapeMeshSectors + kReshapeMeshSectors * 2u * 4u) * 3u);
                draw_face_mesh(
                    params.reshape_mesh->faces[1],
                    kInnerRingsIndexCount,
                    rt_pass2_alt_color.tex,
                    has_mask ? rt_pass2_alt_mask.tex : 0);
            }

            post_pass2_color = &rt_pass2_color;
            if (has_mask) {
                post_pass2_mask = &rt_pass2_mask;
            }
        }

        // ---------------------------------------------------------------------
        // Pass 3: Dual-Kawase Pyramid + Guided Bilateral Mask + Compositing
        // ---------------------------------------------------------------------
        const auto bg_mode = params.config.virtual_background.mode;
        if (bg_mode != VirtualBackgroundMode::Blur && bg_mode != VirtualBackgroundMode::Image) {
            out_final_rt = post_pass2_color;
            out_final_mask = nullptr;
            out_blur_premul_bg = false;
            return true;
        }

        bool has_bg_image = false;
        if (bg_mode == VirtualBackgroundMode::Image &&
            params.background_image.rgba_data &&
            params.background_image.width > 0 &&
            params.background_image.height > 0 &&
            params.background_image.stride_bytes >= params.background_image.width * 4u) {
            if (EnsureAndUploadDynamicTexture(
                    tex_bg_image,
                    params.background_image.rgba_data,
                    params.background_image.width,
                    params.background_image.height,
                    params.background_image.stride_bytes,
                    params.background_image.revision,
                    kGlRgba8,
                    kGlRgba,
                    4u)) {
                has_bg_image = true;
            }
        }

        const bool privacy_shield_active = params.virtual_bg_privacy_shield && !has_mask;
        const float eff_blur_strength = privacy_shield_active
            ? 1.0f
            : std::clamp(params.config.virtual_background.blur_strength, 0.0f, 1.0f);
        const bool need_kawase = (bg_mode == VirtualBackgroundMode::Blur) || !has_bg_image;
        bool blur_premul_bg = false;
        if (need_kawase) {
            const uint32_t w2 = std::max(1u, width / 2u);
            const uint32_t h2 = std::max(1u, height / 2u);
            const uint32_t w4 = std::max(1u, width / 4u);
            const uint32_t h4 = std::max(1u, height / 4u);
            const uint32_t w8 = std::max(1u, width / 8u);
            const uint32_t h8 = std::max(1u, height / 8u);

            if (!EnsureRenderTarget(rt_kawase_down1, w2, h2, kGlRgba8) ||
                !EnsureRenderTarget(rt_kawase_down2, w4, h4, kGlRgba8) ||
                !EnsureRenderTarget(rt_kawase_down3, w8, h8, kGlRgba8) ||
                !EnsureRenderTarget(rt_kawase_up2, w4, h4, kGlRgba8) ||
                !EnsureRenderTarget(rt_kawase_up1, w2, h2, kGlRgba8)) {
                return false;
            }

            const float blur_scale = 0.75f + 1.50f * eff_blur_strength;

            auto run_kawase = [&](bool down, GLuint src_tex, GlRenderTarget& dst_rt) {
                gl.BindFramebuffer(kGlFramebuffer, dst_rt.fbo);
                gl.Viewport(0, 0, GLsizei(dst_rt.width), GLsizei(dst_rt.height));
                gl.UseProgram(down ? prog_kdown : prog_kup);
                gl.ActiveTexture(kGlTexture0);
                gl.BindTexture(kGlTexture2d, src_tex);
                gl.Uniform1i(down ? u_kdown.src : u_kup.src, 0);
                gl.Uniform4f(
                    down ? u_kdown.kparams : u_kup.kparams,
                    1.0f / static_cast<float>(dst_rt.width),
                    1.0f / static_cast<float>(dst_rt.height),
                    blur_scale,
                    0.0f);
                gl.BindVertexArray(vao_empty);
                gl.DrawArrays(kGlTriangles, 0, 3);
            };

            if (has_mask && post_pass2_mask && post_pass2_mask->tex != 0 && prog_kdown_bg_premul) {
                gl.BindFramebuffer(kGlFramebuffer, rt_kawase_down1.fbo);
                gl.Viewport(0, 0, GLsizei(rt_kawase_down1.width), GLsizei(rt_kawase_down1.height));
                gl.UseProgram(prog_kdown_bg_premul);
                gl.ActiveTexture(kGlTexture0);
                gl.BindTexture(kGlTexture2d, post_pass2_color->tex);
                gl.Uniform1i(u_kdown_premul.src, 0);
                gl.ActiveTexture(kGlTexture0 + 1);
                gl.BindTexture(kGlTexture2d, post_pass2_mask->tex);
                gl.Uniform1i(u_kdown_premul.mask, 1);
                gl.Uniform4f(
                    u_kdown_premul.kparams,
                    1.0f / static_cast<float>(rt_kawase_down1.width),
                    1.0f / static_cast<float>(rt_kawase_down1.height),
                    blur_scale,
                    0.0f);
                gl.BindVertexArray(vao_empty);
                gl.DrawArrays(kGlTriangles, 0, 3);
                blur_premul_bg = true;
            } else {
                run_kawase(true, post_pass2_color->tex, rt_kawase_down1);
            }

            run_kawase(true, rt_kawase_down1.tex, rt_kawase_down2);
            run_kawase(true, rt_kawase_down2.tex, rt_kawase_down3);
            run_kawase(false, rt_kawase_down3.tex, rt_kawase_up2);
            run_kawase(false, rt_kawase_up2.tex, rt_kawase_up1);
        }

        out_final_rt = post_pass2_color;
        out_final_mask = has_mask ? post_pass2_mask : nullptr;
        out_blur_premul_bg = blur_premul_bg;
        return true;
    }

    bool RenderFinalToSlot(
        GlRenderTarget* pre_pass3_fg,
        GlRenderTarget* pre_pass3_mask,
        bool blur_premul_bg,
        uint32_t width,
        uint32_t height,
        const EffectFrameParams& params,
        GlOutputPoolSlot& slot) {
        const auto bg_mode = params.config.virtual_background.mode;
        const bool do_composite =
            (bg_mode == VirtualBackgroundMode::Blur || bg_mode == VirtualBackgroundMode::Image);

        gl.BindFramebuffer(kGlFramebuffer, slot.fbo);
        gl.Viewport(0, 0, GLsizei(width), GLsizei(height));

        if (!do_composite) {
            // Blit pre_pass3_fg into pooled slot FBO using prog_pass3 with mode=0 (passthrough)
            gl.UseProgram(prog_pass3);
            gl.ActiveTexture(kGlTexture0);
            gl.BindTexture(kGlTexture2d, pre_pass3_fg->tex);
            gl.Uniform1i(u3.fg, 0);
            gl.Uniform4f(u3.bg_params, 0.0f, 0.0f, 0.0f, 0.0f);
            gl.BindVertexArray(vao_empty);
            gl.DrawArrays(kGlTriangles, 0, 3);
            return true;
        }

        const bool has_mask = (pre_pass3_mask != nullptr && pre_pass3_mask->tex != 0);
        const bool has_bg_image =
            (bg_mode == VirtualBackgroundMode::Image && tex_bg_image.tex != 0 &&
             params.background_image.rgba_data != nullptr);
        const bool need_kawase = (bg_mode == VirtualBackgroundMode::Blur) || !has_bg_image;
        const bool privacy_shield_active = params.virtual_bg_privacy_shield && !has_mask;
        const float eff_blur_strength = privacy_shield_active
            ? 1.0f
            : std::clamp(params.config.virtual_background.blur_strength, 0.0f, 1.0f);

        gl.UseProgram(prog_pass3);
        gl.ActiveTexture(kGlTexture0);
        gl.BindTexture(kGlTexture2d, pre_pass3_fg->tex);
        gl.Uniform1i(u3.fg, 0);
        gl.ActiveTexture(kGlTexture0 + 1);
        gl.BindTexture(kGlTexture2d, has_mask ? pre_pass3_mask->tex : 0);
        gl.Uniform1i(u3.mask, 1);
        gl.ActiveTexture(kGlTexture0 + 2);
        gl.BindTexture(kGlTexture2d, need_kawase ? rt_kawase_up1.tex : 0);
        gl.Uniform1i(u3.blur, 2);
        gl.ActiveTexture(kGlTexture0 + 3);
        gl.BindTexture(kGlTexture2d, has_bg_image ? tex_bg_image.tex : 0);
        gl.Uniform1i(u3.bg_image, 3);

        gl.Uniform4f(
            u3.bg_params,
            static_cast<float>(static_cast<int32_t>(bg_mode)),
            eff_blur_strength,
            std::clamp(params.config.virtual_background.edge_feather, 0.0f, 1.0f),
            has_mask ? 1.0f : 0.0f);
        gl.Uniform4f(
            u3.tex_info,
            static_cast<float>(width),
            static_cast<float>(height),
            static_cast<float>(has_mask ? pre_pass3_mask->width : width),
            static_cast<float>(has_mask ? pre_pass3_mask->height : height));

        float sx = 1.0f, sy = 1.0f, ox = 0.0f, oy = 0.0f;
        if (has_bg_image && tex_bg_image.width > 0 && tex_bg_image.height > 0) {
            const float frame_ar = static_cast<float>(width) / static_cast<float>(height);
            const float bg_ar = static_cast<float>(tex_bg_image.width) / static_cast<float>(tex_bg_image.height);
            if (bg_ar > frame_ar) {
                sx = frame_ar / bg_ar;
                ox = 0.5f * (1.0f - sx);
            } else if (bg_ar < frame_ar) {
                sy = bg_ar / frame_ar;
                oy = 0.5f * (1.0f - sy);
            }
        }
        gl.Uniform4f(u3.bg_uv_xform, sx, sy, ox, oy);
        gl.Uniform4f(
            u3.flags,
            has_bg_image ? 1.0f : 0.0f,
            0.0f,
            params.virtual_bg_privacy_shield ? 1.0f : 0.0f,
            blur_premul_bg ? 1.0f : 0.0f);

        gl.BindVertexArray(vao_empty);
        gl.DrawArrays(kGlTriangles, 0, 3);
        return true;
    }

    void PopulateOutputSlotDescriptors(
        GlOutputPoolSlot& slot,
        int64_t timestamp_us,
        uint32_t rotation_degrees,
        const EffectFrameParams& params,
        lk_native_frame_descriptor* out_frame,
        GlDesktopOutputSlotView* out_gpu_view) {
        if (slot.last_sync != kEglNoSyncKhr && egl.eglDestroySyncKHR) {
            egl.eglDestroySyncKHR(display, slot.last_sync);
            slot.last_sync = kEglNoSyncKhr;
        }

        int sync_fd = -1;
        if (has_native_fence_fd && egl.eglCreateSyncKHR && egl.eglDupNativeFenceFDANDROID) {
            slot.last_sync = egl.eglCreateSyncKHR(display, kEglSyncNativeFenceAndroid, nullptr);
            gl.Flush();
            if (slot.last_sync != kEglNoSyncKhr) {
                sync_fd = egl.eglDupNativeFenceFDANDROID(display, slot.last_sync);
                if (sync_fd == kEglNoNativeFenceFdAndroid) {
                    sync_fd = -1;
                }
            }
        } else if (has_fence_sync && egl.eglCreateSyncKHR) {
            slot.last_sync = egl.eglCreateSyncKHR(display, kEglSyncFenceKhr, nullptr);
            gl.Flush();
        } else {
            gl.Flush();
        }

        const int32_t leased_dmabuf_fd =
            slot.release_proxy ? slot.release_proxy->dmabuf_fd : -1;
        if (out_gpu_view) {
            out_gpu_view->gl_texture_id = slot.tex;
            out_gpu_view->dmabuf_fd = (leased_dmabuf_fd >= 0) ? leased_dmabuf_fd : slot.dmabuf_fd;
            out_gpu_view->dmabuf_fourcc = slot.dmabuf_fourcc;
            out_gpu_view->dmabuf_stride = slot.dmabuf_stride;
            out_gpu_view->dmabuf_offset = slot.dmabuf_offset;
            out_gpu_view->dmabuf_modifier = slot.dmabuf_modifier;
            out_gpu_view->allocation_id = slot.allocation_id;
            out_gpu_view->width = slot.width;
            out_gpu_view->height = slot.height;
        }

        if (out_frame) {
            slot.release_proxy->refcount.fetch_add(1u, std::memory_order_relaxed);

            lk_native_frame_descriptor desc{};
            desc.struct_size = sizeof(desc);
            desc.frame_kind = (leased_dmabuf_fd >= 0) ? LK_NATIVE_FRAME_LINUX_DMABUF : 0u;
            desc.path = static_cast<uint32_t>(params.output_path);
            desc.width = slot.width;
            desc.height = slot.height;
            desc.rotation_degrees = rotation_degrees;
            desc.color_matrix = params.color_matrix;
            desc.color_range = params.color_range;
            desc.timestamp_us = timestamp_us;
            desc.allocation_id = slot.allocation_id;
            desc.native_handle = (leased_dmabuf_fd >= 0)
                ? static_cast<uintptr_t>(leased_dmabuf_fd)
                : static_cast<uintptr_t>(slot.tex);
            desc.ready_sync.struct_size = sizeof(desc.ready_sync);
            if (sync_fd >= 0) {
                desc.ready_sync.sync_kind = LK_NATIVE_SYNC_POSIX_SYNC_FD;
                desc.ready_sync.fd = sync_fd;
            } else if (slot.last_sync != kEglNoSyncKhr) {
                desc.ready_sync.sync_kind = LK_NATIVE_SYNC_EGL_SYNC;
                desc.ready_sync.handle = reinterpret_cast<uintptr_t>(slot.last_sync);
                desc.ready_sync.fd = -1;
            } else {
                desc.ready_sync.sync_kind = LK_NATIVE_SYNC_NONE;
                desc.ready_sync.fd = -1;
            }
            desc.release_fn = &ReleaseGlPooledFrameCallback;
            desc.release_owner = slot.release_proxy;
            *out_frame = desc;
        } else {
#if !defined(_WIN32)
            if (sync_fd >= 0) {
                close(sync_fd);
            }
#endif
        }
    }

    bool UploadCpuPlanesToTextures(
        const cohavora_video_cpu_frame_v1& in_frame,
        GLuint& out_t0,
        GLuint& out_t1,
        GLuint& out_t2,
        uint32_t& out_fmt,
        std::string* out_error) {
        out_t0 = out_t1 = out_t2 = 0;
        if (in_frame.width < 2u || in_frame.height < 2u) {
            if (out_error) *out_error = "Invalid CPU frame dimensions";
            return false;
        }
        const uint32_t cap = in_frame.format_cap;
        if (cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA) {
            if (in_frame.plane_count < 1 || !in_frame.planes[0].data) {
                if (out_error) *out_error = "Invalid CPU RGBA plane";
                return false;
            }
            if (!EnsureAndUploadDynamicTexture(
                    cpu_upload_planes[0],
                    in_frame.planes[0].data,
                    in_frame.width,
                    in_frame.height,
                    in_frame.planes[0].stride_bytes,
                    0,
                    kGlRgba8,
                    kGlRgba,
                    4u)) {
                return false;
            }
            out_t0 = cpu_upload_planes[0].tex;
            out_fmt = 0u;
            return true;
        }
        if (cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12) {
            const uint32_t cw = (in_frame.width + 1u) / 2u;
            const uint32_t ch = (in_frame.height + 1u) / 2u;
            if (in_frame.plane_count < 2 || !in_frame.planes[0].data || !in_frame.planes[1].data) {
                if (out_error) *out_error = "Invalid CPU NV12 planes";
                return false;
            }
            if (!EnsureAndUploadDynamicTexture(
                    cpu_upload_planes[0], in_frame.planes[0].data, in_frame.width, in_frame.height,
                    in_frame.planes[0].stride_bytes, 0, kGlR8, kGlRed, 1u) ||
                !EnsureAndUploadDynamicTexture(
                    cpu_upload_planes[1], in_frame.planes[1].data, cw, ch,
                    in_frame.planes[1].stride_bytes, 0, kGlRg8, kGlRg, 2u)) {
                return false;
            }
            out_t0 = cpu_upload_planes[0].tex;
            out_t1 = cpu_upload_planes[1].tex;
            out_fmt = 1u;
            return true;
        }
        if (cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_I420) {
            const uint32_t cw = (in_frame.width + 1u) / 2u;
            const uint32_t ch = (in_frame.height + 1u) / 2u;
            if (in_frame.plane_count < 3 ||
                !in_frame.planes[0].data || !in_frame.planes[1].data || !in_frame.planes[2].data) {
                if (out_error) *out_error = "Invalid CPU I420 planes";
                return false;
            }
            if (!EnsureAndUploadDynamicTexture(
                    cpu_upload_planes[0], in_frame.planes[0].data, in_frame.width, in_frame.height,
                    in_frame.planes[0].stride_bytes, 0, kGlR8, kGlRed, 1u) ||
                !EnsureAndUploadDynamicTexture(
                    cpu_upload_planes[1], in_frame.planes[1].data, cw, ch,
                    in_frame.planes[1].stride_bytes, 0, kGlR8, kGlRed, 1u) ||
                !EnsureAndUploadDynamicTexture(
                    cpu_upload_planes[2], in_frame.planes[2].data, cw, ch,
                    in_frame.planes[2].stride_bytes, 0, kGlR8, kGlRed, 1u)) {
                return false;
            }
            out_t0 = cpu_upload_planes[0].tex;
            out_t1 = cpu_upload_planes[1].tex;
            out_t2 = cpu_upload_planes[2].tex;
            out_fmt = 2u;
            return true;
        }
        if (out_error) *out_error = "Unsupported CPU frame format";
        return false;
    }

    bool RunThreePassAndCompositeToSlot(
        GLuint t0,
        GLuint t1,
        GLuint t2,
        uint32_t fmt,
        uint32_t width,
        uint32_t height,
        int64_t timestamp_us,
        uint32_t rotation_degrees,
        const EffectFrameParams& params,
        lk_native_frame_descriptor* out_frame,
        GlDesktopOutputSlotView* out_gpu_view,
        std::string* out_error) {
        GlRenderTarget* pre_pass3_fg = nullptr;
        GlRenderTarget* pre_pass3_mask = nullptr;
        bool blur_premul_bg = false;
        if (!ExecuteThreePassPipeline(
                t0, t1, t2, fmt, width, height, timestamp_us, rotation_degrees, params,
                pre_pass3_fg, pre_pass3_mask, blur_premul_bg, out_error)) {
            return false;
        }

        GlOutputPoolSlot* slot = AcquirePoolSlot(width, height);
        if (!slot) {
            if (out_error) *out_error = "GL output pool exhausted (4 slots retained)";
            return false;
        }
        if (!RenderFinalToSlot(pre_pass3_fg, pre_pass3_mask, blur_premul_bg, width, height, params, *slot)) {
            if (slot->lease_state) {
                std::lock_guard<std::mutex> lock_lease(slot->lease_state->mutex);
                slot->lease_state->in_use = false;
            }
            return false;
        }
        PopulateOutputSlotDescriptors(
            *slot, timestamp_us, rotation_degrees, params, out_frame, out_gpu_view);
        return true;
    }
};

GlDesktopEffectRenderer::GlDesktopEffectRenderer() : impl_(std::make_unique<Impl>()) {}
GlDesktopEffectRenderer::~GlDesktopEffectRenderer() = default;

bool GlDesktopEffectRenderer::Initialize(std::string* out_error) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->ShutdownLocked();
    return impl_->CreateEglContextInternal(out_error);
}

void GlDesktopEffectRenderer::Shutdown() noexcept {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->ShutdownLocked();
}

bool GlDesktopEffectRenderer::IsInitialized() const noexcept {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->initialized;
}

void GlDesktopEffectRenderer::ReleaseFallbackBuffers() noexcept {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    std::vector<uint8_t>{}.swap(impl_->fallback_cpu_buf);
    if (impl_->display != kEglNoDisplay && impl_->context != kEglNoContext && impl_->egl.eglMakeCurrent) {
        ScopedEglContext guard(
            impl_->egl, impl_->display, impl_->pbuffer_surface, impl_->pbuffer_surface, impl_->context);
        if (guard.IsActive()) {
            impl_->ReleaseAsyncInferResourcesLocked();
        }
    }
}

void GlDesktopEffectRenderer::ResetTemporalState() noexcept {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->mask_ema_valid = false;
    impl_->mask_ema_index = 0;
    impl_->pbo_infer_pending = {false, false};
}

bool GlDesktopEffectRenderer::PollAsyncInferenceCpuFrame(
    cohavora_video_cpu_frame_v1* out_lowres_frame,
    std::vector<uint8_t>& out_storage) {
    if (!out_lowres_frame) {
        return false;
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->initialized || !impl_->gl.MapBufferRange || !impl_->gl.UnmapBuffer) {
        return false;
    }
    if (!impl_->pbo_infer_pending[0] && !impl_->pbo_infer_pending[1]) {
        return false;
    }

    ScopedEglContext guard(
        impl_->egl, impl_->display, impl_->pbuffer_surface, impl_->pbuffer_surface, impl_->context);
    if (!guard.IsActive()) {
        return false;
    }

    const uint32_t newest = (impl_->infer_write_slot ^ 1u) & 1u;
    const uint32_t older = impl_->infer_write_slot & 1u;
    const uint32_t order[2] = {newest, older};

    for (uint32_t slot : order) {
        if (!impl_->pbo_infer_pending[slot] || impl_->pbo_infer[slot] == 0) {
            continue;
        }
        if (impl_->pbo_infer_sync[slot] && impl_->gl.ClientWaitSync) {
            const GLenum wait_rc = impl_->gl.ClientWaitSync(impl_->pbo_infer_sync[slot], 0, 0);
            if (wait_rc != kGlAlreadySignaled && wait_rc != kGlConditionSatisfied) {
                continue;
            }
            if (impl_->gl.DeleteSync) {
                impl_->gl.DeleteSync(impl_->pbo_infer_sync[slot]);
            }
            impl_->pbo_infer_sync[slot] = nullptr;
        }

        const uint32_t slot_w = impl_->pbo_infer_w[slot];
        const uint32_t slot_h = impl_->pbo_infer_h[slot];
        const GLsizeiptr slot_bytes = impl_->pbo_infer_bytes[slot];
        if (slot_w == 0u || slot_h == 0u || slot_bytes <= 0) {
            impl_->pbo_infer_pending[slot] = false;
            continue;
        }
        impl_->gl.BindBuffer(kGlPixelPackBuffer, impl_->pbo_infer[slot]);
        void* mapped = impl_->gl.MapBufferRange(
            kGlPixelPackBuffer, 0, slot_bytes, kGlMapReadBit);
        if (!mapped) {
            impl_->gl.BindBuffer(kGlPixelPackBuffer, 0);
            impl_->pbo_infer_pending[slot] = false;
            continue;
        }

        const uint32_t row_bytes = slot_w * 4u;
        out_storage.resize(static_cast<size_t>(slot_bytes));
        std::memcpy(out_storage.data(), mapped, static_cast<size_t>(slot_bytes));
        impl_->gl.UnmapBuffer(kGlPixelPackBuffer);
        impl_->gl.BindBuffer(kGlPixelPackBuffer, 0);

        impl_->pbo_infer_pending[slot] = false;
        if (slot == newest) {
            impl_->pbo_infer_pending[older] = false;
            if (impl_->pbo_infer_sync[older] && impl_->gl.DeleteSync) {
                impl_->gl.DeleteSync(impl_->pbo_infer_sync[older]);
                impl_->pbo_infer_sync[older] = nullptr;
            }
        }

        *out_lowres_frame = cohavora_video_cpu_frame_v1{};
        out_lowres_frame->struct_size = sizeof(cohavora_video_cpu_frame_v1);
        out_lowres_frame->format_cap = COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA;
        out_lowres_frame->width = slot_w;
        out_lowres_frame->height = slot_h;
        out_lowres_frame->rotation_degrees = impl_->pbo_infer_rot[slot];
        out_lowres_frame->plane_count = 1u;
        out_lowres_frame->timestamp_us = impl_->pbo_infer_ts[slot];
        out_lowres_frame->planes[0].data = out_storage.data();
        out_lowres_frame->planes[0].stride_bytes = row_bytes;
        out_lowres_frame->planes[0].width_samples = slot_w;
        out_lowres_frame->planes[0].height_samples = slot_h;
        out_lowres_frame->planes[0].reserved = 0;
        return true;
    }

    return false;
}

bool GlDesktopEffectRenderer::ReinitializeAfterContextLoss(std::string* out_error) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->AttemptContextRecoveryLocked(out_error);
}

EffectRenderDiagnostics GlDesktopEffectRenderer::GetDiagnostics() const noexcept {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->diag;
}

bool GlDesktopEffectRenderer::ProcessNativeFrame(
    const lk_native_frame_descriptor& in_frame,
    const EffectFrameParams& params,
    lk_native_frame_descriptor* out_frame,
    GlDesktopOutputSlotView* out_gpu_view,
    std::string* out_error) {
    if (in_frame.struct_size != sizeof(lk_native_frame_descriptor) ||
        in_frame.frame_kind != LK_NATIVE_FRAME_LINUX_DMABUF ||
        in_frame.native_handle == 0 ||
        in_frame.width < 2u || in_frame.height < 2u) {
        if (out_error) *out_error = "Invalid LINUX_DMABUF input descriptor";
        return false;
    }

    LinuxDmabufImportInfo info{};
    info.fd = static_cast<int32_t>(in_frame.native_handle);
    info.width = in_frame.width;
    info.height = in_frame.height;
    info.fourcc = kDrmFormatAbgr8888;
    info.stride_bytes = in_frame.width * 4u;
    info.offset_bytes = 0;
    info.modifier = 0;
    info.fence_fd =
        (in_frame.ready_sync.sync_kind == LK_NATIVE_SYNC_POSIX_SYNC_FD) ? in_frame.ready_sync.fd : -1;
    info.allocation_id = in_frame.allocation_id;

    return ProcessDmabufFrame(
        info,
        in_frame.timestamp_us,
        in_frame.rotation_degrees,
        params,
        out_frame,
        out_gpu_view,
        out_error);
}

bool GlDesktopEffectRenderer::ProcessDmabufFrame(
    const LinuxDmabufImportInfo& in_dmabuf,
    int64_t timestamp_us,
    uint32_t rotation_degrees,
    const EffectFrameParams& params,
    lk_native_frame_descriptor* out_frame,
    GlDesktopOutputSlotView* out_gpu_view,
    std::string* out_error) {
    if (in_dmabuf.fd < 0 || in_dmabuf.width < 2u || in_dmabuf.height < 2u) {
        if (out_error) *out_error = "Invalid DMA-BUF parameters";
        return false;
    }

    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->initialized) {
        if (out_error) *out_error = "GlDesktopEffectRenderer not initialized";
        return false;
    }
    if (!impl_->has_dmabuf_import || !impl_->gl.EGLImageTargetTexture2DOES) {
        if (out_error) *out_error = "EGL_EXT_image_dma_buf_import not supported by driver";
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();

    for (int attempt = 0; attempt < 2; ++attempt) {
        ScopedEglContext guard(
            impl_->egl, impl_->display, impl_->pbuffer_surface, impl_->pbuffer_surface, impl_->context);
        if (!guard.IsActive()) {
            const EGLint egl_err = impl_->egl.eglGetError ? impl_->egl.eglGetError() : kEglSuccess;
            if (attempt == 0 && egl_err == kEglContextLost &&
                impl_->AttemptContextRecoveryLocked(out_error)) {
                continue;
            }
            if (out_error) *out_error = "eglMakeCurrent failed in ProcessDmabufFrame";
            return false;
        }

        // Wait on incoming POSIX sync fd on GPU if provided (dup first: EGL takes ownership of passed fd)
#if !defined(_WIN32)
        if (in_dmabuf.fence_fd >= 0 && impl_->has_native_fence_fd &&
            impl_->egl.eglCreateSyncKHR && impl_->egl.eglWaitSyncKHR && impl_->egl.eglDestroySyncKHR) {
            const int dup_fd = ::dup(in_dmabuf.fence_fd);
            if (dup_fd >= 0) {
                const EGLint sync_attrs[] = {kEglSyncNativeFenceFdAndroid, dup_fd, kEglNone};
                EGLSyncKHR in_sync = impl_->egl.eglCreateSyncKHR(
                    impl_->display, kEglSyncNativeFenceAndroid, sync_attrs);
                if (in_sync != kEglNoSyncKhr) {
                    impl_->egl.eglWaitSyncKHR(impl_->display, in_sync, 0);
                    impl_->egl.eglDestroySyncKHR(impl_->display, in_sync);
                } else {
                    ::close(dup_fd);
                }
            }
        }
#endif

        const uint32_t fourcc = in_dmabuf.fourcc ? in_dmabuf.fourcc : kDrmFormatAbgr8888;
        const uint32_t stride = in_dmabuf.stride_bytes ? in_dmabuf.stride_bytes : (in_dmabuf.width * 4u);
        std::vector<EGLint> attrs = {
            kEglWidth, static_cast<EGLint>(in_dmabuf.width),
            kEglHeight, static_cast<EGLint>(in_dmabuf.height),
            kEglLinuxDrmFourccExt, static_cast<EGLint>(fourcc),
            kEglDmaBufPlane0FdExt, static_cast<EGLint>(in_dmabuf.fd),
            kEglDmaBufPlane0OffsetExt, static_cast<EGLint>(in_dmabuf.offset_bytes),
            kEglDmaBufPlane0PitchExt, static_cast<EGLint>(stride),
        };
        if (in_dmabuf.modifier != 0) {
            attrs.push_back(kEglDmaBufPlane0ModifierLoExt);
            attrs.push_back(static_cast<EGLint>(in_dmabuf.modifier & 0xffffffffull));
            attrs.push_back(kEglDmaBufPlane0ModifierHiExt);
            attrs.push_back(static_cast<EGLint>((in_dmabuf.modifier >> 32) & 0xffffffffull));
        }
        attrs.push_back(kEglNone);

        EGLImageKHR img = impl_->egl.eglCreateImageKHR(
            impl_->display, kEglNoContext, kEglLinuxDmaBufExt, nullptr, attrs.data());
        if (img == kEglNoImageKhr) {
            if (out_error) *out_error = "eglCreateImageKHR(LINUX_DMA_BUF) failed";
            return false;
        }

        if (!impl_->tex_dmabuf_import) {
            impl_->gl.GenTextures(1, &impl_->tex_dmabuf_import);
        }

        GLuint input_2d_tex = impl_->tex_dmabuf_import;
        impl_->gl.BindTexture(kGlTexture2d, impl_->tex_dmabuf_import);
        impl_->gl.TexParameteri(kGlTexture2d, kGlTextureMinFilter, kGlLinear);
        impl_->gl.TexParameteri(kGlTexture2d, kGlTextureMagFilter, kGlLinear);
        impl_->gl.TexParameteri(kGlTexture2d, kGlTextureWrapS, kGlClampToEdge);
        impl_->gl.TexParameteri(kGlTexture2d, kGlTextureWrapT, kGlClampToEdge);
        impl_->gl.EGLImageTargetTexture2DOES(kGlTexture2d, img);
        if (impl_->gl.GetError() != kGlNoError && impl_->prog_oes_blit != 0) {
            // Driver requires GL_TEXTURE_EXTERNAL_OES -> normalize into 2D RT on GPU
            impl_->gl.BindTexture(kGlTextureExternalOes, impl_->tex_dmabuf_import);
            impl_->gl.TexParameteri(kGlTextureExternalOes, kGlTextureMinFilter, kGlLinear);
            impl_->gl.TexParameteri(kGlTextureExternalOes, kGlTextureMagFilter, kGlLinear);
            impl_->gl.TexParameteri(kGlTextureExternalOes, kGlTextureWrapS, kGlClampToEdge);
            impl_->gl.TexParameteri(kGlTextureExternalOes, kGlTextureWrapT, kGlClampToEdge);
            impl_->gl.EGLImageTargetTexture2DOES(kGlTextureExternalOes, img);
            if (impl_->EnsureRenderTarget(impl_->rt_oes_in, in_dmabuf.width, in_dmabuf.height, kGlRgba8)) {
                impl_->gl.BindFramebuffer(kGlFramebuffer, impl_->rt_oes_in.fbo);
                impl_->gl.Viewport(0, 0, GLsizei(in_dmabuf.width), GLsizei(in_dmabuf.height));
                impl_->gl.UseProgram(impl_->prog_oes_blit);
                impl_->gl.ActiveTexture(kGlTexture0);
                impl_->gl.BindTexture(kGlTextureExternalOes, impl_->tex_dmabuf_import);
                impl_->gl.Uniform1i(impl_->gl.GetUniformLocation(impl_->prog_oes_blit, "u_ext"), 0);
                impl_->gl.BindVertexArray(impl_->vao_empty);
                impl_->gl.DrawArrays(kGlTriangles, 0, 3);
                input_2d_tex = impl_->rt_oes_in.tex;
            }
        }

        const bool ok = impl_->RunThreePassAndCompositeToSlot(
            input_2d_tex, 0, 0, 0u,
            in_dmabuf.width, in_dmabuf.height,
            timestamp_us, rotation_degrees, params,
            out_frame, out_gpu_view, out_error);
        impl_->egl.eglDestroyImageKHR(impl_->display, img);

        if (!ok) {
            if (attempt == 0 && impl_->gl.CheckReset() &&
                impl_->AttemptContextRecoveryLocked(out_error)) {
                continue;
            }
            return false;
        }

        const auto t1 = std::chrono::steady_clock::now();
        impl_->diag.last_total_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
        ++impl_->diag.frames_rendered;
        ++impl_->diag.native_zero_copy_frames;
        impl_->diag.last_error_code = 0;
        return true;
    }

    return false;
}

bool GlDesktopEffectRenderer::ProcessCpuToNative(
    const cohavora_video_cpu_frame_v1& in_frame,
    const EffectFrameParams& params,
    lk_native_frame_descriptor* out_frame,
    GlDesktopOutputSlotView* out_gpu_view,
    std::string* out_error) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->initialized) {
        if (out_error) *out_error = "GlDesktopEffectRenderer not initialized";
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();

    for (int attempt = 0; attempt < 2; ++attempt) {
        ScopedEglContext guard(
            impl_->egl, impl_->display, impl_->pbuffer_surface, impl_->pbuffer_surface, impl_->context);
        if (!guard.IsActive()) {
            const EGLint egl_err = impl_->egl.eglGetError ? impl_->egl.eglGetError() : kEglSuccess;
            if (attempt == 0 && egl_err == kEglContextLost &&
                impl_->AttemptContextRecoveryLocked(out_error)) {
                continue;
            }
            if (out_error) *out_error = "eglMakeCurrent failed in ProcessCpuToNative";
            return false;
        }

        GLuint t0_tex = 0, t1_tex = 0, t2_tex = 0;
        uint32_t fmt = 0;
        if (!impl_->UploadCpuPlanesToTextures(
                in_frame, t0_tex, t1_tex, t2_tex, fmt, out_error)) {
            return false;
        }

        if (!impl_->RunThreePassAndCompositeToSlot(
                t0_tex, t1_tex, t2_tex, fmt,
                in_frame.width, in_frame.height,
                in_frame.timestamp_us, in_frame.rotation_degrees,
                params, out_frame, out_gpu_view, out_error)) {
            if (attempt == 0 && impl_->gl.CheckReset() &&
                impl_->AttemptContextRecoveryLocked(out_error)) {
                continue;
            }
            return false;
        }

        const auto t1 = std::chrono::steady_clock::now();
        impl_->diag.last_total_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
        ++impl_->diag.frames_rendered;
        ++impl_->diag.cpu_upload_frames;
        impl_->diag.last_error_code = 0;
        return true;
    }

    return false;
}

bool GlDesktopEffectRenderer::ProcessCpuToCpuFallback(
    const cohavora_video_cpu_frame_v1& in_frame,
    const EffectFrameParams& params,
    cohavora_video_cpu_frame_v1* out_frame,
    std::string* out_error) {
    if (!out_frame) {
        if (out_error) *out_error = "Null out_frame";
        return false;
    }

    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->initialized) {
        if (out_error) *out_error = "GlDesktopEffectRenderer not initialized";
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();

    for (int attempt = 0; attempt < 2; ++attempt) {
        ScopedEglContext guard(
            impl_->egl, impl_->display, impl_->pbuffer_surface, impl_->pbuffer_surface, impl_->context);
        if (!guard.IsActive()) {
            const EGLint egl_err = impl_->egl.eglGetError ? impl_->egl.eglGetError() : kEglSuccess;
            if (attempt == 0 && egl_err == kEglContextLost &&
                impl_->AttemptContextRecoveryLocked(out_error)) {
                continue;
            }
            if (out_error) *out_error = "eglMakeCurrent failed in ProcessCpuToCpuFallback";
            return false;
        }

        GLuint t0_tex = 0, t1_tex = 0, t2_tex = 0;
        uint32_t fmt = 0;
        if (!impl_->UploadCpuPlanesToTextures(
                in_frame, t0_tex, t1_tex, t2_tex, fmt, out_error)) {
            return false;
        }

        GlOutputPoolSlot* slot = impl_->AcquirePoolSlot(in_frame.width, in_frame.height);
        if (!slot) {
            if (out_error) *out_error = "GL output pool exhausted";
            return false;
        }

        GlRenderTarget* pre_pass3_fg = nullptr;
        GlRenderTarget* pre_pass3_mask = nullptr;
        bool blur_premul_bg = false;
        if (!impl_->ExecuteThreePassPipeline(
                t0_tex, t1_tex, t2_tex, fmt,
                in_frame.width, in_frame.height,
                in_frame.timestamp_us, in_frame.rotation_degrees,
                params, pre_pass3_fg, pre_pass3_mask, blur_premul_bg, out_error)) {
            if (slot->lease_state) {
                std::lock_guard<std::mutex> lock_lease(slot->lease_state->mutex);
                slot->lease_state->in_use = false;
            }
            if (attempt == 0 && impl_->gl.CheckReset() &&
                impl_->AttemptContextRecoveryLocked(out_error)) {
                continue;
            }
            return false;
        }

        impl_->RenderFinalToSlot(
            pre_pass3_fg, pre_pass3_mask, blur_premul_bg, in_frame.width, in_frame.height, params, *slot);

        // Explicit CPU readback ONLY in fallback path
        const uint32_t w = in_frame.width;
        const uint32_t h = in_frame.height;
        const uint32_t row_bytes = w * 4u;
        impl_->gl.BindFramebuffer(kGlReadFramebuffer, slot->fbo);
        impl_->gl.PixelStorei(kGlPackAlignment, 1);
        impl_->gl.PixelStorei(kGlPackRowLength, 0);

        if (out_frame->planes[0].data != nullptr &&
            out_frame->planes[0].stride_bytes == row_bytes &&
            out_frame->planes[0].height_samples >= h) {
            impl_->gl.ReadPixels(
                0, 0, GLsizei(w), GLsizei(h), kGlRgba, kGlUnsignedByte, out_frame->planes[0].data);
        } else {
            impl_->fallback_cpu_buf.resize(size_t{row_bytes} * h);
            impl_->gl.ReadPixels(
                0, 0, GLsizei(w), GLsizei(h), kGlRgba, kGlUnsignedByte, impl_->fallback_cpu_buf.data());
            if (out_frame->planes[0].data != nullptr &&
                out_frame->planes[0].stride_bytes >= row_bytes &&
                out_frame->planes[0].height_samples >= h) {
                for (uint32_t y = 0; y < h; ++y) {
                    std::memcpy(
                        out_frame->planes[0].data + size_t{y} * out_frame->planes[0].stride_bytes,
                        impl_->fallback_cpu_buf.data() + size_t{y} * row_bytes,
                        row_bytes);
                }
            } else {
                out_frame->planes[0].data = impl_->fallback_cpu_buf.data();
                out_frame->planes[0].stride_bytes = row_bytes;
                out_frame->planes[0].width_samples = w;
                out_frame->planes[0].height_samples = h;
            }
        }

        if (slot->lease_state) {
            std::lock_guard<std::mutex> lock_lease(slot->lease_state->mutex);
            slot->lease_state->in_use = false;
        }

        out_frame->struct_size = sizeof(cohavora_video_cpu_frame_v1);
        out_frame->format_cap = COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA;
        out_frame->width = w;
        out_frame->height = h;
        out_frame->rotation_degrees = in_frame.rotation_degrees;
        out_frame->plane_count = 1u;
        out_frame->timestamp_us = in_frame.timestamp_us;

        const auto t1 = std::chrono::steady_clock::now();
        impl_->diag.last_total_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count());
        ++impl_->diag.frames_rendered;
        ++impl_->diag.cpu_upload_frames;
        ++impl_->diag.cpu_readback_frames;
        impl_->diag.last_error_code = 0;
        return true;
    }

    return false;
}

} // namespace cohavora::plugin
