// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "cohavora_business_c.h"
#include "cohavora_kernel_c.h"
#include <jni.h>
#include <atomic>
#include <mutex>
#include <shared_mutex>
#include <memory>
#include <string>
#include <string_view>
#include <initializer_list>
#include <set>
#include <utility>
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

constexpr uint32_t kJniMagicRuntime = 0x43485652u;
constexpr uint32_t kJniMagicRoom = 0x4348524Du;
constexpr uint32_t kJniMagicTokenSource = 0x4348544Bu;
constexpr uint32_t kJniMagicDestroyed = 0xDEAD0000u;

struct JniRuntimeWrapper {
    std::atomic<uint32_t> magic{kJniMagicRuntime};
    std::atomic<cohavora_kernel_runtime*> runtime{nullptr};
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
    ~WhiteboardListenerContext() {
        if (listener_ref) {
            ScopedJniEnv attached;
            if (auto* env = attached.get()) {
                env->DeleteGlobalRef(listener_ref);
            }
        }
    }
};

struct CompletionContext;

struct EventMethodCache {
    jmethodID on_subscribed = nullptr;
    jmethodID on_unsubscribed = nullptr;
    jmethodID on_video = nullptr;
    jmethodID on_audio = nullptr;
    jmethodID on_packet = nullptr;
    jmethodID on_text = nullptr;
    jmethodID on_transcription = nullptr;
    jmethodID on_sip_dtmf = nullptr;
    jmethodID on_data_track = nullptr;
    jmethodID on_data_track_removed = nullptr;
    jmethodID on_data_track_frame = nullptr;
    jmethodID on_data_track_closed = nullptr;
    jmethodID on_encryption = nullptr;
    jmethodID on_rpc = nullptr;
    jmethodID on_remote_catalog_changed = nullptr;
    jmethodID on_remote_media_plan_applied = nullptr;
    jmethodID on_remote_voice_activity = nullptr;
    bool populated = false;
};

struct JniRoomWrapper {
    std::atomic<uint32_t> magic{kJniMagicRoom};
    std::atomic<cohavora_room*> room{nullptr};
    std::atomic<uint32_t> data_track_in_flight_frames{0};
    std::atomic<uint64_t> data_track_dropped_frames{0};
    RoomListenerContext* room_listener = nullptr;
    std::mutex wb_config_mutex;
    std::string wb_doc_id;
    std::string wb_local_id;
    std::mutex wb_mutex;
    std::shared_ptr<WhiteboardListenerContext> wb_listener;
    std::shared_ptr<TlsVerifierContext> tls_ctx;
    jobject events = nullptr; // Installed before handing the room to the caller.
    EventMethodCache event_methods{};
    std::mutex completions_mutex;
    std::vector<CompletionContext*> pending_completions;
};

struct CompletionContext {
    JniRoomWrapper* owner = nullptr;
    jobject callback_ref = nullptr;
    jmethodID on_complete = nullptr;
};

struct JniTokenSourceWrapper;

struct TokenFetchContext {
    JniTokenSourceWrapper* owner = nullptr;
    jobject callback_ref = nullptr;
    jmethodID on_token_result = nullptr;
};

struct JniTokenSourceWrapper {
    std::atomic<uint32_t> magic{kJniMagicTokenSource};
    std::atomic<cohavora_token_source*> source{nullptr};
    std::mutex fetches_mutex;
    std::vector<TokenFetchContext*> pending_fetches;
};

struct JniRuntimeSlot {
    std::shared_mutex rw_mutex;
    std::atomic<bool> alive{true};
    JniRuntimeWrapper* wrapper{nullptr};
};

