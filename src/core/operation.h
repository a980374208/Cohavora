// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <asio.hpp>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace livekit {

enum class OperationKind {
    Connect,
    PublishTrack,
    UnpublishTrack,
    Negotiate,
    Reconnect,
    Disconnect,
    SendData,
};

enum class OperationErrorCode {
    InvalidState,
    Cancelled,
    SignalConnectFailed,
    JoinTimeout,
    JoinRejected,
    PeerConnectionCreateFailed,
    NegotiationFailed,
    PeerConnectionTimeout,
    PermissionDenied,
    TrackPublishTimeout,
    TrackPublishRejected,
    TrackUnpublishTimeout,
    ReconnectExhausted,
    SessionClosed,
    StateUncertain,
    SessionInvalid,
    DataChannelUnavailable,
    SerializationFailed,
    DataChannelRejected,
    EncryptionFailed,
    EncryptionCodecUnsupported,
    EncryptionKeyUnavailable,
    CodecUnsupported,
};

enum class OperationRecoveryAction { None, SelectSupportedCodec, InstallEncryptionKey, Rejoin };

class OperationError final : public std::runtime_error {
public:
    OperationError(OperationKind operation,
                   OperationErrorCode code,
                   std::string stage,
                   std::string message,
                   bool retryable = false,
                   std::string codec = {},
                   OperationRecoveryAction recovery = OperationRecoveryAction::None)
        : std::runtime_error(std::move(message)),
          operation_(operation),
          code_(code),
          stage_(std::move(stage)),
          retryable_(retryable), codec_(std::move(codec)), recovery_(recovery) {}

    OperationKind operation() const noexcept { return operation_; }
    OperationErrorCode code() const noexcept { return code_; }
    const std::string& stage() const noexcept { return stage_; }
    bool retryable() const noexcept { return retryable_; }
    const std::string& codec() const noexcept { return codec_; }
    OperationRecoveryAction recovery_action() const noexcept { return recovery_; }

private:
    OperationKind operation_;
    OperationErrorCode code_;
    std::string stage_;
    bool retryable_;
    std::string codec_;
    OperationRecoveryAction recovery_;
};

struct OperationTimeouts {
    std::chrono::milliseconds peer_connection{std::chrono::seconds(10)};
    std::chrono::milliseconds negotiation{std::chrono::seconds(10)};
    std::chrono::milliseconds publish{std::chrono::seconds(10)};
    std::chrono::milliseconds reconnect_attempt{std::chrono::seconds(10)};
    std::chrono::milliseconds reconnect_total{std::chrono::seconds(60)};
    std::chrono::milliseconds disconnect_grace{std::chrono::seconds(2)};
};

struct OperationContext {
    uint64_t id = 0;
    uint64_t session_generation = 0;
    OperationKind kind = OperationKind::Connect;
    std::chrono::steady_clock::time_point deadline{};
    std::atomic<bool> cancelled{false};

    void ThrowIfCancelled(const char* stage) const {
        if (cancelled.load(std::memory_order_acquire)) {
            throw OperationError(kind, OperationErrorCode::Cancelled, stage,
                                 "operation cancelled");
        }
    }
};

template <typename T>
struct AwaitableState {
    explicit AwaitableState(asio::any_io_executor executor)
        : timer(std::make_shared<asio::steady_timer>(executor)) {}

    mutable std::mutex mutex;
    std::shared_ptr<asio::steady_timer> timer;
    bool completed = false;
    std::optional<T> value;
    std::exception_ptr error;
};

template <>
struct AwaitableState<void> {
    explicit AwaitableState(asio::any_io_executor executor)
        : timer(std::make_shared<asio::steady_timer>(executor)) {}

    mutable std::mutex mutex;
    std::shared_ptr<asio::steady_timer> timer;
    bool completed = false;
    std::exception_ptr error;
};

template <typename T>
inline bool CompleteAwaitable(const std::shared_ptr<AwaitableState<T>>& state, T value) {
    if (!state) return false;
    {
        std::lock_guard lock(state->mutex);
        if (state->completed) return false;
        state->value = std::move(value);
        state->completed = true;
        state->timer->cancel();
    }
    return true;
}

inline bool CompleteAwaitable(const std::shared_ptr<AwaitableState<void>>& state) {
    if (!state) return false;
    {
        std::lock_guard lock(state->mutex);
        if (state->completed) return false;
        state->completed = true;
        state->timer->cancel();
    }
    return true;
}

template <typename T>
inline bool FailAwaitable(const std::shared_ptr<AwaitableState<T>>& state,
                          std::exception_ptr error) {
    if (!state) return false;
    {
        std::lock_guard lock(state->mutex);
        if (state->completed) return false;
        state->completed = true;
        state->error = std::move(error);
        state->timer->cancel();
    }
    return true;
}

template <typename T>
asio::awaitable<T> WaitAwaitable(
    std::shared_ptr<AwaitableState<T>> state,
    std::chrono::milliseconds timeout,
    OperationKind operation,
    OperationErrorCode timeout_code,
    std::string stage) {
    bool ready;
    {
        std::lock_guard lock(state->mutex);
        ready = state->completed;
    }
    if (!ready) {
        // use_awaitable is lazy. Serialize the actual registration with cancel,
        // without holding the mutex across suspension.
        std::error_code ec;
        auto token = asio::redirect_error(asio::use_awaitable, ec);
        co_await asio::async_initiate<decltype(token), void(std::error_code)>(
            [s = state.get(), timeout](auto handler) {
                std::lock_guard lock(s->mutex);
                s->timer->expires_after(s->completed ? std::chrono::milliseconds::zero() : timeout);
                s->timer->async_wait(std::move(handler));
            }, token);
    }

    {
        std::lock_guard lock(state->mutex);
        if (!state->completed) {
            state->error = std::make_exception_ptr(OperationError(
                operation, timeout_code, stage, stage + " timed out", true));
            state->completed = true;
        }
    }
    // The terminal result is immutable. Do not resume the caller under the lock.
    if (state->error) std::rethrow_exception(state->error);
    if constexpr (std::is_void_v<T>) {
        co_return;
    } else {
        co_return *state->value;
    }
}

} // namespace livekit
