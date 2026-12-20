// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace Cohavora::Effects {
// Existing integer values are ABI-locked with Android, HarmonyOS, and QSettings.
enum class Mode {
  Simple = 0,
  Nebula = 1,
  // 2 reserved (removed legacy Moonlight; falls back to Nebula)
  Tide = 3,
  Aurora = 4,
  Orbit = 5,
  Bokeh = 6,
  Contours = 7,
  Custom = 8
};

enum class Scene {
  Login = 0,
  Home = 1,
  Hero = 2,
  Assistant = 3,
  Minutes = 4,
  Panel = 5,
  FullWindow = 6,
  FullSidebar = 7,
  RoomPerimeter = 8
};

enum class State { Idle, Processing, Completed, Failed, Suspended };
enum class Quality { High, Medium, Low, Static, Disabled };
enum class BlendMode : uint8_t { Normal = 0, Additive = 1, Screen = 2, Multiply = 3 };

struct Color {
  float r, g, b;
  static Color rgb(uint32_t argb);
};

struct Palette {
  Color surface, accent, light;
  float dark;
  static Palette resolve(Color surface, Color accent);
};

struct TrailPoint {
  float x = 0.5f;
  float y = 0.5f;
  float age = 10.f;
  float strength = 0.f;
};

struct CornerRadii {
  float topLeft = 0.f;
  float topRight = 0.f;
  float bottomRight = 0.f;
  float bottomLeft = 0.f;
};

struct SurfaceOrigin {
  float offsetX = 0.f;
  float offsetY = 0.f;
  float totalW = 0.f;
  float totalH = 0.f;
};

struct DrawOptions {
  float dpr = 1.f;
  CornerRadii corners{};
  SurfaceOrigin origin{};
  const TrailPoint *trail = nullptr;
  int trailCount = 0;
  float trailReachScale = 1.f;
  float globalIntensity = 1.f;
};

struct Profile {
  int particles, curves, stars, idleFps, activeFps;
  float strength;
};
Profile profile(Scene scene, bool mobile);

struct Frame {
  Scene scene = Scene::Login;
  State state = State::Idle;
  Quality quality = Quality::High;
  bool mobile = false;
  bool mobileIdlePowerSave = true;
  Mode mode = Mode::Nebula;
  float x = .5f, y = .5f, influence = 0, elapsed = 0;
  float recoveryBlend = 1.f;
  int fps(bool busy) const;
};

class Motion {
public:
  static constexpr int kMaxTrailPoints = 24;
  static constexpr int kSlowFramesToDegrade = 5;
  static constexpr int kSlowFramesLowToStatic = 12;
  static constexpr int kStableFramesToPromote = 120;
  static constexpr int kMaxStaticTripsBeforeLatch = 3;
  static constexpr float kFirstStaticCooldownSec = 15.f;
  static constexpr float kSecondStaticCooldownSec = 60.f;
  static constexpr float kRecoveryFadeDurationSec = 0.6f;
  static constexpr float kRecoveryInitialBlend = 0.08f;

  Frame frame;
  std::array<TrailPoint, kMaxTrailPoints> trail{};
  float trailReachScale = 1.f;

  void point(float x, float y, bool active);
  void change(State state);
  void advance(float seconds);
  // Scheduling lateness is a pressure signal, not a GPU timing measurement.
  void observeDelay(float millis);
  // Returns true if Static recovery cooldown has elapsed without hitting the
  // permanent 3-trip circuit-breaker latch.
  bool canRecoverFromStaticAfter(float additionalSec = 0.f) const noexcept;
  // Accumulates real wall-clock idle time spent in Quality::Static and, when
  // allowRecover is true and cooldown has elapsed (up to 2 recoveries),
  // transitions Static -> Low with soft particle fade-in.
  bool tryRecoverFromStatic(float wallDeltaSec, bool allowRecover = true);
  int staticTrips() const noexcept { return staticTrips_; }
  float staticHoldSec() const noexcept { return staticHoldSec_; }
  bool isStaticPermanentlyLatched() const noexcept {
    return frame.quality == Quality::Static &&
           staticTrips_ >= kMaxStaticTripsBeforeLatch;
  }

private:
  float x_ = .5f, y_ = .5f;
  float lastEmitX_ = -1.f, lastEmitY_ = -1.f;
  float emitCooldown_ = 0.f;
  int trailHead_ = 0;
  bool active_ = false;
  int slow_ = 0, stable_ = 0;
  int staticTrips_ = 0;
  float staticHoldSec_ = 0.f;
};

struct Vertex {
  float kind, x, y, seed, u, v;
};

struct Mesh {
  std::vector<Vertex> vertices;
  int curves, particles, stars;
  static constexpr int segments = 64;
  static constexpr int maxCurves = 96;
  static constexpr int maxParticles = 6000;
  Mesh();
};

inline int baseParticleBudgetForMode(Mode mode, Scene scene, bool mobile) {
  const auto p = profile(scene, mobile);
  if (mode == Mode::Nebula)
    return (std::min)(p.particles, mobile ? 780 : 1650);
  if (mode == Mode::Tide)
    return (std::min)(p.particles, mobile ? 1100 : 6000);
  if (mode == Mode::Aurora)
    return (std::min)(p.particles, 440);
  if (mode == Mode::Bokeh)
    return (std::min)(p.particles, 45);
  if (mode == Mode::Contours)
    return 0;
  int origParticles = p.particles;
  if (scene == Scene::FullWindow)
    origParticles = mobile ? 420 : 1800;
  else if (scene == Scene::FullSidebar && !mobile)
    origParticles = 720;
  else if (scene == Scene::RoomPerimeter && !mobile)
    origParticles = 520;
  return (std::min)(origParticles, 1800);
}

inline int computeLayerParticleCount(Mode mode, Scene scene, bool mobile,
                                     float qualityScale, float layerScale,
                                     int requestedCount,
                                     int remainingBudget) {
  if (remainingBudget <= 0 || qualityScale <= 0.f || requestedCount == 0)
    return 0;
  const int baseBudget = baseParticleBudgetForMode(mode, scene, mobile);
  const int capped = requestedCount >= 0
                         ? (std::min)(baseBudget, requestedCount)
                         : baseBudget;
  const float effScale =
      std::clamp(layerScale, 0.1f, 2.f) * (std::max)(0.f, qualityScale);
  const int scaled = std::clamp(int(capped * effScale), 0, Mesh::maxParticles);
  return std::clamp(scaled, 0, remainingBudget);
}
} // namespace Cohavora::Effects
