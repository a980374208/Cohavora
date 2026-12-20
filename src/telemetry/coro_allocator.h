// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <asio.hpp>
#include <asio/ssl.hpp>
#include <array>
#include <coroutine>
#include <cstddef>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include <optional>
#include <algorithm>

// Forward-declare project classes
namespace livekit {
class WebSocketClient;
class SignalClient;
class SignalStream;
class Room;
}

namespace livekit {

// Thread-local power-of-two recycling slab pool for C++20 coroutine frames.
// Eliminates repeated heap round-trips for short-lived signaling and Room
// coroutines while releasing all cached frames cleanly upon thread exit.
class CoroArena {
public:
    static constexpr std::size_t kBucketCount = 7; // 64..4096 bytes
    static constexpr std::size_t kMinBucketBytes = 64;
    static constexpr std::size_t kMaxBucketBytes = 4096;
    static constexpr std::size_t kMaxCachedPerBucket = 32;

    static void* Allocate(std::size_t size) {
        if (size <= kMaxBucketBytes) {
            const std::size_t idx = BucketIndex(size);
            auto& pool = ThreadPool();
            if (pool.counts[idx] > 0) {
                void* block = pool.heads[idx];
                pool.heads[idx] = *reinterpret_cast<void**>(block);
                --pool.counts[idx];
                return block;
            }
            return ::operator new(BucketSize(idx));
        }
        return ::operator new(size);
    }

    static void Deallocate(void* ptr, std::size_t size) noexcept {
        if (!ptr) return;
        if (size <= kMaxBucketBytes) {
            const std::size_t idx = BucketIndex(size);
            auto& pool = ThreadPool();
            if (!pool.destroyed && pool.counts[idx] < kMaxCachedPerBucket) {
                *reinterpret_cast<void**>(ptr) = pool.heads[idx];
                pool.heads[idx] = ptr;
                ++pool.counts[idx];
                return;
            }
        }
        ::operator delete(ptr);
    }

private:
    struct Pool {
        std::array<void*, kBucketCount> heads{};
        std::array<std::size_t, kBucketCount> counts{};
        bool destroyed = false;

        ~Pool() noexcept {
            destroyed = true;
            for (std::size_t i = 0; i < kBucketCount; ++i) {
                void* cur = heads[i];
                while (cur) {
                    void* next = *reinterpret_cast<void**>(cur);
                    ::operator delete(cur);
                    cur = next;
                }
                heads[i] = nullptr;
                counts[i] = 0;
            }
        }
    };

    static Pool& ThreadPool() noexcept {
        thread_local Pool pool;
        return pool;
    }

    static constexpr std::size_t BucketIndex(std::size_t size) noexcept {
        std::size_t cap = kMinBucketBytes;
        std::size_t idx = 0;
        while (idx + 1 < kBucketCount && cap < size) {
            cap <<= 1;
            ++idx;
        }
        return idx;
    }

    static constexpr std::size_t BucketSize(std::size_t idx) noexcept {
        return kMinBucketBytes << idx;
    }
};

// Generic helper Promise template
template <typename T, typename Executor>
struct CustomPromise : public asio::detail::awaitable_frame<T, Executor> {
    using asio::detail::awaitable_frame<T, Executor>::awaitable_frame;
    using asio::detail::awaitable_frame<T, Executor>::await_transform;

    void* operator new(std::size_t size) {
        return livekit::CoroArena::Allocate(size);
    }

    void operator delete(void* ptr, std::size_t size) {
        livekit::CoroArena::Deallocate(ptr, size);
    }

    // Nested awaiter avoids the restriction against templates inside local classes
    template <typename U>
    struct awaiter {
        asio::awaitable<U, Executor> a_;

        bool await_ready() const noexcept {
            return a_.await_ready();
        }

        template <typename PromiseType>
        void await_suspend(std::coroutine_handle<PromiseType> h) {
            auto target_h = std::coroutine_handle<asio::detail::awaitable_frame<T, Executor>>::from_address(h.address());
            a_.await_suspend(target_h);
        }

        U await_resume() {
            return a_.await_resume();
        }
    };

