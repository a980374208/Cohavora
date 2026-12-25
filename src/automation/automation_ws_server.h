// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/automation/automation_ws_protocol.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace asio {
class io_context;
}

namespace cohavora::automation {

struct ServerConfig {
    std::string bind_address = "127.0.0.1";
    std::uint16_t port = 0;
    std::string secret;
    std::string ready_file_path;
    std::size_t max_clients = kMaxConcurrentClients;
    std::uint32_t auth_timeout_ms = kDefaultAuthTimeoutMs;
};

struct RequestOutcome {
    bool ok = false;
    RequestStatusCode code = RequestStatusCode::InternalError;
    std::string comment;
    nlohmann::json data = nlohmann::json::object();

    static RequestOutcome Success(nlohmann::json payload = nlohmann::json::object()) {
        return RequestOutcome{
            true,
            RequestStatusCode::Success,
            {},
            payload.is_null() ? nlohmann::json::object() : std::move(payload)
        };
    }

    static RequestOutcome Failure(
        RequestStatusCode status_code,
        std::string message,
        nlohmann::json payload = nlohmann::json::object()) {
        return RequestOutcome{
            false,
            status_code,
            std::move(message),
            payload.is_null() ? nlohmann::json::object() : std::move(payload)
        };
    }
};

using CompleteFn = std::function<void(RequestOutcome outcome)>;
using RequestHandler = std::function<void(
    std::string_view request_type,
    const nlohmann::json& request_data,
    CompleteFn complete)>;
using EventDataBuilder = std::function<nlohmann::json()>;

class AutomationWsServer final {
public:
    AutomationWsServer();
    ~AutomationWsServer();

    AutomationWsServer(const AutomationWsServer&) = delete;
    AutomationWsServer& operator=(const AutomationWsServer&) = delete;

    bool Start(
        ServerConfig config,
        RequestHandler handler,
        std::string* error_out = nullptr);

    void Stop();

    [[nodiscard]] bool IsRunning() const noexcept {
        return running_.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::uint16_t BoundPort() const noexcept {
        return bound_port_.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool HasSubscribers(EventSubscription category) const noexcept {
        return (subscription_mask_.load(std::memory_order_acquire) &
                static_cast<std::uint32_t>(category)) != 0;
    }

    void PublishEvent(
        EventSubscription category,
        std::string_view event_type,
        const EventDataBuilder& builder);

private:
    class ClientSession;
    struct Impl;

    void RecomputeSubscriptionMask();
    void RegisterSession(const std::shared_ptr<ClientSession>& session);
    void UnregisterSession(const ClientSession* session);
    void DoAccept();

    std::shared_ptr<Impl> impl_;
    ServerConfig config_;
    RequestHandler handler_;
    std::thread io_thread_;
    std::atomic<bool> running_{false};
    std::atomic<std::uint16_t> bound_port_{0};
    std::atomic<std::uint32_t> subscription_mask_{0};

    std::mutex sessions_mutex_;
    std::vector<std::shared_ptr<ClientSession>> sessions_;
};

} // namespace cohavora::automation
