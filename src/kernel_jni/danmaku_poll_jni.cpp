// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "danmaku_poll_jni.h"
#include "cohavora_danmaku_poll_c.h"
#include "cohavora_kernel_c.h"
#include "jni_room.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace cohavora::jni {
namespace {

ScopedRoomAccess AcquireRoomAccess(jlong room_handle) noexcept {
    return AcquireLiveRoom(room_handle);
}

struct DanmakuListenerCtx {
    cohavora_room* room = nullptr;
    jobject listener_ref = nullptr;
    jmethodID on_item_launched = nullptr;
    jmethodID on_policy_changed = nullptr;

    ~DanmakuListenerCtx() {
        if (listener_ref) {
            ScopedJniEnv attached;
            if (JNIEnv* env = attached.get()) {
                env->DeleteGlobalRef(listener_ref);
            }
            listener_ref = nullptr;
        }
    }
};

struct PollListenerCtx {
    cohavora_room* room = nullptr;
    jobject listener_ref = nullptr;
    jmethodID on_state_json = nullptr;
    jmethodID on_authority_changed = nullptr;

    ~PollListenerCtx() {
        if (listener_ref) {
            ScopedJniEnv attached;
            if (JNIEnv* env = attached.get()) {
                env->DeleteGlobalRef(listener_ref);
            }
            listener_ref = nullptr;
        }
    }
};

struct PollActionCtx {
    cohavora_room* room = nullptr;
    jobject callback_ref = nullptr;
    jmethodID on_complete = nullptr;

    ~PollActionCtx() {
        if (callback_ref) {
            ScopedJniEnv attached;
            if (JNIEnv* env = attached.get()) {
                env->DeleteGlobalRef(callback_ref);
            }
            callback_ref = nullptr;
        }
    }
};

struct PollDetailCtx {
    cohavora_room* room = nullptr;
    jobject callback_ref = nullptr;
    jmethodID on_complete = nullptr;

    ~PollDetailCtx() {
        if (callback_ref) {
            ScopedJniEnv attached;
            if (JNIEnv* env = attached.get()) {
                env->DeleteGlobalRef(callback_ref);
            }
            callback_ref = nullptr;
        }
    }
};

std::mutex g_registry_mutex;
std::atomic<uint64_t> g_next_id{1};
std::unordered_map<uint64_t, std::shared_ptr<DanmakuListenerCtx>> g_danmaku_listeners;
std::unordered_map<uint64_t, std::shared_ptr<PollListenerCtx>> g_poll_listeners;
std::unordered_map<uint64_t, std::shared_ptr<PollActionCtx>> g_poll_actions;
std::unordered_map<uint64_t, std::shared_ptr<PollDetailCtx>> g_poll_details;

void EraseDanmakuListenersForRoom(cohavora_room* room) {
    std::vector<std::shared_ptr<DanmakuListenerCtx>> removed;
    {
        std::lock_guard lock(g_registry_mutex);
        for (auto it = g_danmaku_listeners.begin(); it != g_danmaku_listeners.end();) {
            if (it->second && it->second->room == room) {
                removed.push_back(std::move(it->second));
                it = g_danmaku_listeners.erase(it);
            } else {
                ++it;
            }
        }
    }
    removed.clear();
}

void ErasePollStateForRoom(cohavora_room* room, bool erase_listeners, bool erase_async) {
    std::vector<std::shared_ptr<PollListenerCtx>> removed_listeners;
    std::vector<std::shared_ptr<PollActionCtx>> removed_actions;
    std::vector<std::shared_ptr<PollDetailCtx>> removed_details;
    {
        std::lock_guard lock(g_registry_mutex);
        if (erase_listeners) {
            for (auto it = g_poll_listeners.begin(); it != g_poll_listeners.end();) {
                if (it->second && it->second->room == room) {
                    removed_listeners.push_back(std::move(it->second));
                    it = g_poll_listeners.erase(it);
                } else {
                    ++it;
                }
            }
        }
        if (erase_async) {
            for (auto it = g_poll_actions.begin(); it != g_poll_actions.end();) {
                if (it->second && it->second->room == room) {
                    removed_actions.push_back(std::move(it->second));
                    it = g_poll_actions.erase(it);
                } else {
                    ++it;
                }
            }
            for (auto it = g_poll_details.begin(); it != g_poll_details.end();) {
                if (it->second && it->second->room == room) {
                    removed_details.push_back(std::move(it->second));
                    it = g_poll_details.erase(it);
                } else {
                    ++it;
                }
            }
        }
    }
    removed_listeners.clear();
    removed_actions.clear();
    removed_details.clear();
}

void JniOnDanmakuItemLaunched(
    const cohavora_danmaku_launched_item* item,
    void* user_data) {
    if (!item) return;
    const uint64_t id = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(user_data));
    std::shared_ptr<DanmakuListenerCtx> ctx;
    {
        std::lock_guard lock(g_registry_mutex);
        const auto it = g_danmaku_listeners.find(id);
        if (it != g_danmaku_listeners.end()) {
            ctx = it->second;
        }
    }
    if (!ctx || !ctx->listener_ref || !ctx->on_item_launched) return;

