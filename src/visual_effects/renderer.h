// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
// Include after the host's GL declarations. The host owns the current context.
#include "effect.h"
#include "shaders.h"
#if defined(COHAVORA_FX_HAS_WEBP) || defined(COHAVORA_FX_HAS_ZLIB) || \
    __has_include("src/visual_effects/theme_package.h")
#include "theme_package.h"
#define COHAVORA_FX_HAS_THEME_PKG 1
#else
#define COHAVORA_FX_HAS_THEME_PKG 0
namespace Cohavora::Effects {
struct ThemePackage;
}
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

namespace Cohavora::Effects {
namespace detail {
template <typename GL>
concept HasGlUniform4fv = requires(GL &gl, GLint loc, const GLfloat *ptr) {
  gl.glUniform4fv(loc, GLsizei(1), ptr);
};

template <typename GL>
concept HasGlUniform1i = requires(GL &gl, GLint loc, GLint val) {
  gl.glUniform1i(loc, val);
};

template <typename GL>
concept HasGlTextures = requires(GL &gl, GLuint *ids, const GLuint *cids, const void *px) {
  gl.glGenTextures(GLsizei(1), ids);
  gl.glBindTexture(GL_TEXTURE_2D, GLuint(0));
  gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
  gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  gl.glDeleteTextures(GLsizei(1), cids);
  gl.glActiveTexture(GL_TEXTURE0);
};
} // namespace detail

class Renderer {
  static constexpr size_t kMaxCustomTexSlots = 2;

  struct CustomTexSlot {
    GLuint tex = 0;
    int w = 0, h = 0;
    std::array<uint8_t, 32> sha256{};
    uint64_t lastUsed = 0;
    bool valid = false;
  };

  struct CustomQuadLocs {
    GLint layerKind = -1, origin = -1, viewport = -1, cornerClip = -1;
    GLint localSize = -1, time = -1, colorStart = -1, colorEnd = -1;
    GLint transform = -1, layerFx = -1, bezier01 = -1, bezier23 = -1;
    GLint bgTex = -1;
    std::array<GLint, 6> stops{};
    std::array<GLint, Motion::kMaxTrailPoints> trail{};
  };

  struct CustomParticleLocs {
    GLint localSize = -1, origin = -1, viewport = -1, cornerClip = -1;
    GLint time = -1, paramsA = -1, paramsB = -1, react = -1;
    GLint bezier01 = -1, bezier23 = -1, colorStart = -1, colorEnd = -1;
    std::array<GLint, Motion::kMaxTrailPoints> trail{};
  };

  struct Resources {
    GLuint program = 0, buffer = 0;
    GLuint customQuadProg = 0, customParticleProg = 0;
    GLint base = -1, accent = -1, light = -1, pointer = -1, size = -1;
    GLint action = -1;
    GLint cornerClip = -1, viewport = -1, origin = -1, style = -1;
    GLint customBg = -1, customGradA = -1, customGradB = -1;
    GLint customFx = -1, customFxColor = -1, bgTex = -1;
    std::array<GLint, Motion::kMaxTrailPoints> trail{};
    CustomQuadLocs quadLocs{};
    CustomParticleLocs partLocs{};
    int curves = 0, particles = 0, stars = 0;

    std::array<CustomTexSlot, kMaxCustomTexSlots> customTexSlots{};
    uint64_t customTexSeq = 0;
  };

  struct CustomState {
    bool active = false;
    bool hasImageAsset = false;
    bool texUploadFailed = false;
    std::array<uint8_t, 32> failedTexSha{};
    std::array<uint8_t, 32> sha256{};
    Color bgColor{0.016f, 0.067f, 0.125f};
    // Fallback summary for single-pass custom shader if multi-layer programs fail.
    Color gradStart{0.031f, 0.090f, 0.180f};
    Color gradEnd{0.157f, 0.200f, 0.388f};
    float gradOpacity = 0.f;
    float gradAngleRad = 2.268928f;
    Color fxRgb{0.337f, 0.706f, 0.914f};
    float imageOpacity = 1.f;
    float fxSpeed = 1.f;
    float fxSize = 1.f;
    float fxGlow = 0.65f;
    float fxReaction = 1.f;
    float timelineDurationSec = 8.f;
    bool timelineLoop = true;
#if COHAVORA_FX_HAS_THEME_PKG
    std::vector<LayerSpec> layers;
#endif
  };

  std::shared_ptr<Resources> resources_;
  CustomState custom_;

  static bool isNonZeroHash(const std::array<uint8_t, 32> &h) {
    return std::any_of(h.begin(), h.end(), [](uint8_t b) { return b != 0; });
  }

  static CustomTexSlot *findCustomTexSlot(Resources &res,
                                          const std::array<uint8_t, 32> &sha) {
    if (!isNonZeroHash(sha))
      return nullptr;
    for (auto &slot : res.customTexSlots) {
      if (slot.valid && slot.tex != 0 && slot.sha256 == sha)
        return &slot;
    }
    return nullptr;
  }

  static const CustomTexSlot *findCustomTexSlotConst(
      const Resources &res, const std::array<uint8_t, 32> &sha) {
    if (!isNonZeroHash(sha))
      return nullptr;
    for (const auto &slot : res.customTexSlots) {
      if (slot.valid && slot.tex != 0 && slot.sha256 == sha)
        return &slot;
    }
    return nullptr;
  }

  template <typename GL>
  static void deleteCustomTexSlot(GL &gl, CustomTexSlot &slot) {
    if constexpr (detail::HasGlTextures<GL>) {
      if (slot.tex != 0) {
        gl.glDeleteTextures(1, &slot.tex);
        slot.tex = 0;
      }
    }
    slot.w = 0;
    slot.h = 0;
    slot.sha256 = {};
    slot.lastUsed = 0;
    slot.valid = false;
  }

  template <typename GL>
  static void deleteAllCustomTextures(GL &gl, Resources &res) {
    for (auto &slot : res.customTexSlots)
      deleteCustomTexSlot(gl, slot);
  }

