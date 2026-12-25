// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <android/hardware_buffer.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <dlfcn.h>
#include <jni.h>
#include <android/log.h>

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <vector>

struct AHardwareBuffer;

#ifndef GL_TEXTURE_EXTERNAL_OES
#define GL_TEXTURE_EXTERNAL_OES 0x8D65
#endif
#ifndef EGL_IMAGE_PRESERVED_KHR
#define EGL_IMAGE_PRESERVED_KHR 0x30D2
#endif
#ifndef EGL_NATIVE_BUFFER_ANDROID
#define EGL_NATIVE_BUFFER_ANDROID 0x3140
#endif
#ifndef EGL_SYNC_NATIVE_FENCE_ANDROID
#define EGL_SYNC_NATIVE_FENCE_ANDROID 0x3144
#endif
#ifndef EGL_SYNC_NATIVE_FENCE_FD_ANDROID
#define EGL_SYNC_NATIVE_FENCE_FD_ANDROID 0x3145
#endif
#ifndef EGL_SYNC_STATUS_KHR
#define EGL_SYNC_STATUS_KHR 0x30F1
#endif
#ifndef EGL_SIGNALED_KHR
#define EGL_SIGNALED_KHR 0x30F2
#endif
#ifndef EGL_UNSIGNALED_KHR
#define EGL_UNSIGNALED_KHR 0x30F3
#endif
#ifndef EGL_TIMESTAMPS_ANDROID
#define EGL_TIMESTAMPS_ANDROID 0x3430
#endif
#ifndef EGL_RENDERING_COMPLETE_TIME_ANDROID
#define EGL_RENDERING_COMPLETE_TIME_ANDROID 0x3435
#endif
#ifndef EGL_COMPOSITION_LATCH_TIME_ANDROID
#define EGL_COMPOSITION_LATCH_TIME_ANDROID 0x3436
#endif
#ifndef EGL_DISPLAY_PRESENT_TIME_ANDROID
#define EGL_DISPLAY_PRESENT_TIME_ANDROID 0x343A
#endif
#ifndef EGL_TIMESTAMP_PENDING_ANDROID
#define EGL_TIMESTAMP_PENDING_ANDROID static_cast<EGLnsecsANDROID>(-2)
#endif
#ifndef EGL_TIMESTAMP_INVALID_ANDROID
#define EGL_TIMESTAMP_INVALID_ANDROID static_cast<EGLnsecsANDROID>(-1)
#endif

namespace {

constexpr jint kDrawFailed = std::numeric_limits<jint>::min();
constexpr int kPixelSyncPosixFd = 3;

using FnEglGetNativeClientBufferAndroid = EGLClientBuffer(EGLAPIENTRYP)(const AHardwareBuffer*);
using FnEglCreateImageKhr = EGLImageKHR(EGLAPIENTRYP)(EGLDisplay, EGLContext, EGLenum, EGLClientBuffer, const EGLint*);
using FnEglDestroyImageKhr = EGLBoolean(EGLAPIENTRYP)(EGLDisplay, EGLImageKHR);
using FnEglCreateSyncKhr = EGLSyncKHR(EGLAPIENTRYP)(EGLDisplay, EGLenum, const EGLint*);
using FnEglDestroySyncKhr = EGLBoolean(EGLAPIENTRYP)(EGLDisplay, EGLSyncKHR);
using FnEglWaitSyncKhr = EGLBoolean(EGLAPIENTRYP)(EGLDisplay, EGLSyncKHR, EGLint);
using FnEglDupNativeFenceFdAndroid = EGLint(EGLAPIENTRYP)(EGLDisplay, EGLSyncKHR);
using FnEglGetSyncAttribKhr = EGLBoolean(EGLAPIENTRYP)(EGLDisplay, EGLSyncKHR, EGLint, EGLint*);
using FnGlEglImageTargetTexture2DOes = void(GL_APIENTRYP)(GLenum, GLeglImageOES);
using FnAHardwareBufferDescribe = void (*)(const AHardwareBuffer*, AHardwareBuffer_Desc*);
using FnAHardwareBufferRef = void (*)(AHardwareBuffer*);
using FnEglGetNextFrameIdAndroid = EGLBoolean(EGLAPIENTRYP)(EGLDisplay, EGLSurface, EGLuint64KHR*);
using FnEglGetFrameTimestampSupportedAndroid = EGLBoolean(EGLAPIENTRYP)(EGLDisplay, EGLSurface, EGLint);
using FnEglGetFrameTimestampsAndroid = EGLBoolean(EGLAPIENTRYP)(
    EGLDisplay, EGLSurface, EGLuint64KHR, EGLint, const EGLint*, EGLnsecsANDROID*);

// Dynamic Android 10+ (API 29) ASurfaceControl HWC direct composition bindings.
struct ASurfaceControl;
struct ASurfaceTransaction;
struct ARectNative {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
};
using FnASurfaceControlCreateFromWindow = ASurfaceControl* (*)(ANativeWindow*, const char*);
using FnASurfaceControlRelease = void (*)(ASurfaceControl*);
using FnASurfaceTransactionCreate = ASurfaceTransaction* (*)();
using FnASurfaceTransactionDelete = void (*)(ASurfaceTransaction*);
using FnASurfaceTransactionApply = void (*)(ASurfaceTransaction*);
using FnASurfaceTransactionSetBuffer = void (*)(ASurfaceTransaction*, ASurfaceControl*, AHardwareBuffer*, int);
using FnASurfaceTransactionSetGeometry = void (*)(
    ASurfaceTransaction*, ASurfaceControl*, const ARectNative&, const ARectNative&, int32_t);
using FnASurfaceTransactionSetVisibility = void (*)(ASurfaceTransaction*, ASurfaceControl*, int8_t);
using FnASurfaceTransactionSetBufferTransparency = void (*)(ASurfaceTransaction*, ASurfaceControl*, int8_t);

struct SurfaceControlApi {
    FnASurfaceControlCreateFromWindow createFromWindow = nullptr;
    FnASurfaceControlRelease release = nullptr;
    FnASurfaceTransactionCreate txCreate = nullptr;
    FnASurfaceTransactionDelete txDelete = nullptr;
    FnASurfaceTransactionApply txApply = nullptr;
    FnASurfaceTransactionSetBuffer txSetBuffer = nullptr;
    FnASurfaceTransactionSetGeometry txSetGeometry = nullptr;
    FnASurfaceTransactionSetVisibility txSetVisibility = nullptr;
    FnASurfaceTransactionSetBufferTransparency txSetTransparency = nullptr;

    bool available() const noexcept {
        return createFromWindow && release && txCreate && txDelete && txApply &&
               txSetBuffer && txSetGeometry && txSetVisibility;
    }
};

struct CachedEglImageSlot {
    AHardwareBuffer* buffer = nullptr;
    int width = 0;
    int height = 0;
    EGLImageKHR image = EGL_NO_IMAGE_KHR;
    uint64_t lastUsed = 0;
};
constexpr size_t kEglImageCacheCapacity = 12;

bool HasEglExtension(const char* extensions, const char* target) {
    if (!extensions || !target) return false;
    const size_t targetLen = std::strlen(target);
    if (targetLen == 0) return false;
    const char* cur = extensions;
    while (*cur) {
        while (*cur == ' ') ++cur;
        if (!*cur) break;
        const char* end = cur;
        while (*end && *end != ' ') ++end;
        if (static_cast<size_t>(end - cur) == targetLen && std::strncmp(cur, target, targetLen) == 0) {
            return true;
        }
        cur = end;
    }
    return false;
}

struct EglRendererContext {
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLConfig config = nullptr;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface pbuffer = EGL_NO_SURFACE;

