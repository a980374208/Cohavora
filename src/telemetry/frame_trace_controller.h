// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "e2e_measurement.h"
#include "frame_trace_snapshot.h"
#include "presentation_feedback.h"
#include "sampled_frame_trace.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace livekit::telemetry {

inline constexpr std::uint32_t kFrameTraceWireVersion = 1;
inline constexpr std::size_t kMaxFrameTraceWireBytes = 1024;
inline constexpr std::size_t kMaxFrameTraceTargetTracks = 2;
inline constexpr std::size_t kMaxFrameTraceInFlight = 64;
inline constexpr std::size_t kMaxFrameTraceCompletedPerTrack = 64;
inline constexpr std::size_t kMaxFrameTracePendingClockPerPeer = 16;
inline constexpr std::size_t kMaxFrameTraceScratch = 128;
inline constexpr std::size_t kMaxFrameTracePendingPresent = 16;
inline constexpr std::size_t kMaxFrameTraceTxFramesPerPacket = 32;
inline constexpr std::int64_t kFrameTraceInFlightTimeoutUs = 3'000'000;
inline constexpr std::int64_t kFrameTracePresentationWaitUs = 250'000;
inline constexpr std::int64_t kFrameTracePendingPresentTtlUs = 1'000'000;
inline constexpr std::int64_t kFrameTraceTxPacketGraceUs = 250'000;
inline constexpr std::int64_t kFrameTraceTxBatchIntervalUs = 1'000'000;
inline constexpr std::int64_t kFrameTraceClockWarmupIntervalUs = 500'000;
inline constexpr std::int64_t kFrameTraceClockRetryIntervalUs = 1'000'000;
inline constexpr std::int64_t kFrameTraceClockSteadyIntervalUs = 5'000'000;
inline constexpr std::int64_t kFrameTraceCapDiscoveryIntervalUs = 500'000;
inline constexpr std::int64_t kFrameTraceCapDiscoveryWindowUs = 10'000'000;
inline constexpr std::int64_t kFrameTraceCapHeartbeatUs = 10'000'000;
inline constexpr std::int64_t kFrameTraceStripWarmupUs = 3'000'000;
inline constexpr std::uint32_t kFrameTraceStripMissThreshold = 5;
inline constexpr std::uint32_t kFrameTraceDefaultNormalIntervalMs = 1000;
inline constexpr std::uint32_t kFrameTraceDefaultDiagIntervalMs = 200;
inline constexpr std::uint32_t kFrameTraceMinIntervalMs = 200;
inline constexpr std::uint32_t kFrameTraceMaxIntervalMs = 10'000;
inline constexpr std::uint32_t kFrameTraceDefaultDiagDurationMs = 30'000;
inline constexpr std::uint32_t kFrameTraceMinDiagDurationMs = 1'000;
inline constexpr std::uint32_t kFrameTraceMaxDiagDurationMs = 30'000;
inline constexpr std::uint32_t kFrameTraceDefaultMaxBytesPerSec = 2048;
inline constexpr std::uint32_t kFrameTraceMinMaxBytesPerSec = 256;
inline constexpr std::uint32_t kFrameTraceMaxBytesPerSec = 2048;
inline constexpr std::int64_t kFrameTraceMaxDisplayAheadSkewUs = 50'000;

enum class FrameTraceMode : std::uint8_t {
    Off = 0,
    Normal = 1,
    Diagnostic = 2,
};

enum class FrameTraceTrailerGate : std::uint8_t {
    Disabled = 0,
    Open = 1,
    OpenSfuVerified = 2,
    BlockedNoLocalTrailer = 3,
    BlockedNoTrackFrameId = 4,
    BlockedNoCapablePeer = 5,
    BlockedMixedClient = 6,
};

inline const char* FrameTraceModeName(FrameTraceMode mode) noexcept {
    switch (mode) {
    case FrameTraceMode::Off: return "off";
    case FrameTraceMode::Normal: return "normal";
    case FrameTraceMode::Diagnostic: return "diagnostic";
    }
    return "off";
}

inline const char* FrameTraceTrailerGateName(FrameTraceTrailerGate gate) noexcept {
    switch (gate) {
    case FrameTraceTrailerGate::Disabled: return "disabled";
    case FrameTraceTrailerGate::Open: return "open";
    case FrameTraceTrailerGate::OpenSfuVerified: return "open_sfu_verified";
    case FrameTraceTrailerGate::BlockedNoLocalTrailer: return "blocked_no_local_trailer";
    case FrameTraceTrailerGate::BlockedNoTrackFrameId: return "blocked_no_track_frame_id";
    case FrameTraceTrailerGate::BlockedNoCapablePeer: return "blocked_no_capable_peer";
    case FrameTraceTrailerGate::BlockedMixedClient: return "blocked_mixed_client";
    }
    return "disabled";
}

inline const char* PresentationStatusName(PresentationStatus status) noexcept {
    switch (status) {
    case PresentationStatus::Pending: return "pending";
    case PresentationStatus::Confirmed: return "confirmed";
    case PresentationStatus::Superseded: return "superseded";
    case PresentationStatus::Disjoint: return "disjoint";
    case PresentationStatus::Occluded: return "occluded";
    case PresentationStatus::Timeout: return "timeout";
    case PresentationStatus::Unsupported: return "unsupported";
    case PresentationStatus::Reset: return "reset";
    }
    return "unsupported";
}

inline const char* PresentationSourceName(PresentationSource source) noexcept {
    switch (source) {
    case PresentationSource::None: return "none";
    case PresentationSource::DxgiGetFrameStatistics: return "dxgi_frame_statistics";
    case PresentationSource::WaylandPresentationTime: return "wayland_presentation_time";
    case PresentationSource::MetalPresentedTime: return "metal_presented_time";
    case PresentationSource::ExternalNative: return "external_native";
    }
    return "none";
}

inline const char* ClockCalibrationStateName(ClockCalibrationState state) noexcept {
    switch (state) {
    case ClockCalibrationState::WarmingUp: return "warming_up";
    case ClockCalibrationState::Valid: return "valid";
    case ClockCalibrationState::Uncertain: return "uncertain";
    case ClockCalibrationState::Stale: return "stale";
    case ClockCalibrationState::Invalid: return "invalid";
    }
    return "invalid";
}

inline bool IsValidFrameTraceTrackSid(std::string_view sid) noexcept {
    if (sid.empty() || sid.size() > 64) {
        return false;
    }
    for (unsigned char c : sid) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

/// Allocates a non-zero 8-bit track salt (1..255) for distinguishing local
/// published tracks in sampled frame_id tokens.
inline std::uint8_t AllocateFrameTraceSalt() noexcept {
    static std::atomic<std::uint32_t> next_salt{[]() noexcept -> std::uint32_t {
        std::uint64_t seed = static_cast<std::uint64_t>(
            std::chrono::steady_clock::now().time_since_epoch().count());
        int local_tag = 0;
        seed ^= reinterpret_cast<std::uintptr_t>(&local_tag) * 0x9E3779B97F4A7C15ULL;
        seed ^= reinterpret_cast<std::uintptr_t>(&AllocateFrameTraceSalt);
        try {
            std::random_device rd;
            seed ^= (static_cast<std::uint64_t>(rd()) << 32) ^ static_cast<std::uint64_t>(rd());
        } catch (...) {
        }
        return static_cast<std::uint32_t>((seed ^ (seed >> 32)) % 255u);
    }()};
    const auto v = next_salt.fetch_add(1u, std::memory_order_relaxed);
    return static_cast<std::uint8_t>((v % 255u) + 1u);
}

struct FrameTraceConfig {
    FrameTraceMode mode = FrameTraceMode::Off;
    std::uint32_t sample_interval_ms = 0;
    std::uint32_t diagnostic_duration_ms = 0;
    std::uint32_t max_bytes_per_sec = 0;
    bool sfu_trailer_strip_verified = false;
    std::vector<std::string> target_track_sids;

    [[nodiscard]] FrameTraceConfig Normalized() const {
        FrameTraceConfig out;
        out.mode = mode;
        out.sfu_trailer_strip_verified = sfu_trailer_strip_verified;
        if (mode == FrameTraceMode::Off) {
            return out;
        }
        const std::uint32_t default_interval = (mode == FrameTraceMode::Diagnostic)
            ? kFrameTraceDefaultDiagIntervalMs
            : kFrameTraceDefaultNormalIntervalMs;
        const std::uint32_t raw_interval = sample_interval_ms ? sample_interval_ms : default_interval;
        out.sample_interval_ms = (std::min)(
            kFrameTraceMaxIntervalMs, (std::max)(kFrameTraceMinIntervalMs, raw_interval));
        if (mode == FrameTraceMode::Diagnostic) {
            const std::uint32_t raw_dur =
                diagnostic_duration_ms ? diagnostic_duration_ms : kFrameTraceDefaultDiagDurationMs;
            out.diagnostic_duration_ms = (std::min)(
                kFrameTraceMaxDiagDurationMs, (std::max)(kFrameTraceMinDiagDurationMs, raw_dur));
        }
        const std::uint32_t raw_bps =
            max_bytes_per_sec ? max_bytes_per_sec : kFrameTraceDefaultMaxBytesPerSec;
        out.max_bytes_per_sec = (std::min)(
            kFrameTraceMaxBytesPerSec, (std::max)(kFrameTraceMinMaxBytesPerSec, raw_bps));
        const std::size_t max_targets =
            (mode == FrameTraceMode::Diagnostic) ? 1u : kMaxFrameTraceTargetTracks;
        for (const auto& sid : target_track_sids) {
            if (!IsValidFrameTraceTrackSid(sid)) {
                continue;
            }
            if (std::find(out.target_track_sids.begin(), out.target_track_sids.end(), sid) ==
                out.target_track_sids.end()) {
                out.target_track_sids.push_back(sid);
                if (out.target_track_sids.size() >= max_targets) {
                    break;
                }
            }
        }
        return out;
    }
};

struct FramePresentationReport {
    std::uint32_t frame_id = 0;
    PresentationStatus status = PresentationStatus::Unsupported;
    PresentationSource source = PresentationSource::None;
    std::uint32_t present_id = 0;
    std::uint32_t present_refresh_count = 0;
    std::uint32_t sync_refresh_count = 0;
    std::int64_t presented_at_steady_us = 0;
    std::string track_sid;
};

struct FrameTraceOutgoingPacket {
    std::vector<std::uint8_t> bytes;
    std::vector<std::string> destination_identities;
};

struct FrameTraceLocalTrackInfo {
    std::string track_sid;
    std::uint8_t salt = 0;
    bool has_frame_id_trailer = false;
    bool muted = false;
};

struct FrameTraceRemotePeerInfo {
    std::string participant_sid;
    std::string identity;
};

struct FrameTraceRemoteTrackInfo {
    std::string track_sid;
    std::string participant_sid;
    std::uint32_t binding_serial = 0;
    std::uint64_t on_frame_count = 0;
};

struct FrameTraceTopology {
    bool session_enable_packet_trailer = false;
    bool connected = false;
    std::uint64_t generation = 0;
    std::vector<FrameTraceLocalTrackInfo> local_tracks;
    std::vector<FrameTraceRemotePeerInfo> remote_peers;
    std::vector<FrameTraceRemoteTrackInfo> remote_tracks;
};

/// Coordinates shared ownership of a single sampled::Recorder across zero or more
/// Room sessions so non-tracing sessions keep the recorder stopped with zero heap allocations.
class SampledRecorderHub final {
public:
    using Callback = std::function<void(const std::vector<sampled::Event>&, std::uint64_t, bool)>;

    struct LeaseHandle {
        std::shared_ptr<void> token;
        std::uint64_t id = 0;
        std::uint64_t start_epoch = 0;
    };

    explicit SampledRecorderHub(sampled::Recorder& recorder) noexcept : recorder_(recorder) {}

    static SampledRecorderHub& Default() {
        static SampledRecorderHub hub(sampled::recorder);
        return hub;
    }

    LeaseHandle Acquire(Callback cb) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (subscribers_.empty() && !recorder_.Active()) {
            recorder_.Start();
        }
        const auto id = next_id_++;
        const auto start_epoch = recorder_.Epoch();
        subscribers_.emplace(id, Subscriber{std::move(cb), {}});
        std::weak_ptr<int> weak_alive = alive_;
        std::shared_ptr<void> token(
            reinterpret_cast<void*>(static_cast<std::uintptr_t>(id)),
            [this, weak_alive, id](void*) {
                if (!weak_alive.expired()) {
                    Release(id);
                }
            });
        return LeaseHandle{std::move(token), id, start_epoch};
    }

    void SetTrackedRxSsrcs(std::uint64_t id, const std::vector<std::uint32_t>& ssrcs) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = subscribers_.find(id);
        if (it == subscribers_.end()) {
            return;
        }
        it->second.ssrcs = ssrcs;
        ApplyMergedRxSsrcsLocked();
    }

    void DrainAndDispatch() {
        std::vector<sampled::Event> events;
        std::uint64_t dropped = 0;
        std::vector<Callback> callbacks;
        bool should_dispatch = false;
        bool shared_recorder = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (subscribers_.empty() || !recorder_.Active()) {
                return;
            }
            recorder_.Drain(events);
            dropped = recorder_.Dropped();
            should_dispatch = !events.empty() || dropped != last_dispatched_dropped_;
            if (should_dispatch) {
                last_dispatched_dropped_ = dropped;
                callbacks.reserve(subscribers_.size());
                for (const auto& [_, sub] : subscribers_) {
                    if (sub.cb) {
                        callbacks.push_back(sub.cb);
                    }
                }
                shared_recorder = callbacks.size() > 1;
            }
        }
        if (!should_dispatch) {
            return;
        }
        for (const auto& cb : callbacks) {
            cb(events, dropped, shared_recorder);
        }
    }

    std::size_t SubscriberCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return subscribers_.size();
    }