  template <typename GL>
  static GLuint compileProgram(GL &gl, const char *prefix, const char *vsSrc,
                               const char *fsSrc) {
    auto compile = [&](GLenum type, const char *source) {
      GLuint shader = gl.glCreateShader(type);
      const char *code[] = {prefix, source};
      gl.glShaderSource(shader, 2, code, nullptr);
      gl.glCompileShader(shader);
      GLint ok = 0;
      gl.glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
      if (!ok) {
        gl.glDeleteShader(shader);
        return GLuint(0);
      }
      return shader;
    };
    GLuint vs = compile(GL_VERTEX_SHADER, vsSrc);
    if (!vs)
      return 0;
    GLuint fs = compile(GL_FRAGMENT_SHADER, fsSrc);
    if (!fs) {
      gl.glDeleteShader(vs);
      return 0;
    }
    GLuint pr = gl.glCreateProgram();
    gl.glAttachShader(pr, vs);
    gl.glAttachShader(pr, fs);
    gl.glBindAttribLocation(pr, 0, "data");
    gl.glBindAttribLocation(pr, 1, "corner");
    gl.glLinkProgram(pr);
    gl.glDeleteShader(vs);
    gl.glDeleteShader(fs);
    GLint ok = 0;
    gl.glGetProgramiv(pr, GL_LINK_STATUS, &ok);
    if (!ok) {
      gl.glDeleteProgram(pr);
      return 0;
    }
    return pr;
  }

  template <typename GL>
  static void uploadTrailUniform(GL &gl,
                                 const std::array<GLint, Motion::kMaxTrailPoints> &locs,
                                 const GLfloat *trailData) {
    if constexpr (detail::HasGlUniform4fv<GL>) {
      if (locs[0] >= 0)
        gl.glUniform4fv(locs[0], Motion::kMaxTrailPoints, trailData);
    } else {
      for (int i = 0; i < Motion::kMaxTrailPoints; ++i) {
        if (locs[size_t(i)] >= 0)
          gl.glUniform4f(locs[size_t(i)], trailData[size_t(i) * 4 + 0],
                         trailData[size_t(i) * 4 + 1],
                         trailData[size_t(i) * 4 + 2],
                         trailData[size_t(i) * 4 + 3]);
      }
    }
  }

  template <typename GL>
  static void uploadStopsUniform(GL &gl, const std::array<GLint, 6> &locs,
                                 const GLfloat *stopData, int count) {
    if (count <= 0)
      return;
    const int n = (std::min)(count, 6);
    if constexpr (detail::HasGlUniform4fv<GL>) {
      if (locs[0] >= 0)
        gl.glUniform4fv(locs[0], n, stopData);
    } else {
      for (int i = 0; i < n; ++i) {
        if (locs[size_t(i)] >= 0)
          gl.glUniform4f(locs[size_t(i)], stopData[size_t(i) * 4 + 0],
                         stopData[size_t(i) * 4 + 1],
                         stopData[size_t(i) * 4 + 2],
                         stopData[size_t(i) * 4 + 3]);
      }
    }
  }

  template <typename GL>
  static void applyPremulBlendMode(GL &gl, BlendMode blend) {
    gl.glEnable(GL_BLEND);
    switch (blend) {
    case BlendMode::Additive:
      gl.glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
      break;
    case BlendMode::Screen:
      gl.glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_COLOR, GL_ONE,
                             GL_ONE_MINUS_SRC_ALPHA);
      break;
    case BlendMode::Multiply:
      gl.glBlendFuncSeparate(GL_DST_COLOR, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                             GL_ONE_MINUS_SRC_ALPHA);
      break;
    case BlendMode::Normal:
    default:
      gl.glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                             GL_ONE_MINUS_SRC_ALPHA);
      break;
    }
  }

  template <typename GL>
  static void bindMeshAttribs(GL &gl, GLuint buffer) {
    gl.glBindBuffer(GL_ARRAY_BUFFER, buffer);
    gl.glEnableVertexAttribArray(0);
    gl.glEnableVertexAttribArray(1);
    gl.glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
    gl.glVertexAttribPointer(
        1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
        reinterpret_cast<const void *>(offsetof(Vertex, u)));
  }

