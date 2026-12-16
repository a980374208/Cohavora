// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "telemetry_panel_model.h"
#include <functional>
namespace livekit { class Room; enum class TrackSource; }
class QDialog;
class QWidget;
namespace MeetingUI {
QString PipelineStreamLabel(bool local, const QString &user, livekit::TrackSource source);
void CloseLiveTelemetryDialog(QDialog *dialog);
QDialog *OpenLiveTelemetryDialog(QWidget *parent,SessionKey key,
    std::weak_ptr<livekit::telemetry::TelemetryHistoryStore> store,
    std::function<void()> openSettings = {}, std::weak_ptr<livekit::Room> room = {});
}
