// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "egl_host.h"
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#if defined(__OHOS__)
#include "rtc/ohos/ohos_native_frame_painter.h"
#endif

#include "renderer.h"
#include "theme_package.h"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>

namespace Cohavora::Effects {
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
struct GL {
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
  static constexpr auto glEnableVertexAttribArray =
      &::glEnableVertexAttribArray;
  static constexpr auto glVertexAttribPointer = &::glVertexAttribPointer;
  static constexpr auto glUniform4f = &::glUniform4f;
  static constexpr auto glUniform4fv = &::glUniform4fv;
  static constexpr auto glUniform3f = &::glUniform3f;
  static constexpr auto glUniform2f = &::glUniform2f;
  static constexpr auto glUniform1i = &::glUniform1i;
  static constexpr auto glDrawArrays = &::glDrawArrays;
  static constexpr auto glEnable = &::glEnable;
  static constexpr auto glBlendFuncSeparate = &::glBlendFuncSeparate;
  static constexpr auto glDisableVertexAttribArray =
      &::glDisableVertexAttribArray;
  static constexpr auto glGenTextures = &::glGenTextures;
  static constexpr auto glBindTexture = &::glBindTexture;
  static constexpr auto glTexImage2D = &::glTexImage2D;
  static constexpr auto glTexParameteri = &::glTexParameteri;
  static constexpr auto glDeleteTextures = &::glDeleteTextures;
  static constexpr auto glActiveTexture = &::glActiveTexture;
};
struct Input {
  Window window;
  Scene scene;
  Mode mode = Mode::Nebula;
  State state = State::Suspended;
  Palette palette{};
  float density = 1, x = 0, y = 0;
  bool pressed = false, ready = false;
  Clock::time_point lastTouch{};
  uint64_t revision = 0;
  std::shared_ptr<const ThemePackage> customPkg;
};
struct Target {
  Window window;
  EGLSurface surface = EGL_NO_SURFACE;
  Motion motion;
  Clock::time_point last = Clock::now(), due{};
  uint64_t revision = 0;
  bool failed = false, throttled = false;
};
// One context and one command stream across all decorative surfaces.
// Never terminate the process default display (also used by UI and RTC).
struct Device {
  GL gl;
  EGLDisplay display = EGL_NO_DISPLAY;
  EGLContext context = EGL_NO_CONTEXT;
  EGLConfig config{};
  Renderer renderer;
  Renderer::Cache cache;
  std::map<int, Target> targets;
  std::shared_ptr<const ThemePackage> appliedPkg;
  bool appliedHasPkg = false;
  bool open() {
#ifdef __OHOS__
    display = livekit::ohos::AcquireOhosEglDisplay();
    if (display == EGL_NO_DISPLAY)
      return false;
#else
    display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr))
      return false;
#endif
    EGLint attrs[] = {EGL_SURFACE_TYPE,
                      EGL_WINDOW_BIT,
                      EGL_RENDERABLE_TYPE,
                      EGL_OPENGL_ES2_BIT,
                      EGL_RED_SIZE,
                      8,
                      EGL_GREEN_SIZE,
                      8,
                      EGL_BLUE_SIZE,
                      8,
                      EGL_ALPHA_SIZE,
                      8,
                      EGL_NONE};
    EGLint count = 0;
    if (!eglChooseConfig(display, attrs, &config, 1, &count) || !count)
      return false;
    EGLint options[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    context = eglCreateContext(display, config, EGL_NO_CONTEXT, options);
    return context != EGL_NO_CONTEXT;
  }
  void drop(Target &t) {
    if (t.surface != EGL_NO_SURFACE) {
      eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
      eglDestroySurface(display, t.surface);
      t.surface = EGL_NO_SURFACE;
    }
    t.window.reset();
  }
  ~Device() {
    appliedPkg.reset();
    // Destruction of the private context also frees its buffers/program
    // when no valid window remains on which to make it current.
    for (auto &kv : targets)
      drop(kv.second);
    if (context != EGL_NO_CONTEXT)
      eglDestroyContext(display, context);
#ifdef __OHOS__
    if (display != EGL_NO_DISPLAY)
      livekit::ohos::ReleaseOhosEglDisplay(display);
#endif
    eglReleaseThread();
  }
  enum class DrawStatus { Drawn, SkippedTransient, Failed };
  DrawStatus draw(Target &t, const Input &in, float time,
                  const std::shared_ptr<const ThemePackage> &desiredPkg) {
    if (t.surface == EGL_NO_SURFACE) {
      t.window = in.window;
      t.surface = eglCreateWindowSurface(
          display, config,
          reinterpret_cast<EGLNativeWindowType>(t.window.get()), nullptr);
    }
    if (t.surface == EGL_NO_SURFACE ||
        !eglMakeCurrent(display, t.surface, t.surface, context))
      return DrawStatus::Failed;
    if (cache.expired() && !renderer.initialize(gl, cache, false))
      return DrawStatus::Failed;
    const std::shared_ptr<const ThemePackage> effectivePkg =
        (in.mode == Mode::Custom) ? desiredPkg : nullptr;
    if (effectivePkg != appliedPkg || bool(effectivePkg) != appliedHasPkg ||
        (effectivePkg && renderer.needsCustomTextureReupload(effectivePkg.get()))) {
      renderer.setCustomPackage(gl, effectivePkg.get());
      appliedPkg = effectivePkg;
      appliedHasPkg = bool(effectivePkg);
    }
    EGLint w = 0, h = 0;
    if (!eglQuerySurface(display, t.surface, EGL_WIDTH, &w) ||
        !eglQuerySurface(display, t.surface, EGL_HEIGHT, &h))
      return DrawStatus::Failed;
    if (w <= 0 || h <= 0)
      return DrawStatus::SkippedTransient;
    glViewport(0, 0, w, h);
    const float dpr = std::max(0.5f, in.density);
    const float lw = float(w) / dpr;
    const float lh = float(h) / dpr;
    DrawOptions opts;
    opts.dpr = dpr;
    opts.trail = t.motion.trail.data();
    opts.trailCount = Motion::kMaxTrailPoints;
    opts.trailReachScale = t.motion.trailReachScale;
    opts.globalIntensity = 1.f;
    renderer.drawWithOptions(gl, t.motion.frame, in.palette, lw, lh, time, opts);
    return eglSwapBuffers(display, t.surface) == EGL_TRUE
               ? DrawStatus::Drawn
               : DrawStatus::Failed;
  }
};