public:
  enum class Stage { Vertex, Fragment, Link, Buffer, Ready };
  Stage stage = Stage::Vertex;
  using Cache = std::weak_ptr<Resources>;

  template <typename GL> bool initialize(GL &gl, Cache &cache, bool core) {
    if (auto cached = cache.lock()) {
      resources_ = cached;
      stage = Stage::Ready;
      return true;
    }
    const char *prefix = core ? "#version 150\n" : "";
    auto compile = [&](GLenum type, const char *source) {
      GLuint shader = gl.glCreateShader(type);
      const char *code[] = {prefix, source};
      gl.glShaderSource(shader, 2, code, nullptr);
      gl.glCompileShader(shader);
      GLint ok = 0;
      gl.glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
      if (!ok) {
        gl.glDeleteShader(shader);
        return GLuint(0);
      }
      return shader;
    };
    stage = Stage::Vertex;
    auto vs = compile(GL_VERTEX_SHADER, vertexShader);
    if (!vs)
      return false;
    stage = Stage::Fragment;
    auto fs = compile(GL_FRAGMENT_SHADER, fragmentShader);
    if (!fs) {
      gl.glDeleteShader(vs);
      return false;
    }
    stage = Stage::Link;
    GLuint pr = gl.glCreateProgram();
    gl.glAttachShader(pr, vs);
    gl.glAttachShader(pr, fs);
    gl.glBindAttribLocation(pr, 0, "data");
    gl.glBindAttribLocation(pr, 1, "corner");
    gl.glLinkProgram(pr);
    gl.glDeleteShader(vs);
    gl.glDeleteShader(fs);
    GLint ok = 0;
    gl.glGetProgramiv(pr, GL_LINK_STATUS, &ok);
    if (!ok) {
      gl.glDeleteProgram(pr);
      return false;
    }
    stage = Stage::Buffer;
    auto res = std::make_shared<Resources>();
    res->program = pr;
    res->base = gl.glGetUniformLocation(pr, "base");
    res->accent = gl.glGetUniformLocation(pr, "accent");
    res->light = gl.glGetUniformLocation(pr, "lightColor");
    res->pointer = gl.glGetUniformLocation(pr, "pointer");
    res->size = gl.glGetUniformLocation(pr, "sizeInfo");
    res->action = gl.glGetUniformLocation(pr, "action");
    res->cornerClip = gl.glGetUniformLocation(pr, "uCornerClip");
    res->viewport = gl.glGetUniformLocation(pr, "uViewport");
    res->origin = gl.glGetUniformLocation(pr, "uOrigin");
    res->style = gl.glGetUniformLocation(pr, "uStyle");
    res->customBg = gl.glGetUniformLocation(pr, "uCustomBg");
    res->customGradA = gl.glGetUniformLocation(pr, "uCustomGradA");
    res->customGradB = gl.glGetUniformLocation(pr, "uCustomGradB");
    res->customFx = gl.glGetUniformLocation(pr, "uCustomFx");
    res->customFxColor = gl.glGetUniformLocation(pr, "uCustomFxColor");
    res->bgTex = gl.glGetUniformLocation(pr, "uBgTex");
    for (int i = 0; i < Motion::kMaxTrailPoints; ++i) {
      char name[16]{};
      std::snprintf(name, sizeof(name), "uTrail[%d]", i);
      res->trail[size_t(i)] = gl.glGetUniformLocation(pr, name);
    }

    // Optional multi-layer Custom shader programs; gracefully fall back if unavailable.
    res->customQuadProg =
        compileProgram(gl, prefix, customQuadVertexShader, customQuadFragmentShader);
    res->customParticleProg = compileProgram(gl, prefix, customParticleVertexShader,
                                             customParticleFragmentShader);
    if (res->customQuadProg && res->customParticleProg) {
      const GLuint qp = res->customQuadProg;
      res->quadLocs.localSize = gl.glGetUniformLocation(qp, "uLocalSize");
      res->quadLocs.origin = gl.glGetUniformLocation(qp, "uOrigin");
      res->quadLocs.layerKind = gl.glGetUniformLocation(qp, "uLayerKind");
      res->quadLocs.viewport = gl.glGetUniformLocation(qp, "uViewport");
      res->quadLocs.cornerClip = gl.glGetUniformLocation(qp, "uCornerClip");
      res->quadLocs.time = gl.glGetUniformLocation(qp, "uTime");
      res->quadLocs.colorStart = gl.glGetUniformLocation(qp, "uColorStart");
      res->quadLocs.colorEnd = gl.glGetUniformLocation(qp, "uColorEnd");
      res->quadLocs.transform = gl.glGetUniformLocation(qp, "uTransform");
      res->quadLocs.layerFx = gl.glGetUniformLocation(qp, "uLayerFx");
      res->quadLocs.bezier01 = gl.glGetUniformLocation(qp, "uBezier01");
      res->quadLocs.bezier23 = gl.glGetUniformLocation(qp, "uBezier23");
      res->quadLocs.bgTex = gl.glGetUniformLocation(qp, "uBgTex");
      for (int i = 0; i < 6; ++i) {
        char sname[16]{};
        std::snprintf(sname, sizeof(sname), "uStops[%d]", i);
        res->quadLocs.stops[size_t(i)] = gl.glGetUniformLocation(qp, sname);
      }
      for (int i = 0; i < Motion::kMaxTrailPoints; ++i) {
        char name[16]{};
        std::snprintf(name, sizeof(name), "uTrail[%d]", i);
        res->quadLocs.trail[size_t(i)] = gl.glGetUniformLocation(qp, name);
      }

      const GLuint pp = res->customParticleProg;
      res->partLocs.localSize = gl.glGetUniformLocation(pp, "uLocalSize");
      res->partLocs.origin = gl.glGetUniformLocation(pp, "uOrigin");
      res->partLocs.viewport = gl.glGetUniformLocation(pp, "uViewport");
      res->partLocs.cornerClip = gl.glGetUniformLocation(pp, "uCornerClip");
      res->partLocs.time = gl.glGetUniformLocation(pp, "uTime");
      res->partLocs.paramsA = gl.glGetUniformLocation(pp, "uParamsA");
      res->partLocs.paramsB = gl.glGetUniformLocation(pp, "uParamsB");
      res->partLocs.react = gl.glGetUniformLocation(pp, "uReact");
      res->partLocs.bezier01 = gl.glGetUniformLocation(pp, "uBezier01");
      res->partLocs.bezier23 = gl.glGetUniformLocation(pp, "uBezier23");
      res->partLocs.colorStart = gl.glGetUniformLocation(pp, "uColorStart");
      res->partLocs.colorEnd = gl.glGetUniformLocation(pp, "uColorEnd");
      for (int i = 0; i < Motion::kMaxTrailPoints; ++i) {
        char name[16]{};
        std::snprintf(name, sizeof(name), "uTrail[%d]", i);
        res->partLocs.trail[size_t(i)] = gl.glGetUniformLocation(pp, name);
      }
    } else {
      if (res->customQuadProg) {
        gl.glDeleteProgram(res->customQuadProg);
        res->customQuadProg = 0;
      }
      if (res->customParticleProg) {
        gl.glDeleteProgram(res->customParticleProg);
        res->customParticleProg = 0;
      }
    }

    Mesh mesh;
    res->curves = mesh.curves;
    res->particles = mesh.particles;
    res->stars = mesh.stars;
    gl.glGenBuffers(1, &res->buffer);
    gl.glBindBuffer(GL_ARRAY_BUFFER, res->buffer);
    gl.glBufferData(GL_ARRAY_BUFFER, mesh.vertices.size() * sizeof(Vertex),
                    mesh.vertices.data(), GL_STATIC_DRAW);
    gl.glBindBuffer(GL_ARRAY_BUFFER, 0);
    resources_ = res;
    if (!res->buffer || gl.glGetError() != GL_NO_ERROR) {
      if (res->customQuadProg)
        gl.glDeleteProgram(res->customQuadProg);
      if (res->customParticleProg)
        gl.glDeleteProgram(res->customParticleProg);
      gl.glDeleteProgram(pr);
      gl.glDeleteBuffers(1, &res->buffer);
      resources_.reset();
      return false;
    }
    cache = res;
    stage = Stage::Ready;
    return true;
  }

  template <typename GL> void release(GL &gl) {
    if (resources_ && resources_.use_count() == 1) {
      deleteAllCustomTextures(gl, *resources_);
      gl.glDeleteBuffers(1, &resources_->buffer);
      if (resources_->customQuadProg)
        gl.glDeleteProgram(resources_->customQuadProg);
      if (resources_->customParticleProg)
        gl.glDeleteProgram(resources_->customParticleProg);
      gl.glDeleteProgram(resources_->program);
    }
    resources_.reset();
    custom_ = CustomState{};
  }

  bool hasCustomMultiLayerPipeline() const {
    return resources_ && resources_->customQuadProg != 0 &&
           resources_->customParticleProg != 0;
  }

  bool needsCustomTextureReupload(const ThemePackage *pkg) const {
#if COHAVORA_FX_HAS_THEME_PKG
    if (!resources_ || !pkg || pkg->bgDesktopWebp.empty() || !custom_.active)
      return false;
    if (custom_.texUploadFailed &&
        (!isNonZeroHash(pkg->sha256) || custom_.failedTexSha == pkg->sha256))
      return false;
    return findCustomTexSlotConst(*resources_, custom_.sha256) == nullptr;
#else
    (void)pkg;
    return false;
#endif
  }

  static int baseParticleBudgetForMode(Mode mode, Scene scene, bool mobile) {
    return Cohavora::Effects::baseParticleBudgetForMode(mode, scene, mobile);
  }

  static int computeLayerParticleCount(Mode mode, Scene scene, bool mobile,
                                       float qualityScale, float layerScale,
                                       int requestedCount,
                                       int remainingBudget) {
    return Cohavora::Effects::computeLayerParticleCount(
        mode, scene, mobile, qualityScale, layerScale, requestedCount,
        remainingBudget);
  }

  template <typename GL>
  void setCustomPackage(GL &gl, const ThemePackage *pkg) {
    if (!resources_)
      return;
    auto &res = *resources_;
    if (!pkg) {
      custom_ = CustomState{};
      if (resources_.use_count() == 1)
        deleteAllCustomTextures(gl, res);
      return;
    }
#if COHAVORA_FX_HAS_THEME_PKG
    const bool nonZeroSha = isNonZeroHash(pkg->sha256);
    const bool needTexUpload =
        !pkg->bgDesktopWebp.empty() &&
        (findCustomTexSlot(res, pkg->sha256) == nullptr);
    if (custom_.active && nonZeroSha && custom_.sha256 == pkg->sha256 &&
        !needTexUpload) {
      if (auto *slot = findCustomTexSlot(res, pkg->sha256))
        slot->lastUsed = ++res.customTexSeq;
      return;
    }

    custom_ = CustomState{};
    custom_.bgColor = Color::rgb(pkg->backgroundRgb);
    custom_.gradStart = custom_.bgColor;
    custom_.gradEnd = custom_.bgColor;
    custom_.fxRgb = Color::rgb(0xFF56B4E9u);
    custom_.sha256 = pkg->sha256;
    custom_.hasImageAsset = !pkg->bgDesktopWebp.empty();
    custom_.timelineDurationSec = std::clamp(
        pkg->timeline.durationSec, kMinTimelineDurationSec,
        kMaxTimelineDurationSec);
    custom_.timelineLoop = pkg->timeline.loop;
    custom_.active = true;

    const size_t layerCount = (std::min)(pkg->layers.size(), size_t(kMaxLayers));
    custom_.layers.reserve(layerCount);
    bool hasGrad = false, hasImg = false, hasFx = false;
    for (size_t i = 0; i < layerCount; ++i) {
      const auto &layer = pkg->layers[i];
      custom_.layers.push_back(layer);
      if (!layer.visible)
        continue;
      if (layer.type == LayerType::Gradient && !hasGrad) {
        hasGrad = true;
        custom_.gradStart = Color::rgb(layer.colorStart);
        custom_.gradEnd = Color::rgb(layer.colorEnd);
        custom_.gradOpacity = std::clamp(layer.opacity, 0.f, 1.f);
        custom_.gradAngleRad = layer.angle * 3.14159265f / 180.f;
      } else if (layer.type == LayerType::Image && !hasImg) {
        hasImg = true;
        custom_.imageOpacity = std::clamp(layer.opacity, 0.f, 1.f);
      } else if (!hasFx && layer.type != LayerType::Gradient &&
                 layer.type != LayerType::Image) {
        hasFx = true;
        custom_.fxRgb = Color::rgb(layer.colorStart);
        custom_.fxSpeed = std::clamp(layer.speed, 0.05f, 5.f);
        custom_.fxSize = std::clamp(layer.size / 3.f, 0.35f, 4.f);
        custom_.fxGlow = std::clamp(layer.glow, 0.f, 2.f);
        custom_.fxReaction = float(int(layer.reaction));
      }
    }

    if constexpr (detail::HasGlTextures<GL>) {
      if (!pkg->bgDesktopWebp.empty()) {
        if (auto *existing = findCustomTexSlot(res, pkg->sha256)) {
          existing->lastUsed = ++res.customTexSeq;
        } else {
          // Pick an unused slot first; otherwise evict the least-recently-used slot.
          CustomTexSlot *target = &res.customTexSlots[0];
          for (auto &slot : res.customTexSlots) {
            if (!slot.valid || slot.tex == 0) {
              target = &slot;
              break;
            }
            if (slot.lastUsed < target->lastUsed)
              target = &slot;
          }
          std::vector<uint8_t> rgba;
          int tw = 0, th = 0;
          if (decodeWebpToRgbaBounded(pkg->bgDesktopWebp.data(),
                                      pkg->bgDesktopWebp.size(), 2560, 1440,
                                      rgba, tw, th) &&
              tw > 0 && th > 0 &&
              rgba.size() == size_t(tw) * size_t(th) * 4u) {
            if (target->tex == 0) {
              gl.glGenTextures(1, &target->tex);
            }
            gl.glBindTexture(GL_TEXTURE_2D, target->tex);
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S,
                               GL_CLAMP_TO_EDGE);
            gl.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T,
                               GL_CLAMP_TO_EDGE);
            gl.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tw, th, 0, GL_RGBA,
                            GL_UNSIGNED_BYTE, rgba.data());
            gl.glBindTexture(GL_TEXTURE_2D, 0);
            if (target->tex != 0 && gl.glGetError() == GL_NO_ERROR) {
              target->w = tw;
              target->h = th;
              target->sha256 = pkg->sha256;
              target->lastUsed = ++res.customTexSeq;
              target->valid = true;
              custom_.texUploadFailed = false;
              custom_.failedTexSha = {};
            } else {
              deleteCustomTexSlot(gl, *target);
              custom_.texUploadFailed = true;
              custom_.failedTexSha = pkg->sha256;
            }
          } else {
            deleteCustomTexSlot(gl, *target);
            custom_.texUploadFailed = true;
            custom_.failedTexSha = pkg->sha256;
          }
          // Never keep decoded CPU RGBA pixels resident after GL texture upload.
          std::vector<uint8_t>{}.swap(rgba);
        }
      }
    }
