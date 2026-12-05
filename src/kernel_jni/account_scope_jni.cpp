// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <jni.h>
#include <new>

#include "src/core/account_scope.h"
#include "src/kernel_jni/jni_room.h"

extern "C" JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_AccountScopeNative_derive(JNIEnv* env, jclass, jbyteArray endpoint, jbyteArray account) {
    return cohavora::jni::JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        if (!env || env->ExceptionCheck() || !endpoint || !account) return nullptr;
        const auto endpointSize = env->GetArrayLength(endpoint);
        const auto accountSize = env->GetArrayLength(account);
        if (endpointSize <= 0 || endpointSize > 8192 || accountSize <= 0 || accountSize > 4096) return nullptr;
        std::string endpointBytes(static_cast<std::size_t>(endpointSize), '\0');
        std::string accountBytes(static_cast<std::size_t>(accountSize), '\0');
        env->GetByteArrayRegion(endpoint, 0, endpointSize, reinterpret_cast<jbyte*>(endpointBytes.data()));
        if (env->ExceptionCheck()) {
            cohavora::jni::ClearPendingJavaException(env);
            return nullptr;
        }
        env->GetByteArrayRegion(account, 0, accountSize, reinterpret_cast<jbyte*>(accountBytes.data()));
        if (env->ExceptionCheck()) {
            cohavora::jni::ClearPendingJavaException(env);
            return nullptr;
        }
        const auto scope = cohavora::account::ServiceAccountScope(endpointBytes, accountBytes);
        return scope.empty() ? nullptr : cohavora::jni::SafeNewStringUtf(env, scope);
    });
}

extern "C" JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_AccountScopeNative_evaluateSavedSession(JNIEnv*, jclass, jboolean bindingMatches,
                                                               jboolean hasToken, jboolean automatic,
                                                               jboolean autoLoginAllowed) {
    return static_cast<jint>(cohavora::account::EvaluateSavedSession(
        bindingMatches, hasToken, automatic, autoLoginAllowed));
}
