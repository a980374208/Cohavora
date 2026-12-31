// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "media_diagnostic_config.h"

#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
#include "logging/rtc_event_log/events/rtc_event_rtcp_packet_outgoing.h"
#include "logging/rtc_event_log/events/rtc_event_rtp_packet_incoming.h"
#include "modules/rtp_rtcp/source/byte_io.h"
#include "modules/rtp_rtcp/source/rtcp_packet/common_header.h"
#include "modules/rtp_rtcp/source/rtp_header_extensions.h"
#include "rtc_base/time_utils.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <mutex>

namespace livekit::telemetry {

// One explicitly selected camera in a diagnostic receiver. The selection
// belongs to the observer. Neither the packet nor its identifiers are exported.
class ReceivedPacketDiagnostic final {
public:
    struct Source {};
    struct Counts {
        std::uint64_t sequence = 0, sequence_v2 = 0, absolute_send_time_only = 0, other = 0;
        std::uint64_t ast_parsed = 0, ast_payload_padding_bytes = 0;
        // Same event source, not necessarily the selected camera. Only
        // remb_count and last_remb_bps require a match in the REMB list.
        std::uint64_t remb_total = 0, remb_empty = 0, remb_unmatched = 0;
        std::uint64_t remb_count = 0, last_remb_bps = 0;
        std::uint64_t ccfb_count = 0, twcc_feedback_count = 0, feedback_invalid = 0;
        std::uint64_t contention = 0;
        bool seen = false, source_changed = false;
        std::uint64_t rtp_gaps = 0, rtp_filled = 0, rtp_padding = 0, rtp_unknown = 0;
        std::uint64_t rtcp_packets = 0, rtcp_pli = 0, rtcp_nack = 0;
        std::uint64_t nack_unique = 0, nack_retry = 0, rtcp_unknown = 0;
        std::uint64_t assembled_frames = 0, decoder_inputs = 0, decoder_outputs = 0;
        std::uint64_t decode_unknown = 0, decode_evicted = 0;
        // Only local ReceivedFrameDiagnosticRecord ordinals leave the probe.
        std::uint64_t last_assembled_sequence = 0, last_input_sequence = 0, last_output_sequence = 0;
        std::uint64_t decode_evicted_through = 0;
    };
    static constexpr std::size_t kFrameWindow = 64;
    enum class Stage { Assembled, Input, Output, Ambiguous, Unknown };
    struct Progress {
        std::uint64_t sequence = 0;
        Stage stage = Stage::Unknown;
    };
    struct Snapshot : Counts {
        std::array<Progress, kFrameWindow> decode_frames{};
        std::size_t size = 0;
    };

    static std::shared_ptr<Source> CreateSource() {
        const auto* flag = std::getenv("COHAVORA_RECEIVED_FRAME_DIAGNOSTIC");
        if (!flag || flag[0] != '1' || flag[1] != '\0') return {};
        return std::make_shared<Source>();
    }

    static std::shared_ptr<ReceivedPacketDiagnostic> Select(std::uint32_t camera,
            const std::shared_ptr<const std::atomic<bool>>& binding = {},
            const std::shared_ptr<std::atomic<bool>>& retired = {}) {
        if (!camera) return {};
        auto probe = std::make_shared<ReceivedPacketDiagnostic>();
        probe->camera_ = camera;
        probe->binding_ = binding;
        probe->retired_ = retired;
        probe->anchored_ = bool(retired);
        std::scoped_lock lock(mutex_, decode_mutex_);
        probe->packet_epoch_ = contention_.load(std::memory_order_relaxed);
        probe->selection_ = ++next_selection_;
        probe->selected_ms_ = webrtc::TimeMillis();
        probe->decode_contention_start_ = decode_contention_.load(std::memory_order_relaxed);
        selected_ = probe;
        selected_camera_.store(camera, std::memory_order_release);
        return probe;
    }