    GLuint oesProgram = 0;
    GLuint oesTex = 0;
    GLint oesPosLoc = -1;
    GLint oesUvLoc = -1;
    GLint oesTexLoc = -1;

    GLuint i420Program = 0;
    GLint i420PosLoc = -1;
    GLint i420UvLoc = -1;
    GLint i420TexYLoc = -1;
    GLint i420TexULoc = -1;
    GLint i420TexVLoc = -1;
    GLint i420MatrixLoc = -1;
    GLint i420FullRangeLoc = -1;
    GLuint yuvTex[3] = {0, 0, 0};

    FnEglGetNativeClientBufferAndroid getNativeClientBuffer = nullptr;
    FnEglCreateImageKhr createImage = nullptr;
    FnEglDestroyImageKhr destroyImage = nullptr;
    FnEglCreateSyncKhr createSync = nullptr;
    FnEglDestroySyncKhr destroySync = nullptr;
    FnEglWaitSyncKhr waitSync = nullptr;
    FnEglDupNativeFenceFdAndroid dupFence = nullptr;
    FnEglGetSyncAttribKhr getSyncAttrib = nullptr;
    FnGlEglImageTargetTexture2DOes imageTargetTex2D = nullptr;
    FnAHardwareBufferDescribe describeHardwareBuffer = nullptr;
    FnAHardwareBufferRef acquireHardwareBuffer = nullptr;
    FnAHardwareBufferRef releaseHardwareBuffer = nullptr;
    SurfaceControlApi surfaceControl{};
    std::array<CachedEglImageSlot, kEglImageCacheCapacity> eglImageCache{};
    uint64_t eglImageLruClock = 0;
    bool hasFrameTimestampsExtension = false;
    FnEglGetNextFrameIdAndroid getNextFrameId = nullptr;
    FnEglGetFrameTimestampSupportedAndroid getFrameTimestampSupported = nullptr;
    FnEglGetFrameTimestampsAndroid getFrameTimestamps = nullptr;

    std::vector<uint8_t> scratchPlane;
};

struct EglWindowSurface {
    ANativeWindow* window = nullptr;
    EGLSurface surface = EGL_NO_SURFACE;
    ASurfaceControl* hwcSurfaceControl = nullptr;
    bool hwcAttempted = false;
    bool hwcActive = false;
    int width = 0;
    int height = 0;
    bool timestampsSupported = false;
    bool timestampsProbed = false;
    bool timestampsLogged = false;
};

GLuint CompileShader(GLenum kind, const char* src) {
    GLuint shader = glCreateShader(kind);
    if (!shader) return 0;
    glShaderSource(shader, 1, &src, nullptr);
    glCompileShader(shader);
    GLint compiled = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (!compiled) {
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint LinkProgram(const char* vertSrc, const char* fragSrc) {
    GLuint v = CompileShader(GL_VERTEX_SHADER, vertSrc);
    GLuint f = CompileShader(GL_FRAGMENT_SHADER, fragSrc);
    GLuint prog = 0;
    if (v && f) {
        prog = glCreateProgram();
        if (prog) {
            glAttachShader(prog, v);
            glAttachShader(prog, f);
            glLinkProgram(prog);
            GLint linked = 0;
            glGetProgramiv(prog, GL_LINK_STATUS, &linked);
            if (!linked) {
                glDeleteProgram(prog);
                prog = 0;
            }
        }
    }
    if (v) glDeleteShader(v);
    if (f) glDeleteShader(f);
    return prog;
}

bool MakeSurfaceCurrent(EglRendererContext* ctx, EGLSurface surf) {
    if (!ctx || ctx->display == EGL_NO_DISPLAY || ctx->context == EGL_NO_CONTEXT || surf == EGL_NO_SURFACE) {
        return false;
    }
    if (eglGetCurrentContext() == ctx->context &&
        eglGetCurrentSurface(EGL_DRAW) == surf &&
        eglGetCurrentSurface(EGL_READ) == surf) {
        return true;
    }
    return eglMakeCurrent(ctx->display, surf, surf, ctx->context) == EGL_TRUE;
}

void QueryViewportSize(EglRendererContext* ctx, EglWindowSurface* win, int& outW, int& outH) {
    EGLint surfW = 0;
    EGLint surfH = 0;
    eglQuerySurface(ctx->display, win->surface, EGL_WIDTH, &surfW);
    eglQuerySurface(ctx->display, win->surface, EGL_HEIGHT, &surfH);
    if (win->width > 0 && win->height > 0) {
        if (win->window && (surfW != win->width || surfH != win->height)) {
            ANativeWindow_setBuffersGeometry(win->window, win->width, win->height, 0);
        }
        outW = win->width;
        outH = win->height;
        return;
    }
    outW = surfW > 0 ? surfW : win->width;
    outH = surfH > 0 ? surfH : win->height;
}

// Compute quad NDC vertex positions and UV pairs matching TRIANGLE_STRIP:
// (-1,-1), (1,-1), (-1,1), (1,1).
// Uses aspect-fit scaling so the video never crops or stretches inside the target
// container, leaving uncovered margins transparent (alpha = 0 after glClear).
void BuildAspectFitGeometry(
    int srcW,
    int srcH,
    int dstW,
    int dstH,
    int rotationDeg,
    bool mirrorX,
    bool topLeftOrigin,
    GLfloat outPos[8],
    GLfloat outUvs[8]
) {
    const int normRot = ((rotationDeg % 360) + 360) % 360;
    const bool swapped = (normRot == 90 || normRot == 270);
    const float effW = static_cast<float>(swapped ? srcH : srcW);
    const float effH = static_cast<float>(swapped ? srcW : srcH);

    float scaleX = 1.0f;
    float scaleY = 1.0f;
    if (effW > 0.0f && effH > 0.0f && dstW > 0 && dstH > 0) {
        const float srcAspect = effW / effH;
        const float dstAspect = static_cast<float>(dstW) / static_cast<float>(dstH);
        if (srcAspect > dstAspect) {
            scaleY = dstAspect / srcAspect;
        } else if (srcAspect < dstAspect) {
            scaleX = srcAspect / dstAspect;
        }
    }

    // Screen NDC corners matching TRIANGLE_STRIP (-1,-1), (1,-1), (-1,1), (1,1)
    static constexpr float kCorners[4][2] = {
        {-1.0f, -1.0f},
        { 1.0f, -1.0f},
        {-1.0f,  1.0f},
        { 1.0f,  1.0f}
    };

    for (int i = 0; i < 4; ++i) {
        outPos[i * 2] = kCorners[i][0] * scaleX;
        outPos[i * 2 + 1] = kCorners[i][1] * scaleY;

        float x = kCorners[i][0];
        float y = kCorners[i][1];
        if (mirrorX) x = -x;

        // Both CPU I420 buffers and AHardwareBuffers imported directly via
        // EGL_NATIVE_BUFFER_ANDROID store row 0 at the top (v = 0.0),
        // opposite to GLES NDC +y (screen top). Map screen top to v = 0 when topLeftOrigin is true.
        float u = (x + 1.0f) * 0.5f;
        float v = topLeftOrigin ? (1.0f - y) * 0.5f : (y + 1.0f) * 0.5f;

        float ru = u;
        float rv = v;
        if (normRot == 90) {
            ru = v;
            rv = 1.0f - u;
        } else if (normRot == 180) {
            ru = 1.0f - u;
            rv = 1.0f - v;
        } else if (normRot == 270) {
            ru = 1.0f - v;
            rv = u;
        }
        outUvs[i * 2] = ru;
        outUvs[i * 2 + 1] = rv;
    }
}

bool UploadPackedPlanePtr(
    EglRendererContext* ctx,
    const uint8_t* bytes,
    int64_t availableBytes,
    int planeW,
    int planeH,
    int strideBytes
) {
    if (!ctx || !bytes || planeW <= 0 || planeH <= 0 || strideBytes < planeW) {
        return false;
    }
    const int64_t minRequired = static_cast<int64_t>(planeH - 1) * strideBytes + planeW;
    if (availableBytes < minRequired) {
        return false;
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (strideBytes == planeW) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, planeW, planeH, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, bytes);
    } else {
        const size_t tightBytes = static_cast<size_t>(planeW) * static_cast<size_t>(planeH);
        if (ctx->scratchPlane.size() < tightBytes) {
            ctx->scratchPlane.resize(tightBytes);
        }
        uint8_t* dst = ctx->scratchPlane.data();
        for (int row = 0; row < planeH; ++row) {
            std::memcpy(dst + static_cast<size_t>(row) * planeW,
                        bytes + static_cast<size_t>(row) * strideBytes,
                        static_cast<size_t>(planeW));
        }
        glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, planeW, planeH, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, dst);
    }
    return true;
}

bool UploadPackedPlane(
    JNIEnv* env,
    EglRendererContext* ctx,
    jbyteArray arr,
    int planeW,
    int planeH,
    int strideBytes
) {
    if (!env || !ctx || !arr || planeW <= 0 || planeH <= 0 || strideBytes < planeW) {
        return false;
    }
    const jsize arrLen = env->GetArrayLength(arr);
    jbyte* raw = env->GetByteArrayElements(arr, nullptr);
    if (!raw) return false;
    const bool ok = UploadPackedPlanePtr(
        ctx, reinterpret_cast<const uint8_t*>(raw), static_cast<int64_t>(arrLen), planeW, planeH, strideBytes);
    env->ReleaseByteArrayElements(arr, raw, JNI_ABORT);
    return ok;
}

bool UploadPackedDirectPlane(
    JNIEnv* env,
    EglRendererContext* ctx,
    jobject buf,
    int planeBytes,
    int planeW,
    int planeH,
    int strideBytes
) {
    if (!env || !ctx || !buf || planeBytes <= 0) {
        return false;
    }
    void* ptr = env->GetDirectBufferAddress(buf);
    const jlong cap = env->GetDirectBufferCapacity(buf);
    if (env->ExceptionCheck() || !ptr || cap < static_cast<jlong>(planeBytes)) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        return false;
    }
    return UploadPackedPlanePtr(
        ctx, static_cast<const uint8_t*>(ptr), static_cast<int64_t>(planeBytes), planeW, planeH, strideBytes);
}

