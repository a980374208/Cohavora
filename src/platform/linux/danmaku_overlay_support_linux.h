// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtGui/qwindowdefs.h>

namespace MeetingUI::Platform {

enum class DanmakuLinuxBackend {
    X11PassThrough = 0,
    WaylandInWindowStrip = 1,
    HeadlessStripFallback = 2,
};

// Inspects QGuiApplication::platformName() to select X11 XShape pass-through
// vs Wayland/headless in-window top strip fallback.
DanmakuLinuxBackend DetectDanmakuLinuxBackend();

// Applies X11 WM_TRANSIENT_FOR ownership and XShape empty ShapeInput pass-through
// when running under xcb. Safe no-op under Wayland/offscreen.
bool ApplyX11DanmakuOverlayMode(WId overlayWindow, WId ownerWindow);

} // namespace MeetingUI::Platform
