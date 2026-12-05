// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/desktop_notification.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QVariantMap>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusConnectionInterface>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusReply>

namespace MeetingUI::Platform {
namespace {

bool IsXdgNotificationsAvailable() {
    auto sessionBus = QDBusConnection::sessionBus();
    if (!sessionBus.isConnected()) {
        return false;
    }
    auto *iface = sessionBus.interface();
    return iface && iface->isServiceRegistered(QStringLiteral("org.freedesktop.Notifications"));
}

} // namespace

DesktopNotificationCapabilities QueryDesktopNotificationCapabilities() {
    DesktopNotificationCapabilities caps;
    const bool available = IsXdgNotificationsAvailable();
    caps.nativeToastSupported = available;
    caps.supportsActivationCallback = false;
    caps.backendName = available
        ? QStringLiteral("xdg-freedesktop-notifications")
        : QStringLiteral("linux-tray-fallback");
    return caps;
}

bool PostNativeDesktopNotification(const DesktopNotificationRequest &request) {
    if (!IsXdgNotificationsAvailable()) {
        return false;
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
        << static_cast<quint32>(0)
        << QStringLiteral("cohavora")
        << request.title
        << request.body
        << QStringList{}
        << hints
        << static_cast<qint32>(request.timeoutMs);

    const QDBusReply<quint32> reply = QDBusConnection::sessionBus().call(message, QDBus::Block, 500);
    return reply.isValid() && reply.value() > 0;
}

} // namespace MeetingUI::Platform
