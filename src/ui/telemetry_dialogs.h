// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QStringList>
#include <cstdint>
#include <string>
#include <memory>
#include <vector>
#include <QtCore/QVariant>

#include <functional>
class QCheckBox;
class QLabel;
class QDialog;
class QTableView;
class QString;
class QWidget;

namespace livekit::telemetry { class TelemetryHistoryStore; }

namespace MeetingUI {

void BindTelemetryHistorySwitch(QCheckBox *box, QLabel *statusLabel,
    const std::shared_ptr<livekit::telemetry::TelemetryHistoryStore> &store,
    std::function<void()> cleared);

QString LocalizeTelemetryDisplayText(const QString &value);
QString LocalizeTelemetryFieldName(const QString &field);
std::vector<QStringList> PipelineLatencyTableRows(const QVariantMap &projection);
QTableView *CreateTelemetryTableView(QWidget *parent);
QTableView *MakePipelineLatencyTable(QWidget *parent);
void ShowPipelineLatency(QTableView *table, const QVariantMap &projection);
QDialog *OpenTelemetryDetailsDialog(
	QWidget *parent,
	const QVariantMap &snapshot,
	const QString &frameTraceJson = {},
	const QString &activeSessionId = {});
void ShowTelemetryExport(QWidget *parent, std::shared_ptr<livekit::telemetry::TelemetryHistoryStore> store,
                         std::string record_id,
                         std::int64_t first_utc_ms = 0, std::int64_t last_utc_ms = 0,
                         std::string frame_trace_snapshot_json = {});
QDialog *OpenPostMeetingTelemetryDialog(QWidget *parent);

} // namespace MeetingUI
