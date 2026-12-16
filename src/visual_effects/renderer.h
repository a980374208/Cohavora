// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
// Include after the host's GL declarations. The host owns the current context.
#include "effect.h"
#include "shaders.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>

namespace Cohavora::Effects {
class Renderer {
  struct Resources {
    GLuint program = 0, buffer = 0;
    GLint base, accent, light, pointer, size, action, moon, topClip;
    int curves, particles, stars;
  };
  std::shared_ptr<Resources> resources_;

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
    res->moon = gl.glGetUniformLocation(pr, "moon");
    res->topClip = gl.glGetUniformLocation(pr, "topClip");
    res->action = gl.glGetUniformLocation(pr, "action");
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
      gl.glDeleteBuffers(1, &resources_->buffer);
      gl.glDeleteProgram(resources_->program);
    }
    resources_.reset();
  }
  template <typename GL>
  void draw(GL &gl, const Frame &f, const Palette &palette, float w, float h,
            float time, float moonX = -1.f, float moonY = 0.f, float moonRadius = 0.f,
            float topRadius = 0.f, float dpr = 1.f) {
    if (!resources_ || w < 1 || h < 1)
      return;
    const auto &r = *resources_;
    auto p = profile(f.scene, f.mobile);
    float scale = f.quality == Quality::High     ? 1.f
                  : f.quality == Quality::Medium ? .65f
                  : f.quality == Quality::Low    ? .35f
                                                 : 0.f;
    gl.glDisable(GL_DEPTH_TEST);
    gl.glDisable(GL_CULL_FACE);
    gl.glDisable(GL_SCISSOR_TEST);
    gl.glUseProgram(r.program);
    gl.glBindBuffer(GL_ARRAY_BUFFER, r.buffer);
    gl.glEnableVertexAttribArray(0);
    gl.glEnableVertexAttribArray(1);
    gl.glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
    gl.glVertexAttribPointer(
        1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
        reinterpret_cast<const void *>(offsetof(Vertex, u)));
    auto color = [&](GLint loc, Color v, float a) {
      gl.glUniform4f(loc, v.r, v.g, v.b, a);
    };
    color(r.base, palette.surface, palette.dark);
    color(r.accent, palette.accent,
          f.quality == Quality::Disabled ? 0.f : p.strength);
    gl.glUniform3f(r.light, palette.light.r, palette.light.g, palette.light.b);
    gl.glUniform4f(r.pointer, f.x, f.y, f.influence, time);
    gl.glUniform4f(r.size, w, h, f.mobile ? 1.f : 0.f, float(f.scene));
    gl.glUniform3f(r.topClip, std::round(w * dpr), std::round(h * dpr), topRadius * dpr);
    const float pulse =
        f.state == State::Completed ? std::max(0.f, 1 - f.elapsed / .8f) : 0.f;
    gl.glUniform2f(r.action, f.state == State::Processing ? 1.f : 0.f, pulse);
    gl.glUniform4f(r.moon, 0.f, 0.f, 0.f, 0.f);
    gl.glDisable(GL_BLEND);
    gl.glDrawArrays(GL_TRIANGLES, 0, 6);
    if (scale > 0) {
      gl.glEnable(GL_BLEND);
      gl.glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                             GL_ONE_MINUS_SRC_ALPHA);
      gl.glDrawArrays(GL_TRIANGLES, r.curves,
                      int(p.curves * scale) * Mesh::segments * 6);
      gl.glDrawArrays(GL_TRIANGLES, r.particles, int(p.particles * scale) * 6);
      gl.glDrawArrays(GL_TRIANGLES, r.stars, p.stars * 6);
      gl.glDisable(GL_BLEND);
    }
    // Reuse the background quad. Restrict lunar shading to a small rectangle.
    if (f.mode == Mode::Moonlight && f.quality != Quality::Disabled &&
        w >= 160 && h >= 32) {
      const bool home = f.scene == Scene::Home;
      const bool ai = f.scene == Scene::Assistant || f.scene == Scene::Minutes;
      const float space = home && !f.mobile ? std::max(0.f, (w - 700.f) * .5f) : w * .23f;
      const bool mobileLogin = f.mobile && f.scene == Scene::Login;
      const bool compact = f.mobile && f.scene == Scene::Panel;
      const bool banner = !f.mobile && f.scene == Scene::Hero;
      const float radius = moonX >= 0 ? moonRadius : std::min({mobileLogin ? 23.f : compact ? std::min(18.f, w * .044f) :
          home ? (f.mobile ? 16.f : 43.f) : f.mobile ? 14.f : (ai ? 20.f : 29.f), space * .30f, h * .29f});
      const float cx = moonX >= 0 ? moonX : banner ? w * .56f : mobileLogin ? w * .835f :
                       home ? w - std::min(space * .52f, 96.f) :
                       w * (ai ? .60f : compact ? .55f : .825f);
      const float cy = moonX >= 0 ? moonY : mobileLogin ? h * .42f : home ? std::min(f.mobile ? 21.f : 108.f, h * .26f)
                           : std::min(h * .5f, 60.f);
      if (radius >= 8.f) {
        gl.glUniform4f(r.moon, cx, cy, radius, f.mobile ? std::min(scale, .55f) : scale);
        gl.glEnable(GL_BLEND);
        gl.glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                               GL_ONE_MINUS_SRC_ALPHA);
        gl.glDrawArrays(GL_TRIANGLES, 0, 6);
        gl.glDisable(GL_BLEND);
      }
    }
    gl.glDisableVertexAttribArray(0);
    gl.glDisableVertexAttribArray(1);
    gl.glBindBuffer(GL_ARRAY_BUFFER, 0);
    gl.glUseProgram(0);
  }
};
} // namespace Cohavora::Effects
