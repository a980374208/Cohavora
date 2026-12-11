// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/gpu/gl_desktop_effect_renderer.h"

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
constexpr GLenum kGlStaticDraw = 0x88E4;
constexpr GLenum kGlDynamicDraw = 0x88E8;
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

    // Optional extensions
    void (*EGLImageTargetTexture2DOES)(GLenum, void*) = nullptr;
    GLenum (*GetGraphicsResetStatus)() = nullptr;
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

constexpr const char kGlslFsPass1Beauty[] = R"GLSL(
in vec2 v_uv;
layout(location = 0) out vec4 o_color;

uniform sampler2D u_plane0;
uniform sampler2D u_plane1;
uniform sampler2D u_plane2;
uniform sampler2D u_lut;

uniform vec4 u_yuv_row0;
uniform vec4 u_yuv_row1;
uniform vec4 u_yuv_row2;
uniform vec4 u_yuv_offset;
uniform vec4 u_beauty_params; // x=smooth, y=whiten, z=rosiness, w=sharpen
uniform vec4 u_lut_params;    // x=lut_strength, y=lut_grid_size, z=has_lut, w=input_format (0=RGBA,1=NV12,2=I420)
uniform vec4 u_frame_size;    // x=w, y=h, z=1/w, w=1/h
uniform int  u_active_faces;
uniform int  u_beauty_enabled;
uniform vec4 u_ellipses[12];
uniform vec4 u_ellipse_trig[12];

