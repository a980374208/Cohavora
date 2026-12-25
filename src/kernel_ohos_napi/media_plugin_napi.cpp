// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "napi_common.h"
#include "kernel_c/cohavora_media_effect_c.h"
#include "kernel_c/cohavora_kernel_c.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace cohavora::ohos_napi {
namespace {

struct PendingPackDownload {
    uint64_t request_id = 0;
    std::string download_url;
    std::string dest_path;
    std::atomic<bool> cancelled{false};
    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
    bool ok = false;
    std::string error_message;
};

struct PackDownloadHandlerState {
    std::mutex mutex;
    napi_env env = nullptr;
    napi_threadsafe_function tsfn = nullptr;
    bool invalidated = false;
    std::unordered_map<uint64_t, std::shared_ptr<PendingPackDownload>> pending;
};

struct PackDownloadCallPayload {
    std::shared_ptr<PackDownloadHandlerState> state;
    std::shared_ptr<PendingPackDownload> req;
};

std::mutex g_pack_dl_mutex;
std::shared_ptr<PackDownloadHandlerState> g_pack_dl_state;
std::atomic<uint64_t> g_pack_dl_next_id{1};

void WriteErrBuf(char* err_buf, size_t err_cap, const std::string& msg) {
    if (!err_buf || err_cap == 0) {
        return;
    }
    std::snprintf(err_buf, err_cap, "%s", msg.c_str());
}

void CompletePendingPackDownloadLocked(const std::shared_ptr<PendingPackDownload>& req,
                                       bool ok,
                                       const std::string& err) {
    if (!req) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(req->mutex);
        if (!req->done) {
            req->done = true;
            req->ok = ok;
            req->error_message = err;
        }
    }
    req->cv.notify_all();
}

void InvalidatePackDownloadState(const std::shared_ptr<PackDownloadHandlerState>& state,
                                 const char* reason) {
    if (!state) {
        return;
    }
    std::vector<std::shared_ptr<PendingPackDownload>> to_wake;
    napi_threadsafe_function tsfn_to_release = nullptr;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->invalidated = true;
        tsfn_to_release = state->tsfn;
        state->tsfn = nullptr;
        to_wake.reserve(state->pending.size());
        for (auto& [_, req] : state->pending) {
            if (req) {
                req->cancelled.store(true, std::memory_order_release);
                to_wake.push_back(std::move(req));
            }
        }
        state->pending.clear();
    }
    const std::string msg = reason ? reason : "Pack download handler cleared";
    for (const auto& req : to_wake) {
        CompletePendingPackDownloadLocked(req, false, msg);
    }
    ReleaseTsfn(tsfn_to_release);
}

void CallJsPackDownloadHandler(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<PackDownloadCallPayload> payload(
        static_cast<PackDownloadCallPayload*>(data));
    if (!payload || !payload->req) {
        return;
    }
    if (!env || !js_cb || !payload->state || payload->req->cancelled.load(std::memory_order_acquire)) {
        if (payload->state) {
            std::lock_guard<std::mutex> lock(payload->state->mutex);
            payload->state->pending.erase(payload->req->request_id);
        }
        CompletePendingPackDownloadLocked(payload->req, false, "Pack download cancelled");
        return;
    }
    napi_value argv[3]{};
    argv[0] = MakeUint64Number(env, payload->req->request_id);
    argv[1] = MakeStringView(env, payload->req->download_url);
    argv[2] = MakeStringView(env, payload->req->dest_path);
    napi_value undefined = nullptr;
    napi_get_undefined(env, &undefined);
    napi_value ignored = nullptr;
    if (napi_call_function(env, undefined, js_cb, 3, argv, &ignored) != napi_ok) {
        bool has_exc = false;
        napi_is_exception_pending(env, &has_exc);
        if (has_exc) {
            napi_value exc = nullptr;
            napi_get_and_clear_last_exception(env, &exc);
        }
        {
            std::lock_guard<std::mutex> lock(payload->state->mutex);
            payload->state->pending.erase(payload->req->request_id);
        }
        CompletePendingPackDownloadLocked(
            payload->req, false, "Failed to invoke ArkTS pack download handler");
    }
}

