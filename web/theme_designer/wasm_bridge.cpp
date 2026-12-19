// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/visual_effects/effect.h"
#include "src/visual_effects/theme_package.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

#ifdef __EMSCRIPTEN__
#include <GLES2/gl2.h>
#include <emscripten/emscripten.h>
#include <emscripten/html5.h>
#include "src/visual_effects/renderer.h"
#define COHAVORA_WASM_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define COHAVORA_WASM_EXPORT
#endif

namespace {

using namespace Cohavora::Effects;

void writeCString(char *buf, size_t cap, std::string_view text) {
  if (!buf || cap == 0)
    return;
  const size_t n = std::min(text.size(), cap - 1);
  if (n > 0)
    std::memcpy(buf, text.data(), n);
  buf[n] = '\0';
}

void writeValidationError(char *buf, size_t cap, const ValidationResult &res) {
  if (res.ok) {
    writeCString(buf, cap, "");
    return;
  }
  const std::string combined = res.errorCode.empty()
                                   ? res.safeMessage
                                   : (res.errorCode + ": " + res.safeMessage);
  writeCString(buf, cap, combined);
}

const char *tonePolicyToStr(TonePolicy tp) {
  switch (tp) {
  case TonePolicy::ForceLight: return "forceLight";
  case TonePolicy::ForceDark: return "forceDark";
  case TonePolicy::ForceTeal: return "forceTeal";
  case TonePolicy::Auto:
  default: return "auto";
  }
}

struct WasmMotionContext {
  Motion motion;
  Palette palette = Palette::resolve(Color::rgb(0xFF171A20u), Color::rgb(0xFF65B5FFu));
  bool busy = false;
};

int g_nextMotionId = 1;
std::unordered_map<int, std::unique_ptr<WasmMotionContext>> g_motions;

template <typename T>
T clampEnum(int val, int maxVal, T fallback) {
  if (val < 0 || val > maxVal)
    return fallback;
  return static_cast<T>(val);
}

#ifdef __EMSCRIPTEN__
struct EmscriptenGL {
  static constexpr auto glCreateShader = &::glCreateShader;
  static constexpr auto glShaderSource = &::glShaderSource;
  static constexpr auto glCompileShader = &::glCompileShader;
  static constexpr auto glGetShaderiv = &::glGetShaderiv;
  static constexpr auto glDeleteShader = &::glDeleteShader;
  static constexpr auto glCreateProgram = &::glCreateProgram;
  static constexpr auto glAttachShader = &::glAttachShader;
  static constexpr auto glBindAttribLocation = &::glBindAttribLocation;
  static constexpr auto glLinkProgram = &::glLinkProgram;
  static constexpr auto glGetProgramiv = &::glGetProgramiv;
  static constexpr auto glDeleteProgram = &::glDeleteProgram;
  static constexpr auto glGetUniformLocation = &::glGetUniformLocation;
  static constexpr auto glGenBuffers = &::glGenBuffers;
  static constexpr auto glBindBuffer = &::glBindBuffer;
  static constexpr auto glBufferData = &::glBufferData;
  static constexpr auto glGetError = &::glGetError;
  static constexpr auto glDeleteBuffers = &::glDeleteBuffers;
  static constexpr auto glDisable = &::glDisable;
  static constexpr auto glUseProgram = &::glUseProgram;
  static constexpr auto glEnableVertexAttribArray = &::glEnableVertexAttribArray;
  static constexpr auto glVertexAttribPointer = &::glVertexAttribPointer;
  static constexpr auto glUniform4f = &::glUniform4f;
  static constexpr auto glUniform4fv = &::glUniform4fv;
  static constexpr auto glUniform3f = &::glUniform3f;
  static constexpr auto glUniform2f = &::glUniform2f;
  static constexpr auto glUniform1i = &::glUniform1i;
  static constexpr auto glDrawArrays = &::glDrawArrays;
  static constexpr auto glEnable = &::glEnable;
  static constexpr auto glBlendFuncSeparate = &::glBlendFuncSeparate;
  static constexpr auto glDisableVertexAttribArray = &::glDisableVertexAttribArray;
  static constexpr auto glGenTextures = &::glGenTextures;
  static constexpr auto glBindTexture = &::glBindTexture;
  static constexpr auto glTexImage2D = &::glTexImage2D;
  static constexpr auto glTexParameteri = &::glTexParameteri;
  static constexpr auto glDeleteTextures = &::glDeleteTextures;
  static constexpr auto glActiveTexture = &::glActiveTexture;
};

struct WasmCanvasContext {
  EMSCRIPTEN_WEBGL_CONTEXT_HANDLE webgl = 0;
  EmscriptenGL gl{};
  Renderer renderer;
  Renderer::Cache cache;
  bool hasPkg = false;
  ThemePackage customPkg{};
};

int g_nextCanvasId = 1;
std::unordered_map<int, std::unique_ptr<WasmCanvasContext>> g_canvases;
#endif

} // namespace