vec3 DecodeInputRgb(vec2 uv) {
    int fmt = int(u_lut_params.w + 0.5);
    if (fmt == 0) {
        return texture(u_plane0, uv).rgb;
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

float ComputeSkinProbability(vec3 rgb) {
    float cb = 0.5 - 0.168736 * rgb.r - 0.331264 * rgb.g + 0.5 * rgb.b;
    float cr = 0.5 + 0.5 * rgb.r - 0.418688 * rgb.g - 0.081312 * rgb.b;
    float w_cb = smoothstep(70.0 / 255.0, 82.0 / 255.0, cb) *
                 (1.0 - smoothstep(125.0 / 255.0, 136.0 / 255.0, cb));
    float w_cr = smoothstep(128.0 / 255.0, 138.0 / 255.0, cr) *
                 (1.0 - smoothstep(170.0 / 255.0, 182.0 / 255.0, cr));
    return clamp(0.25 + 0.75 * (w_cb * w_cr), 0.0, 1.0);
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
    float smooth_amt = beauty_on ? u_beauty_params.x : 0.0;
    float whiten_amt = beauty_on ? u_beauty_params.y : 0.0;
    float rosy_amt   = beauty_on ? u_beauty_params.z : 0.0;
    float sharp_amt  = beauty_on ? u_beauty_params.w : 0.0;
    float lut_amt    = beauty_on ? u_lut_params.x    : 0.0;

    if (smooth_amt <= 1e-4 && whiten_amt <= 1e-4 && rosy_amt <= 1e-4 &&
        sharp_amt <= 1e-4 && lut_amt <= 1e-4) {
        o_color = vec4(orig, 1.0);
        return;
    }

    float feat_prot = ComputeFeatureProtection(uv);
    float skin_prob = ComputeSkinProbability(orig);
    float skin_mask = skin_prob * (1.0 - 0.90 * feat_prot);

    vec3 result = orig;
    vec2 px = u_frame_size.zw;

    if (smooth_amt > 1e-4 || sharp_amt > 1e-4) {
        const vec2 kOffsets[8] = vec2[8](
            vec2(-1.5, -1.5), vec2(0.0, -2.0), vec2(1.5, -1.5),
            vec2(-2.0,  0.0),                  vec2(2.0,  0.0),
            vec2(-1.5,  1.5), vec2(0.0,  2.0), vec2(1.5,  1.5)
        );
        vec3 sum_bilat = orig;
        float w_sum = 1.0;
        vec3 sum_blur4 = vec3(0.0);
        float inv_sigma2 = 1.0 / max(0.004, 0.018 + 0.045 * smooth_amt);

        for (int i = 0; i < 8; ++i) {
            vec3 s = DecodeInputRgb(clamp(uv + kOffsets[i] * px * (1.0 + smooth_amt), 0.0, 1.0));
            vec3 d = s - orig;
            float dist2 = dot(d, d);
            float w = exp(-dist2 * inv_sigma2);
            sum_bilat += s * w;
            w_sum += w;
            if (i == 1 || i == 3 || i == 4 || i == 6) {
                sum_blur4 += s;
            }
        }
        vec3 bilat = sum_bilat / w_sum;
        result = mix(orig, bilat, smooth_amt * skin_mask);

        if (sharp_amt > 1e-4) {
            vec3 blur4 = sum_blur4 * 0.25;
            vec3 detail = orig - blur4;
            float detail_gain = sharp_amt * (0.45 + 0.35 * feat_prot);
            result = clamp(result + detail * detail_gain, 0.0, 1.0);
        }
    }

    if (whiten_amt > 1e-4) {
        float w_weight = whiten_amt * skin_mask;
        vec3 lifted = result + w_weight * 0.16 * (1.0 - result) * (0.45 + 0.55 * result);
        result = clamp(lifted, 0.0, 1.0);
    }

    if (rosy_amt > 1e-4) {
        float r_weight = rosy_amt * skin_mask;
        result.r = clamp(result.r + r_weight * 0.075 * (1.0 - result.r * 0.5), 0.0, 1.0);
        result.g = clamp(result.g - r_weight * 0.012, 0.0, 1.0);
        result.b = clamp(result.b - r_weight * 0.024, 0.0, 1.0);
    }

    if (lut_amt > 1e-4) {
        vec3 graded = result;
        if (u_lut_params.z > 0.5) {
            graded = Sample2DLut(result, u_lut_params.y);
        } else {
            graded = result * result * (3.0 - 2.0 * result);
            graded = mix(result, graded, 0.35);
        }
        result = mix(result, graded, lut_amt);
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
uniform vec4 u_flags;       // x=has_bg_image

float GuidedBilateralMask(vec2 uv, vec3 fg_rgb) {
    if (u_bg_params.w < 0.5) {
        return 1.0;
    }
    float center_luma = dot(fg_rgb, vec3(0.299, 0.587, 0.114));
    vec2 mask_step = 1.0 / max(u_tex_info.zw, vec2(64.0));
    vec2 fg_step   = 1.0 / max(u_tex_info.xy, vec2(64.0));

    float sum_w = 0.0;
    float sum_m = 0.0;
    float inv_sigma_luma2 = 1.0 / 0.020;

    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            vec2 off = vec2(float(dx), float(dy));
            float m = texture(u_mask, clamp(uv + off * mask_step, 0.0, 1.0)).r;
            vec3 n_rgb = texture(u_fg, clamp(uv + off * fg_step * 2.0, 0.0, 1.0)).rgb;
            float n_luma = dot(n_rgb, vec3(0.299, 0.587, 0.114));
            float dl = n_luma - center_luma;
            float w_spatial = (dx == 0 && dy == 0) ? 0.25 : ((dx == 0 || dy == 0) ? 0.125 : 0.0625);
            float w = w_spatial * exp(-dl * dl * inv_sigma_luma2);
            sum_m += m * w;
            sum_w += w;
        }
    }
    float guided = (sum_w > 1e-5) ? (sum_m / sum_w) : texture(u_mask, uv).r;
    float feather = mix(0.03, 0.24, clamp(u_bg_params.z, 0.0, 1.0));
    return smoothstep(0.50 - feather, 0.50 + feather, guided);
}

void main() {
    vec2 uv = v_uv;
    vec3 fg = texture(u_fg, uv).rgb;
    int mode = int(u_bg_params.x + 0.5);

    if (mode != 1 && mode != 2) {
        o_color = vec4(fg, 1.0);
        return;
    }

    float alpha = GuidedBilateralMask(uv, fg);
    vec3 bg = fg;
    if (mode == 1) {
        vec3 blurred = texture(u_blur, uv).rgb;
        bg = mix(fg, blurred, clamp(u_bg_params.y, 0.0, 1.0));
    } else if (mode == 2) {
        if (u_flags.x > 0.5) {
            vec2 bg_uv = uv * u_bg_uv_xform.xy + u_bg_uv_xform.zw;
            bg = texture(u_bg_image, clamp(bg_uv, 0.0, 1.0)).rgb;
        } else {
            bg = texture(u_blur, uv).rgb;
        }
    }
    o_color = vec4(mix(bg, fg, alpha), 1.0);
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
};

struct GlSlotReleaseProxy {
    std::shared_ptr<GlSlotLeaseState> state;
    std::atomic<uint32_t> refcount{1};
};

void ReleaseGlPooledFrameCallback(void* owner, const lk_native_sync_token* retirement_sync) {
    auto* proxy = static_cast<GlSlotReleaseProxy*>(owner);
    if (!proxy) {
        return;
    }
    if (proxy->state) {
        std::lock_guard<std::mutex> lock(proxy->state->mutex);
        proxy->state->in_use = false;
        if (retirement_sync &&
            retirement_sync->struct_size == sizeof(lk_native_sync_token) &&
            retirement_sync->sync_kind == LK_NATIVE_SYNC_NONE) {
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
    GLuint prog_pass1 = 0;
    GLuint prog_pass2 = 0;
    GLuint prog_mask_ema = 0;
    GLuint prog_kdown = 0;
    GLuint prog_kup = 0;
    GLuint prog_pass3 = 0;
    GLuint prog_oes_blit = 0;

    // Uniform locations (cached once at link)
    struct {
        GLint plane0 = -1, plane1 = -1, plane2 = -1, lut = -1;
        GLint yuv_row0 = -1, yuv_row1 = -1, yuv_row2 = -1, yuv_offset = -1;
        GLint beauty_params = -1, lut_params = -1, frame_size = -1;
        GLint active_faces = -1, beauty_enabled = -1;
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
        GLint fg = -1, mask = -1, blur = -1, bg_image = -1;
        GLint bg_params = -1, tex_info = -1, bg_uv_xform = -1, flags = -1;
    } u3;

    // Intermediate GPU render targets
    GlRenderTarget rt_pass1{};
    GlRenderTarget rt_pass2_color{};
    GlRenderTarget rt_pass2_mask{};
    GLuint fbo_pass2_mrt = 0;
    GlRenderTarget rt_pass2_alt_color{};
    GlRenderTarget rt_pass2_alt_mask{};
    GlRenderTarget rt_kawase_down1{};
    GlRenderTarget rt_kawase_down2{};
    GlRenderTarget rt_kawase_down3{};
    GlRenderTarget rt_kawase_up2{};
    GlRenderTarget rt_kawase_up1{};
    GlRenderTarget rt_oes_in{};

    GlDynamicTexture tex_seg_raw{};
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

        prog_pass1 = LinkProgram(prefix, kGlslVsFullscreen, kGlslFsPass1Beauty, out_error);
        prog_pass2 = LinkProgram(prefix, kGlslVsMeshWarp, kGlslFsPass2Reshape, out_error);
        prog_mask_ema = LinkProgram(prefix, kGlslVsFullscreen, kGlslFsMaskTemporalEma, out_error);
        prog_kdown = LinkProgram(prefix, kGlslVsFullscreen, kGlslFsKawaseDown, out_error);
        prog_kup = LinkProgram(prefix, kGlslVsFullscreen, kGlslFsKawaseUp, out_error);
        prog_pass3 = LinkProgram(prefix, kGlslVsFullscreen, kGlslFsPass3Composite, out_error);
        if (!prog_pass1 || !prog_pass2 || !prog_mask_ema || !prog_kdown || !prog_kup || !prog_pass3) {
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

        u1.plane0 = gl.GetUniformLocation(prog_pass1, "u_plane0");
        u1.plane1 = gl.GetUniformLocation(prog_pass1, "u_plane1");
        u1.plane2 = gl.GetUniformLocation(prog_pass1, "u_plane2");
        u1.lut = gl.GetUniformLocation(prog_pass1, "u_lut");
        u1.yuv_row0 = gl.GetUniformLocation(prog_pass1, "u_yuv_row0");
        u1.yuv_row1 = gl.GetUniformLocation(prog_pass1, "u_yuv_row1");
        u1.yuv_row2 = gl.GetUniformLocation(prog_pass1, "u_yuv_row2");
        u1.yuv_offset = gl.GetUniformLocation(prog_pass1, "u_yuv_offset");
        u1.beauty_params = gl.GetUniformLocation(prog_pass1, "u_beauty_params");
        u1.lut_params = gl.GetUniformLocation(prog_pass1, "u_lut_params");
        u1.frame_size = gl.GetUniformLocation(prog_pass1, "u_frame_size");
        u1.active_faces = gl.GetUniformLocation(prog_pass1, "u_active_faces");
        u1.beauty_enabled = gl.GetUniformLocation(prog_pass1, "u_beauty_enabled");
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

    void ShutdownLocked() noexcept {
        if (display != kEglNoDisplay && context != kEglNoContext && egl.eglMakeCurrent) {
            ScopedEglContext guard(egl, display, pbuffer_surface, pbuffer_surface, context);
            if (!guard.IsActive()) {
                gl.context_lost = true;
            }
            rt_pass1.Destroy(gl);
            rt_pass2_color.Destroy(gl);
            rt_pass2_mask.Destroy(gl);
            if (!gl.context_lost && fbo_pass2_mrt) {
                gl.DeleteFramebuffers(1, &fbo_pass2_mrt);
            }
            fbo_pass2_mrt = 0;
            rt_pass2_alt_color.Destroy(gl);
            rt_pass2_alt_mask.Destroy(gl);
            rt_kawase_down1.Destroy(gl);
            rt_kawase_down2.Destroy(gl);
            rt_kawase_down3.Destroy(gl);
            rt_kawase_up2.Destroy(gl);
            rt_kawase_up1.Destroy(gl);
            rt_oes_in.Destroy(gl);
            tex_seg_raw.Destroy(gl);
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
                if (prog_pass1) gl.DeleteProgram(prog_pass1);
                if (prog_pass2) gl.DeleteProgram(prog_pass2);
                if (prog_mask_ema) gl.DeleteProgram(prog_mask_ema);
                if (prog_kdown) gl.DeleteProgram(prog_kdown);
                if (prog_kup) gl.DeleteProgram(prog_kup);
                if (prog_pass3) gl.DeleteProgram(prog_pass3);
                if (prog_oes_blit) gl.DeleteProgram(prog_oes_blit);
                if (vao_empty) gl.DeleteVertexArrays(1, &vao_empty);
                if (vao_mesh) gl.DeleteVertexArrays(1, &vao_mesh);
                if (vbo_mesh) gl.DeleteBuffers(1, &vbo_mesh);
                if (ebo_mesh) gl.DeleteBuffers(1, &ebo_mesh);
            }
        } else {
            for (auto& slot : output_pool) {
                slot.Destroy(egl, display, gl);
            }
        }

        prog_pass1 = prog_pass2 = prog_mask_ema = prog_kdown = prog_kup = prog_pass3 = prog_oes_blit = 0;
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
        tex.revision = revision;
        return true;
    }

    GlOutputPoolSlot* AcquirePoolSlot(uint32_t w, uint32_t h) {
        for (auto& slot : output_pool) {
            bool slot_discarded = false;
            if (slot.lease_state) {
                std::lock_guard<std::mutex> lock(slot.lease_state->mutex);
                if (slot.lease_state->in_use) {
                    continue;
                }
                if (slot.lease_state->discard) {
                    slot_discarded = true;
                    slot.lease_state->discard = false;
                }
            }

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
                slot.release_proxy = new GlSlotReleaseProxy{slot.lease_state, {1u}};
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
        const EffectFrameParams& params,
        GlRenderTarget*& out_final_rt,
        std::string* out_error) {
        out_final_rt = nullptr;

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

        // ---------------------------------------------------------------------
        // Pass 1: Skin Beauty + Feature Protection + 2D Hald/Strip LUT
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

            float row0[4], row1[4], row2[4], offset[4];
            FillGlYuvMatrix(params.color_matrix, params.color_range, row0, row1, row2, offset);
            gl.Uniform4fv(u1.yuv_row0, 1, row0);
            gl.Uniform4fv(u1.yuv_row1, 1, row1);
            gl.Uniform4fv(u1.yuv_row2, 1, row2);
            gl.Uniform4fv(u1.yuv_offset, 1, offset);

            const auto& beauty = params.config.beauty;
            gl.Uniform4f(
                u1.beauty_params,
                std::clamp(beauty.smooth, 0.0f, 1.0f),
                std::clamp(beauty.whiten, 0.0f, 1.0f),
                std::clamp(beauty.rosiness, 0.0f, 1.0f),
                std::clamp(beauty.sharpen, 0.0f, 1.0f));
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
            }
        } else if (!need_bg) {
            mask_ema_valid = false;
        }

        // ---------------------------------------------------------------------
        // Pass 2: 264-Triangle Facial Reshape Mesh + Radial Eye Enlargement (MRT)
        // ---------------------------------------------------------------------
        GlRenderTarget* post_pass2_color = &rt_pass1;

        const bool run_reshape =
            params.config.reshape.enabled &&
            params.reshape_mesh != nullptr &&
            params.reshape_mesh->active_face_count > 0 &&
            params.reshape_mesh->has_any_deformation;

        if (run_reshape) {
            const bool need_rebuild_mrt =
                !fbo_pass2_mrt ||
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
                    if (out_error) *out_error = "GL Pass 2 MRT FBO incomplete";
                    return false;
                }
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
        }

        // ---------------------------------------------------------------------
        // Pass 3: Dual-Kawase Pyramid + Guided Bilateral Mask + Compositing
        // ---------------------------------------------------------------------
        const auto bg_mode = params.config.virtual_background.mode;
        if (bg_mode != VirtualBackgroundMode::Blur && bg_mode != VirtualBackgroundMode::Image) {
            out_final_rt = post_pass2_color;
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

        const bool need_kawase = (bg_mode == VirtualBackgroundMode::Blur) || !has_bg_image;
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

            const float blur_scale =
                0.75f + 1.50f * std::clamp(params.config.virtual_background.blur_strength, 0.0f, 1.0f);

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

            run_kawase(true, post_pass2_color->tex, rt_kawase_down1);
            run_kawase(true, rt_kawase_down1.tex, rt_kawase_down2);
            run_kawase(true, rt_kawase_down2.tex, rt_kawase_down3);
            run_kawase(false, rt_kawase_down3.tex, rt_kawase_up2);
            run_kawase(false, rt_kawase_up2.tex, rt_kawase_up1);
        }

        // Write Pass 3 composite directly into a temporary or pooled slot?
        // Using rt_pass1? Wait: if post_pass2_color == &rt_pass1, we must NOT read & write rt_pass1 simultaneously!
        // So allocate a dedicated Pass 3 target or render directly into the acquired GlOutputPoolSlot!
        // Wait: returning rt_pass2_color when Pass 3 is used would overwrite; let's render Pass 3 directly
        // into the caller's target FBO or rt_pass2_color (since Pass 2 already copied if run_reshape; if !run_reshape,
        // rt_pass2_color is free!). Even cleaner: render Pass 3 directly into the acquired OutputPoolSlot!
        // Let's signal out_final_rt = nullptr when Pass 3 renders into OutputPoolSlot, OR keep one rt_pass3_rgba?
        // Actually: rendering directly into OutputPoolSlot saves an entire full-res blit!
        // Let's handle that cleanly via a helper RenderPass3ToFbo!
        out_final_rt = post_pass2_color;
        return true;
    }

    bool RenderFinalToSlot(
        GlRenderTarget* pre_pass3_fg,
        GlRenderTarget* pre_pass3_mask,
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
            std::clamp(params.config.virtual_background.blur_strength, 0.0f, 1.0f),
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
        gl.Uniform4f(u3.flags, has_bg_image ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f);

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

        if (out_gpu_view) {
            out_gpu_view->gl_texture_id = slot.tex;
            out_gpu_view->dmabuf_fd = slot.dmabuf_fd;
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
            desc.frame_kind = (slot.dmabuf_fd >= 0) ? LK_NATIVE_FRAME_LINUX_DMABUF : 0u;
            desc.path = static_cast<uint32_t>(params.output_path);
            desc.width = slot.width;
            desc.height = slot.height;
            desc.rotation_degrees = rotation_degrees;
            desc.color_matrix = params.color_matrix;
            desc.color_range = params.color_range;
            desc.timestamp_us = timestamp_us;
            desc.allocation_id = slot.allocation_id;
            desc.native_handle = (slot.dmabuf_fd >= 0)
                ? static_cast<uintptr_t>(slot.dmabuf_fd)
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
        if (!ExecuteThreePassPipeline(t0, t1, t2, fmt, width, height, params, pre_pass3_fg, out_error)) {
            return false;
        }
        const bool run_reshape =
            params.config.reshape.enabled &&
            params.reshape_mesh != nullptr &&
            params.reshape_mesh->active_face_count > 0 &&
            params.reshape_mesh->has_any_deformation;
        GlRenderTarget* pre_pass3_mask = nullptr;
        if (params.config.virtual_background.mode == VirtualBackgroundMode::Blur ||
            params.config.virtual_background.mode == VirtualBackgroundMode::Image) {
            if (run_reshape && rt_pass2_mask.tex != 0) {
                pre_pass3_mask = &rt_pass2_mask;
            } else if (mask_ema_valid) {
                pre_pass3_mask = &rt_mask_ema[(mask_ema_index ^ 1u) & 1u];
            }
        }

        GlOutputPoolSlot* slot = AcquirePoolSlot(width, height);
        if (!slot) {
            if (out_error) *out_error = "GL output pool exhausted (4 slots retained)";
            return false;
        }
        if (!RenderFinalToSlot(pre_pass3_fg, pre_pass3_mask, width, height, params, *slot)) {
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
}

void GlDesktopEffectRenderer::ResetTemporalState() noexcept {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->mask_ema_valid = false;
    impl_->mask_ema_index = 0;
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

        // Wait on incoming POSIX sync fd on GPU if provided
        if (in_dmabuf.fence_fd >= 0 && impl_->has_native_fence_fd && impl_->egl.eglWaitSyncKHR) {
            const EGLint sync_attrs[] = {kEglSyncNativeFenceFdAndroid, in_dmabuf.fence_fd, kEglNone};
            EGLSyncKHR in_sync = impl_->egl.eglCreateSyncKHR(
                impl_->display, kEglSyncNativeFenceAndroid, sync_attrs);
            if (in_sync != kEglNoSyncKhr) {
                impl_->egl.eglWaitSyncKHR(impl_->display, in_sync, 0);
                impl_->egl.eglDestroySyncKHR(impl_->display, in_sync);
            }
        }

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
        if (!impl_->ExecuteThreePassPipeline(
                t0_tex, t1_tex, t2_tex, fmt,
                in_frame.width, in_frame.height,
                params, pre_pass3_fg, out_error)) {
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

        const bool run_reshape =
            params.config.reshape.enabled &&
            params.reshape_mesh != nullptr &&
            params.reshape_mesh->active_face_count > 0 &&
            params.reshape_mesh->has_any_deformation;
        GlRenderTarget* pre_pass3_mask = nullptr;
        if (params.config.virtual_background.mode == VirtualBackgroundMode::Blur ||
            params.config.virtual_background.mode == VirtualBackgroundMode::Image) {
            if (run_reshape && impl_->rt_pass2_mask.tex != 0) {
                pre_pass3_mask = &impl_->rt_pass2_mask;
            } else if (impl_->mask_ema_valid) {
                pre_pass3_mask = &impl_->rt_mask_ema[(impl_->mask_ema_index ^ 1u) & 1u];
            }
        }

        impl_->RenderFinalToSlot(
            pre_pass3_fg, pre_pass3_mask, in_frame.width, in_frame.height, params, *slot);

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