int32_t PackDownloadHandlerBridge(const char* download_url,
                                  const char* dest_path,
                                  cohavora_pack_download_cancel_check_fn is_cancelled,
                                  void* cancel_ctx,
                                  char* err_buf,
                                  size_t err_cap,
                                  void*) {
    if (!download_url || download_url[0] == '\0' || !dest_path || dest_path[0] == '\0') {
        WriteErrBuf(err_buf, err_cap, "Invalid pack download arguments");
        return -1;
    }
    if (is_cancelled && is_cancelled(cancel_ctx) != 0) {
        WriteErrBuf(err_buf, err_cap, "Pack download cancelled");
        return -2;
    }

    std::shared_ptr<PackDownloadHandlerState> state;
    {
        std::lock_guard<std::mutex> lock(g_pack_dl_mutex);
        state = g_pack_dl_state;
    }
    if (!state) {
        WriteErrBuf(err_buf, err_cap, "No OHOS pack download handler registered");
        return -1;
    }

    auto req = std::make_shared<PendingPackDownload>();
    req->request_id = g_pack_dl_next_id.fetch_add(1, std::memory_order_relaxed);
    req->download_url = download_url;
    req->dest_path = dest_path;

    auto call_payload = std::make_unique<PackDownloadCallPayload>();
    call_payload->state = state;
    call_payload->req = req;

    {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->invalidated || !state->tsfn) {
            WriteErrBuf(err_buf, err_cap, "OHOS pack download handler unavailable");
            return -1;
        }
        state->pending[req->request_id] = req;
        PackDownloadCallPayload* raw = call_payload.release();
        if (napi_call_threadsafe_function(state->tsfn, raw, napi_tsfn_nonblocking) != napi_ok) {
            delete raw;
            state->pending.erase(req->request_id);
            WriteErrBuf(err_buf, err_cap, "Failed to dispatch pack download to ArkTS thread");
            return -1;
        }
    }

    for (;;) {
        std::unique_lock<std::mutex> lock(req->mutex);
        if (req->cv.wait_for(lock, std::chrono::milliseconds(100), [&] {
                return req->done;
            })) {
            const bool ok = req->ok;
            const std::string err = req->error_message;
            lock.unlock();
            {
                std::lock_guard<std::mutex> slock(state->mutex);
                state->pending.erase(req->request_id);
            }
            if (ok) {
                return 0;
            }
            WriteErrBuf(err_buf, err_cap, err.empty() ? "Pack download failed" : err);
            return -1;
        }
        lock.unlock();
        if (is_cancelled && is_cancelled(cancel_ctx) != 0) {
            req->cancelled.store(true, std::memory_order_release);
            WriteErrBuf(err_buf, err_cap, "Pack download cancelled");
            return -2;
        }
    }
}

void OnPackDownloadEnvCleanup(void* arg) {
    auto* target_env = static_cast<napi_env>(arg);
    std::shared_ptr<PackDownloadHandlerState> old_state;
    {
        std::lock_guard<std::mutex> lock(g_pack_dl_mutex);
        if (g_pack_dl_state && g_pack_dl_state->env == target_env) {
            old_state = std::move(g_pack_dl_state);
            cohavora_media_plugin_set_pack_download_handler(nullptr, nullptr);
        }
    }
    InvalidatePackDownloadState(old_state, "JS env shutting down");
}

struct KernelRuntimeBoxPrefix {
    cohavora_kernel_runtime* runtime = nullptr;
};

cohavora_kernel_runtime* ExtractKernelRuntime(napi_env env, napi_value val) {
    auto* box = UnwrapHandle<KernelRuntimeBoxPrefix>(env, val, HandleMagic::kKernelRuntime);
    return box ? box->runtime : nullptr;
}

