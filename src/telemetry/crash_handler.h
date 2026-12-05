// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>
#include <functional>
#include <csignal>
#include <mutex>

namespace livekit {

// The callback receives a log-safe diagnostic summary, never the raw panic
// detail supplied to TriggerPanic.
using PanicCallback = std::function<void(const std::string& message)>;

class CrashHandler {
public:
    // Install OS-level signal handlers (SIGSEGV, SIGABRT, SIGTERM, etc.)
    static void InstallSignalHandlers();

    // Trigger Panic (analogous to receiving an FFI Panic in client-sdk-cpp).
    // Notifies controlled diagnostics and callbacks; raises SIGTERM according to the call parameter.
    static void TriggerPanic(const std::string& message, bool raise_sigterm = true);

    // Set emergency notification callback invoked on global Panic
    static void SetPanicCallback(PanicCallback callback);

    // Force-flush log buffers
    static void FlushLogs();

private:
    static void OnSignalReceived(int signal);

private:
    static PanicCallback panic_callback_;
    static std::mutex mutex_;
    static bool handlers_installed_;
};

} // namespace livekit
