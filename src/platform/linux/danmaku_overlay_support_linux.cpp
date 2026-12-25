// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/linux/danmaku_overlay_support_linux.h"
#include "src/platform/linux/x11_qt_display_trap_linux.h"

#include <QtCore/QString>
#include <QtGui/QGuiApplication>

namespace MeetingUI::Platform {

DanmakuLinuxBackend DetectDanmakuLinuxBackend() {
    const QString platform = QGuiApplication::platformName().toLower();
    if (platform.contains(QStringLiteral("wayland"))) {
        return DanmakuLinuxBackend::WaylandInWindowStrip;
    }
    if (platform == QLatin1String("xcb") || platform.startsWith(QLatin1String("xcb"))) {
        return DanmakuLinuxBackend::X11PassThrough;
    }
    return DanmakuLinuxBackend::HeadlessStripFallback;
}

bool ApplyX11DanmakuOverlayMode(WId overlayWindow, WId ownerWindow) {
#if !defined(__linux__)
    Q_UNUSED(overlayWindow);
    Q_UNUSED(ownerWindow);
    return false;
#else
    if (!overlayWindow || DetectDanmakuLinuxBackend() != DanmakuLinuxBackend::X11PassThrough) {
        return false;
    }

    const auto &api = detail::GetX11RuntimeApi();
    if (!api.shapeReady()) {
        return false;
    }

    auto *display = detail::ResolveQtX11Display();
    if (!display) {
        return false;
    }

    detail::ScopedQtX11ErrorTrap trap(api, display);
    const auto targetWin = static_cast<detail::X11Window>(overlayWindow);
    const auto ownerWin = static_cast<detail::X11Window>(ownerWindow);

    if (ownerWin != 0 && ownerWin != targetWin && api.setTransientForHint) {
        api.setTransientForHint(display, targetWin, ownerWin);
    }

    int eventBase = 0;
    int errorBase = 0;
    const bool shapeOk =
        api.shapeQueryExtension(display, &eventBase, &errorBase) != 0 && !trap.SyncAndCheck();
    if (shapeOk) {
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
    }

    const bool hadError = trap.SyncAndRestore();
    return shapeOk && !hadError;
#endif
}

} // namespace MeetingUI::Platform
