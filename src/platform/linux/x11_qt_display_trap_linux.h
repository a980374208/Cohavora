// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <QtGui/QGuiApplication>

#if defined(__linux__)
#include <atomic>
#include <dlfcn.h>
#include <mutex>
#if QT_VERSION < QT_VERSION_CHECK(6, 2, 0)
#include <qpa/qplatformnativeinterface.h>
#endif
#endif

namespace MeetingUI::Platform::detail {

#if defined(__linux__)
inline constexpr int kShapeSet = 0;
inline constexpr int kShapeInput = 2;
inline constexpr int kUnsorted = 0;
inline constexpr int kClientMessage = 33;
inline constexpr long kNetWmStateRemove = 0L;
inline constexpr long kNetWmStateAdd = 1L;
inline constexpr long kNetWmStateSourceApplication = 1L;
inline constexpr long kSubstructureNotifyMask = (1L << 19);
inline constexpr long kSubstructureRedirectMask = (1L << 20);

using DisplayPtr = void *;
using X11Window = unsigned long;
using X11Atom = unsigned long;
using X11Pixmap = unsigned long;

struct X11Rectangle final {
    short x = 0;
    short y = 0;
    unsigned short width = 0;
    unsigned short height = 0;
};

struct X11ErrorEvent final {
    int type;
    DisplayPtr display;
    unsigned long resourceid;
    unsigned long serial;
    unsigned char error_code;
    unsigned char request_code;
    unsigned char minor_code;
};

struct X11ClientMessageEvent final {
    int type;
    unsigned long serial;
    int send_event;
    DisplayPtr display;
    X11Window window;
    X11Atom message_type;
    int format;
    union {
        char b[20];
        short s[10];
        long l[5];
    } data;
};

union X11Event {
    int type;
    X11ClientMessageEvent xclient;
    long pad[24];
};

using XErrorHandlerFn = int (*)(DisplayPtr, X11ErrorEvent *);

struct X11RuntimeApi final {
    using XFlushFn = int (*)(DisplayPtr);
    using XSyncFn = int (*)(DisplayPtr, int);
    using XSetErrorHandlerFn = XErrorHandlerFn (*)(XErrorHandlerFn);
    using XSetTransientForHintFn = int (*)(DisplayPtr, X11Window, X11Window);
    using XDefaultRootWindowFn = X11Window (*)(DisplayPtr);
    using XInternAtomFn = X11Atom (*)(DisplayPtr, const char *, int);
    using XSendEventFn = int (*)(DisplayPtr, X11Window, int, long, void *);
    using XShapeQueryExtensionFn = int (*)(DisplayPtr, int *, int *);
    using XShapeCombineRectanglesFn = void (*)(
        DisplayPtr, X11Window, int, int, int, const void *, int, int, int);
    using XShapeCombineMaskFn = void (*)(
        DisplayPtr, X11Window, int, int, int, X11Pixmap, int);

    void *x11 = nullptr;
    void *xext = nullptr;
    XFlushFn flush = nullptr;
    XSyncFn sync = nullptr;
    XSetErrorHandlerFn setErrorHandler = nullptr;
    XSetTransientForHintFn setTransientForHint = nullptr;
    XDefaultRootWindowFn defaultRootWindow = nullptr;
    XInternAtomFn internAtom = nullptr;
    XSendEventFn sendEvent = nullptr;
    XShapeQueryExtensionFn shapeQueryExtension = nullptr;
    XShapeCombineRectanglesFn shapeCombineRectangles = nullptr;
    XShapeCombineMaskFn shapeCombineMask = nullptr;

    X11RuntimeApi() {
        x11 = dlopen("libX11.so.6", RTLD_LAZY | RTLD_LOCAL);
        if (x11) {
            flush = reinterpret_cast<XFlushFn>(dlsym(x11, "XFlush"));
            sync = reinterpret_cast<XSyncFn>(dlsym(x11, "XSync"));
            setErrorHandler = reinterpret_cast<XSetErrorHandlerFn>(dlsym(x11, "XSetErrorHandler"));
            setTransientForHint = reinterpret_cast<XSetTransientForHintFn>(
                dlsym(x11, "XSetTransientForHint"));
            defaultRootWindow = reinterpret_cast<XDefaultRootWindowFn>(
                dlsym(x11, "XDefaultRootWindow"));
            internAtom = reinterpret_cast<XInternAtomFn>(dlsym(x11, "XInternAtom"));
            sendEvent = reinterpret_cast<XSendEventFn>(dlsym(x11, "XSendEvent"));
        }
        xext = dlopen("libXext.so.6", RTLD_LAZY | RTLD_LOCAL);
        if (xext) {
            shapeQueryExtension = reinterpret_cast<XShapeQueryExtensionFn>(
                dlsym(xext, "XShapeQueryExtension"));
            shapeCombineRectangles = reinterpret_cast<XShapeCombineRectanglesFn>(
                dlsym(xext, "XShapeCombineRectangles"));
            shapeCombineMask = reinterpret_cast<XShapeCombineMaskFn>(
                dlsym(xext, "XShapeCombineMask"));
        }
    }

