// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace Cohavora::Effects {
enum class Mode { Simple, Nebula, Moonlight };
enum class Scene { Login, Home, Hero, Assistant, Minutes, Panel };
enum class State { Idle, Processing, Completed, Failed, Suspended };
enum class Quality { High, Medium, Low, Static, Disabled };

struct Color {
  float r, g, b;
  static Color rgb(uint32_t argb);
};
struct Palette {
  Color surface, accent, light;
  float dark;
  static Palette resolve(Color surface, Color accent);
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
  Mode mode = Mode::Nebula;
  float x = .5f, y = .5f, influence = 0, elapsed = 0;
  int fps(bool busy) const;
};
class Motion {
public:
  Frame frame;
  void point(float x, float y, bool active);
  void change(State state);
  void advance(float seconds);
  // Scheduling lateness is a pressure signal, not a GPU timing measurement.
  void observeDelay(float millis);

private:
  float x_ = .5f, y_ = .5f;
  bool active_ = false;
  int slow_ = 0, stable_ = 0;
};
struct Vertex {
  float kind, x, y, seed, u, v;
};
struct Mesh {
  std::vector<Vertex> vertices;
  int curves, particles, stars;
  static constexpr int segments = 64;
  Mesh();
};
} // namespace Cohavora::Effects
