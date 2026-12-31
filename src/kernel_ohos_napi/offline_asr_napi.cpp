// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "napi_common.h"

#include "business_c/cohavora_business_c.h"
#include "business_c/offline_asr_internal.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace cohavora::ohos_napi {
namespace {

struct CaptionPayload {
    std::string speaker;
    std::string track;
    std::string segment_id;
    std::string text;
    std::string language;
    bool is_final = false;
};

struct NapiAsrState {
    cohavora_offline_asr* handle = nullptr;
    std::mutex tsfn_mutex;
    napi_threadsafe_function tsfn = nullptr;
    std::atomic<bool> stopped{false};

    void Shutdown() {
        if (stopped.exchange(true, std::memory_order_acq_rel)) return;
        if (handle) {
            cohavora_offline_asr_stop(handle);
        }
        std::lock_guard<std::mutex> lock(tsfn_mutex);
        ReleaseTsfn(tsfn);
    }

    ~NapiAsrState() {
        Shutdown();
        if (handle) {
            cohavora_offline_asr_destroy(handle);
            handle = nullptr;
        }
    }
};

void CallAsrCaptionJs(napi_env env, napi_value js_cb, void* /*ctx*/, void* data) {
    std::unique_ptr<CaptionPayload> payload(static_cast<CaptionPayload*>(data));
    if (!env || !js_cb || !payload) {
        return;
    }
    napi_value argv[6] = {
        MakeString(env, payload->speaker.c_str()),
        MakeString(env, payload->track.c_str()),
        MakeString(env, payload->segment_id.c_str()),
        MakeString(env, payload->text.c_str()),
        MakeString(env, payload->language.c_str()),
        MakeBool(env, payload->is_final),
    };
    napi_value result = nullptr;
    if (napi_call_function(env, MakeUndefined(env), js_cb, 6, argv, &result) != napi_ok) {
        bool has_exc = false;
        if (napi_is_exception_pending(env, &has_exc) == napi_ok && has_exc) {
            napi_value exc = nullptr;
            napi_get_and_clear_last_exception(env, &exc);
        }
    }
}

void OnCoreOfflineAsrCaption(const cohavora_offline_asr_caption* caption, void* user_data) {
    auto* state = static_cast<NapiAsrState*>(user_data);
    if (!state || !caption || state->stopped.load(std::memory_order_acquire)) {
        return;
    }
    napi_threadsafe_function tsfn = nullptr;
    {
        std::lock_guard<std::mutex> lock(state->tsfn_mutex);
        if (state->stopped.load(std::memory_order_relaxed)) {
            return;
        }
        tsfn = state->tsfn;
        if (tsfn && napi_acquire_threadsafe_function(tsfn) != napi_ok) {
            tsfn = nullptr;
        }
    }
    if (!tsfn) {
        return;
    }
    auto payload = std::make_unique<CaptionPayload>();
    payload->speaker = caption->speaker ? caption->speaker : "";
    payload->track = caption->track ? caption->track : "";
    payload->segment_id = caption->segment_id ? caption->segment_id : "";
    payload->text = caption->text ? caption->text : "";
    payload->language = caption->language ? caption->language : "";
    payload->is_final = caption->is_final != 0;
    DispatchTsfn(tsfn, std::move(payload));
    napi_release_threadsafe_function(tsfn, napi_tsfn_release);
}

struct OfflineAsrBox {
    std::shared_ptr<NapiAsrState> state;
    ~OfflineAsrBox() {
        if (state) {
            state->Shutdown();
        }
    }
};

napi_value NapiOfflineAsrIsBackendAvailable(napi_env env, napi_callback_info) {
    return MakeBool(env, cohavora_offline_asr_is_backend_available() != 0);
}

struct OfflineAsrStart {
    std::string model_path;
    std::string language;
    std::shared_ptr<NapiAsrState> state = std::make_shared<NapiAsrState>();
    napi_deferred deferred = nullptr;
    napi_async_work work = nullptr;

