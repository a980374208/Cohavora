// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "audio_stream.h"
#include <utility>

namespace livekit {

AudioStream::AudioStream(const Options& options)
    : options_(options) {}

AudioStream::~AudioStream() {
    close();
}

std::shared_ptr<AudioStream> AudioStream::fromTrack(const std::shared_ptr<Track>& track) {
    return fromTrack(track, Options{});
}

std::shared_ptr<AudioStream> AudioStream::fromTrack(const std::shared_ptr<Track>& track, const Options& options) {
    auto stream = std::make_shared<AudioStream>(options);
    if (track) {
        {
            std::lock_guard<std::mutex> lock(stream->filter_mutex_);
            stream->filter_stream_info_.track_id = track->sid();
        }
        std::weak_ptr<AudioStream> weak_stream = stream;
        auto sub = track->subscribeAudioFrames([weak_stream](const AudioFrame& frame) {
            if (auto locked = weak_stream.lock()) {
                locked->pushFrame(frame);
            }
        });
        bool attached = false;
        Track::AudioFrameSubscription retired_audio;
        {
            std::lock_guard<std::mutex> bind_lock(stream->binding_mutex_);
            std::lock_guard<std::mutex> lock(stream->mutex_);
            if (!stream->closed_) {
                stream->bound_track_ = track;
                retired_audio = std::exchange(stream->audio_subscription_, std::move(sub));
                attached = true;
            }
        }
        retired_audio.reset();
        if (!attached) {
            sub.reset();
        }
    }
    return stream;
}

std::shared_ptr<AudioStream> AudioStream::fromParticipant(
    Participant& participant,
    TrackSource track_source) {
    return fromParticipant(participant, track_source, Options{});
}

std::shared_ptr<AudioStream> AudioStream::fromParticipant(
    Participant& participant,
    TrackSource track_source,
    const Options& options) {
    auto stream = std::make_shared<AudioStream>(options);
    {
        std::lock_guard<std::mutex> lock(stream->filter_mutex_);
        stream->filter_stream_info_.participant_identity = participant.identity();
    }

    std::weak_ptr<AudioStream> weak_stream = stream;
    auto bind_matching_track = [weak_stream, track_source](
                                   const std::shared_ptr<TrackPublication>& pub,
                                   const std::shared_ptr<Track>& track) {
        auto locked = weak_stream.lock();
        if (!locked || !track || track->kind() != TrackKind::Audio) {
            return;
        }
        if (track_source != TrackSource::Unknown && track->source() != track_source) {
            return;
        }
        {
            std::lock_guard<std::mutex> bind_lock(locked->binding_mutex_);
            std::lock_guard<std::mutex> lock(locked->mutex_);
            if (locked->closed_) return;
            if (locked->bound_track_.lock() == track && locked->audio_subscription_.active()) {
                return;
            }
        }
        {
            std::lock_guard<std::mutex> lock(locked->filter_mutex_);
            locked->filter_stream_info_.track_id = pub ? pub->sid() : track->sid();
            locked->filter_sessions_.clear();
        }
        auto sub = track->subscribeAudioFrames([weak_stream](const AudioFrame& frame) {
            if (auto s = weak_stream.lock()) {
                s->pushFrame(frame);
            }
        });
        bool attached = false;
        Track::AudioFrameSubscription retired_audio;
        {
            std::lock_guard<std::mutex> bind_lock(locked->binding_mutex_);
            std::lock_guard<std::mutex> lock(locked->mutex_);
            if (!locked->closed_) {
                locked->bound_track_ = track;
                retired_audio = std::exchange(locked->audio_subscription_, std::move(sub));
                attached = true;
            }
        }
        retired_audio.reset();
        if (!attached) {
            sub.reset();
        }
    };

    auto pub_sub = participant.subscribeTrackPublications(bind_matching_track);
    bool attached_pub = false;
    Participant::TrackPublicationSubscription retired_pub;
    {
        std::lock_guard<std::mutex> bind_lock(stream->binding_mutex_);
        std::lock_guard<std::mutex> lock(stream->mutex_);
        if (!stream->closed_) {
            retired_pub = std::exchange(stream->participant_subscription_, std::move(pub_sub));
            attached_pub = true;
        }
    }
    retired_pub.reset();
    if (!attached_pub) {
        pub_sub.reset();
        return stream;
    }

    const auto existing_tracks = participant.tracks();
    for (const auto& [sid, pub] : existing_tracks) {
        (void)sid;
        if (pub && pub->track() && pub->track()->kind() == TrackKind::Audio &&
            (track_source == TrackSource::Unknown || pub->track()->source() == track_source)) {
            bind_matching_track(pub, pub->track());
            break;
        }
    }
    return stream;
}

std::shared_ptr<AudioStream> AudioStream::fromParticipant(
    const std::shared_ptr<Participant>& participant,
    TrackSource track_source) {
    return fromParticipant(participant, track_source, Options{});
}

std::shared_ptr<AudioStream> AudioStream::fromParticipant(
    const std::shared_ptr<Participant>& participant,
    TrackSource track_source,
    const Options& options) {
    if (!participant) {
        return std::make_shared<AudioStream>(options);
    }
    return fromParticipant(*participant, track_source, options);
}

AudioFrame AudioStream::maybeApplyNoiseCancellation(const AudioFrame& frame) {
    if (options_.noise_cancellation_module.empty() || frame.data().empty() ||
        frame.sampleRate() <= 0 || frame.numChannels() <= 0 || frame.samplesPerChannel() <= 0) {
        return frame;
    }

    auto plugin = AudioFilterPluginRegistry::Instance().get(options_.noise_cancellation_module);
    if (!plugin) {
        return frame;
    }

    const int sample_rate = frame.sampleRate();
    const int num_channels = frame.numChannels();
    const std::size_t frames = static_cast<std::size_t>(frame.samplesPerChannel());

    std::lock_guard<std::mutex> lock(filter_mutex_);
    if (filter_sessions_.size() != static_cast<std::size_t>(num_channels) ||
        filter_sample_rate_ != sample_rate ||
        filter_num_channels_ != num_channels) {
        filter_sessions_.clear();
        filter_sample_rate_ = sample_rate;
        filter_num_channels_ = num_channels;
        for (int ch = 0; ch < num_channels; ++ch) {
            auto session = plugin->createSession(
                static_cast<uint32_t>(sample_rate),
                static_cast<uint32_t>(sample_rate),
                options_.noise_cancellation_options_json,
                filter_stream_info_);
            if (!session) {
                filter_sessions_.clear();
                return frame;
            }
            filter_sessions_.push_back(std::move(session));
        }
    }

    if (num_channels == 1) {
        std::vector<int16_t> out_pcm(frames);
        if (!filter_sessions_[0]->processInt16(
                frame.data().data(), frames, out_pcm.data(), frames)) {
            return frame;
        }
        return AudioFrame(std::move(out_pcm), sample_rate, 1, static_cast<int>(frames));
    }

    std::vector<int16_t> mono_in(frames);
    std::vector<int16_t> mono_out(frames);
    std::vector<int16_t> out_interleaved(frames * static_cast<std::size_t>(num_channels));
    const int16_t* src = frame.data().data();
    for (int ch = 0; ch < num_channels; ++ch) {
        for (std::size_t f = 0; f < frames; ++f) {
            mono_in[f] = src[f * static_cast<std::size_t>(num_channels) + static_cast<std::size_t>(ch)];
        }
        if (!filter_sessions_[static_cast<std::size_t>(ch)]->processInt16(
                mono_in.data(), frames, mono_out.data(), frames)) {
            return frame;
        }
        for (std::size_t f = 0; f < frames; ++f) {
            out_interleaved[f * static_cast<std::size_t>(num_channels) + static_cast<std::size_t>(ch)] = mono_out[f];
        }
    }
    return AudioFrame(
        std::move(out_interleaved), sample_rate, num_channels, static_cast<int>(frames));
}

void AudioStream::pushFrame(const AudioFrame& frame) {
    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (closed_) return;
    }

