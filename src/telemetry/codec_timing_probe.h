// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "telemetry/perf_probe_control.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace livekit::telemetry {

enum class CodecImplKind : std::uint8_t {
    Unknown = 0,
    Software,
    Nvenc,
    Amf,
    Qsv,
    D3d11va,
    Vaapi,
    VideoToolbox,
    MediaCodec,
    OhosAvCodec,
    OtherHardware,
};

inline const char* CodecImplKindName(CodecImplKind kind) noexcept {
    switch (kind) {
    case CodecImplKind::Unknown: return "unknown";
    case CodecImplKind::Software: return "software";
    case CodecImplKind::Nvenc: return "nvenc";
    case CodecImplKind::Amf: return "amf";
    case CodecImplKind::Qsv: return "qsv";
    case CodecImplKind::D3d11va: return "d3d11va";
    case CodecImplKind::Vaapi: return "vaapi";
    case CodecImplKind::VideoToolbox: return "videotoolbox";
    case CodecImplKind::MediaCodec: return "mediacodec";
    case CodecImplKind::OhosAvCodec: return "ohos_avcodec";
    case CodecImplKind::OtherHardware: return "other_hardware";
    }
    return "unknown";
}

inline CodecImplKind ClassifyCodecImpl(const char* raw_name, bool is_hw) noexcept {
    if (!raw_name || raw_name[0] == '\0') {
        return is_hw ? CodecImplKind::OtherHardware : CodecImplKind::Unknown;
    }
    const auto contains_ci = [](std::string_view hay, std::string_view needle) noexcept {
        if (needle.empty() || hay.size() < needle.size()) return false;
        for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i) {
            bool match = true;
            for (std::size_t j = 0; j < needle.size(); ++j) {
                const auto a = static_cast<unsigned char>(hay[i + j]);
                const auto b = static_cast<unsigned char>(needle[j]);
                if (std::tolower(a) != std::tolower(b)) {
                    match = false;
                    break;
                }
            }
            if (match) return true;
        }
        return false;
    };
    const std::string_view name(raw_name);
    if (contains_ci(name, "nvenc") || contains_ci(name, "nvcuvid") || contains_ci(name, "nvdec"))
        return CodecImplKind::Nvenc;
    if (contains_ci(name, "amf")) return CodecImplKind::Amf;
    if (contains_ci(name, "qsv") || contains_ci(name, "quicksync")) return CodecImplKind::Qsv;
    if (contains_ci(name, "d3d11va")) return CodecImplKind::D3d11va;
    if (contains_ci(name, "vaapi")) return CodecImplKind::Vaapi;
    if (contains_ci(name, "videotoolbox")) return CodecImplKind::VideoToolbox;
    if (contains_ci(name, "mediacodec")) return CodecImplKind::MediaCodec;
    if (contains_ci(name, "ohos") || contains_ci(name, "avcodec")) return CodecImplKind::OhosAvCodec;
    if (contains_ci(name, "openh264") || contains_ci(name, "libvpx") ||
        contains_ci(name, "libaom") || contains_ci(name, "dav1d") ||
        contains_ci(name, "ffmpeg") || contains_ci(name, "software") ||
        contains_ci(name, "sw")) {
        return is_hw ? CodecImplKind::OtherHardware : CodecImplKind::Software;
    }
    return is_hw ? CodecImplKind::OtherHardware : CodecImplKind::Software;
}

struct CodecChannelSnapshot {
    std::uint64_t samples = 0;
    std::uint64_t total_us = 0;
    std::int64_t max_us = -1;
    double p50_us = -1.0;
    double p95_us = -1.0;
    bool hw_active = false;
    bool expected_hw = false;
    bool hw_fallback_observed = false;
    CodecImplKind impl_kind = CodecImplKind::Unknown;
};

struct CodecTimingSnapshot {
    CodecChannelSnapshot encode{};
    CodecChannelSnapshot decode{};
    bool valid = false;
};

// Fixed 64-bin microsecond histogram covering 0 .. 200+ ms without allocations.
// Bins 0..31: 0..31 ms (1 ms step -> 1000 us/bin)
// Bins 32..47: 32..63 ms (2 ms step -> 2000 us/bin)
// Bins 48..62: 64..213 ms (10 ms step -> 10000 us/bin)
// Bin 63: overflow (>= 214 ms)
struct CodecDurationHistogram {
    static constexpr std::size_t kBins = 64;
    std::array<std::atomic<std::uint64_t>, kBins> bins{};

