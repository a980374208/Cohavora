// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "ohos_native_frame_painter.h"

#include "ohos_log.h"
#include "render/native_video_frame_contract.h"

#include <GLES2/gl2ext.h>
#include <fcntl.h>
#include <native_buffer/native_buffer.h>
#include <native_window/external_window.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#ifndef GL_TEXTURE_EXTERNAL_OES
#define GL_TEXTURE_EXTERNAL_OES 0x8D65
#endif
#ifndef EGL_IMAGE_PRESERVED_KHR
#define EGL_IMAGE_PRESERVED_KHR 0x30D2
#endif
#ifndef EGL_NATIVE_BUFFER_OHOS
#define EGL_NATIVE_BUFFER_OHOS 0x34E1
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

namespace livekit::ohos {
namespace {

std::mutex display_mutex;
EGLDisplay cached_display = EGL_NO_DISPLAY;

template <typename T>
T LoadEglProc(const char* name) {
    return reinterpret_cast<T>(eglGetProcAddress(name));
}

bool HasEglExtension(const char* extensions, const char* target) {
    if (!extensions || !target || target[0] == '\0') return false;
    const size_t target_len = std::strlen(target);
    const char* cur = extensions;
    while ((cur = std::strstr(cur, target)) != nullptr) {
        const bool start_ok = (cur == extensions) || (cur[-1] == ' ');
        const char next_ch = cur[target_len];
        const bool end_ok = (next_ch == '\0') || (next_ch == ' ');
        if (start_ok && end_ok) return true;
        cur += target_len;
    }
    return false;
}

bool ContainsAsciiCaseInsensitive(const char* haystack, const char* needle) {
    if (!haystack || !needle || needle[0] == '\0') return false;
    const size_t nlen = std::strlen(needle);
    for (const char* p = haystack; *p != '\0'; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0') {
            char a = p[i];
            char b = needle[i];
            if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
            if (a != b) break;
            ++i;
        }
        if (i == nlen) return true;
    }
    return false;
}

GLuint CompileShader(GLenum kind, const char* source) {
    const GLuint shader = glCreateShader(kind);
    if (!shader) {
        COHAVORA_OHOS_LOGE("CompileShader glCreateShader(kind=%{public}u) failed: err=0x%{public}x",
                           static_cast<unsigned>(kind), static_cast<unsigned>(glGetError()));
        return 0;
    }
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint compiled = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (!compiled) {
        char info[512]{};
        glGetShaderInfoLog(shader, static_cast<GLsizei>(sizeof(info)), nullptr, info);
        COHAVORA_OHOS_LOGE("CompileShader failed (kind=%{public}u): %{public}s",
                           static_cast<unsigned>(kind), info);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint LinkProgram(const char* vertex_src, const char* fragment_src) {
    const GLuint vs = CompileShader(GL_VERTEX_SHADER, vertex_src);
    const GLuint fs = CompileShader(GL_FRAGMENT_SHADER, fragment_src);
    GLuint program = 0;
    if (vs && fs) {
        program = glCreateProgram();
        if (program) {
            glAttachShader(program, vs);
            glAttachShader(program, fs);
            glLinkProgram(program);
            GLint linked = 0;
            glGetProgramiv(program, GL_LINK_STATUS, &linked);
            if (!linked) {
                char info[512]{};
                glGetProgramInfoLog(program, static_cast<GLsizei>(sizeof(info)), nullptr, info);
                COHAVORA_OHOS_LOGE("LinkProgram failed: %{public}s", info);
                glDeleteProgram(program);
                program = 0;
            }
        }
    }
    if (vs) glDeleteShader(vs);
    if (fs) glDeleteShader(fs);
    return program;
}

constexpr const char* kCommonVertexShader = R"(
    attribute vec2 position;
    attribute vec2 tex_coord;
    varying vec2 v_uv;
    void main() {
        gl_Position = vec4(position, 0.0, 1.0);
        v_uv = tex_coord;
    }
)";

constexpr const char* kOesFragmentShader = R"(
    #extension GL_OES_EGL_image_external : require
    precision mediump float;
    uniform samplerExternalOES s_tex;
    varying vec2 v_uv;
    void main() {
        gl_FragColor = texture2D(s_tex, v_uv);
    }
)";

constexpr const char* kI420FragmentShader = R"(
    precision mediump float;
    uniform sampler2D s_y;
    uniform sampler2D s_u;
    uniform sampler2D s_v;
    uniform float u_bt709;
    uniform float u_full_range;
    varying vec2 v_uv;
    void main() {
        float y_raw = texture2D(s_y, v_uv).r;
        float u = texture2D(s_u, v_uv).r - 0.5;
        float v = texture2D(s_v, v_uv).r - 0.5;
        float y = u_full_range > 0.5 ? y_raw : max(0.0, (y_raw - 0.0627451) * 1.1643835);
        float cb = u_full_range > 0.5 ? u : u * 1.1383929;
        float cr = u_full_range > 0.5 ? v : v * 1.1383929;
        vec3 rgb;
        if (u_bt709 > 0.5) {
            rgb = vec3(y + 1.5748 * cr, y - 0.1873 * cb - 0.4681 * cr, y + 1.8556 * cb);
        } else {
            rgb = vec3(y + 1.4020 * cr, y - 0.344136 * cb - 0.714136 * cr, y + 1.7720 * cb);
        }
        gl_FragColor = vec4(clamp(rgb, 0.0, 1.0), 1.0);
    }
)";