    AudioFrame processed = maybeApplyNoiseCancellation(frame);

    std::unique_lock<std::mutex> lock(mutex_);
    if (closed_) return;

    AudioFrameEvent ev;
    ev.frame = std::move(processed);

    if (options_.capacity > 0 && queue_.size() >= options_.capacity) {
        queue_.pop_front(); // Ring-buffer overwrite of oldest entry
        dropped_frames_.fetch_add(1, std::memory_order_relaxed);
    }

    queue_.push_back(std::move(ev));
    cv_.notify_one();
}

bool AudioStream::read(AudioFrameEvent& event) {
    std::unique_lock<std::mutex> lock(mutex_);
    cv_.wait(lock, [this]() {
        return !queue_.empty() || closed_;
    });

    if (queue_.empty() && closed_) {
        return false;
    }

    event = std::move(queue_.front());
    queue_.pop_front();
    return true;
}

void AudioStream::close() {
    Track::AudioFrameSubscription retired_audio;
    Participant::TrackPublicationSubscription retired_pub;
    {
        std::lock_guard<std::mutex> bind_lock(binding_mutex_);
        std::lock_guard<std::mutex> lock(mutex_);
        if (!closed_) {
            closed_ = true;
            cv_.notify_all();
        }
        bound_track_.reset();
        retired_audio = std::move(audio_subscription_);
        retired_pub = std::move(participant_subscription_);
    }
    retired_audio.reset();
    retired_pub.reset();
    {
        std::lock_guard<std::mutex> lock(filter_mutex_);
        filter_sessions_.clear();
    }
}

} // namespace livekit
