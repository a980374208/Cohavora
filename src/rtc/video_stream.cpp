// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "video_stream.h"
#include <utility>

namespace livekit {

VideoStream::VideoStream(const Options& options)
    : options_(options) {}

VideoStream::~VideoStream() {
    close();
}

std::shared_ptr<VideoStream> VideoStream::fromTrack(const std::shared_ptr<Track>& track) {
    return fromTrack(track, Options{});
}

std::shared_ptr<VideoStream> VideoStream::fromTrack(const std::shared_ptr<Track>& track, const Options& options) {
    auto stream = std::make_shared<VideoStream>(options);
    if (track) {
        std::weak_ptr<VideoStream> weak_stream = stream;
        auto sub = track->subscribeVideoFrames([weak_stream](const VideoFrame& frame, const VideoCaptureOptions& opts) {
            if (auto locked = weak_stream.lock()) {
                locked->pushFrame(frame, opts);
            }
        });
        bool attached = false;
        Track::VideoFrameSubscription retired_video;
        {
            std::lock_guard<std::mutex> bind_lock(stream->binding_mutex_);
            std::lock_guard<std::mutex> lock(stream->mutex_);
            if (!stream->closed_) {
                stream->bound_track_ = track;
                retired_video = std::exchange(stream->video_subscription_, std::move(sub));
                attached = true;
            }
        }
        retired_video.reset();
        if (!attached) {
            sub.reset();
        }
    }
    return stream;
}

std::shared_ptr<VideoStream> VideoStream::fromParticipant(
    Participant& participant,
    TrackSource track_source) {
    return fromParticipant(participant, track_source, Options{});
}

std::shared_ptr<VideoStream> VideoStream::fromParticipant(
    Participant& participant,
    TrackSource track_source,
    const Options& options) {
    auto stream = std::make_shared<VideoStream>(options);
    std::weak_ptr<VideoStream> weak_stream = stream;

    auto bind_matching_track = [weak_stream, track_source](
                                   const std::shared_ptr<TrackPublication>& pub,
                                   const std::shared_ptr<Track>& track) {
        auto locked = weak_stream.lock();
        if (!locked || !track || track->kind() != TrackKind::Video) {
            return;
        }
        if (track_source != TrackSource::Unknown && track->source() != track_source) {
            return;
        }
        {
            std::lock_guard<std::mutex> bind_lock(locked->binding_mutex_);
            std::lock_guard<std::mutex> lock(locked->mutex_);
            if (locked->closed_) return;
            if (locked->bound_track_.lock() == track && locked->video_subscription_.active()) {
                return;
            }
        }
        auto sub = track->subscribeVideoFrames([weak_stream](const VideoFrame& frame, const VideoCaptureOptions& opts) {
            if (auto s = weak_stream.lock()) {
                s->pushFrame(frame, opts);
            }
        });
        bool attached = false;
        Track::VideoFrameSubscription retired_video;
        {
            std::lock_guard<std::mutex> bind_lock(locked->binding_mutex_);
            std::lock_guard<std::mutex> lock(locked->mutex_);
            if (!locked->closed_) {
                locked->bound_track_ = track;
                retired_video = std::exchange(locked->video_subscription_, std::move(sub));
                attached = true;
            }
        }
        retired_video.reset();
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
        if (pub && pub->track() && pub->track()->kind() == TrackKind::Video &&
            (track_source == TrackSource::Unknown || pub->track()->source() == track_source)) {
            bind_matching_track(pub, pub->track());
            break;
        }
    }
    return stream;
}

std::shared_ptr<VideoStream> VideoStream::fromParticipant(
    const std::shared_ptr<Participant>& participant,
    TrackSource track_source) {
    return fromParticipant(participant, track_source, Options{});
}

std::shared_ptr<VideoStream> VideoStream::fromParticipant(
    const std::shared_ptr<Participant>& participant,
    TrackSource track_source,
    const Options& options) {
    if (!participant) {
        return std::make_shared<VideoStream>(options);
    }
    return fromParticipant(*participant, track_source, options);
}

void VideoStream::pushFrame(const VideoFrame& frame, const VideoCaptureOptions& options) {
    {
        std::unique_lock<std::mutex> lock(mutex_);
        if (closed_) return;
    }

    VideoFrame delivered = frame;
    if (frame.type() != options_.format && frame.width() > 0 && frame.height() > 0) {
        try {
            delivered = frame.convert(options_.format);
        } catch (...) {
            return;
        }
    }

    std::unique_lock<std::mutex> lock(mutex_);
    if (closed_) return;

    VideoFrameEvent ev;
    ev.frame = std::move(delivered);
    ev.timestamp_us = options.timestamp_us;
    ev.rotation = options.rotation;
    ev.metadata = options.metadata;

    if (options_.capacity > 0 && queue_.size() >= options_.capacity) {
        queue_.pop_front();
    }

    queue_.push_back(std::move(ev));
    cv_.notify_one();
}

bool VideoStream::read(VideoFrameEvent& event) {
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

void VideoStream::close() {
    Track::VideoFrameSubscription retired_video;
    Participant::TrackPublicationSubscription retired_pub;
    {
        std::lock_guard<std::mutex> bind_lock(binding_mutex_);
        std::lock_guard<std::mutex> lock(mutex_);
        if (!closed_) {
            closed_ = true;
            cv_.notify_all();
        }
        bound_track_.reset();
        retired_video = std::move(video_subscription_);
        retired_pub = std::move(participant_subscription_);
    }
    retired_video.reset();
    retired_pub.reset();
}

} // namespace livekit