private:
    struct Subscriber {
        Callback cb;
        std::vector<std::uint32_t> ssrcs;
    };

    void Release(std::uint64_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        subscribers_.erase(id);
        if (subscribers_.empty()) {
            recorder_.Stop();
            last_dispatched_dropped_ = 0;
        } else {
            ApplyMergedRxSsrcsLocked();
        }
    }

    void ApplyMergedRxSsrcsLocked() {
        if (!recorder_.Active()) {
            return;
        }
        std::vector<std::uint32_t> merged;
        merged.reserve(2);
        for (const auto& [_, sub] : subscribers_) {
            if (sub.ssrcs.empty()) {
                recorder_.SetTrackedRxSsrcs(nullptr, 0);
                return;
            }
            for (const auto ssrc : sub.ssrcs) {
                if (ssrc == 0) {
                    continue;
                }
                if (std::find(merged.begin(), merged.end(), ssrc) == merged.end()) {
                    if (merged.size() >= 2u) {
                        recorder_.SetTrackedRxSsrcs(nullptr, 0);
                        return;
                    }
                    merged.push_back(ssrc);
                }
            }
        }
        if (merged.empty()) {
            recorder_.SetTrackedRxSsrcs(nullptr, 0);
        } else {
            recorder_.SetTrackedRxSsrcs(merged.data(), merged.size());
        }
    }

    sampled::Recorder& recorder_;
    mutable std::mutex mutex_;
    std::shared_ptr<int> alive_ = std::make_shared<int>(1);
    std::uint64_t next_id_ = 1;
    std::uint64_t last_dispatched_dropped_ = 0;
    std::unordered_map<std::uint64_t, Subscriber> subscribers_;
};

/// Pure, single-threaded, deterministic E2E frame trace state machine owned per Room.
/// External locking and explicit steady-clock timestamps keep simulation and Room orchestration identical.
class FrameTraceEngine final {
public:
    struct TickResult {
        std::vector<FrameTraceOutgoingPacket> outgoing;
        bool diagnostic_expired = false;
    };

    FrameTraceEngine() = default;

    FrameTraceMode mode() const noexcept { return config_.mode; }
    FrameTraceTrailerGate trailer_gate() const noexcept { return trailer_gate_; }
    const FrameTraceConfig& config() const noexcept { return config_; }

    void SetStartEpoch(std::uint64_t epoch) noexcept {
        start_epoch_ = epoch;
    }

    void Configure(const FrameTraceConfig& cfg, std::int64_t now_us, std::uint64_t start_epoch = 0) {
        if (cfg.mode == FrameTraceMode::Off) {
            config_ = FrameTraceConfig{};
            diagnostic_end_us_ = 0;
            start_epoch_ = 0;
            ResetSession(now_us);
            trailer_gate_ = FrameTraceTrailerGate::Disabled;
            return;
        }
        config_ = cfg.Normalized();
        if (start_epoch != 0) {
            start_epoch_ = start_epoch;
        }
        diagnostic_end_us_ = (config_.mode == FrameTraceMode::Diagnostic)
            ? (now_us + static_cast<std::int64_t>(config_.diagnostic_duration_ms) * 1000)
            : 0;
        if (in_flight_tx_.empty() && in_flight_rx_.empty()) {
            started_session_us_ = now_us;
        }
        last_cap_sent_us_ = 0;
        cap_discovery_until_us_ = now_us + kFrameTraceCapDiscoveryWindowUs;
        last_tx_flush_us_ = now_us;
        bucket_tokens_ = static_cast<double>(config_.max_bytes_per_sec);
        last_bucket_us_ = now_us;
        RecomputeSelectionAndGate();
    }

    void ResetSession(std::int64_t now_us) {
        in_flight_tx_.clear();
        in_flight_rx_.clear();
        tx_encode_scratch_.Clear();
        tx_encoded_scratch_.Clear();
        tx_pkt_scratch_.Clear();
        rx_pkt_scratch_.Clear();
        pending_present_.Clear();
        peers_.clear();
        local_salt_to_track_.clear();
        local_tracks_.clear();
        known_rx_bindings_.clear();
        active_tracks_.clear();
        tracked_rx_tracks_.clear();
        tracks_.clear();
        retained_tracks_.clear();
        tracks_total_ = 0;
        session_enable_packet_trailer_ = false;
        connected_ = false;
        wire_generation_ = 0;
        last_cap_sent_us_ = 0;
        cap_discovery_until_us_ = 0;
        last_tx_flush_us_ = now_us;
        started_session_us_ = now_us;
        last_bucket_us_ = now_us;
        bucket_tokens_ = (config_.mode == FrameTraceMode::Off)
            ? 0.0
            : static_cast<double>(config_.max_bytes_per_sec);
        counters_ = Counters{};
        RecomputeSelectionAndGate();
    }

    // Room may receive a valid batch or presentation before the first 250 ms topology tick.
    void SetConnection(bool connected, std::uint64_t generation, std::int64_t now_us) noexcept {
        const bool newly_connected = connected && !connected_;
        connected_ = connected;
        wire_generation_ = generation;
        if (newly_connected) {
            started_session_us_ = now_us;
            last_cap_sent_us_ = 0;
            cap_discovery_until_us_ = now_us + kFrameTraceCapDiscoveryWindowUs;
            last_tx_flush_us_ = now_us;
        }
    }

    void UpdateTopology(const FrameTraceTopology& topo, std::int64_t now_us) {
        session_enable_packet_trailer_ = topo.session_enable_packet_trailer;
        SetConnection(topo.connected, topo.generation, now_us);

        local_salt_to_track_.clear();
        local_tracks_.clear();
        for (const auto& lt : topo.local_tracks) {
            if (!IsValidFrameTraceTrackSid(lt.track_sid)) {
                continue;
            }
            if (lt.salt != 0) {
                local_salt_to_track_[lt.salt] = lt.track_sid;
            }
            local_tracks_[lt.track_sid] = lt;
        }

        std::unordered_set<std::string> present_peers;
        present_peers.reserve(topo.remote_peers.size());
        bool has_new_peer = false;
        for (const auto& rp : topo.remote_peers) {
            if (rp.participant_sid.empty()) {
                continue;
            }
            present_peers.insert(rp.participant_sid);
            auto [it, inserted] = peers_.try_emplace(rp.participant_sid);
            auto& state = it->second;
            state.participant_sid = rp.participant_sid;
            state.identity = rp.identity;
            if (inserted) {
                has_new_peer = true;
            }
        }
        if (has_new_peer) {
            cap_discovery_until_us_ = (std::max)(
                cap_discovery_until_us_, now_us + kFrameTraceCapDiscoveryWindowUs);
        }
        for (auto it = peers_.begin(); it != peers_.end();) {
            if (!present_peers.contains(it->first)) {
                it = peers_.erase(it);
            } else {
                ++it;
            }
        }

        std::erase_if(in_flight_tx_, [&](const auto& entry) {
            const auto salt = static_cast<std::uint8_t>(entry.first >> 24);
            const auto it = local_salt_to_track_.find(salt);
            return it == local_salt_to_track_.end() || it->second != entry.second.track_sid;
        });

        // Keep light topology entries for automatic selection. Only admitted tracks own samples.
        for (auto& [_, track] : active_tracks_) {
            track.present = false;
        }
        for (const auto& rt : topo.remote_tracks) {
            ObserveTrack(rt, now_us);
        }
        std::erase_if(active_tracks_, [](const auto& entry) { return !entry.second.present; });
        RecomputeSelectionAndGate();
    }

    std::int64_t AutoSampleIntervalUsForTrack(std::string_view track_sid) const noexcept {
        if (!connected_ || config_.mode == FrameTraceMode::Off) {
            return 0;
        }
        if (trailer_gate_ != FrameTraceTrailerGate::Open &&
            trailer_gate_ != FrameTraceTrailerGate::OpenSfuVerified) {
            return 0;
        }
        const auto it = local_tracks_.find(std::string(track_sid));
        if (it == local_tracks_.end() || it->second.muted || !it->second.has_frame_id_trailer ||
            it->second.salt == 0) {
            return 0;
        }
        if (config_.mode == FrameTraceMode::Diagnostic && !config_.target_track_sids.empty() &&
            config_.target_track_sids.front() != track_sid) {
            return 0;
        }
        return static_cast<std::int64_t>(config_.sample_interval_ms) * 1000;
    }

