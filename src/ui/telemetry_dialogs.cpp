// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "telemetry_accessible_table.h"
#include "src/core/session_shutdown_service.h"
#include "src/ui/telemetry_dialogs.h"
#include "src/ui/telemetry_mvd_models.h"

#include "src/telemetry/telemetry_report.h"
#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QHash>
#include <QtCore/QItemSelectionModel>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QSettings>
#include "src/platform/uia_window_cleanup.h"
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QStyle>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QHeaderView>
#include <QtWidgets/QLabel>
#include <QtWidgets/QListView>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QTableView>
#include <QtWidgets/QVBoxLayout>

#include <memory>
#include <utility>
#include <vector>

namespace MeetingUI {

QTableView *CreateTelemetryTableView(QWidget *parent) {
    return MakeAccessibleTelemetryView(parent);
}


void BindTelemetryHistorySwitch(QCheckBox *box, QLabel *statusLabel,
    const std::shared_ptr<livekit::telemetry::TelemetryHistoryStore> &store,
    std::function<void()> cleared) {
    if (!store) return;
    QObject::connect(box, &QCheckBox::clicked, box, [box, store, statusLabel, cleared](bool enabled) {
        const auto current = store->Status();
        const bool before = current && current->history_enabled;
        box->setChecked(before);
        if (enabled == before) return;
        QPointer<QCheckBox> guard(box);
        if (!enabled) {
            QPointer<QMessageBox> prompt = new QMessageBox(QMessageBox::Warning,
                QCoreApplication::translate("MeetingUI", "Disable telemetry history?"),
                QCoreApplication::translate("MeetingUI", "This clears saved local telemetry reports and stops saving new ones. This cannot be undone."),
                QMessageBox::NoButton, box->window());
            prompt->setObjectName(QStringLiteral("telemetryDisableHistoryConfirm"));
            auto *remove = prompt->addButton(QCoreApplication::translate("MeetingUI", "Disable and clear"), QMessageBox::DestructiveRole);
            auto *cancel = prompt->addButton(QMessageBox::Cancel);
            prompt->setDefaultButton(cancel);
            prompt->setEscapeButton(cancel);
            AppTheme::setTone(*prompt, box->window()->property("meetingUiTone").toByteArray() == "light"
                ? AppTheme::Tone::Light : AppTheme::Tone::Dark);
            prompt->exec();
            if (!prompt) return;
            const bool confirmed = prompt->clickedButton() == remove;
            Platform::DisconnectUiaForWidgetTree(prompt);
            prompt->deleteLater();
            if (!guard) return;
            if (!confirmed) {
                box->setFocus();
                return;
            }
        }
        box->setEnabled(false);
        const auto dispatcher = OpenMeeting::detail::QtDispatchEndpoint::Create();
        const std::weak_ptr<livekit::telemetry::TelemetryHistoryStore> weak(store);
        const auto finish = [guard, weak, statusLabel, cleared](bool ok, bool removed) {
            const auto owner = weak.lock();
            const auto state = owner ? owner->Status() : nullptr;
            if (!guard || !state) return;
            guard->setChecked(state->history_enabled);
            guard->setEnabled(true);
            if (removed) cleared();
            statusLabel->setText(!ok
                ? QCoreApplication::translate("MeetingUI", "History change incomplete. Check saved reports and retry.")
                : state->history_enabled
                    ? QCoreApplication::translate("MeetingUI", "Local history enabled")
                    : QCoreApplication::translate("MeetingUI", "Local history disabled and cleared"));
        };
        if (!dispatcher || !store->SetHistoryEnabled(enabled,
            [dispatcher, finish, enabled](bool ok, std::string reason) {
                const bool removed = ok && !enabled;
                // A cleanup failure still leaves history disabled. Do not
                // retain the store or release its last owner on the worker.
                if (ok || reason == "history_clear_failed") {
                    QSettings settings;
                    const auto key = QStringLiteral("telemetry/historyEnabled");
                    if (settings.value(key, true).toBool() != enabled) {
                        settings.setValue(key, enabled);
                        settings.sync();
                        ok &= settings.status() == QSettings::NoError;
                    }
                }
                dispatcher->Post([finish, ok, removed] { finish(ok, removed); });
            })) finish(false, false);
    });
}


QString LocalizeTelemetryDisplayText(const QString &value) {
	static const QHash<QString, QString> translations = {
		{QStringLiteral("VALID"), QCoreApplication::translate("TelemetryDisplay", "VALID")},
		{QStringLiteral("WARMING_UP"), QCoreApplication::translate("TelemetryDisplay", "WARMING_UP")},
		{QStringLiteral("NOT_EXPECTED"), QCoreApplication::translate("TelemetryDisplay", "NOT_EXPECTED")},
		{QStringLiteral("UNSUPPORTED"), QCoreApplication::translate("TelemetryDisplay", "UNSUPPORTED")},
		{QStringLiteral("TIMEOUT"), QCoreApplication::translate("TelemetryDisplay", "TIMEOUT")},
		{QStringLiteral("STALE"), QCoreApplication::translate("TelemetryDisplay", "STALE")},
		{QStringLiteral("INVALID"), QCoreApplication::translate("TelemetryDisplay", "INVALID")},
		{QStringLiteral("UNKNOWN"), QCoreApplication::translate("TelemetryDisplay", "UNKNOWN")},
		{QStringLiteral("IMPLEMENTED_DETERMINISTIC"), QCoreApplication::translate("TelemetryDisplay", "IMPLEMENTED_DETERMINISTIC")},
		{QStringLiteral("PARTIAL_PRODUCT_CHAIN"), QCoreApplication::translate("TelemetryDisplay", "PARTIAL_PRODUCT_CHAIN")},
		{QStringLiteral("UNSUPPORTED_CURRENT_PROVIDER"), QCoreApplication::translate("TelemetryDisplay", "UNSUPPORTED_CURRENT_PROVIDER")},
		{QStringLiteral("CONTROLLED_HARNESS_ONLY"), QCoreApplication::translate("TelemetryDisplay", "CONTROLLED_HARNESS_ONLY")},
		{QStringLiteral("DEFERRED_EXTERNAL"), QCoreApplication::translate("TelemetryDisplay", "DEFERRED_EXTERNAL")},
		{QStringLiteral("COMPLETE"), QCoreApplication::translate("TelemetryDisplay", "COMPLETE")},
		{QStringLiteral("IN_PROGRESS"), QCoreApplication::translate("TelemetryDisplay", "IN_PROGRESS")},
		{QStringLiteral("true"), QCoreApplication::translate("TelemetryDisplay", "true")},
		{QStringLiteral("false"), QCoreApplication::translate("TelemetryDisplay", "false")},
		{QStringLiteral("admission"), QCoreApplication::translate("TelemetryDisplay", "admission")},
		{QStringLiteral("connect"), QCoreApplication::translate("TelemetryDisplay", "connect")},
		{QStringLiteral("startup"), QCoreApplication::translate("TelemetryDisplay", "startup")},
		{QStringLiteral("publish_batch"), QCoreApplication::translate("TelemetryDisplay", "publish_batch")},
		{QStringLiteral("publish_track"), QCoreApplication::translate("TelemetryDisplay", "publish_track")},
		{QStringLiteral("subscribe"), QCoreApplication::translate("TelemetryDisplay", "subscribe")},
		{QStringLiteral("unsubscribe"), QCoreApplication::translate("TelemetryDisplay", "unsubscribe")},
		{QStringLiteral("unpublish"), QCoreApplication::translate("TelemetryDisplay", "unpublish")},
		{QStringLiteral("disconnect"), QCoreApplication::translate("TelemetryDisplay", "disconnect")},
		{QStringLiteral("reconnect_episode"), QCoreApplication::translate("TelemetryDisplay", "reconnect_episode")},
		{QStringLiteral("reconnect_attempt"), QCoreApplication::translate("TelemetryDisplay", "reconnect_attempt")},
		{QStringLiteral("camera_device_switch"), QCoreApplication::translate("TelemetryDisplay", "camera_device_switch")},
		{QStringLiteral("microphone_device_switch"), QCoreApplication::translate("TelemetryDisplay", "microphone_device_switch")},
		{QStringLiteral("speaker_device_switch"), QCoreApplication::translate("TelemetryDisplay", "speaker_device_switch")},
		{QStringLiteral("unknown"), QCoreApplication::translate("TelemetryDisplay", "unknown")},
		{QStringLiteral("not_sampled"), QCoreApplication::translate("TelemetryDisplay", "not_sampled")},
		{QStringLiteral("stats_complete"), QCoreApplication::translate("TelemetryDisplay", "stats_complete")},
		{QStringLiteral("room_not_connected"), QCoreApplication::translate("TelemetryDisplay", "room_not_connected")},
		{QStringLiteral("session_not_stopped"), QCoreApplication::translate("TelemetryDisplay", "session_not_stopped")},
		{QStringLiteral("stats_partial_coverage"), QCoreApplication::translate("TelemetryDisplay", "stats_partial_coverage")},
		{QStringLiteral("stats_timeout"), QCoreApplication::translate("TelemetryDisplay", "stats_timeout")},
		{QStringLiteral("sample_stale"), QCoreApplication::translate("TelemetryDisplay", "sample_stale")},
		{QStringLiteral("no_peer_connection"), QCoreApplication::translate("TelemetryDisplay", "no_peer_connection")},
		{QStringLiteral("decoded_frame_received"), QCoreApplication::translate("TelemetryDisplay", "decoded_frame_received")},
		{QStringLiteral("waiting_for_decoded_frame"), QCoreApplication::translate("TelemetryDisplay", "waiting_for_decoded_frame")},
		{QStringLiteral("all_expected_bindings_decoded"), QCoreApplication::translate("TelemetryDisplay", "all_expected_bindings_decoded")},
		{QStringLiteral("no_remote_video_expected"), QCoreApplication::translate("TelemetryDisplay", "no_remote_video_expected")},
		{QStringLiteral("no_remote_video_binding"), QCoreApplication::translate("TelemetryDisplay", "no_remote_video_binding")},
		{QStringLiteral("no_inbound_video_stats"), QCoreApplication::translate("TelemetryDisplay", "no_inbound_video_stats")},
		{QStringLiteral("native_freeze_fields_missing"), QCoreApplication::translate("TelemetryDisplay", "native_freeze_fields_missing")},
		{QStringLiteral("pcm_received"), QCoreApplication::translate("TelemetryDisplay", "pcm_received")},
		{QStringLiteral("waiting_for_pcm"), QCoreApplication::translate("TelemetryDisplay", "waiting_for_pcm")},
		{QStringLiteral("all_expected_bindings_delivered_pcm"), QCoreApplication::translate("TelemetryDisplay", "all_expected_bindings_delivered_pcm")},
		{QStringLiteral("no_remote_audio_expected"), QCoreApplication::translate("TelemetryDisplay", "no_remote_audio_expected")},
		{QStringLiteral("no_remote_audio_binding"), QCoreApplication::translate("TelemetryDisplay", "no_remote_audio_binding")},
		{QStringLiteral("no_inbound_audio_stats"), QCoreApplication::translate("TelemetryDisplay", "no_inbound_audio_stats")},
		{QStringLiteral("audio_quality_fields_missing"), QCoreApplication::translate("TelemetryDisplay", "audio_quality_fields_missing")},
		{QStringLiteral("audio_delta_baseline_warming_up"), QCoreApplication::translate("TelemetryDisplay", "audio_delta_baseline_warming_up")},
		{QStringLiteral("concealment_window_valid"), QCoreApplication::translate("TelemetryDisplay", "concealment_window_valid")},
		{QStringLiteral("jitter_buffer_window_valid"), QCoreApplication::translate("TelemetryDisplay", "jitter_buffer_window_valid")},
		{QStringLiteral("time_stretch_window_valid"), QCoreApplication::translate("TelemetryDisplay", "time_stretch_window_valid")},
		{QStringLiteral("first_unique_frame_submitted"), QCoreApplication::translate("TelemetryDisplay", "first_unique_frame_submitted")},
		{QStringLiteral("visible_render_observed"), QCoreApplication::translate("TelemetryDisplay", "visible_render_observed")},
		{QStringLiteral("waiting_for_visible_submit"), QCoreApplication::translate("TelemetryDisplay", "waiting_for_visible_submit")},
		{QStringLiteral("all_expected_surfaces_submitted"), QCoreApplication::translate("TelemetryDisplay", "all_expected_surfaces_submitted")},
		{QStringLiteral("no_visible_render_expected"), QCoreApplication::translate("TelemetryDisplay", "no_visible_render_expected")},
		{QStringLiteral("no_expected_render_binding"), QCoreApplication::translate("TelemetryDisplay", "no_expected_render_binding")},
		{QStringLiteral("waiting_for_first_submit"), QCoreApplication::translate("TelemetryDisplay", "waiting_for_first_submit")},
		{QStringLiteral("static_content_not_classified"), QCoreApplication::translate("TelemetryDisplay", "static_content_not_classified")},
		{QStringLiteral("visible_render_stall_active"), QCoreApplication::translate("TelemetryDisplay", "visible_render_stall_active")},
		{QStringLiteral("render_stall_window_valid"), QCoreApplication::translate("TelemetryDisplay", "render_stall_window_valid")},
		{QStringLiteral("render_window_valid"), QCoreApplication::translate("TelemetryDisplay", "render_window_valid")},
		{QStringLiteral("no_reconnect_episode"), QCoreApplication::translate("TelemetryDisplay", "no_reconnect_episode")},
		{QStringLiteral("signaling_restored_waiting_for_video"), QCoreApplication::translate("TelemetryDisplay", "signaling_restored_waiting_for_video")},
		{QStringLiteral("signaling_restored_waiting_for_audio"), QCoreApplication::translate("TelemetryDisplay", "signaling_restored_waiting_for_audio")},
		{QStringLiteral("signaling_restored_waiting_for_render"), QCoreApplication::translate("TelemetryDisplay", "signaling_restored_waiting_for_render")},
		{QStringLiteral("decoded_video_stably_recovered"), QCoreApplication::translate("TelemetryDisplay", "decoded_video_stably_recovered")},
		{QStringLiteral("pcm_stably_recovered"), QCoreApplication::translate("TelemetryDisplay", "pcm_stably_recovered")},
		{QStringLiteral("visible_render_stably_recovered"), QCoreApplication::translate("TelemetryDisplay", "visible_render_stably_recovered")},
		{QStringLiteral("expectation_changed_during_recovery"), QCoreApplication::translate("TelemetryDisplay", "expectation_changed_during_recovery")},
		{QStringLiteral("no_remote_video_expected_at_outage"), QCoreApplication::translate("TelemetryDisplay", "no_remote_video_expected_at_outage")},
		{QStringLiteral("no_remote_audio_expected_at_outage"), QCoreApplication::translate("TelemetryDisplay", "no_remote_audio_expected_at_outage")},
		{QStringLiteral("no_visible_render_expected_at_outage"), QCoreApplication::translate("TelemetryDisplay", "no_visible_render_expected_at_outage")},
		{QStringLiteral("process_times_window_valid"), QCoreApplication::translate("TelemetryDisplay", "process_times_window_valid")},
		{QStringLiteral("process_memory_query_valid"), QCoreApplication::translate("TelemetryDisplay", "process_memory_query_valid")},
		{QStringLiteral("process_thread_count_valid"), QCoreApplication::translate("TelemetryDisplay", "process_thread_count_valid")},
		{QStringLiteral("process_handle_count_valid"), QCoreApplication::translate("TelemetryDisplay", "process_handle_count_valid")},
		{QStringLiteral("gpu_process_provider_not_configured"), QCoreApplication::translate("TelemetryDisplay", "gpu_process_provider_not_configured")},
		{QStringLiteral("resource_trend_not_started"), QCoreApplication::translate("TelemetryDisplay", "resource_trend_not_started")},
		{QStringLiteral("resource_trend_minimum_window_not_met"), QCoreApplication::translate("TelemetryDisplay", "resource_trend_minimum_window_not_met")},
		{QStringLiteral("post_stop_stable_window_not_observed"), QCoreApplication::translate("TelemetryDisplay", "post_stop_stable_window_not_observed")},
		{QStringLiteral("observed_sampler_snapshot_cost_valid"), QCoreApplication::translate("TelemetryDisplay", "observed_sampler_snapshot_cost_valid")},
		{QStringLiteral("controlled_enabled_disabled_run_not_executed"), QCoreApplication::translate("TelemetryDisplay", "controlled_enabled_disabled_run_not_executed")},
		{QStringLiteral("admission_to_startup_terminal_chain_implemented"), QCoreApplication::translate("TelemetryDisplay", "admission_to_startup_terminal_chain_implemented")},
		{QStringLiteral("subscription_first_media_observation_window_implemented"), QCoreApplication::translate("TelemetryDisplay", "subscription_first_media_observation_window_implemented")},
		{QStringLiteral("admission_connect_subscription_to_render_chain_implemented"), QCoreApplication::translate("TelemetryDisplay", "admission_connect_subscription_to_render_chain_implemented")},
		{QStringLiteral("reconnect_episode_density_implemented"), QCoreApplication::translate("TelemetryDisplay", "reconnect_episode_density_implemented")},
		{QStringLiteral("typed_anomaly_density_implemented"), QCoreApplication::translate("TelemetryDisplay", "typed_anomaly_density_implemented")},
		{QStringLiteral("fine_grained_session_stages_not_instrumented"), QCoreApplication::translate("TelemetryDisplay", "fine_grained_session_stages_not_instrumented")},
		{QStringLiteral("typed_operation_failure_reason_not_exposed"), QCoreApplication::translate("TelemetryDisplay", "typed_operation_failure_reason_not_exposed")},
		{QStringLiteral("remote_control_ack_not_exposed"), QCoreApplication::translate("TelemetryDisplay", "remote_control_ack_not_exposed")},
		{QStringLiteral("recovery_transport_subscription_share_stages_not_exposed"), QCoreApplication::translate("TelemetryDisplay", "recovery_transport_subscription_share_stages_not_exposed")},
		{QStringLiteral("typed_reconnect_strategy_not_exposed"), QCoreApplication::translate("TelemetryDisplay", "typed_reconnect_strategy_not_exposed")},
		{QStringLiteral("audio_cadence_provider_partial"), QCoreApplication::translate("TelemetryDisplay", "audio_cadence_provider_partial")},
		{QStringLiteral("audio_device_underrun_provider_not_exposed"), QCoreApplication::translate("TelemetryDisplay", "audio_device_underrun_provider_not_exposed")},
		{QStringLiteral("audio_level_clipping_provider_not_exposed"), QCoreApplication::translate("TelemetryDisplay", "audio_level_clipping_provider_not_exposed")},
		{QStringLiteral("apm_effective_state_provider_not_exposed"), QCoreApplication::translate("TelemetryDisplay", "apm_effective_state_provider_not_exposed")},
		{QStringLiteral("playout_delay_provider_not_exposed"), QCoreApplication::translate("TelemetryDisplay", "playout_delay_provider_not_exposed")},
		{QStringLiteral("native_device_failure_category_not_exposed"), QCoreApplication::translate("TelemetryDisplay", "native_device_failure_category_not_exposed")},
		{QStringLiteral("device_selection_category_not_projected"), QCoreApplication::translate("TelemetryDisplay", "device_selection_category_not_projected")},
		{QStringLiteral("process_gpu_provider_not_configured"), QCoreApplication::translate("TelemetryDisplay", "process_gpu_provider_not_configured")},
		{QStringLiteral("crash_evidence_provider_not_configured"), QCoreApplication::translate("TelemetryDisplay", "crash_evidence_provider_not_configured")},
		{QStringLiteral("independent_process_watchdog_not_installed"), QCoreApplication::translate("TelemetryDisplay", "independent_process_watchdog_not_installed")},
		{QStringLiteral("controlled_peer_harness_only"), QCoreApplication::translate("TelemetryDisplay", "controlled_peer_harness_only")},
		{QStringLiteral("external_optical_environment_required"), QCoreApplication::translate("TelemetryDisplay", "external_optical_environment_required")},
		{QStringLiteral("external_acoustic_environment_required"), QCoreApplication::translate("TelemetryDisplay", "external_acoustic_environment_required")},
		{QStringLiteral("external_av_sync_environment_required"), QCoreApplication::translate("TelemetryDisplay", "external_av_sync_environment_required")},
		{QStringLiteral("bounded_history_valid"), QCoreApplication::translate("TelemetryDisplay", "bounded_history_valid")},
		{QStringLiteral("history_store_not_installed"), QCoreApplication::translate("TelemetryDisplay", "history_store_not_installed")},
		{QStringLiteral("native_video_sink_onframe_entry"), QCoreApplication::translate("TelemetryDisplay", "native_video_sink_onframe_entry")},
		{QStringLiteral("rtc_inbound_video_sink"), QCoreApplication::translate("TelemetryDisplay", "rtc_inbound_video_sink")},
		{QStringLiteral("native_video_sink_stable_delivery"), QCoreApplication::translate("TelemetryDisplay", "native_video_sink_stable_delivery")},
		{QStringLiteral("native_audio_sink_ondata_entry"), QCoreApplication::translate("TelemetryDisplay", "native_audio_sink_ondata_entry")},
		{QStringLiteral("rtc_inbound_audio_stats"), QCoreApplication::translate("TelemetryDisplay", "rtc_inbound_audio_stats")},
		{QStringLiteral("native_audio_sink_stable_pcm_delivery"), QCoreApplication::translate("TelemetryDisplay", "native_audio_sink_stable_pcm_delivery")},
		{QStringLiteral("render_submit_not_registered"), QCoreApplication::translate("TelemetryDisplay", "render_submit_not_registered")},
		{QStringLiteral("visible_render_submit"), QCoreApplication::translate("TelemetryDisplay", "visible_render_submit")},
		{QStringLiteral("qt_cpu_paint"), QCoreApplication::translate("TelemetryDisplay", "qt_cpu_paint")},
		{QStringLiteral("local-safe-snapshot"), QCoreApplication::translate("TelemetryDisplay", "local-safe-snapshot")},
		{QStringLiteral("session_duration_in_progress"), QCoreApplication::translate("TelemetryDisplay", "session_duration_in_progress")},
		{QStringLiteral("session_duration_complete"), QCoreApplication::translate("TelemetryDisplay", "session_duration_complete")},
		{QStringLiteral("room_usable_duration_in_progress"), QCoreApplication::translate("TelemetryDisplay", "room_usable_duration_in_progress")},
		{QStringLiteral("room_usable_duration_complete"), QCoreApplication::translate("TelemetryDisplay", "room_usable_duration_complete")},
		{QStringLiteral("room_never_became_usable"), QCoreApplication::translate("TelemetryDisplay", "room_never_became_usable")},
		{QStringLiteral("waiting_for_connect_success"), QCoreApplication::translate("TelemetryDisplay", "waiting_for_connect_success")},
		{QStringLiteral("admission_not_observed"), QCoreApplication::translate("TelemetryDisplay", "admission_not_observed")},
		{QStringLiteral("waiting_for_startup_terminal"), QCoreApplication::translate("TelemetryDisplay", "waiting_for_startup_terminal")},
		{QStringLiteral("admission_to_startup_terminal_valid"), QCoreApplication::translate("TelemetryDisplay", "admission_to_startup_terminal_valid")},
		{QStringLiteral("admission_to_degraded_startup_terminal_valid"), QCoreApplication::translate("TelemetryDisplay", "admission_to_degraded_startup_terminal_valid")},
		{QStringLiteral("startup_terminal_timeout"), QCoreApplication::translate("TelemetryDisplay", "startup_terminal_timeout")},
		{QStringLiteral("startup_terminal_failure"), QCoreApplication::translate("TelemetryDisplay", "startup_terminal_failure")},
		{QStringLiteral("startup_cancelled"), QCoreApplication::translate("TelemetryDisplay", "startup_cancelled")},
		{QStringLiteral("no_remote_media_binding"), QCoreApplication::translate("TelemetryDisplay", "no_remote_media_binding")},
		{QStringLiteral("no_remote_media_expected"), QCoreApplication::translate("TelemetryDisplay", "no_remote_media_expected")},
		{QStringLiteral("all_expected_subscriptions_delivered_media"), QCoreApplication::translate("TelemetryDisplay", "all_expected_subscriptions_delivered_media")},
		{QStringLiteral("expected_subscription_media_timeout"), QCoreApplication::translate("TelemetryDisplay", "expected_subscription_media_timeout")},
		{QStringLiteral("subscription_observation_origin_missing"), QCoreApplication::translate("TelemetryDisplay", "subscription_observation_origin_missing")},
		{QStringLiteral("waiting_for_expected_subscription_media"), QCoreApplication::translate("TelemetryDisplay", "waiting_for_expected_subscription_media")},
		{QStringLiteral("reconnect_episode_density_valid"), QCoreApplication::translate("TelemetryDisplay", "reconnect_episode_density_valid")},
		{QStringLiteral("typed_anomaly_density_valid"), QCoreApplication::translate("TelemetryDisplay", "typed_anomaly_density_valid")},
		{QStringLiteral("session_never_became_usable"), QCoreApplication::translate("TelemetryDisplay", "session_never_became_usable")},
		{QStringLiteral("usable_duration_warming_up"), QCoreApplication::translate("TelemetryDisplay", "usable_duration_warming_up")},
		{QStringLiteral("usable_duration_not_available"), QCoreApplication::translate("TelemetryDisplay", "usable_duration_not_available")},
		{QStringLiteral("admission_accept_to_startup_terminal"), QCoreApplication::translate("TelemetryDisplay", "admission_accept_to_startup_terminal")},
		{QStringLiteral("subscription_intent_to_first_media"), QCoreApplication::translate("TelemetryDisplay", "subscription_intent_to_first_media")},
		{QStringLiteral("stability-anomaly-density-v1"), QCoreApplication::translate("TelemetryDisplay", "stability-anomaly-density-v1")},
		{QStringLiteral("s9b_fifth_batch_audit"), QCoreApplication::translate("TelemetryDisplay", "s9b_fifth_batch_audit")},
		{QStringLiteral("local_video_injection_timeout"), QCoreApplication::translate("TelemetryDisplay", "local_video_injection_timeout")},
		{QStringLiteral("waiting_for_local_video_injection"), QCoreApplication::translate("TelemetryDisplay", "waiting_for_local_video_injection")},
		{QStringLiteral("local_video_injection_observed"), QCoreApplication::translate("TelemetryDisplay", "local_video_injection_observed")},
		{QStringLiteral("local_video_ended_before_observation"), QCoreApplication::translate("TelemetryDisplay", "local_video_ended_before_observation")},
		{QStringLiteral("local_video_encode_timeout"), QCoreApplication::translate("TelemetryDisplay", "local_video_encode_timeout")},
		{QStringLiteral("outbound_video_mapping_unavailable"), QCoreApplication::translate("TelemetryDisplay", "outbound_video_mapping_unavailable")},
		{QStringLiteral("waiting_for_local_video_encode"), QCoreApplication::translate("TelemetryDisplay", "waiting_for_local_video_encode")},
		{QStringLiteral("local_video_encode_observed"), QCoreApplication::translate("TelemetryDisplay", "local_video_encode_observed")},
		{QStringLiteral("local_video_ended_before_encode_observation"), QCoreApplication::translate("TelemetryDisplay", "local_video_ended_before_encode_observation")},
		{QStringLiteral("no_local_video_expected"), QCoreApplication::translate("TelemetryDisplay", "no_local_video_expected")},
		{QStringLiteral("local_rtp_send_timeout"), QCoreApplication::translate("TelemetryDisplay", "local_rtp_send_timeout")},
		{QStringLiteral("outbound_rtp_mapping_unavailable"), QCoreApplication::translate("TelemetryDisplay", "outbound_rtp_mapping_unavailable")},
		{QStringLiteral("waiting_for_local_rtp_send"), QCoreApplication::translate("TelemetryDisplay", "waiting_for_local_rtp_send")},
		{QStringLiteral("local_rtp_send_observed"), QCoreApplication::translate("TelemetryDisplay", "local_rtp_send_observed")},
		{QStringLiteral("local_publication_ended_before_send_observation"), QCoreApplication::translate("TelemetryDisplay", "local_publication_ended_before_send_observation")},
		{QStringLiteral("no_local_publication_expected"), QCoreApplication::translate("TelemetryDisplay", "no_local_publication_expected")},
		{QStringLiteral("local_publication_no_media_timeout"), QCoreApplication::translate("TelemetryDisplay", "local_publication_no_media_timeout")},
		{QStringLiteral("local_publication_mapping_unavailable"), QCoreApplication::translate("TelemetryDisplay", "local_publication_mapping_unavailable")},
		{QStringLiteral("local_publication_media_warming_up"), QCoreApplication::translate("TelemetryDisplay", "local_publication_media_warming_up")},
		{QStringLiteral("all_expected_local_publications_sending"), QCoreApplication::translate("TelemetryDisplay", "all_expected_local_publications_sending")},
		{QStringLiteral("local_publications_ended_after_media_observed"), QCoreApplication::translate("TelemetryDisplay", "local_publications_ended_after_media_observed")},
		{QStringLiteral("local_publication_ended_before_media_observation"), QCoreApplication::translate("TelemetryDisplay", "local_publication_ended_before_media_observation")},
		{QStringLiteral("local_publications_not_expected_to_send"), QCoreApplication::translate("TelemetryDisplay", "local_publications_not_expected_to_send")},
		{QStringLiteral("no_local_publication"), QCoreApplication::translate("TelemetryDisplay", "no_local_publication")},
		{QStringLiteral("session_telemetry_lifetime"), QCoreApplication::translate("TelemetryDisplay", "session_telemetry_lifetime")},
		{QStringLiteral("connect_success_to_reconnect_or_disconnect"), QCoreApplication::translate("TelemetryDisplay", "connect_success_to_reconnect_or_disconnect")},
		{QStringLiteral("publish-media-v1"), QCoreApplication::translate("TelemetryDisplay", "publish-media-v1")},
		{QStringLiteral("rtc_local_video_source_onframe_submission"), QCoreApplication::translate("TelemetryDisplay", "rtc_local_video_source_onframe_submission")},
		{QStringLiteral("webrtc_outbound_rtp_frames_encoded_sample"), QCoreApplication::translate("TelemetryDisplay", "webrtc_outbound_rtp_frames_encoded_sample")},
		{QStringLiteral("webrtc_outbound_rtp_packets_sent_sample"), QCoreApplication::translate("TelemetryDisplay", "webrtc_outbound_rtp_packets_sent_sample")},
		{QStringLiteral("no_rtp_stats"), QCoreApplication::translate("TelemetryDisplay", "no_rtp_stats")},
		{QStringLiteral("recovery_counters_missing"), QCoreApplication::translate("TelemetryDisplay", "recovery_counters_missing")},
		{QStringLiteral("recovery_counter_baseline_warming_up"), QCoreApplication::translate("TelemetryDisplay", "recovery_counter_baseline_warming_up")},
		{QStringLiteral("recovery_counter_window_valid"), QCoreApplication::translate("TelemetryDisplay", "recovery_counter_window_valid")},
		{QStringLiteral("recovery_counter_partial_coverage"), QCoreApplication::translate("TelemetryDisplay", "recovery_counter_partial_coverage")},
		{QStringLiteral("network_category_no_streams"), QCoreApplication::translate("TelemetryDisplay", "network_category_no_streams")},
		{QStringLiteral("network_category_fields_missing"), QCoreApplication::translate("TelemetryDisplay", "network_category_fields_missing")},
		{QStringLiteral("network_category_baseline_warming_up"), QCoreApplication::translate("TelemetryDisplay", "network_category_baseline_warming_up")},
		{QStringLiteral("network_category_window_valid"), QCoreApplication::translate("TelemetryDisplay", "network_category_window_valid")},
		{QStringLiteral("network_category_partial_coverage"), QCoreApplication::translate("TelemetryDisplay", "network_category_partial_coverage")},
		{QStringLiteral("no_transport_stats"), QCoreApplication::translate("TelemetryDisplay", "no_transport_stats")},
		{QStringLiteral("selected_candidate_pair_id_missing"), QCoreApplication::translate("TelemetryDisplay", "selected_candidate_pair_id_missing")},
		{QStringLiteral("selected_candidate_pair_not_resolved"), QCoreApplication::translate("TelemetryDisplay", "selected_candidate_pair_not_resolved")},
		{QStringLiteral("selected_media_path_valid"), QCoreApplication::translate("TelemetryDisplay", "selected_media_path_valid")},
		{QStringLiteral("selected_media_path_partial_coverage"), QCoreApplication::translate("TelemetryDisplay", "selected_media_path_partial_coverage")},
		{QStringLiteral("no_outbound_video_stats"), QCoreApplication::translate("TelemetryDisplay", "no_outbound_video_stats")},
		{QStringLiteral("quality_limitation_fields_missing"), QCoreApplication::translate("TelemetryDisplay", "quality_limitation_fields_missing")},
		{QStringLiteral("quality_limitation_native_window_valid"), QCoreApplication::translate("TelemetryDisplay", "quality_limitation_native_window_valid")},
		{QStringLiteral("quality_limitation_native_partial_coverage"), QCoreApplication::translate("TelemetryDisplay", "quality_limitation_native_partial_coverage")},
		{QStringLiteral("no_local_device_running_intent"), QCoreApplication::translate("TelemetryDisplay", "no_local_device_running_intent")},
		{QStringLiteral("local_device_first_frame_warming_up"), QCoreApplication::translate("TelemetryDisplay", "local_device_first_frame_warming_up")},
		{QStringLiteral("local_device_unexpected_stop_active"), QCoreApplication::translate("TelemetryDisplay", "local_device_unexpected_stop_active")},
		{QStringLiteral("local_device_continuity_valid"), QCoreApplication::translate("TelemetryDisplay", "local_device_continuity_valid")},
		{QStringLiteral("local_device_probe_missing"), QCoreApplication::translate("TelemetryDisplay", "local_device_probe_missing")},
		{QStringLiteral("no_render_stage_samples"), QCoreApplication::translate("TelemetryDisplay", "no_render_stage_samples")},
		{QStringLiteral("render_cpu_stage_spans_valid"), QCoreApplication::translate("TelemetryDisplay", "render_cpu_stage_spans_valid")},
		{QStringLiteral("waiting_for_render_stage_sample"), QCoreApplication::translate("TelemetryDisplay", "waiting_for_render_stage_sample")},
		{QStringLiteral("gpu_timestamp_query_not_available"), QCoreApplication::translate("TelemetryDisplay", "gpu_timestamp_query_not_available")},
		{QStringLiteral("no_video_rtp_stats"), QCoreApplication::translate("TelemetryDisplay", "no_video_rtp_stats")},
		{QStringLiteral("video_frame_counters_missing"), QCoreApplication::translate("TelemetryDisplay", "video_frame_counters_missing")},
		{QStringLiteral("video_counter_baseline_warming_up"), QCoreApplication::translate("TelemetryDisplay", "video_counter_baseline_warming_up")},
		{QStringLiteral("video_pipeline_window_valid"), QCoreApplication::translate("TelemetryDisplay", "video_pipeline_window_valid")},
		{QStringLiteral("video_pipeline_partial_coverage"), QCoreApplication::translate("TelemetryDisplay", "video_pipeline_partial_coverage")},
		{QStringLiteral("codec_implementation_fields_missing"), QCoreApplication::translate("TelemetryDisplay", "codec_implementation_fields_missing")},
		{QStringLiteral("codec_id_implementation_and_layer_join_valid"), QCoreApplication::translate("TelemetryDisplay", "codec_id_implementation_and_layer_join_valid")},
		{QStringLiteral("codec_details_partial_coverage"), QCoreApplication::translate("TelemetryDisplay", "codec_details_partial_coverage")},
		{QStringLiteral("total_encode_decode_time_missing"), QCoreApplication::translate("TelemetryDisplay", "total_encode_decode_time_missing")},
		{QStringLiteral("processing_counter_baseline_warming_up"), QCoreApplication::translate("TelemetryDisplay", "processing_counter_baseline_warming_up")},
		{QStringLiteral("counter_delta_ms_per_frame_valid"), QCoreApplication::translate("TelemetryDisplay", "counter_delta_ms_per_frame_valid")},
		{QStringLiteral("same_clock_decode_to_submit_samples_valid"), QCoreApplication::translate("TelemetryDisplay", "same_clock_decode_to_submit_samples_valid")},
		{QStringLiteral("waiting_for_decode_to_submit_sample"), QCoreApplication::translate("TelemetryDisplay", "waiting_for_decode_to_submit_sample")},
		{QStringLiteral("no_render_binding"), QCoreApplication::translate("TelemetryDisplay", "no_render_binding")},
		{QStringLiteral("render_pipeline_not_sampled"), QCoreApplication::translate("TelemetryDisplay", "render_pipeline_not_sampled")},
		{QStringLiteral("render_pipeline_statistics_valid"), QCoreApplication::translate("TelemetryDisplay", "render_pipeline_statistics_valid")},
		{QStringLiteral("render_pipeline_statistics_with_typed_backend_failure"), QCoreApplication::translate("TelemetryDisplay", "render_pipeline_statistics_with_typed_backend_failure")},
		{QStringLiteral("bounded_latest_frame_router_observed"), QCoreApplication::translate("TelemetryDisplay", "bounded_latest_frame_router_observed")},
		{QStringLiteral("native_device_open_milestone_not_exposed"), QCoreApplication::translate("TelemetryDisplay", "native_device_open_milestone_not_exposed")},
		{QStringLiteral("os_device_change_provider_not_installed"), QCoreApplication::translate("TelemetryDisplay", "os_device_change_provider_not_installed")},
		{QStringLiteral("no_device_switch_operation"), QCoreApplication::translate("TelemetryDisplay", "no_device_switch_operation")},
		{QStringLiteral("operation_outcome_valid_native_failure_category_not_exposed"), QCoreApplication::translate("TelemetryDisplay", "operation_outcome_valid_native_failure_category_not_exposed")},
		{QStringLiteral("device_switch_operation_inflight"), QCoreApplication::translate("TelemetryDisplay", "device_switch_operation_inflight")},
		{QStringLiteral("device_switch_terminal_outcomes_valid"), QCoreApplication::translate("TelemetryDisplay", "device_switch_terminal_outcomes_valid")},
		{QStringLiteral("requested_source_waiting_for_samples"), QCoreApplication::translate("TelemetryDisplay", "requested_source_waiting_for_samples")},
		{QStringLiteral("requested_effective_state_and_actual_format_valid"), QCoreApplication::translate("TelemetryDisplay", "requested_effective_state_and_actual_format_valid")},
		{QStringLiteral("session_owned_binding_and_publication_counts_valid"), QCoreApplication::translate("TelemetryDisplay", "session_owned_binding_and_publication_counts_valid")},
		{QStringLiteral("history_export_queue_depth_not_exposed"), QCoreApplication::translate("TelemetryDisplay", "history_export_queue_depth_not_exposed")},
		{QStringLiteral("post_stop_sampler_not_owned_after_session_teardown"), QCoreApplication::translate("TelemetryDisplay", "post_stop_sampler_not_owned_after_session_teardown")},
		{QStringLiteral("rtc_rtp_stats_window"), QCoreApplication::translate("TelemetryDisplay", "rtc_rtp_stats_window")},
		{QStringLiteral("rtc_transport_selected_candidate_pair_id"), QCoreApplication::translate("TelemetryDisplay", "rtc_transport_selected_candidate_pair_id")},
		{QStringLiteral("rtc_outbound_video_quality_limitation"), QCoreApplication::translate("TelemetryDisplay", "rtc_outbound_video_quality_limitation")},
		{QStringLiteral("rtc_local_source_submission_probe"), QCoreApplication::translate("TelemetryDisplay", "rtc_local_source_submission_probe")},
		{QStringLiteral("render_cpu_submission_spans"), QCoreApplication::translate("TelemetryDisplay", "render_cpu_submission_spans")},
		{QStringLiteral("rtp_packets_including_retransmissions"), QCoreApplication::translate("TelemetryDisplay", "rtp_packets_including_retransmissions")},
		{QStringLiteral("device-continuity-v1"), QCoreApplication::translate("TelemetryDisplay", "device-continuity-v1")},
		{QStringLiteral("none"), QCoreApplication::translate("TelemetryDisplay", "none")},
		{QStringLiteral("cpu"), QCoreApplication::translate("TelemetryDisplay", "cpu")},
		{QStringLiteral("bandwidth"), QCoreApplication::translate("TelemetryDisplay", "bandwidth")},
		{QStringLiteral("other"), QCoreApplication::translate("TelemetryDisplay", "other")},
		{QStringLiteral("host"), QCoreApplication::translate("TelemetryDisplay", "host")},
		{QStringLiteral("srflx"), QCoreApplication::translate("TelemetryDisplay", "srflx")},
		{QStringLiteral("prflx"), QCoreApplication::translate("TelemetryDisplay", "prflx")},
		{QStringLiteral("relay"), QCoreApplication::translate("TelemetryDisplay", "relay")},
		{QStringLiteral("ethernet"), QCoreApplication::translate("TelemetryDisplay", "ethernet")},
		{QStringLiteral("wifi"), QCoreApplication::translate("TelemetryDisplay", "wifi")},
		{QStringLiteral("cellular"), QCoreApplication::translate("TelemetryDisplay", "cellular")},
		{QStringLiteral("vpn"), QCoreApplication::translate("TelemetryDisplay", "vpn")},
		{QStringLiteral("udp"), QCoreApplication::translate("TelemetryDisplay", "udp")},
		{QStringLiteral("tcp"), QCoreApplication::translate("TelemetryDisplay", "tcp")},
		{QStringLiteral("tls"), QCoreApplication::translate("TelemetryDisplay", "tls")},
		{QStringLiteral("active"), QCoreApplication::translate("TelemetryDisplay", "active")},
		{QStringLiteral("passive"), QCoreApplication::translate("TelemetryDisplay", "passive")},
		{QStringLiteral("so"), QCoreApplication::translate("TelemetryDisplay", "so")},
		{QStringLiteral("rtc_audio_source_stats"), QCoreApplication::translate("TelemetryDisplay", "rtc_audio_source_stats")},
		{QStringLiteral("rtc_video_source_stats"), QCoreApplication::translate("TelemetryDisplay", "rtc_video_source_stats")},
		{QStringLiteral("rtc_data_channel_stats_window"), QCoreApplication::translate("TelemetryDisplay", "rtc_data_channel_stats_window")},
		{QStringLiteral("rtc_remote_outbound_rtcp_sr"), QCoreApplication::translate("TelemetryDisplay", "rtc_remote_outbound_rtcp_sr")},
		{QStringLiteral("no_audio_source_stats"), QCoreApplication::translate("TelemetryDisplay", "no_audio_source_stats")},
		{QStringLiteral("audio_source_fields_missing"), QCoreApplication::translate("TelemetryDisplay", "audio_source_fields_missing")},
		{QStringLiteral("audio_source_valid"), QCoreApplication::translate("TelemetryDisplay", "audio_source_valid")},
		{QStringLiteral("audio_source_partial_coverage"), QCoreApplication::translate("TelemetryDisplay", "audio_source_partial_coverage")},
		{QStringLiteral("audio_echo_fields_missing"), QCoreApplication::translate("TelemetryDisplay", "audio_echo_fields_missing")},
		{QStringLiteral("audio_echo_metrics_valid"), QCoreApplication::translate("TelemetryDisplay", "audio_echo_metrics_valid")},
		{QStringLiteral("audio_echo_metrics_partial"), QCoreApplication::translate("TelemetryDisplay", "audio_echo_metrics_partial")},
		{QStringLiteral("no_video_source_stats"), QCoreApplication::translate("TelemetryDisplay", "no_video_source_stats")},
		{QStringLiteral("video_source_fields_missing"), QCoreApplication::translate("TelemetryDisplay", "video_source_fields_missing")},
		{QStringLiteral("video_source_valid"), QCoreApplication::translate("TelemetryDisplay", "video_source_valid")},
		{QStringLiteral("video_source_partial_coverage"), QCoreApplication::translate("TelemetryDisplay", "video_source_partial_coverage")},
		{QStringLiteral("no_data_channel_stats"), QCoreApplication::translate("TelemetryDisplay", "no_data_channel_stats")},
		{QStringLiteral("data_channel_fields_missing"), QCoreApplication::translate("TelemetryDisplay", "data_channel_fields_missing")},
		{QStringLiteral("data_channel_baseline_warming_up"), QCoreApplication::translate("TelemetryDisplay", "data_channel_baseline_warming_up")},
		{QStringLiteral("data_channel_window_valid"), QCoreApplication::translate("TelemetryDisplay", "data_channel_window_valid")},
		{QStringLiteral("data_channel_partial_coverage"), QCoreApplication::translate("TelemetryDisplay", "data_channel_partial_coverage")},
		{QStringLiteral("no_remote_outbound_rtcp_stats"), QCoreApplication::translate("TelemetryDisplay", "no_remote_outbound_rtcp_stats")},
		{QStringLiteral("remote_outbound_rtcp_fields_missing"), QCoreApplication::translate("TelemetryDisplay", "remote_outbound_rtcp_fields_missing")},
		{QStringLiteral("remote_outbound_rtcp_baseline_warming_up"), QCoreApplication::translate("TelemetryDisplay", "remote_outbound_rtcp_baseline_warming_up")},
		{QStringLiteral("remote_outbound_rtcp_valid"), QCoreApplication::translate("TelemetryDisplay", "remote_outbound_rtcp_valid")},
		{QStringLiteral("remote_outbound_rtcp_partial_coverage"), QCoreApplication::translate("TelemetryDisplay", "remote_outbound_rtcp_partial_coverage")},
	};
	const auto found = translations.constFind(value);
	return found == translations.cend() ? value : *found;
}

QString LocalizeTelemetryFieldName(const QString &field) {
	static const auto lexicon = [] {
		QHash<QString, QString> result;
		// Translators preserve the stable key before '=' and localize only the
		// display fragment after it; every projected key retains its full display path.
		const auto add = [&result](const QString &serialized) {
			for (const auto &entry : serialized.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
				const auto separator = entry.indexOf(QLatin1Char('='));
				if (separator <= 0) continue;
				result.insert(entry.left(separator), entry.mid(separator + 1));
			}
		};
		add(QCoreApplication::translate("TelemetryFieldLexicon",
			"ab=A/B;active=Active;actual=Actual;admission=Admission;age=Age;algorithm=Algorithm;"
			"anomalies=Anomalies;anomaly=Anomaly;attached=Attached;attachments=Attachments;attempts=Attempts;"
			"audio=Audio;availability=Availability;available=Available;average=Average;backend=Backend;"
			"bandwidth=Bandwidth;binding=Binding;bindings=Bindings;bitrate=Bitrate;block=Block;bps=bps;"
			"buckets=Buckets;buffer=Buffer;build=Build;bytes=Bytes;callback=Callback;callbacks=Callbacks;"
			"camera=Camera;candidate=Candidate;capacity=Capacity;capture=Capture;chains=Chains;changes=Changes;"
			"channels=Channels;clean=Clean;clock=Clock;codec=Codec;codecs=Codecs;complete=Complete;"
			"completed=Completed;concealed=Concealed;concealment=Concealment;confirmed=Confirmed;connect=Connect;"
			"connectivity=Connectivity;continuity=Continuity;conversion=Conversion;convert=Convert;corrupt=Corrupt;"
			"cost=Cost;count=Count;counter=Counter;coverage=Coverage;cpu=CPU;crash=Crash;crashes=Crashes;"
			"current=Current;decode=Decode;decoded=Decoded;decoder=Decoder;definition=Definition;delay=Delay;"
			"delivered=Delivered;delta=Delta;denominator=Denominator;density=Density;depth=Depth;device=Device;"
			"draw=Draw;drop=Drop;dropped=Dropped;drops=Drops"));
		add(QCoreApplication::translate("TelemetryFieldLexicon",
			"dtls=DTLS;duplicate=Duplicate;duration=Duration;effective=Effective;efficiency=Efficiency;enabled=Enabled;"
			"encode=Encode;encoded=Encoded;encoder=Encoder;encodes=Encodes;episodes=Episodes;event=Event;events=Events;"
			"execution=Execution;exits=Exits;expectation=Expectation;expected=Expected;export=Export;failure=Failure;"
			"failures=Failures;fallback=Fallback;fallbacks=Fallbacks;fec=FEC;feedback=Feedback;final=Final;fir=FIR;"
			"first=First;flight=Flight;format=Format;fps=FPS;fraction=Fraction;frame=Frame;frames=Frames;freeze=Freeze;"
			"generation=Generation;gpu=GPU;growth=Growth;handle=Handle;height=Height;hidden=Hidden;high=High;"
			"history=History;hotplug=Hotplug;hour=Hour;implementations=Implementations;in=In;inbound=Inbound;"
			"incoming=Incoming;inflight=In flight;injection=Injection;injections=Injections;inputs=Inputs;"
			"inserted=Inserted;internal=Internal;interruption=Interruption;interruptions=Interruptions;interval=Interval;"
			"invalid=Invalid;jitter=Jitter;kind=Kind;lag=Lag;last=Last;late=Late;layers=Layers;ledger=Ledger;"
			"limitation=Limitation;local=Local;logical=Logical;longest=Longest;loss=Loss;lost=Lost;mapping=Mapping;"
			"max=Maximum;maximum=Maximum"));
		add(QCoreApplication::translate("TelemetryFieldLexicon",
			"measurement=Measurement;media=Media;memory=Memory;metric=Metric;mib=MiB;microphone=Microphone;"
			"minimized=Minimized;minimum=Minimum;minute=Minute;mismatch=Mismatch;missing=Missing;ms=ms;nack=NACK;"
			"native=Native;network=Network;no=No;non=Non;none=None;observed=Observed;of=Of;open=Open;"
			"operation=Operation;operations=Operations;order=Order;other=Other;out=Out;outbound=Outbound;"
			"outgoing=Outgoing;p=P;packet=Packet;packets=Packets;path=Path;pc=PC;pcm=PCM;peak=Peak;per=Per;"
			"percent=Percent;pipeline=Pipeline;pli=PLI;point=Point;policy=Policy;power=Power;present=Present;"
			"private=Private;probe=Probe;process=Process;processing=Processing;processor=Processor;product=Product;"
			"protocols=Protocols;publication=Publication;publications=Publications;publish=Publish;qt=Qt;quality=Quality;"
			"queue=Queue;rate=Rate;ratio=Ratio;reason=Reason;received=Received;reconnect=Reconnect;records=Records;"
			"recovered=Recovered;recovery=Recovery;rejected=Rejected;rejections=Rejections;relay=Relay;remote=Remote;"
			"removed=Removed;render=Render;replaced=Replaced;reports=Reports;request=Request;requested=Requested;"
			"requests=Requests;resets=Resets;resolution=Resolution;resource=Resource;retransmission=Retransmission;"
			"retransmit=Retransmit;retransmitted=Retransmitted;return=Return;revision=Revision;roles=Roles;room=Room;"
			"router=Router;rtcp=RTCP;rtp=RTP;rtt=RTT;runs=Runs;sample=Sample;sampler=Sampler;samples=Samples;"
			"schema=Schema;selected=Selected;send=Send;sends=Sends;sent=Sent;session=Session;sessions=Sessions;"
			"set=Set;signaling=Signaling;silent=Silent;skipped=Skipped;slots=Slots;snapshot=Snapshot;span=Span;"
			"stability=Stability;stable=Stable;stage=Stage;stale=Stale;stall=Stall;start=Start;started=Started;"
			"state=State;states=States;stats=Stats;stopped=Stopped"));
		add(QCoreApplication::translate("TelemetryFieldLexicon",
			"stops=Stops;storage=Storage;strand=Strand;streams=Streams;stretch=Stretch;submit=Submit;submits=Submits;"
			"submitted=Submitted;subscribe=Subscribe;subscription=Subscription;subscriptions=Subscriptions;"
			"successes=Successes;successful=Successful;summaries=Summaries;switch=Switch;switches=Switches;"
			"target=Target;tcp=TCP;telemetry=Telemetry;terminal=Terminal;terminals=Terminals;termination=Termination;"
			"terminations=Terminations;thread=Thread;time=Time;timeouts=Timeouts;to=To;total=Total;track=Track;"
			"traffic=Traffic;transport=Transport;transports=Transports;trend=Trend;types=Types;ui=UI;"
			"unavailable=Unavailable;uncertainty=Uncertainty;unexpected=Unexpected;unique=Unique;unknown=Unknown;"
			"upload=Upload;us=us;usable=Usable;valid=Valid;version=Version;video=Video;wait=Wait;water=Water;"
			"width=Width;window=Window;working=Working;write=Write"));
		add(QCoreApplication::translate("TelemetryFieldLexicon",
			"channel=Channel;data=Data;db=dB;echo=Echo;enhancement=Enhancement;labels=Labels;"
			"level=Level;message=Message;messages=Messages;rx=RX;source=Source;tx=TX;vs=vs"));
		return result;
	}();
	static const QRegularExpression tokenPattern(QStringLiteral(
		"[A-Z]+(?=[A-Z][a-z]|[0-9]|$)|[A-Z]?[a-z]+|[0-9]+"));
	QStringList words;
	const auto localized = lexicon.value(QStringLiteral("active")) !=
		QStringLiteral("Active");
	auto matches = tokenPattern.globalMatch(field);
	while (matches.hasNext()) {
		const auto token = matches.next().captured();
		if (token.front().isDigit()) {
			words.push_back(token);
			continue;
		}
		const auto key = token.toCaseFolded();
		const auto found = lexicon.constFind(key);
		if (found == lexicon.cend()) {
			words.push_back(QCoreApplication::translate(
				"TelemetryFieldLexicon", "Other"));
			continue;
		}
		words.push_back(*found);
	}
	if (words.isEmpty()) {
		return QCoreApplication::translate("TelemetryFieldLexicon", "Other");
	}
	if (localized) return words.join(QString());
	auto result = words.join(QLatin1Char(' '));
	result[0] = result[0].toUpper();
	return result;
}

QDialog *OpenPostMeetingTelemetryDialog(QWidget *parent) {
	const auto store = livekit::telemetry::InstalledTelemetryHistoryStore();
	auto *dialog = new QDialog(parent);
	dialog->setObjectName(QStringLiteral("telemetryPostMeetingDialog"));
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	AppTheme::configureModelessWindow(*dialog);
	dialog->setWindowTitle(QCoreApplication::translate(
		"MeetingUI", "Telemetry reports on this device"));
	dialog->resize(760, 560);
	dialog->setMinimumSize(620, 440);
	AppTheme::setTone(*dialog, AppTheme::Tone::Light);
	AppTheme::setStyleVariant(*dialog, "telemetry-panel");
	auto *layout = new QVBoxLayout(dialog);
	layout->setContentsMargins(18, 18, 18, 18);
	layout->setSpacing(10);

	const auto records = store
		? store->CurrentRecords()
		: std::vector<livekit::telemetry::SafeTelemetryRecordPtr>{};
	auto *summaryModel = new TelemetryTableModel(dialog);
	summaryModel->setHeaders({
		QCoreApplication::translate("MeetingUI", "Latest session"),
		QCoreApplication::translate("MeetingUI", "Value")});
	auto *summary = CreateTelemetryTableView(dialog);
	summary->setObjectName(QStringLiteral("telemetryPostSummary"));
	summary->setModel(summaryModel);
    summary->setShowGrid(false);
    summary->verticalHeader()->setDefaultSectionSize(34);
	summary->setItemDelegate(new TelemetryTableItemDelegate(summary));
	summary->setMouseTracking(true);
	summary->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
	summary->horizontalHeader()->setStretchLastSection(true);
	summary->verticalHeader()->setVisible(false);
	summary->setEditTriggers(QAbstractItemView::NoEditTriggers);
	summary->setSelectionBehavior(QAbstractItemView::SelectRows);
	summary->setAlternatingRowColors(true);
	const auto addSummary = [summaryModel](const QString &name, const QString &value) {
		summaryModel->appendRow({name, value}, {name, value});
	};
	if (!records.empty() && records.back()) {
		const auto &record = *records.back();
		const auto &snapshot = record.snapshot;
		addSummary(QCoreApplication::translate("MeetingUI", "Observed at"),
			QDateTime::fromMSecsSinceEpoch(record.captured_utc_ms).toString(Qt::ISODate));
		addSummary(QCoreApplication::translate("MeetingUI", "Completion"),
			LocalizeTelemetryDisplayText(record.complete
				? QStringLiteral("COMPLETE") : QStringLiteral("IN_PROGRESS")));
		addSummary(QCoreApplication::translate("MeetingUI", "Availability / coverage"),
			QStringLiteral("%1 / %2%").arg(
				LocalizeTelemetryDisplayText(QString::fromLatin1(
					livekit::telemetry::AvailabilityName(snapshot.availability))))
				.arg(snapshot.coverage * 100.0, 0, 'f', 1));
		addSummary(QCoreApplication::translate("MeetingUI", "First decoded / visible video"),
			QStringLiteral("%1 ms / %2 ms").arg(
				snapshot.last_subscribe_to_first_decoded_ms)
				.arg(snapshot.last_subscribe_to_first_render_ms));
		addSummary(QCoreApplication::translate("MeetingUI", "Session / usable duration"),
			QStringLiteral("%1 ms / %2 ms").arg(snapshot.session_duration_ms)
				.arg(snapshot.usable_duration_ms));
		addSummary(QCoreApplication::translate("MeetingUI", "Local publish media"),
			QStringLiteral("%1 / no-media %2").arg(
				LocalizeTelemetryDisplayText(QString::fromLatin1(
					livekit::telemetry::AvailabilityName(
						snapshot.local_publish_media_availability))))
				.arg(snapshot.local_publish_no_media));
		addSummary(QCoreApplication::translate("MeetingUI", "Visible stalls"),
			QStringLiteral("%1 / %2 ms / %3").arg(snapshot.render_stall_count)
				.arg(snapshot.render_stall_duration_ms)
				.arg(QString::fromStdString(snapshot.render_stall_algorithm)));
		addSummary(QCoreApplication::translate(
			"MeetingUI", "Video policy requested / selected / actual / bound"),
			QStringLiteral("%1 / %2 / %3 / %4")
				.arg(snapshot.video_policy_requested)
				.arg(snapshot.video_policy_selected)
				.arg(snapshot.video_policy_actual)
				.arg(snapshot.video_policy_bound));
		addSummary(QCoreApplication::translate("MeetingUI", "Operations terminal / inflight"),
			QStringLiteral("%1 / %2").arg(snapshot.operations_terminal)
				.arg(snapshot.operations_inflight));
	} else {
		addSummary(QCoreApplication::translate("MeetingUI", "Latest session"),
			QCoreApplication::translate("MeetingUI", "No local session summary"));
	}
	summary->setMaximumHeight(260);
	layout->addWidget(summary);

	const auto status = store ? store->Status() : nullptr;
	auto *state = new QLabel(status
		? QCoreApplication::translate(
			"MeetingUI", "%1 / %2 / MET-06 drops=%3, write failures=%4").arg(
			LocalizeTelemetryDisplayText(QString::fromLatin1(
				livekit::telemetry::AvailabilityName(status->availability))),
			LocalizeTelemetryDisplayText(QString::fromStdString(status->reason)),
			QString::number(status->queue_drops),
			QString::number(status->write_failures))
		: QStringLiteral("%1 / %2").arg(
			LocalizeTelemetryDisplayText(QStringLiteral("UNSUPPORTED")),
			LocalizeTelemetryDisplayText(QStringLiteral("history_store_not_installed"))), dialog);
	state->setObjectName(QStringLiteral("telemetryPostStatus"));
	state->setWordWrap(true);
	layout->addWidget(state);
	auto *historyEnabled = new QCheckBox(
		QCoreApplication::translate("MeetingUI", "Keep local telemetry history"), dialog);
	historyEnabled->setObjectName(QStringLiteral("telemetryHistoryEnabled"));
	historyEnabled->setChecked(status && status->history_enabled);
	historyEnabled->setEnabled(store != nullptr);
	layout->addWidget(historyEnabled);

	auto *reports = new QListView(dialog);
	reports->setObjectName(QStringLiteral("telemetryReports"));
	reports->viewport()->setAutoFillBackground(false);
	Style::setSurfaceRole(*reports->viewport(), Style::SurfaceRole::ContentTransparent);
	auto *reportsModel = new TelemetryReportListModel(reports);
	if (status) {
		std::vector<TelemetryReportEntry> entries;
		entries.reserve(status->reports.size());
		for (const auto &entry : status->reports) {
			entries.push_back({
				QCoreApplication::translate("MeetingUI", "%1  %2 KiB  records=%3").arg(
					QDateTime::fromMSecsSinceEpoch(entry.created_utc_ms).toString(Qt::ISODate),
					QString::number(entry.size_bytes / 1024),
					QString::number(entry.record_count)),
				QString::fromStdString(entry.record_id),
				entry.created_utc_ms,
				static_cast<qint64>(entry.size_bytes),
			});
		}
		reportsModel->setEntries(std::move(entries));
	}
	reports->setModel(reportsModel);
	reports->setItemDelegate(new TelemetryReportItemDelegate(reports));
	reports->setMouseTracking(true);
	reports->setUniformItemSizes(true);
	reports->setSelectionMode(QAbstractItemView::SingleSelection);
	layout->addWidget(reports, 1);

	auto *commands = new QHBoxLayout();
	auto *exportButton = new QPushButton(
		dialog->style()->standardIcon(QStyle::SP_DialogSaveButton),
		QCoreApplication::translate("MeetingUI", "Export latest"), dialog);
	exportButton->setObjectName(QStringLiteral("telemetryExport"));
	Style::setControlRole(*exportButton, Style::ControlRole::Secondary);
	exportButton->setEnabled(reportsModel->rowCount() != 0);
	auto *clearButton = new QPushButton(
		dialog->style()->standardIcon(QStyle::SP_TrashIcon),
		QCoreApplication::translate("MeetingUI", "Clear selected"), dialog);
	clearButton->setObjectName(QStringLiteral("telemetryClearSelected"));
	Style::setControlRole(*clearButton, Style::ControlRole::Secondary);
	clearButton->setEnabled(false);
	commands->addWidget(exportButton);
	commands->addWidget(clearButton);
	commands->addStretch();
	layout->addLayout(commands);
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
	buttons->setObjectName(QStringLiteral("telemetryPostButtons"));
	buttons->button(QDialogButtonBox::Close)->setIcon(QIcon());
	buttons->button(QDialogButtonBox::Close)->setObjectName(QStringLiteral("telemetryPostClose"));
	layout->addWidget(buttons);

	QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
	QObject::connect(reports->selectionModel(), &QItemSelectionModel::currentChanged, clearButton,
		[clearButton](const QModelIndex &current, const QModelIndex &) {
			clearButton->setEnabled(current.isValid());
		});
	BindTelemetryHistorySwitch(historyEnabled, state, store, [reportsModel, clearButton, exportButton] {
		reportsModel->setEntries({});
		clearButton->setEnabled(false);
		exportButton->setEnabled(false);
	});
	QObject::connect(clearButton, &QPushButton::clicked, dialog,
		[store, reports, reportsModel, clearButton, exportButton] {
			const auto current = reports->currentIndex();
			if (!store || !current.isValid()) return;
			const auto idStr = current.data(TelemetryReportListModel::RecordIdRole).toString();
			if (idStr.isEmpty()) return;
			const auto id = idStr.toStdString();
			clearButton->setEnabled(false);
			const QPointer<QListView> guard(reports);
			const QPointer<QPushButton> clearGuard(clearButton);
			const QPointer<QPushButton> exportGuard(exportButton);
			const auto dispatcher = OpenMeeting::detail::QtDispatchEndpoint::Create();
			store->ClearReport(id, [dispatcher, guard, reportsModel, clearGuard, exportGuard, idStr](bool removed, std::string) {
				if (dispatcher) dispatcher->Post([guard, reportsModel, clearGuard, exportGuard, idStr, removed] {
					if (!guard) return;
					if (!removed) {
						if (clearGuard) clearGuard->setEnabled(guard->currentIndex().isValid());
						return;
					}
					const int oldRow = reportsModel->rowOfRecordId(idStr);
					if (oldRow >= 0) {
						reportsModel->removeRowAt(oldRow);
						const int remaining = reportsModel->rowCount();
						if (remaining > 0) {
							const int nextRow = std::min(oldRow, remaining - 1);
							const QModelIndex nextIdx = reportsModel->index(nextRow, 0);
							if (auto *sm = guard->selectionModel()) {
								sm->setCurrentIndex(nextIdx, QItemSelectionModel::ClearAndSelect);
							} else {
								guard->setCurrentIndex(nextIdx);
							}
						}
					}
					if (clearGuard) clearGuard->setEnabled(guard->currentIndex().isValid());
					if (exportGuard) exportGuard->setEnabled(reportsModel->rowCount() != 0);
				});
			});
		});
	QObject::connect(exportButton, &QPushButton::clicked, dialog, [store, dialog, reportsModel] {
		if (!store) return;
		const auto *entry = reportsModel->entryAt(0);
		if (!entry) return;
		ShowTelemetryExport(dialog, store, entry->recordId.toStdString());
	});
	AppTheme::makeDialogAdaptive(*dialog, QSize(760, 560));
	dialog->show();
	dialog->raise();
	dialog->activateWindow();
	return dialog;
}

} // namespace MeetingUI
