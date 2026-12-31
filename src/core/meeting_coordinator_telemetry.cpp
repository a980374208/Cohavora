// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/detail/meeting_coordinator_internal.h"
#include "src/telemetry/pipeline_latency.h"
#include "src/telemetry/stats.h"
#include "src/telemetry/telemetry_report.h"

#include <QtCore/QJsonArray>
#include <QtCore/QMetaMethod>
#include <QtCore/QPointer>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace OpenMeeting {
namespace {
livekit::diagnostic::Outcome DiagnosticOutcome(
    livekit::telemetry::OperationOutcome outcome) noexcept {
    using Source = livekit::telemetry::OperationOutcome;
    using Target = livekit::diagnostic::Outcome;
    switch (outcome) {
    case Source::Success: return Target::Success;
    case Source::DegradedSuccess: return Target::DegradedSuccess;
    case Source::Timeout: return Target::Timeout;
    case Source::Cancelled: return Target::Cancelled;
    default: return Target::Failure;
    }
}

QVariantMap ProjectRtcInboundAudio(const livekit::telemetry::Snapshot &snapshot) {
    using namespace livekit::telemetry;
    const auto &audio = snapshot.rtc_inbound_audio;
    QVariantMap result;
    const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(
        snapshot.generated_at - audio.received_at).count();
    if (age >= 0) result.insert(QStringLiteral("sampleAgeMs"), QVariant::fromValue<qlonglong>(age));
    result.insert(QStringLiteral("audioConcealmentAvailability"),
                  QString::fromLatin1(AvailabilityName(audio.concealment)));
    result.insert(QStringLiteral("audioJitterBufferAvailability"),
                  QString::fromLatin1(AvailabilityName(audio.jitter_buffer)));
    const auto metric = [&result](const QString &key, double value) {
        if (value >= 0.0 && std::isfinite(value)) result.insert(key, value);
    };
    if (audio.concealment == Availability::Valid) {
        result.insert(QStringLiteral("audioConcealmentPartial"), audio.concealment_partial);
        result.insert(QStringLiteral("audioWindowSamples"), QVariant::fromValue<qulonglong>(audio.samples));
        result.insert(QStringLiteral("audioWindowConcealedSamples"),
                      QVariant::fromValue<qulonglong>(audio.concealed_samples));
        result.insert(QStringLiteral("audioWindowSilentConcealedSamples"),
                      QVariant::fromValue<qulonglong>(audio.silent_concealed_samples));
        result.insert(QStringLiteral("audioWindowConcealmentEvents"),
                      QVariant::fromValue<qulonglong>(audio.concealment_events));
        metric(QStringLiteral("audioConcealedRatio"), audio.concealed_ratio);
        metric(QStringLiteral("audioNonSilentConcealedRatio"), audio.non_silent_concealed_ratio);
    }
    if (audio.jitter_buffer == Availability::Valid) {
        result.insert(QStringLiteral("audioJitterBufferPartial"), audio.jitter_buffer_partial);
        metric(QStringLiteral("audioJitterBufferDelayMs"), audio.delay_ms);
        metric(QStringLiteral("audioJitterBufferTargetDelayMs"), audio.target_delay_ms);
        metric(QStringLiteral("audioJitterBufferMinimumDelayMs"), audio.minimum_delay_ms);
    }
    return result;
}

QVariantList ProjectVideoLayers(const livekit::telemetry::Snapshot &snapshot) {
    QVariantList layers;
    layers.reserve(static_cast<qsizetype>(snapshot.video_layers.size()));
    for (const auto &layer : snapshot.video_layers) {
        QVariantMap row;
        row.insert(QStringLiteral("direction"), layer.outbound
            ? QStringLiteral("outbound") : QStringLiteral("inbound"));
        row.insert(QStringLiteral("layer"), QString::fromLatin1(
            layer.layer.data(), static_cast<qsizetype>(layer.layer.size())));
        // Omit unavailable counters. Zero is a measured interval with no change.
        const auto add = [&row](const QString &key, const auto &value) {
            if (value) row.insert(key, QVariant::fromValue(*value));
        };
        add(QStringLiteral("width"), layer.width);
        add(QStringLiteral("height"), layer.height);
        add(QStringLiteral("intervalMs"), layer.interval_ms);
        add(QStringLiteral("bytes"), layer.bytes);
        add(QStringLiteral("packets"), layer.packets);
        add(QStringLiteral("keyFrames"), layer.key_frames);
        add(QStringLiteral("bitrateBps"), layer.bitrate_bps);
        add(QStringLiteral("retransmittedBytes"), layer.retransmitted_bytes);
        add(QStringLiteral("retransmittedPackets"), layer.retransmitted_packets);
        add(QStringLiteral("retransmittedBitrateBps"), layer.retransmitted_bitrate_bps);
        layers.push_back(std::move(row));
    }
    return layers;
}
} // namespace

void mc_detail::SetStatsSamplingOnStrand(
    livekit::telemetry::SessionTelemetry &telemetry,
    const std::shared_ptr<livekit::Room> &room, bool enabled) {
    if (enabled == telemetry.IsStatsSamplingEnabledOnStrand()) return;
    if (!enabled) {
        telemetry.StopStatsSamplingOnStrand();
        room->ResetPipelineSampling();
        return;
    }
    telemetry.StartStatsSamplingOnStrand(
        [weakRoom = std::weak_ptr<livekit::Room>(room)](
            livekit::telemetry::SessionTelemetry::LateCompletion late)
            -> asio::awaitable<livekit::RoomStatsReport> {
            if (auto current = weakRoom.lock()) {
                co_return co_await current->GetStats(std::move(late));
            }
            co_return livekit::RoomStatsReport{};
        });
}

QVariantMap ProjectPipelineLatency(
    const livekit::telemetry::Snapshot &snapshot,
    std::chrono::steady_clock::time_point presentedAt) {
    QVariantMap result;
    result.insert(QStringLiteral("enabled"), snapshot.stats_sampling_enabled);
    result.insert(QStringLiteral("revision"), QVariant::fromValue<qulonglong>(snapshot.revision));
    result.insert(QStringLiteral("presentCount"), QVariant::fromValue<qulonglong>(snapshot.render_present_block_samples));
    result.insert(QStringLiteral("presentUs"), QVariant::fromValue<qlonglong>(snapshot.render_present_block_total_us));
    if (snapshot.stats_sampling_enabled && snapshot.pipeline_latency) {
        const auto &window = *snapshot.pipeline_latency;
        const auto json = livekit::telemetry::PipelineLatencyJson(window);
        const auto document = QJsonDocument::fromJson(QByteArray::fromStdString(json));
        if (!document.isArray() || window.sampled_at == std::chrono::steady_clock::time_point{} ||
                presentedAt < window.sampled_at) {
            result.insert(QStringLiteral("invalid"), true);
        } else {
            result.insert(QStringLiteral("rows"), document.array().toVariantList());
            result.insert(QStringLiteral("ageMs"), QVariant::fromValue<qlonglong>(
                std::chrono::duration_cast<std::chrono::milliseconds>(presentedAt - window.sampled_at).count()));
        }
    }
    return result;
}