constexpr const char* kNv12FragmentShader = R"(
    precision mediump float;
    uniform sampler2D s_y;
    uniform sampler2D s_uv;
    uniform float u_bt709;
    uniform float u_full_range;
    varying vec2 v_uv;
    void main() {
        float y_raw = texture2D(s_y, v_uv).r;
        vec4 uv_sample = texture2D(s_uv, v_uv);
        float u = uv_sample.r - 0.5;
        float v = uv_sample.a - 0.5;
        float y = u_full_range > 0.5 ? y_raw : max(0.0, (y_raw - 0.0627451) * 1.1643835);
        float cb = u_full_range > 0.5 ? u : u * 1.1383929;
        float cr = u_full_range > 0.5 ? v : v * 1.1383929;
        vec3 rgb;
        if (u_bt709 > 0.5) {
            rgb = vec3(y + 1.5748 * cr, y - 0.1873 * cb - 0.4681 * cr, y + 1.8556 * cb);
        } else {
            rgb = vec3(y + 1.4020 * cr, y - 0.344136 * cb - 0.714136 * cr, y + 1.7720 * cb);
        }
        gl_FragColor = vec4(clamp(rgb, 0.0, 1.0), 1.0);
    }
)";

constexpr const char* kRgbaFragmentShader = R"(
    precision mediump float;
    uniform sampler2D s_tex;
    uniform float u_swap_rb;
    varying vec2 v_uv;
    void main() {
        vec4 c = texture2D(s_tex, v_uv);
        gl_FragColor = u_swap_rb > 0.5 ? vec4(c.b, c.g, c.r, c.a) : c;
    }
)";

} // namespace

EGLDisplay AcquireOhosEglDisplay() {
    std::lock_guard<std::mutex> lock(display_mutex);
    if (cached_display != EGL_NO_DISPLAY) {
        return cached_display;
    }
    const EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr)) {
        return EGL_NO_DISPLAY;
    }
    cached_display = display;
    return cached_display;
}

void ReleaseOhosEglDisplay(EGLDisplay /*display*/) {
    // EGL_DEFAULT_DISPLAY is process-global and shared with Rosen/ArkUI and other media surfaces.
    // Callers destroy only their own EGLSurface and EGLContext; never call eglTerminate().
}