    bool Prepare(napi_env env, napi_callback_info info) {
        size_t argc = 3;
        napi_value argv[3]{};
        return napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr) == napi_ok && argc >= 3 &&
            GetUtf8(env, argv[0], &model_path) && !model_path.empty() &&
            GetOptionalUtf8(env, argv[1], &language) &&
            CreateThreadsafeCallback(env, argv[2], "cohavora_offline_asr",
                                     &CallAsrCaptionJs, nullptr, &state->tsfn);
    }

    bool Start() noexcept {
        cohavora_offline_asr_options opts{};
        opts.struct_size = sizeof(opts);
        opts.model_path = model_path.c_str();
        opts.language = language.empty() ? "zh" : language.c_str();
        state->handle = cohavora_offline_asr_create(&opts, &OnCoreOfflineAsrCaption, state.get());
        return state->handle != nullptr;
    }

    napi_value Wrap(napi_env env) noexcept {
        std::unique_ptr<OfflineAsrBox> box(new (std::nothrow) OfflineAsrBox{std::move(state)});
        if (!box) return MakeNull(env);
        napi_value result = WrapHandle(env, HandleMagic::kOfflineAsr, box.get(), [](void* p) {
            delete static_cast<OfflineAsrBox*>(p);
        });
        if (!result) return MakeNull(env);
        box.release();
        return result;
    }
};

// Keep the original synchronous handle-only ABI for existing native callers.
napi_value NapiOfflineAsrCreate(napi_env env, napi_callback_info info) {
    OfflineAsrStart request;
    if (!cohavora_offline_asr_is_backend_available() || !request.Prepare(env, info) || !request.Start()) {
        return MakeNull(env);
    }
    return request.Wrap(env);
}

napi_value NapiOfflineAsrCreateReady(napi_env env, napi_callback_info info) {
    auto request = std::make_unique<OfflineAsrStart>();
    napi_value promise = nullptr;
    if (napi_create_promise(env, &request->deferred, &promise) != napi_ok) return MakeNull(env);
    const auto execute = [](napi_env, void* data) noexcept {
        auto& req = *static_cast<OfflineAsrStart*>(data);
        // The request is the only owner until readiness. No UI-thread destroy
        // can race the barrier or join a worker while its model is loading.
        if (!req.Start() || !business_c::WaitForOfflineAsrReady(req.state->handle)) {
            req.state.reset();
        }
    };
    const auto complete = [](napi_env env, napi_status status, void* data) noexcept {
        std::unique_ptr<OfflineAsrStart> req(static_cast<OfflineAsrStart*>(data));
        if (!env) return;
        napi_delete_async_work(env, req->work);
        napi_value value = status == napi_ok && req->state ? req->Wrap(env) : MakeNull(env);
        if (napi_resolve_deferred(env, req->deferred, value) != napi_ok) {
            delete static_cast<OfflineAsrBox*>(ClearHandle(env, value, HandleMagic::kOfflineAsr));
        }
    };
    if (request->Prepare(env, info) &&
        napi_create_async_work(env, nullptr, MakeString(env, "offlineAsrCreateReady"),
            execute, complete, request.get(), &request->work) == napi_ok &&
        napi_queue_async_work(env, request->work) == napi_ok) {
        request.release();
    } else {
        if (request->work) napi_delete_async_work(env, request->work);
        napi_resolve_deferred(env, request->deferred, MakeNull(env));
    }
    return promise;
}

