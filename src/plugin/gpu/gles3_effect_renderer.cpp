// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/gpu/gles3_effect_renderer.h"
#include "src/plugin/video/video_effect_pipeline.h"

#include <GLES2/gl2ext.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#ifndef GL_TEXTURE_EXTERNAL_OES
#define GL_TEXTURE_EXTERNAL_OES 0x8D65
#endif
#ifndef GL_R8
#define GL_R8 0x8229
#endif
#ifndef GL_RED
#define GL_RED 0x1903
#endif
#ifndef GL_RG8
#define GL_RG8 0x822B
#endif
#ifndef GL_RG
#define GL_RG 0x8227
#endif
#ifndef GL_UNPACK_ROW_LENGTH
#define GL_UNPACK_ROW_LENGTH 0x0CF2
#endif
#ifndef GL_PACK_ROW_LENGTH
#define GL_PACK_ROW_LENGTH 0x0D02
#endif
#ifndef GL_PIXEL_PACK_BUFFER
#define GL_PIXEL_PACK_BUFFER 0x88EB
#endif
#ifndef GL_PIXEL_PACK_BUFFER_BINDING
#define GL_PIXEL_PACK_BUFFER_BINDING 0x88ED
#endif
#ifndef GL_STREAM_READ
#define GL_STREAM_READ 0x88E1
#endif
#ifndef GL_MAP_READ_BIT
#define GL_MAP_READ_BIT 0x0001
#endif
#ifndef EGL_OPENGL_ES3_BIT
#define EGL_OPENGL_ES3_BIT 0x0040
#endif

namespace cohavora::plugin {

static_assert(sizeof(ReshapeMeshVertex) == 4 * sizeof(float),
              "ReshapeMeshVertex must be tightly packed 4 floats");
static_assert(offsetof(ReshapeMeshVertex, src_u) == 2 * sizeof(float),
              "ReshapeMeshVertex::src_u offset must be 8 bytes");

namespace {

constexpr uint32_t kMaxKawaseLevels = 4;
constexpr uint32_t kMaxProtectionEllipses = kMaxReshapeFaces * 6; // 12
constexpr uint32_t kAsyncInferWidth = 640;
constexpr uint32_t kAsyncInferHeight = 360;
constexpr uint32_t kAsyncInferSlots = 2;
constexpr size_t kAsyncInferBytes = size_t{kAsyncInferWidth} * kAsyncInferHeight * 4u;

uint64_t NowMicros() noexcept {
    using clock = std::chrono::steady_clock;
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(clock::now().time_since_epoch())
            .count());
}

bool HasExtensionToken(const char* exts, const char* target) noexcept {
    if (!exts || !target || target[0] == '\0') {
        return false;
    }
    const size_t len = std::strlen(target);
    const char* cur = exts;
    while ((cur = std::strstr(cur, target)) != nullptr) {
        const bool start_ok = (cur == exts) || (cur[-1] == ' ');
        const char next_ch = cur[len];
        const bool end_ok = (next_ch == '\0') || (next_ch == ' ');
        if (start_ok && end_ok) {
            return true;
        }
        cur += len;
    }
    return false;
}

class ScopedEglContext {
public:
    ScopedEglContext(EGLDisplay display,
                     EGLSurface surface,
                     EGLContext context,
                     bool owns_context,
                     bool restore_prev) noexcept
        : display_(display),
          restore_(owns_context && restore_prev) {
        if (!owns_context || display == EGL_NO_DISPLAY || context == EGL_NO_CONTEXT) {
            valid_ = (eglGetCurrentContext() != EGL_NO_CONTEXT);
            return;
        }
        prev_display_ = eglGetCurrentDisplay();
        prev_context_ = eglGetCurrentContext();
        prev_draw_ = eglGetCurrentSurface(EGL_DRAW);
        prev_read_ = eglGetCurrentSurface(EGL_READ);

        if (prev_context_ == context && prev_display_ == display &&
            prev_draw_ == surface && prev_read_ == surface) {
            valid_ = true;
            switched_ = false;
            return;
        }
        if (eglMakeCurrent(display, surface, surface, context) == EGL_TRUE) {
            valid_ = true;
            switched_ = true;
        }
    }

    ~ScopedEglContext() {
        if (restore_ && switched_) {
            const EGLDisplay restore_dpy =
                (prev_display_ != EGL_NO_DISPLAY) ? prev_display_ : display_;
            eglMakeCurrent(restore_dpy, prev_draw_, prev_read_, prev_context_);
        }
    }

    [[nodiscard]] bool valid() const noexcept { return valid_; }

private:
    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLDisplay prev_display_ = EGL_NO_DISPLAY;
    EGLContext prev_context_ = EGL_NO_CONTEXT;
    EGLSurface prev_draw_ = EGL_NO_SURFACE;
    EGLSurface prev_read_ = EGL_NO_SURFACE;
    bool restore_ = false;
    bool switched_ = false;
    bool valid_ = false;
};

struct SavedGlState {
    GLint fbo = 0;
    GLint program = 0;
    GLint vao = 0;
    GLint array_buf = 0;
    GLint element_buf = 0;
    GLint pack_buf = 0;
    GLint active_tex = GL_TEXTURE0;
    GLint viewport[4] = {0, 0, 0, 0};
    GLboolean blend = GL_FALSE;
    GLboolean depth_test = GL_FALSE;
    GLboolean cull_face = GL_FALSE;
    GLboolean scissor_test = GL_FALSE;
    bool active = false;

    void Save() noexcept {
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
        glGetIntegerv(GL_CURRENT_PROGRAM, &program);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &array_buf);
        glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &element_buf);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack_buf);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &active_tex);
        glGetIntegerv(GL_VIEWPORT, viewport);
        blend = glIsEnabled(GL_BLEND);
        depth_test = glIsEnabled(GL_DEPTH_TEST);
        cull_face = glIsEnabled(GL_CULL_FACE);
        scissor_test = glIsEnabled(GL_SCISSOR_TEST);
        active = true;
    }

    void Restore() noexcept {
        if (!active) {
            return;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(fbo));
        glUseProgram(static_cast<GLuint>(program));
        glBindVertexArray(static_cast<GLuint>(vao));
        glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(array_buf));
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLuint>(element_buf));
        glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(pack_buf));
        glActiveTexture(static_cast<GLenum>(active_tex));
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        if (blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
        if (depth_test) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
        if (cull_face) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
        if (scissor_test) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
        active = false;
    }
};

constexpr size_t kGlesErrorSummaryCapacity = 160;
thread_local char tl_last_gles3_error_summary[kGlesErrorSummaryCapacity]{};

void FormatSafeGlesError(char* out,
                         size_t cap,
                         const char* stage,
                         const char* label,
                         unsigned code,
                         int aux = -1) noexcept {
    const char* safe_stage = (stage && stage[0] != '\0') ? stage : "unknown";
    const char* safe_label = (label && label[0] != '\0') ? label : "none";
    if (aux >= 0) {
        std::snprintf(tl_last_gles3_error_summary, sizeof(tl_last_gles3_error_summary),
                      "gles3:%s:label=%s:code=0x%x:log_len=%d",
                      safe_stage, safe_label, code, aux);
    } else {
        std::snprintf(tl_last_gles3_error_summary, sizeof(tl_last_gles3_error_summary),
                      "gles3:%s:label=%s:code=0x%x",
                      safe_stage, safe_label, code);
    }
    tl_last_gles3_error_summary[sizeof(tl_last_gles3_error_summary) - 1] = '\0';
    if (!out || cap == 0) {
        return;
    }
    std::snprintf(out, cap, "%s", tl_last_gles3_error_summary);
    out[cap - 1] = '\0';
}

GLuint CompileShader(GLenum type,
                     const char* source,
                     const char* label = "shader",
                     char* out_error = nullptr,
                     size_t out_error_cap = 0) noexcept {
    const GLuint shader = glCreateShader(type);
    if (!shader) {
        FormatSafeGlesError(out_error, out_error_cap, "gl_create_shader",
                            label, static_cast<unsigned>(glGetError()));
        return 0;
    }
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint log_len = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &log_len);
        FormatSafeGlesError(out_error, out_error_cap, "compile_shader",
                            label, static_cast<unsigned>(type),
                            log_len > 0 ? static_cast<int>(log_len) : 0);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint LinkProgram(const char* vs_src,
                   const char* fs_src,
                   const char* label = "program",
                   char* out_error = nullptr,
                   size_t out_error_cap = 0) noexcept {
    const GLuint vs = CompileShader(GL_VERTEX_SHADER, vs_src, label, out_error, out_error_cap);
    if (!vs) {
        return 0;
    }
    const GLuint fs = CompileShader(GL_FRAGMENT_SHADER, fs_src, label, out_error, out_error_cap);
    if (!fs) {
        glDeleteShader(vs);
        return 0;
    }
    GLuint prog = glCreateProgram();
    if (prog) {
        glAttachShader(prog, vs);
        glAttachShader(prog, fs);
        glLinkProgram(prog);
        GLint ok = 0;
        glGetProgramiv(prog, GL_LINK_STATUS, &ok);
        if (!ok) {
            GLint log_len = 0;
            glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &log_len);
            FormatSafeGlesError(out_error, out_error_cap, "link_program",
                                label, static_cast<unsigned>(glGetError()),
                                log_len > 0 ? static_cast<int>(log_len) : 0);
            glDeleteProgram(prog);
            prog = 0;
        }
    } else {
        FormatSafeGlesError(out_error, out_error_cap, "gl_create_program",
                            label, static_cast<unsigned>(glGetError()));
    }
    glDeleteShader(vs);
    glDeleteShader(fs);
    return prog;
}

// Fallback #version 100 OES -> 2D RGBA blit for drivers/emulators lacking ESSL3 OES extension.
constexpr const char* kOesBlitVs100 = R"(
attribute vec2 a_pos;
attribute vec2 a_uv;
varying vec2 v_uv;
void main() {
    gl_Position = vec4(a_pos, 0.0, 1.0);
    v_uv = a_uv;
}
)";

constexpr const char* kOesBlitFs100 = R"(
#extension GL_OES_EGL_image_external : require
precision mediump float;
uniform samplerExternalOES u_tex;
varying vec2 v_uv;
void main() {
    gl_FragColor = texture2D(u_tex, v_uv);
}
)";

constexpr const char* kFullscreenQuadVs300 = R"(#version 300 es
layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_uv;
out vec2 v_uv;
void main() {
    gl_Position = vec4(a_pos, 0.0, 1.0);
    v_uv = a_uv;
}
)";

constexpr const char* kPass1Vs300 = R"(#version 300 es
precision highp float;
precision highp int;
layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_uv;
uniform vec2 u_uv_scale;
uniform int u_rotation_mode; // 0:0, 1:90, 2:180, 3:270
uniform float u_mirror_h;
out vec2 v_src_uv;
out vec2 v_norm_uv;
out vec2 v_dst_uv;
void main() {
    gl_Position = vec4(a_pos, 0.0, 1.0);
    v_dst_uv = a_uv;
    vec2 uv = a_uv;
    if (u_mirror_h > 0.5) {
        uv.x = 1.0 - uv.x;
    }
    v_norm_uv = uv;
    vec2 ruv = uv;
    if (u_rotation_mode == 1) {
        ruv = vec2(uv.y, 1.0 - uv.x);
    } else if (u_rotation_mode == 2) {
        ruv = vec2(1.0 - uv.x, 1.0 - uv.y);
    } else if (u_rotation_mode == 3) {
        ruv = vec2(1.0 - uv.y, uv.x);
    }
    v_src_uv = ruv * u_uv_scale;
}
)";

// Decodes uploaded CPU NV12 (R8 Y + RG8 UV) or I420 (R8 Y + R8 U + R8 V) into RGBA8.
constexpr const char* kCpuYuvDecodeFs300 = R"(#version 300 es
precision highp float;
uniform sampler2D u_plane0;
uniform sampler2D u_plane1;
uniform sampler2D u_plane2;
uniform int u_yuv_format; // 1=NV12, 2=I420
in vec2 v_uv;
out vec4 frag_color;
void main() {
    float y = texture(u_plane0, v_uv).r;
    vec2 uv_ch;
    if (u_yuv_format == 1) {
        uv_ch = texture(u_plane1, v_uv).rg;
    } else {
        uv_ch = vec2(texture(u_plane1, v_uv).r, texture(u_plane2, v_uv).r);
    }
    float yl = (y - 16.0 / 255.0) * 1.164383;
    float u = uv_ch.x - 0.5;
    float v = uv_ch.y - 0.5;
    vec3 rgb = vec3(
        yl + 1.596027 * v,
        yl - 0.391762 * u - 0.812968 * v,
        yl + 2.017232 * u);
    frag_color = vec4(clamp(rgb, 0.0, 1.0), 1.0);
}
)";

std::string BuildBlitInputFragmentShader300(bool use_external_oes) {
    std::string fs;
    fs.reserve(512);
    fs += "#version 300 es\n";
    if (use_external_oes) {
        fs += "#extension GL_OES_EGL_image_external_essl3 : require\n";
    }
    fs += "precision mediump float;\n";
    fs += use_external_oes
              ? "uniform samplerExternalOES u_input_tex;\n"
              : "uniform sampler2D u_input_tex;\n";
    fs += R"(
uniform vec2 u_uv_max;
in vec2 v_src_uv;
out vec4 frag_color;
void main() {
    vec2 uv = clamp(v_src_uv, vec2(0.0), u_uv_max);
    frag_color = vec4(texture(u_input_tex, uv).rgb, 1.0);
}
)";
    return fs;
}

std::string BuildPrepassDownFragmentShader300(bool use_external_oes) {
    std::string fs;
    fs.reserve(1024);
    fs += "#version 300 es\n";
    if (use_external_oes) {
        fs += "#extension GL_OES_EGL_image_external_essl3 : require\n";
    }
    fs += "precision highp float;\n";
    fs += "precision highp int;\n";
    fs += use_external_oes
              ? "uniform samplerExternalOES u_input_tex;\n"
              : "uniform sampler2D u_input_tex;\n";
    fs += R"(
uniform vec2 u_texel_size;
uniform vec2 u_uv_max;
in vec2 v_src_uv;
out vec4 frag_color;
void main() {
    vec2 uv = clamp(v_src_uv, vec2(0.0), u_uv_max);
    vec2 hs = 0.5 * u_texel_size;
    vec3 c0 = texture(u_input_tex, clamp(uv + vec2(-hs.x, -hs.y), vec2(0.0), u_uv_max)).rgb;
    vec3 c1 = texture(u_input_tex, clamp(uv + vec2( hs.x, -hs.y), vec2(0.0), u_uv_max)).rgb;
    vec3 c2 = texture(u_input_tex, clamp(uv + vec2(-hs.x,  hs.y), vec2(0.0), u_uv_max)).rgb;
    vec3 c3 = texture(u_input_tex, clamp(uv + vec2( hs.x,  hs.y), vec2(0.0), u_uv_max)).rgb;
    frag_color = vec4(0.25 * (c0 + c1 + c2 + c3), 1.0);
}
)";
    return fs;
}

// PrePass 1B: 9-tap variance-preserving self-guided filter W/2 -> W/4 (matches DX11/GL desktop).
constexpr const char* kPrepassSkinGuidedFs300 = R"(#version 300 es
precision highp float;
uniform sampler2D u_src_tex;
uniform vec4 u_params; // x=1/w2, y=1/h2, z=eps, w=step_scale
in vec2 v_uv;
out vec4 frag_color;
void main() {
    vec2 uv = v_uv;
    vec2 step_uv = u_params.xy * max(u_params.w, 1.0);
    float eps = max(u_params.z, 0.002);

    vec3 center = texture(u_src_tex, uv).rgb;
    vec3 mean_rgb = vec3(0.0);
    vec3 mean_sq  = vec3(0.0);

    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            float w = (dx == 0 && dy == 0) ? 0.25 : ((dx == 0 || dy == 0) ? 0.125 : 0.0625);
            vec2 suv = clamp(uv + vec2(float(dx), float(dy)) * step_uv, vec2(0.0), vec2(1.0));
            vec3 s = texture(u_src_tex, suv).rgb;
            mean_rgb += s * w;
            mean_sq  += (s * s) * w;
        }
    }

    vec3 var_rgb = max(vec3(0.0), mean_sq - mean_rgb * mean_rgb);
    float var_luma = dot(var_rgb, vec3(0.299, 0.587, 0.114));
    vec3 eff_var = max(var_rgb, vec3(var_luma));
    vec3 a = eff_var / (eff_var + eps);
    vec3 guided = mix(mean_rgb, center, a);
    frag_color = vec4(clamp(guided, 0.0, 1.0), 1.0);
}
)";