template <typename Fn>
cohavora_status FetchKernelString(Fn&& fn, std::string& out) {
    out.clear();
    char stack_buf[1024];
    size_t len = 0;
    const cohavora_status st = fn(stack_buf, sizeof(stack_buf), &len);
    if (st == COHAVORA_STATUS_OK) {
        out.assign(stack_buf, len);
        return COHAVORA_STATUS_OK;
    }
    if (st == COHAVORA_STATUS_BUFFER_TOO_SMALL && len > 0) {
        std::string heap(len + 1u, '\0');
        size_t len2 = 0;
        const cohavora_status st2 = fn(heap.data(), heap.size(), &len2);
        if (st2 == COHAVORA_STATUS_OK) {
            heap.resize(len2);
            out = std::move(heap);
        }
        return st2;
    }
    return st;
}

napi_value MakeStringResult(napi_env env, cohavora_status status, const std::string& value) {
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, static_cast<int32_t>(status)));
    SetProp(env, obj, "value",
            status == COHAVORA_STATUS_OK ? MakeStringView(env, value) : MakeString(env, ""));
    return obj;
}

napi_value NapiMediaPluginRegisterPackDir(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    std::string dir_path;
    if (!rt || !GetUtf8(env, argv[1], &dir_path)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_media_plugin_register_pack_dir(rt, dir_path.c_str()));
}

napi_value NapiMediaPluginImportChvpack(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    if (argc < 3) {
        SetProp(env, obj, "status", MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT));
        SetProp(env, obj, "packId", MakeString(env, ""));
        return obj;
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    std::string pack_path;
    bool require_sig = false;
    if (!rt || !GetUtf8(env, argv[1], &pack_path) || !GetBool(env, argv[2], &require_sig)) {
        SetProp(env, obj, "status", MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT));
        SetProp(env, obj, "packId", MakeString(env, ""));
        return obj;
    }
    char pack_id[256] = {};
    const cohavora_status st = cohavora_media_plugin_import_chvpack(
        rt, pack_path.c_str(), require_sig ? 1u : 0u, pack_id, sizeof(pack_id));
    SetProp(env, obj, "status", MakeInt32(env, static_cast<int32_t>(st)));
    SetProp(env, obj, "packId", st == COHAVORA_STATUS_OK ? MakeString(env, pack_id) : MakeString(env, ""));
    return obj;
}

napi_value NapiMediaPluginListCatalogJson(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) {
        return MakeStringResult(env, COHAVORA_STATUS_INVALID_ARGUMENT, {});
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    if (!rt) {
        return MakeStringResult(env, COHAVORA_STATUS_INVALID_ARGUMENT, {});
    }
    std::string out;
    const cohavora_status st = FetchKernelString([&](char* buf, size_t cap, size_t* out_len) {
        return cohavora_media_plugin_list_catalog_json(rt, buf, cap, out_len);
    }, out);
    return MakeStringResult(env, st, out);
}

napi_value NapiMediaPluginGetSchemaJson(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) {
        return MakeStringResult(env, COHAVORA_STATUS_INVALID_ARGUMENT, {});
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    std::string plugin_id;
    if (!rt || !GetUtf8(env, argv[1], &plugin_id)) {
        return MakeStringResult(env, COHAVORA_STATUS_INVALID_ARGUMENT, {});
    }
    std::string out;
    const cohavora_status st = FetchKernelString([&](char* buf, size_t cap, size_t* out_len) {
        return cohavora_media_plugin_get_schema_json(rt, plugin_id.c_str(), buf, cap, out_len);
    }, out);
    return MakeStringResult(env, st, out);
}

napi_value NapiMediaPluginSetActive(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 4) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    std::string plugin_id;
    bool active = false;
    bool e2ee_required = false;
    if (!rt || !GetUtf8(env, argv[1], &plugin_id) ||
        !GetBool(env, argv[2], &active) || !GetBool(env, argv[3], &e2ee_required)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_media_plugin_set_active(
        rt, plugin_id.c_str(), active ? 1u : 0u, e2ee_required ? 1u : 0u));
}

napi_value NapiMediaPluginSetE2eeRequired(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    bool e2ee_required = false;
    if (!rt || !GetBool(env, argv[1], &e2ee_required)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_media_plugin_set_e2ee_required(rt, e2ee_required ? 1u : 0u));
}

napi_value NapiVideoEffectSetConfigJson(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    std::string config_json;
    if (!rt || !GetUtf8(env, argv[1], &config_json)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_video_effect_set_config_json(rt, config_json.c_str()));
}

