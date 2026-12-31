// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "stats.h"

#include <algorithm>
#include <array>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <vector>

namespace livekit::telemetry {

// One native video RTP encoding. The receiver and single-SSRC SVC expose a
// stream, not separate spatial layers. Never infer a RID from frame dimensions.
inline std::string_view VideoLayerLabel(std::string_view rid) noexcept {
    if (rid == "q") return "q";
    if (rid == "h") return "h";
    if (rid == "f") return "f";
    return rid.empty() ? "stream" : "other";
}

struct VideoLayerStats {
    bool outbound = false;
    std::string_view layer = "stream";  // static allowlisted label only
    std::optional<std::uint32_t> width, height;
    // All counters below are window deltas. RTP bytes include retransmissions.
    // Key frames are encoded on send and decoded on receive.
    std::optional<std::uint64_t> interval_ms, bytes, packets;
    std::optional<std::uint64_t> retransmitted_bytes, retransmitted_packets, key_frames;
    std::optional<double> bitrate_bps, retransmitted_bitrate_bps;
};

// Strand-owned. Retain only numeric counters and process-local identity keys
// from the last sample. Neither raw IDs nor these keys enter the snapshot.
class VideoLayerWindow {
public:
    static constexpr std::size_t kMaxLayers = 256;

    void Reset() { previous_.clear(); }

    void Sample(std::span<const StatsReport> reports, std::vector<VideoLayerStats>& rows,
                std::uint64_t& capacity_drops) {
        rows.clear();
        current_.clear();
        for (const auto& report : reports) {
            for (const auto& stream : report.inbound_rtp)
                Append(report, stream, rows, capacity_drops);
            for (const auto& stream : report.outbound_rtp)
                Append(report, stream, rows, capacity_drops);
        }
        for (std::size_t i = 0; i < current_.size(); ++i) {
            auto& now = current_[i];
            if (now.ms <= 0) continue;
            const auto matches = [&](const SamplePoint& point) { return point.key == now.key; };
            if (std::count_if(current_.begin(), current_.end(), matches) != 1) {
                now.ms = 0;  // Ambiguous in this sample and unusable as a baseline.
                continue;
            }
            const auto before = std::find_if(previous_.begin(), previous_.end(), matches);
            if (before == previous_.end() || before->ms <= 0) continue;
            if (now.ms == before->ms) {
                now = *before;  // WebRTC may serve a cached report twice.
                continue;
            }
            if (now.ms < before->ms) {
                now.ms = 0;
                continue;
            }
            Measure(*before, now, rows[i]);
        }
        previous_.swap(current_);
        current_.clear();
    }

private:
    using Counter = std::optional<std::uint64_t>;
    struct Key {
        StatsReport::PeerRole peer;
        bool outbound;
        std::array<std::size_t, 5> ids;
        bool operator==(const Key&) const = default;
    };
    struct SamplePoint {
        Key key{};
        std::int64_t ms = 0;
        Counter bytes, packets, retransmitted_bytes, retransmitted_packets, key_frames;
    };

    template<class Stream>
    void Append(const StatsReport& report, const Stream& stream,
                std::vector<VideoLayerStats>& rows, std::uint64_t& capacity_drops) {
        if (!stream.kind_available || stream.kind != "video") return;
        if (rows.size() == kMaxLayers) {
            ++capacity_drops;
            return;
        }
        auto& row = rows.emplace_back();
        auto& point = current_.emplace_back();
        if (stream.frame_width_available) row.width = stream.frame_width;
        if (stream.frame_height_available) row.height = stream.frame_height;
        std::string_view rid, source, mid;
        if (stream.mid_available) mid = stream.mid;
        if constexpr (std::is_same_v<Stream, OutboundRtpStreamStats>) {
            row.outbound = true;
            if (stream.rid_available) rid = stream.rid;
            if (stream.media_source_id_available) source = stream.media_source_id;
            row.layer = VideoLayerLabel(rid);
            if (stream.bytes_sent_available) point.bytes = stream.bytes_sent;
            if (stream.packets_sent_available) point.packets = stream.packets_sent;
            if (stream.retransmitted_bytes_sent_available)
                point.retransmitted_bytes = stream.retransmitted_bytes_sent;
            if (stream.retransmitted_packets_sent_available)
                point.retransmitted_packets = stream.retransmitted_packets_sent;
            point.key_frames = stream.key_frames_encoded;
        } else {
            if (stream.track_identifier_available) source = stream.track_identifier;
            if (stream.bytes_received_available) point.bytes = stream.bytes_received;
            if (stream.packets_received_available) point.packets = stream.packets_received;
            if (stream.retransmitted_bytes_received_available)
                point.retransmitted_bytes = stream.retransmitted_bytes_received;
            if (stream.retransmitted_packets_received_available)
                point.retransmitted_packets = stream.retransmitted_packets_received;
            point.key_frames = stream.key_frames_decoded;
        }
        if (stream.id.empty() && stream.ssrc.empty() && (mid.empty() || rid.empty())) return;
        const std::hash<std::string_view> hash;
        point.key = {report.peer_role, row.outbound,
                     {hash(stream.id), hash(stream.ssrc), hash(mid), hash(rid), hash(source)}};
        point.ms = report.timestamp_ms;
    }

    static void Measure(const SamplePoint& before, const SamplePoint& now, VideoLayerStats& row) {
        // A reset or wrap in a shared counter invalidates this entire window.
        // Never subtract counters across a restart, or guess a wrap modulus.
        const auto regressed = [](Counter old, Counter value) {
            return old && value && *value < *old;
        };
        if (regressed(before.bytes, now.bytes) || regressed(before.packets, now.packets) ||
            regressed(before.retransmitted_bytes, now.retransmitted_bytes) ||
            regressed(before.retransmitted_packets, now.retransmitted_packets) ||
            regressed(before.key_frames, now.key_frames)) return;

        const auto delta = [](Counter old, Counter value) -> Counter {
            if (!old || !value) return std::nullopt;
            return *value - *old;
        };
        row.interval_ms = static_cast<std::uint64_t>(now.ms - before.ms);
        row.bytes = delta(before.bytes, now.bytes);
        row.packets = delta(before.packets, now.packets);
        row.retransmitted_bytes = delta(before.retransmitted_bytes, now.retransmitted_bytes);
        row.retransmitted_packets = delta(before.retransmitted_packets, now.retransmitted_packets);
        row.key_frames = delta(before.key_frames, now.key_frames);
        const auto bps = [&](std::uint64_t bytes) {
            return static_cast<double>(bytes) * 8000.0 / static_cast<double>(*row.interval_ms);
        };
        if (row.bytes) row.bitrate_bps = bps(*row.bytes);
        if (row.retransmitted_bytes) row.retransmitted_bitrate_bps = bps(*row.retransmitted_bytes);
    }

    std::vector<SamplePoint> previous_, current_;
};

// For callers that already own two reports from the same peer generation.
inline std::vector<VideoLayerStats> MeasureVideoLayers(
        const StatsReport& current, const StatsReport* previous = nullptr) {
    VideoLayerWindow window;
    std::vector<VideoLayerStats> rows;
    std::uint64_t dropped = 0;
    if (previous) window.Sample({previous, 1}, rows, dropped);
    window.Sample({&current, 1}, rows, dropped);
    return rows;
}

} // namespace livekit::telemetry