class ScopedRuntimeAccess final {
public:
    ScopedRuntimeAccess() noexcept = default;
    ScopedRuntimeAccess(JniRuntimeWrapper* ptr,
                        std::shared_ptr<JniRuntimeSlot> slot,
                        std::shared_lock<std::shared_mutex> lock) noexcept
        : ptr_(ptr), slot_(std::move(slot)), lock_(std::move(lock)) {}
    ScopedRuntimeAccess(ScopedRuntimeAccess&& other) noexcept
        : ptr_(other.ptr_), slot_(std::move(other.slot_)), lock_(std::move(other.lock_)) {
        other.ptr_ = nullptr;
    }
    ScopedRuntimeAccess& operator=(ScopedRuntimeAccess&& other) noexcept {
        if (this != &other) {
            if (lock_.owns_lock()) lock_.unlock();
            ptr_ = other.ptr_;
            slot_ = std::move(other.slot_);
            lock_ = std::move(other.lock_);
            other.ptr_ = nullptr;
        }
        return *this;
    }
    ScopedRuntimeAccess(const ScopedRuntimeAccess&) = delete;
    ScopedRuntimeAccess& operator=(const ScopedRuntimeAccess&) = delete;

    JniRuntimeWrapper* get() const noexcept { return ptr_; }
    JniRuntimeWrapper* operator->() const noexcept { return ptr_; }
    cohavora_kernel_runtime* raw_runtime() const noexcept {
        return ptr_ ? ptr_->runtime.load(std::memory_order_acquire) : nullptr;
    }
    explicit operator bool() const noexcept { return raw_runtime() != nullptr; }

private:
    JniRuntimeWrapper* ptr_ = nullptr;
    std::shared_ptr<JniRuntimeSlot> slot_;
    std::shared_lock<std::shared_mutex> lock_;
};

struct JniRoomSlot {
    std::shared_mutex rw_mutex;
    std::atomic<bool> alive{true};
    JniRoomWrapper* wrapper{nullptr};
};

class ScopedRoomAccess final {
public:
    ScopedRoomAccess() noexcept = default;
    ScopedRoomAccess(JniRoomWrapper* ptr,
                     std::shared_ptr<JniRoomSlot> slot,
                     std::shared_lock<std::shared_mutex> lock) noexcept
        : ptr_(ptr), slot_(std::move(slot)), lock_(std::move(lock)) {}
    ScopedRoomAccess(ScopedRoomAccess&& other) noexcept
        : ptr_(other.ptr_), slot_(std::move(other.slot_)), lock_(std::move(other.lock_)) {
        other.ptr_ = nullptr;
    }
    ScopedRoomAccess& operator=(ScopedRoomAccess&& other) noexcept {
        if (this != &other) {
            if (lock_.owns_lock()) lock_.unlock();
            ptr_ = other.ptr_;
            slot_ = std::move(other.slot_);
            lock_ = std::move(other.lock_);
            other.ptr_ = nullptr;
        }
        return *this;
    }
    ScopedRoomAccess(const ScopedRoomAccess&) = delete;
    ScopedRoomAccess& operator=(const ScopedRoomAccess&) = delete;

    JniRoomWrapper* get() const noexcept { return ptr_; }
    JniRoomWrapper* operator->() const noexcept { return ptr_; }
    cohavora_room* raw_room() const noexcept {
        return ptr_ ? ptr_->room.load(std::memory_order_acquire) : nullptr;
    }
    explicit operator bool() const noexcept { return raw_room() != nullptr; }

private:
    JniRoomWrapper* ptr_ = nullptr;
    std::shared_ptr<JniRoomSlot> slot_;
    std::shared_lock<std::shared_mutex> lock_;
};

struct JniTokenSourceSlot {
    std::shared_mutex rw_mutex;
    std::atomic<bool> alive{true};
    JniTokenSourceWrapper* wrapper{nullptr};
};