template <typename UploadPlanesFn>
jboolean DrawI420WithUploader(
    jlong ctxHandle,
    jlong windowHandle,
    jint srcWidth,
    jint srcHeight,
    jint rotationDeg,
    jint colorMatrix,
    jint colorRange,
    jboolean mirrorX,
    UploadPlanesFn&& uploadPlanes
) {
    auto* ctx = reinterpret_cast<EglRendererContext*>(ctxHandle);
    auto* win = reinterpret_cast<EglWindowSurface*>(windowHandle);
    if (!ctx || !win || !ctx->i420Program || srcWidth <= 0 || srcHeight <= 0) {
        return JNI_FALSE;
    }
    if (!MakeSurfaceCurrent(ctx, win->surface)) return JNI_FALSE;

    int dstW = 0;
    int dstH = 0;
    QueryViewportSize(ctx, win, dstW, dstH);
    if (dstW <= 0 || dstH <= 0) return JNI_FALSE;

    const int cw = (srcWidth + 1) / 2;
    const int ch = (srcHeight + 1) / 2;
    if (!uploadPlanes(ctx, cw, ch)) return JNI_FALSE;

    GLfloat quadPos[8]{};
    GLfloat uvs[8]{};
    BuildAspectFitGeometry(srcWidth, srcHeight, dstW, dstH, rotationDeg, mirrorX == JNI_TRUE, true, quadPos, uvs);

    glViewport(0, 0, dstW, dstH);
    glDisable(GL_BLEND);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(ctx->i420Program);
    glUniform1i(ctx->i420TexYLoc, 0);
    glUniform1i(ctx->i420TexULoc, 1);
    glUniform1i(ctx->i420TexVLoc, 2);
    glUniform1i(ctx->i420MatrixLoc, colorMatrix == 2 ? 2 : 1);
    glUniform1i(ctx->i420FullRangeLoc, colorRange == 2 ? 1 : 0);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glVertexAttribPointer(ctx->i420PosLoc, 2, GL_FLOAT, GL_FALSE, 0, quadPos);
    glEnableVertexAttribArray(ctx->i420PosLoc);
    glVertexAttribPointer(ctx->i420UvLoc, 2, GL_FLOAT, GL_FALSE, 0, uvs);
    glEnableVertexAttribArray(ctx->i420UvLoc);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray(ctx->i420PosLoc);
    glDisableVertexAttribArray(ctx->i420UvLoc);

#if !defined(NDEBUG)
    const bool ok = (glGetError() == GL_NO_ERROR);
#else
    const bool ok = true;
#endif
    return ok && eglSwapBuffers(ctx->display, win->surface) == EGL_TRUE ? JNI_TRUE : JNI_FALSE;
}

constexpr const char* kCommonVert = R"(
    attribute vec2 aPos;
    attribute vec2 aUv;
    varying vec2 vUv;
    void main() {
        gl_Position = vec4(aPos, 0.0, 1.0);
        vUv = aUv;
    }
)";

constexpr const char* kOesFrag = R"(
    #extension GL_OES_EGL_image_external : require
    precision mediump float;
    uniform samplerExternalOES uTex;
    varying vec2 vUv;
    void main() {
        gl_FragColor = vec4(texture2D(uTex, vUv).rgb, 1.0);
    }
)";

constexpr const char* kI420Frag = R"(
    precision mediump float;
    uniform sampler2D uTexY;
    uniform sampler2D uTexU;
    uniform sampler2D uTexV;
    uniform int uMatrix;
    uniform int uFullRange;
    varying vec2 vUv;
    void main() {
        float y = texture2D(uTexY, vUv).r;
        float u = texture2D(uTexU, vUv).r - 0.5;
        float v = texture2D(uTexV, vUv).r - 0.5;
        if (uFullRange == 0) {
            y = max(0.0, y - 0.0627451) * 1.1643835;
            u = u * 1.1383929;
            v = v * 1.1383929;
        }
        vec3 rgb;
        if (uMatrix == 2) {
            rgb.r = y + 1.5748 * v;
            rgb.g = y - 0.187324 * u - 0.468124 * v;
            rgb.b = y + 1.8556 * u;
        } else {
            rgb.r = y + 1.402 * v;
            rgb.g = y - 0.344136 * u - 0.714136 * v;
            rgb.b = y + 1.772 * u;
        }
        gl_FragColor = vec4(clamp(rgb, 0.0, 1.0), 1.0);
    }
)";

