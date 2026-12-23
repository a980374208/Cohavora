// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/visual_effects/effect.h"
#include "src/visual_effects/theme_package.h"
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QRect>
#include <functional>
#include <memory>

class QTimer;
class QWidget;

namespace MeetingUI::Window {

enum class SurfaceCoverage {
  Header = 0,
  Panel = 1,
  FullWindow = 2,
  FullSidebar = 3,
  RoomPerimeter = 4,
};

class AppSurfaceHost final : public QObject {
  Q_OBJECT
public:
  explicit AppSurfaceHost(QWidget *hostWidget,
                          Cohavora::Effects::Scene scene = Cohavora::Effects::Scene::FullWindow,
                          SurfaceCoverage coverage = SurfaceCoverage::FullWindow,
                          QObject *parent = nullptr);
  ~AppSurfaceHost() override;

  QWidget *effectLayer() const { return layer_.data(); }
  QWidget *hostWidget() const { return host_.data(); }
  SurfaceCoverage coverage() const { return coverage_; }

  static void setGlobalHighLoadMeetingActive(bool active);

  void setScene(Cohavora::Effects::Scene scene);
  void setCoverage(SurfaceCoverage coverage);
  void setBoundaryWidget(QWidget *boundary);
  void setCornerRadii(const Cohavora::Effects::CornerRadii &radii);
  void setOriginInWindow(const QPoint &origin, const QSize &totalWindowSize);
  void setManualGeometry(const QRect &rect);
  void setEffectState(Cohavora::Effects::State state);
  void setPointerReactionScale(float scale);
  float pointerReactionScale() const { return pointerReactionScale_; }
  void setMediaLoadFrozen(bool frozen);
  bool isMediaLoadFrozen() const { return mediaLoadFrozen_; }
  void setCustomPackage(std::shared_ptr<const Cohavora::Effects::ThemePackage> pkg);
  void setFollowGlobalTheme(bool follow);
  bool followsGlobalTheme() const { return followGlobalTheme_; }
  void setDropEnabled(bool enabled);

  void syncLayout();
  void retire();
  bool isFirstFrameSettled() const;
  void observeFirstFrameSettled(QObject *context, std::function<void()> callback);

signals:
  void themePackageDropped(const QString &filePath);

protected:
  bool eventFilter(QObject *watched, QEvent *event) override;

private:
  void ensureLayer();
  void applyCornerAndInset();
  void syncEffectiveMediaFrozen();
  void evaluateIdleAutoFreeze();

  QPointer<QWidget> host_;
  QPointer<QWidget> boundary_;
  QPointer<QWidget> layer_;
  QTimer *idleFreezeTimer_ = nullptr;
  Cohavora::Effects::Scene scene_;
  SurfaceCoverage coverage_;
  Cohavora::Effects::State state_ = Cohavora::Effects::State::Idle;
  Cohavora::Effects::CornerRadii explicitRadii_{};
  bool hasExplicitRadii_ = false;
  QRect manualRect_;
  bool mediaLoadFrozen_ = false;
  float pointerReactionScale_ = 1.0f;
  bool idleAutoFrozen_ = false;
  bool dropEnabled_ = false;
  bool followGlobalTheme_ = true;
  std::shared_ptr<const Cohavora::Effects::ThemePackage> customPackage_;
};

} // namespace MeetingUI::Window
