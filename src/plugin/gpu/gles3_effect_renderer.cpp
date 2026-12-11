// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/plugin/gpu/gles3_effect_renderer.h"

#include <GLES2/gl2ext.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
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
#ifndef GL_UNPACK_ROW_LENGTH
#define GL_UNPACK_ROW_LENGTH 0x0CF2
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
        glActiveTexture(static_cast<GLenum>(active_tex));
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        if (blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
        if (depth_test) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
        if (cull_face) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
        if (scissor_test) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
        active = false;
    }
};

GLuint CompileShader(GLenum type, const char* source) noexcept {
    const GLuint shader = glCreateShader(type);
    if (!shader) {
        return 0;
    }
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint LinkProgram(const char* vs_src, const char* fs_src) noexcept {
    const GLuint vs = CompileShader(GL_VERTEX_SHADER, vs_src);
    if (!vs) {
        return 0;
    }
    const GLuint fs = CompileShader(GL_FRAGMENT_SHADER, fs_src);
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
            glDeleteProgram(prog);
            prog = 0;
        }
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
layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_uv;
uniform vec2 u_uv_scale;
uniform int u_rotation_mode; // 0:0, 1:90, 2:180, 3:270
uniform float u_mirror_h;
out vec2 v_src_uv;
out vec2 v_norm_uv;
void main() {
    gl_Position = vec4(a_pos, 0.0, 1.0);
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

std::string BuildPass1FragmentShader300(bool use_external_oes) {
    std::string fs;
    fs.reserve(4096);
    fs += "#version 300 es\n";
    if (use_external_oes) {
        fs += "#extension GL_OES_EGL_image_external_essl3 : require\n";
    }
    fs += "precision highp float;\n";
    if (use_external_oes) {
        fs += "uniform samplerExternalOES u_input_tex;\n";
    } else {
        fs += "uniform sampler2D u_input_tex;\n";
    }
    fs += R"(
uniform sampler2D u_lut_tex;
uniform vec2 u_texel_size;
uniform vec2 u_uv_max;
uniform float u_smooth;
uniform float u_whiten;
uniform float u_rosiness;
uniform float u_sharpen;
uniform float u_lut_strength;
uniform int u_has_lut;
uniform int u_protect_count;
uniform vec4 u_protect_center_invr[12]; // xy=center, zw=1/rx,1/ry
uniform vec2 u_protect_rot[12];         // x=cos(angle), y=sin(angle)

in vec2 v_src_uv;
in vec2 v_norm_uv;
out vec4 frag_color;

float evalProtection(vec2 uv) {
    float p = 0.0;
    for (int i = 0; i < 12; ++i) {
        if (i >= u_protect_count) {
            break;
        }
        vec4 cr = u_protect_center_invr[i];
        vec2 cs = u_protect_rot[i];
        vec2 d = uv - cr.xy;
        vec2 local = vec2(d.x * cs.x + d.y * cs.y, -d.x * cs.y + d.y * cs.x);
        vec2 q = local * cr.zw;
        float dist2 = dot(q, q);
        float w = 1.0 - smoothstep(0.45, 1.05, dist2);
        p = max(p, w);
    }
    return clamp(p, 0.0, 1.0);
}

float evalSkinProb(vec3 rgb) {
    float cb = 0.5 - 0.168736 * rgb.r - 0.331264 * rgb.g + 0.5 * rgb.b;
    float cr = 0.5 + 0.5 * rgb.r - 0.418688 * rgb.g - 0.081312 * rgb.b;
    float w_cb = smoothstep(0.27, 0.32, cb) * (1.0 - smoothstep(0.49, 0.55, cb));
    float w_cr = smoothstep(0.50, 0.54, cr) * (1.0 - smoothstep(0.66, 0.72, cr));
    return clamp(w_cb * w_cr, 0.0, 1.0);
}

vec3 sampleHaldClut(vec3 rgb) {
    vec3 c = clamp(rgb, 0.0, 1.0) * 63.0;
    float b0 = floor(c.b);
    float b1 = min(b0 + 1.0, 63.0);
    float fb = c.b - b0;
    vec2 tile0 = vec2(mod(b0, 8.0), floor(b0 / 8.0));
    vec2 tile1 = vec2(mod(b1, 8.0), floor(b1 / 8.0));
    vec2 inner = (c.rg + 0.5) / 512.0;
    vec2 uv0 = tile0 * (64.0 / 512.0) + inner;
    vec2 uv1 = tile1 * (64.0 / 512.0) + inner;
    return mix(texture(u_lut_tex, uv0).rgb, texture(u_lut_tex, uv1).rgb, fb);
}

void main() {
    vec2 uv = clamp(v_src_uv, vec2(0.0), u_uv_max);
    vec3 center = texture(u_input_tex, uv).rgb;
    float protect = evalProtection(v_norm_uv);
    float skin_prob = evalSkinProb(center);
    vec3 color = center;

    if (u_smooth > 0.001 || u_sharpen > 0.001) {
        vec2 step1 = u_texel_size * (1.15 + 2.25 * u_smooth);
        vec2 step2 = step1 * 1.85;
        vec3 s0 = texture(u_input_tex, clamp(uv + vec2(step1.x, 0.0), vec2(0.0), u_uv_max)).rgb;
        vec3 s1 = texture(u_input_tex, clamp(uv - vec2(step1.x, 0.0), vec2(0.0), u_uv_max)).rgb;
        vec3 s2 = texture(u_input_tex, clamp(uv + vec2(0.0, step1.y), vec2(0.0), u_uv_max)).rgb;
        vec3 s3 = texture(u_input_tex, clamp(uv - vec2(0.0, step1.y), vec2(0.0), u_uv_max)).rgb;
        vec3 s4 = texture(u_input_tex, clamp(uv + vec2(step2.x, step2.y), vec2(0.0), u_uv_max)).rgb;
        vec3 s5 = texture(u_input_tex, clamp(uv + vec2(-step2.x, step2.y), vec2(0.0), u_uv_max)).rgb;
        vec3 s6 = texture(u_input_tex, clamp(uv + vec2(step2.x, -step2.y), vec2(0.0), u_uv_max)).rgb;
        vec3 s7 = texture(u_input_tex, clamp(uv + vec2(-step2.x, -step2.y), vec2(0.0), u_uv_max)).rgb;

        if (u_smooth > 0.001) {
            float inv_two_sigma2 = 1.0 / (2.0 * (0.045 + 0.14 * u_smooth) * (0.045 + 0.14 * u_smooth));
            vec3 sum = center;
            float wsum = 1.0;
            vec3 d;
            float w;

            d = s0 - center; w = exp(-dot(d, d) * inv_two_sigma2); sum += s0 * w; wsum += w;
            d = s1 - center; w = exp(-dot(d, d) * inv_two_sigma2); sum += s1 * w; wsum += w;
            d = s2 - center; w = exp(-dot(d, d) * inv_two_sigma2); sum += s2 * w; wsum += w;
            d = s3 - center; w = exp(-dot(d, d) * inv_two_sigma2); sum += s3 * w; wsum += w;
            d = s4 - center; w = exp(-dot(d, d) * inv_two_sigma2) * 0.75; sum += s4 * w; wsum += w;
            d = s5 - center; w = exp(-dot(d, d) * inv_two_sigma2) * 0.75; sum += s5 * w; wsum += w;
            d = s6 - center; w = exp(-dot(d, d) * inv_two_sigma2) * 0.75; sum += s6 * w; wsum += w;
            d = s7 - center; w = exp(-dot(d, d) * inv_two_sigma2) * 0.75; sum += s7 * w; wsum += w;

            vec3 smoothed = sum / max(wsum, 1e-4);
            float smooth_mask = u_smooth * mix(0.22, 1.0, skin_prob) * (1.0 - protect);
            color = mix(color, smoothed, clamp(smooth_mask, 0.0, 0.92));
        }

        if (u_sharpen > 0.001) {
            vec3 blur4 = 0.25 * (s0 + s1 + s2 + s3);
            vec3 high_pass = center - blur4;
            float detail_boost = u_sharpen * (0.40 + 0.60 * protect);
            color = clamp(color + high_pass * (detail_boost * 0.85), 0.0, 1.0);
        }
    }

    if (u_whiten > 0.001) {
        float luma = dot(color, vec3(0.299, 0.587, 0.114));
        float lifted = pow(max(luma, 1e-4), 1.0 - 0.30 * u_whiten);
        float delta = (lifted - luma) * (0.35 + 0.65 * skin_prob) * (1.0 - 0.45 * protect);
        color = clamp(color + vec3(delta * 0.96, delta * 0.99, delta * 1.03), 0.0, 1.0);
    }

    if (u_rosiness > 0.001) {
        float blush_w = u_rosiness * skin_prob * (1.0 - protect);
        color = clamp(color + vec3(0.065, -0.015, -0.022) * blush_w, 0.0, 1.0);
    }

    if (u_has_lut > 0 && u_lut_strength > 0.001) {
        vec3 lut_rgb = sampleHaldClut(color);
        color = mix(color, lut_rgb, clamp(u_lut_strength, 0.0, 1.0));
    }

    frag_color = vec4(clamp(color, 0.0, 1.0), 1.0);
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

constexpr const char* kKawaseDownFs300 = R"(#version 300 es
precision mediump float;
uniform sampler2D u_tex;
uniform vec2 u_halfpixel;
uniform float u_offset;
in vec2 v_uv;
out vec4 frag_color;
void main() {
    vec2 o = u_halfpixel * u_offset;
    vec3 sum = texture(u_tex, v_uv).rgb * 4.0;
    sum += texture(u_tex, clamp(v_uv - o, vec2(0.0), vec2(1.0))).rgb;
    sum += texture(u_tex, clamp(v_uv + o, vec2(0.0), vec2(1.0))).rgb;
    sum += texture(u_tex, clamp(v_uv + vec2(o.x, -o.y), vec2(0.0), vec2(1.0))).rgb;
    sum += texture(u_tex, clamp(v_uv - vec2(o.x, -o.y), vec2(0.0), vec2(1.0))).rgb;
    frag_color = vec4(sum * 0.125, 1.0);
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
    vec3 sum = texture(u_tex, clamp(v_uv + vec2(-o.x * 2.0, 0.0), vec2(0.0), vec2(1.0))).rgb;
    sum += texture(u_tex, clamp(v_uv + vec2(-o.x, o.y), vec2(0.0), vec2(1.0))).rgb * 2.0;
    sum += texture(u_tex, clamp(v_uv + vec2(0.0, o.y * 2.0), vec2(0.0), vec2(1.0))).rgb;
    sum += texture(u_tex, clamp(v_uv + vec2(o.x, o.y), vec2(0.0), vec2(1.0))).rgb * 2.0;
    sum += texture(u_tex, clamp(v_uv + vec2(o.x * 2.0, 0.0), vec2(0.0), vec2(1.0))).rgb;
    sum += texture(u_tex, clamp(v_uv + vec2(o.x, -o.y), vec2(0.0), vec2(1.0))).rgb * 2.0;
    sum += texture(u_tex, clamp(v_uv + vec2(0.0, -o.y * 2.0), vec2(0.0), vec2(1.0))).rgb;
    sum += texture(u_tex, clamp(v_uv + vec2(-o.x, -o.y), vec2(0.0), vec2(1.0))).rgb * 2.0;
    frag_color = vec4(sum * (1.0 / 12.0), 1.0);
}
)";

constexpr const char* kPass3CompositeFs300 = R"(#version 300 es
precision highp float;
uniform sampler2D u_pass2_tex; // rgb=warped foreground, a=warped mask
uniform sampler2D u_bg_tex;    // Dual-Kawase blur or virtual background image
uniform vec2 u_texel_size;
uniform vec2 u_bg_uv_scale;
uniform vec2 u_bg_uv_offset;
uniform float u_edge_feather;
uniform int u_vb_mode; // 0=passthrough, 1=blur, 2=image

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
    float crisp_alpha = smoothstep(0.14, 0.86, guided_alpha);
    float final_alpha = mix(crisp_alpha, guided_alpha, 0.30 + 0.55 * u_edge_feather);

    vec2 bg_uv = clamp(v_uv * u_bg_uv_scale + u_bg_uv_offset, vec2(0.0), vec2(1.0));
    vec3 bg = texture(u_bg_tex, bg_uv).rgb;
    vec3 out_rgb = mix(bg, fg.rgb, final_alpha);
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

} // namespace

struct Gles3EffectRenderer::Impl {
    // Programs
    GLuint oes_blit_prog = 0;
    GLint oes_blit_tex_loc = -1;

    GLuint pass1_2d_prog = 0;
    GLuint pass1_oes_prog = 0;
    struct Pass1Locs {
        GLint input_tex = -1;
        GLint lut_tex = -1;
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
        GLint has_lut = -1;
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
        GLint vb_mode = -1;
    } pass3_locs{};

    // Geometry buffers
    GLuint quad_vao = 0;
    GLuint quad_vbo = 0;
    GLuint mesh_vao = 0;
    GLuint mesh_vbo = 0;
    GLuint mesh_ebo = 0;

    // Bounded intermediate render targets (reused across frames)
    uint32_t target_w = 0;
    uint32_t target_h = 0;
    GLuint oes_blit_tex = 0;
    GLuint oes_blit_fbo = 0;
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

    // Optional Virtual BG and Hald CLUT textures
    GLuint bg_tex = 0;
    uint32_t bg_w = 0;
    uint32_t bg_h = 0;
    uint64_t bg_rev = 0;

    GLuint lut_tex = 0;
    uint32_t lut_w = 0;
    uint32_t lut_h = 0;
    uint64_t lut_rev = 0;

    std::vector<uint8_t> upload_scratch; // Lazily allocated only for odd-strided CPU uploads

    Gles3RendererStats stats{};

    static void QueryPass1Locs(GLuint prog, Pass1Locs& l) noexcept {
        l.input_tex = glGetUniformLocation(prog, "u_input_tex");
        l.lut_tex = glGetUniformLocation(prog, "u_lut_tex");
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
        l.has_lut = glGetUniformLocation(prog, "u_has_lut");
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
        if (pass1_2d_prog) { glDeleteProgram(pass1_2d_prog); pass1_2d_prog = 0; }
        if (pass1_oes_prog) { glDeleteProgram(pass1_oes_prog); pass1_oes_prog = 0; }
        if (pass2_prog) { glDeleteProgram(pass2_prog); pass2_prog = 0; }
        if (kawase_down_prog) { glDeleteProgram(kawase_down_prog); kawase_down_prog = 0; }
        if (kawase_up_prog) { glDeleteProgram(kawase_up_prog); kawase_up_prog = 0; }
        if (pass3_prog) { glDeleteProgram(pass3_prog); pass3_prog = 0; }

        if (quad_vao) { glDeleteVertexArrays(1, &quad_vao); quad_vao = 0; }
        if (quad_vbo) { glDeleteBuffers(1, &quad_vbo); quad_vbo = 0; }
        if (mesh_vao) { glDeleteVertexArrays(1, &mesh_vao); mesh_vao = 0; }
        if (mesh_vbo) { glDeleteBuffers(1, &mesh_vbo); mesh_vbo = 0; }
        if (mesh_ebo) { glDeleteBuffers(1, &mesh_ebo); mesh_ebo = 0; }

        DeleteRenderTarget(oes_blit_tex, oes_blit_fbo);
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

        if (mask_tex) { glDeleteTextures(1, &mask_tex); mask_tex = 0; }
        if (bg_tex) { glDeleteTextures(1, &bg_tex); bg_tex = 0; }
        if (lut_tex) { glDeleteTextures(1, &lut_tex); lut_tex = 0; }
        mask_w = mask_h = 0;
        bg_w = bg_h = 0;
        lut_w = lut_h = 0;
        last_mask_rev = bg_rev = lut_rev = 0;
    }

    void ReleaseCpuScratch() noexcept {
        std::vector<uint8_t>{}.swap(ema_mask);
        std::vector<uint8_t>{}.swap(upload_scratch);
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

    if (options.use_current_egl_context) {
        display_ = (options.external_display != EGL_NO_DISPLAY)
                       ? options.external_display
                       : eglGetCurrentDisplay();
        context_ = eglGetCurrentContext();
        surface_ = eglGetCurrentSurface(EGL_DRAW);
        if (display_ == EGL_NO_DISPLAY || context_ == EGL_NO_CONTEXT) {
            return false;
        }
        owns_context_ = false;
        owns_surface_ = false;
    } else {
        display_ = (options.external_display != EGL_NO_DISPLAY)
                       ? options.external_display
                       : eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (display_ == EGL_NO_DISPLAY) {
            return false;
        }
        if (!eglInitialize(display_, nullptr, nullptr)) {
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
                return false;
            }
        }

        const EGLint ctx_attrs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        context_ = eglCreateContext(display_, cfg, EGL_NO_CONTEXT, ctx_attrs);
        if (context_ == EGL_NO_CONTEXT) {
            return false;
        }
        owns_context_ = true;

        if (!has_surfaceless) {
            const EGLint pb_attrs[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
            surface_ = eglCreatePbufferSurface(display_, cfg, pb_attrs);
            if (surface_ == EGL_NO_SURFACE) {
                return false;
            }
            owns_surface_ = true;
        }
    }

    ScopedEglContext ctx_guard(display_, surface_, context_, owns_context_, restore_prev_context_);
    if (!ctx_guard.valid()) {
        return false;
    }

    const char* gl_exts = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
    supports_external_essl3_ = HasExtensionToken(gl_exts, "GL_OES_EGL_image_external_essl3");

    bridge_ = CreatePlatformGles3SurfaceBridge(display_);
    if (!bridge_) {
        return false;
    }

    impl_ = std::make_unique<Impl>();
    impl_->stats.max_pool_slots = max_pool_slots_;
    return EnsureShaders();
}

bool Gles3EffectRenderer::EnsureShaders() {
    if (!impl_) {
        return false;
    }
    if (impl_->pass2_prog != 0) {
        return true;
    }

    if (supports_external_essl3_) {
        const std::string fs_oes = BuildPass1FragmentShader300(true);
        impl_->pass1_oes_prog = LinkProgram(kPass1Vs300, fs_oes.c_str());
        if (impl_->pass1_oes_prog) {
            Impl::QueryPass1Locs(impl_->pass1_oes_prog, impl_->pass1_oes_locs);
        } else {
            supports_external_essl3_ = false;
        }
    }

    const std::string fs_2d = BuildPass1FragmentShader300(false);
    impl_->pass1_2d_prog = LinkProgram(kPass1Vs300, fs_2d.c_str());
    if (!impl_->pass1_2d_prog) {
        return false;
    }
    Impl::QueryPass1Locs(impl_->pass1_2d_prog, impl_->pass1_2d_locs);

    if (!supports_external_essl3_) {
        impl_->oes_blit_prog = LinkProgram(kOesBlitVs100, kOesBlitFs100);
        if (impl_->oes_blit_prog) {
            impl_->oes_blit_tex_loc = glGetUniformLocation(impl_->oes_blit_prog, "u_tex");
        }
    }

    impl_->pass2_prog = LinkProgram(kPass2Vs300, kPass2Fs300);
    if (!impl_->pass2_prog) {
        return false;
    }
    impl_->pass2_locs.pass1_tex = glGetUniformLocation(impl_->pass2_prog, "u_pass1_tex");
    impl_->pass2_locs.mask_tex = glGetUniformLocation(impl_->pass2_prog, "u_mask_tex");
    impl_->pass2_locs.left_eye = glGetUniformLocation(impl_->pass2_prog, "u_left_eye");
    impl_->pass2_locs.right_eye = glGetUniformLocation(impl_->pass2_prog, "u_right_eye");
    impl_->pass2_locs.inv_aspect = glGetUniformLocation(impl_->pass2_prog, "u_inv_aspect");
    impl_->pass2_locs.has_mask = glGetUniformLocation(impl_->pass2_prog, "u_has_mask");

    impl_->kawase_down_prog = LinkProgram(kFullscreenQuadVs300, kKawaseDownFs300);
    impl_->kawase_up_prog = LinkProgram(kFullscreenQuadVs300, kKawaseUpFs300);
    if (!impl_->kawase_down_prog || !impl_->kawase_up_prog) {
        return false;
    }
    impl_->kawase_down_tex_loc = glGetUniformLocation(impl_->kawase_down_prog, "u_tex");
    impl_->kawase_down_halfpixel_loc = glGetUniformLocation(impl_->kawase_down_prog, "u_halfpixel");
    impl_->kawase_down_offset_loc = glGetUniformLocation(impl_->kawase_down_prog, "u_offset");
    impl_->kawase_up_tex_loc = glGetUniformLocation(impl_->kawase_up_prog, "u_tex");
    impl_->kawase_up_halfpixel_loc = glGetUniformLocation(impl_->kawase_up_prog, "u_halfpixel");
    impl_->kawase_up_offset_loc = glGetUniformLocation(impl_->kawase_up_prog, "u_offset");

    impl_->pass3_prog = LinkProgram(kFullscreenQuadVs300, kPass3CompositeFs300);
    if (!impl_->pass3_prog) {
        return false;
    }
    impl_->pass3_locs.pass2_tex = glGetUniformLocation(impl_->pass3_prog, "u_pass2_tex");
    impl_->pass3_locs.bg_tex = glGetUniformLocation(impl_->pass3_prog, "u_bg_tex");
    impl_->pass3_locs.texel_size = glGetUniformLocation(impl_->pass3_prog, "u_texel_size");
    impl_->pass3_locs.bg_uv_scale = glGetUniformLocation(impl_->pass3_prog, "u_bg_uv_scale");
    impl_->pass3_locs.bg_uv_offset = glGetUniformLocation(impl_->pass3_prog, "u_bg_uv_offset");
    impl_->pass3_locs.edge_feather = glGetUniformLocation(impl_->pass3_prog, "u_edge_feather");
    impl_->pass3_locs.vb_mode = glGetUniformLocation(impl_->pass3_prog, "u_vb_mode");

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
    uint32_t width, uint32_t height, bool need_kawase, bool need_pingpong) {
    if (!impl_ || width == 0 || height == 0) {
        return false;
    }
    const bool size_changed = (impl_->target_w != width || impl_->target_h != height);
    if (size_changed) {
        CreateRenderTargetTexture(impl_->pass1_tex, impl_->pass1_fbo, width, height);
        CreateRenderTargetTexture(impl_->pass2_tex, impl_->pass2_fbo, width, height);
        DeleteRenderTarget(impl_->oes_blit_tex, impl_->oes_blit_fbo);
        DeleteRenderTarget(impl_->pass2_pingpong_tex, impl_->pass2_pingpong_fbo);
        for (uint32_t i = 0; i < kMaxKawaseLevels; ++i) {
            DeleteRenderTarget(impl_->kawase_tex[i], impl_->kawase_fbo[i]);
            impl_->kawase_w[i] = 0;
            impl_->kawase_h[i] = 0;
        }
        impl_->target_w = width;
        impl_->target_h = height;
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

    const bool seg_active =
        (cfg.virtual_background.mode == VirtualBackgroundMode::Blur ||
         cfg.virtual_background.mode == VirtualBackgroundMode::Image) &&
        params.segmentation_mask.IsValid();

    const bool need_kawase =
        seg_active &&
        (cfg.virtual_background.mode == VirtualBackgroundMode::Blur ||
         (cfg.virtual_background.mode == VirtualBackgroundMode::Image && !params.virtual_bg_image.IsValid()));

    const FaceReshapeMeshOutput* mesh = params.reshape_mesh;
    const uint32_t active_faces = (mesh != nullptr) ? std::min(mesh->active_face_count, kMaxReshapeFaces) : 0u;
    const bool reshape_active =
        cfg.reshape.enabled && mesh != nullptr && active_faces > 0 && mesh->has_any_deformation;
    const bool need_pingpong = reshape_active && active_faces == 2 && mesh->faces[1].has_deformation;

    if (!EnsurePassTargets(dst_width, dst_height, need_kawase, need_pingpong)) {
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

    // Prepare optional LUT & Segmentation Mask & Virtual BG textures
    const bool has_lut =
        cfg.beauty.enabled && cfg.beauty.lut_strength > 1e-4f && params.hald_clut_image.IsValid();
    if (has_lut) {
        UploadRgbaTexture2D(
            impl_->lut_tex, impl_->lut_w, impl_->lut_h, impl_->lut_rev,
            params.hald_clut_image, impl_->upload_scratch);
    }
    if (seg_active) {
        impl_->UpdateMaskTexture(params.segmentation_mask, params.mask_temporal_alpha);
    } else if (!impl_->ema_mask.empty()) {
        // Reclaim EMA buffer capacity immediately when segmentation turns off.
        std::vector<uint8_t>{}.swap(impl_->ema_mask);
        impl_->last_mask_rev = 0;
    }

    const bool has_bg_img =
        seg_active &&
        cfg.virtual_background.mode == VirtualBackgroundMode::Image &&
        params.virtual_bg_image.IsValid();
    if (has_bg_img) {
        UploadRgbaTexture2D(
            impl_->bg_tex, impl_->bg_w, impl_->bg_h, impl_->bg_rev,
            params.virtual_bg_image, impl_->upload_scratch);
    }

    // -------------------------------------------------------------------------
    // Pass 1: Skin Beauty (smooth / whiten / rosiness / sharpen + Hald CLUT)
    //         with FaceProtectionRegions from W1-A2
    // -------------------------------------------------------------------------
    const uint64_t t_p1_start = NowMicros();
    const bool use_oes_prog = (pass1_src_target == GL_TEXTURE_EXTERNAL_OES);
    const GLuint p1_prog = use_oes_prog ? impl_->pass1_oes_prog : impl_->pass1_2d_prog;
    const auto& p1_loc = use_oes_prog ? impl_->pass1_oes_locs : impl_->pass1_2d_locs;

    glBindFramebuffer(GL_FRAMEBUFFER, impl_->pass1_fbo);
    glViewport(0, 0, static_cast<GLsizei>(dst_width), static_cast<GLsizei>(dst_height));
    glUseProgram(p1_prog);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(pass1_src_target, pass1_src_tex);
    glUniform1i(p1_loc.input_tex, 0);

    if (has_lut && impl_->lut_tex != 0) {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, impl_->lut_tex);
        glUniform1i(p1_loc.lut_tex, 1);
        glUniform1i(p1_loc.has_lut, 1);
    } else {
        glUniform1i(p1_loc.has_lut, 0);
    }

    int rot_mode = 0;
    if (rotation_degrees == 90u) rot_mode = 1;
    else if (rotation_degrees == 180u) rot_mode = 2;
    else if (rotation_degrees == 270u) rot_mode = 3;

    glUniform2f(p1_loc.uv_scale, pass1_uv_scale_x, pass1_uv_scale_y);
    glUniform1i(p1_loc.rotation_mode, rot_mode);
    glUniform1f(p1_loc.mirror_h, params.mirror_horizontal ? 1.0f : 0.0f);
    glUniform2f(p1_loc.texel_size,
                1.0f / static_cast<float>(src_width),
                1.0f / static_cast<float>(src_height));
    glUniform2f(p1_loc.uv_max,
                std::clamp(pass1_uv_scale_x, 0.0f, 1.0f),
                std::clamp(pass1_uv_scale_y, 0.0f, 1.0f));

    const bool beauty_on = cfg.beauty.enabled;
    glUniform1f(p1_loc.smooth, beauty_on ? cfg.beauty.smooth : 0.0f);
    glUniform1f(p1_loc.whiten, beauty_on ? cfg.beauty.whiten : 0.0f);
    glUniform1f(p1_loc.rosiness, beauty_on ? cfg.beauty.rosiness : 0.0f);
    glUniform1f(p1_loc.sharpen, beauty_on ? cfg.beauty.sharpen : 0.0f);
    glUniform1f(p1_loc.lut_strength, (beauty_on && has_lut) ? cfg.beauty.lut_strength : 0.0f);

    std::array<float, kMaxProtectionEllipses * 4> protect_cr{};
    std::array<float, kMaxProtectionEllipses * 2> protect_rot{};
    int protect_count = 0;
    if (mesh != nullptr && active_faces > 0) {
        auto push_ellipse = [&](const FeatureProtectionEllipse& e) noexcept {
            if (protect_count >= static_cast<int>(kMaxProtectionEllipses) ||
                e.radius_x <= 1e-4f || e.radius_y <= 1e-4f) {
                return;
            }
            const int idx = protect_count++;
            protect_cr[idx * 4 + 0] = e.center_x;
            protect_cr[idx * 4 + 1] = e.center_y;
            protect_cr[idx * 4 + 2] = 1.0f / e.radius_x;
            protect_cr[idx * 4 + 3] = 1.0f / e.radius_y;
            protect_rot[idx * 2 + 0] = std::cos(e.angle_rad);
            protect_rot[idx * 2 + 1] = std::sin(e.angle_rad);
        };
        for (uint32_t f = 0; f < active_faces; ++f) {
            const auto& prot = mesh->faces[f].protection;
            push_ellipse(prot.left_eye);
            push_ellipse(prot.right_eye);
            push_ellipse(prot.left_brow);
            push_ellipse(prot.right_brow);
            push_ellipse(prot.mouth);
            push_ellipse(prot.nostrils);
        }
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

    if (!reshape_active && !seg_active) {
        // Fast path: no reshape AND no segmentation needed; skip Pass 2 and Pass 3 composite blur
        // by blitting Pass 1 directly or using Pass 3 passthrough from pass1_tex.
        pass2_out_tex = impl_->pass1_tex;
        bypassed_pass2 = true;
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, impl_->pass2_fbo);
        glViewport(0, 0, static_cast<GLsizei>(dst_width), static_cast<GLsizei>(dst_height));
        glUseProgram(impl_->pass2_prog);
        glUniform1f(impl_->pass2_locs.inv_aspect,
                    static_cast<float>(dst_height) / static_cast<float>(dst_width));

        if (seg_active && impl_->mask_tex != 0) {
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, impl_->mask_tex);
            glUniform1i(impl_->pass2_locs.mask_tex, 1);
            glUniform1i(impl_->pass2_locs.has_mask, 1);
        } else {
            glUniform1i(impl_->pass2_locs.has_mask, 0);
        }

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

                if (mask_mode == 1 && seg_active && impl_->mask_tex != 0) {
                    glActiveTexture(GL_TEXTURE1);
                    glBindTexture(GL_TEXTURE_2D, impl_->mask_tex);
                    glUniform1i(impl_->pass2_locs.mask_tex, 1);
                    glUniform1i(impl_->pass2_locs.has_mask, 1);
                } else if (mask_mode == 2 && seg_active) {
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
                // Sample pass2_tex.a (which already holds Face 0's warped mask) so Face 1 warps both
                // color and the segmentation mask synchronously without losing Face 0's region.
                draw_face_mesh(mesh->faces[1], impl_->pass2_tex, impl_->pass2_pingpong_fbo, 2);
                pass2_out_tex = impl_->pass2_pingpong_tex;
            }
        }
    }
    const uint64_t t_p2_end = NowMicros();

    // -------------------------------------------------------------------------
    // Pass 3: Dual-Kawase Background Blur + Guided Bilateral Mask Feathering
    //         & Virtual Background Image Compositing into final_fbo
    // -------------------------------------------------------------------------
    const uint64_t t_p3_start = t_p2_end;
    GLuint bg_composite_tex = pass2_out_tex;
    int vb_mode_int = 0;

    if (seg_active) {
        if (has_bg_img && impl_->bg_tex != 0) {
            bg_composite_tex = impl_->bg_tex;
            vb_mode_int = 2;
        } else if (need_kawase) {
            // Dual-Kawase downsample + upsample on pass1_tex (unwarped original background)
            const float strength = std::clamp(cfg.virtual_background.blur_strength, 0.05f, 1.0f);
            const uint32_t levels = std::clamp(
                static_cast<uint32_t>(std::lround(1.0f + strength * 3.0f)),
                1u,
                kMaxKawaseLevels);
            const float offset = 0.75f + 1.75f * strength;

            glBindVertexArray(impl_->quad_vao);
            glUseProgram(impl_->kawase_down_prog);
            glUniform1f(impl_->kawase_down_offset_loc, offset);

            GLuint src_tex = impl_->pass1_tex;
            uint32_t src_w = dst_width;
            uint32_t src_h = dst_height;
            for (uint32_t i = 0; i < levels; ++i) {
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

            if (levels > 1) {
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
    glUniform1i(impl_->pass3_locs.vb_mode, vb_mode_int);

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
