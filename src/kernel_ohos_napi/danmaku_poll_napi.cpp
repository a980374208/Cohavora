// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "napi_common.h"
#include "kernel_c/cohavora_danmaku_poll_c.h"
#include "kernel_c/cohavora_kernel_c.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cohavora::ohos_napi {

// Defined in kernel_c_napi.cpp.
cohavora_room* ExtractRoomFromNapiArg(napi_env env, napi_value val);

namespace {

void ClearPendingJsException(napi_env env) noexcept {
    if (!env) return;
    bool has_exc = false;
    if (napi_is_exception_pending(env, &has_exc) == napi_ok && has_exc) {
        napi_value exc = nullptr;
        napi_get_and_clear_last_exception(env, &exc);
    }
}

void CallJsSafe(napi_env env, napi_value js_fn, size_t argc, napi_value* argv) {
    if (!env || !js_fn || IsEnvDestroying(env)) return;
    napi_value result = nullptr;
    if (napi_call_function(env, MakeUndefined(env), js_fn, argc, argv, &result) != napi_ok) {
        ClearPendingJsException(env);
    }
}

struct DanmakuRoomBox {
    cohavora_room* room = nullptr;
    std::atomic<bool> active{true};
    std::mutex tsfn_mutex;
    napi_threadsafe_function on_item_launched = nullptr;
    napi_threadsafe_function on_policy_changed = nullptr;

    ~DanmakuRoomBox() {
        Shutdown();
    }

    void Shutdown() {
        active.store(false, std::memory_order_release);
        std::lock_guard<std::mutex> lock(tsfn_mutex);
        ReleaseTsfn(on_item_launched);
        ReleaseTsfn(on_policy_changed);
    }
};

struct PollRoomBox {
    cohavora_room* room = nullptr;
    std::atomic<bool> active{true};
    std::mutex tsfn_mutex;
    napi_threadsafe_function on_state_json = nullptr;
    napi_threadsafe_function on_authority_changed = nullptr;

    ~PollRoomBox() {
        Shutdown();
    }

    void Shutdown() {
        active.store(false, std::memory_order_release);
        std::lock_guard<std::mutex> lock(tsfn_mutex);
        ReleaseTsfn(on_state_json);
        ReleaseTsfn(on_authority_changed);
    }
};

struct PollAsyncReqBox {
    cohavora_room* room = nullptr;
    bool is_detail = false;
    std::mutex tsfn_mutex;
    napi_threadsafe_function tsfn = nullptr;

    ~PollAsyncReqBox() {
        std::lock_guard<std::mutex> lock(tsfn_mutex);
        ReleaseTsfn(tsfn);
    }
};

struct DanmakuItemPayload {
    int32_t track_index = 0;
    int64_t start_time_ms = 0;
    uint32_t duration_ms = 0;
    float speed_px_per_sec = 0.0f;
    float estimated_width_px = 0.0f;
    int32_t color_index = 0;
    int32_t size_tier = 0;
    int32_t style = 0;
    bool is_local = false;
    std::string id;
    std::string sender_identity;
    std::string sender_name;
    std::string text;
};

struct DanmakuPolicyPayload {
    bool enabled = true;
    bool host_only = false;
    uint64_t epoch = 0;
    uint64_t revision = 0;
};

struct PollStatePayload {
    std::string state_json;
    uint64_t revision = 0;
};

struct PollAuthorityPayload {
    std::string host_identity;
    bool local_is_authority = false;
};

struct PollActionPayload {
    std::shared_ptr<PollAsyncReqBox> box;
    int32_t status = 0;
    std::string poll_id;
    std::string safe_detail;
};

struct PollDetailPayload {
    std::shared_ptr<PollAsyncReqBox> box;
    int32_t status = 0;
    std::string poll_id;
    std::string detail_json;
    std::string safe_detail;
};

std::mutex g_napi_state_mutex;
std::atomic<uint64_t> g_napi_next_id{1};
std::unordered_map<uint64_t, std::shared_ptr<DanmakuRoomBox>> g_danmaku_boxes;
std::unordered_map<uint64_t, std::shared_ptr<PollRoomBox>> g_poll_boxes;
std::unordered_map<uint64_t, std::shared_ptr<PollAsyncReqBox>> g_poll_async_reqs;

void CallDanmakuItemLaunchedJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<DanmakuItemPayload> p(static_cast<DanmakuItemPayload*>(data));
    if (!env || !js_cb || !p || IsEnvDestroying(env)) return;
    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "trackIndex", MakeInt32(env, p->track_index));
    SetProp(env, obj, "startTimeMs", MakeInt64Number(env, p->start_time_ms));
    SetProp(env, obj, "durationMs", MakeUint32(env, p->duration_ms));
    SetProp(env, obj, "speedPxPerSec", MakeDouble(env, static_cast<double>(p->speed_px_per_sec)));
    SetProp(env, obj, "estimatedWidthPx", MakeDouble(env, static_cast<double>(p->estimated_width_px)));
    SetProp(env, obj, "colorIndex", MakeInt32(env, p->color_index));
    SetProp(env, obj, "sizeTier", MakeInt32(env, p->size_tier));
    SetProp(env, obj, "style", MakeInt32(env, p->style));
    SetProp(env, obj, "isLocal", MakeBool(env, p->is_local));
    SetProp(env, obj, "id", MakeString(env, p->id.c_str()));
    SetProp(env, obj, "senderIdentity", MakeString(env, p->sender_identity.c_str()));
    SetProp(env, obj, "senderName", MakeString(env, p->sender_name.c_str()));
    SetProp(env, obj, "text", MakeString(env, p->text.c_str()));
    CallJsSafe(env, js_cb, 1, &obj);
}

void CallDanmakuPolicyChangedJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<DanmakuPolicyPayload> p(static_cast<DanmakuPolicyPayload*>(data));
    if (!env || !js_cb || !p || IsEnvDestroying(env)) return;
    napi_value argv[4] = {
        MakeBool(env, p->enabled),
        MakeBool(env, p->host_only),
        MakeUint64Number(env, p->epoch),
        MakeUint64Number(env, p->revision),
    };
    CallJsSafe(env, js_cb, 4, argv);
}

void CallPollStateJsonJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<PollStatePayload> p(static_cast<PollStatePayload*>(data));
    if (!env || !js_cb || !p || IsEnvDestroying(env)) return;
    napi_value argv[2] = {
        MakeStringView(env, p->state_json),
        MakeUint64Number(env, p->revision),
    };
    CallJsSafe(env, js_cb, 2, argv);
}

void CallPollAuthorityChangedJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<PollAuthorityPayload> p(static_cast<PollAuthorityPayload*>(data));
    if (!env || !js_cb || !p || IsEnvDestroying(env)) return;
    napi_value argv[2] = {
        MakeString(env, p->host_identity.c_str()),
        MakeBool(env, p->local_is_authority),
    };
    CallJsSafe(env, js_cb, 2, argv);
}

void CallPollActionDoneJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<PollActionPayload> p(static_cast<PollActionPayload*>(data));
    if (!env || !js_cb || !p || IsEnvDestroying(env)) return;
    napi_value argv[3] = {
        MakeInt32(env, p->status),
        MakeString(env, p->poll_id.c_str()),
        MakeString(env, p->safe_detail.c_str()),
    };
    CallJsSafe(env, js_cb, 3, argv);
}

void CallPollDetailDoneJs(napi_env env, napi_value js_cb, void*, void* data) {
    std::unique_ptr<PollDetailPayload> p(static_cast<PollDetailPayload*>(data));
    if (!env || !js_cb || !p || IsEnvDestroying(env)) return;
    napi_value argv[4] = {
        MakeInt32(env, p->status),
        MakeString(env, p->poll_id.c_str()),
        MakeStringView(env, p->detail_json),
        MakeString(env, p->safe_detail.c_str()),
    };
    CallJsSafe(env, js_cb, 4, argv);
}

void OnDanmakuItemLaunchedStatic(
    const cohavora_danmaku_launched_item* item,
    void* user_data) {
    if (!item || IsEnvDestroying()) return;
    const uint64_t id = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(user_data));
    std::shared_ptr<DanmakuRoomBox> box;
    {
        std::lock_guard<std::mutex> lock(g_napi_state_mutex);
        const auto it = g_danmaku_boxes.find(id);
        if (it != g_danmaku_boxes.end()) {
            box = it->second;
        }
    }
    if (!box || !box->active.load(std::memory_order_acquire)) return;

    napi_threadsafe_function tsfn = nullptr;
    {
        std::lock_guard<std::mutex> lock(box->tsfn_mutex);
        tsfn = box->on_item_launched;
        if (tsfn && napi_acquire_threadsafe_function(tsfn) != napi_ok) {
            tsfn = nullptr;
        }
    }
    if (!tsfn) return;

    auto payload = std::make_unique<DanmakuItemPayload>();
    payload->track_index = item->track_index;
    payload->start_time_ms = item->start_time_ms;
    payload->duration_ms = item->duration_ms;
    payload->speed_px_per_sec = item->speed_px_per_sec;
    payload->estimated_width_px = item->estimated_width_px;
    payload->color_index = item->color_index;
    payload->size_tier = item->size_tier;
    payload->style = item->style;
    payload->is_local = item->is_local != 0;
    payload->id = item->id ? item->id : "";
    payload->sender_identity = item->sender_identity ? item->sender_identity : "";
    payload->sender_name = item->sender_name ? item->sender_name : "";
    payload->text = item->text ? item->text : "";

    (void)DispatchTsfn(tsfn, std::move(payload));
    napi_release_threadsafe_function(tsfn, napi_tsfn_release);
}