napi_value NapiVideoEffectGetConfigJson(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) {
        return MakeStringResult(env, COHAVORA_STATUS_INVALID_ARGUMENT, {});
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    if (!rt) {
        return MakeStringResult(env, COHAVORA_STATUS_INVALID_ARGUMENT, {});
    }
    std::string out;
    const cohavora_status st = FetchKernelString([&](char* buf, size_t cap, size_t* out_len) {
        return cohavora_video_effect_get_config_json(rt, buf, cap, out_len);
    }, out);
    return MakeStringResult(env, st, out);
}

napi_value NapiVideoEffectAttachSource(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    auto v_box = ExtractVideoSourceBox(env, argv[1]);
    if (!rt || !v_box) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    std::lock_guard<std::mutex> lock(v_box->mutex);
    if (!v_box->source) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_video_effect_attach_source(rt, v_box->source));
}

napi_value NapiVideoEffectDetachSource(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    auto v_box = ExtractVideoSourceBox(env, argv[1]);
    if (!rt || !v_box) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    std::lock_guard<std::mutex> lock(v_box->mutex);
    if (!v_box->source) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_video_effect_detach_source(rt, v_box->source));
}

napi_value NapiMediaPluginConfigurePackDownload(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 4) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    std::string pack_id;
    std::string download_url;
    std::string dest_path;
    if (!rt || !GetOptionalUtf8(env, argv[1], &pack_id) ||
        !GetOptionalUtf8(env, argv[2], &download_url) ||
        !GetUtf8(env, argv[3], &dest_path)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_media_plugin_configure_pack_download(
        rt,
        pack_id.empty() ? nullptr : pack_id.c_str(),
        download_url.empty() ? nullptr : download_url.c_str(),
        dest_path.c_str()));
}

napi_value NapiMediaPluginTriggerPackDownload(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    if (!rt) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    std::string pack_id;
    if (argc >= 2 && !GetOptionalUtf8(env, argv[1], &pack_id)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_media_plugin_trigger_pack_download(
        rt, pack_id.empty() ? nullptr : pack_id.c_str()));
}

napi_value NapiMediaPluginSetPackDownloadHandler(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);

    const bool clear_only = (argc < 1 || IsNullOrUndefined(env, argv[0]));
    if (clear_only) {
        std::shared_ptr<PackDownloadHandlerState> old_state;
        cohavora_status st = COHAVORA_STATUS_OK;
        {
            std::lock_guard<std::mutex> lock(g_pack_dl_mutex);
            st = cohavora_media_plugin_set_pack_download_handler(nullptr, nullptr);
            old_state = std::move(g_pack_dl_state);
        }
        if (old_state) {
            napi_remove_env_cleanup_hook(env, &OnPackDownloadEnvCleanup, env);
            InvalidatePackDownloadState(old_state, "Pack download handler cleared");
        }
        return MakeInt32(env, static_cast<int32_t>(st));
    }

    napi_threadsafe_function new_tsfn = nullptr;
    if (!CreateThreadsafeCallback(
            env, argv[0], "cohavora_pack_download_handler",
            &CallJsPackDownloadHandler, nullptr, &new_tsfn, 0) || !new_tsfn) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    auto new_state = std::make_shared<PackDownloadHandlerState>();
    new_state->env = env;
    new_state->tsfn = new_tsfn;

    std::shared_ptr<PackDownloadHandlerState> old_state;
    cohavora_status st = COHAVORA_STATUS_OK;
    {
        std::lock_guard<std::mutex> lock(g_pack_dl_mutex);
        old_state = g_pack_dl_state;
        g_pack_dl_state = new_state;
        st = cohavora_media_plugin_set_pack_download_handler(
            &PackDownloadHandlerBridge, nullptr);
        if (st != COHAVORA_STATUS_OK) {
            g_pack_dl_state = old_state;
            old_state.reset();
        }
    }
    if (st != COHAVORA_STATUS_OK) {
        InvalidatePackDownloadState(new_state, "Failed to register native pack download handler");
        return MakeInt32(env, static_cast<int32_t>(st));
    }
    if (!old_state || old_state->env != env) {
        napi_add_env_cleanup_hook(env, &OnPackDownloadEnvCleanup, env);
    }
    if (old_state) {
        InvalidatePackDownloadState(old_state, "Pack download handler replaced");
    }
    return MakeInt32(env, COHAVORA_STATUS_OK);
}