void ClearSurfaceJniException(JNIEnv* env) noexcept {
    if (env && env->ExceptionCheck()) {
        env->ExceptionClear();
    }
}

template <typename R, typename Fn>
R RenderJniBoundary(JNIEnv* env, R fallback, Fn&& fn) noexcept {
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS)
    try {
        return fn();
    } catch (...) {
        ClearSurfaceJniException(env);
        return fallback;
    }
#else
    (void)env;
    (void)fallback;
    return fn();
#endif
}

template <typename Fn>
void RenderJniBoundaryVoid(JNIEnv* env, Fn&& fn) noexcept {
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS)
    try {
        fn();
    } catch (...) {
        ClearSurfaceJniException(env);
    }
#else
    (void)env;
    fn();
#endif
}

} // namespace

#define RENDER_JNI(ret, name) \
    extern "C" JNIEXPORT ret JNICALL Java_com_cohavora_core_media_NativeSurfaceRendererBridge_##name

namespace {
struct RendererOwners {
    std::atomic<jlong> live{0}, total{0};
    void acquire() {
        live.fetch_add(1, std::memory_order_relaxed);
        total.fetch_add(1, std::memory_order_relaxed);
    }
    void release() { live.fetch_sub(1, std::memory_order_relaxed); }
};
RendererOwners contexts, surfaces, imports;

void ClearEglImageCache(EglRendererContext* ctx) {
    if (!ctx) return;
    for (auto& slot : ctx->eglImageCache) {
        if (slot.image != EGL_NO_IMAGE_KHR && ctx->destroyImage) {
            if (ctx->destroyImage(ctx->display, slot.image) == EGL_TRUE) {
                imports.release();
            }
        }
        if (slot.buffer && ctx->releaseHardwareBuffer) {
            ctx->releaseHardwareBuffer(slot.buffer);
        }
        slot = {};
    }
}

EGLImageKHR AcquireOrCreateCachedEglImage(
    EglRendererContext* ctx,
    AHardwareBuffer* hardwareBuffer,
    int srcWidth,
    int srcHeight,
    bool& outCached
) {
    outCached = false;
    const bool canCache = (ctx->acquireHardwareBuffer != nullptr && ctx->releaseHardwareBuffer != nullptr);
    if (canCache) {
        for (auto& slot : ctx->eglImageCache) {
            if (slot.buffer == hardwareBuffer && slot.width == srcWidth && slot.height == srcHeight &&
                slot.image != EGL_NO_IMAGE_KHR) {
                slot.lastUsed = ++ctx->eglImageLruClock;
                outCached = true;
                return slot.image;
            }
        }
    }
    EGLClientBuffer clientBuf = ctx->getNativeClientBuffer(hardwareBuffer);
    if (!clientBuf) return EGL_NO_IMAGE_KHR;
    const EGLint imgAttrs[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};
    EGLImageKHR image = ctx->createImage(
        ctx->display, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID, clientBuf, imgAttrs);
    if (image == EGL_NO_IMAGE_KHR) return EGL_NO_IMAGE_KHR;
    imports.acquire();
    if (!canCache) {
        return image;
    }
    size_t victim = 0;
    for (size_t i = 0; i < ctx->eglImageCache.size(); ++i) {
        if (ctx->eglImageCache[i].image == EGL_NO_IMAGE_KHR) {
            victim = i;
            break;
        }
        if (ctx->eglImageCache[i].lastUsed < ctx->eglImageCache[victim].lastUsed) {
            victim = i;
        }
    }
    if (ctx->eglImageCache[victim].image != EGL_NO_IMAGE_KHR) {
        if (ctx->destroyImage(ctx->display, ctx->eglImageCache[victim].image) == EGL_TRUE) {
            imports.release();
        }
    }
    if (ctx->eglImageCache[victim].buffer) {
        ctx->releaseHardwareBuffer(ctx->eglImageCache[victim].buffer);
    }
    ctx->acquireHardwareBuffer(hardwareBuffer);
    ctx->eglImageCache[victim] = {hardwareBuffer, srcWidth, srcHeight, image, ++ctx->eglImageLruClock};
    outCached = true;
    return image;
}

bool TryPresentViaSurfaceControl(
    EglRendererContext* ctx,
    EglWindowSurface* win,
    AHardwareBuffer* hardwareBuffer,
    int readySyncKind,
    int readySyncFd,
    int srcWidth,
    int srcHeight,
    int dstW,
    int dstH,
    int rotationDeg,
    bool mirrorX
) {
    if (!ctx->surfaceControl.available() || !win->window || win->timestampsSupported ||
        mirrorX || (rotationDeg % 360) != 0) {
        return false;
    }
    if (!win->hwcAttempted) {
        win->hwcAttempted = true;
        win->hwcSurfaceControl = ctx->surfaceControl.createFromWindow(win->window, "CohavoraHwcVideo");
    }
    if (!win->hwcSurfaceControl) {
        return false;
    }
    int acquireFence = -1;
    if (readySyncKind == kPixelSyncPosixFd && readySyncFd >= 0) {
        acquireFence = fcntl(readySyncFd, F_DUPFD_CLOEXEC, 0);
        if (acquireFence < 0) return false;
    }
    ASurfaceTransaction* tx = ctx->surfaceControl.txCreate();
    if (!tx) {
        if (acquireFence >= 0) close(acquireFence);
        return false;
    }
    // Aspect-fit destination rectangle inside the target window.
    int outW = dstW;
    int outH = dstH;
    const float srcAspect = static_cast<float>(srcWidth) / static_cast<float>(srcHeight);
    const float dstAspect = static_cast<float>(dstW) / static_cast<float>(dstH);
    if (srcAspect > dstAspect) {
        outH = std::max(1, static_cast<int>(std::lround(static_cast<float>(dstW) / srcAspect)));
    } else if (srcAspect < dstAspect) {
        outW = std::max(1, static_cast<int>(std::lround(static_cast<float>(dstH) * srcAspect)));
    }
    const int offsetX = (dstW - outW) / 2;
    const int offsetY = (dstH - outH) / 2;
    const ARectNative srcRect{0, 0, srcWidth, srcHeight};
    const ARectNative dstRect{offsetX, offsetY, offsetX + outW, offsetY + outH};

    ctx->surfaceControl.txSetBuffer(tx, win->hwcSurfaceControl, hardwareBuffer, acquireFence);
    ctx->surfaceControl.txSetGeometry(tx, win->hwcSurfaceControl, srcRect, dstRect, 0);
    if (ctx->surfaceControl.txSetTransparency) {
        ctx->surfaceControl.txSetTransparency(tx, win->hwcSurfaceControl, 2 /* OPAQUE */);
    }
    ctx->surfaceControl.txSetVisibility(tx, win->hwcSurfaceControl, 1 /* SHOW */);
    ctx->surfaceControl.txApply(tx);
    ctx->surfaceControl.txDelete(tx);
    win->hwcActive = true;
    return true;
}

void ReleaseSurfaceControl(EglRendererContext* ctx, EglWindowSurface* win) {
    if (!ctx || !win || !win->hwcSurfaceControl) return;
    if (ctx->surfaceControl.available()) {
        if (ASurfaceTransaction* tx = ctx->surfaceControl.txCreate()) {
            ctx->surfaceControl.txSetBuffer(tx, win->hwcSurfaceControl, nullptr, -1);
            ctx->surfaceControl.txSetVisibility(tx, win->hwcSurfaceControl, 0 /* HIDE */);
            ctx->surfaceControl.txApply(tx);
            ctx->surfaceControl.txDelete(tx);
        }
        ctx->surfaceControl.release(win->hwcSurfaceControl);
    }
    win->hwcSurfaceControl = nullptr;
    win->hwcActive = false;
}
}

