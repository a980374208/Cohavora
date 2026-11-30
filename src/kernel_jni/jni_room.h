#pragma once
#include "cohavora_kernel_c.h"
#include <jni.h>
#include <mutex>
#include <memory>
#include <string>
#include <vector>

namespace cohavora::jni {
extern JavaVM* g_jvm;
struct TlsVerifierContext;
class ScopedJniEnv final {
public:
    ScopedJniEnv() {
        if (!g_jvm) return;
        const jint get_res = g_jvm->GetEnv(reinterpret_cast<void**>(&env_), JNI_VERSION_1_6);
        if (get_res == JNI_OK) {
            return;
        }
        if (get_res == JNI_EDETACHED) {
#if defined(__ANDROID__)
            if (g_jvm->AttachCurrentThread(&env_, nullptr) == JNI_OK) {
                attached_ = true;
            }
#else
            void* raw_env = nullptr;
            if (g_jvm->AttachCurrentThread(&raw_env, nullptr) == JNI_OK) {
                env_ = static_cast<JNIEnv*>(raw_env);
                attached_ = true;
            }
#endif
        }
    }

    ~ScopedJniEnv() {
        if (attached_ && g_jvm) {
            g_jvm->DetachCurrentThread();
        }
    }

    ScopedJniEnv(const ScopedJniEnv&) = delete;
    ScopedJniEnv& operator=(const ScopedJniEnv&) = delete;

    JNIEnv* get() const noexcept { return env_; }

private:
    JNIEnv* env_ = nullptr;
    bool attached_ = false;
};

struct JniRuntimeWrapper {
    cohavora_kernel_runtime* runtime = nullptr;
    std::shared_ptr<TlsVerifierContext> tls_ctx;
};

struct RoomListenerContext {
    jobject listener_ref = nullptr;
    jmethodID on_connection_state_changed = nullptr;
    jmethodID on_connected = nullptr;
    jmethodID on_disconnected = nullptr;
    jmethodID on_reconnecting = nullptr;
    jmethodID on_reconnected = nullptr;
    jmethodID on_error = nullptr;
};

struct WhiteboardListenerContext {
    jobject listener_ref = nullptr;
    jmethodID on_projection = nullptr;
    jmethodID on_command_rejected = nullptr;
};

struct CompletionContext;

struct JniRoomWrapper {
    cohavora_room* room = nullptr;
    RoomListenerContext* room_listener = nullptr;
    WhiteboardListenerContext* wb_listener = nullptr;
    std::shared_ptr<TlsVerifierContext> tls_ctx;
    jobject events = nullptr; // Installed before handing the room to the caller.
    std::mutex completions_mutex;
    std::vector<CompletionContext*> pending_completions;
};

struct CompletionContext {
    JniRoomWrapper* owner = nullptr;
    jobject callback_ref = nullptr;
    jmethodID on_complete = nullptr;
};

void ReleaseRoomCompletion(CompletionContext* ctx, JNIEnv* env);
std::string JStringToUtf8(JNIEnv* env, jstring value);
jstring SafeNewStringUtf(JNIEnv* env, const char* value);
void ClearPendingJavaException(JNIEnv* env) noexcept;
} // namespace cohavora::jni
