// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "rtc/encoded_video_source.h"
#include "rtc/webrtc_manager.h"

#include "api/make_ref_counted.h"
#include "api/video/encoded_image.h"
#include "api/video/i420_buffer.h"
#include "modules/video_coding/codecs/interface/common_constants.h"
#include "modules/video_coding/include/video_codec_interface.h"
#include "modules/video_coding/include/video_error_codes.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <deque>
#include <mutex>
#include <utility>

namespace livekit {

namespace detail {

class EncodedFeedbackQueue final {
public:
    explicit EncodedFeedbackQueue(std::size_t capacity = EncodedVideoSource::kMaxFeedbackQueueSize)
        : capacity_(std::max<std::size_t>(1, capacity)) {}

    void Push(EncodedVideoFeedback feedback) {
        std::lock_guard lock(mutex_);
        if (queue_.size() >= capacity_) {
            queue_.pop_front();
            ++dropped_;
        }
        queue_.push_back(std::move(feedback));
    }

    std::optional<EncodedVideoFeedback> Take() {
        std::lock_guard lock(mutex_);
        if (queue_.empty()) {
            return std::nullopt;
        }
        auto item = std::move(queue_.front());
        queue_.pop_front();
        return item;
    }

    std::size_t Size() const noexcept {
        std::lock_guard lock(mutex_);
        return queue_.size();
    }

    std::uint64_t Dropped() const noexcept {
        std::lock_guard lock(mutex_);
        return dropped_;
    }

private:
    const std::size_t capacity_;
    mutable std::mutex mutex_;
    std::deque<EncodedVideoFeedback> queue_;
    std::uint64_t dropped_ = 0;
};

} // namespace detail

namespace {

constexpr int kMaxDimension = 65535;

webrtc::VideoCodecType CodecTypeFromName(std::string_view name) {
    const auto normalized = EncodedVideoSource::NormalizeCodecName(name);
    if (normalized == "h264") return webrtc::kVideoCodecH264;
    if (normalized == "h265") return webrtc::kVideoCodecH265;
    if (normalized == "vp8") return webrtc::kVideoCodecVP8;
    if (normalized == "vp9") return webrtc::kVideoCodecVP9;
    if (normalized == "av1") return webrtc::kVideoCodecAV1;
    return webrtc::kVideoCodecGeneric;
}

class PreEncodedVideoFrameBuffer : public webrtc::VideoFrameBuffer {
public:
    PreEncodedVideoFrameBuffer(
        int width,
        int height,
        std::string codec_name,
        webrtc::VideoCodecType codec_type,
        std::vector<std::uint8_t> bitstream,
        bool is_key_frame,
        std::uint32_t rtp_timestamp,
        std::weak_ptr<detail::EncodedFeedbackQueue> feedback_queue)
        : admission_{bitstream.size(), is_key_frame}
        , width_(width)
        , height_(height)
        , codec_name_(std::move(codec_name))
        , codec_type_(codec_type)
        , encoded_data_(webrtc::EncodedImageBuffer::Create(bitstream.data(), bitstream.size()))
        , is_key_frame_(is_key_frame)
        , rtp_timestamp_(rtp_timestamp)
        , feedback_queue_(std::move(feedback_queue)) {}

    detail::EncodedAdmission admission_;
    Type type() const override { return Type::kNative; }
    int width() const override { return width_; }
    int height() const override { return height_; }
    std::string storage_representation() const override {
        return kPreEncodedVideoStorageRepresentation;
    }

    webrtc::scoped_refptr<webrtc::I420BufferInterface> ToI420() override {
        auto fallback = webrtc::I420Buffer::Create(width_, height_);
        if (!fallback) return nullptr;
        for (int row = 0; row < fallback->height(); ++row) {
            std::memset(fallback->MutableDataY() + row * fallback->StrideY(), 0, fallback->width());
        }
        const int cw = fallback->ChromaWidth();
        const int ch = fallback->ChromaHeight();
        for (int row = 0; row < ch; ++row) {
            std::memset(fallback->MutableDataU() + row * fallback->StrideU(), 128, cw);
            std::memset(fallback->MutableDataV() + row * fallback->StrideV(), 128, cw);
        }
        return fallback;
    }