std::unique_ptr<OhosNativeFramePainter> OhosNativeFramePainter::Create(EGLDisplay display) {
    if (display == EGL_NO_DISPLAY || eglGetCurrentContext() == EGL_NO_CONTEXT) {
        return {};
    }
    auto out = std::unique_ptr<OhosNativeFramePainter>(new OhosNativeFramePainter(display));
    out->create_image_ = LoadEglProc<PFNEGLCREATEIMAGEKHRPROC>("eglCreateImageKHR");
    out->destroy_image_ = LoadEglProc<PFNEGLDESTROYIMAGEKHRPROC>("eglDestroyImageKHR");
    out->image_target_tex2d_ = LoadEglProc<FnEglImageTargetTex2D>("glEGLImageTargetTexture2DOES");
    out->native_client_buffer_ohos_ =
        LoadEglProc<FnGetNativeClientBufferOhos>("eglGetNativeClientBufferOHOS");

    const char* egl_exts = eglQueryString(display, EGL_EXTENSIONS);
    const char* gl_ver = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    const char* gl_renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    const bool is_emulator_dgles =
#if defined(__x86_64__)
        true ||
#endif
        ContainsAsciiCaseInsensitive(gl_renderer, "DGLES") ||
        ContainsAsciiCaseInsensitive(gl_renderer, "SwiftShader") ||
        ContainsAsciiCaseInsensitive(gl_renderer, "Emulator") ||
        ContainsAsciiCaseInsensitive(gl_ver, "Core Profile") ||
        ContainsAsciiCaseInsensitive(gl_ver, "Compatibility Profile");
    out->is_emulator_dgles_ = is_emulator_dgles;
    const bool has_native_fence = !is_emulator_dgles &&
                                  HasEglExtension(egl_exts, "EGL_KHR_fence_sync") &&
                                  HasEglExtension(egl_exts, "EGL_ANDROID_native_fence_sync");
    const bool has_wait_sync = has_native_fence && HasEglExtension(egl_exts, "EGL_KHR_wait_sync");
    if (has_native_fence) {
        out->create_sync_ = LoadEglProc<PFNEGLCREATESYNCKHRPROC>("eglCreateSyncKHR");
        out->destroy_sync_ = LoadEglProc<PFNEGLDESTROYSYNCKHRPROC>("eglDestroySyncKHR");
        out->dup_fence_ = LoadEglProc<PFNEGLDUPNATIVEFENCEFDANDROIDPROC>("eglDupNativeFenceFDANDROID");
        out->get_sync_attrib_ = LoadEglProc<FnGetSyncAttribKhr>("eglGetSyncAttribKHR");
    }
    if (has_wait_sync) {
        out->wait_sync_ = LoadEglProc<PFNEGLWAITSYNCKHRPROC>("eglWaitSyncKHR");
    }

    out->is_gles3_ = (gl_ver != nullptr && std::strstr(gl_ver, "OpenGL ES 3.") != nullptr);
    COHAVORA_OHOS_LOGI(
        "OhosNativeFramePainter GL: renderer=%{public}s, version=%{public}s, native_fence=%{public}d, native_client_buf_ohos=%{public}d, emulator_dgles=%{public}d",
        gl_renderer ? gl_renderer : "",
        gl_ver ? gl_ver : "",
        has_native_fence ? 1 : 0,
        out->native_client_buffer_ohos_ != nullptr ? 1 : 0,
        is_emulator_dgles ? 1 : 0);

    out->oes_program_ = LinkProgram(kCommonVertexShader, kOesFragmentShader);
    if (out->oes_program_) {
        out->oes_pos_ = glGetAttribLocation(out->oes_program_, "position");
        out->oes_tex_coord_ = glGetAttribLocation(out->oes_program_, "tex_coord");
        out->oes_tex_uniform_ = glGetUniformLocation(out->oes_program_, "s_tex");
    }

    return out;
}

OhosNativeFramePainter::~OhosNativeFramePainter() {
    ReleaseScratchBuffers();
    if (oes_texture_) {
        glDeleteTextures(1, &oes_texture_);
        oes_texture_ = 0;
    }
    if (oes_program_) glDeleteProgram(oes_program_);
    if (i420_program_) glDeleteProgram(i420_program_);
    if (nv12_program_) glDeleteProgram(nv12_program_);
    if (rgba_program_) glDeleteProgram(rgba_program_);
    for (int i = 0; i < 3; ++i) {
        for (size_t b = 0; b < kMaxCpuTexBuckets; ++b) {
            if (cpu_tex_buckets_[i][b].tex) {
                glDeleteTextures(1, &cpu_tex_buckets_[i][b].tex);
                cpu_tex_buckets_[i][b] = {};
            }
        }
    }
}

void OhosNativeFramePainter::DestroyEglImageEntry(EglImageCacheEntry& entry) {
    if (entry.image == last_oes_image_) {
        last_oes_image_ = EGL_NO_IMAGE_KHR;
    }
    if (entry.image != EGL_NO_IMAGE_KHR && destroy_image_ && display_ != EGL_NO_DISPLAY) {
        destroy_image_(display_, entry.image);
    }
    entry.image = EGL_NO_IMAGE_KHR;
    if (entry.nw_buf) {
        OH_NativeWindow_DestroyNativeWindowBuffer(entry.nw_buf);
        entry.nw_buf = nullptr;
    }
    if (entry.nb) {
        OH_NativeBuffer_Unreference(entry.nb);
        entry.nb = nullptr;
    }
}

void OhosNativeFramePainter::ClearEglImageCache() {
    for (auto& entry : egl_image_cache_) {
        DestroyEglImageEntry(entry);
    }
    egl_image_cache_.clear();
    last_oes_image_ = EGL_NO_IMAGE_KHR;
}

void OhosNativeFramePainter::ReleaseScratchBuffers() {
    ClearEglImageCache();
    std::vector<uint8_t>().swap(unpack_scratch_);
}

