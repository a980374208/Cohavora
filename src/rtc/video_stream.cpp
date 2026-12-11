// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "video_stream.h"
#include "render/owned_i420_frame.h"
#include <cstring>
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

void VideoStream::BindTrack(const std::shared_ptr<Track>& track) {
    if (!track) return;
    std::weak_ptr<VideoStream> weak_stream = weak_from_this();
    auto sub = track->subscribeVideoFrames([weak_stream](const VideoFrame& frame, const VideoCaptureOptions& opts) {
        if (auto locked = weak_stream.lock()) {
            locked->pushFrame(frame, opts);
        }
    });
    auto i420_sub = track->subscribeI420VideoFrames([weak_stream](render::OwnedI420Frame::Ptr i420) {
        auto locked = weak_stream.lock();
        if (!locked || !i420 || i420->width() <= 0 || i420->height() <= 0) return;
        const int w = i420->width();
        const int h = i420->height();
        const int cw = i420->chroma_width();
        const int ch = i420->chroma_height();
        std::vector<uint8_t> packed(
            static_cast<size_t>(w) * h + 2 * static_cast<size_t>(cw) * ch);
        uint8_t* dst = packed.data();
        for (int r = 0; r < h; ++r) {
            std::memcpy(dst + static_cast<size_t>(r) * w,
                        i420->data_y() + static_cast<size_t>(r) * i420->stride_y(),
                        static_cast<size_t>(w));
        }
        uint8_t* dst_u = dst + static_cast<size_t>(w) * h;
        uint8_t* dst_v = dst_u + static_cast<size_t>(cw) * ch;
        for (int r = 0; r < ch; ++r) {
            std::memcpy(dst_u + static_cast<size_t>(r) * cw,
                        i420->data_u() + static_cast<size_t>(r) * i420->stride_u(),
                        static_cast<size_t>(cw));
            std::memcpy(dst_v + static_cast<size_t>(r) * cw,
                        i420->data_v() + static_cast<size_t>(r) * i420->stride_v(),
                        static_cast<size_t>(cw));
        }
        VideoFrame vf(w, h, VideoBufferType::I420, std::move(packed));
        VideoCaptureOptions opts;
        opts.timestamp_us = i420->timestamp_us();
        opts.rotation = i420->rotation();
        opts.metadata = i420->render_metadata().packet_metadata;
        locked->pushFrame(vf, opts);
    });
    bool attached = false;
    Track::VideoFrameSubscription retired_video;
    Track::I420VideoFrameSubscription retired_i420;
    {
        std::lock_guard<std::mutex> bind_lock(binding_mutex_);
        std::lock_guard<std::mutex> lock(mutex_);
        if (!closed_) {
            bound_track_ = track;
            retired_video = std::exchange(video_subscription_, std::move(sub));
            retired_i420 = std::exchange(i420_subscription_, std::move(i420_sub));
            attached = true;
        }
    }
    retired_video.reset();
    retired_i420.reset();
    if (!attached) {
        sub.reset();
        i420_sub.reset();
    }
}

std::shared_ptr<VideoStream> VideoStream::fromTrack(const std::shared_ptr<Track>& track, const Options& options) {
    auto stream = std::make_shared<VideoStream>(options);
    stream->BindTrack(track);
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
            if (locked->bound_track_.lock() == track &&
                (locked->video_subscription_.active() || locked->i420_subscription_.active())) {
                return;
            }
        }
        locked->BindTrack(track);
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
        dropped_frames_.fetch_add(1, std::memory_order_relaxed);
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
    Track::I420VideoFrameSubscription retired_i420;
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
        retired_i420 = std::move(i420_subscription_);
        retired_pub = std::move(participant_subscription_);
    }
    retired_video.reset();
    retired_i420.reset();
    retired_pub.reset();
}

} // namespace livekit