std::string BuildPass1FragmentShader300(bool use_external_oes) {
    std::string fs;
    fs.reserve(12288);
    fs += "#version 300 es\n";
    if (use_external_oes) {
        fs += "#extension GL_OES_EGL_image_external_essl3 : require\n";
    }
    fs += "precision highp float;\n";
    fs += "precision highp int;\n";
    if (use_external_oes) {
        fs += "uniform samplerExternalOES u_input_tex;\n";
    } else {
        fs += "uniform sampler2D u_input_tex;\n";
    }
    fs += R"(
uniform sampler2D u_lut_tex;
uniform sampler2D u_skin_lowfreq_tex;
uniform sampler2D u_semantic_mask_tex;
uniform vec2 u_texel_size;
uniform vec2 u_uv_scale;
uniform vec2 u_uv_max;
uniform int u_rotation_mode;
uniform float u_mirror_h;
uniform float u_smooth;
uniform float u_whiten;
uniform float u_rosiness;
uniform float u_sharpen;
uniform float u_lut_strength;
uniform float u_lut_grid_size;
uniform float u_backlight;
uniform float u_backlight_lift;
uniform float u_under_eye_scale;
uniform float u_teeth_whiten;
uniform float u_eye_brighten;
uniform float u_conf_fade;
uniform float u_estimated_noise;
uniform float u_face_area_scale;
uniform int u_has_lut;
uniform int u_has_lowfreq;
uniform int u_has_semantic_mask;
uniform int u_protect_count;
uniform vec4 u_protect_center_invr[12]; // xy=center, zw=1/rx,1/ry
uniform vec2 u_protect_rot[12];         // x=cos(angle), y=sin(angle)

in vec2 v_src_uv;
in vec2 v_norm_uv;
in vec2 v_dst_uv;
out vec4 frag_color;

vec2 mapDstOffsetToSrc(vec2 off_dst) {
    vec2 d = (u_mirror_h > 0.5) ? vec2(-off_dst.x, off_dst.y) : off_dst;
    vec2 r = d;
    if (u_rotation_mode == 1) {
        r = vec2(d.y, -d.x);
    } else if (u_rotation_mode == 2) {
        r = vec2(-d.x, -d.y);
    } else if (u_rotation_mode == 3) {
        r = vec2(-d.y, d.x);
    }
    return r * u_uv_scale;
}

float evalProtection(vec2 uv) {
    float p = 0.0;
    for (int i = 0; i < 12; ++i) {
        if (i >= u_protect_count) {
            break;
        }
        vec4 cr = u_protect_center_invr[i];
        if (cr.z <= 0.0 || cr.w <= 0.0) {
            continue;
        }
        vec2 cs = u_protect_rot[i];
        vec2 d = uv - cr.xy;
        vec2 local = vec2(d.x * cs.x + d.y * cs.y, -d.x * cs.y + d.y * cs.x);
        vec2 q = local * cr.zw;
        float dist = length(q);
        float w = 1.0 - smoothstep(0.65, 1.18, dist);
        p = max(p, w);
    }
    return clamp(p, 0.0, 1.0);
}

float evalMouthRegion(vec2 uv) {
    float m = 0.0;
    for (int f = 0; f < 2; ++f) {
        int idx = f * 6 + 4;
        if (idx >= u_protect_count) {
            break;
        }
        vec4 cr = u_protect_center_invr[idx];
        if (cr.z <= 0.0 || cr.w <= 0.0) {
            continue;
        }
        vec2 cs = u_protect_rot[idx];
        vec2 d = uv - cr.xy;
        vec2 local = vec2(d.x * cs.x + d.y * cs.y, -d.x * cs.y + d.y * cs.x);
        float dist = length(local * cr.zw);
        m = max(m, 1.0 - smoothstep(0.95, 1.85, dist));
    }
    return m;
}

float evalSkinCore(vec3 rgb) {
    float cb = 0.5 - 0.168736 * rgb.r - 0.331264 * rgb.g + 0.5 * rgb.b;
    float cr = 0.5 + 0.5 * rgb.r - 0.418688 * rgb.g - 0.081312 * rgb.b;
    float w_cb = smoothstep(70.0 / 255.0, 82.0 / 255.0, cb) *
                 (1.0 - smoothstep(125.0 / 255.0, 136.0 / 255.0, cb));
    float w_cr = smoothstep(128.0 / 255.0, 138.0 / 255.0, cr) *
                 (1.0 - smoothstep(182.0 / 255.0, 198.0 / 255.0, cr));
    return clamp(w_cb * w_cr, 0.0, 1.0);
}

vec3 sample2DLut(vec3 rgb, float grid_size) {
    vec3 c = clamp(rgb, 0.0, 1.0);
    if (grid_size > 48.0) {
        float n = 64.0;
        float b_slice = c.b * (n - 1.0);
        float b0 = floor(b_slice);
        float b1 = min(n - 1.0, b0 + 1.0);
        float f = b_slice - b0;

        vec2 uv_in_tile = (c.rg * (n - 1.0) + 0.5) / 512.0;
        vec2 t0 = vec2(mod(b0, 8.0), floor(b0 / 8.0)) / 8.0;
        vec2 t1 = vec2(mod(b1, 8.0), floor(b1 / 8.0)) / 8.0;

        vec3 s0 = texture(u_lut_tex, t0 + uv_in_tile).rgb;
        vec3 s1 = texture(u_lut_tex, t1 + uv_in_tile).rgb;
        return mix(s0, s1, f);
    } else {
        float n = max(grid_size, 16.0);
        float b_slice = c.b * (n - 1.0);
        float b0 = floor(b_slice);
        float b1 = min(n - 1.0, b0 + 1.0);
        float f = b_slice - b0;

        float tex_w = n * n;
        float u_off = (c.r * (n - 1.0) + 0.5) / tex_w;
        float v_coord = (c.g * (n - 1.0) + 0.5) / n;

        vec3 s0 = texture(u_lut_tex, vec2(b0 / n + u_off, v_coord)).rgb;
        vec3 s1 = texture(u_lut_tex, vec2(b1 / n + u_off, v_coord)).rgb;
        return mix(s0, s1, f);
    }
}

void main() {
    vec2 uv = clamp(v_src_uv, vec2(0.0), u_uv_max);
    vec3 orig = texture(u_input_tex, uv).rgb;

    bool lut_active = (u_has_lut > 0 && u_lut_strength > 0.0001);
    if (u_smooth <= 0.0001 && u_whiten <= 0.0001 && u_rosiness <= 0.0001 &&
        u_sharpen <= 0.0001 && !lut_active && u_backlight <= 0.0001 &&
        u_under_eye_scale <= 0.0001 && u_teeth_whiten <= 0.0001 && u_eye_brighten <= 0.0001) {
        frag_color = vec4(clamp(orig, 0.0, 1.0), 1.0);
        return;
    }

    float feat_prot = evalProtection(v_norm_uv);
    float mouth_region = evalMouthRegion(v_norm_uv);
    float conf_fade = clamp(u_conf_fade, 0.0, 1.0);
    float backlight_lift = clamp(u_backlight_lift, 0.0, 1.0);
    float est_noise = clamp(u_estimated_noise, 0.0, 1.0);
    bool has_sem = (u_has_semantic_mask > 0);
    bool has_lowfreq = (u_has_lowfreq > 0);
    float face_area_scale = clamp(u_face_area_scale, 0.25, 1.0);

    vec4 sem = has_sem ? texture(u_semantic_mask_tex, clamp(v_norm_uv, vec2(0.0), vec2(1.0))) : vec4(0.0);
    vec3 low_freq = has_lowfreq
        ? texture(u_skin_lowfreq_tex, clamp(v_dst_uv, vec2(0.0), vec2(1.0))).rgb
        : orig;

    vec3 mask_rgb = has_lowfreq ? low_freq : orig;
    float mask_luma = dot(mask_rgb, vec3(0.299, 0.587, 0.114));
    float skin_prob = evalSkinCore(mask_rgb);

    // Joint semantic + chroma skin mask matching DX11/GL desktop reference.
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
    vec2 px = u_texel_size;

    // 1. Adaptive dual/triple-frequency skin smoothing + micro-detail preservation
    if (u_smooth > 0.0001 || u_sharpen > 0.0001) {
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
        float smooth_curve = mix(u_smooth * (0.48 + 0.52 * u_smooth * u_smooth), u_smooth, hi_noise);
        float eff_smooth = smooth_curve * face_area_scale;
        vec3 sum_bilat = orig;
        float w_sum = 1.0;
        vec3 sum_blur4 = vec3(0.0);
        float grad_sum = 0.0;
        float inv_sigma2 = 1.0 / max(0.004, 0.018 + 0.055 * eff_smooth + 0.025 * est_noise);
        float step_scale = 1.0 + 0.65 * eff_smooth;

        for (int i = 0; i < 4; ++i) {
            vec2 off = mapDstOffsetToSrc(kInnerOffsets[i] * px * step_scale);
            vec3 s = texture(u_input_tex, clamp(uv + off, vec2(0.0), u_uv_max)).rgb;
            vec3 d = s - orig;
            float w = exp(-dot(d, d) * inv_sigma2);
            sum_bilat += s * w;
            w_sum += w;
            sum_blur4 += s;
            float s_luma = dot(s, vec3(0.299, 0.587, 0.114));
            grad_sum += abs(s_luma - orig_luma);
        }
        for (int j = 0; j < 4; ++j) {
            vec2 off = mapDstOffsetToSrc(kDiagOffsets[j] * px * step_scale);
            vec3 s = texture(u_input_tex, clamp(uv + off, vec2(0.0), u_uv_max)).rgb;
            vec3 d = s - orig;
            float w = 0.75 * exp(-dot(d, d) * inv_sigma2);
            sum_bilat += s * w;
            w_sum += w;
        }
        small_blur = sum_bilat / w_sum;
        blur4 = sum_blur4 * 0.25;
        has_blur4 = true;

        if (u_smooth > 0.0001) {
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

        if (u_sharpen > 0.0001) {
            float raw_detail_y = dot(orig - blur4, vec3(0.299, 0.587, 0.114));
            float sharp_noise = clamp((est_noise - 0.22) / 0.55, 0.0, 1.0) * (1.0 - feat_prot);
            float sharp_clamp = mix(0.16, 0.022, sharp_noise);
            float detail_y = clamp(raw_detail_y, -sharp_clamp, sharp_clamp);
            float sharp_mask = has_sem
                ? clamp(max(sem.r * 0.55, feat_prot) * conf_fade, 0.0, 1.0)
                : clamp(max(skin_prob * 0.45, feat_prot), 0.0, 1.0);
            float noise_sharp_damp = mix(1.0, 0.35, clamp(est_noise * (1.0 - feat_prot), 0.0, 1.0));
            float detail_gain = u_sharpen * (0.45 + 0.35 * feat_prot) * sharp_mask * noise_sharp_damp;
            result = clamp(result + vec3(detail_y * detail_gain), 0.0, 1.0);
        }
    }

    // 2. Under-eye tear-trough & nasolabial shadow softening (unilateral dark lift + warm shadow fill)
    if (u_under_eye_scale > 0.0001 && has_sem && sem.g > 0.01) {
        vec3 lf_ref = has_lowfreq ? low_freq : small_blur;
        float low_luma = dot(lf_ref, vec3(0.299, 0.587, 0.114));
        float cur_luma = dot(result, vec3(0.299, 0.587, 0.114));
        float ue_w = sem.g * (0.45 + 0.55 * u_under_eye_scale) * conf_fade * (1.0 - 0.75 * feat_prot);
        float deficit = max(0.0, low_luma - cur_luma);
        float fill_w = clamp(ue_w * (0.45 + 2.4 * deficit), 0.0, 0.78);
        vec3 ref_blend = mix(result, max(result, lf_ref), fill_w);
        float dark_w = smoothstep(0.05, 0.18, cur_luma) * smoothstep(0.04, 0.60, 1.0 - cur_luma);
        vec3 warm_fill = vec3(0.062, 0.052, 0.038) * (ue_w * dark_w * (0.55 + 1.8 * deficit));
        result = clamp(max(result, ref_blend) + warm_fill, 0.0, 1.0);
    }

    // 3. Soft-knee hue-preserving face backlight exposure compensation
    float auto_bl = (has_sem && (u_smooth > 0.0001 || u_whiten > 0.0001))
        ? clamp((backlight_lift - 0.04) * 2.2, 0.0, 1.0) * 0.55
        : 0.0;
    if (u_backlight > 0.0001 || auto_bl > 0.0001) {
        float eff_bl = max(u_backlight * (0.58 + 0.42 * backlight_lift), auto_bl);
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
    if (u_whiten > 0.0001) {
        float w_eff = clamp(u_whiten, 0.0, 1.0) / (1.0 + 0.15 * clamp(u_whiten, 0.0, 1.0));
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
    if (u_rosiness > 0.0001) {
        float r_weight = u_rosiness * tone_skin_mask;
        result.r = clamp(result.r + r_weight * 0.120 * (1.0 - result.r * 0.5), 0.0, 1.0);
        result.g = clamp(result.g - r_weight * 0.015, 0.0, 1.0);
        result.b = clamp(result.b - r_weight * 0.028, 0.0, 1.0);
        float lip_sel = clamp((1.0 - lip_guard) / 0.85, 0.0, 1.0);
        float face_gate = has_sem ? clamp(max(sem.r, feat_prot) * conf_fade, 0.0, 1.0) : 1.0;
        float lip_y = dot(result, vec3(0.299, 0.587, 0.114));
        float lip_v = u_rosiness * lip_sel * face_gate * smoothstep(0.14, 0.32, lip_y);
        result.r = clamp(result.r + lip_v * 0.055 * (1.0 - result.r * 0.5), 0.0, 1.0);
        result.g = clamp(result.g + lip_v * 0.004, 0.0, 1.0);
        result.b = clamp(result.b - lip_v * 0.024, 0.0, 1.0);
    }

    // 6. Unified 2D Hald/Strip LUT (applied BEFORE teeth/eye brightening so warm LUTs never yellow teeth)
    if (lut_active) {
        vec3 graded = sample2DLut(result, u_lut_grid_size);
        float lut_w = has_sem
            ? clamp(u_lut_strength, 0.0, 1.0) * mix(0.30, 1.0, clamp(max(sem.r, feat_prot) * conf_fade, 0.0, 1.0))
            : clamp(u_lut_strength, 0.0, 1.0);
        lut_w *= (0.30 + 0.70 * lip_guard);
        result = mix(result, graded, lut_w);
    }

    // 7. Conservative teeth de-yellowing & brightening (post-LUT; gated against dark mouth / red tongue)
    if (u_teeth_whiten > 0.0001 && has_sem && sem.b > 0.05) {
        float cur_luma = dot(result, vec3(0.299, 0.587, 0.114));
        float rb_diff = result.r - result.b;
        if (cur_luma > 0.25 && rb_diff < 0.34) {
            float luma_gate = smoothstep(0.25, 0.42, cur_luma);
            float red_gate = 1.0 - smoothstep(0.20, 0.34, rb_diff);
            float t_w = sem.b * (0.40 + 0.60 * u_teeth_whiten) * conf_fade * luma_gate * red_gate;
            vec3 neutral = vec3(cur_luma);
            vec3 deyellow = mix(result, neutral, t_w * 0.65);
            deyellow.b = clamp(deyellow.b + t_w * 0.075 * (1.0 - deyellow.b), 0.0, 1.0);
            result = clamp(deyellow + t_w * 0.175 * (1.0 - deyellow), 0.0, 1.0);
        }
    }

    // 8. Subtle eye brightening (post-LUT; iris micro-contrast + sclera clarity + catchlight)
    if (u_eye_brighten > 0.0001 && has_sem && sem.a > 0.02) {
        vec3 eye_blur = blur4;
        if (!has_blur4) {
            vec3 e0 = texture(u_input_tex, clamp(uv + mapDstOffsetToSrc(vec2(0.0, -1.25) * px), vec2(0.0), u_uv_max)).rgb;
            vec3 e1 = texture(u_input_tex, clamp(uv + mapDstOffsetToSrc(vec2(-1.25, 0.0) * px), vec2(0.0), u_uv_max)).rgb;
            vec3 e2 = texture(u_input_tex, clamp(uv + mapDstOffsetToSrc(vec2( 1.25, 0.0) * px), vec2(0.0), u_uv_max)).rgb;
            vec3 e3 = texture(u_input_tex, clamp(uv + mapDstOffsetToSrc(vec2(0.0,  1.25) * px), vec2(0.0), u_uv_max)).rgb;
            eye_blur = 0.25 * (e0 + e1 + e2 + e3);
        }
        float e_w = sem.a * (0.40 + 0.60 * u_eye_brighten) * conf_fade;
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
        vec3 contrasted = (brightened - 0.5) * (1.0 + e_w * 0.24) + 0.5;
        result = clamp(mix(brightened, contrasted, 0.55), 0.0, 1.0);
    }

    frag_color = vec4(clamp(result, 0.0, 1.0), 1.0);
}
)";
    return fs;
}

constexpr const char* kPass2Vs300 = R"(#version 300 es
layout(location = 0) in vec2 a_dst_xy;
layout(location = 1) in vec2 a_src_uv;
out vec2 v_dst_xy;
out vec2 v_src_uv;
void main() {
    gl_Position = vec4(a_dst_xy * 2.0 - 1.0, 0.0, 1.0);
    v_dst_xy = a_dst_xy;
    v_src_uv = a_src_uv;
}
)";

constexpr const char* kPass2Fs300 = R"(#version 300 es
precision highp float;
uniform sampler2D u_pass1_tex;
uniform sampler2D u_mask_tex;
uniform vec4 u_left_eye;  // xy=center, z=radius, w=strength
uniform vec4 u_right_eye; // xy=center, z=radius, w=strength
uniform float u_inv_aspect; // float(height) / float(width)
uniform int u_has_mask;

in vec2 v_dst_xy;
in vec2 v_src_uv;
out vec4 frag_color;

vec2 applyRadialEye(vec2 pos, vec4 eye) {
    if (eye.z <= 1e-5 || eye.w <= 1e-5) {
        return vec2(0.0);
    }
    vec2 d = pos - eye.xy;
    vec2 d_aspect = vec2(d.x, d.y * u_inv_aspect);
    float r2 = eye.z * eye.z;
    float dist2 = dot(d_aspect, d_aspect);
    if (dist2 >= r2) {
        return vec2(0.0);
    }
    float t = 1.0 - dist2 / r2;
    float scale = 1.0 - eye.w * t * t;
    return (scale - 1.0) * d;
}

void main() {
    vec2 eye_delta = applyRadialEye(v_dst_xy, u_left_eye) + applyRadialEye(v_dst_xy, u_right_eye);
    vec2 sample_uv = clamp(v_src_uv + eye_delta, vec2(0.0), vec2(1.0));
    vec4 p1 = texture(u_pass1_tex, sample_uv);
    float mask_a = 1.0;
    if (u_has_mask == 1) {
        mask_a = texture(u_mask_tex, sample_uv).r;
    } else if (u_has_mask == 2) {
        mask_a = p1.a;
    }
    frag_color = vec4(p1.rgb, mask_a);
}
)";

// First Kawase downsample with foreground-stripped premultiplication (rgb*(1-m), 1-m)
// to eliminate hair/shoulder halos around the portrait boundary.
constexpr const char* kKawaseDownBgPremulFs300 = R"(#version 300 es
precision mediump float;
uniform sampler2D u_tex; // rgb=frame color, a=warped portrait mask
uniform vec2 u_halfpixel;
uniform float u_offset;
uniform int u_has_mask;
in vec2 v_uv;
out vec4 frag_color;
void main() {
    vec2 o = u_halfpixel * u_offset;
    vec4 s0 = texture(u_tex, v_uv);
    vec4 s1 = texture(u_tex, clamp(v_uv - o, vec2(0.0), vec2(1.0)));
    vec4 s2 = texture(u_tex, clamp(v_uv + o, vec2(0.0), vec2(1.0)));
    vec4 s3 = texture(u_tex, clamp(v_uv + vec2(o.x, -o.y), vec2(0.0), vec2(1.0)));
    vec4 s4 = texture(u_tex, clamp(v_uv - vec2(o.x, -o.y), vec2(0.0), vec2(1.0)));

    float w0 = (u_has_mask > 0) ? clamp(1.0 - s0.a, 0.0, 1.0) : 1.0;
    float w1 = (u_has_mask > 0) ? clamp(1.0 - s1.a, 0.0, 1.0) : 1.0;
    float w2 = (u_has_mask > 0) ? clamp(1.0 - s2.a, 0.0, 1.0) : 1.0;
    float w3 = (u_has_mask > 0) ? clamp(1.0 - s3.a, 0.0, 1.0) : 1.0;
    float w4 = (u_has_mask > 0) ? clamp(1.0 - s4.a, 0.0, 1.0) : 1.0;

    vec3 sum_rgb = s0.rgb * (4.0 * w0) + s1.rgb * w1 + s2.rgb * w2 + s3.rgb * w3 + s4.rgb * w4;
    float sum_w = 4.0 * w0 + w1 + w2 + w3 + w4;
    frag_color = vec4(sum_rgb * 0.125, sum_w * 0.125);
}
)";

