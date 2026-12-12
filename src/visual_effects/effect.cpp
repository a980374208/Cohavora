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
  const int target = moving || entrance ? p.activeFps : p.idleFps;
  return std::min(target, busy || quality == Quality::Low ? 12
                          : quality == Quality::Medium    ? 24
                                                          : 60);
}
void Motion::change(State state) {
  if (frame.state == state)
    return;
  frame.state = state;
  frame.elapsed = 0;
  if (frame.quality == Quality::Static && state == State::Processing)
    frame.quality = Quality::Low;
}
void Motion::observeDelay(float millis) {
  if (frame.quality >= Quality::Static)
    return;
  if (millis > 12.f) {
    stable_ = 0;
    if (++slow_ >= 5) {
      frame.quality = Quality(int(frame.quality) + 1);
      slow_ = 0;
    }
  } else {
    slow_ = std::max(0, slow_ - 1);
    if (++stable_ >= 120) {
      if (frame.quality != Quality::High)
        frame.quality = Quality(int(frame.quality) - 1);
      stable_ = 0;
    }
  }
}
void Motion::point(float x, float y, bool active) {
  active_ = active;
  if (!active)
    return;
  x_ = std::clamp(x, 0.f, 1.f);
  y_ = std::clamp(y, 0.f, 1.f);
  if (frame.influence == 0) {
    frame.x = x_;
    frame.y = y_;
    frame.influence = .01f;
  }
}
void Motion::advance(float seconds) {
  frame.elapsed = std::min(3600.f, frame.elapsed + seconds);
  const float f = 1 - std::exp(-seconds * 14.f);
  frame.x += (x_ - frame.x) * f;
  frame.y += (y_ - frame.y) * f;
  frame.influence += ((active_ ? 1.f : 0.f) - frame.influence) *
                     (1 - std::exp(-seconds * 11.f));
  if (!active_ && frame.influence < .003f)
    frame.influence = 0;
}
Mesh::Mesh() {
  constexpr auto corners = std::array<std::array<float, 2>, 6>{
      {{-1, -1}, {1, -1}, {1, 1}, {1, 1}, {-1, 1}, {-1, -1}}};
  vertices.reserve(6 * (1 + segments * 32 + 1350 + 4));
  auto quad = [&](float kind, float x, float y, float seed) {
    for (auto uv : corners)
      vertices.push_back({kind, x, y, seed, uv[0], uv[1]});
  };
  quad(0, 0, 0, 0);
  curves = int(vertices.size());
  // Low-discrepancy ordering keeps the full wave visible at lower quality.
  for (int j = 0; j < 32; ++j)
    for (int k = 0; k < segments; ++k)
      for (auto uv : corners)
        vertices.push_back({1, (k + .5f * (uv[0] + 1)) / segments,
                            float((j * 13) % 32) / 31, 0, uv[0], uv[1]});
  particles = int(vertices.size());
  uint32_t seed = 33;
  auto random = [&]() {
    seed = seed * 1664525u + 1013904223u;
    return float(seed >> 8) / 16777216.f;
  };
  for (int i = 0; i < 1350; ++i) {
    const auto x = random(), y = random(), s = random();
    quad(2, x, y, s);
  }
  stars = int(vertices.size());
  quad(3, .11f, .45f, 1);
  quad(3, .86f, .57f, 1.1f);
  quad(3, .69f, .31f, .8f);
  quad(3, .30f, .21f, .65f);
}
} // namespace Cohavora::Effects
