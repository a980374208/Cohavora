// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "telemetry/pipeline_latency_metrics.h"

namespace livekit::telemetry::pipeline {

inline constexpr std::string_view kHistoryPrefix = "pipeline.v1.";

// Keep the enclosing snapshot revision for v1 checkpoint readers. New readers
// use the window revision and anonymous binding index, never a media identifier.
inline Json HistoryMetric(const PipelineLatencyWindow& w, const PipelineLatencyRow* track,
                          Stage stage, PipelineMetric sample) {
    auto out = Project(w, stage, sample, track && track->local);
    out["key"] = std::string(kHistoryPrefix) + kDefinitions[static_cast<std::size_t>(stage)].name;
    out["pipelineRevision"] = w.revision;
    out["roomGeneration"] = w.room_generation;
    out["trackIndex"] = track ? track->track_index : 0;
    out["local"] = track ? Json(track->local) : Json(nullptr);
    if (track && !track->local && (stage <= Stage::SendQueue || stage == Stage::NetworkEstimate)) {
        out["remoteWindowKnown"] = false;
        out["remoteAgeMs"] = track->remote_age_ms < 0 ? Json(nullptr) : Json(track->remote_age_ms);
    }
    if (track && track->local && stage == Stage::Capture)
        out["captureOverwrittenTotal"] = track->capture_overwritten_total;
    return out;
}

// Old reports are untrusted files. Recreate the vocabulary from the producer's
// finite catalog; never copy unknown strings, objects, or the original row.
inline Json SafeHistoryMetric(const Json& in, const std::string& key) {
    if (!key.starts_with(kHistoryPrefix)) return nullptr;
    std::size_t i = 0;
    for (; i < std::size(kDefinitions); ++i)
        if (std::string_view(key).substr(kHistoryPrefix.size()) == kDefinitions[i].name) break;
    if (i == std::size(kDefinitions)) return nullptr;
    const auto stage = static_cast<Stage>(i);
    const auto number = [&](const char* field) {
        return in.contains(field) && in.at(field).is_number_unsigned();
    };
    if (!number("pipelineRevision") || !number("roomGeneration") || !number("trackIndex")) return nullptr;
    PipelineLatencyWindow window;
    window.revision = in.at("pipelineRevision").get<std::uint64_t>();
    window.room_generation = in.at("roomGeneration").get<std::uint64_t>();
    PipelineLatencyRow track;
    track.track_index = in.at("trackIndex").get<std::uint64_t>();
    if (!window.revision || (stage == Stage::AudioPlayout) != (track.track_index == 0)) return nullptr;
    if (track.track_index) {
        if (!in.contains("local") || !in.at("local").is_boolean()) return nullptr;
        track.local = in.at("local").get<bool>();
        if (number("captureOverwrittenTotal"))
            track.capture_overwritten_total = in.at("captureOverwrittenTotal").get<std::uint64_t>();
        if (number("remoteAgeMs")) track.remote_age_ms = in.at("remoteAgeMs").get<std::int64_t>();
    }
    PipelineMetric metric;
    metric.reason = Reason::Invalid;
    for (unsigned n = 0; n <= static_cast<unsigned>(Reason::NotApplicable); ++n) {
        const auto reason = static_cast<Reason>(n);
        if (in.contains("reason") && in.at("reason") == ReasonName(reason)) metric.reason = reason;
    }
    if (in.at("value").is_number()) metric.ms = Metric(in.at("value").get<double>());
    if (number("sampleCount")) metric.count = in.at("sampleCount").get<std::uint64_t>();
    if (number("resolutionUs") && (in.at("resolutionUs") == 1 || in.at("resolutionUs") == 1000))
        metric.resolution_us = in.at("resolutionUs").get<std::uint32_t>();
    if (number("windowStartUs") && number("windowEndUs")) {
        window.start_us = window.request_start_us = in.at("windowStartUs").get<std::int64_t>();
        window.end_us = window.request_end_us = in.at("windowEndUs").get<std::int64_t>();
        if (window.start_us < 0 || window.end_us < window.start_us) return nullptr;
    }
    auto safe = HistoryMetric(window, track.track_index ? &track : nullptr, stage, metric);
    for (const auto* field : {"windowStartUs", "windowEndUs", "sampleCount", "resolutionUs",
                              "availability", "value", "reason"})
        if (!in.contains(field) || safe.at(field) != in.at(field)) return nullptr;
    return safe;
}

} // namespace livekit::telemetry::pipeline
