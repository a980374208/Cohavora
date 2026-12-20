// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/visual_effects/effect.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Cohavora::Effects {

inline constexpr size_t kMaxArchiveBytes = 20u * 1024u * 1024u;
inline constexpr size_t kMaxUnpackedBytes = 64u * 1024u * 1024u;
inline constexpr int kMaxLayers = 8;
inline constexpr int kMaxGradientStops = 6;
inline constexpr int kMaxKeyframesPerLayer = 64;
inline constexpr float kMinTimelineDurationSec = 1.f;
inline constexpr float kMaxTimelineDurationSec = 60.f;
inline constexpr int kMaxParticlesDesktop = 4000;
inline constexpr int kMaxParticlesMobile = 600;
inline constexpr int kMaxImagePixels = 8000000;
inline constexpr size_t kMaxShareCodeChars = 16384;

enum class LayerType : uint8_t {
  Gradient = 0,
  Image = 1,
  Nebula = 2,
  Tide = 3,
  Aurora = 4,
  Orbit = 5,
  Bokeh = 6,
  Contours = 7,
  // 8 reserved (removed legacy Moonlight)
  Particles = 9,
  Ribbon = 10,
  Path = 11
};

enum class ParticleMotion : uint8_t {
  Float = 0,
  Meteor = 1,
  Snow = 2,
  Galaxy = 3,
  AlongPath = 4
};

enum class ParticleShape : uint8_t {
  Dot = 0,
  Star = 1,
  Snowflake = 2,
  Streak = 3
};

enum class PointerReaction : uint8_t {
  None = 0,
  Repel = 1,
  Attract = 2,
  Follow = 3
};

enum class TonePolicy : uint8_t {
  Auto = 0,
  ForceLight = 1,
  ForceDark = 2,
  ForceTeal = 3
};

enum class EffectiveTone : uint8_t {
  Light = 0,
  Dark = 1,
  Teal = 2
};

enum class KeyframeEase : uint8_t {
  Linear = 0,
  Smooth = 1,
  Hold = 2
};

struct GradientStop {
  float pos = 50.f; // (0, 100), strictly ascending, excluding endpoints
  uint32_t color = 0xFF48C9BEu;
};

struct LayerKeyframe {
  int at = 0; // [0, 1000], strictly ascending
  KeyframeEase ease = KeyframeEase::Linear;
  float opacity = 1.f;
  float scale = 1.f;
  float offsetX = 0.5f;
  float offsetY = 0.5f;
  float angle = 130.f;
  float size = 3.f;
  float glow = 0.65f;
  std::array<float, 8> bezierPoints{5.f, 78.f, 28.f, 6.f, 68.f, 94.f, 95.f, 19.f};
};

struct TimelineConfig {
  float durationSec = 8.f;
  bool loop = true;
};

struct EvaluatedLayerParams {
  float opacity = 1.f;
  float scale = 1.f;
  float offsetX = 0.5f;
  float offsetY = 0.5f;
  float angle = 130.f;
  float size = 3.f;
  float glow = 0.65f;
  std::array<float, 8> bezierPoints{5.f, 78.f, 28.f, 6.f, 68.f, 94.f, 95.f, 19.f};
};

struct GlassOverrides {
  float headerOpacity = -1.f;
  float sidebarOpacity = -1.f;
  float cardOpacity = -1.f;
  float bubbleOpacity = -1.f;
  float inputOpacity = -1.f;
  float popupOpacity = -1.f;
};

struct LuminanceStats {
  float meanLuma = -1.f;
  float variance = 0.f;
  float recommendedMinScrim = 0.f;
};

struct LayerSpec {
  LayerType type = LayerType::Gradient;
  bool visible = true;
  bool locked = false;
  float opacity = 1.f;
  BlendMode blend = BlendMode::Normal;
  float speed = 1.f;
  uint32_t colorStart = 0xFF08172Eu;
  uint32_t colorEnd = 0xFF283363u;
  float angle = 130.f;
  float scale = 1.f;
  float offsetX = 0.5f;
  float offsetY = 0.5f;
  float blurAmount = 0.f;
  int count = 550;
  float size = 3.f;
  float glow = 0.65f;
  float spread = 0.25f;
  float density = 1.f;
  ParticleMotion motion = ParticleMotion::Float;
  ParticleShape shape = ParticleShape::Dot;
  PointerReaction reaction = PointerReaction::Repel;
  float radius = 156.f;
  float strength = 0.8f;
  int reboundMs = 750;
  std::array<float, 8> bezierPoints{5.f, 78.f, 28.f, 6.f, 68.f, 94.f, 95.f, 19.f};
  std::vector<GradientStop> gradientStops;
  std::vector<LayerKeyframe> keyframes;
  std::string title;
  std::string assetPath;
};

