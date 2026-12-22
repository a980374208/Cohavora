// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "napi_common.h"
#include "visual_effects/egl_host.h"
#include "visual_effects/theme_package.h"
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <native_window/external_window.h>
#include <string>

namespace cohavora::ohos_napi {
namespace {
namespace fx = Cohavora::Effects;
constexpr size_t kMaxArchiveBytes = 20u * 1024u * 1024u;

napi_value MakeThemeValidationObject(napi_env env, bool ok,
                                     const std::string &errorCode,
                                     const std::string &error,
                                     const std::string &name,
                                     int32_t tonePolicy = 0,
                                     uint32_t backgroundRgb = 0,
                                     double meanLuma = -1.0) {
  napi_value obj = nullptr;
  napi_create_object(env, &obj);
  SetProp(env, obj, "ok", MakeBool(env, ok));
  SetProp(env, obj, "errorCode", MakeStringView(env, errorCode));
  SetProp(env, obj, "error", MakeStringView(env, error));
  SetProp(env, obj, "name", MakeStringView(env, name));
  SetProp(env, obj, "tonePolicy", MakeInt32(env, tonePolicy));
  SetProp(env, obj, "backgroundRgb", MakeUint32(env, backgroundRgb));
  SetProp(env, obj, "meanLuma", MakeDouble(env, meanLuma));
  return obj;
}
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

napi_value ValidateThemeZip(napi_env env, napi_callback_info info) {
  napi_value arg{};
  size_t count = 1;
  if (napi_get_cb_info(env, info, &count, &arg, nullptr, nullptr) != napi_ok ||
      count < 1) {
    return MakeThemeValidationObject(env, false, "INVALID_ARGUMENT",
                                     "Expected archive bytes.", "");
  }
  const uint8_t *ptr = nullptr;
  size_t len = 0;
  if (!BorrowByteSpan(env, arg, &ptr, &len)) {
    return MakeThemeValidationObject(env, false, "INVALID_ARGUMENT",
                                     "Invalid archive byte buffer.", "");
  }
  if (!ptr || len == 0) {
    return MakeThemeValidationObject(env, false, "EMPTY_ARCHIVE",
                                     "Theme archive is empty.", "");
  }
  if (len > kMaxArchiveBytes) {
    return MakeThemeValidationObject(env, false, "ARCHIVE_TOO_LARGE",
                                     "Theme archive exceeds 20 MB limit.", "");
  }
  fx::ThemePackage pkg;
  const fx::ValidationResult res = fx::parseThemePackageFromZip(ptr, len, pkg);
  return MakeThemeValidationObject(
      env, res.ok, res.ok ? "OK" : res.errorCode,
      res.ok ? "" : res.safeMessage, res.ok ? pkg.name : "",
      res.ok ? static_cast<int32_t>(pkg.tonePolicy) : 0,
      res.ok ? pkg.backgroundRgb : 0u,
      res.ok ? static_cast<double>(pkg.luminance.meanLuma) : -1.0);
}

napi_value ValidateThemeShareCode(napi_env env, napi_callback_info info) {
  napi_value arg{};
  size_t count = 1;
  std::string code;
  if (napi_get_cb_info(env, info, &count, &arg, nullptr, nullptr) != napi_ok ||
      count < 1 || !GetUtf8(env, arg, &code)) {
    return MakeThemeValidationObject(env, false, "INVALID_ARGUMENT",
                                     "Expected share code string.", "");
  }
  fx::ThemePackage pkg;
  const fx::ValidationResult res = fx::parseThemeShareCode(code, pkg);
  return MakeThemeValidationObject(
      env, res.ok, res.ok ? "OK" : res.errorCode,
      res.ok ? "" : res.safeMessage, res.ok ? pkg.name : "",
      res.ok ? static_cast<int32_t>(pkg.tonePolicy) : 0,
      res.ok ? pkg.backgroundRgb : 0u,
      res.ok ? static_cast<double>(pkg.luminance.meanLuma) : -1.0);
}

napi_value SetCustomThemeZip(napi_env env, napi_callback_info info) {
  napi_value args[2]{};
  size_t count = 2;
  int32_t id = 0;
  if (napi_get_cb_info(env, info, &count, args, nullptr, nullptr) != napi_ok ||
      count < 2 || !GetInt32(env, args[0], &id)) {
    return MakeThemeValidationObject(env, false, "INVALID_ARGUMENT",
                                     "Expected surface id and archive bytes.", "");
  }
  const uint8_t *ptr = nullptr;
  size_t len = 0;
  if (!BorrowByteSpan(env, args[1], &ptr, &len)) {
    return MakeThemeValidationObject(env, false, "INVALID_ARGUMENT",
                                     "Invalid archive byte buffer.", "");
  }
  if (!ptr || len == 0) {
    return MakeThemeValidationObject(env, false, "EMPTY_ARCHIVE",
                                     "Theme archive is empty.", "");
  }
  if (len > kMaxArchiveBytes) {
    return MakeThemeValidationObject(env, false, "ARCHIVE_TOO_LARGE",
                                     "Theme archive exceeds 20 MB limit.", "");
  }
  std::string errMsg;
  std::string name;
  fx::TonePolicy tonePolicy = fx::TonePolicy::Auto;
  uint32_t bgRgb = 0;
  float meanLuma = -1.f;
  const bool ok = fx::setCustomPackageZip(id, ptr, len, errMsg, &name,
                                          &tonePolicy, &bgRgb, &meanLuma);
  return MakeThemeValidationObject(
      env, ok, ok ? "OK" : "INVALID_THEME", errMsg, ok ? name : "",
      ok ? static_cast<int32_t>(tonePolicy) : 0, ok ? bgRgb : 0u,
      ok ? static_cast<double>(meanLuma) : -1.0);
}

napi_value SetCustomThemeShareCode(napi_env env, napi_callback_info info) {
  napi_value args[2]{};
  size_t count = 2;
  int32_t id = 0;
  std::string code;
  if (napi_get_cb_info(env, info, &count, args, nullptr, nullptr) != napi_ok ||
      count < 2 || !GetInt32(env, args[0], &id) ||
      !GetUtf8(env, args[1], &code)) {
    return MakeThemeValidationObject(env, false, "INVALID_ARGUMENT",
                                     "Expected surface id and share code.", "");
  }
  std::string errMsg;
  std::string name;
  fx::TonePolicy tonePolicy = fx::TonePolicy::Auto;
  uint32_t bgRgb = 0;
  float meanLuma = -1.f;
  const bool ok = fx::setCustomShareCode(id, code, errMsg, &name, &tonePolicy,
                                         &bgRgb, &meanLuma);
  return MakeThemeValidationObject(
      env, ok, ok ? "OK" : "INVALID_SHARE_CODE", errMsg, ok ? name : "",
      ok ? static_cast<int32_t>(tonePolicy) : 0, ok ? bgRgb : 0u,
      ok ? static_cast<double>(meanLuma) : -1.0);
}

napi_value ResolveEffectiveTone(napi_env env, napi_callback_info info) {
  napi_value args[4]{};
  size_t count = 4;
  int32_t userTone = 0;
  int32_t tonePolicy = 0;
  uint32_t bgRgb = 0;
  double meanLuma = -1.0;
  if (napi_get_cb_info(env, info, &count, args, nullptr, nullptr) != napi_ok ||
      count < 3 || !GetInt32(env, args[0], &userTone) ||
      !GetInt32(env, args[1], &tonePolicy) ||
      !GetUint32(env, args[2], &bgRgb)) {
    return MakeInt32(env, userTone);
  }
  if (count >= 4) {
    double parsed = -1.0;
    if (GetDouble(env, args[3], &parsed) && std::isfinite(parsed)) {
      meanLuma = parsed;
    }
  }
  const auto user = static_cast<fx::EffectiveTone>(
      (userTone >= 0 && userTone <= 2) ? userTone : 0);
  const auto policy = static_cast<fx::TonePolicy>(
      (tonePolicy >= 0 && tonePolicy <= 3) ? tonePolicy : 0);
  return MakeInt32(env, static_cast<int32_t>(fx::resolveEffectiveTone(
                            user, policy, bgRgb, static_cast<float>(meanLuma))));
}

napi_value ClearCustomTheme(napi_env env, napi_callback_info info) {
  napi_value arg{};
  size_t count = 1;
  int32_t id = 0;
  if (napi_get_cb_info(env, info, &count, &arg, nullptr, nullptr) == napi_ok &&
      count >= 1) {
    GetInt32(env, arg, &id);
  }
  fx::clearCustomPackage(id);
  return MakeUndefined(env);
}

napi_value SetVisualEffectIdlePowerSave(napi_env env, napi_callback_info info) {
  napi_value arg{};
  size_t count = 1;
  bool enabled = true;
  if (napi_get_cb_info(env, info, &count, &arg, nullptr, nullptr) == napi_ok &&
      count >= 1 && GetBool(env, arg, &enabled)) {
    fx::setMobileIdlePowerSave(enabled);
  }
  return MakeUndefined(env);
}
} // namespace
void RegisterVisualEffects(std::vector<napi_property_descriptor> &out) {
  out.push_back(MakeMethod("attachVisualEffect", &AttachEffect));
  out.push_back(MakeMethod("configureVisualEffect", &ConfigureEffect));
  out.push_back(MakeMethod("touchVisualEffect", &TouchEffect));
  out.push_back(MakeMethod("detachVisualEffect", &EffectStatus<true>));
  out.push_back(MakeMethod("visualEffectReady", &EffectStatus<false>));
  out.push_back(MakeMethod("validateThemeZip", &ValidateThemeZip));
  out.push_back(MakeMethod("validateThemeShareCode", &ValidateThemeShareCode));
  out.push_back(MakeMethod("setCustomThemeZip", &SetCustomThemeZip));
  out.push_back(MakeMethod("setCustomThemeShareCode", &SetCustomThemeShareCode));
  out.push_back(MakeMethod("clearCustomTheme", &ClearCustomTheme));
  out.push_back(MakeMethod("setVisualEffectIdlePowerSave", &SetVisualEffectIdlePowerSave));
  out.push_back(MakeMethod("resolveEffectiveTone", &ResolveEffectiveTone));
}
} // namespace cohavora::ohos_napi
