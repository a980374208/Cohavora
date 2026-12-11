// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtGui/qwindowdefs.h>

namespace MeetingUI::Platform {

// Configures `overlayWindow` as a non-activating, click-through layered tool
// window owned by `ownerWindow` via GWLP_HWNDPARENT (never global HWND_TOPMOST).
void ApplyDanmakuOverlayWindow(WId overlayWindow, WId ownerWindow);

// Clears GWLP_HWNDPARENT before retiring/deleting so destroying the owner window
// does not synchronously tear down the overlay HWND behind Qt's back.
void DetachDanmakuOverlayOwner(WId overlayWindow);

// Keeps `overlayWindow` stacked directly above its owner without stealing focus
// or promoting it to global HWND_TOPMOST.
void RaiseDanmakuOverlayAboveOwner(WId overlayWindow, WId ownerWindow);

// Excludes or includes the danmaku overlay from screen capture (Windows 10 2004+).
bool SetDanmakuOverlayExcludeFromCapture(WId overlayWindow, bool exclude);

// Native event pass-through helper (handles WM_NCHITTEST / WM_MOUSEACTIVATE only;
// NEVER swallows WM_DESTROY or WM_NCDESTROY so ScopedUiaWindowCleanup runs cleanly).
bool HandleDanmakuOverlayNativeEvent(void *message, long *result);

} // namespace MeetingUI::Platform
