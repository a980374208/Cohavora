// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "napi_common.h"

#include "business_c/cohavora_business_c.h"
#include "kernel_c/cohavora_kernel_c.h"
#include "kernel_c/invite_key_room.h"
#include "kernel_c/video_publish_internal.h"
#include "platform/memory_trim.h"
#include "rtc/ohos/ohos_avcodec_video_decoder.h"
#include "rtc/ohos/ohos_avcodec_video_encoder.h"
#include "rtc/ohos/ohos_log.h"
#include "rtc/ohos/ohos_render_probe.h"
#include "rtc/ohos/ohos_tls_bridge.h"
#include "rtc/ohos/ohos_xcomponent_renderer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cohavora::ohos_napi {

// Implemented in business_c_napi.cpp for cohavora_room_attach_recorder.
cohavora_recorder* ExtractRecorderFromNapiArg(napi_env env, napi_value val);

namespace {

void ClearPendingException(napi_env env) {
    bool has = false;
    if (napi_is_exception_pending(env, &has) == napi_ok && has) {
        napi_value exc = nullptr;
        napi_get_and_clear_last_exception(env, &exc);
    }
}

napi_value CallSafe(napi_env env, napi_value js_fn, size_t argc, napi_value* argv) {
    if (!env || !js_fn) return nullptr;
    napi_value result = nullptr;
    if (napi_call_function(env, MakeUndefined(env), js_fn, argc, argv, &result) != napi_ok) {
        ClearPendingException(env);
        return nullptr;
    }
    return result;
}

// -------------------------------------------------------------------------
// TLS Verify Bridge (when JS registers COHAVORA_TLS_TRUST_HOST_CALLBACK)
// -------------------------------------------------------------------------
struct TlsVerifyRequest {
    std::string hostname;
    std::vector<std::vector<uint8_t>> certs;
    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
    int32_t verdict = 0;
};

struct KernelRuntimeBox {
    cohavora_kernel_runtime* runtime = nullptr;
    std::mutex tsfn_mutex;
    napi_threadsafe_function verify_tsfn = nullptr;
    std::atomic<bool> alive{true};

    ~KernelRuntimeBox() {
        Shutdown();
    }

    void Shutdown() {
        alive.store(false, std::memory_order_release);
        if (runtime) {
            cohavora_kernel_shutdown(runtime);
            runtime = nullptr;
        }
        std::lock_guard<std::mutex> lock(tsfn_mutex);
        ReleaseTsfn(verify_tsfn);
    }
};

void CallTlsVerifyJs(napi_env env, napi_value js_cb, void*, void* data) {
    auto req = *static_cast<std::shared_ptr<TlsVerifyRequest>*>(data);
    delete static_cast<std::shared_ptr<TlsVerifyRequest>*>(data);
    if (!env || !js_cb || !req) {
        if (req) {
            std::lock_guard<std::mutex> lock(req->mutex);
            req->verdict = 0;
            req->done = true;
            req->cv.notify_all();
        }
        return;
    }

    napi_value chain_arr = nullptr;
    napi_create_array_with_length(env, req->certs.size(), &chain_arr);
    for (size_t i = 0; i < req->certs.size(); ++i) {
        napi_set_element(env, chain_arr, static_cast<uint32_t>(i),
                         MakeUint8Array(env, req->certs[i].data(), req->certs[i].size()));
    }
    napi_value argv[2] = {MakeString(env, req->hostname.c_str()), chain_arr};
    napi_value ret = CallSafe(env, js_cb, 2, argv);
    bool trusted = false;
    if (ret) {
        GetBool(env, ret, &trusted);
    }
    {
        std::lock_guard<std::mutex> lock(req->mutex);
        req->verdict = trusted ? 1 : 0;
        req->done = true;
    }
    req->cv.notify_all();
}

int32_t HostTlsVerifyCallback(const char* hostname,
                              const uint8_t* const* cert_ders,
                              const size_t* cert_lens,
                              size_t cert_count,
                              void* user_data) {
    if (IsJsMainThread() || IsEnvDestroying()) {
        return 0;
    }
    auto* box = static_cast<KernelRuntimeBox*>(user_data);
    if (!box || !box->alive.load(std::memory_order_acquire)) return 0;

    napi_threadsafe_function tsfn = nullptr;
    {
        std::lock_guard<std::mutex> lock(box->tsfn_mutex);
        tsfn = box->verify_tsfn;
        if (tsfn && napi_acquire_threadsafe_function(tsfn) != napi_ok) {
            tsfn = nullptr;
        }
    }
    if (!tsfn) return 0;

    auto req = std::make_shared<TlsVerifyRequest>();
    req->hostname = hostname ? hostname : "";
    req->certs.reserve(cert_count);
    for (size_t i = 0; i < cert_count; ++i) {
        if (cert_ders && cert_ders[i] && cert_lens && cert_lens[i] > 0) {
            req->certs.emplace_back(cert_ders[i], cert_ders[i] + cert_lens[i]);
        }
    }

    auto* holder = new std::shared_ptr<TlsVerifyRequest>(req);
    if (napi_call_threadsafe_function(tsfn, holder, napi_tsfn_nonblocking) != napi_ok) {
        delete holder;
        napi_release_threadsafe_function(tsfn, napi_tsfn_release);
        return 0;
    }
    napi_release_threadsafe_function(tsfn, napi_tsfn_release);

    std::unique_lock<std::mutex> lock(req->mutex);
    if (!req->cv.wait_for(lock, std::chrono::seconds(10), [&req] { return req->done; })) {
        return 0;
    }
    return req->verdict;
}

// -------------------------------------------------------------------------
// Room Wrapper + Callback Dispatchers
// -------------------------------------------------------------------------
struct PendingCompletionRegistry;

struct PendingCompletionItem {
    std::atomic<bool> completed{false};
    std::shared_ptr<PendingCompletionRegistry> registry;
    virtual ~PendingCompletionItem() = default;
    virtual void OnRoomDrained() = 0;
};

struct PendingCompletionRegistry {
    std::mutex mutex;
    std::unordered_set<PendingCompletionItem*> active;
};

void RegisterPendingCompletion(const std::shared_ptr<PendingCompletionRegistry>& registry,
                               PendingCompletionItem* item) {
    if (!registry || !item) return;
    {
        std::lock_guard<std::mutex> lock(registry->mutex);
        item->registry = registry;
        registry->active.insert(item);
    }
    livekit::ohos::render_probe::pending_completions.fetch_add(1, std::memory_order_relaxed);
}

bool ClaimPendingCompletion(PendingCompletionItem* item) {
    if (!item) return false;
    if (item->completed.exchange(true, std::memory_order_acq_rel)) {
        return false;
    }
    if (const auto& reg = item->registry) {
        bool erased = false;
        {
            std::lock_guard<std::mutex> lock(reg->mutex);
            erased = reg->active.erase(item) > 0;
        }
        if (erased) {
            livekit::ohos::render_probe::pending_completions.fetch_sub(1, std::memory_order_relaxed);
        }
    }
    return true;
}

void DrainPendingCompletions(const std::shared_ptr<PendingCompletionRegistry>& registry) {
    if (!registry) return;
    std::vector<PendingCompletionItem*> claimed;
    size_t erased_count = 0;
    {
        std::lock_guard<std::mutex> lock(registry->mutex);
        erased_count = registry->active.size();
        claimed.reserve(erased_count);
        for (PendingCompletionItem* item : registry->active) {
            if (item && !item->completed.exchange(true, std::memory_order_acq_rel)) {
                claimed.push_back(item);
            }
        }
        registry->active.clear();
    }
    if (erased_count > 0) {
        livekit::ohos::render_probe::pending_completions.fetch_sub(
            static_cast<int64_t>(erased_count), std::memory_order_relaxed);
    }
    for (PendingCompletionItem* item : claimed) {
        item->OnRoomDrained();
    }
}

void DrainPendingCompletionsCallback(void* context) {
    std::unique_ptr<std::shared_ptr<PendingCompletionRegistry>> holder(
        static_cast<std::shared_ptr<PendingCompletionRegistry>*>(context));
    if (holder && *holder) {
        DrainPendingCompletions(*holder);
    }
    cohavora::platform::TrimProcessHeap();
}

struct CompletionPayload {
    int32_t status = 0;
    std::string sid;
    std::string detail;
    cohavora_local_data_track* data_track = nullptr;
};

struct CompletionContext final : PendingCompletionItem {
    napi_threadsafe_function tsfn = nullptr;
    bool is_track_publish = false;
    bool is_data_track = false;

    void OnRoomDrained() override {
        if (!IsEnvDestroying() && tsfn) {
            auto payload = std::make_unique<CompletionPayload>();
            payload->status = COHAVORA_STATUS_INVALID_STATE;
            payload->detail = "room destroyed before operation completed";
            if (DispatchTsfn(tsfn, std::move(payload))) {
                return;
            }
        }
        ReleaseTsfn(tsfn);
        delete this;
    }
};

void CallCompletionJs(napi_env env, napi_value js_cb, void* ctx, void* data) {
    std::unique_ptr<CompletionPayload> payload(static_cast<CompletionPayload*>(data));
    auto* meta = static_cast<CompletionContext*>(ctx);
    if (env && js_cb && payload && !IsEnvDestroying(env)) {
        if (meta && meta->is_data_track) {
            napi_value dt_val = MakeNull(env);
            if (payload->data_track) {
                napi_value wrapped = WrapHandle(
                    env,
                    HandleMagic::kDataTrack,
                    payload->data_track,
                    [](void* p) {
                        cohavora_data_track_destroy(static_cast<cohavora_local_data_track*>(p));
                    });
                if (wrapped) {
                    dt_val = wrapped;
                    payload->data_track = nullptr;
                } else {
                    cohavora_data_track_destroy(payload->data_track);
                    payload->data_track = nullptr;
                }
            }
            napi_value argv[3] = {
                MakeInt32(env, payload->status),
                dt_val,
                MakeString(env, payload->detail.c_str()),
            };
            CallSafe(env, js_cb, 3, argv);
        } else if (meta && meta->is_track_publish) {
            napi_value argv[3] = {
                MakeInt32(env, payload->status),
                MakeString(env, payload->sid.c_str()),
                MakeString(env, payload->detail.c_str()),
            };
            CallSafe(env, js_cb, 3, argv);
        } else {
            napi_value argv[2] = {
                MakeInt32(env, payload->status),
                MakeString(env, payload->detail.c_str()),
            };
            CallSafe(env, js_cb, 2, argv);
        }
    } else if (payload && payload->data_track) {
        cohavora_data_track_destroy(payload->data_track);
        payload->data_track = nullptr;
    }
    if (meta) {
        ReleaseTsfn(meta->tsfn);
        delete meta;
    }
}

void OnCompletionStatic(cohavora_status status, const char* safe_detail, void* user_data) {
    auto* ctx = static_cast<CompletionContext*>(user_data);
    if (!ClaimPendingCompletion(ctx)) return;
    auto payload = std::make_unique<CompletionPayload>();
    payload->status = status;
    payload->detail = safe_detail ? safe_detail : "";
    if (!DispatchTsfn(ctx->tsfn, std::move(payload))) {
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
}

void OnTrackPublishStatic(cohavora_status status,
                          const char* track_sid,
                          const char* safe_detail,
                          void* user_data) {
    COHAVORA_OHOS_LOGI(
        "OnTrackPublishStatic: status=%{public}d sid=%{public}s detail=%{public}s",
        static_cast<int>(status),
        track_sid ? track_sid : "",
        safe_detail ? safe_detail : "");
    auto* ctx = static_cast<CompletionContext*>(user_data);
    if (!ClaimPendingCompletion(ctx)) return;
    auto payload = std::make_unique<CompletionPayload>();
    payload->status = status;
    payload->sid = track_sid ? track_sid : "";
    payload->detail = safe_detail ? safe_detail : "";
    if (!DispatchTsfn(ctx->tsfn, std::move(payload))) {
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
}

void OnDataTrackPublishStatic(cohavora_status status,
                              cohavora_local_data_track* track,
                              const char* safe_detail,
                              void* user_data) {
    auto* ctx = static_cast<CompletionContext*>(user_data);
    if (!ClaimPendingCompletion(ctx)) {
        if (track) cohavora_data_track_destroy(track);
        return;
    }
    auto payload = std::make_unique<CompletionPayload>();
    payload->status = status;
    payload->data_track = track;
    payload->detail = safe_detail ? safe_detail : "";
    if (!DispatchTsfn(ctx->tsfn, std::move(payload))) {
        if (track) cohavora_data_track_destroy(track);
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
}

constexpr size_t kDefaultRemoteDataTrackMaxQueuedFrames = 64u;
constexpr size_t kMinRemoteDataTrackMaxQueuedFrames = 1u;
constexpr size_t kMaxRemoteDataTrackMaxQueuedFrames = 1024u;
constexpr size_t kRemoteDataTrackDrainBatchSize = 32u;

struct RemoteDataTrackSource {
    std::string participant_identity;
    std::string participant_sid;
    std::string track_sid;
    uint64_t subscription_id = 0;
};

struct RemoteDataTrackFramePayload : RemoteDataTrackSource {
    std::vector<uint8_t> bytes;
    bool has_timestamp = false;
    uint64_t user_timestamp = 0;
};

struct RemoteDataTrackStreamBox;

struct RemoteDataTrackClosedPayload : RemoteDataTrackSource {
    std::weak_ptr<RemoteDataTrackStreamBox> stream_box;
    int32_t status = 0;
    std::string raw_detail;
};

using OwnedDataStream = std::unique_ptr<cohavora_remote_data_track_stream,
                                        decltype(&cohavora_remote_data_track_destroy)>;

struct RemoteDataTrackStreamBox : std::enable_shared_from_this<RemoteDataTrackStreamBox> {
    // Never hold the callback queue mutex while native Close drains callbacks.
    std::mutex stream_mu;
    OwnedDataStream stream{nullptr, &cohavora_remote_data_track_destroy};
    size_t max_queued_frames = kDefaultRemoteDataTrackMaxQueuedFrames;
    std::mutex mu;
    std::deque<RemoteDataTrackFramePayload> frame_queue;
    std::unique_ptr<RemoteDataTrackClosedPayload> pending_close;
    bool handed_off = false;
    bool drain_scheduled = false;
    napi_threadsafe_function on_frame_tsfn = nullptr;
    napi_threadsafe_function on_closed_tsfn = nullptr;
    std::atomic<uint64_t> dropped_frames{0};
    std::shared_ptr<std::atomic<uint64_t>> room_dropped_frames;
    std::atomic<bool> alive{true};
    std::atomic<bool> destroyed{false};

    explicit RemoteDataTrackStreamBox(
        size_t max_frames = kDefaultRemoteDataTrackMaxQueuedFrames,
        std::shared_ptr<std::atomic<uint64_t>> room_drops = nullptr)
        : max_queued_frames(max_frames > 0 ? max_frames : kDefaultRemoteDataTrackMaxQueuedFrames),
          room_dropped_frames(std::move(room_drops)) {}

    bool Adopt(OwnedDataStream& incoming) {
        std::lock_guard lock(stream_mu);
        if (!alive.load(std::memory_order_acquire) || destroyed.load(std::memory_order_acquire)) return false;
        stream = std::move(incoming);
        return true;
    }

    // Recovery can rebind this handle while a JS batch is queued. Read the
    // ID last, and let EOS pass for its own subscription even after it ended.
    uint64_t SubscriptionId(bool require_current) {
        std::lock_guard lock(stream_mu);
        if (!stream || !alive.load(std::memory_order_acquire)) return 0;
        if (require_current && !cohavora_remote_data_track_is_current_v1(stream.get())) return 0;
        return cohavora_remote_data_track_subscription_id_v1(stream.get());
    }

    void Close() {
        if (!alive.exchange(false, std::memory_order_acq_rel)) return;
        {
            std::lock_guard lock(stream_mu);
            if (stream) cohavora_remote_data_track_close(stream.get());
        }
        std::lock_guard<std::mutex> lock(mu);
        decltype(frame_queue){}.swap(frame_queue);
        pending_close.reset();
    }

    void Destroy() {
        if (destroyed.exchange(true, std::memory_order_acq_rel)) return;
        alive.store(false, std::memory_order_release);
        OwnedDataStream detached{nullptr, &cohavora_remote_data_track_destroy};
        {
            std::lock_guard lock(stream_mu);
            detached = std::move(stream);
        }
        detached.reset();
        napi_threadsafe_function frame_tsfn = nullptr;
        napi_threadsafe_function closed_tsfn = nullptr;
        {
            std::lock_guard<std::mutex> lock(mu);
            decltype(frame_queue){}.swap(frame_queue);
            pending_close.reset();
            frame_tsfn = on_frame_tsfn;
            on_frame_tsfn = nullptr;
            closed_tsfn = on_closed_tsfn;
            on_closed_tsfn = nullptr;
        }
        ReleaseTsfn(frame_tsfn);
        ReleaseTsfn(closed_tsfn);
    }

    ~RemoteDataTrackStreamBox() {
        Destroy();
    }
};

using RemoteDataTrackStreamHandleHolder = std::shared_ptr<RemoteDataTrackStreamBox>;

void CleanupRemoteDataTrackStreamBox(void* raw) {
    auto* holder = static_cast<RemoteDataTrackStreamHandleHolder*>(raw);
    if (!holder) return;
    if (*holder) {
        (*holder)->Destroy();
    }
    delete holder;
}

std::shared_ptr<RemoteDataTrackStreamBox> UnwrapRemoteDataTrackStreamBox(
    napi_env env, napi_value val) {
    auto* holder = UnwrapHandle<RemoteDataTrackStreamHandleHolder>(
        env, val, HandleMagic::kRemoteDataTrackStream);
    return holder ? *holder : nullptr;
}

std::string FormatRemoteDataTrackClosedDetail(const char* safe_detail, uint64_t dropped_frames) {
    std::string detail = safe_detail ? safe_detail : "";
    if (dropped_frames == 0) {
        return detail;
    }
    const std::string suffix = "(dropped_frames=" + std::to_string(dropped_frames) + ")";
    if (detail.empty()) {
        return suffix;
    }
    detail.push_back(' ');
    detail.append(suffix);
    return detail;
}

void ScheduleDataFrames(const RemoteDataTrackStreamHandleHolder& box) {
    napi_threadsafe_function tsfn = nullptr;
    {
        std::lock_guard lock(box->mu);
        if (!box->handed_off || box->drain_scheduled || box->frame_queue.empty() ||
            !box->alive.load(std::memory_order_acquire) || !box->on_frame_tsfn) return;
        if (napi_acquire_threadsafe_function(box->on_frame_tsfn) != napi_ok) {
            box->frame_queue.clear();
            return;
        }
        tsfn = box->on_frame_tsfn;
        box->drain_scheduled = true;
    }
    std::unique_ptr<RemoteDataTrackStreamHandleHolder> holder(
        new (std::nothrow) RemoteDataTrackStreamHandleHolder(box));
    const bool dispatched = holder && DispatchTsfn(tsfn, std::move(holder));
    napi_release_threadsafe_function(tsfn, napi_tsfn_release);
    if (!dispatched) {
        std::lock_guard lock(box->mu);
        box->frame_queue.clear();
        box->drain_scheduled = false;
    }
}

void DispatchDataClosed(const RemoteDataTrackStreamHandleHolder& box,
                        std::unique_ptr<RemoteDataTrackClosedPayload> payload) {
    napi_threadsafe_function tsfn = nullptr;
    {
        std::lock_guard lock(box->mu);
        if (!box->alive.load(std::memory_order_acquire) || !box->on_closed_tsfn) return;
        if (!box->handed_off) {
            box->pending_close = std::move(payload);
            return;
        }
        tsfn = box->on_closed_tsfn;
        if (napi_acquire_threadsafe_function(tsfn) != napi_ok) return;
    }
    DispatchTsfn(tsfn, std::move(payload));
    napi_release_threadsafe_function(tsfn, napi_tsfn_release);
}

napi_value MakeSubscriptionId(napi_env env, uint64_t id) {
    napi_value value = nullptr;
    return napi_create_bigint_uint64(env, id, &value) == napi_ok ? value : nullptr;
}

struct RemoteDataTrackSubscribePayload {
    int32_t status = 0;
    std::string detail;
    std::shared_ptr<RemoteDataTrackStreamBox> stream_box;

    ~RemoteDataTrackSubscribePayload() {
        if (stream_box) {
            stream_box->Destroy();
            stream_box.reset();
        }
    }
};

struct RemoteDataTrackSubscribeContext final : PendingCompletionItem {
    napi_threadsafe_function tsfn = nullptr;
    std::shared_ptr<RemoteDataTrackStreamBox> stream_box;

    void OnRoomDrained() override {
        if (stream_box) {
            stream_box->Destroy();
            stream_box.reset();
        }
        if (!IsEnvDestroying() && tsfn) {
            auto payload = std::make_unique<RemoteDataTrackSubscribePayload>();
            payload->status = COHAVORA_STATUS_INVALID_STATE;
            payload->detail = "room destroyed before data track subscribe completed";
            if (DispatchTsfn(tsfn, std::move(payload))) {
                return;
            }
        }
        ReleaseTsfn(tsfn);
        delete this;
    }
};

void CallRemoteDataTrackSubscribeJs(napi_env env, napi_value js_cb, void* ctx, void* data) {
    std::unique_ptr<RemoteDataTrackSubscribePayload> p(
        static_cast<RemoteDataTrackSubscribePayload*>(data));
    auto* meta = static_cast<RemoteDataTrackSubscribeContext*>(ctx);
    if (env && js_cb && p && !IsEnvDestroying(env)) {
        napi_value handle_val = MakeNull(env);
        RemoteDataTrackStreamHandleHolder delivered;
        if (p->status == COHAVORA_STATUS_OK && p->stream_box && p->stream_box->SubscriptionId(false)) {
            auto* holder = new (std::nothrow) RemoteDataTrackStreamHandleHolder(p->stream_box);
            if (holder) {
                napi_value wrapped = WrapHandle(
                    env, HandleMagic::kRemoteDataTrackStream, holder,
                    &CleanupRemoteDataTrackStreamBox);
                if (wrapped != nullptr) {
                    handle_val = wrapped;
                    delivered = std::move(p->stream_box);
                } else {
                    delete holder;
                }
            }
        }
        if (p->status == COHAVORA_STATUS_OK && !delivered) {
            p->status = COHAVORA_STATUS_CANCELLED;
            p->detail = "data track subscription unavailable";
        }
        napi_value argv[3] = {
            MakeInt32(env, p->status),
            handle_val,
            MakeString(env, p->detail.c_str()),
        };
        CallSafe(env, js_cb, 3, argv);
        if (delivered) {
            std::unique_ptr<RemoteDataTrackClosedPayload> pending;
            {
                std::lock_guard lock(delivered->mu);
                delivered->handed_off = true;
                pending = std::move(delivered->pending_close);
            }
            ScheduleDataFrames(delivered);
            if (pending) DispatchDataClosed(delivered, std::move(pending));
        }
    }
    if (p && p->stream_box) {
        p->stream_box->Destroy();
        p->stream_box.reset();
    }
    if (meta) {
        ReleaseTsfn(meta->tsfn);
        delete meta;
    }
}

void OnRemoteDataTrackSubscribeStatic(cohavora_status status,
                                      cohavora_remote_data_track_stream* stream,
                                      const char* safe_detail,
                                      void* user_data) {
    auto* ctx = static_cast<RemoteDataTrackSubscribeContext*>(user_data);
    OwnedDataStream incoming(stream, &cohavora_remote_data_track_destroy);
    if (!ClaimPendingCompletion(ctx)) return;
    auto payload = std::make_unique<RemoteDataTrackSubscribePayload>();
    payload->status = status;
    payload->detail = safe_detail ? safe_detail : "";
    if (status == COHAVORA_STATUS_OK && incoming && ctx->stream_box && ctx->stream_box->Adopt(incoming)) {
        payload->stream_box = std::move(ctx->stream_box);
    } else {
        incoming.reset();
        if (ctx->stream_box) {
            ctx->stream_box->Destroy();
            ctx->stream_box.reset();
        }
    }
    if (!DispatchTsfn(ctx->tsfn, std::move(payload))) {
        if (ctx->stream_box) {
            ctx->stream_box->Destroy();
            ctx->stream_box.reset();
        }
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
}

void CallRemoteDataTrackFrameJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<RemoteDataTrackStreamHandleHolder> holder(
        static_cast<RemoteDataTrackStreamHandleHolder*>(data));
    if (!holder || !*holder) return;
    std::shared_ptr<RemoteDataTrackStreamBox> box = std::move(*holder);

    if (!env || !js_cb || IsEnvDestroying(env) || !box->alive.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> lock(box->mu);
        decltype(box->frame_queue){}.swap(box->frame_queue);
        box->drain_scheduled = false;
        return;
    }

    std::vector<RemoteDataTrackFramePayload> batch;
    {
        std::lock_guard<std::mutex> lock(box->mu);
        if (!box->alive.load(std::memory_order_acquire) || box->frame_queue.empty()) {
            if (!box->alive.load(std::memory_order_acquire)) {
                decltype(box->frame_queue){}.swap(box->frame_queue);
            }
            box->drain_scheduled = false;
            return;
        }
        const size_t take = std::min(box->frame_queue.size(), kRemoteDataTrackDrainBatchSize);
        batch.reserve(take);
        for (size_t i = 0; i < take; ++i) {
            batch.push_back(std::move(box->frame_queue.front()));
            box->frame_queue.pop_front();
        }
    }

    for (const auto& frame : batch) {
        if (!box->alive.load(std::memory_order_acquire) || IsEnvDestroying(env)) {
            break;
        }
        if (frame.subscription_id != box->SubscriptionId(true)) continue;
        napi_handle_scope scope = nullptr;
        const bool has_scope = (napi_open_handle_scope(env, &scope) == napi_ok && scope != nullptr);
        napi_value argv[7] = {
            MakeString(env, frame.participant_identity.c_str()),
            MakeString(env, frame.track_sid.c_str()),
            MakeUint8Array(env, frame.bytes.data(), frame.bytes.size()),
            MakeBool(env, frame.has_timestamp),
            MakeUint64Number(env, frame.user_timestamp),
            MakeStringView(env, frame.participant_sid),
            MakeSubscriptionId(env, frame.subscription_id),
        };
        if (argv[6]) CallSafe(env, js_cb, 7, argv);
        if (has_scope) {
            napi_close_handle_scope(env, scope);
        }
    }

    {
        std::lock_guard lock(box->mu);
        box->drain_scheduled = false;
        if (IsEnvDestroying(env)) box->frame_queue.clear();
    }
    ScheduleDataFrames(box);
}

void CallRemoteDataTrackClosedJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<RemoteDataTrackClosedPayload> p(
        static_cast<RemoteDataTrackClosedPayload*>(data));
    if (!env || !js_cb || !p || IsEnvDestroying(env)) return;
    auto box = p->stream_box.lock();
    if (!box || p->subscription_id != box->SubscriptionId(false)) return;
    const uint64_t latest_dropped = box->dropped_frames.load(std::memory_order_acquire);
    const std::string detail = FormatRemoteDataTrackClosedDetail(p->raw_detail.c_str(), latest_dropped);
    napi_value argv[6] = {
        MakeString(env, p->track_sid.c_str()),
        MakeInt32(env, p->status),
        MakeString(env, detail.c_str()),
        MakeStringView(env, p->participant_identity),
        MakeStringView(env, p->participant_sid),
        MakeSubscriptionId(env, p->subscription_id),
    };
    if (argv[5]) CallSafe(env, js_cb, 6, argv);
}

void OnRemoteDataTrackFrameStatic(const char* pid,
                                  const char* participant_sid,
                                  const char* sid,
                                  uint64_t subscription_id,
                                  const uint8_t* bytes,
                                  size_t len,
                                  uint8_t has_timestamp,
                                  uint64_t user_timestamp,
                                  void* user_data) {
    try {
        auto* box = static_cast<RemoteDataTrackStreamBox*>(user_data);
        if (!box || !box->alive.load(std::memory_order_acquire)) return;
        std::shared_ptr<RemoteDataTrackStreamBox> self = box->weak_from_this().lock();
        if (!self) return;

        RemoteDataTrackFramePayload frame;
        if (!pid || !*pid || !participant_sid || !*participant_sid || !sid || !*sid || !subscription_id) return;
        frame.participant_sid = participant_sid;
        frame.subscription_id = subscription_id;
        frame.participant_identity = pid ? pid : "";
        frame.track_sid = sid ? sid : "";
        if (bytes && len > 0) {
            frame.bytes.assign(bytes, bytes + len);
        }
        frame.has_timestamp = (has_timestamp != 0);
        frame.user_timestamp = user_timestamp;

        {
            std::lock_guard<std::mutex> lock(box->mu);
            if (!box->alive.load(std::memory_order_acquire) || !box->on_frame_tsfn) {
                return;
            }
            while (box->frame_queue.size() >= box->max_queued_frames) {
                box->frame_queue.pop_front();
                box->dropped_frames.fetch_add(1, std::memory_order_relaxed);
                if (box->room_dropped_frames) {
                    box->room_dropped_frames->fetch_add(1, std::memory_order_relaxed);
                }
            }
            box->frame_queue.push_back(std::move(frame));
            if (box->drain_scheduled || !box->handed_off) return;
        }
        ScheduleDataFrames(self);
    } catch (...) {
    }
}

void OnRemoteDataTrackClosedStatic(const char* pid, const char* participant_sid,
                                   const char* sid, uint64_t subscription_id,
                                   cohavora_status status, const char* safe_detail, void* user_data) {
    try {
        auto* box = static_cast<RemoteDataTrackStreamBox*>(user_data);
        if (!box || !subscription_id || !box->alive.load(std::memory_order_acquire)) return;
        auto self = box->weak_from_this().lock();
        if (!self) return;
        auto payload = std::make_unique<RemoteDataTrackClosedPayload>();
        payload->stream_box = self;
        payload->participant_identity = pid ? pid : "";
        payload->participant_sid = participant_sid ? participant_sid : "";
        payload->track_sid = sid ? sid : "";
        payload->subscription_id = subscription_id;
        payload->status = static_cast<int32_t>(status);
        payload->raw_detail = safe_detail ? safe_detail : "";
        DispatchDataClosed(self, std::move(payload));
    } catch (...) {
    }
}

struct RpcResponsePayload {
    int32_t status = 0;
    int32_t rpc_error_code = 0;
    std::string payload;
    std::string detail;
    std::string error_data;
};

struct RpcResponseContext final : PendingCompletionItem {
    napi_threadsafe_function tsfn = nullptr;

    void OnRoomDrained() override {
        if (!IsEnvDestroying() && tsfn) {
            auto payload = std::make_unique<RpcResponsePayload>();
            payload->status = COHAVORA_STATUS_INVALID_STATE;
            payload->rpc_error_code = 0;
            payload->detail = "room destroyed before rpc completed";
            if (DispatchTsfn(tsfn, std::move(payload))) {
                return;
            }
        }
        ReleaseTsfn(tsfn);
        delete this;
    }
};

void CallRpcResponseJs(napi_env env, napi_value js_cb, void* ctx, void* data) {
    std::unique_ptr<RpcResponsePayload> payload(static_cast<RpcResponsePayload*>(data));
    auto* meta = static_cast<RpcResponseContext*>(ctx);
    if (env && js_cb && payload && !IsEnvDestroying(env)) {
        napi_value argv[5] = {
            MakeInt32(env, payload->status),
            MakeInt32(env, payload->rpc_error_code),
            MakeStringView(env, payload->payload),
            MakeString(env, payload->detail.c_str()),
            MakeStringView(env, payload->error_data),
        };
        CallSafe(env, js_cb, 5, argv);
    }
    if (meta) {
        ReleaseTsfn(meta->tsfn);
        delete meta;
    }
}

void OnRpcResponseStatic(cohavora_status status,
                         int32_t rpc_error_code,
                         const char* payload_bytes,
                         size_t payload_len,
                         const char* safe_detail,
                         const char* err_data_bytes,
                         size_t err_data_len,
                         void* user_data) {
    auto* ctx = static_cast<RpcResponseContext*>(user_data);
    if (!ClaimPendingCompletion(ctx)) return;
    auto payload = std::make_unique<RpcResponsePayload>();
    payload->status = status;
    payload->rpc_error_code = rpc_error_code;
    if (payload_bytes && payload_len > 0) {
        payload->payload.assign(payload_bytes, payload_len);
    }
    payload->detail = safe_detail ? safe_detail : "";
    if (err_data_bytes && err_data_len > 0) {
        payload->error_data.assign(err_data_bytes, err_data_len);
    }
    if (!DispatchTsfn(ctx->tsfn, std::move(payload))) {
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
}

struct RoomBox {
    // Changed only on the JS thread. A queued stats request keeps native callback userdata alive.
    unsigned references = 1;
    void ReleaseReference();
    void Retire() {
        destroyed.store(true, std::memory_order_release);
        ReleaseReference();
    }
    cohavora_room* room = nullptr;
    std::atomic<bool> destroyed{false};
    bool js_resources_released = false;

    std::mutex cb_mutex;
    // Room connection callbacks
    napi_threadsafe_function on_conn_state = nullptr;
    napi_threadsafe_function on_connected = nullptr;
    napi_threadsafe_function on_disconnected = nullptr;
    napi_threadsafe_function on_reconnecting = nullptr;
    napi_threadsafe_function on_reconnected = nullptr;
    napi_threadsafe_function on_error = nullptr;

    // Media callbacks
    napi_threadsafe_function on_remote_track_sub = nullptr;
    napi_threadsafe_function on_remote_track_unsub = nullptr;
    napi_threadsafe_function on_remote_video = nullptr;
    napi_threadsafe_function on_remote_audio = nullptr;
    napi_threadsafe_function on_remote_voice_activity = nullptr;
    std::atomic<bool> deliver_video_to_js{false};

    // Data / text / transcription / DTMF callbacks
    napi_threadsafe_function on_data_received = nullptr;
    napi_threadsafe_function on_data_track_pub = nullptr;
    napi_threadsafe_function on_data_track_unpub = nullptr;
    napi_threadsafe_function on_text_stream = nullptr;
    napi_threadsafe_function on_transcription = nullptr;
    napi_threadsafe_function on_sip_dtmf = nullptr;

    // Remote media plan callbacks
    napi_threadsafe_function on_plan_applied = nullptr;
    napi_threadsafe_function on_catalog_changed = nullptr;

    // Whiteboard callbacks
    napi_threadsafe_function on_wb_projection = nullptr;
    napi_threadsafe_function on_wb_rejected = nullptr;

    // E2EE callbacks
    napi_threadsafe_function on_e2ee_state = nullptr;

    // Registered RPC handlers
    std::mutex rpc_mutex;
    std::vector<std::shared_ptr<struct RpcMethodSlot>> rpc_slots;

    // Subscribed remote DataTrack streams & room-level bounded queue drop counter
    std::shared_ptr<std::atomic<uint64_t>> remote_data_track_dropped_frames =
        std::make_shared<std::atomic<uint64_t>>(0);
    std::mutex dt_streams_mutex;
    std::vector<std::weak_ptr<RemoteDataTrackStreamBox>> data_track_streams;

    std::shared_ptr<PendingCompletionRegistry> pending_completions =
        std::make_shared<PendingCompletionRegistry>();

    ~RoomBox() {
        DestroyJsResources();
        FinalizeNativeTeardown();
    }

    void ReleaseRoomCallbacks() {
        ReleaseTsfn(on_conn_state);
        ReleaseTsfn(on_connected);
        ReleaseTsfn(on_disconnected);
        ReleaseTsfn(on_reconnecting);
        ReleaseTsfn(on_reconnected);
        ReleaseTsfn(on_error);
    }

    void ReleaseMediaCallbacks() {
        deliver_video_to_js.store(false, std::memory_order_release);
        ReleaseTsfn(on_remote_track_sub);
        ReleaseTsfn(on_remote_track_unsub);
        ReleaseTsfn(on_remote_video);
        ReleaseTsfn(on_remote_audio);
        ReleaseTsfn(on_remote_voice_activity);
    }

    void ReleaseDataCallbacks() {
        ReleaseTsfn(on_data_received);
        ReleaseTsfn(on_data_track_pub);
        ReleaseTsfn(on_data_track_unpub);
        ReleaseTsfn(on_text_stream);
        ReleaseTsfn(on_transcription);
        ReleaseTsfn(on_sip_dtmf);
    }

    void ReleaseRemotePlanCallbacks() {
        ReleaseTsfn(on_plan_applied);
        ReleaseTsfn(on_catalog_changed);
    }

    void ReleaseWhiteboardCallbacks() {
        ReleaseTsfn(on_wb_projection);
        ReleaseTsfn(on_wb_rejected);
    }

    void ReleaseE2eeCallbacks() {
        ReleaseTsfn(on_e2ee_state);
    }

    void DestroyJsResources();
    void FinalizeNativeTeardown();
};

class RoomTeardownWorker {
public:
    static RoomTeardownWorker& Instance() {
        static auto* instance = new RoomTeardownWorker();
        return *instance;
    }

    void Enqueue(std::unique_ptr<RoomBox> box) {
        if (!box) return;
        {
            std::lock_guard<std::mutex> lock(mu_);
            queue_.push_back(std::move(box));
            if (!started_) {
                started_ = true;
                std::thread([this]() { Run(); }).detach();
            }
        }
        cv_.notify_one();
    }

private:
    void Run() {
        for (;;) {
            std::unique_ptr<RoomBox> box;
            {
                std::unique_lock<std::mutex> lock(mu_);
                cv_.wait(lock, [this]() { return !queue_.empty(); });
                box = std::move(queue_.front());
                queue_.pop_front();
            }
            if (box) {
                box->FinalizeNativeTeardown();
                box.reset();
            }
        }
    }

    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<std::unique_ptr<RoomBox>> queue_;
    bool started_ = false;
};

void RoomBox::ReleaseReference() {
    if (--references == 0) {
        DestroyJsResources();
        RoomTeardownWorker::Instance().Enqueue(std::unique_ptr<RoomBox>(this));
    }
}

struct RpcMethodSlot {
    uint64_t id = 0;
    std::string method;
    std::mutex tsfn_mutex;
    napi_threadsafe_function tsfn = nullptr;
    std::atomic<bool> active{true};
    ~RpcMethodSlot() {
        active.store(false, std::memory_order_release);
        std::lock_guard<std::mutex> lock(tsfn_mutex);
        ReleaseTsfn(tsfn);
    }
};

std::mutex g_rpc_slots_mutex;
std::atomic<uint64_t> g_next_rpc_slot_id{1};
std::unordered_map<uint64_t, std::shared_ptr<RpcMethodSlot>> g_rpc_slots;

void RoomBox::DestroyJsResources() {
    destroyed.store(true, std::memory_order_release);
    if (js_resources_released) return;
    js_resources_released = true;
    if (room) {
        livekit::ohos::OhosXComponentRendererRegistry::Instance().UnbindAllForRoom(room);
        CleanupDanmakuPollForRoom(room);
    }
    {
        std::lock_guard<std::mutex> lock(cb_mutex);
        ReleaseRoomCallbacks();
        ReleaseMediaCallbacks();
        ReleaseDataCallbacks();
        ReleaseRemotePlanCallbacks();
        ReleaseWhiteboardCallbacks();
        ReleaseE2eeCallbacks();
    }
    std::vector<std::shared_ptr<RpcMethodSlot>> removed_rpc_slots;
    {
        std::lock_guard<std::mutex> lock(rpc_mutex);
        removed_rpc_slots.swap(rpc_slots);
    }
    if (!removed_rpc_slots.empty()) {
        std::lock_guard<std::mutex> map_lock(g_rpc_slots_mutex);
        for (const auto& s : removed_rpc_slots) {
            if (s) {
                s->active.store(false, std::memory_order_release);
                g_rpc_slots.erase(s->id);
            }
        }
    }
    removed_rpc_slots.clear();
    std::vector<std::shared_ptr<RemoteDataTrackStreamBox>> active_dt_streams;
    {
        std::lock_guard<std::mutex> lock(dt_streams_mutex);
        active_dt_streams.reserve(data_track_streams.size());
        for (const auto& weak_stream : data_track_streams) {
            if (auto stream_box = weak_stream.lock()) {
                active_dt_streams.push_back(std::move(stream_box));
            }
        }
        decltype(data_track_streams){}.swap(data_track_streams);
    }
    for (auto& stream_box : active_dt_streams) {
        stream_box->Destroy();
    }
}

void RoomBox::FinalizeNativeTeardown() {
    cohavora_room* target_room = room;
    if (target_room) {
        auto* drain_holder = new (std::nothrow) std::shared_ptr<PendingCompletionRegistry>(pending_completions);
        if (drain_holder) {
            cohavora_room_destroy_with_completion(target_room, &DrainPendingCompletionsCallback, drain_holder);
        } else {
            cohavora_room_destroy(target_room);
            DrainPendingCompletions(pending_completions);
        }
        // Clear only after TeardownRoomState finishes CloseAndDrain() and tears down
        // media_subs so in-flight OnRemoteVideoFrame callbacks never race on room.
        room = nullptr;
    } else if (pending_completions) {
        DrainPendingCompletions(pending_completions);
    }
    pending_completions.reset();
    cohavora::platform::TrimProcessHeap();
}

// Helper to acquire a member TSFN safely and release after dispatch.
template <typename Payload>
void FireTsfn(RoomBox* box, napi_threadsafe_function RoomBox::*member, std::unique_ptr<Payload> payload) {
    if (!box || box->destroyed.load(std::memory_order_acquire)) return;
    napi_threadsafe_function tsfn = nullptr;
    {
        std::lock_guard<std::mutex> lock(box->cb_mutex);
        tsfn = box->*member;
        if (tsfn && napi_acquire_threadsafe_function(tsfn) != napi_ok) {
            tsfn = nullptr;
        }
    }
    if (!tsfn) return;
    DispatchTsfn(tsfn, std::move(payload));
    napi_release_threadsafe_function(tsfn, napi_tsfn_release);
}

using OwnedRemoteFrame = std::unique_ptr<cohavora_video_frame, decltype(&cohavora_video_frame_release)>;

// Generic event payloads
struct SimpleEventPayload {
    int32_t i1 = 0;
    int32_t i2 = 0;
    int64_t ts_ms = 0;
    bool b1 = false;
    bool b2 = false;
    std::string s1;
    std::string s2;
    std::string s3;
    std::string s4;
    std::string s5;
    std::string participant_sid;
    std::vector<uint8_t> bytes;
    std::vector<int16_t> pcm;
    OwnedRemoteFrame frame{nullptr, &cohavora_video_frame_release};
};

void CallSimpleVoidJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (env && js_cb) CallSafe(env, js_cb, 0, nullptr);
}

void CallInt32Js(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (env && js_cb && p) {
        napi_value arg = MakeInt32(env, p->i1);
        CallSafe(env, js_cb, 1, &arg);
    }
}

void CallInt32StringJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (env && js_cb && p) {
        napi_value argv[2] = {MakeInt32(env, p->i1), MakeString(env, p->s1.c_str())};
        CallSafe(env, js_cb, 2, argv);
    }
}

void CallStringJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (env && js_cb && p) {
        napi_value arg = MakeString(env, p->s1.c_str());
        CallSafe(env, js_cb, 1, &arg);
    }
}

void CallTrackSubscribedJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (env && js_cb && p) {
        napi_value argv[5] = {
            MakeString(env, p->s1.c_str()),
            MakeString(env, p->s2.c_str()),
            MakeInt32(env, p->i1),
            MakeInt32(env, p->i2),
            MakeStringView(env, p->participant_sid),
        };
        CallSafe(env, js_cb, 5, argv);
    }
}

void CallTrackUnsubscribedJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (env && js_cb && p) {
        napi_value argv[4] = {
            MakeString(env, p->s1.c_str()),
            MakeString(env, p->s2.c_str()),
            MakeInt32(env, p->i1),
            MakeStringView(env, p->participant_sid),
        };
        CallSafe(env, js_cb, 4, argv);
    }
}

void CallRemoteVideoFrameJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (!env || !js_cb || !p || !p->frame || IsEnvDestroying(env)) return;
    napi_value frame_handle = WrapHandle(
        env, HandleMagic::kVideoFrame, p->frame.get(),
        [](void* f) { cohavora_video_frame_release(static_cast<cohavora_video_frame*>(f)); });
    if (!frame_handle) return;
    p->frame.release();
    napi_value argv[4] = {
        MakeStringView(env, p->s1), MakeStringView(env, p->s2), frame_handle,
        MakeStringView(env, p->participant_sid),
    };
    CallSafe(env, js_cb, 4, argv);
}

void CallRemoteAudioFrameJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (!env || !js_cb || !p) return;
    const size_t bytes_len = p->pcm.size() * sizeof(int16_t);
    void* ab_ptr = nullptr;
    napi_value ab = nullptr;
    if (napi_create_arraybuffer(env, bytes_len, &ab_ptr, &ab) != napi_ok || (bytes_len && !ab_ptr)) return;
    if (bytes_len > 0 && ab_ptr) {
        std::memcpy(ab_ptr, p->pcm.data(), bytes_len);
    }
    napi_value i16_arr = nullptr;
    if (napi_create_typedarray(env, napi_int16_array, p->pcm.size(), ab, 0, &i16_arr) != napi_ok) return;
    napi_value argv[6] = {
        MakeString(env, p->s1.c_str()),
        MakeString(env, p->s2.c_str()),
        i16_arr,
        MakeInt32(env, p->i1),
        MakeInt32(env, p->i2),
        MakeStringView(env, p->participant_sid),
    };
    CallSafe(env, js_cb, 6, argv);
}

void CallRemoteVoiceActivityJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (!env || !js_cb || !p || IsEnvDestroying(env)) return;
    napi_value argv[4] = {
        MakeStringView(env, p->s1), MakeStringView(env, p->s2), MakeBool(env, p->b1),
        MakeStringView(env, p->participant_sid),
    };
    CallSafe(env, js_cb, 4, argv);
}

void CallDataReceivedJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (!env || !js_cb || !p || IsEnvDestroying(env)) return;
    napi_value argv[5] = {
        MakeStringView(env, p->s1),
        MakeStringView(env, p->s2),
        MakeUint8Array(env, p->bytes.data(), p->bytes.size()),
        MakeInt32(env, p->i1),
        MakeStringView(env, p->participant_sid),
    };
    CallSafe(env, js_cb, 5, argv);
}

void CallDataTrackPubJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (!env || !js_cb || !p || IsEnvDestroying(env)) return;
    napi_value argv[5] = {
        MakeString(env, p->s1.c_str()),
        MakeString(env, p->s2.c_str()),
        MakeString(env, p->s3.c_str()),
        MakeBool(env, p->b1),
        MakeStringView(env, p->participant_sid),
    };
    CallSafe(env, js_cb, 5, argv);
}

void CallDataTrackUnpubJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (!env || !js_cb || !p || IsEnvDestroying(env)) return;
    napi_value argv[3] = {
        MakeString(env, p->s1.c_str()), MakeString(env, p->s2.c_str()), MakeStringView(env, p->participant_sid),
    };
    CallSafe(env, js_cb, 3, argv);
}

void CallTextStreamJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (!env || !js_cb || !p) return;
    napi_value argv[5] = {
        MakeString(env, p->s1.c_str()),
        MakeString(env, p->s2.c_str()),
        MakeString(env, p->s3.c_str()),
        MakeStringView(env, p->s4),
        MakeStringView(env, p->participant_sid),
    };
    CallSafe(env, js_cb, 5, argv);
}

void CallTranscriptionJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (!env || !js_cb || !p || IsEnvDestroying(env)) return;
    napi_value argv[9] = {
        MakeString(env, p->s1.c_str()),
        MakeString(env, p->s2.c_str()),
        MakeString(env, p->s3.c_str()),
        MakeString(env, p->s4.c_str()),
        MakeString(env, p->s5.c_str()),
        MakeInt64Number(env, p->ts_ms),
        MakeBool(env, p->b1),
        MakeBool(env, p->b2),
        MakeStringView(env, p->participant_sid),
    };
    CallSafe(env, js_cb, 9, argv);
}

void CallSipDtmfJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (!env || !js_cb || !p) return;
    napi_value argv[3] = {
        MakeString(env, p->s1.c_str()),
        MakeUint32(env, static_cast<uint32_t>(p->i1)),
        MakeString(env, p->s2.c_str()),
    };
    CallSafe(env, js_cb, 3, argv);
}

void CallE2eeStateJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (!env || !js_cb || !p) return;
    napi_value argv[3] = {
        MakeString(env, p->s1.c_str()),
        MakeString(env, p->s2.c_str()),
        MakeInt32(env, p->i1),
    };
    CallSafe(env, js_cb, 3, argv);
}

// Remote Media Plan Payloads
struct OwnedPlannedTrack {
    std::string participant_identity;
    std::string publication_sid;
    int32_t source = 0;
    int32_t role = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    int32_t quality = 0;
    uint32_t max_fps = 0;
    uint32_t priority = 0;
};

struct OwnedPlanResult {
    uint64_t native_room_generation = 0;
    uint64_t catalog_revision = 0;
    uint64_t policy_revision = 0;
    uint64_t view_revision = 0;
    uint32_t page = 0;
    uint32_t page_count = 0;
    int32_t effective_mode = 0;
    bool accepted = false;
    bool pending_reconnect = false;
    bool pending_send = false;
    int32_t rejection_reason = 0;
    std::vector<OwnedPlannedTrack> selected_video;
    size_t selected_audio_count = 0;
};

struct OwnedPublicationView {
    std::string participant_identity;
    std::string participant_sid;
    std::string participant_name;
    std::string publication_sid;
    int32_t kind = 0;
    int32_t source = 0;
    bool muted = false;
    bool subscription_allowed = false;
    bool media_available = false;
    uint32_t source_width = 0;
    uint32_t source_height = 0;
};

struct CatalogPayload {
    uint64_t native_room_generation = 0;
    uint64_t catalog_revision = 0;
    std::vector<OwnedPublicationView> publications;
};

OwnedPlanResult CopyPlanResult(const cohavora_remote_media_plan_result* r) {
    OwnedPlanResult out{};
    if (!r) return out;
    out.native_room_generation = r->native_room_generation;
    out.catalog_revision = r->catalog_revision;
    out.policy_revision = r->policy_revision;
    out.view_revision = r->view_revision;
    out.page = r->page;
    out.page_count = r->page_count;
    out.effective_mode = r->effective_mode;
    out.accepted = r->accepted != 0;
    out.pending_reconnect = r->pending_reconnect != 0;
    out.pending_send = r->pending_send != 0;
    out.rejection_reason = r->rejection_reason;
    out.selected_audio_count = r->selected_audio_count;
    if (r->selected_video && r->selected_video_count > 0) {
        out.selected_video.reserve(r->selected_video_count);
        for (size_t i = 0; i < r->selected_video_count; ++i) {
            const auto& t = r->selected_video[i];
            OwnedPlannedTrack pt{};
            pt.participant_identity = t.participant_identity ? t.participant_identity : "";
            pt.publication_sid = t.publication_sid ? t.publication_sid : "";
            pt.source = t.source;
            pt.role = t.role;
            pt.width = t.width;
            pt.height = t.height;
            pt.quality = t.quality;
            pt.max_fps = t.max_fps;
            pt.priority = t.priority;
            out.selected_video.push_back(std::move(pt));
        }
    }
    return out;
}

napi_value BuildPlanResultObject(napi_env env, const OwnedPlanResult& r) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "nativeRoomGeneration", MakeUint64Number(env, r.native_room_generation));
    SetProp(env, obj, "catalogRevision", MakeUint64Number(env, r.catalog_revision));
    SetProp(env, obj, "policyRevision", MakeUint64Number(env, r.policy_revision));
    SetProp(env, obj, "viewRevision", MakeUint64Number(env, r.view_revision));
    SetProp(env, obj, "page", MakeUint32(env, r.page));
    SetProp(env, obj, "pageCount", MakeUint32(env, r.page_count));
    SetProp(env, obj, "effectiveMode", MakeInt32(env, r.effective_mode));
    SetProp(env, obj, "accepted", MakeBool(env, r.accepted));
    SetProp(env, obj, "pendingReconnect", MakeBool(env, r.pending_reconnect));
    SetProp(env, obj, "pendingSend", MakeBool(env, r.pending_send));
    SetProp(env, obj, "rejectionReason", MakeInt32(env, r.rejection_reason));
    SetProp(env, obj, "selectedAudioCount", MakeUint64Number(env, r.selected_audio_count));

    napi_value arr = nullptr;
    napi_create_array_with_length(env, r.selected_video.size(), &arr);
    for (size_t i = 0; i < r.selected_video.size(); ++i) {
        const auto& t = r.selected_video[i];
        napi_value item = nullptr;
        napi_create_object(env, &item);
        SetProp(env, item, "participantIdentity", MakeString(env, t.participant_identity.c_str()));
        SetProp(env, item, "publicationSid", MakeString(env, t.publication_sid.c_str()));
        SetProp(env, item, "source", MakeInt32(env, t.source));
        SetProp(env, item, "role", MakeInt32(env, t.role));
        SetProp(env, item, "width", MakeUint32(env, t.width));
        SetProp(env, item, "height", MakeUint32(env, t.height));
        SetProp(env, item, "quality", MakeInt32(env, t.quality));
        SetProp(env, item, "maxFps", MakeUint32(env, t.max_fps));
        SetProp(env, item, "priority", MakeUint32(env, t.priority));
        napi_set_element(env, arr, static_cast<uint32_t>(i), item);
    }
    SetProp(env, obj, "selectedVideo", arr);
    return obj;
}

void CallPlanAppliedJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<OwnedPlanResult> p(static_cast<OwnedPlanResult*>(data));
    if (!env || !js_cb || !p) return;
    napi_value arg = BuildPlanResultObject(env, *p);
    CallSafe(env, js_cb, 1, &arg);
}

void CallCatalogChangedJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<CatalogPayload> p(static_cast<CatalogPayload*>(data));
    if (!env || !js_cb || !p) return;
    napi_value arr = nullptr;
    napi_create_array_with_length(env, p->publications.size(), &arr);
    for (size_t i = 0; i < p->publications.size(); ++i) {
        const auto& pub = p->publications[i];
        napi_value item = nullptr;
        napi_create_object(env, &item);
        SetProp(env, item, "participantIdentity", MakeString(env, pub.participant_identity.c_str()));
        SetProp(env, item, "participantSid", MakeStringView(env, pub.participant_sid));
        SetProp(env, item, "participantName", MakeString(env, pub.participant_name.c_str()));
        SetProp(env, item, "publicationSid", MakeString(env, pub.publication_sid.c_str()));
        SetProp(env, item, "kind", MakeInt32(env, pub.kind));
        SetProp(env, item, "source", MakeInt32(env, pub.source));
        SetProp(env, item, "muted", MakeBool(env, pub.muted));
        SetProp(env, item, "subscriptionAllowed", MakeBool(env, pub.subscription_allowed));
        SetProp(env, item, "mediaAvailable", MakeBool(env, pub.media_available));
        SetProp(env, item, "sourceWidth", MakeUint32(env, pub.source_width));
        SetProp(env, item, "sourceHeight", MakeUint32(env, pub.source_height));
        napi_set_element(env, arr, static_cast<uint32_t>(i), item);
    }
    napi_value argv[3] = {
        MakeUint64Number(env, p->native_room_generation),
        MakeUint64Number(env, p->catalog_revision),
        arr,
    };
    CallSafe(env, js_cb, 3, argv);
}

// Whiteboard projection payload
struct WhiteboardProjectionPayload {
    uint64_t sequence = 0;
    int32_t state = 0;
    bool can_edit = false;
    bool can_admin = false;
    bool locked = false;
    bool writers_open = true;
    bool has_content = false;
    std::string document_id;
    std::string local_identity;
    std::string authority_identity;
    std::string active_page_id;
    uint64_t active_page_epoch = 0;
    uint64_t interaction_epoch = 0;
    std::string snapshot_json;
};

void CallWhiteboardProjectionJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<WhiteboardProjectionPayload> p(
        static_cast<WhiteboardProjectionPayload*>(data));
    if (!env || !js_cb || !p) return;
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "sequence", MakeUint64Number(env, p->sequence));
    SetProp(env, obj, "state", MakeInt32(env, p->state));
    SetProp(env, obj, "canEdit", MakeBool(env, p->can_edit));
    SetProp(env, obj, "canAdmin", MakeBool(env, p->can_admin));
    SetProp(env, obj, "locked", MakeBool(env, p->locked));
    SetProp(env, obj, "writersOpen", MakeBool(env, p->writers_open));
    SetProp(env, obj, "hasContent", MakeBool(env, p->has_content));
    SetProp(env, obj, "documentId", MakeString(env, p->document_id.c_str()));
    SetProp(env, obj, "localIdentity", MakeString(env, p->local_identity.c_str()));
    SetProp(env, obj, "authorityIdentity", MakeString(env, p->authority_identity.c_str()));
    SetProp(env, obj, "activePageId", MakeString(env, p->active_page_id.c_str()));
    SetProp(env, obj, "activePageEpoch", MakeUint64Number(env, p->active_page_epoch));
    SetProp(env, obj, "interactionEpoch", MakeUint64Number(env, p->interaction_epoch));
    SetProp(env, obj, "snapshotJson", MakeStringView(env, p->snapshot_json));
    CallSafe(env, js_cb, 1, &obj);
}

// RPC Incoming Request Sync Bridge
struct RpcInvocationSync {
    std::string request_id;
    std::string caller_identity;
    std::string method;
    std::string payload;
    uint32_t response_timeout_ms = 5000;
    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
    int32_t rpc_error_code = 0;
    std::string out_payload;
    std::string out_error;
    std::string out_error_data;
};

void CallRpcHandlerJs(napi_env env, napi_value js_cb, void*, void* data) {
    auto req = *static_cast<std::shared_ptr<RpcInvocationSync>*>(data);
    delete static_cast<std::shared_ptr<RpcInvocationSync>*>(data);
    if (!env || !js_cb || !req || IsEnvDestroying(env)) {
        if (req) {
            std::lock_guard<std::mutex> lock(req->mutex);
            req->rpc_error_code = 1500;
            req->out_error = "rpc js handler unavailable";
            req->done = true;
            req->cv.notify_all();
        }
        return;
    }

    napi_value inv = nullptr;
    napi_create_object(env, &inv);
    SetProp(env, inv, "requestId", MakeString(env, req->request_id.c_str()));
    SetProp(env, inv, "callerIdentity", MakeString(env, req->caller_identity.c_str()));
    SetProp(env, inv, "method", MakeString(env, req->method.c_str()));
    SetProp(env, inv, "payload", MakeStringView(env, req->payload));
    SetProp(env, inv, "responseTimeoutMs", MakeUint32(env, req->response_timeout_ms));

    napi_value ret = CallSafe(env, js_cb, 1, &inv);
    int32_t code = 0;
    std::string out_payload;
    std::string out_error;
    std::string out_error_data;
    if (ret && !IsNullOrUndefined(env, ret)) {
        napi_valuetype vt = napi_undefined;
        napi_typeof(env, ret, &vt);
        if (vt == napi_string) {
            GetUtf8(env, ret, &out_payload);
        } else if (vt == napi_object) {
            code = GetPropInt32(env, ret, "rpcErrorCode", 0);
            out_payload = GetPropString(env, ret, "payload", "");
            out_error = GetPropString(env, ret, "error", "");
            out_error_data = GetPropString(env, ret, "errorData", "");
        }
    }
    {
        std::lock_guard<std::mutex> lock(req->mutex);
        req->rpc_error_code = code;
        req->out_payload = std::move(out_payload);
        req->out_error = std::move(out_error);
        req->out_error_data = std::move(out_error_data);
        req->done = true;
    }
    req->cv.notify_all();
}

cohavora_status OnRpcMethodInvokeStatic(const cohavora_rpc_invocation* invocation,
                                        cohavora_rpc_handler_result_v2* result,
                                        void* user_data) {
    if (IsJsMainThread() || IsEnvDestroying()) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
    const uint64_t slot_id = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(user_data));
    std::shared_ptr<RpcMethodSlot> slot;
    {
        std::lock_guard<std::mutex> lock(g_rpc_slots_mutex);
        const auto it = g_rpc_slots.find(slot_id);
        if (it != g_rpc_slots.end()) {
            slot = it->second;
        }
    }
    if (!slot || !slot->active.load(std::memory_order_acquire) || !invocation || !result) {
        return COHAVORA_STATUS_RPC_ERROR;
    }
    napi_threadsafe_function tsfn = nullptr;
    {
        std::lock_guard<std::mutex> lock(slot->tsfn_mutex);
        tsfn = slot->tsfn;
        if (tsfn && napi_acquire_threadsafe_function(tsfn) != napi_ok) {
            tsfn = nullptr;
        }
    }
    if (!tsfn) {
        return COHAVORA_STATUS_RPC_ERROR;
    }

    auto req = std::make_shared<RpcInvocationSync>();
    req->request_id = invocation->request_id ? invocation->request_id : "";
    req->caller_identity = invocation->caller_identity ? invocation->caller_identity : "";
    req->method = invocation->method ? invocation->method : "";
    if (invocation->payload && invocation->payload_len > 0) {
        req->payload.assign(invocation->payload, invocation->payload_len);
    }
    req->response_timeout_ms = invocation->response_timeout_ms;

    auto* holder = new std::shared_ptr<RpcInvocationSync>(req);
    if (napi_call_threadsafe_function(tsfn, holder, napi_tsfn_nonblocking) != napi_ok) {
        delete holder;
        napi_release_threadsafe_function(tsfn, napi_tsfn_release);
        return COHAVORA_STATUS_RPC_ERROR;
    }
    napi_release_threadsafe_function(tsfn, napi_tsfn_release);

    const uint32_t wait_ms = std::clamp<uint32_t>(
        invocation->response_timeout_ms > 0 ? invocation->response_timeout_ms : 5000U,
        500U, 30000U);
    std::unique_lock<std::mutex> lock(req->mutex);
    if (!req->cv.wait_for(lock, std::chrono::milliseconds(wait_ms), [&req] { return req->done; })) {
        return COHAVORA_STATUS_TIMEOUT;
    }

    result->rpc_error_code = req->rpc_error_code;
    if (result->out_payload_buf && result->out_payload_cap > 0) {
        const size_t n = std::min(req->out_payload.size(), result->out_payload_cap);
        if (n > 0) std::memcpy(result->out_payload_buf, req->out_payload.data(), n);
        result->out_payload_len = n;
    }
    if (result->out_error_buf && result->out_error_cap > 0) {
        const size_t n = std::min(req->out_error.size(), result->out_error_cap - 1);
        if (n > 0) std::memcpy(result->out_error_buf, req->out_error.data(), n);
        result->out_error_buf[n] = '\0';
    }
    if (result->out_error_data_buf && result->out_error_data_cap > 0) {
        const size_t n = std::min(req->out_error_data.size(), result->out_error_data_cap);
        if (n > 0) std::memcpy(result->out_error_data_buf, req->out_error_data.data(), n);
        result->out_error_data_len = n;
    }
    return COHAVORA_STATUS_OK;
}

// Static C callbacks forwarding to RoomBox
void OnRoomConnState(cohavora_connection_state s, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->i1 = static_cast<int32_t>(s);
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_conn_state, std::move(p));
}
void OnRoomConnected(void* ud) {
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_connected, std::make_unique<SimpleEventPayload>());
}
void OnRoomDisconnected(int32_t code, const char* detail, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->i1 = code;
    p->s1 = detail ? detail : "";
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_disconnected, std::move(p));
}
void OnRoomReconnecting(void* ud) {
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_reconnecting, std::make_unique<SimpleEventPayload>());
}
void OnRoomReconnected(void* ud) {
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_reconnected, std::make_unique<SimpleEventPayload>());
}
void OnRoomError(cohavora_status status, const char* detail, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->i1 = static_cast<int32_t>(status);
    p->s1 = detail ? detail : "";
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_error, std::move(p));
}

void OnRemoteTrackSub(const char* pid, const char* participant_sid, const char* sid,
                      int32_t kind, int32_t source, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->participant_sid = participant_sid ? participant_sid : "";
    p->s1 = pid ? pid : "";
    p->s2 = sid ? sid : "";
    p->i1 = kind;
    p->i2 = source;
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_remote_track_sub, std::move(p));
}
void OnRemoteTrackUnsub(const char* pid, const char* participant_sid, const char* sid,
                        int32_t kind, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->participant_sid = participant_sid ? participant_sid : "";
    p->s1 = pid ? pid : "";
    p->s2 = sid ? sid : "";
    p->i1 = kind;
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_remote_track_unsub, std::move(p));
}
void OnRemoteVideoFrame(const char* pid, const char* participant_sid, const char* sid,
                        cohavora_video_frame* frame, void* ud) {
    auto* box = static_cast<RoomBox*>(ud);
    OwnedRemoteFrame owned(frame, &cohavora_video_frame_release);
    if (!frame || !box || box->destroyed.load(std::memory_order_acquire) ||
        !participant_sid || !*participant_sid) return;
    const std::string p_id = pid ? pid : "";
    const std::string t_sid = sid ? sid : "";

    // Zero-copy C++ direct dispatch to bound <XComponent> GPU/GLES2 renderers!
    livekit::ohos::OhosXComponentRendererRegistry::Instance().DispatchRoomFrame(
        box->room, p_id, t_sid, frame);

    if (box->deliver_video_to_js.load(std::memory_order_acquire)) {
        auto p = std::make_unique<SimpleEventPayload>();
        p->s1 = p_id;
        p->s2 = t_sid;
        p->participant_sid = participant_sid;
        p->frame = std::move(owned);
        FireTsfn(box, &RoomBox::on_remote_video, std::move(p));
    }
}

void OnRemoteAudioFrame(const char* pid, const char* participant_sid, const char* sid,
                        const cohavora_audio_frame_view* frame, void* ud) {
    auto* box = static_cast<RoomBox*>(ud);
    if (!box || box->destroyed.load(std::memory_order_acquire) || !frame || !frame->samples) return;
    {
        std::lock_guard<std::mutex> lock(box->cb_mutex);
        if (!box->on_remote_audio) return;
    }
    auto p = std::make_unique<SimpleEventPayload>();
    p->participant_sid = participant_sid ? participant_sid : "";
    p->s1 = pid ? pid : "";
    p->s2 = sid ? sid : "";
    p->i1 = frame->sample_rate;
    p->i2 = frame->num_channels;
    const size_t total = frame->samples_per_channel * static_cast<size_t>(std::max(1, frame->num_channels));
    p->pcm.assign(frame->samples, frame->samples + total);
    FireTsfn(box, &RoomBox::on_remote_audio, std::move(p));
}

void OnRemoteVoiceActivity(const char* pid, const char* participant_sid, const char* sid,
                           uint8_t speaking, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->s1 = pid ? pid : "";
    p->s2 = sid ? sid : "";
    p->participant_sid = participant_sid ? participant_sid : "";
    p->b1 = speaking != 0;
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_remote_voice_activity, std::move(p));
}

void OnDataReceived(uint32_t origin, const char* pid, size_t pid_len,
                    const char* participant_sid, size_t participant_sid_len,
                    const char* topic, size_t topic_len, const uint8_t* payload, size_t len, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->i1 = static_cast<int32_t>(origin);
    p->s1.assign(pid ? pid : "", pid ? pid_len : 0);
    p->participant_sid.assign(participant_sid ? participant_sid : "", participant_sid ? participant_sid_len : 0);
    p->s2.assign(topic ? topic : "", topic ? topic_len : 0);
    if (payload && len > 0) p->bytes.assign(payload, payload + len);
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_data_received, std::move(p));
}
void OnRemoteDataTrackPub(const char* pid, const char* participant_sid, const char* sid,
                          const char* name, uint8_t uses_e2ee, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->participant_sid = participant_sid ? participant_sid : "";
    p->s1 = pid ? pid : "";
    p->s2 = sid ? sid : "";
    p->s3 = name ? name : "";
    p->b1 = uses_e2ee != 0;
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_data_track_pub, std::move(p));
}
void OnRemoteDataTrackUnpub(const char* pid, const char* participant_sid, const char* sid, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->participant_sid = participant_sid ? participant_sid : "";
    p->s1 = pid ? pid : "";
    p->s2 = sid ? sid : "";
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_data_track_unpub, std::move(p));
}
void OnTextStream(const char* pid, const char* participant_sid, const char* topic, const char* stream_id,
                  const char* text, size_t text_len, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->participant_sid = participant_sid ? participant_sid : "";
    p->s1 = pid ? pid : "";
    p->s2 = topic ? topic : "";
    p->s3 = stream_id ? stream_id : "";
    if (text && text_len > 0) p->s4.assign(text, text_len);
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_text_stream, std::move(p));
}
void OnTranscription(const char* speaker, const char* speaker_sid, const char* seg_id, const char* text,
                     const char* source_text, const char* lang, int64_t ts_ms,
                     uint8_t is_final, uint8_t is_translated, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->participant_sid = speaker_sid ? speaker_sid : "";
    p->s1 = speaker ? speaker : "";
    p->s2 = seg_id ? seg_id : "";
    p->s3 = text ? text : "";
    p->s4 = source_text ? source_text : "";
    p->s5 = lang ? lang : "";
    p->ts_ms = ts_ms;
    p->b1 = is_final != 0;
    p->b2 = is_translated != 0;
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_transcription, std::move(p));
}
void OnSipDtmf(const char* pid, uint32_t code, const char* digit, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->s1 = pid ? pid : "";
    p->i1 = static_cast<int32_t>(code);
    p->s2 = digit ? digit : "";
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_sip_dtmf, std::move(p));
}

void OnPlanAppliedStatic(const cohavora_remote_media_plan_result* result, void* ud) {
    if (!result) return;
    auto p = std::make_unique<OwnedPlanResult>(CopyPlanResult(result));
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_plan_applied, std::move(p));
}

void OnCatalogChangedStatic(uint64_t gen, uint64_t rev,
                            const cohavora_remote_publication_view_v2* pubs,
                            size_t count, void* ud) {
    auto p = std::make_unique<CatalogPayload>();
    p->native_room_generation = gen;
    p->catalog_revision = rev;
    if (pubs && count > 0) {
        p->publications.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            OwnedPublicationView v{};
            const auto& pub = pubs[i].common;
            v.participant_sid = pubs[i].participant_sid ? pubs[i].participant_sid : "";
            v.participant_identity = pub.participant_identity ? pub.participant_identity : "";
            v.participant_name = pub.participant_name ? pub.participant_name : "";
            v.publication_sid = pub.publication_sid ? pub.publication_sid : "";
            v.kind = pub.kind;
            v.source = pub.source;
            v.muted = pub.muted != 0;
            v.subscription_allowed = pub.subscription_allowed != 0;
            v.media_available = pub.media_available != 0;
            v.source_width = pub.source_width;
            v.source_height = pub.source_height;
            p->publications.push_back(std::move(v));
        }
    }
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_catalog_changed, std::move(p));
}

void OnWhiteboardProjectionStatic(const cohavora_whiteboard_projection* proj, void* ud) {
    if (!proj) return;
    auto p = std::make_unique<WhiteboardProjectionPayload>();
    p->sequence = proj->sequence;
    p->state = proj->state;
    p->can_edit = proj->can_edit != 0;
    p->can_admin = proj->can_admin != 0;
    p->locked = proj->locked != 0;
    p->writers_open = proj->writers_open != 0;
    p->has_content = proj->has_content != 0;
    p->document_id = proj->document_id ? proj->document_id : "";
    p->local_identity = proj->local_identity ? proj->local_identity : "";
    p->authority_identity = proj->authority_identity ? proj->authority_identity : "";
    p->active_page_id = proj->active_page_id ? proj->active_page_id : "";
    p->active_page_epoch = proj->active_page_epoch;
    p->interaction_epoch = proj->interaction_epoch;
    if (proj->snapshot_json && proj->snapshot_json_len > 0) {
        p->snapshot_json.assign(proj->snapshot_json, proj->snapshot_json_len);
    }
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_wb_projection, std::move(p));
}

void OnWhiteboardRejectedStatic(const char* command_id, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->s1 = command_id ? command_id : "";
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_wb_rejected, std::move(p));
}

void OnE2eeStateStatic(const char* pid, const char* sid, int32_t state, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->s1 = pid ? pid : "";
    p->s2 = sid ? sid : "";
    p->i1 = state;
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_e2ee_state, std::move(p));
}

cohavora_room* GetRoom(napi_env env, napi_value val) {
    auto* box = UnwrapHandle<RoomBox>(env, val, HandleMagic::kRoom);
    return (box && !box->destroyed.load(std::memory_order_acquire)) ? box->room : nullptr;
}

RoomBox* GetRoomBox(napi_env env, napi_value val) {
    auto* box = UnwrapHandle<RoomBox>(env, val, HandleMagic::kRoom);
    return (box && !box->destroyed.load(std::memory_order_acquire)) ? box : nullptr;
}

// -------------------------------------------------------------------------
// Exported NAPI Kernel C Functions
// -------------------------------------------------------------------------
napi_value NapiKernelAbiVersion(napi_env env, napi_callback_info) {
    return MakeUint32(env, cohavora_kernel_abi_version());
}

napi_value NapiKernelAbiTag(napi_env env, napi_callback_info) {
    return MakeString(env, cohavora_kernel_abi_tag());
}

napi_value NapiKernelCapabilities(napi_env env, napi_callback_info) {
    return MakeUint64Number(env, cohavora_kernel_capabilities());
}

napi_value NapiKernelE2eeBackendAvailable(napi_env env, napi_callback_info) {
    return MakeBool(env, cohavora_kernel_e2ee_backend_available() != 0);
}

napi_value NapiKernelSetVideoEncoderPreference(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string pref;
    if (argc >= 1) GetOptionalUtf8(env, argv[0], &pref);
    return MakeInt32(env, cohavora_kernel_set_video_encoder_preference(
        pref.empty() ? nullptr : pref.c_str()));
}

napi_value NapiKernelSetTrustUserCa(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    bool trusted = false;
    if (argc < 1 || !GetBool(env, argv[0], &trusted)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    livekit::ohos::SetOhosTrustUserCa(trusted);
    return MakeInt32(env, COHAVORA_STATUS_OK);
}

napi_value NapiKernelGetVideoEncoderPreference(napi_env env, napi_callback_info) {
    char buf[128]{};
    const auto st = cohavora_kernel_get_video_encoder_preference(buf, sizeof(buf));
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "preference", MakeString(env, buf));
    return obj;
}

napi_value NapiKernelGetVideoEncoderCapabilities(napi_env env, napi_callback_info) {
    cohavora_video_encoder_capabilities caps{};
    caps.struct_size = sizeof(caps);
    const auto st = cohavora_kernel_get_video_encoder_capabilities(&caps);
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "ready", MakeBool(env, caps.ready != 0));
    SetProp(env, obj, "amfH264", MakeBool(env, caps.amf_h264 != 0));
    SetProp(env, obj, "amfH265", MakeBool(env, caps.amf_h265 != 0));
    SetProp(env, obj, "nvencH264", MakeBool(env, caps.nvenc_h264 != 0));
    SetProp(env, obj, "nvencH265", MakeBool(env, caps.nvenc_h265 != 0));
    SetProp(env, obj, "qsvH264", MakeBool(env, caps.qsv_h264 != 0));
    SetProp(env, obj, "qsvH265", MakeBool(env, caps.qsv_h265 != 0));
    SetProp(env, obj, "vaapiH264", MakeBool(env, caps.vaapi_h264 != 0));
    SetProp(env, obj, "videotoolboxH264", MakeBool(env, caps.videotoolbox_h264 != 0));
    SetProp(env, obj, "videotoolboxH265", MakeBool(env, caps.videotoolbox_h265 != 0));
    SetProp(env, obj, "ohosAvcodecH264", MakeBool(env, caps.ohos_avcodec_h264 != 0));
    SetProp(env, obj, "ohosAvcodecH265", MakeBool(env, caps.ohos_avcodec_h265 != 0));
    const auto enc_cat = livekit::ohos::ProbeOhosEncoderCatalog();
    const auto dec_cat = livekit::ohos::ProbeOhosDecoderCatalog();
    SetProp(env, obj, "ohosSwH264", MakeBool(env, enc_cat.h264_sw_system));
    SetProp(env, obj, "ohosSwH265", MakeBool(env, enc_cat.h265_sw_system));
    SetProp(env, obj, "ohosSwVp8", MakeBool(env, enc_cat.vp8_sw));
    SetProp(env, obj, "ohosSwVp9", MakeBool(env, enc_cat.vp9_sw));
    SetProp(env, obj, "ohosSwAv1", MakeBool(env, enc_cat.av1_sw));
    SetProp(env, obj, "ohosOpenH264", MakeBool(env, enc_cat.h264_sw_openh264));
    SetProp(env, obj, "ohosHwH264Name", MakeString(env, enc_cat.h264_hw_name.c_str()));
    SetProp(env, obj, "ohosHwH265Name", MakeString(env, enc_cat.h265_hw_name.c_str()));
    SetProp(env, obj, "ohosSwH264Name", MakeString(env, enc_cat.h264_sw_system_name.c_str()));
    SetProp(env, obj, "ohosSwH265Name", MakeString(env, enc_cat.h265_sw_system_name.c_str()));
    SetProp(env, obj, "ohosDecHwH264", MakeBool(env, dec_cat.h264_hw));
    SetProp(env, obj, "ohosDecSwH264", MakeBool(env, dec_cat.h264_sw_system || dec_cat.h264_sw_builtin));
    SetProp(env, obj, "ohosDecHwH265", MakeBool(env, dec_cat.h265_hw));
    SetProp(env, obj, "ohosDecSwH265", MakeBool(env, dec_cat.h265_sw_system));
    SetProp(env, obj, "ohosDecHwVp8", MakeBool(env, dec_cat.vp8_hw));
    SetProp(env, obj, "ohosDecHwVp9", MakeBool(env, dec_cat.vp9_hw));
    SetProp(env, obj, "ohosDecHwAv1", MakeBool(env, dec_cat.av1_hw));
    SetProp(env, obj, "ohosDecHwH264Name", MakeString(env, dec_cat.h264_hw_name.c_str()));
    SetProp(env, obj, "ohosDecHwH265Name", MakeString(env, dec_cat.h265_hw_name.c_str()));
    return obj;
}

napi_value NapiKernelInit(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);

    auto box = std::make_unique<KernelRuntimeBox>();
    cohavora_kernel_config cfg{};
    cfg.struct_size = sizeof(cfg);

    std::string os_str;
    std::string os_ver;
    std::string device_model;
    std::string pem_bundle;

    if (argc >= 1 && !IsNullOrUndefined(env, argv[0])) {
        napi_value id_obj = GetProp(env, argv[0], "platformIdentity");
        if (id_obj && !IsNullOrUndefined(env, id_obj)) {
            os_str = GetPropString(env, id_obj, "os");
            os_ver = GetPropString(env, id_obj, "osVersion");
            device_model = GetPropString(env, id_obj, "deviceModel");
            cfg.platform_identity.os = os_str.empty() ? nullptr : os_str.c_str();
            cfg.platform_identity.os_version = os_ver.empty() ? nullptr : os_ver.c_str();
            cfg.platform_identity.device_model = device_model.empty() ? nullptr : device_model.c_str();
        }

        cfg.disable_webrtc_init = GetPropBool(env, argv[0], "disableWebrtcInit", false) ? 1 : 0;

        napi_value tls_obj = GetProp(env, argv[0], "tlsTrust");
        if (tls_obj && !IsNullOrUndefined(env, tls_obj)) {
            const int32_t mode = GetPropInt32(env, tls_obj, "mode", COHAVORA_TLS_TRUST_SYSTEM_DEFAULT);
            if (mode == COHAVORA_TLS_TRUST_PEM_BUNDLE) {
                cfg.tls_trust.struct_size = sizeof(cfg.tls_trust);
                cfg.tls_trust.mode = COHAVORA_TLS_TRUST_PEM_BUNDLE;
                pem_bundle = GetPropString(env, tls_obj, "caPem");
                cfg.tls_trust.ca_pem = pem_bundle.data();
                cfg.tls_trust.ca_pem_len = pem_bundle.size();
            } else if (mode == COHAVORA_TLS_TRUST_HOST_CALLBACK) {
                napi_value verify_fn = GetProp(env, tls_obj, "verifyFn");
                if (CreateThreadsafeCallback(
                        env, verify_fn, "cohavora_tls_verify",
                        &CallTlsVerifyJs, nullptr, &box->verify_tsfn)) {
                    cfg.tls_trust.struct_size = sizeof(cfg.tls_trust);
                    cfg.tls_trust.mode = COHAVORA_TLS_TRUST_HOST_CALLBACK;
                    cfg.tls_trust.verify_fn = &HostTlsVerifyCallback;
                    cfg.tls_trust.verify_user_data = box.get();
                }
            }
        }
    }

    const bool using_system_default =
        (cfg.tls_trust.struct_size == 0 || cfg.tls_trust.mode == COHAVORA_TLS_TRUST_SYSTEM_DEFAULT);

    cohavora_kernel_runtime* rt = nullptr;
    const cohavora_status st = cohavora_kernel_init(&cfg, &rt);
    if (st == COHAVORA_STATUS_OK && using_system_default) {
        livekit::ohos::RegisterOhosTlsTrustBridge();
    }

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    if (st == COHAVORA_STATUS_OK && rt) {
        box->runtime = rt;
        SetProp(env, obj, "runtime", WrapHandle(
            env, HandleMagic::kKernelRuntime, box.release(),
            [](void* p) { delete static_cast<KernelRuntimeBox*>(p); }));
    } else {
        SetProp(env, obj, "runtime", MakeNull(env));
    }
    return obj;
}