void OnDanmakuPolicyChangedStatic(
    uint8_t enabled,
    uint8_t host_only,
    uint64_t epoch,
    uint64_t revision,
    void* user_data) {
    if (IsEnvDestroying()) return;
    const uint64_t id = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(user_data));
    std::shared_ptr<DanmakuRoomBox> box;
    {
        std::lock_guard<std::mutex> lock(g_napi_state_mutex);
        const auto it = g_danmaku_boxes.find(id);
        if (it != g_danmaku_boxes.end()) {
            box = it->second;
        }
    }
    if (!box || !box->active.load(std::memory_order_acquire)) return;

    napi_threadsafe_function tsfn = nullptr;
    {
        std::lock_guard<std::mutex> lock(box->tsfn_mutex);
        tsfn = box->on_policy_changed;
        if (tsfn && napi_acquire_threadsafe_function(tsfn) != napi_ok) {
            tsfn = nullptr;
        }
    }
    if (!tsfn) return;

    auto payload = std::make_unique<DanmakuPolicyPayload>();
    payload->enabled = enabled != 0;
    payload->host_only = host_only != 0;
    payload->epoch = epoch;
    payload->revision = revision;

    (void)DispatchTsfn(tsfn, std::move(payload));
    napi_release_threadsafe_function(tsfn, napi_tsfn_release);
}

void OnPollStateJsonStatic(
    const char* state_json,
    uint64_t revision,
    void* user_data) {
    if (IsEnvDestroying()) return;
    const uint64_t id = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(user_data));
    std::shared_ptr<PollRoomBox> box;
    {
        std::lock_guard<std::mutex> lock(g_napi_state_mutex);
        const auto it = g_poll_boxes.find(id);
        if (it != g_poll_boxes.end()) {
            box = it->second;
        }
    }
    if (!box || !box->active.load(std::memory_order_acquire)) return;

    napi_threadsafe_function tsfn = nullptr;
    {
        std::lock_guard<std::mutex> lock(box->tsfn_mutex);
        tsfn = box->on_state_json;
        if (tsfn && napi_acquire_threadsafe_function(tsfn) != napi_ok) {
            tsfn = nullptr;
        }
    }
    if (!tsfn) return;

    auto payload = std::make_unique<PollStatePayload>();
    payload->state_json = state_json ? state_json : "";
    payload->revision = revision;

    (void)DispatchTsfn(tsfn, std::move(payload));
    napi_release_threadsafe_function(tsfn, napi_tsfn_release);
}

void OnPollAuthorityChangedStatic(
    const char* host_identity,
    uint8_t local_is_authority,
    void* user_data) {
    if (IsEnvDestroying()) return;
    const uint64_t id = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(user_data));
    std::shared_ptr<PollRoomBox> box;
    {
        std::lock_guard<std::mutex> lock(g_napi_state_mutex);
        const auto it = g_poll_boxes.find(id);
        if (it != g_poll_boxes.end()) {
            box = it->second;
        }
    }
    if (!box || !box->active.load(std::memory_order_acquire)) return;

    napi_threadsafe_function tsfn = nullptr;
    {
        std::lock_guard<std::mutex> lock(box->tsfn_mutex);
        tsfn = box->on_authority_changed;
        if (tsfn && napi_acquire_threadsafe_function(tsfn) != napi_ok) {
            tsfn = nullptr;
        }
    }
    if (!tsfn) return;

    auto payload = std::make_unique<PollAuthorityPayload>();
    payload->host_identity = host_identity ? host_identity : "";
    payload->local_is_authority = local_is_authority != 0;

    (void)DispatchTsfn(tsfn, std::move(payload));
    napi_release_threadsafe_function(tsfn, napi_tsfn_release);
}

void OnPollActionDoneStatic(
    cohavora_status status,
    const char* poll_id,
    const char* safe_detail,
    void* user_data) {
    const uint64_t req_id = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(user_data));
    std::shared_ptr<PollAsyncReqBox> box;
    {
        std::lock_guard<std::mutex> lock(g_napi_state_mutex);
        const auto it = g_poll_async_reqs.find(req_id);
        if (it != g_poll_async_reqs.end()) {
            box = std::move(it->second);
            g_poll_async_reqs.erase(it);
        }
    }
    if (!box || IsEnvDestroying()) return;

    napi_threadsafe_function tsfn = nullptr;
    {
        std::lock_guard<std::mutex> lock(box->tsfn_mutex);
        tsfn = box->tsfn;
    }
    if (!tsfn) return;

    auto payload = std::make_unique<PollActionPayload>();
    payload->box = box;
    payload->status = static_cast<int32_t>(status);
    payload->poll_id = poll_id ? poll_id : "";
    payload->safe_detail = safe_detail ? safe_detail : "";
    (void)DispatchTsfn(tsfn, std::move(payload));
}