    // Never block the SDK event thread. A missed update disqualifies that
    // interval, even if the contending event might belong to another stream.
    static void Observe(const std::shared_ptr<Source>& source,
                        const webrtc::RtcEventRtpPacketIncoming& packet) noexcept {
        const auto epoch = next_selection_.load(std::memory_order_acquire);
        if (!source || !packet.Ssrc() || selected_camera_.load(std::memory_order_acquire) != packet.Ssrc())
            return;
        Visit(mutex_, contention_, [&](ReceivedPacketDiagnostic& target) {
            if (target.selection_ != epoch || target.camera_ != packet.Ssrc()) return;
            auto& counts = target.counts_;
            if (!counts.seen) {
                target.source_ = source;
                counts.seen = true;
                // Before this packet we could not attribute outbound feedback.
                ++counts.rtcp_unknown;
            } else if (target.source_.lock() != source) {
                counts.source_changed = true;
                return;
            }
            // Presence only. V2 takes precedence if both extensions are present.
            if (packet.HasExtension<webrtc::TransportSequenceNumberV2>()) ++counts.sequence_v2;
            else if (packet.HasExtension<webrtc::TransportSequenceNumber>()) ++counts.sequence;
            else if (packet.HasExtension<webrtc::AbsoluteSendTime>()) {
                ++counts.absolute_send_time_only;
                std::uint32_t ignored = 0;
                if (packet.GetExtension<webrtc::AbsoluteSendTime>(&ignored)) {
                    ++counts.ast_parsed;
                    counts.ast_payload_padding_bytes += packet.payload_length() + packet.padding_length();
                }
            }
            else ++counts.other;
            target.CheckPacketEpoch();
            target.ObserveSequence(packet);
        });
    }

    static void Observe(const std::shared_ptr<Source>& source,
                        const webrtc::RtcEventRtcpPacketOutgoing& packet) noexcept {
        const auto epoch = next_selection_.load(std::memory_order_acquire);
        if (!source || !selected_camera_.load(std::memory_order_acquire)) return;
        Visit(mutex_, contention_, [&](ReceivedPacketDiagnostic& target) {
            if (target.selection_ != epoch || target.source_.lock() != source) return;
            target.CheckPacketEpoch();
            ++target.counts_.rtcp_packets;
            if (!target.ObserveFeedback(packet.packet().data(), packet.packet().size())) {
                // Once per invalid or over-budget datagram. A missing NACK
                // sequence baseline alone only affects rtcp_unknown.
                ++target.counts_.feedback_invalid;
                target.ResetSequenceCoverage();
            }
        });
    }

    Snapshot Read() const {
        Snapshot result;
        std::scoped_lock lock(mutex_, decode_mutex_);
        static_cast<Counts&>(result) = counts_;
        result.contention = contention_.load(std::memory_order_relaxed);
        const auto missed = decode_contention_.load(std::memory_order_relaxed) - decode_contention_start_;
        result.decode_unknown += missed;
        if (selected_.lock().get() != this || (result.seen && source_.expired()) ||
            binding_changed_ || (anchored_ && !BindingActive())) {
            result.source_changed = true;
        }
        if (result.source_changed) return result;
        // Replay the retained tail: an input or output may arrive many
        // snapshots after assembly, and sequence order need not be decode order.
        const auto first = result.assembled_frames > kFrameWindow ? result.assembled_frames - kFrameWindow : 0;
        for (auto i = first; i < result.assembled_frames; ++i) {
            const auto& frame = frames_[i % kFrameWindow];
            if (!frame.sequence) continue;
            const auto stage = frame.unknown || (missed && !frame.output) ? Stage::Unknown :
                frame.ambiguous ? Stage::Ambiguous : frame.output ? Stage::Output :
                frame.input ? Stage::Input : Stage::Assembled;
            result.decode_frames[result.size++] = {frame.sequence, stage};
        }
        return result;
    }

private:
    friend class ReceivedFrameDiagnostic;
    friend class SelectedFrameDecodeDiagnostic;