    ScopedJniEnv jni;
    JNIEnv* env = jni.get();
    if (!env || env->PushLocalFrame(16) != 0) {
        ClearPendingJavaException(env);
        return;
    }

    jstring j_id = SafeNewStringUtf(env, item->id);
    jstring j_sender_id = SafeNewStringUtf(env, item->sender_identity);
    jstring j_sender_name = SafeNewStringUtf(env, item->sender_name);
    jstring j_text = SafeNewStringUtf(env, item->text);
    if (!env->ExceptionCheck()) {
        env->CallVoidMethod(
            ctx->listener_ref,
            ctx->on_item_launched,
            static_cast<jint>(item->track_index),
            static_cast<jlong>(item->start_time_ms),
            static_cast<jint>(item->duration_ms),
            static_cast<jfloat>(item->speed_px_per_sec),
            static_cast<jfloat>(item->estimated_width_px),
            static_cast<jint>(item->color_index),
            static_cast<jint>(item->size_tier),
            static_cast<jint>(item->style),
            item->is_local != 0 ? JNI_TRUE : JNI_FALSE,
            j_id,
            j_sender_id,
            j_sender_name,
            j_text);
    }
    ClearPendingJavaException(env);
    env->PopLocalFrame(nullptr);
}

void JniOnDanmakuPolicyChanged(
    uint8_t enabled,
    uint8_t host_only,
    uint64_t epoch,
    uint64_t revision,
    void* user_data) {
    const uint64_t id = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(user_data));
    std::shared_ptr<DanmakuListenerCtx> ctx;
    {
        std::lock_guard lock(g_registry_mutex);
        const auto it = g_danmaku_listeners.find(id);
        if (it != g_danmaku_listeners.end()) {
            ctx = it->second;
        }
    }
    if (!ctx || !ctx->listener_ref || !ctx->on_policy_changed) return;

    ScopedJniEnv jni;
    if (JNIEnv* env = jni.get()) {
        env->CallVoidMethod(
            ctx->listener_ref,
            ctx->on_policy_changed,
            enabled != 0 ? JNI_TRUE : JNI_FALSE,
            host_only != 0 ? JNI_TRUE : JNI_FALSE,
            static_cast<jlong>(epoch),
            static_cast<jlong>(revision));
        ClearPendingJavaException(env);
    }
}

void JniOnPollStateJson(
    const char* state_json,
    uint64_t revision,
    void* user_data) {
    const uint64_t id = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(user_data));
    std::shared_ptr<PollListenerCtx> ctx;
    {
        std::lock_guard lock(g_registry_mutex);
        const auto it = g_poll_listeners.find(id);
        if (it != g_poll_listeners.end()) {
            ctx = it->second;
        }
    }
    if (!ctx || !ctx->listener_ref || !ctx->on_state_json) return;

    ScopedJniEnv jni;
    JNIEnv* env = jni.get();
    if (!env || env->PushLocalFrame(8) != 0) {
        ClearPendingJavaException(env);
        return;
    }
    jstring j_json = SafeNewStringUtf(env, state_json);
    if (!env->ExceptionCheck()) {
        env->CallVoidMethod(
            ctx->listener_ref,
            ctx->on_state_json,
            j_json,
            static_cast<jlong>(revision));
    }
    ClearPendingJavaException(env);
    env->PopLocalFrame(nullptr);
}

