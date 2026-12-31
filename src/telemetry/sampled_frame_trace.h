// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace livekit::telemetry::sampled {

// Numeric values 0..15 are frozen for offline report parsers (present_report.py).
enum class Point : std::uint8_t {
    Capture = 0,
    Ready = 1,
    Encode = 2,
    Encoded = 3,
    TrailerOut = 4,
    PacketOut = 5,
    PacketIn = 6,
    TrailerIn = 7,
    Decode = 8,
    Decoded = 9,
    Sink = 10,
    Draw = 11,
    Present = 12,
    Returned = 13,
    Submitted = 14,
    Source = 15,
    Drop = 16,
    PacketSpan = 17,
    DisplayConfirmed = 18,
    DisplayUnavailable = 19,
};

enum class DropReason : std::uint32_t {
    CaptureOverwritten = 1,
};

inline constexpr std::uint8_t kNoLayer = 0xFFu;

inline std::uint8_t PackLayer(std::optional<int> simulcast, std::optional<int> spatial) noexcept {
    const auto enc = [](std::optional<int> v) -> std::uint8_t {
        return (v && *v >= 0 && *v < 15) ? static_cast<std::uint8_t>(*v) : std::uint8_t{0x0Fu};
    };
    return static_cast<std::uint8_t>(enc(simulcast) | (enc(spatial) << 4));
}

struct Event {
    std::int64_t us = 0;
    std::uint32_t key = 0;
    std::uint32_t aux = 0;
    std::uint32_t stream = 0;
    std::uint16_t epoch = 0;
    Point point = Point::Capture;
    std::uint8_t layer = kNoLayer;
};
static_assert(sizeof(Event) == 24);