constexpr const char* kKawaseDownFs300 = R"(#version 300 es
precision mediump float;
uniform sampler2D u_tex;
uniform vec2 u_halfpixel;
uniform float u_offset;
in vec2 v_uv;
out vec4 frag_color;
void main() {
    vec2 o = u_halfpixel * u_offset;
    vec4 sum = texture(u_tex, v_uv) * 4.0;
    sum += texture(u_tex, clamp(v_uv - o, vec2(0.0), vec2(1.0)));
    sum += texture(u_tex, clamp(v_uv + o, vec2(0.0), vec2(1.0)));
    sum += texture(u_tex, clamp(v_uv + vec2(o.x, -o.y), vec2(0.0), vec2(1.0)));
    sum += texture(u_tex, clamp(v_uv - vec2(o.x, -o.y), vec2(0.0), vec2(1.0)));
    frag_color = sum * 0.125;
}
)";

constexpr const char* kKawaseUpFs300 = R"(#version 300 es
precision mediump float;
uniform sampler2D u_tex;
uniform vec2 u_halfpixel;
uniform float u_offset;
in vec2 v_uv;
out vec4 frag_color;
void main() {
    vec2 o = u_halfpixel * u_offset;
    vec4 sum = texture(u_tex, clamp(v_uv + vec2(-o.x * 2.0, 0.0), vec2(0.0), vec2(1.0)));
    sum += texture(u_tex, clamp(v_uv + vec2(-o.x, o.y), vec2(0.0), vec2(1.0))) * 2.0;
    sum += texture(u_tex, clamp(v_uv + vec2(0.0, o.y * 2.0), vec2(0.0), vec2(1.0)));
    sum += texture(u_tex, clamp(v_uv + vec2(o.x, o.y), vec2(0.0), vec2(1.0))) * 2.0;
    sum += texture(u_tex, clamp(v_uv + vec2(o.x * 2.0, 0.0), vec2(0.0), vec2(1.0)));
    sum += texture(u_tex, clamp(v_uv + vec2(o.x, -o.y), vec2(0.0), vec2(1.0))) * 2.0;
    sum += texture(u_tex, clamp(v_uv + vec2(0.0, -o.y * 2.0), vec2(0.0), vec2(1.0)));
    sum += texture(u_tex, clamp(v_uv + vec2(-o.x, -o.y), vec2(0.0), vec2(1.0))) * 2.0;
    frag_color = sum * (1.0 / 12.0);
}
)";

constexpr const char* kPass3CompositeFs300 = R"(#version 300 es
precision highp float;
uniform sampler2D u_pass2_tex; // rgb=warped foreground, a=warped mask
uniform sampler2D u_bg_tex;    // Premul Dual-Kawase blur or virtual background image
uniform vec2 u_texel_size;
uniform vec2 u_bg_uv_scale;
uniform vec2 u_bg_uv_offset;
uniform float u_edge_feather;
uniform float u_blur_strength;
uniform int u_vb_mode;        // 0=passthrough, 1=blur, 2=image
uniform int u_has_mask;       // 0/1
uniform int u_privacy_shield; // 1 when fail-closed privacy shield is active without seg mask

in vec2 v_uv;
out vec4 frag_color;

float luma(vec3 c) {
    return dot(c, vec3(0.299, 0.587, 0.114));
}

void main() {
    vec4 fg = texture(u_pass2_tex, v_uv);
    if (u_vb_mode == 0) {
        frag_color = vec4(fg.rgb, 1.0);
        return;
    }

    float final_alpha = 1.0;
    bool shield_active = (u_privacy_shield > 0 && u_has_mask == 0);
    bool has_mask_on = (u_has_mask > 0);
    if (shield_active) {
        final_alpha = 0.0;
    } else if (has_mask_on) {
        // Joint bilateral guided feathering on synchronously warped mask alpha.
        float center_luma = luma(fg.rgb);
        float radius = 0.75 + 2.75 * u_edge_feather;
        float sigma_r = 0.08 + 0.08 * u_edge_feather;
        float inv_two_sigma2 = 1.0 / (2.0 * sigma_r * sigma_r);

        float alpha_sum = fg.a * 1.25;
        float w_sum = 1.25;

        const vec2 kOffsets[8] = vec2[8](
            vec2( 1.0,  0.0), vec2(-1.0,  0.0),
            vec2( 0.0,  1.0), vec2( 0.0, -1.0),
            vec2( 0.707,  0.707), vec2(-0.707,  0.707),
            vec2( 0.707, -0.707), vec2(-0.707, -0.707)
        );

        for (int i = 0; i < 8; ++i) {
            vec2 suv = clamp(v_uv + kOffsets[i] * u_texel_size * radius, vec2(0.0), vec2(1.0));
            vec4 s = texture(u_pass2_tex, suv);
            float dl = luma(s.rgb) - center_luma;
            float w = exp(-(dl * dl) * inv_two_sigma2) * (i < 4 ? 1.0 : 0.75);
            alpha_sum += s.a * w;
            w_sum += w;
        }

        float guided_alpha = clamp(alpha_sum / max(w_sum, 1e-4), 0.0, 1.0);
        float ef = clamp(u_edge_feather, 0.0, 1.0);
        float lo = mix(0.46, 0.28, ef);
        float hi = mix(0.66, 0.94, ef);
        final_alpha = smoothstep(lo, hi, guided_alpha);
    }

    vec3 bg = fg.rgb;
    if (u_vb_mode == 1) {
        vec4 blur_premul = texture(u_bg_tex, v_uv);
        float bw = blur_premul.a;
        vec3 unpremul = clamp(blur_premul.rgb / max(bw, 0.015), 0.0, 1.0);
        vec3 blurred = mix(fg.rgb, unpremul, smoothstep(0.005, 0.04, bw));
        float blur_amt = shield_active ? 1.0 : clamp(u_blur_strength, 0.0, 1.0);
        bg = mix(fg.rgb, blurred, blur_amt);
    } else if (u_vb_mode == 2) {
        vec2 bg_uv = clamp(v_uv * u_bg_uv_scale + u_bg_uv_offset, vec2(0.0), vec2(1.0));
        bg = texture(u_bg_tex, bg_uv).rgb;
    }

    // 8-tap Color-Line Despill along hair/edge alpha band (matches DX11/GL desktop).
    vec3 fg_clean = fg.rgb;
    if (has_mask_on && final_alpha > 0.02 && final_alpha < 0.992) {
        float px_scale = max(1.0, (1.0 / max(u_texel_size.y, 1e-5)) / 720.0);
        vec2 fg_px = u_texel_size * px_scale;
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
            vec2 s_uv = clamp(v_uv + kDecontamOffs[i] * fg_px, vec2(0.0), vec2(1.0));
            vec4 sp = texture(u_pass2_tex, s_uv);
            s_ms[i] = sp.a;
            s_rgbs[i] = sp.rgb;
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
                vec3 f_unmix = clamp((fg.rgb - (1.0 - final_alpha) * b_mean) / max(final_alpha, 0.22), 0.0, 1.0);
                vec3 despill_target = mix(f_mean, f_unmix, smoothstep(0.15, 0.55, final_alpha));
                float decontam_mix = (1.0 - smoothstep(0.32, 0.96, final_alpha)) * 0.84;
                float fg_y = dot(fg.rgb, vec3(0.299, 0.587, 0.114));
                float fm_y = dot(f_mean, vec3(0.299, 0.587, 0.114));
                float bm_y = dot(b_mean, vec3(0.299, 0.587, 0.114));
                float backlit_rim = smoothstep(0.18, 0.38, bm_y - fm_y) *
                                    smoothstep(0.04, 0.16, fg_y - fm_y) *
                                    (1.0 - smoothstep(0.18, 0.42, fm_y));
                float rim_mix = max(decontam_mix, backlit_rim * (1.0 - smoothstep(0.88, 0.992, final_alpha)) * 0.78);
                vec3 clean_target = mix(despill_target, f_mean, backlit_rim * 0.75);
                fg_clean = mix(fg.rgb, clean_target, rim_mix);
            } else {
                float decontam_mix = (1.0 - smoothstep(0.25, 0.92, final_alpha)) * 0.72;
                fg_clean = mix(fg.rgb, f_mean, decontam_mix);
            }
        }
    }

    vec3 out_rgb = mix(bg, fg_clean, final_alpha);
    frag_color = vec4(out_rgb, 1.0);
}
)";

void CreateRenderTargetTexture(GLuint& tex, GLuint& fbo, uint32_t w, uint32_t h) noexcept {
    if (!tex) {
        glGenTextures(1, &tex);
    }
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(w), static_cast<GLsizei>(h),
                 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    if (!fbo) {
        glGenFramebuffers(1, &fbo);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
}

void DeleteRenderTarget(GLuint& tex, GLuint& fbo) noexcept {
    if (fbo) {
        glDeleteFramebuffers(1, &fbo);
        fbo = 0;
    }
    if (tex) {
        glDeleteTextures(1, &tex);
        tex = 0;
    }
}

void UploadRgbaTexture2D(GLuint& tex,
                         uint32_t& cached_w,
                         uint32_t& cached_h,
                         uint64_t& cached_rev,
                         const Gles3RgbaImageView& view,
                         std::vector<uint8_t>& scratch) noexcept {
    if (!view.IsValid()) {
        return;
    }
    if (tex != 0 && cached_rev != 0 && cached_rev == view.revision &&
        cached_w == view.width && cached_h == view.height) {
        return;
    }
    const bool realloc_storage = (tex == 0 || cached_w != view.width || cached_h != view.height);
    if (!tex) {
        glGenTextures(1, &tex);
    }
    glBindTexture(GL_TEXTURE_2D, tex);
    if (realloc_storage) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    const uint32_t packed_stride = view.width * 4u;
    const uint32_t stride = (view.stride_bytes == 0) ? packed_stride : view.stride_bytes;
    const uint8_t* src = view.data;
    bool set_row_len = false;
    if (stride != packed_stride) {
        if ((stride % 4u) == 0) {
            glPixelStorei(GL_UNPACK_ROW_LENGTH, static_cast<GLint>(stride / 4u));
            set_row_len = true;
        } else {
            scratch.resize(static_cast<size_t>(packed_stride) * view.height);
            for (uint32_t y = 0; y < view.height; ++y) {
                std::memcpy(scratch.data() + static_cast<size_t>(y) * packed_stride,
                            view.data + static_cast<size_t>(y) * stride,
                            packed_stride);
            }
            src = scratch.data();
        }
    }
    if (realloc_storage) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(view.width),
                     static_cast<GLsizei>(view.height), 0, GL_RGBA, GL_UNSIGNED_BYTE, src);
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(view.width),
                        static_cast<GLsizei>(view.height), GL_RGBA, GL_UNSIGNED_BYTE, src);
    }
    if (set_row_len) {
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    }
    cached_w = view.width;
    cached_h = view.height;
    cached_rev = view.revision;
}

void UploadCpuPlaneTexture2D(GLuint& tex,
                             uint32_t& cached_w,
                             uint32_t& cached_h,
                             GLenum& cached_ifmt,
                             const uint8_t* data,
                             uint32_t width,
                             uint32_t height,
                             uint32_t stride_bytes,
                             GLenum internal_fmt,
                             GLenum fmt,
                             uint32_t bpp,
                             std::vector<uint8_t>& scratch) noexcept {
    const bool realloc_storage =
        (tex == 0 || cached_w != width || cached_h != height || cached_ifmt != internal_fmt);
    if (!tex) {
        glGenTextures(1, &tex);
    }
    glBindTexture(GL_TEXTURE_2D, tex);
    if (realloc_storage) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    const uint32_t packed_stride = width * bpp;
    const uint32_t stride = (stride_bytes == 0) ? packed_stride : stride_bytes;
    const uint8_t* src = data;
    bool set_row_len = false;
    if (stride != packed_stride) {
        if ((stride % bpp) == 0) {
            glPixelStorei(GL_UNPACK_ROW_LENGTH, static_cast<GLint>(stride / bpp));
            set_row_len = true;
        } else {
            scratch.resize(static_cast<size_t>(packed_stride) * height);
            for (uint32_t y = 0; y < height; ++y) {
                std::memcpy(scratch.data() + static_cast<size_t>(y) * packed_stride,
                            data + static_cast<size_t>(y) * stride,
                            packed_stride);
            }
            src = scratch.data();
        }
    }
    if (realloc_storage) {
        glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(internal_fmt),
                     static_cast<GLsizei>(width), static_cast<GLsizei>(height),
                     0, fmt, GL_UNSIGNED_BYTE, src);
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
                        static_cast<GLsizei>(width), static_cast<GLsizei>(height),
                        fmt, GL_UNSIGNED_BYTE, src);
    }
    if (set_row_len) {
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    }
    cached_w = width;
    cached_h = height;
    cached_ifmt = internal_fmt;
}

inline uint8_t RgbToYLimited601(int r, int g, int b) noexcept {
    const int y = ((66 * r + 129 * g + 25 * b + 128) >> 8) + 16;
    return static_cast<uint8_t>(std::clamp(y, 0, 255));
}