    // Packet and codec threads update disjoint counters. Selection and Read
    // acquire both gates; producers never wait on another thread or the reader.
    template<class F>
    static void Visit(std::mutex& gate, std::atomic<std::uint64_t>& lost, F&& update) noexcept {
        try {
            std::unique_lock lock(gate, std::try_to_lock);
            if (!lock.owns_lock()) {
                lost.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            if (auto target = selected_.lock()) update(*target);
            else selected_camera_.store(0, std::memory_order_release);
        } catch (...) {
            lost.fetch_add(1, std::memory_order_relaxed);
        }
    }

    // Track only the received primary sequence space. A separate RTX SSRC
    // is filtered above; a different payload type cannot close a primary gap.
    // The window divides 2^16, so modulo indexing is stable across rollover.
    static constexpr std::size_t kWindow = 4096;
    struct Position {
        std::uint64_t requested_in = 0;
        bool missing = false;
    };
    void ResetSequenceCoverage() noexcept {
        // Slots are reinitialized on entry to the new span, including NACK history.
        span_ = 0;
        payload_type_ = -1;
        ++counts_.rtp_unknown;
        ++counts_.rtcp_unknown;
    }
    void CheckPacketEpoch() noexcept {
        const auto epoch = contention_.load(std::memory_order_relaxed);
        if (packet_epoch_ != epoch) {
            packet_epoch_ = epoch;
            ResetSequenceCoverage();
        }
    }
    void ObserveSequence(const webrtc::RtcEventRtpPacketIncoming& packet) noexcept {
        if (packet.payload_length()) {
            if (payload_type_ < 0) payload_type_ = packet.PayloadType();
            if (packet.PayloadType() != payload_type_) { ResetSequenceCoverage(); return; }
        } else if (packet.padding_length()) ++counts_.rtp_padding;
        else { ResetSequenceCoverage(); return; }

        const auto sequence = packet.SequenceNumber();
        const auto advance = static_cast<std::uint16_t>(sequence - latest_);
        if (span_ && (advance == 0 || advance >= 0x8000)) {
            if (static_cast<std::uint16_t>(latest_ - sequence) >= span_) {
                ++counts_.rtp_unknown;
                return;
            }
            auto& position = positions_[sequence % kWindow];
            if (position.missing) {
                position.missing = false;
                ++counts_.rtp_filled;
            }
            return;
        }
        if (!span_ || advance > kWindow) {
            if (span_) { ++counts_.rtp_unknown; ++counts_.rtcp_unknown; }
            latest_ = sequence;
            positions_[latest_ % kWindow] = {};
            span_ = 1;
            return;
        }
        counts_.rtp_gaps += advance - 1;
        for (unsigned i = 0; i < advance; ++i) {
            auto& position = positions_[++latest_ % kWindow];
            if (span_ < kWindow) ++span_;
            else if (position.missing) ++counts_.rtp_unknown;
            position = {0, latest_ != sequence};
        }
    }

    void ObserveNack(std::uint16_t sequence) noexcept {
        if (static_cast<std::uint16_t>(latest_ - sequence) >= span_) {
            ++counts_.rtcp_unknown;
            return;
        }
        auto& requested = positions_[sequence % kWindow].requested_in;
        if (requested == counts_.rtcp_packets) return; // overlapping PID/BLP within a datagram
        if (requested) ++counts_.nack_retry;
        else ++counts_.nack_unique;
        requested = counts_.rtcp_packets;
    }

    bool ObserveRemb(const std::uint8_t* body, std::size_t bytes) {
        // PSFB application feedback may carry another format. REMB uses
        // the SSRC list, not the zero media selector, to identify streams.
        using Read = webrtc::ByteReader<std::uint32_t>;
        if (bytes < 8 || bytes % 4) return false;
        if (bytes < 12 || Read::ReadBigEndian(body + 8) != 0x52454d42u) return true;
        if (bytes < 16 || Read::ReadBigEndian(body + 4) != 0 ||
            bytes != 16u + 4u * body[12]) return false;
        const auto exponent = body[13] >> 2;
        const std::uint64_t mantissa = Read::ReadBigEndian(body + 12) & 0x3ffffu;
        // Export only exact JSON integers. Do not retain packet data.
        if (exponent >= 53 || mantissa > (((std::uint64_t{1} << 53) - 1) >> exponent))
            return false;
        ++counts_.remb_total;
        for (std::size_t offset = 16; offset < bytes; offset += 4) {
            if (Read::ReadBigEndian(body + offset) != camera_) continue;
            counts_.last_remb_bps = mantissa << exponent;
            ++counts_.remb_count;
            return true;
        }
        if (body[12]) ++counts_.remb_unmatched;
        else ++counts_.remb_empty;
        return true;
    }

    // Validate framing only. Never expand per-packet statuses into vectors
    // or parse the reported times on the SDK event thread.
    static bool ValidCcfb(const std::uint8_t* body, std::size_t bytes) noexcept {
        if (bytes < 8 || bytes % 4) return false;
        const auto end = bytes - 4; // final report timestamp
        for (std::size_t offset = 4; offset < end;) {
            if (end - offset < 8) return false;
            const auto reports = webrtc::ByteReader<std::uint16_t>::ReadBigEndian(body + offset + 6);
            offset += 8;
            const auto padded = 2u * (reports + (reports & 1u));
            if (padded > end - offset) return false;
            offset += padded;
        }
        return true;
    }

    static bool ValidTwcc(const std::uint8_t* body, std::size_t bytes) noexcept {
        using Read = webrtc::ByteReader<std::uint16_t>;
        if (bytes < 18) return false;
        unsigned remaining = Read::ReadBigEndian(body + 10);
        if (!remaining) return false;
        std::size_t offset = 16, deltas = 0;
        while (remaining) {
            if (bytes - offset < 2) return false;
            const auto chunk = Read::ReadBigEndian(body + offset);
            offset += 2;
            if (!(chunk & 0x8000u)) {
                const auto run = chunk & 0x1fffu;
                const auto symbol = (chunk >> 13) & 3u;
                if (!run || run > remaining || symbol == 3) return false;
                remaining -= run;
                deltas += run * symbol;
                continue;
            }
            // At most 14 one-bit or 7 two-bit statuses per vector chunk.
            const unsigned width = (chunk & 0x4000u) ? 2 : 1;
            for (unsigned shift = 14; shift && remaining; --remaining) {
                shift -= width;
                const auto symbol = (chunk >> shift) & ((1u << width) - 1);
                if (symbol == 3) return false;
                deltas += symbol;
            }
        }
        // The SDK can omit all receive deltas when timestamps are disabled.
        return offset == bytes || bytes - offset == deltas;
    }

    bool ObserveFeedback(const std::uint8_t* data, std::size_t size) {
        // Common headers use the SDK. All feedback is inspected in place.
        if (!size || size > 4096) return false;
        unsigned blocks = 0, requests = 0;
        while (size) {
            webrtc::rtcp::CommonHeader header;
            if (++blocks > 64 || !header.Parse(data, size)) return false;
            const auto* body = header.payload();
            const auto bytes = header.payload_size_bytes();
            if ((data[0] & 0x20) && header.packet_size() != size) return false;
            data = header.NextPacket();
            size -= header.packet_size();
            if (header.type() == 206 && header.fmt() == 15) {
                if (!ObserveRemb(body, bytes)) return false;
                continue;
            }
            if (header.type() == 205 && header.fmt() == 11) {
                if (!ValidCcfb(body, bytes)) return false;
                ++counts_.ccfb_count;
                continue;
            }
            if (header.type() == 205 && header.fmt() == 15) {
                if (!ValidTwcc(body, bytes)) return false;
                ++counts_.twcc_feedback_count;
                continue;
            }
            if (header.fmt() != 1 || (header.type() != 205 && header.type() != 206)) continue;
            if (bytes < 8 || bytes % 4) return false;
            if (webrtc::ByteReader<std::uint32_t>::ReadBigEndian(body + 4) != camera_) continue;
            if (header.type() == 206) {
                if (bytes != 8) return false;
                ++counts_.rtcp_pli;
                continue;
            }
            if (bytes < 12) return false;
            ++counts_.rtcp_nack;
            for (std::size_t offset = 8; offset < bytes; offset += 4) {
                const auto pid = webrtc::ByteReader<std::uint16_t>::ReadBigEndian(body + offset);
                const auto mask = webrtc::ByteReader<std::uint16_t>::ReadBigEndian(body + offset + 2);
                auto bits = (static_cast<unsigned>(mask) << 1) | 1u;
                for (unsigned i = 0; bits; ++i, bits >>= 1) {
                    if (!(bits & 1u)) continue;
                    if (++requests > 512) return false;
                    ObserveNack(static_cast<std::uint16_t>(pid + i));
                }
            }
        }
        return true;
    }

    // The assembly binding and the decoder-call serial prevent late outputs
    // from silently attaching themselves to a replacement camera or call.
    struct Frame {
        // Before decoder admission this holds relative RTC receive ms.
        // Only a successfully admitted input can expose a call serial.
        std::uint64_t sequence = 0, marker = 0;
        std::uint32_t timestamp = 0;
        bool input = false, output = false, ambiguous = false, unknown = false;
        bool OwnsCall(std::uint64_t call) const noexcept { return input && marker == call; }
    };
    bool BindingActive() const noexcept {
        const auto owner = binding_.lock();
        const auto hook = retired_.lock();
        return !binding_changed_ && owner && owner->load(std::memory_order_acquire) &&
            hook && !hook->load(std::memory_order_acquire);
    }
    Frame* Find(std::uint32_t timestamp) noexcept {
        for (auto& frame : frames_)
            if (frame.sequence && frame.timestamp == timestamp) return &frame;
        return nullptr;
    }
    static void Assembled(const std::shared_ptr<const std::atomic<bool>>& binding,
            const std::shared_ptr<std::atomic<bool>>& retired,
            std::uint32_t camera, std::uint32_t timestamp, std::uint64_t sequence,
            std::int64_t received_ms) noexcept {
        const auto selection = next_selection_.load(std::memory_order_acquire);
        if (!camera || selected_camera_.load(std::memory_order_acquire) != camera) return;
        Visit(decode_mutex_, decode_contention_, [&](ReceivedPacketDiagnostic& target) {
            if (target.camera_ != camera || target.selection_ != selection || !target.anchored_) return;
            auto& counts = target.counts_;
            if (retired->load(std::memory_order_acquire)) return;
            if (target.binding_.lock() != binding || target.retired_.lock() != retired ||
                !target.BindingActive()) {
                target.binding_changed_ = true;
                return;
            }
            // A missed decoder event cannot prove absence of input/output.
            // Carry the uncertainty only on frames already in this selection.
            const auto epoch = decode_contention_.load(std::memory_order_relaxed);
            if (epoch != target.decode_contention_start_) {
                counts.decode_unknown += epoch - target.decode_contention_start_;
                target.decode_contention_start_ = epoch;
                for (auto& frame : target.frames_)
                    if (frame.sequence && !frame.output) frame.unknown = true;
            }
            auto& slot = target.frames_[counts.assembled_frames++ % kFrameWindow];
            counts.last_assembled_sequence = sequence;
            if (slot.sequence) {
                counts.decode_evicted_through = slot.sequence;
                if (!slot.output) ++counts.decode_evicted;
            }
            const auto prior = target.Find(timestamp);
            if (prior) {
                prior->ambiguous = true;
                ++counts.decode_unknown;
            }
            const bool valid = target.selected_ms_ > 0 && received_ms > target.selected_ms_ &&
                received_ms <= webrtc::TimeMillis();
            const auto offset = valid ? static_cast<std::uint64_t>(received_ms - target.selected_ms_) : 0;
            slot = {sequence, offset, timestamp, false, false, prior != nullptr, !valid};
            if (!valid) ++counts.decode_unknown;
        });
    }

    inline static std::mutex mutex_, decode_mutex_;
    inline static std::atomic<std::uint32_t> selected_camera_{0};
    inline static std::weak_ptr<ReceivedPacketDiagnostic> selected_;
    inline static std::atomic<std::uint64_t> contention_{0}, decode_contention_{0};
    std::uint32_t camera_ = 0; // In-memory match only, scoped to the active selection.
    std::weak_ptr<Source> source_;
    std::array<Position, kWindow> positions_{};
    inline static std::atomic<std::uint64_t> next_selection_{0};
    std::uint64_t selection_ = 0;
    std::int64_t selected_ms_ = 0;
    std::uint64_t packet_epoch_ = 0;
    std::uint16_t latest_ = 0;
    std::size_t span_ = 0;
    int payload_type_ = -1;
    std::uint64_t decode_contention_start_ = 0;
    std::weak_ptr<const std::atomic<bool>> binding_, retired_;
    bool anchored_ = false, binding_changed_ = false;
    std::array<Frame, kFrameWindow> frames_{};
    Counts counts_;
};

} // namespace livekit::telemetry
#endif
