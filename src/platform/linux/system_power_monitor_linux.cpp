// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/system_power_monitor.h"

#include <QtDBus/QDBusConnection>

namespace MeetingUI::Platform {

class SystemPowerMonitorLinux final : public SystemPowerMonitor {
    Q_OBJECT
public:
    explicit SystemPowerMonitorLinux(QObject *parent = nullptr)
        : SystemPowerMonitor(parent) {
    }

    ~SystemPowerMonitorLinux() override {
        stop();
    }

    bool start() override {
        if (_started) {
            return _supported;
        }
        _started = true;
        auto systemBus = QDBusConnection::systemBus();
        if (systemBus.isConnected()) {
            _supported = systemBus.connect(
                QStringLiteral("org.freedesktop.login1"),
                QStringLiteral("/org/freedesktop/login1"),
                QStringLiteral("org.freedesktop.login1.Manager"),
                QStringLiteral("PrepareForSleep"),
                this,
                SLOT(onPrepareForSleep(bool)));
        } else {
            _supported = false;
        }
        return _supported;
    }

    void stop() override {
        if (!_started) {
            return;
        }
        auto systemBus = QDBusConnection::systemBus();
        if (systemBus.isConnected()) {
            systemBus.disconnect(
                QStringLiteral("org.freedesktop.login1"),
                QStringLiteral("/org/freedesktop/login1"),
                QStringLiteral("org.freedesktop.login1.Manager"),
                QStringLiteral("PrepareForSleep"),
                this,
                SLOT(onPrepareForSleep(bool)));
        }
        _started = false;
    }

    [[nodiscard]] bool isSuspended() const override {
        return _suspended;
    }

    [[nodiscard]] bool isSupported() const override {
        return _supported;
    }

private slots:
    void onPrepareForSleep(bool goingToSleep) {
        if (_suspended == goingToSleep) {
            return;
        }
        _suspended = goingToSleep;
        if (_suspended) {
            emit systemSuspending();
        } else {
            emit systemResumed();
        }
    }

private:
    bool _started = false;
    bool _supported = false;
    bool _suspended = false;
};

std::unique_ptr<SystemPowerMonitor> CreateSystemPowerMonitor(QObject *parent) {
    return std::make_unique<SystemPowerMonitorLinux>(parent);
}

} // namespace MeetingUI::Platform

#include "system_power_monitor_linux.moc"