inline void RgbToUvLimited601(int r, int g, int b, uint8_t& out_u, uint8_t& out_v) noexcept {
    const int u = ((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128;
    const int v = ((112 * r - 94 * g - 18 * b + 128) >> 8) + 128;
    out_u = static_cast<uint8_t>(std::clamp(u, 0, 255));
    out_v = static_cast<uint8_t>(std::clamp(v, 0, 255));
}

void ConvertRgbaToYuvPlanes(const uint8_t* rgba,
                            uint32_t width,
                            uint32_t height,
                            uint8_t* dst_y,
                            uint32_t dst_y_stride,
                            uint8_t* dst_u,
                            uint32_t dst_u_stride,
                            uint8_t* dst_v,
                            uint32_t dst_v_stride,
                            bool nv12_interleaved) noexcept {
    const uint32_t rgba_stride = width * 4u;
    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* srow = rgba + size_t{y} * rgba_stride;
        uint8_t* yrow = dst_y + size_t{y} * dst_y_stride;
        for (uint32_t x = 0; x < width; ++x) {
            const uint8_t* p = srow + size_t{x} * 4u;
            yrow[x] = RgbToYLimited601(p[0], p[1], p[2]);
        }
    }
    const uint32_t cw = (width + 1u) / 2u;
    const uint32_t ch = (height + 1u) / 2u;
    for (uint32_t cy = 0; cy < ch; ++cy) {
        const uint32_t y0 = cy * 2u;
        const uint32_t y1 = std::min(height - 1u, y0 + 1u);
        const uint8_t* r0 = rgba + size_t{y0} * rgba_stride;
        const uint8_t* r1 = rgba + size_t{y1} * rgba_stride;
        uint8_t* urow = dst_u + size_t{cy} * dst_u_stride;
        uint8_t* vrow = nv12_interleaved ? nullptr : (dst_v + size_t{cy} * dst_v_stride);
        for (uint32_t cx = 0; cx < cw; ++cx) {
            const uint32_t x0 = cx * 2u;
            const uint32_t x1 = std::min(width - 1u, x0 + 1u);
            const uint8_t* p00 = r0 + size_t{x0} * 4u;
            const uint8_t* p10 = r0 + size_t{x1} * 4u;
            const uint8_t* p01 = r1 + size_t{x0} * 4u;
            const uint8_t* p11 = r1 + size_t{x1} * 4u;
            const int r = (int{p00[0]} + int{p10[0]} + int{p01[0]} + int{p11[0]} + 2) >> 2;
            const int g = (int{p00[1]} + int{p10[1]} + int{p01[1]} + int{p11[1]} + 2) >> 2;
            const int b = (int{p00[2]} + int{p10[2]} + int{p01[2]} + int{p11[2]} + 2) >> 2;
            uint8_t u_val = 128u;
            uint8_t v_val = 128u;
            RgbToUvLimited601(r, g, b, u_val, v_val);
            if (nv12_interleaved) {
                urow[size_t{cx} * 2u + 0u] = u_val;
                urow[size_t{cx} * 2u + 1u] = v_val;
            } else {
                urow[cx] = u_val;
                vrow[cx] = v_val;
            }
        }
    }
}

uint32_t InferLutGridSize(const Gles3RgbaImageView& lut) noexcept {
    if (lut.width == 512u && lut.height == 512u) {
        return 64u;
    }
    if (lut.height >= 16u && lut.width == lut.height * lut.height) {
        return lut.height;
    }
    return 64u;
}

float ComputeFaceAreaScale(const FaceReshapeMeshOutput* mesh) noexcept {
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

} // namespace

struct Gles3EffectRenderer::Impl {
    // Bounded safe error summary (never exposes raw GPU driver info logs).
    char last_error_summary[kGlesErrorSummaryCapacity]{};

    // Programs
    GLuint oes_blit_prog = 0;
    GLint oes_blit_tex_loc = -1;

    GLuint cpu_yuv_decode_prog = 0;
    struct CpuYuvDecodeLocs {
        GLint plane0 = -1;
        GLint plane1 = -1;
        GLint plane2 = -1;
        GLint yuv_format = -1;
    } cpu_yuv_locs{};

    GLuint blit_2d_prog = 0;
    GLuint blit_oes_prog = 0;
    struct BlitLocs {
        GLint input_tex = -1;
        GLint uv_scale = -1;
        GLint rotation_mode = -1;
        GLint mirror_h = -1;
        GLint uv_max = -1;
    } blit_2d_locs{}, blit_oes_locs{};

    GLuint prepass_down_2d_prog = 0;
    GLuint prepass_down_oes_prog = 0;
    struct PrepassDownLocs {
        GLint input_tex = -1;
        GLint uv_scale = -1;
        GLint rotation_mode = -1;
        GLint mirror_h = -1;
        GLint texel_size = -1;
        GLint uv_max = -1;
    } prepass_down_2d_locs{}, prepass_down_oes_locs{};

    GLuint prepass_guided_prog = 0;
    GLint prepass_guided_src_loc = -1;
    GLint prepass_guided_params_loc = -1;

    GLuint pass1_2d_prog = 0;
    GLuint pass1_oes_prog = 0;
    struct Pass1Locs {
        GLint input_tex = -1;
        GLint lut_tex = -1;
        GLint skin_lowfreq_tex = -1;
        GLint semantic_mask_tex = -1;
        GLint uv_scale = -1;
        GLint rotation_mode = -1;
        GLint mirror_h = -1;
        GLint texel_size = -1;
        GLint uv_max = -1;
        GLint smooth = -1;
        GLint whiten = -1;
        GLint rosiness = -1;
        GLint sharpen = -1;
        GLint lut_strength = -1;
        GLint lut_grid_size = -1;
        GLint backlight = -1;
        GLint backlight_lift = -1;
        GLint under_eye_scale = -1;
        GLint teeth_whiten = -1;
        GLint eye_brighten = -1;
        GLint conf_fade = -1;
        GLint estimated_noise = -1;
        GLint face_area_scale = -1;
        GLint has_lut = -1;
        GLint has_lowfreq = -1;
        GLint has_semantic_mask = -1;
        GLint protect_count = -1;
        GLint protect_center_invr = -1;
        GLint protect_rot = -1;
    } pass1_2d_locs{}, pass1_oes_locs{};

    GLuint pass2_prog = 0;
    struct Pass2Locs {
        GLint pass1_tex = -1;
        GLint mask_tex = -1;
        GLint left_eye = -1;
        GLint right_eye = -1;
        GLint inv_aspect = -1;
        GLint has_mask = -1;
    } pass2_locs{};

    GLuint kawase_down_premul_prog = 0;
    GLint kawase_down_premul_tex_loc = -1;
    GLint kawase_down_premul_halfpixel_loc = -1;
    GLint kawase_down_premul_offset_loc = -1;
    GLint kawase_down_premul_has_mask_loc = -1;

    GLuint kawase_down_prog = 0;
    GLint kawase_down_tex_loc = -1;
    GLint kawase_down_halfpixel_loc = -1;
    GLint kawase_down_offset_loc = -1;

    GLuint kawase_up_prog = 0;
    GLint kawase_up_tex_loc = -1;
    GLint kawase_up_halfpixel_loc = -1;
    GLint kawase_up_offset_loc = -1;

    GLuint pass3_prog = 0;
    struct Pass3Locs {
        GLint pass2_tex = -1;
        GLint bg_tex = -1;
        GLint texel_size = -1;
        GLint bg_uv_scale = -1;
        GLint bg_uv_offset = -1;
        GLint edge_feather = -1;
        GLint blur_strength = -1;
        GLint vb_mode = -1;
        GLint has_mask = -1;
        GLint privacy_shield = -1;
    } pass3_locs{};

    // Geometry buffers
    GLuint quad_vao = 0;
    GLuint quad_vbo = 0;
    GLuint mesh_vao = 0;
    GLuint mesh_vbo = 0;
    GLuint mesh_ebo = 0;

    // 1x1 zeroed RGBA8 texture to safely bind unused sampler2D units (avoids OES/2D sampler collision)
    GLuint dummy_2d_tex = 0;

    // Bounded intermediate render targets (reused across frames)
    uint32_t target_w = 0;
    uint32_t target_h = 0;
    GLuint oes_blit_tex = 0;
    GLuint oes_blit_fbo = 0;
    GLuint skin_down_half_tex = 0;
    GLuint skin_down_half_fbo = 0;
    uint32_t skin_down_half_w = 0;
    uint32_t skin_down_half_h = 0;
    GLuint skin_lowfreq_tex = 0;
    GLuint skin_lowfreq_fbo = 0;
    uint32_t skin_lowfreq_w = 0;
    uint32_t skin_lowfreq_h = 0;
    GLuint pass1_tex = 0;
    GLuint pass1_fbo = 0;
    GLuint pass2_tex = 0;
    GLuint pass2_fbo = 0;
    GLuint pass2_pingpong_tex = 0;
    GLuint pass2_pingpong_fbo = 0;

    std::array<GLuint, kMaxKawaseLevels> kawase_tex{};
    std::array<GLuint, kMaxKawaseLevels> kawase_fbo{};
    std::array<uint32_t, kMaxKawaseLevels> kawase_w{};
    std::array<uint32_t, kMaxKawaseLevels> kawase_h{};

    // Mask + Temporal EMA state
    GLuint mask_tex = 0;
    uint32_t mask_w = 0;
    uint32_t mask_h = 0;
    uint64_t last_mask_rev = 0;
    std::vector<uint8_t> ema_mask; // Lazily allocated only while segmentation is active

    // Optional 256x144 RGBA8 Semantic Face Mask, Virtual BG and Hald CLUT textures
    GLuint semantic_mask_tex = 0;
    uint32_t semantic_mask_w = 0;
    uint32_t semantic_mask_h = 0;
    uint64_t semantic_mask_rev = 0;

    GLuint bg_tex = 0;
    uint32_t bg_w = 0;
    uint32_t bg_h = 0;
    uint64_t bg_rev = 0;

    GLuint lut_tex = 0;
    uint32_t lut_w = 0;
    uint32_t lut_h = 0;
    uint64_t lut_rev = 0;

    // Reusable CPU camera upload / decode / offscreen readback resources (lazily allocated)
    std::array<GLuint, 3> cpu_plane_tex{};
    std::array<uint32_t, 3> cpu_plane_w{};
    std::array<uint32_t, 3> cpu_plane_h{};
    std::array<GLenum, 3> cpu_plane_ifmt{};
    GLuint cpu_decoded_tex = 0;
    GLuint cpu_decoded_fbo = 0;
    uint32_t cpu_decoded_w = 0;
    uint32_t cpu_decoded_h = 0;
    GLuint cpu_out_tex = 0;
    GLuint cpu_out_fbo = 0;
    uint32_t cpu_out_w = 0;
    uint32_t cpu_out_h = 0;
    std::vector<uint8_t> cpu_readback_rgba;
    std::vector<uint8_t> cpu_out_yuv;

    // Dual-slot aspect-preserving non-blocking PBO async inference downsample ring (lazily allocated)
    GLuint infer_tex = 0;
    GLuint infer_fbo = 0;
    uint32_t infer_fbo_w = 0;
    uint32_t infer_fbo_h = 0;
    std::array<GLuint, kAsyncInferSlots> infer_pbos{};
    std::array<GLsync, kAsyncInferSlots> infer_pbo_fences{nullptr, nullptr};
    std::array<bool, kAsyncInferSlots> infer_pbo_pending{false, false};
    std::array<int64_t, kAsyncInferSlots> infer_pbo_timestamp_us{0, 0};
    std::array<uint32_t, kAsyncInferSlots> infer_pbo_rotation{0, 0};
    std::array<uint32_t, kAsyncInferSlots> infer_pbo_w{0, 0};
    std::array<uint32_t, kAsyncInferSlots> infer_pbo_h{0, 0};
    std::array<size_t, kAsyncInferSlots> infer_pbo_bytes{0, 0};
    uint32_t infer_write_slot = 0;
    int64_t last_input_timestamp_us = 0;

    std::vector<uint8_t> upload_scratch; // Lazily allocated only for odd-strided CPU uploads

    Gles3RendererStats stats{};

    static void QueryBlitLocs(GLuint prog, BlitLocs& l) noexcept {
        l.input_tex = glGetUniformLocation(prog, "u_input_tex");
        l.uv_scale = glGetUniformLocation(prog, "u_uv_scale");
        l.rotation_mode = glGetUniformLocation(prog, "u_rotation_mode");
        l.mirror_h = glGetUniformLocation(prog, "u_mirror_h");
        l.uv_max = glGetUniformLocation(prog, "u_uv_max");
    }

    static void QueryPrepassDownLocs(GLuint prog, PrepassDownLocs& l) noexcept {
        l.input_tex = glGetUniformLocation(prog, "u_input_tex");
        l.uv_scale = glGetUniformLocation(prog, "u_uv_scale");
        l.rotation_mode = glGetUniformLocation(prog, "u_rotation_mode");
        l.mirror_h = glGetUniformLocation(prog, "u_mirror_h");
        l.texel_size = glGetUniformLocation(prog, "u_texel_size");
        l.uv_max = glGetUniformLocation(prog, "u_uv_max");
    }

    static void QueryPass1Locs(GLuint prog, Pass1Locs& l) noexcept {
        l.input_tex = glGetUniformLocation(prog, "u_input_tex");
        l.lut_tex = glGetUniformLocation(prog, "u_lut_tex");
        l.skin_lowfreq_tex = glGetUniformLocation(prog, "u_skin_lowfreq_tex");
        l.semantic_mask_tex = glGetUniformLocation(prog, "u_semantic_mask_tex");
        l.uv_scale = glGetUniformLocation(prog, "u_uv_scale");
        l.rotation_mode = glGetUniformLocation(prog, "u_rotation_mode");
        l.mirror_h = glGetUniformLocation(prog, "u_mirror_h");
        l.texel_size = glGetUniformLocation(prog, "u_texel_size");
        l.uv_max = glGetUniformLocation(prog, "u_uv_max");
        l.smooth = glGetUniformLocation(prog, "u_smooth");
        l.whiten = glGetUniformLocation(prog, "u_whiten");
        l.rosiness = glGetUniformLocation(prog, "u_rosiness");
        l.sharpen = glGetUniformLocation(prog, "u_sharpen");
        l.lut_strength = glGetUniformLocation(prog, "u_lut_strength");
        l.lut_grid_size = glGetUniformLocation(prog, "u_lut_grid_size");
        l.backlight = glGetUniformLocation(prog, "u_backlight");
        l.backlight_lift = glGetUniformLocation(prog, "u_backlight_lift");
        l.under_eye_scale = glGetUniformLocation(prog, "u_under_eye_scale");
        l.teeth_whiten = glGetUniformLocation(prog, "u_teeth_whiten");
        l.eye_brighten = glGetUniformLocation(prog, "u_eye_brighten");
        l.conf_fade = glGetUniformLocation(prog, "u_conf_fade");
        l.estimated_noise = glGetUniformLocation(prog, "u_estimated_noise");
        l.face_area_scale = glGetUniformLocation(prog, "u_face_area_scale");
        l.has_lut = glGetUniformLocation(prog, "u_has_lut");
        l.has_lowfreq = glGetUniformLocation(prog, "u_has_lowfreq");
        l.has_semantic_mask = glGetUniformLocation(prog, "u_has_semantic_mask");
        l.protect_count = glGetUniformLocation(prog, "u_protect_count");
        l.protect_center_invr = glGetUniformLocation(prog, "u_protect_center_invr");
        l.protect_rot = glGetUniformLocation(prog, "u_protect_rot");
    }

    void UpdateMaskTexture(const Gles3SegmentationMaskView& mask, float temporal_alpha) noexcept {
        if (!mask.IsValid()) {
            return;
        }
        const uint32_t w = mask.width;
        const uint32_t h = mask.height;
        const uint32_t stride = (mask.stride_bytes == 0) ? w : mask.stride_bytes;
        const bool dims_changed = (mask_tex == 0 || mask_w != w || mask_h != h);
        const bool same_rev = (!dims_changed && mask.revision != 0 && mask.revision == last_mask_rev);
        if (same_rev) {
            return;
        }

        const size_t total = static_cast<size_t>(w) * h;
        const float alpha = std::clamp(temporal_alpha, 0.05f, 1.0f);
        const bool do_ema = (alpha < 0.99f && !dims_changed && ema_mask.size() == total);

        const uint8_t* upload_ptr = mask.data;
        bool use_row_length = false;
        if (do_ema || stride != w) {
            if (do_ema) {
                const float inv_alpha = 1.0f - alpha;
                for (uint32_t y = 0; y < h; ++y) {
                    const uint8_t* src_row = mask.data + static_cast<size_t>(y) * stride;
                    uint8_t* dst_row = ema_mask.data() + static_cast<size_t>(y) * w;
                    for (uint32_t x = 0; x < w; ++x) {
                        const float blended =
                            alpha * static_cast<float>(src_row[x]) +
                            inv_alpha * static_cast<float>(dst_row[x]);
                        dst_row[x] = static_cast<uint8_t>(std::clamp(blended + 0.5f, 0.0f, 255.0f));
                    }
                }
                upload_ptr = ema_mask.data();
            } else {
                if (alpha < 0.99f) {
                    ema_mask.resize(total);
                    for (uint32_t y = 0; y < h; ++y) {
                        std::memcpy(ema_mask.data() + static_cast<size_t>(y) * w,
                                    mask.data + static_cast<size_t>(y) * stride,
                                    w);
                    }
                    upload_ptr = ema_mask.data();
                } else {
                    glPixelStorei(GL_UNPACK_ROW_LENGTH, static_cast<GLint>(stride));
                    use_row_length = true;
                }
            }
        } else if (alpha < 0.99f) {
            ema_mask.resize(total);
            std::memcpy(ema_mask.data(), mask.data, total);
        }

        if (!mask_tex) {
            glGenTextures(1, &mask_tex);
        }
        glBindTexture(GL_TEXTURE_2D, mask_tex);
        if (dims_changed) {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        if (dims_changed) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, static_cast<GLsizei>(w), static_cast<GLsizei>(h),
                         0, GL_RED, GL_UNSIGNED_BYTE, upload_ptr);
        } else {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(w),
                            static_cast<GLsizei>(h), GL_RED, GL_UNSIGNED_BYTE, upload_ptr);
        }
        if (use_row_length) {
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        }
        mask_w = w;
        mask_h = h;
        last_mask_rev = mask.revision;
    }

    void ReleaseGlObjects() noexcept {
        if (oes_blit_prog) { glDeleteProgram(oes_blit_prog); oes_blit_prog = 0; }
        if (cpu_yuv_decode_prog) { glDeleteProgram(cpu_yuv_decode_prog); cpu_yuv_decode_prog = 0; }
        if (blit_2d_prog) { glDeleteProgram(blit_2d_prog); blit_2d_prog = 0; }
        if (blit_oes_prog) { glDeleteProgram(blit_oes_prog); blit_oes_prog = 0; }
        if (prepass_down_2d_prog) { glDeleteProgram(prepass_down_2d_prog); prepass_down_2d_prog = 0; }
        if (prepass_down_oes_prog) { glDeleteProgram(prepass_down_oes_prog); prepass_down_oes_prog = 0; }
        if (prepass_guided_prog) { glDeleteProgram(prepass_guided_prog); prepass_guided_prog = 0; }
        if (pass1_2d_prog) { glDeleteProgram(pass1_2d_prog); pass1_2d_prog = 0; }
        if (pass1_oes_prog) { glDeleteProgram(pass1_oes_prog); pass1_oes_prog = 0; }
        if (pass2_prog) { glDeleteProgram(pass2_prog); pass2_prog = 0; }
        if (kawase_down_premul_prog) { glDeleteProgram(kawase_down_premul_prog); kawase_down_premul_prog = 0; }
        if (kawase_down_prog) { glDeleteProgram(kawase_down_prog); kawase_down_prog = 0; }
        if (kawase_up_prog) { glDeleteProgram(kawase_up_prog); kawase_up_prog = 0; }
        if (pass3_prog) { glDeleteProgram(pass3_prog); pass3_prog = 0; }

        if (quad_vao) { glDeleteVertexArrays(1, &quad_vao); quad_vao = 0; }
        if (quad_vbo) { glDeleteBuffers(1, &quad_vbo); quad_vbo = 0; }
        if (mesh_vao) { glDeleteVertexArrays(1, &mesh_vao); mesh_vao = 0; }
        if (mesh_vbo) { glDeleteBuffers(1, &mesh_vbo); mesh_vbo = 0; }
        if (mesh_ebo) { glDeleteBuffers(1, &mesh_ebo); mesh_ebo = 0; }
        if (dummy_2d_tex) { glDeleteTextures(1, &dummy_2d_tex); dummy_2d_tex = 0; }

        DeleteRenderTarget(oes_blit_tex, oes_blit_fbo);
        DeleteRenderTarget(skin_down_half_tex, skin_down_half_fbo);
        skin_down_half_w = skin_down_half_h = 0;
        DeleteRenderTarget(skin_lowfreq_tex, skin_lowfreq_fbo);
        skin_lowfreq_w = skin_lowfreq_h = 0;
        DeleteRenderTarget(pass1_tex, pass1_fbo);
        DeleteRenderTarget(pass2_tex, pass2_fbo);
        DeleteRenderTarget(pass2_pingpong_tex, pass2_pingpong_fbo);
        for (uint32_t i = 0; i < kMaxKawaseLevels; ++i) {
            DeleteRenderTarget(kawase_tex[i], kawase_fbo[i]);
            kawase_w[i] = 0;
            kawase_h[i] = 0;
        }
        target_w = 0;
        target_h = 0;

        DeleteRenderTarget(cpu_decoded_tex, cpu_decoded_fbo);
        cpu_decoded_w = cpu_decoded_h = 0;
        DeleteRenderTarget(cpu_out_tex, cpu_out_fbo);
        cpu_out_w = cpu_out_h = 0;
        for (uint32_t i = 0; i < 3u; ++i) {
            if (cpu_plane_tex[i]) {
                glDeleteTextures(1, &cpu_plane_tex[i]);
                cpu_plane_tex[i] = 0;
            }
            cpu_plane_w[i] = 0;
            cpu_plane_h[i] = 0;
            cpu_plane_ifmt[i] = 0;
        }

        DeleteRenderTarget(infer_tex, infer_fbo);
        infer_fbo_w = 0;
        infer_fbo_h = 0;
        for (uint32_t i = 0; i < kAsyncInferSlots; ++i) {
            if (infer_pbo_fences[i]) {
                glDeleteSync(infer_pbo_fences[i]);
                infer_pbo_fences[i] = nullptr;
            }
            if (infer_pbos[i]) {
                glDeleteBuffers(1, &infer_pbos[i]);
                infer_pbos[i] = 0;
            }
            infer_pbo_pending[i] = false;
            infer_pbo_timestamp_us[i] = 0;
            infer_pbo_rotation[i] = 0;
            infer_pbo_w[i] = 0;
            infer_pbo_h[i] = 0;
            infer_pbo_bytes[i] = 0;
        }
        infer_write_slot = 0;

        if (mask_tex) { glDeleteTextures(1, &mask_tex); mask_tex = 0; }
        if (semantic_mask_tex) { glDeleteTextures(1, &semantic_mask_tex); semantic_mask_tex = 0; }
        if (bg_tex) { glDeleteTextures(1, &bg_tex); bg_tex = 0; }
        if (lut_tex) { glDeleteTextures(1, &lut_tex); lut_tex = 0; }
        mask_w = mask_h = 0;
        semantic_mask_w = semantic_mask_h = 0;
        bg_w = bg_h = 0;
        lut_w = lut_h = 0;
        last_mask_rev = semantic_mask_rev = bg_rev = lut_rev = 0;
    }

    void ReleaseCpuScratch() noexcept {
        std::vector<uint8_t>{}.swap(ema_mask);
        std::vector<uint8_t>{}.swap(upload_scratch);
        std::vector<uint8_t>{}.swap(cpu_readback_rgba);
        std::vector<uint8_t>{}.swap(cpu_out_yuv);
    }
};

std::unique_ptr<Gles3EffectRenderer> Gles3EffectRenderer::Create(
    const Gles3RendererOptions& options) {
    auto renderer = std::unique_ptr<Gles3EffectRenderer>(new Gles3EffectRenderer());
    if (!renderer->Initialize(options)) {
        return nullptr;
    }
    return renderer;
}

Gles3EffectRenderer::~Gles3EffectRenderer() {
    ReleaseResources();
    if (owns_context_ && display_ != EGL_NO_DISPLAY) {
        if (eglGetCurrentContext() == context_) {
            eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        }
        if (context_ != EGL_NO_CONTEXT) {
            eglDestroyContext(display_, context_);
        }
    }
    if (owns_surface_ && display_ != EGL_NO_DISPLAY && surface_ != EGL_NO_SURFACE) {
        eglDestroySurface(display_, surface_);
    }
    // Never call eglTerminate() on EGL_DEFAULT_DISPLAY (shared process-wide with UI/surfaceflinger/Rosen).
    context_ = EGL_NO_CONTEXT;
    surface_ = EGL_NO_SURFACE;
    display_ = EGL_NO_DISPLAY;
}

