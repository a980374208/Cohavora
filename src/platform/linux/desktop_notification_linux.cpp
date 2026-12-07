// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/desktop_notification.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QMetaObject>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QStringList>
#include <QtCore/QThread>
#include <QtCore/QVariantMap>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusConnectionInterface>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusPendingCall>
#include <QtDBus/QDBusReply>

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace MeetingUI::Platform {
namespace {

constexpr std::size_t kMaxActiveNotifications = 32;

bool IsXdgNotificationsAvailable() {
    auto sessionBus = QDBusConnection::sessionBus();
    if (!sessionBus.isConnected()) {
        return false;
    }
    auto *iface = sessionBus.interface();
    return iface && iface->isServiceRegistered(QStringLiteral("org.freedesktop.Notifications"));
}

} // namespace

class XdgNotificationBridge final : public QObject {
    Q_OBJECT
public:
    explicit XdgNotificationBridge(QObject *parent = nullptr)
        : QObject(parent) {
        _entries.reserve(kMaxActiveNotifications);
    }

    void setCallback(DesktopNotificationActionCallback callback) {
        _callback = std::move(callback);
        if (_callback) {
            ensureSubscribed();
        }
    }

    void ensureSubscribed() {
        if (_subscribed) {
            return;
        }
        auto sessionBus = QDBusConnection::sessionBus();
        if (!sessionBus.isConnected()) {
            return;
        }
        const bool actionOk = sessionBus.connect(
            QStringLiteral("org.freedesktop.Notifications"),
            QStringLiteral("/org/freedesktop/Notifications"),
            QStringLiteral("org.freedesktop.Notifications"),
            QStringLiteral("ActionInvoked"),
            this,
            SLOT(onActionInvoked(uint,QString)));
        const bool closedOk = sessionBus.connect(
            QStringLiteral("org.freedesktop.Notifications"),
            QStringLiteral("/org/freedesktop/Notifications"),
            QStringLiteral("org.freedesktop.Notifications"),
            QStringLiteral("NotificationClosed"),
            this,
            SLOT(onNotificationClosed(uint,uint)));
        _subscribed = actionOk || closedOk;
    }

    [[nodiscard]] std::uint32_t findExistingDbusId(const QString &requestId) const {
        if (requestId.isEmpty()) {
            return 0;
        }
        for (const auto &entry : _entries) {
            if (entry.requestId == requestId) {
                return entry.dbusId;
            }
        }
        return 0;
    }

    void trackNotification(
        std::uint32_t dbusId,
        const QString &requestId,
        DesktopNotificationCategory category) {
        if (dbusId == 0) {
            return;
        }
        _entries.erase(
            std::remove_if(
                _entries.begin(),
                _entries.end(),
                [&](const ActiveEntry &entry) {
                    return entry.dbusId == dbusId ||
                        (!requestId.isEmpty() && entry.requestId == requestId);
                }),
            _entries.end());
        if (_entries.size() >= kMaxActiveNotifications) {
            _entries.erase(_entries.begin());
        }
        _entries.push_back(ActiveEntry{dbusId, requestId, category});
    }

    std::uint32_t takeDbusIdForRequest(const QString &requestId) {
        if (requestId.isEmpty()) {
            return 0;
        }
        for (auto it = _entries.begin(); it != _entries.end(); ++it) {
            if (it->requestId == requestId) {
                const std::uint32_t dbusId = it->dbusId;
                _entries.erase(it);
                return dbusId;
            }
        }
        return 0;
    }

private slots:
    void onActionInvoked(uint id, const QString &actionKey) {
        QString requestId;
        DesktopNotificationCategory category = DesktopNotificationCategory::Generic;
        bool found = false;
        for (const auto &entry : _entries) {
            if (entry.dbusId == static_cast<std::uint32_t>(id)) {
                requestId = entry.requestId;
                category = entry.category;
                found = true;
                break;
            }
        }
        if (!found || !_callback) {
            return;
        }
        auto cb = _callback;
        if (auto *app = QCoreApplication::instance();
            app && QThread::currentThread() != app->thread()) {
            QMetaObject::invokeMethod(
                this,
                [cb = std::move(cb), category, requestId, actionKey]() {
                    cb(category, requestId, actionKey);
                },
                Qt::QueuedConnection);
            return;
        }
        cb(category, requestId, actionKey);
    }

    void onNotificationClosed(uint id, uint reason) {
        Q_UNUSED(reason);
        _entries.erase(
            std::remove_if(
                _entries.begin(),
                _entries.end(),
                [id](const ActiveEntry &entry) {
                    return entry.dbusId == static_cast<std::uint32_t>(id);
                }),
            _entries.end());
    }

private:
    struct ActiveEntry {
        std::uint32_t dbusId = 0;
        QString requestId;
        DesktopNotificationCategory category = DesktopNotificationCategory::Generic;
    };

    DesktopNotificationActionCallback _callback;
    std::vector<ActiveEntry> _entries;
    bool _subscribed = false;
};

namespace {

XdgNotificationBridge * EnsureNotificationBridge(bool createIfMissing) {
    static QPointer<XdgNotificationBridge> bridge;
    if (!bridge && createIfMissing) {
        auto *app = QCoreApplication::instance();
        if (!app) {
            return nullptr;
        }
        bridge = new XdgNotificationBridge(app);
    }
    return bridge.data();
}

} // namespace

DesktopNotificationCapabilities QueryDesktopNotificationCapabilities() {
    DesktopNotificationCapabilities caps;
    const bool available = IsXdgNotificationsAvailable();
    caps.nativeToastSupported = available;
    caps.supportsActivationCallback = available;
    caps.backendName = available
        ? QStringLiteral("xdg-freedesktop-notifications")
        : QStringLiteral("linux-tray-fallback");
    return caps;
}

void SetDesktopNotificationActionCallback(DesktopNotificationActionCallback callback) {
    if (auto *bridge = EnsureNotificationBridge(static_cast<bool>(callback))) {
        bridge->setCallback(std::move(callback));
    }
}

void DismissNativeDesktopNotification(const QString &requestId) {
    if (requestId.isEmpty()) {
        return;
    }
    auto *bridge = EnsureNotificationBridge(false);
    if (!bridge) {
        return;
    }
    const std::uint32_t dbusId = bridge->takeDbusIdForRequest(requestId);
    if (dbusId == 0 || !IsXdgNotificationsAvailable()) {
        return;
    }
    auto message = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("CloseNotification"));
    message << static_cast<quint32>(dbusId);
    QDBusConnection::sessionBus().asyncCall(message);
}

