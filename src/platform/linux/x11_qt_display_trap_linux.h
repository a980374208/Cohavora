// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#if !defined(COHAVORA_X11_TRAP_NO_QT)
#include <QtCore/QByteArray>
#include <QtCore/QCoreApplication>
#include <QtCore/QString>
#include <QtCore/QThread>
#include <QtGui/QGuiApplication>
#endif

#if defined(__linux__)
#include <atomic>
#include <dlfcn.h>
#include <mutex>
#if !defined(COHAVORA_X11_TRAP_NO_QT)
#if QT_VERSION < QT_VERSION_CHECK(6, 2, 0)
#include <qpa/qplatformnativeinterface.h>
#endif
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
using XSetErrorHandlerFn = XErrorHandlerFn (*)(XErrorHandlerFn);

struct ProcessX11ErrorTrapState final {
    std::recursive_mutex mutex;
    std::atomic<DisplayPtr> activeDisplay{nullptr};
    std::atomic<int> errorCode{0};
    std::atomic<XErrorHandlerFn> prevHandler{nullptr};
    int depth = 0; // Protected by mutex.
    bool handlerInstalled = false; // Protected by mutex.
};

#if defined(__GNUC__) || defined(__clang__)
__attribute__((visibility("default")))
#endif
inline ProcessX11ErrorTrapState &GetProcessX11ErrorTrapState() noexcept {
    static ProcessX11ErrorTrapState state;
    return state;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((visibility("default")))
#endif
inline int ProcessX11ErrorHandler(DisplayPtr errDpy, X11ErrorEvent *ev) {
    auto &state = GetProcessX11ErrorTrapState();
    const DisplayPtr expected = state.activeDisplay.load(std::memory_order_acquire);
    if (expected && errDpy && errDpy != expected) {
        const XErrorHandlerFn prev = state.prevHandler.load(std::memory_order_acquire);
        if (prev && prev != &ProcessX11ErrorHandler) {
            // Break mutual-recursion cycles if an external library's handler chains back into us.
            thread_local bool inForward = false;
            if (!inForward) {
                struct ForwardGuard final {
                    bool &flag;
                    ~ForwardGuard() { flag = false; }
                };
                inForward = true;
                ForwardGuard guard{inForward};
                return prev(errDpy, ev);
            }
        }
        return 0;
    }
    state.errorCode.store((ev && ev->error_code) ? ev->error_code : 1, std::memory_order_release);
    return 0;
}

// Single process-wide RAII XSetErrorHandler guard shared by both Qt UI X11 helpers
// and non-Qt X11 capture threads so concurrent traps serialize cleanly and never
// build self- or mutual-recursion rings in PrevHandler.
class ProcessX11ErrorTrapGuard final {
public:
    ProcessX11ErrorTrapGuard(XSetErrorHandlerFn setErrorHandlerFn, DisplayPtr dpy)
        : setErrorHandler_(setErrorHandlerFn)
        , lock_(GetProcessX11ErrorTrapState().mutex) {
        auto &state = GetProcessX11ErrorTrapState();
        if (state.depth > 0) {
            savedDisplay_ = state.activeDisplay.load(std::memory_order_relaxed);
            savedErrorCode_ = state.errorCode.load(std::memory_order_relaxed);
        }
        state.errorCode.store(0, std::memory_order_release);
        state.activeDisplay.store(dpy, std::memory_order_release);
        if (!state.handlerInstalled && setErrorHandler_) {
            state.prevHandler.store(nullptr, std::memory_order_release);
            XErrorHandlerFn prev = setErrorHandler_(&ProcessX11ErrorHandler);
            if (prev == &ProcessX11ErrorHandler) {
                prev = nullptr;
            }
            installedPrev_ = prev;
            state.prevHandler.store(prev, std::memory_order_release);
            state.handlerInstalled = true;
            installedHandler_ = true;
        }
        ++state.depth;
    }

    ~ProcessX11ErrorTrapGuard() {
        (void)release();
    }

    ProcessX11ErrorTrapGuard(const ProcessX11ErrorTrapGuard &) = delete;
    ProcessX11ErrorTrapGuard &operator=(const ProcessX11ErrorTrapGuard &) = delete;

    bool hasError() const noexcept {
        if (released_) {
            return hadError_;
        }
        return GetProcessX11ErrorTrapState().errorCode.load(std::memory_order_acquire) != 0;
    }

    void resetError() noexcept {
        hadError_ = false;
        if (!released_) {
            GetProcessX11ErrorTrapState().errorCode.store(0, std::memory_order_release);
        }
    }

    bool release() {
        if (!released_) {
            auto &state = GetProcessX11ErrorTrapState();
            hadError_ = state.errorCode.load(std::memory_order_acquire) != 0;
            if (state.depth > 0) {
                --state.depth;
            }
            if (installedHandler_) {
                if (setErrorHandler_) {
                    (void)setErrorHandler_(installedPrev_);
                }
                state.handlerInstalled = false;
                state.prevHandler.store(nullptr, std::memory_order_release);
            }
            if (state.depth == 0) {
                state.activeDisplay.store(nullptr, std::memory_order_release);
            } else {
                state.activeDisplay.store(savedDisplay_, std::memory_order_release);
                state.errorCode.store(savedErrorCode_, std::memory_order_release);
            }
            released_ = true;
            if (lock_.owns_lock()) {
                lock_.unlock();
            }
        }
        return hadError_;
    }

private:
    XSetErrorHandlerFn setErrorHandler_ = nullptr;
    std::unique_lock<std::recursive_mutex> lock_;
    XErrorHandlerFn installedPrev_ = nullptr;
    DisplayPtr savedDisplay_ = nullptr;
    int savedErrorCode_ = 0;
    bool installedHandler_ = false;
    bool hadError_ = false;
    bool released_ = false;
};

#if !defined(COHAVORA_X11_TRAP_NO_QT)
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
    auto *guiApp = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    if (!guiApp) return false;
    const QString platform = QGuiApplication::platformName().toLower();
    return platform == QLatin1String("xcb") || platform.startsWith(QLatin1String("xcb"));
}