void JniOnPollAuthorityChanged(
    const char* host_identity,
    uint8_t local_is_authority,
    void* user_data) {
    const uint64_t id = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(user_data));
    std::shared_ptr<PollListenerCtx> ctx;
    {
        std::lock_guard lock(g_registry_mutex);
        const auto it = g_poll_listeners.find(id);
        if (it != g_poll_listeners.end()) {
            ctx = it->second;
        }
    }
    if (!ctx || !ctx->listener_ref || !ctx->on_authority_changed) return;

    ScopedJniEnv jni;
    JNIEnv* env = jni.get();
    if (!env || env->PushLocalFrame(8) != 0) {
        ClearPendingJavaException(env);
        return;
    }
    jstring j_host = SafeNewStringUtf(env, host_identity);
    if (!env->ExceptionCheck()) {
        env->CallVoidMethod(
            ctx->listener_ref,
            ctx->on_authority_changed,
            j_host,
            local_is_authority != 0 ? JNI_TRUE : JNI_FALSE);
    }
    ClearPendingJavaException(env);
    env->PopLocalFrame(nullptr);
}

void JniOnPollActionDone(
    cohavora_status status,
    const char* poll_id,
    const char* safe_detail,
    void* user_data) {
    const uint64_t req_id = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(user_data));
    std::shared_ptr<PollActionCtx> ctx;
    {
        std::lock_guard lock(g_registry_mutex);
        const auto it = g_poll_actions.find(req_id);
        if (it != g_poll_actions.end()) {
            ctx = std::move(it->second);
            g_poll_actions.erase(it);
        }
    }
    if (!ctx || !ctx->callback_ref || !ctx->on_complete) return;

    ScopedJniEnv jni;
    JNIEnv* env = jni.get();
    if (!env || env->PushLocalFrame(8) != 0) {
        ClearPendingJavaException(env);
        return;
    }
    jstring j_poll_id = SafeNewStringUtf(env, poll_id);
    jstring j_detail = SafeNewStringUtf(env, safe_detail);
    if (!env->ExceptionCheck()) {
        env->CallVoidMethod(
            ctx->callback_ref,
            ctx->on_complete,
            static_cast<jint>(status),
            j_poll_id,
            j_detail);
    }
    ClearPendingJavaException(env);
    env->PopLocalFrame(nullptr);
}

void JniOnPollDetailDone(
    cohavora_status status,
    const char* poll_id,
    const char* detail_json,
    const char* safe_detail,
    void* user_data) {
    const uint64_t req_id = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(user_data));
    std::shared_ptr<PollDetailCtx> ctx;
    {
        std::lock_guard lock(g_registry_mutex);
        const auto it = g_poll_details.find(req_id);
        if (it != g_poll_details.end()) {
            ctx = std::move(it->second);
            g_poll_details.erase(it);
        }
    }
    if (!ctx || !ctx->callback_ref || !ctx->on_complete) return;

    ScopedJniEnv jni;
    JNIEnv* env = jni.get();
    if (!env || env->PushLocalFrame(8) != 0) {
        ClearPendingJavaException(env);
        return;
    }
    jstring j_poll_id = SafeNewStringUtf(env, poll_id);
    jstring j_detail_json = SafeNewStringUtf(env, detail_json);
    jstring j_safe_detail = SafeNewStringUtf(env, safe_detail);
    if (!env->ExceptionCheck()) {
        env->CallVoidMethod(
            ctx->callback_ref,
            ctx->on_complete,
            static_cast<jint>(status),
            j_poll_id,
            j_detail_json,
            j_safe_detail);
    }
    ClearPendingJavaException(env);
    env->PopLocalFrame(nullptr);
}