napi_value NapiKernelShutdown(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* box = static_cast<KernelRuntimeBox*>(
            ClearHandle(env, argv[0], HandleMagic::kKernelRuntime));
        delete box;
    }
    return MakeUndefined(env);
}

napi_value NapiRoomCreate(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);

    napi_value out = nullptr;
    napi_create_object(env, &out);
    if (argc < 1) {
        SetProp(env, out, "status", MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT));
        SetProp(env, out, "room", MakeNull(env));
        return out;
    }
    auto* rt_box = UnwrapHandle<KernelRuntimeBox>(env, argv[0], HandleMagic::kKernelRuntime);
    if (!rt_box || !rt_box->runtime) {
        SetProp(env, out, "status", MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT));
        SetProp(env, out, "room", MakeNull(env));
        return out;
    }

    auto box = std::make_unique<RoomBox>();
    cohavora_room_callbacks cb{};
    cb.struct_size = sizeof(cb);
    cb.user_data = box.get();

    if (argc >= 2 && !IsNullOrUndefined(env, argv[1])) {
        napi_value cbs = argv[1];
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onConnectionStateChanged"),
                                     "lk_conn_state", &CallInt32Js, nullptr, &box->on_conn_state)) {
            cb.on_connection_state_changed = &OnRoomConnState;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onConnected"),
                                     "lk_connected", &CallSimpleVoidJs, nullptr, &box->on_connected)) {
            cb.on_connected = &OnRoomConnected;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onDisconnected"),
                                     "lk_disconnected", &CallInt32StringJs, nullptr, &box->on_disconnected)) {
            cb.on_disconnected = &OnRoomDisconnected;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onReconnecting"),
                                     "lk_reconnecting", &CallSimpleVoidJs, nullptr, &box->on_reconnecting)) {
            cb.on_reconnecting = &OnRoomReconnecting;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onReconnected"),
                                     "lk_reconnected", &CallSimpleVoidJs, nullptr, &box->on_reconnected)) {
            cb.on_reconnected = &OnRoomReconnected;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onError"),
                                     "lk_error", &CallInt32StringJs, nullptr, &box->on_error)) {
            cb.on_error = &OnRoomError;
        }
    }

    cohavora_room* room = nullptr;
    const cohavora_status st = cohavora_room_create(rt_box->runtime, &cb, &room);
    SetProp(env, out, "status", MakeInt32(env, st));
    if (st == COHAVORA_STATUS_OK && room) {
        box->room = room;
        // Register default C++ remote video frame router so XComponent bindings work even
        // before/without JS calling roomSetMediaCallbacks.
        cohavora_room_media_callbacks_v2 default_media{};
        default_media.struct_size = sizeof(default_media);
        default_media.user_data = box.get();
        default_media.on_remote_video_frame = &OnRemoteVideoFrame;
        cohavora_room_set_media_callbacks_v2(box->room, &default_media);
        SetProp(env, out, "room", WrapHandle(
            env, HandleMagic::kRoom, box.release(),
            [](void* p) { static_cast<RoomBox*>(p)->Retire(); }));
    } else {
        SetProp(env, out, "room", MakeNull(env));
    }
    return out;
}

napi_value NapiRoomDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* box = static_cast<RoomBox*>(ClearHandle(env, argv[0], HandleMagic::kRoom));
        if (box) box->Retire();
    }
    return MakeUndefined(env);
}

napi_value NapiRoomConnectAsync(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    RoomBox* box = GetRoomBox(env, argv[0]);
    cohavora_room* room = box ? box->room : nullptr;
    if (!room || IsNullOrUndefined(env, argv[1])) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    const std::string url = GetPropString(env, argv[1], "url");
    const std::string token = GetPropString(env, argv[1], "token");
    cohavora_connect_options opts{};
    opts.struct_size = sizeof(opts);
    opts.url = url.c_str();
    opts.token = token.c_str();
    opts.connect_timeout_ms = GetPropUint32(env, argv[1], "connectTimeoutMs", 15000);
    opts.auto_subscribe = GetPropBool(env, argv[1], "autoSubscribe", true) ? 1 : 0;
    opts.allow_insecure_transport = GetPropBool(env, argv[1], "allowInsecureTransport", false) ? 1 : 0;
    opts.signaling_only = GetPropBool(env, argv[1], "signalingOnly", false) ? 1 : 0;

    napi_value adaptive_prop = GetProp(env, argv[1], "adaptiveStream");
    napi_value auto_dt_prop = GetProp(env, argv[1], "autoSubscribeDataTrack");
    napi_value trailer_prop = GetProp(env, argv[1], "enablePacketTrailer");
    const bool has_adaptive = adaptive_prop && !IsNullOrUndefined(env, adaptive_prop);
    const bool has_auto_dt = auto_dt_prop && !IsNullOrUndefined(env, auto_dt_prop);
    const bool has_trailer = trailer_prop && !IsNullOrUndefined(env, trailer_prop);
    opts.has_adaptive_stream = has_adaptive ? 1 : 0;
    opts.has_auto_subscribe_data_track = has_auto_dt ? 1 : 0;
    opts.has_enable_packet_trailer = has_trailer ? 1 : 0;
    opts.adaptive_stream = (has_adaptive && GetPropBool(env, argv[1], "adaptiveStream", false)) ? 1 : 0;
    opts.auto_subscribe_data_track =
        (has_auto_dt && GetPropBool(env, argv[1], "autoSubscribeDataTrack", false)) ? 1 : 0;
    opts.has_extended_options = (has_adaptive || has_auto_dt) ? 1 : 0;
    opts.enable_packet_trailer =
        (has_trailer && GetPropBool(env, argv[1], "enablePacketTrailer", false)) ? 1 : 0;

    struct NapiIceServerStorage {
        std::vector<std::string> urls;
        std::vector<const char*> url_ptrs;
        std::string username;
        std::string credential;
        ~NapiIceServerStorage() {
            if (!credential.empty()) {
                volatile char* p = credential.data();
                for (size_t k = 0; k < credential.size(); ++k) p[k] = 0;
            }
        }
    };
    cohavora_rtc_config rtc_cfg{};
    std::vector<NapiIceServerStorage> srv_storage;
    std::vector<cohavora_ice_server> c_servers;
    bool has_rtc = false;

    napi_value rtc_val = GetProp(env, argv[1], "rtcConfig");
    if (rtc_val && !IsNullOrUndefined(env, rtc_val)) {
        napi_valuetype rvt = napi_undefined;
        if (napi_typeof(env, rtc_val, &rvt) != napi_ok || rvt != napi_object) {
            return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
        }
        rtc_cfg.struct_size = sizeof(rtc_cfg);
        rtc_cfg.ice_transport_type = GetPropInt32(env, rtc_val, "iceTransportType", 0);
        rtc_cfg.continual_gathering_policy = GetPropInt32(env, rtc_val, "continualGatheringPolicy", 1);
        rtc_cfg.force_relay = GetPropBool(env, rtc_val, "forceRelay", false) ? 1 : 0;
        napi_value servers_val = GetProp(env, rtc_val, "iceServers");
        if (servers_val && !IsNullOrUndefined(env, servers_val)) {
            bool is_arr = false;
            uint32_t arr_len = 0;
            if (napi_is_array(env, servers_val, &is_arr) != napi_ok || !is_arr ||
                napi_get_array_length(env, servers_val, &arr_len) != napi_ok || arr_len > 32u) {
                return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
            }
            srv_storage.resize(arr_len);
            c_servers.resize(arr_len);
            for (uint32_t i = 0; i < arr_len; ++i) {
                napi_value elem = nullptr;
                if (napi_get_element(env, servers_val, i, &elem) != napi_ok ||
                    IsNullOrUndefined(env, elem)) {
                    return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
                }
                auto& store = srv_storage[i];
                if (!GetStringArray(env, GetProp(env, elem, "urls"), &store.urls)) {
                    return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
                }
                store.url_ptrs.reserve(store.urls.size());
                for (const auto& u : store.urls) store.url_ptrs.push_back(u.c_str());
                store.username = GetPropString(env, elem, "username", "");
                store.credential = GetPropString(env, elem, "credential", "");

                auto& cs = c_servers[i];
                cs.struct_size = sizeof(cs);
                cs.url_count = static_cast<uint32_t>(store.url_ptrs.size());
                cs.urls = store.url_ptrs.empty() ? nullptr : store.url_ptrs.data();
                cs.username = store.username.empty() ? nullptr : store.username.c_str();
                cs.credential = store.credential.empty() ? nullptr : store.credential.c_str();
            }
            rtc_cfg.ice_server_count = static_cast<uint32_t>(c_servers.size());
            rtc_cfg.ice_servers = c_servers.empty() ? nullptr : c_servers.data();
        }
        has_rtc = true;
    }
    opts.rtc_config = has_rtc ? &rtc_cfg : nullptr;

    auto* ctx = new (std::nothrow) CompletionContext{};
    if (!ctx) return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    if (!CreateThreadsafeCallback(env, argv[2], "lk_connect_done", &CallCompletionJs, ctx, &ctx->tsfn)) {
        delete ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    RegisterPendingCompletion(box->pending_completions, ctx);
    const cohavora_status st = cohavora_room_connect_async(room, &opts, &OnCompletionStatic, ctx);
    if (st != COHAVORA_STATUS_OK && ClaimPendingCompletion(ctx)) {
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
    return MakeInt32(env, st);
}

napi_value NapiRoomDisconnectAsync(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    RoomBox* box = GetRoomBox(env, argv[0]);
    cohavora_room* room = box ? box->room : nullptr;
    if (!room) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    auto* ctx = new (std::nothrow) CompletionContext{};
    if (!ctx) return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    if (!CreateThreadsafeCallback(env, argv[1], "lk_disconnect_done", &CallCompletionJs, ctx, &ctx->tsfn)) {
        delete ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    RegisterPendingCompletion(box->pending_completions, ctx);
    const cohavora_status st = cohavora_room_disconnect_async(room, &OnCompletionStatic, ctx);
    if (st != COHAVORA_STATUS_OK && ClaimPendingCompletion(ctx)) {
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
    return MakeInt32(env, st);
}

napi_value NapiRoomConnectionState(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;
    if (!room) return MakeInt32(env, COHAVORA_CONNECTION_DISCONNECTED);
    return MakeInt32(env, cohavora_room_connection_state(room));
}

napi_value NapiRoomHasRemoteParticipant(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* room = argc >= 3 ? GetRoom(env, argv[0]) : nullptr;
    std::string identity;
    std::string sid;
    if (!room || !GetUtf8(env, argv[1], &identity) || !GetUtf8(env, argv[2], &sid) ||
        identity.find('\0') != std::string::npos || sid.find('\0') != std::string::npos)
        return MakeBool(env, false);
    return MakeBool(env, cohavora_room_has_remote_participant_v1(room, identity.c_str(), sid.c_str()) != 0);
}

napi_value NapiRoomGetParticipants(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;

    struct Item {
        std::string identity;
        std::string name;
        bool is_local = false;
        int32_t kind = 0;
        std::string sid;
    };
    std::vector<Item> items;
    if (room) {
        cohavora_room_visit_participants_v3(
            room,
            [](const char* id, const char* name, uint8_t is_local, int32_t kind, const char* sid, void* ud) {
                auto* list = static_cast<std::vector<Item>*>(ud);
                list->push_back(Item{id ? id : "", name ? name : "", is_local != 0, kind, sid ? sid : ""});
            },
            &items);
    }

    napi_value arr = nullptr;
    napi_create_array_with_length(env, items.size(), &arr);
    for (size_t i = 0; i < items.size(); ++i) {
        napi_value obj = nullptr;
        napi_create_object(env, &obj);
        SetProp(env, obj, "identity", MakeString(env, items[i].identity.c_str()));
        SetProp(env, obj, "name", MakeString(env, items[i].name.c_str()));
        SetProp(env, obj, "isLocal", MakeBool(env, items[i].is_local));
        SetProp(env, obj, "kind", MakeInt32(env, items[i].kind));
        SetProp(env, obj, "sid", MakeString(env, items[i].sid.c_str()));
        napi_set_element(env, arr, static_cast<uint32_t>(i), obj);
    }
    return arr;
}

napi_value NapiRoomGetSid(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;
    char buf[256]{};
    const cohavora_status st = room
        ? cohavora_room_get_sid(room, buf, sizeof(buf))
        : COHAVORA_STATUS_INVALID_ARGUMENT;
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "sid", MakeString(env, buf));
    return obj;
}

napi_value NapiRoomGetMetadata(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;
    std::string metadata;
    cohavora_status st = COHAVORA_STATUS_INVALID_ARGUMENT;
    if (room) {
        size_t cap = 4096;
        while (cap <= 65536) {
            std::vector<char> buf(cap, '\0');
            st = cohavora_room_get_metadata(room, buf.data(), buf.size());
            if (st == COHAVORA_STATUS_OK) {
                metadata.assign(buf.data());
                break;
            }
            if (st != COHAVORA_STATUS_BUFFER_TOO_SMALL) {
                break;
            }
            cap *= 2;
        }
    }
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "metadata", MakeString(env, metadata.c_str()));
    return obj;
}

napi_value NapiRoomGetSessionGeneration(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;
    uint64_t gen = 0;
    const cohavora_status st = room
        ? cohavora_room_get_session_generation(room, &gen)
        : COHAVORA_STATUS_INVALID_ARGUMENT;
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "generation", MakeUint64Number(env, gen));
    return obj;
}

napi_value NapiRoomResolveLocalTrackSid(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;
    std::string sid_in;
    char buf[256]{};
    cohavora_status st = COHAVORA_STATUS_INVALID_ARGUMENT;
    if (room && argc >= 2 && GetUtf8(env, argv[1], &sid_in)) {
        st = cohavora_room_resolve_local_track_sid(room, sid_in.c_str(), buf, sizeof(buf));
    }
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "trackSid", MakeString(env, buf));
    return obj;
}

napi_value NapiRoomAttachRecorder(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    if (!room) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_recorder* rec = (argc >= 2 && !IsNullOrUndefined(env, argv[1]))
        ? ExtractRecorderFromNapiArg(env, argv[1])
        : nullptr;
    return MakeInt32(env, cohavora_room_attach_recorder(room, rec));
}

std::string ReadPipelineLatencyV2Json(const cohavora_room* room) {
    char stack_buf[32768]{};
    size_t required = 0;
    cohavora_status st = cohavora_room_get_pipeline_latency_snapshot_v2(
        room, stack_buf, sizeof(stack_buf), &required);
    if (st == COHAVORA_STATUS_OK) {
        return std::string(stack_buf);
    }
    if (st == COHAVORA_STATUS_BUFFER_TOO_SMALL && required > 1 && required <= 512u * 1024u) {
        std::string buf(required, '\0');
        size_t actual_required = 0;
        if (cohavora_room_get_pipeline_latency_snapshot_v2(
                room, buf.data(), buf.size(), &actual_required) == COHAVORA_STATUS_OK) {
            buf.resize(std::strlen(buf.c_str()));
            return buf;
        }
    }
    return "[]";
}

napi_value MakeStatsResult(napi_env env,
                           cohavora_status st,
                           const cohavora_room_stats_snapshot_v2& v2,
                           uint64_t remote_dt_dropped_frames = 0,
                           const std::string& pipeline_latency_v2 = "[]") {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    if (st == COHAVORA_STATUS_OK) {
        const auto& s = v2.base;
        auto finiteOrNeg = [](double v) { return std::isfinite(v) ? v : -1.0; };
        const int32_t qualityTier = (v2.quality_tier == COHAVORA_QOS_TIER_UNKNOWN)
            ? -1 : static_cast<int32_t>(v2.quality_tier);
        napi_value stats = nullptr;
        napi_create_object(env, &stats);
        SetProp(env, stats, "timestampMs", MakeInt64Number(env, s.timestamp_ms));
        SetProp(env, stats, "nativeTimestampMs", MakeInt64Number(env, v2.native_timestamp_ms));
        SetProp(env, stats, "monotonicSampledMs", MakeInt64Number(env, v2.monotonic_sampled_ms));
        SetProp(env, stats, "statsCachedReport", MakeBool(env, v2.stats_cached_report != 0));
        SetProp(env, stats, "windowReady", MakeBool(env, v2.window_ready != 0));
        SetProp(env, stats, "qualityTier", MakeInt32(env, qualityTier));
        SetProp(env, stats, "rttMs", MakeDouble(env, finiteOrNeg(s.rtt_ms)));
        SetProp(env, stats, "jitterMs", MakeDouble(env, finiteOrNeg(s.jitter_ms)));
        SetProp(env, stats, "packetLossPercent", MakeDouble(env, finiteOrNeg(s.packet_loss_percent)));
        SetProp(env, stats, "windowPacketLossPercent", MakeDouble(env, finiteOrNeg(v2.window_packet_loss_percent)));
        SetProp(env, stats, "totalBytesSent", MakeUint64Number(env, s.total_bytes_sent));
        SetProp(env, stats, "totalBytesReceived", MakeUint64Number(env, s.total_bytes_received));
        SetProp(env, stats, "uplinkKbps", MakeDouble(env, finiteOrNeg(v2.uplink_kbps)));
        SetProp(env, stats, "downlinkKbps", MakeDouble(env, finiteOrNeg(v2.downlink_kbps)));
        SetProp(env, stats, "availableOutgoingBitrateBps", MakeDouble(env, finiteOrNeg(s.available_outgoing_bitrate_bps)));
        SetProp(env, stats, "inboundPacketsReceived", MakeUint64Number(env, s.inbound_packets_received));
        SetProp(env, stats, "inboundPacketsLost", MakeInt64Number(env, s.inbound_packets_lost));
        SetProp(env, stats, "outboundPacketsSent", MakeUint64Number(env, s.outbound_packets_sent));
        SetProp(env, stats, "retransmittedPacketsSent", MakeUint64Number(env, s.retransmitted_packets_sent));
        SetProp(env, stats, "videoSendWidth", MakeUint32(env, s.video_send_width));
        SetProp(env, stats, "videoSendHeight", MakeUint32(env, s.video_send_height));
        SetProp(env, stats, "videoSendFps", MakeDouble(env, (std::isfinite(s.video_send_fps) && s.video_send_fps >= 0.0) ? s.video_send_fps : 0.0));
        SetProp(env, stats, "videoRecvWidth", MakeUint32(env, s.video_recv_width));
        SetProp(env, stats, "videoRecvHeight", MakeUint32(env, s.video_recv_height));
        SetProp(env, stats, "videoRecvFps", MakeDouble(env, (std::isfinite(s.video_recv_fps) && s.video_recv_fps >= 0.0) ? s.video_recv_fps : 0.0));
        SetProp(env, stats, "videoFreezeCount", MakeUint32(env, s.video_freeze_count));
        SetProp(env, stats, "videoFramesDropped", MakeUint32(env, s.video_frames_dropped));
        SetProp(env, stats, "audioJitterBufferDelayMs", MakeDouble(env, finiteOrNeg(s.audio_jitter_buffer_delay_ms)));
        SetProp(env, stats, "windowAudioJitterBufferDelayMs", MakeDouble(env, finiteOrNeg(v2.window_audio_jitter_buffer_delay_ms)));
        SetProp(env, stats, "windowAudioConcealmentPercent", MakeDouble(env, finiteOrNeg(v2.window_audio_concealment_percent)));
        SetProp(env, stats, "audioConcealedSamples", MakeUint64Number(env, s.audio_concealed_samples));
        SetProp(env, stats, "audioTotalSamples", MakeUint64Number(env, s.audio_total_samples));
        SetProp(env, stats, "powerEfficientEncoder", MakeBool(env, s.power_efficient_encoder != 0));
        SetProp(env, stats, "powerEfficientDecoder", MakeBool(env, s.power_efficient_decoder != 0));
        SetProp(env, stats, "peerConnectionCount", MakeUint32(env, s.peer_connection_count));
        SetProp(env, stats, "successfulPeerConnectionCount", MakeUint32(env, s.successful_peer_connection_count));
        SetProp(env, stats, "videoEncoderImpl",
                MakeString(env, v2.video_encoder_impl[0] != '\0' ? v2.video_encoder_impl : s.video_encoder_impl));
        SetProp(env, stats, "videoDecoderImpl",
                MakeString(env, v2.video_decoder_impl[0] != '\0' ? v2.video_decoder_impl : s.video_decoder_impl));
        SetProp(env, stats, "videoSendCodec", MakeString(env, s.video_send_codec));
        SetProp(env, stats, "videoRecvCodec", MakeString(env, s.video_recv_codec));
        SetProp(env, stats, "audioCodec", MakeString(env, s.audio_codec));
        SetProp(env, stats, "qualityLimitationReason", MakeString(env, s.quality_limitation_reason));
        SetProp(env, stats, "transportProtocol", MakeString(env, s.transport_protocol));
        SetProp(env, stats, "remoteDataTrackDroppedFrames", MakeUint64Number(env, remote_dt_dropped_frames));
        SetProp(env, stats, "pipelineLatencyV2Json", MakeString(env, pipeline_latency_v2.c_str()));
        SetProp(env, obj, "stats", stats);
    } else {
        SetProp(env, obj, "stats", MakeNull(env));
    }
    return obj;
}

struct RoomStatsRequest {
    RoomBox* box = nullptr;
    napi_async_work work = nullptr;
    napi_deferred deferred = nullptr;
    cohavora_status status = COHAVORA_STATUS_INVALID_STATE;
    cohavora_room_stats_snapshot_v2 snapshot{};
    uint64_t remote_data_track_dropped_frames = 0;
    std::string pipeline_latency_v2 = "[]";
};

napi_value NapiRoomGetStatsSnapshot(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto request = std::make_unique<RoomStatsRequest>();
    napi_value promise = nullptr;
    if (napi_create_promise(env, &request->deferred, &promise) != napi_ok) return nullptr;
    request->box = argc ? UnwrapHandle<RoomBox>(env, argv[0], HandleMagic::kRoom) : nullptr;
    auto execute = [](napi_env, void* data) noexcept {
        auto* req = static_cast<RoomStatsRequest*>(data);
        if (!req) return;
        try {
            req->snapshot.struct_size = sizeof(req->snapshot);
            if (req->box && !req->box->destroyed.load(std::memory_order_acquire)) {
                req->status = cohavora_room_get_stats_snapshot_v2(req->box->room, &req->snapshot);
                if (req->status == COHAVORA_STATUS_OK) {
                    req->pipeline_latency_v2 = ReadPipelineLatencyV2Json(req->box->room);
                }
                if (req->box->remote_data_track_dropped_frames) {
                    req->remote_data_track_dropped_frames =
                        req->box->remote_data_track_dropped_frames->load(std::memory_order_relaxed);
                }
            }
        } catch (...) {
            req->status = COHAVORA_STATUS_INTERNAL_ERROR;
        }
    };
    auto complete = [](napi_env env, napi_status status, void* data) noexcept {
        std::unique_ptr<RoomStatsRequest> req(static_cast<RoomStatsRequest*>(data));
        if (!req) return;
        try {
            if (env) {
                napi_resolve_deferred(env, req->deferred, MakeStatsResult(env,
                    status == napi_ok ? req->status : COHAVORA_STATUS_INTERNAL_ERROR,
                    req->snapshot,
                    req->remote_data_track_dropped_frames,
                    req->pipeline_latency_v2));
            }
        } catch (...) {
            if (env) {
                ClearPendingException(env);
            }
        }
        if (env && req->work) {
            napi_delete_async_work(env, req->work);
            req->work = nullptr;
        }
        if (req->box) {
            req->box->ReleaseReference();
        }
    };
    if (request->box && napi_create_async_work(env, nullptr, MakeString(env, "roomStats"),
            execute, complete, request.get(), &request->work) == napi_ok &&
        napi_queue_async_work(env, request->work) == napi_ok) {
        ++request->box->references;
        request.release();
    } else {
        if (request->work) napi_delete_async_work(env, request->work);
        napi_resolve_deferred(env, request->deferred,
            MakeStatsResult(env, COHAVORA_STATUS_INVALID_STATE, request->snapshot));
    }
    return promise;
}

napi_value NapiRoomFillDirectTelemetryV4(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;
    if (!room || argc < 2) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    bool is_ab = false;
    if (napi_is_arraybuffer(env, argv[1], &is_ab) != napi_ok || !is_ab) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    void* data = nullptr;
    size_t byte_len = 0;
    if (napi_get_arraybuffer_info(env, argv[1], &data, &byte_len) != napi_ok ||
        !data || byte_len < sizeof(cohavora_direct_telemetry_view_v4)) {
        return MakeInt32(env, COHAVORA_STATUS_BUFFER_TOO_SMALL);
    }
    auto* view = static_cast<cohavora_direct_telemetry_view_v4*>(data);
    view->struct_size = sizeof(cohavora_direct_telemetry_view_v4);
    return MakeInt32(env, cohavora_room_fill_direct_telemetry_v4(room, view));
}