extern "C" {

COHAVORA_WASM_EXPORT int cohavora_fx_wasm_version() {
  return 1;
}

COHAVORA_WASM_EXPORT int cohavora_fx_validate_json(const char *json_utf8,
                                                   char *err_buf,
                                                   size_t err_cap) {
  if (!json_utf8) {
    writeCString(err_buf, err_cap, "NULL_INPUT: Theme JSON pointer is null.");
    return 0;
  }
  ThemePackage pkg;
  const auto res = parseThemePackageFromJson(std::string_view(json_utf8), pkg);
  writeValidationError(err_buf, err_cap, res);
  return res.ok ? 1 : 0;
}

COHAVORA_WASM_EXPORT int cohavora_fx_encode_share_code_from_json(
    const char *json_utf8, char *out_buf, size_t out_cap, char *err_buf,
    size_t err_cap) {
  if (!json_utf8) {
    writeCString(err_buf, err_cap, "NULL_INPUT: Theme JSON pointer is null.");
    return 0;
  }
  ThemePackage pkg;
  const auto res = parseThemePackageFromJson(std::string_view(json_utf8), pkg);
  if (!res.ok) {
    writeValidationError(err_buf, err_cap, res);
    return 0;
  }
  const std::string code = encodeThemeShareCode(pkg);
  if (code.empty()) {
    writeCString(err_buf, err_cap,
                 "ENCODE_FAILED: Failed to compress or encode share code within 16384 chars.");
    return 0;
  }
  if (!out_buf || code.size() >= out_cap) {
    writeCString(err_buf, err_cap, "BUFFER_TOO_SMALL: Output buffer too small.");
    return 0;
  }
  writeCString(out_buf, out_cap, code);
  writeCString(err_buf, err_cap, "");
  return int(code.size());
}

COHAVORA_WASM_EXPORT int cohavora_fx_decode_share_code_info(
    const char *code_utf8, char *out_json_buf, size_t out_cap, char *err_buf,
    size_t err_cap) {
  if (!code_utf8) {
    writeCString(err_buf, err_cap, "NULL_INPUT: Share code pointer is null.");
    return 0;
  }
  ThemePackage pkg;
  const auto res = parseThemeShareCode(std::string_view(code_utf8), pkg);
  if (!res.ok) {
    writeValidationError(err_buf, err_cap, res);
    return 0;
  }

  int totalParticles = 0;
  for (const auto &layer : pkg.layers)
    totalParticles += layer.count;

  nlohmann::json summary = nlohmann::json::object();
  summary["version"] = pkg.version;
  summary["id"] = pkg.id;
  summary["name"] = pkg.name;
  summary["author"] = pkg.author;
  summary["tonePolicy"] = tonePolicyToStr(pkg.tonePolicy);
  summary["backgroundRgb"] = pkg.backgroundRgb;
  summary["layerCount"] = pkg.layers.size();
  summary["totalParticles"] = totalParticles;
  const std::string dumped = summary.dump();
  if (!out_json_buf || dumped.size() >= out_cap) {
    writeCString(err_buf, err_cap, "BUFFER_TOO_SMALL: Summary buffer too small.");
    return 0;
  }
  writeCString(out_json_buf, out_cap, dumped);
  writeCString(err_buf, err_cap, "");
  return int(dumped.size());
}

COHAVORA_WASM_EXPORT int cohavora_fx_compute_luminance_rgba(
    const uint8_t *rgba, int width, int height, float *out_mean, float *out_var,
    float *out_scrim) {
  if (!rgba || width <= 0 || height <= 0)
    return 0;
  const uint64_t totalPx = uint64_t(width) * uint64_t(height);
  if (totalPx == 0 || totalPx > uint64_t(kMaxImagePixels))
    return 0;
  const auto stats = computeLuminanceStatsRgba(rgba, width, height);
  if (out_mean)
    *out_mean = stats.meanLuma;
  if (out_var)
    *out_var = stats.variance;
  if (out_scrim)
    *out_scrim = stats.recommendedMinScrim;
  return 1;
}

COHAVORA_WASM_EXPORT int cohavora_fx_scene_profile(int scene, int mobile,
                                                   float *out_6_floats) {
  if (!out_6_floats)
    return 0;
  const Scene sc = clampEnum<Scene>(scene, int(Scene::RoomPerimeter), Scene::Login);
  const Profile p = profile(sc, mobile != 0);
  out_6_floats[0] = float(p.particles);
  out_6_floats[1] = float(p.curves);
  out_6_floats[2] = float(p.stars);
  out_6_floats[3] = float(p.idleFps);
  out_6_floats[4] = float(p.activeFps);
  out_6_floats[5] = p.strength;
  return 1;
}

COHAVORA_WASM_EXPORT int cohavora_fx_frame_fps(int scene, int mode, int state,
                                               int quality, int mobile,
                                               float influence, float elapsed,
                                               int busy) {
  Frame f;
  f.scene = clampEnum<Scene>(scene, int(Scene::RoomPerimeter), Scene::Login);
  f.mode = clampEnum<Mode>(mode, int(Mode::Custom), Mode::Nebula);
  f.state = clampEnum<State>(state, int(State::Suspended), State::Idle);
  f.quality = clampEnum<Quality>(quality, int(Quality::Disabled), Quality::High);
  f.mobile = (mobile != 0);
  f.influence = influence;
  f.elapsed = elapsed;
  return f.fps(busy != 0);
}

COHAVORA_WASM_EXPORT int cohavora_fx_motion_create() {
  const int id = g_nextMotionId++;
  g_motions.emplace(id, std::make_unique<WasmMotionContext>());
  return id;
}

COHAVORA_WASM_EXPORT void cohavora_fx_motion_destroy(int handle) {
  g_motions.erase(handle);
}

COHAVORA_WASM_EXPORT int cohavora_fx_motion_configure(
    int handle, int scene, int mode, int state, int quality, int mobile,
    uint32_t surface_argb, uint32_t accent_argb, float trail_reach_scale,
    int busy) {
  auto it = g_motions.find(handle);
  if (it == g_motions.end())
    return 0;
  auto &ctx = *it->second;
  ctx.motion.frame.scene =
      clampEnum<Scene>(scene, int(Scene::RoomPerimeter), Scene::Login);
  ctx.motion.frame.mode = clampEnum<Mode>(mode, int(Mode::Custom), Mode::Nebula);
  const State nextState =
      clampEnum<State>(state, int(State::Suspended), State::Idle);
  if (ctx.motion.frame.state != nextState)
    ctx.motion.change(nextState);
  ctx.motion.frame.quality =
      clampEnum<Quality>(quality, int(Quality::Disabled), Quality::High);
  ctx.motion.frame.mobile = (mobile != 0);
  ctx.motion.trailReachScale = std::clamp(trail_reach_scale, 0.1f, 4.0f);
  ctx.palette = Palette::resolve(Color::rgb(surface_argb), Color::rgb(accent_argb));
  ctx.busy = (busy != 0);
  return 1;
}

COHAVORA_WASM_EXPORT void cohavora_fx_motion_point(int handle, float x, float y,
                                                   int active) {
  auto it = g_motions.find(handle);
  if (it == g_motions.end())
    return;
  it->second->motion.point(x, y, active != 0);
}

COHAVORA_WASM_EXPORT void cohavora_fx_motion_advance(int handle, float seconds) {
  auto it = g_motions.find(handle);
  if (it == g_motions.end())
    return;
  it->second->motion.advance(seconds);
}

// Writes 16 header floats + kMaxTrailPoints * 4 floats (total 112 floats):
// [0..3]:  frame.x, frame.y, frame.influence, frame.elapsed
// [4..7]:  surface.r, surface.g, surface.b, palette.dark
// [8..11]: accent.r, accent.g, accent.b, profile.strength
// [12..15]: light.r, light.g, light.b, float(fps)
// [16..111]: uTrail[0..23] (x, y, age, strength)
COHAVORA_WASM_EXPORT int cohavora_fx_motion_read_state(int handle,
                                                       float *out_112_floats) {
  if (!out_112_floats)
    return 0;
  auto it = g_motions.find(handle);
  if (it == g_motions.end())
    return 0;
  const auto &ctx = *it->second;
  const auto &f = ctx.motion.frame;
  const auto prof = profile(f.scene, f.mobile);
  out_112_floats[0] = f.x;
  out_112_floats[1] = f.y;
  out_112_floats[2] = f.influence;
  out_112_floats[3] = f.elapsed;
  out_112_floats[4] = ctx.palette.surface.r;
  out_112_floats[5] = ctx.palette.surface.g;
  out_112_floats[6] = ctx.palette.surface.b;
  out_112_floats[7] = ctx.palette.dark;
  out_112_floats[8] = ctx.palette.accent.r;
  out_112_floats[9] = ctx.palette.accent.g;
  out_112_floats[10] = ctx.palette.accent.b;
  out_112_floats[11] = prof.strength;
  out_112_floats[12] = ctx.palette.light.r;
  out_112_floats[13] = ctx.palette.light.g;
  out_112_floats[14] = ctx.palette.light.b;
  out_112_floats[15] = float(f.fps(ctx.busy));
  for (int i = 0; i < Motion::kMaxTrailPoints; ++i) {
    const size_t base = 16u + size_t(i) * 4u;
    const auto &tp = ctx.motion.trail[size_t(i)];
    out_112_floats[base + 0] = tp.x;
    out_112_floats[base + 1] = tp.y;
    out_112_floats[base + 2] = tp.age;
    out_112_floats[base + 3] = tp.strength;
  }
  return 1;
}

#ifdef __EMSCRIPTEN__

COHAVORA_WASM_EXPORT int cohavora_fx_canvas_attach(const char *canvas_selector) {
  if (!canvas_selector || canvas_selector[0] == '\0')
    return 0;
  EmscriptenWebGLContextAttributes attrs;
  emscripten_webgl_init_context_attributes(&attrs);
  attrs.alpha = 1;
  attrs.depth = 0;
  attrs.stencil = 0;
  attrs.antialias = 1;
  attrs.premultipliedAlpha = 1;
  attrs.preserveDrawingBuffer = 0;
  attrs.majorVersion = 2;
  attrs.minorVersion = 0;

  EMSCRIPTEN_WEBGL_CONTEXT_HANDLE handle =
      emscripten_webgl_create_context(canvas_selector, &attrs);
  if (handle <= 0) {
    attrs.majorVersion = 1;
    handle = emscripten_webgl_create_context(canvas_selector, &attrs);
  }
  if (handle <= 0)
    return 0;
  if (emscripten_webgl_make_context_current(handle) != EMSCRIPTEN_RESULT_SUCCESS) {
    emscripten_webgl_destroy_context(handle);
    return 0;
  }

  auto ctx = std::make_unique<WasmCanvasContext>();
  ctx->webgl = handle;
  if (!ctx->renderer.initialize(ctx->gl, ctx->cache, false)) {
    emscripten_webgl_destroy_context(handle);
    return 0;
  }
  const int id = g_nextCanvasId++;
  g_canvases.emplace(id, std::move(ctx));
  return id;
}

COHAVORA_WASM_EXPORT int cohavora_fx_canvas_set_json(int canvas_id,
                                                     const char *json_utf8) {
  auto it = g_canvases.find(canvas_id);
  if (it == g_canvases.end())
    return 0;
  auto &ctx = *it->second;
  if (emscripten_webgl_make_context_current(ctx.webgl) != EMSCRIPTEN_RESULT_SUCCESS)
    return 0;
  if (!json_utf8 || json_utf8[0] == '\0') {
    ctx.hasPkg = false;
    ctx.customPkg = ThemePackage{};
    ctx.renderer.setCustomPackage(ctx.gl, nullptr);
    return 1;
  }
  ThemePackage parsed;
  const auto res = parseThemePackageFromJson(std::string_view(json_utf8), parsed);
  if (!res.ok)
    return 0;
  ctx.customPkg = std::move(parsed);
  ctx.hasPkg = true;
  ctx.renderer.setCustomPackage(ctx.gl, &ctx.customPkg);
  return 1;
}

COHAVORA_WASM_EXPORT int cohavora_fx_canvas_render(
    int canvas_id, int motion_id, float width, float height, float time,
    float dpr, float global_intensity, float trail_reach_scale) {
  auto cit = g_canvases.find(canvas_id);
  auto mit = g_motions.find(motion_id);
  if (cit == g_canvases.end() || mit == g_motions.end())
    return 0;
  auto &c = *cit->second;
  auto &m = *mit->second;
  if (emscripten_webgl_make_context_current(c.webgl) != EMSCRIPTEN_RESULT_SUCCESS)
    return 0;
  const float safeDpr = std::max(0.5f, dpr);
  const int fbW = std::max(1, int(std::round(width * safeDpr)));
  const int fbH = std::max(1, int(std::round(height * safeDpr)));
  glViewport(0, 0, fbW, fbH);
  DrawOptions opts;
  opts.dpr = safeDpr;
  opts.globalIntensity = global_intensity;
  opts.trailReachScale = trail_reach_scale;
  opts.trail = m.motion.trail.data();
  opts.trailCount = Motion::kMaxTrailPoints;
  c.renderer.drawWithOptions(c.gl, m.motion.frame, m.palette, width, height,
                             time, opts);
  return 1;
}

COHAVORA_WASM_EXPORT void cohavora_fx_canvas_detach(int canvas_id) {
  auto it = g_canvases.find(canvas_id);
  if (it == g_canvases.end())
    return;
  auto &c = *it->second;
  if (emscripten_webgl_make_context_current(c.webgl) == EMSCRIPTEN_RESULT_SUCCESS) {
    c.renderer.release(c.gl);
  }
  emscripten_webgl_destroy_context(c.webgl);
  g_canvases.erase(it);
}

#else

COHAVORA_WASM_EXPORT int cohavora_fx_canvas_attach(const char *) { return 0; }
COHAVORA_WASM_EXPORT int cohavora_fx_canvas_set_json(int, const char *) { return 0; }
COHAVORA_WASM_EXPORT int cohavora_fx_canvas_render(int, int, float, float, float, float, float, float) { return 0; }
COHAVORA_WASM_EXPORT void cohavora_fx_canvas_detach(int) {}

#endif

} // extern "C"