QVariantMap ProjectTelemetrySnapshot(
    const livekit::telemetry::Snapshot &snapshot) {
    QVariantMap result;
    result.insert(QStringLiteral("sessionGeneration"),
                  QVariant::fromValue<qulonglong>(snapshot.session_generation));
    result.insert(QStringLiteral("schemaVersion"),
                  livekit::telemetry::kTelemetryReportSchemaVersion);
    result.insert(QStringLiteral("definitionVersion"),
                  livekit::telemetry::kTelemetryDefinitionVersion);
    result.insert(QStringLiteral("revision"),
                  QVariant::fromValue<qulonglong>(snapshot.revision));
    result.insert(QStringLiteral("sessionComplete"), snapshot.session_complete);
    result.insert(QStringLiteral("availability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.availability)));
    result.insert(QStringLiteral("reason"), QString::fromStdString(snapshot.reason));
    result.insert(QStringLiteral("sampleAgeMs"), QVariant::fromValue<qlonglong>(snapshot.sample_age_ms));
    result.insert(QStringLiteral("coverage"), snapshot.coverage);
    result.insert(QStringLiteral("sessionDurationAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.session_duration_availability)));
    result.insert(QStringLiteral("sessionDurationReason"),
                  QString::fromStdString(snapshot.session_duration_reason));
    result.insert(QStringLiteral("sessionDurationMeasurementPoint"),
                  QString::fromStdString(
                      snapshot.session_duration_measurement_point));
    result.insert(QStringLiteral("sessionDurationMs"), QVariant::fromValue<qlonglong>(snapshot.session_duration_ms));
    result.insert(QStringLiteral("usableDurationAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.usable_duration_availability)));
    result.insert(QStringLiteral("usableDurationReason"),
                  QString::fromStdString(snapshot.usable_duration_reason));
    result.insert(QStringLiteral("usableDurationMeasurementPoint"),
                  QString::fromStdString(
                      snapshot.usable_duration_measurement_point));
    result.insert(QStringLiteral("usableDurationMs"), QVariant::fromValue<qlonglong>(snapshot.usable_duration_ms));
    result.insert(QStringLiteral("admissionToUsableAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.admission_to_usable_availability)));
    result.insert(QStringLiteral("admissionToUsableReason"),
                  QString::fromStdString(snapshot.admission_to_usable_reason));
    result.insert(QStringLiteral("admissionToUsableMs"),
                  QVariant::fromValue<qlonglong>(snapshot.admission_to_usable_ms));
    result.insert(QStringLiteral("queueCapacity"),
                  QVariant::fromValue<qulonglong>(snapshot.queue_capacity));
    result.insert(QStringLiteral("queueDepth"),
                  QVariant::fromValue<qulonglong>(snapshot.queue_depth));
    result.insert(QStringLiteral("queueHighWater"),
                  QVariant::fromValue<qulonglong>(snapshot.queue_high_water));
    result.insert(QStringLiteral("capacityDrops"),
                  QVariant::fromValue<qulonglong>(snapshot.capacity_drops));
    result.insert(QStringLiteral("stoppedDrops"),
                  QVariant::fromValue<qulonglong>(snapshot.stopped_drops));
    result.insert(QStringLiteral("staleGenerationDrops"),
                  QVariant::fromValue<qulonglong>(snapshot.stale_generation_drops));
    result.insert(QStringLiteral("outOfOrderDrops"),
                  QVariant::fromValue<qulonglong>(snapshot.out_of_order_drops));
    result.insert(QStringLiteral("lateCallbacks"),
                  QVariant::fromValue<qulonglong>(snapshot.late_callbacks));
    result.insert(QStringLiteral("mappingFailures"),
                  QVariant::fromValue<qulonglong>(snapshot.mapping_failures));
    result.insert(QStringLiteral("counterResets"),
                  QVariant::fromValue<qulonglong>(snapshot.counter_resets));
    result.insert(QStringLiteral("validSamples"),
                  QVariant::fromValue<qulonglong>(snapshot.valid_samples));
    result.insert(QStringLiteral("unavailableSamples"),
                  QVariant::fromValue<qulonglong>(snapshot.unavailable_samples));
    result.insert(QStringLiteral("eventQueueLagAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.event_queue_lag_availability)));
    result.insert(QStringLiteral("eventQueueLagReason"),
                  QString::fromStdString(snapshot.event_queue_lag_reason));
    result.insert(QStringLiteral("eventQueueLagSamples"),
                  QVariant::fromValue<qulonglong>(snapshot.event_queue_lag_samples));
    result.insert(QStringLiteral("lastEventQueueLagMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_event_queue_lag_ms));
    result.insert(QStringLiteral("maximumEventQueueLagMs"),
                  QVariant::fromValue<qlonglong>(snapshot.maximum_event_queue_lag_ms));
    result.insert(QStringLiteral("resourceAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.resource_availability)));
    result.insert(QStringLiteral("resourceReason"),
                  QString::fromStdString(snapshot.resource_reason));
    result.insert(QStringLiteral("resourceSampleAgeMs"),
                  QVariant::fromValue<qlonglong>(snapshot.resource_sample_age_ms));
    result.insert(QStringLiteral("resourceSamples"),
                  QVariant::fromValue<qulonglong>(snapshot.resource_samples));
    result.insert(QStringLiteral("resourceSampleFailures"),
                  QVariant::fromValue<qulonglong>(snapshot.resource_sample_failures));
    result.insert(QStringLiteral("lastResourceSampleUs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_resource_sample_us));
    result.insert(QStringLiteral("cpuAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.cpu_availability)));
    result.insert(QStringLiteral("cpuReason"),
                  QString::fromStdString(snapshot.cpu_reason));
    result.insert(QStringLiteral("processCpuPercent"),
                  snapshot.process_cpu_percent);
    result.insert(QStringLiteral("logicalProcessorCount"),
                  snapshot.logical_processor_count);
    result.insert(QStringLiteral("memoryAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.memory_availability)));
    result.insert(QStringLiteral("memoryReason"),
                  QString::fromStdString(snapshot.memory_reason));
    result.insert(QStringLiteral("workingSetBytes"),
                  QVariant::fromValue<qulonglong>(snapshot.working_set_bytes));
    result.insert(QStringLiteral("peakWorkingSetBytes"),
                  QVariant::fromValue<qulonglong>(snapshot.peak_working_set_bytes));
    result.insert(QStringLiteral("privateBytes"),
                  QVariant::fromValue<qulonglong>(snapshot.private_bytes));
    result.insert(QStringLiteral("threadCountAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.thread_count_availability)));
    result.insert(QStringLiteral("threadCountReason"),
                  QString::fromStdString(snapshot.thread_count_reason));
    result.insert(QStringLiteral("processThreadCount"),
                  snapshot.process_thread_count);
    result.insert(QStringLiteral("threadCountSampleAgeMs"),
                  QVariant::fromValue<qlonglong>(snapshot.thread_count_sample_age_ms));
    result.insert(QStringLiteral("handleCountAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.handle_count_availability)));
    result.insert(QStringLiteral("handleCountReason"),
                  QString::fromStdString(snapshot.handle_count_reason));
    result.insert(QStringLiteral("processHandleCount"),
                  snapshot.process_handle_count);
    result.insert(QStringLiteral("gpuResourceAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.gpu_resource_availability)));
    result.insert(QStringLiteral("gpuResourceReason"),
                  QString::fromStdString(snapshot.gpu_resource_reason));
    result.insert(QStringLiteral("resourceTrendAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.resource_trend_availability)));
    result.insert(QStringLiteral("resourceTrendReason"),
                  QString::fromStdString(snapshot.resource_trend_reason));
    result.insert(QStringLiteral("resourceTrendSamples"),
                  QVariant::fromValue<qulonglong>(snapshot.resource_trend_samples));
    result.insert(QStringLiteral("resourceTrendSpanMs"),
                  QVariant::fromValue<qlonglong>(snapshot.resource_trend_span_ms));
    result.insert(QStringLiteral("resourceTrendCoverage"),
                  snapshot.resource_trend_coverage);
    result.insert(QStringLiteral("minimumWorkingSetBytes"),
                  QVariant::fromValue<qulonglong>(snapshot.minimum_working_set_bytes));
    result.insert(QStringLiteral("maximumWorkingSetBytes"),
                  QVariant::fromValue<qulonglong>(snapshot.maximum_working_set_bytes));
    result.insert(QStringLiteral("minimumPrivateBytes"),
                  QVariant::fromValue<qulonglong>(snapshot.minimum_private_bytes));
    result.insert(QStringLiteral("maximumPrivateBytes"),
                  QVariant::fromValue<qulonglong>(snapshot.maximum_private_bytes));
    result.insert(QStringLiteral("minimumThreadCount"),
                  snapshot.minimum_thread_count);
    result.insert(QStringLiteral("maximumThreadCount"),
                  snapshot.maximum_thread_count);
    result.insert(QStringLiteral("minimumHandleCount"),
                  snapshot.minimum_handle_count);
    result.insert(QStringLiteral("maximumHandleCount"),
                  snapshot.maximum_handle_count);
    result.insert(QStringLiteral("privateBytesGrowthMibPerMinute"),
                  snapshot.private_bytes_growth_mib_per_minute);
    result.insert(QStringLiteral("threadGrowthPerHour"),
                  snapshot.thread_growth_per_hour);
    result.insert(QStringLiteral("handleGrowthPerHour"),
                  snapshot.handle_growth_per_hour);
    result.insert(QStringLiteral("resourceSessionDeltaAvailability"),
                  QString::fromLatin1(livekit::telemetry::AvailabilityName(
                      snapshot.resource_session_delta_availability)));
    result.insert(QStringLiteral("resourceSessionDeltaReason"),
                  QString::fromStdString(snapshot.resource_session_delta_reason));
    result.insert(QStringLiteral("workingSetDeltaBytes"),
                  QVariant::fromValue<qlonglong>(snapshot.working_set_delta_bytes));
    result.insert(QStringLiteral("privateBytesDelta"),
                  QVariant::fromValue<qlonglong>(snapshot.private_bytes_delta));
    result.insert(QStringLiteral("threadCountDelta"),
                  QVariant::fromValue<qlonglong>(snapshot.thread_count_delta));
    result.insert(QStringLiteral("handleCountDelta"),
                  QVariant::fromValue<qlonglong>(snapshot.handle_count_delta));
    result.insert(QStringLiteral("resourceFinalDeltaAvailability"),
                  QString::fromLatin1(livekit::telemetry::AvailabilityName(
                      snapshot.resource_final_delta_availability)));
    result.insert(QStringLiteral("resourceFinalDeltaReason"),
                  QString::fromStdString(snapshot.resource_final_delta_reason));
    result.insert(QStringLiteral("resourceReturnAvailability"),
                  QString::fromLatin1(livekit::telemetry::AvailabilityName(
                      snapshot.resource_return_availability)));
    result.insert(QStringLiteral("resourceReturnReason"),
                  QString::fromStdString(snapshot.resource_return_reason));
    result.insert(QStringLiteral("internalResourceAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.internal_resource_availability)));
    result.insert(QStringLiteral("internalResourceReason"),
                  QString::fromStdString(snapshot.internal_resource_reason));
    result.insert(QStringLiteral("activeNativeBindings"),
                  QVariant::fromValue<qulonglong>(snapshot.active_native_bindings));
    result.insert(QStringLiteral("activeLocalMediaStreams"),
                  QVariant::fromValue<qulonglong>(snapshot.active_local_media_streams));
    result.insert(QStringLiteral("activeRouterSlots"),
                  QVariant::fromValue<qulonglong>(snapshot.active_router_slots));
    result.insert(QStringLiteral("routerQueueAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.router_queue_availability)));
    result.insert(QStringLiteral("routerQueueReason"),
                  QString::fromStdString(snapshot.router_queue_reason));
    result.insert(QStringLiteral("routerFramesSubmitted"),
                  QVariant::fromValue<qulonglong>(snapshot.router_frames_submitted));
    result.insert(QStringLiteral("routerFramesReplaced"),
                  QVariant::fromValue<qulonglong>(snapshot.router_frames_replaced));
    result.insert(QStringLiteral("routerCapacityDrops"),
                  QVariant::fromValue<qulonglong>(snapshot.router_capacity_drops));
    result.insert(QStringLiteral("exportQueueAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.export_queue_availability)));
    result.insert(QStringLiteral("exportQueueReason"),
                  QString::fromStdString(snapshot.export_queue_reason));
    result.insert(QStringLiteral("telemetryCostAvailability"),
                  QString::fromLatin1(livekit::telemetry::AvailabilityName(
                      snapshot.telemetry_cost_availability)));
    result.insert(QStringLiteral("telemetryCostReason"),
                  QString::fromStdString(snapshot.telemetry_cost_reason));
    result.insert(QStringLiteral("telemetrySnapshotPublications"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.telemetry_snapshot_publications));
    result.insert(QStringLiteral("totalResourceSampleUs"),
                  QVariant::fromValue<qlonglong>(snapshot.total_resource_sample_us));
    result.insert(QStringLiteral("maximumResourceSampleUs"),
                  QVariant::fromValue<qlonglong>(snapshot.maximum_resource_sample_us));
    result.insert(QStringLiteral("averageResourceSampleUs"),
                  snapshot.average_resource_sample_us);
    result.insert(QStringLiteral("lastSnapshotBuildUs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_snapshot_build_us));
    result.insert(QStringLiteral("maximumSnapshotBuildUs"),
                  QVariant::fromValue<qlonglong>(snapshot.maximum_snapshot_build_us));
    result.insert(QStringLiteral("totalSnapshotBuildUs"),
                  QVariant::fromValue<qlonglong>(snapshot.total_snapshot_build_us));
    result.insert(QStringLiteral("lastSnapshotCallbackUs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_snapshot_callback_us));
    result.insert(QStringLiteral("maximumSnapshotCallbackUs"),
                  QVariant::fromValue<qlonglong>(snapshot.maximum_snapshot_callback_us));
    result.insert(QStringLiteral("totalSnapshotCallbackUs"),
                  QVariant::fromValue<qlonglong>(snapshot.total_snapshot_callback_us));
    result.insert(QStringLiteral("telemetryObservedCostRatio"),
                  snapshot.telemetry_observed_cost_ratio);
    result.insert(QStringLiteral("telemetryAbAvailability"),
                  QString::fromLatin1(livekit::telemetry::AvailabilityName(
                      snapshot.telemetry_ab_availability)));
    result.insert(QStringLiteral("telemetryAbReason"),
                  QString::fromStdString(snapshot.telemetry_ab_reason));
    if (const auto ledger = livekit::telemetry::InstalledStabilityLedger()) {
        const auto stability = ledger->Summary();
        result.insert(QStringLiteral("stabilityLedgerAvailability"),
                      QString::fromStdString(stability.ledger_availability));
        result.insert(QStringLiteral("stabilityLedgerReason"),
                      QString::fromStdString(stability.ledger_reason));
        result.insert(QStringLiteral("confirmedCrashAvailability"),
                      QString::fromStdString(
                          stability.confirmed_crash_availability));
        result.insert(QStringLiteral("confirmedCrashReason"),
                      QString::fromStdString(stability.confirmed_crash_reason));
        result.insert(QStringLiteral("unknownTerminationAvailability"),
                      QString::fromStdString(
                          stability.unknown_termination_availability));
        result.insert(QStringLiteral("unknownTerminationReason"),
                      QString::fromStdString(
                          stability.unknown_termination_reason));
        result.insert(QStringLiteral("processRunsStarted"),
                      QVariant::fromValue<qulonglong>(
                          stability.process_runs_started));
        result.insert(QStringLiteral("processRunsTerminal"),
                      QVariant::fromValue<qulonglong>(
                          stability.process_runs_terminal));
        result.insert(QStringLiteral("cleanProcessExits"),
                      QVariant::fromValue<qulonglong>(
                          stability.clean_process_exits));
        result.insert(QStringLiteral("unknownProcessTerminations"),
                      QVariant::fromValue<qulonglong>(
                          stability.unknown_process_terminations));
        result.insert(QStringLiteral("confirmedProcessCrashes"),
                      QVariant::fromValue<qulonglong>(
                          stability.confirmed_process_crashes));
        result.insert(QStringLiteral("sessionsStarted"),
                      QVariant::fromValue<qulonglong>(stability.sessions_started));
        result.insert(QStringLiteral("sessionsTerminal"),
                      QVariant::fromValue<qulonglong>(stability.sessions_terminal));
        result.insert(QStringLiteral("unknownSessionTerminations"),
                      QVariant::fromValue<qulonglong>(
                          stability.unknown_session_terminations));
        result.insert(QStringLiteral("stabilityCorruptInputs"),
                      QVariant::fromValue<qulonglong>(stability.corrupt_inputs));
        result.insert(QStringLiteral("stabilityWriteFailures"),
                      QVariant::fromValue<qulonglong>(stability.write_failures));
        result.insert(QStringLiteral("stabilityDuplicateTerminals"),
                      QVariant::fromValue<qulonglong>(
                          stability.duplicate_terminals));
        result.insert(QStringLiteral("unknownProcessTerminationRatio"),
                      stability.unknown_process_termination_ratio);
        result.insert(QStringLiteral("confirmedProcessCrashRatio"),
                      stability.confirmed_process_crash_ratio);
    } else {
        result.insert(QStringLiteral("stabilityLedgerAvailability"),
                      QStringLiteral("UNSUPPORTED"));
        result.insert(QStringLiteral("stabilityLedgerReason"),
                      QStringLiteral("process_ledger_not_installed"));
        result.insert(QStringLiteral("confirmedCrashAvailability"),
                      QStringLiteral("UNSUPPORTED"));
        result.insert(QStringLiteral("confirmedCrashReason"),
                      QStringLiteral("crash_evidence_provider_not_configured"));
        result.insert(QStringLiteral("unknownTerminationAvailability"),
                      QStringLiteral("UNKNOWN"));
        result.insert(QStringLiteral("unknownTerminationReason"),
                      QStringLiteral("process_ledger_not_installed"));
    }
    result.insert(QStringLiteral("strandLagAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.strand_lag_availability)));
    result.insert(QStringLiteral("strandLagReason"),
                  QString::fromStdString(snapshot.strand_lag_reason));
    result.insert(QStringLiteral("strandLagSamples"),
                  QVariant::fromValue<qulonglong>(snapshot.strand_lag_samples));
    result.insert(QStringLiteral("lastStrandLagMs"), QVariant::fromValue<qlonglong>(snapshot.last_strand_lag_ms));
    result.insert(QStringLiteral("maximumStrandLagMs"),
                  QVariant::fromValue<qlonglong>(snapshot.maximum_strand_lag_ms));
    result.insert(QStringLiteral("uiLagAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.ui_lag_availability)));
    result.insert(QStringLiteral("uiLagReason"),
                  QString::fromStdString(snapshot.ui_lag_reason));
    result.insert(QStringLiteral("uiLagSamples"),
                  QVariant::fromValue<qulonglong>(snapshot.ui_lag_samples));
    result.insert(QStringLiteral("lastUiLagMs"), QVariant::fromValue<qlonglong>(snapshot.last_ui_lag_ms));
    result.insert(QStringLiteral("maximumUiLagMs"), QVariant::fromValue<qlonglong>(snapshot.maximum_ui_lag_ms));
    result.insert(QStringLiteral("uiProbeTimeouts"),
                  QVariant::fromValue<qulonglong>(snapshot.ui_probe_timeouts));
    result.insert(QStringLiteral("uiProbeSkipped"),
                  QVariant::fromValue<qulonglong>(snapshot.ui_probe_skipped));
    result.insert(QStringLiteral("uiProbeLateCallbacks"),
                  QVariant::fromValue<qulonglong>(snapshot.ui_probe_late_callbacks));
    result.insert(QStringLiteral("uiProbeInFlight"), snapshot.ui_probe_in_flight);
    result.insert(QStringLiteral("statsSamplingEnabled"), snapshot.stats_sampling_enabled);
    result.insert(QStringLiteral("statsInFlight"), snapshot.stats_in_flight);
    result.insert(QStringLiteral("actualPcCount"), snapshot.actual_pc_count);
    result.insert(QStringLiteral("successfulPcCount"), snapshot.successful_pc_count);
    result.insert(QStringLiteral("statsRequestsStarted"),
                  QVariant::fromValue<qulonglong>(snapshot.stats_requests_started));
    result.insert(QStringLiteral("statsRequestsCompleted"),
                  QVariant::fromValue<qulonglong>(snapshot.stats_requests_completed));
    result.insert(QStringLiteral("statsRequestTimeouts"),
                  QVariant::fromValue<qulonglong>(snapshot.stats_request_timeouts));
    result.insert(QStringLiteral("statsRequestRejections"),
                  QVariant::fromValue<qulonglong>(snapshot.stats_request_rejections));
    result.insert(QStringLiteral("statsRequestsSkipped"),
                  QVariant::fromValue<qulonglong>(snapshot.stats_requests_skipped));
    result.insert(QStringLiteral("lastStatsRequestMs"), QVariant::fromValue<qlonglong>(snapshot.last_stats_request_ms));
    result.insert(QStringLiteral("operationsStarted"),
                  QVariant::fromValue<qulonglong>(snapshot.operations_started));
    result.insert(QStringLiteral("operationsTerminal"),
                  QVariant::fromValue<qulonglong>(snapshot.operations_terminal));
    result.insert(QStringLiteral("operationsInflight"),
                  QVariant::fromValue<qulonglong>(snapshot.operations_inflight));
    result.insert(QStringLiteral("operationsMissingStart"),
                  QVariant::fromValue<qulonglong>(snapshot.operations_missing_start));
    result.insert(QStringLiteral("operationsDuplicateTerminal"),
                  QVariant::fromValue<qulonglong>(snapshot.operations_duplicate_terminal));
    result.insert(QStringLiteral("operationsKindMismatch"),
                  QVariant::fromValue<qulonglong>(snapshot.operations_kind_mismatch));
    QVariantList operationSummaries;
    operationSummaries.reserve(static_cast<qsizetype>(snapshot.operation_summaries.size()));
    for (const auto &summary : snapshot.operation_summaries) {
        QVariantMap item;
        item.insert(QStringLiteral("kind"), QString::fromLatin1(
            livekit::telemetry::OperationKindName(summary.kind)));
        item.insert(QStringLiteral("started"),
                    QVariant::fromValue<qulonglong>(summary.started));
        item.insert(QStringLiteral("terminal"),
                    QVariant::fromValue<qulonglong>(summary.terminal));
        item.insert(QStringLiteral("success"),
                    QVariant::fromValue<qulonglong>(summary.success));
        item.insert(QStringLiteral("degradedSuccess"),
                    QVariant::fromValue<qulonglong>(summary.degraded_success));
        item.insert(QStringLiteral("failure"),
                    QVariant::fromValue<qulonglong>(summary.failure));
        item.insert(QStringLiteral("timeout"),
                    QVariant::fromValue<qulonglong>(summary.timeout));
        item.insert(QStringLiteral("cancelled"),
                    QVariant::fromValue<qulonglong>(summary.cancelled));
        item.insert(QStringLiteral("inflight"),
                    QVariant::fromValue<qulonglong>(summary.inflight));
        item.insert(QStringLiteral("lastDurationMs"), QVariant::fromValue<qlonglong>(summary.last_duration_ms));
        operationSummaries.push_back(std::move(item));
    }
    result.insert(QStringLiteral("operationSummaries"), operationSummaries);
    QVariantList productChains;
    productChains.reserve(
        static_cast<qsizetype>(snapshot.metric_product_chains.size()));
    for (const auto &capability : snapshot.metric_product_chains) {
        QVariantMap item;
        item.insert(QStringLiteral("metricId"),
                    QString::fromStdString(capability.metric_id));
        item.insert(QStringLiteral("status"), QString::fromLatin1(
            livekit::telemetry::ProductChainStatusName(capability.status)));
        item.insert(QStringLiteral("reason"),
                    QString::fromStdString(capability.reason));
        productChains.push_back(std::move(item));
    }
    result.insert(QStringLiteral("metricProductChains"), productChains);
    result.insert(QStringLiteral("localPublishMediaAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.local_publish_media_availability)));
    result.insert(QStringLiteral("localPublishMediaReason"),
                  QString::fromStdString(snapshot.local_publish_media_reason));
    result.insert(QStringLiteral("localPublishMediaAlgorithm"),
                  QString::fromStdString(snapshot.local_publish_media_algorithm));
    result.insert(QStringLiteral("localPublications"),
                  QVariant::fromValue<qulonglong>(snapshot.local_publications));
    result.insert(QStringLiteral("activeLocalPublications"),
                  QVariant::fromValue<qulonglong>(snapshot.active_local_publications));
    result.insert(QStringLiteral("expectedLocalPublications"),
                  QVariant::fromValue<qulonglong>(snapshot.expected_local_publications));
    result.insert(QStringLiteral("localPublishNoMedia"),
                  QVariant::fromValue<qulonglong>(snapshot.local_publish_no_media));
    result.insert(QStringLiteral("staleLocalPublicationDrops"),
                  QVariant::fromValue<qulonglong>(snapshot.stale_local_publication_drops));
    result.insert(QStringLiteral("localVideoInjectionAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.local_video_injection_availability)));
    result.insert(QStringLiteral("localVideoInjectionReason"),
                  QString::fromStdString(snapshot.local_video_injection_reason));
    result.insert(QStringLiteral("localVideoInjectionMeasurementPoint"),
                  QString::fromStdString(
                      snapshot.local_video_injection_measurement_point));
    result.insert(QStringLiteral("localVideoFirstInjections"),
                  QVariant::fromValue<qulonglong>(snapshot.local_video_first_injections));
    result.insert(QStringLiteral("lastPublishToVideoInjectionMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_publish_to_video_injection_ms));
    result.insert(QStringLiteral("localVideoEncodeAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.local_video_encode_availability)));
    result.insert(QStringLiteral("localVideoEncodeReason"),
                  QString::fromStdString(snapshot.local_video_encode_reason));
    result.insert(QStringLiteral("localVideoEncodeMeasurementPoint"),
                  QString::fromStdString(
                      snapshot.local_video_encode_measurement_point));
    result.insert(QStringLiteral("localVideoFirstEncodes"),
                  QVariant::fromValue<qulonglong>(snapshot.local_video_first_encodes));
    result.insert(QStringLiteral("lastPublishToVideoEncodeMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_publish_to_video_encode_ms));
    result.insert(QStringLiteral("localRtpSendAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.local_rtp_send_availability)));
    result.insert(QStringLiteral("localRtpSendReason"),
                  QString::fromStdString(snapshot.local_rtp_send_reason));
    result.insert(QStringLiteral("localRtpSendMeasurementPoint"),
                  QString::fromStdString(
                      snapshot.local_rtp_send_measurement_point));
    result.insert(QStringLiteral("localFirstRtpSends"),
                  QVariant::fromValue<qulonglong>(snapshot.local_first_rtp_sends));
    result.insert(QStringLiteral("lastPublishToRtpSendMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_publish_to_rtp_send_ms));
    result.insert(QStringLiteral("localPublishStatsUncertaintyMs"),
                  QVariant::fromValue<qlonglong>(snapshot.local_publish_stats_uncertainty_ms));
    result.insert(QStringLiteral("subscriptionMediaAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.subscription_media_availability)));
    result.insert(QStringLiteral("subscriptionMediaReason"),
                  QString::fromStdString(snapshot.subscription_media_reason));
    result.insert(QStringLiteral("expectedRemoteSubscriptions"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.expected_remote_subscriptions));
    result.insert(QStringLiteral("deliveredRemoteSubscriptions"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.delivered_remote_subscriptions));
    result.insert(QStringLiteral("remoteSubscriptionNoMedia"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.remote_subscription_no_media));
    result.insert(QStringLiteral("longestSubscriptionMediaWaitMs"),
                  QVariant::fromValue<qlonglong>(snapshot.longest_subscription_media_wait_ms));
    result.insert(QStringLiteral("inboundRtpTrafficAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.inbound_rtp_traffic_availability)));
    result.insert(QStringLiteral("inboundRtpTrafficReason"),
                  QString::fromStdString(snapshot.inbound_rtp_traffic_reason));
    result.insert(QStringLiteral("outboundRtpTrafficAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.outbound_rtp_traffic_availability)));
    result.insert(QStringLiteral("outboundRtpTrafficReason"),
                  QString::fromStdString(snapshot.outbound_rtp_traffic_reason));
    result.insert(QStringLiteral("inboundRtpBitrateBps"),
                  snapshot.inbound_rtp_bitrate_bps);
    result.insert(QStringLiteral("outboundRtpBitrateBps"),
                  snapshot.outbound_rtp_bitrate_bps);
    result.insert(QStringLiteral("windowInboundRtpBytes"),
                  QVariant::fromValue<qulonglong>(snapshot.window_inbound_rtp_bytes));
    result.insert(QStringLiteral("windowOutboundRtpBytes"),
                  QVariant::fromValue<qulonglong>(snapshot.window_outbound_rtp_bytes));
    result.insert(QStringLiteral("inboundPacketLossAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.inbound_packet_loss_availability)));
    result.insert(QStringLiteral("inboundPacketLossReason"),
                  QString::fromStdString(snapshot.inbound_packet_loss_reason));
    result.insert(QStringLiteral("inboundPacketsLost"),
                  QVariant::fromValue<qlonglong>(snapshot.inbound_packets_lost));
    result.insert(QStringLiteral("windowInboundPacketsLost"),
                  QVariant::fromValue<qlonglong>(snapshot.window_inbound_packets_lost));
    result.insert(QStringLiteral("inboundPacketLossRatio"),
                  snapshot.inbound_packet_loss_ratio);
    result.insert(QStringLiteral("inboundJitterAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.inbound_jitter_availability)));
    result.insert(QStringLiteral("inboundJitterReason"),
                  QString::fromStdString(snapshot.inbound_jitter_reason));
    result.insert(QStringLiteral("inboundJitterMaxMs"),
                  snapshot.inbound_jitter_max_ms);
    result.insert(QStringLiteral("remoteRtcpAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.remote_rtcp_availability)));
    result.insert(QStringLiteral("remoteRtcpReason"),
                  QString::fromStdString(snapshot.remote_rtcp_reason));
    result.insert(QStringLiteral("remoteRtcpCurrentRttMaxMs"),
                  snapshot.remote_rtcp_current_rtt_max_ms);
    result.insert(QStringLiteral("remoteRtcpWindowAverageRttMs"),
                  snapshot.remote_rtcp_window_average_rtt_ms);
    result.insert(QStringLiteral("remoteRtcpFractionLostMax"),
                  snapshot.remote_rtcp_fraction_lost_max);
    result.insert(QStringLiteral("remoteOutboundRtcpAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.remote_outbound_rtcp_availability)));
    result.insert(QStringLiteral("remoteOutboundRtcpReason"),
                  QString::fromStdString(snapshot.remote_outbound_rtcp_reason));
    result.insert(QStringLiteral("remoteOutboundRtcpStreams"),
                  QVariant::fromValue<qulonglong>(snapshot.remote_outbound_rtcp_streams));
    result.insert(QStringLiteral("remoteOutboundRtcpReportsSent"),
                  QVariant::fromValue<qulonglong>(snapshot.remote_outbound_rtcp_reports_sent));
    result.insert(QStringLiteral("remoteOutboundRtcpRttMaxMs"),
                  snapshot.remote_outbound_rtcp_rtt_max_ms);
    result.insert(QStringLiteral("remoteOutboundRtcpWindowAverageRttMs"),
                  snapshot.remote_outbound_rtcp_window_average_rtt_ms);
    result.insert(QStringLiteral("dataChannelAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.data_channel_availability)));
    result.insert(QStringLiteral("dataChannelReason"),
                  QString::fromStdString(snapshot.data_channel_reason));
    result.insert(QStringLiteral("dataChannelCount"),
                  QVariant::fromValue<qulonglong>(snapshot.data_channel_count));
    result.insert(QStringLiteral("dataChannelOpenCount"),
                  QVariant::fromValue<qulonglong>(snapshot.data_channel_open_count));
    result.insert(QStringLiteral("dataChannelLabels"),
                  QString::fromStdString(snapshot.data_channel_labels));
    result.insert(QStringLiteral("dataChannelStates"),
                  QString::fromStdString(snapshot.data_channel_states));
    result.insert(QStringLiteral("dataChannelMessagesSent"),
                  QVariant::fromValue<qulonglong>(snapshot.data_channel_messages_sent));
    result.insert(QStringLiteral("dataChannelMessagesReceived"),
                  QVariant::fromValue<qulonglong>(snapshot.data_channel_messages_received));
    result.insert(QStringLiteral("dataChannelBytesSent"),
                  QVariant::fromValue<qulonglong>(snapshot.data_channel_bytes_sent));
    result.insert(QStringLiteral("dataChannelBytesReceived"),
                  QVariant::fromValue<qulonglong>(snapshot.data_channel_bytes_received));
    result.insert(QStringLiteral("windowDataChannelMessagesSent"),
                  QVariant::fromValue<qulonglong>(snapshot.window_data_channel_messages_sent));
    result.insert(QStringLiteral("windowDataChannelMessagesReceived"),
                  QVariant::fromValue<qulonglong>(snapshot.window_data_channel_messages_received));
    result.insert(QStringLiteral("windowDataChannelBytesSent"),
                  QVariant::fromValue<qulonglong>(snapshot.window_data_channel_bytes_sent));
    result.insert(QStringLiteral("windowDataChannelBytesReceived"),
                  QVariant::fromValue<qulonglong>(snapshot.window_data_channel_bytes_received));
    result.insert(QStringLiteral("dataChannelTxBitrateBps"),
                  snapshot.data_channel_tx_bitrate_bps);
    result.insert(QStringLiteral("dataChannelRxBitrateBps"),
                  snapshot.data_channel_rx_bitrate_bps);
    result.insert(QStringLiteral("dataChannelMessageRate"),
                  snapshot.data_channel_message_rate);
    result.insert(QStringLiteral("networkRecoveryAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.network_recovery_availability)));
    result.insert(QStringLiteral("networkRecoveryReason"),
                  QString::fromStdString(snapshot.network_recovery_reason));
    result.insert(QStringLiteral("networkRecoveryMeasurementPoint"),
                  QString::fromStdString(snapshot.network_recovery_measurement_point));
    result.insert(QStringLiteral("networkRetransmitRatioDenominator"),
                  QString::fromStdString(snapshot.network_retransmit_ratio_denominator));
    result.insert(QStringLiteral("inboundRetransmissionAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.inbound_retransmission_availability)));
    result.insert(QStringLiteral("inboundRetransmissionReason"),
                  QString::fromStdString(snapshot.inbound_retransmission_reason));
    result.insert(QStringLiteral("inboundFecAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.inbound_fec_availability)));
    result.insert(QStringLiteral("inboundFecReason"),
                  QString::fromStdString(snapshot.inbound_fec_reason));
    result.insert(QStringLiteral("inboundFeedbackAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.inbound_feedback_availability)));
    result.insert(QStringLiteral("inboundFeedbackReason"),
                  QString::fromStdString(snapshot.inbound_feedback_reason));
    result.insert(QStringLiteral("outboundRetransmissionAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.outbound_retransmission_availability)));
    result.insert(QStringLiteral("outboundRetransmissionReason"),
                  QString::fromStdString(snapshot.outbound_retransmission_reason));
    result.insert(QStringLiteral("outboundFeedbackAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.outbound_feedback_availability)));
    result.insert(QStringLiteral("outboundFeedbackReason"),
                  QString::fromStdString(snapshot.outbound_feedback_reason));
    result.insert(QStringLiteral("networkRecoveryStreams"),
                  QVariant::fromValue<qulonglong>(snapshot.network_recovery_streams));
    result.insert(QStringLiteral("inboundRetransmittedPackets"),
                  QVariant::fromValue<qulonglong>(snapshot.inbound_retransmitted_packets));
    result.insert(QStringLiteral("inboundFecPackets"),
                  QVariant::fromValue<qulonglong>(snapshot.inbound_fec_packets));
    result.insert(QStringLiteral("inboundNackCount"),
                  QVariant::fromValue<qulonglong>(snapshot.inbound_nack_count));
    result.insert(QStringLiteral("inboundPliCount"),
                  QVariant::fromValue<qulonglong>(snapshot.inbound_pli_count));
    result.insert(QStringLiteral("inboundFirCount"),
                  QVariant::fromValue<qulonglong>(snapshot.inbound_fir_count));
    result.insert(QStringLiteral("outboundRetransmittedPackets"),
                  QVariant::fromValue<qulonglong>(snapshot.outbound_retransmitted_packets));
    result.insert(QStringLiteral("outboundNackCount"),
                  QVariant::fromValue<qulonglong>(snapshot.outbound_nack_count));
    result.insert(QStringLiteral("outboundPliCount"),
                  QVariant::fromValue<qulonglong>(snapshot.outbound_pli_count));
    result.insert(QStringLiteral("outboundFirCount"),
                  QVariant::fromValue<qulonglong>(snapshot.outbound_fir_count));
    result.insert(QStringLiteral("windowInboundPackets"),
                  QVariant::fromValue<qulonglong>(snapshot.window_inbound_packets));
    result.insert(QStringLiteral("windowInboundRetransmittedPackets"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.window_inbound_retransmitted_packets));
    result.insert(QStringLiteral("windowInboundFecPackets"),
                  QVariant::fromValue<qulonglong>(snapshot.window_inbound_fec_packets));
    result.insert(QStringLiteral("windowInboundNackCount"),
                  QVariant::fromValue<qulonglong>(snapshot.window_inbound_nack_count));
    result.insert(QStringLiteral("windowInboundPliCount"),
                  QVariant::fromValue<qulonglong>(snapshot.window_inbound_pli_count));
    result.insert(QStringLiteral("windowInboundFirCount"),
                  QVariant::fromValue<qulonglong>(snapshot.window_inbound_fir_count));
    result.insert(QStringLiteral("windowOutboundNackCount"),
                  QVariant::fromValue<qulonglong>(snapshot.window_outbound_nack_count));
    result.insert(QStringLiteral("windowOutboundPliCount"),
                  QVariant::fromValue<qulonglong>(snapshot.window_outbound_pli_count));
    result.insert(QStringLiteral("windowOutboundFirCount"),
                  QVariant::fromValue<qulonglong>(snapshot.window_outbound_fir_count));
    result.insert(QStringLiteral("windowOutboundPackets"),
                  QVariant::fromValue<qulonglong>(snapshot.window_outbound_packets));
    result.insert(QStringLiteral("windowOutboundRetransmittedPackets"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.window_outbound_retransmitted_packets));
    result.insert(QStringLiteral("inboundRetransmittedPacketRatio"),
                  snapshot.inbound_retransmitted_packet_ratio);
    result.insert(QStringLiteral("outboundRetransmittedPacketRatio"),
                  snapshot.outbound_retransmitted_packet_ratio);
    result.insert(QStringLiteral("mediaPathAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.media_path_availability)));
    result.insert(QStringLiteral("mediaPathReason"),
                  QString::fromStdString(snapshot.media_path_reason));
    result.insert(QStringLiteral("mediaPathMeasurementPoint"),
                  QString::fromStdString(snapshot.media_path_measurement_point));
    result.insert(QStringLiteral("selectedMediaTransports"),
                  QVariant::fromValue<qulonglong>(snapshot.selected_media_transports));
    result.insert(QStringLiteral("mediaPathSwitches"),
                  QVariant::fromValue<qulonglong>(snapshot.media_path_switches));
    result.insert(QStringLiteral("localCandidateTypes"),
                  QString::fromStdString(snapshot.local_candidate_types));
    result.insert(QStringLiteral("remoteCandidateTypes"),
                  QString::fromStdString(snapshot.remote_candidate_types));
    result.insert(QStringLiteral("localNetworkTypes"),
                  QString::fromStdString(snapshot.local_network_types));
    result.insert(QStringLiteral("mediaProtocols"),
                  QString::fromStdString(snapshot.media_protocols));
    result.insert(QStringLiteral("relayProtocols"),
                  QString::fromStdString(snapshot.relay_protocols));
    result.insert(QStringLiteral("tcpTypes"),
                  QString::fromStdString(snapshot.tcp_types));
    result.insert(QStringLiteral("mediaPathRttAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.media_path_rtt_availability)));
    result.insert(QStringLiteral("mediaPathRttReason"),
                  QString::fromStdString(snapshot.media_path_rtt_reason));
    result.insert(QStringLiteral("mediaPathRttMaxMs"),
                  snapshot.media_path_rtt_max_ms);
    result.insert(QStringLiteral("mediaBandwidthAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.media_bandwidth_availability)));
    result.insert(QStringLiteral("mediaBandwidthReason"),
                  QString::fromStdString(snapshot.media_bandwidth_reason));
    result.insert(QStringLiteral("mediaAvailableOutgoingBitrateBps"),
                  snapshot.media_available_outgoing_bitrate_bps);
    result.insert(QStringLiteral("mediaAvailableIncomingBitrateBps"),
                  snapshot.media_available_incoming_bitrate_bps);
    result.insert(QStringLiteral("receivePathSelected"), snapshot.receive_path.selected);
    result.insert(QStringLiteral("receivePathChanged"), snapshot.receive_path.changed);
    result.insert(QStringLiteral("receivePathIncomingBps"), snapshot.receive_path.incoming_bitrate_bps);
    result.insert(QStringLiteral("receivePathBytesDelta"), static_cast<qlonglong>(snapshot.receive_path.received_bytes_delta));
    result.insert(QStringLiteral("transportTrafficAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.transport_traffic_availability)));
    result.insert(QStringLiteral("transportTrafficReason"),
                  QString::fromStdString(snapshot.transport_traffic_reason));
    result.insert(QStringLiteral("windowTransportBytesSent"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.window_transport_bytes_sent));
    result.insert(QStringLiteral("windowTransportBytesReceived"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.window_transport_bytes_received));
    result.insert(QStringLiteral("windowTransportPacketsSent"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.window_transport_packets_sent));
    result.insert(QStringLiteral("windowTransportPacketsReceived"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.window_transport_packets_received));
    result.insert(QStringLiteral("transportStateAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.transport_state_availability)));
    result.insert(QStringLiteral("transportStateReason"),
                  QString::fromStdString(snapshot.transport_state_reason));
    result.insert(QStringLiteral("transportDtlsStates"),
                  QString::fromStdString(snapshot.transport_dtls_states));
    result.insert(QStringLiteral("transportConnectivityStates"),
                  QString::fromStdString(snapshot.transport_connectivity_states));
    result.insert(QStringLiteral("transportRoles"),
                  QString::fromStdString(snapshot.transport_roles));
    result.insert(QStringLiteral("localDeviceContinuityAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.local_device_continuity_availability)));
    result.insert(QStringLiteral("localDeviceContinuityReason"),
                  QString::fromStdString(snapshot.local_device_continuity_reason));
    result.insert(QStringLiteral("localDeviceContinuityAlgorithm"),
                  QString::fromStdString(snapshot.local_device_continuity_algorithm));
    result.insert(QStringLiteral("expectedLocalDeviceStreams"),
                  QVariant::fromValue<qulonglong>(snapshot.expected_local_device_streams));
    result.insert(QStringLiteral("activeLocalDeviceStreams"),
                  QVariant::fromValue<qulonglong>(snapshot.active_local_device_streams));
    result.insert(QStringLiteral("localDeviceUnexpectedStops"),
                  QVariant::fromValue<qulonglong>(snapshot.local_device_unexpected_stops));
    result.insert(QStringLiteral("localDeviceInterruptionDurationMs"),
                  QVariant::fromValue<qlonglong>(snapshot.local_device_interruption_duration_ms));
    result.insert(QStringLiteral("localDeviceFormatChanges"),
                  QVariant::fromValue<qulonglong>(snapshot.local_device_format_changes));
    result.insert(QStringLiteral("localDeviceClockResets"),
                  QVariant::fromValue<qulonglong>(snapshot.local_device_clock_resets));
    result.insert(QStringLiteral("deviceOpenAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.device_open_availability)));
    result.insert(QStringLiteral("deviceOpenReason"),
                  QString::fromStdString(snapshot.device_open_reason));
    result.insert(QStringLiteral("deviceHotplugAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.device_hotplug_availability)));
    result.insert(QStringLiteral("deviceHotplugReason"),
                  QString::fromStdString(snapshot.device_hotplug_reason));
    result.insert(QStringLiteral("deviceFailureAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.device_failure_availability)));
    result.insert(QStringLiteral("deviceFailureReason"),
                  QString::fromStdString(snapshot.device_failure_reason));
    result.insert(QStringLiteral("deviceSwitchAttempts"),
                  QVariant::fromValue<qulonglong>(snapshot.device_switch_attempts));
    result.insert(QStringLiteral("deviceSwitchSuccesses"),
                  QVariant::fromValue<qulonglong>(snapshot.device_switch_successes));
    result.insert(QStringLiteral("deviceSwitchFailures"),
                  QVariant::fromValue<qulonglong>(snapshot.device_switch_failures));
    result.insert(QStringLiteral("deviceSwitchTimeouts"),
                  QVariant::fromValue<qulonglong>(snapshot.device_switch_timeouts));
    result.insert(QStringLiteral("deviceStateAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.device_state_availability)));
    result.insert(QStringLiteral("deviceStateReason"),
                  QString::fromStdString(snapshot.device_state_reason));
    result.insert(QStringLiteral("microphoneRequested"), snapshot.microphone_requested);
    result.insert(QStringLiteral("microphoneEffective"), snapshot.microphone_effective);
    result.insert(QStringLiteral("cameraRequested"), snapshot.camera_requested);
    result.insert(QStringLiteral("cameraEffective"), snapshot.camera_effective);
    result.insert(QStringLiteral("cameraSourceAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.camera_source_availability)));
    result.insert(QStringLiteral("cameraRtcAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.camera_rtc_availability)));
    result.insert(QStringLiteral("cameraPipelineActive"), snapshot.camera_pipeline_active);
    result.insert(QStringLiteral("cameraRoomGeneration"),
                  QVariant::fromValue<qulonglong>(snapshot.camera_room_generation));
    result.insert(QStringLiteral("cameraPublicationEpoch"),
                  QVariant::fromValue<qulonglong>(snapshot.camera_publication_epoch));
    result.insert(QStringLiteral("cameraSourceFrames"),
                  QVariant::fromValue<qulonglong>(snapshot.camera_source_frames));
    result.insert(QStringLiteral("cameraRtcInputFrames"),
                  QVariant::fromValue<qulonglong>(snapshot.camera_rtc_input_frames));
    result.insert(QStringLiteral("cameraRtcOutputFrames"),
                  QVariant::fromValue<qulonglong>(snapshot.camera_rtc_output_frames));
    result.insert(QStringLiteral("cameraRtcDroppedFrames"),
                  QVariant::fromValue<qulonglong>(snapshot.camera_rtc_dropped_frames));
    result.insert(QStringLiteral("actualCaptureWidth"), snapshot.actual_capture_width);
    result.insert(QStringLiteral("actualCaptureHeight"), snapshot.actual_capture_height);
    result.insert(QStringLiteral("actualCaptureSampleRate"),
                  snapshot.actual_capture_sample_rate);
    result.insert(QStringLiteral("actualCaptureChannels"),
                  snapshot.actual_capture_channels);
    result.insert(QStringLiteral("firstVideoAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.remote_video_first_frame_availability)));
    result.insert(QStringLiteral("firstVideoReason"),
                  QString::fromStdString(snapshot.remote_video_first_frame_reason));
    result.insert(QStringLiteral("firstVideoMeasurementPoint"),
                  QString::fromStdString(
                      snapshot.remote_video_first_frame_measurement_point));
    result.insert(QStringLiteral("remoteVideoBindings"),
                  QVariant::fromValue<qulonglong>(snapshot.remote_video_bindings));
    result.insert(QStringLiteral("remoteVideoFirstFrames"),
                  QVariant::fromValue<qulonglong>(snapshot.remote_video_first_frames));
    result.insert(QStringLiteral("staleBindingFrameDrops"),
                  QVariant::fromValue<qulonglong>(snapshot.stale_binding_frame_drops));
    result.insert(QStringLiteral("roomConnectToFirstDecodedMs"),
                  QVariant::fromValue<qlonglong>(snapshot.room_connect_to_first_decoded_ms));
    result.insert(QStringLiteral("lastConnectToFirstDecodedMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_connect_to_first_decoded_ms));
    result.insert(QStringLiteral("lastSubscribeToFirstDecodedMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_subscribe_to_first_decoded_ms));
    result.insert(QStringLiteral("firstSubscribeToFirstDecodedMs"),
                  QVariant::fromValue<qlonglong>(snapshot.first_subscribe_to_first_decoded_ms));
    result.insert(QStringLiteral("lastDecodedWidth"), snapshot.last_decoded_width);
    result.insert(QStringLiteral("lastDecodedHeight"), snapshot.last_decoded_height);
    result.insert(QStringLiteral("nativeVideoFreezeAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.native_video_freeze_availability)));
    result.insert(QStringLiteral("nativeVideoFreezeReason"),
                  QString::fromStdString(snapshot.native_video_freeze_reason));
    result.insert(QStringLiteral("nativeVideoFreezeMeasurementPoint"),
                  QString::fromStdString(
                      snapshot.native_video_freeze_measurement_point));
    result.insert(QStringLiteral("nativeVideoStreams"),
                  QVariant::fromValue<qulonglong>(snapshot.native_video_streams));
    result.insert(QStringLiteral("nativeVideoFreezeCount"),
                  QVariant::fromValue<qulonglong>(snapshot.native_video_freeze_count));
    result.insert(QStringLiteral("nativeVideoFreezeDurationMs"),
                  QVariant::fromValue<qlonglong>(snapshot.native_video_freeze_duration_ms));
    result.insert(QStringLiteral("videoQualityLimitationAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.video_quality_limitation_availability)));
    result.insert(QStringLiteral("videoQualityLimitationReason"),
                  QString::fromStdString(snapshot.video_quality_limitation_reason));
    result.insert(QStringLiteral("videoQualityLimitationCurrent"),
                  QString::fromStdString(snapshot.video_quality_limitation_current));
    result.insert(QStringLiteral("videoQualityNoneDurationMs"),
                  QVariant::fromValue<qlonglong>(snapshot.video_quality_none_duration_ms));
    result.insert(QStringLiteral("videoQualityCpuDurationMs"),
                  QVariant::fromValue<qlonglong>(snapshot.video_quality_cpu_duration_ms));
    result.insert(QStringLiteral("videoQualityBandwidthDurationMs"),
                  QVariant::fromValue<qlonglong>(snapshot.video_quality_bandwidth_duration_ms));
    result.insert(QStringLiteral("videoQualityOtherDurationMs"),
                  QVariant::fromValue<qlonglong>(snapshot.video_quality_other_duration_ms));
    result.insert(QStringLiteral("windowVideoQualityCpuDurationMs"),
                  QVariant::fromValue<qlonglong>(snapshot.window_video_quality_cpu_duration_ms));
    result.insert(QStringLiteral("windowVideoQualityBandwidthDurationMs"),
                  QVariant::fromValue<qlonglong>(snapshot.window_video_quality_bandwidth_duration_ms));
    result.insert(QStringLiteral("videoQualityResolutionChanges"),
                  QVariant::fromValue<qlonglong>(snapshot.video_quality_resolution_changes));
    result.insert(QStringLiteral("windowVideoQualityResolutionChanges"),
                  QVariant::fromValue<qlonglong>(snapshot.window_video_quality_resolution_changes));
    result.insert(QStringLiteral("outboundVideoWidth"), snapshot.outbound_video_width);
    result.insert(QStringLiteral("outboundVideoHeight"), snapshot.outbound_video_height);
    result.insert(QStringLiteral("outboundVideoFps"), snapshot.outbound_video_fps);
    result.insert(QStringLiteral("videoPipelineAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.video_pipeline_availability)));
    result.insert(QStringLiteral("videoPipelineReason"),
                  QString::fromStdString(snapshot.video_pipeline_reason));
    result.insert(QStringLiteral("inboundVideoFramesReceived"),
                  QVariant::fromValue<qulonglong>(snapshot.inbound_video_frames_received));
    result.insert(QStringLiteral("inboundVideoFramesDecoded"),
                  QVariant::fromValue<qulonglong>(snapshot.inbound_video_frames_decoded));
    result.insert(QStringLiteral("inboundVideoFramesDropped"),
                  snapshot.inbound_video_frames_dropped_available
                      ? QVariant::fromValue<qulonglong>(snapshot.inbound_video_frames_dropped) : QVariant());
    result.insert(QStringLiteral("outboundVideoFramesEncoded"),
                  QVariant::fromValue<qulonglong>(snapshot.outbound_video_frames_encoded));
    result.insert(QStringLiteral("outboundVideoFramesSent"),
                  QVariant::fromValue<qulonglong>(snapshot.outbound_video_frames_sent));
    result.insert(QStringLiteral("windowInboundVideoFramesReceived"),
                  QVariant::fromValue<qulonglong>(snapshot.window_inbound_video_frames_received));
    result.insert(QStringLiteral("windowInboundVideoFramesDecoded"),
                  QVariant::fromValue<qulonglong>(snapshot.window_inbound_video_frames_decoded));
    result.insert(QStringLiteral("windowInboundVideoFramesDropped"),
                  snapshot.window_inbound_video_frames_dropped_available
                      ? QVariant::fromValue<qulonglong>(snapshot.window_inbound_video_frames_dropped) : QVariant());
    result.insert(QStringLiteral("windowOutboundVideoFramesEncoded"),
                  QVariant::fromValue<qulonglong>(snapshot.window_outbound_video_frames_encoded));
    result.insert(QStringLiteral("windowOutboundVideoFramesSent"),
                  QVariant::fromValue<qulonglong>(snapshot.window_outbound_video_frames_sent));
    result.insert(QStringLiteral("inboundVideoFrameDropRatio"),
                  snapshot.inbound_video_frame_drop_ratio);
    result.insert(QStringLiteral("inboundVideoWidth"), snapshot.inbound_video_width);
    result.insert(QStringLiteral("inboundVideoHeight"), snapshot.inbound_video_height);
    result.insert(QStringLiteral("inboundVideoFps"), snapshot.inbound_video_fps);
    result.insert(QStringLiteral("videoSourceAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.video_source_availability)));
    result.insert(QStringLiteral("videoSourceReason"),
                  QString::fromStdString(snapshot.video_source_reason));
    result.insert(QStringLiteral("videoSourceStreams"),
                  QVariant::fromValue<qulonglong>(snapshot.video_source_streams));
    result.insert(QStringLiteral("videoSourceWidth"), snapshot.video_source_width);
    result.insert(QStringLiteral("videoSourceHeight"), snapshot.video_source_height);
    result.insert(QStringLiteral("videoSourceFrames"),
                  QVariant::fromValue<qulonglong>(snapshot.video_source_frames));
    result.insert(QStringLiteral("videoSourceFps"), snapshot.video_source_fps);
    result.insert(QStringLiteral("videoSourceVsEncodedFpsDelta"),
                  snapshot.video_source_vs_encoded_fps_delta_available
                      ? QVariant(snapshot.video_source_vs_encoded_fps_delta)
                      : QVariant());
    result.insert(QStringLiteral("videoCodecAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.video_codec_availability)));
    result.insert(QStringLiteral("videoCodecReason"),
                  QString::fromStdString(snapshot.video_codec_reason));
    result.insert(QStringLiteral("inboundVideoCodecs"),
                  QString::fromStdString(snapshot.inbound_video_codecs));
    result.insert(QStringLiteral("outboundVideoCodecs"),
                  QString::fromStdString(snapshot.outbound_video_codecs));
    result.insert(QStringLiteral("decoderImplementations"),
                  QString::fromStdString(snapshot.decoder_implementations));
    result.insert(QStringLiteral("encoderImplementations"),
                  QString::fromStdString(snapshot.encoder_implementations));
    result.insert(QStringLiteral("decoderPowerEfficiency"),
                  QString::fromStdString(snapshot.decoder_power_efficiency));
    result.insert(QStringLiteral("encoderPowerEfficiency"),
                  QString::fromStdString(snapshot.encoder_power_efficiency));
    result.insert(QStringLiteral("videoLayerStats"), ProjectVideoLayers(snapshot));
    result.insert(QStringLiteral("outboundVideoLayers"),
                  QString::fromStdString(snapshot.outbound_video_layers));
    result.insert(QStringLiteral("videoPublishPlanAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.video_publish_plan_availability)));
    result.insert(QStringLiteral("videoPublishPlanReason"),
                  QString::fromStdString(snapshot.video_publish_plan_reason));
    result.insert(QStringLiteral("videoPublishRequestedCodecs"),
                  QString::fromStdString(snapshot.video_publish_requested_codecs));
    result.insert(QStringLiteral("videoPublishEffectiveCodecs"),
                  QString::fromStdString(snapshot.video_publish_effective_codecs));
    result.insert(QStringLiteral("videoPublishObservedCodecs"),
                  QString::fromStdString(snapshot.video_publish_observed_codecs));
    result.insert(QStringLiteral("videoPublishFallbackReasons"),
                  QString::fromStdString(snapshot.video_publish_fallback_reasons));
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    QVariantList linux_encoders;
    for (std::size_t index = 0; index < snapshot.linux_video_encoders.row_count; ++index) {
        const auto& observation = snapshot.linux_video_encoders.rows[index];
        const auto text = [](std::string_view value) {
            return QString::fromLatin1(value.data(), static_cast<int>(value.size()));
        };
        QVariantMap encoder;
        encoder.insert(QStringLiteral("source"), observation.source == livekit::telemetry::CodecSenderSource::Camera
            ? QStringLiteral("camera") : (observation.source == livekit::telemetry::CodecSenderSource::ScreenShare
                ? QStringLiteral("screen") : QStringLiteral("unknown")));
        encoder.insert(QStringLiteral("requestedBackend"), text(
            livekit::telemetry::LinuxVideoEncoderBackendText(observation.requested_backend)));
        encoder.insert(QStringLiteral("encoder"), text(
            livekit::telemetry::CodecSenderEncoderText(observation.encoder)));
        encoder.insert(QStringLiteral("state"), text(
            livekit::telemetry::LinuxVideoEncoderStateText(observation.state)));
        encoder.insert(QStringLiteral("capabilityReason"), text(
            livekit::LinuxEncoderCapabilityReasonText(observation.capability_reason)));
        linux_encoders.push_back(encoder);
    }
    result.insert(QStringLiteral("linuxVideoEncoders"), linux_encoders);
    result.insert(QStringLiteral("linuxVideoEncodersOverflow"), snapshot.linux_video_encoders.overflow);
#endif
    result.insert(QStringLiteral("videoPublishSources"),
                  QString::fromStdString(snapshot.video_publish_sources));
    result.insert(QStringLiteral("videoPublishDirection"),
                  QString::fromStdString(snapshot.video_publish_direction));
    result.insert(QStringLiteral("videoPublishGenerations"),
                  QString::fromStdString(snapshot.video_publish_generations));
    result.insert(QStringLiteral("videoPublishModes"),
                  QString::fromStdString(snapshot.video_publish_modes));
    result.insert(QStringLiteral("videoPublishResolvedProfiles"),
                  QString::fromStdString(snapshot.video_publish_resolved_profiles));
    result.insert(QStringLiteral("videoPublishObservedProfiles"),
                  QString::fromStdString(snapshot.video_publish_observed_profiles));
    result.insert(QStringLiteral("videoPublishEncoderImplementations"),
                  QString::fromStdString(
                      snapshot.video_publish_encoder_implementations));
    result.insert(QStringLiteral("videoPublishResolvedScalability"),
                  QString::fromStdString(
                      snapshot.video_publish_resolved_scalability));
    result.insert(QStringLiteral("videoPublishObservedScalability"),
                  QString::fromStdString(
                      snapshot.video_publish_observed_scalability));
    result.insert(QStringLiteral("videoProcessingAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.video_processing_availability)));
    result.insert(QStringLiteral("videoProcessingReason"),
                  QString::fromStdString(snapshot.video_processing_reason));
    result.insert(QStringLiteral("videoDecodeMsPerFrame"),
                  snapshot.video_decode_ms_per_frame);
    result.insert(QStringLiteral("videoSendQueueMsPerPacket"),
                  snapshot.video_send_queue_ms_per_packet >= 0.0 ? QVariant(snapshot.video_send_queue_ms_per_packet) : QVariant());
    result.insert(QStringLiteral("videoAssemblyMsPerFrame"),
                  snapshot.video_assembly_ms_per_frame >= 0.0 ? QVariant(snapshot.video_assembly_ms_per_frame) : QVariant());
    result.insert(QStringLiteral("videoJitterBufferMsPerFrame"),
                  snapshot.video_jitter_buffer_ms_per_frame >= 0.0 ? QVariant(snapshot.video_jitter_buffer_ms_per_frame) : QVariant());
    result.insert(QStringLiteral("videoEncodeMsPerFrame"),
                  snapshot.video_encode_ms_per_frame);
    result.insert(QStringLiteral("reconnectVideoAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.reconnect_video_availability)));
    result.insert(QStringLiteral("reconnectVideoReason"),
                  QString::fromStdString(snapshot.reconnect_video_reason));
    result.insert(QStringLiteral("reconnectVideoMeasurementPoint"),
                  QString::fromStdString(
                      snapshot.reconnect_video_measurement_point));
    result.insert(QStringLiteral("reconnectVideoExpected"),
                  QVariant::fromValue<qulonglong>(snapshot.reconnect_video_expected));
    result.insert(QStringLiteral("reconnectVideoRecovered"),
                  QVariant::fromValue<qulonglong>(snapshot.reconnect_video_recovered));
    result.insert(QStringLiteral("reconnectExpectationChanges"),
                  QVariant::fromValue<qulonglong>(snapshot.reconnect_expectation_changes));
    result.insert(QStringLiteral("reconnectMediaTimeouts"),
                  QVariant::fromValue<qulonglong>(snapshot.reconnect_media_timeouts));
    result.insert(QStringLiteral("lastReconnectSignalingMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_reconnect_signaling_ms));
    result.insert(QStringLiteral("lastReconnectFirstVideoMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_reconnect_first_video_ms));
    result.insert(QStringLiteral("lastReconnectStableVideoMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_reconnect_stable_video_ms));
    result.insert(QStringLiteral("lastReconnectMediaInterruptionMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_reconnect_media_interruption_ms));
    result.insert(QStringLiteral("firstAudioAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.remote_audio_first_frame_availability)));
    result.insert(QStringLiteral("firstAudioReason"),
                  QString::fromStdString(snapshot.remote_audio_first_frame_reason));
    result.insert(QStringLiteral("firstAudioMeasurementPoint"),
                  QString::fromStdString(
                      snapshot.remote_audio_first_frame_measurement_point));
    result.insert(QStringLiteral("remoteAudioBindings"),
                  QVariant::fromValue<qulonglong>(snapshot.remote_audio_bindings));
    result.insert(QStringLiteral("remoteAudioFirstFrames"),
                  QVariant::fromValue<qulonglong>(snapshot.remote_audio_first_frames));
    result.insert(QStringLiteral("staleAudioBindingDrops"),
                  QVariant::fromValue<qulonglong>(snapshot.stale_audio_binding_drops));
    result.insert(QStringLiteral("lastSubscribeToFirstPcmMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_subscribe_to_first_pcm_ms));
    result.insert(QStringLiteral("firstSubscribeToFirstPcmMs"),
                  QVariant::fromValue<qlonglong>(snapshot.first_subscribe_to_first_pcm_ms));
    result.insert(QStringLiteral("lastAudioSampleRate"), snapshot.last_audio_sample_rate);
    result.insert(QStringLiteral("lastAudioChannels"), snapshot.last_audio_channels);
    result.insert(QStringLiteral("audioQualityAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.audio_quality_availability)));
    result.insert(QStringLiteral("audioQualityReason"),
                  QString::fromStdString(snapshot.audio_quality_reason));
    result.insert(QStringLiteral("audioQualityMeasurementPoint"),
                  QString::fromStdString(snapshot.audio_quality_measurement_point));
    if (snapshot.rtc_inbound_audio.received_at != std::chrono::steady_clock::time_point{})
        result.insert(QStringLiteral("rtcInboundAudio"), ProjectRtcInboundAudio(snapshot));
    result.insert(QStringLiteral("audioConcealmentAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.audio_concealment_availability)));
    result.insert(QStringLiteral("audioConcealmentReason"),
                  QString::fromStdString(snapshot.audio_concealment_reason));
    result.insert(QStringLiteral("audioJitterBufferAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.audio_jitter_buffer_availability)));
    result.insert(QStringLiteral("audioJitterBufferReason"),
                  QString::fromStdString(snapshot.audio_jitter_buffer_reason));
    result.insert(QStringLiteral("audioTimeStretchAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.audio_time_stretch_availability)));
    result.insert(QStringLiteral("audioTimeStretchReason"),
                  QString::fromStdString(snapshot.audio_time_stretch_reason));
    result.insert(QStringLiteral("audioStreams"),
                  QVariant::fromValue<qulonglong>(snapshot.audio_streams));
    result.insert(QStringLiteral("audioWindowSamples"),
                  QVariant::fromValue<qulonglong>(snapshot.audio_window_samples));
    result.insert(QStringLiteral("audioWindowConcealedSamples"),
                  QVariant::fromValue<qulonglong>(snapshot.audio_window_concealed_samples));
    result.insert(QStringLiteral("audioWindowSilentConcealedSamples"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.audio_window_silent_concealed_samples));
    result.insert(QStringLiteral("audioWindowConcealmentEvents"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.audio_window_concealment_events));
    result.insert(QStringLiteral("audioConcealedRatio"), snapshot.audio_concealed_ratio);
    result.insert(QStringLiteral("audioNonSilentConcealedRatio"),
                  snapshot.audio_non_silent_concealed_ratio);
    result.insert(QStringLiteral("audioJitterBufferDelayMs"),
                  snapshot.audio_jitter_buffer_delay_ms);
    result.insert(QStringLiteral("audioJitterBufferTargetDelayMs"),
                  snapshot.audio_jitter_buffer_target_delay_ms);
    result.insert(QStringLiteral("audioJitterBufferMinimumDelayMs"),
                  snapshot.audio_jitter_buffer_minimum_delay_ms);
    result.insert(QStringLiteral("audioInsertedSamples"),
                  QVariant::fromValue<qulonglong>(snapshot.audio_inserted_samples));
    result.insert(QStringLiteral("audioRemovedSamples"),
                  QVariant::fromValue<qulonglong>(snapshot.audio_removed_samples));
    result.insert(QStringLiteral("audioInsertedRatio"), snapshot.audio_inserted_ratio);
    result.insert(QStringLiteral("audioRemovedRatio"), snapshot.audio_removed_ratio);
    result.insert(QStringLiteral("audioSourceAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.audio_source_availability)));
    result.insert(QStringLiteral("audioSourceReason"),
                  QString::fromStdString(snapshot.audio_source_reason));
    result.insert(QStringLiteral("audioEchoAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.audio_echo_availability)));
    result.insert(QStringLiteral("audioEchoReason"),
                  QString::fromStdString(snapshot.audio_echo_reason));
    result.insert(QStringLiteral("audioSourceStreams"),
                  QVariant::fromValue<qulonglong>(snapshot.audio_source_streams));
    result.insert(QStringLiteral("audioSourceLevel"), snapshot.audio_source_level);
    result.insert(QStringLiteral("audioSourceEchoReturnLossDb"),
                  snapshot.audio_echo_return_loss_available
                      ? QVariant(snapshot.audio_echo_return_loss_db)
                      : QVariant());
    result.insert(QStringLiteral("audioSourceEchoReturnLossEnhancementDb"),
                  snapshot.audio_echo_return_loss_enhancement_available
                      ? QVariant(snapshot.audio_echo_return_loss_enhancement_db)
                      : QVariant());
    result.insert(QStringLiteral("reconnectAudioAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.reconnect_audio_availability)));
    result.insert(QStringLiteral("reconnectAudioReason"),
                  QString::fromStdString(snapshot.reconnect_audio_reason));
    result.insert(QStringLiteral("reconnectAudioExpected"),
                  QVariant::fromValue<qulonglong>(snapshot.reconnect_audio_expected));
    result.insert(QStringLiteral("reconnectAudioRecovered"),
                  QVariant::fromValue<qulonglong>(snapshot.reconnect_audio_recovered));
    result.insert(QStringLiteral("lastReconnectFirstAudioMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_reconnect_first_audio_ms));
    result.insert(QStringLiteral("lastReconnectStableAudioMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_reconnect_stable_audio_ms));
    result.insert(QStringLiteral("lastReconnectAudioInterruptionMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_reconnect_audio_interruption_ms));
    result.insert(QStringLiteral("renderFirstFrameAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.render_first_frame_availability)));
    result.insert(QStringLiteral("renderFirstFrameReason"),
                  QString::fromStdString(snapshot.render_first_frame_reason));
    result.insert(QStringLiteral("renderMeasurementPoint"),
                  QString::fromStdString(snapshot.render_first_frame_measurement_point));
    result.insert(QStringLiteral("renderBindings"),
                  QVariant::fromValue<qulonglong>(snapshot.render_bindings));
    result.insert(QStringLiteral("uniqueRenderSubmits"),
                  QVariant::fromValue<qulonglong>(snapshot.unique_render_submits));
    result.insert(QStringLiteral("staleRenderBindingDrops"),
                  QVariant::fromValue<qulonglong>(snapshot.stale_render_binding_drops));
    result.insert(QStringLiteral("lastDecodeToRenderMs"), QVariant::fromValue<qlonglong>(snapshot.last_decode_to_render_ms));
    result.insert(QStringLiteral("lastSubscribeToFirstRenderMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_subscribe_to_first_render_ms));
    result.insert(QStringLiteral("lastConnectToFirstRenderMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_connect_to_first_render_ms));
    result.insert(QStringLiteral("lastAdmissionToFirstRenderMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_admission_to_first_render_ms));
    result.insert(QStringLiteral("firstAdmissionToFirstRenderMs"),
                  QVariant::fromValue<qlonglong>(snapshot.first_admission_to_first_render_ms));
    result.insert(QStringLiteral("firstSubscribeToFirstRenderMs"),
                  QVariant::fromValue<qlonglong>(snapshot.first_subscribe_to_first_render_ms));
    result.insert(QStringLiteral("renderAverageIntervalMs"),
                  snapshot.render_average_interval_ms);
    result.insert(QStringLiteral("renderMaximumIntervalMs"),
                  QVariant::fromValue<qlonglong>(snapshot.render_maximum_interval_ms));
    result.insert(QStringLiteral("renderIntervalP50Ms"), snapshot.render_interval_p50_ms);
    result.insert(QStringLiteral("renderIntervalP95Ms"), snapshot.render_interval_p95_ms);
    result.insert(QStringLiteral("renderIntervalP99Ms"), snapshot.render_interval_p99_ms);
    result.insert(QStringLiteral("renderSubmitFps"), snapshot.render_submit_fps);
    result.insert(QStringLiteral("renderFrameAgeAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.render_frame_age_availability)));
    result.insert(QStringLiteral("renderFrameAgeReason"),
                  QString::fromStdString(snapshot.render_frame_age_reason));
    result.insert(QStringLiteral("renderAverageFrameAgeMs"),
                  snapshot.render_average_frame_age_ms);
    result.insert(QStringLiteral("renderMaximumFrameAgeMs"),
                  QVariant::fromValue<qlonglong>(snapshot.render_maximum_frame_age_ms));
    result.insert(QStringLiteral("renderTargetIntervalMs"),
                  QVariant::fromValue<qlonglong>(snapshot.render_target_interval_ms));
    result.insert(QStringLiteral("renderExpectedBindings"),
                  QVariant::fromValue<qulonglong>(snapshot.render_expected_bindings));
    result.insert(QStringLiteral("renderHiddenBindings"),
                  QVariant::fromValue<qulonglong>(snapshot.render_hidden_bindings));
    result.insert(QStringLiteral("renderMinimizedBindings"),
                  QVariant::fromValue<qulonglong>(snapshot.render_minimized_bindings));
    result.insert(QStringLiteral("renderPolicySkippedFrames"),
                  QVariant::fromValue<qulonglong>(snapshot.render_policy_skipped_frames));
    result.insert(QStringLiteral("renderStallAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.render_stall_availability)));
    result.insert(QStringLiteral("renderStallReason"),
                  QString::fromStdString(snapshot.render_stall_reason));
    result.insert(QStringLiteral("renderStallAlgorithm"),
                  QString::fromStdString(snapshot.render_stall_algorithm));
    result.insert(QStringLiteral("renderStallCount"),
                  QVariant::fromValue<qulonglong>(snapshot.render_stall_count));
    result.insert(QStringLiteral("renderStallDurationMs"),
                  QVariant::fromValue<qlonglong>(snapshot.render_stall_duration_ms));
    result.insert(QStringLiteral("renderLongestStallMs"),
                  QVariant::fromValue<qlonglong>(snapshot.render_longest_stall_ms));
    result.insert(QStringLiteral("renderExpectedDurationMs"),
                  QVariant::fromValue<qlonglong>(snapshot.render_expected_duration_ms));
    result.insert(QStringLiteral("renderStallRatio"), snapshot.render_stall_ratio);
    result.insert(QStringLiteral("renderStallActive"), snapshot.render_stall_active);
    result.insert(QStringLiteral("renderStageAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.render_stage_availability)));
    result.insert(QStringLiteral("renderStageReason"),
                  QString::fromStdString(snapshot.render_stage_reason));
    result.insert(QStringLiteral("renderConvertSamples"),
                  QVariant::fromValue<qulonglong>(snapshot.render_convert_samples));
    result.insert(QStringLiteral("renderConvertTotalUs"), QVariant::fromValue<qlonglong>(snapshot.render_convert_total_us));
    result.insert(QStringLiteral("renderConvertMaxUs"), QVariant::fromValue<qlonglong>(snapshot.render_convert_max_us));
    result.insert(QStringLiteral("renderUploadSamples"),
                  QVariant::fromValue<qulonglong>(snapshot.render_upload_samples));
    result.insert(QStringLiteral("renderUploadTotalUs"), QVariant::fromValue<qlonglong>(snapshot.render_upload_total_us));
    result.insert(QStringLiteral("renderUploadMaxUs"), QVariant::fromValue<qlonglong>(snapshot.render_upload_max_us));
    result.insert(QStringLiteral("renderDrawSamples"),
                  QVariant::fromValue<qulonglong>(snapshot.render_draw_samples));
    result.insert(QStringLiteral("renderDrawTotalUs"), QVariant::fromValue<qlonglong>(snapshot.render_draw_total_us));
    result.insert(QStringLiteral("renderDrawMaxUs"), QVariant::fromValue<qlonglong>(snapshot.render_draw_max_us));
    result.insert(QStringLiteral("renderPresentBlockSamples"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.render_present_block_samples));
    result.insert(QStringLiteral("renderPresentBlockTotalUs"),
                  QVariant::fromValue<qlonglong>(snapshot.render_present_block_total_us));
    result.insert(QStringLiteral("renderPresentBlockMaxUs"),
                  QVariant::fromValue<qlonglong>(snapshot.render_present_block_max_us));
    result.insert(QStringLiteral("renderGpuExecutionAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.render_gpu_execution_availability)));
    result.insert(QStringLiteral("renderGpuExecutionReason"),
                  QString::fromStdString(snapshot.render_gpu_execution_reason));
    result.insert(QStringLiteral("renderPipelineAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.render_pipeline_availability)));
    result.insert(QStringLiteral("renderPipelineReason"),
                  QString::fromStdString(snapshot.render_pipeline_reason));
    result.insert(QStringLiteral("renderRouterSubmitted"),
                  QVariant::fromValue<qulonglong>(snapshot.render_router_submitted));
    result.insert(QStringLiteral("renderRouterReplaced"),
                  QVariant::fromValue<qulonglong>(snapshot.render_router_replaced));
    result.insert(QStringLiteral("renderRouterRejectedGeneration"),
                  QVariant::fromValue<qulonglong>(snapshot.render_router_rejected_generation));
    result.insert(QStringLiteral("renderRouterRejectedBinding"),
                  QVariant::fromValue<qulonglong>(snapshot.render_router_rejected_binding));
    result.insert(QStringLiteral("renderRouterDroppedInvalid"),
                  QVariant::fromValue<qulonglong>(snapshot.render_router_dropped_invalid));
    result.insert(QStringLiteral("renderRouterDroppedCapacity"),
                  QVariant::fromValue<qulonglong>(snapshot.render_router_dropped_capacity));
    result.insert(QStringLiteral("renderQtConversionFailures"),
                  QVariant::fromValue<qulonglong>(snapshot.render_qt_conversion_failures));
    result.insert(QStringLiteral("renderDeliveredToGpu"),
                  QVariant::fromValue<qulonglong>(snapshot.render_delivered_to_gpu));
    result.insert(QStringLiteral("renderDeliveredToQtCpu"),
                  QVariant::fromValue<qulonglong>(snapshot.render_delivered_to_qt_cpu));
    result.insert(QStringLiteral("renderRejectedTrackAttachments"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.render_rejected_track_attachments));
    result.insert(QStringLiteral("renderAttachedTrackCount"),
                  QVariant::fromValue<qulonglong>(snapshot.render_attached_track_count));
    result.insert(QStringLiteral("renderRequestedBackend"),
                  QString::fromStdString(snapshot.render_requested_backend));
    result.insert(QStringLiteral("renderActualBackend"),
                  QString::fromStdString(snapshot.render_actual_backend));
    result.insert(QStringLiteral("renderGpuFailure"),
                  QString::fromStdString(snapshot.render_gpu_failure));
    result.insert(QStringLiteral("renderFallbackReason"),
                  QString::fromStdString(snapshot.render_fallback_reason));
    result.insert(QStringLiteral("renderBackendFailures"),
                  QVariant::fromValue<qulonglong>(snapshot.render_backend_failures));
    result.insert(QStringLiteral("renderBackendFallbacks"),
                  QVariant::fromValue<qulonglong>(snapshot.render_backend_fallbacks));
    result.insert(QStringLiteral("videoPolicyAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.video_policy_availability)));
    result.insert(QStringLiteral("videoPolicyReason"),
                  QString::fromStdString(snapshot.video_policy_reason));
    result.insert(QStringLiteral("videoPolicyCoordinatorSession"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.video_policy_coordinator_session));
    result.insert(QStringLiteral("videoPolicyNativeRoomGeneration"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.video_policy_native_room_generation));
    result.insert(QStringLiteral("videoPolicyCatalogRevision"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.video_policy_catalog_revision));
    result.insert(QStringLiteral("videoPolicyRevision"),
                  QVariant::fromValue<qulonglong>(snapshot.video_policy_revision));
    result.insert(QStringLiteral("videoPolicyStageContent"),
                  QString::fromStdString(snapshot.video_policy_stage_content));
    result.insert(QStringLiteral("videoPolicySelectionReason"),
                  QString::fromStdString(snapshot.video_policy_selection_reason));
    result.insert(QStringLiteral("videoPolicyRetired"),
                  snapshot.video_policy_retired);
    result.insert(QStringLiteral("videoPolicyRequested"),
                  QVariant::fromValue<qulonglong>(snapshot.video_policy_requested));
    result.insert(QStringLiteral("videoPolicySelected"),
                  QVariant::fromValue<qulonglong>(snapshot.video_policy_selected));
    result.insert(QStringLiteral("videoPolicyActual"),
                  QVariant::fromValue<qulonglong>(snapshot.video_policy_actual));
    result.insert(QStringLiteral("videoPolicyBound"),
                  QVariant::fromValue<qulonglong>(snapshot.video_policy_bound));
    result.insert(QStringLiteral("videoPolicySelectedNotRequested"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.video_policy_selected_not_requested));
    result.insert(QStringLiteral("videoPolicySelectedNotActual"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.video_policy_selected_not_actual));
    result.insert(QStringLiteral("videoPolicyActualNotSelected"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.video_policy_actual_not_selected));
    result.insert(QStringLiteral("videoPolicySelectedNotBound"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.video_policy_selected_not_bound));
    result.insert(QStringLiteral("videoPolicyBoundNotSelected"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.video_policy_bound_not_selected));
    result.insert(QStringLiteral("videoPolicyStaleUpdates"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.video_policy_stale_updates));
    result.insert(QStringLiteral("reconnectRenderAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(snapshot.reconnect_render_availability)));
    result.insert(QStringLiteral("reconnectRenderReason"),
                  QString::fromStdString(snapshot.reconnect_render_reason));
    result.insert(QStringLiteral("reconnectRenderExpected"),
                  QVariant::fromValue<qulonglong>(snapshot.reconnect_render_expected));
    result.insert(QStringLiteral("reconnectRenderRecovered"),
                  QVariant::fromValue<qulonglong>(snapshot.reconnect_render_recovered));
    result.insert(QStringLiteral("lastReconnectFirstRenderMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_reconnect_first_render_ms));
    result.insert(QStringLiteral("lastReconnectStableRenderMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_reconnect_stable_render_ms));
    result.insert(QStringLiteral("lastReconnectRenderInterruptionMs"),
                  QVariant::fromValue<qlonglong>(snapshot.last_reconnect_render_interruption_ms));
    result.insert(QStringLiteral("reconnectDensityAvailability"), QString::fromLatin1(
        livekit::telemetry::AvailabilityName(
            snapshot.reconnect_density_availability)));
    result.insert(QStringLiteral("reconnectDensityReason"),
                  QString::fromStdString(snapshot.reconnect_density_reason));
    result.insert(QStringLiteral("reconnectEpisodes"),
                  QVariant::fromValue<qulonglong>(snapshot.reconnect_episodes));
    result.insert(QStringLiteral("reconnectEpisodesPerHour"),
                  snapshot.reconnect_episodes_per_hour);
    result.insert(QStringLiteral("stabilityAnomalyDensityAvailability"),
                  QString::fromLatin1(livekit::telemetry::AvailabilityName(
                      snapshot.stability_anomaly_density_availability)));
    result.insert(QStringLiteral("stabilityAnomalyDensityReason"),
                  QString::fromStdString(
                      snapshot.stability_anomaly_density_reason));
    result.insert(QStringLiteral("stabilityAnomalyDensityAlgorithm"),
                  QString::fromStdString(
                      snapshot.stability_anomaly_density_algorithm));
    result.insert(QStringLiteral("stabilityOperationFailures"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.stability_operation_failures));
    result.insert(QStringLiteral("stabilitySamplerInterruptions"),
                  QVariant::fromValue<qulonglong>(
                      snapshot.stability_sampler_interruptions));
    result.insert(QStringLiteral("stabilityDeviceStops"),
                  QVariant::fromValue<qulonglong>(snapshot.stability_device_stops));
    result.insert(QStringLiteral("stabilityMediaFailures"),
                  QVariant::fromValue<qulonglong>(snapshot.stability_media_failures));
    result.insert(QStringLiteral("stabilityAnomalies"),
                  QVariant::fromValue<qulonglong>(snapshot.stability_anomalies));
    result.insert(QStringLiteral("stabilityAnomaliesPerHour"),
                  snapshot.stability_anomalies_per_hour);
    if (const auto store = livekit::telemetry::InstalledTelemetryHistoryStore()) {
        const auto status = store->Status();
        result.insert(QStringLiteral("telemetryStorageAvailability"),
                      QString::fromLatin1(livekit::telemetry::AvailabilityName(
                          status->availability)));
        result.insert(QStringLiteral("telemetryStorageReason"),
                      QString::fromStdString(status->reason));
        result.insert(QStringLiteral("telemetryHistoryEnabled"),
                      status->history_enabled);
        result.insert(QStringLiteral("telemetryHistoryRecords"),
                      QVariant::fromValue<qulonglong>(status->reports.size()));
        result.insert(QStringLiteral("telemetryHistoryMemoryBuckets"),
                      QVariant::fromValue<qulonglong>(status->memory_records));
        result.insert(QStringLiteral("telemetryHistoryQueueDrops"),
                      QVariant::fromValue<qulonglong>(status->queue_drops));
        result.insert(QStringLiteral("telemetryHistoryWriteFailures"),
                      QVariant::fromValue<qulonglong>(status->write_failures));
        result.insert(QStringLiteral("telemetryHistoryCorruptReports"),
                      QVariant::fromValue<qulonglong>(status->corrupt_reports));
    } else {
        result.insert(QStringLiteral("telemetryStorageAvailability"),
                      QStringLiteral("UNSUPPORTED"));
        result.insert(QStringLiteral("telemetryStorageReason"),
                      QStringLiteral("history_store_not_installed"));
        result.insert(QStringLiteral("telemetryHistoryEnabled"), false);
    }
    return result;
}

TopBarTelemetrySummary ProjectTopBarTelemetrySummary(
    const livekit::telemetry::Snapshot &snapshot) noexcept {
    TopBarTelemetrySummary out;
    out.sessionGeneration = snapshot.session_generation;
    out.revision = snapshot.revision;
    out.availability = snapshot.availability;
    out.coverage = snapshot.coverage;
    out.sampleAgeMs = snapshot.sample_age_ms;
    out.statsSamplingEnabled = snapshot.stats_sampling_enabled;
    out.reconnectVideoAvailability = snapshot.reconnect_video_availability;
    out.reconnectVideoRecovered = snapshot.reconnect_video_recovered;
    out.reconnectVideoExpected = snapshot.reconnect_video_expected;
    out.hasData = true;
    return out;
}

QVariantMap MeetingCoordinator::currentTelemetrySnapshotProjection() const {
    if (_latestTelemetrySnapshot) {
        return ProjectTelemetrySnapshot(*_latestTelemetrySnapshot);
    }
    return _detachedPreRoomTelemetryProjection;
}

void MeetingCoordinator::attachAdmissionTelemetry(
    const std::shared_ptr<livekit::telemetry::SessionTelemetry> &telemetry) {
    if (!telemetry || _admissionTelemetry.terminal ||
        _admissionTelemetry.generation != _admissionGeneration) {
        return;
    }
    _admissionTelemetry.telemetry = telemetry;
    _admissionTelemetry.operationId = telemetry->StartOperation(
        livekit::telemetry::OperationKind::Admission,
        "admission",
        _admissionTelemetry.startedAt,
        _admissionTelemetry.diagnosticOperationId.toStdString());
}

void MeetingCoordinator::finishAdmissionTelemetry(
    uint64_t admissionGeneration,
    livekit::telemetry::OperationOutcome outcome) {
    if (_admissionTelemetry.terminal ||
        _admissionTelemetry.generation != admissionGeneration) {
        return;
    }
    if (_joinTiming && outcome != livekit::telemetry::OperationOutcome::Success &&
        outcome != livekit::telemetry::OperationOutcome::DegradedSuccess)
        _joinTiming->Finish(DiagnosticOutcome(outcome));
    _admissionEncryption.Revoke();
    const auto finishedAt = std::chrono::steady_clock::now();
    _admissionTelemetry.terminal = true;
    livekit::diagnostic::Event event;
    event.kind = livekit::diagnostic::EventKind::AdmissionTerminal;
    event.thread_role = livekit::diagnostic::ThreadRole::Ui;
    event.context.operation_id.Assign(
        _admissionTelemetry.diagnosticOperationId.toStdString());
    event.context.anonymous_session_id.Assign(
        _admissionTelemetry.anonymousSessionId.toStdString());
    event.context.session_generation = _admissionTelemetry.sessionGeneration;
    event.context.has_session_generation = true;
    event.outcome = DiagnosticOutcome(outcome);
    event.duration_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        finishedAt - _admissionTelemetry.startedAt).count();
    livekit::diagnostic::EmitBusinessEvent(event);
    auto stability = _admissionTelemetry.stabilityLedger;
    auto stabilitySessionId = std::move(
        _admissionTelemetry.stabilitySessionId);
    _admissionTelemetry.stabilityLedger.reset();
    if (stability && !stabilitySessionId.empty()) {
        if (outcome == livekit::telemetry::OperationOutcome::Success ||
            outcome == livekit::telemetry::OperationOutcome::DegradedSuccess) {
            if (!_activeStabilitySessionId.empty()) {
                finishActiveStabilitySession();
            }
            _activeStabilityLedger = std::move(stability);
            _activeStabilitySessionId = std::move(stabilitySessionId);
        } else {
            using Terminal = livekit::telemetry::StabilitySessionTerminal;
            const auto terminal = outcome == livekit::telemetry::OperationOutcome::Timeout
                ? Terminal::Timeout
                : outcome == livekit::telemetry::OperationOutcome::Cancelled
                    ? Terminal::Cancelled
                    : Terminal::AdmissionFailure;
            SessionShutdownService::Instance().SubmitCleanup(
                [stability = std::move(stability), stabilitySessionId = std::move(stabilitySessionId), terminal] {
                    stability->FinishSession(stabilitySessionId, terminal);
                });
        }
    }
    // Finalize the ledger before direct receivers can delete this object or
    // replace its admission record. Never touch the record after delivery.
    if (const auto telemetry = _admissionTelemetry.telemetry.lock();
        telemetry && !_admissionTelemetry.operationId.empty()) {
        telemetry->FinishOperation(
            _admissionTelemetry.operationId,
            livekit::telemetry::OperationKind::Admission,
            outcome,
            finishedAt);
    } else {
        publishDetachedAdmissionTelemetry(outcome, finishedAt);
    }
}

void MeetingCoordinator::finishActiveStabilitySession() {
    auto stability = std::move(_activeStabilityLedger);
    auto id = std::exchange(_activeStabilitySessionId, {});
    if (stability && !id.empty()) {
        SessionShutdownService::Instance().SubmitCleanup(
            [stability = std::move(stability), id = std::move(id)] {
                stability->FinishSession(id, livekit::telemetry::StabilitySessionTerminal::Stopped);
            });
    }
}

void MeetingCoordinator::finishStartupTelemetry(
    livekit::telemetry::OperationOutcome outcome) {
    if (_joinTiming && outcome != livekit::telemetry::OperationOutcome::Success &&
        outcome != livekit::telemetry::OperationOutcome::DegradedSuccess) {
        _joinTiming->Finish(DiagnosticOutcome(outcome));
    }
    if (_startupTelemetryOperationId.empty()) return;
    livekit::diagnostic::Event event;
    event.kind = livekit::diagnostic::EventKind::StartupTerminal;
    event.thread_role = livekit::diagnostic::ThreadRole::Ui;
    event.context.anonymous_session_id.Assign(
        _admissionTelemetry.anonymousSessionId.toStdString());
    event.context.operation_id.Assign(_startupTelemetryOperationId);
    event.context.parent_operation_id.Assign(
        _admissionTelemetry.diagnosticOperationId.toStdString());
    event.context.session_generation = _nextSessionGeneration;
    event.context.has_session_generation = true;
    event.stage = livekit::diagnostic::Stage::StartingMedia;
    event.outcome = DiagnosticOutcome(outcome);
    livekit::diagnostic::EmitBusinessEvent(event);
    if (const auto telemetry = _startupTelemetry.lock()) {
        telemetry->FinishOperation(
            _startupTelemetryOperationId,
            livekit::telemetry::OperationKind::Startup,
            outcome);
    }
    _startupTelemetryOperationId.clear();
    _startupTelemetry.reset();
}

void MeetingCoordinator::applyContinuousStatsSamplingPreference(bool enabled) {
    auto session = _sessionRuntime;
    auto room = _room;
    if (!session || !room || !_sessionRunning.load(std::memory_order_acquire)) {
        return;
    }
    session->post([session, room, enabled] {
        auto telemetry = session->telemetry();
        if (!telemetry) {
            return;
        }
        mc_detail::SetStatsSamplingOnStrand(*telemetry, room, enabled);
    });
}

void MeetingCoordinator::publishDetachedAdmissionTelemetry(
    livekit::telemetry::OperationOutcome outcome,
    std::chrono::steady_clock::time_point finishedAt) {
    const auto durationMs = (std::max)(qint64{0},
        static_cast<qint64>(std::chrono::duration_cast<std::chrono::milliseconds>(
            finishedAt - _admissionTelemetry.startedAt).count()));
    QVariantMap summary;
    summary.insert(QStringLiteral("kind"), QStringLiteral("admission"));
    summary.insert(QStringLiteral("started"), QVariant::fromValue<qulonglong>(1));
    summary.insert(QStringLiteral("terminal"), QVariant::fromValue<qulonglong>(1));
    summary.insert(QStringLiteral("success"), QVariant::fromValue<qulonglong>(
        outcome == livekit::telemetry::OperationOutcome::Success ? 1 : 0));
    summary.insert(QStringLiteral("degradedSuccess"), QVariant::fromValue<qulonglong>(
        outcome == livekit::telemetry::OperationOutcome::DegradedSuccess ? 1 : 0));
    summary.insert(QStringLiteral("failure"), QVariant::fromValue<qulonglong>(
        outcome == livekit::telemetry::OperationOutcome::Failure ? 1 : 0));
    summary.insert(QStringLiteral("timeout"), QVariant::fromValue<qulonglong>(
        outcome == livekit::telemetry::OperationOutcome::Timeout ? 1 : 0));
    summary.insert(QStringLiteral("cancelled"), QVariant::fromValue<qulonglong>(
        outcome == livekit::telemetry::OperationOutcome::Cancelled ? 1 : 0));
    summary.insert(QStringLiteral("inflight"), QVariant::fromValue<qulonglong>(0));
    summary.insert(QStringLiteral("lastDurationMs"), durationMs);

    QVariantMap projection;
    projection.insert(QStringLiteral("sessionGeneration"),
                      QVariant::fromValue<qulonglong>(0));
    projection.insert(QStringLiteral("revision"),
                      QVariant::fromValue<qulonglong>(++_detachedTelemetryRevision));
    projection.insert(QStringLiteral("availability"), QStringLiteral("UNKNOWN"));
    projection.insert(QStringLiteral("reason"), QStringLiteral("admission_pre_room_terminal"));
    projection.insert(QStringLiteral("sampleAgeMs"), -1);
    projection.insert(QStringLiteral("coverage"), 0.0);
    projection.insert(QStringLiteral("operationsStarted"),
                      QVariant::fromValue<qulonglong>(1));
    projection.insert(QStringLiteral("operationsTerminal"),
                      QVariant::fromValue<qulonglong>(1));
    projection.insert(QStringLiteral("operationsInflight"),
                      QVariant::fromValue<qulonglong>(0));
    projection.insert(QStringLiteral("operationsMissingStart"),
                      QVariant::fromValue<qulonglong>(0));
    projection.insert(QStringLiteral("operationsDuplicateTerminal"),
                      QVariant::fromValue<qulonglong>(0));
    projection.insert(QStringLiteral("operationsKindMismatch"),
                      QVariant::fromValue<qulonglong>(0));
    projection.insert(QStringLiteral("operationSummaries"),
                      QVariantList{summary});
    _latestTelemetrySnapshot.reset();
    _detachedPreRoomTelemetryProjection = projection;
    TopBarTelemetrySummary topBarSummary;
    topBarSummary.sessionGeneration = 0;
    topBarSummary.revision = _detachedTelemetryRevision;
    topBarSummary.availability = livekit::telemetry::Availability::Unknown;
    topBarSummary.coverage = 0.0;
    topBarSummary.sampleAgeMs = -1;
    topBarSummary.hasData = true;
    if (!_uiGate->active()) return; // No direct receivers during destruction.
    const QPointer<MeetingCoordinator> owner(this);
    const auto generation = _admissionGeneration;
    emit topBarTelemetryChanged(topBarSummary);
    if (!owner || owner->_admissionGeneration != generation ||
        owner->_detachedTelemetryRevision != topBarSummary.revision ||
        owner->_detachedPreRoomTelemetryProjection.isEmpty()) return;
    static const QMetaMethod kFullSnapshotSignal =
        QMetaMethod::fromSignal(&MeetingCoordinator::telemetrySnapshotChanged);
    if (owner->isSignalConnected(kFullSnapshotSignal)) {
        emit owner->telemetrySnapshotChanged(projection);
    }
}

} // namespace OpenMeeting
