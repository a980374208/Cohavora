// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <memory>
#include <vector>
#include <QtCore/QVariant>

class QDialog;
class QString;
class QWidget;

namespace livekit::telemetry { class TelemetryHistoryStore; }

namespace MeetingUI {

QString LocalizeTelemetryDisplayText(const QString &value);
QString LocalizeTelemetryFieldName(const QString &field);
std::vector<std::array<QString, 4>> PipelineLatencyTableRows(const QVariantList& pipeline);
QDialog *OpenTelemetryDetailsDialog(
	QWidget *parent,
	const QVariantMap &snapshot);
void ShowTelemetryExport(QWidget *parent, std::shared_ptr<livekit::telemetry::TelemetryHistoryStore> store,
                         std::string record_id,
                         std::int64_t first_utc_ms = 0, std::int64_t last_utc_ms = 0);
QDialog *OpenPostMeetingTelemetryDialog(QWidget *parent);

} // namespace MeetingUI
