// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/frameless_dialog_frame.h"

#if defined(COHAVORA_HAS_LINUX_WINDOW_FRAME)
#include "src/ui/linux_window_frame.h"
#endif

#include <QtWidgets/QWidget>

#include <utility>

namespace MeetingUI {

void installFramelessDialogFrame(QWidget &window, FramelessDialogFrameOptions options) {
#if defined(COHAVORA_HAS_LINUX_WINDOW_FRAME)
	LinuxWindowFrameOptions linuxOptions;
	linuxOptions.radius = options.radius;
	linuxOptions.resizeMargin = options.resizable ? options.resizeMargin : 0;
	linuxOptions.captionHitTest = std::move(options.captionHitTest);
	installLinuxWindowFrame(window, std::move(linuxOptions));
#else
	Q_UNUSED(window);
	Q_UNUSED(options);
#endif
}

void installNativeDialogDecoration(QWidget &window) {
#if defined(COHAVORA_HAS_LINUX_WINDOW_FRAME)
	if (window.isWindow() &&
			!window.windowFlags().testFlag(Qt::FramelessWindowHint) &&
			!window.testAttribute(Qt::WA_WState_Created)) {
		installLinuxClientDecorationShadow(window);
	}
#else
	Q_UNUSED(window);
#endif
}

} // namespace MeetingUI
