// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "cohavora_kernel_c.h"
#include "cohavora_business_c.h"

#include <jni.h>

#if defined(__ANDROID__)
#include <android/log.h>
#include "rtc/android/android_decoder_catalog.h"
#endif

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <initializer_list>
#include <set>
#include <unordered_map>
#include <vector>

#include "danmaku_poll_jni.h"
#include "jni_room.h"

namespace cohavora::jni {

JavaVM* g_jvm = nullptr;

namespace {

std::mutex& LiveWrapperRegistryMutex() {
    static auto* m = new std::mutex();
    return *m;
}

std::unordered_map<uintptr_t, std::shared_ptr<JniRuntimeSlot>>& LiveRuntimeMap() {
    static auto* m = new std::unordered_map<uintptr_t, std::shared_ptr<JniRuntimeSlot>>();
    return *m;
}

std::unordered_map<uintptr_t, std::shared_ptr<JniRoomSlot>>& LiveRoomMap() {
    static auto* m = new std::unordered_map<uintptr_t, std::shared_ptr<JniRoomSlot>>();
    return *m;
}

std::unordered_map<uintptr_t, std::shared_ptr<JniTokenSourceSlot>>& LiveTokenSourceMap() {
    static auto* m = new std::unordered_map<uintptr_t, std::shared_ptr<JniTokenSourceSlot>>();
    return *m;
}

std::mutex& LiveSourceRegistryMutex() {
    static auto* m = new std::mutex();
    return *m;
}

std::unordered_map<uintptr_t, std::shared_ptr<JniMediaSourceSlot>>& LiveVideoSourceMap() {
    static auto* m = new std::unordered_map<uintptr_t, std::shared_ptr<JniMediaSourceSlot>>();
    return *m;
}

std::unordered_map<uintptr_t, std::shared_ptr<JniMediaSourceSlot>>& LiveAudioSourceMap() {
    static auto* m = new std::unordered_map<uintptr_t, std::shared_ptr<JniMediaSourceSlot>>();
    return *m;
}

} // namespace

void RegisterLiveRuntimeWrapper(JniRuntimeWrapper* w) noexcept {
    if (!w) return;
    try {
        auto slot = std::make_shared<JniRuntimeSlot>();
        slot->wrapper = w;
        std::lock_guard lock(LiveWrapperRegistryMutex());
        LiveRuntimeMap()[reinterpret_cast<uintptr_t>(w)] = std::move(slot);
    } catch (...) {
    }
}

ScopedRuntimeAccess AcquireLiveRuntime(jlong handle) noexcept {
    if (handle == 0) return {};
    const uintptr_t key = static_cast<uintptr_t>(handle);
    std::shared_ptr<JniRuntimeSlot> slot;
    {
        std::lock_guard lock(LiveWrapperRegistryMutex());
        auto& map = LiveRuntimeMap();
        const auto it = map.find(key);
        if (it == map.end()) return {};
        slot = it->second;
    }
    if (!slot) return {};
    std::shared_lock rw_lock(slot->rw_mutex);
    if (!slot->alive.load(std::memory_order_acquire)) {
        return {};
    }
    JniRuntimeWrapper* w = slot->wrapper;
    if (!w || w->magic.load(std::memory_order_acquire) != kJniMagicRuntime ||
        w->runtime.load(std::memory_order_acquire) == nullptr) {
        return {};
    }
    return ScopedRuntimeAccess(w, std::move(slot), std::move(rw_lock));
}

void RetireLiveRuntime(jlong handle) noexcept {
    if (handle == 0) return;
    const uintptr_t key = static_cast<uintptr_t>(handle);
    std::shared_ptr<JniRuntimeSlot> slot;
    {
        std::lock_guard lock(LiveWrapperRegistryMutex());
        auto& map = LiveRuntimeMap();
        const auto it = map.find(key);
        if (it == map.end()) return;
        slot = std::move(it->second);
        map.erase(it);
    }
    if (!slot) return;

    JniRuntimeWrapper* wrapper = nullptr;
    cohavora_kernel_runtime* raw_runtime = nullptr;
    {
        std::unique_lock rw_lock(slot->rw_mutex);
        if (!slot->alive.exchange(false, std::memory_order_acq_rel)) {
            return;
        }
        wrapper = slot->wrapper;
        slot->wrapper = nullptr;
        if (wrapper) {
            raw_runtime = wrapper->runtime.exchange(nullptr, std::memory_order_acq_rel);
            wrapper->magic.store(kJniMagicDestroyed, std::memory_order_release);
        }
    }
    if (!wrapper) return;

    if (raw_runtime) {
        cohavora_kernel_shutdown(raw_runtime);
    }
    delete wrapper;
}

void RegisterLiveRoomWrapper(JniRoomWrapper* w) noexcept {
    if (!w) return;
    try {
        auto slot = std::make_shared<JniRoomSlot>();
        slot->wrapper = w;
        std::lock_guard lock(LiveWrapperRegistryMutex());
        LiveRoomMap()[reinterpret_cast<uintptr_t>(w)] = std::move(slot);
    } catch (...) {
    }
}

ScopedRoomAccess AcquireLiveRoom(jlong handle) noexcept {
    if (handle == 0) return {};
    const uintptr_t key = static_cast<uintptr_t>(handle);
    std::shared_ptr<JniRoomSlot> slot;
    {
        std::lock_guard lock(LiveWrapperRegistryMutex());
        auto& map = LiveRoomMap();
        const auto it = map.find(key);
        if (it == map.end()) return {};
        slot = it->second;
    }
    if (!slot) return {};
    std::shared_lock rw_lock(slot->rw_mutex);
    if (!slot->alive.load(std::memory_order_acquire)) {
        return {};
    }
    JniRoomWrapper* w = slot->wrapper;
    if (!w || w->magic.load(std::memory_order_acquire) != kJniMagicRoom ||
        w->room.load(std::memory_order_acquire) == nullptr) {
        return {};
    }
    return ScopedRoomAccess(w, std::move(slot), std::move(rw_lock));
}

void RegisterLiveTokenSourceWrapper(JniTokenSourceWrapper* w) noexcept {
    if (!w) return;
    try {
        auto slot = std::make_shared<JniTokenSourceSlot>();
        slot->wrapper = w;
        std::lock_guard lock(LiveWrapperRegistryMutex());
        LiveTokenSourceMap()[reinterpret_cast<uintptr_t>(w)] = std::move(slot);
    } catch (...) {
    }
}

ScopedTokenSourceAccess AcquireLiveTokenSource(jlong handle) noexcept {
    if (handle == 0) return {};
    const uintptr_t key = static_cast<uintptr_t>(handle);
    std::shared_ptr<JniTokenSourceSlot> slot;
    {
        std::lock_guard lock(LiveWrapperRegistryMutex());
        auto& map = LiveTokenSourceMap();
        const auto it = map.find(key);
        if (it == map.end()) return {};
        slot = it->second;
    }
    if (!slot) return {};
    std::shared_lock rw_lock(slot->rw_mutex);
    if (!slot->alive.load(std::memory_order_acquire)) {
        return {};
    }
    JniTokenSourceWrapper* w = slot->wrapper;
    if (!w || w->magic.load(std::memory_order_acquire) != kJniMagicTokenSource ||
        w->source.load(std::memory_order_acquire) == nullptr) {
        return {};
    }
    return ScopedTokenSourceAccess(w, std::move(slot), std::move(rw_lock));
}

void RetireLiveTokenSource(jlong handle, JNIEnv* env) noexcept {
    if (handle == 0) return;
    const uintptr_t key = static_cast<uintptr_t>(handle);
    std::shared_ptr<JniTokenSourceSlot> slot;
    {
        std::lock_guard lock(LiveWrapperRegistryMutex());
        auto& map = LiveTokenSourceMap();
        const auto it = map.find(key);
        if (it == map.end()) return;
        slot = std::move(it->second);
        map.erase(it);
    }
    if (!slot) return;

    JniTokenSourceWrapper* wrapper = nullptr;
    cohavora_token_source* raw_source = nullptr;
    {
        std::unique_lock rw_lock(slot->rw_mutex);
        if (!slot->alive.exchange(false, std::memory_order_acq_rel)) {
            return;
        }
        wrapper = slot->wrapper;
        slot->wrapper = nullptr;
        if (wrapper) {
            raw_source = wrapper->source.exchange(nullptr, std::memory_order_acq_rel);
            wrapper->magic.store(kJniMagicDestroyed, std::memory_order_release);
        }
    }
    if (!wrapper) return;

    if (raw_source) {
        cohavora_token_source_destroy(raw_source);
    }

    std::vector<TokenFetchContext*> leftover;
    {
        std::lock_guard lock(wrapper->fetches_mutex);
        leftover.swap(wrapper->pending_fetches);
    }
    if (!leftover.empty()) {
        ScopedJniEnv attached;
        JNIEnv* effective_env = env ? env : attached.get();
        for (auto* ctx : leftover) {
            if (ctx->callback_ref && effective_env) {
                effective_env->DeleteGlobalRef(ctx->callback_ref);
            }
            delete ctx;
        }
    }
    delete wrapper;
}

void RegisterLiveVideoSource(cohavora_video_source* src) noexcept {
    if (!src) return;
    try {
        auto slot = std::make_shared<JniMediaSourceSlot>();
        std::lock_guard lock(LiveSourceRegistryMutex());
        LiveVideoSourceMap()[reinterpret_cast<uintptr_t>(src)] = std::move(slot);
    } catch (...) {
    }
}

ScopedVideoSourceAccess AcquireLiveVideoSource(jlong handle) noexcept {
    if (handle == 0) return {};
    const uintptr_t key = static_cast<uintptr_t>(handle);
    std::shared_ptr<JniMediaSourceSlot> slot;
    {
        std::lock_guard lock(LiveSourceRegistryMutex());
        auto& map = LiveVideoSourceMap();
        const auto it = map.find(key);
        if (it == map.end()) return {};
        slot = it->second;
    }
    if (!slot) return {};
    std::shared_lock rw_lock(slot->rw_mutex);
    if (!slot->alive.load(std::memory_order_acquire)) {
        return {};
    }
    return ScopedVideoSourceAccess(
        reinterpret_cast<cohavora_video_source*>(key), std::move(slot), std::move(rw_lock));
}

void RetireLiveVideoSource(jlong handle) noexcept {
    if (handle == 0) return;
    const uintptr_t key = static_cast<uintptr_t>(handle);
    std::shared_ptr<JniMediaSourceSlot> slot;
    {
        std::lock_guard lock(LiveSourceRegistryMutex());
        auto& map = LiveVideoSourceMap();
        const auto it = map.find(key);
        if (it == map.end()) return;
        slot = std::move(it->second);
        map.erase(it);
    }
    if (!slot) return;
    std::unique_lock rw_lock(slot->rw_mutex);
    if (!slot->alive.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    cohavora_video_source_destroy(reinterpret_cast<cohavora_video_source*>(key));
}

void RegisterLiveAudioSource(cohavora_audio_source* src) noexcept {
    if (!src) return;
    try {
        auto slot = std::make_shared<JniMediaSourceSlot>();
        std::lock_guard lock(LiveSourceRegistryMutex());
        LiveAudioSourceMap()[reinterpret_cast<uintptr_t>(src)] = std::move(slot);
    } catch (...) {
    }
}

ScopedAudioSourceAccess AcquireLiveAudioSource(jlong handle) noexcept {
    if (handle == 0) return {};
    const uintptr_t key = static_cast<uintptr_t>(handle);
    std::shared_ptr<JniMediaSourceSlot> slot;
    {
        std::lock_guard lock(LiveSourceRegistryMutex());
        auto& map = LiveAudioSourceMap();
        const auto it = map.find(key);
        if (it == map.end()) return {};
        slot = it->second;
    }
    if (!slot) return {};
    std::shared_lock rw_lock(slot->rw_mutex);
    if (!slot->alive.load(std::memory_order_acquire)) {
        return {};
    }
    return ScopedAudioSourceAccess(
        reinterpret_cast<cohavora_audio_source*>(key), std::move(slot), std::move(rw_lock));
}

void RetireLiveAudioSource(jlong handle) noexcept {
    if (handle == 0) return;
    const uintptr_t key = static_cast<uintptr_t>(handle);
    std::shared_ptr<JniMediaSourceSlot> slot;
    {
        std::lock_guard lock(LiveSourceRegistryMutex());
        auto& map = LiveAudioSourceMap();
        const auto it = map.find(key);
        if (it == map.end()) return;
        slot = std::move(it->second);
        map.erase(it);
    }
    if (!slot) return;
    std::unique_lock rw_lock(slot->rw_mutex);
    if (!slot->alive.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    cohavora_audio_source_destroy(reinterpret_cast<cohavora_audio_source*>(key));
}

void ClearPendingJavaException(JNIEnv* env) noexcept {
    if (env && env->ExceptionCheck()) {
        env->ExceptionClear();
    }
}

std::string JStringToUtf8(JNIEnv* env, jstring value) {
    if (!env || !value || env->ExceptionCheck()) return {};
    jclass cls = env->GetObjectClass(value);
    jmethodID method = (cls && !env->ExceptionCheck())
        ? env->GetMethodID(cls, "getBytes", "(Ljava/lang/String;)[B")
        : nullptr;
    jstring charset = (method && !env->ExceptionCheck()) ? env->NewStringUTF("UTF-8") : nullptr;
    jbyteArray bytes = (charset && !env->ExceptionCheck())
        ? static_cast<jbyteArray>(env->CallObjectMethod(value, method, charset))
        : nullptr;
    std::string result;
    if (!env->ExceptionCheck() && bytes) {
        const jsize len = env->GetArrayLength(bytes);
        if (len > 0 && !env->ExceptionCheck()) {
            result.resize(static_cast<size_t>(len));
            env->GetByteArrayRegion(bytes, 0, len, reinterpret_cast<jbyte*>(result.data()));
            if (env->ExceptionCheck()) {
                result.clear();
            }
        }
    }
    ClearPendingJavaException(env);
    if (bytes) env->DeleteLocalRef(bytes);
    if (charset) env->DeleteLocalRef(charset);
    if (cls) env->DeleteLocalRef(cls);
    return result;
}

jstring SafeNewStringUtf(JNIEnv* env, std::string_view value) {
    if (!env || env->ExceptionCheck()) return nullptr;
    if (value.empty()) {
        jstring empty = env->NewStringUTF("");
        if (!empty || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            if (empty) env->DeleteLocalRef(empty);
            return nullptr;
        }
        return empty;
    }
    if (value.size() < 256 &&
        std::all_of(value.begin(), value.end(), [](unsigned char c) { return c > 0 && c < 128; })) {
        char buf[256];
        std::memcpy(buf, value.data(), value.size());
        buf[value.size()] = '\0';
        jstring ascii = env->NewStringUTF(buf);
        if (!ascii || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            if (ascii) env->DeleteLocalRef(ascii);
            return nullptr;
        }
        return ascii;
    }
    if (value.size() > static_cast<size_t>(INT32_MAX)) return nullptr;
    jbyteArray bytes = env->NewByteArray(static_cast<jsize>(value.size()));
    if (!bytes || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        if (bytes) env->DeleteLocalRef(bytes);
        return nullptr;
    }
    env->SetByteArrayRegion(
        bytes, 0, static_cast<jsize>(value.size()), reinterpret_cast<const jbyte*>(value.data()));
    jclass cls = !env->ExceptionCheck() ? env->FindClass("java/lang/String") : nullptr;
    jmethodID ctor = (cls && !env->ExceptionCheck())
        ? env->GetMethodID(cls, "<init>", "([BLjava/lang/String;)V")
        : nullptr;
    jstring charset = (ctor && !env->ExceptionCheck()) ? env->NewStringUTF("UTF-8") : nullptr;
    jobject result = (charset && !env->ExceptionCheck())
        ? env->NewObject(cls, ctor, bytes, charset)
        : nullptr;
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        if (result) env->DeleteLocalRef(result);
        result = nullptr;
    }
    if (charset) env->DeleteLocalRef(charset);
    if (cls) env->DeleteLocalRef(cls);
    env->DeleteLocalRef(bytes);
    return static_cast<jstring>(result);
}

jstring SafeNewStringUtf(JNIEnv* env, const char* value) {
    if (!value) {
        return SafeNewStringUtf(env, std::string_view{});
    }
    return SafeNewStringUtf(env, std::string_view(value));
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
    jclass byte_array_cls = (j_host && !env->ExceptionCheck()) ? env->FindClass("[B") : nullptr;
    if (j_host && byte_array_cls && !env->ExceptionCheck() &&
        cert_count <= static_cast<size_t>((std::numeric_limits<jsize>::max)())) {
        jobjectArray j_chain = env->NewObjectArray(
            static_cast<jsize>(cert_count), byte_array_cls, nullptr);
        if (j_chain && !env->ExceptionCheck()) {
            bool copy_ok = true;
            for (size_t i = 0; i < cert_count; ++i) {
                if (!cert_ders[i] || cert_lens[i] == 0 ||
                    cert_lens[i] > static_cast<size_t>((std::numeric_limits<jsize>::max)())) {
                    copy_ok = false;
                    break;
                }
                const jsize len = static_cast<jsize>(cert_lens[i]);
                jbyteArray elem = env->NewByteArray(len);
                if (!elem || env->ExceptionCheck()) {
                    if (elem) env->DeleteLocalRef(elem);
                    copy_ok = false;
                    break;
                }
                env->SetByteArrayRegion(
                    elem, 0, len, reinterpret_cast<const jbyte*>(cert_ders[i]));
                env->SetObjectArrayElement(j_chain, static_cast<jsize>(i), elem);
                env->DeleteLocalRef(elem);
                if (env->ExceptionCheck()) {
                    copy_ok = false;
                    break;
                }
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
        if (detail && !env->ExceptionCheck()) {
            env->CallVoidMethod(
                ctx->listener_ref, ctx->on_disconnected, static_cast<jint>(reason_code), detail);
        }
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
        if (detail && !env->ExceptionCheck()) {
            env->CallVoidMethod(
                ctx->listener_ref, ctx->on_error, static_cast<jint>(status), detail);
        }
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
        if (detail && !env->ExceptionCheck()) {
            env->CallVoidMethod(
                ctx->callback_ref, ctx->on_complete, static_cast<jint>(status), detail);
        }
        ClearPendingJavaException(env);
        env->PopLocalFrame(nullptr);
    }
    ReleaseRoomCompletion(ctx, env);
}

void JniOnWhiteboardProjection(
    const cohavora_whiteboard_projection* proj,
    void* user_data) {
    auto* wrapper = static_cast<JniRoomWrapper*>(user_data);
    if (!wrapper || !proj) return;
    std::shared_ptr<WhiteboardListenerContext> ctx;
    {
        std::lock_guard lock(wrapper->wb_mutex);
        ctx = wrapper->wb_listener;
    }
    if (!ctx || !ctx->listener_ref || !ctx->on_projection) return;
    ScopedJniEnv jni;
    if (JNIEnv* env = jni.get(); env && env->PushLocalFrame(16) == 0) {
        jstring doc_id = SafeNewStringUtf(env, proj->document_id);
        jstring local_id = SafeNewStringUtf(env, proj->local_identity);
        jstring auth_id = SafeNewStringUtf(env, proj->authority_identity);
        jstring page_id = SafeNewStringUtf(env, proj->active_page_id);
        const std::string_view snapshot_view = (proj->snapshot_json && proj->snapshot_json_len > 0)
            ? std::string_view(proj->snapshot_json, proj->snapshot_json_len)
            : (proj->snapshot_json ? std::string_view(proj->snapshot_json) : std::string_view{});
        jstring snapshot = SafeNewStringUtf(env, snapshot_view);
        if (doc_id && local_id && auth_id && page_id && snapshot && !env->ExceptionCheck()) {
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
        }
        ClearPendingJavaException(env);
        env->PopLocalFrame(nullptr);
    }
}

void JniOnCommandRejected(const char* command_id, void* user_data) {
    auto* wrapper = static_cast<JniRoomWrapper*>(user_data);
    if (!wrapper) return;
    std::shared_ptr<WhiteboardListenerContext> ctx;
    {
        std::lock_guard lock(wrapper->wb_mutex);
        ctx = wrapper->wb_listener;
    }
    if (!ctx || !ctx->listener_ref || !ctx->on_command_rejected) return;
    ScopedJniEnv jni;
    if (JNIEnv* env = jni.get(); env && env->PushLocalFrame(8) == 0) {
        jstring cmd_id = SafeNewStringUtf(env, command_id);
        if (cmd_id && !env->ExceptionCheck()) {
            env->CallVoidMethod(ctx->listener_ref, ctx->on_command_rejected, cmd_id);
        }
        ClearPendingJavaException(env);
        env->PopLocalFrame(nullptr);
    }
}

std::vector<std::string> JStringArrayToVector(JNIEnv* env, jobjectArray arr) {
    std::vector<std::string> out;
    if (!env || !arr) return out;
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return out;
    }
    const jsize n = env->GetArrayLength(arr);
    if (env->ExceptionCheck() || n <= 0) {
        ClearPendingJavaException(env);
        return out;
    }
    out.reserve(static_cast<size_t>(n));
    for (jsize i = 0; i < n; ++i) {
        auto* elem = static_cast<jstring>(env->GetObjectArrayElement(arr, i));
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            if (elem) env->DeleteLocalRef(elem);
            break;
        }
        out.push_back(elem ? JStringToUtf8(env, elem) : std::string{});
        if (elem) env->DeleteLocalRef(elem);
    }
    return out;
}

std::set<std::string> JStringArrayToSet(JNIEnv* env, jobjectArray arr) {
    std::set<std::string> out;
    std::vector<std::string> items = JStringArrayToVector(env, arr);
    for (auto& item : items) {
        if (!item.empty()) out.insert(std::move(item));
    }
    return out;
}

jobjectArray StdVectorToJStringArray(JNIEnv* env, const std::vector<std::string>& items) {
    if (!env) return nullptr;
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return nullptr;
    }
    if (items.size() > static_cast<size_t>((std::numeric_limits<jsize>::max)())) {
        return nullptr;
    }
    jclass str_cls = env->FindClass("java/lang/String");
    if (!str_cls || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return nullptr;
    }
    jobjectArray arr = env->NewObjectArray(static_cast<jsize>(items.size()), str_cls, nullptr);
    env->DeleteLocalRef(str_cls);
    if (!arr || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return nullptr;
    }
    for (jsize i = 0; i < static_cast<jsize>(items.size()); ++i) {
        jstring s = SafeNewStringUtf(env, items[i]);
        if (!s || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            if (s) env->DeleteLocalRef(s);
            env->DeleteLocalRef(arr);
            return nullptr;
        }
        env->SetObjectArrayElement(arr, i, s);
        env->DeleteLocalRef(s);
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(arr);
            return nullptr;
        }
    }
    return arr;
}

