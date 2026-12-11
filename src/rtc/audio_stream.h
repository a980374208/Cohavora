// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <deque>
#include <mutex>
#include <condition_variable>
#include <string>
#include <vector>
#include "audio_frame.h"
#include "audio_filter_plugin.h"
#include "participant.h"
#include "track.h"

namespace livekit {

struct AudioFrameEvent {
    AudioFrame frame;
};

class AudioStream {
public:
    static constexpr std::size_t kDefaultCapacity = 64;

    struct Options {
        std::size_t capacity{kDefaultCapacity}; // 0 = unbounded queue, non-zero = ring-buffer overwrite
        std::string noise_cancellation_module;
        std::string noise_cancellation_options_json;
    };

    static std::shared_ptr<AudioStream> fromTrack(const std::shared_ptr<Track>& track);
    static std::shared_ptr<AudioStream> fromTrack(const std::shared_ptr<Track>& track, const Options& options);
    static std::shared_ptr<AudioStream> fromParticipant(
        Participant& participant,
        TrackSource track_source);
    static std::shared_ptr<AudioStream> fromParticipant(
        Participant& participant,
        TrackSource track_source,
        const Options& options);
    static std::shared_ptr<AudioStream> fromParticipant(
        const std::shared_ptr<Participant>& participant,
        TrackSource track_source);
    static std::shared_ptr<AudioStream> fromParticipant(
        const std::shared_ptr<Participant>& participant,
        TrackSource track_source,
        const Options& options);

    explicit AudioStream(const Options& options);
    virtual ~AudioStream();

    AudioStream(const AudioStream&) = delete;
    AudioStream& operator=(const AudioStream&) = delete;

    bool read(AudioFrameEvent& event);
    void pushFrame(const AudioFrame& frame);
    void close();
    std::uint64_t droppedFrameCount() const noexcept {
        return dropped_frames_.load(std::memory_order_relaxed);
    }

private:
    AudioFrame maybeApplyNoiseCancellation(const AudioFrame& frame);

    Options options_;
    std::mutex binding_mutex_;
    std::weak_ptr<Track> bound_track_;
    Track::AudioFrameSubscription audio_subscription_;
    Participant::TrackPublicationSubscription participant_subscription_;

    std::mutex filter_mutex_;
    int filter_sample_rate_{0};
    int filter_num_channels_{0};
    AudioFilterStreamInfo filter_stream_info_;
    std::vector<std::unique_ptr<AudioFilterSession>> filter_sessions_;

    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<AudioFrameEvent> queue_;
    std::atomic<std::uint64_t> dropped_frames_{0};
    bool closed_{false};
};

} // namespace livekit
