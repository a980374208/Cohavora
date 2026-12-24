// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/share_overlay_support.h"

#include <QtGui/QGuiApplication>

#if defined(__linux__)
#include <dlfcn.h>
#if QT_VERSION < QT_VERSION_CHECK(6, 2, 0)
#include <qpa/qplatformnativeinterface.h>
#endif
#endif

namespace MeetingUI::Platform {
namespace {

#if defined(__linux__)
struct X11TransientApi final {
    using DisplayPtr = void *;
    using X11Window = unsigned long;
    using XFlushFn = int (*)(DisplayPtr);
    using XSetTransientForHintFn = int (*)(DisplayPtr, X11Window, X11Window);

    void *x11 = nullptr;
    XFlushFn flush = nullptr;
    XSetTransientForHintFn setTransientForHint = nullptr;

    X11TransientApi() {
        x11 = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
        if (!x11) return;
        flush = reinterpret_cast<XFlushFn>(dlsym(x11, "XFlush"));
        setTransientForHint = reinterpret_cast<XSetTransientForHintFn>(
            dlsym(x11, "XSetTransientForHint"));
    }

    bool ready() const noexcept {
        return flush && setTransientForHint;
    }
};

const X11TransientApi &GetX11TransientApi() {
    static const X11TransientApi api;
    return api;
}

X11TransientApi::DisplayPtr ResolveQtX11Display() {
    if (!qApp) return nullptr;
#if defined(QT_FEATURE_xcb) && QT_CONFIG(xcb)
#if QT_VERSION >= QT_VERSION_CHECK(6, 2, 0)
    const auto *native = qApp->nativeInterface<QNativeInterface::QX11Application>();
    return native ? static_cast<X11TransientApi::DisplayPtr>(native->display()) : nullptr;
#else
    auto *native = QGuiApplication::platformNativeInterface();
    return native ? native->nativeResourceForIntegration(QByteArrayLiteral("display")) : nullptr;
#endif
#else
    return nullptr;
#endif
}

void SetX11TransientOwner(WId overlayWindow, WId ownerWindow) {
    if (!overlayWindow || !ownerWindow || overlayWindow == ownerWindow) return;
    if (!SupportsInteractiveFloatingOverlay()) return;
    const auto &api = GetX11TransientApi();
    if (!api.ready()) return;
    // Reuse Qt's own X11 Display connection (never close it) so -display and
    // $DISPLAY mismatches cannot target the wrong X server or race requests.
    if (auto *display = ResolveQtX11Display()) {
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