inline std::int64_t Now() noexcept {
    return std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Lazily allocated, reusable, bounded-memory MPSC ring recorder with lock-free
// sampled-frame filters and an RX packet-span scratch table.
class Recorder {
    class KeyRing64 {
        std::array<std::atomic<std::uint64_t>, 64> keys_{};
        std::atomic<std::uint64_t> valid_mask_{0};
        std::atomic<std::uint32_t> write_{0};

    public:
        void Insert(std::uint64_t key) noexcept {
            const auto idx = write_.fetch_add(1u, std::memory_order_relaxed) & 63u;
            keys_[idx].store(key, std::memory_order_release);
            valid_mask_.fetch_or(std::uint64_t{1} << idx, std::memory_order_release);
        }

        bool Contains(std::uint64_t key) const noexcept {
            std::uint64_t mask = valid_mask_.load(std::memory_order_acquire);
            while (mask) {
                const unsigned i = static_cast<unsigned>(std::countr_zero(mask));
                mask &= (mask - 1u);
                if (keys_[i].load(std::memory_order_acquire) == key) {
                    return true;
                }
            }
            return false;
        }
    };

    static constexpr std::uint64_t PackSsrcRtp(std::uint32_t ssrc, std::uint32_t rtp_ts) noexcept {
        return (std::uint64_t{ssrc} << 32) | std::uint64_t{rtp_ts};
    }

    struct RxSpan {
        static constexpr std::size_t kMaxInline = 8;
        std::int64_t base_us = 0;
        std::int64_t last_us = 0;
        std::uint32_t ssrc = 0;
        std::uint32_t rtp_ts = 0;
        std::int32_t delta_us[kMaxInline]{};
        std::uint16_t seqs[kMaxInline]{};
        std::uint16_t count = 0;
        std::uint16_t last_seq = 0;
        std::uint8_t valid = 0;
        std::uint8_t truncated = 0;
        std::uint16_t reserved = 0;
    };
    static_assert(sizeof(RxSpan) == 80);

    class RxSpanTable {
        static constexpr std::size_t kSlots = 128;
        static constexpr std::size_t kMask = kSlots - 1;
        std::mutex mutex_;
        std::array<RxSpan, kSlots> slots_{};
        struct Trailer {
            std::uint64_t key = 0;
            std::int64_t us = 0;
            std::uint32_t token = 0;
        };
        std::array<Trailer, 64> trailers_{};
        std::size_t next_trailer_ = 0;
        std::uint64_t evictions_ = 0;

        static std::size_t Index(std::uint32_t ssrc, std::uint32_t rtp_ts) noexcept {
            return static_cast<std::size_t>(
                ((std::uint64_t{ssrc} * 0x9E3779B1u) ^ std::uint64_t{rtp_ts}) & kMask);
        }

    public:
        void Record(std::uint32_t ssrc, std::uint32_t rtp_ts, std::uint16_t seq, std::int64_t us) noexcept {
            std::lock_guard<std::mutex> lock(mutex_);
            auto& s = slots_[Index(ssrc, rtp_ts)];
            if (!s.valid || s.ssrc != ssrc || s.rtp_ts != rtp_ts) {
                if (s.valid) {
                    ++evictions_;
                }
                s = RxSpan{};
                s.ssrc = ssrc;
                s.rtp_ts = rtp_ts;
                s.base_us = us;
                s.last_us = us;
                s.count = 1;
                s.last_seq = seq;
                s.valid = 1;
                s.seqs[0] = seq;
                s.delta_us[0] = 0;
                return;
            }
            const std::int64_t delta = us - s.base_us;
            if (!s.truncated && s.count < RxSpan::kMaxInline &&
                delta >= INT32_MIN && delta <= INT32_MAX) {
                s.seqs[s.count] = seq;
                s.delta_us[s.count] = static_cast<std::int32_t>(delta);
            } else {
                s.truncated = 1;
            }
            if (s.count < UINT16_MAX) {
                ++s.count;
            }
            if (us >= s.last_us) {
                s.last_us = us;
                s.last_seq = seq;
            }
        }

        // A timestamp can be reused across SSRCs. Two recent trailers on the same
        // stream with the same timestamp do not prove which token reached Decode.
        std::uint32_t DecodeToken(std::uint32_t ssrc, std::uint32_t rtp,
                                  std::int64_t now_us) noexcept {
            const auto key = PackSsrcRtp(ssrc, rtp);
            std::lock_guard<std::mutex> lock(mutex_);
            std::uint32_t token = 0;
            for (const auto& trailer : trailers_) {
                if (trailer.key != key || now_us < trailer.us || now_us - trailer.us >= 3'000'000) {
                    continue;
                }
                if (token != 0) return 0;
                token = trailer.token;
            }
            return token;
        }

        bool Consume(std::uint32_t ssrc, std::uint32_t rtp_ts, std::uint32_t token,
                     std::int64_t us, RxSpan& out) noexcept {
            std::lock_guard<std::mutex> lock(mutex_);
            trailers_[next_trailer_] = {PackSsrcRtp(ssrc, rtp_ts), us, token};
            next_trailer_ = (next_trailer_ + 1) % trailers_.size();
            auto& s = slots_[Index(ssrc, rtp_ts)];
            if (!s.valid || s.ssrc != ssrc || s.rtp_ts != rtp_ts) {
                return false;
            }
            out = s;
            s.valid = 0;
            return true;
        }
    };

    struct State {
        static constexpr std::size_t kCapacity = 8192;
        static constexpr std::size_t kMask = kCapacity - 1;
        static constexpr std::size_t kMaxTrackedRxSsrcs = 2;

        struct Slot {
            std::atomic<std::uint32_t> seq{0};
            std::uint32_t reserved{0};
            Event event{};
        };
        static_assert(sizeof(Slot) == 32);

        State() {
            for (std::size_t i = 0; i < kCapacity; ++i) {
                ring_[i].seq.store(static_cast<std::uint32_t>(i), std::memory_order_relaxed);
            }
        }

        std::array<Slot, kCapacity> ring_{};
        alignas(64) std::atomic<std::uint32_t> head{0};
        alignas(64) std::uint32_t tail{0};
        alignas(64) std::atomic<std::uint64_t> dropped{0};
        KeyRing64 send_capture_ms{};
        KeyRing64 enc_rtp_ts{};
        KeyRing64 tx_wire_rtp{};
        KeyRing64 rx_wire_rtp{};
        std::atomic<std::uint32_t> tracked_rx_count{0};
        std::array<std::atomic<std::uint32_t>, kMaxTrackedRxSsrcs> tracked_rx_ssrcs{};
        RxSpanTable rx_spans{};

        bool AllowsRxSsrc(std::uint32_t ssrc) const noexcept {
            const auto n = tracked_rx_count.load(std::memory_order_acquire);
            if (n == 0) {
                return true;
            }
            const auto limit = n < kMaxTrackedRxSsrcs ? n : kMaxTrackedRxSsrcs;
            for (std::size_t i = 0; i < limit; ++i) {
                if (tracked_rx_ssrcs[i].load(std::memory_order_relaxed) == ssrc) {
                    return true;
                }
            }
            return false;
        }

        bool TryPush(const Event& ev) noexcept {
            std::uint32_t pos = head.load(std::memory_order_relaxed);
            for (;;) {
                Slot& slot = ring_[pos & kMask];
                const std::uint32_t seq = slot.seq.load(std::memory_order_acquire);
                const auto diff = static_cast<std::int32_t>(seq - pos);
                if (diff == 0) {
                    if (head.compare_exchange_weak(
                            pos, pos + 1u, std::memory_order_relaxed, std::memory_order_relaxed)) {
                        slot.event = ev;
                        slot.seq.store(pos + 1u, std::memory_order_release);
                        return true;
                    }
                } else if (diff < 0) {
                    dropped.fetch_add(1u, std::memory_order_relaxed);
                    return false;
                } else {
                    pos = head.load(std::memory_order_relaxed);
                }
            }
        }

        std::size_t Drain(std::vector<Event>& out, std::size_t max_count = kCapacity) {
            std::size_t drained = 0;
            while (drained < max_count) {
                Slot& slot = ring_[tail & kMask];
                const std::uint32_t seq = slot.seq.load(std::memory_order_acquire);
                const auto diff = static_cast<std::int32_t>(seq - (tail + 1u));
                if (diff != 0) {
                    break;
                }
                out.push_back(slot.event);
                slot.seq.store(tail + static_cast<std::uint32_t>(kCapacity), std::memory_order_release);
                ++tail;
                ++drained;
            }
            return drained;
        }
    };
    static_assert(sizeof(State) <= 512 * 1024);

    static constexpr std::uint64_t kActiveBit = std::uint64_t{1} << 63;
    static constexpr std::uint64_t kPinMask = kActiveBit - 1;

    class Pin {
        Recorder* owner_ = nullptr;
        State* state_ = nullptr;
        std::uint16_t epoch_ = 0;

    public:
        explicit Pin(Recorder& recorder) noexcept {
            std::uint64_t cur = recorder.gate_.load(std::memory_order_acquire);
            while ((cur & kActiveBit) != 0) {
                if (recorder.gate_.compare_exchange_weak(
                        cur, cur + 1u, std::memory_order_acq_rel, std::memory_order_acquire)) {
                    owner_ = &recorder;
                    state_ = recorder.state_.get();
                    epoch_ = static_cast<std::uint16_t>(
                        recorder.epoch_.load(std::memory_order_relaxed));
                    return;
                }
            }
        }

        ~Pin() noexcept {
            if (owner_) {
                owner_->gate_.fetch_sub(1u, std::memory_order_release);
            }
        }

        Pin(const Pin&) = delete;
        Pin& operator=(const Pin&) = delete;

        explicit operator bool() const noexcept { return state_ != nullptr; }
        State* operator->() const noexcept { return state_; }
        std::uint16_t epoch() const noexcept { return epoch_; }
    };

    std::atomic<std::uint64_t> gate_{0};
    std::atomic<std::uint64_t> epoch_{0};
    std::atomic<std::uint64_t> last_dropped_{0};
    mutable std::mutex lifecycle_mutex_;
    std::unique_ptr<State> state_;

    static Event MakeEvent(Point point, std::uint32_t key, std::uint32_t aux,
                           std::uint32_t stream, std::int64_t us, std::uint16_t epoch,
                           std::uint8_t layer) noexcept {
        Event ev;
        ev.us = us ? us : Now();
        ev.key = key;
        ev.aux = aux;
        ev.stream = stream;
        ev.epoch = epoch;
        ev.point = point;
        ev.layer = layer;
        return ev;
    }

public:
    static constexpr std::size_t capacity = State::kCapacity;

    ~Recorder() { Stop(); }

    bool Start() {
        std::lock_guard<std::mutex> lock(lifecycle_mutex_);
        if (state_) {
            return false;
        }
        epoch_.fetch_add(1u, std::memory_order_acq_rel);
        last_dropped_.store(0, std::memory_order_release);
        state_ = std::make_unique<State>();
        gate_.store(kActiveBit, std::memory_order_release);
        return true;
    }

    bool Active() const noexcept {
        return (gate_.load(std::memory_order_acquire) & kActiveBit) != 0;
    }

    std::uint64_t Epoch() const noexcept {
        return epoch_.load(std::memory_order_acquire);
    }

    std::uint64_t Dropped() const noexcept {
        Pin pin(*const_cast<Recorder*>(this));
        if (pin) {
            return pin->dropped.load(std::memory_order_relaxed);
        }
        return last_dropped_.load(std::memory_order_acquire);
    }

    bool SetTrackedRxSsrcs(const std::uint32_t* ssrcs, std::size_t count) noexcept {
        std::lock_guard<std::mutex> lock(lifecycle_mutex_);
        if (!state_ || count > State::kMaxTrackedRxSsrcs || (count > 0 && !ssrcs)) {
            return false;
        }
        state_->tracked_rx_count.store(0, std::memory_order_release);
        for (std::size_t i = 0; i < count; ++i) {
            state_->tracked_rx_ssrcs[i].store(ssrcs[i], std::memory_order_relaxed);
        }
        state_->tracked_rx_count.store(static_cast<std::uint32_t>(count), std::memory_order_release);
        return true;
    }

    std::size_t Drain(std::vector<Event>& out, std::size_t max_count = capacity) {
        std::lock_guard<std::mutex> lock(lifecycle_mutex_);
        if (!state_) {
            return 0;
        }
        return state_->Drain(out, max_count);
    }

    bool Stop(std::vector<Event>* drained = nullptr, std::uint64_t* dropped_out = nullptr) {
        std::lock_guard<std::mutex> lock(lifecycle_mutex_);
        if (!state_) {
            return false;
        }
        gate_.fetch_and(kPinMask, std::memory_order_acq_rel);
        for (unsigned iter = 0; (gate_.load(std::memory_order_acquire) & kPinMask) != 0; ++iter) {
            if (iter < 64u) {
                std::this_thread::yield();
            } else {
                std::this_thread::sleep_for(std::chrono::microseconds(50));
            }
        }
        if (drained) {
            state_->Drain(*drained, capacity);
        }
        const auto dropped_count = state_->dropped.load(std::memory_order_relaxed);
        last_dropped_.store(dropped_count, std::memory_order_release);
        if (dropped_out) {
            *dropped_out = dropped_count;
        }
        state_.reset();
        return true;
    }

    // Only after media teardown. Fail closed on incomplete or over-budget runs.
    bool Finish(std::vector<Event>& result) {
        std::uint64_t dropped = 0;
        const bool was_active = Stop(&result, &dropped);
        if (!was_active || dropped > 0) {
            result.clear();
            return false;
        }
        return true;
    }

    void Write(Point point, std::uint32_t key, std::uint32_t aux = 0,
               std::uint32_t stream = 0, std::int64_t us = 0,
               std::uint8_t layer = kNoLayer) noexcept {
        Pin pin(*this);
        if (!pin) {
            return;
        }
        pin->TryPush(MakeEvent(point, key, aux, stream, us, pin.epoch(), layer));
    }

    // Check the full epoch after pinning. Stop cannot replace the recorder
    // between the check and the write. A full ring still counts as an attempt
    // against the sampling budget and is reported by Dropped().
    bool WriteCaptureIfCurrent(std::uint64_t epoch, std::uint32_t key,
                               std::int64_t arrival_us, bool overwritten = false) noexcept {
        Pin pin(*this);
        if (!pin || Epoch() != epoch) return false;
        const auto reason = overwritten ? static_cast<std::uint32_t>(DropReason::CaptureOverwritten) : 0u;
        pin->TryPush(MakeEvent(overwritten ? Point::Drop : Point::Capture, key, reason,
                               0, arrival_us, pin.epoch(), kNoLayer));
        return true;
    }

    void MarkSendReadyIfCurrent(std::uint64_t epoch, std::int64_t capture_ts_us,
                                std::uint32_t key) noexcept {
        Pin pin(*this);
        if (!pin || Epoch() != epoch) return;
        pin->send_capture_ms.Insert(static_cast<std::uint64_t>(capture_ts_us / 1000));
        pin->TryPush(MakeEvent(Point::Ready, key, 0, 0, 0, pin.epoch(), kNoLayer));
    }

    void MarkSendSampled(std::int64_t capture_ts_us) noexcept {
        Pin pin(*this);
        if (!pin) {
            return;
        }
        pin->send_capture_ms.Insert(static_cast<std::uint64_t>(capture_ts_us / 1000));
    }

    void OnEncodeInput(std::int64_t capture_ms, std::uint32_t rtp_ts) noexcept {
        Pin pin(*this);
        if (!pin || !pin->send_capture_ms.Contains(static_cast<std::uint64_t>(capture_ms))) {
            return;
        }
        pin->enc_rtp_ts.Insert(rtp_ts);
        pin->TryPush(MakeEvent(Point::Encode, rtp_ts, 0, 0, 0, pin.epoch(), kNoLayer));
    }

    bool IsEncSampledRtp(std::uint32_t rtp_ts) const noexcept {
        Pin pin(*const_cast<Recorder*>(this));
        return pin && pin->enc_rtp_ts.Contains(rtp_ts);
    }

    void OnTrailerOut(std::uint32_t ssrc, std::uint32_t rtp_ts, std::uint32_t token) noexcept {
        Pin pin(*this);
        if (!pin) {
            return;
        }
        pin->TryPush(MakeEvent(Point::TrailerOut, token, rtp_ts, ssrc, 0, pin.epoch(), kNoLayer));
        pin->tx_wire_rtp.Insert(PackSsrcRtp(ssrc, rtp_ts));
    }

    void OnPacketOut(std::uint32_t ssrc, std::uint32_t rtp_ts, std::uint16_t seq) noexcept {
        Pin pin(*this);
        if (!pin || !pin->tx_wire_rtp.Contains(PackSsrcRtp(ssrc, rtp_ts))) {
            return;
        }
        pin->TryPush(MakeEvent(Point::PacketOut, rtp_ts, seq, ssrc, 0, pin.epoch(), kNoLayer));
    }

    void OnPacketIn(std::uint32_t ssrc, std::uint32_t rtp_ts, std::uint16_t seq) noexcept {
        Pin pin(*this);
        if (!pin || !pin->AllowsRxSsrc(ssrc)) {
            return;
        }
        pin->rx_spans.Record(ssrc, rtp_ts, seq, Now());
    }

    void OnTrailerIn(std::uint32_t ssrc, std::uint32_t rtp_ts, std::uint32_t token) noexcept {
        Pin pin(*this);
        if (!pin) {
            return;
        }
        const auto trailer_us = Now();
        RxSpan span;
        if (pin->rx_spans.Consume(ssrc, rtp_ts, token, trailer_us, span)) {
            if (!span.truncated) {
                for (std::uint16_t i = 0; i < span.count; ++i) {
                    const auto pkt_us = span.base_us + static_cast<std::int64_t>(span.delta_us[i]);
                    pin->TryPush(MakeEvent(
                        Point::PacketIn, rtp_ts, span.seqs[i], ssrc, pkt_us, pin.epoch(), kNoLayer));
                }
            } else {
                pin->TryPush(MakeEvent(
                    Point::PacketIn, rtp_ts, span.seqs[0], ssrc, span.base_us, pin.epoch(), kNoLayer));
                pin->TryPush(MakeEvent(
                    Point::PacketSpan, rtp_ts, span.count, ssrc, span.last_us, pin.epoch(), kNoLayer));
            }
        }
        pin->TryPush(MakeEvent(
            Point::TrailerIn, token, rtp_ts, ssrc, trailer_us, pin.epoch(), kNoLayer));
        pin->rx_wire_rtp.Insert(rtp_ts);
    }

    // One history per decoder instance. Raw output callbacks can run on another
    // thread and carry only an RTP timestamp. Keep retired timestamps in the
    // short window so a late callback cannot consume a replacement's sample.
    class DecoderHistory {
        struct Input {
            std::uint64_t epoch = 0;
            std::uint32_t timestamp = 0;
            std::uint32_t ssrc = 0;
            std::uint32_t token = 0;
        };

        std::mutex mutex_;
        std::array<Input, 64> history_{};
        std::size_t head_ = 0;

        template<class PacketInfos>
        static std::uint32_t Source(const PacketInfos& packets, std::uint32_t timestamp) noexcept {
            if (packets.empty() || packets.size() > 4096) return 0;
            const auto ssrc = packets[0].ssrc();
            for (std::size_t i = 0; i < packets.size(); ++i) {
                if (packets[i].ssrc() != ssrc || packets[i].rtp_timestamp() != timestamp) {
                    return 0;
                }
            }
            return ssrc;
        }

    public:
        template<class PacketInfos>
        void OnDecodeInput(Recorder& owner, std::uint32_t timestamp, const PacketInfos& packets,
                           std::uint8_t layer = kNoLayer) noexcept {
            Pin pin(owner);
            if (!pin || !pin->rx_wire_rtp.Contains(timestamp)) return;
            const auto now = Now();
            const auto ssrc = Source(packets, timestamp);
            const auto token = ssrc ? pin->rx_spans.DecodeToken(ssrc, timestamp, now) : 0u;
            std::lock_guard<std::mutex> lock(mutex_);
            auto& entry = history_[head_];
            head_ = (head_ + 1) % history_.size();
            entry = {owner.Epoch(), timestamp, ssrc, token};
            if (token && !pin->TryPush(MakeEvent(
                    Point::Decode, timestamp, token, ssrc, now, pin.epoch(), layer))) {
                entry.token = 0;
            }
        }

        void OnDecodeOutput(Recorder& owner, std::uint32_t timestamp) noexcept {
            Pin pin(owner);
            if (!pin || !pin->rx_wire_rtp.Contains(timestamp)) return;
            std::lock_guard<std::mutex> lock(mutex_);
            Input* match = nullptr;
            for (auto& entry : history_) {
                if (entry.epoch == 0 || entry.timestamp != timestamp) continue;
                if (match) return;
                match = &entry;
            }
            if (!match || !match->token || match->epoch != owner.Epoch()) return;
            pin->TryPush(MakeEvent(Point::Decoded, timestamp, match->token, match->ssrc,
                                   0, pin.epoch(), kNoLayer));
            match->token = 0;
        }

        void Invalidate(std::optional<std::uint32_t> timestamp = std::nullopt) noexcept {
            std::lock_guard<std::mutex> lock(mutex_);
            for (auto& entry : history_) {
                if (!timestamp || entry.timestamp == *timestamp) entry.token = 0;
            }
        }
    };
};

inline Recorder recorder;

} // namespace livekit::telemetry::sampled