void OnPollDetailDoneStatic(
    cohavora_status status,
    const char* poll_id,
    const char* detail_json,
    const char* safe_detail,
    void* user_data) {
    const uint64_t req_id = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(user_data));
    std::shared_ptr<PollAsyncReqBox> box;
    {
        std::lock_guard<std::mutex> lock(g_napi_state_mutex);
        const auto it = g_poll_async_reqs.find(req_id);
        if (it != g_poll_async_reqs.end()) {
            box = std::move(it->second);
            g_poll_async_reqs.erase(it);
        }
    }
    if (!box || IsEnvDestroying()) return;

    napi_threadsafe_function tsfn = nullptr;
    {
        std::lock_guard<std::mutex> lock(box->tsfn_mutex);
        tsfn = box->tsfn;
    }
    if (!tsfn) return;

    auto payload = std::make_unique<PollDetailPayload>();
    payload->box = box;
    payload->status = static_cast<int32_t>(status);
    payload->poll_id = poll_id ? poll_id : "";
    payload->detail_json = detail_json ? detail_json : "";
    payload->safe_detail = safe_detail ? safe_detail : "";
    (void)DispatchTsfn(tsfn, std::move(payload));
}

void EraseDanmakuBoxesForRoom(cohavora_room* room, uint64_t keep_id = 0) {
    std::vector<std::shared_ptr<DanmakuRoomBox>> stale;
    {
        std::lock_guard<std::mutex> lock(g_napi_state_mutex);
        for (auto it = g_danmaku_boxes.begin(); it != g_danmaku_boxes.end();) {
            if (it->first != keep_id && it->second && it->second->room == room) {
                stale.push_back(std::move(it->second));
                it = g_danmaku_boxes.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto& b : stale) {
        if (b) b->Shutdown();
    }
}

void ErasePollStateForRoom(
    cohavora_room* room,
    uint64_t keep_box_id,
    bool erase_async) {
    std::vector<std::shared_ptr<PollRoomBox>> stale_boxes;
    std::vector<std::shared_ptr<PollAsyncReqBox>> stale_reqs;
    {
        std::lock_guard<std::mutex> lock(g_napi_state_mutex);
        for (auto it = g_poll_boxes.begin(); it != g_poll_boxes.end();) {
            if (it->first != keep_box_id && it->second && it->second->room == room) {
                stale_boxes.push_back(std::move(it->second));
                it = g_poll_boxes.erase(it);
            } else {
                ++it;
            }
        }
        if (erase_async) {
            for (auto it = g_poll_async_reqs.begin(); it != g_poll_async_reqs.end();) {
                if (it->second && it->second->room == room) {
                    stale_reqs.push_back(std::move(it->second));
                    it = g_poll_async_reqs.erase(it);
                } else {
                    ++it;
                }
            }
        }
    }
    for (auto& b : stale_boxes) {
        if (b) b->Shutdown();
    }
    for (auto& req_box : stale_reqs) {
        if (!req_box || IsEnvDestroying()) continue;
        napi_threadsafe_function tsfn = nullptr;
        {
            std::lock_guard<std::mutex> lock(req_box->tsfn_mutex);
            tsfn = req_box->tsfn;
        }
        if (!tsfn) continue;
        if (req_box->is_detail) {
            auto payload = std::make_unique<PollDetailPayload>();
            payload->box = req_box;
            payload->status = static_cast<int32_t>(COHAVORA_STATUS_CANCELLED);
            payload->safe_detail = "cancelled";
            (void)DispatchTsfn(tsfn, std::move(payload));
        } else {
            auto payload = std::make_unique<PollActionPayload>();
            payload->box = req_box;
            payload->status = static_cast<int32_t>(COHAVORA_STATUS_CANCELLED);
            payload->safe_detail = "cancelled";
            (void)DispatchTsfn(tsfn, std::move(payload));
        }
    }
    stale_reqs.clear();
}

std::pair<uint64_t, std::shared_ptr<PollAsyncReqBox>> RegisterPollAsyncReq(
    napi_env env,
    cohavora_room* room,
    napi_value js_cb,
    const char* resource_name,
    napi_threadsafe_function_call_js call_js) {
    if (IsNullOrUndefined(env, js_cb)) return {0, nullptr};
    auto box = std::make_shared<PollAsyncReqBox>();
    box->room = room;
    box->is_detail = (call_js == &CallPollDetailDoneJs);
    if (!CreateThreadsafeCallback(env, js_cb, resource_name, call_js, nullptr, &box->tsfn)) {
        return {0, nullptr};
    }
    const uint64_t req_id = g_napi_next_id.fetch_add(1, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(g_napi_state_mutex);
    g_poll_async_reqs.emplace(req_id, box);
    return {req_id, box};
}

// -------------------------------------------------------------------------
// NAPI Entrypoints
// -------------------------------------------------------------------------

napi_value NapiRoomDanmakuConfigure(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = ExtractRoomFromNapiArg(env, argv[0]);
    if (!room || IsNullOrUndefined(env, argv[1])) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    const std::string local_id = GetPropString(env, argv[1], "localIdentity");
    const std::string local_name = GetPropString(env, argv[1], "localDisplayName");
    const std::string host_id = GetPropString(env, argv[1], "hostIdentity");

    cohavora_danmaku_config cfg{};
    cfg.struct_size = sizeof(cfg);
    cfg.local_is_host = GetPropBool(env, argv[1], "localIsHost", false) ? 1u : 0u;
    cfg.local_is_cohost = GetPropBool(env, argv[1], "localIsCohost", false) ? 1u : 0u;
    cfg.local_visible = GetPropBool(env, argv[1], "localVisible", true) ? 1u : 0u;
    cfg.local_identity = local_id.c_str();
    cfg.local_display_name = local_name.empty() ? nullptr : local_name.c_str();
    cfg.host_identity = host_id.empty() ? nullptr : host_id.c_str();

    uint64_t box_id = 0;
    std::shared_ptr<DanmakuRoomBox> box;
    cohavora_danmaku_callbacks cbs{};
    if (argc >= 3 && !IsNullOrUndefined(env, argv[2])) {
        box = std::make_shared<DanmakuRoomBox>();
        box->room = room;
        if (CreateThreadsafeCallback(
                env,
                GetProp(env, argv[2], "onItemLaunched"),
                "lk_dm_launch",
                &CallDanmakuItemLaunchedJs,
                nullptr,
                &box->on_item_launched)) {
            cbs.on_item_launched = &OnDanmakuItemLaunchedStatic;
        }
        if (CreateThreadsafeCallback(
                env,
                GetProp(env, argv[2], "onPolicyChanged"),
                "lk_dm_policy",
                &CallDanmakuPolicyChangedJs,
                nullptr,
                &box->on_policy_changed)) {
            cbs.on_policy_changed = &OnDanmakuPolicyChangedStatic;
        }
        box_id = g_napi_next_id.fetch_add(1, std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> lock(g_napi_state_mutex);
            g_danmaku_boxes.emplace(box_id, box);
        }
        cbs.struct_size = sizeof(cbs);
        cbs.user_data = reinterpret_cast<void*>(static_cast<uintptr_t>(box_id));
    }

    const cohavora_status st = cohavora_room_danmaku_configure(
        room, &cfg, box ? &cbs : nullptr);
    if (st != COHAVORA_STATUS_OK) {
        if (box_id != 0) {
            std::lock_guard<std::mutex> lock(g_napi_state_mutex);
            g_danmaku_boxes.erase(box_id);
        }
        if (box) box->Shutdown();
    } else if (box_id != 0) {
        EraseDanmakuBoxesForRoom(room, box_id);
    }
    return MakeInt32(env, static_cast<int32_t>(st));
}

napi_value NapiRoomDanmakuUpdateViewport(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = ExtractRoomFromNapiArg(env, argv[0]);
    if (!room || IsNullOrUndefined(env, argv[1])) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    cohavora_danmaku_viewport vp{};
    vp.struct_size = sizeof(vp);
    vp.width_px = GetPropUint32(env, argv[1], "widthPx", 0);
    vp.height_px = GetPropUint32(env, argv[1], "heightPx", 0);
    vp.track_count = GetPropUint32(env, argv[1], "trackCount", 6);
    vp.safe_top_inset_px = GetPropUint32(env, argv[1], "safeTopInsetPx", 0);
    vp.duration_ms = GetPropUint32(env, argv[1], "durationMs", 7500);
    return MakeInt32(env, static_cast<int32_t>(cohavora_room_danmaku_update_viewport(room, &vp)));
}

napi_value NapiRoomDanmakuSend(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);

    cohavora_status st = COHAVORA_STATUS_INVALID_ARGUMENT;
    int32_t retry_after_ms = 0;
    if (argc >= 2) {
        cohavora_room* room = ExtractRoomFromNapiArg(env, argv[0]);
        if (room && !IsNullOrUndefined(env, argv[1])) {
            const std::string text = GetPropString(env, argv[1], "text");
            cohavora_danmaku_send_input in{};
            in.struct_size = sizeof(in);
            in.style = GetPropInt32(env, argv[1], "style", COHAVORA_DANMAKU_STYLE_SCROLL);
            in.color_index = GetPropInt32(env, argv[1], "colorIndex", 0);
            in.size_tier = GetPropInt32(env, argv[1], "sizeTier", COHAVORA_DANMAKU_SIZE_NORMAL);
            in.text = text.c_str();
            st = cohavora_room_danmaku_send(room, &in, &retry_after_ms);
        }
    }

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, static_cast<int32_t>(st)));
    SetProp(env, obj, "retryAfterMs", MakeInt32(env, retry_after_ms));
    return obj;
}