napi_value NapiRoomFillDirectAudioLevelsV4(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;
    if (!room || argc < 2) {
        return MakeInt32(env, -1);
    }
    bool is_ab = false;
    if (napi_is_arraybuffer(env, argv[1], &is_ab) != napi_ok || !is_ab) {
        return MakeInt32(env, -1);
    }
    void* data = nullptr;
    size_t byte_len = 0;
    if (napi_get_arraybuffer_info(env, argv[1], &data, &byte_len) != napi_ok ||
        !data || byte_len < sizeof(cohavora_direct_audio_level_slot_v4)) {
        return MakeInt32(env, -1);
    }
    const size_t max_slots = byte_len / sizeof(cohavora_direct_audio_level_slot_v4);
    size_t written = 0;
    const cohavora_status st = cohavora_room_fill_direct_audio_levels_v4(
        room,
        static_cast<cohavora_direct_audio_level_slot_v4*>(data),
        max_slots,
        &written);
    return MakeInt32(env, st == COHAVORA_STATUS_OK ? static_cast<int32_t>(written) : -1);
}

napi_value NapiRoomGetReliableBufferedAmount(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;
    uint64_t bytes = 0;
    const cohavora_status st = room
        ? cohavora_room_get_reliable_buffered_amount(room, &bytes)
        : COHAVORA_STATUS_INVALID_ARGUMENT;
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "bytes", MakeUint64Number(env, bytes));
    return obj;
}

namespace {

bool IsPlainJsObject(napi_env env, napi_value val) {
    if (!val || IsNullOrUndefined(env, val)) return false;
    napi_valuetype vt = napi_undefined;
    if (napi_typeof(env, val, &vt) != napi_ok || vt != napi_object) return false;
    bool is_arr = false;
    if (napi_is_array(env, val, &is_arr) == napi_ok && is_arr) return false;
    return true;
}

bool ReadRequiredStrictIntRange(napi_env env,
                                napi_value obj,
                                const char* key,
                                int64_t min_val,
                                int64_t max_val,
                                int64_t* out) {
    if (!out) return false;
    napi_value v = GetProp(env, obj, key);
    if (!v || IsNullOrUndefined(env, v)) return false;
    napi_valuetype vt = napi_undefined;
    if (napi_typeof(env, v, &vt) != napi_ok || vt != napi_number) return false;
    double d = 0.0;
    if (napi_get_value_double(env, v, &d) != napi_ok) return false;
    if (!std::isfinite(d) || std::trunc(d) != d) return false;
    if (d < static_cast<double>(min_val) || d > static_cast<double>(max_val)) return false;
    *out = static_cast<int64_t>(d);
    return true;
}

bool ReadOptionalStrictUint32(napi_env env,
                              napi_value obj,
                              const char* key,
                              uint32_t def_val,
                              uint32_t* out) {
    if (!out) return false;
    napi_value v = GetProp(env, obj, key);
    if (!v || IsNullOrUndefined(env, v)) {
        *out = def_val;
        return true;
    }
    napi_valuetype vt = napi_undefined;
    if (napi_typeof(env, v, &vt) != napi_ok || vt != napi_number) return false;
    double d = 0.0;
    if (napi_get_value_double(env, v, &d) != napi_ok) return false;
    if (!std::isfinite(d) || std::trunc(d) != d || d < 0.0 || d > static_cast<double>(UINT32_MAX)) {
        return false;
    }
    *out = static_cast<uint32_t>(d);
    return true;
}

bool ReadOptionalStrictBool(napi_env env,
                            napi_value obj,
                            const char* key,
                            bool def_val,
                            bool* out) {
    if (!out) return false;
    napi_value v = GetProp(env, obj, key);
    if (!v || IsNullOrUndefined(env, v)) {
        *out = def_val;
        return true;
    }
    napi_valuetype vt = napi_undefined;
    if (napi_typeof(env, v, &vt) != napi_ok || vt != napi_boolean) return false;
    return napi_get_value_bool(env, v, out) == napi_ok;
}

bool ReadOptionalStrictInt64(napi_env env,
                             napi_value obj,
                             const char* key,
                             int64_t def_val,
                             int64_t* out) {
    if (!out) return false;
    napi_value v = GetProp(env, obj, key);
    if (!v || IsNullOrUndefined(env, v)) {
        *out = def_val;
        return true;
    }
    napi_valuetype vt = napi_undefined;
    if (napi_typeof(env, v, &vt) != napi_ok) return false;
    if (vt == napi_bigint) {
        bool lossless = false;
        return napi_get_value_bigint_int64(env, v, out, &lossless) == napi_ok && lossless;
    }
    if (vt == napi_number) {
        double d = 0.0;
        if (napi_get_value_double(env, v, &d) != napi_ok) return false;
        constexpr double kMaxSafeInt = 9007199254740991.0;
        if (!std::isfinite(d) || std::trunc(d) != d || d < -kMaxSafeInt || d > kMaxSafeInt) {
            return false;
        }
        *out = static_cast<int64_t>(d);
        return true;
    }
    return false;
}

bool ReadStrictStringArray(napi_env env,
                           napi_value obj,
                           const char* key,
                           uint32_t max_len,
                           std::vector<std::string>* out) {
    if (!out) return false;
    out->clear();
    napi_value arr = GetProp(env, obj, key);
    if (!arr || IsNullOrUndefined(env, arr)) return true;
    bool is_arr = false;
    if (napi_is_array(env, arr, &is_arr) != napi_ok || !is_arr) return false;
    uint32_t len = 0;
    if (napi_get_array_length(env, arr, &len) != napi_ok || len > max_len) return false;
    out->reserve(len);
    for (uint32_t i = 0; i < len; ++i) {
        napi_value elem = nullptr;
        std::string s;
        if (napi_get_element(env, arr, i, &elem) != napi_ok || !GetUtf8(env, elem, &s)) {
            out->clear();
            return false;
        }
        out->push_back(std::move(s));
    }
    return true;
}

}  // namespace

napi_value NapiRoomSetFrameTraceConfig(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    if (!room || !IsPlainJsObject(env, argv[1])) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    int64_t mode = 0;
    uint32_t sample_interval_ms = 0;
    uint32_t diagnostic_duration_ms = 0;
    uint32_t max_bytes_per_sec = 0;
    bool sfu_strip_verified = false;
    std::vector<std::string> target_sids;
    if (!ReadRequiredStrictIntRange(env, argv[1], "mode",
                                    COHAVORA_FRAME_TRACE_OFF, COHAVORA_FRAME_TRACE_DIAGNOSTIC, &mode) ||
        !ReadOptionalStrictUint32(env, argv[1], "sampleIntervalMs", 0, &sample_interval_ms) ||
        !ReadOptionalStrictUint32(env, argv[1], "diagnosticDurationMs", 0, &diagnostic_duration_ms) ||
        !ReadOptionalStrictUint32(env, argv[1], "maxBytesPerSec", 0, &max_bytes_per_sec) ||
        !ReadOptionalStrictBool(env, argv[1], "sfuTrailerStripVerified", false, &sfu_strip_verified) ||
        !ReadStrictStringArray(env, argv[1], "targetTrackSids", 2, &target_sids)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    std::vector<const char*> sid_ptrs;
    sid_ptrs.reserve(target_sids.size());
    for (const std::string& sid : target_sids) {
        sid_ptrs.push_back(sid.c_str());
    }

    cohavora_frame_trace_config_v1 cfg{};
    cfg.struct_size = sizeof(cfg);
    cfg.mode = static_cast<int32_t>(mode);
    cfg.sample_interval_ms = sample_interval_ms;
    cfg.diagnostic_duration_ms = diagnostic_duration_ms;
    cfg.max_bytes_per_sec = max_bytes_per_sec;
    cfg.sfu_trailer_strip_verified = sfu_strip_verified ? 1u : 0u;
    cfg.target_track_count = static_cast<uint8_t>(sid_ptrs.size());
    cfg.target_track_sids = sid_ptrs.empty() ? nullptr : sid_ptrs.data();
    return MakeInt32(env, cohavora_room_set_frame_trace_config_v1(room, &cfg));
}

napi_value NapiRoomGetFrameTraceSnapshot(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;
    std::string json;
    cohavora_status st = COHAVORA_STATUS_INVALID_ARGUMENT;
    if (room) {
        char stack_buf[32768]{};
        size_t required = 0;
        st = cohavora_room_get_frame_trace_snapshot_v1(room, stack_buf, sizeof(stack_buf), &required);
        if (st == COHAVORA_STATUS_OK) {
            json.assign(stack_buf);
        } else if (st == COHAVORA_STATUS_BUFFER_TOO_SMALL && required > 1 && required <= 512u * 1024u) {
            std::string buf(required, '\0');
            size_t actual_required = 0;
            st = cohavora_room_get_frame_trace_snapshot_v1(room, buf.data(), buf.size(), &actual_required);
            if (st == COHAVORA_STATUS_OK) {
                buf.resize(std::strlen(buf.c_str()));
                json = std::move(buf);
            }
        }
    }
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "json", st == COHAVORA_STATUS_OK ? MakeStringView(env, json) : MakeString(env, ""));
    return obj;
}

napi_value NapiRoomReportFramePresentation(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    if (!room || !IsPlainJsObject(env, argv[1])) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    int64_t frame_id = 0;
    int64_t status = 0;
    int64_t source = 0;
    uint32_t present_id = 0;
    uint32_t present_refresh_count = 0;
    uint32_t sync_refresh_count = 0;
    int64_t presented_at_steady_us = 0;
    std::string track_sid;
    if (!ReadRequiredStrictIntRange(env, argv[1], "frameId", 1, static_cast<int64_t>(UINT32_MAX), &frame_id) ||
        !ReadRequiredStrictIntRange(env, argv[1], "status",
                                    COHAVORA_PRESENTATION_PENDING, COHAVORA_PRESENTATION_RESET, &status) ||
        !ReadRequiredStrictIntRange(env, argv[1], "source",
                                    COHAVORA_PRESENTATION_SRC_NONE, COHAVORA_PRESENTATION_SRC_EXTERNAL_NATIVE, &source) ||
        !ReadOptionalStrictUint32(env, argv[1], "presentId", 0, &present_id) ||
        !ReadOptionalStrictUint32(env, argv[1], "presentRefreshCount", 0, &present_refresh_count) ||
        !ReadOptionalStrictUint32(env, argv[1], "syncRefreshCount", 0, &sync_refresh_count) ||
        !ReadOptionalStrictInt64(env, argv[1], "presentedAtSteadyUs", 0, &presented_at_steady_us) ||
        !GetOptionalUtf8(env, GetProp(env, argv[1], "trackSid"), &track_sid)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    cohavora_frame_presentation_v1 pres{};
    pres.struct_size = sizeof(pres);
    pres.frame_id = static_cast<uint32_t>(frame_id);
    pres.status = static_cast<int32_t>(status);
    pres.source = static_cast<int32_t>(source);
    pres.present_id = present_id;
    pres.present_refresh_count = present_refresh_count;
    pres.sync_refresh_count = sync_refresh_count;
    pres.presented_at_steady_us = presented_at_steady_us;
    pres.track_sid = track_sid.empty() ? nullptr : track_sid.c_str();
    return MakeInt32(env, cohavora_room_report_frame_presentation_v1(room, &pres));
}

// -------------------------------------------------------------------------
// Media Sources, Frames, & Publishing
// -------------------------------------------------------------------------
void CleanupVideoSourceBoxHolder(void* p) {
    auto* h = static_cast<std::shared_ptr<SafeVideoSourceBox>*>(p);
    cohavora_video_source* destroyed = nullptr;
    if (h && *h) {
        std::lock_guard<std::mutex> lock((*h)->mutex);
        if ((*h)->source) {
            destroyed = (*h)->source;
            (*h)->source = nullptr;
            cohavora_video_source_destroy(destroyed);
        }
    }
    delete h;
    if (destroyed) {
        NotifyCameraPreviewVideoSourceDestroyed(destroyed);
    }
}

napi_value WrapVideoSourceHandle(napi_env env, cohavora_video_source* src) {
    if (!src) return MakeNull(env);
    auto safe_box = std::make_shared<SafeVideoSourceBox>();
    safe_box->source = src;
    auto* holder = new (std::nothrow) std::shared_ptr<SafeVideoSourceBox>(std::move(safe_box));
    if (!holder) {
        cohavora_video_source_destroy(src);
        return MakeNull(env);
    }
    napi_value wrapped = WrapHandle(env, HandleMagic::kVideoSource, holder, &CleanupVideoSourceBoxHolder);
    if (!wrapped) {
        CleanupVideoSourceBoxHolder(holder);
        return MakeNull(env);
    }
    return wrapped;
}

napi_value NapiVideoSourceCreate(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    napi_value out = nullptr;
    napi_create_object(env, &out);
    if (argc < 3) {
        SetProp(env, out, "status", MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT));
        SetProp(env, out, "source", MakeNull(env));
        return out;
    }
    auto* rt_box = UnwrapHandle<KernelRuntimeBox>(env, argv[0], HandleMagic::kKernelRuntime);
    int32_t w = 0;
    int32_t h = 0;
    if (!rt_box || !rt_box->runtime || !GetInt32(env, argv[1], &w) || !GetInt32(env, argv[2], &h)) {
        SetProp(env, out, "status", MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT));
        SetProp(env, out, "source", MakeNull(env));
        return out;
    }
    cohavora_video_source* src = nullptr;
    const cohavora_status st = cohavora_video_source_create(rt_box->runtime, w, h, &src);
    SetProp(env, out, "status", MakeInt32(env, st));
    SetProp(env, out, "source", (st == COHAVORA_STATUS_OK && src)
        ? WrapVideoSourceHandle(env, src)
        : MakeNull(env));
    return out;
}

bool FillVideoFrameViewFromNapi(napi_env env, napi_value frame_obj, cohavora_video_frame_view& view) {
    view = {};
    view.struct_size = sizeof(view);
    view.pixel_format = GetPropUint32(env, frame_obj, "pixelFormat", COHAVORA_PIXEL_FORMAT_I420);
    view.width = GetPropUint32(env, frame_obj, "width", 0);
    view.height = GetPropUint32(env, frame_obj, "height", 0);
    view.rotation_degrees = GetPropUint32(env, frame_obj, "rotationDegrees", 0);
    view.color_matrix = GetPropUint32(env, frame_obj, "colorMatrix", 0);
    view.color_range = GetPropUint32(env, frame_obj, "colorRange", 0);
    view.timestamp_us = GetPropInt64(env, frame_obj, "timestampUs", 0);

    napi_value planes_val = GetProp(env, frame_obj, "planes");
    bool is_arr = false;
    if (planes_val && napi_is_array(env, planes_val, &is_arr) == napi_ok && is_arr) {
        uint32_t count = 0;
        napi_get_array_length(env, planes_val, &count);
        if (count > 3) return false;
        view.plane_count = count;
        for (uint32_t i = 0; i < count; ++i) {
            napi_value p_obj = nullptr;
            if (napi_get_element(env, planes_val, i, &p_obj) != napi_ok || !p_obj) {
                return false;
            }
            const uint8_t* data = nullptr;
            size_t byte_count = 0;
            if (!BorrowByteSpan(env, GetProp(env, p_obj, "data"), &data, &byte_count)) {
                return false;
            }
            view.planes[i].data = data;
            view.planes[i].byte_count = static_cast<uint32_t>(byte_count);
            view.planes[i].stride_bytes = GetPropUint32(env, p_obj, "strideBytes", 0);
            view.planes[i].width_samples = GetPropUint32(env, p_obj, "widthSamples", 0);
            view.planes[i].height_samples = GetPropUint32(env, p_obj, "heightSamples", 0);
        }
    }
    return true;
}

bool ParseNapiVideoMetadata(napi_env env, napi_value meta_val,
                            cohavora_video_frame_metadata& out, bool& has_meta) {
    has_meta = false;
    if (!meta_val || IsNullOrUndefined(env, meta_val)) return true;
    napi_valuetype vt = napi_undefined;
    if (napi_typeof(env, meta_val, &vt) != napi_ok || vt != napi_object) return false;
    out = {};
    out.struct_size = sizeof(out);
    out.has_user_timestamp_us = GetPropBool(env, meta_val, "hasUserTimestampUs", false) ? 1u : 0u;
    out.user_timestamp_us = GetPropUint64(env, meta_val, "userTimestampUs", 0);
    out.has_frame_id = GetPropBool(env, meta_val, "hasFrameId", false) ? 1u : 0u;
    out.frame_id = GetPropUint32(env, meta_val, "frameId", 0);
    napi_value ud_val = GetProp(env, meta_val, "userData");
    if (ud_val && !IsNullOrUndefined(env, ud_val)) {
        const uint8_t* bytes = nullptr;
        size_t len = 0;
        if (!BorrowByteSpan(env, ud_val, &bytes, &len) || len > 232) {
            return false;
        }
        out.user_data = bytes;
        out.user_data_len = static_cast<uint32_t>(len);
    }
    has_meta = (out.has_user_timestamp_us != 0 || out.has_frame_id != 0 || out.user_data_len > 0);
    return true;
}

napi_value NapiVideoSourcePushFrame(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    auto v_box = ExtractVideoSourceBox(env, argv[0]);
    if (!v_box || IsNullOrUndefined(env, argv[1])) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    cohavora_video_frame_view view{};
    if (!FillVideoFrameViewFromNapi(env, argv[1], view)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    std::lock_guard<std::mutex> lock(v_box->mutex);
    if (!v_box->source) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_video_source_push_frame(v_box->source, &view));
}

napi_value NapiVideoSourcePushFrameWithMetadata(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    auto v_box = ExtractVideoSourceBox(env, argv[0]);
    if (!v_box || IsNullOrUndefined(env, argv[1])) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    cohavora_video_frame_view view{};
    if (!FillVideoFrameViewFromNapi(env, argv[1], view)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    cohavora_video_frame_metadata meta{};
    bool has_meta = false;
    if (argc >= 3 && !ParseNapiVideoMetadata(env, argv[2], meta, has_meta)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    std::lock_guard<std::mutex> lock(v_box->mutex);
    if (!v_box->source) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_video_source_push_frame_with_metadata(
        v_box->source, &view, has_meta ? &meta : nullptr));
}

napi_value NapiEncodedVideoSourceCreate(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    napi_value out = nullptr;
    napi_create_object(env, &out);
    if (argc < 4) {
        SetProp(env, out, "status", MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT));
        SetProp(env, out, "source", MakeNull(env));
        return out;
    }
    auto* rt_box = UnwrapHandle<KernelRuntimeBox>(env, argv[0], HandleMagic::kKernelRuntime);
    int32_t w = 0;
    int32_t h = 0;
    std::string codec;
    if (!rt_box || !rt_box->runtime || !GetInt32(env, argv[1], &w) ||
        !GetInt32(env, argv[2], &h) || !GetUtf8(env, argv[3], &codec)) {
        SetProp(env, out, "status", MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT));
        SetProp(env, out, "source", MakeNull(env));
        return out;
    }
    cohavora_video_source* src = nullptr;
    const cohavora_status st = cohavora_encoded_video_source_create(
        rt_box->runtime, w, h, codec.c_str(), &src);
    SetProp(env, out, "status", MakeInt32(env, st));
    SetProp(env, out, "source", (st == COHAVORA_STATUS_OK && src)
        ? WrapVideoSourceHandle(env, src)
        : MakeNull(env));
    return out;
}

napi_value NapiEncodedVideoSourcePush(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    auto v_box = ExtractVideoSourceBox(env, argv[0]);
    if (!v_box || IsNullOrUndefined(env, argv[1])) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const uint8_t* data = nullptr;
    size_t data_len = 0;
    if (!BorrowByteSpan(env, GetProp(env, argv[1], "data"), &data, &data_len) ||
        data_len == 0 || data_len > UINT32_MAX) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    cohavora_video_frame_metadata meta{};
    bool has_meta = false;
    if (!ParseNapiVideoMetadata(env, GetProp(env, argv[1], "metadata"), meta, has_meta)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    cohavora_encoded_video_packet pkt{};
    pkt.struct_size = sizeof(pkt);
    pkt.rtp_timestamp = GetPropUint32(env, argv[1], "rtpTimestamp", 0);
    pkt.data = data;
    pkt.data_len = static_cast<uint32_t>(data_len);
    pkt.encoded_width = GetPropInt32(env, argv[1], "encodedWidth", 0);
    pkt.timestamp_us = GetPropInt64(env, argv[1], "timestampUs", 0);
    pkt.encoded_height = GetPropInt32(env, argv[1], "encodedHeight", 0);
    pkt.rotation_degrees = GetPropUint32(env, argv[1], "rotationDegrees", 0);
    pkt.is_key_frame = GetPropBool(env, argv[1], "isKeyFrame", false) ? 1u : 0u;
    pkt.metadata = has_meta ? &meta : nullptr;
    std::lock_guard<std::mutex> lock(v_box->mutex);
    if (!v_box->source) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_encoded_video_source_push(v_box->source, &pkt));
}

napi_value NapiEncodedVideoSourceTakeFeedback(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto v_box = argc >= 1 ? ExtractVideoSourceBox(env, argv[0]) : nullptr;
    cohavora_encoded_video_feedback fb{};
    fb.struct_size = sizeof(fb);
    cohavora_status st = COHAVORA_STATUS_INVALID_ARGUMENT;
    if (v_box) {
        std::lock_guard<std::mutex> lock(v_box->mutex);
        if (v_box->source) {
            st = cohavora_encoded_video_source_take_feedback(v_box->source, &fb);
        }
    }
    napi_value out = nullptr;
    napi_create_object(env, &out);
    SetProp(env, out, "status", MakeInt32(env, st));
    if (st == COHAVORA_STATUS_OK) {
        napi_value fb_obj = nullptr;
        napi_create_object(env, &fb_obj);
        SetProp(env, fb_obj, "requestKeyFrame", MakeBool(env, fb.request_key_frame != 0));
        SetProp(env, fb_obj, "hasTargetBitrateBps", MakeBool(env, fb.has_target_bitrate_bps != 0));
        SetProp(env, fb_obj, "targetBitrateBps", MakeUint32(env, fb.target_bitrate_bps));
        SetProp(env, fb_obj, "hasTargetFps", MakeBool(env, fb.has_target_fps != 0));
        SetProp(env, fb_obj, "targetFps", MakeDouble(env, fb.target_fps));
        SetProp(env, out, "feedback", fb_obj);
    } else {
        SetProp(env, out, "feedback", MakeNull(env));
    }
    return out;
}

napi_value NapiVideoSourceMuteOnReconnect(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (auto v_box = ExtractVideoSourceBox(env, argv[0])) {
            std::lock_guard<std::mutex> lock(v_box->mutex);
            if (v_box->source) {
                cohavora_video_source_mute_on_reconnect(v_box->source);
            }
        }
    }
    return MakeUndefined(env);
}

napi_value NapiVideoSourceDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (void* holder = ClearHandle(env, argv[0], HandleMagic::kVideoSource)) {
            CleanupVideoSourceBoxHolder(holder);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiAudioSourceCreate(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    napi_value out = nullptr;
    napi_create_object(env, &out);
    if (argc < 4) {
        SetProp(env, out, "status", MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT));
        SetProp(env, out, "source", MakeNull(env));
        return out;
    }
    auto* rt_box = UnwrapHandle<KernelRuntimeBox>(env, argv[0], HandleMagic::kKernelRuntime);
    int32_t rate = 0;
    int32_t ch = 0;
    int32_t q_ms = 0;
    if (!rt_box || !rt_box->runtime || !GetInt32(env, argv[1], &rate) ||
        !GetInt32(env, argv[2], &ch) || !GetInt32(env, argv[3], &q_ms)) {
        SetProp(env, out, "status", MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT));
        SetProp(env, out, "source", MakeNull(env));
        return out;
    }
    cohavora_audio_source* src = nullptr;
    const cohavora_status st = cohavora_audio_source_create(rt_box->runtime, rate, ch, q_ms, &src);
    SetProp(env, out, "status", MakeInt32(env, st));
    if (st == COHAVORA_STATUS_OK && src) {
        auto safe_box = std::make_shared<SafeAudioSourceBox>();
        safe_box->source = src;
        auto* holder = new (std::nothrow) std::shared_ptr<SafeAudioSourceBox>(std::move(safe_box));
        SetProp(env, out, "source", holder
            ? WrapHandle(env, HandleMagic::kAudioSource, holder, [](void* p) {
                auto* h = static_cast<std::shared_ptr<SafeAudioSourceBox>*>(p);
                if (h && *h) {
                    std::lock_guard<std::mutex> lock((*h)->mutex);
                    if ((*h)->source) {
                        cohavora_audio_source_destroy((*h)->source);
                        (*h)->source = nullptr;
                    }
                }
                delete h;
            })
            : MakeNull(env));
    } else {
        SetProp(env, out, "source", MakeNull(env));
    }
    return out;
}

napi_value NapiAudioSourcePushPcm(napi_env env, napi_callback_info info) {
    size_t argc = 6;
    napi_value argv[6]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 6) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    auto a_box = ExtractAudioSourceBox(env, argv[0]);
    const uint8_t* ptr = nullptr;
    size_t bytes_len = 0;
    int32_t samples_per_ch = 0;
    int32_t rate = 0;
    int32_t ch = 0;
    int32_t timeout_ms = 0;
    if (!a_box || !BorrowByteSpan(env, argv[1], &ptr, &bytes_len) ||
        !GetInt32(env, argv[2], &samples_per_ch) || !GetInt32(env, argv[3], &rate) ||
        !GetInt32(env, argv[4], &ch) || !GetInt32(env, argv[5], &timeout_ms)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    if (samples_per_ch < 0 || ch <= 0 ||
        bytes_len < static_cast<size_t>(samples_per_ch) * static_cast<size_t>(ch) * sizeof(int16_t)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    cohavora_audio_frame_view view{};
    view.struct_size = sizeof(view);
    view.samples = reinterpret_cast<const int16_t*>(ptr);
    view.samples_per_channel = static_cast<size_t>(samples_per_ch);
    view.sample_rate = rate;
    view.num_channels = ch;
    std::lock_guard<std::mutex> lock(a_box->mutex);
    if (!a_box->source) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_audio_source_push_pcm(a_box->source, &view, timeout_ms));
}

napi_value NapiAudioSourceMuteOnReconnect(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (auto a_box = ExtractAudioSourceBox(env, argv[0])) {
            std::lock_guard<std::mutex> lock(a_box->mutex);
            if (a_box->source) {
                cohavora_audio_source_mute_on_reconnect(a_box->source);
            }
        }
    }
    return MakeUndefined(env);
}

napi_value NapiAudioSourceDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* holder = static_cast<std::shared_ptr<SafeAudioSourceBox>*>(
            ClearHandle(env, argv[0], HandleMagic::kAudioSource));
        if (holder) {
            if (*holder) {
                std::lock_guard<std::mutex> lock((*holder)->mutex);
                if ((*holder)->source) {
                    cohavora_audio_source_destroy((*holder)->source);
                    (*holder)->source = nullptr;
                }
            }
            delete holder;
        }
    }
    return MakeUndefined(env);
}