    std::vector<std::uint32_t> DesiredTrackedRxSsrcs() const {
        if (!connected_ || config_.mode == FrameTraceMode::Off || tracked_rx_tracks_.empty()) {
            return {};
        }
        std::vector<std::uint32_t> out;
        out.reserve(tracked_rx_tracks_.size());
        for (const auto& sid : tracked_rx_tracks_) {
            const auto it = tracks_.find(sid);
            if (it == tracks_.end() || it->second.ssrc == 0) {
                // Keep global capture unfiltered until every tracked track has learned its SSRC.
                return {};
            }
            if (std::find(out.begin(), out.end(), it->second.ssrc) == out.end()) {
                out.push_back(it->second.ssrc);
            }
        }
        return out;
    }

    void IngestEvents(const std::vector<sampled::Event>& events,
                      std::uint64_t recorder_dropped,
                      std::int64_t now_us,
                      bool filter_local_salt = false) {
        if (config_.mode == FrameTraceMode::Off) {
            return;
        }
        if (recorder_dropped > counters_.last_recorder_dropped) {
            counters_.recorder_dropped += (recorder_dropped - counters_.last_recorder_dropped);
        }
        counters_.last_recorder_dropped = recorder_dropped;

        for (const auto& ev : events) {
            if (!IsEpochCurrent(ev.epoch)) {
                continue;
            }
            switch (ev.point) {
            case sampled::Point::Capture: {
                const auto salt = static_cast<std::uint8_t>(ev.key >> 24);
                const auto track_it = local_salt_to_track_.find(salt);
                if (ev.key == 0 || track_it == local_salt_to_track_.end()) {
                    break;
                }
                if (auto* tx = EnsureTxFrame(ev.key, track_it->second, now_us)) {
                    tx->capture_us = ev.us;
                }
                break;
            }
            case sampled::Point::Ready: {
                if (auto it = in_flight_tx_.find(ev.key); it != in_flight_tx_.end()) {
                    it->second.ready_us = ev.us;
                }
                break;
            }
            case sampled::Point::Drop: {
                const auto salt = static_cast<std::uint8_t>(ev.key >> 24);
                const auto track_it = local_salt_to_track_.find(salt);
                if (ev.aux == static_cast<std::uint32_t>(sampled::DropReason::CaptureOverwritten) &&
                    track_it != local_salt_to_track_.end()) {
                    ++counters_.tx_dropped_capture_overwrite;
                    in_flight_tx_.erase(ev.key);
                }
                break;
            }
            case sampled::Point::Encode: {
                tx_encode_scratch_.Put(ev.key, TxEncodeEntry{ev.us, now_us}, now_us);
                break;
            }
            case sampled::Point::Encoded: {
                if (ev.stream == 0 && ev.aux != 0) {
                    tx_encoded_scratch_.Put(
                        ev.aux, TxEncodedEntry{ev.key, ev.us, ev.layer, now_us}, now_us);
                }
                break;
            }
            case sampled::Point::TrailerOut: {
                const auto salt = static_cast<std::uint8_t>(ev.key >> 24);
                const auto track_it = local_salt_to_track_.find(salt);
                if (ev.key == 0 || track_it == local_salt_to_track_.end()) {
                    break;
                }
                if (auto* tx = EnsureTxFrame(ev.key, track_it->second, now_us)) {
                    tx->wire_rtp = ev.aux;
                    tx->ssrc = ev.stream;
                    tx->trailer_out_us = ev.us;
                    tx->trailer_seen_at_us = now_us;
                }
                break;
            }
            case sampled::Point::PacketOut: {
                const auto key = PackSsrcRtp(ev.stream, ev.key);
                RecordPacketTiming(tx_pkt_scratch_, key, ev.us, 1, false, now_us);
                break;
            }
            case sampled::Point::PacketIn: {
                const auto key = PackSsrcRtp(ev.stream, ev.key);
                RecordPacketTiming(rx_pkt_scratch_, key, ev.us, 1, false, now_us);
                break;
            }
            case sampled::Point::PacketSpan: {
                const auto key = PackSsrcRtp(ev.stream, ev.key);
                RecordPacketTiming(rx_pkt_scratch_, key, ev.us, ev.aux, true, now_us);
                break;
            }
            case sampled::Point::TrailerIn: {
                const auto salt = static_cast<std::uint8_t>(ev.key >> 24);
                if (ev.key == 0 || (filter_local_salt && local_salt_to_track_.contains(salt))) {
                    break;
                }
                ++counters_.rx_trailers_seen;
                if (auto* rx = EnsureRxFrame(ev.key, now_us)) {
                    if (rx->trailer_in_us != 0) {
                        rx->decode_ambiguous = true;
                        break;
                    }
                    rx->inbound_rtp = ev.aux;
                    rx->rx_ssrc = ev.stream;
                    rx->trailer_in_us = ev.us;
                    rx->trailer_epoch = ev.epoch;
                }
                break;
            }
            case sampled::Point::Decode:
            case sampled::Point::Decoded: {
                // Transformer emits TrailerIn before decode. A detached, dropped or
                // unidentifiable frame cannot be reconstructed from an RTP timestamp.
                const auto it = in_flight_rx_.find(ev.aux);
                if (!ev.aux || !ev.stream || it == in_flight_rx_.end()) break;
                auto& rx = it->second;
                if (rx.trailer_epoch != ev.epoch || !rx.trailer_in_us ||
                    rx.rx_ssrc != ev.stream || rx.inbound_rtp != ev.key ||
                    ev.us < rx.trailer_in_us || rx.decode_ambiguous) break;
                if (ev.point == sampled::Point::Decode && !rx.decode_us) {
                    rx.decode_us = ev.us;
                    rx.rx_layer = ev.layer;
                } else if (ev.point == sampled::Point::Decoded && rx.decode_us &&
                           ev.us >= rx.decode_us && !rx.decoded_us) {
                    rx.decoded_us = ev.us;
                } else {
                    rx.decode_ambiguous = true;
                }
                break;
            }
            case sampled::Point::Sink: {
                const auto bind_it = known_rx_bindings_.find(ev.stream);
                if (ev.key == 0 || bind_it == known_rx_bindings_.end()) {
                    break;
                }
                if (auto* rx = EnsureRxFrame(ev.key, now_us)) {
                    if (!rx->track_sid.empty() && rx->track_sid != bind_it->second.track_sid) {
                        break;
                    }
                    if (rx->trailer_in_us && (rx->inbound_rtp != ev.aux || rx->trailer_epoch != ev.epoch)) {
                        rx->decode_ambiguous = true;
                    }
                    if (!rx->trailer_in_us && ev.aux != 0) {
                        rx->inbound_rtp = ev.aux;
                    }
                    rx->sink_us = ev.us;
                    rx->binding_serial = ev.stream;
                    rx->track_sid = bind_it->second.track_sid;
                    rx->participant_sid = bind_it->second.participant_sid;
                    auto& ts = tracks_.at(rx->track_sid);
                    if (rx->rx_ssrc != 0) {
                        ts.ssrc = rx->rx_ssrc;
                    }
                    ts.consecutive_missing_trailer = 0;
                    ts.trailer_stripped = false;
                    ++ts.rx_trailers_matched;
                }
                break;
            }
            case sampled::Point::Submitted: {
                if (auto it = in_flight_rx_.find(ev.key); it != in_flight_rx_.end()) {
                    const auto binding = known_rx_bindings_.find(ev.stream);
                    if (ev.stream == 0 || (binding != known_rx_bindings_.end() &&
                            (it->second.track_sid.empty() || binding->second.track_sid == it->second.track_sid))) {
                        if (it->second.submitted_us == 0) {
                            it->second.submitted_us = ev.us;
                        }
                    }
                }
                break;
            }
            case sampled::Point::DisplayConfirmed: {
                if (auto it = in_flight_rx_.find(ev.key); it != in_flight_rx_.end()) {
                    if (it->second.presentation_status == PresentationStatus::Pending) {
                        it->second.presentation_status = PresentationStatus::Confirmed;
                        it->second.presentation_source = PresentationSource::DxgiGetFrameStatistics;
                        it->second.present_id = ev.aux;
                        it->second.present_refresh_count = ev.stream;
                        it->second.has_display_timestamp = (ev.layer != 0 && ev.us > 0);
                        it->second.display_us = it->second.has_display_timestamp ? ev.us : 0;
                    }
                }
                break;
            }
            case sampled::Point::DisplayUnavailable: {
                if (auto it = in_flight_rx_.find(ev.key); it != in_flight_rx_.end()) {
                    if (it->second.presentation_status == PresentationStatus::Pending) {
                        it->second.presentation_status = (ev.aux <= static_cast<std::uint32_t>(PresentationStatus::Reset))
                            ? static_cast<PresentationStatus>(ev.aux)
                            : PresentationStatus::Unsupported;
                        it->second.presentation_source = PresentationSource::DxgiGetFrameStatistics;
                    }
                }
                break;
            }
            default:
                break;
            }
        }
    }

    using BindingLookup = std::function<std::optional<FrameTraceRemoteTrackInfo>(const std::string&)>;

    bool RecordExternalPresentation(const FramePresentationReport& report, std::int64_t now_us,
                                    const BindingLookup& lookup = {}) {
        if (config_.mode == FrameTraceMode::Off || !connected_ || report.frame_id == 0) {
            return false;
        }
        if (!report.track_sid.empty() && !AdmitTrack(report.track_sid, {}, now_us, lookup)) {
            return false;
        }
        if (auto it = in_flight_rx_.find(report.frame_id); it != in_flight_rx_.end() &&
                (report.track_sid.empty() || !it->second.track_sid.empty())) {
            if (!report.track_sid.empty() && report.track_sid != it->second.track_sid) {
                return false;
            }
            ApplyPresentationToRx(it->second, report);
            return true;
        }
        // Buffer briefly in case the host reports presentation before the 250 ms recorder drain.
        pending_present_.Put(report.frame_id, PendingPresentEntry{report, now_us}, now_us);
        return true;
    }