    static constexpr std::size_t BinForUs(std::int64_t us) noexcept {
        if (us <= 0) return 0;
        const std::uint64_t ms = static_cast<std::uint64_t>(us) / 1000ULL;
        if (ms < 32ULL) return static_cast<std::size_t>(ms);
        if (ms < 64ULL) return 32u + static_cast<std::size_t>((ms - 32ULL) / 2ULL);
        if (ms < 214ULL) return 48u + static_cast<std::size_t>((ms - 64ULL) / 10ULL);
        return kBins - 1u;
    }

    static constexpr double BinUpperUs(std::size_t bin) noexcept {
        if (bin < 32u) return static_cast<double>((bin + 1u) * 1000u);
        if (bin < 48u) return static_cast<double>((32u + (bin - 32u + 1u) * 2u) * 1000u);
        if (bin < 63u) return static_cast<double>((64u + (bin - 48u + 1u) * 10u) * 1000u);
        return 250000.0;
    }

    void Record(std::int64_t duration_us) noexcept {
        const auto idx = BinForUs(duration_us);
        bins[idx].fetch_add(1, std::memory_order_relaxed);
    }

    void Reset() noexcept {
        for (auto& b : bins) {
            b.store(0, std::memory_order_relaxed);
        }
    }

    double QuantileUs(double q) const noexcept {
        std::array<std::uint64_t, kBins> snapshot{};
        std::uint64_t total = 0;
        for (std::size_t i = 0; i < kBins; ++i) {
            const auto c = bins[i].load(std::memory_order_relaxed);
            snapshot[i] = c;
            total += c;
        }
        if (total == 0) return -1.0;
        const std::uint64_t target = (std::max)(
            std::uint64_t{1},
            static_cast<std::uint64_t>((q * static_cast<double>(total)) + 0.999999));
        std::uint64_t running = 0;
        for (std::size_t i = 0; i < kBins; ++i) {
            running += snapshot[i];
            if (running >= target) {
                return BinUpperUs(i);
            }
        }
        return BinUpperUs(kBins - 1u);
    }
};

// Fixed 64-bin sub-millisecond GPU execution histogram (0..96+ ms, zero allocations).
// Bins 0..15:  [0, 400] us     (25 us step -> 25, 50, ..., 400 us)
// Bins 16..27: (400, 1000] us  (50 us step -> 450, 500, ..., 1000 us)
// Bins 28..43: (1000, 5000] us (250 us step -> 1250, 1500, ..., 5000 us)
// Bins 44..54: (5000, 16000] us (1000 us step -> 6000, 7000, ..., 16000 us)
// Bins 55..62: (16000, 96000] us (10000 us step -> 26000, 36000, ..., 96000 us)
// Bin 63: overflow (> 96000 us, upper bound 100000 us)
struct GpuDurationHistogram {
    static constexpr std::size_t kBins = 64;
    std::array<std::atomic<std::uint64_t>, kBins> bins{};

    static constexpr std::size_t BinForUs(std::int64_t us) noexcept {
        if (us <= 0) return 0u;
        const std::uint64_t u = static_cast<std::uint64_t>(us);
        if (u <= 400ULL) return static_cast<std::size_t>((u - 1ULL) / 25ULL);
        if (u <= 1000ULL) return 16u + static_cast<std::size_t>((u - 401ULL) / 50ULL);
        if (u <= 5000ULL) return 28u + static_cast<std::size_t>((u - 1001ULL) / 250ULL);
        if (u <= 16000ULL) return 44u + static_cast<std::size_t>((u - 5001ULL) / 1000ULL);
        if (u <= 96000ULL) return 55u + static_cast<std::size_t>((u - 16001ULL) / 10000ULL);
        return kBins - 1u;
    }

    static constexpr double BinUpperUs(std::size_t bin) noexcept {
        if (bin < 16u) return static_cast<double>((bin + 1u) * 25u);
        if (bin < 28u) return static_cast<double>(400u + (bin - 16u + 1u) * 50u);
        if (bin < 44u) return static_cast<double>(1000u + (bin - 28u + 1u) * 250u);
        if (bin < 55u) return static_cast<double>(5000u + (bin - 44u + 1u) * 1000u);
        if (bin < 63u) return static_cast<double>(16000u + (bin - 55u + 1u) * 10000u);
        return 100000.0;
    }

    void Record(std::int64_t duration_us) noexcept {
        const auto idx = BinForUs(duration_us);
        bins[idx].fetch_add(1, std::memory_order_relaxed);
    }

    void Reset() noexcept {
        for (auto& b : bins) {
            b.store(0, std::memory_order_relaxed);
        }
    }