napi_value NapiVideoFrameGetView(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* frame = argc >= 1 ? UnwrapHandle<cohavora_video_frame>(env, argv[0], HandleMagic::kVideoFrame) : nullptr;
    cohavora_video_frame_view v{};
    v.struct_size = sizeof(v);
    if (!frame || cohavora_video_frame_get_view(frame, &v) != COHAVORA_STATUS_OK) {
        return MakeNull(env);
    }
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "pixelFormat", MakeUint32(env, v.pixel_format));
    SetProp(env, obj, "width", MakeUint32(env, v.width));
    SetProp(env, obj, "height", MakeUint32(env, v.height));
    SetProp(env, obj, "rotationDegrees", MakeUint32(env, v.rotation_degrees));
    SetProp(env, obj, "colorMatrix", MakeUint32(env, v.color_matrix));
    SetProp(env, obj, "colorRange", MakeUint32(env, v.color_range));
    SetProp(env, obj, "timestampUs", MakeInt64Number(env, v.timestamp_us));
    SetProp(env, obj, "hasNativeDescriptor", MakeBool(env, v.has_native_descriptor != 0));
    napi_value planes = nullptr;
    const uint32_t pc = v.plane_count <= 3 ? v.plane_count : 0;
    napi_create_array_with_length(env, pc, &planes);
    for (uint32_t i = 0; i < pc; ++i) {
        napi_value p_obj = nullptr;
        napi_create_object(env, &p_obj);
        SetProp(env, p_obj, "data", MakeUint8Array(env, v.planes[i].data, v.planes[i].byte_count));
        SetProp(env, p_obj, "strideBytes", MakeUint32(env, v.planes[i].stride_bytes));
        SetProp(env, p_obj, "widthSamples", MakeUint32(env, v.planes[i].width_samples));
        SetProp(env, p_obj, "heightSamples", MakeUint32(env, v.planes[i].height_samples));
        napi_set_element(env, planes, i, p_obj);
    }
    SetProp(env, obj, "planes", planes);
    return obj;
}

napi_value NapiVideoFrameGetMetadata(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* frame = argc >= 1 ? UnwrapHandle<cohavora_video_frame>(env, argv[0], HandleMagic::kVideoFrame) : nullptr;
    cohavora_video_frame_metadata meta{};
    meta.struct_size = sizeof(meta);
    if (!frame || cohavora_video_frame_get_metadata(frame, &meta) != COHAVORA_STATUS_OK) {
        return MakeNull(env);
    }
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "hasUserTimestampUs", MakeBool(env, meta.has_user_timestamp_us != 0));
    SetProp(env, obj, "userTimestampUs", MakeUint64Number(env, meta.user_timestamp_us));
    SetProp(env, obj, "hasFrameId", MakeBool(env, meta.has_frame_id != 0));
    SetProp(env, obj, "frameId", MakeUint32(env, meta.frame_id));
    SetProp(env, obj, "userData", meta.user_data_len > 0 && meta.user_data
        ? MakeUint8Array(env, meta.user_data, meta.user_data_len)
        : MakeNull(env));
    return obj;
}

napi_value NapiVideoFrameCopyI420(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* frame = argc >= 1 ? UnwrapHandle<cohavora_video_frame>(env, argv[0], HandleMagic::kVideoFrame) : nullptr;
    cohavora_video_frame* copy = frame ? cohavora_video_frame_copy_i420(frame) : nullptr;
    return WrapHandle(
        env, HandleMagic::kVideoFrame, copy,
        [](void* p) { cohavora_video_frame_release(static_cast<cohavora_video_frame*>(p)); });
}

napi_value NapiVideoFrameRetain(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* frame = argc >= 1 ? UnwrapHandle<cohavora_video_frame>(env, argv[0], HandleMagic::kVideoFrame) : nullptr;
    return WrapHandle(
        env, HandleMagic::kVideoFrame, cohavora_video_frame_retain(frame),
        [](void* p) { cohavora_video_frame_release(static_cast<cohavora_video_frame*>(p)); });
}

napi_value NapiVideoFrameRelease(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* frame = static_cast<cohavora_video_frame*>(
            ClearHandle(env, argv[0], HandleMagic::kVideoFrame));
        if (frame) cohavora_video_frame_release(frame);
    }
    return MakeUndefined(env);
}

napi_value NapiRoomSetMediaCallbacks(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    RoomBox* box = argc >= 1 ? GetRoomBox(env, argv[0]) : nullptr;
    if (!box) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    {
        std::lock_guard<std::mutex> lock(box->cb_mutex);
        box->ReleaseMediaCallbacks();
    }

    if (argc < 2 || IsNullOrUndefined(env, argv[1])) {
        // Keep C++ callback active so XComponent track bindings still render without JS listeners!
        cohavora_room_media_callbacks_v2 cb{};
        cb.struct_size = sizeof(cb);
        cb.user_data = box;
        cb.on_remote_video_frame = &OnRemoteVideoFrame;
        cohavora_room_set_remote_voice_activity_callback_v2(box->room, nullptr, nullptr);
        return MakeInt32(env, cohavora_room_set_media_callbacks_v2(box->room, &cb));
    }

    napi_value cbs = argv[1];
    cohavora_room_media_callbacks_v2 cb{};
    cohavora_remote_voice_activity_v2_fn activity = nullptr;
    cb.struct_size = sizeof(cb);
    cb.user_data = box;
    cb.on_remote_video_frame = &OnRemoteVideoFrame;

    {
        std::lock_guard<std::mutex> lock(box->cb_mutex);
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onRemoteTrackSubscribed"),
                                     "lk_track_sub", &CallTrackSubscribedJs, nullptr,
                                     &box->on_remote_track_sub)) {
            cb.on_remote_track_subscribed = &OnRemoteTrackSub;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onRemoteTrackUnsubscribed"),
                                     "lk_track_unsub", &CallTrackUnsubscribedJs, nullptr,
                                     &box->on_remote_track_unsub)) {
            cb.on_remote_track_unsubscribed = &OnRemoteTrackUnsub;
        }
        if (GetPropBool(env, cbs, "deliverVideoFramesToJs", false) &&
            CreateThreadsafeCallback(env, GetProp(env, cbs, "onRemoteVideoFrame"),
                                     "lk_remote_video", &CallRemoteVideoFrameJs, nullptr,
                                     &box->on_remote_video, 8)) {
            box->deliver_video_to_js.store(true, std::memory_order_release);
        }
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onRemoteAudioFrame"),
                                     "lk_remote_audio", &CallRemoteAudioFrameJs, nullptr,
                                     &box->on_remote_audio, 8)) {
            cb.on_remote_audio_frame = &OnRemoteAudioFrame;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onRemoteVoiceActivity"),
                                     "lk_remote_voice", &CallRemoteVoiceActivityJs, nullptr,
                                     &box->on_remote_voice_activity, 128)) {
            activity = &OnRemoteVoiceActivity;
        }
    }
    const bool deliver_audio = GetPropBool(env, cbs, "deliverAudioFramesToJs", true);
    cohavora_room_set_remote_audio_pcm_enabled(box->room, deliver_audio ? 1u : 0u);
    const auto status = cohavora_room_set_media_callbacks_v2(box->room, &cb);
    if (status != COHAVORA_STATUS_OK) return MakeInt32(env, status);
    return MakeInt32(env, cohavora_room_set_remote_voice_activity_callback_v2(
        box->room, activity, activity ? box : nullptr));
}

napi_value NapiRoomSetRemoteAudioPcmEnabled(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    bool enabled = false;
    if (!room || !GetBool(env, argv[1], &enabled)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_room_set_remote_audio_pcm_enabled(room, enabled ? 1u : 0u));
}

napi_value NapiRoomSetParticipantVolume(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    std::string identity;
    double volume = 1.0;
    if (!room || !GetUtf8(env, argv[1], &identity) || identity.empty() || !GetDouble(env, argv[2], &volume)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_room_set_participant_volume(room, identity.c_str(), volume));
}

napi_value NapiRoomSetParticipantMuted(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    std::string identity;
    bool muted = false;
    if (!room || !GetUtf8(env, argv[1], &identity) || identity.empty() || !GetBool(env, argv[2], &muted)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_room_set_participant_muted(room, identity.c_str(), muted ? 1u : 0u));
}

napi_value NapiRoomPublishVideoTrackAsync(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 4) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    RoomBox* box = GetRoomBox(env, argv[0]);
    cohavora_room* room = box ? box->room : nullptr;
    auto v_box = ExtractVideoSourceBox(env, argv[1]);
    if (!room || !v_box) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    std::string track_name;
    std::string video_codec;
    cohavora_video_publish_options opts{};
    kernel_c_detail::RawVideoPublishLimits limits;
    opts.struct_size = sizeof(opts);
    if (!IsNullOrUndefined(env, argv[2])) {
        if (!ReadOptionalStrictUint32(env, argv[2], "fps", 0, &limits.fps) ||
            !ReadOptionalStrictUint32(env, argv[2], "maxBitrateBps", 0, &limits.max_bitrate_bps) ||
            !limits.valid()) {
            return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
        }
        opts.source = GetPropInt32(env, argv[2], "source", COHAVORA_TRACK_SOURCE_CAMERA);
        track_name = GetPropString(env, argv[2], "trackName");
        video_codec = GetPropString(env, argv[2], "videoCodec");
        opts.track_name = track_name.empty() ? nullptr : track_name.c_str();
        opts.video_codec = video_codec.empty() ? nullptr : video_codec.c_str();
        opts.simulcast = GetPropBool(env, argv[2], "simulcast", true) ? 1 : 0;
        opts.frame_metadata_flags = static_cast<uint8_t>(
            GetPropUint32(env, argv[2], "frameMetadataFlags", 0));
        opts.encoder_backend = static_cast<uint8_t>(
            GetPropUint32(env, argv[2], "encoderBackend", COHAVORA_VIDEO_ENCODER_BACKEND_DEFAULT));
    }

    auto* ctx = new (std::nothrow) CompletionContext{};
    if (!ctx) return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    ctx->is_track_publish = true;
    if (!CreateThreadsafeCallback(env, argv[3], "lk_pub_video", &CallCompletionJs, ctx, &ctx->tsfn)) {
        delete ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    RegisterPendingCompletion(box->pending_completions, ctx);
    cohavora_status st = COHAVORA_STATUS_INVALID_ARGUMENT;
    {
        std::lock_guard<std::mutex> lock(v_box->mutex);
        if (v_box->source) {
            st = kernel_c_detail::PublishVideoTrackAsync(
                room, v_box->source, &opts, limits, &OnTrackPublishStatic, ctx);
        }
    }
    COHAVORA_OHOS_LOGI(
        "NapiRoomPublishVideoTrackAsync: name=%{public}s src=%{public}d codec=%{public}s simulcast=%{public}d st=%{public}d",
        track_name.c_str(), opts.source, video_codec.c_str(), opts.simulcast, static_cast<int>(st));
    if (st != COHAVORA_STATUS_OK && ClaimPendingCompletion(ctx)) {
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
    return MakeInt32(env, st);
}

napi_value NapiRoomPublishAudioTrackAsync(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 4) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    RoomBox* box = GetRoomBox(env, argv[0]);
    cohavora_room* room = box ? box->room : nullptr;
    auto a_box = ExtractAudioSourceBox(env, argv[1]);
    if (!room || !a_box) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    std::string track_name;
    std::string codec;
    cohavora_audio_publish_options opts{};
    opts.struct_size = sizeof(opts);
    if (!IsNullOrUndefined(env, argv[2])) {
        opts.source = GetPropInt32(env, argv[2], "source", COHAVORA_TRACK_SOURCE_MICROPHONE);
        track_name = GetPropString(env, argv[2], "trackName");
        codec = GetPropString(env, argv[2], "codec");
        opts.track_name = track_name.empty() ? nullptr : track_name.c_str();
        opts.codec = codec.empty() ? nullptr : codec.c_str();
        opts.max_bitrate_bps = GetPropInt32(env, argv[2], "maxBitrateBps", 0);
        opts.dtx = GetPropBool(env, argv[2], "dtx", true) ? 1 : 0;
        opts.red = GetPropBool(env, argv[2], "red", true) ? 1 : 0;
    }

    auto* ctx = new (std::nothrow) CompletionContext{};
    if (!ctx) return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    ctx->is_track_publish = true;
    if (!CreateThreadsafeCallback(env, argv[3], "lk_pub_audio", &CallCompletionJs, ctx, &ctx->tsfn)) {
        delete ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    RegisterPendingCompletion(box->pending_completions, ctx);
    cohavora_status st = COHAVORA_STATUS_INVALID_ARGUMENT;
    {
        std::lock_guard<std::mutex> lock(a_box->mutex);
        if (a_box->source) {
            st = cohavora_room_publish_audio_track_async(
                room, a_box->source, &opts, &OnTrackPublishStatic, ctx);
        }
    }
    COHAVORA_OHOS_LOGI(
        "NapiRoomPublishAudioTrackAsync: name=%{public}s src=%{public}d st=%{public}d",
        track_name.c_str(), opts.source, static_cast<int>(st));
    if (st != COHAVORA_STATUS_OK && ClaimPendingCompletion(ctx)) {
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
    return MakeInt32(env, st);
}

napi_value NapiRoomUnpublishTrackAsync(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    RoomBox* box = GetRoomBox(env, argv[0]);
    cohavora_room* room = box ? box->room : nullptr;
    std::string track_sid;
    if (!room || !GetUtf8(env, argv[1], &track_sid)) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    auto* ctx = new (std::nothrow) CompletionContext{};
    if (!ctx) return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    if (!CreateThreadsafeCallback(env, argv[2], "lk_unpub", &CallCompletionJs, ctx, &ctx->tsfn)) {
        delete ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    RegisterPendingCompletion(box->pending_completions, ctx);
    const cohavora_status st = cohavora_room_unpublish_track_async(
        room, track_sid.c_str(), &OnCompletionStatic, ctx);
    if (st != COHAVORA_STATUS_OK && ClaimPendingCompletion(ctx)) {
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
    return MakeInt32(env, st);
}

napi_value NapiRoomSetLocalTrackMutedAsync(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 4) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    RoomBox* box = GetRoomBox(env, argv[0]);
    cohavora_room* room = box ? box->room : nullptr;
    std::string sid;
    bool muted = false;
    if (!room || !GetUtf8(env, argv[1], &sid) || !GetBool(env, argv[2], &muted)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* ctx = new (std::nothrow) CompletionContext{};
    if (!ctx) return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    if (!CreateThreadsafeCallback(env, argv[3], "lk_mute_track", &CallCompletionJs, ctx, &ctx->tsfn)) {
        delete ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    RegisterPendingCompletion(box->pending_completions, ctx);
    const cohavora_status st = cohavora_room_set_local_track_muted_async(
        room, sid.c_str(), muted ? 1 : 0, &OnCompletionStatic, ctx);
    if (st != COHAVORA_STATUS_OK && ClaimPendingCompletion(ctx)) {
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
    return MakeInt32(env, st);
}

napi_value NapiRoomSetLocalAudioMutedAsync(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 4) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    RoomBox* box = GetRoomBox(env, argv[0]);
    cohavora_room* room = box ? box->room : nullptr;
    auto a_box = ExtractAudioSourceBox(env, argv[1]);
    bool muted = false;
    if (!room || !a_box || !GetBool(env, argv[2], &muted)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* ctx = new (std::nothrow) CompletionContext{};
    if (!ctx) return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    if (!CreateThreadsafeCallback(env, argv[3], "lk_mute_audio", &CallCompletionJs, ctx, &ctx->tsfn)) {
        delete ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    RegisterPendingCompletion(box->pending_completions, ctx);
    cohavora_status st = COHAVORA_STATUS_INVALID_ARGUMENT;
    {
        std::lock_guard<std::mutex> lock(a_box->mutex);
        if (a_box->source) {
            st = cohavora_room_set_local_audio_muted_async(
                room, a_box->source, muted ? 1 : 0, &OnCompletionStatic, ctx);
        }
    }
    if (st != COHAVORA_STATUS_OK && ClaimPendingCompletion(ctx)) {
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
    return MakeInt32(env, st);
}

napi_value NapiRoomSetLocalVideoMutedAsync(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 4) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    RoomBox* box = GetRoomBox(env, argv[0]);
    cohavora_room* room = box ? box->room : nullptr;
    auto v_box = ExtractVideoSourceBox(env, argv[1]);
    bool muted = false;
    if (!room || !v_box || !GetBool(env, argv[2], &muted)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* ctx = new (std::nothrow) CompletionContext{};
    if (!ctx) return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    if (!CreateThreadsafeCallback(env, argv[3], "lk_mute_video", &CallCompletionJs, ctx, &ctx->tsfn)) {
        delete ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    RegisterPendingCompletion(box->pending_completions, ctx);
    cohavora_status st = COHAVORA_STATUS_INVALID_ARGUMENT;
    {
        std::lock_guard<std::mutex> lock(v_box->mutex);
        if (v_box->source) {
            st = cohavora_room_set_local_video_muted_async(
                room, v_box->source, muted ? 1 : 0, &OnCompletionStatic, ctx);
        }
    }
    if (st != COHAVORA_STATUS_OK && ClaimPendingCompletion(ctx)) {
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
    return MakeInt32(env, st);
}

napi_value NapiRoomSetAudioOutputMuted(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;
    bool muted = false;
    if (!room || argc < 2 || !GetBool(env, argv[1], &muted)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_room_set_audio_output_muted(room, muted ? 1 : 0));
}

napi_value NapiRoomIsAudioOutputMuted(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;
    uint8_t muted = 0;
    const cohavora_status st = room
        ? cohavora_room_is_audio_output_muted(room, &muted)
        : COHAVORA_STATUS_INVALID_ARGUMENT;
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "muted", MakeBool(env, muted != 0));
    return obj;
}

// -------------------------------------------------------------------------
// Remote Media Plan / Viewport
// -------------------------------------------------------------------------
napi_value NapiRoomConfigureRemoteMediaPlan(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    RoomBox* box = GetRoomBox(env, argv[0]);
    if (!box || IsNullOrUndefined(env, argv[1])) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    cohavora_remote_media_plan_config cfg{};
    cfg.struct_size = sizeof(cfg);
    cfg.video_budget = GetPropUint32(env, argv[1], "videoBudget", 4);
    cfg.default_grid_page_size = GetPropUint32(env, argv[1], "defaultGridPageSize", 4);
    cfg.sidebar_limit = GetPropUint32(env, argv[1], "sidebarLimit", 4);
    cfg.coalesce_window_ms = GetPropUint32(env, argv[1], "coalesceWindowMs", 150);

    {
        std::lock_guard<std::mutex> lock(box->cb_mutex);
        box->ReleaseRemotePlanCallbacks();
    }

    cohavora_remote_media_callbacks_v2 cb{};
    cb.struct_size = sizeof(cb);
    cb.user_data = box;
    if (argc >= 3 && !IsNullOrUndefined(env, argv[2])) {
        std::lock_guard<std::mutex> lock(box->cb_mutex);
        if (CreateThreadsafeCallback(env, GetProp(env, argv[2], "onPlanApplied"),
                                     "lk_plan_applied", &CallPlanAppliedJs, nullptr,
                                     &box->on_plan_applied)) {
            cb.on_plan_applied = &OnPlanAppliedStatic;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, argv[2], "onCatalogChanged"),
                                     "lk_catalog_changed", &CallCatalogChangedJs, nullptr,
                                     &box->on_catalog_changed)) {
            cb.on_catalog_changed = &OnCatalogChangedStatic;
        }
    }
    return MakeInt32(env, cohavora_room_configure_remote_media_plan_v2(box->room, &cfg, &cb));
}

napi_value NapiRoomUpdateRemoteMediaPlanBudget(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    if (!room || IsNullOrUndefined(env, argv[1])) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const uint32_t video_budget = GetPropUint32(env, argv[1], "videoBudget", 0);
    const uint32_t default_grid_page_size = GetPropUint32(env, argv[1], "defaultGridPageSize", 0);
    const uint32_t sidebar_limit = GetPropUint32(env, argv[1], "sidebarLimit", 0);
    return MakeInt32(env, cohavora_room_update_remote_media_plan_budget(
        room, video_budget, default_grid_page_size, sidebar_limit));
}

napi_value NapiRoomSubmitViewportIntent(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    if (!room || IsNullOrUndefined(env, argv[1])) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    napi_value obj = argv[1];
    cohavora_viewport_intent intent{};
    intent.struct_size = sizeof(intent);
    intent.view_revision = GetPropUint64(env, obj, "viewRevision", 0);
    intent.layout_mode = GetPropInt32(env, obj, "layoutMode", COHAVORA_VIDEO_LAYOUT_AUTO);
    intent.speaker_layout = GetPropInt32(env, obj, "speakerLayout", COHAVORA_SPEAKER_LAYOUT_RIGHT);
    intent.stage_content = GetPropInt32(env, obj, "stageContent", COHAVORA_STAGE_CONTENT_VIDEO);
    intent.page = GetPropUint32(env, obj, "page", 0);
    intent.page_size = GetPropUint32(env, obj, "pageSize", 4);
    intent.stage_width = GetPropInt32(env, obj, "stageWidth", 0);
    intent.stage_height = GetPropInt32(env, obj, "stageHeight", 0);
    intent.device_pixel_ratio = GetPropDouble(env, obj, "devicePixelRatio", 1.0);
    intent.remote_video_enabled = GetPropBool(env, obj, "remoteVideoEnabled", true) ? 1 : 0;
    intent.window_visible = GetPropBool(env, obj, "windowVisible", true) ? 1 : 0;
    intent.minimized = GetPropBool(env, obj, "minimized", false) ? 1 : 0;
    intent.speaking_only = GetPropBool(env, obj, "speakingOnly", false) ? 1 : 0;
    intent.local_participant_present = GetPropBool(env, obj, "localParticipantPresent", false) ? 1 : 0;
    intent.local_screen_share_present = GetPropBool(env, obj, "localScreenSharePresent", false) ? 1 : 0;
    intent.pinned_local_target = GetPropInt32(env, obj, "pinnedLocalTarget", COHAVORA_LOCAL_VIDEO_NONE);

    std::string pinned_id;
    std::string pinned_sid;
    if (napi_value pinned = GetProp(env, obj, "pinned"); pinned && !IsNullOrUndefined(env, pinned)) {
        pinned_id = GetPropString(env, pinned, "participantIdentity");
        pinned_sid = GetPropString(env, pinned, "publicationSid");
        intent.pinned.participant_identity = pinned_id.empty() ? nullptr : pinned_id.c_str();
        intent.pinned.publication_sid = pinned_sid.empty() ? nullptr : pinned_sid.c_str();
        intent.pinned.preferred_source = GetPropInt32(env, pinned, "preferredSource", 0);
    }

    std::string sel_id;
    std::string sel_sid;
    if (napi_value sel = GetProp(env, obj, "selectedShare"); sel && !IsNullOrUndefined(env, sel)) {
        sel_id = GetPropString(env, sel, "participantIdentity");
        sel_sid = GetPropString(env, sel, "publicationSid");
        intent.selected_share.participant_identity = sel_id.empty() ? nullptr : sel_id.c_str();
        intent.selected_share.publication_sid = sel_sid.empty() ? nullptr : sel_sid.c_str();
        intent.selected_share.preferred_source = GetPropInt32(env, sel, "preferredSource", 0);
    }

    std::string det_id;
    std::string det_sid;
    if (napi_value det = GetProp(env, obj, "detachedShare"); det && !IsNullOrUndefined(env, det)) {
        intent.detached_share.active = GetPropBool(env, det, "active", false) ? 1 : 0;
        intent.detached_share.visible = GetPropBool(env, det, "visible", false) ? 1 : 0;
        intent.detached_share.minimized = GetPropBool(env, det, "minimized", false) ? 1 : 0;
        intent.detached_share.width = GetPropInt32(env, det, "width", 0);
        intent.detached_share.height = GetPropInt32(env, det, "height", 0);
        intent.detached_share.device_pixel_ratio = GetPropDouble(env, det, "devicePixelRatio", 1.0);
        if (napi_value tr = GetProp(env, det, "track"); tr && !IsNullOrUndefined(env, tr)) {
            det_id = GetPropString(env, tr, "participantIdentity");
            det_sid = GetPropString(env, tr, "publicationSid");
            intent.detached_share.track.participant_identity = det_id.empty() ? nullptr : det_id.c_str();
            intent.detached_share.track.publication_sid = det_sid.empty() ? nullptr : det_sid.c_str();
            intent.detached_share.track.preferred_source = GetPropInt32(env, tr, "preferredSource", 0);
        }
    }

    return MakeInt32(env, cohavora_room_submit_viewport_intent(room, &intent));
}

napi_value NapiRoomGetRemoteMediaPlanStatus(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;
    cohavora_remote_media_plan_result res{};
    res.struct_size = sizeof(res);
    const cohavora_status st = room
        ? cohavora_room_get_remote_media_plan_status(room, &res)
        : COHAVORA_STATUS_INVALID_ARGUMENT;
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    if (st == COHAVORA_STATUS_OK) {
        SetProp(env, obj, "result", BuildPlanResultObject(env, CopyPlanResult(&res)));
    } else {
        SetProp(env, obj, "result", MakeNull(env));
    }
    return obj;
}

// -------------------------------------------------------------------------
// Data / Captions / DataTracks
// -------------------------------------------------------------------------
napi_value NapiRoomSetDataCallbacks(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    RoomBox* box = argc >= 1 ? GetRoomBox(env, argv[0]) : nullptr;
    if (!box) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    {
        std::lock_guard<std::mutex> lock(box->cb_mutex);
        box->ReleaseDataCallbacks();
    }
    if (argc < 2 || IsNullOrUndefined(env, argv[1])) {
        return MakeInt32(env, cohavora_room_set_data_callbacks_v3(box->room, nullptr));
    }

    napi_value cbs = argv[1];
    cohavora_room_data_callbacks_v3 data{};
    data.struct_size = sizeof(data);
    auto& cb = data.common;
    cb.struct_size = sizeof(cb);
    cb.user_data = box;
    {
        std::lock_guard<std::mutex> lock(box->cb_mutex);
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onDataReceived"),
                                     "lk_data_rx", &CallDataReceivedJs, nullptr,
                                     &box->on_data_received)) {
            data.on_data_received = &OnDataReceived;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onRemoteDataTrackPublished"),
                                     "lk_dt_pub", &CallDataTrackPubJs, nullptr,
                                     &box->on_data_track_pub)) {
            data.on_remote_data_track_published = &OnRemoteDataTrackPub;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onRemoteDataTrackUnpublished"),
                                     "lk_dt_unpub", &CallDataTrackUnpubJs, nullptr,
                                     &box->on_data_track_unpub)) {
            data.on_remote_data_track_unpublished = &OnRemoteDataTrackUnpub;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onTextStreamReceived"),
                                     "lk_text_rx", &CallTextStreamJs, nullptr,
                                     &box->on_text_stream)) {
            data.on_text_stream_received = &OnTextStream;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onTranscriptionSegment"),
                                     "lk_caption_rx", &CallTranscriptionJs, nullptr,
                                     &box->on_transcription)) {
            data.on_transcription_segment = &OnTranscription;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onSipDtmfReceived"),
                                     "lk_sip_dtmf", &CallSipDtmfJs, nullptr,
                                     &box->on_sip_dtmf)) {
            cb.on_sip_dtmf_received = &OnSipDtmf;
        }
    }
    return MakeInt32(env, cohavora_room_set_data_callbacks_v3(box->room, &data));
}

