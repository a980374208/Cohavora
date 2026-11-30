#include "cohavora_kernel_c.h"

#include <jni.h>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

#include <algorithm>
#include <cstring>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "jni_room.h"

namespace cohavora::jni {

JavaVM* g_jvm = nullptr;

void ClearPendingJavaException(JNIEnv* env) noexcept {
    if (env && env->ExceptionCheck()) {
        env->ExceptionClear();
    }
}

std::string JStringToUtf8(JNIEnv* env, jstring value) {
    if (!env || !value) return {};
    jclass cls = env->GetObjectClass(value);
    auto method = env->GetMethodID(cls, "getBytes", "(Ljava/lang/String;)[B");
    auto charset = env->NewStringUTF("UTF-8");
    auto bytes = charset && method ? static_cast<jbyteArray>(
        env->CallObjectMethod(value, method, charset)) : nullptr;
    std::string result;
    if (!env->ExceptionCheck() && bytes) {
        result.resize(env->GetArrayLength(bytes));
        env->GetByteArrayRegion(bytes, 0, result.size(), reinterpret_cast<jbyte*>(result.data()));
        env->DeleteLocalRef(bytes);
    }
    env->DeleteLocalRef(charset);
    env->DeleteLocalRef(cls);
    return result;
}

jstring SafeNewStringUtf(JNIEnv* env, const char* value) {
    if (!value) return env->NewStringUTF("");
    const size_t size = std::strlen(value);
    if (std::all_of(value, value + size, [](unsigned char c) { return c < 128; })) {
        return env->NewStringUTF(value);
    }
    if (size > INT32_MAX) return nullptr;
    auto bytes = env->NewByteArray(static_cast<jsize>(size));
    if (!bytes) return nullptr;
    if (size) env->SetByteArrayRegion(bytes, 0, size, reinterpret_cast<const jbyte*>(value));
    auto cls = env->FindClass("java/lang/String");
    auto ctor = cls ? env->GetMethodID(cls, "<init>", "([BLjava/lang/String;)V") : nullptr;
    auto charset = env->NewStringUTF("UTF-8");
    auto result = ctor && charset ? env->NewObject(cls, ctor, bytes, charset) : nullptr;
    env->DeleteLocalRef(charset);
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(bytes);
    return static_cast<jstring>(result);
}

struct TlsVerifierContext {
    jobject verifier_ref = nullptr;
    jmethodID verify_mid = nullptr;
    ~TlsVerifierContext() {
        ScopedJniEnv attached;
        if (verifier_ref && attached.get()) attached.get()->DeleteGlobalRef(verifier_ref);
    }
};

int32_t JniTlsVerifyCallback(
    const char* hostname,
    const uint8_t* const* cert_ders,
    const size_t* cert_lens,
    size_t cert_count,
    void* user_data) {
    auto* ctx = static_cast<TlsVerifierContext*>(user_data);
    if (!ctx || !ctx->verifier_ref || !ctx->verify_mid ||
        !hostname || !cert_ders || !cert_lens || cert_count == 0) {
        return 0;
    }

    ScopedJniEnv jni;
    JNIEnv* env = jni.get();
    if (!env) return 0;

    if (env->PushLocalFrame(64) != 0) {
        ClearPendingJavaException(env);
        return 0;
    }

    int32_t result = 0;
    jstring j_host = SafeNewStringUtf(env, hostname);
    jclass byte_array_cls = env->FindClass("[B");
    if (j_host && byte_array_cls &&
        cert_count <= static_cast<size_t>((std::numeric_limits<jsize>::max)())) {
        jobjectArray j_chain = env->NewObjectArray(
            static_cast<jsize>(cert_count), byte_array_cls, nullptr);
        if (j_chain) {
            bool copy_ok = true;
            for (size_t i = 0; i < cert_count; ++i) {
                if (!cert_ders[i] || cert_lens[i] == 0 ||
                    cert_lens[i] > static_cast<size_t>((std::numeric_limits<jsize>::max)())) {
                    copy_ok = false;
                    break;
                }
                const jsize len = static_cast<jsize>(cert_lens[i]);
                jbyteArray elem = env->NewByteArray(len);
                if (!elem) {
                    copy_ok = false;
                    break;
                }
                env->SetByteArrayRegion(
                    elem, 0, len, reinterpret_cast<const jbyte*>(cert_ders[i]));
                env->SetObjectArrayElement(j_chain, static_cast<jsize>(i), elem);
                env->DeleteLocalRef(elem);
            }
            if (copy_ok && !env->ExceptionCheck()) {
                const jboolean trusted = env->CallBooleanMethod(
                    ctx->verifier_ref, ctx->verify_mid, j_host, j_chain);
                if (!env->ExceptionCheck() && trusted == JNI_TRUE) {
                    result = 1;
                }
            }
        }
    }

    ClearPendingJavaException(env);
    env->PopLocalFrame(nullptr);
    return result;
}

void ReleaseRoomCompletion(CompletionContext* ctx, JNIEnv* env) {
    if (!ctx) return;
    if (ctx->owner) {
        std::lock_guard lock(ctx->owner->completions_mutex);
        auto& list = ctx->owner->pending_completions;
        list.erase(std::remove(list.begin(), list.end(), ctx), list.end());
    }
    if (env && ctx->callback_ref) {
        env->DeleteGlobalRef(ctx->callback_ref);
    }
    delete ctx;
}

void JniOnConnectionStateChanged(cohavora_connection_state state, void* user_data) {
    auto* ctx = static_cast<RoomListenerContext*>(user_data);
    if (!ctx || !ctx->listener_ref || !ctx->on_connection_state_changed) return;
    ScopedJniEnv jni;
    if (JNIEnv* env = jni.get()) {
        env->CallVoidMethod(
            ctx->listener_ref, ctx->on_connection_state_changed, static_cast<jint>(state));
        ClearPendingJavaException(env);
    }
}

void JniOnConnected(void* user_data) {
    auto* ctx = static_cast<RoomListenerContext*>(user_data);
    if (!ctx || !ctx->listener_ref || !ctx->on_connected) return;
    ScopedJniEnv jni;
    if (JNIEnv* env = jni.get()) {
        env->CallVoidMethod(ctx->listener_ref, ctx->on_connected);
        ClearPendingJavaException(env);
    }
}

void JniOnDisconnected(int32_t reason_code, const char* safe_detail, void* user_data) {
    auto* ctx = static_cast<RoomListenerContext*>(user_data);
    if (!ctx || !ctx->listener_ref || !ctx->on_disconnected) return;
    ScopedJniEnv jni;
    if (JNIEnv* env = jni.get(); env && env->PushLocalFrame(8) == 0) {
        jstring detail = SafeNewStringUtf(env, safe_detail);
        env->CallVoidMethod(
            ctx->listener_ref, ctx->on_disconnected, static_cast<jint>(reason_code), detail);
        ClearPendingJavaException(env);
        env->PopLocalFrame(nullptr);
    }
}

void JniOnReconnecting(void* user_data) {
    auto* ctx = static_cast<RoomListenerContext*>(user_data);
    if (!ctx || !ctx->listener_ref || !ctx->on_reconnecting) return;
    ScopedJniEnv jni;
    if (JNIEnv* env = jni.get()) {
        env->CallVoidMethod(ctx->listener_ref, ctx->on_reconnecting);
        ClearPendingJavaException(env);
    }
}

void JniOnReconnected(void* user_data) {
    auto* ctx = static_cast<RoomListenerContext*>(user_data);
    if (!ctx || !ctx->listener_ref || !ctx->on_reconnected) return;
    ScopedJniEnv jni;
    if (JNIEnv* env = jni.get()) {
        env->CallVoidMethod(ctx->listener_ref, ctx->on_reconnected);
        ClearPendingJavaException(env);
    }
}

void JniOnError(cohavora_status status, const char* safe_detail, void* user_data) {
    auto* ctx = static_cast<RoomListenerContext*>(user_data);
    if (!ctx || !ctx->listener_ref || !ctx->on_error) return;
    ScopedJniEnv jni;
    if (JNIEnv* env = jni.get(); env && env->PushLocalFrame(8) == 0) {
        jstring detail = SafeNewStringUtf(env, safe_detail);
        env->CallVoidMethod(
            ctx->listener_ref, ctx->on_error, static_cast<jint>(status), detail);
        ClearPendingJavaException(env);
        env->PopLocalFrame(nullptr);
    }
}

void JniOnCompletion(cohavora_status status, const char* safe_detail, void* user_data) {
    auto* ctx = static_cast<CompletionContext*>(user_data);
    if (!ctx) return;
    ScopedJniEnv jni;
    JNIEnv* env = jni.get();
    if (env && ctx->callback_ref && ctx->on_complete && env->PushLocalFrame(8) == 0) {
        jstring detail = SafeNewStringUtf(env, safe_detail);
        env->CallVoidMethod(
            ctx->callback_ref, ctx->on_complete, static_cast<jint>(status), detail);
        ClearPendingJavaException(env);
        env->PopLocalFrame(nullptr);
    }
    ReleaseRoomCompletion(ctx, env);
}

void JniOnWhiteboardProjection(
    const cohavora_whiteboard_projection* proj,
    void* user_data) {
    auto* ctx = static_cast<WhiteboardListenerContext*>(user_data);
    if (!ctx || !ctx->listener_ref || !ctx->on_projection || !proj) return;
    ScopedJniEnv jni;
    if (JNIEnv* env = jni.get(); env && env->PushLocalFrame(16) == 0) {
        jstring doc_id = SafeNewStringUtf(env, proj->document_id);
        jstring local_id = SafeNewStringUtf(env, proj->local_identity);
        jstring auth_id = SafeNewStringUtf(env, proj->authority_identity);
        jstring page_id = SafeNewStringUtf(env, proj->active_page_id);
        jstring snapshot = SafeNewStringUtf(env, proj->snapshot_json);
        env->CallVoidMethod(
            ctx->listener_ref,
            ctx->on_projection,
            static_cast<jlong>(proj->sequence),
            static_cast<jint>(proj->state),
            static_cast<jboolean>(proj->can_edit ? JNI_TRUE : JNI_FALSE),
            static_cast<jboolean>(proj->can_admin ? JNI_TRUE : JNI_FALSE),
            static_cast<jboolean>(proj->has_content ? JNI_TRUE : JNI_FALSE),
            doc_id,
            local_id,
            auth_id,
            page_id,
            static_cast<jlong>(proj->active_page_epoch),
            static_cast<jlong>(proj->interaction_epoch),
            snapshot);
        ClearPendingJavaException(env);
        env->PopLocalFrame(nullptr);
    }
}

void JniOnCommandRejected(const char* command_id, void* user_data) {
    auto* ctx = static_cast<WhiteboardListenerContext*>(user_data);
    if (!ctx || !ctx->listener_ref || !ctx->on_command_rejected) return;
    ScopedJniEnv jni;
    if (JNIEnv* env = jni.get(); env && env->PushLocalFrame(8) == 0) {
        jstring cmd_id = SafeNewStringUtf(env, command_id);
        env->CallVoidMethod(ctx->listener_ref, ctx->on_command_rejected, cmd_id);
        ClearPendingJavaException(env);
        env->PopLocalFrame(nullptr);
    }
}

} // namespace