    double QuantileUs(double q) const noexcept {
        std::array<std::uint64_t, kBins> snapshot{};
        std::uint64_t total = 0;
        for (std::size_t i = 0; i < kBins; ++i) {
            const auto c = bins[i].load(std::memory_order_relaxed);
            snapshot[i] = c;
            total += c;
        }
        if (total == 0) return -1.0;
        const std::uint64_t target = (std::max)(
            std::uint64_t{1},
            static_cast<std::uint64_t>((q * static_cast<double>(total)) + 0.999999));
        std::uint64_t running = 0;
        for (std::size_t i = 0; i < kBins; ++i) {
            running += snapshot[i];
            if (running >= target) {
                return BinUpperUs(i);
            }
        }
        return BinUpperUs(kBins - 1u);
    }
};

struct CodecChannelProbe {
    std::atomic<std::uint64_t> samples{0};
    std::atomic<std::uint64_t> total_us{0};
    std::atomic<std::int64_t> max_us{-1};
    CodecDurationHistogram histogram{};
    std::atomic<bool> hw_active{false};
    std::atomic<bool> expected_hw{false};
    std::atomic<bool> hw_fallback_observed{false};
    std::atomic<CodecImplKind> impl_kind{CodecImplKind::Unknown};
    std::atomic<std::uint64_t> reset_epoch{1};

    void RecordDurationUs(std::int64_t us) noexcept {
        if (us < 0 || us > 60'000'000) return;
        samples.fetch_add(1, std::memory_order_relaxed);
        total_us.fetch_add(static_cast<std::uint64_t>(us), std::memory_order_relaxed);
        histogram.Record(us);
        auto current_max = max_us.load(std::memory_order_relaxed);
        while (us > current_max &&
               !max_us.compare_exchange_weak(
                   current_max, us, std::memory_order_relaxed)) {
        }
    }

    void UpdateImplementation(const char* raw_name, bool is_hw) noexcept {
        const auto kind = ClassifyCodecImpl(raw_name, is_hw);
        const bool expect_hw = expected_hw.load(std::memory_order_relaxed);
        if (expect_hw && !is_hw) {
            hw_fallback_observed.store(true, std::memory_order_relaxed);
            hw_active.store(false, std::memory_order_relaxed);
            impl_kind.store(kind, std::memory_order_relaxed);
            return;
        }
        // Keep software fallback sticky within the current epoch so concurrent
        // hardware instances cannot mask a multi-stream software fallback.
        if (expect_hw && hw_fallback_observed.load(std::memory_order_relaxed)) {
            return;
        }
        impl_kind.store(kind, std::memory_order_relaxed);
        hw_active.store(is_hw, std::memory_order_relaxed);
    }

    void SetExpectedHardware(bool expected) noexcept {
        expected_hw.store(expected, std::memory_order_relaxed);
        if (!expected) {
            hw_fallback_observed.store(false, std::memory_order_relaxed);
        } else if (impl_kind.load(std::memory_order_relaxed) != CodecImplKind::Unknown &&
                   !hw_active.load(std::memory_order_relaxed)) {
            hw_fallback_observed.store(true, std::memory_order_relaxed);
        }
    }

    CodecChannelSnapshot Snapshot() const noexcept {
        CodecChannelSnapshot s;
        s.samples = samples.load(std::memory_order_relaxed);
        s.total_us = total_us.load(std::memory_order_relaxed);
        s.max_us = max_us.load(std::memory_order_relaxed);
        if (s.samples > 0) {
            s.p50_us = histogram.QuantileUs(0.50);
            s.p95_us = histogram.QuantileUs(0.95);
        }
        s.hw_active = hw_active.load(std::memory_order_relaxed);
        s.expected_hw = expected_hw.load(std::memory_order_relaxed);
        s.hw_fallback_observed = hw_fallback_observed.load(std::memory_order_relaxed);
        s.impl_kind = impl_kind.load(std::memory_order_relaxed);
        return s;
    }

    void Reset() noexcept {
        samples.store(0, std::memory_order_relaxed);
        total_us.store(0, std::memory_order_relaxed);
        max_us.store(-1, std::memory_order_relaxed);
        histogram.Reset();
        hw_active.store(false, std::memory_order_relaxed);
        expected_hw.store(false, std::memory_order_relaxed);
        hw_fallback_observed.store(false, std::memory_order_relaxed);
        impl_kind.store(CodecImplKind::Unknown, std::memory_order_relaxed);
        reset_epoch.fetch_add(1, std::memory_order_acq_rel);
    }
};

