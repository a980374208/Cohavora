// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "effect.h"
#include <algorithm>
#include <cmath>

namespace Cohavora::Effects {
Color Color::rgb(uint32_t v) {
  return {float((v >> 16) & 255) / 255, float((v >> 8) & 255) / 255,
          float(v & 255) / 255};
}
Palette Palette::resolve(Color surface, Color accent) {
  const auto luma =
      .2126f * surface.r + .7152f * surface.g + .0722f * surface.b;
  auto lit = [](float v) { return .63f + .37f * v; };
  return {surface,
          accent,
          {lit(accent.r), lit(accent.g), lit(accent.b)},
          std::clamp((.65f - luma) * 2.f, 0.f, 1.f)};
}
Profile profile(Scene scene, bool mobile) {
  switch (scene) {
  case Scene::Login:
    // A small mobile masthead settles after its entrance. Only touch wakes it.
    return mobile ? Profile{84, 8, 2, 0, 12, .76f}
                  : Profile{1350, 32, 4, 15, 60, 1};
  case Scene::Home:
    return mobile ? Profile{144, 8, 2, 0, 10, .78f}
                  : Profile{1100, 26, 4, 30, 60, 1.f};
  case Scene::Panel:
    return mobile ? Profile{44, 5, 1, 0, 8, .54f}
                  : Profile{270, 14, 2, 5, 12, .72f};
  case Scene::Hero:
    return mobile ? Profile{40, 5, 1, 0, 8, .48f}
                  : Profile{180, 10, 2, 0, 15, .55f};
  case Scene::Minutes:
  case Scene::Assistant:
    return mobile ? Profile{64, 6, 1, 0, 10, .64f}
                  : Profile{600, 16, 3, 0, 24, .85f};
  case Scene::FullWindow:
    return mobile ? Profile{1100, 48, 5, 0, 12, .85f}
                  : Profile{6000, 96, 8, 30, 60, 1.0f};
  case Scene::FullSidebar:
    return mobile ? Profile{120, 8, 3, 0, 10, .62f}
                  : Profile{900, 64, 4, 12, 30, .74f};
  case Scene::RoomPerimeter:
    return mobile ? Profile{96, 8, 2, 0, 10, .66f}
                  : Profile{1550, 64, 5, 12, 24, .96f};
  }
  return {};
}
int Frame::fps(bool busy) const {
  if (mode == Mode::Simple || state == State::Suspended || state == State::Failed ||
      quality >= Quality::Static)
    return 0;
  const auto p = profile(scene, mobile);
  const bool ai = scene == Scene::Assistant || scene == Scene::Minutes ||
                  (!mobile && scene == Scene::Hero);
  // A long generation keeps its normal progress UI, without a perpetual GPU loop.
  if (mobile && ai && state == State::Processing && elapsed >= 1.6f)
    return 0;
  if (busy && !ai)
    return 0;
  const bool moving = ai ? state == State::Processing ||
                               (state == State::Completed && elapsed < .8f)
                         : influence > .003f;
  const bool entrance = mobile && scene == Scene::Login && elapsed < 1.2f;
  int idleTarget = p.idleFps;
  int activeTarget = p.activeFps;
  if (mobile && !mobileIdlePowerSave && scene == Scene::FullWindow) {
    idleTarget = std::max(idleTarget, 20);
    activeTarget = std::max(activeTarget, 24);
  }
  const int target = moving || entrance ? activeTarget : idleTarget;
  return std::min(target, busy || quality == Quality::Low ? 12
                          : quality == Quality::Medium    ? 24
                                                          : 60);
}
void Motion::change(State state) {
  if (frame.state == state)
    return;
  frame.state = state;
  frame.elapsed = 0;
  if (frame.quality == Quality::Static && state == State::Processing) {
    frame.quality = Quality::Low;
    frame.recoveryBlend = kRecoveryInitialBlend;
    slow_ = 0;
    stable_ = 0;
    staticHoldSec_ = 0.f;
  }
}
void Motion::observeDelay(float millis) {
  if (frame.quality >= Quality::Static)
    return;
  if (millis > 12.f) {
    stable_ = 0;
    const int limit = (frame.quality == Quality::Low)
                          ? kSlowFramesLowToStatic
                          : kSlowFramesToDegrade;
    if (++slow_ >= limit) {
      frame.quality = Quality(int(frame.quality) + 1);
      slow_ = 0;
      if (frame.quality == Quality::Static) {
        ++staticTrips_;
        staticHoldSec_ = 0.f;
        frame.recoveryBlend = 1.f;
      }
    }
  } else {
    slow_ = std::max(0, slow_ - 1);
    if (++stable_ >= kStableFramesToPromote) {
      if (frame.quality != Quality::High)
        frame.quality = Quality(int(frame.quality) - 1);
      stable_ = 0;
    }
  }
}
bool Motion::canRecoverFromStaticAfter(float additionalSec) const noexcept {
  if (frame.quality != Quality::Static ||
      staticTrips_ >= kMaxStaticTripsBeforeLatch)
    return false;
  const float totalHold = staticHoldSec_ + std::max(0.f, additionalSec);
  const float requiredCooldownSec =
      (staticTrips_ <= 1) ? kFirstStaticCooldownSec : kSecondStaticCooldownSec;
  return totalHold >= requiredCooldownSec;
}
bool Motion::tryRecoverFromStatic(float wallDeltaSec, bool allowRecover) {
  if (frame.quality != Quality::Static)
    return false;
  if (wallDeltaSec > 0.f)
    staticHoldSec_ = std::min(86400.f, staticHoldSec_ + wallDeltaSec);
  if (!allowRecover || !canRecoverFromStaticAfter(0.f))
    return false;
  frame.quality = Quality::Low;
  frame.recoveryBlend = kRecoveryInitialBlend;
  slow_ = 0;
  stable_ = 0;
  staticHoldSec_ = 0.f;
  return true;
}
void Motion::point(float x, float y, bool active) {
  active_ = active;
  if (!active) {
    lastEmitX_ = -1.f;
    lastEmitY_ = -1.f;
    return;
  }
  x_ = std::clamp(x, 0.f, 1.f);
  y_ = std::clamp(y, 0.f, 1.f);
  if (frame.influence == 0) {
    frame.x = x_;
    frame.y = y_;
    frame.influence = .01f;
  }
  const float dx = x_ - lastEmitX_;
  const float dy = y_ - lastEmitY_;
  const bool firstEmit = lastEmitX_ < 0.f || lastEmitY_ < 0.f;
  const bool moved = (dx * dx + dy * dy) >= (0.008f * 0.008f);
  if (firstEmit || moved || emitCooldown_ <= 0.f) {
    trail[size_t(trailHead_)] = TrailPoint{x_, y_, 0.f, 1.f};
    trailHead_ = (trailHead_ + 1) % kMaxTrailPoints;
    lastEmitX_ = x_;
    lastEmitY_ = y_;
    emitCooldown_ = 0.032f;
  }
}
void Motion::advance(float seconds) {
  const float dt = std::max(0.f, seconds);
  frame.elapsed = std::min(3600.f, frame.elapsed + dt);
  const float f = 1.f - std::exp(-dt * 14.f);
  frame.x += (x_ - frame.x) * f;
  frame.y += (y_ - frame.y) * f;
  frame.influence += ((active_ ? 1.f : 0.f) - frame.influence) *
                     (1.f - std::exp(-dt * 11.f));
  if (!active_ && frame.influence < .003f)
    frame.influence = 0.f;
  if (frame.recoveryBlend < 1.f) {
    frame.recoveryBlend =
        std::min(1.f, frame.recoveryBlend + dt / kRecoveryFadeDurationSec);
  }
  emitCooldown_ = std::max(0.f, emitCooldown_ - dt);
  const float trailDecay = std::exp(-dt * 4.6f);
  for (auto &tp : trail) {
    tp.age = std::min(3600.f, tp.age + dt);
    if (tp.strength > 0.f) {
      tp.strength *= trailDecay;
      if (tp.strength < 0.005f)
        tp.strength = 0.f;
    }
  }
}
Mesh::Mesh() {
  constexpr auto corners = std::array<std::array<float, 2>, 6>{
      {{-1, -1}, {1, -1}, {1, 1}, {1, 1}, {-1, 1}, {-1, -1}}};
  vertices.reserve(6 * (1 + segments * maxCurves + maxParticles + 8));
  auto quad = [&](float kind, float x, float y, float seed) {
    for (auto uv : corners)
      vertices.push_back({kind, x, y, seed, uv[0], uv[1]});
  };
  quad(0, 0, 0, 0);
  curves = int(vertices.size());
  // Store normalized index in y and raw curve index in seed so shaders can
  // partition Nebula's 3x32 bundles and Contours' 65 iso-lines accurately.
  for (int j = 0; j < maxCurves; ++j) {
    const float y = float(j) / float(maxCurves - 1);
    for (int k = 0; k < segments; ++k)
      for (auto uv : corners)
        vertices.push_back({1, (k + .5f * (uv[0] + 1)) / segments, y, float(j),
                            uv[0], uv[1]});
  }
  particles = int(vertices.size());
  uint32_t seed = 33;
  auto random = [&]() {
    seed = seed * 1664525u + 1013904223u;
    return float(seed >> 8) / 16777216.f;
  };
  // 2D R2 quasirandom sequence keeps any particle budget prefix evenly distributed.
  constexpr double kAlpha1 = 0.7548776662466927;
  constexpr double kAlpha2 = 0.5698402909980532;
  for (int i = 0; i < maxParticles; ++i) {
    const double idx = double(i + 1);
    double fx = 0.5 + idx * kAlpha1;
    fx -= std::floor(fx);
    double fy = 0.5 + idx * kAlpha2;
    fy -= std::floor(fy);
    quad(2, float(fx), float(fy), random());
  }
  stars = int(vertices.size());
  quad(3, .052f, .235f, 1.02f);
  quad(3, .113f, .390f, .88f);
  quad(3, .073f, .690f, .94f);
  quad(3, .909f, .270f, 1.08f);
  quad(3, .963f, .470f, .90f);
  quad(3, .883f, .650f, 1.04f);
  quad(3, .653f, .091f, .92f);
  quad(3, .317f, .090f, .84f);
}
} // namespace Cohavora::Effects