bool Gles3EffectRenderer::IsValid() const noexcept {
    return display_ != EGL_NO_DISPLAY && context_ != EGL_NO_CONTEXT &&
           bridge_ != nullptr && impl_ != nullptr && impl_->pass2_prog != 0 &&
           impl_->pass3_prog != 0;
}

bool Gles3EffectRenderer::Initialize(const Gles3RendererOptions& options) {
    max_pool_slots_ = std::clamp(options.max_pool_slots, 1u, kGles3MaxPoolSlots);
    restore_prev_context_ = options.restore_previous_egl_context;

    char init_error[kGlesErrorSummaryCapacity]{};
    if (options.use_current_egl_context) {
        display_ = (options.external_display != EGL_NO_DISPLAY)
                       ? options.external_display
                       : eglGetCurrentDisplay();
        context_ = eglGetCurrentContext();
        surface_ = eglGetCurrentSurface(EGL_DRAW);
        if (display_ == EGL_NO_DISPLAY || context_ == EGL_NO_CONTEXT) {
            FormatSafeGlesError(init_error, sizeof(init_error), "egl_current_context",
                                "adopt", static_cast<unsigned>(eglGetError()));
            return false;
        }
        owns_context_ = false;
        owns_surface_ = false;
    } else {
        display_ = (options.external_display != EGL_NO_DISPLAY)
                       ? options.external_display
                       : eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (display_ == EGL_NO_DISPLAY) {
            FormatSafeGlesError(init_error, sizeof(init_error), "egl_get_display",
                                "default", static_cast<unsigned>(eglGetError()));
            return false;
        }
        if (!eglInitialize(display_, nullptr, nullptr)) {
            FormatSafeGlesError(init_error, sizeof(init_error), "egl_initialize",
                                "display", static_cast<unsigned>(eglGetError()));
            return false;
        }

        const char* egl_exts = eglQueryString(display_, EGL_EXTENSIONS);
        const bool has_surfaceless = HasExtensionToken(egl_exts, "EGL_KHR_surfaceless_context");

        EGLConfig cfg = nullptr;
        EGLint num_cfg = 0;
        const EGLint es3_attrs[] = {
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
            EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
            EGL_RED_SIZE, 8,
            EGL_GREEN_SIZE, 8,
            EGL_BLUE_SIZE, 8,
            EGL_ALPHA_SIZE, 8,
            EGL_NONE,
        };
        if (!eglChooseConfig(display_, es3_attrs, &cfg, 1, &num_cfg) || num_cfg <= 0) {
            const EGLint es2_attrs[] = {
                EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
                EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                EGL_RED_SIZE, 8,
                EGL_GREEN_SIZE, 8,
                EGL_BLUE_SIZE, 8,
                EGL_ALPHA_SIZE, 8,
                EGL_NONE,
            };
            if (!eglChooseConfig(display_, es2_attrs, &cfg, 1, &num_cfg) || num_cfg <= 0) {
                FormatSafeGlesError(init_error, sizeof(init_error), "egl_choose_config",
                                    "es3_es2", static_cast<unsigned>(eglGetError()));
                return false;
            }
        }

        const EGLint ctx_attrs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        context_ = eglCreateContext(display_, cfg, EGL_NO_CONTEXT, ctx_attrs);
        if (context_ == EGL_NO_CONTEXT) {
            FormatSafeGlesError(init_error, sizeof(init_error), "egl_create_context",
                                "es3", static_cast<unsigned>(eglGetError()));
            return false;
        }
        owns_context_ = true;

        if (!has_surfaceless) {
            const EGLint pb_attrs[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
            surface_ = eglCreatePbufferSurface(display_, cfg, pb_attrs);
            if (surface_ == EGL_NO_SURFACE) {
                FormatSafeGlesError(init_error, sizeof(init_error), "egl_create_pbuffer",
                                    "1x1", static_cast<unsigned>(eglGetError()));
                return false;
            }
            owns_surface_ = true;
        }
    }

    ScopedEglContext ctx_guard(display_, surface_, context_, owns_context_, restore_prev_context_);
    if (!ctx_guard.valid()) {
        FormatSafeGlesError(init_error, sizeof(init_error), "egl_make_current",
                            "init", static_cast<unsigned>(eglGetError()));
        return false;
    }

    const char* gl_exts = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
    supports_external_essl3_ = HasExtensionToken(gl_exts, "GL_OES_EGL_image_external_essl3");

    bridge_ = CreatePlatformGles3SurfaceBridge(display_);
    if (!bridge_) {
        FormatSafeGlesError(init_error, sizeof(init_error), "surface_bridge",
                            "null", 0u);
        return false;
    }

    impl_ = std::make_unique<Impl>();
    impl_->stats.max_pool_slots = max_pool_slots_;
    const bool shaders_ok = EnsureShaders();
    if (!shaders_ok && impl_->last_error_summary[0] == '\0') {
        FormatSafeGlesError(impl_->last_error_summary, sizeof(impl_->last_error_summary),
                            "ensure_shaders", "pipeline", static_cast<unsigned>(glGetError()));
    }
    return shaders_ok;
}

bool Gles3EffectRenderer::EnsureShaders() {
    if (!impl_) {
        return false;
    }
    if (impl_->pass2_prog != 0) {
        return true;
    }

    char* err_buf = impl_->last_error_summary;
    const size_t err_cap = sizeof(impl_->last_error_summary);
    err_buf[0] = '\0';

    if (supports_external_essl3_) {
        char oes_err[kGlesErrorSummaryCapacity]{};
        const std::string fs_oes = BuildPass1FragmentShader300(true);
        const std::string pre_oes = BuildPrepassDownFragmentShader300(true);
        const std::string blit_oes = BuildBlitInputFragmentShader300(true);
        impl_->pass1_oes_prog = LinkProgram(kPass1Vs300, fs_oes.c_str(), "pass1_oes", oes_err, sizeof(oes_err));
        impl_->prepass_down_oes_prog = LinkProgram(kPass1Vs300, pre_oes.c_str(), "prepass_down_oes", oes_err, sizeof(oes_err));
        impl_->blit_oes_prog = LinkProgram(kPass1Vs300, blit_oes.c_str(), "blit_oes", oes_err, sizeof(oes_err));
        if (impl_->pass1_oes_prog && impl_->prepass_down_oes_prog && impl_->blit_oes_prog) {
            Impl::QueryPass1Locs(impl_->pass1_oes_prog, impl_->pass1_oes_locs);
            Impl::QueryPrepassDownLocs(impl_->prepass_down_oes_prog, impl_->prepass_down_oes_locs);
            Impl::QueryBlitLocs(impl_->blit_oes_prog, impl_->blit_oes_locs);
        } else {
            if (impl_->pass1_oes_prog) { glDeleteProgram(impl_->pass1_oes_prog); impl_->pass1_oes_prog = 0; }
            if (impl_->prepass_down_oes_prog) { glDeleteProgram(impl_->prepass_down_oes_prog); impl_->prepass_down_oes_prog = 0; }
            if (impl_->blit_oes_prog) { glDeleteProgram(impl_->blit_oes_prog); impl_->blit_oes_prog = 0; }
            supports_external_essl3_ = false;
        }
    }

    const std::string fs_2d = BuildPass1FragmentShader300(false);
    impl_->pass1_2d_prog = LinkProgram(kPass1Vs300, fs_2d.c_str(), "pass1_2d", err_buf, err_cap);
    if (!impl_->pass1_2d_prog) {
        return false;
    }
    Impl::QueryPass1Locs(impl_->pass1_2d_prog, impl_->pass1_2d_locs);

    const std::string pre_2d = BuildPrepassDownFragmentShader300(false);
    impl_->prepass_down_2d_prog = LinkProgram(kPass1Vs300, pre_2d.c_str(), "prepass_down_2d", err_buf, err_cap);
    if (!impl_->prepass_down_2d_prog) {
        return false;
    }
    Impl::QueryPrepassDownLocs(impl_->prepass_down_2d_prog, impl_->prepass_down_2d_locs);

    impl_->prepass_guided_prog = LinkProgram(kFullscreenQuadVs300, kPrepassSkinGuidedFs300, "prepass_guided", err_buf, err_cap);
    if (!impl_->prepass_guided_prog) {
        return false;
    }
    impl_->prepass_guided_src_loc = glGetUniformLocation(impl_->prepass_guided_prog, "u_src_tex");
    impl_->prepass_guided_params_loc = glGetUniformLocation(impl_->prepass_guided_prog, "u_params");

    const std::string blit_2d = BuildBlitInputFragmentShader300(false);
    impl_->blit_2d_prog = LinkProgram(kPass1Vs300, blit_2d.c_str(), "blit_2d", err_buf, err_cap);
    if (!impl_->blit_2d_prog) {
        return false;
    }
    Impl::QueryBlitLocs(impl_->blit_2d_prog, impl_->blit_2d_locs);

    impl_->cpu_yuv_decode_prog = LinkProgram(kFullscreenQuadVs300, kCpuYuvDecodeFs300, "cpu_yuv_decode", err_buf, err_cap);
    if (!impl_->cpu_yuv_decode_prog) {
        return false;
    }
    impl_->cpu_yuv_locs.plane0 = glGetUniformLocation(impl_->cpu_yuv_decode_prog, "u_plane0");
    impl_->cpu_yuv_locs.plane1 = glGetUniformLocation(impl_->cpu_yuv_decode_prog, "u_plane1");
    impl_->cpu_yuv_locs.plane2 = glGetUniformLocation(impl_->cpu_yuv_decode_prog, "u_plane2");
    impl_->cpu_yuv_locs.yuv_format = glGetUniformLocation(impl_->cpu_yuv_decode_prog, "u_yuv_format");

    if (!supports_external_essl3_) {
        char oes100_err[kGlesErrorSummaryCapacity]{};
        impl_->oes_blit_prog = LinkProgram(kOesBlitVs100, kOesBlitFs100, "oes_blit_100", oes100_err, sizeof(oes100_err));
        if (impl_->oes_blit_prog) {
            impl_->oes_blit_tex_loc = glGetUniformLocation(impl_->oes_blit_prog, "u_tex");
        }
    }

    impl_->pass2_prog = LinkProgram(kPass2Vs300, kPass2Fs300, "pass2", err_buf, err_cap);
    if (!impl_->pass2_prog) {
        return false;
    }
    impl_->pass2_locs.pass1_tex = glGetUniformLocation(impl_->pass2_prog, "u_pass1_tex");
    impl_->pass2_locs.mask_tex = glGetUniformLocation(impl_->pass2_prog, "u_mask_tex");
    impl_->pass2_locs.left_eye = glGetUniformLocation(impl_->pass2_prog, "u_left_eye");
    impl_->pass2_locs.right_eye = glGetUniformLocation(impl_->pass2_prog, "u_right_eye");
    impl_->pass2_locs.inv_aspect = glGetUniformLocation(impl_->pass2_prog, "u_inv_aspect");
    impl_->pass2_locs.has_mask = glGetUniformLocation(impl_->pass2_prog, "u_has_mask");

    impl_->kawase_down_premul_prog = LinkProgram(kFullscreenQuadVs300, kKawaseDownBgPremulFs300, "kawase_down_premul", err_buf, err_cap);
    impl_->kawase_down_prog = LinkProgram(kFullscreenQuadVs300, kKawaseDownFs300, "kawase_down", err_buf, err_cap);
    impl_->kawase_up_prog = LinkProgram(kFullscreenQuadVs300, kKawaseUpFs300, "kawase_up", err_buf, err_cap);
    if (!impl_->kawase_down_premul_prog || !impl_->kawase_down_prog || !impl_->kawase_up_prog) {
        return false;
    }
    impl_->kawase_down_premul_tex_loc = glGetUniformLocation(impl_->kawase_down_premul_prog, "u_tex");
    impl_->kawase_down_premul_halfpixel_loc = glGetUniformLocation(impl_->kawase_down_premul_prog, "u_halfpixel");
    impl_->kawase_down_premul_offset_loc = glGetUniformLocation(impl_->kawase_down_premul_prog, "u_offset");
    impl_->kawase_down_premul_has_mask_loc = glGetUniformLocation(impl_->kawase_down_premul_prog, "u_has_mask");
    impl_->kawase_down_tex_loc = glGetUniformLocation(impl_->kawase_down_prog, "u_tex");
    impl_->kawase_down_halfpixel_loc = glGetUniformLocation(impl_->kawase_down_prog, "u_halfpixel");
    impl_->kawase_down_offset_loc = glGetUniformLocation(impl_->kawase_down_prog, "u_offset");
    impl_->kawase_up_tex_loc = glGetUniformLocation(impl_->kawase_up_prog, "u_tex");
    impl_->kawase_up_halfpixel_loc = glGetUniformLocation(impl_->kawase_up_prog, "u_halfpixel");
    impl_->kawase_up_offset_loc = glGetUniformLocation(impl_->kawase_up_prog, "u_offset");

    impl_->pass3_prog = LinkProgram(kFullscreenQuadVs300, kPass3CompositeFs300, "pass3", err_buf, err_cap);
    if (!impl_->pass3_prog) {
        return false;
    }
    impl_->pass3_locs.pass2_tex = glGetUniformLocation(impl_->pass3_prog, "u_pass2_tex");
    impl_->pass3_locs.bg_tex = glGetUniformLocation(impl_->pass3_prog, "u_bg_tex");
    impl_->pass3_locs.texel_size = glGetUniformLocation(impl_->pass3_prog, "u_texel_size");
    impl_->pass3_locs.bg_uv_scale = glGetUniformLocation(impl_->pass3_prog, "u_bg_uv_scale");
    impl_->pass3_locs.bg_uv_offset = glGetUniformLocation(impl_->pass3_prog, "u_bg_uv_offset");
    impl_->pass3_locs.edge_feather = glGetUniformLocation(impl_->pass3_prog, "u_edge_feather");
    impl_->pass3_locs.blur_strength = glGetUniformLocation(impl_->pass3_prog, "u_blur_strength");
    impl_->pass3_locs.vb_mode = glGetUniformLocation(impl_->pass3_prog, "u_vb_mode");
    impl_->pass3_locs.has_mask = glGetUniformLocation(impl_->pass3_prog, "u_has_mask");
    impl_->pass3_locs.privacy_shield = glGetUniformLocation(impl_->pass3_prog, "u_privacy_shield");

    // 1x1 zeroed dummy 2D texture for unbound optional sampler2D slots
    static constexpr uint8_t kZeroPixel[4] = {0, 0, 0, 0};
    glGenTextures(1, &impl_->dummy_2d_tex);
    glBindTexture(GL_TEXTURE_2D, impl_->dummy_2d_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, kZeroPixel);

    // Static fullscreen quad VAO/VBO (NDC xy + UV [0, 1])
    static constexpr float kQuadVerts[] = {
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, 1.0f, 0.0f,
        -1.0f,  1.0f, 0.0f, 1.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
    };
    glGenVertexArrays(1, &impl_->quad_vao);
    glGenBuffers(1, &impl_->quad_vbo);
    glBindVertexArray(impl_->quad_vao);
    glBindBuffer(GL_ARRAY_BUFFER, impl_->quad_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kQuadVerts), kQuadVerts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                          reinterpret_cast<const void*>(2 * sizeof(float)));

    // 264-triangle facial reshape mesh VAO/VBO/EBO (indices uploaded once as compile-time constant)
    const auto& indices = FaceReshapeMeshSolver::TriangleIndices();
    glGenVertexArrays(1, &impl_->mesh_vao);
    glGenBuffers(1, &impl_->mesh_vbo);
    glGenBuffers(1, &impl_->mesh_ebo);
    glBindVertexArray(impl_->mesh_vao);
    glBindBuffer(GL_ARRAY_BUFFER, impl_->mesh_vbo);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(kReshapeMeshVertexCount * sizeof(ReshapeMeshVertex)),
                 nullptr,
                 GL_STREAM_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, impl_->mesh_ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(indices.size() * sizeof(uint16_t)),
                 indices.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(ReshapeMeshVertex), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(ReshapeMeshVertex),
                          reinterpret_cast<const void*>(2 * sizeof(float)));
    glBindVertexArray(0);

    return glGetError() == GL_NO_ERROR;
}