class Host {
  std::mutex mutex;
  std::condition_variable changed;
  std::thread worker;
  std::map<int, Input> inputs;
  std::shared_ptr<const ThemePackage> globalCustomPkg;
  bool mobileIdlePowerSave = true;
  bool running = false;
  bool stopping = false;
  uint32_t next = 1;
  uint64_t revision = 0;
  void run() {
    std::unique_lock lock(mutex);
    while (!stopping && !inputs.empty()) {
      lock.unlock();
      render();
      lock.lock();
    }
    running = false;
  }
  void render() {
    Device device;
    const auto start = Clock::now();
    const bool usable = device.open();
    std::unique_lock lock(mutex);
#if defined(__OHOS__)
    while (!stopping && (usable || !inputs.empty())) {
#else
    while (!inputs.empty()) {
#endif
      const auto observed = revision;
      for (auto it = device.targets.begin(); it != device.targets.end();) {
        if (inputs.contains(it->first)) {
          ++it;
          continue;
        }
        lock.unlock();
        device.drop(it->second);
        it = device.targets.erase(it);
        lock.lock();
      }
#if defined(__OHOS__)
      if (inputs.empty()) {
        if (stopping || !usable)
          break;
        if (observed == revision)
          changed.wait(lock);
        continue;
      }
#endif
      const bool busy = std::any_of(inputs.begin(), inputs.end(), [](auto &kv) {
        return kv.second.state == State::Processing;
      });
      auto deadline = Clock::time_point::max();
      for (auto it = inputs.begin(); it != inputs.end();) {
        int id = it->first;
        Input in = it->second;
        const std::shared_ptr<const ThemePackage> desiredPkg =
            in.customPkg ? in.customPkg : globalCustomPkg;
        ++it;
        if (!usable)
          continue;
        auto &t = device.targets[id];
        if (in.state == State::Suspended) {
          t.motion.change(State::Suspended);
          t.due = Clock::time_point::max();
          continue;
        }
        const auto now = Clock::now();
        if (t.failed)
          continue;
        if (t.throttled != busy) {
          t.throttled = busy;
          t.due = now;
        }
        if (t.revision != in.revision && t.due == Clock::time_point::max())
          t.due = std::max(now, t.last + 34ms);
        if (now >= t.due) {
          const bool wasStaticBeforeTick =
              (t.motion.frame.quality == Quality::Static);
          const float wallDeltaSec =
              (t.revision != 0 && now > t.last)
                  ? std::chrono::duration<float>(now - t.last).count()
                  : 0.f;
          if (t.revision == in.revision && !wasStaticBeforeTick)
            t.motion.observeDelay(
                std::chrono::duration<float, std::milli>(now - t.due).count());
          auto &m = t.motion;
          const bool restoring =
              !t.revision || m.frame.state == State::Suspended;
          t.revision = in.revision;
          m.frame.mobile = true;
          m.frame.mobileIdlePowerSave = mobileIdlePowerSave;
          m.frame.scene = in.scene;
          m.frame.mode = in.mode;
          m.change(in.state);
          if (restoring && in.state == State::Completed)
            m.frame.elapsed = 1.f;
          m.point(in.x, in.y, in.pressed && now - in.lastTouch < 250ms);
          m.advance(std::min(
              .1f, std::chrono::duration<float>(now - t.last).count()));
          t.last = now;
          if (wasStaticBeforeTick && m.frame.quality == Quality::Static) {
            m.tryRecoverFromStatic(wallDeltaSec,
                                   !busy && in.state != State::Suspended);
          }
          int fps = m.frame.fps(busy);
          t.due = fps ? now + std::chrono::milliseconds((999 + fps) / fps)
                      : Clock::time_point::max();
          lock.unlock();
          const auto status = device.draw(
              t, in, std::chrono::duration<float>(now - start).count(),
              desiredPkg);
          if (status == Device::DrawStatus::Failed) {
            device.drop(t);
            t.failed = true;
          }
          lock.lock();
          if (auto current = inputs.find(id); current != inputs.end()) {
            if (status == Device::DrawStatus::Drawn)
              current->second.ready = true;
            else if (status == Device::DrawStatus::Failed)
              current->second.ready = false;
          }
          it = inputs.upper_bound(id);
        }
        deadline = std::min(deadline, t.due);
      }
      if (observed != revision)
        continue;
      if (deadline == Clock::time_point::max())
        changed.wait(lock);
      else
        changed.wait_until(lock, deadline);
    }
  }

public:
  ~Host() {
    {
      std::lock_guard lock(mutex);
      stopping = true;
      inputs.clear();
      ++revision;
      changed.notify_one();
    }
    if (worker.joinable())
      worker.join();
  }
  int add(Window window, int scene) {
    std::lock_guard lock(mutex);
    if (stopping || !window || scene < 0 || scene > int(Scene::RoomPerimeter) ||
        inputs.size() >= 12 || next > 0x7fffffff)
      return 0;
    const int id = int(next++);
    inputs.emplace(id, Input{std::move(window), Scene(scene)});
    ++revision;
    if (!running) {
      if (worker.joinable())
        worker.join();
      running = true;
      worker = std::thread([this] { run(); });
    }
    changed.notify_one();
    return id;
  }
  template <class F> void update(int id, F apply) {
    std::lock_guard lock(mutex);
    if (auto it = inputs.find(id); it != inputs.end()) {
      if (!apply(it->second))
        return;
      it->second.revision = ++revision;
      changed.notify_one();
    }
  }
  void remove(int id) {
    std::lock_guard lock(mutex);
    if (inputs.erase(id)) {
      ++revision;
      changed.notify_one();
    }
  }
  void setCustomPackage(int id, std::shared_ptr<const ThemePackage> pkg) {
    std::lock_guard lock(mutex);
    if (id <= 0) {
      globalCustomPkg = std::move(pkg);
      for (auto &kv : inputs) {
        kv.second.customPkg.reset();
        kv.second.revision = ++revision;
      }
      changed.notify_one();
      return;
    }
    if (auto it = inputs.find(id); it != inputs.end()) {
      it->second.customPkg = std::move(pkg);
      it->second.revision = ++revision;
      changed.notify_one();
    }
  }
  void clearCustomPackage(int id) {
    std::lock_guard lock(mutex);
    if (id <= 0) {
      globalCustomPkg.reset();
      for (auto &kv : inputs) {
        kv.second.customPkg.reset();
        kv.second.revision = ++revision;
      }
      changed.notify_one();
      return;
    }
    if (auto it = inputs.find(id); it != inputs.end()) {
      it->second.customPkg.reset();
      it->second.revision = ++revision;
      changed.notify_one();
    }
  }
  void setMobileIdlePowerSave(bool enabled) {
    std::lock_guard lock(mutex);
    if (mobileIdlePowerSave == enabled)
      return;
    mobileIdlePowerSave = enabled;
    for (auto &kv : inputs)
      kv.second.revision = ++revision;
    changed.notify_one();
  }
  bool ready(int id) {
    std::lock_guard lock(mutex);
    auto it = inputs.find(id);
    return it != inputs.end() && it->second.ready;
  }
};
Host &host() {
  static Host value;
  return value;
}
} // namespace
int attach(Window window, int scene) {
  return host().add(std::move(window), scene);
}
void detach(int id) { host().remove(id); }
bool presented(int id) { return host().ready(id); }
void touch(int id, float x, float y, bool active) {
  host().update(id, [=](Input &in) {
    // Scroll gestures consumed by the UI can send many consecutive releases.
    if (!active && !in.pressed)
      return false;
    in.lastTouch = Clock::now();
    in.x = x;
    in.y = y;
    in.pressed = active;
    return true;
  });
}
void configure(int id, int state, uint32_t surface, uint32_t accent,
               float density, int mode) {
  if (mode < 0 || mode > int(Mode::Custom) || state < 0 ||
      state > int(State::Suspended))
    return;
  host().update(id, [=](Input &in) {
    in.mode = Mode(mode);
    in.state = in.mode == Mode::Simple ? State::Suspended : State(state);
    if (in.state == State::Suspended)
      in.pressed = false;
    in.palette = Palette::resolve(Color::rgb(surface), Color::rgb(accent));
    in.density = std::clamp(density, .5f, 8.f);
    return true;
  });
}