RENDER_JNI(jlongArray, nativeResourceCounts)(JNIEnv* env, jclass) {
    return RenderJniBoundary<jlongArray>(env, nullptr, [&]() -> jlongArray {
        const jlong counts[] = {contexts.live.load(), contexts.total.load(), surfaces.live.load(),
                                surfaces.total.load(), imports.live.load(), imports.total.load()};
        auto result = env->NewLongArray(6);
        if (result) env->SetLongArrayRegion(result, 0, 6, counts);
        return result;
    });
}

RENDER_JNI(jlong, nativeCreateContext)(JNIEnv* env, jclass) {
    return RenderJniBoundary<jlong>(env, 0, [&]() -> jlong {
    std::unique_ptr<EglRendererContext> ctx(new (std::nothrow) EglRendererContext());
    if (!ctx) return 0;
    ctx->display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (ctx->display == EGL_NO_DISPLAY) return 0;

    EGLint major = 0;
    EGLint minor = 0;
    if (eglInitialize(ctx->display, &major, &minor) != EGL_TRUE) return 0;

    const EGLint configAttrs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    EGLint numConfigs = 0;
    if (eglChooseConfig(ctx->display, configAttrs, &ctx->config, 1, &numConfigs) != EGL_TRUE || numConfigs < 1) {
        return 0;
    }

    const EGLint ctxAttrs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    ctx->context = eglCreateContext(ctx->display, ctx->config, EGL_NO_CONTEXT, ctxAttrs);
    if (ctx->context == EGL_NO_CONTEXT) return 0;

    const EGLint pbufAttrs[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
    ctx->pbuffer = eglCreatePbufferSurface(ctx->display, ctx->config, pbufAttrs);
    if (ctx->pbuffer == EGL_NO_SURFACE || !MakeSurfaceCurrent(ctx.get(), ctx->pbuffer)) {
        if (ctx->pbuffer != EGL_NO_SURFACE) eglDestroySurface(ctx->display, ctx->pbuffer);
        eglDestroyContext(ctx->display, ctx->context);
        return 0;
    }

    ctx->oesProgram = LinkProgram(kCommonVert, kOesFrag);
    if (ctx->oesProgram) {
        ctx->oesPosLoc = glGetAttribLocation(ctx->oesProgram, "aPos");
        ctx->oesUvLoc = glGetAttribLocation(ctx->oesProgram, "aUv");
        ctx->oesTexLoc = glGetUniformLocation(ctx->oesProgram, "uTex");
        glGenTextures(1, &ctx->oesTex);
        if (ctx->oesTex) {
            glBindTexture(GL_TEXTURE_EXTERNAL_OES, ctx->oesTex);
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
    }

    ctx->i420Program = LinkProgram(kCommonVert, kI420Frag);
    if (ctx->i420Program) {
        ctx->i420PosLoc = glGetAttribLocation(ctx->i420Program, "aPos");
        ctx->i420UvLoc = glGetAttribLocation(ctx->i420Program, "aUv");
        ctx->i420TexYLoc = glGetUniformLocation(ctx->i420Program, "uTexY");
        ctx->i420TexULoc = glGetUniformLocation(ctx->i420Program, "uTexU");
        ctx->i420TexVLoc = glGetUniformLocation(ctx->i420Program, "uTexV");
        ctx->i420MatrixLoc = glGetUniformLocation(ctx->i420Program, "uMatrix");
        ctx->i420FullRangeLoc = glGetUniformLocation(ctx->i420Program, "uFullRange");
        glGenTextures(3, ctx->yuvTex);
        for (GLuint tex : ctx->yuvTex) {
            glBindTexture(GL_TEXTURE_2D, tex);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
    }

    ctx->getNativeClientBuffer = reinterpret_cast<FnEglGetNativeClientBufferAndroid>(
        eglGetProcAddress("eglGetNativeClientBufferANDROID"));
    ctx->createImage = reinterpret_cast<FnEglCreateImageKhr>(eglGetProcAddress("eglCreateImageKHR"));
    ctx->destroyImage = reinterpret_cast<FnEglDestroyImageKhr>(eglGetProcAddress("eglDestroyImageKHR"));
    ctx->createSync = reinterpret_cast<FnEglCreateSyncKhr>(eglGetProcAddress("eglCreateSyncKHR"));
    ctx->destroySync = reinterpret_cast<FnEglDestroySyncKhr>(eglGetProcAddress("eglDestroySyncKHR"));
    ctx->waitSync = reinterpret_cast<FnEglWaitSyncKhr>(eglGetProcAddress("eglWaitSyncKHR"));
    ctx->dupFence = reinterpret_cast<FnEglDupNativeFenceFdAndroid>(
        eglGetProcAddress("eglDupNativeFenceFDANDROID"));
    ctx->getSyncAttrib = reinterpret_cast<FnEglGetSyncAttribKhr>(
        eglGetProcAddress("eglGetSyncAttribKHR"));
    ctx->imageTargetTex2D = reinterpret_cast<FnGlEglImageTargetTexture2DOes>(
        eglGetProcAddress("glEGLImageTargetTexture2DOES"));
    ctx->describeHardwareBuffer = reinterpret_cast<FnAHardwareBufferDescribe>(
        dlsym(RTLD_DEFAULT, "AHardwareBuffer_describe"));
    ctx->acquireHardwareBuffer = reinterpret_cast<FnAHardwareBufferRef>(
        dlsym(RTLD_DEFAULT, "AHardwareBuffer_acquire"));
    ctx->releaseHardwareBuffer = reinterpret_cast<FnAHardwareBufferRef>(
        dlsym(RTLD_DEFAULT, "AHardwareBuffer_release"));
    ctx->surfaceControl.createFromWindow = reinterpret_cast<FnASurfaceControlCreateFromWindow>(
        dlsym(RTLD_DEFAULT, "ASurfaceControl_createFromWindow"));
    ctx->surfaceControl.release = reinterpret_cast<FnASurfaceControlRelease>(
        dlsym(RTLD_DEFAULT, "ASurfaceControl_release"));
    ctx->surfaceControl.txCreate = reinterpret_cast<FnASurfaceTransactionCreate>(
        dlsym(RTLD_DEFAULT, "ASurfaceTransaction_create"));
    ctx->surfaceControl.txDelete = reinterpret_cast<FnASurfaceTransactionDelete>(
        dlsym(RTLD_DEFAULT, "ASurfaceTransaction_delete"));
    ctx->surfaceControl.txApply = reinterpret_cast<FnASurfaceTransactionApply>(
        dlsym(RTLD_DEFAULT, "ASurfaceTransaction_apply"));
    ctx->surfaceControl.txSetBuffer = reinterpret_cast<FnASurfaceTransactionSetBuffer>(
        dlsym(RTLD_DEFAULT, "ASurfaceTransaction_setBuffer"));
    ctx->surfaceControl.txSetGeometry = reinterpret_cast<FnASurfaceTransactionSetGeometry>(
        dlsym(RTLD_DEFAULT, "ASurfaceTransaction_setGeometry"));
    ctx->surfaceControl.txSetVisibility = reinterpret_cast<FnASurfaceTransactionSetVisibility>(
        dlsym(RTLD_DEFAULT, "ASurfaceTransaction_setVisibility"));
    ctx->surfaceControl.txSetTransparency = reinterpret_cast<FnASurfaceTransactionSetBufferTransparency>(
        dlsym(RTLD_DEFAULT, "ASurfaceTransaction_setBufferTransparency"));

    const char* eglExts = eglQueryString(ctx->display, EGL_EXTENSIONS);
    ctx->getNextFrameId = reinterpret_cast<FnEglGetNextFrameIdAndroid>(
        eglGetProcAddress("eglGetNextFrameIdANDROID"));
    ctx->getFrameTimestampSupported = reinterpret_cast<FnEglGetFrameTimestampSupportedAndroid>(
        eglGetProcAddress("eglGetFrameTimestampSupportedANDROID"));
    ctx->getFrameTimestamps = reinterpret_cast<FnEglGetFrameTimestampsAndroid>(
        eglGetProcAddress("eglGetFrameTimestampsANDROID"));
    ctx->hasFrameTimestampsExtension =
        HasEglExtension(eglExts, "EGL_ANDROID_get_frame_timestamps") &&
        ctx->getNextFrameId != nullptr &&
        ctx->getFrameTimestamps != nullptr;

    contexts.acquire();
    return reinterpret_cast<jlong>(ctx.release());
    });
}

RENDER_JNI(void, nativeDestroyContext)(JNIEnv* env, jclass, jlong ctxHandle) {
    RenderJniBoundaryVoid(env, [&]() {
    auto* ctx = reinterpret_cast<EglRendererContext*>(ctxHandle);
    if (!ctx) return;
    if (ctx->display != EGL_NO_DISPLAY) {
        if (ctx->pbuffer != EGL_NO_SURFACE && ctx->context != EGL_NO_CONTEXT) {
            eglMakeCurrent(ctx->display, ctx->pbuffer, ctx->pbuffer, ctx->context);
            ClearEglImageCache(ctx);
            if (ctx->oesTex) glDeleteTextures(1, &ctx->oesTex);
            if (ctx->yuvTex[0]) glDeleteTextures(3, ctx->yuvTex);
            if (ctx->oesProgram) glDeleteProgram(ctx->oesProgram);
            if (ctx->i420Program) glDeleteProgram(ctx->i420Program);
        } else {
            ClearEglImageCache(ctx);
        }
        eglMakeCurrent(ctx->display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (ctx->pbuffer != EGL_NO_SURFACE) eglDestroySurface(ctx->display, ctx->pbuffer);
        if (ctx->context != EGL_NO_CONTEXT) eglDestroyContext(ctx->display, ctx->context);
        // Do NOT call eglTerminate(ctx->display): EGL_DEFAULT_DISPLAY is
        // process-shared across threads/renderers on Android.
        eglReleaseThread();
    }
    std::vector<uint8_t>{}.swap(ctx->scratchPlane);
    delete ctx;
    contexts.release();
    });
}

RENDER_JNI(jlong, nativeAttachWindow)(JNIEnv* env, jclass, jlong ctxHandle, jobject jSurface) {
    return RenderJniBoundary<jlong>(env, 0, [&]() -> jlong {
    auto* ctx = reinterpret_cast<EglRendererContext*>(ctxHandle);
    if (!ctx || !jSurface || ctx->display == EGL_NO_DISPLAY) return 0;

    ANativeWindow* window = ANativeWindow_fromSurface(env, jSurface);
    if (!window) return 0;

    EGLSurface surface = eglCreateWindowSurface(ctx->display, ctx->config, window, nullptr);
    if (surface == EGL_NO_SURFACE) {
        ANativeWindow_release(window);
        return 0;
    }

    std::unique_ptr<EglWindowSurface> win(new (std::nothrow) EglWindowSurface());
    if (!win) {
        eglDestroySurface(ctx->display, surface);
        ANativeWindow_release(window);
        return 0;
    }
    win->window = window;
    win->surface = surface;
    win->width = std::max(0, static_cast<int>(ANativeWindow_getWidth(window)));
    win->height = std::max(0, static_cast<int>(ANativeWindow_getHeight(window)));
    surfaces.acquire();
    return reinterpret_cast<jlong>(win.release());
    });
}

RENDER_JNI(void, nativeResizeWindow)(JNIEnv* env, jclass, jlong windowHandle, jint width, jint height) {
    RenderJniBoundaryVoid(env, [&]() {
    auto* win = reinterpret_cast<EglWindowSurface*>(windowHandle);
    if (!win) return;
    if (width > 0) win->width = width;
    if (height > 0) win->height = height;
    if (win->window && width > 0 && height > 0) {
        ANativeWindow_setBuffersGeometry(win->window, width, height, 0);
    }
    });
}

RENDER_JNI(void, nativeDetachWindow)(JNIEnv* env, jclass, jlong ctxHandle, jlong windowHandle) {
    RenderJniBoundaryVoid(env, [&]() {
    auto* ctx = reinterpret_cast<EglRendererContext*>(ctxHandle);
    auto* win = reinterpret_cast<EglWindowSurface*>(windowHandle);
    if (!win) return;
    if (ctx && !ctx->scratchPlane.empty()) {
        std::vector<uint8_t>{}.swap(ctx->scratchPlane);
    }
    ReleaseSurfaceControl(ctx, win);
    if (ctx && ctx->display != EGL_NO_DISPLAY) {
        if (ctx->pbuffer != EGL_NO_SURFACE && ctx->context != EGL_NO_CONTEXT) {
            eglMakeCurrent(ctx->display, ctx->pbuffer, ctx->pbuffer, ctx->context);
            ClearEglImageCache(ctx);
        } else {
            eglMakeCurrent(ctx->display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            ClearEglImageCache(ctx);
        }
        if (win->surface != EGL_NO_SURFACE) {
            eglDestroySurface(ctx->display, win->surface);
        }
    }
    if (win->window) {
        ANativeWindow_release(win->window);
    }
    delete win;
    surfaces.release();
    });
}

RENDER_JNI(jint, nativeDrawHardwareBuffer)(
    JNIEnv* env, jclass,
    jlong ctxHandle,
    jlong windowHandle,
    jlong ahbHandle,
    jint readySyncKind,
    jint readySyncFd,
    jint srcWidth,
    jint srcHeight,
    jint rotationDeg,
    jboolean mirrorX
) {
    return RenderJniBoundary<jint>(env, kDrawFailed, [&]() -> jint {
    auto* ctx = reinterpret_cast<EglRendererContext*>(ctxHandle);
    auto* win = reinterpret_cast<EglWindowSurface*>(windowHandle);
    if (!ctx || !win || ahbHandle == 0 || srcWidth <= 0 || srcHeight <= 0) return kDrawFailed;
    if (!ctx->oesProgram || !ctx->getNativeClientBuffer || !ctx->createImage ||
        !ctx->destroyImage || !ctx->imageTargetTex2D) {
        return kDrawFailed;
    }
    if (!MakeSurfaceCurrent(ctx, win->surface)) return kDrawFailed;
    if (!ctx->scratchPlane.empty()) {
        std::vector<uint8_t>{}.swap(ctx->scratchPlane);
    }

    int dstW = 0;
    int dstH = 0;
    QueryViewportSize(ctx, win, dstW, dstH);
    if (dstW <= 0 || dstH <= 0) return kDrawFailed;

    auto* hardwareBuffer = reinterpret_cast<AHardwareBuffer*>(static_cast<uintptr_t>(ahbHandle));
    // Disabled by default: TryPresentViaSurfaceControl lacks an
    // ASurfaceTransaction_setOnComplete release fence, so returning -1 can allow
    // upstream to recycle the AHardwareBuffer while HWC is still reading it.
    // Fall back to the fenced GLES OES zero-copy EGLImageKHR + EGLSyncKHR path.
    constexpr bool kEnableSurfaceControlPresent = false;
    if (kEnableSurfaceControlPresent &&
        TryPresentViaSurfaceControl(
            ctx, win, hardwareBuffer, readySyncKind, readySyncFd,
            srcWidth, srcHeight, dstW, dstH, rotationDeg, mirrorX == JNI_TRUE)) {
        return -1;
    }
    if (win->hwcActive) {
        ReleaseSurfaceControl(ctx, win);
    }

    if (readySyncKind == kPixelSyncPosixFd && readySyncFd >= 0) {
        if (!ctx->createSync || !ctx->waitSync || !ctx->destroySync) return kDrawFailed;
        int dupFd = fcntl(readySyncFd, F_DUPFD_CLOEXEC, 0);
        if (dupFd < 0) return kDrawFailed;
        const EGLint attrs[] = {EGL_SYNC_NATIVE_FENCE_FD_ANDROID, dupFd, EGL_NONE};
        EGLSyncKHR wait = ctx->createSync(ctx->display, EGL_SYNC_NATIVE_FENCE_ANDROID, attrs);
        if (wait == EGL_NO_SYNC_KHR) {
            close(dupFd);
            return kDrawFailed;
        }
        const EGLBoolean queued = ctx->waitSync(ctx->display, wait, 0);
        ctx->destroySync(ctx->display, wait);
        if (queued != EGL_TRUE) return kDrawFailed;
    } else if (readySyncKind != 0) {
        return kDrawFailed;
    }

    bool imageCached = false;
    EGLImageKHR image = AcquireOrCreateCachedEglImage(ctx, hardwareBuffer, srcWidth, srcHeight, imageCached);
    if (image == EGL_NO_IMAGE_KHR) return kDrawFailed;

    const bool ownsTempTex = (ctx->oesTex == 0);
    GLuint texture = ctx->oesTex;
    if (ownsTempTex) {
        glGenTextures(1, &texture);
    }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_EXTERNAL_OES, texture);
    if (ownsTempTex) {
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    ctx->imageTargetTex2D(GL_TEXTURE_EXTERNAL_OES, image);

#if !defined(NDEBUG)
    bool ok = (glGetError() == GL_NO_ERROR);
#else
    bool ok = true;
#endif
    EGLint fenceFd = -1;
    if (ok) {
        GLfloat quadPos[8]{};
        GLfloat uvs[8]{};
        BuildAspectFitGeometry(srcWidth, srcHeight, dstW, dstH, rotationDeg, mirrorX == JNI_TRUE, true, quadPos, uvs);

        if (ctx->describeHardwareBuffer) {
            AHardwareBuffer_Desc bufDesc{};
            ctx->describeHardwareBuffer(hardwareBuffer, &bufDesc);
            float uvScaleX = 1.0f;
            float uvScaleY = 1.0f;
            if (bufDesc.width > 0 && static_cast<uint32_t>(srcWidth) < bufDesc.width) {
                uvScaleX = srcWidth > 1
                    ? (static_cast<float>(srcWidth) - 0.5f) / static_cast<float>(bufDesc.width)
                    : static_cast<float>(srcWidth) / static_cast<float>(bufDesc.width);
            }
            if (bufDesc.height > 0 && static_cast<uint32_t>(srcHeight) < bufDesc.height) {
                uvScaleY = srcHeight > 1
                    ? (static_cast<float>(srcHeight) - 0.5f) / static_cast<float>(bufDesc.height)
                    : static_cast<float>(srcHeight) / static_cast<float>(bufDesc.height);
            }
            for (int i = 0; i < 4; ++i) {
                uvs[i * 2] *= uvScaleX;
                uvs[i * 2 + 1] *= uvScaleY;
            }
        }

        glViewport(0, 0, dstW, dstH);
        glDisable(GL_BLEND);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(ctx->oesProgram);
        glUniform1i(ctx->oesTexLoc, 0);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glVertexAttribPointer(ctx->oesPosLoc, 2, GL_FLOAT, GL_FALSE, 0, quadPos);
        glEnableVertexAttribArray(ctx->oesPosLoc);
        glVertexAttribPointer(ctx->oesUvLoc, 2, GL_FLOAT, GL_FALSE, 0, uvs);
        glEnableVertexAttribArray(ctx->oesUvLoc);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDisableVertexAttribArray(ctx->oesPosLoc);
        glDisableVertexAttribArray(ctx->oesUvLoc);
#if !defined(NDEBUG)
        ok = (glGetError() == GL_NO_ERROR);
#endif
        if (ok) {
            bool alreadySignaled = false;
            if (ctx->createSync && ctx->dupFence && ctx->destroySync) {
                const EGLint fenceAttrs[] = {EGL_NONE};
                EGLSyncKHR sync = ctx->createSync(ctx->display, EGL_SYNC_NATIVE_FENCE_ANDROID, fenceAttrs);
                if (sync != EGL_NO_SYNC_KHR) {
                    glFlush();
                    fenceFd = ctx->dupFence(ctx->display, sync);
                    if (fenceFd < 0 && ctx->getSyncAttrib) {
                        EGLint syncStatus = 0;
                        if (ctx->getSyncAttrib(ctx->display, sync, EGL_SYNC_STATUS_KHR, &syncStatus) == EGL_TRUE &&
                            syncStatus == EGL_SIGNALED_KHR) {
                            alreadySignaled = true;
                        }
                    }
                    ctx->destroySync(ctx->display, sync);
                }
            }
            ok = eglSwapBuffers(ctx->display, win->surface) == EGL_TRUE;
            if (ok && fenceFd < 0 && !alreadySignaled) {
                glFinish();
            }
        }
    }

    if (ownsTempTex && texture) {
        glDeleteTextures(1, &texture);
    }
    if (!imageCached) {
        if (ctx->destroyImage(ctx->display, image) == EGL_TRUE) imports.release();
    }

    if (!ok) {
        glFinish();
        if (fenceFd >= 0) close(fenceFd);
        return kDrawFailed;
    }

    return fenceFd;
    });
}

RENDER_JNI(jboolean, nativeDrawI420)(
    JNIEnv* env, jclass,
    jlong ctxHandle,
    jlong windowHandle,
    jbyteArray yArr, jint yStride,
    jbyteArray uArr, jint uStride,
    jbyteArray vArr, jint vStride,
    jint srcWidth, jint srcHeight,
    jint rotationDeg,
    jint colorMatrix,
    jint colorRange,
    jboolean mirrorX
) {
    return RenderJniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
    if (!yArr || !uArr || !vArr) return JNI_FALSE;
    return DrawI420WithUploader(
        ctxHandle, windowHandle, srcWidth, srcHeight, rotationDeg, colorMatrix, colorRange, mirrorX,
        [&](EglRendererContext* ctx, int cw, int ch) {
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, ctx->yuvTex[0]);
            if (!UploadPackedPlane(env, ctx, yArr, srcWidth, srcHeight, yStride)) return false;

            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, ctx->yuvTex[1]);
            if (!UploadPackedPlane(env, ctx, uArr, cw, ch, uStride)) return false;

            glActiveTexture(GL_TEXTURE2);
            glBindTexture(GL_TEXTURE_2D, ctx->yuvTex[2]);
            return UploadPackedPlane(env, ctx, vArr, cw, ch, vStride);
        });
    });
}

RENDER_JNI(jboolean, nativeDrawI420Direct)(
    JNIEnv* env, jclass,
    jlong ctxHandle,
    jlong windowHandle,
    jobject yBuf, jint yBytes, jint yStride,
    jobject uBuf, jint uBytes, jint uStride,
    jobject vBuf, jint vBytes, jint vStride,
    jint srcWidth, jint srcHeight,
    jint rotationDeg,
    jint colorMatrix,
    jint colorRange,
    jboolean mirrorX
) {
    return RenderJniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
    if (!yBuf || !uBuf || !vBuf) return JNI_FALSE;
    return DrawI420WithUploader(
        ctxHandle, windowHandle, srcWidth, srcHeight, rotationDeg, colorMatrix, colorRange, mirrorX,
        [&](EglRendererContext* ctx, int cw, int ch) {
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, ctx->yuvTex[0]);
            if (!UploadPackedDirectPlane(env, ctx, yBuf, yBytes, srcWidth, srcHeight, yStride)) return false;

            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, ctx->yuvTex[1]);
            if (!UploadPackedDirectPlane(env, ctx, uBuf, uBytes, cw, ch, uStride)) return false;

            glActiveTexture(GL_TEXTURE2);
            glBindTexture(GL_TEXTURE_2D, ctx->yuvTex[2]);
            return UploadPackedDirectPlane(env, ctx, vBuf, vBytes, cw, ch, vStride);
        });
    });
}