    std::optional<FrameTraceOutgoingPacket> OnIncomingMessage(
            const std::string& sender_sid,
            const std::string& sender_identity,
            std::string_view payload,
            std::int64_t now_us,
            const std::function<std::int64_t()>& clock_now = {},
            const BindingLookup& lookup = {}) {
        if (config_.mode == FrameTraceMode::Off || !connected_ || sender_sid.empty() ||
            payload.empty() || payload.size() > kMaxFrameTraceWireBytes) {
            return std::nullopt;
        }
        const auto doc = nlohmann::json::parse(payload.begin(), payload.end(), nullptr, false);
        if (!doc.is_object()) {
            return std::nullopt;
        }
        const auto v_it = doc.find("v");
        const auto k_it = doc.find("k");
        const auto seq_it = doc.find("seq");
        const auto gen_it = doc.find("gen");
        if (v_it == doc.end() || !v_it->is_number_unsigned() ||
            v_it->get<std::uint64_t>() != kFrameTraceWireVersion ||
            k_it == doc.end() || !k_it->is_string() ||
            seq_it == doc.end() || !seq_it->is_number_unsigned() ||
            gen_it == doc.end() || !gen_it->is_number_unsigned()) {
            return std::nullopt;
        }
        const auto kind = k_it->get<std::string>();
        const auto seq = seq_it->get<std::uint64_t>();
        const auto gen = gen_it->get<std::uint64_t>();
        if (seq == 0) {
            return std::nullopt;
        }

        // A late batch must not recreate a departed peer, advance its sequence or revive a track.
        std::string track_sid;
        if (kind == "tx") {
            track_sid = frame_trace::ReadStringField(doc, "t");
            if (!AdmitTrack(track_sid, sender_sid, now_us, lookup)) {
                return std::nullopt;
            }
        }
        auto& peer = peers_[sender_sid];
        if (peer.participant_sid.empty()) {
            peer.participant_sid = sender_sid;
        }
        if (!sender_identity.empty()) {
            peer.identity = sender_identity;
        }
        if (peer.wire_gen_initialized && peer.wire_gen != gen) {
            peer.last_cap_seq = 0;
            peer.last_tx_seq = 0;
            peer.pending_clocks.clear();
            peer.calibrator.Reset();
            peer.last_clock_req_us = 0;
        }
        peer.wire_gen_initialized = true;
        peer.wire_gen = gen;

        if (kind == "cap") {
            if (seq <= peer.last_cap_seq) {
                return std::nullopt;
            }
            const auto ft_it = doc.find("ft");
            const auto rx_it = doc.find("rx");
            const auto clk_it = doc.find("clk");
            const auto pres_it = doc.find("pres");
            if (ft_it == doc.end() || !ft_it->is_boolean() ||
                rx_it == doc.end() || !rx_it->is_boolean() ||
                clk_it == doc.end() || !clk_it->is_boolean() ||
                pres_it == doc.end() || !pres_it->is_boolean()) {
                return std::nullopt;
            }
            const bool was_cap_seen = peer.cap_seen;
            peer.last_cap_seq = seq;
            peer.cap_seen = true;
            peer.cap = PeerCap{
                ft_it->get<bool>(), rx_it->get<bool>(),
                clk_it->get<bool>(), pres_it->get<bool>()};
            if (!was_cap_seen) {
                // Promptly announce our own capabilities on the next tick in case our earlier
                // lossy broadcast fired before this peer joined or opened its DataChannel.
                last_cap_sent_us_ = 0;
            }
            RecomputeSelectionAndGate();
            return std::nullopt;
        }

        if (kind == "cq") {
            const auto t0_it = doc.find("t0");
            if (t0_it == doc.end() || !t0_it->is_number_integer()) {
                return std::nullopt;
            }
            const auto t0 = t0_it->get<std::int64_t>();
            if (t0 <= 0) {
                return std::nullopt;
            }
            const std::int64_t t1 = now_us;
            const std::int64_t t2 = clock_now ? (std::max)(now_us, clock_now()) : now_us;
            nlohmann::json resp = {
                {"v", kFrameTraceWireVersion},
                {"k", "cr"},
                {"seq", seq},
                {"gen", wire_generation_},
                {"t0", t0},
                {"t1", t1},
                {"t2", t2},
            };
            RefillTokenBucket(t2);
            std::vector<std::string> dest;
            if (!peer.identity.empty()) {
                dest.push_back(peer.identity);
            }
            return ChargeOutgoingPacket(resp.dump(), std::move(dest));
        }

        if (kind == "cr") {
            const auto t0_it = doc.find("t0");
            const auto t1_it = doc.find("t1");
            const auto t2_it = doc.find("t2");
            if (t0_it == doc.end() || !t0_it->is_number_integer() ||
                t1_it == doc.end() || !t1_it->is_number_integer() ||
                t2_it == doc.end() || !t2_it->is_number_integer()) {
                return std::nullopt;
            }
            const auto t0 = t0_it->get<std::int64_t>();
            const auto t1 = t1_it->get<std::int64_t>();
            const auto t2 = t2_it->get<std::int64_t>();
            const auto pending_it = peer.pending_clocks.find(seq);
            if (pending_it == peer.pending_clocks.end() || pending_it->second.t0_us != t0) {
                return std::nullopt;
            }
            peer.pending_clocks.erase(pending_it);
            if (t0 <= 0 || t1 <= 0 || t2 < t1 || now_us < t0) {
                return std::nullopt;
            }
            (void)peer.calibrator.AddExchange(ClockExchange{seq, t0, t1, t2, now_us});
            return std::nullopt;
        }

        if (kind == "tx") {
            if (seq <= peer.last_tx_seq) {
                return std::nullopt;
            }
            const auto frames_it = doc.find("f");
            if (frames_it == doc.end() || !frames_it->is_array() ||
                frames_it->size() > kMaxFrameTraceTxFramesPerPacket) {
                return std::nullopt;
            }
            peer.last_tx_seq = seq;
            for (const auto& item : *frames_it) {
                if (!item.is_array() || item.size() != 9) {
                    continue;
                }
                bool valid_nums = true;
                for (std::size_t idx = 0; idx < 9; ++idx) {
                    if (!item[idx].is_number_integer()) {
                        valid_nums = false;
                        break;
                    }
                }
                if (!valid_nums) {
                    continue;
                }
                const auto tok_raw = item[0].get<std::int64_t>();
                if (tok_raw <= 0 || tok_raw > 0xFFFFFFFFLL) {
                    continue;
                }
                const auto token = static_cast<std::uint32_t>(tok_raw);
                const bool tracked_track = tracked_rx_tracks_.empty() ||
                    std::find(tracked_rx_tracks_.begin(), tracked_rx_tracks_.end(), track_sid) !=
                        tracked_rx_tracks_.end();
                if (!tracked_track && !in_flight_rx_.contains(token)) {
                    continue;
                }
                auto* rx = EnsureRxFrame(token, now_us);
                if (!rx) {
                    continue;
                }
                if (!rx->track_sid.empty() && rx->track_sid != track_sid) {
                    continue;
                }
                rx->has_tx = true;
                rx->participant_sid = sender_sid;
                rx->track_sid = track_sid;
                rx->tx_capture_us = item[1].get<std::int64_t>();
                rx->tx_ready_us = item[2].get<std::int64_t>();
                rx->tx_encode_us = item[3].get<std::int64_t>();
                rx->tx_encoded_us = item[4].get<std::int64_t>();
                rx->tx_trailer_out_us = item[5].get<std::int64_t>();
                rx->tx_first_pkt_us = item[6].get<std::int64_t>();
                const auto lay_raw = item[7].get<std::int64_t>();
                rx->tx_layer = (lay_raw >= 0 && lay_raw <= 255)
                    ? static_cast<std::uint8_t>(lay_raw)
                    : sampled::kNoLayer;
                const auto npkt_raw = item[8].get<std::int64_t>();
                rx->tx_pkt_count = npkt_raw >= 0 ? static_cast<std::uint32_t>(npkt_raw) : 0;
            }
            return std::nullopt;
        }

        return std::nullopt;
    }

    void OnParticipantDisconnected(const std::string& participant_sid) {
        peers_.erase(participant_sid);
        std::erase_if(active_tracks_, [&](const auto& entry) {
            return entry.second.participant_sid == participant_sid;
        });
        RecomputeSelectionAndGate();
    }

    TickResult Tick(std::int64_t now_us) {
        TickResult result;
        if (config_.mode == FrameTraceMode::Off) {
            return result;
        }
        if (config_.mode == FrameTraceMode::Diagnostic && diagnostic_end_us_ > 0 &&
            now_us >= diagnostic_end_us_) {
            Configure(FrameTraceConfig{}, now_us);
            result.diagnostic_expired = true;
            return result;
        }

        RefillTokenBucket(now_us);
        PruneExpiredScratches(now_us);

        if (connected_) {
            const bool has_unseen_peer = std::any_of(
                peers_.begin(), peers_.end(),
                [](const auto& entry) { return !entry.second.cap_seen; });
            const std::int64_t cap_interval_us =
                (has_unseen_peer && now_us < cap_discovery_until_us_)
                    ? kFrameTraceCapDiscoveryIntervalUs
                    : kFrameTraceCapHeartbeatUs;
            if (last_cap_sent_us_ == 0 || now_us - last_cap_sent_us_ >= cap_interval_us) {
                nlohmann::json cap = {
                    {"v", kFrameTraceWireVersion},
                    {"k", "cap"},
                    {"seq", ++tx_cap_seq_},
                    {"gen", wire_generation_},
                    {"ft", true},
                    {"rx", true},
                    {"clk", true},
                    {"pres", true},
                };
                if (auto pkt = ChargeOutgoingPacket(cap.dump(), {})) {
                    result.outgoing.push_back(std::move(*pkt));
                    last_cap_sent_us_ = now_us;
                }
            }

            // Drive per-peer clock calibration only for peers owning tracked remote tracks.
            std::unordered_set<std::string> tracked_owners;
            for (const auto& track_sid : tracked_rx_tracks_) {
                if (const auto it = active_tracks_.find(track_sid); it != active_tracks_.end()) {
                    tracked_owners.insert(it->second.participant_sid);
                }
            }
            for (const auto& peer_sid : tracked_owners) {
                auto peer_it = peers_.find(peer_sid);
                if (peer_it == peers_.end()) {
                    continue;
                }
                auto& peer = peer_it->second;
                if (!peer.cap.clk) {
                    continue;
                }
                const auto mapping = peer.calibrator.Evaluate(now_us);
                std::int64_t interval = kFrameTraceClockSteadyIntervalUs;
                if (mapping.accepted_samples < 3u) {
                    interval = kFrameTraceClockWarmupIntervalUs;
                } else if (mapping.state != ClockCalibrationState::Valid) {
                    interval = kFrameTraceClockRetryIntervalUs;
                }
                if ((peer.last_clock_req_us == 0 || now_us - peer.last_clock_req_us >= interval) &&
                    peer.pending_clocks.size() < kMaxFrameTracePendingClockPerPeer) {
                    const auto seq = ++tx_clock_seq_;
                    nlohmann::json req = {
                        {"v", kFrameTraceWireVersion},
                        {"k", "cq"},
                        {"seq", seq},
                        {"gen", wire_generation_},
                        {"t0", now_us},
                    };
                    std::vector<std::string> dest;
                    if (!peer.identity.empty()) {
                        dest.push_back(peer.identity);
                    }
                    if (auto pkt = ChargeOutgoingPacket(req.dump(), std::move(dest))) {
                        peer.pending_clocks.emplace(seq, PendingClockReq{now_us, now_us});
                        peer.last_clock_req_us = now_us;
                        result.outgoing.push_back(std::move(*pkt));
                    }
                }
            }

            if (now_us - last_tx_flush_us_ >= kFrameTraceTxBatchIntervalUs) {
                last_tx_flush_us_ = now_us;
                FlushReadyTxFrames(now_us, result.outgoing);
            }
        }

        ExpireStaleTxFrames(now_us);
        AttachRxScratches(now_us);
        FinalizeAndExpireRxFrames(now_us);
        return result;
    }