bool Gles3EffectRenderer::EnsurePassTargets(
    uint32_t width,
    uint32_t height,
    bool need_kawase,
    bool need_pingpong,
    bool need_lowfreq) {
    if (!impl_ || width == 0 || height == 0) {
        return false;
    }
    const bool size_changed = (impl_->target_w != width || impl_->target_h != height);
    if (size_changed) {
        CreateRenderTargetTexture(impl_->pass1_tex, impl_->pass1_fbo, width, height);
        CreateRenderTargetTexture(impl_->pass2_tex, impl_->pass2_fbo, width, height);
        DeleteRenderTarget(impl_->oes_blit_tex, impl_->oes_blit_fbo);
        DeleteRenderTarget(impl_->skin_down_half_tex, impl_->skin_down_half_fbo);
        impl_->skin_down_half_w = 0;
        impl_->skin_down_half_h = 0;
        DeleteRenderTarget(impl_->skin_lowfreq_tex, impl_->skin_lowfreq_fbo);
        impl_->skin_lowfreq_w = 0;
        impl_->skin_lowfreq_h = 0;
        DeleteRenderTarget(impl_->pass2_pingpong_tex, impl_->pass2_pingpong_fbo);
        for (uint32_t i = 0; i < kMaxKawaseLevels; ++i) {
            DeleteRenderTarget(impl_->kawase_tex[i], impl_->kawase_fbo[i]);
            impl_->kawase_w[i] = 0;
            impl_->kawase_h[i] = 0;
        }
        impl_->target_w = width;
        impl_->target_h = height;
    }

    if (need_lowfreq && impl_->skin_down_half_fbo == 0) {
        const uint32_t w2 = std::max(1u, width / 2u);
        const uint32_t h2 = std::max(1u, height / 2u);
        CreateRenderTargetTexture(impl_->skin_down_half_tex, impl_->skin_down_half_fbo, w2, h2);
        impl_->skin_down_half_w = w2;
        impl_->skin_down_half_h = h2;
    }
    if (need_lowfreq && impl_->skin_lowfreq_fbo == 0) {
        const uint32_t lw = std::max(1u, width / 4u);
        const uint32_t lh = std::max(1u, height / 4u);
        CreateRenderTargetTexture(impl_->skin_lowfreq_tex, impl_->skin_lowfreq_fbo, lw, lh);
        impl_->skin_lowfreq_w = lw;
        impl_->skin_lowfreq_h = lh;
    }

    if (need_pingpong && impl_->pass2_pingpong_fbo == 0) {
        CreateRenderTargetTexture(impl_->pass2_pingpong_tex, impl_->pass2_pingpong_fbo, width, height);
    }

    if (need_kawase && impl_->kawase_fbo[0] == 0) {
        uint32_t kw = width;
        uint32_t kh = height;
        for (uint32_t i = 0; i < kMaxKawaseLevels; ++i) {
            kw = std::max(1u, kw / 2u);
            kh = std::max(1u, kh / 2u);
            impl_->kawase_w[i] = kw;
            impl_->kawase_h[i] = kh;
            CreateRenderTargetTexture(impl_->kawase_tex[i], impl_->kawase_fbo[i], kw, kh);
        }
    }
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

bool Gles3EffectRenderer::UploadCpuFrameToRgbaTexture(
    const cohavora_video_cpu_frame_v1& in_frame,
    GLuint& out_tex) {
    out_tex = 0;
    if (!impl_ || in_frame.width < 2u || in_frame.height < 2u) {
        return false;
    }

    const uint32_t w = in_frame.width;
    const uint32_t h = in_frame.height;
    const uint32_t cw = (w + 1u) / 2u;
    const uint32_t ch = (h + 1u) / 2u;

    if (in_frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA) {
        if (in_frame.plane_count < 1u || !in_frame.planes[0].data ||
            in_frame.planes[0].stride_bytes < w * 4u) {
            return false;
        }
        UploadCpuPlaneTexture2D(
            impl_->cpu_plane_tex[0], impl_->cpu_plane_w[0], impl_->cpu_plane_h[0], impl_->cpu_plane_ifmt[0],
            in_frame.planes[0].data, w, h, in_frame.planes[0].stride_bytes,
            GL_RGBA8, GL_RGBA, 4u, impl_->upload_scratch);
        out_tex = impl_->cpu_plane_tex[0];
        return out_tex != 0;
    }

    int yuv_fmt = 0;
    if (in_frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12) {
        if (in_frame.plane_count < 2u ||
            !in_frame.planes[0].data || !in_frame.planes[1].data ||
            in_frame.planes[0].stride_bytes < w ||
            in_frame.planes[1].stride_bytes < cw * 2u) {
            return false;
        }
        UploadCpuPlaneTexture2D(
            impl_->cpu_plane_tex[0], impl_->cpu_plane_w[0], impl_->cpu_plane_h[0], impl_->cpu_plane_ifmt[0],
            in_frame.planes[0].data, w, h, in_frame.planes[0].stride_bytes,
            GL_R8, GL_RED, 1u, impl_->upload_scratch);
        UploadCpuPlaneTexture2D(
            impl_->cpu_plane_tex[1], impl_->cpu_plane_w[1], impl_->cpu_plane_h[1], impl_->cpu_plane_ifmt[1],
            in_frame.planes[1].data, cw, ch, in_frame.planes[1].stride_bytes,
            GL_RG8, GL_RG, 2u, impl_->upload_scratch);
        yuv_fmt = 1;
    } else if (in_frame.format_cap == COHAVORA_VIDEO_EFFECT_CAP_CPU_I420) {
        if (in_frame.plane_count < 3u ||
            !in_frame.planes[0].data || !in_frame.planes[1].data || !in_frame.planes[2].data ||
            in_frame.planes[0].stride_bytes < w ||
            in_frame.planes[1].stride_bytes < cw ||
            in_frame.planes[2].stride_bytes < cw) {
            return false;
        }
        UploadCpuPlaneTexture2D(
            impl_->cpu_plane_tex[0], impl_->cpu_plane_w[0], impl_->cpu_plane_h[0], impl_->cpu_plane_ifmt[0],
            in_frame.planes[0].data, w, h, in_frame.planes[0].stride_bytes,
            GL_R8, GL_RED, 1u, impl_->upload_scratch);
        UploadCpuPlaneTexture2D(
            impl_->cpu_plane_tex[1], impl_->cpu_plane_w[1], impl_->cpu_plane_h[1], impl_->cpu_plane_ifmt[1],
            in_frame.planes[1].data, cw, ch, in_frame.planes[1].stride_bytes,
            GL_R8, GL_RED, 1u, impl_->upload_scratch);
        UploadCpuPlaneTexture2D(
            impl_->cpu_plane_tex[2], impl_->cpu_plane_w[2], impl_->cpu_plane_h[2], impl_->cpu_plane_ifmt[2],
            in_frame.planes[2].data, cw, ch, in_frame.planes[2].stride_bytes,
            GL_R8, GL_RED, 1u, impl_->upload_scratch);
        yuv_fmt = 2;
    } else {
        return false;
    }

    if (impl_->cpu_decoded_fbo == 0 || impl_->cpu_decoded_w != w || impl_->cpu_decoded_h != h) {
        CreateRenderTargetTexture(impl_->cpu_decoded_tex, impl_->cpu_decoded_fbo, w, h);
        impl_->cpu_decoded_w = w;
        impl_->cpu_decoded_h = h;
    }

    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);

    glBindFramebuffer(GL_FRAMEBUFFER, impl_->cpu_decoded_fbo);
    glViewport(0, 0, static_cast<GLsizei>(w), static_cast<GLsizei>(h));
    glUseProgram(impl_->cpu_yuv_decode_prog);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, impl_->cpu_plane_tex[0]);
    glUniform1i(impl_->cpu_yuv_locs.plane0, 0);

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, impl_->cpu_plane_tex[1]);
    glUniform1i(impl_->cpu_yuv_locs.plane1, 1);

    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, (yuv_fmt == 2) ? impl_->cpu_plane_tex[2] : impl_->cpu_plane_tex[0]);
    glUniform1i(impl_->cpu_yuv_locs.plane2, 2);

    glUniform1i(impl_->cpu_yuv_locs.yuv_format, yuv_fmt);

    glBindVertexArray(impl_->quad_vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindVertexArray(0);

    out_tex = impl_->cpu_decoded_tex;
    return out_tex != 0;
}

bool Gles3EffectRenderer::ProcessNativeFrame(
    const lk_native_frame_descriptor& in_frame,
    const Gles3RenderParams& params,
    lk_native_frame_descriptor* out_frame,
    Gles3RenderDiagnostics* out_diag) {
    if (!IsValid() || !out_frame || in_frame.width == 0 || in_frame.height == 0) {
        return false;
    }
    ScopedEglContext ctx_guard(display_, surface_, context_, owns_context_, restore_prev_context_);
    if (!ctx_guard.valid()) {
        return false;
    }

    const uint64_t t_start = NowMicros();
    SavedGlState saved{};
    if (!owns_context_) {
        saved.Save();
    }

    Gles3ImportedTexture imported{};
    if (!bridge_->ImportInputFrame(in_frame, imported) || imported.texture_id == 0) {
        saved.Restore();
        return false;
    }

    const uint32_t norm_rot = (in_frame.rotation_degrees % 360u);
    const bool swap_wh = params.apply_input_rotation && (norm_rot == 90u || norm_rot == 270u);
    const uint32_t dst_w = swap_wh ? in_frame.height : in_frame.width;
    const uint32_t dst_h = swap_wh ? in_frame.width : in_frame.height;

    Gles3OutputRenderTarget target{};
    if (!bridge_->AcquireOutputTarget(dst_w, dst_h, max_pool_slots_, target)) {
        ++impl_->stats.pool_exhausted_count;
        saved.Restore();
        return false;
    }

    impl_->last_input_timestamp_us = in_frame.timestamp_us;
    const bool ok = ExecutePipelineToFbo(
        imported.texture_id,
        imported.target,
        in_frame.width,
        in_frame.height,
        dst_w,
        dst_h,
        imported.uv_scale_x,
        imported.uv_scale_y,
        params.apply_input_rotation ? norm_rot : 0u,
        target.fbo,
        params,
        out_diag);

    if (!ok) {
        bridge_->CancelOutputTarget(target);
        saved.Restore();
        return false;
    }

    if (!bridge_->FinalizeOutputTarget(target, in_frame, params.apply_input_rotation, out_frame)) {
        bridge_->CancelOutputTarget(target);
        saved.Restore();
        return false;
    }

    saved.Restore();

    ++impl_->stats.frames_rendered;
    ++impl_->stats.zero_copy_frames;
    if (out_diag) {
        out_diag->total_us = NowMicros() - t_start;
        out_diag->used_zero_copy_input = true;
        out_diag->used_zero_copy_output = true;
    }
    return true;
}

bool Gles3EffectRenderer::ProcessCpuToNative(
    const cohavora_video_cpu_frame_v1& in_frame,
    const Gles3RenderParams& params,
    lk_native_frame_descriptor* out_frame,
    Gles3RenderDiagnostics* out_diag) {
    if (!IsValid() || !out_frame || in_frame.width < 2u || in_frame.height < 2u) {
        return false;
    }
    ScopedEglContext ctx_guard(display_, surface_, context_, owns_context_, restore_prev_context_);
    if (!ctx_guard.valid()) {
        return false;
    }

    const uint64_t t_start = NowMicros();
    SavedGlState saved{};
    if (!owns_context_) {
        saved.Save();
    }

    GLuint src_tex = 0;
    if (!UploadCpuFrameToRgbaTexture(in_frame, src_tex)) {
        saved.Restore();
        return false;
    }

    const uint32_t norm_rot = (in_frame.rotation_degrees % 360u);
    const bool swap_wh = params.apply_input_rotation && (norm_rot == 90u || norm_rot == 270u);
    const uint32_t dst_w = swap_wh ? in_frame.height : in_frame.width;
    const uint32_t dst_h = swap_wh ? in_frame.width : in_frame.height;

    Gles3OutputRenderTarget target{};
    if (!bridge_->AcquireOutputTarget(dst_w, dst_h, max_pool_slots_, target)) {
        ++impl_->stats.pool_exhausted_count;
        saved.Restore();
        return false;
    }

    impl_->last_input_timestamp_us = in_frame.timestamp_us;
    const bool ok = ExecutePipelineToFbo(
        src_tex,
        GL_TEXTURE_2D,
        in_frame.width,
        in_frame.height,
        dst_w,
        dst_h,
        1.0f,
        1.0f,
        params.apply_input_rotation ? norm_rot : 0u,
        target.fbo,
        params,
        out_diag);

    if (!ok) {
        bridge_->CancelOutputTarget(target);
        saved.Restore();
        return false;
    }

    lk_native_frame_descriptor src_template{};
    src_template.struct_size = sizeof(src_template);
    src_template.frame_kind = static_cast<uint32_t>(bridge_->NativeFrameKind());
    src_template.path = LK_NATIVE_PATH_ENCODE_INPUT;
    src_template.width = in_frame.width;
    src_template.height = in_frame.height;
    src_template.rotation_degrees = in_frame.rotation_degrees;
    src_template.color_matrix = 1u;
    src_template.color_range = 1u;
    src_template.timestamp_us = in_frame.timestamp_us;

    if (!bridge_->FinalizeOutputTarget(target, src_template, params.apply_input_rotation, out_frame)) {
        bridge_->CancelOutputTarget(target);
        saved.Restore();
        return false;
    }

    saved.Restore();

    ++impl_->stats.frames_rendered;
    if (out_diag) {
        out_diag->total_us = NowMicros() - t_start;
        out_diag->used_zero_copy_input = false;
        out_diag->used_zero_copy_output = true;
    }
    return true;
}

bool Gles3EffectRenderer::ProcessCpuFrame(
    const cohavora_video_cpu_frame_v1& in_frame,
    const Gles3RenderParams& params,
    cohavora_video_cpu_frame_v1* out_frame,
    Gles3RenderDiagnostics* out_diag) {
    if (!IsValid() || !out_frame || in_frame.width < 2u || in_frame.height < 2u) {
        return false;
    }
    ScopedEglContext ctx_guard(display_, surface_, context_, owns_context_, restore_prev_context_);
    if (!ctx_guard.valid()) {
        return false;
    }

    const uint64_t t_start = NowMicros();
    SavedGlState saved{};
    if (!owns_context_) {
        saved.Save();
    }

    GLuint src_tex = 0;
    if (!UploadCpuFrameToRgbaTexture(in_frame, src_tex)) {
        saved.Restore();
        return false;
    }

    const uint32_t norm_rot = (in_frame.rotation_degrees % 360u);
    const bool swap_wh = params.apply_input_rotation && (norm_rot == 90u || norm_rot == 270u);
    const uint32_t dst_w = swap_wh ? in_frame.height : in_frame.width;
    const uint32_t dst_h = swap_wh ? in_frame.width : in_frame.height;

    if (impl_->cpu_out_fbo == 0 || impl_->cpu_out_w != dst_w || impl_->cpu_out_h != dst_h) {
        CreateRenderTargetTexture(impl_->cpu_out_tex, impl_->cpu_out_fbo, dst_w, dst_h);
        impl_->cpu_out_w = dst_w;
        impl_->cpu_out_h = dst_h;
    }

    impl_->last_input_timestamp_us = in_frame.timestamp_us;
    const bool ok = ExecutePipelineToFbo(
        src_tex,
        GL_TEXTURE_2D,
        in_frame.width,
        in_frame.height,
        dst_w,
        dst_h,
        1.0f,
        1.0f,
        params.apply_input_rotation ? norm_rot : 0u,
        impl_->cpu_out_fbo,
        params,
        out_diag);

    if (!ok) {
        saved.Restore();
        return false;
    }

    const uint32_t rgba_stride = dst_w * 4u;
    impl_->cpu_readback_rgba.resize(size_t{rgba_stride} * dst_h);
    glBindFramebuffer(GL_FRAMEBUFFER, impl_->cpu_out_fbo);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glReadPixels(0, 0,
                 static_cast<GLsizei>(dst_w),
                 static_cast<GLsizei>(dst_h),
                 GL_RGBA, GL_UNSIGNED_BYTE,
                 impl_->cpu_readback_rgba.data());

    saved.Restore();

    const uint32_t requested_fmt = out_frame->format_cap;
    out_frame->struct_size = sizeof(cohavora_video_cpu_frame_v1);
    out_frame->width = dst_w;
    out_frame->height = dst_h;
    out_frame->rotation_degrees = params.apply_input_rotation ? 0u : in_frame.rotation_degrees;
    out_frame->timestamp_us = in_frame.timestamp_us;

    if (requested_fmt == COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12) {
        const uint32_t cw = (dst_w + 1u) / 2u;
        const uint32_t ch = (dst_h + 1u) / 2u;
        const uint32_t uv_stride = cw * 2u;
        const size_t y_bytes = size_t{dst_w} * dst_h;
        const size_t uv_bytes = size_t{uv_stride} * ch;
        const bool use_caller =
            out_frame->planes[0].data != nullptr && out_frame->planes[0].stride_bytes >= dst_w &&
            out_frame->planes[1].data != nullptr && out_frame->planes[1].stride_bytes >= uv_stride &&
            (out_frame->planes[0].height_samples == 0 || out_frame->planes[0].height_samples >= dst_h) &&
            (out_frame->planes[1].height_samples == 0 || out_frame->planes[1].height_samples >= ch);
        uint8_t* dst_y = nullptr;
        uint32_t dst_y_stride = dst_w;
        uint8_t* dst_uv = nullptr;
        uint32_t dst_uv_stride = uv_stride;
        if (use_caller) {
            dst_y = out_frame->planes[0].data;
            dst_y_stride = out_frame->planes[0].stride_bytes;
            dst_uv = out_frame->planes[1].data;
            dst_uv_stride = out_frame->planes[1].stride_bytes;
        } else {
            impl_->cpu_out_yuv.resize(y_bytes + uv_bytes);
            dst_y = impl_->cpu_out_yuv.data();
            dst_uv = impl_->cpu_out_yuv.data() + y_bytes;
            out_frame->planes[0] = {dst_y, dst_w, dst_w, dst_h, 0};
            out_frame->planes[1] = {dst_uv, uv_stride, cw, ch, 0};
        }
        ConvertRgbaToYuvPlanes(
            impl_->cpu_readback_rgba.data(), dst_w, dst_h,
            dst_y, dst_y_stride, dst_uv, dst_uv_stride, nullptr, 0u, true);
        out_frame->format_cap = COHAVORA_VIDEO_EFFECT_CAP_CPU_NV12;
        out_frame->plane_count = 2u;
    } else if (requested_fmt == COHAVORA_VIDEO_EFFECT_CAP_CPU_I420) {
        const uint32_t cw = (dst_w + 1u) / 2u;
        const uint32_t ch = (dst_h + 1u) / 2u;
        const size_t y_bytes = size_t{dst_w} * dst_h;
        const size_t uv_bytes = size_t{cw} * ch;
        const bool use_caller =
            out_frame->planes[0].data != nullptr && out_frame->planes[0].stride_bytes >= dst_w &&
            out_frame->planes[1].data != nullptr && out_frame->planes[1].stride_bytes >= cw &&
            out_frame->planes[2].data != nullptr && out_frame->planes[2].stride_bytes >= cw &&
            (out_frame->planes[0].height_samples == 0 || out_frame->planes[0].height_samples >= dst_h) &&
            (out_frame->planes[1].height_samples == 0 || out_frame->planes[1].height_samples >= ch) &&
            (out_frame->planes[2].height_samples == 0 || out_frame->planes[2].height_samples >= ch);
        uint8_t* dst_y = nullptr;
        uint32_t dst_y_stride = dst_w;
        uint8_t* dst_u = nullptr;
        uint32_t dst_u_stride = cw;
        uint8_t* dst_v = nullptr;
        uint32_t dst_v_stride = cw;
        if (use_caller) {
            dst_y = out_frame->planes[0].data;
            dst_y_stride = out_frame->planes[0].stride_bytes;
            dst_u = out_frame->planes[1].data;
            dst_u_stride = out_frame->planes[1].stride_bytes;
            dst_v = out_frame->planes[2].data;
            dst_v_stride = out_frame->planes[2].stride_bytes;
        } else {
            impl_->cpu_out_yuv.resize(y_bytes + uv_bytes * 2u);
            dst_y = impl_->cpu_out_yuv.data();
            dst_u = impl_->cpu_out_yuv.data() + y_bytes;
            dst_v = impl_->cpu_out_yuv.data() + y_bytes + uv_bytes;
            out_frame->planes[0] = {dst_y, dst_w, dst_w, dst_h, 0};
            out_frame->planes[1] = {dst_u, cw, cw, ch, 0};
            out_frame->planes[2] = {dst_v, cw, cw, ch, 0};
        }
        ConvertRgbaToYuvPlanes(
            impl_->cpu_readback_rgba.data(), dst_w, dst_h,
            dst_y, dst_y_stride, dst_u, dst_u_stride, dst_v, dst_v_stride, false);
        out_frame->format_cap = COHAVORA_VIDEO_EFFECT_CAP_CPU_I420;
        out_frame->plane_count = 3u;
    } else {
        // Default fast path: output RGBA8 directly (zero CPU YUV conversion).
        if (out_frame->planes[0].data != nullptr &&
            out_frame->planes[0].stride_bytes >= rgba_stride &&
            (out_frame->planes[0].height_samples == 0 || out_frame->planes[0].height_samples >= dst_h)) {
            for (uint32_t y = 0; y < dst_h; ++y) {
                std::memcpy(
                    out_frame->planes[0].data + size_t{y} * out_frame->planes[0].stride_bytes,
                    impl_->cpu_readback_rgba.data() + size_t{y} * rgba_stride,
                    rgba_stride);
            }
        } else {
            out_frame->planes[0] = {
                impl_->cpu_readback_rgba.data(),
                rgba_stride,
                dst_w,
                dst_h,
                0,
            };
        }
        out_frame->format_cap = COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA;
        out_frame->plane_count = 1u;
    }

    ++impl_->stats.frames_rendered;
    if (out_diag) {
        out_diag->total_us = NowMicros() - t_start;
        out_diag->used_zero_copy_input = false;
        out_diag->used_zero_copy_output = false;
    }
    return true;
}

