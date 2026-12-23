// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QString>
#include <QtGui/qwindowdefs.h>

#include <cstdint>
#include <functional>
#include <memory>

namespace MeetingUI::Platform {

// Cross-platform capability probe for screen-share floating overlays.
// Future macOS support should implement share_overlay_support_mac.mm against
// this contract using NSWindow.sharingType = .none and ScreenCaptureKit.
struct ShareOverlayCapabilities {
    bool excludeFromCapture = false;
    bool topEdgeFloatingDock = false;
    bool screenRegionBorder = false;
    bool windowRegionBorder = false;
    bool nativeNoActivateTopMost = false;
};

ShareOverlayCapabilities QueryShareOverlayCapabilities();

// Excludes or restores a local window from desktop/window capture where
// natively supported (Windows 10 2004+ WDA_EXCLUDEFROMCAPTURE). Must NOT be
// applied to AnnotationOverlayWindow so remote peers continue seeing ink.
bool SetWindowExcludeFromCapture(WId window, bool exclude);

// Applies non-activating topmost tool-window styling without recreating HWND.
void ApplyFloatingOverlayWindowStyle(WId window, bool noActivate, bool topMost);
void SetWindowTopMostNoRecreate(WId window, bool topMost);

// Interactive floating tool-window overlay support (e.g., compact video pager
// pill above native DX11/OpenGL subsurfaces). Returns false on platforms that
// cannot position client-side tool windows (such as Wayland or headless).
bool SupportsInteractiveFloatingOverlay();
void ApplyOwnedInteractiveOverlayWindow(WId overlayWindow, WId ownerWindow);
void RaiseOwnedInteractiveOverlayAboveOwner(WId overlayWindow, WId ownerWindow);
void DetachOwnedInteractiveOverlayOwner(WId overlayWindow);

struct TrackedWindowBounds {
    bool operator==(const TrackedWindowBounds &) const = default;
    bool valid = false;
    bool minimized = false;
    bool visible = false;
    int physicalLeft = 0;
    int physicalTop = 0;
    int physicalWidth = 0;
    int physicalHeight = 0;
};

TrackedWindowBounds QueryTrackedWindowBounds(intptr_t nativeWindowId);

struct PhysicalMonitorBounds {
    bool valid = false;
    int physicalLeft = 0;
    int physicalTop = 0;
    int physicalWidth = 0;
    int physicalHeight = 0;
};

PhysicalMonitorBounds QueryMonitorPhysicalBounds(const QString &screenName);

class WindowBoundsWatcher {
public:
    virtual ~WindowBoundsWatcher() = default;
};

// Event-driven watcher for tracked shared-window geometry/visibility changes.
std::unique_ptr<WindowBoundsWatcher> CreateWindowBoundsWatcher(
    intptr_t nativeWindowId,
    std::function<void()> onChanged);

// Native click-through border indicator for the active or paused share region.
class ShareBorderOverlay {
public:
    virtual ~ShareBorderOverlay() = default;
    virtual void setGeometryPhysical(int x, int y, int width, int height) = 0;
    virtual void setColor(std::uint32_t argb) = 0;
    virtual void setVisible(bool visible) = 0;
};

std::unique_ptr<ShareBorderOverlay> CreateShareBorderOverlay();

} // namespace MeetingUI::Platform