    const std::string& codec_name() const noexcept { return codec_name_; }
    webrtc::VideoCodecType codec_type() const noexcept { return codec_type_; }
    webrtc::scoped_refptr<webrtc::EncodedImageBufferInterface> encoded_data() const noexcept {
        return encoded_data_;
    }
    bool is_key_frame() const noexcept { return is_key_frame_; }
    std::uint32_t rtp_timestamp() const noexcept { return rtp_timestamp_; }
    std::weak_ptr<detail::EncodedFeedbackQueue> feedback_queue() const noexcept {
        return feedback_queue_;
    }

private:
    int width_;
    int height_;
    std::string codec_name_;
    webrtc::VideoCodecType codec_type_;
    webrtc::scoped_refptr<webrtc::EncodedImageBufferInterface> encoded_data_;
    bool is_key_frame_;
    std::uint32_t rtp_timestamp_;
    std::weak_ptr<detail::EncodedFeedbackQueue> feedback_queue_;
};

class PreEncodedVideoEncoderFactory final : public webrtc::VideoEncoderFactory {
public:
    explicit PreEncodedVideoEncoderFactory(
        std::weak_ptr<EncodedVideoSource> bound_source)
        : bound_source_(std::move(bound_source)) {}

    std::vector<webrtc::SdpVideoFormat> GetSupportedFormats() const override {
        std::vector<webrtc::SdpVideoFormat> formats{
            webrtc::SdpVideoFormat("VP8"),
            webrtc::SdpVideoFormat("H264"),
            webrtc::SdpVideoFormat("VP9"),
            webrtc::SdpVideoFormat::AV1Profile0(),
            webrtc::SdpVideoFormat("H265", webrtc::CodecParameterMap{
                {"profile-id", "1"}, {"tier-flag", "0"},
                {"level-id", "153"}, {"tx-mode", "SRST"}}),
        };
        formats[2].scalability_modes = {webrtc::ScalabilityMode::kL1T1};
        formats[3].scalability_modes = {webrtc::ScalabilityMode::kL1T1};
        formats[4].scalability_modes = {webrtc::ScalabilityMode::kL1T1};
        return formats;
    }

    CodecSupport QueryCodecSupport(
        const webrtc::SdpVideoFormat& format,
        std::optional<std::string> scalability_mode) const override {
        const auto codec = CodecTypeFromName(format.name);
        if (codec == webrtc::kVideoCodecGeneric) return {};
        if (scalability_mode.has_value() && *scalability_mode != "L1T1") {
            return {};
        }
        return {.is_supported = true};
    }

