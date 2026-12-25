// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "napi_common.h"

#include "kernel_c/cohavora_kernel_c.h"

#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
#include <openssl/crypto.h>
#endif

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace cohavora::ohos_napi {
namespace {

#if defined(COHAVORA_ENABLE_AUTOMATION_WS)

struct AutomationWsRequestPayload {
    cohavora_automation_ws_request* request = nullptr;
    std::string request_type;
    std::string request_data_json;
};

void CleanupAutomationWsRequest(void* p) {
    if (auto* req = static_cast<cohavora_automation_ws_request*>(p)) {
        cohavora_automation_ws_complete_request(
            req, 0, 503, "request garbage collected before completion", "{}");
    }
}

struct AutomationWsServerBox {
    cohavora_automation_ws_server* server = nullptr;
    std::mutex mutex;
    napi_threadsafe_function req_tsfn = nullptr;
    std::atomic<bool> destroyed{false};

    ~AutomationWsServerBox() {
        Shutdown();
    }

    void Shutdown() {
        destroyed.store(true, std::memory_order_release);
        if (server) {
            cohavora_automation_ws_stop(server);
            cohavora_automation_ws_destroy(server);
            server = nullptr;
        }
        std::lock_guard<std::mutex> lock(mutex);
        ReleaseTsfn(req_tsfn);
    }
};

void CallAutomationWsRequestJs(napi_env env, napi_value js_cb, void* /*ctx*/, void* data) {
    std::unique_ptr<AutomationWsRequestPayload> payload(
        static_cast<AutomationWsRequestPayload*>(data));
    if (!env || !js_cb || !payload) {
        if (payload && payload->request) {
            cohavora_automation_ws_complete_request(
                payload->request, 0, 503, "js runtime unavailable", "{}");
        }
        return;
    }

    napi_value undefined = MakeUndefined(env);
    napi_value req_handle = WrapHandle(
        env,
        HandleMagic::kAutomationWsRequest,
        payload->request,
        &CleanupAutomationWsRequest);
    if (!req_handle) {
        if (payload->request) {
            cohavora_automation_ws_complete_request(
                payload->request, 0, 500, "failed to wrap request handle", "{}");
        }
        return;
    }

    napi_value argv[3] = {
        req_handle,
        MakeString(env, payload->request_type.c_str()),
        MakeString(env, payload->request_data_json.c_str()),
    };
    napi_value ret = nullptr;
    if (napi_call_function(env, undefined, js_cb, 3, argv, &ret) != napi_ok) {
        bool has_exc = false;
        napi_is_exception_pending(env, &has_exc);
        if (has_exc) {
            napi_value exc = nullptr;
            napi_get_and_clear_last_exception(env, &exc);
        }
        if (auto* unclaimed = static_cast<cohavora_automation_ws_request*>(
                ClearHandle(env, req_handle, HandleMagic::kAutomationWsRequest))) {
            cohavora_automation_ws_complete_request(
                unclaimed, 0, 500, "js handler threw exception", "{}");
        }
    }
}

void OnAutomationWsRequestStatic(cohavora_automation_ws_request* request,
                                 const char* request_type,
                                 const char* request_data_json,
                                 void* user_data) {
    auto* box = static_cast<AutomationWsServerBox*>(user_data);
    if (!box || box->destroyed.load(std::memory_order_acquire)) {
        if (request) {
            cohavora_automation_ws_complete_request(
                request, 0, 503, "automation server stopped", "{}");
        }
        return;
    }
    napi_threadsafe_function tsfn = nullptr;
    {
        std::lock_guard<std::mutex> lock(box->mutex);
        tsfn = box->req_tsfn;
        if (tsfn && napi_acquire_threadsafe_function(tsfn) != napi_ok) {
            tsfn = nullptr;
        }
    }
    if (!tsfn) {
        if (request) {
            cohavora_automation_ws_complete_request(
                request, 0, 503, "no js handler registered", "{}");
        }
        return;
    }
    auto payload = std::make_unique<AutomationWsRequestPayload>();
    payload->request = request;
    payload->request_type = request_type ? request_type : "";
    payload->request_data_json = request_data_json ? request_data_json : "";
    if (!DispatchTsfn(tsfn, std::move(payload))) {
        if (request) {
            cohavora_automation_ws_complete_request(
                request, 0, 503, "js dispatch failed", "{}");
        }
    }
    napi_release_threadsafe_function(tsfn, napi_tsfn_release);
}

napi_value NapiAutomationWsIsSupported(napi_env env, napi_callback_info) {
    return MakeBool(env, cohavora_automation_ws_is_supported() != 0);
}

napi_value NapiAutomationWsCreate(napi_env env, napi_callback_info) {
    cohavora_automation_ws_server* server = cohavora_automation_ws_create();
    if (!server) return MakeNull(env);
    auto* box = new (std::nothrow) AutomationWsServerBox();
    if (!box) {
        cohavora_automation_ws_destroy(server);
        return MakeNull(env);
    }
    box->server = server;
    return WrapHandle(env, HandleMagic::kAutomationWsServer, box,
                      [](void* p) { delete static_cast<AutomationWsServerBox*>(p); });
}

napi_value NapiAutomationWsStart(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 5) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    auto* box = UnwrapHandle<AutomationWsServerBox>(env, argv[0], HandleMagic::kAutomationWsServer);
    if (!box || !box->server) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    int32_t port = 0;
    if (!GetInt32(env, argv[1], &port) || port < 0 || port > 65535) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }
    std::string secret;
    struct SecretCleanseGuard {
        std::string& ref;
        ~SecretCleanseGuard() noexcept {
            if (!ref.empty()) {
                OPENSSL_cleanse(ref.data(), ref.size());
                ref.clear();
            }
        }
    } secret_guard{secret};
    std::string ready_file;
    bool has_secret = false;
    bool has_ready = false;
    if (!GetOptionalUtf8(env, argv[2], &secret, &has_secret) ||
        !GetOptionalUtf8(env, argv[3], &ready_file, &has_ready)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    napi_threadsafe_function tsfn = nullptr;
    if (!CreateThreadsafeCallback(
            env, argv[4], "cohavora_automation_ws_req", &CallAutomationWsRequestJs, nullptr, &tsfn)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    {
        std::lock_guard<std::mutex> lock(box->mutex);
        ReleaseTsfn(box->req_tsfn);
        box->req_tsfn = tsfn;
        box->destroyed.store(false, std::memory_order_release);
    }

    const cohavora_status status = cohavora_automation_ws_start(
        box->server,
        static_cast<uint16_t>(port),
        has_secret ? secret.c_str() : nullptr,
        has_ready ? ready_file.c_str() : nullptr,
        &OnAutomationWsRequestStatic,
        box);
    if (status != COHAVORA_STATUS_OK) {
        std::lock_guard<std::mutex> lock(box->mutex);
        ReleaseTsfn(box->req_tsfn);
    }
    return MakeInt32(env, status);
}

napi_value NapiAutomationWsCompleteRequest(napi_env env, napi_callback_info info) {
    size_t argc = 5;
    napi_value argv[5]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 5) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    auto* req = static_cast<cohavora_automation_ws_request*>(
        ClearHandle(env, argv[0], HandleMagic::kAutomationWsRequest));
    if (!req) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    bool ok = false;
    int32_t status_code = 0;
    std::string comment;
    std::string response_json;
    bool has_comment = false;
    bool has_resp = false;
    if (!GetBool(env, argv[1], &ok) || !GetInt32(env, argv[2], &status_code) ||
        !GetOptionalUtf8(env, argv[3], &comment, &has_comment) ||
        !GetOptionalUtf8(env, argv[4], &response_json, &has_resp)) {
        return MakeInt32(env, cohavora_automation_ws_complete_request(
            req, 0, 500, "invalid completion args", "{}"));
    }

    return MakeInt32(env, cohavora_automation_ws_complete_request(
        req,
        ok ? 1 : 0,
        status_code,
        has_comment ? comment.c_str() : nullptr,
        has_resp ? response_json.c_str() : nullptr));
}

napi_value NapiAutomationWsBoundPort(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeUint32(env, 0);
    auto* box = UnwrapHandle<AutomationWsServerBox>(env, argv[0], HandleMagic::kAutomationWsServer);
    if (!box || !box->server) return MakeUint32(env, 0);
    return MakeUint32(env, cohavora_automation_ws_bound_port(box->server));
}

napi_value NapiAutomationWsPublishEvent(napi_env env, napi_callback_info info) {
    size_t argc = 4;
    napi_value argv[4]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 4) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    auto* box = UnwrapHandle<AutomationWsServerBox>(env, argv[0], HandleMagic::kAutomationWsServer);
    if (!box || !box->server) return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);

    uint32_t sub_bit = 0;
    std::string event_type;
    std::string event_json;
    bool has_json = false;
    if (!GetUint32(env, argv[1], &sub_bit) ||
        !GetUtf8(env, argv[2], &event_type) ||
        !GetOptionalUtf8(env, argv[3], &event_json, &has_json)) {
        return MakeInt32(env, COHAVORA_STATUS_INVALID_ARGUMENT);
    }

    return MakeInt32(env, cohavora_automation_ws_publish_event(
        box->server, sub_bit, event_type.c_str(), has_json ? event_json.c_str() : nullptr));
}

