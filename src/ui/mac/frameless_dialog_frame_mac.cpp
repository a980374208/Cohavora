// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/frameless_dialog_frame.h"

#include <QtWidgets/QWidget>

// NOTE (U-P3-13): Root CMakeLists.txt explicitly disables compiling the Qt desktop
// meeting app on Apple platforms (COHAVORA_BUILD_MEETING_APP throws FATAL_ERROR on APPLE;
// macOS/iOS ship the native Swift client with COHAVORA_BUILD_KERNEL_ONLY=ON).
// This file is an inactive placeholder stub. If a macOS Qt desktop target is ever
// enabled in the future, unified AppKit NSWindow titlebar/shadow/corner decoration
// (covering both AppDialog and MeetingMainWindow) must be implemented here first.
namespace MeetingUI {

void installFramelessDialogFrame(QWidget &window, FramelessDialogFrameOptions options) {
	window.setProperty("framelessSquareBorder", true);
	Q_UNUSED(options);
}

void installNativeDialogDecoration(QWidget &window) {
	Q_UNUSED(window);
}

} // namespace MeetingUI
