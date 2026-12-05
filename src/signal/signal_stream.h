// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <memory>
#include <string>
#include <vector>
#include <chrono>
#include <functional>
#include <system_error>
#include <mutex>
#include "websocket_client.h"

namespace livekit {
namespace diagnostic { class SdpSendTrace; }
namespace proto {
class SignalRequest;
class SignalResponse;
}
}

namespace livekit {

class SignalStream : public std::enable_shared_from_this<SignalStream> {
public:
    using MessageCallback = std::function<void(std::shared_ptr<livekit::proto::SignalResponse>)>;
    using CloseCallback = std::function<void(const std::string& reason)>;

    struct ConnectResult {
        std::shared_ptr<SignalStream> stream;
        std::error_code error;
    };

    static asio::awaitable<ConnectResult> Connect(
                        asio::ssl::context& ssl_ctx,
                        std::string url_str,
                        std::string token,
                        std::chrono::milliseconds timeout,
                        CredentialUrlPolicy policy);

    SignalStream(std::shared_ptr<WebSocketClient> ws_client);
    ~SignalStream();

    asio::awaitable<void> Send(const livekit::proto::SignalRequest& req,
        std::shared_ptr<diagnostic::SdpSendTrace> trace = {});
    asio::awaitable<void> Close(bool notify_close);
    void Abort();

    void StartRead();

    void SetOnMessage(MessageCallback cb);
    void SetOnClose(CloseCallback cb);

    bool IsConnected() const { return ws_client_->IsConnected(); }

private:
    void SetupCallbacks();
    friend class RoomConnectAttemptInspectionAccess;

private:
    std::shared_ptr<WebSocketClient> ws_client_;
    mutable std::mutex callback_mutex_;
    MessageCallback message_cb_;
    CloseCallback close_cb_;
};

} // namespace livekit