napi_value NapiRoomDanmakuSetPolicy(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? ExtractRoomFromNapiArg(env, argv[0]) : nullptr;
    bool enabled = true;
    bool host_only = false;
    if (!room || argc < 3 || !GetBool(env, argv[1], &enabled) || !GetBool(env, argv[2], &host_only)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(
        env,
        static_cast<int32_t>(cohavora_room_danmaku_set_policy(
            room, enabled ? 1u : 0u, host_only ? 1u : 0u)));
}

napi_value NapiRoomDanmakuSetLocalVisible(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value argv[2]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? ExtractRoomFromNapiArg(env, argv[0]) : nullptr;
    bool visible = true;
    if (!room || argc < 2 || !GetBool(env, argv[1], &visible)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(
        env,
        static_cast<int32_t>(cohavora_room_danmaku_set_local_visible(room, visible ? 1u : 0u)));
}

napi_value NapiRoomDanmakuOnLocalChat(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? ExtractRoomFromNapiArg(env, argv[0]) : nullptr;
    std::string message_id;
    std::string text;
    if (!room || argc < 3 || !GetOptionalUtf8(env, argv[1], &message_id) ||
        !GetOptionalUtf8(env, argv[2], &text) || text.empty()) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(
        env,
        static_cast<int32_t>(cohavora_room_danmaku_on_local_chat(
            room, message_id.c_str(), text.c_str())));
}

napi_value NapiRoomDanmakuSetAuthority(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? ExtractRoomFromNapiArg(env, argv[0]) : nullptr;
    std::string host_id;
    bool local_is_cohost = false;
    if (!room || argc < 3 || !GetOptionalUtf8(env, argv[1], &host_id) ||
        !GetBool(env, argv[2], &local_is_cohost)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(
        env,
        static_cast<int32_t>(cohavora_room_danmaku_set_authority(
            room,
            host_id.empty() ? nullptr : host_id.c_str(),
            local_is_cohost ? 1u : 0u)));
}

napi_value NapiRoomDanmakuRetire(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (cohavora_room* room = ExtractRoomFromNapiArg(env, argv[0])) {
            cohavora_room_danmaku_retire(room);
            EraseDanmakuBoxesForRoom(room, 0);
        }
    }
    return MakeUndefined(env);
}

napi_value NapiRoomPollConfigure(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = ExtractRoomFromNapiArg(env, argv[0]);
    if (!room || IsNullOrUndefined(env, argv[1])) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    const std::string room_sid = GetPropString(env, argv[1], "roomSid");
    const std::string local_id = GetPropString(env, argv[1], "localIdentity");
    const std::string host_id = GetPropString(env, argv[1], "hostIdentity");

    cohavora_poll_config cfg{};
    cfg.struct_size = sizeof(cfg);
    cfg.local_is_host = GetPropBool(env, argv[1], "localIsHost", false) ? 1u : 0u;
    cfg.local_is_cohost = GetPropBool(env, argv[1], "localIsCohost", false) ? 1u : 0u;
    cfg.room_sid = room_sid.empty() ? nullptr : room_sid.c_str();
    cfg.local_identity = local_id.c_str();
    cfg.host_identity = host_id.empty() ? nullptr : host_id.c_str();

    uint64_t box_id = 0;
    std::shared_ptr<PollRoomBox> box;
    cohavora_poll_callbacks cbs{};
    if (argc >= 3 && !IsNullOrUndefined(env, argv[2])) {
        box = std::make_shared<PollRoomBox>();
        box->room = room;
        if (CreateThreadsafeCallback(
                env,
                GetProp(env, argv[2], "onStateJson"),
                "lk_poll_state",
                &CallPollStateJsonJs,
                nullptr,
                &box->on_state_json)) {
            cbs.on_state_json = &OnPollStateJsonStatic;
        }
        if (CreateThreadsafeCallback(
                env,
                GetProp(env, argv[2], "onAuthorityChanged"),
                "lk_poll_auth",
                &CallPollAuthorityChangedJs,
                nullptr,
                &box->on_authority_changed)) {
            cbs.on_authority_changed = &OnPollAuthorityChangedStatic;
        }
        box_id = g_napi_next_id.fetch_add(1, std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> lock(g_napi_state_mutex);
            g_poll_boxes.emplace(box_id, box);
        }
        cbs.struct_size = sizeof(cbs);
        cbs.user_data = reinterpret_cast<void*>(static_cast<uintptr_t>(box_id));
    }

    const cohavora_status st = cohavora_room_poll_configure(
        room, &cfg, box ? &cbs : nullptr);
    if (st != COHAVORA_STATUS_OK) {
        if (box_id != 0) {
            std::lock_guard<std::mutex> lock(g_napi_state_mutex);
            g_poll_boxes.erase(box_id);
        }
        if (box) box->Shutdown();
    } else if (box_id != 0) {
        ErasePollStateForRoom(room, box_id, false);
    }
    return MakeInt32(env, static_cast<int32_t>(st));
}

napi_value NapiRoomPollSetAuthority(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    cohavora_room* room = argc >= 1 ? ExtractRoomFromNapiArg(env, argv[0]) : nullptr;
    std::string host_id;
    bool local_is_cohost = false;
    if (!room || argc < 3 || !GetOptionalUtf8(env, argv[1], &host_id) ||
        !GetBool(env, argv[2], &local_is_cohost)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    return MakeInt32(
        env,
        static_cast<int32_t>(cohavora_room_poll_set_authority(
            room,
            host_id.empty() ? nullptr : host_id.c_str(),
            local_is_cohost ? 1u : 0u)));
}

napi_value NapiRoomPollCreateAsync(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = ExtractRoomFromNapiArg(env, argv[0]);
    std::string create_json;
    if (!room || !GetUtf8(env, argv[1], &create_json) || create_json.empty()) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    uint64_t req_id = 0;
    std::shared_ptr<PollAsyncReqBox> req_box;
    if (argc >= 3 && !IsNullOrUndefined(env, argv[2])) {
        auto reg = RegisterPollAsyncReq(
            env, room, argv[2], "lk_poll_create", &CallPollActionDoneJs);
        req_id = reg.first;
        req_box = std::move(reg.second);
        if (!req_box) {
            return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
        }
    }

    const cohavora_status st = cohavora_room_poll_create_async(
        room,
        create_json.c_str(),
        req_box ? &OnPollActionDoneStatic : nullptr,
        reinterpret_cast<void*>(static_cast<uintptr_t>(req_id)));
    if (st != COHAVORA_STATUS_OK && req_id != 0) {
        std::lock_guard<std::mutex> lock(g_napi_state_mutex);
        g_poll_async_reqs.erase(req_id);
    }
    return MakeInt32(env, static_cast<int32_t>(st));
}

napi_value NapiRoomPollCastVoteAsync(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = ExtractRoomFromNapiArg(env, argv[0]);
    std::string poll_id;
    std::vector<int32_t> indices;
    if (!room || !GetUtf8(env, argv[1], &poll_id) || poll_id.empty() ||
        !GetInt32Array(env, argv[2], &indices) || indices.empty()) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    uint64_t req_id = 0;
    std::shared_ptr<PollAsyncReqBox> req_box;
    if (argc >= 4 && !IsNullOrUndefined(env, argv[3])) {
        auto reg = RegisterPollAsyncReq(
            env, room, argv[3], "lk_poll_cast", &CallPollActionDoneJs);
        req_id = reg.first;
        req_box = std::move(reg.second);
        if (!req_box) {
            return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
        }
    }

    const cohavora_status st = cohavora_room_poll_cast_vote_async(
        room,
        poll_id.c_str(),
        indices.data(),
        indices.size(),
        req_box ? &OnPollActionDoneStatic : nullptr,
        reinterpret_cast<void*>(static_cast<uintptr_t>(req_id)));
    if (st != COHAVORA_STATUS_OK && req_id != 0) {
        std::lock_guard<std::mutex> lock(g_napi_state_mutex);
        g_poll_async_reqs.erase(req_id);
    }
    return MakeInt32(env, static_cast<int32_t>(st));
}

napi_value NapiRoomPollManageAsync(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 3) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = ExtractRoomFromNapiArg(env, argv[0]);
    std::string poll_id;
    int32_t action_kind = -1;
    if (!room || !GetUtf8(env, argv[1], &poll_id) || poll_id.empty() ||
        !GetInt32(env, argv[2], &action_kind)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    uint64_t req_id = 0;
    std::shared_ptr<PollAsyncReqBox> req_box;
    if (argc >= 4 && !IsNullOrUndefined(env, argv[3])) {
        auto reg = RegisterPollAsyncReq(
            env, room, argv[3], "lk_poll_manage", &CallPollActionDoneJs);
        req_id = reg.first;
        req_box = std::move(reg.second);
        if (!req_box) {
            return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
        }
    }

    const cohavora_status st = cohavora_room_poll_manage_async(
        room,
        poll_id.c_str(),
        action_kind,
        req_box ? &OnPollActionDoneStatic : nullptr,
        reinterpret_cast<void*>(static_cast<uintptr_t>(req_id)));
    if (st != COHAVORA_STATUS_OK && req_id != 0) {
        std::lock_guard<std::mutex> lock(g_napi_state_mutex);
        g_poll_async_reqs.erase(req_id);
    }
    return MakeInt32(env, static_cast<int32_t>(st));
}

napi_value NapiRoomPollRequestDetailAsync(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 2) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    cohavora_room* room = ExtractRoomFromNapiArg(env, argv[0]);
    std::string poll_id;
    if (!room || !GetUtf8(env, argv[1], &poll_id) || poll_id.empty()) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    double offset = 0;
    if (argc >= 4 && (!GetDouble(env, argv[3], &offset) ||
                      !(offset >= 0 && offset <= UINT32_MAX) || offset != static_cast<uint32_t>(offset))) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    uint64_t req_id = 0;
    std::shared_ptr<PollAsyncReqBox> req_box;
    if (argc >= 3 && !IsNullOrUndefined(env, argv[2])) {
        auto reg = RegisterPollAsyncReq(
            env, room, argv[2], "lk_poll_detail", &CallPollDetailDoneJs);
        req_id = reg.first;
        req_box = std::move(reg.second);
        if (!req_box) {
            return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
        }
    }

    const cohavora_status st = cohavora_room_poll_request_detail_page_async(
        room,
        poll_id.c_str(),
        static_cast<uint32_t>(offset),
        req_box ? &OnPollDetailDoneStatic : nullptr,
        reinterpret_cast<void*>(static_cast<uintptr_t>(req_id)));
    if (st != COHAVORA_STATUS_OK && req_id != 0) {
        std::lock_guard<std::mutex> lock(g_napi_state_mutex);
        g_poll_async_reqs.erase(req_id);
    }
    return MakeInt32(env, static_cast<int32_t>(st));
}

napi_value NapiRoomPollExportSnapshot(napi_env env, napi_callback_info info) {
    size_t argc = 3;
    napi_value argv[3]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);

    cohavora_status st = COHAVORA_STATUS_INVALID_ARGUMENT;
    std::string content;
    if (argc >= 3) {
        cohavora_room* room = ExtractRoomFromNapiArg(env, argv[0]);
        std::string poll_id;
        int32_t format = COHAVORA_POLL_EXPORT_JSON;
        if (room && GetUtf8(env, argv[1], &poll_id) && !poll_id.empty() &&
            GetInt32(env, argv[2], &format)) {
            char stack_buf[4096];
            size_t out_len = 0;
            st = cohavora_room_poll_export_snapshot(
                room, poll_id.c_str(), format, stack_buf, sizeof(stack_buf), &out_len);
            if (st == COHAVORA_STATUS_OK) {
                content.assign(stack_buf, out_len);
            } else if (st == COHAVORA_STATUS_BUFFER_TOO_SMALL && out_len > 0) {
                std::string heap_buf(out_len + 1u, '\0');
                size_t len2 = 0;
                st = cohavora_room_poll_export_snapshot(
                    room, poll_id.c_str(), format, heap_buf.data(), heap_buf.size(), &len2);
                if (st == COHAVORA_STATUS_OK) {
                    heap_buf.resize(len2);
                    content = std::move(heap_buf);
                }
            }
        }
    }

    napi_value obj = nullptr;
    napi_create_object(env, &obj);
    SetProp(env, obj, "status", MakeInt32(env, static_cast<int32_t>(st)));
    SetProp(env, obj, "content", MakeStringView(env, content));
    return obj;
}

napi_value NapiRoomPollRetire(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc >= 1) {
        if (cohavora_room* room = ExtractRoomFromNapiArg(env, argv[0])) {
            cohavora_room_poll_retire(room);
            ErasePollStateForRoom(room, 0, true);
        }
    }
    return MakeUndefined(env);
}

} // namespace