class ScopedTokenSourceAccess final {
public:
    ScopedTokenSourceAccess() noexcept = default;
    ScopedTokenSourceAccess(JniTokenSourceWrapper* ptr,
                            std::shared_ptr<JniTokenSourceSlot> slot,
                            std::shared_lock<std::shared_mutex> lock) noexcept
        : ptr_(ptr), slot_(std::move(slot)), lock_(std::move(lock)) {}
    ScopedTokenSourceAccess(ScopedTokenSourceAccess&& other) noexcept
        : ptr_(other.ptr_), slot_(std::move(other.slot_)), lock_(std::move(other.lock_)) {
        other.ptr_ = nullptr;
    }
    ScopedTokenSourceAccess& operator=(ScopedTokenSourceAccess&& other) noexcept {
        if (this != &other) {
            if (lock_.owns_lock()) lock_.unlock();
            ptr_ = other.ptr_;
            slot_ = std::move(other.slot_);
            lock_ = std::move(other.lock_);
            other.ptr_ = nullptr;
        }
        return *this;
    }
    ScopedTokenSourceAccess(const ScopedTokenSourceAccess&) = delete;
    ScopedTokenSourceAccess& operator=(const ScopedTokenSourceAccess&) = delete;

    JniTokenSourceWrapper* get() const noexcept { return ptr_; }
    JniTokenSourceWrapper* operator->() const noexcept { return ptr_; }
    cohavora_token_source* raw_source() const noexcept {
        return ptr_ ? ptr_->source.load(std::memory_order_acquire) : nullptr;
    }
    explicit operator bool() const noexcept { return raw_source() != nullptr; }

private:
    JniTokenSourceWrapper* ptr_ = nullptr;
    std::shared_ptr<JniTokenSourceSlot> slot_;
    std::shared_lock<std::shared_mutex> lock_;
};

struct JniMediaSourceSlot {
    std::shared_mutex rw_mutex;
    std::atomic<bool> alive{true};
};

class ScopedVideoSourceAccess final {
public:
    ScopedVideoSourceAccess() noexcept = default;
    ScopedVideoSourceAccess(cohavora_video_source* ptr,
                            std::shared_ptr<JniMediaSourceSlot> slot,
                            std::shared_lock<std::shared_mutex> lock) noexcept
        : ptr_(ptr), slot_(std::move(slot)), lock_(std::move(lock)) {}
    ScopedVideoSourceAccess(ScopedVideoSourceAccess&& other) noexcept
        : ptr_(other.ptr_), slot_(std::move(other.slot_)), lock_(std::move(other.lock_)) {
        other.ptr_ = nullptr;
    }
    ScopedVideoSourceAccess& operator=(ScopedVideoSourceAccess&& other) noexcept {
        if (this != &other) {
            if (lock_.owns_lock()) lock_.unlock();
            ptr_ = other.ptr_;
            slot_ = std::move(other.slot_);
            lock_ = std::move(other.lock_);
            other.ptr_ = nullptr;
        }
        return *this;
    }
    ScopedVideoSourceAccess(const ScopedVideoSourceAccess&) = delete;
    ScopedVideoSourceAccess& operator=(const ScopedVideoSourceAccess&) = delete;

    cohavora_video_source* get() const noexcept { return ptr_; }
    explicit operator bool() const noexcept { return ptr_ != nullptr; }

private:
    cohavora_video_source* ptr_ = nullptr;
    std::shared_ptr<JniMediaSourceSlot> slot_;
    std::shared_lock<std::shared_mutex> lock_;
};

class ScopedAudioSourceAccess final {
public:
    ScopedAudioSourceAccess() noexcept = default;
    ScopedAudioSourceAccess(cohavora_audio_source* ptr,
                            std::shared_ptr<JniMediaSourceSlot> slot,
                            std::shared_lock<std::shared_mutex> lock) noexcept
        : ptr_(ptr), slot_(std::move(slot)), lock_(std::move(lock)) {}
    ScopedAudioSourceAccess(ScopedAudioSourceAccess&& other) noexcept
        : ptr_(other.ptr_), slot_(std::move(other.slot_)), lock_(std::move(other.lock_)) {
        other.ptr_ = nullptr;
    }
    ScopedAudioSourceAccess& operator=(ScopedAudioSourceAccess&& other) noexcept {
        if (this != &other) {
            if (lock_.owns_lock()) lock_.unlock();
            ptr_ = other.ptr_;
            slot_ = std::move(other.slot_);
            lock_ = std::move(other.lock_);
            other.ptr_ = nullptr;
        }
        return *this;
    }
    ScopedAudioSourceAccess(const ScopedAudioSourceAccess&) = delete;
    ScopedAudioSourceAccess& operator=(const ScopedAudioSourceAccess&) = delete;

