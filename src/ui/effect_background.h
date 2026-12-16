// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "src/visual_effects/effect.h"
class QWidget;
class QBoxLayout;
namespace MeetingUI {
inline constexpr int kLoginFrameRadius = 16;
using EffectScene = Cohavora::Effects::Scene;
using EffectState = Cohavora::Effects::State;
// Decoration only. The optional boundary marks the start of interactive form
// content.
QWidget *installEffect(QWidget *host, EffectScene scene,
                   QWidget *boundary = nullptr);
// Inserts the flexible space between the title and its actions. The moon
// stays within that space even after translation or a narrow resize.
QWidget *installHeaderEffect(QWidget *host, QBoxLayout *titleRow);
void setEffectState(QWidget *host, EffectState state);
} // namespace MeetingUI
