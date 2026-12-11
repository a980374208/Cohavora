// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "audio_frame.h"
#include "audio_resampler.h"
#include "../media/uplink_noise_suppressor.h"
#include "../plugin/api/cohavora_audio_effect_api.h"

struct cohavora_audio_uplink_diagnostics;

namespace livekit {

struct AudioSinkDiagnostics {
    uint64_t sink_id = 0;
    std::string name;
    bool is_auxiliary = false;
    uint64_t calls = 0;
    uint64_t p50_us = 0;
    uint64_t p99_us = 0;
    uint64_t max_us = 0;
};

struct AudioSourceDiagnosticsSnapshot {
    uint64_t frames_processed = 0;
    uint64_t frames_failed = 0;
    uint64_t frames_bypassed = 0;
    uint64_t lock_wait_p50_us = 0;
    uint64_t lock_wait_p99_us = 0;
    uint64_t lock_wait_max_us = 0;
    uint64_t frame_time_p50_us = 0;
    uint64_t frame_time_p99_us = 0;
    uint64_t frame_time_max_us = 0;
    uint64_t aux_sink_p50_us = 0;
    uint64_t aux_sink_p99_us = 0;
    uint64_t aux_sink_max_us = 0;
    UplinkNoiseSuppressionStatus ns_status;
    std::vector<AudioSinkDiagnostics> per_sink_stats;
};

class AudioSource {
public:
    AudioSource(int sample_rate, int num_channels, int queue_size_ms = 0);
    virtual ~AudioSource();

    AudioSource(const AudioSource&) = delete;
    AudioSource& operator=(const AudioSource&) = delete;

    int sampleRate() const noexcept { return sample_rate_; }
    int numChannels() const noexcept { return num_channels_; }
    int queueSizeMs() const noexcept { return queue_size_ms_; }

    double queuedDuration() const noexcept;
    void clearQueue();

    void captureFrame(const AudioFrame& frame, int timeout_ms = 0);

    // Uplink AI denoise & 3A coordination (shared across all 6 platforms).
    UplinkNoiseSuppressionStatus ConfigureNoiseSuppression(
        NoiseSuppressionMode mode,
        const std::string& plugin_id = {},
        const std::string& options_json = "{}",
        bool e2ee_required = false);
    UplinkNoiseSuppressionStatus SetE2eeRequired(bool required);
    bool IsE2eeRequired() const noexcept {
        return e2ee_required_.load(std::memory_order_acquire);
    }
    UplinkNoiseSuppressionStatus GetNoiseSuppressionStatus() const;
    cohavora_platform_3a_directive GetPlatform3aDirective() const;

    // Symmetrical P50/P99/Max & per-sink diagnostics across all 6 platforms.
    AudioSourceDiagnosticsSnapshot GetDiagnosticsSnapshot() const;
    void FillDiagnostics(cohavora_audio_uplink_diagnostics* out_diag) const;
    void ResetDiagnostics();

    using FrameSink = std::function<void(const AudioFrame&)>;

    struct FixedTimingRing {
        static constexpr std::size_t kCapacity = 256;
        std::array<uint64_t, kCapacity> samples{};
        std::size_t cursor = 0;
        std::size_t count = 0;
        uint64_t total_calls = 0;
        uint64_t max_us = 0;

        void Record(uint64_t us) noexcept {
            samples[cursor] = us;
            cursor = (cursor + 1) % kCapacity;
            if (count < kCapacity) {
                ++count;
            }
            ++total_calls;
            if (us > max_us) {
                max_us = us;
            }
        }

        void Summarize(uint64_t& out_p50, uint64_t& out_p99, uint64_t& out_max) const noexcept;
        void Reset() noexcept {
            samples.fill(0);
            cursor = 0;
            count = 0;
            total_calls = 0;
            max_us = 0;
        }
    };

    class Subscription {
    public:
        explicit Subscription(
            FrameSink sink,
            uint64_t sink_id = 0,
            std::string name = {},
            bool is_auxiliary = false);
        Subscription(const Subscription&) = delete;
        Subscription& operator=(const Subscription&) = delete;
        ~Subscription() { disconnect(); }
        // Waits for delivery on other threads; callback-side disconnect is
        // reentrant and suppresses subsequent delivery.
        void disconnect();
    private:
        friend class AudioSource;
        struct State {
            explicit State(
                FrameSink sink,
                uint64_t sink_id = 0,
                std::string name = {},
                bool is_auxiliary = false)
                : sink(std::move(sink)),
                  sink_id(sink_id),
                  name(std::move(name)),
                  is_auxiliary(is_auxiliary) {}
            uint64_t deliverTimed(const AudioFrame& frame);
            std::recursive_mutex mutex;
            FrameSink sink;
            uint64_t sink_id = 0;
            std::string name;
            bool is_auxiliary = false;
            mutable std::mutex timing_mutex;
            FixedTimingRing timing;
        };
        std::shared_ptr<State> state_;
    };

    void addSink(FrameSink sink);
    void addSink(FrameSink sink, std::string name, bool is_auxiliary = true);
    // The consumer owns its subscription. The source cannot retain it.
    std::shared_ptr<Subscription> subscribe(FrameSink sink);
    std::shared_ptr<Subscription> subscribe(
        FrameSink sink,
        std::string name,
        bool is_auxiliary = false);

private:
    struct SinkState {
        SinkState(uint64_t id, std::string n, bool aux, FrameSink fn)
            : sink_id(id), name(std::move(n)), is_auxiliary(aux), sink(std::move(fn)) {}
        uint64_t sink_id = 0;
        std::string name;
        bool is_auxiliary = true;
        FrameSink sink;
        mutable std::mutex timing_mutex;
        FixedTimingRing timing;
    };

    bool applyUplinkDenoiseInPlace(
        std::vector<int16_t>& pcm,
        int sample_rate_hz,
        int num_channels,
        std::size_t samples_per_channel);

    int sample_rate_;
    int num_channels_;
    int queue_size_ms_;

    mutable std::mutex sink_mutex_;
    uint64_t next_sink_id_{1};
    std::vector<std::shared_ptr<SinkState>> sinks_;
    std::vector<std::weak_ptr<Subscription::State>> subscriptions_;

    std::condition_variable queue_cv_;
    std::deque<int16_t> pcm_queue_;
    std::size_t chunk_samples_{0};
    int chunk_frames_{0};
    std::size_t max_queue_samples_{0};
    uint64_t clear_epoch_{0};
    bool closed_{false};
    std::unique_ptr<AudioResampler> resampler_;
    std::thread pacing_thread_;

    mutable std::mutex denoise_mutex_;
    std::shared_ptr<UplinkNoiseSuppressor> uplink_suppressor_;
    std::atomic<bool> uplink_denoise_active_{false};
    std::atomic<bool> e2ee_required_{false};
    std::vector<int16_t> denoise_scratch_;

    std::atomic<uint64_t> frames_processed_{0};
    std::atomic<uint64_t> frames_failed_{0};
    std::atomic<uint64_t> frames_bypassed_{0};
    mutable std::mutex diag_mutex_;
    FixedTimingRing lock_wait_ring_;
    FixedTimingRing frame_time_ring_;
    FixedTimingRing aux_sink_ring_;
};

} // namespace livekit