jobjectArray PackStringArray(JNIEnv* env, std::initializer_list<std::string> vals) {
    return StdVectorToJStringArray(env, std::vector<std::string>(vals));
}

} // namespace

using namespace cohavora::jni;

extern "C" {

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* /*reserved*/) {
    g_jvm = vm;
#if defined(__ANDROID__)
    livekit::android::SetAndroidJavaVm(vm);
#endif
    return JNI_VERSION_1_6;
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeAbiTag(JNIEnv* env, jclass /*cls*/) {
    return JniBoundary<jstring>(env, nullptr, [&] {
        return SafeNewStringUtf(env, cohavora_kernel_abi_tag());
    });
}

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeInit(
    JNIEnv* env,
    jclass /*cls*/,
    jstring os_version,
    jstring device_model,
    jobject tls_verifier) {
    return JniBoundary<jlong>(env, 0, [&]() -> jlong {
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
            jmethodID mid = (cls && !env->ExceptionCheck())
                ? env->GetMethodID(cls, "verifyServerChain", "(Ljava/lang/String;[[B)Z")
                : nullptr;
            if (cls) env->DeleteLocalRef(cls);
            if (!mid || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                return 0;
            }
            tls_ctx = std::make_shared<TlsVerifierContext>();
            tls_ctx->verifier_ref = env->NewGlobalRef(tls_verifier);
            tls_ctx->verify_mid = mid;
            if (!tls_ctx->verifier_ref || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                tls_ctx->verifier_ref = nullptr;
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
        wrapper->runtime.store(runtime, std::memory_order_release);
        wrapper->tls_ctx = std::move(tls_ctx);
        RegisterLiveRuntimeWrapper(wrapper);
        return static_cast<jlong>(reinterpret_cast<uintptr_t>(wrapper));
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeShutdown(
    JNIEnv* env,
    jclass /*cls*/,
    jlong runtime_handle) {
    JniBoundaryVoid(env, [&] {
        RetireLiveRuntime(runtime_handle);
    });
}

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeCreateRoom(
    JNIEnv* env,
    jclass /*cls*/,
    jlong runtime_handle,
    jobject listener) {
    return JniBoundary<jlong>(env, 0, [&]() -> jlong {
        auto runtime_access = AcquireLiveRuntime(runtime_handle);
        if (!runtime_access) return 0;

        std::unique_ptr<RoomListenerContext> listener_ctx;
        cohavora_room_callbacks cbs{};
        if (listener) {
            jclass cls = env->GetObjectClass(listener);
            if (!cls || env->ExceptionCheck()) {
                if (cls) env->DeleteLocalRef(cls);
                ClearPendingJavaException(env);
                return 0;
            }
            listener_ctx = std::make_unique<RoomListenerContext>();
            listener_ctx->on_connection_state_changed = env->GetMethodID(cls, "onConnectionStateChanged", "(I)V");
            listener_ctx->on_connected = !env->ExceptionCheck() ? env->GetMethodID(cls, "onConnected", "()V") : nullptr;
            listener_ctx->on_disconnected = !env->ExceptionCheck() ? env->GetMethodID(cls, "onDisconnected", "(ILjava/lang/String;)V") : nullptr;
            listener_ctx->on_reconnecting = !env->ExceptionCheck() ? env->GetMethodID(cls, "onReconnecting", "()V") : nullptr;
            listener_ctx->on_reconnected = !env->ExceptionCheck() ? env->GetMethodID(cls, "onReconnected", "()V") : nullptr;
            listener_ctx->on_error = !env->ExceptionCheck() ? env->GetMethodID(cls, "onError", "(ILjava/lang/String;)V") : nullptr;
            env->DeleteLocalRef(cls);
            if (env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                return 0;
            }
            listener_ctx->listener_ref = env->NewGlobalRef(listener);
            if (!listener_ctx->listener_ref || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                listener_ctx->listener_ref = nullptr;
                return 0;
            }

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
            runtime_access.raw_runtime(), listener ? &cbs : nullptr, &room);
        if (status != COHAVORA_STATUS_OK || !room) {
            if (listener_ctx && listener_ctx->listener_ref) {
                env->DeleteGlobalRef(listener_ctx->listener_ref);
            }
            return 0;
        }

        auto* wrapper = new JniRoomWrapper();
        wrapper->room.store(room, std::memory_order_release);
        wrapper->tls_ctx = runtime_access->tls_ctx;
        wrapper->room_listener = listener_ctx.release();
        RegisterLiveRoomWrapper(wrapper);
        return static_cast<jlong>(reinterpret_cast<uintptr_t>(wrapper));
    });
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
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireLiveRoom(room_handle);
        JniRoomWrapper* wrapper = room_access.get();
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room) return COHAVORA_STATUS_INVALID_ARGUMENT;

        const std::string url_str = JStringToUtf8(env, url);
        const std::string token_str = JStringToUtf8(env, token);

        CompletionContext* comp_ctx = nullptr;
        if (completion) {
            jclass cls = env->GetObjectClass(completion);
            jmethodID mid = (cls && !env->ExceptionCheck())
                ? env->GetMethodID(cls, "onComplete", "(ILjava/lang/String;)V")
                : nullptr;
            if (cls) env->DeleteLocalRef(cls);
            if (!mid || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            jobject cb_ref = env->NewGlobalRef(completion);
            if (!cb_ref || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                return COHAVORA_STATUS_INTERNAL_ERROR;
            }
            comp_ctx = new CompletionContext();
            comp_ctx->owner = wrapper;
            comp_ctx->callback_ref = cb_ref;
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
            raw_room,
            &opts,
            comp_ctx ? &JniOnCompletion : nullptr,
            comp_ctx);
        if (status != COHAVORA_STATUS_OK && comp_ctx) {
            ReleaseRoomCompletion(comp_ctx, env);
        }
        return static_cast<jint>(status);
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeDisconnectAsync(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jobject completion) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireLiveRoom(room_handle);
        JniRoomWrapper* wrapper = room_access.get();
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room) return COHAVORA_STATUS_INVALID_ARGUMENT;

        CompletionContext* comp_ctx = nullptr;
        if (completion) {
            jclass cls = env->GetObjectClass(completion);
            jmethodID mid = (cls && !env->ExceptionCheck())
                ? env->GetMethodID(cls, "onComplete", "(ILjava/lang/String;)V")
                : nullptr;
            if (cls) env->DeleteLocalRef(cls);
            if (!mid || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            jobject cb_ref = env->NewGlobalRef(completion);
            if (!cb_ref || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                return COHAVORA_STATUS_INTERNAL_ERROR;
            }
            comp_ctx = new CompletionContext();
            comp_ctx->owner = wrapper;
            comp_ctx->callback_ref = cb_ref;
            comp_ctx->on_complete = mid;
            std::lock_guard lock(wrapper->completions_mutex);
            wrapper->pending_completions.push_back(comp_ctx);
        }

        const cohavora_status status = cohavora_room_disconnect_async(
            raw_room,
            comp_ctx ? &JniOnCompletion : nullptr,
            comp_ctx);
        if (status != COHAVORA_STATUS_OK && comp_ctx) {
            ReleaseRoomCompletion(comp_ctx, env);
        }
        return static_cast<jint>(status);
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeDestroyRoom(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle) {
    JniBoundaryVoid(env, [&] {
        if (room_handle == 0) return;
        const uintptr_t key = static_cast<uintptr_t>(room_handle);
        std::shared_ptr<JniRoomSlot> slot;
        {
            std::lock_guard lock(LiveWrapperRegistryMutex());
            auto& map = LiveRoomMap();
            const auto it = map.find(key);
            if (it == map.end()) return;
            slot = std::move(it->second);
            map.erase(it);
        }
        if (!slot) return;

        std::unique_lock rw_lock(slot->rw_mutex);
        if (!slot->alive.exchange(false, std::memory_order_acq_rel)) {
            return;
        }
        JniRoomWrapper* wrapper = slot->wrapper;
        slot->wrapper = nullptr;
        if (!wrapper) return;
        cohavora_room* raw_room = wrapper->room.exchange(nullptr, std::memory_order_acq_rel);
        wrapper->magic.store(kJniMagicDestroyed, std::memory_order_release);
        if (!raw_room) {
            rw_lock.unlock();
            return;
        }
        CleanupDanmakuPollJniForRoom(raw_room);
        rw_lock.unlock();

        cohavora_room_destroy_with_completion(raw_room, [](void* context) {
            ScopedJniEnv attached;
            auto* cb_env = attached.get();
            auto* w = static_cast<JniRoomWrapper*>(context);

            std::vector<CompletionContext*> leftover;
            {
                std::lock_guard lock(w->completions_mutex);
                leftover.swap(w->pending_completions);
            }
            for (CompletionContext* ctx : leftover) {
                if (cb_env && ctx->callback_ref) cb_env->DeleteGlobalRef(ctx->callback_ref);
                delete ctx;
            }

            std::shared_ptr<WhiteboardListenerContext> old_wb;
            {
                std::lock_guard lock(w->wb_mutex);
                old_wb = std::move(w->wb_listener);
            }
            w->wb_doc_id.clear();
            w->wb_local_id.clear();
            old_wb.reset();
            if (w->room_listener) {
                if (cb_env && w->room_listener->listener_ref) {
                    cb_env->DeleteGlobalRef(w->room_listener->listener_ref);
                }
                delete w->room_listener;
            }
            w->event_methods = {};
            if (cb_env && w->events) cb_env->DeleteGlobalRef(w->events);
            w->events = nullptr;
            delete w;
        }, wrapper);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeDeriveDocumentId(
    JNIEnv* env,
    jclass /*cls*/,
    jstring meeting_id,
    jstring room_sid) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::string meeting_str = JStringToUtf8(env, meeting_id);
        const std::string room_str = JStringToUtf8(env, room_sid);
        char buf[128] = {};
        if (cohavora_whiteboard_derive_document_id(
                meeting_str.c_str(), room_str.c_str(), buf, sizeof(buf)) != COHAVORA_STATUS_OK) {
            return nullptr;
        }
        return SafeNewStringUtf(env, buf);
    });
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
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireLiveRoom(room_handle);
        JniRoomWrapper* wrapper = room_access.get();
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room) return COHAVORA_STATUS_INVALID_ARGUMENT;

        std::lock_guard cfg_lock(wrapper->wb_config_mutex);
        raw_room = wrapper->room.load(std::memory_order_acquire);
        if (!raw_room) return COHAVORA_STATUS_INVALID_ARGUMENT;

        const std::string doc_str = JStringToUtf8(env, doc_id);
        const std::string local_str = JStringToUtf8(env, local_id);
        const std::string auth_str = JStringToUtf8(env, auth_id);

        std::shared_ptr<WhiteboardListenerContext> old_wb;
        {
            std::lock_guard lock(wrapper->wb_mutex);
            old_wb = wrapper->wb_listener;
        }
        const bool same_board_session =
            !wrapper->wb_doc_id.empty() &&
            wrapper->wb_doc_id == doc_str &&
            wrapper->wb_local_id == local_str;
        if (old_wb && !same_board_session) {
            cohavora_room_whiteboard_retire(raw_room);
            {
                std::lock_guard lock(wrapper->wb_mutex);
                old_wb = std::move(wrapper->wb_listener);
            }
            old_wb.reset();
        }

        std::shared_ptr<WhiteboardListenerContext> wb_ctx;
        cohavora_whiteboard_callbacks cbs{};
        if (wb_listener) {
            jclass cls = env->GetObjectClass(wb_listener);
            if (!cls || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                if (cls) env->DeleteLocalRef(cls);
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            wb_ctx = std::make_shared<WhiteboardListenerContext>();
            wb_ctx->on_projection = env->GetMethodID(
                cls, "onProjection",
                "(JIZZZLjava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;JJLjava/lang/String;)V");
            wb_ctx->on_command_rejected = !env->ExceptionCheck()
                ? env->GetMethodID(cls, "onCommandRejected", "(Ljava/lang/String;)V")
                : nullptr;
            env->DeleteLocalRef(cls);
            if (!wb_ctx->on_projection || !wb_ctx->on_command_rejected || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            wb_ctx->listener_ref = env->NewGlobalRef(wb_listener);
            if (!wb_ctx->listener_ref || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                wb_ctx->listener_ref = nullptr;
                return COHAVORA_STATUS_INTERNAL_ERROR;
            }

            cbs.struct_size = sizeof(cbs);
            cbs.user_data = wrapper;
            cbs.on_projection = &JniOnWhiteboardProjection;
            cbs.on_command_rejected = &JniOnCommandRejected;
        }

        {
            std::lock_guard lock(wrapper->wb_mutex);
            wrapper->wb_listener = wb_ctx;
        }

        cohavora_whiteboard_config cfg{};
        cfg.struct_size = sizeof(cfg);
        cfg.document_id = doc_str.c_str();
        cfg.local_identity = local_str.c_str();
        cfg.authority_identity = auth_str.c_str();
        cfg.tick_interval_ms = tick_ms > 0 ? static_cast<uint32_t>(tick_ms) : 0;

        const cohavora_status status = cohavora_room_whiteboard_configure(
            raw_room, &cfg, wb_ctx ? &cbs : nullptr);
        if (status != COHAVORA_STATUS_OK) {
            std::shared_ptr<WhiteboardListenerContext> failed_wb;
            {
                std::lock_guard lock(wrapper->wb_mutex);
                if (wrapper->wb_listener == wb_ctx) {
                    failed_wb = std::move(wrapper->wb_listener);
                }
            }
            failed_wb.reset();
            return static_cast<jint>(status);
        }
        wrapper->wb_doc_id = doc_str;
        wrapper->wb_local_id = local_str;

        return static_cast<jint>(COHAVORA_STATUS_OK);
    });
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
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireLiveRoom(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room || !points_xy) return COHAVORA_STATUS_INVALID_ARGUMENT;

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

        return static_cast<jint>(cohavora_room_whiteboard_submit_stroke(raw_room, &stroke));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeSubmitWhiteboardCommand(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jint command_kind,
    jstring cmd_id,
    jstring page_id,
    jlong page_epoch,
    jlong interaction_epoch,
    jstring target_id,
    jstring obj_id,
    jint obj_kind,
    jint color_argb,
    jdouble width,
    jdouble font_size,
    jstring text,
    jdoubleArray points_xy) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireLiveRoom(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room) return COHAVORA_STATUS_INVALID_ARGUMENT;

        std::vector<cohavora_whiteboard_point> points;
        if (points_xy) {
            const jsize total_coords = env->GetArrayLength(points_xy);
            if (total_coords < 0 || (total_coords % 2) != 0) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            if (total_coords > 0) {
                std::vector<jdouble> coords(static_cast<size_t>(total_coords));
                env->GetDoubleArrayRegion(points_xy, 0, total_coords, coords.data());
                if (env->ExceptionCheck()) {
                    ClearPendingJavaException(env);
                    return COHAVORA_STATUS_INVALID_ARGUMENT;
                }
                points.resize(static_cast<size_t>(total_coords / 2));
                for (size_t i = 0; i < points.size(); ++i) {
                    points[i].x = coords[i * 2];
                    points[i].y = coords[i * 2 + 1];
                }
            }
        }

        const std::string cmd_str = JStringToUtf8(env, cmd_id);
        const std::string page_str = JStringToUtf8(env, page_id);
        const std::string target_str = JStringToUtf8(env, target_id);
        const std::string obj_str = JStringToUtf8(env, obj_id);
        const std::string text_str = JStringToUtf8(env, text);

        cohavora_whiteboard_command cmd{};
        cmd.struct_size = sizeof(cmd);
        cmd.command_kind = static_cast<int32_t>(command_kind);
        cmd.command_id = cmd_str.c_str();
        cmd.page_id = page_str.c_str();
        cmd.page_epoch = static_cast<uint64_t>(page_epoch);
        cmd.interaction_epoch = static_cast<uint64_t>(interaction_epoch);
        cmd.target_id = target_str.empty() ? nullptr : target_str.c_str();
        cmd.object_id = obj_str.empty() ? nullptr : obj_str.c_str();
        cmd.object_kind = static_cast<int32_t>(obj_kind);
        cmd.color_argb = static_cast<uint32_t>(color_argb);
        cmd.width = static_cast<double>(width);
        cmd.font_size = static_cast<double>(font_size);
        cmd.text = text_str.empty() ? nullptr : text_str.c_str();
        cmd.points = points.empty() ? nullptr : points.data();
        cmd.point_count = points.size();

        return static_cast<jint>(cohavora_room_whiteboard_submit_command(raw_room, &cmd));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeSetWhiteboardLocked(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jboolean locked) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireLiveRoom(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room) return COHAVORA_STATUS_INVALID_ARGUMENT;
        return static_cast<jint>(cohavora_room_whiteboard_set_locked(raw_room, locked ? 1 : 0));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeSetWhiteboardWritersOpen(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jboolean open) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireLiveRoom(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room) return COHAVORA_STATUS_INVALID_ARGUMENT;
        return static_cast<jint>(cohavora_room_whiteboard_set_writers_open(raw_room, open ? 1 : 0));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeWhiteboardPolicyFlags(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle) {
    return JniBoundary<jint>(env, -1, [&]() -> jint {
        auto room_access = AcquireLiveRoom(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room) return -1;
        uint8_t locked = 0;
        uint8_t writers_open = 1;
        if (cohavora_room_whiteboard_get_policy(raw_room, &locked, &writers_open) != COHAVORA_STATUS_OK) {
            return -1;
        }
        return static_cast<jint>((locked ? 1 : 0) | (writers_open ? 2 : 0));
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeRetireWhiteboard(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle) {
    JniBoundaryVoid(env, [&] {
        auto room_access = AcquireLiveRoom(room_handle);
        JniRoomWrapper* wrapper = room_access.get();
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room) return;
        std::lock_guard cfg_lock(wrapper->wb_config_mutex);
        raw_room = wrapper->room.load(std::memory_order_acquire);
        if (!raw_room) return;
        wrapper->wb_doc_id.clear();
        wrapper->wb_local_id.clear();
        cohavora_room_whiteboard_retire(raw_room);
        std::shared_ptr<WhiteboardListenerContext> old_wb;
        {
            std::lock_guard lock(wrapper->wb_mutex);
            old_wb = std::move(wrapper->wb_listener);
        }
        old_wb.reset();
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeFillDirectTelemetryV4(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jobject direct_buf) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INVALID_ARGUMENT, [&]() -> jint {
        auto room_access = AcquireLiveRoom(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room || !direct_buf) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        void* addr = env->GetDirectBufferAddress(direct_buf);
        const jlong cap = env->GetDirectBufferCapacity(direct_buf);
        if (!addr || cap < static_cast<jlong>(sizeof(cohavora_direct_telemetry_view_v4))) {
            return COHAVORA_STATUS_BUFFER_TOO_SMALL;
        }
        auto* view = static_cast<cohavora_direct_telemetry_view_v4*>(addr);
        view->struct_size = sizeof(cohavora_direct_telemetry_view_v4);
        return static_cast<jint>(cohavora_room_fill_direct_telemetry_v4(raw_room, view));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeFillDirectAudioLevelsV4(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jobject direct_buf) {
    return JniBoundary<jint>(env, -1, [&]() -> jint {
        auto room_access = AcquireLiveRoom(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room || !direct_buf) {
            return -1;
        }
        void* addr = env->GetDirectBufferAddress(direct_buf);
        const jlong cap = env->GetDirectBufferCapacity(direct_buf);
        if (!addr || cap < static_cast<jlong>(sizeof(cohavora_direct_audio_level_slot_v4))) {
            return -1;
        }
        const size_t max_slots =
            static_cast<size_t>(cap) / sizeof(cohavora_direct_audio_level_slot_v4);
        size_t out_count = 0;
        const cohavora_status st = cohavora_room_fill_direct_audio_levels_v4(
            raw_room,
            static_cast<cohavora_direct_audio_level_slot_v4*>(addr),
            max_slots,
            &out_count);
        return (st == COHAVORA_STATUS_OK) ? static_cast<jint>(out_count) : -1;
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_CohavoraKernelBridge_nativeVerifyCompositeEventFbV4(
    JNIEnv* env,
    jclass /*cls*/,
    jobject direct_buf,
    jint length,
    jlongArray out_summary_5) {
    return JniBoundary<jint>(env, COHAVORA_BIZ_STATUS_INVALID_ARGUMENT, [&]() -> jint {
        if (!direct_buf || length <= 0 || !out_summary_5) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        void* addr = env->GetDirectBufferAddress(direct_buf);
        const jlong cap = env->GetDirectBufferCapacity(direct_buf);
        if (!addr || cap < static_cast<jlong>(length) || env->GetArrayLength(out_summary_5) < 5) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        cohavora_fb_composite_summary_v4 summary{};
        summary.struct_size = sizeof(summary);
        const cohavora_business_status st = cohavora_business_verify_composite_event_fb_v4(
            static_cast<const uint8_t*>(addr), static_cast<size_t>(length), &summary);
        if (st == COHAVORA_BIZ_STATUS_OK) {
            const jlong vals[5] = {
                static_cast<jlong>(summary.schema_version),
                static_cast<jlong>(summary.room_generation),
                static_cast<jlong>(summary.sequence),
                static_cast<jlong>(summary.participant_count),
                static_cast<jlong>(summary.subtitle_count),
            };
            env->SetLongArrayRegion(out_summary_5, 0, 5, vals);
        }
        return static_cast<jint>(st);
    });
}

} // extern "C"

#if defined(__ANDROID__) && defined(__ANDROID_API__) && (__ANDROID_API__ < 28)
// vcpkg's arm64-android triplet builds static libspdlog.a at API 28 with
// SPDLOG_FWRITE_UNLOCKED, whereas cohavora_kernel_jni targets android-24.
// Provide a hidden local shim so -Wl,--no-undefined resolves cleanly and
// remains safe on Android API 24-27 devices.
extern "C" __attribute__((visibility("hidden"))) size_t fwrite_unlocked(
    const void* ptr,
    size_t size,
    size_t n,
    FILE* stream) {
    return std::fwrite(ptr, size, n, stream);
}
#endif
