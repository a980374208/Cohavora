// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "visual_effects/egl_host.h"
#include <android/native_window_jni.h>
#include <jni.h>

namespace fx = Cohavora::Effects;
extern "C" JNIEXPORT jint JNICALL
Java_com_cohavora_core_designsystem_EffectBridge_attach(JNIEnv *env, jobject,
                                                        jobject surface,
                                                        jint scene) {
  auto *window = ANativeWindow_fromSurface(env, surface);
  if (!window)
    return 0;
  return fx::attach(fx::Window(window, ANativeWindow_release), scene);
}
extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_core_designsystem_EffectBridge_configure(JNIEnv *, jobject,
                                                           jint id, jint state,
                                                           jint surface,
                                                           jint accent,
                                                           jfloat density, jint mode) {
  fx::configure(id, state, surface, accent, density, mode);
}
extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_core_designsystem_EffectBridge_touch(JNIEnv *, jobject,
                                                       jint id, jfloat x,
                                                       jfloat y,
                                                       jboolean active) {
  fx::touch(id, x, y, active);
}
extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_core_designsystem_EffectBridge_detach(JNIEnv *, jobject,
                                                        jint id) {
  fx::detach(id);
}