bool setCustomPackageZip(int id, const uint8_t *data, size_t size,
                         std::string &errOut, std::string *nameOut,
                         TonePolicy *tonePolicyOut, uint32_t *bgRgbOut,
                         float *meanLumaOut) {
  errOut.clear();
  if (nameOut)
    nameOut->clear();
  if (tonePolicyOut)
    *tonePolicyOut = TonePolicy::Auto;
  if (bgRgbOut)
    *bgRgbOut = 0;
  if (meanLumaOut)
    *meanLumaOut = -1.f;
  ThemePackage parsed;
  const auto res = parseThemePackageFromZip(data, size, parsed);
  if (!res.ok) {
    errOut = !res.safeMessage.empty() ? res.safeMessage : res.errorCode;
    return false;
  }
  if (!parsed.bgMobileWebp.empty()) {
    parsed.bgDesktopWebp = std::move(parsed.bgMobileWebp);
    parsed.bgMobileWebp.clear();
  }
  if (nameOut)
    *nameOut = parsed.name;
  if (tonePolicyOut)
    *tonePolicyOut = parsed.tonePolicy;
  if (bgRgbOut)
    *bgRgbOut = parsed.backgroundRgb;
  if (meanLumaOut)
    *meanLumaOut = parsed.luminance.meanLuma;
  host().setCustomPackage(id, std::make_shared<const ThemePackage>(std::move(parsed)));
  return true;
}