    template <typename U>
    auto await_transform(asio::awaitable<U, Executor> a) {
        auto&& raw_awaitable = this->asio::detail::awaitable_frame_base<Executor>::await_transform(std::move(a));
        return awaiter<U>{std::move(raw_awaitable)};
    }
};

// CustomPromise specialization for void
template <typename Executor>
struct CustomPromise<void, Executor> : public asio::detail::awaitable_frame<void, Executor> {
    using asio::detail::awaitable_frame<void, Executor>::awaitable_frame;
    using asio::detail::awaitable_frame<void, Executor>::await_transform;

    void* operator new(std::size_t size) {
        return livekit::CoroArena::Allocate(size);
    }

    void operator delete(void* ptr, std::size_t size) {
        livekit::CoroArena::Deallocate(ptr, size);
    }

    template <typename U>
    struct awaiter {
        asio::awaitable<U, Executor> a_;

        bool await_ready() const noexcept {
            return a_.await_ready();
        }

        template <typename PromiseType>
        void await_suspend(std::coroutine_handle<PromiseType> h) {
            auto target_h = std::coroutine_handle<asio::detail::awaitable_frame<void, Executor>>::from_address(h.address());
            a_.await_suspend(target_h);
        }

        U await_resume() {
            return a_.await_resume();
        }
    };

    template <typename U>
    auto await_transform(asio::awaitable<U, Executor> a) {
        auto&& raw_awaitable = this->asio::detail::awaitable_frame_base<Executor>::await_transform(std::move(a));
        return awaiter<U>{std::move(raw_awaitable)};
    }
};

} // namespace livekit

// Specialize std::coroutine_traits using a more specific first parameter to avoid redefinition conflicts with Asio's catch-all specialization.
namespace std {

// 1. Specialization for WebSocketClient member functions
template <typename T, typename Executor, typename... Args>
struct coroutine_traits<asio::awaitable<T, Executor>, livekit::WebSocketClient&, Args...> {
    using promise_type = livekit::CustomPromise<T, Executor>;
};
template <typename T, typename Executor, typename... Args>
struct coroutine_traits<asio::awaitable<T, Executor>, const livekit::WebSocketClient&, Args...> {
    using promise_type = livekit::CustomPromise<T, Executor>;
};

// 2. Specialization for SignalClient member functions
template <typename T, typename Executor, typename... Args>
struct coroutine_traits<asio::awaitable<T, Executor>, livekit::SignalClient&, Args...> {
    using promise_type = livekit::CustomPromise<T, Executor>;
};
template <typename T, typename Executor, typename... Args>
struct coroutine_traits<asio::awaitable<T, Executor>, const livekit::SignalClient&, Args...> {
    using promise_type = livekit::CustomPromise<T, Executor>;
};

// 3. Specialization for SignalStream member functions
template <typename T, typename Executor, typename... Args>
struct coroutine_traits<asio::awaitable<T, Executor>, livekit::SignalStream&, Args...> {
    using promise_type = livekit::CustomPromise<T, Executor>;
};

// 4. Specialization for static/free coroutine functions starting with url (std::string) (e.g., Connect)
template <typename T, typename Executor, typename... Args>
struct coroutine_traits<asio::awaitable<T, Executor>, const std::string&, Args...> {
    using promise_type = livekit::CustomPromise<T, Executor>;
};
template <typename T, typename Executor, typename... Args>
struct coroutine_traits<asio::awaitable<T, Executor>, std::string, Args...> {
    using promise_type = livekit::CustomPromise<T, Executor>;
};

// 5. Specialization for static coroutine functions starting with ssl::context& (e.g., SignalStream::Connect)
template <typename T, typename Executor, typename... Args>
struct coroutine_traits<asio::awaitable<T, Executor>, asio::ssl::context&, Args...> {
    using promise_type = livekit::CustomPromise<T, Executor>;
};

// 6. Specialization for Room member coroutines
template <typename T, typename Executor, typename... Args>
struct coroutine_traits<asio::awaitable<T, Executor>, livekit::Room&, Args...> {
    using promise_type = livekit::CustomPromise<T, Executor>;
};
template <typename T, typename Executor, typename... Args>
struct coroutine_traits<asio::awaitable<T, Executor>, const livekit::Room&, Args...> {
    using promise_type = livekit::CustomPromise<T, Executor>;
};

} // namespace std
