// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/linux/danmaku_overlay_support_linux.h"

#include <QtCore/QString>
#include <QtGui/QGuiApplication>

#if defined(__linux__)
#include <dlfcn.h>
#endif

namespace MeetingUI::Platform {
namespace {

#if defined(__linux__)
constexpr int kShapeSet = 0;
constexpr int kShapeInput = 2;
constexpr int kUnsorted = 0;

struct X11ShapeApi final {
    using DisplayPtr = void *;
    using X11Window = unsigned long;
    using XOpenDisplayFn = DisplayPtr (*)(const char *);
    using XCloseDisplayFn = int (*)(DisplayPtr);
    using XFlushFn = int (*)(DisplayPtr);
    using XSetTransientForHintFn = int (*)(DisplayPtr, X11Window, X11Window);
    using XShapeQueryExtensionFn = int (*)(DisplayPtr, int *, int *);
    using XShapeCombineRectanglesFn = void (*)(
        DisplayPtr,
        X11Window,
        int,
        int,
        int,
        void *,
        int,
        int,
        int);

    void *x11 = nullptr;
    void *xext = nullptr;
    XOpenDisplayFn openDisplay = nullptr;
    XCloseDisplayFn closeDisplay = nullptr;
    XFlushFn flush = nullptr;
    XSetTransientForHintFn setTransientForHint = nullptr;
    XShapeQueryExtensionFn shapeQueryExtension = nullptr;
    XShapeCombineRectanglesFn shapeCombineRectangles = nullptr;

    X11ShapeApi() {
        x11 = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
        xext = dlopen("libXext.so.6", RTLD_LAZY | RTLD_LOCAL);
        if (x11 && xext) {
            openDisplay = reinterpret_cast<XOpenDisplayFn>(dlsym(x11, "XOpenDisplay"));
            closeDisplay = reinterpret_cast<XCloseDisplayFn>(dlsym(x11, "XCloseDisplay"));
            flush = reinterpret_cast<XFlushFn>(dlsym(x11, "XFlush"));
            setTransientForHint = reinterpret_cast<XSetTransientForHintFn>(
                dlsym(x11, "XSetTransientForHint"));
            shapeQueryExtension = reinterpret_cast<XShapeQueryExtensionFn>(
                dlsym(xext, "XShapeQueryExtension"));
            shapeCombineRectangles = reinterpret_cast<XShapeCombineRectanglesFn>(
                dlsym(xext, "XShapeCombineRectangles"));
        }
    }

    bool ready() const noexcept {
        return openDisplay && closeDisplay && shapeQueryExtension && shapeCombineRectangles;
    }
};

const X11ShapeApi &GetX11ShapeApi() {
    static const X11ShapeApi api;
    return api;
}

struct ThreadX11Display final {
    X11ShapeApi::DisplayPtr display = nullptr;
    X11ShapeApi::XCloseDisplayFn closeFn = nullptr;
    ~ThreadX11Display() {
        if (display && closeFn) {
            closeFn(display);
        }
    }
};

X11ShapeApi::DisplayPtr AcquireThreadX11Display(const X11ShapeApi &api) {
    thread_local ThreadX11Display cached;
    if (!cached.display && api.ready()) {
        cached.display = api.openDisplay(nullptr);
        cached.closeFn = api.closeDisplay;
    }
    return cached.display;
}
#endif

} // namespace

DanmakuLinuxBackend DetectDanmakuLinuxBackend() {
    const QString platform = QGuiApplication::platformName().toLower();
    if (platform.contains(QStringLiteral("wayland"))) {
        return DanmakuLinuxBackend::WaylandInWindowStrip;
    }
    if (platform == QLatin1String("xcb") || platform.startsWith(QLatin1String("xcb"))) {
        return DanmakuLinuxBackend::X11PassThrough;
    }
    return DanmakuLinuxBackend::HeadlessStripFallback;
}

bool ApplyX11DanmakuOverlayMode(WId overlayWindow, WId ownerWindow) {
#if !defined(__linux__)
    Q_UNUSED(overlayWindow);
    Q_UNUSED(ownerWindow);
    return false;
#else
    if (!overlayWindow || DetectDanmakuLinuxBackend() != DanmakuLinuxBackend::X11PassThrough) {
        return false;
    }

    const X11ShapeApi &api = GetX11ShapeApi();
    if (!api.ready()) {
        return false;
    }

    X11ShapeApi::DisplayPtr display = AcquireThreadX11Display(api);
    if (!display) {
        return false;
    }

    const auto targetWin = static_cast<X11ShapeApi::X11Window>(overlayWindow);
    const auto ownerWin = static_cast<X11ShapeApi::X11Window>(ownerWindow);

    if (ownerWin != 0 && ownerWin != targetWin && api.setTransientForHint) {
        api.setTransientForHint(display, targetWin, ownerWin);
    }

    int eventBase = 0;
    int errorBase = 0;
    const bool shapeOk = api.shapeQueryExtension(display, &eventBase, &errorBase) != 0;
    if (shapeOk) {
        api.shapeCombineRectangles(
            display,
            targetWin,
            kShapeInput,
            0,
            0,
            nullptr,
            0,
            kShapeSet,
            kUnsorted);
    }

    if (api.flush) {
        api.flush(display);
    }
    return shapeOk;
#endif
}

} // namespace MeetingUI::Platform