// Fixed 32-slot lock-free ring mapping RTP timestamp -> steady_clock ns.
// Single-producer per codec wrapper instance (WebRTC serializes Encode/Decode).
struct RtpStartTimestampRing {
    static constexpr std::size_t kSlots = 32;
    struct Entry {
        std::atomic<std::uint32_t> rtp{0};
        std::atomic<std::int64_t> start_ns{0};
        std::atomic<bool> valid{false};
    };
    std::array<Entry, kSlots> entries{};
    std::atomic<std::uint32_t> write_cursor{0};

    void RecordStart(std::uint32_t rtp_ts, std::int64_t now_ns) noexcept {
        const auto idx = write_cursor.fetch_add(1, std::memory_order_acq_rel) % kSlots;
        entries[idx].valid.store(false, std::memory_order_release);
        entries[idx].rtp.store(rtp_ts, std::memory_order_relaxed);
        entries[idx].start_ns.store(now_ns, std::memory_order_relaxed);
        entries[idx].valid.store(true, std::memory_order_release);
    }

    // Non-destructive lookup used by simulcast encoders where one Encode(frame)
    // emits multiple OnEncodedImage callbacks (e.g., 180p + 360p + 720p) sharing
    // the same RTP timestamp before the ring naturally wraps around.
    std::int64_t PeekDurationUs(std::uint32_t rtp_ts, std::int64_t now_ns) const noexcept {
        const auto cursor = write_cursor.load(std::memory_order_acquire);
        for (std::size_t offset = 1; offset <= kSlots; ++offset) {
            const auto idx = static_cast<std::size_t>(
                (cursor - static_cast<std::uint32_t>(offset)) % kSlots);
            const auto& entry = entries[idx];
            if (!entry.valid.load(std::memory_order_acquire)) continue;
            if (entry.rtp.load(std::memory_order_relaxed) == rtp_ts) {
                const auto start_ns = entry.start_ns.load(std::memory_order_relaxed);
                if (!entry.valid.load(std::memory_order_acquire)) continue;
                if (entry.rtp.load(std::memory_order_relaxed) != rtp_ts) continue;
                if (start_ns > 0 && now_ns >= start_ns) {
                    return (now_ns - start_ns) / 1000;
                }
                return -1;
            }
        }
        return -1;
    }

    std::int64_t ConsumeDurationUs(std::uint32_t rtp_ts, std::int64_t now_ns) noexcept {
        const auto cursor = write_cursor.load(std::memory_order_acquire);
        for (std::size_t offset = 1; offset <= kSlots; ++offset) {
            const auto idx = static_cast<std::size_t>(
                (cursor - static_cast<std::uint32_t>(offset)) % kSlots);
            auto& entry = entries[idx];
            if (!entry.valid.load(std::memory_order_acquire)) continue;
            if (entry.rtp.load(std::memory_order_relaxed) == rtp_ts) {
                const auto start_ns = entry.start_ns.load(std::memory_order_relaxed);
                entry.valid.store(false, std::memory_order_release);
                if (start_ns > 0 && now_ns >= start_ns) {
                    return (now_ns - start_ns) / 1000;
                }
                return -1;
            }
        }
        return -1;
    }
};

struct CodecTimingProbe {
    CodecChannelProbe encode{};
    CodecChannelProbe decode{};
    std::atomic<std::int32_t> suppress_depth{0};

    struct ScopedSuppress final {
        CodecTimingProbe& probe;
        explicit ScopedSuppress(CodecTimingProbe& p) noexcept : probe(p) {
            probe.suppress_depth.fetch_add(1, std::memory_order_acq_rel);
        }
        ~ScopedSuppress() noexcept {
            probe.suppress_depth.fetch_sub(1, std::memory_order_acq_rel);
        }
        ScopedSuppress(const ScopedSuppress&) = delete;
        ScopedSuppress& operator=(const ScopedSuppress&) = delete;
    };

    bool suppressed() const noexcept {
        return suppress_depth.load(std::memory_order_acquire) > 0;
    }

    bool active() const noexcept {
        return PerfProbeControl::Global().enabled() && !suppressed();
    }

    CodecTimingSnapshot Snapshot() const noexcept {
        CodecTimingSnapshot s;
        s.encode = encode.Snapshot();
        s.decode = decode.Snapshot();
        s.valid = (s.encode.samples > 0 || s.decode.samples > 0 ||
                   s.encode.impl_kind != CodecImplKind::Unknown ||
                   s.decode.impl_kind != CodecImplKind::Unknown);
        return s;
    }

    void Reset() noexcept {
        encode.Reset();
        decode.Reset();
    }

    static CodecTimingProbe& Global() noexcept {
        static CodecTimingProbe instance;
        return instance;
    }
};

} // namespace livekit::telemetry
