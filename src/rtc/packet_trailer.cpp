// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "rtc/packet_trailer.h"

#include "api/make_ref_counted.h"

#include <algorithm>
#include <cstring>

#include "telemetry/sampled_frame_trace.h"

namespace livekit {
namespace {

constexpr uint8_t kXorMask = 0xFF;
constexpr size_t kTimestampTlvSize = 2 + 8;
constexpr size_t kFrameIdTlvSize = 2 + 4;

int64_t AlignCaptureTimestampToMsUs(int64_t capture_timestamp_us) noexcept {
    // WebRTC TransformableFrameInterface::CaptureTime() has millisecond precision.
    return (capture_timestamp_us / 1000) * 1000;
}

class StageForwardCallback : public webrtc::TransformedFrameCallback {
public:
    explicit StageForwardCallback(
        webrtc::scoped_refptr<webrtc::FrameTransformerInterface> next)
        : next_(std::move(next)) {}

    void OnTransformedFrame(
        std::unique_ptr<webrtc::TransformableFrameInterface> frame) override {
        if (next_ && frame) {
            next_->Transform(std::move(frame));
        }
    }

private:
    webrtc::scoped_refptr<webrtc::FrameTransformerInterface> next_;
};

class ChainedFrameTransformer : public webrtc::FrameTransformerInterface {
public:
    ChainedFrameTransformer(
        webrtc::scoped_refptr<webrtc::FrameTransformerInterface> first,
        webrtc::scoped_refptr<webrtc::FrameTransformerInterface> second)
        : first_(std::move(first)), second_(std::move(second)) {}

    void Transform(
        std::unique_ptr<webrtc::TransformableFrameInterface> frame) override {
        if (first_ && frame) {
            first_->Transform(std::move(frame));
        }
    }

    void RegisterTransformedFrameCallback(
        webrtc::scoped_refptr<webrtc::TransformedFrameCallback> callback) override {
        if (!first_ || !second_) return;
        second_->RegisterTransformedFrameCallback(std::move(callback));
        first_->RegisterTransformedFrameCallback(
            webrtc::make_ref_counted<StageForwardCallback>(second_));
    }

    void RegisterTransformedFrameSinkCallback(
        webrtc::scoped_refptr<webrtc::TransformedFrameCallback> callback,
        uint32_t ssrc) override {
        if (!first_ || !second_) return;
        second_->RegisterTransformedFrameSinkCallback(std::move(callback), ssrc);
        first_->RegisterTransformedFrameSinkCallback(
            webrtc::make_ref_counted<StageForwardCallback>(second_), ssrc);
    }

    void UnregisterTransformedFrameCallback() override {
        if (first_) first_->UnregisterTransformedFrameCallback();
        if (second_) second_->UnregisterTransformedFrameCallback();
    }