// Reuses Qt's own X11 Display connection (never close it!) so -display / $DISPLAY
// match Qt's window IDs and requests stay serialized on the UI thread.
inline DisplayPtr ResolveQtX11Display() {
    auto *app = QCoreApplication::instance();
    if (!app || QThread::currentThread() != app->thread()) return nullptr;
    if (!IsQtXcbPlatform()) return nullptr;
#if QT_VERSION >= QT_VERSION_CHECK(6, 2, 0)
#if defined(QT_FEATURE_xcb) && QT_CONFIG(xcb)
    auto *guiApp = qobject_cast<QGuiApplication *>(app);
    const auto *native = guiApp ? guiApp->nativeInterface<QNativeInterface::QX11Application>() : nullptr;
    return native ? static_cast<DisplayPtr>(native->display()) : nullptr;
#else
    return nullptr;
#endif
#else
    auto *native = QGuiApplication::platformNativeInterface();
    return native ? native->nativeResourceForIntegration(QByteArrayLiteral("display")) : nullptr;
#endif
}

// Serializes process-global XSetErrorHandler swaps across all Linux platform
// window helpers so asynchronous window teardown (BadWindow / BadMatch) never
// triggers Xlib's default exit(1) handler.
class ScopedQtX11ErrorTrap final {
public:
    ScopedQtX11ErrorTrap(const X11RuntimeApi &api, DisplayPtr dpy)
        : api_(api), dpy_(dpy), trap_(api_.setErrorHandler, dpy_) {}

    ~ScopedQtX11ErrorTrap() {
        (void)SyncAndRestore();
    }

    ScopedQtX11ErrorTrap(const ScopedQtX11ErrorTrap &) = delete;
    ScopedQtX11ErrorTrap &operator=(const ScopedQtX11ErrorTrap &) = delete;

    bool SyncAndCheck() {
        if (restored_) {
            return had_error_;
        }
        if (dpy_ && api_.sync) {
            api_.sync(dpy_, 0);
        }
        return trap_.hasError();
    }

    bool SyncAndRestore() {
        if (!restored_) {
            if (dpy_ && api_.sync) {
                api_.sync(dpy_, 0);
            }
            had_error_ = trap_.release();
            restored_ = true;
        }
        return had_error_;
    }

private:
    const X11RuntimeApi &api_;
    DisplayPtr dpy_ = nullptr;
    ProcessX11ErrorTrapGuard trap_;
    bool had_error_ = false;
    bool restored_ = false;
};
#endif // !defined(COHAVORA_X11_TRAP_NO_QT)
#endif

} // namespace MeetingUI::Platform::detail
