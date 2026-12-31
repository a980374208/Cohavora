// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/system_tray_controller.h"

#include "src/ui/app_branding.h"
#include "src/ui/app_theme.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtCore/QPointer>
#include <QtGui/QColor>
#include <QtGui/QPainter>
#include <QtGui/QPixmap>
#include <QtCore/qglobal.h>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QtGui/QAction>
#else
#include <QtWidgets/QAction>
#endif
#include <QtWidgets/QMenu>

#include <algorithm>

namespace MeetingUI {
namespace {

AppTheme::Tone CurrentMenuTone() {
    return AppTheme::effectiveTheme() == AppTheme::Theme::Dark
        ? AppTheme::Tone::Dark
        : AppTheme::Tone::Light;
}

QIcon RenderTrayBadgeIcon(bool inMeeting, bool micMuted) {
    constexpr int kSize = 32;
    QPixmap pixmap(kSize, kSize);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QIcon baseIcon(QStringLiteral(":/meeting-ui/icons/cohavora.svg"));
    if (!baseIcon.isNull()) {
        baseIcon.paint(&painter, QRect(2, 2, 28, 28));
    } else {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0x25, 0x63, 0xEB));
        painter.drawRoundedRect(QRectF(2.0, 2.0, 28.0, 28.0), 7.0, 7.0);
        painter.setPen(Qt::white);
        QFont f = painter.font();
        f.setBold(true);
        f.setPixelSize(16);
        painter.setFont(f);
        painter.drawText(QRectF(2.0, 2.0, 28.0, 28.0), Qt::AlignCenter, QStringLiteral("C"));
    }

    if (inMeeting) {
        const QColor dotColor = micMuted ? QColor(0xF5, 0x9E, 0x0B) : QColor(0x22, 0xC5, 0x5E);
        painter.setPen(QPen(QColor(0x0F, 0x17, 0x2A), 2.0));
        painter.setBrush(dotColor);
        painter.drawEllipse(QRectF(20.0, 20.0, 10.0, 10.0));
    }

    return QIcon(pixmap);
}

constexpr std::size_t kMaxTrackedNotificationContexts = 32;

std::vector<QPointer<SystemTrayController>> & LiveTrayControllers() {
    static std::vector<QPointer<SystemTrayController>> controllers;
    return controllers;
}

} // namespace

SystemTrayController::SystemTrayController(QObject *parent)
    : QObject(parent)
    , _trayMenu(std::make_unique<QMenu>()) {
    qRegisterMetaType<Platform::DesktopNotificationCategory>();
    qRegisterMetaType<Platform::DesktopNotificationRequest>();
    _trackedContexts.reserve(kMaxTrackedNotificationContexts);

    auto &controllers = LiveTrayControllers();
    controllers.erase(
        std::remove_if(controllers.begin(), controllers.end(),
            [](const QPointer<SystemTrayController> &p) { return p.isNull(); }),
        controllers.end());
    controllers.emplace_back(this);
    Platform::SetDesktopNotificationActionCallback(
        [](Platform::DesktopNotificationCategory category,
           const QString &requestId,
           const QString &actionKey) {
            auto &live = LiveTrayControllers();
            for (auto it = live.rbegin(); it != live.rend(); ++it) {
                if (*it && (*it)->dispatchNativeNotificationAction(category, requestId, actionKey)) {
                    return;
                }
            }
            for (auto it = live.rbegin(); it != live.rend(); ++it) {
                if (*it) {
                    emit (*it)->notificationActionTriggered(category, requestId, actionKey);
                    return;
                }
            }
        });

    _trayMenu->setObjectName(QStringLiteral("SystemTrayContextMenu"));
    _trayMenu->installEventFilter(this);
    _statusAction = _trayMenu->addAction(QString());
    _statusAction->setEnabled(false);
    _trayMenu->addSeparator();

    _showMainAction = _trayMenu->addAction(QString());
    connect(_showMainAction, &QAction::triggered, this, &SystemTrayController::showMainWindowRequested);

    _returnToMeetingAction = _trayMenu->addAction(QString());
    _returnToMeetingAction->setVisible(false);
    connect(_returnToMeetingAction, &QAction::triggered, this, &SystemTrayController::returnToMeetingRequested);

    _toggleMuteAction = _trayMenu->addAction(QString());
    _toggleMuteAction->setVisible(false);
    connect(_toggleMuteAction, &QAction::triggered, this, &SystemTrayController::toggleMuteRequested);

    _trayMenu->addSeparator();
    _settingsAction = _trayMenu->addAction(QString());
    connect(_settingsAction, &QAction::triggered, this, &SystemTrayController::openSettingsRequested);

    _trayMenu->addSeparator();
    _quitAction = _trayMenu->addAction(QString());
    connect(_quitAction, &QAction::triggered, this, &SystemTrayController::quitRequested);

    rebuildMenuTheme();
    AppTheme::observeChanges(*this, [this] {
        rebuildMenuTheme();
    });

    retranslateUi();
}

