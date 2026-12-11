// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "audio_source.h"
#include "../kernel_c/cohavora_media_effect_c.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace livekit {

void AudioSource::FixedTimingRing::Summarize(
    uint64_t& out_p50,
    uint64_t& out_p99,
    uint64_t& out_max) const noexcept {
    if (count == 0) {
        out_p50 = 0;
        out_p99 = 0;
        out_max = 0;
        return;
    }
    std::array<uint64_t, kCapacity> sorted = samples;
    std::sort(sorted.begin(), sorted.begin() + count);
    out_p50 = sorted[(count - 1) * 50 / 100];
    out_p99 = sorted[(count - 1) * 99 / 100];
    out_max = max_us;
}

AudioSource::AudioSource(int sample_rate, int num_channels, int queue_size_ms)
    : sample_rate_(sample_rate),
      num_channels_(num_channels),
      queue_size_ms_(queue_size_ms),
      uplink_suppressor_(std::make_shared<UplinkNoiseSuppressor>()) {
    if (sample_rate_ <= 0 || num_channels_ <= 0 || queue_size_ms_ < 0) {
        throw std::invalid_argument("AudioSource requires positive sample_rate/num_channels and non-negative queue_size_ms");
    }
    if (queue_size_ms_ > 0) {
        chunk_frames_ = (std::max)(1, sample_rate_ / 100);
        chunk_samples_ = static_cast<std::size_t>(chunk_frames_) * static_cast<std::size_t>(num_channels_);
        const std::size_t capacity_samples =
            (static_cast<std::size_t>(sample_rate_) * static_cast<std::size_t>(num_channels_) *
             static_cast<std::size_t>(queue_size_ms_)) / 1000u;
        max_queue_samples_ = (std::max)(chunk_samples_, capacity_samples);

        pacing_thread_ = std::thread([this]() {
            bool pacing_active = false;
            auto next_tick = std::chrono::steady_clock::now();
            std::vector<std::shared_ptr<SinkState>> sinks_copy;
            std::vector<std::shared_ptr<Subscription::State>> subscriptions;
            sinks_copy.reserve(8);
            subscriptions.reserve(8);
            std::vector<int16_t> chunk;
            chunk.reserve(chunk_samples_);

            for (;;) {
                sinks_copy.clear();
                subscriptions.clear();
                const auto wait_start = std::chrono::steady_clock::now();
                {
                    std::unique_lock<std::mutex> lock(sink_mutex_);
                    queue_cv_.wait(lock, [this]() {
                        return closed_ || pcm_queue_.size() >= chunk_samples_;
                    });
                    if (closed_) {
                        return;
                    }
                    const uint64_t wait_us = static_cast<uint64_t>(
                        std::chrono::duration_cast<std::chrono::microseconds>(
                            std::chrono::steady_clock::now() - wait_start).count());
                    {
                        std::lock_guard<std::mutex> dlock(diag_mutex_);
                        lock_wait_ring_.Record(wait_us);
                    }
                    if (!pacing_active) {
                        next_tick = std::chrono::steady_clock::now();
                        pacing_active = true;
                    }
                    chunk.resize(chunk_samples_);
                    for (std::size_t i = 0; i < chunk_samples_; ++i) {
                        chunk[i] = pcm_queue_.front();
                        pcm_queue_.pop_front();
                    }
                    sinks_copy = sinks_;
                    std::erase_if(subscriptions_, [](const auto& value) { return value.expired(); });
                    for (const auto& weak : subscriptions_) {
                        if (auto subscription = weak.lock()) {
                            subscriptions.push_back(std::move(subscription));
                        }
                    }
                    queue_cv_.notify_all();
                }

                const auto proc_start = std::chrono::steady_clock::now();
                if (uplink_denoise_active_.load(std::memory_order_acquire)) {
                    applyUplinkDenoiseInPlace(
                        chunk, sample_rate_, num_channels_, static_cast<std::size_t>(chunk_frames_));
                }

                AudioFrame out_frame(std::move(chunk), sample_rate_, num_channels_, chunk_frames_);
                for (const auto& sink_entry : sinks_copy) {
                    const auto s_start = std::chrono::steady_clock::now();
                    sink_entry->sink(out_frame);
                    const uint64_t s_us = static_cast<uint64_t>(
                        std::chrono::duration_cast<std::chrono::microseconds>(
                            std::chrono::steady_clock::now() - s_start).count());
                    {
                        std::lock_guard<std::mutex> tlock(sink_entry->timing_mutex);
                        sink_entry->timing.Record(s_us);
                    }
                    if (sink_entry->is_auxiliary) {
                        std::lock_guard<std::mutex> dlock(diag_mutex_);
                        aux_sink_ring_.Record(s_us);
                    }
                }
                for (const auto& subscription : subscriptions) {
                    const uint64_t s_us = subscription->deliverTimed(out_frame);
                    if (subscription->is_auxiliary) {
                        std::lock_guard<std::mutex> dlock(diag_mutex_);
                        aux_sink_ring_.Record(s_us);
                    }
                }
                chunk = std::move(out_frame.data());
                chunk.clear();

                const uint64_t frame_us = static_cast<uint64_t>(
                    std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now() - proc_start).count());
                {
                    std::lock_guard<std::mutex> dlock(diag_mutex_);
                    frame_time_ring_.Record(frame_us);
                }
                frames_processed_.fetch_add(1, std::memory_order_relaxed);

                next_tick += std::chrono::milliseconds(10);
                std::unique_lock<std::mutex> wait_lock(sink_mutex_);
                if (pcm_queue_.size() < chunk_samples_) {
                    pacing_active = false;
                }
                queue_cv_.wait_until(wait_lock, next_tick, [this]() {
                    return closed_;
                });
                if (closed_) {
                    return;
                }
            }
        });
    }
}

