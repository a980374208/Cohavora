// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "src/visual_effects/effect.h"
#include <QtCore/QString>

namespace MeetingUI::AppTheme {
using VisualMode = Cohavora::Effects::Mode;
// VisualMode value 2 is reserved (former Moonlight removed); Orbit remains 5.
VisualMode visualMode();
void setVisualMode(VisualMode mode);
VisualMode visualModeFromId(const QString &id);
QString visualModeId(VisualMode mode);
} // namespace MeetingUI::AppTheme
