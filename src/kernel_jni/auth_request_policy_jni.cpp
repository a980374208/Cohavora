// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "jni_room.h"
#include "src/core/auth_request_policy.h"

extern "C" JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_AuthRequestPolicyNative_classifyCredentialRejection(
        JNIEnv*, jclass, jint code) {
    return static_cast<jint>(cohavora::auth::ClassifyCredentialRejection(code));
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_AuthRequestPolicyNative_canRetryWithoutResponse(
        JNIEnv* env, jclass, jstring path) {
    try {
        return cohavora::auth::CanRetryWithoutResponse(cohavora::jni::JStringToUtf8(env, path));
    } catch (...) {
        return JNI_FALSE;
    }
}