AudioSource::~AudioSource() {
    {
        std::lock_guard<std::mutex> lock(sink_mutex_);
        closed_ = true;
        queue_cv_.notify_all();
    }
    if (pacing_thread_.joinable()) {
        pacing_thread_.join();
    }
    {
        std::lock_guard<std::mutex> dlock(denoise_mutex_);
        std::vector<int16_t>{}.swap(denoise_scratch_);
        if (uplink_suppressor_) {
            UplinkNoiseSuppressionConfig off_cfg;
            off_cfg.mode = NoiseSuppressionMode::Off;
            uplink_suppressor_->Configure(off_cfg);
        }
    }
}

AudioSource::Subscription::Subscription(
    FrameSink sink,
    uint64_t sink_id,
    std::string name,
    bool is_auxiliary)
    : state_(std::make_shared<State>(
          std::move(sink), sink_id, std::move(name), is_auxiliary)) {}

void AudioSource::Subscription::disconnect() {
    const auto state = state_;
    std::lock_guard lock(state->mutex);
    state->sink = {};
}

uint64_t AudioSource::Subscription::State::deliverTimed(const AudioFrame& frame) {
    const auto t0 = std::chrono::steady_clock::now();
    {
        std::lock_guard lock(mutex);
        // Keep the callable alive if it disconnects or releases its token itself.
        auto callback = sink;
        if (callback) {
            callback(frame);
        } else {
            return 0;
        }
    }
    const uint64_t elapsed_us = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - t0).count());
    {
        std::lock_guard<std::mutex> tlock(timing_mutex);
        timing.Record(elapsed_us);
    }
    return elapsed_us;
}

std::shared_ptr<AudioSource::Subscription> AudioSource::subscribe(FrameSink sink) {
    return subscribe(std::move(sink), {}, false);
}

std::shared_ptr<AudioSource::Subscription> AudioSource::subscribe(
    FrameSink sink,
    std::string name,
    bool is_auxiliary) {
    std::lock_guard lock(sink_mutex_);
    const uint64_t id = next_sink_id_++;
    if (name.empty()) {
        name = "sub-" + std::to_string(id);
    }
    auto subscription = std::make_shared<Subscription>(
        std::move(sink), id, std::move(name), is_auxiliary);
    std::erase_if(subscriptions_, [](const auto& value) { return value.expired(); });
    subscriptions_.push_back(subscription->state_);
    return subscription;
}

double AudioSource::queuedDuration() const noexcept {
    if (queue_size_ms_ <= 0) {
        return 0.0;
    }
    std::lock_guard<std::mutex> lock(sink_mutex_);
    return static_cast<double>(pcm_queue_.size()) /
           (static_cast<double>(sample_rate_) * static_cast<double>(num_channels_));
}

void AudioSource::clearQueue() {
    std::lock_guard<std::mutex> lock(sink_mutex_);
    pcm_queue_.clear();
    ++clear_epoch_;
    if (resampler_) {
        resampler_->clear();
    }
    queue_cv_.notify_all();
}