bool OhosNativeFramePainter::EnsureI420Program() {
    if (i420_program_) return true;
    i420_program_ = LinkProgram(kCommonVertexShader, kI420FragmentShader);
    if (!i420_program_) {
        COHAVORA_OHOS_LOGE("EnsureI420Program LinkProgram failed");
        return false;
    }
    i420_pos_ = glGetAttribLocation(i420_program_, "position");
    i420_tex_coord_ = glGetAttribLocation(i420_program_, "tex_coord");
    i420_y_uniform_ = glGetUniformLocation(i420_program_, "s_y");
    i420_u_uniform_ = glGetUniformLocation(i420_program_, "s_u");
    i420_v_uniform_ = glGetUniformLocation(i420_program_, "s_v");
    i420_bt709_uniform_ = glGetUniformLocation(i420_program_, "u_bt709");
    i420_full_range_uniform_ = glGetUniformLocation(i420_program_, "u_full_range");
    const bool valid = i420_pos_ >= 0 && i420_tex_coord_ >= 0 && i420_y_uniform_ >= 0 &&
                       i420_u_uniform_ >= 0 && i420_v_uniform_ >= 0;
    if (!valid) {
        COHAVORA_OHOS_LOGE(
            "EnsureI420Program missing attr/uniform: pos=%{public}d, tc=%{public}d, y=%{public}d, u=%{public}d, v=%{public}d",
            i420_pos_, i420_tex_coord_, i420_y_uniform_, i420_u_uniform_, i420_v_uniform_);
    }
    return valid;
}

bool OhosNativeFramePainter::EnsureNv12Program() {
    if (nv12_program_) return true;
    nv12_program_ = LinkProgram(kCommonVertexShader, kNv12FragmentShader);
    if (!nv12_program_) return false;
    nv12_pos_ = glGetAttribLocation(nv12_program_, "position");
    nv12_tex_coord_ = glGetAttribLocation(nv12_program_, "tex_coord");
    nv12_y_uniform_ = glGetUniformLocation(nv12_program_, "s_y");
    nv12_uv_uniform_ = glGetUniformLocation(nv12_program_, "s_uv");
    nv12_bt709_uniform_ = glGetUniformLocation(nv12_program_, "u_bt709");
    nv12_full_range_uniform_ = glGetUniformLocation(nv12_program_, "u_full_range");
    return nv12_pos_ >= 0 && nv12_tex_coord_ >= 0 && nv12_y_uniform_ >= 0 &&
           nv12_uv_uniform_ >= 0;
}

bool OhosNativeFramePainter::EnsureRgbaProgram() {
    if (rgba_program_) return true;
    rgba_program_ = LinkProgram(kCommonVertexShader, kRgbaFragmentShader);
    if (!rgba_program_) return false;
    rgba_pos_ = glGetAttribLocation(rgba_program_, "position");
    rgba_tex_coord_ = glGetAttribLocation(rgba_program_, "tex_coord");
    rgba_tex_uniform_ = glGetUniformLocation(rgba_program_, "s_tex");
    rgba_swap_rb_uniform_ = glGetUniformLocation(rgba_program_, "u_swap_rb");
    return rgba_pos_ >= 0 && rgba_tex_coord_ >= 0 && rgba_tex_uniform_ >= 0;
}

void OhosNativeFramePainter::EnsureCpuTextureStorage(
    int tex_index, int w, int h, GLenum internal_fmt, GLenum fmt) {
    if (tex_index < 0 || tex_index >= 3) return;
    auto& buckets = cpu_tex_buckets_[tex_index];
    CpuTextureBucket* chosen = nullptr;
    for (size_t b = 0; b < kMaxCpuTexBuckets; ++b) {
        if (buckets[b].tex != 0 &&
            buckets[b].w == w &&
            buckets[b].h == h &&
            buckets[b].internal_fmt == internal_fmt) {
            chosen = &buckets[b];
            chosen->last_used_seq = ++cpu_tex_use_seq_;
            glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + tex_index));
            glBindTexture(GL_TEXTURE_2D, chosen->tex);
            return;
        }
    }
    for (size_t b = 0; b < kMaxCpuTexBuckets; ++b) {
        if (buckets[b].tex == 0) {
            chosen = &buckets[b];
            break;
        }
    }
    if (!chosen) {
        chosen = &buckets[0];
        for (size_t b = 1; b < kMaxCpuTexBuckets; ++b) {
            if (buckets[b].last_used_seq < chosen->last_used_seq) {
                chosen = &buckets[b];
            }
        }
    }
    if (chosen->tex == 0) {
        glGenTextures(1, &chosen->tex);
    }
    glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + tex_index));
    glBindTexture(GL_TEXTURE_2D, chosen->tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(internal_fmt),
                 w, h, 0, fmt, GL_UNSIGNED_BYTE, nullptr);
    chosen->w = w;
    chosen->h = h;
    chosen->internal_fmt = internal_fmt;
    chosen->last_used_seq = ++cpu_tex_use_seq_;
}

