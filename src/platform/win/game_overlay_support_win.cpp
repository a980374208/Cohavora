// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/game_overlay_support.h"

#include <QtCore/QCoreApplication>
#include <QtGui/QGuiApplication>
#include <QtWidgets/QWidget>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace MeetingUI::Platform {

void configureGameOverlayWindow(QWidget *overlayWindow, bool clickThrough) {
    if (!overlayWindow) {
        return;
    }

    overlayWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
    overlayWindow->setAttribute(Qt::WA_TransparentForMouseEvents, clickThrough);

    const auto hwnd = reinterpret_cast<HWND>(overlayWindow->winId());
    if (!hwnd || !IsWindow(hwnd)) {
        return;
    }

    const auto prevExStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    auto exStyle = prevExStyle;
    exStyle |= WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_LAYERED;
    exStyle &= ~static_cast<LONG_PTR>(WS_EX_APPWINDOW);
    if (clickThrough) {
        exStyle |= WS_EX_TRANSPARENT;
    } else {
        exStyle &= ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT);
    }

    // Never install a native event filter swallowing WM_DESTROY so ScopedUiaWindowCleanup
    // executes unimpeded during overlay teardown.
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, exStyle);
    if (!overlayWindow->testAttribute(Qt::WA_TranslucentBackground) &&
        (prevExStyle & WS_EX_LAYERED) == 0) {
        SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);
    }
    SetWindowPos(
        hwnd,
        HWND_TOPMOST,
        0,
        0,
        0,
        0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

bool isGameOverlayClickThroughSupported() {
    if (!QCoreApplication::instance()) {
        return false;
    }
    const QString platform = QGuiApplication::platformName().toLower();
    return !platform.contains(QStringLiteral("offscreen")) &&
           !platform.contains(QStringLiteral("minimal"));
}

} // namespace MeetingUI::Platform
