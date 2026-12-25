// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <napi/native_api.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

struct cohavora_audio_source;
struct cohavora_video_source;
struct cohavora_recorder;
struct cohavora_room;

namespace cohavora::ohos_napi {

enum class HandleMagic : uint32_t {
    kKernelRuntime = 0x434B5254u,
    kRoom = 0x43524F4Du,
    kVideoSource = 0x43565352u,
    kAudioSource = 0x43415352u,
    kDataTrack = 0x43445452u,
    kRemoteDataTrackStream = 0x43524454u,
    kVideoFrame = 0x43564652u,
    kAutomationWsServer = 0x43415753u,
    kAutomationWsRequest = 0x43415752u,
    kScreenCapture = 0x43534350u,
    kCameraCapture = 0x4343414Du,
    kMicCapture = 0x434D4943u,
    kRecorder = 0x43524543u,
    kRcRuntime = 0x43524352u,
    kAttachmentAssembler = 0x43415441u,
    kOutboundQueue = 0x434F4251u,
    kSessionLifecycle = 0x43534C43u,
    kMediaIntent = 0x434D494Eu,
    kCallInvite = 0x4343494Eu,
    kCatalog = 0x43434154u,
    kPresence = 0x43505245u,
    kOfflineAsr = 0x434F4153u,
    kAnnotationTracker = 0x43414E54u,
    kTranscriptAggregator = 0x43545241u,
    kTokenSource = 0x43544B53u,
    kInviteKey = 0x43494E56u,
    kFollowupStreamFilter = 0x4346464Cu,
    kFollowupEngine = 0x4346454Eu,
};

struct TaggedBox {
    HandleMagic magic;
    std::atomic<void*> ptr{nullptr};
    void (*cleanup)(void*) = nullptr;