void AudioSource::addSink(FrameSink sink) {
    addSink(std::move(sink), {}, true);
}

void AudioSource::addSink(FrameSink sink, std::string name, bool is_auxiliary) {
    std::lock_guard<std::mutex> lock(sink_mutex_);
    if (!sink) {
        return;
    }
    const uint64_t id = next_sink_id_++;
    if (name.empty()) {
        name = "sink-" + std::to_string(id);
    }
    sinks_.push_back(std::make_shared<SinkState>(
        id, std::move(name), is_auxiliary, std::move(sink)));
}

UplinkNoiseSuppressionStatus AudioSource::ConfigureNoiseSuppression(
    NoiseSuppressionMode mode,
    const std::string& plugin_id,
    const std::string& options_json,
    bool e2ee_required) {
    std::lock_guard<std::mutex> dlock(denoise_mutex_);
    if (!uplink_suppressor_) {
        uplink_suppressor_ = std::make_shared<UplinkNoiseSuppressor>();
    }
    const bool effective_e2ee = e2ee_required || e2ee_required_.load(std::memory_order_acquire);
    UplinkNoiseSuppressionConfig cfg;
    cfg.mode = mode;
    cfg.plugin_module_id = plugin_id;
    cfg.plugin_options_json = options_json.empty() ? std::string("{}") : options_json;
    cfg.e2ee_required = effective_e2ee;
    cfg.allow_builtin_fallback = (mode == NoiseSuppressionMode::AiEnhanced && plugin_id.empty());

    const auto st = uplink_suppressor_->Configure(cfg);
    const bool active =
        (mode == NoiseSuppressionMode::AiEnhanced &&
         st.active_backend == ActiveNoiseSuppressionBackend::AiFilterPlugin &&
         !st.plugin_faulted);
    uplink_denoise_active_.store(active, std::memory_order_release);
    if (active) {
        const std::size_t expected_20ms =
            static_cast<std::size_t>((std::max)(1, sample_rate_ / 50)) *
            static_cast<std::size_t>((std::max)(1, num_channels_));
        if (denoise_scratch_.capacity() < expected_20ms) {
            denoise_scratch_.reserve(expected_20ms);
        }
    } else {
        std::vector<int16_t>{}.swap(denoise_scratch_);
    }
    return st;
}

UplinkNoiseSuppressionStatus AudioSource::SetE2eeRequired(bool required) {
    e2ee_required_.store(required, std::memory_order_release);
    std::lock_guard<std::mutex> dlock(denoise_mutex_);
    if (!uplink_suppressor_) {
        return UplinkNoiseSuppressionStatus{};
    }
    const auto st = uplink_suppressor_->SetE2eeRequired(required);
    const bool active =
        (st.requested_mode == NoiseSuppressionMode::AiEnhanced &&
         st.active_backend == ActiveNoiseSuppressionBackend::AiFilterPlugin &&
         !st.plugin_faulted);
    uplink_denoise_active_.store(active, std::memory_order_release);
    if (!active) {
        std::vector<int16_t>{}.swap(denoise_scratch_);
    }
    return st;
}

UplinkNoiseSuppressionStatus AudioSource::GetNoiseSuppressionStatus() const {
    std::lock_guard<std::mutex> dlock(denoise_mutex_);
    return uplink_suppressor_ ? uplink_suppressor_->status() : UplinkNoiseSuppressionStatus{};
}

cohavora_platform_3a_directive AudioSource::GetPlatform3aDirective() const {
    std::lock_guard<std::mutex> dlock(denoise_mutex_);
    if (!uplink_suppressor_) {
        cohavora_platform_3a_directive d{};
        d.struct_size = sizeof(d);
        return d;
    }
    return uplink_suppressor_->GetPlatform3aDirective();
}

bool AudioSource::applyUplinkDenoiseInPlace(
    std::vector<int16_t>& pcm,
    int sample_rate_hz,
    int num_channels,
    std::size_t samples_per_channel) {
    std::unique_lock<std::mutex> dlock(denoise_mutex_, std::try_to_lock);
    if (!dlock.owns_lock() || !uplink_suppressor_ || !uplink_denoise_active_.load(std::memory_order_acquire)) {
        return false;
    }
    bool tripped = false;
    const bool ok = uplink_suppressor_->ProcessInt16InPlace(
        pcm.data(), sample_rate_hz, num_channels, samples_per_channel, &tripped);
    if (tripped) {
        uplink_denoise_active_.store(false, std::memory_order_release);
        frames_failed_.fetch_add(1, std::memory_order_relaxed);
    } else if (!ok) {
        frames_failed_.fetch_add(1, std::memory_order_relaxed);
    }
    return ok;
}

