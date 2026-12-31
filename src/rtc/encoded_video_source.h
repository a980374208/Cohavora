// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "rtc/video_source.h"
#include "api/video/video_codec_type.h"
#include "api/video/video_frame.h"
#include "api/video/video_frame_buffer.h"
#include "api/video_codecs/sdp_video_format.h"
#include "api/video_codecs/video_encoder.h"
#include "api/video_codecs/video_encoder_factory.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace livekit {

inline constexpr char kPreEncodedVideoStorageRepresentation[] = "cohavora-pre-encoded";

enum class EncodedPushResult { Accepted, Invalid, QueueFull, WaitingForKey };

namespace detail {
class EncodedFeedbackQueue;

// Each native access unit owns its admission receipt. Capture delivers to
// subscribers synchronously; one rejection must survive all later observers.
struct EncodedAdmission {
    std::size_t bytes;
    bool key;
    std::atomic<EncodedPushResult> result{EncodedPushResult::Accepted};
};
EncodedAdmission* AccessUnitAdmission(const VideoFrame& frame);
} // namespace detail

/// External hardware-encoded frame payload injected into EncodedVideoSource.
struct EncodedVideoPacket {
    std::vector<std::uint8_t> data;
    std::int64_t timestamp_us = 0;
    /// Optional 90kHz RTP timestamp. If 0, derived from timestamp_us.
    std::uint32_t rtp_timestamp = 0;
    bool is_key_frame = false;
    int encoded_width = 0;
    int encoded_height = 0;
    VideoRotation rotation = VideoRotation::VIDEO_ROTATION_0;
    std::optional<VideoFrameMetadata> metadata;
};

/// Feedback emitted by WebRTC BWE / RTCP PLI/FIR back to external encoder hardware.
struct EncodedVideoFeedback {
    bool request_key_frame = false;
    std::optional<std::uint32_t> target_bitrate_bps;
    std::optional<double> target_fps;
};

/// Pass-through VideoSource carrying already-encoded Annex-B / IVF / OBU bitstreams
/// through Cohavora's WebRTC pipeline via a kNative VideoFrameBuffer.
class EncodedVideoSource final : public VideoSource {
public:
    static constexpr std::size_t kMaxFeedbackQueueSize = 32;
    static constexpr std::size_t kMaxPendingAccessUnits = 8;
    static constexpr std::size_t kMaxPendingBytes = 8 * 1024 * 1024;

    static std::string NormalizeCodecName(std::string_view codec);
    static std::shared_ptr<EncodedVideoSource> Create(
        int width,
        int height,
        std::string codec_name);

    EncodedVideoSource(int width, int height, std::string normalized_codec);
    ~EncodedVideoSource() override;

    EncodedVideoSource(const EncodedVideoSource&) = delete;
    EncodedVideoSource& operator=(const EncodedVideoSource&) = delete;

    const std::string& codec_name() const noexcept { return codec_name_; }

    /// Validates and wraps the encoded bitstream into a native VideoFrame,
    /// then delivers it to attached VideoSource sinks (such as RtcVideoSource).
    /// Success means admission, not remote delivery.
    bool PushEncodedFrame(EncodedVideoPacket packet);
    EncodedPushResult TryPushEncodedFrame(EncodedVideoPacket packet);
    // Also used by the C bridge to reject oversized input before copying.
    void RejectAccessUnit();

    /// Bounded feedback ring (capacity = kMaxFeedbackQueueSize, dropping oldest).
    void PushFeedback(EncodedVideoFeedback feedback);
    std::optional<EncodedVideoFeedback> TakeFeedback();
    std::size_t pending_feedback_count() const noexcept;
    std::uint64_t dropped_feedback_count() const noexcept;

    std::shared_ptr<detail::EncodedFeedbackQueue> feedback_queue() const noexcept {
        return feedback_queue_;
    }

private:
    std::string codec_name_;
    std::atomic<std::uint64_t> missing_units_{0};
    std::shared_ptr<detail::EncodedFeedbackQueue> feedback_queue_;
};

/// WebRTC VideoEncoder that unwraps `cohavora-pre-encoded` kNative VideoFrameBuffers
/// and emits EncodedImage directly without CPU pixel decode/re-encode.
class PassThroughVideoEncoder final : public webrtc::VideoEncoder {
public:
    explicit PassThroughVideoEncoder(
        const webrtc::SdpVideoFormat& format,
        std::weak_ptr<EncodedVideoSource> bound_source = {});
    ~PassThroughVideoEncoder() override = default;

    int InitEncode(
        const webrtc::VideoCodec* codec_settings,
        const Settings& settings) override;
    int32_t RegisterEncodeCompleteCallback(
        webrtc::EncodedImageCallback* callback) override;
    int32_t Release() override;
    int32_t Encode(
        const webrtc::VideoFrame& frame,
        const std::vector<webrtc::VideoFrameType>* frame_types) override;
    void SetRates(const RateControlParameters& parameters) override;
    EncoderInfo GetEncoderInfo() const override;

    webrtc::VideoCodecType codec_type() const noexcept { return codec_type_; }

private:
    webrtc::SdpVideoFormat format_;
    webrtc::VideoCodecType codec_type_;
    std::weak_ptr<EncodedVideoSource> bound_source_;
    std::weak_ptr<detail::EncodedFeedbackQueue> cached_feedback_queue_;

    mutable std::mutex mutex_;
    bool initialized_ = false;
    webrtc::EncodedImageCallback* callback_ = nullptr;
};

std::unique_ptr<webrtc::VideoEncoder> CreatePassThroughVideoEncoder(
    const webrtc::SdpVideoFormat& format,
    std::weak_ptr<EncodedVideoSource> bound_source = {});

std::unique_ptr<webrtc::VideoEncoderFactory> CreatePreEncodedVideoEncoderFactory(
    std::weak_ptr<EncodedVideoSource> bound_source = {});

} // namespace livekit