#else
    (void)gl;
#endif
  }

  template <typename GL>
  void draw(GL &gl, const Frame &f, const Palette &palette, float w, float h,
            float time, float moonX = -1.f, float moonY = 0.f,
            float moonRadius = 0.f, float topRadius = 0.f, float dpr = 1.f) {
    (void)moonX;
    (void)moonY;
    (void)moonRadius;
    DrawOptions opts;
    opts.dpr = dpr;
    opts.corners.topLeft = topRadius;
    opts.corners.topRight = topRadius;
    drawWithOptions(gl, f, palette, w, h, time, opts);
  }

  template <typename GL>
  int drawCorePass(GL &gl, const Resources &r, const Frame &f,
                   const Palette &palette, float w, float h, float time,
                   const DrawOptions &opts, float dpr, float totalW,
                   float totalH, float intensity, float reachScale,
                   float scale, float effStrength, const GLfloat *trailData,
                   bool overlayBackground, int exactParticleCountOverride,
                   bool hasBlendOverride, BlendMode blendOverride,
                   const CustomTexSlot *texSlot,
                   bool hasOverlayColors = false, Color overlayStart = {},
                   Color overlayEnd = {},
                   float overlayReactionOverride = -1.f) {
    gl.glUseProgram(r.program);
    bindMeshAttribs(gl, r.buffer);

    auto setColor4 = [&](GLint loc, Color v, float a) {
      if (loc >= 0)
        gl.glUniform4f(loc, v.r, v.g, v.b, a);
    };
    setColor4(r.base, palette.surface, palette.dark);
    setColor4(r.accent, palette.accent, effStrength);
    if (r.light >= 0)
      gl.glUniform3f(r.light, palette.light.r, palette.light.g, palette.light.b);
    if (r.pointer >= 0)
      gl.glUniform4f(r.pointer, f.x, f.y, f.influence, time);
    if (r.size >= 0)
      gl.glUniform4f(r.size, w, h, f.mobile ? 1.f : 0.f, float(f.scene));
    if (r.viewport >= 0)
      gl.glUniform2f(r.viewport, std::round(w * dpr), std::round(h * dpr));
    if (r.cornerClip >= 0)
      gl.glUniform4f(r.cornerClip, opts.corners.topLeft * dpr,
                     opts.corners.topRight * dpr, opts.corners.bottomRight * dpr,
                     opts.corners.bottomLeft * dpr);
    if (r.origin >= 0)
      gl.glUniform4f(r.origin, opts.origin.offsetX, opts.origin.offsetY, totalW,
                     totalH);
    Frame effFrame = f;
    if (int(effFrame.mode) == 2)
      effFrame.mode = Mode::Nebula;
    const bool useTex =
        !overlayBackground && effFrame.mode == Mode::Custom && texSlot &&
        texSlot->valid && texSlot->tex != 0;
    if (r.style >= 0)
      gl.glUniform4f(r.style, float(effFrame.mode), intensity, reachScale,
                     (overlayBackground || useTex) ? 1.f : 0.f);

    const float pulse =
        effFrame.state == State::Completed ? (std::max)(0.f, 1.f - effFrame.elapsed / .8f) : 0.f;
    if (r.action >= 0)
      gl.glUniform2f(r.action, effFrame.state == State::Processing ? 1.f : 0.f, pulse);

    if (overlayBackground) {
      const float texAspect =
          (texSlot && texSlot->h > 0) ? float(texSlot->w) / float(texSlot->h) : 1.f;
      setColor4(r.customBg, custom_.active ? custom_.bgColor : palette.surface,
                texAspect);
      setColor4(r.customGradA, overlayStart, hasOverlayColors ? 1.f : 0.f);
      setColor4(r.customGradB, overlayEnd, 0.f);
      if (r.customFx >= 0) {
        const float effReact = overlayReactionOverride >= 0.f
                                   ? overlayReactionOverride
                                   : custom_.fxReaction;
        gl.glUniform4f(r.customFx, custom_.fxSpeed, custom_.fxSize,
                       custom_.fxGlow, effReact);
      }
      setColor4(r.customFxColor,
                hasOverlayColors ? overlayStart : custom_.fxRgb,
                custom_.imageOpacity);
    } else if (custom_.active) {
      const float texAspect =
          (texSlot && texSlot->h > 0) ? float(texSlot->w) / float(texSlot->h) : 1.f;
      setColor4(r.customBg, custom_.bgColor, texAspect);
      setColor4(r.customGradA, custom_.gradStart, custom_.gradOpacity);
      setColor4(r.customGradB, custom_.gradEnd, custom_.gradAngleRad);
      if (r.customFx >= 0)
        gl.glUniform4f(r.customFx, custom_.fxSpeed, custom_.fxSize,
                       custom_.fxGlow, custom_.fxReaction);
      setColor4(r.customFxColor, custom_.fxRgb, custom_.imageOpacity);
    } else {
      setColor4(r.customBg, palette.surface, 1.f);
      setColor4(r.customGradA, palette.surface, 0.35f);
      setColor4(r.customGradB, palette.accent, 2.268928f);
      if (r.customFx >= 0)
        gl.glUniform4f(r.customFx, 1.f, 1.f, 0.65f, 1.f);
      setColor4(r.customFxColor, palette.accent, 1.f);
    }

    uploadTrailUniform(gl, r.trail, trailData);

    if constexpr (detail::HasGlTextures<GL>) {
      if (useTex) {
        gl.glActiveTexture(GL_TEXTURE0);
        gl.glBindTexture(GL_TEXTURE_2D, texSlot->tex);
        if constexpr (detail::HasGlUniform1i<GL>) {
          if (r.bgTex >= 0)
            gl.glUniform1i(r.bgTex, 0);
        }
      }
    }

    if (overlayBackground) {
      applyPremulBlendMode(gl,
                           hasBlendOverride ? blendOverride : BlendMode::Normal);
      gl.glDrawArrays(GL_TRIANGLES, 0, 6);
      gl.glDisable(GL_BLEND);
    } else {
      gl.glDisable(GL_BLEND);
      gl.glDrawArrays(GL_TRIANGLES, 0, 6);
    }

    const auto p = profile(effFrame.scene, effFrame.mobile);
    const bool isDark = palette.dark > 0.5f;
    int drawnParticlesOut = 0;
    if (effFrame.mode != Mode::Simple && scale > 0.f &&
        effFrame.quality != Quality::Disabled) {
      int curveBudget = 0;
      int baseParticleBudget = 0;
      int starBudget = 0;
      if (effFrame.mode == Mode::Nebula) {
        curveBudget = (std::min)(
            p.curves,
            effFrame.scene == Scene::RoomPerimeter ? 64 : (effFrame.mobile ? 48 : 96));
        baseParticleBudget =
            (std::min)(p.particles, effFrame.mobile ? 780 : 1650);
        starBudget = (std::min)(p.stars, 8);
      } else if (effFrame.mode == Mode::Tide) {
        curveBudget = 0;
        baseParticleBudget =
            (std::min)(p.particles, effFrame.mobile ? 1100 : 6000);
        starBudget = 5;
      } else if (effFrame.mode == Mode::Aurora) {
        curveBudget = 0;
        baseParticleBudget = (std::min)(p.particles, 440);
        starBudget = 0;
      } else if (effFrame.mode == Mode::Bokeh) {
        curveBudget = 0;
        baseParticleBudget = (std::min)(p.particles, 45);
        starBudget = 0;
      } else if (effFrame.mode == Mode::Contours) {
        curveBudget = (std::min)(p.curves, 65);
        baseParticleBudget = 0;
        starBudget = 0;
      } else {
        // Orbit (5) and Custom (8): preserve original draw budgets verbatim.
        int origCurves = p.curves;
        int origParticles = p.particles;
        if (effFrame.scene == Scene::FullWindow) {
          origCurves = effFrame.mobile ? 12 : 32;
          origParticles = effFrame.mobile ? 420 : 1800;
        } else if (effFrame.scene == Scene::FullSidebar && !effFrame.mobile) {
          origCurves = 20;
          origParticles = 720;
        } else if (effFrame.scene == Scene::RoomPerimeter && !effFrame.mobile) {
          origCurves = 20;
          origParticles = 520;
        }
        curveBudget = (std::min)(origCurves, 32);
        baseParticleBudget = (std::min)(origParticles, 1800);
        starBudget = std::clamp(p.stars, 0, 8);
      }
      const int particleCount =
          exactParticleCountOverride >= 0
              ? std::clamp(exactParticleCountOverride, 0, Mesh::maxParticles)
              : std::clamp(int(baseParticleBudget * scale), 0,
                           Mesh::maxParticles);
      const int drawCurves =
          std::clamp(int(curveBudget * scale), 0, Mesh::maxCurves) * Mesh::segments * 6;
      const int drawParticles = particleCount * 6;
      const int drawStars = std::clamp(starBudget, 0, 8) * 6;
      drawnParticlesOut = particleCount;
      if (hasBlendOverride) {
        if (overlayBackground || int(effFrame.mode) >= int(Mode::Tide)) {
          applyPremulBlendMode(gl, blendOverride);
        } else {
          gl.glEnable(GL_BLEND);
          if (blendOverride == BlendMode::Additive) {
            gl.glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ONE,
                                   GL_ONE_MINUS_SRC_ALPHA);
          } else {
            gl.glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                                   GL_ONE_MINUS_SRC_ALPHA);
          }
        }
      } else {
        gl.glEnable(GL_BLEND);
        if (effFrame.mode == Mode::Tide && isDark) {
          gl.glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE,
                                 GL_ONE_MINUS_SRC_ALPHA);
        } else if (effFrame.mode == Mode::Bokeh && isDark) {
          gl.glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_COLOR, GL_ONE,
                                 GL_ONE_MINUS_SRC_ALPHA);
        } else if (int(effFrame.mode) >= int(Mode::Tide)) {
          gl.glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                                 GL_ONE_MINUS_SRC_ALPHA);
        } else {
          gl.glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                                 GL_ONE_MINUS_SRC_ALPHA);
        }
      }
      if (drawCurves > 0)
        gl.glDrawArrays(GL_TRIANGLES, r.curves, drawCurves);
      if (drawParticles > 0)
        gl.glDrawArrays(GL_TRIANGLES, r.particles, drawParticles);
      if (drawStars > 0)
        gl.glDrawArrays(GL_TRIANGLES, r.stars, drawStars);
      gl.glDisable(GL_BLEND);
    }

    if constexpr (detail::HasGlTextures<GL>) {
      if (useTex)
        gl.glBindTexture(GL_TEXTURE_2D, 0);
    }
    return drawnParticlesOut;
  }