bool setCustomShareCode(int id, std::string_view code, std::string &errOut,
                        std::string *nameOut, TonePolicy *tonePolicyOut,
                        uint32_t *bgRgbOut, float *meanLumaOut) {
  errOut.clear();
  if (nameOut)
    nameOut->clear();
  if (tonePolicyOut)
    *tonePolicyOut = TonePolicy::Auto;
  if (bgRgbOut)
    *bgRgbOut = 0;
  if (meanLumaOut)
    *meanLumaOut = -1.f;
  ThemePackage parsed;
  const auto res = parseThemeShareCode(code, parsed);
  if (!res.ok) {
    errOut = !res.safeMessage.empty() ? res.safeMessage : res.errorCode;
    return false;
  }
  if (!parsed.bgMobileWebp.empty()) {
    parsed.bgDesktopWebp = std::move(parsed.bgMobileWebp);
    parsed.bgMobileWebp.clear();
  }
  if (nameOut)
    *nameOut = parsed.name;
  if (tonePolicyOut)
    *tonePolicyOut = parsed.tonePolicy;
  if (bgRgbOut)
    *bgRgbOut = parsed.backgroundRgb;
  if (meanLumaOut)
    *meanLumaOut = parsed.luminance.meanLuma;
  host().setCustomPackage(id, std::make_shared<const ThemePackage>(std::move(parsed)));
  return true;
}

void clearCustomPackage(int id) { host().clearCustomPackage(id); }

void setMobileIdlePowerSave(bool enabled) {
  host().setMobileIdlePowerSave(enabled);
}
} // namespace Cohavora::Effects
