// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "signal_stream.h"
#include "livekit_rtc.pb.h"
#include "telemetry/diagnostic_pipeline.h"

#include <google/protobuf/arena.h>
#include <array>
#include <vector>

namespace livekit {

namespace {

class SignalArenaPool : public std::enable_shared_from_this<SignalArenaPool> {
public:
    static constexpr size_t kInitialBlockBytes = 16 * 1024;
    static constexpr size_t kMaxPooledArenas = 8;

    struct Slot {
        alignas(8) std::array<char, kInitialBlockBytes> initial_block{};
        google::protobuf::Arena arena;

        Slot()
            : arena(MakeOptions(initial_block.data(), initial_block.size())) {}

    private:
        static google::protobuf::ArenaOptions MakeOptions(char* block, size_t size) noexcept {
            google::protobuf::ArenaOptions opts;
            opts.initial_block = block;
            opts.initial_block_size = size;
            opts.start_block_size = 4096;
            opts.max_block_size = 64 * 1024;
            return opts;
        }
    };

    std::unique_ptr<Slot> Acquire() {
        {
            std::lock_guard lock(mutex_);
            if (!free_slots_.empty()) {
                auto slot = std::move(free_slots_.back());
                free_slots_.pop_back();
                return slot;
            }
        }
        return std::make_unique<Slot>();
    }

    void Release(std::unique_ptr<Slot> slot) noexcept {
        if (!slot) return;
        slot->arena.Reset();
        std::lock_guard lock(mutex_);
        if (free_slots_.size() < kMaxPooledArenas) {
            free_slots_.push_back(std::move(slot));
        }
    }

private:
    std::mutex mutex_;
    std::vector<std::unique_ptr<Slot>> free_slots_;
};

} // namespace

SignalStream::SignalStream(std::shared_ptr<WebSocketClient> ws_client)
    : ws_client_(ws_client) {
}

SignalStream::~SignalStream() {
    {
        std::lock_guard lock(callback_mutex_);
        message_cb_ = nullptr;
        close_cb_ = nullptr;
    }
    if (ws_client_) {
        ws_client_->Abort();
    }
}

asio::awaitable<SignalStream::ConnectResult> SignalStream::Connect(
                    asio::ssl::context& ssl_ctx,
                    std::string url_str,
                    std::string token,
                    std::chrono::milliseconds timeout,
                    CredentialUrlPolicy policy) {
    auto executor = co_await asio::this_coro::executor;
    auto ws_client = std::make_shared<WebSocketClient>(executor, ssl_ctx);
    auto ec = co_await ws_client->Connect(url_str, token, timeout, policy);
    
    if (ec) {
        co_return ConnectResult{nullptr, ec};
    }
    
    auto stream = std::make_shared<SignalStream>(ws_client);
    stream->SetupCallbacks();
    co_return ConnectResult{stream, {}};
}

asio::awaitable<void> SignalStream::Send(const livekit::proto::SignalRequest& req,
    std::shared_ptr<diagnostic::SdpSendTrace> trace) {
    std::vector<uint8_t> payload(req.ByteSizeLong());
    req.SerializeToArray(payload.data(), static_cast<int>(payload.size()));
    co_await ws_client_->SendBinary(std::move(payload), std::move(trace), req.has_leave());
}

asio::awaitable<void> SignalStream::Close(bool notify_close) {
    if (ws_client_ && ws_client_->IsConnected()) {
        if (notify_close) {
            co_await ws_client_->Close(1000, "Normal Closure");
        } else {
            co_await ws_client_->Close(1005, "");
        }
    }
}

void SignalStream::Abort() {
    {
        std::lock_guard lock(callback_mutex_);
        message_cb_ = nullptr;
        close_cb_ = nullptr;
    }
    if (!ws_client_) return;
    ws_client_->Abort();
}

void SignalStream::SetOnMessage(MessageCallback cb) {
    std::lock_guard lock(callback_mutex_);
    message_cb_ = std::move(cb);
}

void SignalStream::SetOnClose(CloseCallback cb) {
    std::lock_guard lock(callback_mutex_);
    close_cb_ = std::move(cb);
}

void SignalStream::StartRead() {
    if (ws_client_) {
        ws_client_->StartRead();
    }
}

void SignalStream::SetupCallbacks() {
    if (!ws_client_) return;

    auto weak_self = weak_from_this();
    auto arena_pool = std::make_shared<SignalArenaPool>();

    ws_client_->SetOnMessage([weak_self, arena_pool](const std::vector<uint8_t>& payload) {
        auto self = weak_self.lock();
        if (!self) return;

        auto slot = arena_pool->Acquire();
        auto* raw_resp = google::protobuf::Arena::Create<livekit::proto::SignalResponse>(&slot->arena);
        if (raw_resp->ParseFromArray(payload.data(), static_cast<int>(payload.size()))) {
            auto* raw_slot = slot.release();
            std::shared_ptr<livekit::proto::SignalResponse> resp(
                raw_resp,
                [arena_pool, raw_slot](livekit::proto::SignalResponse*) noexcept {
                    arena_pool->Release(std::unique_ptr<SignalArenaPool::Slot>(raw_slot));
                });
            MessageCallback callback;
            {
                std::lock_guard lock(self->callback_mutex_);
                callback = self->message_cb_;
            }
            if (callback) callback(resp);
        } else {
            arena_pool->Release(std::move(slot));
            diagnostic::Event issue;
            issue.kind = diagnostic::EventKind::SignalIssue;
            issue.thread_role = diagnostic::ThreadRole::Session;
            issue.error_layer = diagnostic::ErrorLayer::Parse;
            issue.error_code = diagnostic::ErrorCode::InvalidResponse;
            diagnostic::EmitBusinessEvent(issue);
        }
    });

    ws_client_->SetOnClose([weak_self](uint16_t, const std::string& reason) {
        auto self = weak_self.lock();
        if (!self) return;

        CloseCallback callback;
        {
            std::lock_guard lock(self->callback_mutex_);
            callback = self->close_cb_;
        }
        if (callback) callback(reason);
    });

    ws_client_->SetOnError([weak_self](const std::error_code& ec) {
        auto self = weak_self.lock();
        if (!self) return;

        CloseCallback callback;
        {
            std::lock_guard lock(self->callback_mutex_);
            callback = self->close_cb_;
        }
        if (callback) callback("WebSocket Error: " + ec.message());
    });
}

} // namespace livekit