std::pair<uint64_t, std::shared_ptr<PollActionCtx>> RegisterPollActionCallback(
    JNIEnv* env,
    cohavora_room* room,
    jobject callback) {
    if (!callback) return {0, nullptr};
    jclass cls = env->GetObjectClass(callback);
    jmethodID mid = (cls && !env->ExceptionCheck())
        ? env->GetMethodID(cls, "onComplete", "(ILjava/lang/String;Ljava/lang/String;)V")
        : nullptr;
    if (cls) env->DeleteLocalRef(cls);
    if (!mid || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return {0, nullptr};
    }
    jobject ref = env->NewGlobalRef(callback);
    if (!ref || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return {0, nullptr};
    }
    auto ctx = std::make_shared<PollActionCtx>();
    ctx->room = room;
    ctx->callback_ref = ref;
    ctx->on_complete = mid;
    const uint64_t req_id = g_next_id.fetch_add(1, std::memory_order_relaxed);
    {
        std::lock_guard lock(g_registry_mutex);
        g_poll_actions.emplace(req_id, ctx);
    }
    return {req_id, ctx};
}

} // namespace

void CleanupDanmakuPollJniForRoom(cohavora_room* room) noexcept {
    if (!room) return;
    try {
        cohavora_room_danmaku_retire(room);
        cohavora_room_poll_retire(room);
        EraseDanmakuListenersForRoom(room);
        ErasePollStateForRoom(room, /*erase_listeners=*/true, /*erase_async=*/true);
    } catch (...) {
    }
}

} // namespace cohavora::jni

using namespace cohavora::jni;