napi_value NapiAutomationWsStop(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeUndefined(env);
    auto* box = UnwrapHandle<AutomationWsServerBox>(env, argv[0], HandleMagic::kAutomationWsServer);
    if (!box) return MakeUndefined(env);
    if (box->server) {
        cohavora_automation_ws_stop(box->server);
    }
    std::lock_guard<std::mutex> lock(box->mutex);
    ReleaseTsfn(box->req_tsfn);
    return MakeUndefined(env);
}

napi_value NapiAutomationWsDestroy(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value argv[1]{};
    napi_get_cb_info(env, info, &argc, argv, nullptr, nullptr);
    if (argc < 1) return MakeUndefined(env);
    auto* box = static_cast<AutomationWsServerBox*>(
        ClearHandle(env, argv[0], HandleMagic::kAutomationWsServer));
    delete box;
    return MakeUndefined(env);
}

#else // !defined(COHAVORA_ENABLE_AUTOMATION_WS)

napi_value NapiAutomationWsIsSupported(napi_env env, napi_callback_info) {
    return MakeBool(env, false);
}

napi_value NapiAutomationWsCreate(napi_env env, napi_callback_info) {
    return MakeNull(env);
}

napi_value NapiAutomationWsStart(napi_env env, napi_callback_info) {
    return MakeInt32(env, COHAVORA_STATUS_UNSUPPORTED);
}

