// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "audio_source.h"
#include <algorithm>
#include <stdexcept>

namespace livekit {

AudioSource::AudioSource(int sample_rate, int num_channels, int queue_size_ms)
    : sample_rate_(sample_rate), num_channels_(num_channels), queue_size_ms_(queue_size_ms) {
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
            for (;;) {
                std::vector<int16_t> chunk;
                std::vector<FrameSink> sinks_copy;
                std::vector<std::shared_ptr<Subscription::State>> subscriptions;
                {
                    std::unique_lock<std::mutex> lock(sink_mutex_);
                    queue_cv_.wait(lock, [this]() {
                        return closed_ || pcm_queue_.size() >= chunk_samples_;
                    });
                    if (closed_) {
                        return;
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

                AudioFrame out_frame(std::move(chunk), sample_rate_, num_channels_, chunk_frames_);
                for (const auto& sink : sinks_copy) {
                    sink(out_frame);
                }
                for (const auto& subscription : subscriptions) {
                    subscription->deliver(out_frame);
                }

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
}

AudioSource::Subscription::Subscription(FrameSink sink)
    : state_(std::make_shared<State>(std::move(sink))) {}

void AudioSource::Subscription::disconnect() {
    const auto state = state_;
    std::lock_guard lock(state->mutex);
    state->sink = {};
}

void AudioSource::Subscription::State::deliver(const AudioFrame& frame) {
    std::lock_guard lock(mutex);
    // Keep the callable alive if it disconnects or releases its token itself.
    auto callback = sink;
    if (callback) callback(frame);
}

std::shared_ptr<AudioSource::Subscription> AudioSource::subscribe(FrameSink sink) {
    auto subscription = std::make_shared<Subscription>(std::move(sink));
    std::lock_guard lock(sink_mutex_);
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
    std::lock_guard<std::mutex> lock(sink_mutex_);
    if (sink) {
        sinks_.push_back(sink);
    }
}

void AudioSource::captureFrame(const AudioFrame& frame, int timeout_ms) {
    if (frame.totalSamples() == 0) return;

    if (queue_size_ms_ <= 0) {
        std::vector<FrameSink> sinks_copy;
        std::vector<std::shared_ptr<Subscription::State>> subscriptions;
        {
            std::lock_guard<std::mutex> lock(sink_mutex_);
            sinks_copy = sinks_;
            std::erase_if(subscriptions_, [](const auto& value) { return value.expired(); });
            for (const auto& weak : subscriptions_) {
                if (auto subscription = weak.lock()) subscriptions.push_back(std::move(subscription));
            }
        }

        for (const auto& sink : sinks_copy) {
            sink(frame);
        }
        for (const auto& subscription : subscriptions) {
            subscription->deliver(frame);
        }
        return;
    }

    if (frame.numChannels() != num_channels_) {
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
            return;
        }
        samples_ptr = samples_storage.data();
        samples_count = samples_storage.size();
    }

    const auto deadline = timeout_ms > 0
        ? std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms)
        : std::chrono::steady_clock::time_point::max();

    std::unique_lock<std::mutex> lock(sink_mutex_);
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
                throw std::runtime_error("AudioSource::captureFrame timed out waiting for queue capacity");
            }
        } else {
            queue_cv_.wait(lock, has_space_or_interrupted);
        }
        if (closed_ || clear_epoch_ != entry_clear_epoch) {
            return;
        }
        const std::size_t space = max_queue_samples_ - pcm_queue_.size();
        const std::size_t push_count = (std::min)(space, samples_count - offset);
        pcm_queue_.insert(pcm_queue_.end(), samples_ptr + offset, samples_ptr + offset + push_count);
        offset += push_count;
        queue_cv_.notify_all();
    }
}

} // namespace livekit
