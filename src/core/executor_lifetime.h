// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

/*
 * =============================================================================
 * Three-Class Asynchronous Callback Cancellation Contract
 * =============================================================================
 * 1. QtCallbackGate::Post (Qt UI thread):
 *    Execution-time re-check under gate mutex after queued delivery to UI thread.
 * 2. MeetingSessionRuntime::post (ASIO session strand):
 *    Admission-time lock interception + shutdown barrier posted after revokeCallbacks().
 * 3. ExecutorCallbackGate::Close + WaitForDrain (Native / WebRTC executor):
 *    Admission close (closed_ = true) + single-shot cancellation callbacks +
 *    wait until in_flight_ == 0. PostCompletion is reserved exclusively for
 *    registered single-shot operations' local cancellation completion.
 * =============================================================================
 */

#include <asio.hpp>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <tuple>
#include <utility>

#if __has_include(<spdlog/spdlog.h>)
#include <spdlog/spdlog.h>
#define COHAVORA_EXECUTOR_GATE_HAS_SPDLOG 1
#else
#define COHAVORA_EXECUTOR_GATE_HAS_SPDLOG 0
#endif

namespace livekit {

// The lease owns only the execution context, never Room or a session handler.
// Closing admission and counting already admitted calls share the same lock.
class ExecutorCallbackGate final
    : public std::enable_shared_from_this<ExecutorCallbackGate> {
public:
    static constexpr std::size_t kMaxTagSlots = 16;
    static constexpr std::size_t kInvalidTagSlot = static_cast<std::size_t>(-1);

    class Ticket final {
    public:
        Ticket() = default;
        explicit Ticket(std::shared_ptr<ExecutorCallbackGate> owner,
                        std::size_t tag_slot = kInvalidTagSlot)
            : owner_(std::move(owner)), tag_slot_(tag_slot) {}
        Ticket(Ticket&& other) noexcept
            : owner_(std::move(other.owner_)), tag_slot_(other.tag_slot_) {
            other.tag_slot_ = kInvalidTagSlot;
        }
        Ticket& operator=(Ticket&&) = delete;
        Ticket(const Ticket&) = delete;
        ~Ticket() {
            if (owner_) {
                owner_->Release(tag_slot_);
            }
        }
        explicit operator bool() const noexcept { return bool(owner_); }
    private:
        std::shared_ptr<ExecutorCallbackGate> owner_;
        std::size_t tag_slot_ = kInvalidTagSlot;
    };

    class Cancellation final {
    public:
        Cancellation(std::shared_ptr<ExecutorCallbackGate> owner, std::uint64_t id)
            : owner_(std::move(owner)), id_(id) {}
        Cancellation(Cancellation&& other) noexcept
            : owner_(std::move(other.owner_)), id_(other.id_) {}
        Cancellation(const Cancellation&) = delete;
        ~Cancellation() { if (owner_) owner_->ForgetCancellation(id_); }
    private:
        std::shared_ptr<ExecutorCallbackGate> owner_;
        std::uint64_t id_;
    };

    ExecutorCallbackGate(asio::any_io_executor executor,
                         std::shared_ptr<void> lifetime = {})
        : lifetime_(std::move(lifetime)), executor_(std::move(executor)) {}

    Ticket Enter(const char* tag = "unknown") {
        std::lock_guard lock(mutex_);
        if (closed_) return {};
        ++in_flight_;
        const std::size_t slot = AcquireAndIncrementTagSlot(tag);
        return Ticket(shared_from_this(), slot);
    }

    template <typename Callback>
    bool Post(Callback&& callback, const char* tag = "unknown") {
        auto ticket = Enter(tag);
        if (!ticket) return false;
        asio::post(executor_,
            [ticket = std::move(ticket), callback = std::forward<Callback>(callback)]() mutable {
                callback();
            });
        return true;
    }

    // Only registered, single-shot operations use this completion channel.
    // Their local cancellation must complete even after business admission closes.
    template <typename Callback>
    void PostCompletion(Callback&& callback, const char* tag = "completion") {
        std::size_t slot = kInvalidTagSlot;
        {
            std::lock_guard lock(mutex_);
            ++in_flight_;
            slot = AcquireAndIncrementTagSlot(tag);
        }
        auto ticket = Ticket(shared_from_this(), slot);
        asio::post(executor_,
            [ticket = std::move(ticket), callback = std::forward<Callback>(callback)]() mutable {
                callback();
            });
    }

    std::uint64_t RegisterCancellation(std::function<void()> cancel) {
        std::lock_guard lock(mutex_);
        if (closed_) return 0;
        const auto id = ++next_id_;
        cancellations_.emplace(id, std::move(cancel));
        return id;
    }

    void ForgetCancellation(std::uint64_t id) {
        std::lock_guard lock(mutex_);
        cancellations_.erase(id);
    }

    Cancellation CancelWhenClosed(std::function<void()> cancel) {
        const auto id = RegisterCancellation(cancel);
        if (!id) cancel();
        return Cancellation(shared_from_this(), id);
    }

    void Close() {
        std::map<std::uint64_t, std::function<void()>> cancellations;
        {
            std::lock_guard lock(mutex_);
            if (closed_) return;
            closed_ = true;
            cancellations.swap(cancellations_);
        }
        for (auto& [_, cancel] : cancellations) cancel();
        {
            std::lock_guard lock(mutex_);
            cancellations_finished_ = true;
        }
        wake_.notify_all();
    }

    // Shutdown-worker only: the I/O runner must still be alive. No deadline is
    // interpreted as permission to destroy the context or native resources; emits
    // a safe 2s diagnostic report and continues waiting until in_flight_ == 0.
    void WaitForDrain() {
        std::unique_lock lock(mutex_);
        const auto is_drained = [&] {
            return closed_ && cancellations_finished_ && in_flight_ == 0;
        };
        while (!is_drained()) {
            if (!wake_.wait_for(lock, std::chrono::seconds(2), is_drained)) {
                LogStalledDrainLocked();
            }
        }
    }

private:
    struct TagCounterSlot {
        std::atomic<const char*> tag{nullptr};
        std::atomic<std::uint32_t> active{0};
    };

    std::size_t AcquireAndIncrementTagSlot(const char* raw_tag) noexcept {
        const char* safe_tag = (raw_tag && raw_tag[0] != '\0') ? raw_tag : "unknown";
        for (std::size_t i = 0; i < kMaxTagSlots; ++i) {
            const char* existing = tag_slots_[i].tag.load(std::memory_order_acquire);
            if (existing == safe_tag) {
                tag_slots_[i].active.fetch_add(1, std::memory_order_relaxed);
                return i;
            }
            if (existing == nullptr) {
                const char* expected = nullptr;
                if (tag_slots_[i].tag.compare_exchange_strong(
                        expected, safe_tag, std::memory_order_acq_rel, std::memory_order_acquire)) {
                    tag_slots_[i].active.fetch_add(1, std::memory_order_relaxed);
                    return i;
                }
                if (expected == safe_tag) {
                    tag_slots_[i].active.fetch_add(1, std::memory_order_relaxed);
                    return i;
                }
            }
        }
        tag_slots_[kMaxTagSlots - 1].active.fetch_add(1, std::memory_order_relaxed);
        return kMaxTagSlots - 1;
    }

    void LogStalledDrainLocked() const noexcept {
        const char* phase = !closed_
            ? "not_closed"
            : (!cancellations_finished_ ? "cancelling" : "draining_in_flight");
        char tag_summary[256];
        std::size_t pos = 0;
        tag_summary[0] = '\0';
        for (std::size_t i = 0; i < kMaxTagSlots; ++i) {
            const std::uint32_t count = tag_slots_[i].active.load(std::memory_order_relaxed);
            if (count == 0) continue;
            const char* label = tag_slots_[i].tag.load(std::memory_order_acquire);
            if (!label) label = "overflow";
            const int written = std::snprintf(
                tag_summary + pos,
                sizeof(tag_summary) - pos,
                pos == 0 ? "%s=%u" : ",%s=%u",
                label,
                static_cast<unsigned>(count));
            if (written <= 0) break;
            const std::size_t step = static_cast<std::size_t>(written);
            if (pos + step >= sizeof(tag_summary)) {
                pos = sizeof(tag_summary) - 1;
                break;
            }
            pos += step;
        }
        const char* active_tags = pos > 0 ? tag_summary : "none";
#if COHAVORA_EXECUTOR_GATE_HAS_SPDLOG
        spdlog::warn(
            "[ExecutorCallbackGate] WaitForDrain stalled >2s (phase={}, in_flight={}, tags=[{}]); continuing wait",
            phase, in_flight_, active_tags);
#else
        std::fprintf(
            stderr,
            "[ExecutorCallbackGate] WaitForDrain stalled >2s (phase=%s, in_flight=%zu, tags=[%s]); continuing wait\n",
            phase, in_flight_, active_tags);
#endif
    }

    void Release(std::size_t tag_slot) {
        if (tag_slot < kMaxTagSlots) {
            tag_slots_[tag_slot].active.fetch_sub(1, std::memory_order_relaxed);
        }
        {
            std::lock_guard lock(mutex_);
            --in_flight_;
        }
        wake_.notify_all();
    }

    // Declaration order is deliberate: executor is destroyed before its lease.
    const std::shared_ptr<void> lifetime_;
    asio::any_io_executor executor_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::size_t in_flight_ = 0;
    std::uint64_t next_id_ = 0;
    bool closed_ = false;
    bool cancellations_finished_ = false;
    std::map<std::uint64_t, std::function<void()>> cancellations_;
    std::array<TagCounterSlot, kMaxTagSlots> tag_slots_{};
};

// The gate holds only a weak cancellation closure; a pending native callback
// cannot create gate -> callback -> Room -> gate ownership cycles.
template <typename... Args>
class CancellableExecutorCallback final
    : public std::enable_shared_from_this<CancellableExecutorCallback<Args...>> {
public:
    using Callback = std::function<void(Args...)>;
    static std::shared_ptr<CancellableExecutorCallback> Create(
            std::shared_ptr<ExecutorCallbackGate> gate, Callback callback,
            Args... cancelled) {
        auto result = std::shared_ptr<CancellableExecutorCallback>(
            new CancellableExecutorCallback(std::move(gate), std::move(callback)));
        const std::weak_ptr<CancellableExecutorCallback> weak = result;
        {
            std::lock_guard lock(result->mutex_);
            result->id_ = result->gate_->RegisterCancellation(
                [weak, values = std::make_tuple(cancelled...)]() mutable {
                    if (auto live = weak.lock()) {
                        std::apply([&](auto&&... values) {
                            live->Complete(std::forward<decltype(values)>(values)...);
                        }, std::move(values));
                    }
                });
        }
        if (result->id_ == 0) result->Complete(std::move(cancelled)...);
        return result;
    }

    void Complete(Args... args) {
        std::lock_guard lock(mutex_);
        if (!callback_) return;
        gate_->PostCompletion(
            [callback = std::move(callback_), values = std::make_tuple(std::move(args)...)]() mutable {
                std::apply(callback, std::move(values));
            },
            "cancellable_completion");
        gate_->ForgetCancellation(id_);
    }

    bool pending() const {
        std::lock_guard lock(mutex_);
        return bool(callback_);
    }

    ~CancellableExecutorCallback() { gate_->ForgetCancellation(id_); }

private:
    CancellableExecutorCallback(std::shared_ptr<ExecutorCallbackGate> gate, Callback callback)
        : gate_(std::move(gate)), callback_(std::move(callback)) {}
    const std::shared_ptr<ExecutorCallbackGate> gate_;
    mutable std::mutex mutex_;
    Callback callback_;
    std::uint64_t id_ = 0;
};

} // namespace livekit
