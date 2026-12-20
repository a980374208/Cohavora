// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/session_manager.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QPointer>
#include <QtCore/QRect>
#include <QtWidgets/QWidget>

class QFrame;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QScreen;
class QTimer;
class QToolButton;

namespace MeetingUI {

class ScreenShareToolbarWindow final : public QWidget {
    Q_OBJECT
public:
    explicit ScreenShareToolbarWindow(QWidget *parent = nullptr);
    ~ScreenShareToolbarWindow() override;

    void setTargetScreen(QScreen *screen);
    void setExcludeFromCapture(bool exclude);
    void setAutoCollapseEnabled(bool enabled);
    void setPaused(bool paused);
    void setSwitchingSource(bool switching);
    void setAudioState(bool muted, bool available = true);
    void setVideoState(bool enabled, bool available = true);
    void setEncrypted(bool encrypted);
    void setAnnotationAvailable(bool available);
    void setAnnotationActive(bool active);
    void setRemoteControlActive(bool active, const QString &status = {});
    void setParticipantCount(int count);
    void setRaisedHandCount(int count);
    void setChatUnreadCount(int count);
    void setActiveSidebar(int sidebarId); // 0=None, 1=Participants, 2=Chat, 3=Copilot
    void setSystemAudioState(bool available, bool active, bool muted, const QString &outputName);
    void setFloatingVideoVisible(bool visible);
    void setFloatingVideoMode(OpenMeeting::ScreenShareFloatingVideoMode mode);
    void resetElapsedTimer();

    bool isPaused() const { return _paused; }
    bool isCollapsed() const { return _collapsed; }
    bool isPinned() const { return _pinned; }
    QRect occupiedScreenGeometry() const;

    void expandNow();
    void collapseNow();

signals:
    void audioToggleRequested();
    void audioDeviceMenuRequested(const QPoint &globalPos);
    void speakerDeviceMenuRequested(const QPoint &globalPos);
    void videoToggleRequested();
    void videoDeviceMenuRequested(const QPoint &globalPos);
    void pauseToggled(bool paused);
    void switchShareRequested();
    void annotateToggled(bool active);
    void participantsRequested();
    void chatRequested();
    void copilotRequested();
    void systemAudioRequested();
    void shareQualityRequested();
    void stopRemoteControlRequested();
    void floatingVideoModeSelected(OpenMeeting::ScreenShareFloatingVideoMode mode);
    void floatingVideoShowToggled(bool show);
    void restoreMainWindowRequested();
    void openShareSettingsRequested();
    void stopShareRequested();
    void geometryChanged(const QRect &frameRect);

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void moveEvent(QMoveEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    void enterEvent(QEnterEvent *event) override;
#else
    void enterEvent(QEvent *event) override;
#endif
    void leaveEvent(QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void buildUi();
    void refreshTheme();
    void refreshStatusUi();
    void refreshElapsedTime();
    void refreshControlsUi();
    void showMoreMenu();
    void scheduleIdleCollapse();
    void cancelIdleCollapse();
    void updatePositionForScreen(bool forceRecenter);
    void setCollapsedState(bool collapsed);
    void repolishCapsule();

    QFrame *_capsule = nullptr;
    QHBoxLayout *_capsuleLayout = nullptr;
    QFrame *_statusPill = nullptr;
    QLabel *_statusDot = nullptr;
    QLabel *_encryptIcon = nullptr;
    QLabel *_statusLabel = nullptr;
    QLabel *_elapsedLabel = nullptr;

    QWidget *_expandedControls = nullptr;
    QToolButton *_audioButton = nullptr;
    QToolButton *_audioChevron = nullptr;
    QToolButton *_videoButton = nullptr;
    QToolButton *_videoChevron = nullptr;
    QToolButton *_pauseButton = nullptr;
    QToolButton *_switchButton = nullptr;
    QToolButton *_annotateButton = nullptr;
    QToolButton *_participantsButton = nullptr;
    QToolButton *_chatButton = nullptr;
    QToolButton *_moreButton = nullptr;
    QToolButton *_pinButton = nullptr;
    QPushButton *_stopButton = nullptr;
    QLabel *_collapsedChevron = nullptr;

    QPointer<QScreen> _targetScreen;
    QTimer *_elapsedTimer = nullptr;
    QTimer *_idleCollapseTimer = nullptr;
    QElapsedTimer _shareClock;

    bool _excludeFromCapture = true;
    bool _autoCollapseEnabled = true;
    bool _canDockTopEdge = false;
    bool _paused = false;
    bool _switching = false;
    bool _collapsed = false;
    bool _pinned = false;
    bool _menuOpen = false;
    bool _customPosition = false;
    bool _dragging = false;
    QPoint _dragStartGlobal;
    QPoint _dragStartPos;

    bool _audioMuted = false;
    bool _audioAvailable = true;
    bool _videoEnabled = false;
    bool _videoAvailable = true;
    bool _encrypted = false;
    bool _annotationAvailable = false;
    bool _annotationActive = false;
    bool _remoteControlActive = false;
    QString _remoteControlStatus;
    int _participantCount = 0;
    int _raisedHandCount = 0;
    int _chatUnreadCount = 0;
    int _activeSidebar = 0;

    bool _systemAudioAvailable = false;
    bool _systemAudioActive = false;
    bool _systemAudioMuted = false;
    QString _systemAudioName;
    bool _floatingVideoVisible = true;
    OpenMeeting::ScreenShareFloatingVideoMode _floatingVideoMode =
        OpenMeeting::ScreenShareFloatingVideoMode::ThumbnailStrip;
};

} // namespace MeetingUI
