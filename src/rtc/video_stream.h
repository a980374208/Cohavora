// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <deque>
#include <mutex>
#include <condition_variable>
#include "video_frame.h"
#include "video_source.h"
#include "participant.h"
#include "track.h"

namespace livekit {

struct VideoFrameEvent {
    VideoFrame frame;
    std::int64_t timestamp_us{0};
    VideoRotation rotation{VideoRotation::VIDEO_ROTATION_0};
    std::optional<VideoFrameMetadata> metadata;
};

class VideoStream : public std::enable_shared_from_this<VideoStream> {
public:
    static constexpr std::size_t kDefaultCapacity = 8;

    struct Options {
        std::size_t capacity{kDefaultCapacity}; // 0 = unbounded queue, non-zero = ring-buffer overwrite
        VideoBufferType format{VideoBufferType::RGBA};
    };

    static std::shared_ptr<VideoStream> fromTrack(const std::shared_ptr<Track>& track);
    static std::shared_ptr<VideoStream> fromTrack(const std::shared_ptr<Track>& track, const Options& options);
    static std::shared_ptr<VideoStream> fromParticipant(
        Participant& participant,
        TrackSource track_source);
    static std::shared_ptr<VideoStream> fromParticipant(
        Participant& participant,
        TrackSource track_source,
        const Options& options);
    static std::shared_ptr<VideoStream> fromParticipant(
        const std::shared_ptr<Participant>& participant,
        TrackSource track_source);
    static std::shared_ptr<VideoStream> fromParticipant(
        const std::shared_ptr<Participant>& participant,
        TrackSource track_source,
        const Options& options);

    explicit VideoStream(const Options& options);
    virtual ~VideoStream();

    VideoStream(const VideoStream&) = delete;
    VideoStream& operator=(const VideoStream&) = delete;

    bool read(VideoFrameEvent& event);
    void pushFrame(const VideoFrame& frame, const VideoCaptureOptions& options);
    void close();
    std::uint64_t droppedFrameCount() const noexcept {
        return dropped_frames_.load(std::memory_order_relaxed);
    }

private:
    void BindTrack(const std::shared_ptr<Track>& track);

    Options options_;
    std::mutex binding_mutex_;
    std::weak_ptr<Track> bound_track_;
    Track::VideoFrameSubscription video_subscription_;
    Track::I420VideoFrameSubscription i420_subscription_;
    Participant::TrackPublicationSubscription participant_subscription_;

    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<VideoFrameEvent> queue_;
    std::atomic<std::uint64_t> dropped_frames_{0};
    bool closed_{false};
};

} // namespace livekit
