// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QPointer>
#include <QtCore/QPoint>
#include <QtWidgets/QWidget>

class QFrame;
class QLabel;
class QScreen;
class QToolButton;
class QVBoxLayout;

namespace MeetingUI {

class FloatingToolPanelWindow final : public QWidget {
    Q_OBJECT
public:
    explicit FloatingToolPanelWindow(QWidget *parent = nullptr);
    ~FloatingToolPanelWindow() override;

    void setHostedWidget(QWidget *widget, const QString &title, QWidget *restoreParent);
    QWidget *takeHostedWidget();
    QWidget *hostedWidget() const { return _hostedWidget; }

    void setExcludeFromCapture(bool exclude);
    void positionNear(const QRect &anchorRect, QScreen *screen);

signals:
    void closeRequested();
    void restoreMainWindowRequested();

protected:
    void showEvent(QShowEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    void refreshTheme();

    QFrame *_surface = nullptr;
    QWidget *_header = nullptr;
    QLabel *_titleLabel = nullptr;
    QToolButton *_restoreButton = nullptr;
    QToolButton *_closeButton = nullptr;
    QVBoxLayout *_bodyLayout = nullptr;

    QPointer<QWidget> _hostedWidget;
    QPointer<QWidget> _restoreParent;
    bool _excludeFromCapture = true;
    bool _hasPlacedOnce = false;
    bool _dragging = false;
    QPoint _dragStartGlobal;
    QPoint _dragStartPos;
};

} // namespace MeetingUI