    std::string SnapshotJson(std::int64_t now_us) const {
        nlohmann::json out;
        out["version"] = kFrameTraceWireVersion;
        out["mode"] = FrameTraceModeName(config_.mode);
        std::int64_t diag_remaining_ms = 0;
        if (config_.mode == FrameTraceMode::Diagnostic && diagnostic_end_us_ > now_us) {
            diag_remaining_ms = (diagnostic_end_us_ - now_us + 999) / 1000;
        }
        out["diagnosticRemainingMs"] = diag_remaining_ms;
        out["trailerGate"] = FrameTraceTrailerGateName(trailer_gate_);
        out["counters"] = {
            {"txSentBatches", counters_.tx_sent_batches},
            {"txSentFrames", counters_.tx_sent_frames},
            {"txDroppedCaptureOverwrite", counters_.tx_dropped_capture_overwrite},
            {"txDroppedCapacity", counters_.tx_dropped_capacity},
            {"txBudgetDropped", counters_.tx_budget_dropped},
            {"rxTrailersSeen", counters_.rx_trailers_seen},
            {"rxMatched", counters_.rx_matched},
            {"rxMissingTrailer", counters_.rx_missing_trailer},
            {"rxMissingTx", counters_.rx_missing_tx},
            {"rxExpired", counters_.rx_expired},
            {"recorderDropped", counters_.recorder_dropped},
        };

        nlohmann::json peers_json = nlohmann::json::object();
        std::vector<const PeerState*> peers;
        for (const auto& [sid, peer] : peers_) {
            if (frame_trace::IsSafeOpaqueSid(sid)) {
                peers.push_back(&peer);
            }
        }
        const auto peer_count = (std::min)(frame_trace::kMaxPeers, peers.size());
        std::unordered_set<std::string> preferred_peers;
        for (const auto& sid : retained_tracks_) {
            preferred_peers.insert(tracks_.at(sid).participant_sid);
        }
        std::partial_sort(peers.begin(), peers.begin() + peer_count, peers.end(),
            [&](const PeerState* a, const PeerState* b) {
                const bool ap = preferred_peers.contains(a->participant_sid);
                const bool bp = preferred_peers.contains(b->participant_sid);
                return ap != bp ? ap : a->participant_sid < b->participant_sid;
            });
        out["peersTotal"] = peers_.size();
        out["peersOmitted"] = peers_.size() - peer_count;
        for (std::size_t i = 0; i < peer_count; ++i) {
            const auto& peer = *peers[i];
            const auto& sid = peer.participant_sid;
            const auto mapping = peer.calibrator.Evaluate(now_us);
            peers_json[sid] = {
                {"capKnown", peer.cap_seen},
                {"ft", peer.cap.ft},
                {"rx", peer.cap.rx},
                {"clk", peer.cap.clk},
                {"pres", peer.cap.pres},
                {"clockState", ClockCalibrationStateName(mapping.state)},
                {"clockUncertaintyUs", mapping.uncertainty_us},
                {"acceptedClockSamples", mapping.accepted_samples},
            };
        }
        out["peers"] = std::move(peers_json);

        nlohmann::json tracks_json = nlohmann::json::object();
        for (const auto& sid : retained_tracks_) {
            const auto& ts = tracks_.at(sid);
            const bool is_tracked =
                std::find(tracked_rx_tracks_.begin(), tracked_rx_tracks_.end(), sid) !=
                tracked_rx_tracks_.end();
            nlohmann::json pres_counts = nlohmann::json::object();
            for (std::size_t s = 0; s < ts.presentation_counts.size(); ++s) {
                pres_counts[PresentationStatusName(static_cast<PresentationStatus>(s))] =
                    ts.presentation_counts[s];
            }
            nlohmann::json stages = nlohmann::json::object();
            for (const auto& spec : StageSpecs()) {
                stages[spec.name] = SummarizeStage(ts.completed, spec.kind, spec.getter);
            }
            nlohmann::json latest = nullptr;
            if (!ts.completed.empty()) {
                const auto& f = ts.completed.back();
                latest = {
                    {"frameId", f.token},
                    {"clockState", ClockCalibrationStateName(f.clock_state)},
                    {"clockUncertaintyUs", f.clock_uncertainty_us},
                    {"e2eUncertaintyUs", f.e2e_uncertainty_us},
                    {"networkUncertaintyUs", f.network_uncertainty_us},
                    {"presentationStatus", PresentationStatusName(f.presentation_status)},
                    {"presentationSource", PresentationSourceName(f.presentation_source)},
                    {"presentId", f.present_id},
                    {"rxPkts", f.rx_pkt_count},
                    {"txPkts", f.tx_pkt_count},
                    {"e2eCaptureToSubmitUs", OptionalIntJson(f.e2e_capture_to_submit_us)},
                    {"e2eCaptureToDisplayUs", OptionalIntJson(f.e2e_capture_to_display_us)},
                    {"submitToDisplayUs", OptionalIntJson(f.submit_to_display_us)},
                    {"networkOneWayUs", OptionalIntJson(f.network_one_way_us)},
                };
            }
            tracks_json[sid] = {
                {"participantSid", frame_trace::IsSafeOpaqueSid(ts.participant_sid) ? ts.participant_sid : ""},
                {"active", ts.active},
                {"tracked", is_tracked},
                {"trailerStripped", ts.trailer_stripped},
                {"rxTrailersMatched", ts.rx_trailers_matched},
                {"completedCount", ts.completed.size()},
                {"presentationCounts", std::move(pres_counts)},
                {"stages", std::move(stages)},
                {"latestFrame", std::move(latest)},
            };
        }
        out["tracks"] = std::move(tracks_json);
        out["unavailableStages"] = {
            "camera_sensor",
            "nic_egress_pacer",
            "sfu_split",
            "jitter_buffer_exclusive",
            "gpu_execution",
            "display_photons",
        };
        out["tracksTotal"] = tracks_total_;
        return frame_trace::SerializeBoundedSnapshot(out, retained_tracks_);
    }

private:
    template <class Key, class Value, std::size_t Capacity>
    class BoundedFifoMap {
    public:
        void Put(const Key& key, Value value, std::int64_t now_us) {
            if (auto it = entries_.find(key); it != entries_.end()) {
                it->second = std::move(value);
                return;
            }
            while (entries_.size() >= Capacity && !order_.empty()) {
                entries_.erase(order_.front());
                order_.pop_front();
            }
            order_.push_back(key);
            entries_.emplace(key, std::move(value));
            (void)now_us;
        }

        Value* Find(const Key& key) noexcept {
            auto it = entries_.find(key);
            return it == entries_.end() ? nullptr : &it->second;
        }

        const Value* Find(const Key& key) const noexcept {
            auto it = entries_.find(key);
            return it == entries_.end() ? nullptr : &it->second;
        }

        void PruneOlderThan(std::int64_t now_us, std::int64_t ttl_us) {
            EraseIf([&](const Value& value) { return now_us - value.seen_at_us >= ttl_us; });
        }

        template<class Predicate>
        void EraseIf(Predicate remove) {
            for (auto it = order_.begin(); it != order_.end();) {
                const auto map_it = entries_.find(*it);
                if (map_it == entries_.end()) {
                    it = order_.erase(it);
                } else if (remove(map_it->second)) {
                    entries_.erase(map_it);
                    it = order_.erase(it);
                } else {
                    ++it;
                }
            }
        }

        void Clear() {
            entries_.clear();
            order_.clear();
        }

    private:
        std::unordered_map<Key, Value> entries_;
        std::deque<Key> order_;
    };

    struct TxEncodeEntry {
        std::int64_t us = 0;
        std::int64_t seen_at_us = 0;
    };

    struct TxEncodedEntry {
        std::uint32_t enc_ts = 0;
        std::int64_t us = 0;
        std::uint8_t layer = sampled::kNoLayer;
        std::int64_t seen_at_us = 0;
    };

    struct PacketTimingEntry {
        std::int64_t first_us = 0;
        std::int64_t last_us = 0;
        std::uint32_t count = 0;
        bool truncated = false;
        std::int64_t seen_at_us = 0;
    };

    struct PendingPresentEntry {
        FramePresentationReport report;
        std::int64_t seen_at_us = 0;
    };

    struct InFlightTxFrame {
        std::uint32_t token = 0;
        std::string track_sid;
        std::int64_t created_us = 0;
        std::int64_t capture_us = 0;
        std::int64_t ready_us = 0;
        std::int64_t encode_us = 0;
        std::int64_t encoded_us = 0;
        std::int64_t trailer_out_us = 0;
        std::int64_t trailer_seen_at_us = 0;
        std::int64_t first_pkt_out_us = 0;
        std::uint32_t pkt_out_count = 0;
        std::uint32_t wire_rtp = 0;
        std::uint32_t ssrc = 0;
        std::uint8_t layer = sampled::kNoLayer;
    };

    struct InFlightRxFrame {
        std::uint32_t token = 0;
        std::int64_t created_us = 0;
        bool has_tx = false;
        std::string participant_sid;
        std::string track_sid;
        std::uint32_t binding_serial = 0;
        std::int64_t tx_capture_us = 0;
        std::int64_t tx_ready_us = 0;
        std::int64_t tx_encode_us = 0;
        std::int64_t tx_encoded_us = 0;
        std::int64_t tx_trailer_out_us = 0;
        std::int64_t tx_first_pkt_us = 0;
        std::uint8_t tx_layer = sampled::kNoLayer;
        std::uint32_t tx_pkt_count = 0;

        std::uint32_t inbound_rtp = 0;
        std::uint32_t rx_ssrc = 0;
        std::int64_t first_pkt_in_us = 0;
        std::int64_t last_pkt_in_us = 0;
        std::uint32_t rx_pkt_count = 0;
        std::int64_t trailer_in_us = 0;
        std::uint16_t trailer_epoch = 0;
        bool decode_ambiguous = false;
        std::int64_t decode_us = 0;
        std::int64_t decoded_us = 0;
        std::uint8_t rx_layer = sampled::kNoLayer;
        std::int64_t sink_us = 0;
        std::int64_t submitted_us = 0;

        PresentationStatus presentation_status = PresentationStatus::Pending;
        PresentationSource presentation_source = PresentationSource::None;
        std::uint32_t present_id = 0;
        std::uint32_t present_refresh_count = 0;
        std::uint32_t sync_refresh_count = 0;
        bool has_display_timestamp = false;
        std::int64_t display_us = 0;
    };

    struct CompletedFrameSample {
        std::uint32_t token = 0;
        ClockCalibrationState clock_state = ClockCalibrationState::WarmingUp;
        std::int64_t clock_uncertainty_us = 0;
        std::int64_t network_uncertainty_us = 0;
        std::int64_t e2e_uncertainty_us = 0;
        PresentationStatus presentation_status = PresentationStatus::Unsupported;
        PresentationSource presentation_source = PresentationSource::None;
        std::uint32_t present_id = 0;
        std::uint32_t tx_pkt_count = 0;
        std::uint32_t rx_pkt_count = 0;

