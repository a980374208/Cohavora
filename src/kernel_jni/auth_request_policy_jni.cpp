// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "jni_room.h"

extern "C" JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_AuthRequestPolicyNative_classifyCredentialRejection(
        JNIEnv*, jclass, jint code) {
    return static_cast<jint>(cohavora_auth_classify_credential_rejection(code));
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_AuthRequestPolicyNative_canRetryWithoutResponse(
        JNIEnv* env, jclass, jstring path) {
    try {
        if (!path) return JNI_FALSE;
        const auto utf8 = cohavora::jni::JStringToUtf8(env, path);
        return cohavora_auth_can_retry_without_response(utf8.c_str()) != 0 ? JNI_TRUE : JNI_FALSE;
    } catch (...) {
        return JNI_FALSE;
    }
}