napi_value NapiMediaPluginIsPackDownloadCancelled(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    uint64_t request_id = 0;
    if (argc < 1 || !GetUint64(env, argv[0], &request_id) || request_id == 0) {
        return MakeBool(env, true);
    }
    std::shared_ptr<PackDownloadHandlerState> state;
    {
        std::lock_guard<std::mutex> lock(g_pack_dl_mutex);
        state = g_pack_dl_state;
    }
    if (!state) {
        return MakeBool(env, true);
    }
    std::shared_ptr<PendingPackDownload> req;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        auto it = state->pending.find(request_id);
        if (it == state->pending.end() || !it->second) {
            return MakeBool(env, true);
        }
        req = it->second;
    }
    return MakeBool(env, req->cancelled.load(std::memory_order_acquire));
}

napi_value NapiMediaPluginCompletePackDownload(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    uint64_t request_id = 0;
    bool ok = false;
    std::string err_msg;
    if (argc >= 2 && GetUint64(env, argv[0], &request_id) && GetBool(env, argv[1], &ok)) {
        if (argc >= 3) {
            GetOptionalUtf8(env, argv[2], &err_msg);
        }
        std::shared_ptr<PackDownloadHandlerState> state;
        {
            std::lock_guard<std::mutex> lock(g_pack_dl_mutex);
            state = g_pack_dl_state;
        }
        if (state) {
            std::shared_ptr<PendingPackDownload> req;
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                auto it = state->pending.find(request_id);
                if (it != state->pending.end()) {
                    req = it->second;
                    state->pending.erase(it);
                }
            }
            CompletePendingPackDownloadLocked(req, ok, err_msg);
        }
    }
    napi_value undefined = nullptr;
    napi_get_undefined(env, &undefined);
    return undefined;
}

napi_value NapiVideoEffectSetBackgroundRgba(napi_env env, napi_callback_info info) {
    size_t argc = 6;
    napi_value argv[6]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 5) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    if (!rt) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride_bytes = 0;
    if (!GetUint32(env, argv[2], &width) ||
        !GetUint32(env, argv[3], &height) ||
        !GetUint32(env, argv[4], &stride_bytes)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    if (IsNullOrUndefined(env, argv[1]) || width == 0u || height == 0u) {
        return MakeInt32(env, cohavora_video_effect_set_background_rgba(
            rt, nullptr, 0, 0, 0, nullptr));
    }
    if (width > 8192u || height > 8192u) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const uint8_t* ptr = nullptr;
    size_t byte_len = 0;
    if (!BorrowByteSpan(env, argv[1], &ptr, &byte_len) || !ptr) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const uint32_t row_bytes = width * 4u;
    const uint32_t eff_stride = stride_bytes == 0u ? row_bytes : stride_bytes;
    if (eff_stride < row_bytes || eff_stride > 8192u * 16u) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const size_t required_bytes =
        static_cast<size_t>(eff_stride) * static_cast<size_t>(height - 1u) + static_cast<size_t>(row_bytes);
    if (byte_len < required_bytes) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    std::string source_key;
    if (argc >= 6 && !GetOptionalUtf8(env, argv[5], &source_key)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_video_effect_set_background_rgba(
        rt,
        ptr,
        width,
        height,
        eff_stride,
        source_key.empty() ? nullptr : source_key.c_str()));
}