        std::optional<std::int64_t> rtc_preprocess_us;
        std::optional<std::int64_t> encoder_wait_us;
        std::optional<std::int64_t> encode_us;
        std::optional<std::int64_t> encode_to_trailer_us;
        std::optional<std::int64_t> trailer_to_first_rtp_us;
        std::optional<std::int64_t> network_one_way_us;
        std::optional<std::int64_t> rx_span_us;
        std::optional<std::int64_t> last_rtp_to_trailer_us;
        std::optional<std::int64_t> trailer_to_decode_us;
        std::optional<std::int64_t> decode_us;
        std::optional<std::int64_t> decode_delivery_us;
        std::optional<std::int64_t> render_queue_us;
        std::optional<std::int64_t> rx_trailer_to_submit_us;
        std::optional<std::int64_t> e2e_capture_to_submit_us;
        std::optional<std::int64_t> submit_to_display_us;
        std::optional<std::int64_t> e2e_capture_to_display_us;
    };

    struct PeerCap {
        bool ft = false;
        bool rx = false;
        bool clk = false;
        bool pres = false;
    };

    struct PendingClockReq {
        std::int64_t t0_us = 0;
        std::int64_t sent_at_us = 0;
    };

    struct PeerState {
        std::string participant_sid;
        std::string identity;
        bool wire_gen_initialized = false;
        std::uint64_t wire_gen = 0;
        bool cap_seen = false;
        PeerCap cap;
        std::uint64_t last_cap_seq = 0;
        std::uint64_t last_tx_seq = 0;
        std::int64_t last_clock_req_us = 0;
        std::unordered_map<std::uint64_t, PendingClockReq> pending_clocks;
        ClockCalibrator calibrator{[] {
            ClockCalibrationPolicy p;
            p.maximum_samples = 8;
            p.minimum_samples = 3;
            p.maximum_uncertainty_us = 15'000;
            return p;
        }()};
    };

    struct BindingTarget {
        std::string track_sid;
        std::string participant_sid;
    };

    struct ActiveTrack {
        std::string participant_sid;
        std::uint32_t binding_serial = 0;
        std::int64_t last_activity_us = 0;
        std::uint64_t on_frame_count = 0;
        bool frames_after_warmup = false;
        bool present = false;
    };

    struct TrackRuntimeState {
        std::string participant_sid;
        std::uint32_t binding_serial = 0;
        std::int64_t last_activity_us = 0;
        std::uint32_t ssrc = 0;
        bool active = false;
        std::uint64_t rx_trailers_matched = 0;
        std::uint32_t consecutive_missing_trailer = 0;
        bool trailer_stripped = false;
        std::array<std::uint64_t, 8> presentation_counts{};
        std::deque<CompletedFrameSample> completed;
    };

    struct Counters {
        std::uint64_t tx_sent_batches = 0;
        std::uint64_t tx_sent_frames = 0;
        std::uint64_t tx_dropped_capture_overwrite = 0;
        std::uint64_t tx_dropped_capacity = 0;
        std::uint64_t tx_budget_dropped = 0;
        std::uint64_t rx_trailers_seen = 0;
        std::uint64_t rx_matched = 0;
        std::uint64_t rx_missing_trailer = 0;
        std::uint64_t rx_missing_tx = 0;
        std::uint64_t rx_expired = 0;
        std::uint64_t recorder_dropped = 0;
        std::uint64_t last_recorder_dropped = 0;
    };

    struct StageSpec {
        const char* name;
        const char* kind;
        std::optional<std::int64_t> (*getter)(const CompletedFrameSample&);
    };

    static const std::array<StageSpec, 16>& StageSpecs() noexcept {
        static const std::array<StageSpec, 16> specs = {{
            {"rtcPreprocessUs", "measured", [](const CompletedFrameSample& s) { return s.rtc_preprocess_us; }},
            {"encoderWaitUs", "measured", [](const CompletedFrameSample& s) { return s.encoder_wait_us; }},
            {"encodeUs", "measured", [](const CompletedFrameSample& s) { return s.encode_us; }},
            {"encodeToTrailerUs", "measured", [](const CompletedFrameSample& s) { return s.encode_to_trailer_us; }},
            {"trailerToFirstRtpUs", "measured", [](const CompletedFrameSample& s) { return s.trailer_to_first_rtp_us; }},
            {"networkOneWayUs", "estimated", [](const CompletedFrameSample& s) { return s.network_one_way_us; }},
            {"rxSpanUs", "measured", [](const CompletedFrameSample& s) { return s.rx_span_us; }},
            {"lastRtpToTrailerUs", "measured", [](const CompletedFrameSample& s) { return s.last_rtp_to_trailer_us; }},
            {"trailerToDecodeUs", "measured", [](const CompletedFrameSample& s) { return s.trailer_to_decode_us; }},
            {"decodeUs", "measured", [](const CompletedFrameSample& s) { return s.decode_us; }},
            {"decodeDeliveryUs", "measured", [](const CompletedFrameSample& s) { return s.decode_delivery_us; }},
            {"renderQueueUs", "measured", [](const CompletedFrameSample& s) { return s.render_queue_us; }},
            {"rxTrailerToSubmitUs", "measured", [](const CompletedFrameSample& s) { return s.rx_trailer_to_submit_us; }},
            {"e2eCaptureToSubmitUs", "estimated", [](const CompletedFrameSample& s) { return s.e2e_capture_to_submit_us; }},
            {"submitToDisplayUs", "estimated_native_presentation", [](const CompletedFrameSample& s) { return s.submit_to_display_us; }},
            {"e2eCaptureToDisplayUs", "estimated", [](const CompletedFrameSample& s) { return s.e2e_capture_to_display_us; }},
        }};
        return specs;
    }

    static std::uint64_t PackSsrcRtp(std::uint32_t ssrc, std::uint32_t rtp) noexcept {
        return (static_cast<std::uint64_t>(ssrc) << 32) | static_cast<std::uint64_t>(rtp);
    }

    static nlohmann::json OptionalIntJson(const std::optional<std::int64_t>& v) {
        return v ? nlohmann::json(*v) : nlohmann::json(nullptr);
    }

    static std::optional<std::int64_t> DiffNonNeg(std::int64_t a, std::int64_t b) noexcept {
        if (a <= 0 || b < a) {
            return std::nullopt;
        }
        return b - a;
    }

    static nlohmann::json SummarizeStage(
            const std::deque<CompletedFrameSample>& completed,
            const char* kind,
            std::optional<std::int64_t> (*getter)(const CompletedFrameSample&)) {
        std::vector<std::int64_t> vals;
        vals.reserve(completed.size());
        for (const auto& sample : completed) {
            if (const auto v = getter(sample)) {
                vals.push_back(*v);
            }
        }
        if (vals.empty()) {
            return {{"n", 0}, {"p50Us", nullptr}, {"p95Us", nullptr}, {"p99Us", nullptr}, {"kind", kind}};
        }
        std::sort(vals.begin(), vals.end());
        const auto pick = [&vals](std::size_t pct) -> std::int64_t {
            const std::size_t n = vals.size();
            const std::size_t rank = (n * pct + 99u) / 100u;
            const std::size_t idx = rank > 0 ? (std::min)(n - 1u, rank - 1u) : 0u;
            return vals[idx];
        };
        return {
            {"n", vals.size()},
            {"p50Us", pick(50u)},
            {"p95Us", pick(95u)},
            {"p99Us", pick(99u)},
            {"kind", kind},
        };
    }

    bool IsEpochCurrent(std::uint16_t event_epoch) const noexcept {
        if (start_epoch_ == 0) {
            return true;
        }
        const auto start16 = static_cast<std::uint16_t>(start_epoch_);
        return static_cast<std::int16_t>(event_epoch - start16) >= 0;
    }

    static void RecordPacketTiming(
            BoundedFifoMap<std::uint64_t, PacketTimingEntry, kMaxFrameTraceScratch>& map,
            std::uint64_t key,
            std::int64_t us,
            std::uint32_t count,
            bool is_span,
            std::int64_t now_us) {
        if (us <= 0) {
            return;
        }
        if (auto* existing = map.Find(key)) {
            existing->first_us = existing->first_us > 0 ? (std::min)(existing->first_us, us) : us;
            existing->last_us = (std::max)(existing->last_us, us);
            if (is_span) {
                existing->count = (std::max)(existing->count, count);
                existing->truncated = true;
            } else {
                existing->count += count;
            }
            existing->seen_at_us = now_us;
        } else {
            map.Put(key, PacketTimingEntry{us, us, count, is_span, now_us}, now_us);
        }
    }

    InFlightTxFrame* EnsureTxFrame(std::uint32_t token, const std::string& track_sid, std::int64_t now_us) {
        if (auto it = in_flight_tx_.find(token); it != in_flight_tx_.end()) {
            return &it->second;
        }
        if (in_flight_tx_.size() >= kMaxFrameTraceInFlight) {
            ++counters_.tx_dropped_capacity;
            return nullptr;
        }
        auto [it, _] = in_flight_tx_.emplace(
            token, InFlightTxFrame{token, track_sid, now_us});
        return &it->second;
    }

    InFlightRxFrame* EnsureRxFrame(std::uint32_t token, std::int64_t now_us) {
        if (auto it = in_flight_rx_.find(token); it != in_flight_rx_.end()) {
            return &it->second;
        }
        if (in_flight_rx_.size() >= kMaxFrameTraceInFlight) {
            return nullptr;
        }
        auto [it, _] = in_flight_rx_.emplace(
            token, InFlightRxFrame{token, now_us});
        return &it->second;
    }

    static void ApplyPresentationToRx(InFlightRxFrame& rx, const FramePresentationReport& report) noexcept {
        if (rx.presentation_status != PresentationStatus::Pending) {
            return;
        }
        rx.presentation_status = report.status;
        rx.presentation_source = report.source;
        rx.present_id = report.present_id;
        rx.present_refresh_count = report.present_refresh_count;
        rx.sync_refresh_count = report.sync_refresh_count;
        rx.has_display_timestamp =
            (report.status == PresentationStatus::Confirmed && report.presented_at_steady_us > 0);
        rx.display_us = rx.has_display_timestamp ? report.presented_at_steady_us : 0;
    }

    void RefillTokenBucket(std::int64_t now_us) noexcept {
        if (config_.mode == FrameTraceMode::Off) {
            bucket_tokens_ = 0.0;
            last_bucket_us_ = now_us;
            return;
        }
        if (now_us > last_bucket_us_) {
            const double elapsed_s = static_cast<double>(now_us - last_bucket_us_) / 1'000'000.0;
            const double cap = static_cast<double>(config_.max_bytes_per_sec);
            bucket_tokens_ = (std::min)(cap, bucket_tokens_ + elapsed_s * cap);
            last_bucket_us_ = now_us;
        }
    }

    std::optional<FrameTraceOutgoingPacket> ChargeOutgoingPacket(
            const std::string& json_str,
            std::vector<std::string> destinations) {
        if (json_str.empty() || json_str.size() > kMaxFrameTraceWireBytes) {
            ++counters_.tx_budget_dropped;
            return std::nullopt;
        }
        const double cost = static_cast<double>(json_str.size());
        if (bucket_tokens_ + 1e-6 < cost) {
            ++counters_.tx_budget_dropped;
            return std::nullopt;
        }
        bucket_tokens_ = (std::max)(0.0, bucket_tokens_ - cost);
        FrameTraceOutgoingPacket pkt;
        pkt.bytes.assign(json_str.begin(), json_str.end());
        pkt.destination_identities = std::move(destinations);
        return pkt;
    }

