// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "jni_room.h"

#if defined(COHAVORA_ENABLE_AUTOMATION_WS)

#include <atomic>
#include <cstdint>
#include <mutex>
#include <new>
#include <string>

namespace {

using cohavora::jni::ClearPendingJavaException;
using cohavora::jni::JniBoundary;
using cohavora::jni::JniBoundaryVoid;
using cohavora::jni::JStringToUtf8;
using cohavora::jni::SafeNewStringUtf;
using cohavora::jni::ScopedJniEnv;

void ScrubStdString(std::string& value) noexcept {
    if (!value.empty()) {
        volatile char* p = value.data();
        for (size_t i = 0; i < value.size(); ++i) {
            p[i] = '\0';
        }
        value.clear();
    }
}

struct JniAutomationWsWrapper {
    std::mutex mutex;
    std::mutex callback_mutex;
    cohavora_automation_ws_server* server = nullptr;
    jobject callback_ref = nullptr;
    jmethodID on_request = nullptr;
    std::atomic<bool> active{false};
    std::atomic<bool> destroy_deferred{false};
};

thread_local JniAutomationWsWrapper* g_active_trampoline_wrapper = nullptr;

void ReleaseCallback(JniAutomationWsWrapper* wrapper, JNIEnv* env) noexcept {
    if (!wrapper) {
        return;
    }
    jobject ref = nullptr;
    {
        std::lock_guard<std::mutex> cb_lock(wrapper->callback_mutex);
        ref = wrapper->callback_ref;
        wrapper->callback_ref = nullptr;
        wrapper->on_request = nullptr;
    }
    if (!ref) {
        return;
    }
    if (env) {
        env->DeleteGlobalRef(ref);
        ClearPendingJavaException(env);
        return;
    }
    ScopedJniEnv attached;
    if (auto* attached_env = attached.get()) {
        attached_env->DeleteGlobalRef(ref);
        ClearPendingJavaException(attached_env);
    }
}

void OnAutomationRequestTrampoline(
    cohavora_automation_ws_request* request,
    const char* request_type,
    const char* request_data_json,
    void* user_data) {
    auto* wrapper = static_cast<JniAutomationWsWrapper*>(user_data);
    if (!wrapper || !wrapper->active.load(std::memory_order_acquire)) {
        cohavora_automation_ws_complete_request(
            request, 0u, 503, "Automation WebSocket server is stopping.", nullptr);
        return;
    }

    ScopedJniEnv attached;
    JNIEnv* env = attached.get();
    if (!env || env->ExceptionCheck() || env->PushLocalFrame(8) != JNI_OK) {
        ClearPendingJavaException(env);
        cohavora_automation_ws_complete_request(
            request, 0u, 500, "JNI callback dispatch unavailable.", nullptr);
        return;
    }

    jobject local_callback = nullptr;
    jmethodID on_request = nullptr;
    {
        std::lock_guard<std::mutex> cb_lock(wrapper->callback_mutex);
        if (wrapper->active.load(std::memory_order_acquire) &&
            wrapper->callback_ref && wrapper->on_request) {
            local_callback = env->NewLocalRef(wrapper->callback_ref);
            on_request = wrapper->on_request;
        }
    }
    if (!local_callback || !on_request || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        env->PopLocalFrame(nullptr);
        cohavora_automation_ws_complete_request(
            request, 0u, 503, "Automation WebSocket server is stopping.", nullptr);
        return;
    }

    const jstring j_type = SafeNewStringUtf(env, request_type ? request_type : "");
    const jstring j_json = SafeNewStringUtf(env, request_data_json ? request_data_json : "{}");
    if (!j_type || !j_json || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        env->PopLocalFrame(nullptr);
        cohavora_automation_ws_complete_request(
            request, 0u, 500, "Failed to allocate JNI strings for automation request.", nullptr);
        return;
    }

    JniAutomationWsWrapper* prev_wrapper = g_active_trampoline_wrapper;
    g_active_trampoline_wrapper = wrapper;
    env->CallVoidMethod(
        local_callback,
        on_request,
        static_cast<jlong>(reinterpret_cast<uintptr_t>(request)),
        j_type,
        j_json);
    g_active_trampoline_wrapper = prev_wrapper;

    const bool threw = env->ExceptionCheck();
    if (threw) {
        ClearPendingJavaException(env);
    }
    env->PopLocalFrame(nullptr);
    if (threw) {
        cohavora_automation_ws_complete_request(
            request, 0u, 500, "Java automation callback threw an exception.", nullptr);
    }
    if (prev_wrapper != wrapper &&
        wrapper->destroy_deferred.load(std::memory_order_acquire)) {
        delete wrapper;
    }
}

} // namespace