RENDER_JNI(jboolean, nativeEnableWindowTimestamps)(
    JNIEnv* env, jclass, jlong ctxHandle, jlong windowHandle) {
    return RenderJniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
    auto* ctx = reinterpret_cast<EglRendererContext*>(ctxHandle);
    auto* win = reinterpret_cast<EglWindowSurface*>(windowHandle);
    if (!ctx || !win || ctx->display == EGL_NO_DISPLAY || win->surface == EGL_NO_SURFACE) {
        return JNI_FALSE;
    }
    if (win->timestampsProbed) {
        return win->timestampsSupported ? JNI_TRUE : JNI_FALSE;
    }
    win->timestampsProbed = true;
    bool attrOk = false;
    bool displaySupported = false;
    bool latchSupported = false;
    bool renderSupported = false;
    if (ctx->hasFrameTimestampsExtension) {
        attrOk = eglSurfaceAttrib(
            ctx->display, win->surface, EGL_TIMESTAMPS_ANDROID, EGL_TRUE) == EGL_TRUE;
        if (attrOk && ctx->getFrameTimestampSupported) {
            displaySupported = ctx->getFrameTimestampSupported(
                ctx->display, win->surface, EGL_DISPLAY_PRESENT_TIME_ANDROID) == EGL_TRUE;
            latchSupported = ctx->getFrameTimestampSupported(
                ctx->display, win->surface, EGL_COMPOSITION_LATCH_TIME_ANDROID) == EGL_TRUE;
            renderSupported = ctx->getFrameTimestampSupported(
                ctx->display, win->surface, EGL_RENDERING_COMPLETE_TIME_ANDROID) == EGL_TRUE;
        }
    }
    win->timestampsSupported = attrOk && displaySupported;
    if (!win->timestampsLogged) {
        win->timestampsLogged = true;
        __android_log_print(
            ANDROID_LOG_INFO,
            "CohavoraEglTs",
            "[EglTimestamps] ext=%d attr=%d display=%d latch=%d render=%d",
            ctx->hasFrameTimestampsExtension ? 1 : 0,
            attrOk ? 1 : 0,
            displaySupported ? 1 : 0,
            latchSupported ? 1 : 0,
            renderSupported ? 1 : 0);
    }
    return win->timestampsSupported ? JNI_TRUE : JNI_FALSE;
    });
}