    std::unique_ptr<webrtc::VideoEncoder> Create(
        const webrtc::Environment&,
        const webrtc::SdpVideoFormat& format) override {
        if (CodecTypeFromName(format.name) == webrtc::kVideoCodecGeneric) {
            return nullptr;
        }
        return CreatePassThroughVideoEncoder(format, bound_source_);
    }

private:
    std::weak_ptr<EncodedVideoSource> bound_source_;
};

} // namespace

detail::EncodedAdmission* detail::AccessUnitAdmission(const VideoFrame& frame) {
    if (!frame.hasNativeBuffer()) return nullptr;
    auto buffer = frame.videoFrameBuffer();
    auto* encoded = dynamic_cast<PreEncodedVideoFrameBuffer*>(buffer.get());
    return encoded ? &encoded->admission_ : nullptr;
}

std::string EncodedVideoSource::NormalizeCodecName(std::string_view codec) {
    std::string normalized;
    normalized.reserve(codec.size());
    for (unsigned char ch : codec) {
        if (!std::isspace(ch)) {
            normalized.push_back(static_cast<char>(std::tolower(ch)));
        }
    }
    constexpr std::string_view kVideoPrefix = "video/";
    if (normalized.rfind(kVideoPrefix, 0) == 0) {
        normalized.erase(0, kVideoPrefix.size());
    }
    if (normalized == "h264" || normalized == "h265" ||
        normalized == "vp8" || normalized == "vp9" ||
        normalized == "av1") {
        return normalized;
    }
    return {};
}

std::shared_ptr<EncodedVideoSource> EncodedVideoSource::Create(
    int width,
    int height,
    std::string codec_name) {
    if (width < 1 || height < 1 || width > kMaxDimension || height > kMaxDimension) {
        return nullptr;
    }
    auto normalized = NormalizeCodecName(codec_name);
    if (normalized.empty()) {
        return nullptr;
    }
    return std::make_shared<EncodedVideoSource>(width, height, std::move(normalized));
}

EncodedVideoSource::EncodedVideoSource(
    int width,
    int height,
    std::string normalized_codec)
    : VideoSource(width, height)
    , codec_name_(std::move(normalized_codec))
    , feedback_queue_(std::make_shared<detail::EncodedFeedbackQueue>(kMaxFeedbackQueueSize)) {
    detail::RegisterActivePreEncodedCodec(codec_name_);
}

EncodedVideoSource::~EncodedVideoSource() {
    detail::UnregisterActivePreEncodedCodec(codec_name_);
}

bool EncodedVideoSource::PushEncodedFrame(EncodedVideoPacket packet) {
    return TryPushEncodedFrame(std::move(packet)) == EncodedPushResult::Accepted;
}

void EncodedVideoSource::RejectAccessUnit() {
    // Rejections before fanout affect every subscriber. Ask once per gap.
    if (missing_units_.fetch_add(1) == 0) {
        EncodedVideoFeedback feedback;
        feedback.request_key_frame = true;
        PushFeedback(std::move(feedback));
    }
}

EncodedPushResult EncodedVideoSource::TryPushEncodedFrame(EncodedVideoPacket packet) {
    if (packet.data.empty()) return EncodedPushResult::Invalid;
    if (packet.metadata && packet.metadata->user_data &&
        packet.metadata->user_data->size() > VideoFrameMetadata::kMaxUserDataBytes) {
        RejectAccessUnit();
        return EncodedPushResult::Invalid;
    }
    if (packet.data.size() > kMaxPendingBytes) {
        RejectAccessUnit();
        return EncodedPushResult::QueueFull;
    }
    auto missing = missing_units_.load();
    if (missing && !packet.is_key_frame) return EncodedPushResult::WaitingForKey;
    const auto [default_w, default_h] = dimensions();
    const int frame_w = packet.encoded_width > 0 ? packet.encoded_width : default_w;
    const int frame_h = packet.encoded_height > 0 ? packet.encoded_height : default_h;
    if (frame_w < 1 || frame_h < 1 || frame_w > kMaxDimension || frame_h > kMaxDimension) {
        RejectAccessUnit();
        return EncodedPushResult::Invalid;
    }
    const auto codec_type = CodecTypeFromName(codec_name_);
    if (codec_type == webrtc::kVideoCodecGeneric) {
        return EncodedPushResult::Invalid;
    }
    const std::uint32_t rtp_ts = packet.rtp_timestamp != 0
        ? packet.rtp_timestamp
        : static_cast<std::uint32_t>((static_cast<std::int64_t>(packet.timestamp_us) * 90) / 1000);

    auto native_buffer = webrtc::make_ref_counted<PreEncodedVideoFrameBuffer>(
        frame_w,
        frame_h,
        codec_name_,
        codec_type,
        std::move(packet.data),
        packet.is_key_frame,
        rtp_ts,
        feedback_queue_);

    VideoFrame frame(native_buffer, VideoBufferType::NV12);
    VideoCaptureOptions options;
    options.timestamp_us = packet.timestamp_us;
    options.rotation = packet.rotation;
    options.metadata = std::move(packet.metadata);
    if (!CaptureAndDeliver(frame, options, true)) {
        RejectAccessUnit();
        return EncodedPushResult::WaitingForKey;
    }
    const auto result = native_buffer->admission_.result.load(std::memory_order_relaxed);
    if (missing && result == EncodedPushResult::Accepted)
        missing_units_.compare_exchange_strong(missing, 0);
    return result;
}

void EncodedVideoSource::PushFeedback(EncodedVideoFeedback feedback) {
    if (feedback_queue_) {
        feedback_queue_->Push(std::move(feedback));
    }
}

std::optional<EncodedVideoFeedback> EncodedVideoSource::TakeFeedback() {
    return feedback_queue_ ? feedback_queue_->Take() : std::nullopt;
}

std::size_t EncodedVideoSource::pending_feedback_count() const noexcept {
    return feedback_queue_ ? feedback_queue_->Size() : 0;
}

std::uint64_t EncodedVideoSource::dropped_feedback_count() const noexcept {
    return feedback_queue_ ? feedback_queue_->Dropped() : 0;
}

PassThroughVideoEncoder::PassThroughVideoEncoder(
    const webrtc::SdpVideoFormat& format,
    std::weak_ptr<EncodedVideoSource> bound_source)
    : format_(format)
    , codec_type_(CodecTypeFromName(format.name))
    , bound_source_(std::move(bound_source)) {
    if (auto src = bound_source_.lock()) {
        cached_feedback_queue_ = src->feedback_queue();
    }
}

int PassThroughVideoEncoder::InitEncode(
    const webrtc::VideoCodec* codec_settings,
    const Settings&) {
    if (!codec_settings || codec_type_ == webrtc::kVideoCodecGeneric ||
        codec_settings->codecType != codec_type_ ||
        codec_settings->width < 1 || codec_settings->height < 1) {
        return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
    }
    std::lock_guard lock(mutex_);
    initialized_ = true;
    return WEBRTC_VIDEO_CODEC_OK;
}

int32_t PassThroughVideoEncoder::RegisterEncodeCompleteCallback(
    webrtc::EncodedImageCallback* callback) {
    std::lock_guard lock(mutex_);
    callback_ = callback;
    return WEBRTC_VIDEO_CODEC_OK;
}

int32_t PassThroughVideoEncoder::Release() {
    std::lock_guard lock(mutex_);
    initialized_ = false;
    callback_ = nullptr;
    return WEBRTC_VIDEO_CODEC_OK;
}

int32_t PassThroughVideoEncoder::Encode(
    const webrtc::VideoFrame& frame,
    const std::vector<webrtc::VideoFrameType>* frame_types) {
    webrtc::EncodedImageCallback* callback = nullptr;
    {
        std::lock_guard lock(mutex_);
        if (!initialized_ || !callback_) {
            return WEBRTC_VIDEO_CODEC_UNINITIALIZED;
        }
        callback = callback_;
    }

    auto buffer = frame.video_frame_buffer();
    if (!buffer || buffer->type() != webrtc::VideoFrameBuffer::Type::kNative ||
        buffer->storage_representation() != kPreEncodedVideoStorageRepresentation) {
        return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
    }

    const auto* pre_encoded = dynamic_cast<const PreEncodedVideoFrameBuffer*>(buffer.get());
    if (!pre_encoded || !pre_encoded->encoded_data() || pre_encoded->encoded_data()->size() == 0) {
        return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
    }

    std::shared_ptr<detail::EncodedFeedbackQueue> feedback_queue;
    {
        std::lock_guard lock(mutex_);
        if (cached_feedback_queue_.expired()) {
            cached_feedback_queue_ = pre_encoded->feedback_queue();
        }
        feedback_queue = cached_feedback_queue_.lock();
    }
    if (!feedback_queue) {
        if (auto src = bound_source_.lock()) {
            feedback_queue = src->feedback_queue();
        }
    }

    if (frame_types) {
        const bool key_requested = std::any_of(
            frame_types->begin(),
            frame_types->end(),
            [](webrtc::VideoFrameType t) { return t == webrtc::VideoFrameType::kVideoFrameKey; });
        if (key_requested && feedback_queue) {
            EncodedVideoFeedback fb;
            fb.request_key_frame = true;
            feedback_queue->Push(std::move(fb));
        }
    }

    if (pre_encoded->codec_type() != codec_type_) {
        return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
    }

    webrtc::EncodedImage encoded;
    encoded.SetEncodedData(pre_encoded->encoded_data());
    encoded._encodedWidth = static_cast<std::uint32_t>(pre_encoded->width());
    encoded._encodedHeight = static_cast<std::uint32_t>(pre_encoded->height());
    encoded.SetRtpTimestamp(
        frame.rtp_timestamp() != 0 ? frame.rtp_timestamp() : pre_encoded->rtp_timestamp());
    encoded.capture_time_ms_ = frame.timestamp_us() / 1000;
    encoded._frameType = pre_encoded->is_key_frame()
        ? webrtc::VideoFrameType::kVideoFrameKey
        : webrtc::VideoFrameType::kVideoFrameDelta;
    encoded.rotation_ = frame.rotation();

    webrtc::CodecSpecificInfo codec_info;
    codec_info.codecType = codec_type_;
    codec_info.end_of_picture = true;
    std::memset(&codec_info.codecSpecific, 0, sizeof(codec_info.codecSpecific));
    switch (codec_type_) {
    case webrtc::kVideoCodecH264:
        codec_info.codecSpecific.H264.packetization_mode =
            webrtc::H264PacketizationMode::NonInterleaved;
        codec_info.codecSpecific.H264.temporal_idx = webrtc::kNoTemporalIdx;
        codec_info.codecSpecific.H264.base_layer_sync = false;
        codec_info.codecSpecific.H264.idr_frame = pre_encoded->is_key_frame();
        break;
    case webrtc::kVideoCodecVP8:
        codec_info.codecSpecific.VP8.nonReference = false;
        codec_info.codecSpecific.VP8.temporalIdx = webrtc::kNoTemporalIdx;
        codec_info.codecSpecific.VP8.layerSync = false;
        codec_info.codecSpecific.VP8.keyIdx = webrtc::kNoKeyIdx;
        break;
    case webrtc::kVideoCodecVP9:
        codec_info.codecSpecific.VP9.first_frame_in_picture = true;
        codec_info.codecSpecific.VP9.inter_pic_predicted = !pre_encoded->is_key_frame();
        codec_info.codecSpecific.VP9.temporal_idx = webrtc::kNoTemporalIdx;
        codec_info.codecSpecific.VP9.num_spatial_layers = 1;
        codec_info.codecSpecific.VP9.first_active_layer = 0;
        codec_info.codecSpecific.VP9.spatial_layer_resolution_present =
            pre_encoded->is_key_frame();
        if (pre_encoded->is_key_frame()) {
            codec_info.codecSpecific.VP9.width[0] =
                static_cast<std::uint16_t>(pre_encoded->width());
            codec_info.codecSpecific.VP9.height[0] =
                static_cast<std::uint16_t>(pre_encoded->height());
        }
        break;
    default:
        break;
    }

    const auto result = callback->OnEncodedImage(encoded, &codec_info);
    return result.error == webrtc::EncodedImageCallback::Result::OK
        ? WEBRTC_VIDEO_CODEC_OK
        : WEBRTC_VIDEO_CODEC_ERROR;
}

void PassThroughVideoEncoder::SetRates(const RateControlParameters& parameters) {
    std::shared_ptr<detail::EncodedFeedbackQueue> feedback_queue;
    {
        std::lock_guard lock(mutex_);
        feedback_queue = cached_feedback_queue_.lock();
    }
    if (!feedback_queue) {
        if (auto src = bound_source_.lock()) {
            feedback_queue = src->feedback_queue();
        }
    }
    if (!feedback_queue) {
        return;
    }
    EncodedVideoFeedback fb;
    fb.target_bitrate_bps = parameters.bitrate.get_sum_bps();
    if (parameters.framerate_fps > 0.0) {
        fb.target_fps = parameters.framerate_fps;
    }
    feedback_queue->Push(std::move(fb));
}

webrtc::VideoEncoder::EncoderInfo PassThroughVideoEncoder::GetEncoderInfo() const {
    EncoderInfo info;
    info.implementation_name = "CohavoraPreEncodedPassThrough";
    info.supports_native_handle = true;
    info.has_trusted_rate_controller = true;
    info.scaling_settings = ScalingSettings::kOff;
    info.is_hardware_accelerated = false;
    info.supports_simulcast = false;
    return info;
}

std::unique_ptr<webrtc::VideoEncoder> CreatePassThroughVideoEncoder(
    const webrtc::SdpVideoFormat& format,
    std::weak_ptr<EncodedVideoSource> bound_source) {
    if (CodecTypeFromName(format.name) == webrtc::kVideoCodecGeneric) {
        return nullptr;
    }
    return std::make_unique<PassThroughVideoEncoder>(format, std::move(bound_source));
}

std::unique_ptr<webrtc::VideoEncoderFactory> CreatePreEncodedVideoEncoderFactory(
    std::weak_ptr<EncodedVideoSource> bound_source) {
    return std::make_unique<PreEncodedVideoEncoderFactory>(std::move(bound_source));
}

} // namespace livekit