void AudioSource::captureFrame(const AudioFrame& frame, int timeout_ms) {
    if (frame.totalSamples() == 0) {
        frames_bypassed_.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    if (queue_size_ms_ <= 0) {
        const auto frame_start = std::chrono::steady_clock::now();

        // Zero-heap-alloc stack fast-path for up to 16 sinks and 16 subscriptions.
        static constexpr std::size_t kInlineSinkCap = 16;
        std::array<std::shared_ptr<SinkState>, kInlineSinkCap> inline_sinks;
        std::size_t inline_sink_count = 0;
        std::vector<std::shared_ptr<SinkState>> overflow_sinks;

        std::array<std::shared_ptr<Subscription::State>, kInlineSinkCap> inline_subs;
        std::size_t inline_sub_count = 0;
        std::vector<std::shared_ptr<Subscription::State>> overflow_subs;

        const auto wait_start = std::chrono::steady_clock::now();
        {
            std::lock_guard<std::mutex> lock(sink_mutex_);
            const uint64_t wait_us = static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - wait_start).count());
            {
                std::lock_guard<std::mutex> dlock(diag_mutex_);
                lock_wait_ring_.Record(wait_us);
            }

            if (sinks_.size() <= kInlineSinkCap) {
                for (const auto& s : sinks_) {
                    inline_sinks[inline_sink_count++] = s;
                }
            } else {
                overflow_sinks = sinks_;
            }

            std::erase_if(subscriptions_, [](const auto& value) { return value.expired(); });
            if (subscriptions_.size() <= kInlineSinkCap) {
                for (const auto& weak : subscriptions_) {
                    if (auto sub = weak.lock()) {
                        inline_subs[inline_sub_count++] = std::move(sub);
                    }
                }
            } else {
                overflow_subs.reserve(subscriptions_.size());
                for (const auto& weak : subscriptions_) {
                    if (auto sub = weak.lock()) {
                        overflow_subs.push_back(std::move(sub));
                    }
                }
            }
        }

        const AudioFrame* frame_to_deliver = &frame;
        std::unique_ptr<AudioFrame> denoised_frame;
        if (uplink_denoise_active_.load(std::memory_order_acquire)) {
            std::unique_lock<std::mutex> dlock(denoise_mutex_, std::try_to_lock);
            if (dlock.owns_lock() && uplink_suppressor_ && uplink_denoise_active_.load(std::memory_order_acquire)) {
                denoise_scratch_.resize(frame.data().size());
                std::memcpy(
                    denoise_scratch_.data(),
                    frame.data().data(),
                    frame.data().size() * sizeof(int16_t));
                bool tripped = false;
                const bool ok = uplink_suppressor_->ProcessInt16InPlace(
                    denoise_scratch_.data(),
                    frame.sampleRate(),
                    frame.numChannels(),
                    static_cast<std::size_t>(frame.samplesPerChannel()),
                    &tripped);
                if (tripped) {
                    uplink_denoise_active_.store(false, std::memory_order_release);
                    frames_failed_.fetch_add(1, std::memory_order_relaxed);
                } else if (!ok) {
                    frames_failed_.fetch_add(1, std::memory_order_relaxed);
                } else {
                    denoised_frame = std::make_unique<AudioFrame>(
                        denoise_scratch_,
                        frame.sampleRate(),
                        frame.numChannels(),
                        frame.samplesPerChannel());
                    frame_to_deliver = denoised_frame.get();
                }
            }
        }

        auto deliver_sink = [&](const std::shared_ptr<SinkState>& sink_entry) {
            const auto s_start = std::chrono::steady_clock::now();
            sink_entry->sink(*frame_to_deliver);
            const uint64_t s_us = static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - s_start).count());
            {
                std::lock_guard<std::mutex> tlock(sink_entry->timing_mutex);
                sink_entry->timing.Record(s_us);
            }
            if (sink_entry->is_auxiliary) {
                std::lock_guard<std::mutex> dlock(diag_mutex_);
                aux_sink_ring_.Record(s_us);
            }
        };

        auto deliver_sub = [&](const std::shared_ptr<Subscription::State>& sub) {
            const uint64_t s_us = sub->deliverTimed(*frame_to_deliver);
            if (sub->is_auxiliary) {
                std::lock_guard<std::mutex> dlock(diag_mutex_);
                aux_sink_ring_.Record(s_us);
            }
        };

        if (overflow_sinks.empty()) {
            for (std::size_t i = 0; i < inline_sink_count; ++i) {
                deliver_sink(inline_sinks[i]);
            }
        } else {
            for (const auto& s : overflow_sinks) {
                deliver_sink(s);
            }
        }

        if (overflow_subs.empty()) {
            for (std::size_t i = 0; i < inline_sub_count; ++i) {
                deliver_sub(inline_subs[i]);
            }
        } else {
            for (const auto& sub : overflow_subs) {
                deliver_sub(sub);
            }
        }

        const uint64_t frame_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - frame_start).count());
        {
            std::lock_guard<std::mutex> dlock(diag_mutex_);
            frame_time_ring_.Record(frame_us);
        }
        frames_processed_.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    if (frame.numChannels() != num_channels_) {
        frames_failed_.fetch_add(1, std::memory_order_relaxed);
        throw std::invalid_argument("AudioSource::captureFrame channel count mismatch");
    }

    std::vector<int16_t> samples_storage;
    const int16_t* samples_ptr = frame.data().data();
    std::size_t samples_count = frame.data().size();

    if (frame.sampleRate() != sample_rate_) {
        std::lock_guard<std::mutex> lock(sink_mutex_);
        if (!resampler_ ||
            resampler_->inputSampleRate() != frame.sampleRate() ||
            resampler_->outputSampleRate() != sample_rate_ ||
            resampler_->numChannels() != num_channels_) {
            resampler_ = std::make_unique<AudioResampler>(
                frame.sampleRate(), sample_rate_, num_channels_);
        }
        samples_storage = resampler_->resample(
            frame.data().data(), static_cast<std::size_t>(frame.samplesPerChannel()));
        if (samples_storage.empty()) {
            frames_bypassed_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        samples_ptr = samples_storage.data();
        samples_count = samples_storage.size();
    }

    const auto deadline = timeout_ms > 0
        ? std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms)
        : std::chrono::steady_clock::time_point::max();

    const auto wait_start = std::chrono::steady_clock::now();
    std::unique_lock<std::mutex> lock(sink_mutex_);
    const uint64_t wait_us = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - wait_start).count());
    {
        std::lock_guard<std::mutex> dlock(diag_mutex_);
        lock_wait_ring_.Record(wait_us);
    }

    const uint64_t entry_clear_epoch = clear_epoch_;
    std::size_t offset = 0;
    while (offset < samples_count) {
        auto has_space_or_interrupted = [this, entry_clear_epoch]() {
            return closed_ ||
                   clear_epoch_ != entry_clear_epoch ||
                   pcm_queue_.size() < max_queue_samples_;
        };
        if (timeout_ms > 0) {
            if (!queue_cv_.wait_until(lock, deadline, has_space_or_interrupted)) {
                frames_failed_.fetch_add(1, std::memory_order_relaxed);
                throw std::runtime_error("AudioSource::captureFrame timed out waiting for queue capacity");
            }
        } else {
            queue_cv_.wait(lock, has_space_or_interrupted);
        }
        if (closed_ || clear_epoch_ != entry_clear_epoch) {
            frames_bypassed_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        const std::size_t space = max_queue_samples_ - pcm_queue_.size();
        const std::size_t push_count = (std::min)(space, samples_count - offset);
        pcm_queue_.insert(pcm_queue_.end(), samples_ptr + offset, samples_ptr + offset + push_count);
        offset += push_count;
        queue_cv_.notify_all();
    }
}