napi_value NapiVideoEffectSetLutRgba(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 5) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    if (!rt) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride_bytes = 0;
    if (!GetUint32(env, argv[2], &width) ||
        !GetUint32(env, argv[3], &height) ||
        !GetUint32(env, argv[4], &stride_bytes)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    if (IsNullOrUndefined(env, argv[1]) || width == 0u || height == 0u) {
        return MakeInt32(env, cohavora_video_effect_set_lut_rgba(
            rt, nullptr, 0, 0, 0));
    }
    if (width > 4096u || height > 4096u) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const uint8_t* ptr = nullptr;
    size_t byte_len = 0;
    if (!BorrowByteSpan(env, argv[1], &ptr, &byte_len) || !ptr) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const uint32_t row_bytes = width * 4u;
    const uint32_t eff_stride = stride_bytes == 0u ? row_bytes : stride_bytes;
    if (eff_stride < row_bytes || eff_stride > 4096u * 16u) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    const size_t required_bytes =
        static_cast<size_t>(eff_stride) * static_cast<size_t>(height - 1u) + static_cast<size_t>(row_bytes);
    if (byte_len < required_bytes) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_video_effect_set_lut_rgba(
        rt, ptr, width, height, eff_stride));
}

napi_value NapiVideoEffectGetDiagnosticsJson(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) {
        return MakeStringResult(env, COHAVORA_STATUS_INVALID_ARGUMENT, {});
    }
    auto* rt = ExtractKernelRuntime(env, argv[0]);
    if (!rt) {
        return MakeStringResult(env, COHAVORA_STATUS_INVALID_ARGUMENT, {});
    }
    std::string out;
    const cohavora_status st = FetchKernelString([&](char* buf, size_t cap, size_t* out_len) {
        return cohavora_video_effect_get_diagnostics_json(rt, buf, cap, out_len);
    }, out);
    return MakeStringResult(env, st, out);
}

napi_value NapiAudioDenoiseSetMode(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    auto a_box = ExtractAudioSourceBox(env, argv[0]);
    int32_t mode = 0;
    if (!a_box || !GetInt32(env, argv[1], &mode)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    std::string plugin_id;
    std::string options_json;
    if (argc >= 3 && !GetOptionalUtf8(env, argv[2], &plugin_id)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    if (argc >= 4 && !GetOptionalUtf8(env, argv[3], &options_json)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    std::lock_guard<std::mutex> lock(a_box->mutex);
    if (!a_box->source) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(env, cohavora_audio_denoise_set_mode(
        a_box->source,
        mode,
        plugin_id.empty() ? nullptr : plugin_id.c_str(),
        options_json.empty() ? nullptr : options_json.c_str()));
}

napi_value NapiAudioDenoiseGet3aDirective(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    auto a_box = argc >= 1 ? ExtractAudioSourceBox(env, argv[0]) : nullptr;
    cohavora_platform_3a_directive dir{};
    dir.struct_size = sizeof(dir);
    cohavora_status st = COHAVORA_STATUS_INVALID_ARGUMENT;
    if (a_box) {
        std::lock_guard<std::mutex> lock(a_box->mutex);
        if (a_box->source) {
            st = cohavora_audio_denoise_get_3a_directive(a_box->source, &dir);
        }
    }
    SetProp(env, obj, "status", MakeInt32(env, static_cast<int32_t>(st)));
    SetProp(env, obj, "keepPlatformAec", MakeBool(env, st == COHAVORA_STATUS_OK && dir.keep_platform_aec != 0));
    SetProp(env, obj, "disablePlatformNs", MakeBool(env, st == COHAVORA_STATUS_OK && dir.disable_platform_ns != 0));
    SetProp(env, obj, "keepPlatformAgc", MakeBool(env, st == COHAVORA_STATUS_OK && dir.keep_platform_agc != 0));
    return obj;
}

napi_value NapiAudioSourceGetDiagnostics(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    auto a_box = argc >= 1 ? ExtractAudioSourceBox(env, argv[0]) : nullptr;
    cohavora_audio_uplink_diagnostics diag{};
    diag.struct_size = sizeof(diag);
    cohavora_status st = COHAVORA_STATUS_INVALID_ARGUMENT;
    if (a_box) {
        std::lock_guard<std::mutex> lock(a_box->mutex);
        if (a_box->source) {
            st = cohavora_audio_source_get_diagnostics(a_box->source, &diag);
        }
    }
    SetProp(env, obj, "status", MakeInt32(env, static_cast<int32_t>(st)));
    SetProp(env, obj, "activeNsBackend", MakeInt32(env, st == COHAVORA_STATUS_OK ? diag.active_ns_backend : 0));
    SetProp(env, obj, "framesProcessed", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.frames_processed : 0));
    SetProp(env, obj, "framesFailed", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.frames_failed : 0));
    SetProp(env, obj, "framesBypassed", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.frames_bypassed : 0));
    SetProp(env, obj, "lockWaitP50Us", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.lock_wait_p50_us : 0));
    SetProp(env, obj, "lockWaitP99Us", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.lock_wait_p99_us : 0));
    SetProp(env, obj, "lockWaitMaxUs", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.lock_wait_max_us : 0));
    SetProp(env, obj, "frameTimeP50Us", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.frame_time_p50_us : 0));
    SetProp(env, obj, "frameTimeP99Us", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.frame_time_p99_us : 0));
    SetProp(env, obj, "frameTimeMaxUs", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.frame_time_max_us : 0));
    SetProp(env, obj, "auxSinkP50Us", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.aux_sink_p50_us : 0));
    SetProp(env, obj, "auxSinkP99Us", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.aux_sink_p99_us : 0));
    SetProp(env, obj, "auxSinkMaxUs", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.aux_sink_max_us : 0));
    SetProp(env, obj, "pluginErrors", MakeUint64Number(env, st == COHAVORA_STATUS_OK ? diag.plugin_errors : 0));
    SetProp(env, obj, "pluginFaulted", MakeBool(env, st == COHAVORA_STATUS_OK && diag.plugin_faulted != 0));
    return obj;
}

} // namespace