    bool ObserveTrack(const FrameTraceRemoteTrackInfo& info, std::int64_t now_us) {
        if (!IsValidFrameTraceTrackSid(info.track_sid) || info.participant_sid.empty()) {
            return false;
        }
        auto& track = active_tracks_[info.track_sid];
        const bool changed = track.participant_sid != info.participant_sid ||
                             track.binding_serial != info.binding_serial;
        if (changed) {
            track = ActiveTrack{info.participant_sid, info.binding_serial, now_us};
            ++tracks_total_;
        }
        track.present = true;
        if (info.on_frame_count > track.on_frame_count) {
            track.last_activity_us = now_us;
            if (now_us - started_session_us_ >= kFrameTraceStripWarmupUs) {
                track.frames_after_warmup = true;
            }
        }
        track.on_frame_count = info.on_frame_count;
        return changed;
    }

    bool AdmitTrack(const std::string& sid, std::string_view owner, std::int64_t now_us,
                    const BindingLookup& lookup) {
        if (!IsValidFrameTraceTrackSid(sid)) return false;
        if (lookup) {
            const auto current = lookup(sid);
            if (!current || current->track_sid != sid || current->participant_sid.empty() ||
                (!owner.empty() && current->participant_sid != owner)) {
                return false;
            }
            if (ObserveTrack(*current, now_us)) {
                RecomputeSelectionAndGate();
            }
        }
        const auto it = tracks_.find(sid);
        return it != tracks_.end() && it->second.active &&
               (owner.empty() || it->second.participant_sid == owner);
    }

    void RetainTrackHistory() {
        struct Candidate {
            const std::string* sid;
            int priority;
            std::int64_t last_activity_us;
        };
        std::vector<Candidate> candidates;
        candidates.reserve(active_tracks_.size() + tracks_.size());
        const auto add = [&](const std::string& sid, bool active, std::int64_t last_activity_us) {
            const auto contains = [&](const auto& list) {
                return std::find(list.begin(), list.end(), sid) != list.end();
            };
            const int priority = contains(config_.target_track_sids) ? 3 :
                                 contains(tracked_rx_tracks_) ? 2 : active ? 1 : 0;
            candidates.push_back({&sid, priority, last_activity_us});
        };
        for (const auto& [sid, track] : active_tracks_) {
            add(sid, true, track.last_activity_us);
        }
        for (const auto& [sid, ts] : tracks_) {
            if (!active_tracks_.contains(sid)) {
                add(sid, false, ts.last_activity_us);
            }
        }
        const auto count = (std::min)(frame_trace::kMaxTracks, candidates.size());
        std::partial_sort(candidates.begin(), candidates.begin() + count, candidates.end(),
            [](const Candidate& a, const Candidate& b) {
                if (a.priority != b.priority) return a.priority > b.priority;
                if (a.last_activity_us != b.last_activity_us) return a.last_activity_us > b.last_activity_us;
                return *a.sid < *b.sid;
            });
        retained_tracks_.clear();
        for (std::size_t i = 0; i < count; ++i) {
            retained_tracks_.push_back(*candidates[i].sid);
        }

        // Invalidate the previous binding before reusing a SID. Anonymous receipts cannot
        // safely cross that boundary, even if the recorder later reuses the same token.
        known_rx_bindings_.clear();
        for (auto it = tracks_.begin(); it != tracks_.end();) {
            const auto& sid = it->first;
            auto& ts = it->second;
            const auto current = active_tracks_.find(sid);
            const bool keep = std::find(retained_tracks_.begin(), retained_tracks_.end(), sid) !=
                              retained_tracks_.end();
            const bool retired = current == active_tracks_.end() ||
                ts.participant_sid != current->second.participant_sid ||
                ts.binding_serial != current->second.binding_serial;
            if (ts.active && (!keep || retired)) {
                ts.active = false;
                std::erase_if(in_flight_rx_, [&](const auto& frame) {
                    return (retired && frame.second.track_sid.empty()) || frame.second.track_sid == sid;
                });
                pending_present_.EraseIf([&](const PendingPresentEntry& pending) {
                    return (retired && pending.report.track_sid.empty()) || pending.report.track_sid == sid;
                });
            }
            if (!keep) {
                it = tracks_.erase(it);
            } else {
                ++it;
            }
        }
        for (const auto& sid : retained_tracks_) {
            const auto current = active_tracks_.find(sid);
            if (current == active_tracks_.end()) {
                continue;
            }
            const auto& track = current->second;
            auto [it, inserted] = tracks_.try_emplace(sid);
            auto& ts = it->second;
            if (!inserted && !ts.active) {
                ts = TrackRuntimeState{};
            }
            ts.active = true;
            ts.last_activity_us = track.last_activity_us;
            ts.participant_sid = track.participant_sid;
            ts.binding_serial = track.binding_serial;
            if (track.binding_serial != 0) {
                known_rx_bindings_[track.binding_serial] = BindingTarget{sid, track.participant_sid};
            }
        }
    }

    void RecomputeSelectionAndGate() {
        tracked_rx_tracks_.clear();
        const std::size_t max_targets =
            (config_.mode == FrameTraceMode::Diagnostic) ? 1u : kMaxFrameTraceTargetTracks;
        if (!config_.target_track_sids.empty()) {
            for (const auto& sid : config_.target_track_sids) {
                if (active_tracks_.contains(sid)) {
                    tracked_rx_tracks_.push_back(sid);
                    if (tracked_rx_tracks_.size() >= max_targets) {
                        break;
                    }
                }
            }
        } else {
            std::vector<std::string> candidate_sids;
            for (const auto& [sid, track] : active_tracks_) {
                if (const auto pit = peers_.find(track.participant_sid);
                    pit != peers_.end() && pit->second.cap.ft) {
                    candidate_sids.push_back(sid);
                }
            }
            std::sort(candidate_sids.begin(), candidate_sids.end());
            for (const auto& sid : candidate_sids) {
                tracked_rx_tracks_.push_back(sid);
                if (tracked_rx_tracks_.size() >= max_targets) {
                    break;
                }
            }
        }

        RetainTrackHistory();
        if (config_.mode == FrameTraceMode::Off) {
            trailer_gate_ = FrameTraceTrailerGate::Disabled;
            return;
        }
        if (!session_enable_packet_trailer_) {
            trailer_gate_ = FrameTraceTrailerGate::BlockedNoLocalTrailer;
            return;
        }
        const bool has_local_frame_id = std::any_of(
            local_tracks_.begin(), local_tracks_.end(),
            [](const auto& entry) {
                return !entry.second.muted && entry.second.has_frame_id_trailer;
            });
        if (!has_local_frame_id) {
            trailer_gate_ = FrameTraceTrailerGate::BlockedNoTrackFrameId;
            return;
        }
        std::size_t capable_rx = 0;
        for (const auto& [_, peer] : peers_) {
            if (peer.cap.ft && peer.cap.rx) {
                ++capable_rx;
            }
        }
        if (capable_rx == 0) {
            trailer_gate_ = FrameTraceTrailerGate::BlockedNoCapablePeer;
            return;
        }
        if (capable_rx < peers_.size()) {
            trailer_gate_ = config_.sfu_trailer_strip_verified
                ? FrameTraceTrailerGate::OpenSfuVerified
                : FrameTraceTrailerGate::BlockedMixedClient;
            return;
        }
        trailer_gate_ = FrameTraceTrailerGate::Open;
    }

    void PruneExpiredScratches(std::int64_t now_us) {
        tx_encode_scratch_.PruneOlderThan(now_us, kFrameTraceInFlightTimeoutUs);
        tx_encoded_scratch_.PruneOlderThan(now_us, kFrameTraceInFlightTimeoutUs);
        tx_pkt_scratch_.PruneOlderThan(now_us, kFrameTraceInFlightTimeoutUs);
        rx_pkt_scratch_.PruneOlderThan(now_us, kFrameTraceInFlightTimeoutUs);
        pending_present_.PruneOlderThan(now_us, kFrameTracePendingPresentTtlUs);
        for (auto& [_, peer] : peers_) {
            for (auto it = peer.pending_clocks.begin(); it != peer.pending_clocks.end();) {
                if (now_us - it->second.sent_at_us >= kFrameTraceInFlightTimeoutUs) {
                    it = peer.pending_clocks.erase(it);
                } else {
                    ++it;
                }
            }
        }
    }

    void ResolveTxScratches(InFlightTxFrame& tx) {
        if (tx.wire_rtp != 0) {
            if (const auto* encd = tx_encoded_scratch_.Find(tx.wire_rtp)) {
                tx.encoded_us = encd->us;
                tx.layer = encd->layer;
                if (const auto* enc = tx_encode_scratch_.Find(encd->enc_ts)) {
                    tx.encode_us = enc->us;
                }
            }
            if (tx.ssrc != 0) {
                if (const auto* pkt = tx_pkt_scratch_.Find(PackSsrcRtp(tx.ssrc, tx.wire_rtp))) {
                    tx.first_pkt_out_us = pkt->first_us;
                    tx.pkt_out_count = pkt->count;
                }
            }
        }
    }

    void FlushReadyTxFrames(std::int64_t now_us, std::vector<FrameTraceOutgoingPacket>& outgoing) {
        std::vector<std::string> capable_rx_dests;
        for (const auto& [_, peer] : peers_) {
            if (peer.cap.ft && peer.cap.rx && !peer.identity.empty()) {
                capable_rx_dests.push_back(peer.identity);
            }
        }
        std::sort(capable_rx_dests.begin(), capable_rx_dests.end());

        std::unordered_map<std::string, std::vector<std::uint32_t>> ready_by_track;
        for (auto& [token, tx] : in_flight_tx_) {
            ResolveTxScratches(tx);
            if (tx.trailer_out_us > 0 &&
                (tx.pkt_out_count > 0 || now_us - tx.trailer_seen_at_us >= kFrameTraceTxPacketGraceUs)) {
                ready_by_track[tx.track_sid].push_back(token);
            }
        }
        if (capable_rx_dests.empty()) {
            for (const auto& [_, tokens] : ready_by_track) {
                for (const auto token : tokens) {
                    in_flight_tx_.erase(token);
                }
            }
            return;
        }

        for (auto& [track_sid, tokens] : ready_by_track) {
            std::sort(tokens.begin(), tokens.end(), [&](std::uint32_t a, std::uint32_t b) {
                return in_flight_tx_[a].created_us < in_flight_tx_[b].created_us;
            });
            std::size_t idx = 0;
            while (idx < tokens.size()) {
                nlohmann::json frames_arr = nlohmann::json::array();
                std::string candidate_wire;
                std::size_t end = idx;
                while (end < tokens.size() && frames_arr.size() < kMaxFrameTraceTxFramesPerPacket) {
                    const auto& tx = in_flight_tx_[tokens[end]];
                    nlohmann::json row = {
                        tx.token, tx.capture_us, tx.ready_us, tx.encode_us, tx.encoded_us,
                        tx.trailer_out_us, tx.first_pkt_out_us,
                        static_cast<int>(tx.layer), tx.pkt_out_count};
                    frames_arr.push_back(std::move(row));
                    nlohmann::json batch = {
                        {"v", kFrameTraceWireVersion},
                        {"k", "tx"},
                        {"seq", tx_data_seq_ + 1},
                        {"gen", wire_generation_},
                        {"t", track_sid},
                        {"f", frames_arr},
                    };
                    auto dumped = batch.dump();
                    if (dumped.size() > kMaxFrameTraceWireBytes) {
                        frames_arr.erase(frames_arr.end() - 1);
                        break;
                    }
                    candidate_wire = std::move(dumped);
                    ++end;
                }
                if (end == idx) {
                    // Single row exceeded kMaxFrameTraceWireBytes (unexpected); drop it.
                    in_flight_tx_.erase(tokens[idx]);
                    ++idx;
                    continue;
                }
                ++tx_data_seq_;
                if (auto pkt = ChargeOutgoingPacket(candidate_wire, capable_rx_dests)) {
                    ++counters_.tx_sent_batches;
                    counters_.tx_sent_frames += (end - idx);
                    outgoing.push_back(std::move(*pkt));
                }
                for (std::size_t k = idx; k < end; ++k) {
                    in_flight_tx_.erase(tokens[k]);
                }
                idx = end;
            }
        }
    }

