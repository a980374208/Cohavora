// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QObject>

#include <memory>

namespace MeetingUI::Platform {

class SystemPowerMonitor : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    ~SystemPowerMonitor() override = default;

    virtual bool start() = 0;
    virtual void stop() = 0;
    [[nodiscard]] virtual bool isSuspended() const = 0;
    [[nodiscard]] virtual bool isSupported() const = 0;

signals:
    void systemSuspending();
    void systemResumed();
};

std::unique_ptr<SystemPowerMonitor> CreateSystemPowerMonitor(QObject *parent = nullptr);

} // namespace MeetingUI::Platform