napi_value NapiRoomPublishDtmf(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    uint32_t code = 0;
    std::string digit;
    bool has_digit = false;
    if (!room || !GetUint32(env, argv[1], &code) || !GetOptionalUtf8(env, argv[2], &digit, &has_digit)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    std::vector<std::string> dest_strs;
    std::vector<const char*> dest_ptrs;
    if (argc >= 4 && !IsNullOrUndefined(env, argv[3])) {
        if (!GetStringArray(env, argv[3], &dest_strs)) {
            return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
        }
        dest_ptrs.reserve(dest_strs.size());
        for (const auto& s : dest_strs) dest_ptrs.push_back(s.c_str());
    }
    return MakeInt32(env, cohavora_room_publish_dtmf(
        room,
        code,
        has_digit ? digit.c_str() : nullptr,
        dest_ptrs.empty() ? nullptr : dest_ptrs.data(),
        dest_ptrs.size()));
}

napi_value NapiRoomPublishData(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    const uint8_t* payload = nullptr;
    size_t payload_len = 0;
    std::string text_fallback;
    if (!room) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    if (!BorrowByteSpan(env, argv[2], &payload, &payload_len)) {
        if (GetUtf8(env, argv[2], &text_fallback)) {
            payload = reinterpret_cast<const uint8_t*>(text_fallback.data());
            payload_len = text_fallback.size();
        } else {
            return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
        }
    }

    std::string topic;
    std::vector<std::string> dest_strs;
    std::vector<const char*> dest_ptrs;
    cohavora_data_publish_options opts{};
    opts.struct_size = sizeof(opts);
    opts.reliable = 1;
    if (!IsNullOrUndefined(env, argv[1])) {
        topic = GetPropString(env, argv[1], "topic");
        opts.topic = topic.empty() ? nullptr : topic.c_str();
        opts.reliable = GetPropBool(env, argv[1], "reliable", true) ? 1 : 0;
        if (napi_value d = GetProp(env, argv[1], "destinationIdentities");
            d && !IsNullOrUndefined(env, d)) {
            GetStringArray(env, d, &dest_strs);
            dest_ptrs.reserve(dest_strs.size());
            for (const auto& s : dest_strs) dest_ptrs.push_back(s.c_str());
            opts.destination_identities = dest_ptrs.data();
            opts.destination_count = dest_ptrs.size();
        }
    }

    return MakeInt32(env, cohavora_room_publish_data(room, &opts, payload, payload_len));
}

napi_value NapiRoomSendText(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    std::string topic;
    std::string text;
    if (!room || !GetUtf8(env, argv[1], &topic) || !GetUtf8(env, argv[2], &text)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_room_send_text(room, topic.c_str(), text.data(), text.size()));
}

napi_value NapiRoomPrepareCaptionAgent(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;
    return MakeInt32(env, room ? cohavora_room_prepare_caption_agent(room)
                               : COHAVORA_STATUS_INVALID_ARGUMENT);
}

napi_value NapiRoomPublishAgentCaptionEx(napi_env env, napi_callback_info info) {
    size_t argc = 10;
    napi_value argv[10]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 10) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    std::string speaker, track, segment, text, language, src_text, src_lang;
    bool is_final = false;
    bool is_translated = false;
    if (!room || !GetOptionalUtf8(env, argv[1], &speaker) ||
        !GetOptionalUtf8(env, argv[2], &track) || !GetOptionalUtf8(env, argv[3], &segment) ||
        !GetOptionalUtf8(env, argv[4], &text) || !GetOptionalUtf8(env, argv[5], &language) ||
        !GetBool(env, argv[6], &is_final) || !GetBool(env, argv[7], &is_translated) ||
        !GetOptionalUtf8(env, argv[8], &src_text) || !GetOptionalUtf8(env, argv[9], &src_lang)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_room_publish_agent_caption_ex(
        room, speaker.c_str(), track.c_str(), segment.c_str(),
        text.c_str(), language.c_str(), is_final ? 1 : 0, is_translated ? 1 : 0,
        src_text.empty() ? nullptr : src_text.c_str(),
        src_lang.empty() ? nullptr : src_lang.c_str()));
}

napi_value NapiRoomPublishDataTrackAsync(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    RoomBox* box = GetRoomBox(env, argv[0]);
    cohavora_room* room = box ? box->room : nullptr;
    std::string name;
    if (!room || !GetUtf8(env, argv[1], &name)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    cohavora_data_track_publish_options opts{};
    opts.struct_size = sizeof(opts);
    opts.name = name.c_str();
    auto* ctx = new (std::nothrow) CompletionContext{};
    if (!ctx) return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    ctx->is_data_track = true;
    if (!CreateThreadsafeCallback(env, argv[2], "lk_pub_dt", &CallCompletionJs, ctx, &ctx->tsfn)) {
        delete ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    RegisterPendingCompletion(box->pending_completions, ctx);
    const cohavora_status st = cohavora_room_publish_data_track_async(
        room, &opts, &OnDataTrackPublishStatic, ctx);
    if (st != COHAVORA_STATUS_OK && ClaimPendingCompletion(ctx)) {
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
    return MakeInt32(env, st);
}

napi_value NapiDataTrackTryPush(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    auto* dt = UnwrapHandle<cohavora_local_data_track>(env, argv[0], HandleMagic::kDataTrack);
    const uint8_t* ptr = nullptr;
    size_t len = 0;
    if (!dt || !BorrowByteSpan(env, argv[1], &ptr, &len)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    bool has_ts = false;
    uint64_t ts = 0;
    if (argc >= 3) GetBool(env, argv[2], &has_ts);
    if (argc >= 4) GetUint64(env, argv[3], &ts);
    return MakeInt32(env, cohavora_data_track_try_push(dt, ptr, len, has_ts ? 1 : 0, ts));
}

napi_value NapiDataTrackSid(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* dt = argc >= 1 ? UnwrapHandle<cohavora_local_data_track>(env, argv[0], HandleMagic::kDataTrack) : nullptr;
    char buf[256]{};
    const cohavora_status st = dt
        ? cohavora_data_track_sid(dt, buf, sizeof(buf))
        : COHAVORA_STATUS_INVALID_ARGUMENT;
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "sid", MakeString(env, buf));
    return obj;
}

napi_value NapiDataTrackUnpublish(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (auto* dt = UnwrapHandle<cohavora_local_data_track>(env, argv[0], HandleMagic::kDataTrack)) {
            cohavora_data_track_unpublish(dt);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiDataTrackDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* dt = static_cast<cohavora_local_data_track*>(
            ClearHandle(env, argv[0], HandleMagic::kDataTrack));
        if (dt) cohavora_data_track_destroy(dt);
    }
    return MakeUndefined(env);
}

napi_value NapiRoomSubscribeDataTrackAsync(napi_env env, napi_callback_info info) {
    size_t argc = 6;
    napi_value argv[6]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 6) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    RoomBox* room_box = GetRoomBox(env, argv[0]);
    cohavora_room* room = room_box ? room_box->room : nullptr;
    std::string track_sid;
    if (!room || !GetUtf8(env, argv[1], &track_sid) || track_sid.empty()) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    cohavora_data_track_subscribe_options opts{};
    opts.struct_size = sizeof(opts);
    if (!IsNullOrUndefined(env, argv[2])) {
        opts.buffer_size = GetPropUint32(env, argv[2], "bufferSize", 0);
        opts.max_partial_frames = GetPropUint32(env, argv[2], "maxPartialFrames", 0);
        napi_value fps_val = GetProp(env, argv[2], "targetFps");
        if (fps_val && !IsNullOrUndefined(env, fps_val)) {
            double fps = 0.0;
            if (!GetDouble(env, fps_val, &fps)) {
                return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
            }
            opts.has_target_fps = 1;
            opts.target_fps = fps;
        }
    }

    const size_t max_queued_frames = (opts.buffer_size > 0)
        ? std::clamp<size_t>(
              static_cast<size_t>(opts.buffer_size),
              kMinRemoteDataTrackMaxQueuedFrames,
              kMaxRemoteDataTrackMaxQueuedFrames)
        : kDefaultRemoteDataTrackMaxQueuedFrames;

    std::shared_ptr<RemoteDataTrackStreamBox> stream_box;
    try {
        stream_box = std::make_shared<RemoteDataTrackStreamBox>(
            max_queued_frames, room_box->remote_data_track_dropped_frames);
    } catch (...) {
        return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    }

    cohavora_remote_data_track_frame_v2_fn frame_cb = nullptr;
    if (!IsNullOrUndefined(env, argv[3])) {
        if (!CreateThreadsafeCallback(env, argv[3], "lk_dt_frame", &CallRemoteDataTrackFrameJs,
                                      nullptr, &stream_box->on_frame_tsfn)) {
            stream_box->Destroy();
            return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
        }
        frame_cb = &OnRemoteDataTrackFrameStatic;
    }

    cohavora_remote_data_track_closed_v2_fn closed_cb = nullptr;
    if (!IsNullOrUndefined(env, argv[4])) {
        if (!CreateThreadsafeCallback(env, argv[4], "lk_dt_closed", &CallRemoteDataTrackClosedJs,
                                      nullptr, &stream_box->on_closed_tsfn)) {
            stream_box->Destroy();
            return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
        }
        closed_cb = &OnRemoteDataTrackClosedStatic;
    }

    auto* sub_ctx = new (std::nothrow) RemoteDataTrackSubscribeContext{};
    if (!sub_ctx) {
        stream_box->Destroy();
        return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    }
    sub_ctx->stream_box = stream_box;
    if (!CreateThreadsafeCallback(env, argv[5], "lk_sub_dt", &CallRemoteDataTrackSubscribeJs,
                                  sub_ctx, &sub_ctx->tsfn)) {
        stream_box->Destroy();
        sub_ctx->stream_box.reset();
        delete sub_ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    {
        std::lock_guard<std::mutex> lock(room_box->dt_streams_mutex);
        std::erase_if(room_box->data_track_streams,
                      [](const auto& w) { return w.expired(); });
        room_box->data_track_streams.push_back(stream_box);
    }

    RegisterPendingCompletion(room_box->pending_completions, sub_ctx);
    const cohavora_status st = cohavora_room_subscribe_data_track_async_v2(
        room, track_sid.c_str(), &opts, frame_cb, closed_cb, stream_box.get(),
        &OnRemoteDataTrackSubscribeStatic, sub_ctx);
    if (st != COHAVORA_STATUS_OK) {
        if (ClaimPendingCompletion(sub_ctx)) {
            if (sub_ctx->stream_box) {
                sub_ctx->stream_box->Destroy();
                sub_ctx->stream_box.reset();
            }
            ReleaseTsfn(sub_ctx->tsfn);
            delete sub_ctx;
        }
        return MakeInt32(env, st);
    }

    return MakeInt32(env, st);
}

napi_value NapiRemoteDataTrackSubscriptionId(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    const auto box = argc ? UnwrapRemoteDataTrackStreamBox(env, argv[0]) : nullptr;
    return MakeSubscriptionId(env, box ? box->SubscriptionId(false) : 0);
}

napi_value NapiRemoteDataTrackIsCurrent(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    const auto box = argc ? UnwrapRemoteDataTrackStreamBox(env, argv[0]) : nullptr;
    return MakeBool(env, box && box->SubscriptionId(true) != 0);
}

napi_value NapiRemoteDataTrackSetPipelineOptions(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    auto box = UnwrapRemoteDataTrackStreamBox(env, argv[0]);
    uint32_t max_partial = 0;
    if (!box || !GetUint32(env, argv[1], &max_partial)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    std::lock_guard lock(box->stream_mu);
    return MakeInt32(env, cohavora_remote_data_track_set_pipeline_options(box->stream.get(), max_partial));
}

napi_value NapiRemoteDataTrackClose(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (auto box = UnwrapRemoteDataTrackStreamBox(env, argv[0])) {
            box->Close();
        }
    }
    return MakeUndefined(env);
}

napi_value NapiRemoteDataTrackDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* holder = static_cast<RemoteDataTrackStreamHandleHolder*>(
            ClearHandle(env, argv[0], HandleMagic::kRemoteDataTrackStream));
        CleanupRemoteDataTrackStreamBox(holder);
    }
    return MakeUndefined(env);
}

// -------------------------------------------------------------------------
// Whiteboard
// -------------------------------------------------------------------------
void ParseWhiteboardPoints(napi_env env, napi_value arr,
                           std::vector<cohavora_whiteboard_point>& out) {
    out.clear();
    if (IsNullOrUndefined(env, arr)) return;
    bool is_arr = false;
    if (napi_is_array(env, arr, &is_arr) != napi_ok || !is_arr) return;
    uint32_t len = 0;
    napi_get_array_length(env, arr, &len);
    out.reserve(len);
    for (uint32_t i = 0; i < len; ++i) {
        napi_value pt = nullptr;
        if (napi_get_element(env, arr, i, &pt) == napi_ok && pt) {
            cohavora_whiteboard_point p{};
            p.x = GetPropDouble(env, pt, "x", 0.0);
            p.y = GetPropDouble(env, pt, "y", 0.0);
            out.push_back(p);
        }
    }
}

napi_value NapiWhiteboardDeriveDocumentId(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::string meeting_id;
    std::string room_sid;
    char buf[256]{};
    cohavora_status st = COHAVORA_STATUS_INVALID_ARGUMENT;
    if (argc >= 2 && GetUtf8(env, argv[0], &meeting_id) && GetOptionalUtf8(env, argv[1], &room_sid)) {
        st = cohavora_whiteboard_derive_document_id(
            meeting_id.c_str(), room_sid.c_str(), buf, sizeof(buf));
    }
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "documentId", MakeString(env, buf));
    return obj;
}

napi_value NapiRoomWhiteboardConfigure(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    RoomBox* box = GetRoomBox(env, argv[0]);
    if (!box || IsNullOrUndefined(env, argv[1])) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    const std::string doc_id = GetPropString(env, argv[1], "documentId");
    const std::string local_id = GetPropString(env, argv[1], "localIdentity");
    const std::string auth_id = GetPropString(env, argv[1], "authorityIdentity");
    cohavora_whiteboard_config cfg{};
    cfg.struct_size = sizeof(cfg);
    cfg.document_id = doc_id.c_str();
    cfg.local_identity = local_id.c_str();
    cfg.authority_identity = auth_id.empty() ? nullptr : auth_id.c_str();
    cfg.tick_interval_ms = GetPropUint32(env, argv[1], "tickIntervalMs", 50);

    {
        std::lock_guard<std::mutex> lock(box->cb_mutex);
        box->ReleaseWhiteboardCallbacks();
    }

    cohavora_whiteboard_callbacks cb{};
    cb.struct_size = sizeof(cb);
    cb.user_data = box;
    if (argc >= 3 && !IsNullOrUndefined(env, argv[2])) {
        std::lock_guard<std::mutex> lock(box->cb_mutex);
        if (CreateThreadsafeCallback(env, GetProp(env, argv[2], "onProjection"),
                                     "lk_wb_proj", &CallWhiteboardProjectionJs, nullptr,
                                     &box->on_wb_projection)) {
            cb.on_projection = &OnWhiteboardProjectionStatic;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, argv[2], "onCommandRejected"),
                                     "lk_wb_rej", &CallStringJs, nullptr,
                                     &box->on_wb_rejected)) {
            cb.on_command_rejected = &OnWhiteboardRejectedStatic;
        }
    }
    return MakeInt32(env, cohavora_room_whiteboard_configure(box->room, &cfg, &cb));
}

napi_value NapiRoomWhiteboardSubmitStroke(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    if (!room || IsNullOrUndefined(env, argv[1])) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    const std::string cmd_id = GetPropString(env, argv[1], "commandId");
    const std::string obj_id = GetPropString(env, argv[1], "objectId");
    const std::string page_id = GetPropString(env, argv[1], "pageId");
    std::vector<cohavora_whiteboard_point> pts;
    ParseWhiteboardPoints(env, GetProp(env, argv[1], "points"), pts);

    cohavora_whiteboard_stroke s{};
    s.struct_size = sizeof(s);
    s.command_id = cmd_id.c_str();
    s.object_id = obj_id.c_str();
    s.page_id = page_id.c_str();
    s.page_epoch = GetPropUint64(env, argv[1], "pageEpoch", 0);
    s.interaction_epoch = GetPropUint64(env, argv[1], "interactionEpoch", 0);
    s.color_argb = GetPropUint32(env, argv[1], "colorArgb", 0xFF000000U);
    s.width = GetPropDouble(env, argv[1], "width", 2.0);
    s.points = pts.data();
    s.point_count = pts.size();
    return MakeInt32(env, cohavora_room_whiteboard_submit_stroke(room, &s));
}

napi_value NapiRoomWhiteboardSubmitCommand(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    if (!room || IsNullOrUndefined(env, argv[1])) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    const std::string cmd_id = GetPropString(env, argv[1], "commandId");
    const std::string page_id = GetPropString(env, argv[1], "pageId");
    const std::string target_id = GetPropString(env, argv[1], "targetId");
    const std::string obj_id = GetPropString(env, argv[1], "objectId");
    const std::string text = GetPropString(env, argv[1], "text");
    std::vector<cohavora_whiteboard_point> pts;
    ParseWhiteboardPoints(env, GetProp(env, argv[1], "points"), pts);

    cohavora_whiteboard_command c{};
    c.struct_size = sizeof(c);
    c.command_kind = GetPropInt32(env, argv[1], "commandKind", 0);
    c.command_id = cmd_id.c_str();
    c.page_id = page_id.empty() ? nullptr : page_id.c_str();
    c.page_epoch = GetPropUint64(env, argv[1], "pageEpoch", 0);
    c.interaction_epoch = GetPropUint64(env, argv[1], "interactionEpoch", 0);
    c.target_id = target_id.empty() ? nullptr : target_id.c_str();
    c.object_id = obj_id.empty() ? nullptr : obj_id.c_str();
    c.object_kind = GetPropInt32(env, argv[1], "objectKind", 0);
    c.color_argb = GetPropUint32(env, argv[1], "colorArgb", 0xFF000000U);
    c.width = GetPropDouble(env, argv[1], "width", 2.0);
    c.font_size = GetPropDouble(env, argv[1], "fontSize", 16.0);
    c.text = text.empty() ? nullptr : text.c_str();
    c.points = pts.data();
    c.point_count = pts.size();
    return MakeInt32(env, cohavora_room_whiteboard_submit_command(room, &c));
}

napi_value NapiRoomWhiteboardSetLocked(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;
    bool locked = false;
    if (!room || argc < 2 || !GetBool(env, argv[1], &locked)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_room_whiteboard_set_locked(room, locked ? 1 : 0));
}

napi_value NapiRoomWhiteboardSetWritersOpen(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;
    bool open = false;
    if (!room || argc < 2 || !GetBool(env, argv[1], &open)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_room_whiteboard_set_writers_open(room, open ? 1 : 0));
}

napi_value NapiRoomWhiteboardRetire(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (cohavora_room* room = GetRoom(env, argv[0])) {
            cohavora_room_whiteboard_retire(room);
        }
    }
    return MakeUndefined(env);
}