bool OhosNativeFramePainter::UploadPlane2D(
    int tex_index, const uint8_t* data, uint32_t stride_bytes,
    int width_px, int height_px, int bytes_per_pixel,
    GLenum internal_fmt, GLenum fmt) {
    if (!data || width_px <= 0 || height_px <= 0 || bytes_per_pixel <= 0) {
        COHAVORA_OHOS_LOGE(
            "UploadPlane2D invalid arg: idx=%{public}d, data=%{public}d, %{public}dx%{public}d, bpp=%{public}d",
            tex_index, data ? 1 : 0, width_px, height_px, bytes_per_pixel);
        return false;
    }
    const size_t packed_row_bytes =
        static_cast<size_t>(width_px) * static_cast<size_t>(bytes_per_pixel);
    if (stride_bytes < packed_row_bytes) {
        COHAVORA_OHOS_LOGE(
            "UploadPlane2D stride too small: idx=%{public}d, %{public}dx%{public}d, stride=%{public}u < packed=%{public}zu",
            tex_index, width_px, height_px, stride_bytes, packed_row_bytes);
        return false;
    }

    EnsureCpuTextureStorage(tex_index, width_px, height_px, internal_fmt, fmt);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    const uint8_t* upload_ptr = data;
    bool used_unpack_row_length = false;
    if (stride_bytes != packed_row_bytes) {
        if (is_gles3_ && (stride_bytes % static_cast<uint32_t>(bytes_per_pixel)) == 0) {
            glPixelStorei(0x0CF2 /*GL_UNPACK_ROW_LENGTH*/,
                          static_cast<GLint>(stride_bytes / static_cast<uint32_t>(bytes_per_pixel)));
            used_unpack_row_length = true;
        } else {
            const size_t total = packed_row_bytes * static_cast<size_t>(height_px);
            if (unpack_scratch_.size() < total) {
                unpack_scratch_.resize(total);
            }
            for (int r = 0; r < height_px; ++r) {
                std::memcpy(
                    unpack_scratch_.data() + static_cast<size_t>(r) * packed_row_bytes,
                    data + static_cast<size_t>(r) * stride_bytes,
                    packed_row_bytes);
            }
            upload_ptr = unpack_scratch_.data();
        }
    }

    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width_px, height_px, fmt, GL_UNSIGNED_BYTE, upload_ptr);
    if (used_unpack_row_length) {
        glPixelStorei(0x0CF2 /*GL_UNPACK_ROW_LENGTH*/, 0);
    }
#if !defined(NDEBUG)
    return glGetError() == GL_NO_ERROR;
#else
    return true;
#endif
}

void OhosNativeFramePainter::ComputeGeometry(
    int src_w, int src_h, int dst_w, int dst_h,
    uint32_t rotation_deg, bool mirror, bool fit_contain,
    float out_pos[8], float out_uv[8]) const {
    const int norm_rot = (static_cast<int>(rotation_deg % 360) + 360) % 360;
    const bool swapped = (norm_rot == 90 || norm_rot == 270);
    const float eff_w = static_cast<float>(swapped ? src_h : src_w);
    const float eff_h = static_cast<float>(swapped ? src_w : src_h);

    float scale_x = 1.0f;
    float scale_y = 1.0f;
    if (eff_w > 0.0f && eff_h > 0.0f && dst_w > 0 && dst_h > 0) {
        const float src_aspect = eff_w / eff_h;
        const float dst_aspect = static_cast<float>(dst_w) / static_cast<float>(dst_h);
        if (fit_contain) {
            if (src_aspect > dst_aspect) {
                scale_y = dst_aspect / src_aspect;
            } else if (src_aspect < dst_aspect) {
                scale_x = src_aspect / dst_aspect;
            }
        } else {
            if (src_aspect > dst_aspect) {
                scale_x = src_aspect / dst_aspect;
            } else if (src_aspect < dst_aspect) {
                scale_y = dst_aspect / src_aspect;
            }
        }
    }

    static constexpr float kCorners[4][2] = {
        {-1.0f, -1.0f},
        { 1.0f, -1.0f},
        {-1.0f,  1.0f},
        { 1.0f,  1.0f},
    };

    for (int i = 0; i < 4; ++i) {
        out_pos[i * 2] = kCorners[i][0] * scale_x;
        out_pos[i * 2 + 1] = kCorners[i][1] * scale_y;

        float x = mirror ? -kCorners[i][0] : kCorners[i][0];
        float y = kCorners[i][1];
        float u = (x + 1.0f) * 0.5f;
        float v = (1.0f - y) * 0.5f; // Top-left pixel origin to GLES bottom-left NDC

        float ru = u;
        float rv = v;
        if (norm_rot == 90) {
            ru = v;
            rv = 1.0f - u;
        } else if (norm_rot == 180) {
            ru = 1.0f - u;
            rv = 1.0f - v;
        } else if (norm_rot == 270) {
            ru = 1.0f - v;
            rv = u;
        }
        out_uv[i * 2] = ru;
        out_uv[i * 2 + 1] = rv;
    }
}