extern "C" {

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_DanmakuPollNative_nativeConfigureDanmaku(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jboolean local_is_host,
    jboolean local_is_cohost,
    jboolean local_visible,
    jstring local_identity,
    jstring local_display_name,
    jstring host_identity,
    jobject listener) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireRoomAccess(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room) return COHAVORA_STATUS_INVALID_ARGUMENT;

        const std::string local_id_str = JStringToUtf8(env, local_identity);
        const std::string local_name_str = JStringToUtf8(env, local_display_name);
        const std::string host_id_str = JStringToUtf8(env, host_identity);

        uint64_t listener_id = 0;
        std::shared_ptr<DanmakuListenerCtx> ctx;
        cohavora_danmaku_callbacks cbs{};
        if (listener) {
            jclass cls = env->GetObjectClass(listener);
            if (!cls || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                if (cls) env->DeleteLocalRef(cls);
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            ctx = std::make_shared<DanmakuListenerCtx>();
            ctx->room = raw_room;
            ctx->on_item_launched = env->GetMethodID(
                cls,
                "onItemLaunched",
                "(IJIFFIIIZLjava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V");
            ctx->on_policy_changed = !env->ExceptionCheck()
                ? env->GetMethodID(cls, "onPolicyChanged", "(ZZJJ)V")
                : nullptr;
            env->DeleteLocalRef(cls);
            if (!ctx->on_item_launched || !ctx->on_policy_changed || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            ctx->listener_ref = env->NewGlobalRef(listener);
            if (!ctx->listener_ref || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                ctx->listener_ref = nullptr;
                return COHAVORA_STATUS_INTERNAL_ERROR;
            }

            listener_id = g_next_id.fetch_add(1, std::memory_order_relaxed);
            {
                std::lock_guard lock(g_registry_mutex);
                g_danmaku_listeners.emplace(listener_id, ctx);
            }
            cbs.struct_size = sizeof(cbs);
            cbs.user_data = reinterpret_cast<void*>(static_cast<uintptr_t>(listener_id));
            cbs.on_item_launched = &JniOnDanmakuItemLaunched;
            cbs.on_policy_changed = &JniOnDanmakuPolicyChanged;
        }

        cohavora_danmaku_config cfg{};
        cfg.struct_size = sizeof(cfg);
        cfg.local_is_host = (local_is_host == JNI_TRUE) ? 1u : 0u;
        cfg.local_is_cohost = (local_is_cohost == JNI_TRUE) ? 1u : 0u;
        cfg.local_visible = (local_visible == JNI_TRUE) ? 1u : 0u;
        cfg.local_identity = local_id_str.c_str();
        cfg.local_display_name = local_name_str.empty() ? nullptr : local_name_str.c_str();
        cfg.host_identity = host_id_str.empty() ? nullptr : host_id_str.c_str();

        const cohavora_status st = cohavora_room_danmaku_configure(
            raw_room, &cfg, ctx ? &cbs : nullptr);
        if (st != COHAVORA_STATUS_OK && listener_id != 0) {
            std::lock_guard lock(g_registry_mutex);
            g_danmaku_listeners.erase(listener_id);
        } else if (st == COHAVORA_STATUS_OK && listener_id != 0) {
            std::vector<std::shared_ptr<DanmakuListenerCtx>> stale;
            {
                std::lock_guard lock(g_registry_mutex);
                for (auto it = g_danmaku_listeners.begin(); it != g_danmaku_listeners.end();) {
                    if (it->first != listener_id && it->second && it->second->room == raw_room) {
                        stale.push_back(std::move(it->second));
                        it = g_danmaku_listeners.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
            stale.clear();
        }
        return static_cast<jint>(st);
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_DanmakuPollNative_nativeUpdateDanmakuViewport(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jint width_px,
    jint height_px,
    jint track_count,
    jint safe_top_inset_px,
    jint duration_ms) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireRoomAccess(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room || width_px <= 0 || height_px <= 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        cohavora_danmaku_viewport vp{};
        vp.struct_size = sizeof(vp);
        vp.width_px = static_cast<uint32_t>(width_px);
        vp.height_px = static_cast<uint32_t>(height_px);
        vp.track_count = track_count > 0 ? static_cast<uint32_t>(track_count) : 6u;
        vp.safe_top_inset_px = safe_top_inset_px > 0 ? static_cast<uint32_t>(safe_top_inset_px) : 0u;
        vp.duration_ms = duration_ms > 0 ? static_cast<uint32_t>(duration_ms) : 7500u;
        return static_cast<jint>(cohavora_room_danmaku_update_viewport(raw_room, &vp));
    });
}

JNIEXPORT jintArray JNICALL
Java_com_cohavora_kernel_DanmakuPollNative_nativeSendDanmaku(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jint style,
    jint color_index,
    jint size_tier,
    jstring text) {
    return JniBoundary<jintArray>(env, nullptr, [&]() -> jintArray {
        auto room_access = AcquireRoomAccess(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        int32_t retry_after_ms = 0;
        cohavora_status st = COHAVORA_STATUS_INVALID_ARGUMENT;
        if (raw_room && text) {
            const std::string text_str = JStringToUtf8(env, text);
            cohavora_danmaku_send_input in{};
            in.struct_size = sizeof(in);
            in.style = static_cast<int32_t>(style);
            in.color_index = static_cast<int32_t>(color_index);
            in.size_tier = static_cast<int32_t>(size_tier);
            in.text = text_str.c_str();
            st = cohavora_room_danmaku_send(raw_room, &in, &retry_after_ms);
        }
        jintArray arr = env->NewIntArray(2);
        if (!arr || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            if (arr) env->DeleteLocalRef(arr);
            return nullptr;
        }
        const jint vals[2] = {static_cast<jint>(st), static_cast<jint>(retry_after_ms)};
        env->SetIntArrayRegion(arr, 0, 2, vals);
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(arr);
            return nullptr;
        }
        return arr;
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_DanmakuPollNative_nativeSetDanmakuPolicy(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jboolean enabled,
    jboolean host_only) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireRoomAccess(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room) return COHAVORA_STATUS_INVALID_ARGUMENT;
        return static_cast<jint>(cohavora_room_danmaku_set_policy(
            raw_room,
            enabled == JNI_TRUE ? 1u : 0u,
            host_only == JNI_TRUE ? 1u : 0u));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_DanmakuPollNative_nativeSetDanmakuLocalVisible(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jboolean visible) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireRoomAccess(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room) return COHAVORA_STATUS_INVALID_ARGUMENT;
        return static_cast<jint>(cohavora_room_danmaku_set_local_visible(
            raw_room, visible == JNI_TRUE ? 1u : 0u));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_DanmakuPollNative_nativeOnLocalPublicChat(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jstring message_id,
    jstring text) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireRoomAccess(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room || !text) return COHAVORA_STATUS_INVALID_ARGUMENT;
        const std::string msg_id_str = JStringToUtf8(env, message_id);
        const std::string text_str = JStringToUtf8(env, text);
        return static_cast<jint>(cohavora_room_danmaku_on_local_chat(
            raw_room, msg_id_str.c_str(), text_str.c_str()));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_DanmakuPollNative_nativeSetDanmakuAuthority(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jstring host_identity,
    jboolean local_is_cohost) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireRoomAccess(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room) return COHAVORA_STATUS_INVALID_ARGUMENT;
        const std::string host_str = JStringToUtf8(env, host_identity);
        return static_cast<jint>(cohavora_room_danmaku_set_authority(
            raw_room,
            host_str.empty() ? nullptr : host_str.c_str(),
            local_is_cohost == JNI_TRUE ? 1u : 0u));
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_DanmakuPollNative_nativeRetireDanmaku(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle) {
    JniBoundaryVoid(env, [&] {
        auto room_access = AcquireRoomAccess(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room) return;
        cohavora_room_danmaku_retire(raw_room);
        EraseDanmakuListenersForRoom(raw_room);
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_DanmakuPollNative_nativeConfigurePoll(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jboolean local_is_host,
    jboolean local_is_cohost,
    jstring room_sid,
    jstring local_identity,
    jstring host_identity,
    jobject listener) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireRoomAccess(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room) return COHAVORA_STATUS_INVALID_ARGUMENT;

        const std::string sid_str = JStringToUtf8(env, room_sid);
        const std::string local_id_str = JStringToUtf8(env, local_identity);
        const std::string host_id_str = JStringToUtf8(env, host_identity);

        uint64_t listener_id = 0;
        std::shared_ptr<PollListenerCtx> ctx;
        cohavora_poll_callbacks cbs{};
        if (listener) {
            jclass cls = env->GetObjectClass(listener);
            if (!cls || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                if (cls) env->DeleteLocalRef(cls);
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            ctx = std::make_shared<PollListenerCtx>();
            ctx->room = raw_room;
            ctx->on_state_json = env->GetMethodID(
                cls, "onStateJson", "(Ljava/lang/String;J)V");
            ctx->on_authority_changed = !env->ExceptionCheck()
                ? env->GetMethodID(cls, "onAuthorityChanged", "(Ljava/lang/String;Z)V")
                : nullptr;
            env->DeleteLocalRef(cls);
            if (!ctx->on_state_json || !ctx->on_authority_changed || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            ctx->listener_ref = env->NewGlobalRef(listener);
            if (!ctx->listener_ref || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                ctx->listener_ref = nullptr;
                return COHAVORA_STATUS_INTERNAL_ERROR;
            }

            listener_id = g_next_id.fetch_add(1, std::memory_order_relaxed);
            {
                std::lock_guard lock(g_registry_mutex);
                g_poll_listeners.emplace(listener_id, ctx);
            }
            cbs.struct_size = sizeof(cbs);
            cbs.user_data = reinterpret_cast<void*>(static_cast<uintptr_t>(listener_id));
            cbs.on_state_json = &JniOnPollStateJson;
            cbs.on_authority_changed = &JniOnPollAuthorityChanged;
        }

        cohavora_poll_config cfg{};
        cfg.struct_size = sizeof(cfg);
        cfg.local_is_host = (local_is_host == JNI_TRUE) ? 1u : 0u;
        cfg.local_is_cohost = (local_is_cohost == JNI_TRUE) ? 1u : 0u;
        cfg.room_sid = sid_str.empty() ? nullptr : sid_str.c_str();
        cfg.local_identity = local_id_str.c_str();
        cfg.host_identity = host_id_str.empty() ? nullptr : host_id_str.c_str();

        const cohavora_status st = cohavora_room_poll_configure(
            raw_room, &cfg, ctx ? &cbs : nullptr);
        if (st != COHAVORA_STATUS_OK && listener_id != 0) {
            std::lock_guard lock(g_registry_mutex);
            g_poll_listeners.erase(listener_id);
        } else if (st == COHAVORA_STATUS_OK && listener_id != 0) {
            std::vector<std::shared_ptr<PollListenerCtx>> stale;
            {
                std::lock_guard lock(g_registry_mutex);
                for (auto it = g_poll_listeners.begin(); it != g_poll_listeners.end();) {
                    if (it->first != listener_id && it->second && it->second->room == raw_room) {
                        stale.push_back(std::move(it->second));
                        it = g_poll_listeners.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
            stale.clear();
        }
        return static_cast<jint>(st);
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_DanmakuPollNative_nativeSetPollAuthority(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jstring host_identity,
    jboolean local_is_cohost) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireRoomAccess(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room) return COHAVORA_STATUS_INVALID_ARGUMENT;
        const std::string host_str = JStringToUtf8(env, host_identity);
        return static_cast<jint>(cohavora_room_poll_set_authority(
            raw_room,
            host_str.empty() ? nullptr : host_str.c_str(),
            local_is_cohost == JNI_TRUE ? 1u : 0u));
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_DanmakuPollNative_nativeCreatePollAsync(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jstring create_json,
    jobject callback) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireRoomAccess(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room || !create_json) return COHAVORA_STATUS_INVALID_ARGUMENT;
        const std::string json_str = JStringToUtf8(env, create_json);
        auto [req_id, ctx] = RegisterPollActionCallback(env, raw_room, callback);
        if (callback && !ctx) return COHAVORA_STATUS_INVALID_ARGUMENT;

        const cohavora_status st = cohavora_room_poll_create_async(
            raw_room,
            json_str.c_str(),
            ctx ? &JniOnPollActionDone : nullptr,
            reinterpret_cast<void*>(static_cast<uintptr_t>(req_id)));
        if (st != COHAVORA_STATUS_OK && req_id != 0) {
            std::lock_guard lock(g_registry_mutex);
            g_poll_actions.erase(req_id);
        }
        return static_cast<jint>(st);
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_DanmakuPollNative_nativeCastPollVoteAsync(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jstring poll_id,
    jintArray option_indices,
    jobject callback) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireRoomAccess(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room || !poll_id || !option_indices) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const jsize count = env->GetArrayLength(option_indices);
        if (count <= 0 || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::vector<jint> raw_opts(static_cast<size_t>(count));
        env->GetIntArrayRegion(option_indices, 0, count, raw_opts.data());
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::vector<int32_t> indices(raw_opts.begin(), raw_opts.end());
        const std::string poll_id_str = JStringToUtf8(env, poll_id);

        auto [req_id, ctx] = RegisterPollActionCallback(env, raw_room, callback);
        if (callback && !ctx) return COHAVORA_STATUS_INVALID_ARGUMENT;

        const cohavora_status st = cohavora_room_poll_cast_vote_async(
            raw_room,
            poll_id_str.c_str(),
            indices.data(),
            indices.size(),
            ctx ? &JniOnPollActionDone : nullptr,
            reinterpret_cast<void*>(static_cast<uintptr_t>(req_id)));
        if (st != COHAVORA_STATUS_OK && req_id != 0) {
            std::lock_guard lock(g_registry_mutex);
            g_poll_actions.erase(req_id);
        }
        return static_cast<jint>(st);
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_DanmakuPollNative_nativeManagePollAsync(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jstring poll_id,
    jint action_kind,
    jobject callback) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireRoomAccess(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room || !poll_id) return COHAVORA_STATUS_INVALID_ARGUMENT;
        const std::string poll_id_str = JStringToUtf8(env, poll_id);

        auto [req_id, ctx] = RegisterPollActionCallback(env, raw_room, callback);
        if (callback && !ctx) return COHAVORA_STATUS_INVALID_ARGUMENT;

        const cohavora_status st = cohavora_room_poll_manage_async(
            raw_room,
            poll_id_str.c_str(),
            static_cast<int32_t>(action_kind),
            ctx ? &JniOnPollActionDone : nullptr,
            reinterpret_cast<void*>(static_cast<uintptr_t>(req_id)));
        if (st != COHAVORA_STATUS_OK && req_id != 0) {
            std::lock_guard lock(g_registry_mutex);
            g_poll_actions.erase(req_id);
        }
        return static_cast<jint>(st);
    });
}

JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_DanmakuPollNative_nativeRequestPollDetailAsync(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jstring poll_id,
    jlong offset,
    jobject callback) {
    return JniBoundary<jint>(env, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireRoomAccess(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room || !poll_id || offset < 0 || offset > UINT32_MAX) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const std::string poll_id_str = JStringToUtf8(env, poll_id);

        uint64_t req_id = 0;
        std::shared_ptr<PollDetailCtx> ctx;
        if (callback) {
            jclass cls = env->GetObjectClass(callback);
            jmethodID mid = (cls && !env->ExceptionCheck())
                ? env->GetMethodID(
                      cls,
                      "onComplete",
                      "(ILjava/lang/String;Ljava/lang/String;Ljava/lang/String;)V")
                : nullptr;
            if (cls) env->DeleteLocalRef(cls);
            if (!mid || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            jobject ref = env->NewGlobalRef(callback);
            if (!ref || env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                return COHAVORA_STATUS_INTERNAL_ERROR;
            }
            ctx = std::make_shared<PollDetailCtx>();
            ctx->room = raw_room;
            ctx->callback_ref = ref;
            ctx->on_complete = mid;
            req_id = g_next_id.fetch_add(1, std::memory_order_relaxed);
            std::lock_guard lock(g_registry_mutex);
            g_poll_details.emplace(req_id, ctx);
        }

        const cohavora_status st = cohavora_room_poll_request_detail_page_async(
            raw_room,
            poll_id_str.c_str(),
            static_cast<uint32_t>(offset),
            ctx ? &JniOnPollDetailDone : nullptr,
            reinterpret_cast<void*>(static_cast<uintptr_t>(req_id)));
        if (st != COHAVORA_STATUS_OK && req_id != 0) {
            std::lock_guard lock(g_registry_mutex);
            g_poll_details.erase(req_id);
        }
        return static_cast<jint>(st);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_DanmakuPollNative_nativeExportPollSnapshot(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle,
    jstring poll_id,
    jint format) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        auto room_access = AcquireRoomAccess(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room || !poll_id) return nullptr;
        const std::string poll_id_str = JStringToUtf8(env, poll_id);

        char stack_buf[4096];
        size_t out_len = 0;
        const cohavora_status st = cohavora_room_poll_export_snapshot(
            raw_room,
            poll_id_str.c_str(),
            static_cast<int32_t>(format),
            stack_buf,
            sizeof(stack_buf),
            &out_len);
        if (st == COHAVORA_STATUS_OK) {
            return SafeNewStringUtf(env, std::string_view(stack_buf, out_len));
        }
        if (st == COHAVORA_STATUS_BUFFER_TOO_SMALL && out_len > 0) {
            std::string heap_buf(out_len + 1u, '\0');
            size_t len2 = 0;
            if (cohavora_room_poll_export_snapshot(
                    raw_room,
                    poll_id_str.c_str(),
                    static_cast<int32_t>(format),
                    heap_buf.data(),
                    heap_buf.size(),
                    &len2) == COHAVORA_STATUS_OK) {
                return SafeNewStringUtf(env, std::string_view(heap_buf.data(), len2));
            }
        }
        return nullptr;
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_DanmakuPollNative_nativeRetirePoll(
    JNIEnv* env,
    jclass /*cls*/,
    jlong room_handle) {
    JniBoundaryVoid(env, [&] {
        auto room_access = AcquireRoomAccess(room_handle);
        cohavora_room* raw_room = room_access.raw_room();
        if (!raw_room) return;
        cohavora_room_poll_retire(raw_room);
        ErasePollStateForRoom(raw_room, true, true);
    });
}

} // extern "C"