    void UnregisterTransformedFrameSinkCallback(uint32_t ssrc) override {
        if (first_) first_->UnregisterTransformedFrameSinkCallback(ssrc);
        if (second_) second_->UnregisterTransformedFrameSinkCallback(ssrc);
    }

private:
    webrtc::scoped_refptr<webrtc::FrameTransformerInterface> first_;
    webrtc::scoped_refptr<webrtc::FrameTransformerInterface> second_;
};

} // namespace

std::vector<uint8_t> AppendPacketTrailer(
    webrtc::ArrayView<const uint8_t> payload,
    const VideoFrameMetadata& metadata,
    const FrameMetadataFeatures& features) {
    const bool include_ts = features.user_timestamp && metadata.user_timestamp_us.has_value();
    const bool include_fid = features.frame_id && metadata.frame_id.has_value();
    const bool has_user_bytes = features.user_data &&
        metadata.user_data.has_value() && !metadata.user_data->empty();

    size_t tlv_bytes = 0;
    if (include_ts) tlv_bytes += kTimestampTlvSize;
    if (include_fid) tlv_bytes += kFrameIdTlvSize;

    size_t user_data_len = 0;
    if (has_user_bytes) {
        const size_t max_remaining = 255 - kPacketTrailerEnvelopeSize - tlv_bytes;
        if (max_remaining > 2) {
            user_data_len = std::min({
                metadata.user_data->size(),
                VideoFrameMetadata::kMaxUserDataBytes,
                max_remaining - 2,
            });
            tlv_bytes += 2 + user_data_len;
        }
    }

    if (tlv_bytes == 0) {
        return std::vector<uint8_t>(payload.begin(), payload.end());
    }

    const size_t trailer_len = tlv_bytes + kPacketTrailerEnvelopeSize;
    std::vector<uint8_t> out;
    out.reserve(payload.size() + trailer_len);
    out.insert(out.end(), payload.begin(), payload.end());

    if (include_ts) {
        const uint64_t ts = *metadata.user_timestamp_us;
        out.push_back(kPacketTrailerTagTimestampUs ^ kXorMask);
        out.push_back(8 ^ kXorMask);
        for (int shift = 56; shift >= 0; shift -= 8) {
            out.push_back(static_cast<uint8_t>(((ts >> shift) & 0xFFu) ^ kXorMask));
        }
    }

    if (include_fid) {
        const uint32_t fid = *metadata.frame_id;
        out.push_back(kPacketTrailerTagFrameId ^ kXorMask);
        out.push_back(4 ^ kXorMask);
        for (int shift = 24; shift >= 0; shift -= 8) {
            out.push_back(static_cast<uint8_t>(((fid >> shift) & 0xFFu) ^ kXorMask));
        }
    }

    if (user_data_len > 0) {
        out.push_back(kPacketTrailerTagUserData ^ kXorMask);
        out.push_back(static_cast<uint8_t>(user_data_len) ^ kXorMask);
        for (size_t i = 0; i < user_data_len; ++i) {
            out.push_back((*metadata.user_data)[i] ^ kXorMask);
        }
    }

    out.push_back(static_cast<uint8_t>(trailer_len) ^ kXorMask);
    out.insert(out.end(), std::begin(kPacketTrailerMagic), std::end(kPacketTrailerMagic));
    return out;
}

std::optional<VideoFrameMetadata> ExtractPacketTrailer(
    webrtc::ArrayView<const uint8_t> data,
    std::vector<uint8_t>& out_stripped) {
    if (data.size() < kPacketTrailerEnvelopeSize) {
        out_stripped.assign(data.begin(), data.end());
        return std::nullopt;
    }

    const uint8_t* magic_start = data.data() + data.size() - 4;
    if (std::memcmp(magic_start, kPacketTrailerMagic, 4) != 0) {
        out_stripped.assign(data.begin(), data.end());
        return std::nullopt;
    }

    const size_t trailer_len = static_cast<size_t>(data[data.size() - 5] ^ kXorMask);
    if (trailer_len < kPacketTrailerEnvelopeSize || trailer_len > data.size()) {
        out_stripped.assign(data.begin(), data.end());
        return std::nullopt;
    }

    const uint8_t* tlv_start = data.data() + data.size() - trailer_len;
    const size_t tlv_region_len = trailer_len - kPacketTrailerEnvelopeSize;
    VideoFrameMetadata meta;
    bool found_any = false;
    size_t pos = 0;
    while (pos + 2 <= tlv_region_len) {
        const uint8_t tag = tlv_start[pos] ^ kXorMask;
        const size_t len = static_cast<size_t>(tlv_start[pos + 1] ^ kXorMask);
        pos += 2;
        if (pos + len > tlv_region_len) {
            out_stripped.assign(data.begin(), data.end());
            return std::nullopt;
        }
        const uint8_t* val = tlv_start + pos;
        if (tag == kPacketTrailerTagTimestampUs && len == 8) {
            uint64_t ts = 0;
            for (size_t i = 0; i < 8; ++i) {
                ts = (ts << 8) | static_cast<uint64_t>(val[i] ^ kXorMask);
            }
            meta.user_timestamp_us = ts;
            found_any = true;
        } else if (tag == kPacketTrailerTagFrameId && len == 4) {
            uint32_t fid = 0;
            for (size_t i = 0; i < 4; ++i) {
                fid = (fid << 8) | static_cast<uint32_t>(val[i] ^ kXorMask);
            }
            meta.frame_id = fid;
            found_any = true;
        } else if (tag == kPacketTrailerTagUserData &&
                   len > 0 && len <= VideoFrameMetadata::kMaxUserDataBytes) {
            std::vector<uint8_t> bytes(len);
            for (size_t i = 0; i < len; ++i) {
                bytes[i] = val[i] ^ kXorMask;
            }
            meta.user_data = std::move(bytes);
            found_any = true;
        }
        pos += len;
    }

    if (pos != tlv_region_len || !found_any) {
        out_stripped.assign(data.begin(), data.end());
        return std::nullopt;
    }

    out_stripped.assign(data.begin(), data.end() - trailer_len);
    return meta;
}

PacketTrailerTransformer::PacketTrailerTransformer(
    Direction direction,
    FrameMetadataFeatures features)
    : direction_(direction), features_(features) {}

void PacketTrailerTransformer::Transform(
    std::unique_ptr<webrtc::TransformableFrameInterface> frame) {
    if (!frame) return;
    if (direction_ == Direction::kSend) {
        TransformSend(std::move(frame));
    } else {
        TransformReceive(std::move(frame));
    }
}

void PacketTrailerTransformer::TransformSend(
    std::unique_ptr<webrtc::TransformableFrameInterface> frame) {
    const uint32_t ssrc = frame->GetSsrc();
    if (enabled_.load(std::memory_order_acquire) && features_.any()) {
        const auto meta = LookupSendMetadata(*frame);
        if (!meta.empty()) {
            if (meta.frame_id)
                telemetry::sampled::recorder.OnTrailerOut(
                    ssrc, frame->GetTimestamp(), *meta.frame_id);
            const auto updated = AppendPacketTrailer(frame->GetData(), meta, features_);
            if (updated.size() != frame->GetData().size()) {
                frame->SetData(webrtc::ArrayView<const uint8_t>(updated));
            }
        }
    }
    if (auto cb = ResolveCallback(ssrc)) {
        cb->OnTransformedFrame(std::move(frame));
    }
}

void PacketTrailerTransformer::TransformReceive(
    std::unique_ptr<webrtc::TransformableFrameInterface> frame) {
    const uint32_t ssrc = frame->GetSsrc();
    if (enabled_.load(std::memory_order_acquire)) {
        const auto data = frame->GetData();
        if (data.size() >= kPacketTrailerEnvelopeSize &&
            std::memcmp(data.data() + data.size() - 4, kPacketTrailerMagic, 4) == 0) {
            std::vector<uint8_t> stripped;
            if (auto meta = ExtractPacketTrailer(data, stripped)) {
                frame->SetData(webrtc::ArrayView<const uint8_t>(stripped));
                const uint32_t rtp_ts = frame->GetTimestamp();
                if (meta->frame_id)
                    telemetry::sampled::recorder.OnTrailerIn(
                        ssrc, rtp_ts, *meta->frame_id);
                std::lock_guard<std::mutex> lock(recv_mutex_);
                if (active_recv_ssrc_ != 0 && active_recv_ssrc_ != ssrc) {
                    for (auto& slot : recv_slots_) {
                        if (slot.occupied && slot.ssrc != ssrc) {
                            slot.metadata = {};
                            slot.occupied = false;
                            if (recv_count_ > 0) --recv_count_;
                        }
                    }
                }
                active_recv_ssrc_ = ssrc;
                size_t existing_idx = kMaxMapEntries;
                size_t free_idx = kMaxMapEntries;
                size_t oldest_idx = 0;
                uint64_t oldest_seq = (std::numeric_limits<uint64_t>::max)();
                for (size_t i = 0; i < kMaxMapEntries; ++i) {
                    const auto& slot = recv_slots_[i];
                    if (!slot.occupied) {
                        if (free_idx == kMaxMapEntries) {
                            free_idx = i;
                        }
                        continue;
                    }
                    if (slot.rtp_timestamp == rtp_ts) {
                        existing_idx = i;
                        break;
                    }
                    if (slot.order_seq < oldest_seq) {
                        oldest_seq = slot.order_seq;
                        oldest_idx = i;
                    }
                }
                if (existing_idx != kMaxMapEntries) {
                    recv_slots_[existing_idx].metadata = std::move(*meta);
                    recv_slots_[existing_idx].ssrc = ssrc;
                } else {
                    const size_t target_idx = (free_idx != kMaxMapEntries) ? free_idx : oldest_idx;
                    if (!recv_slots_[target_idx].occupied) {
                        ++recv_count_;
                    }
                    recv_slots_[target_idx] = RecvSlot{
                        rtp_ts,
                        std::move(*meta),
                        ssrc,
                        ++recv_seq_,
                        true,
                    };
                }
            }
        }
    }
    if (auto cb = ResolveCallback(ssrc)) {
        cb->OnTransformedFrame(std::move(frame));
    }
}

void PacketTrailerTransformer::StoreSendMetadata(
    int64_t capture_timestamp_us,
    VideoFrameMetadata metadata) {
    if (metadata.empty()) return;
    const int64_t aligned_us = AlignCaptureTimestampToMsUs(capture_timestamp_us);
    std::lock_guard<std::mutex> lock(send_mutex_);
    bool updated = false;
    for (size_t offset = send_count_; offset > 0; --offset) {
        const size_t idx = (send_head_ + offset - 1) % kMaxMapEntries;
        if (send_slots_[idx].timestamp_us == aligned_us) {
            send_slots_[idx].metadata = std::move(metadata);
            updated = true;
            break;
        }
    }
    if (!updated) {
        if (send_count_ < kMaxMapEntries) {
            const size_t write_idx = (send_head_ + send_count_) % kMaxMapEntries;
            send_slots_[write_idx] = SendSlot{aligned_us, std::move(metadata)};
            ++send_count_;
        } else {
            send_slots_[send_head_] = SendSlot{aligned_us, std::move(metadata)};
            send_head_ = (send_head_ + 1) % kMaxMapEntries;
        }
    }
    auto prev_max = max_send_ts_us_.load(std::memory_order_relaxed);
    if (aligned_us > prev_max) {
        max_send_ts_us_.store(aligned_us, std::memory_order_release);
    }
    pending_send_count_.store(send_count_, std::memory_order_release);
}

std::optional<VideoFrameMetadata> PacketTrailerTransformer::LookupReceiveMetadata(
    uint32_t rtp_timestamp) {
    std::lock_guard<std::mutex> lock(recv_mutex_);
    if (recv_count_ == 0) {
        return std::nullopt;
    }
    for (auto& slot : recv_slots_) {
        if (slot.occupied && slot.rtp_timestamp == rtp_timestamp) {
            auto meta = std::move(slot.metadata);
            slot.metadata = {};
            slot.occupied = false;
            if (recv_count_ > 0) --recv_count_;
            return meta;
        }
    }
    return std::nullopt;
}

VideoFrameMetadata PacketTrailerTransformer::LookupSendMetadata(
    const webrtc::TransformableFrameInterface& frame) const {
    const auto capture_time = frame.CaptureTime();
    if (!capture_time.has_value()) {
        return {};
    }
    if (pending_send_count_.load(std::memory_order_acquire) == 0 ||
        capture_time->us() > max_send_ts_us_.load(std::memory_order_acquire)) {
        return {};
    }
    std::lock_guard<std::mutex> lock(send_mutex_);
    const int64_t target_us = capture_time->us();
    for (size_t offset = send_count_; offset > 0; --offset) {
        const size_t idx = (send_head_ + offset - 1) % kMaxMapEntries;
        if (send_slots_[idx].timestamp_us == target_us) {
            return send_slots_[idx].metadata;
        }
    }
    return {};
}

webrtc::scoped_refptr<webrtc::TransformedFrameCallback>
PacketTrailerTransformer::ResolveCallback(uint32_t ssrc) const {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    const auto it = sink_callbacks_.find(ssrc);
    return it != sink_callbacks_.end() ? it->second : callback_;
}

void PacketTrailerTransformer::RegisterTransformedFrameCallback(
    webrtc::scoped_refptr<webrtc::TransformedFrameCallback> callback) {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    callback_ = std::move(callback);
}

void PacketTrailerTransformer::RegisterTransformedFrameSinkCallback(
    webrtc::scoped_refptr<webrtc::TransformedFrameCallback> callback,
    uint32_t ssrc) {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    sink_callbacks_[ssrc] = std::move(callback);
}

void PacketTrailerTransformer::UnregisterTransformedFrameCallback() {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    callback_ = nullptr;
}

void PacketTrailerTransformer::UnregisterTransformedFrameSinkCallback(uint32_t ssrc) {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    sink_callbacks_.erase(ssrc);
}

webrtc::scoped_refptr<webrtc::FrameTransformerInterface> CreateChainedFrameTransformer(
    webrtc::scoped_refptr<webrtc::FrameTransformerInterface> first,
    webrtc::scoped_refptr<webrtc::FrameTransformerInterface> second) {
    if (!first) return second;
    if (!second) return first;
    return webrtc::make_ref_counted<ChainedFrameTransformer>(
        std::move(first), std::move(second));
}

} // namespace livekit
