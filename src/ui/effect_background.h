// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "src/visual_effects/effect.h"
#include "src/visual_effects/theme_package.h"
#include <QtCore/QRect>
#include <functional>
#include <memory>

class QWidget;
class QBoxLayout;
namespace MeetingUI {
inline constexpr int kLoginFrameRadius = 16;
using EffectScene = Cohavora::Effects::Scene;
using EffectState = Cohavora::Effects::State;

enum class EffectCoverage {
  Header = 0,
  Panel = 1,
  FullWindow = 2,
  FullSidebar = 3,
  RoomPerimeter = 4,
};

// Decoration only. The optional boundary marks the start of interactive form
// content.
QWidget *installEffect(QWidget *host, EffectScene scene,
                       QWidget *boundary = nullptr);
// Inserts the flexible space between the title and its actions. The moon
// stays within that space even after translation or a narrow resize.
QWidget *installHeaderEffect(QWidget *host, QBoxLayout *titleRow);
void setEffectState(QWidget *host, EffectState state);

QWidget *installSurfaceEffect(QWidget *host, EffectScene scene,
                              EffectCoverage coverage,
                              QWidget *boundary = nullptr);
void setEffectScene(QWidget *host, EffectScene scene);
void setEffectCoverage(QWidget *host, EffectCoverage coverage);
void setEffectBoundary(QWidget *host, QWidget *boundary);
void setEffectCorners(QWidget *host,
                      const Cohavora::Effects::CornerRadii &radii);
Cohavora::Effects::CornerRadii effectCorners(const QWidget *host);
void setEffectOrigin(QWidget *host,
                     const Cohavora::Effects::SurfaceOrigin &origin);
void setEffectPackage(QWidget *host,
                      std::shared_ptr<const Cohavora::Effects::ThemePackage> pkg);
void setEffectMediaFrozen(QWidget *host, bool frozen);
void setEffectManualGeometry(QWidget *host, const QRect &rect);
void setEffectInset(QWidget *host, int inset);
void setEffectPointerReactionScale(QWidget *host, float scale);
float effectPointerReactionScale(const QWidget *host);
void adjustEffectGlobalMediaStreamLoad(int deltaActiveStreams);
int effectGlobalMediaStreamLoad();
bool isEffectFirstFrameSettled(const QWidget *host);
void observeEffectFirstFrame(QWidget *host, QObject *context,
                             std::function<void()> callback);
} // namespace MeetingUI
