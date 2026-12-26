// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/share_overlay_support.h"
#include "src/platform/linux/x11_qt_display_trap_linux.h"

#include <QtGui/QGuiApplication>
#if defined(__linux__)
#include <dlfcn.h>
#endif

namespace MeetingUI::Platform {
namespace {

#if defined(__linux__)
constexpr detail::X11Atom kXaWmTransientFor = 68UL; // XA_WM_TRANSIENT_FOR

using XDeletePropertyFn = int (*)(detail::DisplayPtr, detail::X11Window, detail::X11Atom);

XDeletePropertyFn ResolveXDeleteProperty(const detail::X11RuntimeApi &api) {
    static const XDeletePropertyFn fn = api.x11
        ? reinterpret_cast<XDeletePropertyFn>(dlsym(api.x11, "XDeleteProperty"))
        : nullptr;
    return fn;
}

void SetX11TransientOwner(WId overlayWindow, WId ownerWindow) {
    if (!overlayWindow || !ownerWindow || overlayWindow == ownerWindow) return;
    if (!SupportsInteractiveFloatingOverlay()) return;
    const auto &api = detail::GetX11RuntimeApi();
    if (!api.transientReady()) return;
    if (auto *display = detail::ResolveQtX11Display()) {
        detail::ScopedQtX11ErrorTrap trap(api, display);
        api.setTransientForHint(
            display,
            static_cast<detail::X11Window>(overlayWindow),
            static_cast<detail::X11Window>(ownerWindow));
        (void)trap.SyncAndRestore();
    }
}

void ClearX11TransientOwner(WId overlayWindow) {
    if (!overlayWindow || !SupportsInteractiveFloatingOverlay()) return;
    const auto &api = detail::GetX11RuntimeApi();
    if (!api.flush || !api.sync || !api.setErrorHandler) return;
    const auto deleteProperty = ResolveXDeleteProperty(api);
    if (!deleteProperty) return;
    if (auto *display = detail::ResolveQtX11Display()) {
        detail::ScopedQtX11ErrorTrap trap(api, display);
        (void)deleteProperty(
            display,
            static_cast<detail::X11Window>(overlayWindow),
            kXaWmTransientFor);
        api.flush(display);
        (void)trap.SyncAndRestore();
    }
}
#endif

} // namespace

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

void SetWindowTopMostNoRecreate(WId window, bool topMost) {
#if !defined(__linux__)
    Q_UNUSED(window);
    Q_UNUSED(topMost);
#else
    if (!window || !SupportsInteractiveFloatingOverlay()) {
        return;
    }
    const auto &api = detail::GetX11RuntimeApi();
    if (!api.ewmhReady()) {
        return;
    }
    auto *display = detail::ResolveQtX11Display();
    if (!display) {
        return;
    }
    detail::ScopedQtX11ErrorTrap trap(api, display);
    const auto rootWin = api.defaultRootWindow(display);
    const auto netWmState = api.internAtom(display, "_NET_WM_STATE", 0);
    const auto netWmStateAbove = api.internAtom(display, "_NET_WM_STATE_ABOVE", 0);
    if (!rootWin || !netWmState || !netWmStateAbove || trap.SyncAndCheck()) {
        return;
    }
    detail::X11Event ev{};
    ev.xclient.type = detail::kClientMessage;
    ev.xclient.serial = 0;
    ev.xclient.send_event = 1;
    ev.xclient.display = display;
    ev.xclient.window = static_cast<detail::X11Window>(window);
    ev.xclient.message_type = netWmState;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = topMost ? detail::kNetWmStateAdd : detail::kNetWmStateRemove;
    ev.xclient.data.l[1] = static_cast<long>(netWmStateAbove);
    ev.xclient.data.l[2] = 0L;
    ev.xclient.data.l[3] = detail::kNetWmStateSourceApplication;
    ev.xclient.data.l[4] = 0L;
    (void)api.sendEvent(
        display,
        rootWin,
        0,
        detail::kSubstructureRedirectMask | detail::kSubstructureNotifyMask,
        &ev);
    api.flush(display);
    (void)trap.SyncAndRestore();
#endif
}

bool SupportsInteractiveFloatingOverlay() {
    const QString platform = QGuiApplication::platformName().toLower();
#if defined(__APPLE__)
    return !platform.contains(QStringLiteral("offscreen")) &&
        !platform.contains(QStringLiteral("minimal"));
#elif defined(__linux__)
    return platform == QLatin1String("xcb") || platform.startsWith(QLatin1String("xcb"));
#else
    Q_UNUSED(platform);
    return false;
#endif
}

void ApplyOwnedInteractiveOverlayWindow(WId overlayWindow, WId ownerWindow) {
#if defined(__linux__)
    SetX11TransientOwner(overlayWindow, ownerWindow);
#else
    Q_UNUSED(overlayWindow);
    Q_UNUSED(ownerWindow);
#endif
}

void RaiseOwnedInteractiveOverlayAboveOwner(WId overlayWindow, WId ownerWindow) {
#if defined(__linux__)
    SetX11TransientOwner(overlayWindow, ownerWindow);
#else
    Q_UNUSED(overlayWindow);
    Q_UNUSED(ownerWindow);
#endif
}

void DetachOwnedInteractiveOverlayOwner(WId overlayWindow) {
#if defined(__linux__)
    ClearX11TransientOwner(overlayWindow);
#else
    Q_UNUSED(overlayWindow);
#endif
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
