// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "render/owned_i420_frame.h"
#include "telemetry/sampled_frame_trace.h"
#include "telemetry/session_telemetry.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace livekit::detail {

inline telemetry::MediaExpectationReason ToTelemetryRenderReason(
        render::RenderExpectationReason reason) {
    switch (reason) {
    case render::RenderExpectationReason::SurfaceVisible:
        return telemetry::MediaExpectationReason::SurfaceVisible;
    case render::RenderExpectationReason::WindowMinimized:
        return telemetry::MediaExpectationReason::WindowMinimized;
    case render::RenderExpectationReason::StreamPaused:
        return telemetry::MediaExpectationReason::StreamPaused;
    case render::RenderExpectationReason::BindingEnded:
        return telemetry::MediaExpectationReason::RenderBindingEnded;
    case render::RenderExpectationReason::SurfaceHidden:
        return telemetry::MediaExpectationReason::SurfaceHidden;
    }
    return telemetry::MediaExpectationReason::SurfaceHidden;
}

class TelemetryRenderSubmitObserver final : public render::RenderSubmitObserver {
public:
    TelemetryRenderSubmitObserver(
        std::weak_ptr<telemetry::SessionTelemetry> telemetry,
        std::string series_key,
        std::uint64_t room_generation,
        std::uint64_t binding_epoch,
        std::shared_ptr<telemetry::RenderActivityProbe> probe,
        std::shared_ptr<const std::atomic<bool>> frame_trace_active = {})
        : telemetry_(std::move(telemetry))
        , series_key_(std::move(series_key))
        , room_generation_(room_generation)
        , binding_epoch_(binding_epoch)
        , probe_(std::move(probe))
        , frame_trace_active_(std::move(frame_trace_active)) {}

    void SetExpected(
            bool expected,
            render::RenderExpectationReason reason,
            Clock::time_point source_time) override {
        if (!probe_ || !probe_->active.load(std::memory_order_acquire)) return;
        // Only SessionTelemetry consumes the previous submission on a visibility edge.
        if (probe_->expected.load(std::memory_order_acquire) == expected) return;
        if (const auto telemetry = telemetry_.lock()) {
            telemetry->SetRemoteVideoRenderExpected(
                series_key_, room_generation_, binding_epoch_, probe_, expected,
                ToTelemetryRenderReason(reason), source_time);
        }
    }

    void OnSubmitted(
            const render::RenderFrameMetadata& metadata,
            const char* measurement_point,
            Clock::time_point source_time) override {
        if (!probe_ || !probe_->active.load(std::memory_order_acquire) ||
            metadata.series_key != series_key_ ||
            metadata.room_generation != room_generation_ ||
            metadata.binding_epoch != binding_epoch_) {
            return;
        }
        auto previous = probe_->pipeline_last_token.load(std::memory_order_relaxed);
        while (metadata.frame_token > previous) {
            if (probe_->pipeline_last_token.compare_exchange_weak(
                    previous, metadata.frame_token, std::memory_order_relaxed)) {
                if (metadata.decoded_at != Clock::time_point{}) {
                    probe_->pipeline_submit.Add(std::chrono::duration_cast<std::chrono::microseconds>(
                        source_time - metadata.decoded_at));
                }
                if (frame_trace_active_ && frame_trace_active_->load(std::memory_order_acquire) &&
                    metadata.packet_metadata && metadata.packet_metadata->frame_id &&
                    telemetry::sampled::recorder.Active()) {
                    const auto submit_us = std::chrono::duration_cast<std::chrono::microseconds>(
                        source_time.time_since_epoch()).count();
                    telemetry::sampled::recorder.Write(
                        telemetry::sampled::Point::Submitted,
                        *metadata.packet_metadata->frame_id,
                        static_cast<std::uint32_t>(metadata.frame_token),
                        static_cast<std::uint32_t>(binding_epoch_),
                        submit_us);
                }
                break;
            }
        }
        if (const auto telemetry = telemetry_.lock()) {
            telemetry->RecordRemoteVideoRenderSubmit(
                series_key_, room_generation_, binding_epoch_,
                metadata.frame_token, metadata.decoded_at,
                measurement_point ? measurement_point : "render_submit",
                probe_, source_time);
        }
    }

    void OnStageTiming(
            const render::RenderFrameMetadata& metadata,
            const char* measurement_point,
            std::chrono::microseconds duration,
            Clock::time_point) override {
        if (!probe_ || !probe_->active.load(std::memory_order_acquire) ||
            metadata.series_key != series_key_ ||
            metadata.room_generation != room_generation_ ||
            metadata.binding_epoch != binding_epoch_ || !measurement_point ||
            duration.count() < 0) {
            return;
        }
        auto* target = &probe_->draw_submit;
        const std::string_view point(measurement_point);
        if (point == "draw_submit") probe_->pipeline_draw.Add(duration);
        if (point == "qt_cpu_convert") {
            target = &probe_->cpu_convert;
        } else if (point.find("upload") != std::string_view::npos) {
            target = &probe_->upload_submit;
        } else if (point != "qt_cpu_paint") {
            // Whole-scene GPU draw/present costs use the session canvas sink.
            return;
        }
        target->samples.fetch_add(1, std::memory_order_relaxed);
        target->total_us.fetch_add(duration.count(), std::memory_order_relaxed);
        auto maximum = target->maximum_us.load(std::memory_order_relaxed);
        while (duration.count() > maximum &&
               !target->maximum_us.compare_exchange_weak(
                   maximum, duration.count(), std::memory_order_relaxed)) {
        }
    }

    std::shared_ptr<render::CanvasRenderTimingObserver> CanvasTimingObserver(
            const render::RenderFrameMetadata& metadata) override {
        if (!probe_ || !probe_->active.load(std::memory_order_acquire) ||
            metadata.series_key != series_key_ ||
            metadata.room_generation != room_generation_ ||
            metadata.binding_epoch != binding_epoch_) {
            return {};
        }
        if (const auto telemetry = telemetry_.lock()) {
            return telemetry->canvasRenderProbe();
        }
        return {};
    }

private:
    std::weak_ptr<telemetry::SessionTelemetry> telemetry_;
    std::string series_key_;
    std::uint64_t room_generation_ = 0;
    std::uint64_t binding_epoch_ = 0;
    std::shared_ptr<telemetry::RenderActivityProbe> probe_;
    std::shared_ptr<const std::atomic<bool>> frame_trace_active_;
};

} // namespace livekit::detail
