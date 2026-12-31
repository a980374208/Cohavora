// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <thread>
#include <utility>
#include <vector>

namespace livekit::telemetry::detail {

inline bool CompleteMediaCalibration(double encoded, double decoded) noexcept {
    return std::isfinite(encoded) && encoded > 0.0 && std::isfinite(decoded) && decoded > 0.0;
}

// A checksum of zero is a valid result. Backends with fallible operations
// expose success separately from the value consumed by the optimizer barrier.
template <typename Bench>
bool CalibrationOperationSucceeded(const Bench& bench) noexcept {
    if constexpr (requires { bench.Succeeded(); }) return bench.Succeeded();
    return true;
}

struct StartCalibrationThread {
    template <typename Fn>
    std::thread operator()(Fn&& fn) const { return std::thread(std::forward<Fn>(fn)); }
};

// A failed launch or worker must open both barriers before joining the workers
// already in flight. Never combine the surviving subset into a successful rate.
template <typename Bench, typename Start = StartCalibrationThread>
double MeasureCalibrationWorkers(
    std::uint32_t logical_cores, std::uint32_t measure_ms,
    const std::function<bool()>& should_abort, std::atomic<std::uint64_t>& sink,
    Start start = {}) {
    using Clock = std::chrono::steady_clock;
    if (should_abort && should_abort()) return 0.0;
    const auto count = std::clamp(logical_cores, std::uint32_t{1}, std::uint32_t{64});
    std::atomic<std::uint32_t> ready{0};
    std::atomic<bool> go{false}, stop{false}, failed{false};
    std::atomic<std::uint64_t> total{0};
    std::vector<std::thread> workers;
    auto cancel = [&] {
        failed.store(true, std::memory_order_release);
        stop.store(true, std::memory_order_release);
    };
    auto run = [&] {
        try {
            Bench bench;
            bench.Allocate();
            auto checksum = bench.RunOneOp();
            if (!CalibrationOperationSucceeded(bench)) cancel();
            ready.fetch_add(1, std::memory_order_release);
            while (!go.load(std::memory_order_acquire) && !stop.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
            std::uint64_t ops = 0;
            while (!stop.load(std::memory_order_acquire)) {
                checksum += bench.RunOneOp();
                if (!CalibrationOperationSucceeded(bench)) {
                    cancel();
                    break;
                }
                ++ops;
            }
            total.fetch_add(ops, std::memory_order_relaxed);
            sink.fetch_add(checksum, std::memory_order_relaxed);
            bench.Release();
        } catch (...) {
            cancel();
        }
    };
    double elapsed = 0.0;
    try {
        workers.reserve(count);
        for (std::uint32_t i = 0; i < count && !stop.load(std::memory_order_acquire); ++i) {
            workers.emplace_back(start(run));
        }
        while (ready.load(std::memory_order_acquire) < count && !stop.load(std::memory_order_acquire)) {
            if (should_abort && should_abort()) cancel();
            std::this_thread::yield();
        }
        if (!stop.load(std::memory_order_acquire)) {
            const auto begin = Clock::now();
            const auto deadline = begin + std::chrono::milliseconds((std::max)(40u, measure_ms));
            go.store(true, std::memory_order_release);
            while (!stop.load(std::memory_order_acquire)) {
                if (should_abort && should_abort()) {
                    cancel();
                    break;
                }
                const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
                if (left.count() <= 0) break;
                std::this_thread::sleep_for((std::min)(left, std::chrono::milliseconds{10}));
            }
            stop.store(true, std::memory_order_release);
            elapsed = std::chrono::duration<double>(Clock::now() - begin).count();
        }
    } catch (...) {
        cancel();
    }
    for (auto& worker : workers) worker.join();
    if (failed.load(std::memory_order_acquire) || (should_abort && should_abort())) return 0.0;
    return elapsed > 1e-6 ? static_cast<double>(total.load(std::memory_order_relaxed)) / elapsed : 0.0;
}

} // namespace livekit::telemetry::detail
