// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/screen_lock_monitor.h"

#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusConnectionInterface>
#include <QtDBus/QDBusReply>

namespace MeetingUI::Platform {

class ScreenLockMonitorLinux final : public ScreenLockMonitor {
    Q_OBJECT
public:
    explicit ScreenLockMonitorLinux(QObject *parent = nullptr)
        : ScreenLockMonitor(parent) {
    }

    ~ScreenLockMonitorLinux() override {
        stop();
    }

    bool start() override {
        if (_started) {
            return _supported;
        }
        _started = true;
        auto sessionBus = QDBusConnection::sessionBus();
        bool anyConnected = false;
        if (sessionBus.isConnected()) {
            const auto *sessionIface = sessionBus.interface();
            const struct {
                const char *service;
                const char *path;
                const char *iface;
            } targets[] = {
                {"org.freedesktop.ScreenSaver", "/org/freedesktop/ScreenSaver", "org.freedesktop.ScreenSaver"},
                {"org.gnome.ScreenSaver", "/org/gnome/ScreenSaver", "org.gnome.ScreenSaver"},
                {"org.kde.screensaver", "/ScreenSaver", "org.freedesktop.ScreenSaver"},
                {"org.xfce.ScreenSaver", "/org/xfce/ScreenSaver", "org.xfce.ScreenSaver"},
            };
            for (const auto &target : targets) {
                const QString serviceName = QString::fromLatin1(target.service);
                if (!sessionIface || !sessionIface->isServiceRegistered(serviceName).value()) {
                    continue;
                }
                anyConnected |= sessionBus.connect(
                    serviceName,
                    QString::fromLatin1(target.path),
                    QString::fromLatin1(target.iface),
                    QStringLiteral("ActiveChanged"),
                    this,
                    SLOT(onActiveChanged(bool)));
            }
        }
        auto systemBus = QDBusConnection::systemBus();
        if (systemBus.isConnected()) {
            const auto *systemIface = systemBus.interface();
            const QString login1Service = QStringLiteral("org.freedesktop.login1");
            if (systemIface && systemIface->isServiceRegistered(login1Service).value()) {
                anyConnected |= systemBus.connect(
                    login1Service,
                    QStringLiteral("/org/freedesktop/login1/session/auto"),
                    QStringLiteral("org.freedesktop.login1.Session"),
                    QStringLiteral("Lock"),
                    this,
                    SLOT(onLogin1Locked()));
                anyConnected |= systemBus.connect(
                    login1Service,
                    QStringLiteral("/org/freedesktop/login1/session/auto"),
                    QStringLiteral("org.freedesktop.login1.Session"),
                    QStringLiteral("Unlock"),
                    this,
                    SLOT(onLogin1Unlocked()));
            }
        }
        _supported = anyConnected;
        return _supported;
    }

    void stop() override {
        if (!_started) {
            return;
        }
        auto sessionBus = QDBusConnection::sessionBus();
        if (sessionBus.isConnected()) {
            sessionBus.disconnect(
                QStringLiteral("org.freedesktop.ScreenSaver"),
                QStringLiteral("/org/freedesktop/ScreenSaver"),
                QStringLiteral("org.freedesktop.ScreenSaver"),
                QStringLiteral("ActiveChanged"),
                this,
                SLOT(onActiveChanged(bool)));
            sessionBus.disconnect(
                QStringLiteral("org.gnome.ScreenSaver"),
                QStringLiteral("/org/gnome/ScreenSaver"),
                QStringLiteral("org.gnome.ScreenSaver"),
                QStringLiteral("ActiveChanged"),
                this,
                SLOT(onActiveChanged(bool)));
            sessionBus.disconnect(
                QStringLiteral("org.kde.screensaver"),
                QStringLiteral("/ScreenSaver"),
                QStringLiteral("org.freedesktop.ScreenSaver"),
                QStringLiteral("ActiveChanged"),
                this,
                SLOT(onActiveChanged(bool)));
            sessionBus.disconnect(
                QStringLiteral("org.xfce.ScreenSaver"),
                QStringLiteral("/org/xfce/ScreenSaver"),
                QStringLiteral("org.xfce.ScreenSaver"),
                QStringLiteral("ActiveChanged"),
                this,
                SLOT(onActiveChanged(bool)));
        }
        auto systemBus = QDBusConnection::systemBus();
        if (systemBus.isConnected()) {
            systemBus.disconnect(
                QStringLiteral("org.freedesktop.login1"),
                QStringLiteral("/org/freedesktop/login1/session/auto"),
                QStringLiteral("org.freedesktop.login1.Session"),
                QStringLiteral("Lock"),
                this,
                SLOT(onLogin1Locked()));
            systemBus.disconnect(
                QStringLiteral("org.freedesktop.login1"),
                QStringLiteral("/org/freedesktop/login1/session/auto"),
                QStringLiteral("org.freedesktop.login1.Session"),
                QStringLiteral("Unlock"),
                this,
                SLOT(onLogin1Unlocked()));
        }
        _started = false;
    }

    [[nodiscard]] bool isLocked() const override {
        return _locked;
    }

    [[nodiscard]] bool isSupported() const override {
        return _supported;
    }

private slots:
    void onActiveChanged(bool active) {
        updateLockState(active);
    }

    void onLogin1Locked() {
        updateLockState(true);
    }

    void onLogin1Unlocked() {
        updateLockState(false);
    }

private:
    void updateLockState(bool locked) {
        if (_locked == locked) {
            return;
        }
        _locked = locked;
        emit lockStateChanged(_locked);
    }

    bool _started = false;
    bool _supported = false;
    bool _locked = false;
};

std::unique_ptr<ScreenLockMonitor> CreateScreenLockMonitor(QObject *parent) {
    return std::make_unique<ScreenLockMonitorLinux>(parent);
}

} // namespace MeetingUI::Platform

#include "screen_lock_monitor_linux.moc"