napi_value NapiAutomationWsCompleteRequest(napi_env env, napi_callback_info) {
    return MakeInt32(env, COHAVORA_STATUS_UNSUPPORTED);
}

napi_value NapiAutomationWsBoundPort(napi_env env, napi_callback_info) {
    return MakeUint32(env, 0);
}

napi_value NapiAutomationWsPublishEvent(napi_env env, napi_callback_info) {
    return MakeInt32(env, COHAVORA_STATUS_UNSUPPORTED);
}

napi_value NapiAutomationWsStop(napi_env env, napi_callback_info) {
    return MakeUndefined(env);
}

napi_value NapiAutomationWsDestroy(napi_env env, napi_callback_info) {
    return MakeUndefined(env);
}

#endif // defined(COHAVORA_ENABLE_AUTOMATION_WS)

} // namespace

void RegisterAutomationWsNapiMethods(std::vector<napi_property_descriptor>& out) {
    out.push_back(MakeMethod("automationWsIsSupported", &NapiAutomationWsIsSupported));
    out.push_back(MakeMethod("automationWsCreate", &NapiAutomationWsCreate));
    out.push_back(MakeMethod("automationWsStart", &NapiAutomationWsStart));
    out.push_back(MakeMethod("automationWsCompleteRequest", &NapiAutomationWsCompleteRequest));
    out.push_back(MakeMethod("automationWsBoundPort", &NapiAutomationWsBoundPort));
    out.push_back(MakeMethod("automationWsPublishEvent", &NapiAutomationWsPublishEvent));
    out.push_back(MakeMethod("automationWsStop", &NapiAutomationWsStop));
    out.push_back(MakeMethod("automationWsDestroy", &NapiAutomationWsDestroy));
}

} // namespace cohavora::ohos_napi