#if COHAVORA_FX_HAS_THEME_PKG
  template <typename GL>
  void drawCustomQuadLayer(GL &gl, const Resources &r, float kind,
                           const LayerSpec *layer,
                           const EvaluatedLayerParams *ev, float w, float h,
                           float dpr, float totalW, float totalH, float time,
                           const DrawOptions &opts, const GLfloat *trailData,
                           const CustomTexSlot *texSlot) {
    const auto &q = r.quadLocs;
    gl.glUseProgram(r.customQuadProg);
    bindMeshAttribs(gl, r.buffer);
    if (q.localSize >= 0)
      gl.glUniform4f(q.localSize, w, h, dpr, 0.f);
    if (q.origin >= 0)
      gl.glUniform4f(q.origin, opts.origin.offsetX, opts.origin.offsetY, totalW,
                     totalH);
    if (q.viewport >= 0)
      gl.glUniform2f(q.viewport, std::round(w * dpr), std::round(h * dpr));
    if (q.cornerClip >= 0)
      gl.glUniform4f(q.cornerClip, opts.corners.topLeft * dpr,
                     opts.corners.topRight * dpr, opts.corners.bottomRight * dpr,
                     opts.corners.bottomLeft * dpr);

    if (!layer) {
      const float texAspect = 1.f;
      if (q.layerKind >= 0)
        gl.glUniform4f(q.layerKind, 0.f, 1.f, texAspect, 0.f);
      if (q.colorStart >= 0)
        gl.glUniform4f(q.colorStart, custom_.bgColor.r, custom_.bgColor.g,
                       custom_.bgColor.b, 1.f);
      gl.glDisable(GL_BLEND);
      gl.glDrawArrays(GL_TRIANGLES, 0, 6);
      return;
    }

    const Color cStart = Color::rgb(layer->colorStart);
    const Color cEnd = Color::rgb(layer->colorEnd);
    const float opacity = std::clamp(ev ? ev->opacity : layer->opacity, 0.f, 1.f);
    const float angle = ev ? ev->angle : layer->angle;
    const float layerScale = std::max(0.05f, ev ? ev->scale : layer->scale);
    const float offsetX = ev ? ev->offsetX : layer->offsetX;
    const float offsetY = ev ? ev->offsetY : layer->offsetY;
    const float size = std::max(0.5f, ev ? ev->size : layer->size);
    const float glow = std::clamp(ev ? ev->glow : layer->glow, 0.f, 2.f);
    const auto &bp = ev ? ev->bezierPoints : layer->bezierPoints;
    const float texAspect =
        (texSlot && texSlot->h > 0) ? float(texSlot->w) / float(texSlot->h) : 1.f;
    const int stopCount =
        (kind > 0.5f && kind < 1.5f)
            ? int((std::min)(layer->gradientStops.size(), size_t(kMaxGradientStops)))
            : 0;
    applyPremulBlendMode(gl, layer->blend);
    if (q.layerKind >= 0)
      gl.glUniform4f(q.layerKind, kind, opacity, texAspect, float(stopCount));
    if (q.time >= 0)
      gl.glUniform4f(q.time, time, std::clamp(layer->speed, 0.05f, 5.f), size,
                     glow);
    if (q.colorStart >= 0)
      gl.glUniform4f(q.colorStart, cStart.r, cStart.g, cStart.b, opacity);
    if (q.colorEnd >= 0)
      gl.glUniform4f(q.colorEnd, cEnd.r, cEnd.g, cEnd.b,
                     angle * 3.14159265f / 180.f);
    if (stopCount > 0) {
      std::array<GLfloat, kMaxGradientStops * 4> stopData{};
      for (int si = 0; si < stopCount; ++si) {
        const Color sc = Color::rgb(layer->gradientStops[size_t(si)].color);
        stopData[size_t(si) * 4 + 0] = sc.r;
        stopData[size_t(si) * 4 + 1] = sc.g;
        stopData[size_t(si) * 4 + 2] = sc.b;
        stopData[size_t(si) * 4 + 3] =
            std::clamp(layer->gradientStops[size_t(si)].pos / 100.f, 0.f, 1.f);
      }
      uploadStopsUniform(gl, q.stops, stopData.data(), stopCount);
    }
    if (q.transform >= 0)
      gl.glUniform4f(q.transform, layerScale, offsetX, offsetY,
                     std::max(0.f, layer->blurAmount));
    if (q.layerFx >= 0)
      gl.glUniform4f(q.layerFx, std::max(0.02f, layer->spread),
                     std::max(0.1f, layer->density), float(int(layer->reaction)),
                     std::max(12.f, layer->radius));
    if (q.bezier01 >= 0)
      gl.glUniform4f(q.bezier01, bp[0] / 100.f, bp[1] / 100.f, bp[2] / 100.f,
                     bp[3] / 100.f);
    if (q.bezier23 >= 0)
      gl.glUniform4f(q.bezier23, bp[4] / 100.f, bp[5] / 100.f, bp[6] / 100.f,
                     bp[7] / 100.f);
    uploadTrailUniform(gl, q.trail, trailData);

    const bool bindImg = (kind > 1.5f && kind < 2.5f && texSlot &&
                          texSlot->valid && texSlot->tex != 0);
    if constexpr (detail::HasGlTextures<GL>) {
      if (bindImg) {
        gl.glActiveTexture(GL_TEXTURE0);
        gl.glBindTexture(GL_TEXTURE_2D, texSlot->tex);
        if constexpr (detail::HasGlUniform1i<GL>) {
          if (q.bgTex >= 0)
            gl.glUniform1i(q.bgTex, 0);
        }
      }
    }
    gl.glDrawArrays(GL_TRIANGLES, 0, 6);
    if constexpr (detail::HasGlTextures<GL>) {
      if (bindImg)
        gl.glBindTexture(GL_TEXTURE_2D, 0);
    }
    gl.glDisable(GL_BLEND);
  }

  template <typename GL>
  int drawCustomParticleLayer(GL &gl, const Resources &r,
                              const LayerSpec &layer,
                              const EvaluatedLayerParams &ev, float w, float h,
                              float dpr, float totalW, float totalH, float time,
                              float reachScale, float qualityScale,
                              const DrawOptions &opts,
                              const GLfloat *trailData, int remainingBudget,
                              bool mobile) {
    const int maxForDevice =
        mobile ? kMaxParticlesMobile : kMaxParticlesDesktop;
    const int desired =
        std::clamp(int(std::max(0, layer.count) * std::max(0.f, qualityScale)),
                   0, maxForDevice);
    const int count =
        std::clamp(desired, 0, (std::min)(remainingBudget, maxForDevice));
    if (count <= 0)
      return 0;

    const auto &p = r.partLocs;
    const Color cStart = Color::rgb(layer.colorStart);
    const Color cEnd = Color::rgb(layer.colorEnd);
    const float opacity = std::clamp(ev.opacity, 0.f, 1.f);

    gl.glUseProgram(r.customParticleProg);
    bindMeshAttribs(gl, r.buffer);
    applyPremulBlendMode(gl, layer.blend);
    if (p.localSize >= 0)
      gl.glUniform4f(p.localSize, w, h, dpr, 0.f);
    if (p.origin >= 0)
      gl.glUniform4f(p.origin, opts.origin.offsetX, opts.origin.offsetY, totalW,
                     totalH);
    if (p.viewport >= 0)
      gl.glUniform2f(p.viewport, std::round(w * dpr), std::round(h * dpr));
    if (p.cornerClip >= 0)
      gl.glUniform4f(p.cornerClip, opts.corners.topLeft * dpr,
                     opts.corners.topRight * dpr, opts.corners.bottomRight * dpr,
                     opts.corners.bottomLeft * dpr);
    if (p.time >= 0)
      gl.glUniform4f(p.time, time, std::clamp(layer.speed, 0.02f, 5.f),
                     std::max(0.5f, ev.size), std::clamp(ev.glow, 0.f, 2.f));
    if (p.paramsA >= 0)
      gl.glUniform4f(p.paramsA, std::max(0.02f, layer.spread),
                     std::max(0.1f, layer.density), std::max(0.05f, ev.scale),
                     reachScale);
    if (p.paramsB >= 0)
      gl.glUniform4f(p.paramsB, ev.offsetX, ev.offsetY, float(int(layer.motion)),
                     float(int(layer.shape)));
    if (p.react >= 0)
      gl.glUniform4f(p.react, float(int(layer.reaction)),
                     std::max(12.f, layer.radius),
                     std::max(0.f, layer.strength), 1.f);
    if (p.bezier01 >= 0)
      gl.glUniform4f(p.bezier01, ev.bezierPoints[0] / 100.f,
                     ev.bezierPoints[1] / 100.f, ev.bezierPoints[2] / 100.f,
                     ev.bezierPoints[3] / 100.f);
    if (p.bezier23 >= 0)
      gl.glUniform4f(p.bezier23, ev.bezierPoints[4] / 100.f,
                     ev.bezierPoints[5] / 100.f, ev.bezierPoints[6] / 100.f,
                     ev.bezierPoints[7] / 100.f);
    if (p.colorStart >= 0)
      gl.glUniform4f(p.colorStart, cStart.r, cStart.g, cStart.b, opacity);
    if (p.colorEnd >= 0)
      gl.glUniform4f(p.colorEnd, cEnd.r, cEnd.g, cEnd.b,
                     float(int(layer.shape)));
    uploadTrailUniform(gl, p.trail, trailData);
    gl.glDrawArrays(GL_TRIANGLES, r.particles, count * 6);
    gl.glDisable(GL_BLEND);
    return count;
  }
