// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "rtc/video_source.h"
#include "api/array_view.h"
#include "api/frame_transformer_interface.h"
#include "api/scoped_refptr.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>

namespace livekit {

inline constexpr uint8_t kPacketTrailerMagic[4] = {'L', 'K', 'T', 'S'};
inline constexpr size_t kPacketTrailerEnvelopeSize = 5;
inline constexpr uint8_t kPacketTrailerTagTimestampUs = 0x01;
inline constexpr uint8_t kPacketTrailerTagFrameId = 0x02;
inline constexpr uint8_t kPacketTrailerTagUserData = 0x03;

/// Pure codec helper appending an XOR-obfuscated "LKTS" TLV trailer to an encoded video payload.
std::vector<uint8_t> AppendPacketTrailer(
    webrtc::ArrayView<const uint8_t> payload,
    const VideoFrameMetadata& metadata,
    const FrameMetadataFeatures& features);

/// Pure codec helper extracting and stripping an "LKTS" TLV trailer if present.
/// Returns std::nullopt and preserves payload unchanged if no valid trailer is present.
std::optional<VideoFrameMetadata> ExtractPacketTrailer(
    webrtc::ArrayView<const uint8_t> data,
    std::vector<uint8_t>& out_stripped);

/// FrameTransformerInterface inserting/extracting per-frame metadata trailers
/// between packetization and optional SFrame E2EE.
class PacketTrailerTransformer : public webrtc::FrameTransformerInterface {
public:
    enum class Direction {
        kSend,
        kReceive,
    };

    static constexpr size_t kMaxMapEntries = 128;

    explicit PacketTrailerTransformer(
        Direction direction,
        FrameMetadataFeatures features = {true, true, true});
    ~PacketTrailerTransformer() override = default;

    void Transform(
        std::unique_ptr<webrtc::TransformableFrameInterface> frame) override;
    void RegisterTransformedFrameCallback(
        webrtc::scoped_refptr<webrtc::TransformedFrameCallback> callback) override;
    void RegisterTransformedFrameSinkCallback(
        webrtc::scoped_refptr<webrtc::TransformedFrameCallback> callback,
        uint32_t ssrc) override;
    void UnregisterTransformedFrameCallback() override;
    void UnregisterTransformedFrameSinkCallback(uint32_t ssrc) override;

    void set_enabled(bool enabled) noexcept {
        enabled_.store(enabled, std::memory_order_release);
    }
    bool enabled() const noexcept {
        return enabled_.load(std::memory_order_acquire);
    }

    /// Associates aligned WebRTC capture timestamp (microseconds) with user metadata on send.
    void StoreSendMetadata(int64_t capture_timestamp_us, VideoFrameMetadata metadata);

    /// Looks up and removes extracted frame metadata for the given RTP timestamp on receive.
    std::optional<VideoFrameMetadata> LookupReceiveMetadata(uint32_t rtp_timestamp);

private:
    struct SendSlot {
        int64_t timestamp_us = 0;
        VideoFrameMetadata metadata;
    };

    struct RecvSlot {
        uint32_t rtp_timestamp = 0;
        VideoFrameMetadata metadata;
        uint32_t ssrc = 0;
        uint64_t order_seq = 0;
        bool occupied = false;
    };

    void TransformSend(std::unique_ptr<webrtc::TransformableFrameInterface> frame);
    void TransformReceive(std::unique_ptr<webrtc::TransformableFrameInterface> frame);
    webrtc::scoped_refptr<webrtc::TransformedFrameCallback> ResolveCallback(uint32_t ssrc) const;
    VideoFrameMetadata LookupSendMetadata(const webrtc::TransformableFrameInterface& frame) const;

    const Direction direction_;
    const FrameMetadataFeatures features_;
    std::atomic<bool> enabled_{true};

    mutable std::mutex callback_mutex_;
    webrtc::scoped_refptr<webrtc::TransformedFrameCallback> callback_;
    std::unordered_map<uint32_t, webrtc::scoped_refptr<webrtc::TransformedFrameCallback>> sink_callbacks_;

    mutable std::mutex send_mutex_;
    std::array<SendSlot, kMaxMapEntries> send_slots_{};
    size_t send_head_ = 0;
    size_t send_count_ = 0;
    std::atomic<std::size_t> pending_send_count_{0};
    std::atomic<int64_t> max_send_ts_us_{(std::numeric_limits<int64_t>::min)()};

    mutable std::mutex recv_mutex_;
    std::array<RecvSlot, kMaxMapEntries> recv_slots_{};
    size_t recv_count_ = 0;
    uint64_t recv_seq_ = 0;
    uint32_t active_recv_ssrc_ = 0;
};

/// Chains two WebRTC FrameTransformerInterface stages in strict sequence (`first` -> `second`),
/// supporting both send (`PacketTrailer -> E2EE`) and receive (`E2EE -> PacketTrailer`) stacking.
webrtc::scoped_refptr<webrtc::FrameTransformerInterface> CreateChainedFrameTransformer(
    webrtc::scoped_refptr<webrtc::FrameTransformerInterface> first,
    webrtc::scoped_refptr<webrtc::FrameTransformerInterface> second);

} // namespace livekit
