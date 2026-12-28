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

namespace MeetingUI {

class FloatingLiveCaptionWindow final : public QWidget {
    Q_OBJECT
public:
    explicit FloatingLiveCaptionWindow(QWidget *parent = nullptr);
    ~FloatingLiveCaptionWindow() override;

    void setCaption(const QString &primary, const QString &secondary = {});
    void clearCaption();
    void setTargetScreen(QScreen *screen);
    void setExcludeFromCapture(bool exclude);

signals:
    void hideRequested();

protected:
    void showEvent(QShowEvent *event) override;
    void changeEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void refreshUiText();
    void repositionOnScreen();

    QFrame *_surface = nullptr;
    QLabel *_textLabel = nullptr;
    QToolButton *_closeButton = nullptr;
    QPointer<QScreen> _targetScreen;

    QString _primary;
    QString _secondary;
    bool _excludeFromCapture = true;
    bool _customPosition = false;
    bool _dragging = false;
    QPoint _dragStartGlobal;
    QPoint _dragStartPos;
};

} // namespace MeetingUI
