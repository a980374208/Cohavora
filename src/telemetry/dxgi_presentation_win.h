// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "presentation_feedback.h"
#include <array>
#include <dxgi.h>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace livekit::telemetry {

inline bool QpcToMicros(LARGE_INTEGER qpc, std::int64_t& out_us) noexcept {
    static const std::int64_t freq = []() noexcept -> std::int64_t {
        LARGE_INTEGER value{};
        return (QueryPerformanceFrequency(&value) && value.QuadPart > 0) ? value.QuadPart : 0;
    }();
    if (freq <= 0 || qpc.QuadPart < 0) {
        return false;
    }
    const auto tick = qpc.QuadPart;
    out_us = (tick / freq) * 1000000 + (tick % freq) * 1000000 / freq;
    return true;
}

// One pending submission for a low-rate, single-surface probe. Never infer
// presentation from a successful Present() or from a later, unrelated id.
struct DisplayObservation {
    std::uint32_t token;
    UINT id;
    UINT refresh;
    UINT sync_refresh;
    std::int64_t sync_us;
};

class DxgiPresentation {
    UINT pending_{};
    std::uint32_t token_{};
public:
    // Owner: render thread. Reset on failed submission or new swap chain.
    void Reset() noexcept { pending_ = 0; }
    void Submitted(IDXGISwapChain& chain, std::uint32_t token) noexcept {
        UINT id = 0;
        pending_ = chain.GetLastPresentCount(&id) == S_OK ? id : 0;
        token_ = token;
    }
    std::optional<DisplayObservation> Poll(IDXGISwapChain& chain) noexcept {
        if (!pending_) return {};
        DXGI_FRAME_STATISTICS stats{};
        const auto hr = chain.GetFrameStatistics(&stats);
        if (hr != S_OK || stats.PresentCount != pending_ || !stats.PresentRefreshCount)
            return {};
        std::int64_t sync = 0;
        if (!QpcToMicros(stats.SyncQPCTime, sync)) return {};
        DisplayObservation result{token_, pending_, stats.PresentRefreshCount,
                                  stats.SyncRefreshCount, sync};
        Reset();
        return result;
    }
};


struct FrameStatisticsSample {
    UINT present_count = 0;
    UINT present_refresh_count = 0;
    UINT sync_refresh_count = 0;
    std::int64_t sync_us = 0;
};

// Fixed-capacity presentation queue owned by one render worker thread.
// Multiple tiles drawn into the same Present() share a present_id.
class DxgiPresentationQueue {
public:
    static constexpr std::size_t kCapacity = 8;
    static constexpr std::int64_t kDefaultTimeoutUs = 200'000;

    struct Entry {
        std::uint32_t token = 0;
        std::uint32_t stream = 0;
        UINT present_id = 0;
        std::int64_t submitted_us = 0;
    };

    struct Resolution {
        std::uint32_t token = 0;
        std::uint32_t stream = 0;
        UINT present_id = 0;
        PresentationStatus status = PresentationStatus::Pending;
        UINT present_refresh_count = 0;
        UINT sync_refresh_count = 0;
        std::int64_t sync_us = 0;
    };

    bool Empty() const noexcept { return count_ == 0; }
    std::size_t Size() const noexcept { return count_; }

    bool Enqueue(UINT present_id, std::uint32_t token, std::uint32_t stream,
                 std::int64_t submitted_us) noexcept {
        if (present_id == 0 || token == 0 || count_ >= kCapacity) {
            return false;
        }
        entries_[count_++] = Entry{token, stream, present_id, submitted_us};
        return true;
    }

    template <class Callback>
    void ApplyStatistics(HRESULT hr, const FrameStatisticsSample& stats,
                         Callback&& on_resolved) noexcept {
        if (count_ == 0) {
            return;
        }
        if (hr == DXGI_ERROR_FRAME_STATISTICS_DISJOINT) {
            for (std::size_t i = 0; i < count_; ++i) {
                const auto& e = entries_[i];
                on_resolved(Resolution{
                    e.token, e.stream, e.present_id, PresentationStatus::Disjoint});
            }
            count_ = 0;
            return;
        }
        if (hr != S_OK) {
            return;
        }
        std::size_t write = 0;
        for (std::size_t i = 0; i < count_; ++i) {
            const auto& e = entries_[i];
            if (stats.present_count == e.present_id) {
                if (stats.present_refresh_count != 0) {
                    on_resolved(Resolution{
                        e.token, e.stream, e.present_id, PresentationStatus::Confirmed,
                        stats.present_refresh_count, stats.sync_refresh_count, stats.sync_us});
                    continue;
                }
                entries_[write++] = e;
                continue;
            }
            if (static_cast<std::int32_t>(stats.present_count - e.present_id) > 0) {
                on_resolved(Resolution{
                    e.token, e.stream, e.present_id, PresentationStatus::Superseded});
                continue;
            }
            entries_[write++] = e;
        }
        count_ = write;
    }

    template <class Callback>
    void Expire(std::int64_t now_us, std::int64_t timeout_us,
                Callback&& on_resolved) noexcept {
        if (count_ == 0) {
            return;
        }
        std::size_t write = 0;
        for (std::size_t i = 0; i < count_; ++i) {
            const auto& e = entries_[i];
            if (now_us - e.submitted_us >= timeout_us) {
                on_resolved(Resolution{
                    e.token, e.stream, e.present_id, PresentationStatus::Timeout});
                continue;
            }
            entries_[write++] = e;
        }
        count_ = write;
    }

    template <class Callback>
    void Clear(PresentationStatus reason, Callback&& on_resolved) noexcept {
        for (std::size_t i = 0; i < count_; ++i) {
            const auto& e = entries_[i];
            on_resolved(Resolution{e.token, e.stream, e.present_id, reason});
        }
        count_ = 0;
    }

private:
    std::array<Entry, kCapacity> entries_{};
    std::size_t count_{0};
};

} // namespace livekit::telemetry
