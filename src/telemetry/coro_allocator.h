// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <asio.hpp>
#include <asio/ssl.hpp>
#include <coroutine>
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
}

namespace livekit {

class CoroArena {
public:
    static void* Allocate(std::size_t size) {
        return ::operator new(size);
    }

    static void Deallocate(void* ptr, std::size_t size) {
        ::operator delete(ptr);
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

} // namespace std