using namespace cohavora::jni;

extern "C" {

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* /*reserved*/) {
    g_jvm = vm;
    return JNI_VERSION_1_6;
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeAbiTag(JNIEnv* env, jclass /*cls*/) {
    return SafeNewStringUtf(env, cohavora_kernel_abi_tag());
}

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeInit(
    JNIEnv* env,
    jclass /*cls*/,
    jstring os_version,
    jstring device_model,
    jobject tls_verifier) {
    const std::string os_ver_str = JStringToUtf8(env, os_version);
    const std::string device_str = JStringToUtf8(env, device_model);

    std::shared_ptr<TlsVerifierContext> tls_ctx;
    cohavora_kernel_config cfg{};
    cfg.struct_size = sizeof(cfg);
#if defined(__ANDROID__)
    cfg.platform_identity.os = "android";
#endif
    if (!os_ver_str.empty()) cfg.platform_identity.os_version = os_ver_str.c_str();
    if (!device_str.empty()) cfg.platform_identity.device_model = device_str.c_str();

    if (tls_verifier) {
        jclass cls = env->GetObjectClass(tls_verifier);
        jmethodID mid = cls
            ? env->GetMethodID(cls, "verifyServerChain", "(Ljava/lang/String;[[B)Z")
            : nullptr;
        if (cls) env->DeleteLocalRef(cls);
        if (!mid) {
            ClearPendingJavaException(env);
            return 0;
        }
        tls_ctx = std::make_shared<TlsVerifierContext>();
        tls_ctx->verifier_ref = env->NewGlobalRef(tls_verifier);
        tls_ctx->verify_mid = mid;
        if (!tls_ctx->verifier_ref) {
            return 0;
        }
        cfg.tls_trust.struct_size = sizeof(cfg.tls_trust);
        cfg.tls_trust.mode = COHAVORA_TLS_TRUST_HOST_CALLBACK;
        cfg.tls_trust.verify_fn = &JniTlsVerifyCallback;
        cfg.tls_trust.verify_user_data = tls_ctx.get();
    }

    cohavora_kernel_runtime* runtime = nullptr;
    if (cohavora_kernel_init(&cfg, &runtime) != COHAVORA_STATUS_OK || !runtime) {
        return 0;
    }

    auto* wrapper = new JniRuntimeWrapper();
    wrapper->runtime = runtime;
    wrapper->tls_ctx = std::move(tls_ctx);
    return static_cast<jlong>(reinterpret_cast<uintptr_t>(wrapper));
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeShutdown(
    JNIEnv* /*env*/,
    jclass /*cls*/,
    jlong runtime_handle) {
    auto* wrapper = reinterpret_cast<JniRuntimeWrapper*>(static_cast<uintptr_t>(runtime_handle));
    if (!wrapper) return;
    cohavora_kernel_shutdown(wrapper->runtime);
    delete wrapper;
}

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeCreateRoom(
    JNIEnv* env,
    jclass /*cls*/,
    jlong runtime_handle,
    jobject listener) {
    auto* runtime_wrapper = reinterpret_cast<JniRuntimeWrapper*>(static_cast<uintptr_t>(runtime_handle));
    if (!runtime_wrapper || !runtime_wrapper->runtime) return 0;

    std::unique_ptr<RoomListenerContext> listener_ctx;
    cohavora_room_callbacks cbs{};
    if (listener) {
        jclass cls = env->GetObjectClass(listener);
        if (!cls) {
            ClearPendingJavaException(env);
            return 0;
        }
        listener_ctx = std::make_unique<RoomListenerContext>();
        listener_ctx->on_connection_state_changed = env->GetMethodID(cls, "onConnectionStateChanged", "(I)V");
        listener_ctx->on_connected = env->GetMethodID(cls, "onConnected", "()V");
        listener_ctx->on_disconnected = env->GetMethodID(cls, "onDisconnected", "(ILjava/lang/String;)V");
        listener_ctx->on_reconnecting = env->GetMethodID(cls, "onReconnecting", "()V");
        listener_ctx->on_reconnected = env->GetMethodID(cls, "onReconnected", "()V");
        listener_ctx->on_error = env->GetMethodID(cls, "onError", "(ILjava/lang/String;)V");
        env->DeleteLocalRef(cls);
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return 0;
        }
        listener_ctx->listener_ref = env->NewGlobalRef(listener);
        if (!listener_ctx->listener_ref) return 0;

        cbs.struct_size = sizeof(cbs);
        cbs.user_data = listener_ctx.get();
        cbs.on_connection_state_changed = &JniOnConnectionStateChanged;
        cbs.on_connected = &JniOnConnected;
        cbs.on_disconnected = &JniOnDisconnected;
        cbs.on_reconnecting = &JniOnReconnecting;
        cbs.on_reconnected = &JniOnReconnected;
        cbs.on_error = &JniOnError;
    }

    cohavora_room* room = nullptr;
    const cohavora_status status = cohavora_room_create(
        runtime_wrapper->runtime, listener ? &cbs : nullptr, &room);
    if (status != COHAVORA_STATUS_OK || !room) {
        if (listener_ctx && listener_ctx->listener_ref) {
            env->DeleteGlobalRef(listener_ctx->listener_ref);
        }
        return 0;
    }

    auto* wrapper = new JniRoomWrapper();
    wrapper->room = room;
    wrapper->tls_ctx = runtime_wrapper->tls_ctx;
    wrapper->room_listener = listener_ctx.release();
    return static_cast<jlong>(reinterpret_cast<uintptr_t>(wrapper));
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeConnectAsync(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jstring url,
    jstring token,
    jint timeout_ms,
    jboolean allow_insecure,
    jboolean signaling_only,
    jobject completion) {
    auto* wrapper = reinterpret_cast<JniRoomWrapper*>(static_cast<uintptr_t>(room_handle));
    if (!wrapper || !wrapper->room) return COHAVORA_STATUS_INVALID_ARGUMENT;

    const std::string url_str = JStringToUtf8(env, url);
    const std::string token_str = JStringToUtf8(env, token);

    CompletionContext* comp_ctx = nullptr;
    if (completion) {
        jclass cls = env->GetObjectClass(completion);
        jmethodID mid = cls
            ? env->GetMethodID(cls, "onComplete", "(ILjava/lang/String;)V")
            : nullptr;
        if (cls) env->DeleteLocalRef(cls);
        if (!mid) {
            ClearPendingJavaException(env);
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        comp_ctx = new CompletionContext();
        comp_ctx->owner = wrapper;
        comp_ctx->callback_ref = env->NewGlobalRef(completion);
        comp_ctx->on_complete = mid;
        std::lock_guard lock(wrapper->completions_mutex);
        wrapper->pending_completions.push_back(comp_ctx);
    }

    cohavora_connect_options opts{};
    opts.struct_size = sizeof(opts);
    opts.url = url_str.c_str();
    opts.token = token_str.c_str();
    opts.connect_timeout_ms = timeout_ms > 0 ? static_cast<uint32_t>(timeout_ms) : 0;
    opts.auto_subscribe = 1;
    opts.allow_insecure_transport = (allow_insecure == JNI_TRUE) ? 1 : 0;
    opts.signaling_only = (signaling_only == JNI_TRUE) ? 1 : 0;

    const cohavora_status status = cohavora_room_connect_async(
        wrapper->room,
        &opts,
        comp_ctx ? &JniOnCompletion : nullptr,
        comp_ctx);
    if (status != COHAVORA_STATUS_OK && comp_ctx) {
        ReleaseRoomCompletion(comp_ctx, env);
    }
    return static_cast<jint>(status);
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeDisconnectAsync(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jobject completion) {
    auto* wrapper = reinterpret_cast<JniRoomWrapper*>(static_cast<uintptr_t>(room_handle));
    if (!wrapper || !wrapper->room) return COHAVORA_STATUS_INVALID_ARGUMENT;

    CompletionContext* comp_ctx = nullptr;
    if (completion) {
        jclass cls = env->GetObjectClass(completion);
        jmethodID mid = cls
            ? env->GetMethodID(cls, "onComplete", "(ILjava/lang/String;)V")
            : nullptr;
        if (cls) env->DeleteLocalRef(cls);
        if (!mid) {
            ClearPendingJavaException(env);
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        comp_ctx = new CompletionContext();
        comp_ctx->owner = wrapper;
        comp_ctx->callback_ref = env->NewGlobalRef(completion);
        comp_ctx->on_complete = mid;
        std::lock_guard lock(wrapper->completions_mutex);
        wrapper->pending_completions.push_back(comp_ctx);
    }

    const cohavora_status status = cohavora_room_disconnect_async(
        wrapper->room,
        comp_ctx ? &JniOnCompletion : nullptr,
        comp_ctx);
    if (status != COHAVORA_STATUS_OK && comp_ctx) {
        ReleaseRoomCompletion(comp_ctx, env);
    }
    return static_cast<jint>(status);
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeDestroyRoom(
    JNIEnv* /*env*/,
    jclass /*cls*/,
    jlong room_handle) {
    auto* wrapper = reinterpret_cast<JniRoomWrapper*>(static_cast<uintptr_t>(room_handle));
    if (!wrapper) return;

    cohavora_room_destroy_with_completion(wrapper->room, [](void* context) {
        ScopedJniEnv attached;
        auto* env = attached.get();
        auto* wrapper = static_cast<JniRoomWrapper*>(context);

        std::vector<CompletionContext*> leftover;
        {
            std::lock_guard lock(wrapper->completions_mutex);
            leftover.swap(wrapper->pending_completions);
        }
        for (CompletionContext* ctx : leftover) {
            if (env && ctx->callback_ref) env->DeleteGlobalRef(ctx->callback_ref);
            delete ctx;
        }

        if (wrapper->wb_listener) {
            if (env && wrapper->wb_listener->listener_ref) {
                env->DeleteGlobalRef(wrapper->wb_listener->listener_ref);
            }
            delete wrapper->wb_listener;
        }
        if (wrapper->room_listener) {
            if (env && wrapper->room_listener->listener_ref) {
                env->DeleteGlobalRef(wrapper->room_listener->listener_ref);
            }
            delete wrapper->room_listener;
        }
        if (env && wrapper->events) env->DeleteGlobalRef(wrapper->events);
        delete wrapper;
    }, wrapper);
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeDeriveDocumentId(
    JNIEnv* env,
    jclass /*cls*/,
    jstring meeting_id,
    jstring room_sid) {
    const std::string meeting_str = JStringToUtf8(env, meeting_id);
    const std::string room_str = JStringToUtf8(env, room_sid);
    char buf[128] = {};
    if (cohavora_whiteboard_derive_document_id(
            meeting_str.c_str(), room_str.c_str(), buf, sizeof(buf)) != COHAVORA_STATUS_OK) {
        return nullptr;
    }
    return SafeNewStringUtf(env, buf);
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeConfigureWhiteboard(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jstring doc_id,
    jstring local_id,
    jstring auth_id,
    jint tick_ms,
    jobject wb_listener) {
    auto* wrapper = reinterpret_cast<JniRoomWrapper*>(static_cast<uintptr_t>(room_handle));
    if (!wrapper || !wrapper->room) return COHAVORA_STATUS_INVALID_ARGUMENT;

    const std::string doc_str = JStringToUtf8(env, doc_id);
    const std::string local_str = JStringToUtf8(env, local_id);
    const std::string auth_str = JStringToUtf8(env, auth_id);

    if (wrapper->wb_listener) {
        cohavora_room_whiteboard_retire(wrapper->room);
        if (wrapper->wb_listener->listener_ref) {
            env->DeleteGlobalRef(wrapper->wb_listener->listener_ref);
        }
        delete wrapper->wb_listener;
        wrapper->wb_listener = nullptr;
    }

    std::unique_ptr<WhiteboardListenerContext> wb_ctx;
    cohavora_whiteboard_callbacks cbs{};
    if (wb_listener) {
        jclass cls = env->GetObjectClass(wb_listener);
        if (!cls) {
            ClearPendingJavaException(env);
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        wb_ctx = std::make_unique<WhiteboardListenerContext>();
        wb_ctx->on_projection = env->GetMethodID(
            cls, "onProjection",
            "(JIZZZLjava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;JJLjava/lang/String;)V");
        wb_ctx->on_command_rejected = env->GetMethodID(
            cls, "onCommandRejected", "(Ljava/lang/String;)V");
        env->DeleteLocalRef(cls);
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        wb_ctx->listener_ref = env->NewGlobalRef(wb_listener);
        if (!wb_ctx->listener_ref) return COHAVORA_STATUS_INTERNAL_ERROR;

        cbs.struct_size = sizeof(cbs);
        cbs.user_data = wb_ctx.get();
        cbs.on_projection = &JniOnWhiteboardProjection;
        cbs.on_command_rejected = &JniOnCommandRejected;
    }

    cohavora_whiteboard_config cfg{};
    cfg.struct_size = sizeof(cfg);
    cfg.document_id = doc_str.c_str();
    cfg.local_identity = local_str.c_str();
    cfg.authority_identity = auth_str.c_str();
    cfg.tick_interval_ms = tick_ms > 0 ? static_cast<uint32_t>(tick_ms) : 0;

    const cohavora_status status = cohavora_room_whiteboard_configure(
        wrapper->room, &cfg, wb_ctx ? &cbs : nullptr);
    if (status != COHAVORA_STATUS_OK) {
        if (wb_ctx && wb_ctx->listener_ref) {
            env->DeleteGlobalRef(wb_ctx->listener_ref);
        }
        return static_cast<jint>(status);
    }

    wrapper->wb_listener = wb_ctx.release();
    return static_cast<jint>(COHAVORA_STATUS_OK);
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeSubmitWhiteboardStroke(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jstring cmd_id,
    jstring obj_id,
    jstring page_id,
    jlong page_epoch,
    jlong interaction_epoch,
    jint color_argb,
    jdouble width,
    jdoubleArray points_xy) {
    auto* wrapper = reinterpret_cast<JniRoomWrapper*>(static_cast<uintptr_t>(room_handle));
    if (!wrapper || !wrapper->room || !points_xy) return COHAVORA_STATUS_INVALID_ARGUMENT;

    const jsize total_coords = env->GetArrayLength(points_xy);
    if (total_coords < 2 || (total_coords % 2) != 0) {
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    }

    std::vector<jdouble> coords(static_cast<size_t>(total_coords));
    env->GetDoubleArrayRegion(points_xy, 0, total_coords, coords.data());
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    }

    std::vector<cohavora_whiteboard_point> points(static_cast<size_t>(total_coords / 2));
    for (size_t i = 0; i < points.size(); ++i) {
        points[i].x = coords[i * 2];
        points[i].y = coords[i * 2 + 1];
    }

    const std::string cmd_str = JStringToUtf8(env, cmd_id);
    const std::string obj_str = JStringToUtf8(env, obj_id);
    const std::string page_str = JStringToUtf8(env, page_id);

    cohavora_whiteboard_stroke stroke{};
    stroke.struct_size = sizeof(stroke);
    stroke.command_id = cmd_str.c_str();
    stroke.object_id = obj_str.c_str();
    stroke.page_id = page_str.c_str();
    stroke.page_epoch = static_cast<uint64_t>(page_epoch);
    stroke.interaction_epoch = static_cast<uint64_t>(interaction_epoch);
    stroke.color_argb = static_cast<uint32_t>(color_argb);
    stroke.width = static_cast<double>(width);
    stroke.points = points.data();
    stroke.point_count = points.size();

    return static_cast<jint>(cohavora_room_whiteboard_submit_stroke(wrapper->room, &stroke));
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeRetireWhiteboard(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle) {
    auto* wrapper = reinterpret_cast<JniRoomWrapper*>(static_cast<uintptr_t>(room_handle));
    if (!wrapper || !wrapper->room) return;
    cohavora_room_whiteboard_retire(wrapper->room);
    if (wrapper->wb_listener) {
        if (wrapper->wb_listener->listener_ref) {
            env->DeleteGlobalRef(wrapper->wb_listener->listener_ref);
        }
        delete wrapper->wb_listener;
        wrapper->wb_listener = nullptr;
    }
}

} // extern "C"