bool PostNativeDesktopNotification(const DesktopNotificationRequest &request) {
    if (!IsXdgNotificationsAvailable()) {
        return false;
    }
    auto *bridge = EnsureNotificationBridge(true);
    if (bridge) {
        bridge->ensureSubscribed();
    }
    const std::uint32_t replacesId = bridge ? bridge->findExistingDbusId(request.id) : 0;

    QStringList actionList;
    if (!request.actions.isEmpty()) {
        actionList.reserve(request.actions.size() * 2);
        for (const auto &action : request.actions) {
            if (!action.key.isEmpty()) {
                actionList << action.key << action.label;
            }
        }
    }

    auto message = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("Notify"));
    const QString appName = QCoreApplication::applicationName().isEmpty()
        ? QStringLiteral("Cohavora")
        : QCoreApplication::applicationName();
    QVariantMap hints;
    hints.insert(QStringLiteral("desktop-entry"), QStringLiteral("cohavora"));
    if (request.category == DesktopNotificationCategory::IncomingCall) {
        hints.insert(QStringLiteral("urgency"), 2);
    } else {
        hints.insert(QStringLiteral("urgency"), 1);
    }
    message
        << appName
        << static_cast<quint32>(replacesId)
        << QStringLiteral("cohavora")
        << request.title
        << request.body
        << actionList
        << hints
        << static_cast<qint32>(request.timeoutMs);

    const QDBusReply<quint32> reply = QDBusConnection::sessionBus().call(message, QDBus::Block, 500);
    if (!reply.isValid() || reply.value() == 0) {
        return false;
    }
    if (bridge) {
        bridge->trackNotification(reply.value(), request.id, request.category);
    }
    return true;
}

} // namespace MeetingUI::Platform

#include "desktop_notification_linux.moc"
