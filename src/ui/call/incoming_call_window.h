// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/call_types.h"

#include <QtCore/QElapsedTimer>
#include <QtWidgets/QWidget>

class QLabel;
class QPushButton;
class QTimer;
class QVBoxLayout;
class QVariantAnimation;

namespace MeetingUI {

// Global incoming call floating notification card.
// On Windows & X11 docks cleanly at the bottom-right corner without stealing keyboard focus.
// On Wayland gracefully degrades to a standard top-level dialog + taskbar alert.
class IncomingCallWindow final : public QWidget {
    Q_OBJECT
public:
    explicit IncomingCallWindow(QWidget *parent = nullptr);

    void presentCall(const OpenMeeting::CallSession &session, int remainingSeconds);
    void updateCountdown(int remainingSeconds);
    void dismiss();

signals:
    void acceptClicked();
    void rejectClicked();

protected:
    void paintEvent(QPaintEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void positionAtScreenCorner();
    void applyThemeStyles();

    OpenMeeting::CallSession _session;
    QLabel *_avatarLabel = nullptr;
    QTimer *_pulseTimer = nullptr;
    QVariantAnimation *_slideAnim = nullptr;
    QVariantAnimation *_waylandRevealAnim = nullptr;
    QWidget *_waylandVeil = nullptr;
    QVBoxLayout *_rootLayout = nullptr;
    QElapsedTimer _pulseClock;
    void startEntranceAndPulse();
    void stopAnimations();
    QRect pulseDirtyRect() const;
    QLabel *_callerLabel = nullptr;
    QLabel *_subtitleLabel = nullptr;
    QLabel *_countdownLabel = nullptr;
    QPushButton *_acceptBtn = nullptr;
    QPushButton *_rejectBtn = nullptr;
};

} // namespace MeetingUI
