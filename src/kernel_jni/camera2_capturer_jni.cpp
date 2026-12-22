// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "rtc/android/native_image_reader.h"

#include <android/native_window_jni.h>
#include <cstdint>
#include <jni.h>

extern "C" JNIEXPORT jlong JNICALL
Java_com_cohavora_core_media_Camera2VideoCapturer_nativeCreateSession(
    JNIEnv*, jclass, jlong video_source_handle, jint width, jint height) {
    return static_cast<jlong>(
        livekit::android::CreateCameraNativeSessionFromVideoSourceHandle(
            static_cast<intptr_t>(video_source_handle),
            static_cast<int>(width),
            static_cast<int>(height)));
}

extern "C" JNIEXPORT jobject JNICALL
Java_com_cohavora_core_media_Camera2VideoCapturer_nativeGetInputSurface(
    JNIEnv* env, jclass, jlong session_handle) {
    if (!env || !session_handle) return nullptr;
    ANativeWindow* win = livekit::android::GetCameraNativeSessionInputWindow(
        static_cast<intptr_t>(session_handle));
    if (!win) return nullptr;
    if (__builtin_available(android 26, *)) {
        return ANativeWindow_toSurface(env, win);
    }
    return nullptr;
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_core_media_Camera2VideoCapturer_nativeSetPreviewSurface(
    JNIEnv* env, jclass, jlong session_handle, jobject surface) {
    if (!env || !session_handle) return;
    ANativeWindow* win = surface ? ANativeWindow_fromSurface(env, surface) : nullptr;
    livekit::android::SetCameraNativeSessionPreviewWindow(
        static_cast<intptr_t>(session_handle), win);
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_core_media_Camera2VideoCapturer_nativeSetFrameTransform(
    JNIEnv*, jclass, jlong session_handle,
    jint sensor_orientation_deg, jint expected_frame_rotation_deg, jboolean front_camera) {
    if (!session_handle) return;
    livekit::android::SetCameraNativeSessionTransform(
        static_cast<intptr_t>(session_handle),
        static_cast<int>(sensor_orientation_deg),
        static_cast<int>(expected_frame_rotation_deg),
        front_camera == JNI_TRUE);
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_core_media_Camera2VideoCapturer_nativeDestroySession(
    JNIEnv*, jclass, jlong session_handle) {
    if (!session_handle) return;
    livekit::android::DestroyCameraNativeSession(static_cast<intptr_t>(session_handle));
}

extern "C" JNIEXPORT jint JNICALL
Java_com_cohavora_core_media_Camera2VideoCapturer_nativeGetReaderHeldCount(
    JNIEnv*, jclass, jlong session_handle) {
    if (!session_handle) return 0;
    return static_cast<jint>(
        livekit::android::GetCameraNativeSessionHeldCount(
            static_cast<intptr_t>(session_handle)));
}
