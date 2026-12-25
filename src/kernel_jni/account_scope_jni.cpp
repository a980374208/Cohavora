// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <jni.h>
#include <new>

#include "jni_room.h"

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
        if (endpointBytes.find('\0') != std::string::npos ||
            accountBytes.find('\0') != std::string::npos) {
            return nullptr;
        }
        std::string scope;
        if (!cohavora::jni::FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_account_service_scope(
                    endpointBytes.c_str(), accountBytes.c_str(), buf, cap, out_len);
            }, scope)) {
            return nullptr;
        }
        return scope.empty() ? nullptr : cohavora::jni::SafeNewStringUtf(env, scope);
    });
}

extern "C" JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_AccountScopeNative_evaluateSavedSession(JNIEnv* env, jclass, jboolean bindingMatches,
                                                               jboolean hasToken, jboolean automatic,
                                                               jboolean autoLoginAllowed) {
    return cohavora::jni::JniBoundary<jint>(env, 0, [&]() -> jint {
        return static_cast<jint>(cohavora_account_evaluate_saved_session(
            bindingMatches == JNI_TRUE ? 1 : 0,
            hasToken == JNI_TRUE ? 1 : 0,
            automatic == JNI_TRUE ? 1 : 0,
            autoLoginAllowed == JNI_TRUE ? 1 : 0));
    });
}
