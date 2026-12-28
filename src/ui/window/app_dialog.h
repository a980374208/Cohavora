// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/ui/style/design_tokens.h"
#include "src/ui/window/app_surface_host.h"
#include <QtCore/QPointer>
#include <QtWidgets/QDialog>
#include <functional>
#include <memory>

class QAbstractButton;
class QBoxLayout;
class QEvent;
class QHBoxLayout;
class QLabel;
class QPaintEvent;
class QPushButton;
class QVBoxLayout;
class QWidget;

namespace MeetingUI::Window {

struct AppDialogOptions {
  QSize preferredSize{540, 440};
  int cornerRadius = 12;
  bool resizable = true;
  bool showMinimizeButton = false;
  bool showMaximizeButton = false;
  bool showCloseButton = true;
  bool useBuiltInTitleBar = true;
  bool adaptiveScroll = false;
  bool enableEffectBackdrop = true;
  Cohavora::Effects::Scene effectScene = Cohavora::Effects::Scene::FullWindow;
  SurfaceCoverage coverage = SurfaceCoverage::FullWindow;
};

class AppDialog : public QDialog {
  Q_OBJECT
public:
  explicit AppDialog(QWidget *parent = nullptr, AppDialogOptions options = {});
  ~AppDialog() override;

  QVBoxLayout *contentLayout() const { return contentLayout_; }
  QWidget *contentWidget() const { return contentContainer_; }
  QWidget *titleBarWidget() const { return titleBar_; }
  AppSurfaceHost *surfaceHost() const { return surfaceHost_; }

  void setDialogTitle(const QString &title);
  void setCaptionHitTestOverride(std::function<bool(QPoint)> hitTest);
  QPushButton *addActionButton(const QString &text,
                               Style::ControlRole role = Style::ControlRole::Secondary,
                               bool isDefault = false);
  void setFooterVisible(bool visible);

protected:
  virtual void retranslateUi();
  void changeEvent(QEvent *event) override;
  void keyPressEvent(QKeyEvent *event) override;
  void paintEvent(QPaintEvent *event) override;
  void showEvent(QShowEvent *event) override;
  void hideEvent(QHideEvent *event) override;

private:
  void syncTitleBarText();
  void restorePreviousFocus();

  AppDialogOptions options_;
  AppSurfaceHost *surfaceHost_ = nullptr;
  QWidget *titleBar_ = nullptr;
  QLabel *titleLabel_ = nullptr;
  QPushButton *minButton_ = nullptr;
  QPushButton *maxButton_ = nullptr;
  QPushButton *closeButton_ = nullptr;
  QWidget *contentContainer_ = nullptr;
  QVBoxLayout *contentLayout_ = nullptr;
  QWidget *footerBar_ = nullptr;
  QHBoxLayout *footerLayout_ = nullptr;
  QPointer<QWidget> previousFocus_;
  std::function<bool(QPoint)> captionHitTestOverride_;
};

} // namespace MeetingUI::Window