extern "C" {

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_AutomationWsBridge_nativeIsSupported(JNIEnv* env, jclass) {
    return JniBoundary(env, JNI_FALSE, []() -> jboolean {
        return cohavora_automation_ws_is_supported() != 0u ? JNI_TRUE : JNI_FALSE;
    });
}

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_AutomationWsBridge_nativeCreate(JNIEnv* env, jclass) {
    return JniBoundary(env, jlong(0), []() -> jlong {
        cohavora_automation_ws_server* server = cohavora_automation_ws_create();
        if (!server) {
            return 0;
        }
        auto* wrapper = new (std::nothrow) JniAutomationWsWrapper();
        if (!wrapper) {
            cohavora_automation_ws_destroy(server);
            return 0;
        }
        wrapper->server = server;
        return static_cast<jlong>(reinterpret_cast<uintptr_t>(wrapper));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_AutomationWsBridge_nativeStart(
    JNIEnv* env,
    jclass,
    jlong handle,
    jint port,
    jstring secret,
    jstring ready_file_path,
    jobject callback) {
    return JniBoundary(env, static_cast<jint>(COHAVORA_STATUS_INTERNAL_ERROR), [&]() -> jint {
        auto* wrapper = reinterpret_cast<JniAutomationWsWrapper*>(static_cast<uintptr_t>(handle));
        if (!wrapper || !wrapper->server || port < 0 || port > 65535 || !secret || !callback) {
            return static_cast<jint>(COHAVORA_STATUS_INVALID_ARGUMENT);
        }
        std::string secret_utf8 = JStringToUtf8(env, secret);
        if (secret_utf8.empty()) {
            ScrubStdString(secret_utf8);
            return static_cast<jint>(COHAVORA_STATUS_INVALID_ARGUMENT);
        }
        const std::string ready_utf8 = ready_file_path ? JStringToUtf8(env, ready_file_path) : std::string{};

        std::lock_guard<std::mutex> lock(wrapper->mutex);
        if (wrapper->active.load(std::memory_order_acquire)) {
            ScrubStdString(secret_utf8);
            return static_cast<jint>(COHAVORA_STATUS_INVALID_STATE);
        }

        jclass cb_cls = env->GetObjectClass(callback);
        jmethodID on_request = (cb_cls && !env->ExceptionCheck())
            ? env->GetMethodID(cb_cls, "onRequest", "(JLjava/lang/String;Ljava/lang/String;)V")
            : nullptr;
        if (cb_cls) {
            env->DeleteLocalRef(cb_cls);
        }
        if (!on_request || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            ScrubStdString(secret_utf8);
            return static_cast<jint>(COHAVORA_STATUS_INVALID_ARGUMENT);
        }

        jobject global_cb = env->NewGlobalRef(callback);
        if (!global_cb || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            if (global_cb) {
                env->DeleteGlobalRef(global_cb);
            }
            ScrubStdString(secret_utf8);
            return static_cast<jint>(COHAVORA_STATUS_INTERNAL_ERROR);
        }

        {
            std::lock_guard<std::mutex> cb_lock(wrapper->callback_mutex);
            wrapper->callback_ref = global_cb;
            wrapper->on_request = on_request;
        }
        wrapper->active.store(true, std::memory_order_release);

        const cohavora_status st = cohavora_automation_ws_start(
            wrapper->server,
            static_cast<uint16_t>(port),
            secret_utf8.c_str(),
            ready_utf8.empty() ? nullptr : ready_utf8.c_str(),
            &OnAutomationRequestTrampoline,
            wrapper);
        ScrubStdString(secret_utf8);
        if (st != COHAVORA_STATUS_OK) {
            wrapper->active.store(false, std::memory_order_release);
            ReleaseCallback(wrapper, env);
        }
        return static_cast<jint>(st);
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_AutomationWsBridge_nativeCompleteRequest(
    JNIEnv* env,
    jclass,
    jlong request_handle,
    jboolean ok,
    jint status_code,
    jstring comment,
    jstring response_data_json) {
    return JniBoundary(env, static_cast<jint>(COHAVORA_STATUS_INTERNAL_ERROR), [&]() -> jint {
        auto* request = reinterpret_cast<cohavora_automation_ws_request*>(
            static_cast<uintptr_t>(request_handle));
        if (!request) {
            return static_cast<jint>(COHAVORA_STATUS_INVALID_ARGUMENT);
        }
        const std::string comment_utf8 = comment ? JStringToUtf8(env, comment) : std::string{};
        const std::string data_utf8 = response_data_json ? JStringToUtf8(env, response_data_json) : std::string{};
        return static_cast<jint>(cohavora_automation_ws_complete_request(
            request,
            ok == JNI_TRUE ? 1u : 0u,
            static_cast<int32_t>(status_code),
            comment ? comment_utf8.c_str() : nullptr,
            response_data_json ? data_utf8.c_str() : nullptr));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_AutomationWsBridge_nativeBoundPort(
    JNIEnv* env,
    jclass,
    jlong handle) {
    return JniBoundary(env, jint(0), [&]() -> jint {
        auto* wrapper = reinterpret_cast<JniAutomationWsWrapper*>(static_cast<uintptr_t>(handle));
        if (!wrapper || !wrapper->server) {
            return 0;
        }
        return static_cast<jint>(cohavora_automation_ws_bound_port(wrapper->server));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_AutomationWsBridge_nativePublishEvent(
    JNIEnv* env,
    jclass,
    jlong handle,
    jint subscription_bit,
    jstring event_type,
    jstring event_data_json) {
    return JniBoundary(env, static_cast<jint>(COHAVORA_STATUS_INTERNAL_ERROR), [&]() -> jint {
        auto* wrapper = reinterpret_cast<JniAutomationWsWrapper*>(static_cast<uintptr_t>(handle));
        if (!wrapper || !wrapper->server || !event_type) {
            return static_cast<jint>(COHAVORA_STATUS_INVALID_ARGUMENT);
        }
        const std::string type_utf8 = JStringToUtf8(env, event_type);
        if (type_utf8.empty()) {
            return static_cast<jint>(COHAVORA_STATUS_INVALID_ARGUMENT);
        }
        const std::string data_utf8 = event_data_json ? JStringToUtf8(env, event_data_json) : std::string{};
        return static_cast<jint>(cohavora_automation_ws_publish_event(
            wrapper->server,
            static_cast<uint32_t>(subscription_bit),
            type_utf8.c_str(),
            event_data_json ? data_utf8.c_str() : nullptr));
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_AutomationWsBridge_nativeStop(
    JNIEnv* env,
    jclass,
    jlong handle) {
    JniBoundaryVoid(env, [&]() {
        auto* wrapper = reinterpret_cast<JniAutomationWsWrapper*>(static_cast<uintptr_t>(handle));
        if (!wrapper) {
            return;
        }
        wrapper->active.store(false, std::memory_order_release);
        ReleaseCallback(wrapper, env);
        if (g_active_trampoline_wrapper == wrapper) {
            // Re-entrant stop from the callback thread: AutomationWsServer::Stop()
            // detects io_thread_.get_id() == this_thread::get_id() and detaches/stops
            // io_ctx without self-joining.
            if (wrapper->server) {
                cohavora_automation_ws_stop(wrapper->server);
            }
            return;
        }
        std::lock_guard<std::mutex> lock(wrapper->mutex);
        if (wrapper->server) {
            cohavora_automation_ws_stop(wrapper->server);
        }
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_AutomationWsBridge_nativeDestroy(
    JNIEnv* env,
    jclass,
    jlong handle) {
    JniBoundaryVoid(env, [&]() {
        auto* wrapper = reinterpret_cast<JniAutomationWsWrapper*>(static_cast<uintptr_t>(handle));
        if (!wrapper) {
            return;
        }
        wrapper->active.store(false, std::memory_order_release);
        ReleaseCallback(wrapper, env);
        if (g_active_trampoline_wrapper == wrapper) {
            cohavora_automation_ws_server* srv = wrapper->server;
            wrapper->server = nullptr;
            if (srv) {
                cohavora_automation_ws_destroy(srv);
            }
            wrapper->destroy_deferred.store(true, std::memory_order_release);
            return;
        }
        {
            std::lock_guard<std::mutex> lock(wrapper->mutex);
            if (wrapper->server) {
                cohavora_automation_ws_destroy(wrapper->server);
                wrapper->server = nullptr;
            }
        }
        delete wrapper;
    });
}

} // extern "C"

#else

extern "C" {

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_AutomationWsBridge_nativeIsSupported(JNIEnv*, jclass) {
    return JNI_FALSE;
}

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_AutomationWsBridge_nativeCreate(JNIEnv*, jclass) {
    return 0;
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_AutomationWsBridge_nativeStart(
    JNIEnv*, jclass, jlong, jint, jstring, jstring, jobject) {
    return static_cast<jint>(COHAVORA_STATUS_UNSUPPORTED);
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_AutomationWsBridge_nativeCompleteRequest(
    JNIEnv*, jclass, jlong, jboolean, jint, jstring, jstring) {
    return static_cast<jint>(COHAVORA_STATUS_UNSUPPORTED);
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_AutomationWsBridge_nativeBoundPort(JNIEnv*, jclass, jlong) {
    return 0;
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_AutomationWsBridge_nativePublishEvent(
    JNIEnv*, jclass, jlong, jint, jstring, jstring) {
    return static_cast<jint>(COHAVORA_STATUS_UNSUPPORTED);
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_AutomationWsBridge_nativeStop(JNIEnv*, jclass, jlong) {}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_AutomationWsBridge_nativeDestroy(JNIEnv*, jclass, jlong) {}

} // extern "C"

#endif // COHAVORA_ENABLE_AUTOMATION_WS
