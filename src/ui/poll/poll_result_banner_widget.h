// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/ui/poll/meeting_poll_model.h"

#include <QtCore/QString>
#include <QtWidgets/QWidget>

class QFrame;
class QLabel;
class QPushButton;
class QTimer;
class QToolButton;

namespace MeetingUI {

// Non-blocking stage top dark-glass banner for published poll results.
// W3B-DT registers this widget via VideoCanvas::addRemoteInputExclusionWidget()
// so remote control clicks never pass through onto the video target.
class PollResultBannerWidget final : public QWidget {
    Q_OBJECT
public:
    explicit PollResultBannerWidget(QWidget *parent = nullptr);
    ~PollResultBannerWidget() override = default;

    void showPublishedPoll(const PollCardData &poll, int autoHideMs = 12000);
    void clearBanner();
    void repositionInStage(QWidget *stage, int topOffsetPx = 16);
    void repositionInColumn(int columnX, int columnWidth, int topOffsetPx = 8);

    [[nodiscard]] QString currentPollId() const noexcept { return _pollId; }

signals:
    void viewPollRequested(const QString &pollId);
    void dismissed(const QString &pollId);
    void visibilityStateChanged(bool visible);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void buildUi();
    void applyThemeVisuals();
    void retranslateUi();

    QString _pollId;
    QFrame *_surface = nullptr;
    QLabel *_titleLabel = nullptr;
    QLabel *_summaryLabel = nullptr;
    QPushButton *_viewBtn = nullptr;
    QToolButton *_closeBtn = nullptr;
    QTimer *_autoHideTimer = nullptr;
};

} // namespace MeetingUI
