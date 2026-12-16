// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace livekit::telemetry {

struct PipelineFrameSample {
    std::uint64_t total_us = 0;
    std::uint64_t count = 0;
    double Ms() const noexcept {
        return count ? static_cast<double>(total_us) / (1000.0 * count) : -1.0;
    }
};

// One atomic keeps the count and total in the same sampling window even when a
// media thread submits a sample during the stats poll.
class PipelineFrameWindow {
public:
    void Add(std::chrono::microseconds value) noexcept {
        if (value.count() < 0 || value.count() > 10'000'000) return;
        auto previous = packed_.load(std::memory_order_relaxed);
        while ((previous & 0xffffu) < 0xffffu) {
            const auto next = previous + (static_cast<std::uint64_t>(value.count()) << 16) + 1;
            if (packed_.compare_exchange_weak(previous, next, std::memory_order_relaxed)) return;
        }
    }

    PipelineFrameSample Take() noexcept {
        const auto value = packed_.exchange(0, std::memory_order_relaxed);
        return {value >> 16, value & 0xffffu};
    }
    double TakeMs() noexcept { return Take().Ms(); }

private:
    std::atomic<std::uint64_t> packed_{0};
};

inline constexpr char kPipelinePublisherTopic[] = "cohavora.telemetry.pub.v1";
inline constexpr std::size_t kMaxPipelineTracks = 32;
inline constexpr auto kPipelineLifetime = std::chrono::seconds(6);
inline constexpr auto kPipelineInterval = std::chrono::milliseconds(1800);

enum class PipelineStage : std::size_t {
    Capture, Encode, SendQueue, LinkRtt, NetworkEstimate, Assembly,
    JitterBuffer, Decode, Submit, Draw, AudioPlayout
};
enum class PipelineReason : std::uint8_t {
    NotReported, WarmingUp, NoSamples, CounterReset, Invalid, Expired,
    Ok, RemoteWindowUnknown, QuantizedZero, Unsupported, NotApplicable
};
struct PipelineCounter {
    double total = -1.0;
    std::uint64_t count = 0;
    std::uint32_t resolution_us = 0;
};
struct PipelineMetric {
    double ms = -1.0;
    std::uint64_t count = 0;
    PipelineReason reason = PipelineReason::NotReported;
    // Nominal source granularity, not clock accuracy; zero means unknown.
    std::uint32_t resolution_us = 0;
};
struct PipelineLatencyRow {
    std::uint64_t track_index = 0;
    bool local = false;
    std::int64_t remote_age_ms = -1;
    std::uint64_t capture_overwritten_total = 0;
    std::array<PipelineMetric, static_cast<std::size_t>(PipelineStage::AudioPlayout)> metrics{};
    PipelineMetric& operator[](PipelineStage stage) { return metrics[static_cast<std::size_t>(stage)]; }
};

// Contains no track/participant identifiers. The room alone keeps the mapping
// for its existing host API; all other consumers share this frozen object.
struct PipelineLatencyWindow {
    std::uint64_t room_generation = 0;
    std::uint64_t revision = 0;
    std::chrono::steady_clock::time_point sampled_at{};
    std::int64_t start_us = 0;
    std::int64_t end_us = 0;
    std::int64_t request_start_us = 0;
    std::int64_t request_end_us = 0;
    std::vector<PipelineLatencyRow> rows;
    PipelineMetric audio_playout;
};
using PipelineWindowPtr = std::shared_ptr<const PipelineLatencyWindow>;

std::string PipelineLatencyJson(const PipelineLatencyWindow& window);

} // namespace livekit::telemetry
