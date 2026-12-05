// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QObject>

#include <memory>

namespace MeetingUI::Platform {

class CameraDeviceMonitor : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    ~CameraDeviceMonitor() override = default;

    virtual bool start() = 0;
    virtual void stop() = 0;
    [[nodiscard]] virtual bool isSupported() const = 0;

signals:
    void devicesChanged();
};

std::unique_ptr<CameraDeviceMonitor> CreateCameraDeviceMonitor(QObject *parent = nullptr);

} // namespace MeetingUI::Platform