void RegisterMediaPluginNapiMethods(std::vector<napi_property_descriptor>& out) {
    out.push_back(MakeMethod("mediaPluginRegisterPackDir", &NapiMediaPluginRegisterPackDir));
    out.push_back(MakeMethod("mediaPluginImportChvpack", &NapiMediaPluginImportChvpack));
    out.push_back(MakeMethod("mediaPluginListCatalogJson", &NapiMediaPluginListCatalogJson));
    out.push_back(MakeMethod("mediaPluginGetSchemaJson", &NapiMediaPluginGetSchemaJson));
    out.push_back(MakeMethod("mediaPluginSetActive", &NapiMediaPluginSetActive));
    out.push_back(MakeMethod("mediaPluginSetE2eeRequired", &NapiMediaPluginSetE2eeRequired));
    out.push_back(MakeMethod("videoEffectSetConfigJson", &NapiVideoEffectSetConfigJson));
    out.push_back(MakeMethod("videoEffectGetConfigJson", &NapiVideoEffectGetConfigJson));
    out.push_back(MakeMethod("videoEffectAttachSource", &NapiVideoEffectAttachSource));
    out.push_back(MakeMethod("videoEffectDetachSource", &NapiVideoEffectDetachSource));
    out.push_back(MakeMethod("mediaPluginConfigurePackDownload", &NapiMediaPluginConfigurePackDownload));
    out.push_back(MakeMethod("mediaPluginTriggerPackDownload", &NapiMediaPluginTriggerPackDownload));
    out.push_back(MakeMethod("mediaPluginSetPackDownloadHandler", &NapiMediaPluginSetPackDownloadHandler));
    out.push_back(MakeMethod("mediaPluginIsPackDownloadCancelled", &NapiMediaPluginIsPackDownloadCancelled));
    out.push_back(MakeMethod("mediaPluginCompletePackDownload", &NapiMediaPluginCompletePackDownload));
    out.push_back(MakeMethod("videoEffectSetBackgroundRgba", &NapiVideoEffectSetBackgroundRgba));
    out.push_back(MakeMethod("videoEffectSetLutRgba", &NapiVideoEffectSetLutRgba));
    out.push_back(MakeMethod("videoEffectGetDiagnosticsJson", &NapiVideoEffectGetDiagnosticsJson));
    out.push_back(MakeMethod("audioDenoiseSetMode", &NapiAudioDenoiseSetMode));
    out.push_back(MakeMethod("audioDenoiseGet3aDirective", &NapiAudioDenoiseGet3aDirective));
    out.push_back(MakeMethod("audioSourceGetDiagnostics", &NapiAudioSourceGetDiagnostics));
}

} // namespace cohavora::ohos_napi