SystemTrayController::~SystemTrayController() {
    if (_trayIcon) {
        _trayIcon->hide();
    }
    auto &controllers = LiveTrayControllers();
    controllers.erase(
        std::remove_if(controllers.begin(), controllers.end(),
            [this](const QPointer<SystemTrayController> &p) { return p.isNull() || p.data() == this; }),
        controllers.end());
    if (controllers.empty()) {
        Platform::SetDesktopNotificationActionCallback({});
    }
}

bool SystemTrayController::setTrayVisible(bool visible) {
    if (!visible) {
        if (_trayIcon) _trayIcon->hide();
        return !isTrayVisible();
    }
    // A shell can start after the application or disappear before a close.
    if (!isTrayAvailable()) return false;
    if (!_trayIcon) {
        _trayIcon = std::make_unique<QSystemTrayIcon>(this);
        _trayIcon->setContextMenu(_trayMenu.get());
        connect(_trayIcon.get(), &QSystemTrayIcon::activated, this, &SystemTrayController::onTrayActivated);
        connect(_trayIcon.get(), &QSystemTrayIcon::messageClicked, this, &SystemTrayController::onTrayMessageClicked);
        rebuildTrayIconGraphic();
        refreshMenuAndTooltip();
    }
    if (_trayIcon->icon().isNull()) return false;
    if (!_trayIcon->isVisible()) _trayIcon->show();
    return isTrayVisible() && isTrayAvailable();
}

bool SystemTrayController::isTrayAvailable() const {
    if (_trayAvailableOverride.has_value()) {
        return *_trayAvailableOverride;
    }
    return QSystemTrayIcon::isSystemTrayAvailable();
}

bool SystemTrayController::isTrayVisible() const {
    return _trayIcon && _trayIcon->isVisible();
}

void SystemTrayController::updateInMeetingState(
    bool inMeeting,
    const QString &meetingTitle,
    bool micMuted,
    bool canToggleMic) {
    _inMeeting = inMeeting;
    _activeMeetingTitle = meetingTitle.trimmed();
    _micMuted = micMuted;
    _canToggleMic = canToggleMic;
    rebuildTrayIconGraphic();
    refreshMenuAndTooltip();
}

bool SystemTrayController::notify(
    const Platform::DesktopNotificationRequest &request,
    const QString &contextId) {
    if (request.title.trimmed().isEmpty() && request.body.trimmed().isEmpty()) {
        return false;
    }

    bool nativeDispatched = false;
    if (!_forceFallback) {
        if (_nativePosterOverride.has_value()) {
            nativeDispatched = *_nativePosterOverride;
        } else {
            nativeDispatched = Platform::PostNativeDesktopNotification(request);
        }
    }

    if (nativeDispatched) {
        _lastNotification = request;
        _lastNotificationContextId = contextId;
        trackNotificationContext(request.id, contextId);
        ++_nativeDispatchedCount;
        return true;
    }

    if (!setTrayVisible(true)) {
        return false;
    }

    _lastNotification = request;
    _lastNotificationContextId = contextId;
    trackNotificationContext(request.id, contextId);
    if (_trayIcon) {
        _trayIcon->showMessage(
            request.title,
            request.body,
            QSystemTrayIcon::Information,
            qMax(1000, request.timeoutMs));
    }
    ++_trayFallbackDispatchedCount;
    return true;
}

void SystemTrayController::dismissNotification(const QString &requestId) {
    if (requestId.trimmed().isEmpty()) {
        return;
    }
    _trackedContexts.erase(
        std::remove_if(
            _trackedContexts.begin(),
            _trackedContexts.end(),
            [&requestId](const std::pair<QString, QString> &entry) {
                return entry.first == requestId;
            }),
        _trackedContexts.end());
    Platform::DismissNativeDesktopNotification(requestId);
}

void SystemTrayController::trackNotificationContext(
    const QString &requestId,
    const QString &contextId) {
    if (requestId.isEmpty()) {
        return;
    }
    const QString effectiveContext = contextId.isEmpty() ? requestId : contextId;
    for (auto &entry : _trackedContexts) {
        if (entry.first == requestId) {
            entry.second = effectiveContext;
            return;
        }
    }
    if (_trackedContexts.size() >= kMaxTrackedNotificationContexts) {
        _trackedContexts.erase(_trackedContexts.begin());
    }
    _trackedContexts.emplace_back(requestId, effectiveContext);
}