AudioSourceDiagnosticsSnapshot AudioSource::GetDiagnosticsSnapshot() const {
    AudioSourceDiagnosticsSnapshot snap;
    snap.frames_processed = frames_processed_.load(std::memory_order_relaxed);
    snap.frames_failed = frames_failed_.load(std::memory_order_relaxed);
    snap.frames_bypassed = frames_bypassed_.load(std::memory_order_relaxed);
    snap.ns_status = GetNoiseSuppressionStatus();

    {
        std::lock_guard<std::mutex> dlock(diag_mutex_);
        lock_wait_ring_.Summarize(snap.lock_wait_p50_us, snap.lock_wait_p99_us, snap.lock_wait_max_us);
        frame_time_ring_.Summarize(snap.frame_time_p50_us, snap.frame_time_p99_us, snap.frame_time_max_us);
        aux_sink_ring_.Summarize(snap.aux_sink_p50_us, snap.aux_sink_p99_us, snap.aux_sink_max_us);
    }

    std::vector<std::shared_ptr<SinkState>> sinks_copy;
    std::vector<std::shared_ptr<Subscription::State>> subs_copy;
    {
        std::lock_guard<std::mutex> lock(sink_mutex_);
        sinks_copy = sinks_;
        for (const auto& weak : subscriptions_) {
            if (auto s = weak.lock()) {
                subs_copy.push_back(std::move(s));
            }
        }
    }

    snap.per_sink_stats.reserve(sinks_copy.size() + subs_copy.size());
    for (const auto& s : sinks_copy) {
        AudioSinkDiagnostics d;
        d.sink_id = s->sink_id;
        d.name = s->name;
        d.is_auxiliary = s->is_auxiliary;
        std::lock_guard<std::mutex> tlock(s->timing_mutex);
        d.calls = s->timing.total_calls;
        s->timing.Summarize(d.p50_us, d.p99_us, d.max_us);
        snap.per_sink_stats.push_back(std::move(d));
    }
    for (const auto& sub : subs_copy) {
        AudioSinkDiagnostics d;
        d.sink_id = sub->sink_id;
        d.name = sub->name;
        d.is_auxiliary = sub->is_auxiliary;
        std::lock_guard<std::mutex> tlock(sub->timing_mutex);
        d.calls = sub->timing.total_calls;
        sub->timing.Summarize(d.p50_us, d.p99_us, d.max_us);
        snap.per_sink_stats.push_back(std::move(d));
    }

    return snap;
}

