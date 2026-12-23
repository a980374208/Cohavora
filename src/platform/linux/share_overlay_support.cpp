// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/share_overlay_support.h"

#include <QtGui/QGuiApplication>

#if defined(__linux__)
#include <dlfcn.h>
#endif

namespace MeetingUI::Platform {
namespace {

#if defined(__linux__)
struct X11TransientApi final {
    using DisplayPtr = void *;
    using X11Window = unsigned long;
    using XOpenDisplayFn = DisplayPtr (*)(const char *);
    using XCloseDisplayFn = int (*)(DisplayPtr);
    using XFlushFn = int (*)(DisplayPtr);
    using XSetTransientForHintFn = int (*)(DisplayPtr, X11Window, X11Window);

    void *x11 = nullptr;
    XOpenDisplayFn openDisplay = nullptr;
    XCloseDisplayFn closeDisplay = nullptr;
    XFlushFn flush = nullptr;
    XSetTransientForHintFn setTransientForHint = nullptr;

    X11TransientApi() {
        x11 = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
        if (!x11) return;
        openDisplay = reinterpret_cast<XOpenDisplayFn>(dlsym(x11, "XOpenDisplay"));
        closeDisplay = reinterpret_cast<XCloseDisplayFn>(dlsym(x11, "XCloseDisplay"));
        flush = reinterpret_cast<XFlushFn>(dlsym(x11, "XFlush"));
        setTransientForHint = reinterpret_cast<XSetTransientForHintFn>(
            dlsym(x11, "XSetTransientForHint"));
    }

    bool ready() const noexcept {
        return openDisplay && closeDisplay && flush && setTransientForHint;
    }
};

const X11TransientApi &GetX11TransientApi() {
    static const X11TransientApi api;
    return api;
}

struct ThreadX11Display final {
    X11TransientApi::DisplayPtr display = nullptr;
    X11TransientApi::XCloseDisplayFn closeFn = nullptr;
    ~ThreadX11Display() {
        if (display && closeFn) {
            closeFn(display);
        }
    }
};

X11TransientApi::DisplayPtr AcquireThreadX11Display(const X11TransientApi &api) {
    thread_local ThreadX11Display cached;
    if (!cached.display && api.ready()) {
        cached.display = api.openDisplay(nullptr);
        cached.closeFn = api.closeDisplay;
    }
    return cached.display;
}

void SetX11TransientOwner(WId overlayWindow, WId ownerWindow) {
    if (!overlayWindow || !ownerWindow || overlayWindow == ownerWindow) return;
    if (!SupportsInteractiveFloatingOverlay()) return;
    const auto &api = GetX11TransientApi();
    if (!api.ready()) return;
    if (auto *display = AcquireThreadX11Display(api)) {
        api.setTransientForHint(
            display,
            static_cast<X11TransientApi::X11Window>(overlayWindow),
            static_cast<X11TransientApi::X11Window>(ownerWindow));
        api.flush(display);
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

void SetWindowTopMostNoRecreate(WId, bool) {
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

void DetachOwnedInteractiveOverlayOwner(WId) {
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
