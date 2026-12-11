// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace livekit::telemetry {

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

    double TakeMs() noexcept {
        const auto value = packed_.exchange(0, std::memory_order_relaxed);
        const auto count = value & 0xffffu;
        return count ? static_cast<double>(value >> 16) / (1000.0 * count) : -1.0;
    }

private:
    std::atomic<std::uint64_t> packed_{0};
};

struct PipelineLatencyRow {
    std::string track_sid;
    bool local = false;
    double capture_ms = -1.0;
    double encode_ms = -1.0;
    double send_queue_ms = -1.0;
    double link_rtt_ms = -1.0;
    double estimated_network_ms = -1.0;
    double assembly_ms = -1.0;
    double jitter_buffer_ms = -1.0;
    double decode_ms = -1.0;
    double render_ms = -1.0;
    double render_draw_ms = -1.0;
    double audio_playout_ms = -1.0;
};

inline constexpr char kPipelinePublisherTopic[] = "cohavora.telemetry.pub.v1";
inline constexpr std::size_t kMaxPipelineTracks = 32;

// The window values are exported by the same native serializer on all hosts.
std::string PipelineLatencyJson(const std::vector<PipelineLatencyRow>& rows, double audio_playout_ms);

} // namespace livekit::telemetry