struct ThemePackage {
  int version = 1;
  std::string id;
  std::string name;
  std::string author;
  TonePolicy tonePolicy = TonePolicy::Auto;
  TimelineConfig timeline;
  GlassOverrides glass;
  LuminanceStats luminance;
  uint32_t backgroundRgb = 0xFF041120u;
  std::vector<LayerSpec> layers;
  std::array<uint8_t, 32> sha256{};
  // Compressed asset payloads only; decoded RGBA must never stay resident.
  std::vector<uint8_t> bgDesktopWebp;
  std::vector<uint8_t> bgMobileWebp;
  std::vector<uint8_t> posterWebp;
};

struct ValidationResult {
  bool ok = false;
  std::string errorCode;
  std::string safeMessage;
};

ValidationResult parseThemePackageFromZip(const uint8_t *data, size_t size, ThemePackage &out);
ValidationResult parseThemePackageFromJson(std::string_view jsonText, ThemePackage &out);
ValidationResult parseThemeShareCode(std::string_view shareCode, ThemePackage &out);
std::string encodeThemeShareCode(const ThemePackage &pkg);

LuminanceStats computeLuminanceStatsRgba(const uint8_t *rgba, int width, int height);
bool decodeWebpToRgbaBounded(const uint8_t *webp, size_t size, int maxW, int maxH,
                             std::vector<uint8_t> &outRgba, int &outW, int &outH);
bool encodeRgbaToWebp(const uint8_t *rgba, int width, int height, int strideBytes,
                      float quality, std::vector<uint8_t> &outWebp);
ValidationResult encodeThemePackageToZip(const ThemePackage &pkg,
                                         std::vector<uint8_t> &outZip);
std::array<uint8_t, 32> computeSha256(const uint8_t *data, size_t size);
std::array<uint8_t, 32> effectivePackageHash(const ThemePackage &pkg);
EffectiveTone resolveEffectiveTone(EffectiveTone userPreferred,
                                   TonePolicy policy,
                                   uint32_t backgroundRgb,
                                   float meanLuma = -1.f);
EvaluatedLayerParams evaluateLayerAtTime(const LayerSpec &layer,
                                         float timeSec,
                                         float durationSec,
                                         bool loop);

inline bool isThemePackageTimeAnimated(const ThemePackage &pkg) noexcept {
  const size_t n =
      pkg.layers.size() < size_t(kMaxLayers) ? pkg.layers.size() : size_t(kMaxLayers);
  for (size_t i = 0; i < n; ++i) {
    const auto &layer = pkg.layers[i];
    if (!layer.visible)
      continue;
    if (layer.keyframes.size() > 1)
      return true;
    if (layer.type == LayerType::Gradient || layer.type == LayerType::Image)
      continue;
    if (layer.type == LayerType::Particles && layer.count <= 0)
      continue;
    return true;
  }
  return false;
}

inline bool isThemePackagePointerReactive(const ThemePackage &pkg) noexcept {
  const size_t n =
      pkg.layers.size() < size_t(kMaxLayers) ? pkg.layers.size() : size_t(kMaxLayers);
  for (size_t i = 0; i < n; ++i) {
    const auto &layer = pkg.layers[i];
    if (!layer.visible)
      continue;
    if (layer.type == LayerType::Gradient || layer.type == LayerType::Image)
      continue;
    if (layer.type == LayerType::Particles && layer.count <= 0)
      continue;
    if (layer.reaction != PointerReaction::None && layer.strength > 0.f)
      return true;
  }
  return false;
}

} // namespace Cohavora::Effects

extern "C" {
int cohavora_fx_validate_zip(const uint8_t *data, size_t size, char *err_buf, size_t err_cap);
int cohavora_fx_validate_share_code(const char *code_utf8, char *err_buf, size_t err_cap);
}
