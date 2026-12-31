// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/Qt>
#include <cstdint>
#include <memory>

namespace MeetingUI::Platform {

enum class GlobalPttCapability : int {
    GlobalNative = 0,
    WindowFocusedOnly = 1,
    Unavailable = 2,
};

struct GlobalPttBinding {
    int qtKey = Qt::Key_V;
    uint32_t nativeScanOrVk = 0; // Win32 VK or X11/macOS keycode; 0 = derive from qtKey
    int mouseButton = 0;         // Qt::BackButton / Qt::ForwardButton, 0 = keyboard key
};

class GlobalPttMonitor : public QObject {
    Q_OBJECT
public:
    explicit GlobalPttMonitor(QObject *parent = nullptr) : QObject(parent) {}
    ~GlobalPttMonitor() override = default;

    static std::unique_ptr<GlobalPttMonitor> create(QObject *parent = nullptr);

    virtual void setBinding(const GlobalPttBinding &binding) = 0;
    virtual GlobalPttBinding binding() const = 0;
    virtual void setEnabled(bool enabled) = 0;
    virtual bool isEnabled() const = 0;
    virtual GlobalPttCapability capability() const = 0;
    virtual bool isCurrentlyPressed() const = 0;
    virtual QString bindingDisplayText() const = 0;
    virtual void notifyFocusedKeyTransition(int qtKey, bool pressed) = 0;

signals:
    void pttPressed();
    void pttReleased();
    void capabilityChanged(MeetingUI::Platform::GlobalPttCapability capability);
};

} // namespace MeetingUI::Platform