napi_value NapiOfflineAsrOfferPcm(napi_env env, napi_callback_info info) {
    size_t argc = 6;
    napi_value argv[6]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 6) {
        return MakeBool(env, false);
    }
    auto* box = UnwrapHandle<OfflineAsrBox>(env, argv[0], HandleMagic::kOfflineAsr);
    if (!box || !box->state || !box->state->handle) {
        return MakeBool(env, false);
    }
    std::string speaker;
    std::string track;
    int32_t sample_rate = 0;
    int32_t channels = 0;
    const uint8_t* bytes = nullptr;
    size_t byte_len = 0;
    if (!GetOptionalUtf8(env, argv[1], &speaker) ||
        !GetOptionalUtf8(env, argv[2], &track) ||
        !BorrowByteSpan(env, argv[3], &bytes, &byte_len) ||
        !GetInt32(env, argv[4], &sample_rate) ||
        !GetInt32(env, argv[5], &channels) ||
        !bytes || (byte_len % 2 != 0)) {
        return MakeBool(env, false);
    }
    const size_t sample_count = byte_len / sizeof(int16_t);
    const uint8_t accepted = cohavora_offline_asr_offer_pcm(
        box->state->handle,
        speaker.c_str(),
        track.c_str(),
        reinterpret_cast<const int16_t*>(bytes),
        sample_count,
        sample_rate,
        channels);
    return MakeBool(env, accepted != 0);
}

napi_value NapiOfflineAsrDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        auto* box = static_cast<OfflineAsrBox*>(
            ClearHandle(env, argv[0], HandleMagic::kOfflineAsr));
        delete box;
    }
    return MakeUndefined(env);
}

} // namespace

bool CreateOfflineAsrNativeSink(
    napi_env env,
    napi_value val,
    std::string speaker,
    std::string track,
    std::function<void(const int16_t*, size_t, int32_t, int32_t)>* out_sink) {
    if (!out_sink) return false;
    *out_sink = nullptr;
    auto* box = UnwrapHandle<OfflineAsrBox>(env, val, HandleMagic::kOfflineAsr);
    if (!box || !box->state || !box->state->handle) {
        return false;
    }
    std::weak_ptr<NapiAsrState> weak_state = box->state;
    *out_sink = [weak_state, speaker = std::move(speaker), track = std::move(track)](
                    const int16_t* samples,
                    size_t sample_count,
                    int32_t sample_rate,
                    int32_t channels) {
        if (auto st = weak_state.lock()) {
            if (st->handle && !st->stopped.load(std::memory_order_acquire)) {
                cohavora_offline_asr_offer_pcm(
                    st->handle,
                    speaker.c_str(),
                    track.c_str(),
                    samples,
                    sample_count,
                    sample_rate,
                    channels);
            }
        }
    };
    return true;
}

bool OfferOfflineAsrNativeFrame(void* asr_token,
                                const std::string& speaker,
                                const std::string& track,
                                const int16_t* samples,
                                size_t sample_count,
                                int32_t sample_rate,
                                int32_t channels) {
    auto* weak_ptr = static_cast<std::weak_ptr<NapiAsrState>*>(asr_token);
    if (!weak_ptr) return false;
    if (auto st = weak_ptr->lock()) {
        if (st->handle && !st->stopped.load(std::memory_order_acquire)) {
            return cohavora_offline_asr_offer_pcm(
                       st->handle,
                       speaker.c_str(),
                       track.c_str(),
                       samples,
                       sample_count,
                       sample_rate,
                       channels) != 0;
        }
    }
    return false;
}

void RegisterOfflineAsrNapiMethods(std::vector<napi_property_descriptor>& out) {
    out.push_back(MakeMethod("offlineAsrIsBackendAvailable", &NapiOfflineAsrIsBackendAvailable));
    out.push_back(MakeMethod("offlineAsrCreate", &NapiOfflineAsrCreate));
    out.push_back(MakeMethod("offlineAsrCreateReady", &NapiOfflineAsrCreateReady));
    out.push_back(MakeMethod("offlineAsrOfferPcm", &NapiOfflineAsrOfferPcm));
    out.push_back(MakeMethod("offlineAsrDestroy", &NapiOfflineAsrDestroy));
}

} // namespace cohavora::ohos_napi
