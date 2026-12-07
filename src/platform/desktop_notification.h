// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QMetaType>
#include <QtCore/QString>
#include <QtCore/QVector>

#include <functional>

namespace MeetingUI::Platform {

enum class DesktopNotificationCategory {
    Generic = 0,
    IncomingCall,
    ChatMessage,
    MeetingStatus,
};

struct DesktopNotificationAction {
    QString key;
    QString label;
};

struct DesktopNotificationRequest {
    QString id;
    QString title;
    QString body;
    DesktopNotificationCategory category = DesktopNotificationCategory::Generic;
    int timeoutMs = 6000;
    QVector<DesktopNotificationAction> actions;
};

struct DesktopNotificationCapabilities {
    bool nativeToastSupported = false;
    bool supportsActivationCallback = false;
    QString backendName;
};

DesktopNotificationCapabilities QueryDesktopNotificationCapabilities();

// Attempts to post via native OS notification center (e.g., WinRT packaged Toast,
// XDG org.freedesktop.Notifications DBus, macOS UNUserNotificationCenter).
// Returns false when the host lacks native identity or service so the caller
// falls back cleanly to QSystemTrayIcon::showMessage().
using DesktopNotificationActionCallback = std::function<void(
    DesktopNotificationCategory category,
    const QString &requestId,
    const QString &actionKey)>;

void SetDesktopNotificationActionCallback(DesktopNotificationActionCallback callback);
void DismissNativeDesktopNotification(const QString &requestId);

bool PostNativeDesktopNotification(const DesktopNotificationRequest &request);

} // namespace MeetingUI::Platform

Q_DECLARE_METATYPE(MeetingUI::Platform::DesktopNotificationCategory)
Q_DECLARE_METATYPE(MeetingUI::Platform::DesktopNotificationRequest)
