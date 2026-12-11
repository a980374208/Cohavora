// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/platform/share_overlay_support.h"

#include <QtCore/QDebug>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QMenu>

namespace MeetingUI {

// Qt popup HWNDs do not inherit their owner's display affinity.
inline bool prepareSharePopup(QWidget &window, bool exclude) {
    window.ensurePolished();
    if (!exclude || !Platform::QueryShareOverlayCapabilities().excludeFromCapture) return true;
    const auto protect = [](QWidget *popup) {
        if (Platform::SetWindowExcludeFromCapture(popup->winId(), true)) return true;
        qWarning("Unable to exclude meeting popup from screen capture");
        return false;
    };
    if (!protect(&window)) return false;
    for (auto *menu : window.findChildren<QMenu *>()) {
        if (!protect(menu)) return false;
    }
    for (auto *combo : window.findChildren<QComboBox *>()) {
        if (!protect(combo->view()->window())) return false;
    }
    return true;
}

} // namespace MeetingUI