RENDER_JNI(jlong, nativeBeginFrameTimestamp)(
    JNIEnv* env, jclass, jlong ctxHandle, jlong windowHandle) {
    return RenderJniBoundary<jlong>(env, -1, [&]() -> jlong {
    auto* ctx = reinterpret_cast<EglRendererContext*>(ctxHandle);
    auto* win = reinterpret_cast<EglWindowSurface*>(windowHandle);
    if (!ctx || !win || ctx->display == EGL_NO_DISPLAY || win->surface == EGL_NO_SURFACE ||
        !win->timestampsSupported || !ctx->getNextFrameId) {
        return -1;
    }
    EGLuint64KHR nextId = 0;
    if (ctx->getNextFrameId(ctx->display, win->surface, &nextId) != EGL_TRUE) {
        return -1;
    }
    if (nextId > static_cast<EGLuint64KHR>(std::numeric_limits<jlong>::max())) {
        return -1;
    }
    return static_cast<jlong>(nextId);
    });
}

RENDER_JNI(jlong, nativePollFrameTimestamp)(
    JNIEnv* env, jclass, jlong ctxHandle, jlong windowHandle, jlong eglFrameId) {
    return RenderJniBoundary<jlong>(env, -1, [&]() -> jlong {
    auto* ctx = reinterpret_cast<EglRendererContext*>(ctxHandle);
    auto* win = reinterpret_cast<EglWindowSurface*>(windowHandle);
    if (!ctx || !win || ctx->display == EGL_NO_DISPLAY || win->surface == EGL_NO_SURFACE ||
        !win->timestampsSupported || !ctx->getFrameTimestamps || eglFrameId < 0) {
        return -1;
    }
    const EGLint tsName = EGL_DISPLAY_PRESENT_TIME_ANDROID;
    EGLnsecsANDROID value = EGL_TIMESTAMP_INVALID_ANDROID;
    if (ctx->getFrameTimestamps(
            ctx->display,
            win->surface,
            static_cast<EGLuint64KHR>(eglFrameId),
            1,
            &tsName,
            &value) != EGL_TRUE) {
        return -1;
    }
    if (value == EGL_TIMESTAMP_PENDING_ANDROID) {
        return -2;
    }
    if (value == EGL_TIMESTAMP_INVALID_ANDROID || value < 0) {
        return -1;
    }
    return static_cast<jlong>(value);
    });
}

RENDER_JNI(void, nativeCloseFd)(JNIEnv* env, jclass, jint fd) {
    RenderJniBoundaryVoid(env, [&]() {
        if (fd >= 0) close(fd);
    });
}