bool SystemTrayController::dispatchNativeNotificationAction(
    Platform::DesktopNotificationCategory category,
    const QString &requestId,
    const QString &actionKey) {
    if (!requestId.isEmpty()) {
        for (const auto &entry : _trackedContexts) {
            if (entry.first == requestId) {
                emit notificationActionTriggered(category, entry.second, actionKey);
                return true;
            }
        }
    }
    if (!requestId.isEmpty() && _lastNotification.id == requestId) {
        const QString correlationId = _lastNotificationContextId.isEmpty()
            ? requestId
            : _lastNotificationContextId;
        emit notificationActionTriggered(category, correlationId, actionKey);
        return true;
    }
    return false;
}

void SystemTrayController::rebuildTrayIconGraphic() {
    if (!_trayIcon) {
        return;
    }
    const int stateIndex = !_inMeeting ? 0 : (_micMuted ? 1 : 2);
    if (_lastTrayIconState == stateIndex && !_cachedTrayIcons[stateIndex].isNull()) {
        return;
    }
    if (_cachedTrayIcons[stateIndex].isNull()) {
        _cachedTrayIcons[stateIndex] = RenderTrayBadgeIcon(_inMeeting, _micMuted);
    }
    _lastTrayIconState = stateIndex;
    _trayIcon->setIcon(_cachedTrayIcons[stateIndex]);
}

void SystemTrayController::rebuildMenuTheme() {
    if (_trayMenu) {
        AppTheme::styleMenu(*_trayMenu, CurrentMenuTone());
    }
}

bool SystemTrayController::eventFilter(QObject *watched, QEvent *event) {
    if (watched == _trayMenu.get() && event && event->type() == QEvent::LanguageChange) {
        retranslateUi();
    }
    return QObject::eventFilter(watched, event);
}

void SystemTrayController::retranslateUi() {
    if (_showMainAction) {
        _showMainAction->setText(QCoreApplication::translate("MeetingUI", "Open Main Window"));
    }
    if (_returnToMeetingAction) {
        _returnToMeetingAction->setText(QCoreApplication::translate("MeetingUI", "Return to Meeting"));
    }
    if (_settingsAction) {
        _settingsAction->setText(QCoreApplication::translate("MeetingUI", "Settings"));
    }
    if (_quitAction) {
        _quitAction->setText(QCoreApplication::translate("MeetingUI", "Quit %1").arg(AppBranding::name()));
    }
    refreshMenuAndTooltip();
}

void SystemTrayController::refreshMenuAndTooltip() {
    const QString cleanTitle = _activeMeetingTitle.isEmpty()
        ? QCoreApplication::translate("MeetingUI", "Current Meeting")
        : _activeMeetingTitle;
    const QString micState = _micMuted
        ? QCoreApplication::translate("MeetingUI", "Muted")
        : QCoreApplication::translate("MeetingUI", "Mic On");
    if (_statusAction) {
        _statusAction->setText(
            _inMeeting
                ? QCoreApplication::translate("MeetingUI", "In Meeting · %1 (%2)").arg(cleanTitle, micState)
                : QCoreApplication::translate("MeetingUI", "Ready · Not in a meeting"));
    }
    if (_returnToMeetingAction) {
        _returnToMeetingAction->setVisible(_inMeeting);
    }
    if (_toggleMuteAction) {
        _toggleMuteAction->setVisible(_inMeeting && _canToggleMic);
        _toggleMuteAction->setText(_micMuted
            ? QCoreApplication::translate("MeetingUI", "Unmute")
            : QCoreApplication::translate("MeetingUI", "Mute"));
    }
    if (_trayIcon) {
        _trayIcon->setToolTip(
            _inMeeting
                ? QCoreApplication::translate("MeetingUI", "%1 · In Meeting: %2 (%3)")
                      .arg(AppBranding::name(), cleanTitle, micState)
                : QCoreApplication::translate("MeetingUI", "%1 · Ready").arg(AppBranding::name()));
    }
}

void SystemTrayController::onTrayActivated(QSystemTrayIcon::ActivationReason reason) {
    if (reason != QSystemTrayIcon::Trigger && reason != QSystemTrayIcon::DoubleClick) {
        return;
    }
    if (_inMeeting) {
        emit returnToMeetingRequested();
    } else {
        emit showMainWindowRequested();
    }
}

void SystemTrayController::onTrayMessageClicked() {
    emit notificationActivated(_lastNotification.category, _lastNotificationContextId);
    if (_lastNotification.category == Platform::DesktopNotificationCategory::IncomingCall) {
        emit showMainWindowRequested();
        return;
    }
    if (_inMeeting) {
        emit returnToMeetingRequested();
    } else {
        emit showMainWindowRequested();
    }
}

} // namespace MeetingUI
