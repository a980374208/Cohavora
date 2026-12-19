// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "jni_room.h"
#include "visual_effects/effect.h"
#include "visual_effects/theme_package.h"
#if defined(__ANDROID__)
#include "visual_effects/egl_host.h"
#include <android/native_window_jni.h>
#endif
#include <cstddef>
#include <cstdint>
#include <jni.h>
#include <string>
#include <vector>

namespace fx = Cohavora::Effects;

namespace {

constexpr size_t kMaxArchiveBytes = 20u * 1024u * 1024u;

jobjectArray PackThemeResult(JNIEnv *env, bool ok, const std::string &code,
                             const std::string &message,
                             const std::string &name,
                             int tonePolicy = 0,
                             uint32_t bgRgb = 0,
                             float meanLuma = -1.f) {
  return cohavora::jni::PackStringArray(
      env, {ok ? "1" : "0", code, message, name,
            std::to_string(tonePolicy), std::to_string(bgRgb),
            std::to_string(meanLuma)});
}

bool ReadZipBytesBounded(JNIEnv *env, jbyteArray zipBytes,
                         std::vector<uint8_t> &out, std::string &errCode,
                         std::string &errMsg) {
  out.clear();
  if (!zipBytes) {
    errCode = "NULL_ARCHIVE";
    errMsg = "Theme archive is empty.";
    return false;
  }
  const jsize len = env->GetArrayLength(zipBytes);
  if (env->ExceptionCheck()) {
    cohavora::jni::ClearPendingJavaException(env);
    errCode = "JNI_ERROR";
    errMsg = "Failed to inspect archive buffer.";
    return false;
  }
  if (len <= 0) {
    errCode = "EMPTY_ARCHIVE";
    errMsg = "Theme archive is empty.";
    return false;
  }
  const auto byteLen = static_cast<size_t>(len);
  if (byteLen > kMaxArchiveBytes) {
    errCode = "ARCHIVE_TOO_LARGE";
    errMsg = "Theme archive exceeds 20 MB limit.";
    return false;
  }
  out.resize(byteLen);
  env->GetByteArrayRegion(zipBytes, 0, len,
                          reinterpret_cast<jbyte *>(out.data()));
  if (env->ExceptionCheck()) {
    cohavora::jni::ClearPendingJavaException(env);
    out.clear();
    errCode = "JNI_ERROR";
    errMsg = "Failed to read archive bytes.";
    return false;
  }
  return true;
}

} // namespace