#endif

  template <typename GL>
  void drawWithOptions(GL &gl, const Frame &f, const Palette &palette, float w,
                       float h, float time, const DrawOptions &opts) {
    if (!resources_ || w < 1.f || h < 1.f)
      return;
    auto &r = *resources_;
    const float baseScale = f.quality == Quality::High     ? 1.f
                            : f.quality == Quality::Medium ? .65f
                            : f.quality == Quality::Low    ? .35f
                                                           : 0.f;
    const float scale = baseScale * std::clamp(f.recoveryBlend, 0.f, 1.f);
    const float dpr = (std::max)(0.5f, opts.dpr);
    const float totalW = opts.origin.totalW > 0.f ? opts.origin.totalW : w;
    const float totalH = opts.origin.totalH > 0.f ? opts.origin.totalH : h;
    const float intensity = std::clamp(opts.globalIntensity, 0.f, 2.f);
    const float reachScale = std::clamp(opts.trailReachScale, 0.1f, 4.f);
    const float effStrength =
        f.quality == Quality::Disabled ? 0.f : profile(f.scene, f.mobile).strength * intensity;

    std::array<GLfloat, Motion::kMaxTrailPoints * 4> trailData{};
    const int nTrail = (opts.trail && opts.trailCount > 0)
                           ? (std::min)(opts.trailCount, Motion::kMaxTrailPoints)
                           : 0;
    for (int i = 0; i < nTrail; ++i) {
      trailData[size_t(i) * 4 + 0] = opts.trail[i].x;
      trailData[size_t(i) * 4 + 1] = opts.trail[i].y;
      trailData[size_t(i) * 4 + 2] = opts.trail[i].age;
      trailData[size_t(i) * 4 + 3] = opts.trail[i].strength;
    }

    CustomTexSlot *texSlot =
        custom_.active ? findCustomTexSlot(r, custom_.sha256) : nullptr;
    if (texSlot)
      texSlot->lastUsed = ++r.customTexSeq;

    gl.glDisable(GL_DEPTH_TEST);
    gl.glDisable(GL_CULL_FACE);
    gl.glDisable(GL_SCISSOR_TEST);

    Frame effFrame = f;
    if (int(effFrame.mode) == 2)
      effFrame.mode = Mode::Nebula;

#if COHAVORA_FX_HAS_THEME_PKG
    if (effFrame.mode == Mode::Custom && custom_.active && r.customQuadProg &&
        r.customParticleProg && effFrame.quality != Quality::Disabled) {
      drawCustomQuadLayer(gl, r, 0.f, nullptr, nullptr, w, h, dpr, totalW,
                          totalH, time, opts, trailData.data(), nullptr);
      int remainingParticles =
          f.mobile ? kMaxParticlesMobile : kMaxParticlesDesktop;
      const size_t nLayers = (std::min)(custom_.layers.size(), size_t(kMaxLayers));
      for (size_t i = 0; i < nLayers; ++i) {
        const auto &layer = custom_.layers[i];
        if (!layer.visible)
          continue;
        const EvaluatedLayerParams ev = evaluateLayerAtTime(
            layer, time, custom_.timelineDurationSec, custom_.timelineLoop);
        switch (layer.type) {
        case LayerType::Gradient:
          drawCustomQuadLayer(gl, r, 1.f, &layer, &ev, w, h, dpr, totalW,
                              totalH, time, opts, trailData.data(), nullptr);
          break;
        case LayerType::Image:
          if (texSlot && texSlot->valid && texSlot->tex != 0) {
            drawCustomQuadLayer(gl, r, 2.f, &layer, &ev, w, h, dpr, totalW,
                                totalH, time, opts, trailData.data(), texSlot);
          }
          break;
        case LayerType::Ribbon:
          drawCustomQuadLayer(gl, r, 3.f, &layer, &ev, w, h, dpr, totalW,
                              totalH, time, opts, trailData.data(), nullptr);
          break;
        case LayerType::Path:
          drawCustomQuadLayer(gl, r, 4.f, &layer, &ev, w, h, dpr, totalW,
                              totalH, time, opts, trailData.data(), nullptr);
          break;
        case LayerType::Particles: {
          const int used = drawCustomParticleLayer(
              gl, r, layer, ev, w, h, dpr, totalW, totalH, time, reachScale,
              scale, opts, trailData.data(), remainingParticles, f.mobile);
          remainingParticles = (std::max)(0, remainingParticles - used);
          break;
        }
        case LayerType::Nebula:
        case LayerType::Tide:
        case LayerType::Aurora:
        case LayerType::Orbit:
        case LayerType::Bokeh:
        case LayerType::Contours: {
          Mode subMode = Mode::Nebula;
          if (layer.type == LayerType::Tide)
            subMode = Mode::Tide;
          else if (layer.type == LayerType::Aurora)
            subMode = Mode::Aurora;
          else if (layer.type == LayerType::Orbit)
            subMode = Mode::Orbit;
          else if (layer.type == LayerType::Bokeh)
            subMode = Mode::Bokeh;
          else if (layer.type == LayerType::Contours)
            subMode = Mode::Contours;
          const bool allowReact = (layer.reaction != PointerReaction::None);
          const float reactStr =
              allowReact ? std::clamp(layer.strength, 0.f, 2.f) : 0.f;
          Frame subFrame = effFrame;
          subFrame.mode = subMode;
          subFrame.influence = allowReact ? (effFrame.influence * reactStr) : 0.f;
          std::array<GLfloat, Motion::kMaxTrailPoints * 4> layerTrail{};
          if (allowReact) {
            layerTrail = trailData;
            for (int ti = 0; ti < Motion::kMaxTrailPoints; ++ti)
              layerTrail[size_t(ti) * 4 + 3] *= reactStr;
          }
          const float layerReachScale =
              reachScale * std::clamp(layer.radius / 156.f, 0.25f, 3.f);
          const Palette subPal =
              Palette::resolve(custom_.bgColor, Color::rgb(layer.colorStart));
          const int exactParticles = computeLayerParticleCount(
              subMode, effFrame.scene, effFrame.mobile, scale, ev.scale,
              layer.count, remainingParticles);
          const float subStrength =
              std::clamp(ev.opacity, 0.f, 1.f) * intensity;
          const float subScale =
              std::clamp(ev.scale, 0.1f, 2.f) * scale;
          const int drawn = drawCorePass(
              gl, r, subFrame, subPal, w, h,
              time * std::clamp(layer.speed, 0.05f, 5.f), opts, dpr, totalW,
              totalH, intensity, layerReachScale, subScale, subStrength,
              layerTrail.data(), true, exactParticles, true, layer.blend,
              nullptr, true, Color::rgb(layer.colorStart),
              Color::rgb(layer.colorEnd), float(int(layer.reaction)));
          remainingParticles = (std::max)(0, remainingParticles - drawn);
          break;
        }
        }
      }
      gl.glDisableVertexAttribArray(0);
      gl.glDisableVertexAttribArray(1);
      gl.glBindBuffer(GL_ARRAY_BUFFER, 0);
      gl.glUseProgram(0);
      return;
    }
#endif

    drawCorePass(gl, r, effFrame, palette, w, h, time, opts, dpr, totalW, totalH,
                 intensity, reachScale, scale, effStrength, trailData.data(),
                 false, -1, false, BlendMode::Normal, texSlot);

    gl.glDisableVertexAttribArray(0);
    gl.glDisableVertexAttribArray(1);
    gl.glBindBuffer(GL_ARRAY_BUFFER, 0);
    gl.glUseProgram(0);
  }
};
} // namespace Cohavora::Effects
