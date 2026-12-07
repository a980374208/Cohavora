// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QPoint>
#include <functional>

class QWidget;

namespace MeetingUI {

struct FramelessDialogFrameOptions {
	int radius = 12;
	int resizeMargin = 0;
	bool resizable = false;
	bool toolPopup = false;
	// Logical window coordinates. Returns true when pointer is in custom caption drag area.
	std::function<bool(QPoint)> captionHitTest;
};

// Installs native platform-accelerated frameless window framing and shadow on a top-level
// dialog or popup BEFORE its first show():
// - Windows: Clears WA_TranslucentBackground, applies WS_POPUP/WS_THICKFRAME + WM_NCCALCSIZE
//   + DwmExtendFrameIntoClientArea + DWMWCP_ROUND + DWMWA_USE_IMMERSIVE_DARK_MODE (hardware DWM
//   antialiased rounded corners and shadow on Win11; crisp rectangular DWM shadow fallback on Win10),
//   with native HTCAPTION / resize hit-testing and automatic AppTheme dark/light sync.
//   Never consumes WM_DESTROY so ScopedUiaWindowCleanup always runs.
// - Linux: Delegates to installLinuxWindowFrame (9-patch distance-field shadow subsurface/XCB window
//   + CornerOverlay antialiased clipping + startSystemMove/startSystemResize), preserving
//   inspectLinuxWindowFrame() diagnostics compatibility.
// - macOS / other: Clean fallback preserving standard window flags and theme sync.
void installFramelessDialogFrame(QWidget &window, FramelessDialogFrameOptions options = {});

// Installs native titlebar dark-mode and client-decoration shadow support on standard OS-decorated
// form dialogs (e.g. MeetingBookingDialog, MeetingDetailDialog, MeetingListDialog, UserProfileDialog):
// - Windows: Applies DWMWA_USE_IMMERSIVE_DARK_MODE and DWMWCP_ROUND on show and whenever AppTheme changes.
// - Linux: Delegates to installLinuxClientDecorationShadow(window) before native creation.
// - macOS / other: Clean no-op fallback.
void installNativeDialogDecoration(QWidget &window);

} // namespace MeetingUI