bool Gles3EffectRenderer::PollAsyncInferenceCpuFrame(
    cohavora_video_cpu_frame_v1* out_lowres_frame,
    std::vector<uint8_t>& out_storage) {
    if (!IsValid() || !out_lowres_frame) {
        return false;
    }
    const uint32_t first_slot = impl_->infer_write_slot & 1u;
    const uint32_t second_slot = first_slot ^ 1u;
    uint32_t read_slot = kAsyncInferSlots;
    if (impl_->infer_pbo_pending[first_slot]) {
        read_slot = first_slot;
    } else if (impl_->infer_pbo_pending[second_slot]) {
        read_slot = second_slot;
    } else {
        return false;
    }

    ScopedEglContext ctx_guard(display_, surface_, context_, owns_context_, restore_prev_context_);
    if (!ctx_guard.valid()) {
        return false;
    }

    if (impl_->infer_pbos[read_slot] == 0) {
        impl_->infer_pbo_pending[read_slot] = false;
        return false;
    }

    // Non-blocking readiness check: never stall the capture/render thread.
    if (impl_->infer_pbo_fences[read_slot] != nullptr) {
        const GLenum wait_rc = glClientWaitSync(
            impl_->infer_pbo_fences[read_slot], GL_SYNC_FLUSH_COMMANDS_BIT, 0);
        if (wait_rc == GL_TIMEOUT_EXPIRED) {
            return false;
        }
        glDeleteSync(impl_->infer_pbo_fences[read_slot]);
        impl_->infer_pbo_fences[read_slot] = nullptr;
        if (wait_rc == GL_WAIT_FAILED) {
            impl_->infer_pbo_pending[read_slot] = false;
            return false;
        }
    }

    const uint32_t slot_w = impl_->infer_pbo_w[read_slot];
    const uint32_t slot_h = impl_->infer_pbo_h[read_slot];
    const size_t slot_bytes = impl_->infer_pbo_bytes[read_slot];
    if (slot_w == 0u || slot_h == 0u || slot_bytes == 0u) {
        impl_->infer_pbo_pending[read_slot] = false;
        return false;
    }

    GLint prev_pack_buf = 0;
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &prev_pack_buf);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, impl_->infer_pbos[read_slot]);
    const void* mapped = glMapBufferRange(
        GL_PIXEL_PACK_BUFFER, 0, static_cast<GLsizeiptr>(slot_bytes), GL_MAP_READ_BIT);
    bool ok = false;
    if (mapped != nullptr) {
        out_storage.resize(slot_bytes);
        std::memcpy(out_storage.data(), mapped, slot_bytes);
        glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
        ok = true;
    }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(prev_pack_buf));
    impl_->infer_pbo_pending[read_slot] = false;

    if (!ok) {
        return false;
    }

    *out_lowres_frame = cohavora_video_cpu_frame_v1{};
    out_lowres_frame->struct_size = sizeof(cohavora_video_cpu_frame_v1);
    out_lowres_frame->format_cap = COHAVORA_VIDEO_EFFECT_CAP_CPU_RGBA;
    out_lowres_frame->width = slot_w;
    out_lowres_frame->height = slot_h;
    out_lowres_frame->rotation_degrees = impl_->infer_pbo_rotation[read_slot];
    out_lowres_frame->plane_count = 1u;
    out_lowres_frame->timestamp_us = impl_->infer_pbo_timestamp_us[read_slot];
    out_lowres_frame->planes[0] = {
        out_storage.data(),
        slot_w * 4u,
        slot_w,
        slot_h,
        0,
    };
    return true;
}

bool Gles3EffectRenderer::ProcessTextureToCurrentFbo(
    GLuint input_tex,
    GLenum input_target,
    uint32_t src_width,
    uint32_t src_height,
    const Gles3RenderParams& params,
    uint32_t dst_width,
    uint32_t dst_height,
    float uv_scale_x,
    float uv_scale_y,
    uint32_t rotation_degrees,
    Gles3RenderDiagnostics* out_diag) {
    if (!IsValid() || input_tex == 0 || src_width == 0 || src_height == 0 ||
        dst_width == 0 || dst_height == 0) {
        return false;
    }
    ScopedEglContext ctx_guard(display_, surface_, context_, owns_context_, restore_prev_context_);
    if (!ctx_guard.valid()) {
        return false;
    }

    const uint64_t t_start = NowMicros();
    SavedGlState saved{};
    saved.Save();

    const bool ok = ExecutePipelineToFbo(
        input_tex,
        input_target,
        src_width,
        src_height,
        dst_width,
        dst_height,
        uv_scale_x,
        uv_scale_y,
        params.apply_input_rotation ? (rotation_degrees % 360u) : 0u,
        static_cast<GLuint>(saved.fbo),
        params,
        out_diag);

    saved.Restore();
    if (ok) {
        ++impl_->stats.frames_rendered;
        if (out_diag) {
            out_diag->total_us = NowMicros() - t_start;
            out_diag->used_zero_copy_input = false;
            out_diag->used_zero_copy_output = false;
        }
    }
    return ok;
}