void AudioSource::FillDiagnostics(cohavora_audio_uplink_diagnostics* out_diag) const {
    if (!out_diag || out_diag->struct_size != sizeof(cohavora_audio_uplink_diagnostics)) {
        return;
    }
    const auto snap = GetDiagnosticsSnapshot();
    out_diag->active_ns_backend = static_cast<int32_t>(snap.ns_status.active_backend);
    out_diag->frames_processed = snap.frames_processed;
    out_diag->frames_failed = snap.frames_failed;
    out_diag->frames_bypassed = snap.frames_bypassed;
    out_diag->lock_wait_p50_us = snap.lock_wait_p50_us;
    out_diag->lock_wait_p99_us = snap.lock_wait_p99_us;
    out_diag->lock_wait_max_us = snap.lock_wait_max_us;
    out_diag->frame_time_p50_us = snap.frame_time_p50_us;
    out_diag->frame_time_p99_us = snap.frame_time_p99_us;
    out_diag->frame_time_max_us = snap.frame_time_max_us;
    out_diag->aux_sink_p50_us = snap.aux_sink_p50_us;
    out_diag->aux_sink_p99_us = snap.aux_sink_p99_us;
    out_diag->aux_sink_max_us = snap.aux_sink_max_us;
    out_diag->plugin_errors = snap.ns_status.plugin_errors;
    out_diag->plugin_faulted = snap.ns_status.plugin_faulted ? 1u : 0u;
    std::memset(out_diag->reserved, 0, sizeof(out_diag->reserved));
}

void AudioSource::ResetDiagnostics() {
    frames_processed_.store(0, std::memory_order_relaxed);
    frames_failed_.store(0, std::memory_order_relaxed);
    frames_bypassed_.store(0, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> dlock(diag_mutex_);
        lock_wait_ring_.Reset();
        frame_time_ring_.Reset();
        aux_sink_ring_.Reset();
    }
    std::lock_guard<std::mutex> lock(sink_mutex_);
    for (const auto& s : sinks_) {
        std::lock_guard<std::mutex> tlock(s->timing_mutex);
        s->timing.Reset();
    }
    for (const auto& weak : subscriptions_) {
        if (auto sub = weak.lock()) {
            std::lock_guard<std::mutex> tlock(sub->timing_mutex);
            sub->timing.Reset();
        }
    }
}

} // namespace livekit