    TaggedBox(HandleMagic m, void* p, void (*fn)(void*)) noexcept
        : magic(m), ptr(p), cleanup(fn) {}
};

inline void FinalizeTaggedBox(napi_env, void* data, void*) noexcept {
    auto* box = static_cast<TaggedBox*>(data);
    if (!box) return;
    void* raw_ptr = box->ptr.exchange(nullptr, std::memory_order_acq_rel);
    if (raw_ptr && box->cleanup) {
        try {
            box->cleanup(raw_ptr);
        } catch (...) {
        }
    }
    delete box;
}

template <typename T>
inline napi_value WrapHandle(napi_env env,
                             HandleMagic magic,
                             T* ptr,
                             void (*cleanup)(void*) = nullptr) {
    if (!ptr) {
        napi_value null_val = nullptr;
        napi_get_null(env, &null_val);
        return null_val;
    }
    auto* box = new (std::nothrow) TaggedBox(magic, static_cast<void*>(ptr), cleanup);
    if (!box) return nullptr;
    napi_value ext = nullptr;
    if (napi_create_external(env, box, &FinalizeTaggedBox, nullptr, &ext) != napi_ok) {
        delete box;
        return nullptr;
    }
    return ext;
}

template <typename T>
inline T* UnwrapHandle(napi_env env, napi_value val, HandleMagic expected_magic) {
    if (!val) return nullptr;
    napi_valuetype vt = napi_undefined;
    if (napi_typeof(env, val, &vt) != napi_ok || vt != napi_external) {
        return nullptr;
    }
    void* raw = nullptr;
    if (napi_get_value_external(env, val, &raw) != napi_ok || !raw) {
        return nullptr;
    }
    auto* box = static_cast<TaggedBox*>(raw);
    if (box->magic != expected_magic) {
        return nullptr;
    }
    return static_cast<T*>(box->ptr.load(std::memory_order_acquire));
}

inline void* ClearHandle(napi_env env, napi_value val, HandleMagic expected_magic) {
    if (!val) return nullptr;
    napi_valuetype vt = napi_undefined;
    if (napi_typeof(env, val, &vt) != napi_ok || vt != napi_external) {
        return nullptr;
    }
    void* raw = nullptr;
    if (napi_get_value_external(env, val, &raw) != napi_ok || !raw) {
        return nullptr;
    }
    auto* box = static_cast<TaggedBox*>(raw);
    if (box->magic != expected_magic) {
        return nullptr;
    }
    return box->ptr.exchange(nullptr, std::memory_order_acq_rel);
}

inline napi_value MakeUndefined(napi_env env) {
    napi_value v = nullptr;
    napi_get_undefined(env, &v);
    return v;
}

inline napi_value MakeNull(napi_env env) {
    napi_value v = nullptr;
    napi_get_null(env, &v);
    return v;
}

inline napi_value MakeBool(napi_env env, bool b) {
    napi_value v = nullptr;
    napi_get_boolean(env, b, &v);
    return v;
}

inline napi_value MakeInt32(napi_env env, int32_t x) {
    napi_value v = nullptr;
    napi_create_int32(env, x, &v);
    return v;
}

inline napi_value MakeUint32(napi_env env, uint32_t x) {
    napi_value v = nullptr;
    napi_create_uint32(env, x, &v);
    return v;
}

inline napi_value MakeInt64Number(napi_env env, int64_t x) {
    napi_value v = nullptr;
    napi_create_int64(env, x, &v);
    return v;
}

inline napi_value MakeUint64Number(napi_env env, uint64_t x) {
    napi_value v = nullptr;
    napi_create_double(env, static_cast<double>(x), &v);
    return v;
}

inline napi_value MakeDouble(napi_env env, double x) {
    napi_value v = nullptr;
    napi_create_double(env, x, &v);
    return v;
}

inline napi_value MakeString(napi_env env, const char* s) {
    napi_value v = nullptr;
    const char* safe = s ? s : "";
    napi_create_string_utf8(env, safe, std::strlen(safe), &v);
    return v;
}

inline napi_value MakeStringView(napi_env env, std::string_view sv) {
    napi_value v = nullptr;
    napi_create_string_utf8(env, sv.data() ? sv.data() : "", sv.size(), &v);
    return v;
}

inline napi_value MakeUint8Array(napi_env env, const uint8_t* data, size_t len) {
    void* ab_data = nullptr;
    napi_value ab = nullptr;
    if (napi_create_arraybuffer(env, len, &ab_data, &ab) != napi_ok) {
        return MakeNull(env);
    }
    if (len > 0 && data && ab_data) {
        std::memcpy(ab_data, data, len);
    }
    napi_value u8 = nullptr;
    if (napi_create_typedarray(env, napi_uint8_array, len, ab, 0, &u8) != napi_ok) {
        return MakeNull(env);
    }
    return u8;
}

inline bool IsNullOrUndefined(napi_env env, napi_value val) {
    if (!val) return true;
    napi_valuetype vt = napi_undefined;
    if (napi_typeof(env, val, &vt) != napi_ok) return true;
    return vt == napi_undefined || vt == napi_null;
}

inline bool GetUtf8(napi_env env, napi_value val, std::string* out) {
    if (!out) return false;
    out->clear();
    if (!val) return false;
    napi_valuetype vt = napi_undefined;
    if (napi_typeof(env, val, &vt) != napi_ok || vt != napi_string) {
        return false;
    }
    size_t len = 0;
    if (napi_get_value_string_utf8(env, val, nullptr, 0, &len) != napi_ok) {
        return false;
    }
    out->resize(len);
    if (len > 0) {
        size_t copied = 0;
        if (napi_get_value_string_utf8(env, val, out->data(), len + 1, &copied) != napi_ok) {
            out->clear();
            return false;
        }
        out->resize(copied);
    }
    return true;
}

inline bool GetOptionalUtf8(napi_env env, napi_value val, std::string* out, bool* has_val = nullptr) {
    if (has_val) *has_val = false;
    if (IsNullOrUndefined(env, val)) {
        if (out) out->clear();
        return true;
    }
    if (!GetUtf8(env, val, out)) return false;
    if (has_val) *has_val = true;
    return true;
}

inline bool GetBool(napi_env env, napi_value val, bool* out) {
    if (!out || !val) return false;
    napi_valuetype vt = napi_undefined;
    if (napi_typeof(env, val, &vt) != napi_ok) return false;
    if (vt == napi_boolean) {
        return napi_get_value_bool(env, val, out) == napi_ok;
    }
    if (vt == napi_number) {
        double d = 0.0;
        if (napi_get_value_double(env, val, &d) != napi_ok) return false;
        *out = (d != 0.0);
        return true;
    }
    return false;
}

inline bool GetInt32(napi_env env, napi_value val, int32_t* out) {
    if (!out || !val) return false;
    return napi_get_value_int32(env, val, out) == napi_ok;
}

inline bool GetUint32(napi_env env, napi_value val, uint32_t* out) {
    if (!out || !val) return false;
    return napi_get_value_uint32(env, val, out) == napi_ok;
}

inline bool GetDouble(napi_env env, napi_value val, double* out) {
    if (!out || !val) return false;
    return napi_get_value_double(env, val, out) == napi_ok;
}

inline bool GetInt64(napi_env env, napi_value val, int64_t* out) {
    if (!out || !val) return false;
    napi_valuetype vt = napi_undefined;
    if (napi_typeof(env, val, &vt) != napi_ok) return false;
    if (vt == napi_bigint) {
        bool lossless = false;
        return napi_get_value_bigint_int64(env, val, out, &lossless) == napi_ok;
    }
    if (vt == napi_number) {
        return napi_get_value_int64(env, val, out) == napi_ok;
    }
    return false;
}

inline bool GetUint64(napi_env env, napi_value val, uint64_t* out) {
    if (!out || !val) return false;
    napi_valuetype vt = napi_undefined;
    if (napi_typeof(env, val, &vt) != napi_ok) return false;
    if (vt == napi_bigint) {
        bool lossless = false;
        uint64_t v = 0;
        if (napi_get_value_bigint_uint64(env, val, &v, &lossless) != napi_ok || !lossless) {
            return false;
        }
        *out = v;
        return true;
    }
    if (vt == napi_number) {
        double d = 0.0;
        if (napi_get_value_double(env, val, &d) != napi_ok ||
            !std::isfinite(d) || d < 0.0 || d >= 18446744073709551616.0) {
            return false;
        }
        *out = static_cast<uint64_t>(d);
        return true;
    }
    return false;
}

inline size_t TypedArrayElementSize(napi_typedarray_type type) {
    switch (type) {
    case napi_int8_array:
    case napi_uint8_array:
    case napi_uint8_clamped_array:
        return 1;
    case napi_int16_array:
    case napi_uint16_array:
        return 2;
    case napi_int32_array:
    case napi_uint32_array:
    case napi_float32_array:
        return 4;
    case napi_float64_array:
    case napi_bigint64_array:
    case napi_biguint64_array:
        return 8;
    default:
        return 0;
    }
}

inline bool BorrowByteSpan(napi_env env, napi_value val, const uint8_t** out_ptr, size_t* out_len) {
    if (!out_ptr || !out_len || !val) return false;
    *out_ptr = nullptr;
    *out_len = 0;

    bool is_typed = false;
    if (napi_is_typedarray(env, val, &is_typed) == napi_ok && is_typed) {
        napi_typedarray_type ttype = napi_uint8_array;
        size_t elem_count = 0;
        void* data = nullptr;
        if (napi_get_typedarray_info(env, val, &ttype, &elem_count, &data, nullptr, nullptr) != napi_ok) {
            return false;
        }
        const size_t elem_sz = TypedArrayElementSize(ttype);
        if (elem_sz == 0) return false;
        *out_ptr = static_cast<const uint8_t*>(data);
        *out_len = elem_count * elem_sz;
        return true;
    }

    bool is_ab = false;
    if (napi_is_arraybuffer(env, val, &is_ab) == napi_ok && is_ab) {
        void* data = nullptr;
        size_t len = 0;
        if (napi_get_arraybuffer_info(env, val, &data, &len) != napi_ok) {
            return false;
        }
        *out_ptr = static_cast<const uint8_t*>(data);
        *out_len = len;
        return true;
    }

    bool is_buf = false;
    if (napi_is_buffer(env, val, &is_buf) == napi_ok && is_buf) {
        void* data = nullptr;
        size_t len = 0;
        if (napi_get_buffer_info(env, val, &data, &len) != napi_ok) {
            return false;
        }
        *out_ptr = static_cast<const uint8_t*>(data);
        *out_len = len;
        return true;
    }

    return false;
}

inline napi_value GetProp(napi_env env, napi_value obj, const char* key) {
    if (IsNullOrUndefined(env, obj)) return nullptr;
    bool has = false;
    if (napi_has_named_property(env, obj, key, &has) != napi_ok || !has) return nullptr;
    napi_value val = nullptr;
    if (napi_get_named_property(env, obj, key, &val) != napi_ok) return nullptr;
    return val;
}

inline void SetProp(napi_env env, napi_value obj, const char* key, napi_value val) {
    if (obj && val) {
        napi_set_named_property(env, obj, key, val);
    }
}

inline std::string GetPropString(napi_env env, napi_value obj, const char* key,
                                 const std::string& def_val = {}) {
    napi_value v = GetProp(env, obj, key);
    std::string s;
    if (v && !IsNullOrUndefined(env, v) && GetUtf8(env, v, &s)) {
        return s;
    }
    return def_val;
}

inline bool GetPropBool(napi_env env, napi_value obj, const char* key, bool def_val = false) {
    napi_value v = GetProp(env, obj, key);
    bool b = def_val;
    if (v && !IsNullOrUndefined(env, v) && GetBool(env, v, &b)) {
        return b;
    }
    return def_val;
}

inline int32_t GetPropInt32(napi_env env, napi_value obj, const char* key, int32_t def_val = 0) {
    napi_value v = GetProp(env, obj, key);
    int32_t x = def_val;
    if (v && !IsNullOrUndefined(env, v) && GetInt32(env, v, &x)) {
        return x;
    }
    return def_val;
}

inline uint32_t GetPropUint32(napi_env env, napi_value obj, const char* key, uint32_t def_val = 0) {
    napi_value v = GetProp(env, obj, key);
    uint32_t x = def_val;
    if (v && !IsNullOrUndefined(env, v) && GetUint32(env, v, &x)) {
        return x;
    }
    return def_val;
}

inline int64_t GetPropInt64(napi_env env, napi_value obj, const char* key, int64_t def_val = 0) {
    napi_value v = GetProp(env, obj, key);
    int64_t x = def_val;
    if (v && !IsNullOrUndefined(env, v) && GetInt64(env, v, &x)) {
        return x;
    }
    return def_val;
}

inline uint64_t GetPropUint64(napi_env env, napi_value obj, const char* key, uint64_t def_val = 0) {
    napi_value v = GetProp(env, obj, key);
    uint64_t x = def_val;
    if (v && !IsNullOrUndefined(env, v) && GetUint64(env, v, &x)) {
        return x;
    }
    return def_val;
}

inline double GetPropDouble(napi_env env, napi_value obj, const char* key, double def_val = 0.0) {
    napi_value v = GetProp(env, obj, key);
    double x = def_val;
    if (v && !IsNullOrUndefined(env, v) && GetDouble(env, v, &x)) {
        return x;
    }
    return def_val;
}

inline bool GetStringArray(napi_env env, napi_value arr, std::vector<std::string>* out) {
    if (!out) return false;
    out->clear();
    if (IsNullOrUndefined(env, arr)) return true;
    bool is_arr = false;
    if (napi_is_array(env, arr, &is_arr) != napi_ok || !is_arr) return false;
    uint32_t len = 0;
    if (napi_get_array_length(env, arr, &len) != napi_ok) return false;
    out->reserve(len);
    for (uint32_t i = 0; i < len; ++i) {
        napi_value elem = nullptr;
        std::string s;
        if (napi_get_element(env, arr, i, &elem) == napi_ok && GetUtf8(env, elem, &s)) {
            out->push_back(std::move(s));
        } else {
            out->emplace_back();
        }
    }
    return true;
}

inline bool GetInt32Array(napi_env env, napi_value arr, std::vector<int32_t>* out) {
    if (!out) return false;
    out->clear();
    if (IsNullOrUndefined(env, arr)) return true;
    bool is_typed = false;
    if (napi_is_typedarray(env, arr, &is_typed) == napi_ok && is_typed) {
        napi_typedarray_type ttype = napi_int32_array;
        size_t len = 0;
        void* data = nullptr;
        if (napi_get_typedarray_info(env, arr, &ttype, &len, &data, nullptr, nullptr) == napi_ok &&
            ttype == napi_int32_array && data) {
            const auto* p = static_cast<const int32_t*>(data);
            out->assign(p, p + len);
            return true;
        }
    }
    bool is_arr = false;
    if (napi_is_array(env, arr, &is_arr) != napi_ok || !is_arr) return false;
    uint32_t len = 0;
    if (napi_get_array_length(env, arr, &len) != napi_ok) return false;
    out->reserve(len);
    for (uint32_t i = 0; i < len; ++i) {
        napi_value elem = nullptr;
        int32_t x = 0;
        if (napi_get_element(env, arr, i, &elem) == napi_ok && GetInt32(env, elem, &x)) {
            out->push_back(x);
        } else {
            out->push_back(0);
        }
    }
    return true;
}

struct EnvLifecycleState {
    std::mutex mutex;
    std::unordered_set<napi_env> active_envs;
    std::unordered_set<napi_env> destroying_envs;
    bool legacy_destroying = false;
};

inline EnvLifecycleState& GetEnvLifecycleState() noexcept {
    static auto* const state = new EnvLifecycleState();
    return *state;
}

inline std::mutex& JsMainThreadIdMutex() noexcept {
    static auto* const m = new std::mutex();
    return *m;
}

inline std::thread::id& StoredJsMainThreadId() noexcept {
    static std::thread::id id;
    return id;
}

inline void SetJsMainThreadId() noexcept {
    std::lock_guard<std::mutex> lock(JsMainThreadIdMutex());
    StoredJsMainThreadId() = std::this_thread::get_id();
}

inline bool IsJsMainThread() noexcept {
    std::lock_guard<std::mutex> lock(JsMainThreadIdMutex());
    const std::thread::id main_id = StoredJsMainThreadId();
    return main_id != std::thread::id{} && std::this_thread::get_id() == main_id;
}

inline void MarkEnvInitialized(napi_env env) noexcept {
    auto& state = GetEnvLifecycleState();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (env) {
        state.destroying_envs.erase(env);
        state.active_envs.insert(env);
    }
    state.legacy_destroying = false;
}

inline void MarkEnvDestroying(napi_env env) noexcept {
    auto& state = GetEnvLifecycleState();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (env) {
        state.active_envs.erase(env);
        state.destroying_envs.insert(env);
    } else {
        state.legacy_destroying = true;
    }
}

inline bool IsEnvDestroying() noexcept {
    auto& state = GetEnvLifecycleState();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (!state.active_envs.empty()) {
        return false;
    }
    return state.legacy_destroying || !state.destroying_envs.empty();
}

inline bool IsEnvDestroying(napi_env env) noexcept {
    auto& state = GetEnvLifecycleState();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (env && state.destroying_envs.count(env) != 0) {
        return true;
    }
    if (!state.active_envs.empty()) {
        return false;
    }
    return state.legacy_destroying || !state.destroying_envs.empty();
}

struct SafeAudioSourceBox {
    std::mutex mutex;
    cohavora_audio_source* source = nullptr;
};

struct SafeVideoSourceBox {
    std::mutex mutex;
    cohavora_video_source* source = nullptr;
};

struct SafeRecorderBox {
    std::mutex mutex;
    cohavora_recorder* recorder = nullptr;
};

struct TsfnSafeContext {
    napi_threadsafe_function_call_js call_js = nullptr;
    void* user_context = nullptr;
};

inline void FinalizeTsfnSafeContext(napi_env, void* finalize_data, void*) noexcept {
    delete static_cast<TsfnSafeContext*>(finalize_data);
}

inline void SafeTsfnCallJsTrampoline(napi_env env,
                                     napi_value js_cb,
                                     void* context,
                                     void* data) noexcept {
    auto* safe_ctx = static_cast<TsfnSafeContext*>(context);
    if (!safe_ctx || !safe_ctx->call_js) {
        return;
    }
    try {
        safe_ctx->call_js(env, js_cb, safe_ctx->user_context, data);
    } catch (...) {
        if (env) {
            bool pending = false;
            if (napi_is_exception_pending(env, &pending) == napi_ok && pending) {
                napi_value exc = nullptr;
                napi_get_and_clear_last_exception(env, &exc);
            }
        }
    }
}

inline bool CreateThreadsafeCallback(napi_env env,
                                     napi_value js_fn,
                                     const char* resource_name,
                                     napi_threadsafe_function_call_js call_js,
                                     void* context,
                                     napi_threadsafe_function* out_tsfn,
                                     size_t max_queue_size = 0) {
    if (!out_tsfn) return false;
    *out_tsfn = nullptr;
    if (!call_js || IsNullOrUndefined(env, js_fn)) return false;
    napi_valuetype vt = napi_undefined;
    if (napi_typeof(env, js_fn, &vt) != napi_ok || vt != napi_function) return false;
    auto* safe_ctx = new (std::nothrow) TsfnSafeContext{call_js, context};
    if (!safe_ctx) return false;
    napi_value name = MakeString(env, resource_name ? resource_name : "cohavora_cb");
    if (napi_create_threadsafe_function(
            env,
            js_fn,
            nullptr,
            name,
            max_queue_size,
            1,
            safe_ctx,
            &FinalizeTsfnSafeContext,
            safe_ctx,
            &SafeTsfnCallJsTrampoline,
            out_tsfn) != napi_ok) {
        delete safe_ctx;
        *out_tsfn = nullptr;
        return false;
    }
    return true;
}

inline void ReleaseTsfn(napi_threadsafe_function& tsfn) noexcept {
    if (tsfn) {
        napi_release_threadsafe_function(tsfn, napi_tsfn_release);
        tsfn = nullptr;
    }
}

template <typename Payload>
inline bool DispatchTsfn(napi_threadsafe_function tsfn, std::unique_ptr<Payload> payload) {
    if (!tsfn || !payload) return false;
    Payload* raw = payload.release();
    if (napi_call_threadsafe_function(tsfn, raw, napi_tsfn_nonblocking) != napi_ok) {
        delete raw;
        return false;
    }
    return true;
}

inline void ThrowNativeExceptionToJs(napi_env env, const char* msg) noexcept {
    if (!env) return;
    bool pending = false;
    if (napi_is_exception_pending(env, &pending) == napi_ok && pending) {
        return;
    }
    napi_throw_error(
        env,
        "COHAVORA_NATIVE_EXCEPTION",
        (msg && msg[0] != '\0') ? msg : "Unhandled C++ exception across NAPI boundary");
}

inline napi_value SafeNapiMethodTrampoline(napi_env env, napi_callback_info info) noexcept {
    void* raw_data = nullptr;
    size_t zero_argc = 0;
    if (napi_get_cb_info(env, info, &zero_argc, nullptr, nullptr, &raw_data) != napi_ok || !raw_data) {
        return nullptr;
    }
    const auto target = reinterpret_cast<napi_callback>(reinterpret_cast<uintptr_t>(raw_data));
    try {
        return target(env, info);
    } catch (const std::exception& e) {
        ThrowNativeExceptionToJs(env, e.what());
        return nullptr;
    } catch (...) {
        ThrowNativeExceptionToJs(env, "Unhandled unknown C++ exception across NAPI boundary");
        return nullptr;
    }
}

inline napi_property_descriptor MakeMethod(const char* name, napi_callback cb) {
    static_assert(sizeof(uintptr_t) >= sizeof(napi_callback),
                  "napi_callback function pointer must fit in uintptr_t");
    return napi_property_descriptor{
        name,
        nullptr,
        cb ? &SafeNapiMethodTrampoline : nullptr,
        nullptr,
        nullptr,
        nullptr,
        napi_default,
        reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(cb))};
}