bool Gles3EffectRenderer::ExecutePipelineToFbo(
    GLuint input_tex,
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
    Gles3RenderDiagnostics* out_diag) {
    VideoEffectConfig cfg = params.config;
    cfg.ClampAndNormalize();

    const bool vb_enabled =
        (cfg.virtual_background.mode == VirtualBackgroundMode::Blur ||
         cfg.virtual_background.mode == VirtualBackgroundMode::Image);
    const bool has_mask = vb_enabled && params.segmentation_mask.IsValid();
    const bool privacy_shield = params.virtual_bg_privacy_shield && !has_mask;
    const bool pass3_active = has_mask || privacy_shield;

    const bool has_bg_img =
        pass3_active &&
        cfg.virtual_background.mode == VirtualBackgroundMode::Image &&
        params.virtual_bg_image.IsValid();

    const bool need_kawase =
        pass3_active &&
        (cfg.virtual_background.mode == VirtualBackgroundMode::Blur || !has_bg_img);

    const bool beauty_on = cfg.beauty.enabled;
    const bool need_lowfreq =
        beauty_on &&
        (cfg.beauty.smooth > 1e-4f || cfg.beauty.whiten > 1e-4f ||
         cfg.beauty.rosiness > 1e-4f || cfg.beauty.backlight > 1e-4f ||
         cfg.beauty.under_eye > 1e-4f || cfg.beauty.nasolabial > 1e-4f);

    const FaceReshapeMeshOutput* mesh = params.reshape_mesh;
    const uint32_t active_faces = (mesh != nullptr) ? std::min(mesh->active_face_count, kMaxReshapeFaces) : 0u;
    const bool reshape_active =
        cfg.reshape.enabled && mesh != nullptr && active_faces > 0 && mesh->has_any_deformation;
    const bool need_pingpong = reshape_active && active_faces == 2 && mesh->faces[1].has_deformation;

    if (!EnsurePassTargets(dst_width, dst_height, need_kawase, need_pingpong, need_lowfreq)) {
        return false;
    }

    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);

    // Optional OES -> 2D RGBA blit fallback when driver lacks GL_OES_EGL_image_external_essl3
    GLuint pass1_src_tex = input_tex;
    GLenum pass1_src_target = input_target;
    float pass1_uv_scale_x = uv_scale_x;
    float pass1_uv_scale_y = uv_scale_y;

    if (input_target == GL_TEXTURE_EXTERNAL_OES && !supports_external_essl3_) {
        if (!impl_->oes_blit_prog) {
            return false;
        }
        if (impl_->oes_blit_fbo == 0) {
            CreateRenderTargetTexture(impl_->oes_blit_tex, impl_->oes_blit_fbo, src_width, src_height);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, impl_->oes_blit_fbo);
        glViewport(0, 0, static_cast<GLsizei>(src_width), static_cast<GLsizei>(src_height));
        glUseProgram(impl_->oes_blit_prog);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES, input_tex);
        glUniform1i(impl_->oes_blit_tex_loc, 0);
        glBindVertexArray(impl_->quad_vao);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        pass1_src_tex = impl_->oes_blit_tex;
        pass1_src_target = GL_TEXTURE_2D;
        pass1_uv_scale_x = 1.0f;
        pass1_uv_scale_y = 1.0f;
    }

    int rot_mode = 0;
    if (rotation_degrees == 90u) rot_mode = 1;
    else if (rotation_degrees == 180u) rot_mode = 2;
    else if (rotation_degrees == 270u) rot_mode = 3;

    const float uv_max_x = std::clamp(pass1_uv_scale_x, 0.0f, 1.0f);
    const float uv_max_y = std::clamp(pass1_uv_scale_y, 0.0f, 1.0f);
    const bool use_oes_prog = (pass1_src_target == GL_TEXTURE_EXTERNAL_OES);
    const float clamped_noise = std::clamp(params.estimated_noise, 0.0f, 1.0f);
    const float clamped_conf_fade = std::clamp(params.tracking_confidence_fade, 0.0f, 1.0f);

    // -------------------------------------------------------------------------
    // Dual-Slot Aspect-Preserving Non-Blocking PBO Async Inference Downsample Ring
    // -------------------------------------------------------------------------
    if (params.request_async_inference_sample) {
        uint32_t inf_w = kAsyncInferWidth;
        uint32_t inf_h = kAsyncInferHeight;
        ComputeAspectPreservingInferenceSize(dst_width, dst_height, kAsyncInferWidth, &inf_w, &inf_h);
        const size_t req_bytes = size_t{inf_w} * inf_h * 4u;
        if (impl_->infer_fbo == 0 || impl_->infer_fbo_w != inf_w || impl_->infer_fbo_h != inf_h) {
            DeleteRenderTarget(impl_->infer_tex, impl_->infer_fbo);
            CreateRenderTargetTexture(impl_->infer_tex, impl_->infer_fbo, inf_w, inf_h);
            impl_->infer_fbo_w = (impl_->infer_fbo != 0) ? inf_w : 0u;
            impl_->infer_fbo_h = (impl_->infer_fbo != 0) ? inf_h : 0u;
        }
        if (impl_->infer_pbos[0] == 0) {
            glGenBuffers(static_cast<GLsizei>(kAsyncInferSlots), impl_->infer_pbos.data());
            for (uint32_t i = 0; i < kAsyncInferSlots; ++i) {
                glBindBuffer(GL_PIXEL_PACK_BUFFER, impl_->infer_pbos[i]);
                glBufferData(GL_PIXEL_PACK_BUFFER,
                             static_cast<GLsizeiptr>(req_bytes),
                             nullptr,
                             GL_STREAM_READ);
                impl_->infer_pbo_bytes[i] = req_bytes;
                impl_->infer_pbo_w[i] = 0;
                impl_->infer_pbo_h[i] = 0;
                impl_->infer_pbo_pending[i] = false;
            }
            glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        }

        const GLuint blit_prog = use_oes_prog ? impl_->blit_oes_prog : impl_->blit_2d_prog;
        const auto& blit_loc = use_oes_prog ? impl_->blit_oes_locs : impl_->blit_2d_locs;
        if (blit_prog != 0 && impl_->infer_fbo != 0) {
            glBindFramebuffer(GL_FRAMEBUFFER, impl_->infer_fbo);
            glViewport(0, 0, static_cast<GLsizei>(inf_w), static_cast<GLsizei>(inf_h));
            glUseProgram(blit_prog);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(pass1_src_target, pass1_src_tex);
            glUniform1i(blit_loc.input_tex, 0);
            glUniform2f(blit_loc.uv_scale, pass1_uv_scale_x, pass1_uv_scale_y);
            glUniform1i(blit_loc.rotation_mode, rot_mode);
            glUniform1f(blit_loc.mirror_h, params.mirror_horizontal ? 1.0f : 0.0f);
            glUniform2f(blit_loc.uv_max, uv_max_x, uv_max_y);
            glBindVertexArray(impl_->quad_vao);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

            const uint32_t slot = impl_->infer_write_slot & 1u;
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glPixelStorei(GL_PACK_ROW_LENGTH, 0);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, impl_->infer_pbos[slot]);
            if (impl_->infer_pbo_pending[slot] || impl_->infer_pbo_bytes[slot] != req_bytes) {
                // Orphan unconsumed oldest PBO or resize on aspect ratio change to avoid stall/overflow.
                glBufferData(GL_PIXEL_PACK_BUFFER,
                             static_cast<GLsizeiptr>(req_bytes),
                             nullptr,
                             GL_STREAM_READ);
                impl_->infer_pbo_bytes[slot] = req_bytes;
            }
            glReadPixels(0, 0,
                         static_cast<GLsizei>(inf_w),
                         static_cast<GLsizei>(inf_h),
                         GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);

            if (impl_->infer_pbo_fences[slot] != nullptr) {
                glDeleteSync(impl_->infer_pbo_fences[slot]);
                impl_->infer_pbo_fences[slot] = nullptr;
            }
            impl_->infer_pbo_fences[slot] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
            impl_->infer_pbo_pending[slot] = true;
            impl_->infer_pbo_timestamp_us[slot] = impl_->last_input_timestamp_us;
            impl_->infer_pbo_rotation[slot] = 0u;
            impl_->infer_pbo_w[slot] = inf_w;
            impl_->infer_pbo_h[slot] = inf_h;
            impl_->infer_write_slot = slot ^ 1u;
        }
    }

    // Prepare optional LUT, Semantic Face Mask, Segmentation Mask & Virtual BG textures
    const bool has_lut =
        beauty_on && cfg.beauty.lut_strength > 1e-4f && params.hald_clut_image.IsValid();
    if (has_lut) {
        UploadRgbaTexture2D(
            impl_->lut_tex, impl_->lut_w, impl_->lut_h, impl_->lut_rev,
            params.hald_clut_image, impl_->upload_scratch);
    }

    const bool has_semantic_mask = beauty_on && params.semantic_face_mask.IsValid();
    if (has_semantic_mask) {
        UploadRgbaTexture2D(
            impl_->semantic_mask_tex, impl_->semantic_mask_w, impl_->semantic_mask_h,
            impl_->semantic_mask_rev, params.semantic_face_mask, impl_->upload_scratch);
    }

    if (has_mask) {
        impl_->UpdateMaskTexture(params.segmentation_mask, params.mask_temporal_alpha);
    } else if (!impl_->ema_mask.empty()) {
        // Reclaim EMA buffer capacity immediately when segmentation turns off.
        std::vector<uint8_t>{}.swap(impl_->ema_mask);
        impl_->last_mask_rev = 0;
    }

    if (has_bg_img) {
        UploadRgbaTexture2D(
            impl_->bg_tex, impl_->bg_w, impl_->bg_h, impl_->bg_rev,
            params.virtual_bg_image, impl_->upload_scratch);
    }

    // -------------------------------------------------------------------------
    // PrePass (On-Demand): 2-Step W/2 -> W/4 Variance-Guided Low-Freq Skin Base
    // -------------------------------------------------------------------------
    const uint64_t t_p1_start = NowMicros();
    bool has_lowfreq_tex = false;
    if (need_lowfreq && impl_->skin_down_half_fbo != 0 && impl_->skin_lowfreq_fbo != 0) {
        const GLuint pre_down_prog =
            use_oes_prog ? impl_->prepass_down_oes_prog : impl_->prepass_down_2d_prog;
        const auto& pre_down_loc =
            use_oes_prog ? impl_->prepass_down_oes_locs : impl_->prepass_down_2d_locs;
        if (pre_down_prog != 0 && impl_->prepass_guided_prog != 0) {
            // Step 1A: 4-tap anti-aliased downsample raw input -> W/2 x H/2 (upright)
            glBindFramebuffer(GL_FRAMEBUFFER, impl_->skin_down_half_fbo);
            glViewport(0, 0,
                       static_cast<GLsizei>(impl_->skin_down_half_w),
                       static_cast<GLsizei>(impl_->skin_down_half_h));
            glUseProgram(pre_down_prog);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(pass1_src_target, pass1_src_tex);
            glUniform1i(pre_down_loc.input_tex, 0);
            glUniform2f(pre_down_loc.uv_scale, pass1_uv_scale_x, pass1_uv_scale_y);
            glUniform1i(pre_down_loc.rotation_mode, rot_mode);
            glUniform1f(pre_down_loc.mirror_h, params.mirror_horizontal ? 1.0f : 0.0f);
            glUniform2f(pre_down_loc.texel_size,
                        pass1_uv_scale_x / static_cast<float>(src_width),
                        pass1_uv_scale_y / static_cast<float>(src_height));
            glUniform2f(pre_down_loc.uv_max, uv_max_x, uv_max_y);
            glBindVertexArray(impl_->quad_vao);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

            // Step 1B: 9-tap variance-preserving guided filter W/2 -> W/4
            glBindFramebuffer(GL_FRAMEBUFFER, impl_->skin_lowfreq_fbo);
            glViewport(0, 0,
                       static_cast<GLsizei>(impl_->skin_lowfreq_w),
                       static_cast<GLsizei>(impl_->skin_lowfreq_h));
            glUseProgram(impl_->prepass_guided_prog);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, impl_->skin_down_half_tex);
            glUniform1i(impl_->prepass_guided_src_loc, 0);
            const float eps = 0.008f + 0.022f * cfg.beauty.smooth + 0.015f * clamped_noise;
            glUniform4f(impl_->prepass_guided_params_loc,
                        1.0f / static_cast<float>(impl_->skin_down_half_w),
                        1.0f / static_cast<float>(impl_->skin_down_half_h),
                        eps,
                        1.75f);
            glBindVertexArray(impl_->quad_vao);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            has_lowfreq_tex = true;
        }
    }

    // -------------------------------------------------------------------------
    // Pass 1: Dual/Triple-Frequency Adaptive Skin Beauty + Semantic Mask
    //         + Backlight + Under-Eye/Nasolabial + Teeth/Eyes + 2D Hald/Strip LUT
    // -------------------------------------------------------------------------
    const GLuint p1_prog = use_oes_prog ? impl_->pass1_oes_prog : impl_->pass1_2d_prog;
    const auto& p1_loc = use_oes_prog ? impl_->pass1_oes_locs : impl_->pass1_2d_locs;

    glBindFramebuffer(GL_FRAMEBUFFER, impl_->pass1_fbo);
    glViewport(0, 0, static_cast<GLsizei>(dst_width), static_cast<GLsizei>(dst_height));
    glUseProgram(p1_prog);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(pass1_src_target, pass1_src_tex);
    glUniform1i(p1_loc.input_tex, 0);

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, (has_lut && impl_->lut_tex != 0) ? impl_->lut_tex : impl_->dummy_2d_tex);
    glUniform1i(p1_loc.lut_tex, 1);
    glUniform1i(p1_loc.has_lut, (has_lut && impl_->lut_tex != 0) ? 1 : 0);

    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D,
                  (has_lowfreq_tex && impl_->skin_lowfreq_tex != 0)
                      ? impl_->skin_lowfreq_tex
                      : impl_->dummy_2d_tex);
    glUniform1i(p1_loc.skin_lowfreq_tex, 2);
    glUniform1i(p1_loc.has_lowfreq, (has_lowfreq_tex && impl_->skin_lowfreq_tex != 0) ? 1 : 0);

    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D,
                  (has_semantic_mask && impl_->semantic_mask_tex != 0)
                      ? impl_->semantic_mask_tex
                      : impl_->dummy_2d_tex);
    glUniform1i(p1_loc.semantic_mask_tex, 3);
    glUniform1i(p1_loc.has_semantic_mask,
                (has_semantic_mask && impl_->semantic_mask_tex != 0) ? 1 : 0);

    glUniform2f(p1_loc.uv_scale, pass1_uv_scale_x, pass1_uv_scale_y);
    glUniform1i(p1_loc.rotation_mode, rot_mode);
    glUniform1f(p1_loc.mirror_h, params.mirror_horizontal ? 1.0f : 0.0f);
    glUniform2f(p1_loc.texel_size,
                1.0f / static_cast<float>(dst_width),
                1.0f / static_cast<float>(dst_height));
    glUniform2f(p1_loc.uv_max, uv_max_x, uv_max_y);

    const float raw_bl_lift = std::clamp(params.backlight_lift, 0.0f, 1.0f);
    const float under_eye_scale =
        beauty_on ? std::max(cfg.beauty.under_eye, cfg.beauty.nasolabial) : 0.0f;
    const float lut_grid = has_lut ? static_cast<float>(InferLutGridSize(params.hald_clut_image)) : 64.0f;
    const float face_area_scale = ComputeFaceAreaScale(mesh);

    glUniform1f(p1_loc.smooth, beauty_on ? cfg.beauty.smooth : 0.0f);
    glUniform1f(p1_loc.whiten, beauty_on ? cfg.beauty.whiten : 0.0f);
    glUniform1f(p1_loc.rosiness, beauty_on ? cfg.beauty.rosiness : 0.0f);
    glUniform1f(p1_loc.sharpen, beauty_on ? cfg.beauty.sharpen : 0.0f);
    glUniform1f(p1_loc.lut_strength, (beauty_on && has_lut) ? cfg.beauty.lut_strength : 0.0f);
    glUniform1f(p1_loc.lut_grid_size, lut_grid);
    glUniform1f(p1_loc.backlight, beauty_on ? cfg.beauty.backlight : 0.0f);
    glUniform1f(p1_loc.backlight_lift, raw_bl_lift);
    glUniform1f(p1_loc.under_eye_scale, under_eye_scale);
    glUniform1f(p1_loc.teeth_whiten, beauty_on ? cfg.beauty.teeth_whiten : 0.0f);
    glUniform1f(p1_loc.eye_brighten, beauty_on ? cfg.beauty.eye_brighten : 0.0f);
    glUniform1f(p1_loc.conf_fade, clamped_conf_fade);
    glUniform1f(p1_loc.estimated_noise, clamped_noise);
    glUniform1f(p1_loc.face_area_scale, face_area_scale);

    std::array<float, kMaxProtectionEllipses * 4> protect_cr{};
    std::array<float, kMaxProtectionEllipses * 2> protect_rot{};
    int protect_count = 0;
    if (mesh != nullptr && active_faces > 0) {
        auto write_ellipse = [&](int idx, const FeatureProtectionEllipse& e) noexcept {
            if (idx >= static_cast<int>(kMaxProtectionEllipses) ||
                e.radius_x <= 1e-4f || e.radius_y <= 1e-4f) {
                return;
            }
            protect_cr[idx * 4 + 0] = e.center_x;
            protect_cr[idx * 4 + 1] = e.center_y;
            protect_cr[idx * 4 + 2] = 1.0f / e.radius_x;
            protect_cr[idx * 4 + 3] = 1.0f / e.radius_y;
            protect_rot[idx * 2 + 0] = std::cos(e.angle_rad);
            protect_rot[idx * 2 + 1] = std::sin(e.angle_rad);
        };
        for (uint32_t f = 0; f < active_faces; ++f) {
            const auto& prot = mesh->faces[f].protection;
            const int b = static_cast<int>(f * 6u);
            write_ellipse(b + 0, prot.left_eye);
            write_ellipse(b + 1, prot.right_eye);
            write_ellipse(b + 2, prot.left_brow);
            write_ellipse(b + 3, prot.right_brow);
            write_ellipse(b + 4, prot.mouth);
            write_ellipse(b + 5, prot.nostrils);
        }
        protect_count = static_cast<int>(active_faces * 6u);
    }
    glUniform1i(p1_loc.protect_count, protect_count);
    if (protect_count > 0) {
        glUniform4fv(p1_loc.protect_center_invr, protect_count, protect_cr.data());
        glUniform2fv(p1_loc.protect_rot, protect_count, protect_rot.data());
    }

    glBindVertexArray(impl_->quad_vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    const uint64_t t_p1_end = NowMicros();

    // -------------------------------------------------------------------------
    // Pass 2: 264-Triangle 2D Facial Reshape Mesh Warp + Radial Eye Enlargement
    //         Warps both Pass 1 RGB and Segmentation Mask synchronously!
    // -------------------------------------------------------------------------
    const uint64_t t_p2_start = t_p1_end;
    GLuint pass2_out_tex = impl_->pass2_tex;
    bool bypassed_pass2 = false;

    if (!reshape_active && !has_mask) {
        pass2_out_tex = impl_->pass1_tex;
        bypassed_pass2 = true;
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, impl_->pass2_fbo);
        glViewport(0, 0, static_cast<GLsizei>(dst_width), static_cast<GLsizei>(dst_height));
        glUseProgram(impl_->pass2_prog);
        glUniform1f(impl_->pass2_locs.inv_aspect,
                    static_cast<float>(dst_height) / static_cast<float>(dst_width));

        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, (has_mask && impl_->mask_tex != 0) ? impl_->mask_tex : impl_->dummy_2d_tex);
        glUniform1i(impl_->pass2_locs.mask_tex, 1);
        glUniform1i(impl_->pass2_locs.has_mask, (has_mask && impl_->mask_tex != 0) ? 1 : 0);

        if (!reshape_active) {
            // Identity quad warp to attach synchronously sampled mask in RGBA.a for Pass 3
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, impl_->pass1_tex);
            glUniform1i(impl_->pass2_locs.pass1_tex, 0);
            glUniform4f(impl_->pass2_locs.left_eye, 0.0f, 0.0f, 0.0f, 0.0f);
            glUniform4f(impl_->pass2_locs.right_eye, 0.0f, 0.0f, 0.0f, 0.0f);

            static constexpr ReshapeMeshVertex kQuadAsMesh[4] = {
                {0.0f, 0.0f, 0.0f, 0.0f},
                {1.0f, 0.0f, 1.0f, 0.0f},
                {0.0f, 1.0f, 0.0f, 1.0f},
                {1.0f, 1.0f, 1.0f, 1.0f},
            };
            glBindVertexArray(impl_->mesh_vao);
            glBindBuffer(GL_ARRAY_BUFFER, impl_->mesh_vbo);
            glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(kQuadAsMesh), kQuadAsMesh);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        } else {
            auto draw_face_mesh = [&](const SolvedFaceMesh& face,
                                      GLuint src_rgb_tex,
                                      GLuint dst_fbo,
                                      int mask_mode) noexcept {
                glBindFramebuffer(GL_FRAMEBUFFER, dst_fbo);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, src_rgb_tex);
                glUniform1i(impl_->pass2_locs.pass1_tex, 0);

                if (mask_mode == 1 && has_mask && impl_->mask_tex != 0) {
                    glActiveTexture(GL_TEXTURE1);
                    glBindTexture(GL_TEXTURE_2D, impl_->mask_tex);
                    glUniform1i(impl_->pass2_locs.mask_tex, 1);
                    glUniform1i(impl_->pass2_locs.has_mask, 1);
                } else if (mask_mode == 2 && has_mask) {
                    glUniform1i(impl_->pass2_locs.has_mask, 2);
                } else {
                    glUniform1i(impl_->pass2_locs.has_mask, 0);
                }

                glUniform4f(impl_->pass2_locs.left_eye,
                            face.left_eye.center_x, face.left_eye.center_y,
                            face.left_eye.radius, face.left_eye.strength);
                glUniform4f(impl_->pass2_locs.right_eye,
                            face.right_eye.center_x, face.right_eye.center_y,
                            face.right_eye.radius, face.right_eye.strength);

                glBindVertexArray(impl_->mesh_vao);
                glBindBuffer(GL_ARRAY_BUFFER, impl_->mesh_vbo);
                glBufferSubData(
                    GL_ARRAY_BUFFER,
                    0,
                    static_cast<GLsizeiptr>(kReshapeMeshVertexCount * sizeof(ReshapeMeshVertex)),
                    face.vertices.data());
                glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(kReshapeMeshIndexCount),
                               GL_UNSIGNED_SHORT, nullptr);
            };

            draw_face_mesh(mesh->faces[0], impl_->pass1_tex, impl_->pass2_fbo, 1);
            if (active_faces == 2 && mesh->faces[1].has_deformation &&
                impl_->pass2_pingpong_fbo != 0) {
                draw_face_mesh(mesh->faces[1], impl_->pass2_tex, impl_->pass2_pingpong_fbo, 2);
                pass2_out_tex = impl_->pass2_pingpong_tex;
            }
        }
    }
    const uint64_t t_p2_end = NowMicros();

    // -------------------------------------------------------------------------
    // Pass 3: Foreground-Stripped Premul Dual-Kawase Blur + Guided Bilateral
    //         Feathering + Virtual BG Compositing & Privacy Shield into final_fbo
    // -------------------------------------------------------------------------
    const uint64_t t_p3_start = t_p2_end;
    GLuint bg_composite_tex = pass2_out_tex;
    int vb_mode_int = 0;

    if (pass3_active) {
        if (has_bg_img && impl_->bg_tex != 0) {
            bg_composite_tex = impl_->bg_tex;
            vb_mode_int = 2;
        } else if (need_kawase) {
            const float strength = privacy_shield
                ? 1.0f
                : std::clamp(cfg.virtual_background.blur_strength, 0.05f, 1.0f);
            const uint32_t levels = privacy_shield
                ? kMaxKawaseLevels
                : std::clamp(static_cast<uint32_t>(std::lround(1.0f + strength * 3.0f)),
                             1u, kMaxKawaseLevels);
            const float offset = 0.75f + 1.75f * strength;

            glBindVertexArray(impl_->quad_vao);

            // Level 0: foreground-stripped premultiplied downsample (rgb*(1-m), 1-m)
            glBindFramebuffer(GL_FRAMEBUFFER, impl_->kawase_fbo[0]);
            glViewport(0, 0,
                       static_cast<GLsizei>(impl_->kawase_w[0]),
                       static_cast<GLsizei>(impl_->kawase_h[0]));
            glUseProgram(impl_->kawase_down_premul_prog);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, pass2_out_tex);
            glUniform1i(impl_->kawase_down_premul_tex_loc, 0);
            glUniform2f(impl_->kawase_down_premul_halfpixel_loc,
                        0.5f / static_cast<float>(dst_width),
                        0.5f / static_cast<float>(dst_height));
            glUniform1f(impl_->kawase_down_premul_offset_loc, offset);
            glUniform1i(impl_->kawase_down_premul_has_mask_loc, has_mask ? 1 : 0);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

            GLuint src_tex = impl_->kawase_tex[0];
            uint32_t src_w = impl_->kawase_w[0];
            uint32_t src_h = impl_->kawase_h[0];

            if (levels > 1u) {
                glUseProgram(impl_->kawase_down_prog);
                glUniform1f(impl_->kawase_down_offset_loc, offset);
                for (uint32_t i = 1u; i < levels; ++i) {
                    glBindFramebuffer(GL_FRAMEBUFFER, impl_->kawase_fbo[i]);
                    glViewport(0, 0,
                               static_cast<GLsizei>(impl_->kawase_w[i]),
                               static_cast<GLsizei>(impl_->kawase_h[i]));
                    glActiveTexture(GL_TEXTURE0);
                    glBindTexture(GL_TEXTURE_2D, src_tex);
                    glUniform1i(impl_->kawase_down_tex_loc, 0);
                    glUniform2f(impl_->kawase_down_halfpixel_loc,
                                0.5f / static_cast<float>(src_w),
                                0.5f / static_cast<float>(src_h));
                    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                    src_tex = impl_->kawase_tex[i];
                    src_w = impl_->kawase_w[i];
                    src_h = impl_->kawase_h[i];
                }

                glUseProgram(impl_->kawase_up_prog);
                glUniform1f(impl_->kawase_up_offset_loc, offset);
                for (int i = static_cast<int>(levels) - 2; i >= 0; --i) {
                    const uint32_t ui = static_cast<uint32_t>(i);
                    glBindFramebuffer(GL_FRAMEBUFFER, impl_->kawase_fbo[ui]);
                    glViewport(0, 0,
                               static_cast<GLsizei>(impl_->kawase_w[ui]),
                               static_cast<GLsizei>(impl_->kawase_h[ui]));
                    glActiveTexture(GL_TEXTURE0);
                    glBindTexture(GL_TEXTURE_2D, src_tex);
                    glUniform1i(impl_->kawase_up_tex_loc, 0);
                    glUniform2f(impl_->kawase_up_halfpixel_loc,
                                0.5f / static_cast<float>(src_w),
                                0.5f / static_cast<float>(src_h));
                    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                    src_tex = impl_->kawase_tex[ui];
                    src_w = impl_->kawase_w[ui];
                    src_h = impl_->kawase_h[ui];
                }
            }

            bg_composite_tex = impl_->kawase_tex[0];
            vb_mode_int = 1;
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, final_fbo);
    glViewport(0, 0, static_cast<GLsizei>(dst_width), static_cast<GLsizei>(dst_height));
    glUseProgram(impl_->pass3_prog);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, pass2_out_tex);
    glUniform1i(impl_->pass3_locs.pass2_tex, 0);

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, bg_composite_tex);
    glUniform1i(impl_->pass3_locs.bg_tex, 1);

    glUniform2f(impl_->pass3_locs.texel_size,
                1.0f / static_cast<float>(dst_width),
                1.0f / static_cast<float>(dst_height));
    glUniform1f(impl_->pass3_locs.edge_feather, cfg.virtual_background.edge_feather);
    glUniform1f(impl_->pass3_locs.blur_strength,
                privacy_shield ? 1.0f : cfg.virtual_background.blur_strength);
    glUniform1i(impl_->pass3_locs.vb_mode, vb_mode_int);
    glUniform1i(impl_->pass3_locs.has_mask, has_mask ? 1 : 0);
    glUniform1i(impl_->pass3_locs.privacy_shield, privacy_shield ? 1 : 0);

    // Aspect-fill (cover) UV transform for custom virtual background image
    float bg_sx = 1.0f;
    float bg_sy = 1.0f;
    float bg_ox = 0.0f;
    float bg_oy = 0.0f;
    if (vb_mode_int == 2 && impl_->bg_w > 0 && impl_->bg_h > 0) {
        const float dst_aspect = static_cast<float>(dst_width) / static_cast<float>(dst_height);
        const float bg_aspect = static_cast<float>(impl_->bg_w) / static_cast<float>(impl_->bg_h);
        if (bg_aspect > dst_aspect) {
            bg_sx = dst_aspect / bg_aspect;
            bg_ox = 0.5f * (1.0f - bg_sx);
        } else if (bg_aspect < dst_aspect) {
            bg_sy = bg_aspect / dst_aspect;
            bg_oy = 0.5f * (1.0f - bg_sy);
        }
    }
    glUniform2f(impl_->pass3_locs.bg_uv_scale, bg_sx, bg_sy);
    glUniform2f(impl_->pass3_locs.bg_uv_offset, bg_ox, bg_oy);

    glBindVertexArray(impl_->quad_vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindVertexArray(0);
    const uint64_t t_p3_end = NowMicros();

    if (out_diag) {
        out_diag->pass1_us = t_p1_end - t_p1_start;
        out_diag->pass2_us = t_p2_end - t_p2_start;
        out_diag->pass3_us = t_p3_end - t_p3_start;
        out_diag->bypassed_pass2 = bypassed_pass2;
        out_diag->bypassed_pass3 = (vb_mode_int == 0);
    }
    return true;
}

bool Gles3EffectRenderer::ExportRetirementSyncToken(lk_native_sync_token* out_token) {
    if (!IsValid() || !out_token) {
        return false;
    }
    ScopedEglContext ctx_guard(display_, surface_, context_, owns_context_, restore_prev_context_);
    if (!ctx_guard.valid()) {
        return false;
    }
    return bridge_->ExportSyncToken(out_token);
}

void Gles3EffectRenderer::ResetTemporalState() noexcept {
    if (!impl_) {
        return;
    }
    impl_->last_mask_rev = 0;
    impl_->semantic_mask_rev = 0;
    for (uint32_t i = 0; i < kAsyncInferSlots; ++i) {
        impl_->infer_pbo_pending[i] = false;
    }
    impl_->ReleaseCpuScratch();
}

void Gles3EffectRenderer::ReleaseResources() noexcept {
    if (display_ != EGL_NO_DISPLAY && context_ != EGL_NO_CONTEXT) {
        ScopedEglContext ctx_guard(display_, surface_, context_, owns_context_, restore_prev_context_);
        if (ctx_guard.valid()) {
            if (bridge_) {
                bridge_->ReleaseAll();
            }
            if (impl_) {
                impl_->ReleaseGlObjects();
            }
        } else if (bridge_) {
            bridge_->ReleaseAll();
        }
    } else if (bridge_) {
        bridge_->ReleaseAll();
    }
    if (impl_) {
        impl_->ReleaseCpuScratch();
    }
}

Gles3RendererStats Gles3EffectRenderer::GetStats() const noexcept {
    Gles3RendererStats s{};
    if (impl_) {
        s = impl_->stats;
    }
    s.max_pool_slots = max_pool_slots_;
    if (bridge_) {
        s.pool_slots_allocated = bridge_->AllocatedSlotCount();
        s.pool_slots_in_use = bridge_->InUseSlotCount();
        s.cpu_fence_fallbacks = bridge_->CpuFenceFallbackCount();
    }
    return s;
}

} // namespace cohavora::plugin