bool OhosNativeFramePainter::DrawFrameView(
    const cohavora_video_frame_view& view,
    int viewport_width,
    int viewport_height,
    bool mirror_horizontal,
    bool fit_contain) {
    if (viewport_width <= 0 || viewport_height <= 0) return false;
    if (view.pixel_format == COHAVORA_PIXEL_FORMAT_NATIVE && view.has_native_descriptor == 1) {
        return DrawNativeDescriptor(
            view.native_descriptor, viewport_width, viewport_height, mirror_horizontal, fit_contain);
    }
    return DrawCpuView(
        view, viewport_width, viewport_height, mirror_horizontal, fit_contain);
}

bool OhosNativeFramePainter::DrawNativeDescriptor(
    const lk_native_frame_descriptor& frame,
    int viewport_width,
    int viewport_height,
    bool mirror_horizontal,
    bool fit_contain) {
    if (viewport_width <= 0 || viewport_height <= 0 ||
        !render::ValidateNativeFrameDescriptor(frame) ||
        frame.frame_kind != LK_NATIVE_FRAME_OHOS_NATIVEBUFFER ||
        !oes_program_ || !create_image_ || !destroy_image_ || !image_target_tex2d_) {
        return false;
    }

    if (frame.ready_sync.sync_kind == LK_NATIVE_SYNC_POSIX_SYNC_FD && frame.ready_sync.fd >= 0) {
        SyncFd ready(fcntl(frame.ready_sync.fd, F_DUPFD_CLOEXEC, 0));
        if (ready.get() < 0) return false;
        if (create_sync_ && wait_sync_ && destroy_sync_) {
            const EGLint attrs[] = {EGL_SYNC_NATIVE_FENCE_FD_ANDROID, ready.get(), EGL_NONE};
            const auto sync = create_sync_(display_, EGL_SYNC_NATIVE_FENCE_ANDROID, attrs);
            if (sync != EGL_NO_SYNC_KHR) {
                ready.take();
                const bool waited = wait_sync_(display_, sync, 0) == EGL_TRUE;
                destroy_sync_(display_, sync);
                if (!waited) return false;
            } else if (!ready.Wait(20)) {
                return false;
            }
        } else if (!ready.Wait(20)) {
            return false;
        }
    }

    auto* nb = reinterpret_cast<OH_NativeBuffer*>(frame.native_handle);
    if (!nb) return false;

    EGLImageKHR image = EGL_NO_IMAGE_KHR;
    bool cache_hit = false;
    for (auto& entry : egl_image_cache_) {
        if (entry.nb == nb &&
            (frame.allocation_id == 0 || entry.allocation_id == 0 ||
             entry.allocation_id == frame.allocation_id)) {
            entry.last_used_seq = ++egl_image_use_seq_;
            image = entry.image;
            cache_hit = (image != EGL_NO_IMAGE_KHR);
            break;
        }
    }

    if (!cache_hit) {
        OHNativeWindowBuffer* nw_buf = nullptr;
        EGLClientBuffer client_buf = nullptr;
        if (native_client_buffer_ohos_) {
            client_buf = native_client_buffer_ohos_(nb);
        }
        if (!client_buf) {
            nw_buf = OH_NativeWindow_CreateNativeWindowBufferFromNativeBuffer(nb);
            client_buf = reinterpret_cast<EGLClientBuffer>(nw_buf);
        }
        if (!client_buf) return false;

        const EGLint image_attrs[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};
        image = create_image_(
            display_, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_OHOS, client_buf, image_attrs);
        if (image == EGL_NO_IMAGE_KHR) {
            if (nw_buf) OH_NativeWindow_DestroyNativeWindowBuffer(nw_buf);
            return false;
        }

        if (egl_image_cache_.size() >= kMaxEglImageCache) {
            auto victim = std::min_element(
                egl_image_cache_.begin(),
                egl_image_cache_.end(),
                [](const EglImageCacheEntry& a, const EglImageCacheEntry& b) {
                    return a.last_used_seq < b.last_used_seq;
                });
            if (victim != egl_image_cache_.end()) {
                DestroyEglImageEntry(*victim);
                egl_image_cache_.erase(victim);
            }
        }
        OH_NativeBuffer_Reference(nb);
        egl_image_cache_.push_back(EglImageCacheEntry{
            frame.allocation_id, nb, nw_buf, image, ++egl_image_use_seq_});
    }

    OH_NativeBuffer_Config nb_cfg{};
    OH_NativeBuffer_GetConfig(nb, &nb_cfg);
    float uv_scale_x = 1.0f;
    float uv_scale_y = 1.0f;
    if (nb_cfg.width > 0 && frame.width > 0 && frame.width < static_cast<uint32_t>(nb_cfg.width)) {
        uv_scale_x = (static_cast<float>(frame.width) - 0.5f) / static_cast<float>(nb_cfg.width);
    }
    if (nb_cfg.height > 0 && frame.height > 0 && frame.height < static_cast<uint32_t>(nb_cfg.height)) {
        uv_scale_y = (static_cast<float>(frame.height) - 0.5f) / static_cast<float>(nb_cfg.height);
    }

    if (oes_texture_ == 0) {
        glGenTextures(1, &oes_texture_);
        if (oes_texture_ == 0) {
            return false;
        }
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES, oes_texture_);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        last_oes_image_ = EGL_NO_IMAGE_KHR;
    } else {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES, oes_texture_);
    }
    if (!cache_hit || last_oes_image_ != image) {
        image_target_tex2d_(GL_TEXTURE_EXTERNAL_OES, image);
        last_oes_image_ = image;
    }

    float pos[8]{};
    float uvs[8]{};
    ComputeGeometry(
        static_cast<int>(frame.width), static_cast<int>(frame.height),
        viewport_width, viewport_height,
        frame.rotation_degrees, mirror_horizontal, fit_contain, pos, uvs);
    for (int i = 0; i < 4; ++i) {
        uvs[i * 2] *= uv_scale_x;
        uvs[i * 2 + 1] *= uv_scale_y;
    }