    cohavora_audio_source* get() const noexcept { return ptr_; }
    explicit operator bool() const noexcept { return ptr_ != nullptr; }

private:
    cohavora_audio_source* ptr_ = nullptr;
    std::shared_ptr<JniMediaSourceSlot> slot_;
    std::shared_lock<std::shared_mutex> lock_;
};

void RegisterLiveRuntimeWrapper(JniRuntimeWrapper* w) noexcept;
ScopedRuntimeAccess AcquireLiveRuntime(jlong handle) noexcept;
void RetireLiveRuntime(jlong handle) noexcept;

void RegisterLiveRoomWrapper(JniRoomWrapper* w) noexcept;
ScopedRoomAccess AcquireLiveRoom(jlong handle) noexcept;

void RegisterLiveTokenSourceWrapper(JniTokenSourceWrapper* w) noexcept;
ScopedTokenSourceAccess AcquireLiveTokenSource(jlong handle) noexcept;
void RetireLiveTokenSource(jlong handle, JNIEnv* env) noexcept;

void RegisterLiveVideoSource(cohavora_video_source* src) noexcept;
ScopedVideoSourceAccess AcquireLiveVideoSource(jlong handle) noexcept;
void RetireLiveVideoSource(jlong handle) noexcept;

void RegisterLiveAudioSource(cohavora_audio_source* src) noexcept;
ScopedAudioSourceAccess AcquireLiveAudioSource(jlong handle) noexcept;
void RetireLiveAudioSource(jlong handle) noexcept;

void ReleaseRoomCompletion(CompletionContext* ctx, JNIEnv* env);
std::string JStringToUtf8(JNIEnv* env, jstring value);
jstring SafeNewStringUtf(JNIEnv* env, std::string_view value);
jstring SafeNewStringUtf(JNIEnv* env, const char* value);
void ClearPendingJavaException(JNIEnv* env) noexcept;
std::vector<std::string> JStringArrayToVector(JNIEnv* env, jobjectArray arr);
std::set<std::string> JStringArrayToSet(JNIEnv* env, jobjectArray arr);
jobjectArray StdVectorToJStringArray(JNIEnv* env, const std::vector<std::string>& items);
jobjectArray PackStringArray(JNIEnv* env, std::initializer_list<std::string> vals);

template <typename Fn>
inline bool FetchBusinessString(Fn&& fn, std::string& out) {
    out.clear();
    char stack_buf[1024];
    size_t len = 0;
    const cohavora_business_status st = fn(stack_buf, sizeof(stack_buf), &len);
    if (st == COHAVORA_BIZ_STATUS_OK) {
        out.assign(stack_buf, len);
        return true;
    }
    if (st == COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL && len > 0) {
        std::string buf(len + 1u, '\0');
        size_t len2 = 0;
        if (fn(buf.data(), buf.size(), &len2) == COHAVORA_BIZ_STATUS_OK) {
            buf.resize(len2);
            out = std::move(buf);
            return true;
        }
    }
    return false;
}

template <typename R, typename Fn>
R JniBoundary(JNIEnv* env, R fallback, Fn&& fn) noexcept {
    try {
        return fn();
    } catch (...) {
        ClearPendingJavaException(env);
        return fallback;
    }
}

template <typename Fn>
void JniBoundaryVoid(JNIEnv* env, Fn&& fn) noexcept {
    try {
        fn();
    } catch (...) {
        ClearPendingJavaException(env);
    }
}
} // namespace cohavora::jni
