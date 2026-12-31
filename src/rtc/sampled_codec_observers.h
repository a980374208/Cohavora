// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "api/rtc_event_log/rtc_event_log_factory.h"
#include "logging/rtc_event_log/events/rtc_event_rtp_packet_outgoing.h"
#include "logging/rtc_event_log/events/rtc_event_rtp_packet_incoming.h"
#include "api/video_codecs/video_encoder.h"
#include "api/video_codecs/video_decoder.h"
#include "modules/video_coding/include/video_error_codes.h"
#include "telemetry/codec_timing_probe.h"
#include "telemetry/sampled_frame_trace.h"
#include "telemetry/thread_role_metrics.h"
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
#include "telemetry/received_decode_diagnostic.h"
#include "telemetry/received_packet_diagnostic.h"
#endif
#include <chrono>
namespace livekit::telemetry::sampled {
class PacketLog final : public webrtc::RtcEventLog {
    std::unique_ptr<webrtc::RtcEventLog> inner_;
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    const std::shared_ptr<ReceivedPacketDiagnostic::Source> receive_source_ =
        ReceivedPacketDiagnostic::CreateSource();
#endif
public:
    explicit PacketLog(std::unique_ptr<webrtc::RtcEventLog> impl) : inner_(std::move(impl)) {}
    bool StartLogging(std::unique_ptr<webrtc::RtcEventLogOutput> output, int64_t ms) override {
        return inner_->StartLogging(std::move(output), ms);
    }
    void StopLogging() override { inner_->StopLogging(); }
    void StopLogging(std::function<void()> f) override { inner_->StopLogging(std::move(f)); }
    void Log(std::unique_ptr<webrtc::RtcEvent> e) override {
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
        if (receive_source_ && e && e->GetType() == webrtc::RtcEvent::Type::RtpPacketIncoming) {
            ReceivedPacketDiagnostic::Observe(receive_source_,
                static_cast<const webrtc::RtcEventRtpPacketIncoming&>(*e));
        } else if (receive_source_ && e && e->GetType() == webrtc::RtcEvent::Type::RtcpPacketOutgoing) {
            ReceivedPacketDiagnostic::Observe(receive_source_,
                static_cast<const webrtc::RtcEventRtcpPacketOutgoing&>(*e));
        }
#endif
        if (e && recorder.Active()) {
            if (e->GetType() == webrtc::RtcEvent::Type::RtpPacketOutgoing) {
                const auto& p = static_cast<const webrtc::RtcEventRtpPacketOutgoing&>(*e);
                if (p.payload_length()) {
                    recorder.OnPacketOut(p.Ssrc(), p.Timestamp(), p.SequenceNumber());
                }
            } else if (e->GetType() == webrtc::RtcEvent::Type::RtpPacketIncoming) {
                const auto& p = static_cast<const webrtc::RtcEventRtpPacketIncoming&>(*e);
                if (p.payload_length()) {
                    recorder.OnPacketIn(p.Ssrc(), p.Timestamp(), p.SequenceNumber());
                }
            }
        }
        inner_->Log(std::move(e));
    }
};
class Factory final : public webrtc::RtcEventLogFactoryInterface {
public:
    std::unique_ptr<webrtc::RtcEventLog> Create(const webrtc::Environment& env) const override {
        auto impl = webrtc::RtcEventLogFactory().Create(env);
        if (!impl) {
            return nullptr;
        }
        return std::make_unique<PacketLog>(std::move(impl));
    }
};

// Keep the callback installed until the wrapped codec has stopped its workers.
class Encoder final : public webrtc::VideoEncoder, public webrtc::EncodedImageCallback {
    std::atomic<webrtc::EncodedImageCallback*> cb_{nullptr};
    std::unique_ptr<webrtc::VideoEncoder> inner_;
    bool expected_hw_{false};
    mutable std::atomic<std::uint64_t> synced_epoch_{0};
    RtpStartTimestampRing encode_starts_{};
    static std::int64_t SteadyNowNs() noexcept {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    void SyncEncoderImpl(bool force) const noexcept {
        auto& probe = CodecTimingProbe::Global();
        if (!inner_ || !probe.active()) return;
        const auto epoch = probe.encode.reset_epoch.load(std::memory_order_acquire);
        const bool epoch_changed = synced_epoch_.load(std::memory_order_relaxed) != epoch;
        const bool check_fallback =
            (expected_hw_ || probe.encode.expected_hw.load(std::memory_order_relaxed)) &&
            !probe.encode.hw_fallback_observed.load(std::memory_order_relaxed);
        if (!force && !epoch_changed && !check_fallback &&
            probe.encode.impl_kind.load(std::memory_order_relaxed) != CodecImplKind::Unknown) {
            return;
        }
        if (expected_hw_) {
            probe.encode.SetExpectedHardware(true);
        }
        const auto info = inner_->GetEncoderInfo();
        probe.encode.UpdateImplementation(
            info.implementation_name.c_str(), info.is_hardware_accelerated);
        synced_epoch_.store(epoch, std::memory_order_release);
    }
public:
    explicit Encoder(std::unique_ptr<webrtc::VideoEncoder> p, bool expected_hw = false)
        : inner_(std::move(p)), expected_hw_(expected_hw) {
        if (expected_hw_ && !CodecTimingProbe::Global().suppressed()) {
            CodecTimingProbe::Global().encode.SetExpectedHardware(true);
        }
    }
    int InitEncode(const webrtc::VideoCodec* c, const Settings& s) override {
        const int rc = inner_->InitEncode(c, s);
        if (rc == 0) SyncEncoderImpl(true);
        return rc;
    }
    int32_t RegisterEncodeCompleteCallback(webrtc::EncodedImageCallback* cb) override {
        cb_.store(cb, std::memory_order_release);
        return inner_->RegisterEncodeCompleteCallback(cb ? this : nullptr);
    }
    Result OnEncodedImage(const webrtc::EncodedImage& frame, const webrtc::CodecSpecificInfo* info) override {
        auto* callback = cb_.load(std::memory_order_acquire);
        if (!callback) return Result(Result::ERROR_SEND_FAILED);
        if (CodecTimingProbe::Global().active()) {
            const auto now_ns = SteadyNowNs();
            const auto enc_us = encode_starts_.PeekDurationUs(frame.RtpTimestamp(), now_ns);
            if (enc_us >= 0) {
                CodecTimingProbe::Global().encode.RecordDurationUs(enc_us);
            }
        }
        const bool sampled = recorder.Active() && recorder.IsEncSampledRtp(frame.RtpTimestamp());
        const auto t = sampled ? Now() : 0;
        auto result = callback->OnEncodedImage(frame, info);
        if (sampled) {
            recorder.Write(Point::Encoded, frame.RtpTimestamp(), result.frame_id,
                           static_cast<std::uint32_t>(result.error), t,
                           PackLayer(frame.SimulcastIndex(), frame.SpatialIndex()));
        }
        return result;
    }
    void OnDroppedFrame(DropReason reason) override {
        if (auto* cb = cb_.load(std::memory_order_acquire)) cb->OnDroppedFrame(reason);
    }
    int32_t Release() override { return inner_->Release(); }
    int32_t Encode(const webrtc::VideoFrame& frame, const std::vector<webrtc::VideoFrameType>* types) override {
        if (CodecTimingProbe::Global().active()) {
            EnsureCurrentThreadRoleRegistered(ThreadRole::VideoEncode);
            SyncEncoderImpl(false);
            encode_starts_.RecordStart(frame.rtp_timestamp(), SteadyNowNs());
        }
        if (recorder.Active()) {
            const std::int64_t capture_ms = frame.timestamp_us() != 0
                ? (frame.timestamp_us() / 1000) : frame.render_time_ms();
            recorder.OnEncodeInput(capture_ms, frame.rtp_timestamp());
        }
        const int32_t rc = inner_->Encode(frame, types);
        if (CodecTimingProbe::Global().active()) {
            SyncEncoderImpl(false);
        }
        return rc;
    }
    void SetRates(const RateControlParameters& rates) override { inner_->SetRates(rates); }
    void SetFecControllerOverride(webrtc::FecControllerOverride* c) override { inner_->SetFecControllerOverride(c); }
    void OnPacketLossRateUpdate(float loss) override { inner_->OnPacketLossRateUpdate(loss); }
    void OnRttUpdate(int64_t rtt) override { inner_->OnRttUpdate(rtt); }
    void OnLossNotification(const LossNotification& n) override { inner_->OnLossNotification(n); }
    EncoderInfo GetEncoderInfo() const override { return inner_->GetEncoderInfo(); }
};
class Decoder final : public webrtc::VideoDecoder, public webrtc::DecodedImageCallback {
    std::atomic<webrtc::DecodedImageCallback*> cb_{nullptr};
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    SelectedFrameDecodeDiagnostic selected_decode_;
#endif
    Recorder::DecoderHistory sampled_decode_;
    std::unique_ptr<webrtc::VideoDecoder> inner_;
    bool expected_hw_{false};
    mutable std::atomic<std::uint64_t> synced_epoch_{0};
    RtpStartTimestampRing decode_starts_{};
    static std::int64_t SteadyNowNs() noexcept {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    void SyncDecoderImpl(bool force) const noexcept {
        auto& probe = CodecTimingProbe::Global();
        if (!inner_ || !probe.active()) return;
        const auto epoch = probe.decode.reset_epoch.load(std::memory_order_acquire);
        const bool epoch_changed = synced_epoch_.load(std::memory_order_relaxed) != epoch;
        const bool check_fallback =
            (expected_hw_ || probe.decode.expected_hw.load(std::memory_order_relaxed)) &&
            !probe.decode.hw_fallback_observed.load(std::memory_order_relaxed);
        if (!force && !epoch_changed && !check_fallback &&
            probe.decode.impl_kind.load(std::memory_order_relaxed) != CodecImplKind::Unknown) {
            return;
        }
        if (expected_hw_) {
            probe.decode.SetExpectedHardware(true);
        }
        const auto info = inner_->GetDecoderInfo();
        probe.decode.UpdateImplementation(
            info.implementation_name.c_str(), info.is_hardware_accelerated);
        synced_epoch_.store(epoch, std::memory_order_release);
    }
    void begin(const webrtc::EncodedImage& image) noexcept {
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
        selected_decode_.Input(image);
#endif
        if (CodecTimingProbe::Global().active()) {
            EnsureCurrentThreadRoleRegistered(ThreadRole::VideoDecode);
            SyncDecoderImpl(false);
            decode_starts_.RecordStart(image.RtpTimestamp(), SteadyNowNs());
        }
        if (recorder.Active()) {
            sampled_decode_.OnDecodeInput(recorder, image.RtpTimestamp(), image.PacketInfos(),
                PackLayer(image.SimulcastIndex(), image.SpatialIndex()));
        }
    }
    void end(const webrtc::VideoFrame& f) noexcept {
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
        selected_decode_.Output(f);
#endif
        if (CodecTimingProbe::Global().active()) {
            const auto dec_us = decode_starts_.ConsumeDurationUs(f.rtp_timestamp(), SteadyNowNs());
            if (dec_us >= 0) {
                CodecTimingProbe::Global().decode.RecordDurationUs(dec_us);
            }
        }
        if (recorder.Active()) {
            sampled_decode_.OnDecodeOutput(recorder, f.rtp_timestamp());
        }
    }
public:
    explicit Decoder(std::unique_ptr<webrtc::VideoDecoder> p, bool expected_hw = false)
        : inner_(std::move(p)), expected_hw_(expected_hw) {
        if (expected_hw_ && !CodecTimingProbe::Global().suppressed()) {
            CodecTimingProbe::Global().decode.SetExpectedHardware(true);
        }
    }
    bool Configure(const Settings& s) override {
        sampled_decode_.Invalidate();
        const bool ok = inner_->Configure(s);
        if (ok) SyncDecoderImpl(true);
        return ok;
    }
    int32_t Decode(const webrtc::EncodedImage& image, int64_t time) override {
        begin(image);
        const int32_t rc = inner_->Decode(image, time);
        if (rc < 0 || rc == WEBRTC_VIDEO_CODEC_NO_OUTPUT) {
            sampled_decode_.Invalidate(image.RtpTimestamp());
        }
        if (CodecTimingProbe::Global().active()) {
            SyncDecoderImpl(false);
        }
        return rc;
    }
    int32_t Decode(const webrtc::EncodedImage& image, bool missing, int64_t time) override {
        begin(image);
        const int32_t rc = inner_->Decode(image, missing, time);
        if (rc < 0 || rc == WEBRTC_VIDEO_CODEC_NO_OUTPUT) {
            sampled_decode_.Invalidate(image.RtpTimestamp());
        }
        if (CodecTimingProbe::Global().active()) {
            SyncDecoderImpl(false);
        }
        return rc;
    }
    int32_t RegisterDecodeCompleteCallback(webrtc::DecodedImageCallback* cb) override {
        cb_.store(cb, std::memory_order_release);
        return inner_->RegisterDecodeCompleteCallback(cb ? this : nullptr);
    }
    int32_t Decoded(webrtc::VideoFrame& f) override {
        end(f); auto* cb = cb_.load(std::memory_order_acquire); return cb ? cb->Decoded(f) : -1;
    }
    int32_t Decoded(webrtc::VideoFrame& f, int64_t ms) override {
        end(f); auto* cb = cb_.load(std::memory_order_acquire); return cb ? cb->Decoded(f, ms) : -1;
    }
    void Decoded(webrtc::VideoFrame& f, std::optional<int32_t> ms, std::optional<uint8_t> q) override {
        end(f); if (auto* cb = cb_.load(std::memory_order_acquire)) cb->Decoded(f, ms, q);
    }
    int32_t Release() override {
        sampled_decode_.Invalidate();
        return inner_->Release();
    }
    DecoderInfo GetDecoderInfo() const override { return inner_->GetDecoderInfo(); }
    const char* ImplementationName() const override { return inner_->ImplementationName(); }
};
} // namespace livekit::telemetry::sampled
