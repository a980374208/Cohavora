// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/share_overlay_support.h"

namespace MeetingUI::Platform {

ShareOverlayCapabilities QueryShareOverlayCapabilities() {
    // Wayland xdg-desktop-portal / PipeWire does not provide client-side
    // top-edge global docking, capture-exclusion affinity, or border overlays.
    return {};
}

bool SetWindowExcludeFromCapture(WId, bool) {
    return false;
}

void ApplyFloatingOverlayWindowStyle(WId, bool, bool) {
}

void SetWindowTopMostNoRecreate(WId, bool) {
}

TrackedWindowBounds QueryTrackedWindowBounds(intptr_t) {
    return {};
}

PhysicalMonitorBounds QueryMonitorPhysicalBounds(const QString &) {
    return {};
}

std::unique_ptr<WindowBoundsWatcher> CreateWindowBoundsWatcher(
    intptr_t,
    std::function<void()>) {
    return {};
}

std::unique_ptr<ShareBorderOverlay> CreateShareBorderOverlay() {
    return {};
}

} // namespace MeetingUI::Platform
