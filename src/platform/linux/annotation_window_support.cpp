// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/annotation_window_support.h"
#include "src/platform/linux/x11_qt_display_trap_linux.h"

namespace MeetingUI::Platform {

void ApplyAnnotationWindowMode(WId window, bool desktopMode) {
#if !defined(__linux__)
    Q_UNUSED(window);
    Q_UNUSED(desktopMode);
#else
    if (!window || !detail::IsQtXcbPlatform()) {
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
    int eventBase = 0;
    int errorBase = 0;
    if (!api.shapeQueryExtension(display, &eventBase, &errorBase) || trap.SyncAndCheck()) {
        return;
    }
    const auto targetWin = static_cast<detail::X11Window>(window);
    if (desktopMode) {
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
        api.shapeCombineMask(
            display,
            targetWin,
            detail::kShapeInput,
            0,
            0,
            0UL /*None*/,
            detail::kShapeSet);
    }
    (void)trap.SyncAndRestore();
#endif
}

bool HandleAnnotationNativeEvent(void *, long *, bool) { return false; }

} // namespace MeetingUI::Platform