    bool transientReady() const noexcept {
        return flush && sync && setErrorHandler && setTransientForHint;
    }

    bool ewmhReady() const noexcept {
        return flush && sync && setErrorHandler && defaultRootWindow && internAtom && sendEvent;
    }

    bool shapeReady() const noexcept {
        return flush && sync && setErrorHandler && shapeQueryExtension &&
               shapeCombineRectangles && shapeCombineMask;
    }
};

inline const X11RuntimeApi &GetX11RuntimeApi() {
    static const X11RuntimeApi api;
    return api;
}

inline bool IsQtXcbPlatform() {
    if (!qApp) return false;
    const QString platform = QGuiApplication::platformName().toLower();
    return platform == QLatin1String("xcb") || platform.startsWith(QLatin1String("xcb"));
}

// Reuses Qt's own X11 Display connection (never close it!) so -display / $DISPLAY
// match Qt's window IDs and requests stay serialized on the UI thread.
inline DisplayPtr ResolveQtX11Display() {
    if (!IsQtXcbPlatform()) return nullptr;
#if defined(QT_FEATURE_xcb) && QT_CONFIG(xcb)
#if QT_VERSION >= QT_VERSION_CHECK(6, 2, 0)
    const auto *native = qApp->nativeInterface<QNativeInterface::QX11Application>();
    return native ? static_cast<DisplayPtr>(native->display()) : nullptr;
#else
    auto *native = QGuiApplication::platformNativeInterface();
    return native ? native->nativeResourceForIntegration(QByteArrayLiteral("display")) : nullptr;
#endif
#else
    return nullptr;
#endif
}

// Serializes process-global XSetErrorHandler swaps across all Linux platform
// window helpers so asynchronous window teardown (BadWindow / BadMatch) never
// triggers Xlib's default exit(1) handler.
class ScopedQtX11ErrorTrap final {
public:
    ScopedQtX11ErrorTrap(const X11RuntimeApi &api, DisplayPtr dpy)
        : api_(api), dpy_(dpy), lock_(Mutex()) {
        ErrorFlag().store(0, std::memory_order_release);
        ActiveDisplay().store(dpy_, std::memory_order_release);
        if (api_.setErrorHandler) {
            prev_ = api_.setErrorHandler(&OnError);
            PrevHandler().store(prev_, std::memory_order_release);
        }
    }

    ~ScopedQtX11ErrorTrap() {
        (void)SyncAndRestore();
    }

    ScopedQtX11ErrorTrap(const ScopedQtX11ErrorTrap &) = delete;
    ScopedQtX11ErrorTrap &operator=(const ScopedQtX11ErrorTrap &) = delete;

    bool SyncAndCheck() {
        if (dpy_ && !restored_ && api_.sync) {
            api_.sync(dpy_, 0);
        }
        return ErrorFlag().load(std::memory_order_acquire) != 0;
    }

    bool SyncAndRestore() {
        if (!restored_) {
            if (dpy_ && api_.sync) {
                api_.sync(dpy_, 0);
            }
            if (api_.setErrorHandler) {
                api_.setErrorHandler(prev_);
            }
            ActiveDisplay().store(nullptr, std::memory_order_release);
            PrevHandler().store(nullptr, std::memory_order_release);
            had_error_ = ErrorFlag().load(std::memory_order_acquire) != 0;
            restored_ = true;
            if (lock_.owns_lock()) {
                lock_.unlock();
            }
        }
        return had_error_;
    }

private:
    static std::mutex &Mutex() {
        static std::mutex mu;
        return mu;
    }

    static std::atomic<int> &ErrorFlag() {
        static std::atomic<int> code{0};
        return code;
    }

    static std::atomic<DisplayPtr> &ActiveDisplay() {
        static std::atomic<DisplayPtr> dpy{nullptr};
        return dpy;
    }

    static std::atomic<XErrorHandlerFn> &PrevHandler() {
        static std::atomic<XErrorHandlerFn> fn{nullptr};
        return fn;
    }

    static int OnError(DisplayPtr errDpy, X11ErrorEvent *ev) {
        const DisplayPtr expected = ActiveDisplay().load(std::memory_order_acquire);
        if (expected && errDpy && errDpy != expected) {
            if (const auto prev = PrevHandler().load(std::memory_order_acquire)) {
                return prev(errDpy, ev);
            }
            return 0;
        }
        ErrorFlag().store((ev && ev->error_code) ? ev->error_code : 1, std::memory_order_release);
        return 0;
    }

    const X11RuntimeApi &api_;
    DisplayPtr dpy_ = nullptr;
    std::unique_lock<std::mutex> lock_;
    XErrorHandlerFn prev_ = nullptr;
    bool had_error_ = false;
    bool restored_ = false;
};
#endif

} // namespace MeetingUI::Platform::detail
