// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "napi_common.h"
#include "visual_effects/egl_host.h"
#include <charconv>
#include <cmath>
#include <native_window/external_window.h>

namespace cohavora::ohos_napi {
namespace {
namespace fx = Cohavora::Effects;
napi_value AttachEffect(napi_env env, napi_callback_info info) {
  napi_value args[2]{};
  size_t count = 2;
  std::string value;
  int32_t scene = 0;
  if (napi_get_cb_info(env, info, &count, args, nullptr, nullptr) != napi_ok ||
      count != 2 || !GetUtf8(env, args[0], &value) ||
      !GetInt32(env, args[1], &scene))
    return MakeInt32(env, 0);
  uint64_t sid = 0;
  const auto parsed =
      std::from_chars(value.data(), value.data() + value.size(), sid);
  OHNativeWindow *window = nullptr;
  if (parsed.ec != std::errc() || parsed.ptr != value.data() + value.size() ||
      !sid ||
      OH_NativeWindow_CreateNativeWindowFromSurfaceId(sid, &window) != 0 ||
      !window)
    return MakeInt32(env, 0);
  return MakeInt32(
      env, fx::attach(fx::Window(window, OH_NativeWindow_DestroyNativeWindow),
                      scene));
}
napi_value ConfigureEffect(napi_env env, napi_callback_info info) {
  napi_value args[6]{};
  size_t count = 6;
  int32_t id, state, mode;
  uint32_t surface, accent;
  double density;
  if (napi_get_cb_info(env, info, &count, args, nullptr, nullptr) == napi_ok &&
      count == 6 && GetInt32(env, args[0], &id) &&
      GetInt32(env, args[1], &state) && GetUint32(env, args[2], &surface) &&
      GetUint32(env, args[3], &accent) && GetDouble(env, args[4], &density) &&
      GetInt32(env, args[5], &mode) && std::isfinite(density)) {
    fx::configure(id, state, surface, accent, float(density), mode);
  }
  return MakeUndefined(env);
}
napi_value TouchEffect(napi_env env, napi_callback_info info) {
  napi_value args[4]{};
  size_t count = 4;
  int32_t id;
  double x, y;
  bool active;
  if (napi_get_cb_info(env, info, &count, args, nullptr, nullptr) == napi_ok &&
      count == 4 && GetInt32(env, args[0], &id) &&
      GetDouble(env, args[1], &x) && GetDouble(env, args[2], &y) &&
      GetBool(env, args[3], &active) && std::isfinite(x) && std::isfinite(y))
    fx::touch(id, float(x), float(y), active);
  return MakeUndefined(env);
}
template <bool Release>
napi_value EffectStatus(napi_env env, napi_callback_info info) {
  napi_value arg{};
  size_t count = 1;
  int32_t id;
  if (napi_get_cb_info(env, info, &count, &arg, nullptr, nullptr) != napi_ok ||
      !count || !GetInt32(env, arg, &id))
    return MakeBool(env, false);
  if constexpr (Release) {
    fx::detach(id);
    return MakeUndefined(env);
  }
  return MakeBool(env, fx::presented(id));
}
} // namespace
void RegisterVisualEffects(std::vector<napi_property_descriptor> &out) {
  out.push_back(MakeMethod("attachVisualEffect", &AttachEffect));
  out.push_back(MakeMethod("configureVisualEffect", &ConfigureEffect));
  out.push_back(MakeMethod("touchVisualEffect", &TouchEffect));
  out.push_back(MakeMethod("detachVisualEffect", &EffectStatus<true>));
  out.push_back(MakeMethod("visualEffectReady", &EffectStatus<false>));
}
} // namespace cohavora::ohos_napi
