// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "telemetry/media_diagnostic_config.h"

#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>

namespace livekit::detail {

// Local synthetic receiver experiment only. The SDK serializes OnFrame calls
// to an individual sink. Only that sink touches the interval ring; the policy
// reads the endpoints of a qualifying run, never packet metadata.
class DiagnosticCameraCadence {
public:
    class Registration {
    public:
        explicit Registration(bool requested) {
            auto epoch = epoch_.load();
            owner_ = requested && !(epoch & 1) && epoch_.compare_exchange_strong(epoch, epoch + 1);
        }
        ~Registration() { if (owner_) epoch_.fetch_add(1); }
        Registration(const Registration&) = delete;
        Registration& operator=(const Registration&) = delete;
    private:
        bool owner_ = false;
    };

    static bool Active() { return (epoch_.load() & 1) != 0; }
    explicit DiagnosticCameraCadence(std::uint64_t camera)
        : registration_(epoch_.load()), offset_(static_cast<std::uint32_t>(camera) | 0x80000000u) {}

    template<class PacketInfos>
    void Observe(int width, int height, std::int64_t ns, std::uint32_t rtp, const PacketInfos& packets) {
        end_.store(0, std::memory_order_release);
        if (width <= 180 || height <= 180 || ns <= 0 || packets.empty() ||
            packets.size() > 2048 || !packets.front().ssrc() || !Current()) {
            previous_ = 0;
            return;
        }
        // RTX and FEC are already restored to media packets by WebRTC.
        for (const auto& packet : packets) {
            if (packet.ssrc() != packets.front().ssrc() || packet.rtp_timestamp() != rtp) {
                previous_ = 0;
                return;
            }
        }
        // Only keep binding-relative comparison values for the next sample.
        // Unsigned subtraction preserves a genuine 32-bit RTP wrap.
        const auto stream = packets.front().ssrc() ^ offset_;
        const auto tick = rtp + offset_;
        const auto elapsed = ns - previous_;
        const std::uint32_t ticks = tick - tick_;
        const bool extend = previous_ && width == width_ && height == height_ && stream == stream_ &&
            elapsed > 0 && elapsed < 750'000'000 && ticks > 0 && ticks <= 16'200;
        previous_ = ns;
        stream_ = stream;
        tick_ = tick;
        width_ = width;
        height_ = height;
        if (!extend) {
            count_ = 0;
            return;
        }
        intervals_[next_] = {static_cast<std::uint32_t>(elapsed), ticks};
        next_ = (next_ + 1) % intervals_.size();
        if (count_ < intervals_.size()) ++count_;
        if (elapsed > 125'000'000) return;
        if (const auto span = QualifiedSpan()) {
            start_.store(ns - span, std::memory_order_release);
            end_.store(ns, std::memory_order_release);
        }
    }

    bool Qualifies(std::int64_t frame, std::chrono::steady_clock::time_point phase) const {
        if (frame <= 0 || !Current() || end_.load(std::memory_order_acquire) != frame) return false;
        return std::chrono::nanoseconds(start_.load(std::memory_order_acquire)) >= phase.time_since_epoch() &&
            end_.load(std::memory_order_acquire) == frame;
    }

private:
    struct Interval { std::uint32_t ns, ticks; };
    bool Current() const { return (registration_ & 1) && registration_ == epoch_.load(); }
    const Interval& Recent(std::size_t index) const {
        return intervals_[(next_ + intervals_.size() - 1 - index) % intervals_.size()];
    }

    std::int64_t QualifiedSpan() const {
        // Shortest suffix covering one second on both clocks. Never rescue
        // a slow source or a short queue drain by looking farther back.
        std::int64_t elapsed = 0, ticks = 0;
        std::size_t n = 0, gap = 0;
        while (elapsed < 1'000'000'000 || ticks < 90'000) {
            if (n == count_) return 0;
            const auto& interval = Recent(n);
            elapsed += interval.ns;
            ticks += interval.ticks;
            if (interval.ns > Recent(gap).ns) gap = n;
            ++n;
        }
        const auto samples = static_cast<std::int64_t>(n);
        if (elapsed > samples * 125'000'000 || ticks > samples * 11'250) return 0;

        // Both halves need independent progress. Disregard the largest
        // scheduling gap and require two complete intervals spanning at
        // least one average source frame in each half on both clocks.
        std::int64_t age = 0, rtp_age = 0;
        struct Progress { std::int64_t count = 0, ns = 0, ticks = 0; };
        Progress halves[2];
        const bool split_at_gap = Recent(gap).ns > 180'000'000;
        for (std::size_t i = 0; i < n; ++i) {
            const auto& interval = Recent(i);
            const bool older = (split_at_gap && i > gap) ||
                (age * 2 >= elapsed && rtp_age * 2 >= ticks);
            age += interval.ns;
            rtp_age += interval.ticks;
            if (i == gap || (!older && !split_at_gap && (age * 2 > elapsed || rtp_age * 2 > ticks))) continue;
            auto& half = halves[older ? 1 : 0];
            ++half.count;
            half.ns += interval.ns;
            half.ticks += interval.ticks;
        }
        for (const auto& half : halves) {
            if (half.count < 2 || half.ns * 90'000 * samples < ticks * 1'000'000'000 ||
                half.ticks * samples < ticks) return 0;
        }
        return elapsed;
    }

    inline static std::atomic<std::uint64_t> epoch_{0};
    const std::uint64_t registration_;
    const std::uint32_t offset_;
    std::array<Interval, 64> intervals_{};
    std::size_t next_ = 0, count_ = 0;
    int width_ = 0, height_ = 0;
    std::uint32_t stream_ = 0, tick_ = 0;
    std::int64_t previous_ = 0;
    std::atomic<std::int64_t> start_{0}, end_{0};
};

} // namespace livekit::detail
#endif
