// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/game_overlay_support.h"
#include "src/platform/linux/x11_qt_display_trap_linux.h"

#include <QtCore/QCoreApplication>
#include <QtGui/QGuiApplication>
#include <QtWidgets/QWidget>

namespace MeetingUI::Platform {
namespace {

#if defined(__linux__)
void ApplyX11InputShapePassThrough(WId windowId, bool clickThrough) {
    if (!windowId || !detail::IsQtXcbPlatform()) {
        return;
    }
    const auto &api = detail::GetX11RuntimeApi();
    if (!api.shapeReady()) {
        return;
    }
    auto *display = detail::ResolveQtX11Display();
    if (!display) {
        return;
    }

    detail::ScopedQtX11ErrorTrap trap(api, display);
    const auto targetWin = static_cast<detail::X11Window>(windowId);

    int eventBase = 0;
    int errorBase = 0;
    const bool shapeOk =
        api.shapeQueryExtension(display, &eventBase, &errorBase) != 0 && !trap.SyncAndCheck();
    if (shapeOk) {
        if (clickThrough) {
            detail::X11Rectangle emptyRect{};
            api.shapeCombineRectangles(
                display,
                targetWin,
                detail::kShapeInput,
                0,
                0,
                &emptyRect,
                0,
                detail::kShapeSet,
                detail::kUnsorted);
        } else {
            // None (0) pixmap resets ShapeInput back to the full bounding region.
            api.shapeCombineMask(
                display,
                targetWin,
                detail::kShapeInput,
                0,
                0,
                0,
                detail::kShapeSet);
        }
    }
    (void)trap.SyncAndRestore();
}
#endif

} // namespace

void configureGameOverlayWindow(QWidget *overlayWindow, bool clickThrough) {
    if (!overlayWindow || !isGameOverlayClickThroughSupported()) {
        return;
    }

    const bool wasVisible = overlayWindow->isVisible();
    overlayWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
    overlayWindow->setAttribute(Qt::WA_TransparentForMouseEvents, clickThrough);

    const Qt::WindowFlags currentFlags = overlayWindow->windowFlags();
    Qt::WindowFlags desiredFlags = currentFlags |
                                   Qt::FramelessWindowHint |
                                   Qt::Tool |
                                   Qt::WindowStaysOnTopHint |
                                   Qt::WindowDoesNotAcceptFocus;
    if (clickThrough) {
        desiredFlags |= Qt::WindowTransparentForInput;
    } else {
        desiredFlags &= ~Qt::WindowFlags(Qt::WindowTransparentForInput);
    }
    if (desiredFlags != currentFlags) {
        overlayWindow->setWindowFlags(desiredFlags);
        if (wasVisible) {
            overlayWindow->show();
        }
    }

#if defined(__linux__)
    if (detail::IsQtXcbPlatform()) {
        const WId wid = overlayWindow->winId();
        ApplyX11InputShapePassThrough(wid, clickThrough);
    }
#endif
}

bool isGameOverlayClickThroughSupported() {
    if (!QCoreApplication::instance()) {
        return false;
    }
    const QString platform = QGuiApplication::platformName().toLower();
    if (platform.contains(QStringLiteral("offscreen")) ||
        platform.contains(QStringLiteral("minimal"))) {
        return false;
    }
#if defined(__linux__)
    if (detail::IsQtXcbPlatform()) {
        return detail::GetX11RuntimeApi().shapeReady();
    }
#endif
    return false;
}

} // namespace MeetingUI::Platform
