// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "telemetry/pipeline_latency.h"

#include <cmath>
#include <limits>
#include <nlohmann/json.hpp>

namespace livekit::telemetry::pipeline {

using Reason = PipelineReason;
using Stage = PipelineStage;
using Json = nlohmann::json;

inline double Metric(double value) {
    return std::isfinite(value) && value >= 0 && value <= 10'000 ? value : -1.0;
}

inline bool Reuse(unsigned coverage, unsigned previous, std::chrono::steady_clock::duration elapsed) {
    return coverage == previous && elapsed >= elapsed.zero() && elapsed < kPipelineInterval;
}

inline bool Fresh(std::chrono::steady_clock::duration elapsed) {
    return elapsed >= elapsed.zero() && elapsed <= kPipelineLifetime;
}

// Pair only the same stream and layer; a bad pair never contributes a
// denominator, or prevents a different valid pair contributing its delta.
struct WindowAverage {
    double seconds = 0;
    std::uint64_t count = 0;
    std::uint32_t resolution_us = 0;
    Reason reason = Reason::NotReported;

    void Add(const PipelineCounter* previous, const PipelineCounter& current, bool fresh) {
        if (current.total == -1.0) return;
        if (!std::isfinite(current.total) || current.total < 0) {
            reason = Reason::Invalid;
        } else if (!previous || !std::isfinite(previous->total) || previous->total < 0 ||
                   previous->resolution_us != current.resolution_us) {
            reason = Reason::WarmingUp;
        } else if (!fresh) {
            reason = Reason::Expired;
        } else if (current.count < previous->count || current.total < previous->total) {
            reason = Reason::CounterReset;
        } else if (current.count == previous->count) {
            reason = Reason::NoSamples;
        } else {
            const auto n = current.count - previous->count;
            if (n > (std::numeric_limits<std::uint64_t>::max)() - count) {
                reason = Reason::Invalid;
                return;
            }
            if (!count) resolution_us = current.resolution_us;
            if (resolution_us != current.resolution_us) resolution_us = 0;
            seconds += current.total - previous->total;
            count += n;
        }
    }
    PipelineMetric Result() const {
        if (!count) return {-1, 0, reason};
        const double value = Metric(seconds * 1000.0 / static_cast<double>(count));
        return {value, count, value < 0 ? Reason::Invalid :
                value == 0 && resolution_us ? Reason::QuantizedZero : Reason::Ok, resolution_us};
    }
};

inline PipelineMetric Frames(PipelineFrameSample sample, bool seen, bool fresh, bool draw = false) {
    if (!seen) return {-1, 0, Reason::WarmingUp, 1};
    if (!fresh) return {-1, 0, Reason::Expired, 1};
    if (!sample.count) return {-1, 0, draw ? Reason::NotReported : Reason::NoSamples, 1};
    return {sample.Ms(), sample.count, sample.total_us ? Reason::Ok : Reason::QuantizedZero, 1};
}

struct Definition {
    const char* name;
    const char* unit;
    const char* source;
    const char* aggregation;
};

inline constexpr Definition kDefinitions[] = {
    {"captureMs", "ms/frame", "rtc_entry_to_preprocess", "mean"},
    {"encodeMs", "ms/frame", "outbound.totalEncodeTime", "delta_mean"},
    {"sendQueueMs", "ms/packet", "outbound.totalPacketSendDelay", "delta_mean"},
    {"linkRttMs", "ms", "selected_candidate_pair.currentRoundTripTime", "latest"},
    {"networkRttEstimateMs", "ms", "local_and_remote_link_rtt", "half_sum"},
    {"assemblyMs", "ms/frame", "inbound.totalAssemblyTime", "multi_packet_delta_mean"},
    {"jitterBufferMs", "ms/output", "inbound.jitterBufferDelay", "delta_mean"},
    {"decodeMs", "ms/frame", "inbound.totalDecodeTime", "delta_mean"},
    {"renderMs", "ms/frame", "decode_delivery_to_first_submit", "mean"},
    {"renderDrawMs", "ms/frame", "draw_submit", "mean"},
    {"audioPlayoutMs", "ms/sample", "playout.totalPlayoutDelay", "delta_mean"}
};

inline const char* ReasonName(Reason reason) {
    switch (reason) {
    case Reason::WarmingUp: return "warming_up";
    case Reason::NoSamples: return "no_samples";
    case Reason::CounterReset: return "counter_reset";
    case Reason::Invalid: return "invalid";
    case Reason::Expired: return "expired";
    case Reason::Ok: return "ok";
    case Reason::RemoteWindowUnknown: return "remote_window_unknown";
    case Reason::QuantizedZero: return "quantized_zero";
    case Reason::Unsupported: return "unsupported";
    case Reason::NotApplicable: return "not_applicable";
    default: return "not_reported";
    }
}

inline const char* Availability(Reason reason) {
    switch (reason) {
    case Reason::Ok: case Reason::RemoteWindowUnknown: case Reason::QuantizedZero: return "valid";
    case Reason::WarmingUp: return "warming_up";
    case Reason::Expired: return "stale";
    case Reason::Invalid: case Reason::CounterReset: return "invalid";
    case Reason::Unsupported: return "unsupported";
    case Reason::NotApplicable: return "not_expected";
    default: return "unknown";
    }
}

inline Json Project(const PipelineLatencyWindow& window, Stage stage,
                    PipelineMetric sample, bool local) {
    const auto& def = kDefinitions[static_cast<std::size_t>(stage)];
    const bool remote = !local && stage <= Stage::SendQueue;
    const bool estimate = stage == Stage::NetworkEstimate;
    const bool frames = stage == Stage::Capture || stage == Stage::Submit || stage == Stage::Draw;
    const bool rtt = stage == Stage::LinkRtt;
    const bool window_known = !remote && !estimate && !rtt && sample.reason != Reason::NotApplicable;
    const bool valid = sample.reason == Reason::Ok || sample.reason == Reason::QuantizedZero ||
                       sample.reason == Reason::RemoteWindowUnknown;
    if (valid && Metric(sample.ms) < 0) sample.reason = Reason::Invalid;
    const bool known_count = window_known && sample.reason != Reason::NotReported &&
                             sample.reason != Reason::Unsupported;
    return {{"metric", def.name}, {"unit", def.unit}, {"source", remote ? "publisher_v1" : def.source},
        {"aggregation", def.aggregation}, {"scope", stage == Stage::AudioPlayout ? "room" :
            rtt ? "link" : remote ? "publisher_track" : "track"},
        {"estimate", estimate}, {"availability", Availability(sample.reason)},
        {"reason", ReasonName(sample.reason)}, {"revision", window.revision},
        {"value", valid && sample.reason != Reason::Invalid ? Json(sample.ms) : Json(nullptr)},
        {"sampleCount", known_count ? Json(sample.count) : Json(nullptr)},
        {"resolutionUs", sample.resolution_us ? Json(sample.resolution_us) : Json(nullptr)},
        {"clockDomain", remote || estimate ? "unknown" : frames ? "steady" : "webrtc"},
        {"windowBasis", !window_known ? "unknown" : frames ? "session_steady_drain" : "session_steady_request"},
        {"windowStartUs", window_known ? Json(frames ? window.start_us : window.request_start_us) : Json(nullptr)},
        {"windowEndUs", window_known ? Json(frames ? window.end_us : window.request_end_us) : Json(nullptr)}};
}

inline Json ProjectRows(const PipelineLatencyWindow& window,
                        const std::vector<std::string>* legacy_sids = nullptr,
                        std::chrono::steady_clock::time_point observed_at = {}) {
    Json rows = Json::array();
    // Both JNI and Harmony v1 have a fixed 32 KiB buffer for all 32 tracks.
    const auto audio = legacy_sids ? Json(nullptr) : Project(window, Stage::AudioPlayout, window.audio_playout, true);
    const auto common = [&](Json& row) {
        row["audioPlayoutMs"] = window.audio_playout.ms;
        if (legacy_sids) return;
        row["version"] = 1;
        row["revision"] = window.revision;
        row["roomGeneration"] = window.room_generation;
        row["windowStartUs"] = window.start_us;
        row["windowEndUs"] = window.end_us;
        row["metrics"]["audioPlayoutMs"] = audio;
    };
    if (window.rows.empty() && (!legacy_sids || window.audio_playout.ms >= 0)) {
        Json row = {{"kind", "room_audio"}};
        common(row);
        rows.push_back(std::move(row));
    }
    for (const auto& track : window.rows) {
        if (rows.size() >= kMaxPipelineTracks) break;
        Json row = {{"local", track.local}};
        if (legacy_sids) {
            if (rows.size() >= legacy_sids->size()) break;
            row["trackSid"] = (*legacy_sids)[rows.size()];
        } else {
            row["trackIndex"] = track.track_index;
            if (track.local) row["captureOverwrittenTotal"] = track.capture_overwritten_total;
            else {
                row["remoteAgeMs"] = track.remote_age_ms >= 0 ? Json(track.remote_age_ms) : Json(nullptr);
                row["remoteWindowKnown"] = false;
            }
        }
        const bool expired = legacy_sids && !track.local && track.remote_age_ms >= 0 &&
            observed_at > window.sampled_at && observed_at - window.sampled_at +
                std::chrono::milliseconds(track.remote_age_ms) > kPipelineLifetime;
        common(row);
        for (std::size_t i = 0; i < track.metrics.size(); ++i) {
            const auto* name = kDefinitions[i].name;
            const auto stage = static_cast<Stage>(i);
            if (legacy_sids)
                row[name] = expired && (stage <= Stage::SendQueue || stage == Stage::NetworkEstimate)
                    ? -1.0 : Metric(track.metrics[i].ms);
            else
                row["metrics"][name] = Project(window, stage, track.metrics[i], track.local);
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

} // namespace livekit::telemetry::pipeline