    void ExpireStaleTxFrames(std::int64_t now_us) {
        for (auto it = in_flight_tx_.begin(); it != in_flight_tx_.end();) {
            if (now_us - it->second.created_us >= kFrameTraceInFlightTimeoutUs) {
                it = in_flight_tx_.erase(it);
            } else {
                ++it;
            }
        }
    }

    void AttachRxScratches(std::int64_t now_us) {
        (void)now_us;
        for (auto& [token, rx] : in_flight_rx_) {
            if (rx.inbound_rtp != 0) {
                if (rx.rx_ssrc != 0) {
                    if (const auto* pkt = rx_pkt_scratch_.Find(PackSsrcRtp(rx.rx_ssrc, rx.inbound_rtp))) {
                        rx.first_pkt_in_us = pkt->first_us;
                        rx.last_pkt_in_us = pkt->last_us;
                        rx.rx_pkt_count = pkt->count;
                    }
                }
            }
            if (rx.presentation_status == PresentationStatus::Pending) {
                if (const auto* pend = pending_present_.Find(token)) {
                    if (pend->report.track_sid.empty() || pend->report.track_sid == rx.track_sid) {
                        ApplyPresentationToRx(rx, pend->report);
                    }
                }
            }
        }
    }

    void FinalizeAndExpireRxFrames(std::int64_t now_us) {
        for (auto it = in_flight_rx_.begin(); it != in_flight_rx_.end();) {
            auto& rx = it->second;
            const bool ready_to_finalize = rx.has_tx && rx.submitted_us > 0 &&
                (rx.presentation_status != PresentationStatus::Pending ||
                 now_us - rx.submitted_us >= kFrameTracePresentationWaitUs);
            if (ready_to_finalize) {
                if (rx.presentation_status == PresentationStatus::Pending) {
                    rx.presentation_status = PresentationStatus::Timeout;
                }
                FinalizeRxSample(rx, now_us);
                it = in_flight_rx_.erase(it);
                continue;
            }
            if (now_us - rx.created_us >= kFrameTraceInFlightTimeoutUs) {
                if (rx.has_tx && rx.trailer_in_us == 0 && rx.sink_us == 0) {
                    ++counters_.rx_missing_trailer;
                    if (!rx.track_sid.empty() &&
                        now_us - started_session_us_ >= kFrameTraceStripWarmupUs) {
                        auto& ts = tracks_.at(rx.track_sid);
                        if (active_tracks_.at(rx.track_sid).frames_after_warmup) {
                            ++ts.consecutive_missing_trailer;
                            if (ts.consecutive_missing_trailer >= kFrameTraceStripMissThreshold) {
                                ts.trailer_stripped = true;
                            }
                        }
                    }
                } else if (!rx.has_tx && rx.trailer_in_us > 0) {
                    ++counters_.rx_missing_tx;
                } else {
                    ++counters_.rx_expired;
                }
                it = in_flight_rx_.erase(it);
                continue;
            }
            ++it;
        }
    }

    void FinalizeRxSample(const InFlightRxFrame& rx, std::int64_t now_us) {
        CompletedFrameSample sample;
        sample.token = rx.token;
        sample.presentation_status = rx.presentation_status;
        sample.presentation_source = rx.presentation_source;
        sample.present_id = rx.present_id;
        sample.tx_pkt_count = rx.tx_pkt_count;
        sample.rx_pkt_count = rx.rx_pkt_count;

        sample.rtc_preprocess_us = DiffNonNeg(rx.tx_capture_us, rx.tx_ready_us);
        sample.encoder_wait_us = DiffNonNeg(rx.tx_ready_us, rx.tx_encode_us);
        sample.encode_us = DiffNonNeg(rx.tx_encode_us, rx.tx_encoded_us);
        sample.encode_to_trailer_us = DiffNonNeg(rx.tx_encoded_us, rx.tx_trailer_out_us);
        sample.trailer_to_first_rtp_us = DiffNonNeg(rx.tx_trailer_out_us, rx.tx_first_pkt_us);

        sample.rx_span_us = DiffNonNeg(rx.first_pkt_in_us, rx.last_pkt_in_us);
        sample.last_rtp_to_trailer_us = DiffNonNeg(rx.last_pkt_in_us, rx.trailer_in_us);
        if (!rx.decode_ambiguous && rx.decoded_us && rx.binding_serial != 0) {
            sample.trailer_to_decode_us = DiffNonNeg(rx.trailer_in_us, rx.decode_us);
            sample.decode_us = DiffNonNeg(rx.decode_us, rx.decoded_us);
            sample.decode_delivery_us = DiffNonNeg(rx.decoded_us, rx.sink_us);
        }
        sample.render_queue_us = DiffNonNeg(rx.sink_us, rx.submitted_us);
        sample.rx_trailer_to_submit_us = DiffNonNeg(rx.trailer_in_us, rx.submitted_us);

        std::optional<ClockMappedTime> mapped_cap;
        const auto peer_it = peers_.find(rx.participant_sid);
        if (peer_it != peers_.end()) {
            const auto mapping = peer_it->second.calibrator.Evaluate(now_us);
            sample.clock_state = mapping.state;
            sample.clock_uncertainty_us = mapping.uncertainty_us;
            if (mapping.state == ClockCalibrationState::Valid) {
                if (rx.tx_first_pkt_us > 0 && rx.first_pkt_in_us > 0) {
                    if (const auto mapped_pkt = mapping.RemoteToLocal(rx.tx_first_pkt_us);
                        mapped_pkt && mapped_pkt->uncertainty_us <= mapping.maximum_uncertainty_us &&
                        rx.first_pkt_in_us >= mapped_pkt->lower_bound_us) {
                        sample.network_one_way_us = rx.first_pkt_in_us - mapped_pkt->local_time_us;
                        sample.network_uncertainty_us = mapped_pkt->uncertainty_us;
                    }
                }
                if (rx.tx_capture_us > 0 && rx.submitted_us > 0) {
                    mapped_cap = mapping.RemoteToLocal(rx.tx_capture_us);
                    if (mapped_cap && mapped_cap->uncertainty_us <= mapping.maximum_uncertainty_us &&
                        rx.submitted_us >= mapped_cap->lower_bound_us) {
                        sample.e2e_capture_to_submit_us = rx.submitted_us - mapped_cap->local_time_us;
                        sample.e2e_uncertainty_us = mapped_cap->uncertainty_us;
                    } else {
                        mapped_cap.reset();
                    }
                }
            }
        }

        if (rx.presentation_status == PresentationStatus::Confirmed && rx.has_display_timestamp &&
            rx.display_us >= rx.submitted_us &&
            rx.display_us <= now_us + kFrameTraceMaxDisplayAheadSkewUs) {
            sample.submit_to_display_us = rx.display_us - rx.submitted_us;
            if (mapped_cap && rx.display_us >= mapped_cap->lower_bound_us) {
                sample.e2e_capture_to_display_us = rx.display_us - mapped_cap->local_time_us;
            }
        }

        auto& ts = tracks_.at(rx.track_sid);
        const auto st_idx = static_cast<std::size_t>(rx.presentation_status);
        if (st_idx < ts.presentation_counts.size()) {
            ++ts.presentation_counts[st_idx];
        }
        while (ts.completed.size() >= kMaxFrameTraceCompletedPerTrack) {
            ts.completed.pop_front();
        }
        ts.completed.push_back(std::move(sample));
        ++counters_.rx_matched;
    }

    FrameTraceConfig config_;
    FrameTraceTrailerGate trailer_gate_ = FrameTraceTrailerGate::Disabled;
    bool session_enable_packet_trailer_ = false;
    bool connected_ = false;
    std::uint64_t wire_generation_ = 0;
    std::uint64_t start_epoch_ = 0;
    std::int64_t diagnostic_end_us_ = 0;
    std::int64_t last_cap_sent_us_ = 0;
    std::int64_t cap_discovery_until_us_ = 0;
    std::int64_t last_tx_flush_us_ = 0;
    std::int64_t started_session_us_ = 0;
    std::int64_t last_bucket_us_ = 0;
    double bucket_tokens_ = 0.0;
    std::uint64_t tx_cap_seq_ = 0;
    std::uint64_t tx_clock_seq_ = 0;
    std::uint64_t tx_data_seq_ = 0;
    Counters counters_;

    std::unordered_map<std::uint8_t, std::string> local_salt_to_track_;
    std::unordered_map<std::string, FrameTraceLocalTrackInfo> local_tracks_;
    std::unordered_map<std::string, PeerState> peers_;
    std::unordered_map<std::uint32_t, BindingTarget> known_rx_bindings_;
    std::unordered_map<std::string, ActiveTrack> active_tracks_;
    std::vector<std::string> tracked_rx_tracks_;
    std::unordered_map<std::string, TrackRuntimeState> tracks_;
    std::vector<std::string> retained_tracks_;
    std::uint64_t tracks_total_ = 0;

    std::unordered_map<std::uint32_t, InFlightTxFrame> in_flight_tx_;
    std::unordered_map<std::uint32_t, InFlightRxFrame> in_flight_rx_;
    BoundedFifoMap<std::uint32_t, TxEncodeEntry, kMaxFrameTraceScratch> tx_encode_scratch_;
    BoundedFifoMap<std::uint32_t, TxEncodedEntry, kMaxFrameTraceScratch> tx_encoded_scratch_;
    BoundedFifoMap<std::uint64_t, PacketTimingEntry, kMaxFrameTraceScratch> tx_pkt_scratch_;
    BoundedFifoMap<std::uint64_t, PacketTimingEntry, kMaxFrameTraceScratch> rx_pkt_scratch_;
    BoundedFifoMap<std::uint32_t, PendingPresentEntry, kMaxFrameTracePendingPresent> pending_present_;
};

} // namespace livekit::telemetry
