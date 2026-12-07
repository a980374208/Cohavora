// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/call_types.h"

#include <QtCore/QElapsedTimer>
#include <QtWidgets/QDialog>

class QLabel;
class QPushButton;
class QTimer;

namespace MeetingUI {

class OutgoingCallOverlay final : public QDialog {
    Q_OBJECT
public:
    explicit OutgoingCallOverlay(QWidget *parent = nullptr);

    void presentOutgoing(const OpenMeeting::CallSession &session, const QString &calleeDisplayName, int remainingSeconds);
    void updateCountdown(int remainingSeconds);
    void dismiss();

signals:
    void cancelClicked();

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    QLabel *_avatarLabel = nullptr;
    QLabel *_nameLabel = nullptr;
    QLabel *_statusLabel = nullptr;
    QPushButton *_cancelBtn = nullptr;
    QTimer *_pulseTimer = nullptr;
    QElapsedTimer _pulseClock;
    void stopPulse();
    QRect pulseDirtyRect() const;
};

} // namespace MeetingUI