#if !defined(NDEBUG)
    bool ok = glGetError() == GL_NO_ERROR;
#else
    bool ok = true;
#endif
    if (ok) {
        glViewport(0, 0, viewport_width, viewport_height);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(oes_program_);
        glUniform1i(oes_tex_uniform_, 0);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glVertexAttribPointer(oes_pos_, 2, GL_FLOAT, GL_FALSE, 0, pos);
        glEnableVertexAttribArray(oes_pos_);
        glVertexAttribPointer(oes_tex_coord_, 2, GL_FLOAT, GL_FALSE, 0, uvs);
        glEnableVertexAttribArray(oes_tex_coord_);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDisableVertexAttribArray(oes_pos_);
        glDisableVertexAttribArray(oes_tex_coord_);
#if !defined(NDEBUG)
        ok = glGetError() == GL_NO_ERROR;
#endif
    }

    if (!ok) {
        glFinish();
        ++completed_on_cpu_;
    } else {
        ++hw_frames_drawn_;
    }
    return ok;
}

bool OhosNativeFramePainter::DrawCpuView(
    const cohavora_video_frame_view& view,
    int viewport_width,
    int viewport_height,
    bool mirror_horizontal,
    bool fit_contain) {
    if (viewport_width <= 0 || viewport_height <= 0 || view.width == 0 || view.height == 0) {
        return false;
    }

    const int w = static_cast<int>(view.width);
    const int h = static_cast<int>(view.height);
    const int cw = (w + 1) / 2;
    const int ch = (h + 1) / 2;
    const float bt709 = (view.color_matrix == LK_RENDER_MATRIX_BT709) ? 1.0f : 0.0f;
    const float full_range = (view.color_range == LK_RENDER_RANGE_FULL) ? 1.0f : 0.0f;

    float pos[8]{};
    float uvs[8]{};
    ComputeGeometry(w, h, viewport_width, viewport_height,
                    view.rotation_degrees, mirror_horizontal, fit_contain, pos, uvs);

    glViewport(0, 0, viewport_width, viewport_height);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    bool ok = false;
    if (view.pixel_format == COHAVORA_PIXEL_FORMAT_I420 && view.plane_count >= 3) {
        if (!EnsureI420Program()) return false;
        if (!UploadPlane2D(0, view.planes[0].data, view.planes[0].stride_bytes, w, h, 1,
                           GL_LUMINANCE, GL_LUMINANCE) ||
            !UploadPlane2D(1, view.planes[1].data, view.planes[1].stride_bytes, cw, ch, 1,
                           GL_LUMINANCE, GL_LUMINANCE) ||
            !UploadPlane2D(2, view.planes[2].data, view.planes[2].stride_bytes, cw, ch, 1,
                           GL_LUMINANCE, GL_LUMINANCE)) {
            return false;
        }
        glUseProgram(i420_program_);
        glUniform1i(i420_y_uniform_, 0);
        glUniform1i(i420_u_uniform_, 1);
        glUniform1i(i420_v_uniform_, 2);
        if (i420_bt709_uniform_ >= 0) glUniform1f(i420_bt709_uniform_, bt709);
        if (i420_full_range_uniform_ >= 0) glUniform1f(i420_full_range_uniform_, full_range);
        glVertexAttribPointer(i420_pos_, 2, GL_FLOAT, GL_FALSE, 0, pos);
        glEnableVertexAttribArray(i420_pos_);
        glVertexAttribPointer(i420_tex_coord_, 2, GL_FLOAT, GL_FALSE, 0, uvs);
        glEnableVertexAttribArray(i420_tex_coord_);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDisableVertexAttribArray(i420_pos_);
        glDisableVertexAttribArray(i420_tex_coord_);
#if !defined(NDEBUG)
        ok = glGetError() == GL_NO_ERROR;
#else
        ok = true;
#endif
    } else if (view.pixel_format == COHAVORA_PIXEL_FORMAT_NV12 && view.plane_count >= 2) {
        if (!EnsureNv12Program()) return false;
        if (!UploadPlane2D(0, view.planes[0].data, view.planes[0].stride_bytes, w, h, 1,
                           GL_LUMINANCE, GL_LUMINANCE) ||
            !UploadPlane2D(1, view.planes[1].data, view.planes[1].stride_bytes, cw, ch, 2,
                           GL_LUMINANCE_ALPHA, GL_LUMINANCE_ALPHA)) {
            return false;
        }
        glUseProgram(nv12_program_);
        glUniform1i(nv12_y_uniform_, 0);
        glUniform1i(nv12_uv_uniform_, 1);
        if (nv12_bt709_uniform_ >= 0) glUniform1f(nv12_bt709_uniform_, bt709);
        if (nv12_full_range_uniform_ >= 0) glUniform1f(nv12_full_range_uniform_, full_range);
        glVertexAttribPointer(nv12_pos_, 2, GL_FLOAT, GL_FALSE, 0, pos);
        glEnableVertexAttribArray(nv12_pos_);
        glVertexAttribPointer(nv12_tex_coord_, 2, GL_FLOAT, GL_FALSE, 0, uvs);
        glEnableVertexAttribArray(nv12_tex_coord_);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDisableVertexAttribArray(nv12_pos_);
        glDisableVertexAttribArray(nv12_tex_coord_);
#if !defined(NDEBUG)
        ok = glGetError() == GL_NO_ERROR;
#else
        ok = true;
#endif
    } else if ((view.pixel_format == COHAVORA_PIXEL_FORMAT_RGBA ||
                view.pixel_format == COHAVORA_PIXEL_FORMAT_BGRA) &&
               view.plane_count >= 1) {
        if (!EnsureRgbaProgram()) return false;
        if (!UploadPlane2D(0, view.planes[0].data, view.planes[0].stride_bytes, w, h, 4,
                           GL_RGBA, GL_RGBA)) {
            return false;
        }
        glUseProgram(rgba_program_);
        glUniform1i(rgba_tex_uniform_, 0);
        if (rgba_swap_rb_uniform_ >= 0) {
            glUniform1f(rgba_swap_rb_uniform_,
                        view.pixel_format == COHAVORA_PIXEL_FORMAT_BGRA ? 1.0f : 0.0f);
        }
        glVertexAttribPointer(rgba_pos_, 2, GL_FLOAT, GL_FALSE, 0, pos);
        glEnableVertexAttribArray(rgba_pos_);
        glVertexAttribPointer(rgba_tex_coord_, 2, GL_FLOAT, GL_FALSE, 0, uvs);
        glEnableVertexAttribArray(rgba_tex_coord_);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDisableVertexAttribArray(rgba_pos_);
        glDisableVertexAttribArray(rgba_tex_coord_);
#if !defined(NDEBUG)
        ok = glGetError() == GL_NO_ERROR;
#else
        ok = true;
#endif
    }

    if (ok) {
        ++cpu_frames_drawn_;
    } else {
        glFinish();
        ++completed_on_cpu_;
    }
    return ok;
}

SyncFd OhosNativeFramePainter::ExportRetirementFence() {
    if (create_sync_ && destroy_sync_ && dup_fence_) {
        const auto sync = create_sync_(display_, EGL_SYNC_NATIVE_FENCE_ANDROID, nullptr);
        bool already_signaled = false;
        if (sync != EGL_NO_SYNC_KHR) {
            glFlush();
            SyncFd result(dup_fence_(display_, sync));
            if (result.get() < 0 && get_sync_attrib_) {
                EGLint status = 0;
                if (get_sync_attrib_(display_, sync, EGL_SYNC_STATUS_KHR, &status) == EGL_TRUE &&
                    status == EGL_SIGNALED_KHR) {
                    already_signaled = true;
                }
            }
            destroy_sync_(display_, sync);
            if (result.get() >= 0 || already_signaled) {
                return result;
            }
        }
    }
    glFinish();
    ++completed_on_cpu_;
    return SyncFd{};
}

} // namespace livekit::ohos
