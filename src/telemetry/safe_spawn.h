// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <asio.hpp>
#include <exception>
#include <functional>
#include <string>
#include "crash_handler.h"
#include "log_redaction.h"

namespace livekit {

// Wraps asio::co_spawn to ensure uncaught exceptions inside coroutines are intercepted,
// triggering Panic protection via CrashHandler/callbacks
// instead of directly causing a std::terminate() crash.

template <typename Executor, typename F>
void safe_co_spawn(Executor&& exec, F&& factor_coro, 
                   std::function<void(std::exception_ptr)> on_error = nullptr) {
    asio::co_spawn(
        std::forward<Executor>(exec),
        [factor_coro = std::forward<F>(factor_coro)]() -> asio::awaitable<void> {
            co_await factor_coro();
        },
        [on_error = std::move(on_error)](std::exception_ptr ep) {
            if (ep) {
                try {
                    std::rethrow_exception(ep);
                } catch (const std::exception&) {
                    if (on_error) {
                        on_error(ep);
                    } else {
                        CrashHandler::TriggerPanic(
                            secure_log::ExceptionSummary("coroutine_completion"),
                            /*raise_sigterm=*/false);
                    }
                } catch (...) {
                    if (on_error) {
                        on_error(ep);
                    } else {
                        CrashHandler::TriggerPanic("Coroutine crashed with unknown exception", /*raise_sigterm=*/false);
                    }
                }
            }
        }
    );
}

} // namespace livekit