// -------------------------------------------------------------------------
// RPC & E2EE
// -------------------------------------------------------------------------
napi_value NapiRoomRegisterRpcMethod(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    RoomBox* box = GetRoomBox(env, argv[0]);
    std::string method;
    if (!box || !GetUtf8(env, argv[1], &method) || method.empty()) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    auto slot = std::make_shared<RpcMethodSlot>();
    slot->id = g_next_rpc_slot_id.fetch_add(1, std::memory_order_relaxed);
    slot->method = method;
    if (!CreateThreadsafeCallback(env, argv[2], "lk_rpc_handler", &CallRpcHandlerJs, nullptr, &slot->tsfn)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    {
        std::lock_guard<std::mutex> map_lock(g_rpc_slots_mutex);
        g_rpc_slots.emplace(slot->id, slot);
    }
    const cohavora_status st = cohavora_room_register_rpc_method_v2(
        box->room, method.c_str(), &OnRpcMethodInvokeStatic,
        reinterpret_cast<void*>(static_cast<uintptr_t>(slot->id)));
    if (st != COHAVORA_STATUS_OK) {
        slot->active.store(false, std::memory_order_release);
        std::lock_guard<std::mutex> map_lock(g_rpc_slots_mutex);
        g_rpc_slots.erase(slot->id);
        return MakeInt32(env, st);
    }

    std::vector<std::shared_ptr<RpcMethodSlot>> replaced_slots;
    {
        std::lock_guard<std::mutex> lock(box->rpc_mutex);
        for (auto it = box->rpc_slots.begin(); it != box->rpc_slots.end();) {
            if (*it && (*it)->method == method) {
                replaced_slots.push_back(std::move(*it));
                it = box->rpc_slots.erase(it);
            } else {
                ++it;
            }
        }
        box->rpc_slots.push_back(std::move(slot));
    }
    if (!replaced_slots.empty()) {
        std::lock_guard<std::mutex> map_lock(g_rpc_slots_mutex);
        for (const auto& s : replaced_slots) {
            if (s) {
                s->active.store(false, std::memory_order_release);
                g_rpc_slots.erase(s->id);
            }
        }
    }
    replaced_slots.clear();
    return MakeInt32(env, st);
}

napi_value NapiRoomUnregisterRpcMethod(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    RoomBox* box = GetRoomBox(env, argv[0]);
    std::string method;
    if (!box || !GetUtf8(env, argv[1], &method)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const cohavora_status st = cohavora_room_unregister_rpc_method(box->room, method.c_str());
    std::vector<std::shared_ptr<RpcMethodSlot>> removed_slots;
    {
        std::lock_guard<std::mutex> lock(box->rpc_mutex);
        for (auto it = box->rpc_slots.begin(); it != box->rpc_slots.end();) {
            if (*it && (*it)->method == method) {
                removed_slots.push_back(std::move(*it));
                it = box->rpc_slots.erase(it);
            } else {
                ++it;
            }
        }
    }
    if (!removed_slots.empty()) {
        std::lock_guard<std::mutex> map_lock(g_rpc_slots_mutex);
        for (const auto& s : removed_slots) {
            if (s) {
                s->active.store(false, std::memory_order_release);
                g_rpc_slots.erase(s->id);
            }
        }
    }
    removed_slots.clear();
    return MakeInt32(env, st);
}

napi_value NapiRoomPerformRpcAsync(napi_env env, napi_callback_info info) {
    size_t argc = 6;
    napi_value argv[6]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 6) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    RoomBox* box = GetRoomBox(env, argv[0]);
    cohavora_room* room = box ? box->room : nullptr;
    std::string dest, method, payload;
    uint32_t timeout_ms = 5000;
    if (!room || !GetUtf8(env, argv[1], &dest) || !GetUtf8(env, argv[2], &method) ||
        !GetOptionalUtf8(env, argv[3], &payload) || !GetUint32(env, argv[4], &timeout_ms)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* ctx = new (std::nothrow) RpcResponseContext{};
    if (!ctx) return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    if (!CreateThreadsafeCallback(env, argv[5], "lk_rpc_resp", &CallRpcResponseJs, ctx, &ctx->tsfn)) {
        delete ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    RegisterPendingCompletion(box->pending_completions, ctx);
    const cohavora_status st = cohavora_room_perform_rpc_v2_async(
        room, dest.c_str(), method.c_str(), payload.data(), payload.size(),
        timeout_ms, &OnRpcResponseStatic, ctx);
    if (st != COHAVORA_STATUS_OK && ClaimPendingCompletion(ctx)) {
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
    return MakeInt32(env, st);
}

napi_value NapiRoomSetE2eeCallbacks(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    RoomBox* box = argc >= 1 ? GetRoomBox(env, argv[0]) : nullptr;
    if (!box) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    {
        std::lock_guard<std::mutex> lock(box->cb_mutex);
        box->ReleaseE2eeCallbacks();
    }
    if (argc < 2 || IsNullOrUndefined(env, argv[1])) {
        return MakeInt32(env, cohavora_room_set_e2ee_callbacks(box->room, nullptr));
    }

    napi_value fn = argv[1];
    napi_valuetype vt = napi_undefined;
    if (napi_typeof(env, fn, &vt) == napi_ok && vt == napi_object) {
        fn = GetProp(env, fn, "onE2eeStateChanged");
    }

    cohavora_room_e2ee_callbacks cb{};
    cb.struct_size = sizeof(cb);
    cb.user_data = box;
    {
        std::lock_guard<std::mutex> lock(box->cb_mutex);
        if (CreateThreadsafeCallback(env, fn, "lk_e2ee_state", &CallE2eeStateJs, nullptr,
                                     &box->on_e2ee_state)) {
            cb.on_e2ee_state_changed = &OnE2eeStateStatic;
        }
    }
    return MakeInt32(env, cohavora_room_set_e2ee_callbacks(box->room, &cb));
}

napi_value NapiRoomE2eeEnable(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    if (!room || IsNullOrUndefined(env, argv[1])) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    cohavora_e2ee_options opts{};
    opts.struct_size = sizeof(opts);
    opts.encryption_type = GetPropInt32(env, argv[1], "encryptionType", COHAVORA_E2EE_ENCRYPTION_GCM);
    opts.key_index = GetPropInt32(env, argv[1], "keyIndex", 0);
    opts.key_ring_size = GetPropInt32(env, argv[1], "keyRingSize", 16);
    opts.shared_key_mode = GetPropBool(env, argv[1], "sharedKeyMode", true) ? 1 : 0;

    const uint8_t* key_ptr = nullptr;
    size_t key_len = 0;
    if (napi_value kv = GetProp(env, argv[1], "sharedKey"); kv && !IsNullOrUndefined(env, kv)) {
        if (!BorrowByteSpan(env, kv, &key_ptr, &key_len)) {
            return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
        }
    }
    opts.shared_key = key_ptr;
    opts.shared_key_len = key_len;
    return MakeInt32(env, cohavora_room_e2ee_enable(room, &opts));
}

napi_value NapiRoomE2eeSetSharedKey(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    const uint8_t* key = nullptr;
    size_t key_len = 0;
    int32_t key_index = 0;
    if (!room || !BorrowByteSpan(env, argv[1], &key, &key_len) ||
        !GetInt32(env, argv[2], &key_index)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_room_e2ee_set_shared_key(room, key, key_len, key_index));
}

napi_value NapiRoomE2eeRatchetSharedKey(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;
    int32_t key_index = 0;
    uint8_t buf[64]{};
    size_t out_len = 0;
    cohavora_status st = COHAVORA_STATUS_INVALID_ARGUMENT;
    if (room && argc >= 2 && GetInt32(env, argv[1], &key_index)) {
        st = cohavora_room_e2ee_ratchet_shared_key(room, key_index, buf, sizeof(buf), &out_len);
    }
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    SetProp(env, obj, "key", st == COHAVORA_STATUS_OK
        ? MakeUint8Array(env, buf, out_len)
        : MakeNull(env));
    volatile uint8_t* p = buf;
    for (size_t i = 0; i < sizeof(buf); ++i) p[i] = 0;
    return obj;
}

napi_value NapiRoomE2eeGetStatus(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;
    cohavora_e2ee_status es{};
    es.struct_size = sizeof(es);
    const cohavora_status st = room
        ? cohavora_room_e2ee_get_status(room, &es)
        : COHAVORA_STATUS_INVALID_ARGUMENT;

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    if (st == COHAVORA_STATUS_OK) {
        napi_value status_obj = nullptr;
        napi_create_object(env, &status_obj);
        SetProp(env, status_obj, "backendAvailable", MakeBool(env, es.backend_available != 0));
        SetProp(env, status_obj, "enabled", MakeBool(env, es.enabled != 0));
        SetProp(env, status_obj, "encryptionType", MakeInt32(env, es.encryption_type));
        SetProp(env, status_obj, "policyRevision", MakeUint64Number(env, es.policy_revision));
        SetProp(env, status_obj, "installEpoch", MakeUint64Number(env, es.install_epoch));
        SetProp(env, status_obj, "activeTrackCount", MakeUint32(env, es.active_track_count));
        SetProp(env, status_obj, "protectedTrackCount", MakeUint32(env, es.protected_track_count));
        SetProp(env, obj, "e2eeStatus", status_obj);
    } else {
        SetProp(env, obj, "e2eeStatus", MakeNull(env));
    }
    return obj;
}

napi_value NapiRoomE2eeRecoverSharedKey(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    const uint8_t* key = nullptr;
    size_t key_len = 0;
    uint64_t expected_gen = 0;
    if (!room || !BorrowByteSpan(env, argv[1], &key, &key_len) ||
        !GetUint64(env, argv[2], &expected_gen)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_room_e2ee_recover_shared_key(room, key, key_len, expected_gen));
}

// -------------------------------------------------------------------------
// Invite Key Confirmation (SPAKE2)
// -------------------------------------------------------------------------
using NapiInviteKey = livekit::RoomInviteKey;

bool ReadNapiInviteMessage(napi_env env,
                           napi_value val,
                           livekit::InviteKeyConfirmation::Message* out) {
    if (!out) return false;
    const uint8_t* ptr = nullptr;
    size_t len = 0;
    if (!BorrowByteSpan(env, val, &ptr, &len) || !ptr ||
        len != livekit::InviteKeyConfirmation::kMessageSize) {
        return false;
    }
    std::memcpy(out->data(), ptr, livekit::InviteKeyConfirmation::kMessageSize);
    return true;
}

std::string ReadNapiInviteBinding(napi_env env, napi_value val) {
    std::vector<std::string> fields;
    if (!GetStringArray(env, val, &fields) || fields.size() != 5) {
        return {};
    }
    std::array<std::string_view, 5> views{
        fields[0], fields[1], fields[2], fields[3], fields[4],
    };
    return livekit::InviteKeyConfirmation::Binding(views);
}

napi_value NapiCreateInviteKey(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    std::unique_ptr<NapiInviteKey> key;
    if (argc >= 1 && !IsNullOrUndefined(env, argv[0])) {
        cohavora_room* room = GetRoom(env, argv[0]);
        if (room) {
            key = livekit::CreateRoomInviteKey(room);
        }
    } else if (argc >= 2 && !IsNullOrUndefined(env, argv[1])) {
        const uint8_t* ptr = nullptr;
        size_t len = 0;
        if (BorrowByteSpan(env, argv[1], &ptr, &len) && ptr && len > 0) {
            auto created = std::make_unique<NapiInviteKey>();
            created->exchange = livekit::InviteKeyConfirmation::Create(false, {ptr, len});
            if (created->exchange) {
                key = std::move(created);
            }
        }
    }
    if (!key || !key->usable()) {
        return MakeNull(env);
    }
    NapiInviteKey* raw = key.release();
    napi_value wrapped = WrapHandle(env, HandleMagic::kInviteKey, raw, [](void* p) {
        delete static_cast<NapiInviteKey*>(p);
    });
    if (!wrapped) {
        delete raw;
        return MakeNull(env);
    }
    return wrapped;
}

napi_value NapiDestroyInviteKey(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* key = static_cast<NapiInviteKey*>(ClearHandle(env, argv[0], HandleMagic::kInviteKey));
        delete key;
    }
    return MakeUndefined(env);
}

napi_value NapiInviteKeyRoomSid(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* key = argc >= 1 ? UnwrapHandle<NapiInviteKey>(env, argv[0], HandleMagic::kInviteKey) : nullptr;
    if (!key || !key->usable() || key->sid.empty()) {
        return MakeNull(env);
    }
    return MakeString(env, key->sid.c_str());
}

napi_value NapiInviteKeyMessage(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* key = argc >= 1 ? UnwrapHandle<NapiInviteKey>(env, argv[0], HandleMagic::kInviteKey) : nullptr;
    if (!key || !key->usable()) {
        return MakeNull(env);
    }
    const auto& message = key->exchange->message();
    return MakeUint8Array(env, message.data(), message.size());
}

napi_value NapiInviteKeyRespond(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeNull(env);
    auto* key = UnwrapHandle<NapiInviteKey>(env, argv[0], HandleMagic::kInviteKey);
    if (!key || !key->usable()) {
        return MakeNull(env);
    }
    const std::string binding = ReadNapiInviteBinding(env, argv[1]);
    livekit::InviteKeyConfirmation::Message msg{};
    if (binding.empty() || !ReadNapiInviteMessage(env, argv[2], &msg) || !key->exchange->Process(msg)) {
        return MakeNull(env);
    }
    const bool inviter = static_cast<bool>(key->epoch);
    if (inviter) {
        livekit::InviteKeyConfirmation::Message peer_proof{};
        if (argc < 4 || !ReadNapiInviteMessage(env, argv[3], &peer_proof) ||
            !key->exchange->Verify(false, binding, peer_proof)) {
            return MakeNull(env);
        }
    }
    const auto proof = key->exchange->Proof(inviter, binding);
    if (!key->usable()) {
        return MakeNull(env);
    }
    return MakeUint8Array(env, proof.data(), proof.size());
}

napi_value NapiInviteKeyVerify(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeBool(env, false);
    auto* key = UnwrapHandle<NapiInviteKey>(env, argv[0], HandleMagic::kInviteKey);
    if (!key || key->epoch || !key->exchange) {
        return MakeBool(env, false);
    }
    const std::string binding = ReadNapiInviteBinding(env, argv[1]);
    livekit::InviteKeyConfirmation::Message proof{};
    const bool ok = !binding.empty() && ReadNapiInviteMessage(env, argv[2], &proof) &&
                    key->exchange->Verify(true, binding, proof);
    return MakeBool(env, ok);
}

// -------------------------------------------------------------------------
// TokenSource
// -------------------------------------------------------------------------
struct TokenFetchCtx;

struct TokenSourceBox {
    cohavora_token_source* source = nullptr;
    std::mutex mu;
    std::vector<TokenFetchCtx*> pending;
    ~TokenSourceBox();
};

struct TokenFetchCtx {
    TokenSourceBox* owner = nullptr;
    napi_threadsafe_function tsfn = nullptr;
};

struct TokenFetchPayload {
    int32_t status = 0;
    int32_t http_status = 0;
    std::string server_url;
    std::string participant_token;
    std::string participant_name;
    std::string room_name;
    std::string detail;
    ~TokenFetchPayload() {
        if (!participant_token.empty()) {
            volatile char* p = participant_token.data();
            for (size_t i = 0; i < participant_token.size(); ++i) p[i] = 0;
        }
    }
};

TokenSourceBox::~TokenSourceBox() {
    if (source) {
        cohavora_token_source_destroy(source);
        source = nullptr;
    }
    std::vector<TokenFetchCtx*> leftover;
    {
        std::lock_guard<std::mutex> lock(mu);
        leftover.swap(pending);
    }
    for (auto* ctx : leftover) {
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
}

void CallTokenFetchJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<TokenFetchPayload> p(static_cast<TokenFetchPayload*>(data));
    if (env && js_cb && p) {
        napi_value argv[7] = {
            MakeInt32(env, p->status),
            MakeInt32(env, p->http_status),
            MakeString(env, p->server_url.c_str()),
            MakeString(env, p->participant_token.c_str()),
            MakeString(env, p->participant_name.c_str()),
            MakeString(env, p->room_name.c_str()),
            MakeString(env, p->detail.c_str()),
        };
        CallSafe(env, js_cb, 7, argv);
    }
}

void OnTokenFetchCompleteStatic(
    cohavora_status status,
    int32_t http_status,
    const char* server_url,
    const char* participant_token,
    const char* participant_name,
    const char* room_name,
    const char* safe_detail,
    void* user_data) {
    auto* ctx = static_cast<TokenFetchCtx*>(user_data);
    if (!ctx || !ctx->owner) return;
    TokenSourceBox* box = ctx->owner;
    napi_threadsafe_function tsfn = nullptr;
    {
        std::lock_guard<std::mutex> lock(box->mu);
        auto it = std::find(box->pending.begin(), box->pending.end(), ctx);
        if (it == box->pending.end()) return;
        box->pending.erase(it);
        tsfn = ctx->tsfn;
        ctx->tsfn = nullptr;
    }
    delete ctx;
    if (!tsfn) return;
    auto payload = std::make_unique<TokenFetchPayload>();
    payload->status = static_cast<int32_t>(status);
    payload->http_status = http_status;
    payload->server_url = server_url ? server_url : "";
    payload->participant_token = participant_token ? participant_token : "";
    payload->participant_name = participant_name ? participant_name : "";
    payload->room_name = room_name ? room_name : "";
    payload->detail = safe_detail ? safe_detail : "";
    DispatchTsfn(tsfn, std::move(payload));
    ReleaseTsfn(tsfn);
}

napi_value NapiTokenSourceCreateEndpoint(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    napi_value out = nullptr;
    napi_create_object(env, &out);
    if (argc < 2 || IsNullOrUndefined(env, argv[1])) {
        SetProp(env, out, "status", MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT));
        SetProp(env, out, "source", MakeNull(env));
        return out;
    }
    auto* rt_box = UnwrapHandle<KernelRuntimeBox>(env, argv[0], HandleMagic::kKernelRuntime);
    if (!rt_box || !rt_box->runtime) {
        SetProp(env, out, "status", MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT));
        SetProp(env, out, "source", MakeNull(env));
        return out;
    }
    const std::string url = GetPropString(env, argv[1], "url");
    std::string method;
    std::string headers_json;
    bool has_method = false;
    bool has_headers = false;
    if (!GetOptionalUtf8(env, GetProp(env, argv[1], "method"), &method, &has_method) ||
        !GetOptionalUtf8(env, GetProp(env, argv[1], "headersJson"), &headers_json, &has_headers)) {
        SetProp(env, out, "status", MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT));
        SetProp(env, out, "source", MakeNull(env));
        return out;
    }
    cohavora_token_endpoint_options opts{};
    opts.struct_size = sizeof(opts);
    opts.timeout_ms = GetPropUint32(env, argv[1], "timeoutMs", 5000);
    opts.url = url.c_str();
    opts.method = has_method && !method.empty() ? method.c_str() : nullptr;
    opts.headers_json = has_headers && !headers_json.empty() ? headers_json.c_str() : nullptr;
    opts.cache_refresh_margin_s = GetPropUint32(env, argv[1], "cacheRefreshMarginS", 0);
    opts.allow_insecure_transport = GetPropBool(env, argv[1], "allowInsecureTransport", false) ? 1u : 0u;

    cohavora_token_source* src = nullptr;
    const cohavora_status st = cohavora_token_source_create_endpoint(rt_box->runtime, &opts, &src);
    SetProp(env, out, "status", MakeInt32(env, st));
    if (st == COHAVORA_STATUS_OK && src) {
        auto* box = new (std::nothrow) TokenSourceBox();
        if (!box) {
            cohavora_token_source_destroy(src);
            SetProp(env, out, "status", MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR));
            SetProp(env, out, "source", MakeNull(env));
            return out;
        }
        box->source = src;
        SetProp(env, out, "source", WrapHandle(env, HandleMagic::kTokenSource, box,
            [](void* p) { delete static_cast<TokenSourceBox*>(p); }));
    } else {
        SetProp(env, out, "source", MakeNull(env));
    }
    return out;
}

napi_value NapiTokenSourceFetchAsync(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    auto* box = UnwrapHandle<TokenSourceBox>(env, argv[0], HandleMagic::kTokenSource);
    std::string req_json;
    bool has_req = false;
    if (!box || !box->source || !GetOptionalUtf8(env, argv[1], &req_json, &has_req)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* ctx = new (std::nothrow) TokenFetchCtx{};
    if (!ctx) return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    ctx->owner = box;
    if (!CreateThreadsafeCallback(env, argv[2], "lk_token_fetch", &CallTokenFetchJs, nullptr, &ctx->tsfn)) {
        delete ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    {
        std::lock_guard<std::mutex> lock(box->mu);
        box->pending.push_back(ctx);
    }
    const cohavora_status st = cohavora_token_source_fetch_async(
        box->source,
        has_req ? req_json.c_str() : nullptr,
        &OnTokenFetchCompleteStatic,
        ctx);
    if (st != COHAVORA_STATUS_OK) {
        std::lock_guard<std::mutex> lock(box->mu);
        auto it = std::find(box->pending.begin(), box->pending.end(), ctx);
        if (it != box->pending.end()) box->pending.erase(it);
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
    return MakeInt32(env, st);
}

napi_value NapiTokenSourceInvalidate(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto* box = argc >= 1 ? UnwrapHandle<TokenSourceBox>(env, argv[0], HandleMagic::kTokenSource) : nullptr;
    return MakeInt32(env, box && box->source
        ? cohavora_token_source_invalidate(box->source)
        : COHAVORA_STATUS_INVALID_ARGUMENT);
}

napi_value NapiTokenSourceDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* box = static_cast<TokenSourceBox*>(ClearHandle(env, argv[0], HandleMagic::kTokenSource));
        delete box;
    }
    return MakeUndefined(env);
}

} // namespace

cohavora_room* ExtractRoomFromNapiArg(napi_env env, napi_value val) {
    return GetRoom(env, val);
}

std::shared_ptr<SafeAudioSourceBox> ExtractAudioSourceBox(napi_env env, napi_value val) {
    auto* holder = UnwrapHandle<std::shared_ptr<SafeAudioSourceBox>>(env, val, HandleMagic::kAudioSource);
    return holder ? *holder : nullptr;
}

std::shared_ptr<SafeVideoSourceBox> ExtractVideoSourceBox(napi_env env, napi_value val) {
    auto* holder = UnwrapHandle<std::shared_ptr<SafeVideoSourceBox>>(env, val, HandleMagic::kVideoSource);
    return holder ? *holder : nullptr;
}

void RegisterKernelCNapiMethods(std::vector<napi_property_descriptor>& out) {
    out.push_back(MakeMethod("kernelAbiVersion", &NapiKernelAbiVersion));
    out.push_back(MakeMethod("kernelAbiTag", &NapiKernelAbiTag));
    out.push_back(MakeMethod("kernelCapabilities", &NapiKernelCapabilities));
    out.push_back(MakeMethod("kernelE2eeBackendAvailable", &NapiKernelE2eeBackendAvailable));
    out.push_back(MakeMethod("kernelSetVideoEncoderPreference", &NapiKernelSetVideoEncoderPreference));
    out.push_back(MakeMethod("kernelSetTrustUserCa", &NapiKernelSetTrustUserCa));
    out.push_back(MakeMethod("kernelGetVideoEncoderPreference", &NapiKernelGetVideoEncoderPreference));
    out.push_back(MakeMethod("kernelGetVideoEncoderCapabilities", &NapiKernelGetVideoEncoderCapabilities));
    out.push_back(MakeMethod("kernelInit", &NapiKernelInit));
    out.push_back(MakeMethod("kernelShutdown", &NapiKernelShutdown));

    out.push_back(MakeMethod("roomCreate", &NapiRoomCreate));
    out.push_back(MakeMethod("roomDestroy", &NapiRoomDestroy));
    out.push_back(MakeMethod("roomConnectAsync", &NapiRoomConnectAsync));
    out.push_back(MakeMethod("roomDisconnectAsync", &NapiRoomDisconnectAsync));
    out.push_back(MakeMethod("roomConnectionState", &NapiRoomConnectionState));
    out.push_back(MakeMethod("roomGetParticipants", &NapiRoomGetParticipants));
    out.push_back(MakeMethod("roomHasRemoteParticipant", &NapiRoomHasRemoteParticipant));
    out.push_back(MakeMethod("roomGetSid", &NapiRoomGetSid));
    out.push_back(MakeMethod("roomGetMetadata", &NapiRoomGetMetadata));
    out.push_back(MakeMethod("roomGetSessionGeneration", &NapiRoomGetSessionGeneration));
    out.push_back(MakeMethod("roomResolveLocalTrackSid", &NapiRoomResolveLocalTrackSid));
    out.push_back(MakeMethod("roomAttachRecorder", &NapiRoomAttachRecorder));
    out.push_back(MakeMethod("roomGetStatsSnapshot", &NapiRoomGetStatsSnapshot));
    out.push_back(MakeMethod("roomFillDirectTelemetryV4", &NapiRoomFillDirectTelemetryV4));
    out.push_back(MakeMethod("roomFillDirectAudioLevelsV4", &NapiRoomFillDirectAudioLevelsV4));
    out.push_back(MakeMethod("roomGetReliableBufferedAmount", &NapiRoomGetReliableBufferedAmount));
    out.push_back(MakeMethod("roomSetFrameTraceConfig", &NapiRoomSetFrameTraceConfig));
    out.push_back(MakeMethod("roomGetFrameTraceSnapshot", &NapiRoomGetFrameTraceSnapshot));
    out.push_back(MakeMethod("roomReportFramePresentation", &NapiRoomReportFramePresentation));

    out.push_back(MakeMethod("videoSourceCreate", &NapiVideoSourceCreate));
    out.push_back(MakeMethod("videoSourcePushFrame", &NapiVideoSourcePushFrame));
    out.push_back(MakeMethod("videoSourcePushFrameWithMetadata", &NapiVideoSourcePushFrameWithMetadata));
    out.push_back(MakeMethod("encodedVideoSourceCreate", &NapiEncodedVideoSourceCreate));
    out.push_back(MakeMethod("encodedVideoSourcePush", &NapiEncodedVideoSourcePush));
    out.push_back(MakeMethod("encodedVideoSourceTakeFeedback", &NapiEncodedVideoSourceTakeFeedback));
    out.push_back(MakeMethod("videoSourceMuteOnReconnect", &NapiVideoSourceMuteOnReconnect));
    out.push_back(MakeMethod("videoSourceDestroy", &NapiVideoSourceDestroy));

    out.push_back(MakeMethod("audioSourceCreate", &NapiAudioSourceCreate));
    out.push_back(MakeMethod("audioSourcePushPcm", &NapiAudioSourcePushPcm));
    out.push_back(MakeMethod("audioSourceMuteOnReconnect", &NapiAudioSourceMuteOnReconnect));
    out.push_back(MakeMethod("audioSourceDestroy", &NapiAudioSourceDestroy));

    out.push_back(MakeMethod("videoFrameGetView", &NapiVideoFrameGetView));
    out.push_back(MakeMethod("videoFrameGetMetadata", &NapiVideoFrameGetMetadata));
    out.push_back(MakeMethod("videoFrameCopyI420", &NapiVideoFrameCopyI420));
    out.push_back(MakeMethod("videoFrameRetain", &NapiVideoFrameRetain));
    out.push_back(MakeMethod("videoFrameRelease", &NapiVideoFrameRelease));

    out.push_back(MakeMethod("roomSetMediaCallbacks", &NapiRoomSetMediaCallbacks));
    out.push_back(MakeMethod("roomSetRemoteAudioPcmEnabled", &NapiRoomSetRemoteAudioPcmEnabled));
    out.push_back(MakeMethod("roomSetParticipantVolume", &NapiRoomSetParticipantVolume));
    out.push_back(MakeMethod("roomSetParticipantMuted", &NapiRoomSetParticipantMuted));
    out.push_back(MakeMethod("roomPublishVideoTrackAsync", &NapiRoomPublishVideoTrackAsync));
    out.push_back(MakeMethod("roomPublishAudioTrackAsync", &NapiRoomPublishAudioTrackAsync));
    out.push_back(MakeMethod("roomUnpublishTrackAsync", &NapiRoomUnpublishTrackAsync));
    out.push_back(MakeMethod("roomSetLocalTrackMutedAsync", &NapiRoomSetLocalTrackMutedAsync));
    out.push_back(MakeMethod("roomSetLocalAudioMutedAsync", &NapiRoomSetLocalAudioMutedAsync));
    out.push_back(MakeMethod("roomSetLocalVideoMutedAsync", &NapiRoomSetLocalVideoMutedAsync));
    out.push_back(MakeMethod("roomSetAudioOutputMuted", &NapiRoomSetAudioOutputMuted));
    out.push_back(MakeMethod("roomIsAudioOutputMuted", &NapiRoomIsAudioOutputMuted));

    out.push_back(MakeMethod("roomConfigureRemoteMediaPlan", &NapiRoomConfigureRemoteMediaPlan));
    out.push_back(MakeMethod("roomUpdateRemoteMediaPlanBudget", &NapiRoomUpdateRemoteMediaPlanBudget));
    out.push_back(MakeMethod("roomSubmitViewportIntent", &NapiRoomSubmitViewportIntent));
    out.push_back(MakeMethod("roomGetRemoteMediaPlanStatus", &NapiRoomGetRemoteMediaPlanStatus));

    out.push_back(MakeMethod("roomSetDataCallbacks", &NapiRoomSetDataCallbacks));
    out.push_back(MakeMethod("roomPublishData", &NapiRoomPublishData));
    out.push_back(MakeMethod("roomSendText", &NapiRoomSendText));
    out.push_back(MakeMethod("roomPublishDtmf", &NapiRoomPublishDtmf));
    out.push_back(MakeMethod("roomPrepareCaptionAgent", &NapiRoomPrepareCaptionAgent));
    out.push_back(MakeMethod("roomPublishAgentCaptionEx", &NapiRoomPublishAgentCaptionEx));
    out.push_back(MakeMethod("roomPublishDataTrackAsync", &NapiRoomPublishDataTrackAsync));
    out.push_back(MakeMethod("dataTrackTryPush", &NapiDataTrackTryPush));
    out.push_back(MakeMethod("dataTrackSid", &NapiDataTrackSid));
    out.push_back(MakeMethod("dataTrackUnpublish", &NapiDataTrackUnpublish));
    out.push_back(MakeMethod("dataTrackDestroy", &NapiDataTrackDestroy));
    out.push_back(MakeMethod("roomSubscribeDataTrackAsync", &NapiRoomSubscribeDataTrackAsync));
    out.push_back(MakeMethod("remoteDataTrackSubscriptionId", &NapiRemoteDataTrackSubscriptionId));
    out.push_back(MakeMethod("remoteDataTrackIsCurrent", &NapiRemoteDataTrackIsCurrent));
    out.push_back(MakeMethod("remoteDataTrackSetPipelineOptions", &NapiRemoteDataTrackSetPipelineOptions));
    out.push_back(MakeMethod("remoteDataTrackClose", &NapiRemoteDataTrackClose));
    out.push_back(MakeMethod("remoteDataTrackDestroy", &NapiRemoteDataTrackDestroy));

    out.push_back(MakeMethod("whiteboardDeriveDocumentId", &NapiWhiteboardDeriveDocumentId));
    out.push_back(MakeMethod("roomWhiteboardConfigure", &NapiRoomWhiteboardConfigure));
    out.push_back(MakeMethod("roomWhiteboardSubmitStroke", &NapiRoomWhiteboardSubmitStroke));
    out.push_back(MakeMethod("roomWhiteboardSubmitCommand", &NapiRoomWhiteboardSubmitCommand));
    out.push_back(MakeMethod("roomWhiteboardSetLocked", &NapiRoomWhiteboardSetLocked));
    out.push_back(MakeMethod("roomWhiteboardSetWritersOpen", &NapiRoomWhiteboardSetWritersOpen));
    out.push_back(MakeMethod("roomWhiteboardRetire", &NapiRoomWhiteboardRetire));

    out.push_back(MakeMethod("roomRegisterRpcMethod", &NapiRoomRegisterRpcMethod));
    out.push_back(MakeMethod("roomUnregisterRpcMethod", &NapiRoomUnregisterRpcMethod));
    out.push_back(MakeMethod("roomPerformRpcAsync", &NapiRoomPerformRpcAsync));
    out.push_back(MakeMethod("roomSetE2eeCallbacks", &NapiRoomSetE2eeCallbacks));
    out.push_back(MakeMethod("roomE2eeEnable", &NapiRoomE2eeEnable));
    out.push_back(MakeMethod("roomE2eeSetSharedKey", &NapiRoomE2eeSetSharedKey));
    out.push_back(MakeMethod("roomE2eeRatchetSharedKey", &NapiRoomE2eeRatchetSharedKey));
    out.push_back(MakeMethod("roomE2eeGetStatus", &NapiRoomE2eeGetStatus));
    out.push_back(MakeMethod("roomE2eeRecoverSharedKey", &NapiRoomE2eeRecoverSharedKey));
    out.push_back(MakeMethod("createInviteKey", &NapiCreateInviteKey));
    out.push_back(MakeMethod("destroyInviteKey", &NapiDestroyInviteKey));
    out.push_back(MakeMethod("inviteKeyRoomSid", &NapiInviteKeyRoomSid));
    out.push_back(MakeMethod("inviteKeyMessage", &NapiInviteKeyMessage));
    out.push_back(MakeMethod("inviteKeyRespond", &NapiInviteKeyRespond));
    out.push_back(MakeMethod("inviteKeyVerify", &NapiInviteKeyVerify));

    out.push_back(MakeMethod("tokenSourceCreateEndpoint", &NapiTokenSourceCreateEndpoint));
    out.push_back(MakeMethod("tokenSourceFetchAsync", &NapiTokenSourceFetchAsync));
    out.push_back(MakeMethod("tokenSourceInvalidate", &NapiTokenSourceInvalidate));
    out.push_back(MakeMethod("tokenSourceDestroy", &NapiTokenSourceDestroy));
}

} // namespace cohavora::ohos_napi