// Shared cross-TU safe handle bridges.
void CleanupDanmakuPollForRoom(cohavora_room* room);
std::shared_ptr<SafeAudioSourceBox> ExtractAudioSourceBox(napi_env env, napi_value val);
std::shared_ptr<SafeVideoSourceBox> ExtractVideoSourceBox(napi_env env, napi_value val);
void NotifyCameraPreviewVideoSourceDestroyed(cohavora_video_source* c_source);
std::shared_ptr<SafeRecorderBox> ExtractRecorderSafeBoxFromNapiArg(napi_env env, napi_value val);
bool CreateOfflineAsrNativeSink(
    napi_env env,
    napi_value val,
    std::string speaker,
    std::string track,
    std::function<void(const int16_t*, size_t, int32_t, int32_t)>* out_sink);
bool OfferOfflineAsrNativeFrame(void* asr_token,
                                const std::string& speaker,
                                const std::string& track,
                                const int16_t* samples,
                                size_t sample_count,
                                int32_t sample_rate,
                                int32_t channels);

// Per-file registration hooks implemented across kernel_ohos_napi translation units.
void RegisterKernelCNapiMethods(std::vector<napi_property_descriptor>& out);
void RegisterBusinessCNapiMethods(std::vector<napi_property_descriptor>& out);
void RegisterAutomationWsNapiMethods(std::vector<napi_property_descriptor>& out);
void RegisterXComponentRenderNapiMethods(std::vector<napi_property_descriptor>& out);
void RegisterVisualEffects(std::vector<napi_property_descriptor>& out);
void RegisterOfflineAsrNapiMethods(std::vector<napi_property_descriptor>& out);
void RegisterProtocolBridgeNapiMethods(std::vector<napi_property_descriptor>& out);
void RegisterDanmakuPollNapiMethods(std::vector<napi_property_descriptor>& out);
void RegisterMediaPluginNapiMethods(std::vector<napi_property_descriptor>& out);

} // namespace cohavora::ohos_napi