extern "C" JNIEXPORT jint JNICALL
Java_com_cohavora_core_designsystem_EffectBridge_attach(JNIEnv *env, jobject,
                                                        jobject surface,
                                                        jint scene) {
#if defined(__ANDROID__)
  return cohavora::jni::JniBoundary(env, jint(0), [&]() -> jint {
    if (!surface)
      return 0;
    auto *window = ANativeWindow_fromSurface(env, surface);
    if (!window)
      return 0;
    return fx::attach(fx::Window(window, ANativeWindow_release), scene);
  });
#else
  (void)env;
  (void)surface;
  (void)scene;
  return 0;
#endif
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_core_designsystem_EffectBridge_configure(JNIEnv *env, jobject,
                                                           jint id, jint state,
                                                           jint surface,
                                                           jint accent,
                                                           jfloat density,
                                                           jint mode) {
#if defined(__ANDROID__)
  cohavora::jni::JniBoundaryVoid(env, [&]() {
    // Historical Moonlight (2) falls back safely to Nebula (1).
    const int safeMode = (mode == 2) ? static_cast<int>(fx::Mode::Nebula) : mode;
    fx::configure(id, state, static_cast<uint32_t>(surface),
                  static_cast<uint32_t>(accent), density, safeMode);
  });
#else
  (void)env;
  (void)id;
  (void)state;
  (void)surface;
  (void)accent;
  (void)density;
  (void)mode;
#endif
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_core_designsystem_EffectBridge_touch(JNIEnv *env, jobject,
                                                       jint id, jfloat x,
                                                       jfloat y,
                                                       jboolean active) {
#if defined(__ANDROID__)
  cohavora::jni::JniBoundaryVoid(env, [&]() {
    fx::touch(id, x, y, active == JNI_TRUE);
  });
#else
  (void)env;
  (void)id;
  (void)x;
  (void)y;
  (void)active;
#endif
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_core_designsystem_EffectBridge_detach(JNIEnv *env, jobject,
                                                        jint id) {
#if defined(__ANDROID__)
  cohavora::jni::JniBoundaryVoid(env, [&]() { fx::detach(id); });
#else
  (void)env;
  (void)id;
#endif
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_core_designsystem_EffectBridge_validateThemeZip(
    JNIEnv *env, jobject, jbyteArray zipBytes) {
  return cohavora::jni::JniBoundary(
      env, static_cast<jobjectArray>(nullptr), [&]() -> jobjectArray {
        std::vector<uint8_t> bytes;
        std::string errCode;
        std::string errMsg;
        if (!ReadZipBytesBounded(env, zipBytes, bytes, errCode, errMsg)) {
          return PackThemeResult(env, false, errCode, errMsg, "");
        }
        fx::ThemePackage pkg;
        const fx::ValidationResult res =
            fx::parseThemePackageFromZip(bytes.data(), bytes.size(), pkg);
        return PackThemeResult(env, res.ok, res.ok ? "OK" : res.errorCode,
                               res.ok ? "" : res.safeMessage,
                               res.ok ? pkg.name : "",
                               res.ok ? static_cast<int>(pkg.tonePolicy) : 0,
                               res.ok ? pkg.backgroundRgb : 0u,
                               res.ok ? pkg.luminance.meanLuma : -1.f);
      });
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_core_designsystem_EffectBridge_validateThemeShareCode(
    JNIEnv *env, jobject, jstring codeStr) {
  return cohavora::jni::JniBoundary(
      env, static_cast<jobjectArray>(nullptr), [&]() -> jobjectArray {
        const std::string code = cohavora::jni::JStringToUtf8(env, codeStr);
        fx::ThemePackage pkg;
        const fx::ValidationResult res = fx::parseThemeShareCode(code, pkg);
        return PackThemeResult(env, res.ok, res.ok ? "OK" : res.errorCode,
                               res.ok ? "" : res.safeMessage,
                               res.ok ? pkg.name : "",
                               res.ok ? static_cast<int>(pkg.tonePolicy) : 0,
                               res.ok ? pkg.backgroundRgb : 0u,
                               res.ok ? pkg.luminance.meanLuma : -1.f);
      });
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_core_designsystem_EffectBridge_setCustomThemeZip(
    JNIEnv *env, jobject, jint id, jbyteArray zipBytes) {
  return cohavora::jni::JniBoundary(
      env, static_cast<jobjectArray>(nullptr), [&]() -> jobjectArray {
        std::vector<uint8_t> bytes;
        std::string errCode;
        std::string errMsg;
        if (!ReadZipBytesBounded(env, zipBytes, bytes, errCode, errMsg)) {
          return PackThemeResult(env, false, errCode, errMsg, "");
        }
#if defined(__ANDROID__)
        std::string name;
        fx::TonePolicy tonePolicy = fx::TonePolicy::Auto;
        uint32_t bgRgb = 0;
        float meanLuma = -1.f;
        const bool ok = fx::setCustomPackageZip(id, bytes.data(), bytes.size(),
                                                errMsg, &name, &tonePolicy,
                                                &bgRgb, &meanLuma);
        return PackThemeResult(env, ok, ok ? "OK" : "INVALID_THEME", errMsg,
                               ok ? name : "",
                               ok ? static_cast<int>(tonePolicy) : 0,
                               ok ? bgRgb : 0u,
                               ok ? meanLuma : -1.f);
#else
        (void)id;
        fx::ThemePackage pkg;
        const fx::ValidationResult res =
            fx::parseThemePackageFromZip(bytes.data(), bytes.size(), pkg);
        return PackThemeResult(env, res.ok, res.ok ? "OK" : res.errorCode,
                               res.ok ? "" : res.safeMessage,
                               res.ok ? pkg.name : "",
                               res.ok ? static_cast<int>(pkg.tonePolicy) : 0,
                               res.ok ? pkg.backgroundRgb : 0u,
                               res.ok ? pkg.luminance.meanLuma : -1.f);
#endif
      });
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_core_designsystem_EffectBridge_setCustomThemeShareCode(
    JNIEnv *env, jobject, jint id, jstring codeStr) {
  return cohavora::jni::JniBoundary(
      env, static_cast<jobjectArray>(nullptr), [&]() -> jobjectArray {
        const std::string code = cohavora::jni::JStringToUtf8(env, codeStr);
#if defined(__ANDROID__)
        std::string errMsg;
        std::string name;
        fx::TonePolicy tonePolicy = fx::TonePolicy::Auto;
        uint32_t bgRgb = 0;
        float meanLuma = -1.f;
        const bool ok = fx::setCustomShareCode(id, code, errMsg, &name,
                                               &tonePolicy, &bgRgb, &meanLuma);
        return PackThemeResult(env, ok, ok ? "OK" : "INVALID_SHARE_CODE",
                               errMsg, ok ? name : "",
                               ok ? static_cast<int>(tonePolicy) : 0,
                               ok ? bgRgb : 0u,
                               ok ? meanLuma : -1.f);
#else
        (void)id;
        fx::ThemePackage pkg;
        const fx::ValidationResult res = fx::parseThemeShareCode(code, pkg);
        return PackThemeResult(env, res.ok, res.ok ? "OK" : res.errorCode,
                               res.ok ? "" : res.safeMessage,
                               res.ok ? pkg.name : "",
                               res.ok ? static_cast<int>(pkg.tonePolicy) : 0,
                               res.ok ? pkg.backgroundRgb : 0u,
                               res.ok ? pkg.luminance.meanLuma : -1.f);
#endif
      });
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_core_designsystem_EffectBridge_clearCustomTheme(JNIEnv *env,
                                                                  jobject,
                                                                  jint id) {
#if defined(__ANDROID__)
  cohavora::jni::JniBoundaryVoid(env, [&]() { fx::clearCustomPackage(id); });
#else
  (void)env;
  (void)id;
#endif
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_core_designsystem_EffectBridge_setMobileIdlePowerSave(
    JNIEnv *env, jobject, jboolean enabled) {
#if defined(__ANDROID__)
  cohavora::jni::JniBoundaryVoid(
      env, [&]() { fx::setMobileIdlePowerSave(enabled == JNI_TRUE); });
#else
  (void)env;
  (void)enabled;
#endif
}

extern "C" JNIEXPORT jint JNICALL
Java_com_cohavora_core_designsystem_EffectBridge_resolveEffectiveTone(
    JNIEnv *env, jobject, jint userTone, jint tonePolicy, jint bgRgb,
    jfloat meanLuma) {
  return cohavora::jni::JniBoundary(env, userTone, [&]() -> jint {
    const auto user = static_cast<fx::EffectiveTone>(
        (userTone >= 0 && userTone <= 2) ? userTone : 0);
    const auto policy = static_cast<fx::TonePolicy>(
        (tonePolicy >= 0 && tonePolicy <= 3) ? tonePolicy : 0);
    return static_cast<jint>(fx::resolveEffectiveTone(
        user, policy, static_cast<uint32_t>(bgRgb),
        static_cast<float>(meanLuma)));
  });
}
