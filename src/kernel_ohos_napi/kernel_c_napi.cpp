// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "napi_common.h"

#include "business_c/cohavora_business_c.h"
#include "kernel_c/cohavora_kernel_c.h"
#include "rtc/ohos/ohos_avcodec_video_decoder.h"
#include "rtc/ohos/ohos_avcodec_video_encoder.h"
#include "rtc/ohos/ohos_log.h"
#include "rtc/ohos/ohos_tls_bridge.h"
#include "rtc/ohos/ohos_xcomponent_renderer.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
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
struct CompletionContext {
    napi_threadsafe_function tsfn = nullptr;
    bool is_track_publish = false;
    bool is_data_track = false;
};

struct CompletionPayload {
    int32_t status = 0;
    std::string sid;
    std::string detail;
    cohavora_local_data_track* data_track = nullptr;
};

void CallCompletionJs(napi_env env, napi_value js_cb, void* ctx, void* data) {
    std::unique_ptr<CompletionPayload> payload(static_cast<CompletionPayload*>(data));
    auto* meta = static_cast<CompletionContext*>(ctx);
    if (env && js_cb && payload) {
        if (meta && meta->is_data_track) {
            napi_value argv[3] = {
                MakeInt32(env, payload->status),
                payload->data_track
                    ? WrapHandle(env, HandleMagic::kDataTrack, payload->data_track)
                    : MakeNull(env),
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
    }
    if (meta) {
        if (meta->tsfn) {
            napi_release_threadsafe_function(meta->tsfn, napi_tsfn_release);
        }
        delete meta;
    }
}

void OnCompletionStatic(cohavora_status status, const char* safe_detail, void* user_data) {
    auto* ctx = static_cast<CompletionContext*>(user_data);
    if (!ctx) return;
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
    auto* ctx = static_cast<CompletionContext*>(user_data);
    if (!ctx) return;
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
    if (!ctx) {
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

struct RpcResponseContext {
    napi_threadsafe_function tsfn = nullptr;
};

struct RpcResponsePayload {
    int32_t status = 0;
    int32_t rpc_error_code = 0;
    std::string payload;
    std::string detail;
};

void CallRpcResponseJs(napi_env env, napi_value js_cb, void* ctx, void* data) {
    std::unique_ptr<RpcResponsePayload> payload(static_cast<RpcResponsePayload*>(data));
    auto* meta = static_cast<RpcResponseContext*>(ctx);
    if (env && js_cb && payload) {
        napi_value argv[4] = {
            MakeInt32(env, payload->status),
            MakeInt32(env, payload->rpc_error_code),
            MakeStringView(env, payload->payload),
            MakeString(env, payload->detail.c_str()),
        };
        CallSafe(env, js_cb, 4, argv);
    }
    if (meta) {
        if (meta->tsfn) {
            napi_release_threadsafe_function(meta->tsfn, napi_tsfn_release);
        }
        delete meta;
    }
}

void OnRpcResponseStatic(cohavora_status status,
                         int32_t rpc_error_code,
                         const char* payload_bytes,
                         size_t payload_len,
                         const char* safe_detail,
                         void* user_data) {
    auto* ctx = static_cast<RpcResponseContext*>(user_data);
    if (!ctx) return;
    auto payload = std::make_unique<RpcResponsePayload>();
    payload->status = status;
    payload->rpc_error_code = rpc_error_code;
    if (payload_bytes && payload_len > 0) {
        payload->payload.assign(payload_bytes, payload_len);
    }
    payload->detail = safe_detail ? safe_detail : "";
    if (!DispatchTsfn(ctx->tsfn, std::move(payload))) {
        ReleaseTsfn(ctx->tsfn);
        delete ctx;
    }
}

struct RoomBox {
    // Changed only on the JS thread. A queued stats request keeps native callback userdata alive.
    unsigned references = 1;
    void ReleaseReference() {
        if (--references == 0) delete this;
    }
    void Retire() {
        destroyed.store(true, std::memory_order_release);
        ReleaseReference();
    }
    cohavora_room* room = nullptr;
    std::atomic<bool> destroyed{false};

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
    std::atomic<bool> deliver_video_to_js{false};

    // Data / text / transcription callbacks
    napi_threadsafe_function on_data_received = nullptr;
    napi_threadsafe_function on_data_track_pub = nullptr;
    napi_threadsafe_function on_data_track_unpub = nullptr;
    napi_threadsafe_function on_text_stream = nullptr;
    napi_threadsafe_function on_transcription = nullptr;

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

    ~RoomBox() {
        Destroy();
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
    }

    void ReleaseDataCallbacks() {
        ReleaseTsfn(on_data_received);
        ReleaseTsfn(on_data_track_pub);
        ReleaseTsfn(on_data_track_unpub);
        ReleaseTsfn(on_text_stream);
        ReleaseTsfn(on_transcription);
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

    void Destroy();
};

struct RpcMethodSlot {
    std::string method;
    napi_threadsafe_function tsfn = nullptr;
    std::atomic<bool> active{true};
    ~RpcMethodSlot() {
        active.store(false, std::memory_order_release);
        ReleaseTsfn(tsfn);
    }
};

void RoomBox::Destroy() {
    destroyed.store(true, std::memory_order_release);
    if (room) {
        livekit::ohos::OhosXComponentRendererRegistry::Instance().UnbindAllForRoom(room);
        cohavora_room_destroy(room);
        room = nullptr;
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
    {
        std::lock_guard<std::mutex> lock(rpc_mutex);
        rpc_slots.clear();
    }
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
    std::vector<uint8_t> bytes;
    std::vector<int16_t> pcm;
    cohavora_video_frame* frame = nullptr;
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
        napi_value argv[4] = {
            MakeString(env, p->s1.c_str()),
            MakeString(env, p->s2.c_str()),
            MakeInt32(env, p->i1),
            MakeInt32(env, p->i2),
        };
        CallSafe(env, js_cb, 4, argv);
    }
}

void CallTrackUnsubscribedJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (env && js_cb && p) {
        napi_value argv[3] = {
            MakeString(env, p->s1.c_str()),
            MakeString(env, p->s2.c_str()),
            MakeInt32(env, p->i1),
        };
        CallSafe(env, js_cb, 3, argv);
    }
}

void CallRemoteVideoFrameJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (!p) return;
    if (env && js_cb && p->frame) {
        napi_value frame_handle = WrapHandle(
            env, HandleMagic::kVideoFrame, p->frame,
            [](void* f) { cohavora_video_frame_release(static_cast<cohavora_video_frame*>(f)); });
        p->frame = nullptr;
        napi_value argv[3] = {
            MakeString(env, p->s1.c_str()),
            MakeString(env, p->s2.c_str()),
            frame_handle,
        };
        CallSafe(env, js_cb, 3, argv);
    } else if (p->frame) {
        cohavora_video_frame_release(p->frame);
        p->frame = nullptr;
    }
}

void CallRemoteAudioFrameJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (!env || !js_cb || !p) return;
    const size_t bytes_len = p->pcm.size() * sizeof(int16_t);
    void* ab_ptr = nullptr;
    napi_value ab = nullptr;
    napi_create_arraybuffer(env, bytes_len, &ab_ptr, &ab);
    if (bytes_len > 0 && ab_ptr) {
        std::memcpy(ab_ptr, p->pcm.data(), bytes_len);
    }
    napi_value i16_arr = nullptr;
    napi_create_typedarray(env, napi_int16_array, p->pcm.size(), ab, 0, &i16_arr);
    napi_value argv[5] = {
        MakeString(env, p->s1.c_str()),
        MakeString(env, p->s2.c_str()),
        i16_arr,
        MakeInt32(env, p->i1),
        MakeInt32(env, p->i2),
    };
    CallSafe(env, js_cb, 5, argv);
}

void CallDataReceivedJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (!env || !js_cb || !p) return;
    napi_value argv[3] = {
        MakeString(env, p->s1.c_str()),
        MakeString(env, p->s2.c_str()),
        MakeUint8Array(env, p->bytes.data(), p->bytes.size()),
    };
    CallSafe(env, js_cb, 3, argv);
}

void CallDataTrackPubJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (!env || !js_cb || !p) return;
    napi_value argv[4] = {
        MakeString(env, p->s1.c_str()),
        MakeString(env, p->s2.c_str()),
        MakeString(env, p->s3.c_str()),
        MakeBool(env, p->b1),
    };
    CallSafe(env, js_cb, 4, argv);
}

void CallDataTrackUnpubJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (!env || !js_cb || !p) return;
    napi_value argv[2] = {MakeString(env, p->s1.c_str()), MakeString(env, p->s2.c_str())};
    CallSafe(env, js_cb, 2, argv);
}

void CallTextStreamJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (!env || !js_cb || !p) return;
    napi_value argv[4] = {
        MakeString(env, p->s1.c_str()),
        MakeString(env, p->s2.c_str()),
        MakeString(env, p->s3.c_str()),
        MakeStringView(env, p->s4),
    };
    CallSafe(env, js_cb, 4, argv);
}

void CallTranscriptionJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<SimpleEventPayload> p(static_cast<SimpleEventPayload*>(data));
    if (!env || !js_cb || !p) return;
    napi_value argv[8] = {
        MakeString(env, p->s1.c_str()),
        MakeString(env, p->s2.c_str()),
        MakeString(env, p->s3.c_str()),
        MakeString(env, p->s4.c_str()),
        MakeString(env, p->s5.c_str()),
        MakeInt64Number(env, p->ts_ms),
        MakeBool(env, p->b1),
        MakeBool(env, p->b2),
    };
    CallSafe(env, js_cb, 8, argv);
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
};

void CallRpcHandlerJs(napi_env env, napi_value js_cb, void*, void* data) {
    auto req = *static_cast<std::shared_ptr<RpcInvocationSync>*>(data);
    delete static_cast<std::shared_ptr<RpcInvocationSync>*>(data);
    if (!env || !js_cb || !req) {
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
    if (ret && !IsNullOrUndefined(env, ret)) {
        napi_valuetype vt = napi_undefined;
        napi_typeof(env, ret, &vt);
        if (vt == napi_string) {
            GetUtf8(env, ret, &out_payload);
        } else if (vt == napi_object) {
            code = GetPropInt32(env, ret, "rpcErrorCode", 0);
            out_payload = GetPropString(env, ret, "payload", "");
            out_error = GetPropString(env, ret, "error", "");
        }
    }
    {
        std::lock_guard<std::mutex> lock(req->mutex);
        req->rpc_error_code = code;
        req->out_payload = std::move(out_payload);
        req->out_error = std::move(out_error);
        req->done = true;
    }
    req->cv.notify_all();
}

cohavora_status OnRpcMethodInvokeStatic(const cohavora_rpc_invocation* invocation,
                                        cohavora_rpc_handler_result* result,
                                        void* user_data) {
    if (IsJsMainThread() || IsEnvDestroying()) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
    auto* slot = static_cast<RpcMethodSlot*>(user_data);
    if (!slot || !slot->active.load(std::memory_order_acquire) || !invocation || !result) {
        return COHAVORA_STATUS_RPC_ERROR;
    }
    napi_threadsafe_function tsfn = slot->tsfn;
    if (!tsfn || napi_acquire_threadsafe_function(tsfn) != napi_ok) {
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

void OnRemoteTrackSub(const char* pid, const char* sid, int32_t kind, int32_t source, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->s1 = pid ? pid : "";
    p->s2 = sid ? sid : "";
    p->i1 = kind;
    p->i2 = source;
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_remote_track_sub, std::move(p));
}
void OnRemoteTrackUnsub(const char* pid, const char* sid, int32_t kind, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->s1 = pid ? pid : "";
    p->s2 = sid ? sid : "";
    p->i1 = kind;
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_remote_track_unsub, std::move(p));
}
void OnRemoteVideoFrame(const char* pid, const char* sid, cohavora_video_frame* frame, void* ud) {
    auto* box = static_cast<RoomBox*>(ud);
    if (!frame) return;
    if (!box || box->destroyed.load(std::memory_order_acquire)) {
        cohavora_video_frame_release(frame);
        return;
    }
    const std::string p_id = pid ? pid : "";
    const std::string t_sid = sid ? sid : "";

    // Zero-copy C++ direct dispatch to bound <XComponent> GPU/GLES2 renderers!
    livekit::ohos::OhosXComponentRendererRegistry::Instance().DispatchRoomFrame(
        box->room, p_id, t_sid, frame);

    if (box->deliver_video_to_js.load(std::memory_order_acquire)) {
        napi_threadsafe_function tsfn = nullptr;
        {
            std::lock_guard<std::mutex> lock(box->cb_mutex);
            tsfn = box->on_remote_video;
            if (tsfn && napi_acquire_threadsafe_function(tsfn) != napi_ok) {
                tsfn = nullptr;
            }
        }
        if (tsfn) {
            auto p = std::make_unique<SimpleEventPayload>();
            p->s1 = p_id;
            p->s2 = t_sid;
            p->frame = frame; // Transfers C caller's owned frame ref to JS handler
            if (DispatchTsfn(tsfn, std::move(p))) {
                napi_release_threadsafe_function(tsfn, napi_tsfn_release);
                return;
            }
            napi_release_threadsafe_function(tsfn, napi_tsfn_release);
        }
    }
    cohavora_video_frame_release(frame);
}

void OnRemoteAudioFrame(const char* pid, const char* sid,
                        const cohavora_audio_frame_view* frame, void* ud) {
    auto* box = static_cast<RoomBox*>(ud);
    if (!box || box->destroyed.load(std::memory_order_acquire) || !frame || !frame->samples) return;
    {
        std::lock_guard<std::mutex> lock(box->cb_mutex);
        if (!box->on_remote_audio) return;
    }
    auto p = std::make_unique<SimpleEventPayload>();
    p->s1 = pid ? pid : "";
    p->s2 = sid ? sid : "";
    p->i1 = frame->sample_rate;
    p->i2 = frame->num_channels;
    const size_t total = frame->samples_per_channel * static_cast<size_t>(std::max(1, frame->num_channels));
    p->pcm.assign(frame->samples, frame->samples + total);
    FireTsfn(box, &RoomBox::on_remote_audio, std::move(p));
}

void OnDataReceived(const char* pid, const char* topic,
                    const uint8_t* payload, size_t len, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->s1 = pid ? pid : "";
    p->s2 = topic ? topic : "";
    if (payload && len > 0) p->bytes.assign(payload, payload + len);
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_data_received, std::move(p));
}
void OnRemoteDataTrackPub(const char* pid, const char* sid, const char* name,
                          uint8_t uses_e2ee, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->s1 = pid ? pid : "";
    p->s2 = sid ? sid : "";
    p->s3 = name ? name : "";
    p->b1 = uses_e2ee != 0;
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_data_track_pub, std::move(p));
}
void OnRemoteDataTrackUnpub(const char* pid, const char* sid, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->s1 = pid ? pid : "";
    p->s2 = sid ? sid : "";
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_data_track_unpub, std::move(p));
}
void OnTextStream(const char* pid, const char* topic, const char* stream_id,
                  const char* text, size_t text_len, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
    p->s1 = pid ? pid : "";
    p->s2 = topic ? topic : "";
    p->s3 = stream_id ? stream_id : "";
    if (text && text_len > 0) p->s4.assign(text, text_len);
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_text_stream, std::move(p));
}
void OnTranscription(const char* speaker, const char* seg_id, const char* text,
                     const char* source_text, const char* lang, int64_t ts_ms,
                     uint8_t is_final, uint8_t is_translated, void* ud) {
    auto p = std::make_unique<SimpleEventPayload>();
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

void OnPlanAppliedStatic(const cohavora_remote_media_plan_result* result, void* ud) {
    if (!result) return;
    auto p = std::make_unique<OwnedPlanResult>(CopyPlanResult(result));
    FireTsfn(static_cast<RoomBox*>(ud), &RoomBox::on_plan_applied, std::move(p));
}

void OnCatalogChangedStatic(uint64_t gen, uint64_t rev,
                            const cohavora_remote_publication_view* pubs,
                            size_t count, void* ud) {
    auto p = std::make_unique<CatalogPayload>();
    p->native_room_generation = gen;
    p->catalog_revision = rev;
    if (pubs && count > 0) {
        p->publications.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            OwnedPublicationView v{};
            v.participant_identity = pubs[i].participant_identity ? pubs[i].participant_identity : "";
            v.participant_name = pubs[i].participant_name ? pubs[i].participant_name : "";
            v.publication_sid = pubs[i].publication_sid ? pubs[i].publication_sid : "";
            v.kind = pubs[i].kind;
            v.source = pubs[i].source;
            v.muted = pubs[i].muted != 0;
            v.subscription_allowed = pubs[i].subscription_allowed != 0;
            v.media_available = pubs[i].media_available != 0;
            v.source_width = pubs[i].source_width;
            v.source_height = pubs[i].source_height;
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
        cohavora_room_media_callbacks default_media{};
        default_media.struct_size = sizeof(default_media);
        default_media.user_data = box.get();
        default_media.on_remote_video_frame = &OnRemoteVideoFrame;
        cohavora_room_set_media_callbacks(box->room, &default_media);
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
    cohavora_room* room = GetRoom(env, argv[0]);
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

    auto* ctx = new (std::nothrow) CompletionContext{};
    if (!ctx) return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    if (!CreateThreadsafeCallback(env, argv[2], "lk_connect_done", &CallCompletionJs, ctx, &ctx->tsfn)) {
        delete ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    const cohavora_status st = cohavora_room_connect_async(room, &opts, &OnCompletionStatic, ctx);
    if (st != COHAVORA_STATUS_OK) {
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
    cohavora_room* room = GetRoom(env, argv[0]);
    if (!room) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    auto* ctx = new (std::nothrow) CompletionContext{};
    if (!ctx) return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    if (!CreateThreadsafeCallback(env, argv[1], "lk_disconnect_done", &CallCompletionJs, ctx, &ctx->tsfn)) {
        delete ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const cohavora_status st = cohavora_room_disconnect_async(room, &OnCompletionStatic, ctx);
    if (st != COHAVORA_STATUS_OK) {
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

napi_value NapiRoomGetParticipants(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? GetRoom(env, argv[0]) : nullptr;

    struct Item {
        std::string identity;
        std::string name;
        bool is_local = false;
    };
    std::vector<Item> items;
    if (room) {
        cohavora_room_visit_participants(
            room,
            [](const char* id, const char* name, uint8_t is_local, void* ud) {
                auto* list = static_cast<std::vector<Item>*>(ud);
                list->push_back(Item{id ? id : "", name ? name : "", is_local != 0});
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

napi_value MakeStatsResult(napi_env env, cohavora_status st, const cohavora_room_stats_snapshot& s) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, st));
    if (st == COHAVORA_STATUS_OK) {
        napi_value stats = nullptr;
        napi_create_object(env, &stats);
        SetProp(env, stats, "timestampMs", MakeInt64Number(env, s.timestamp_ms));
        SetProp(env, stats, "rttMs", MakeDouble(env, s.rtt_ms));
        SetProp(env, stats, "jitterMs", MakeDouble(env, s.jitter_ms));
        SetProp(env, stats, "packetLossPercent", MakeDouble(env, s.packet_loss_percent));
        SetProp(env, stats, "totalBytesSent", MakeUint64Number(env, s.total_bytes_sent));
        SetProp(env, stats, "totalBytesReceived", MakeUint64Number(env, s.total_bytes_received));
        SetProp(env, stats, "availableOutgoingBitrateBps", MakeDouble(env, s.available_outgoing_bitrate_bps));
        SetProp(env, stats, "inboundPacketsReceived", MakeUint64Number(env, s.inbound_packets_received));
        SetProp(env, stats, "inboundPacketsLost", MakeInt64Number(env, s.inbound_packets_lost));
        SetProp(env, stats, "outboundPacketsSent", MakeUint64Number(env, s.outbound_packets_sent));
        SetProp(env, stats, "retransmittedPacketsSent", MakeUint64Number(env, s.retransmitted_packets_sent));
        SetProp(env, stats, "videoSendWidth", MakeUint32(env, s.video_send_width));
        SetProp(env, stats, "videoSendHeight", MakeUint32(env, s.video_send_height));
        SetProp(env, stats, "videoSendFps", MakeDouble(env, s.video_send_fps));
        SetProp(env, stats, "videoRecvWidth", MakeUint32(env, s.video_recv_width));
        SetProp(env, stats, "videoRecvHeight", MakeUint32(env, s.video_recv_height));
        SetProp(env, stats, "videoRecvFps", MakeDouble(env, s.video_recv_fps));
        SetProp(env, stats, "videoFreezeCount", MakeUint32(env, s.video_freeze_count));
        SetProp(env, stats, "videoFramesDropped", MakeUint32(env, s.video_frames_dropped));
        SetProp(env, stats, "audioJitterBufferDelayMs", MakeDouble(env, s.audio_jitter_buffer_delay_ms));
        SetProp(env, stats, "audioConcealedSamples", MakeUint64Number(env, s.audio_concealed_samples));
        SetProp(env, stats, "audioTotalSamples", MakeUint64Number(env, s.audio_total_samples));
        SetProp(env, stats, "powerEfficientEncoder", MakeBool(env, s.power_efficient_encoder != 0));
        SetProp(env, stats, "powerEfficientDecoder", MakeBool(env, s.power_efficient_decoder != 0));
        SetProp(env, stats, "peerConnectionCount", MakeUint32(env, s.peer_connection_count));
        SetProp(env, stats, "successfulPeerConnectionCount", MakeUint32(env, s.successful_peer_connection_count));
        SetProp(env, stats, "videoEncoderImpl", MakeString(env, s.video_encoder_impl));
        SetProp(env, stats, "videoDecoderImpl", MakeString(env, s.video_decoder_impl));
        SetProp(env, stats, "videoSendCodec", MakeString(env, s.video_send_codec));
        SetProp(env, stats, "videoRecvCodec", MakeString(env, s.video_recv_codec));
        SetProp(env, stats, "audioCodec", MakeString(env, s.audio_codec));
        SetProp(env, stats, "qualityLimitationReason", MakeString(env, s.quality_limitation_reason));
        SetProp(env, stats, "transportProtocol", MakeString(env, s.transport_protocol));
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
    cohavora_room_stats_snapshot snapshot{};
};

napi_value NapiRoomGetStatsSnapshot(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    auto request = std::make_unique<RoomStatsRequest>();
    napi_value promise = nullptr;
    if (napi_create_promise(env, &request->deferred, &promise) != napi_ok) return nullptr;
    request->box = argc ? UnwrapHandle<RoomBox>(env, argv[0], HandleMagic::kRoom) : nullptr;
    auto execute = [](napi_env, void* data) {
        auto* req = static_cast<RoomStatsRequest*>(data);
        req->snapshot.struct_size = sizeof(req->snapshot);
        if (!req->box->destroyed.load(std::memory_order_acquire)) {
            req->status = cohavora_room_get_stats_snapshot(req->box->room, &req->snapshot);
        }
    };
    auto complete = [](napi_env env, napi_status status, void* data) {
        std::unique_ptr<RoomStatsRequest> req(static_cast<RoomStatsRequest*>(data));
        if (env) {
            napi_resolve_deferred(env, req->deferred, MakeStatsResult(env,
                status == napi_ok ? req->status : COHAVORA_STATUS_INTERNAL_ERROR, req->snapshot));
            napi_delete_async_work(env, req->work);
        }
        req->box->ReleaseReference();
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

// -------------------------------------------------------------------------
// Media Sources, Frames, & Publishing
// -------------------------------------------------------------------------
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
        ? WrapHandle(env, HandleMagic::kVideoSource, src,
                     [](void* p) { cohavora_video_source_destroy(static_cast<cohavora_video_source*>(p)); })
        : MakeNull(env));
    return out;
}

napi_value NapiVideoSourcePushFrame(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    auto* src = UnwrapHandle<cohavora_video_source>(env, argv[0], HandleMagic::kVideoSource);
    if (!src || IsNullOrUndefined(env, argv[1])) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    cohavora_video_frame_view view{};
    view.struct_size = sizeof(view);
    view.pixel_format = GetPropUint32(env, argv[1], "pixelFormat", COHAVORA_PIXEL_FORMAT_I420);
    view.width = GetPropUint32(env, argv[1], "width", 0);
    view.height = GetPropUint32(env, argv[1], "height", 0);
    view.rotation_degrees = GetPropUint32(env, argv[1], "rotationDegrees", 0);
    view.color_matrix = GetPropUint32(env, argv[1], "colorMatrix", 0);
    view.color_range = GetPropUint32(env, argv[1], "colorRange", 0);
    view.timestamp_us = GetPropInt64(env, argv[1], "timestampUs", 0);

    napi_value planes_val = GetProp(env, argv[1], "planes");
    bool is_arr = false;
    if (planes_val && napi_is_array(env, planes_val, &is_arr) == napi_ok && is_arr) {
        uint32_t count = 0;
        napi_get_array_length(env, planes_val, &count);
        if (count > 3) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
        view.plane_count = count;
        for (uint32_t i = 0; i < count; ++i) {
            napi_value p_obj = nullptr;
            if (napi_get_element(env, planes_val, i, &p_obj) != napi_ok || !p_obj) {
                return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
            }
            const uint8_t* data = nullptr;
            size_t byte_count = 0;
            if (!BorrowByteSpan(env, GetProp(env, p_obj, "data"), &data, &byte_count)) {
                return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
            }
            view.planes[i].data = data;
            view.planes[i].byte_count = static_cast<uint32_t>(byte_count);
            view.planes[i].stride_bytes = GetPropUint32(env, p_obj, "strideBytes", 0);
            view.planes[i].width_samples = GetPropUint32(env, p_obj, "widthSamples", 0);
            view.planes[i].height_samples = GetPropUint32(env, p_obj, "heightSamples", 0);
        }
    }
    return MakeInt32(env, cohavora_video_source_push_frame(src, &view));
}

napi_value NapiVideoSourceMuteOnReconnect(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (auto* src = UnwrapHandle<cohavora_video_source>(env, argv[0], HandleMagic::kVideoSource)) {
            cohavora_video_source_mute_on_reconnect(src);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiVideoSourceDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* src = static_cast<cohavora_video_source*>(
            ClearHandle(env, argv[0], HandleMagic::kVideoSource));
        if (src) cohavora_video_source_destroy(src);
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
    auto* src = ExtractAudioSourceFromNapiArg(env, argv[0]);
    const uint8_t* ptr = nullptr;
    size_t bytes_len = 0;
    int32_t samples_per_ch = 0;
    int32_t rate = 0;
    int32_t ch = 0;
    int32_t timeout_ms = 0;
    if (!src || !BorrowByteSpan(env, argv[1], &ptr, &bytes_len) ||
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
    return MakeInt32(env, cohavora_audio_source_push_pcm(src, &view, timeout_ms));
}

napi_value NapiAudioSourceMuteOnReconnect(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (auto* src = ExtractAudioSourceFromNapiArg(env, argv[0])) {
            cohavora_audio_source_mute_on_reconnect(src);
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
        cohavora_room_media_callbacks cb{};
        cb.struct_size = sizeof(cb);
        cb.user_data = box;
        cb.on_remote_video_frame = &OnRemoteVideoFrame;
        return MakeInt32(env, cohavora_room_set_media_callbacks(box->room, &cb));
    }

    napi_value cbs = argv[1];
    cohavora_room_media_callbacks cb{};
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
    }
    return MakeInt32(env, cohavora_room_set_media_callbacks(box->room, &cb));
}

napi_value NapiRoomPublishVideoTrackAsync(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 4) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    auto* src = UnwrapHandle<cohavora_video_source>(env, argv[1], HandleMagic::kVideoSource);
    if (!room || !src) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    std::string track_name;
    std::string video_codec;
    cohavora_video_publish_options opts{};
    opts.struct_size = sizeof(opts);
    if (!IsNullOrUndefined(env, argv[2])) {
        opts.source = GetPropInt32(env, argv[2], "source", COHAVORA_TRACK_SOURCE_CAMERA);
        track_name = GetPropString(env, argv[2], "trackName");
        video_codec = GetPropString(env, argv[2], "videoCodec");
        opts.track_name = track_name.empty() ? nullptr : track_name.c_str();
        opts.video_codec = video_codec.empty() ? nullptr : video_codec.c_str();
        opts.simulcast = GetPropBool(env, argv[2], "simulcast", true) ? 1 : 0;
    }

    auto* ctx = new (std::nothrow) CompletionContext{};
    if (!ctx) return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    ctx->is_track_publish = true;
    if (!CreateThreadsafeCallback(env, argv[3], "lk_pub_video", &CallCompletionJs, ctx, &ctx->tsfn)) {
        delete ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const cohavora_status st = cohavora_room_publish_video_track_async(
        room, src, &opts, &OnTrackPublishStatic, ctx);
    if (st != COHAVORA_STATUS_OK) {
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
    cohavora_room* room = GetRoom(env, argv[0]);
    auto* src = ExtractAudioSourceFromNapiArg(env, argv[1]);
    if (!room || !src) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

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
    const cohavora_status st = cohavora_room_publish_audio_track_async(
        room, src, &opts, &OnTrackPublishStatic, ctx);
    if (st != COHAVORA_STATUS_OK) {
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
    cohavora_room* room = GetRoom(env, argv[0]);
    std::string track_sid;
    if (!room || !GetUtf8(env, argv[1], &track_sid)) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    auto* ctx = new (std::nothrow) CompletionContext{};
    if (!ctx) return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    if (!CreateThreadsafeCallback(env, argv[2], "lk_unpub", &CallCompletionJs, ctx, &ctx->tsfn)) {
        delete ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const cohavora_status st = cohavora_room_unpublish_track_async(
        room, track_sid.c_str(), &OnCompletionStatic, ctx);
    if (st != COHAVORA_STATUS_OK) {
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
    cohavora_room* room = GetRoom(env, argv[0]);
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
    const cohavora_status st = cohavora_room_set_local_track_muted_async(
        room, sid.c_str(), muted ? 1 : 0, &OnCompletionStatic, ctx);
    if (st != COHAVORA_STATUS_OK) {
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
    cohavora_room* room = GetRoom(env, argv[0]);
    auto* src = ExtractAudioSourceFromNapiArg(env, argv[1]);
    bool muted = false;
    if (!room || !src || !GetBool(env, argv[2], &muted)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* ctx = new (std::nothrow) CompletionContext{};
    if (!ctx) return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    if (!CreateThreadsafeCallback(env, argv[3], "lk_mute_audio", &CallCompletionJs, ctx, &ctx->tsfn)) {
        delete ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const cohavora_status st = cohavora_room_set_local_audio_muted_async(
        room, src, muted ? 1 : 0, &OnCompletionStatic, ctx);
    if (st != COHAVORA_STATUS_OK) {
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
    cohavora_room* room = GetRoom(env, argv[0]);
    auto* src = UnwrapHandle<cohavora_video_source>(env, argv[1], HandleMagic::kVideoSource);
    bool muted = false;
    if (!room || !src || !GetBool(env, argv[2], &muted)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* ctx = new (std::nothrow) CompletionContext{};
    if (!ctx) return MakeInt32(env, COHAVORA_STATUS_INTERNAL_ERROR);
    if (!CreateThreadsafeCallback(env, argv[3], "lk_mute_video", &CallCompletionJs, ctx, &ctx->tsfn)) {
        delete ctx;
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const cohavora_status st = cohavora_room_set_local_video_muted_async(
        room, src, muted ? 1 : 0, &OnCompletionStatic, ctx);
    if (st != COHAVORA_STATUS_OK) {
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

    cohavora_remote_media_callbacks cb{};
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
    return MakeInt32(env, cohavora_room_configure_remote_media_plan(box->room, &cfg, &cb));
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
        return MakeInt32(env, cohavora_room_set_data_callbacks(box->room, nullptr));
    }

    napi_value cbs = argv[1];
    cohavora_room_data_callbacks cb{};
    cb.struct_size = sizeof(cb);
    cb.user_data = box;
    {
        std::lock_guard<std::mutex> lock(box->cb_mutex);
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onDataReceived"),
                                     "lk_data_rx", &CallDataReceivedJs, nullptr,
                                     &box->on_data_received)) {
            cb.on_data_received = &OnDataReceived;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onRemoteDataTrackPublished"),
                                     "lk_dt_pub", &CallDataTrackPubJs, nullptr,
                                     &box->on_data_track_pub)) {
            cb.on_remote_data_track_published = &OnRemoteDataTrackPub;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onRemoteDataTrackUnpublished"),
                                     "lk_dt_unpub", &CallDataTrackUnpubJs, nullptr,
                                     &box->on_data_track_unpub)) {
            cb.on_remote_data_track_unpublished = &OnRemoteDataTrackUnpub;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onTextStreamReceived"),
                                     "lk_text_rx", &CallTextStreamJs, nullptr,
                                     &box->on_text_stream)) {
            cb.on_text_stream_received = &OnTextStream;
        }
        if (CreateThreadsafeCallback(env, GetProp(env, cbs, "onTranscriptionSegment"),
                                     "lk_caption_rx", &CallTranscriptionJs, nullptr,
                                     &box->on_transcription)) {
            cb.on_transcription_segment = &OnTranscription;
        }
    }
    return MakeInt32(env, cohavora_room_set_data_callbacks(box->room, &cb));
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

napi_value NapiRoomPublishAgentCaption(napi_env env, napi_callback_info info) {
    size_t argc = 7;
    napi_value argv[7]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 7) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
    std::string speaker, track, segment, text, language;
    bool is_final = false;
    if (!room || !GetOptionalUtf8(env, argv[1], &speaker) ||
        !GetOptionalUtf8(env, argv[2], &track) || !GetOptionalUtf8(env, argv[3], &segment) ||
        !GetOptionalUtf8(env, argv[4], &text) || !GetOptionalUtf8(env, argv[5], &language) ||
        !GetBool(env, argv[6], &is_final)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_room_publish_agent_caption(
        room, speaker.c_str(), track.c_str(), segment.c_str(),
        text.c_str(), language.c_str(), is_final ? 1 : 0));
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
    cohavora_room* room = GetRoom(env, argv[0]);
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
    const cohavora_status st = cohavora_room_publish_data_track_async(
        room, &opts, &OnDataTrackPublishStatic, ctx);
    if (st != COHAVORA_STATUS_OK) {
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
    slot->method = method;
    if (!CreateThreadsafeCallback(env, argv[2], "lk_rpc_handler", &CallRpcHandlerJs, nullptr, &slot->tsfn)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    const cohavora_status st = cohavora_room_register_rpc_method(
        box->room, method.c_str(), &OnRpcMethodInvokeStatic, slot.get());
    if (st == COHAVORA_STATUS_OK) {
        std::lock_guard<std::mutex> lock(box->rpc_mutex);
        box->rpc_slots.erase(
            std::remove_if(box->rpc_slots.begin(), box->rpc_slots.end(),
                           [&method](const auto& s) { return s && s->method == method; }),
            box->rpc_slots.end());
        box->rpc_slots.push_back(std::move(slot));
    }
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
    std::lock_guard<std::mutex> lock(box->rpc_mutex);
    box->rpc_slots.erase(
        std::remove_if(box->rpc_slots.begin(), box->rpc_slots.end(),
                       [&method](const auto& s) { return s && s->method == method; }),
        box->rpc_slots.end());
    return MakeInt32(env, st);
}

napi_value NapiRoomPerformRpcAsync(napi_env env, napi_callback_info info) {
    size_t argc = 6;
    napi_value argv[6]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 6) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = GetRoom(env, argv[0]);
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
    const cohavora_status st = cohavora_room_perform_rpc_async(
        room, dest.c_str(), method.c_str(), payload.data(), payload.size(),
        timeout_ms, &OnRpcResponseStatic, ctx);
    if (st != COHAVORA_STATUS_OK) {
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

} // namespace

cohavora_room* ExtractRoomFromNapiArg(napi_env env, napi_value val) {
    return GetRoom(env, val);
}

std::shared_ptr<SafeAudioSourceBox> ExtractAudioSourceBox(napi_env env, napi_value val) {
    auto* holder = UnwrapHandle<std::shared_ptr<SafeAudioSourceBox>>(env, val, HandleMagic::kAudioSource);
    return holder ? *holder : nullptr;
}

cohavora_audio_source* ExtractAudioSourceFromNapiArg(napi_env env, napi_value val) {
    auto box = ExtractAudioSourceBox(env, val);
    return box ? box->source : nullptr;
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
    out.push_back(MakeMethod("roomGetSid", &NapiRoomGetSid));
    out.push_back(MakeMethod("roomGetSessionGeneration", &NapiRoomGetSessionGeneration));
    out.push_back(MakeMethod("roomResolveLocalTrackSid", &NapiRoomResolveLocalTrackSid));
    out.push_back(MakeMethod("roomAttachRecorder", &NapiRoomAttachRecorder));
    out.push_back(MakeMethod("roomGetStatsSnapshot", &NapiRoomGetStatsSnapshot));
    out.push_back(MakeMethod("roomGetReliableBufferedAmount", &NapiRoomGetReliableBufferedAmount));

    out.push_back(MakeMethod("videoSourceCreate", &NapiVideoSourceCreate));
    out.push_back(MakeMethod("videoSourcePushFrame", &NapiVideoSourcePushFrame));
    out.push_back(MakeMethod("videoSourceMuteOnReconnect", &NapiVideoSourceMuteOnReconnect));
    out.push_back(MakeMethod("videoSourceDestroy", &NapiVideoSourceDestroy));

    out.push_back(MakeMethod("audioSourceCreate", &NapiAudioSourceCreate));
    out.push_back(MakeMethod("audioSourcePushPcm", &NapiAudioSourcePushPcm));
    out.push_back(MakeMethod("audioSourceMuteOnReconnect", &NapiAudioSourceMuteOnReconnect));
    out.push_back(MakeMethod("audioSourceDestroy", &NapiAudioSourceDestroy));

    out.push_back(MakeMethod("videoFrameGetView", &NapiVideoFrameGetView));
    out.push_back(MakeMethod("videoFrameCopyI420", &NapiVideoFrameCopyI420));
    out.push_back(MakeMethod("videoFrameRetain", &NapiVideoFrameRetain));
    out.push_back(MakeMethod("videoFrameRelease", &NapiVideoFrameRelease));

    out.push_back(MakeMethod("roomSetMediaCallbacks", &NapiRoomSetMediaCallbacks));
    out.push_back(MakeMethod("roomPublishVideoTrackAsync", &NapiRoomPublishVideoTrackAsync));
    out.push_back(MakeMethod("roomPublishAudioTrackAsync", &NapiRoomPublishAudioTrackAsync));
    out.push_back(MakeMethod("roomUnpublishTrackAsync", &NapiRoomUnpublishTrackAsync));
    out.push_back(MakeMethod("roomSetLocalTrackMutedAsync", &NapiRoomSetLocalTrackMutedAsync));
    out.push_back(MakeMethod("roomSetLocalAudioMutedAsync", &NapiRoomSetLocalAudioMutedAsync));
    out.push_back(MakeMethod("roomSetLocalVideoMutedAsync", &NapiRoomSetLocalVideoMutedAsync));
    out.push_back(MakeMethod("roomSetAudioOutputMuted", &NapiRoomSetAudioOutputMuted));
    out.push_back(MakeMethod("roomIsAudioOutputMuted", &NapiRoomIsAudioOutputMuted));

    out.push_back(MakeMethod("roomConfigureRemoteMediaPlan", &NapiRoomConfigureRemoteMediaPlan));
    out.push_back(MakeMethod("roomSubmitViewportIntent", &NapiRoomSubmitViewportIntent));
    out.push_back(MakeMethod("roomGetRemoteMediaPlanStatus", &NapiRoomGetRemoteMediaPlanStatus));

    out.push_back(MakeMethod("roomSetDataCallbacks", &NapiRoomSetDataCallbacks));
    out.push_back(MakeMethod("roomPublishData", &NapiRoomPublishData));
    out.push_back(MakeMethod("roomSendText", &NapiRoomSendText));
    out.push_back(MakeMethod("roomPrepareCaptionAgent", &NapiRoomPrepareCaptionAgent));
    out.push_back(MakeMethod("roomPublishAgentCaption", &NapiRoomPublishAgentCaption));
    out.push_back(MakeMethod("roomPublishAgentCaptionEx", &NapiRoomPublishAgentCaptionEx));
    out.push_back(MakeMethod("roomPublishDataTrackAsync", &NapiRoomPublishDataTrackAsync));
    out.push_back(MakeMethod("dataTrackTryPush", &NapiDataTrackTryPush));
    out.push_back(MakeMethod("dataTrackSid", &NapiDataTrackSid));
    out.push_back(MakeMethod("dataTrackUnpublish", &NapiDataTrackUnpublish));
    out.push_back(MakeMethod("dataTrackDestroy", &NapiDataTrackDestroy));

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
}

} // namespace cohavora::ohos_napi
