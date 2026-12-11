// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "telemetry_panel_model.h"
class QDialog;
class QWidget;
namespace livekit { class Room; }
namespace MeetingUI {
void CloseLiveTelemetryDialog(QDialog *dialog);
QDialog *OpenLiveTelemetryDialog(QWidget *parent,SessionKey key,
    std::weak_ptr<livekit::telemetry::TelemetryHistoryStore> store,
    std::weak_ptr<livekit::Room> room = {});
}
