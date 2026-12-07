// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/platform/desktop_notification.h"

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtGui/QIcon>
#include <QtWidgets/QSystemTrayIcon>

#include <array>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

class QAction;
class QMenu;

namespace MeetingUI {

class DesktopShellInspectionAccess;

// Owns the optional OS system tray icon, dynamic context menu, and desktop
// notification routing (native OS toast where supported, QSystemTrayIcon
// balloon/Action Center fallback otherwise).
class SystemTrayController final : public QObject {
    Q_OBJECT
public:
    explicit SystemTrayController(QObject *parent = nullptr);
    ~SystemTrayController() override;

    void setTrayVisible(bool visible);
    [[nodiscard]] bool isTrayAvailable() const;
    [[nodiscard]] bool isTrayVisible() const;

    void updateInMeetingState(
        bool inMeeting,
        const QString &meetingTitle = QString(),
        bool micMuted = true,
        bool canToggleMic = true);

    [[nodiscard]] bool inMeeting() const { return _inMeeting; }
    [[nodiscard]] bool micMuted() const { return _micMuted; }
    [[nodiscard]] QString activeMeetingTitle() const { return _activeMeetingTitle; }

    // Dispatches a desktop notification. Returns true if delivered via native
    // OS toast or tray fallback; false if suppressed/unavailable.
    bool notify(
        const Platform::DesktopNotificationRequest &request,
        const QString &contextId = QString());
    void dismissNotification(const QString &requestId);

    [[nodiscard]] int nativeDispatchedCount() const { return _nativeDispatchedCount; }
    [[nodiscard]] int trayFallbackDispatchedCount() const { return _trayFallbackDispatchedCount; }
    [[nodiscard]] Platform::DesktopNotificationRequest lastNotification() const { return _lastNotification; }
    [[nodiscard]] QString lastNotificationContextId() const { return _lastNotificationContextId; }

signals:
    void showMainWindowRequested();
    void returnToMeetingRequested();
    void toggleMuteRequested();
    void openSettingsRequested();
    void quitRequested();
    void notificationActivated(
        MeetingUI::Platform::DesktopNotificationCategory category,
        const QString &contextId);
    void notificationActionTriggered(
        MeetingUI::Platform::DesktopNotificationCategory category,
        const QString &correlationId,
        const QString &actionKey);

private:
    friend class DesktopShellInspectionAccess;
    void rebuildTrayIconGraphic();
    void rebuildMenuTheme();
    void refreshMenuAndTooltip();
    void onTrayActivated(QSystemTrayIcon::ActivationReason reason);
    void onTrayMessageClicked();
    bool dispatchNativeNotificationAction(
        Platform::DesktopNotificationCategory category,
        const QString &requestId,
        const QString &actionKey);
    void trackNotificationContext(const QString &requestId, const QString &contextId);

    std::unique_ptr<QSystemTrayIcon> _trayIcon;
    std::unique_ptr<QMenu> _trayMenu;
    QAction *_statusAction = nullptr;
    QAction *_showMainAction = nullptr;
    QAction *_returnToMeetingAction = nullptr;
    QAction *_toggleMuteAction = nullptr;
    QAction *_settingsAction = nullptr;
    QAction *_quitAction = nullptr;

    bool _inMeeting = false;
    bool _micMuted = true;
    bool _canToggleMic = true;
    QString _activeMeetingTitle;

    void retranslateUi();
    bool eventFilter(QObject *watched, QEvent *event) override;

    std::optional<bool> _trayAvailableOverride;
    bool _forceFallback = false;
    std::optional<bool> _nativePosterOverride;
    int _nativeDispatchedCount = 0;
    int _trayFallbackDispatchedCount = 0;
    Platform::DesktopNotificationRequest _lastNotification;
    QString _lastNotificationContextId;
    std::vector<std::pair<QString, QString>> _trackedContexts;
    std::array<QIcon, 3> _cachedTrayIcons;
    int _lastTrayIconState = -1;
};

} // namespace MeetingUI