void CleanupDanmakuPollForRoom(cohavora_room* room) {
    if (!room) return;
    cohavora_room_danmaku_retire(room);
    cohavora_room_poll_retire(room);
    EraseDanmakuBoxesForRoom(room, 0);
    ErasePollStateForRoom(room, 0, true);
}

void RegisterDanmakuPollNapiMethods(std::vector<napi_property_descriptor>& out) {
    out.push_back(MakeMethod("roomDanmakuConfigure", &NapiRoomDanmakuConfigure));
    out.push_back(MakeMethod("roomDanmakuUpdateViewport", &NapiRoomDanmakuUpdateViewport));
    out.push_back(MakeMethod("roomDanmakuSend", &NapiRoomDanmakuSend));
    out.push_back(MakeMethod("roomDanmakuSetPolicy", &NapiRoomDanmakuSetPolicy));
    out.push_back(MakeMethod("roomDanmakuSetLocalVisible", &NapiRoomDanmakuSetLocalVisible));
    out.push_back(MakeMethod("roomDanmakuOnLocalChat", &NapiRoomDanmakuOnLocalChat));
    out.push_back(MakeMethod("roomDanmakuSetAuthority", &NapiRoomDanmakuSetAuthority));
    out.push_back(MakeMethod("roomDanmakuRetire", &NapiRoomDanmakuRetire));

    out.push_back(MakeMethod("roomPollConfigure", &NapiRoomPollConfigure));
    out.push_back(MakeMethod("roomPollSetAuthority", &NapiRoomPollSetAuthority));
    out.push_back(MakeMethod("roomPollCreateAsync", &NapiRoomPollCreateAsync));
    out.push_back(MakeMethod("roomPollCastVoteAsync", &NapiRoomPollCastVoteAsync));
    out.push_back(MakeMethod("roomPollManageAsync", &NapiRoomPollManageAsync));
    out.push_back(MakeMethod("roomPollRequestDetailAsync", &NapiRoomPollRequestDetailAsync));
    out.push_back(MakeMethod("roomPollExportSnapshot", &NapiRoomPollExportSnapshot));
    out.push_back(MakeMethod("roomPollRetire", &NapiRoomPollRetire));
}

} // namespace cohavora::ohos_napi
