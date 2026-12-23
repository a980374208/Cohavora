// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/share_overlay_support.h"

#include <QtGui/QGuiApplication>

#include <windows.h>
#include <dwmapi.h>

#include <algorithm>
#include <array>
#include <mutex>
#include <unordered_map>

namespace MeetingUI::Platform {
namespace {

constexpr DWORD kWdaNone = 0x00000000;
constexpr DWORD kWdaExcludeFromCapture = 0x00000011;
constexpr int kBorderThicknessPx = 4;
constexpr wchar_t kBorderWindowClassName[] = L"CohavoraShareBorderEdge";

bool IsWindows10Version2004OrNewer() {
    static const bool supported = []() {
        using RtlGetVersionFn = LONG(WINAPI *)(OSVERSIONINFOW *);
        const auto ntdll = GetModuleHandleW(L"ntdll.dll");
        const auto getVersion = ntdll
            ? reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"))
            : nullptr;
        if (!getVersion) return false;
        OSVERSIONINFOW info{};
        info.dwOSVersionInfoSize = sizeof(info);
        if (getVersion(&info) < 0) return false;
        return info.dwMajorVersion > 10 ||
            (info.dwMajorVersion == 10 && info.dwBuildNumber >= 19041);
    }();
    return supported;
}

class ScopedPerMonitorDpiAwareness final {
public:
    ScopedPerMonitorDpiAwareness() {
        using SetCtxFn = DPI_AWARENESS_CONTEXT(WINAPI *)(DPI_AWARENESS_CONTEXT);
        static const auto setCtx = []() -> SetCtxFn {
            const auto user32 = GetModuleHandleW(L"user32.dll");
            return user32
                ? reinterpret_cast<SetCtxFn>(GetProcAddress(user32, "SetThreadDpiAwarenessContext"))
                : nullptr;
        }();
        if (setCtx) {
            previous_ = setCtx(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        }
    }

    ~ScopedPerMonitorDpiAwareness() {
        if (!previous_) return;
        using SetCtxFn = DPI_AWARENESS_CONTEXT(WINAPI *)(DPI_AWARENESS_CONTEXT);
        static const auto setCtx = []() -> SetCtxFn {
            const auto user32 = GetModuleHandleW(L"user32.dll");
            return user32
                ? reinterpret_cast<SetCtxFn>(GetProcAddress(user32, "SetThreadDpiAwarenessContext"))
                : nullptr;
        }();
        if (setCtx) {
            setCtx(previous_);
        }
    }

    ScopedPerMonitorDpiAwareness(const ScopedPerMonitorDpiAwareness &) = delete;
    ScopedPerMonitorDpiAwareness &operator=(const ScopedPerMonitorDpiAwareness &) = delete;

private:
    DPI_AWARENESS_CONTEXT previous_ = nullptr;
};

struct WatcherEntry {
    HWND target = nullptr;
    std::function<void()> callback;
};

std::mutex &WatcherMutex() {
    static std::mutex mutex;
    return mutex;
}

std::unordered_map<HWINEVENTHOOK, WatcherEntry *> &WatcherMap() {
    static std::unordered_map<HWINEVENTHOOK, WatcherEntry *> map;
    return map;
}

void CALLBACK WinEventCallback(
    HWINEVENTHOOK hook,
    DWORD event,
    HWND hwnd,
    LONG idObject,
    LONG idChild,
    DWORD,
    DWORD) {
    if (!hwnd || idObject != OBJID_WINDOW || idChild != CHILDID_SELF) return;
    switch (event) {
    case EVENT_SYSTEM_MOVESIZESTART:
    case EVENT_SYSTEM_MOVESIZEEND:
    case EVENT_SYSTEM_MINIMIZESTART:
    case EVENT_SYSTEM_MINIMIZEEND:
    case EVENT_OBJECT_DESTROY:
    case EVENT_OBJECT_SHOW:
    case EVENT_OBJECT_HIDE:
    case EVENT_OBJECT_LOCATIONCHANGE:
        break;
    default:
        return;
    }

    std::function<void()> cb;
    {
        std::lock_guard lock(WatcherMutex());
        const auto it = WatcherMap().find(hook);
        if (it == WatcherMap().end() || !it->second || it->second->target != hwnd) {
            return;
        }
        cb = it->second->callback;
    }
    if (cb) {
        cb();
    }
}

class WinWindowBoundsWatcher final : public WindowBoundsWatcher {
public:
    WinWindowBoundsWatcher(HWND target, std::function<void()> onChanged) {
        entry_ = std::make_unique<WatcherEntry>();
        entry_->target = target;
        entry_->callback = std::move(onChanged);

        DWORD pid = 0;
        GetWindowThreadProcessId(target, &pid);
        if (!pid) return;

        // Two narrow hooks avoid installing a process-wide broad listener while
        // covering move/size, minimize/restore, show/hide, and destruction.
        hookSystem_ = SetWinEventHook(
            EVENT_SYSTEM_MOVESIZESTART,
            EVENT_SYSTEM_MINIMIZEEND,
            nullptr,
            WinEventCallback,
            pid,
            0,
            WINEVENT_OUTOFCONTEXT);
        hookObject_ = SetWinEventHook(
            EVENT_OBJECT_DESTROY,
            EVENT_OBJECT_LOCATIONCHANGE,
            nullptr,
            WinEventCallback,
            pid,
            0,
            WINEVENT_OUTOFCONTEXT);

        std::lock_guard lock(WatcherMutex());
        if (hookSystem_) WatcherMap()[hookSystem_] = entry_.get();
        if (hookObject_) WatcherMap()[hookObject_] = entry_.get();
    }

    bool installed() const { return hookSystem_ && hookObject_; }

    ~WinWindowBoundsWatcher() override {
        {
            std::lock_guard lock(WatcherMutex());
            if (hookSystem_) WatcherMap().erase(hookSystem_);
            if (hookObject_) WatcherMap().erase(hookObject_);
        }
        if (hookSystem_) UnhookWinEvent(hookSystem_);
        if (hookObject_) UnhookWinEvent(hookObject_);
    }

private:
    std::unique_ptr<WatcherEntry> entry_;
    HWINEVENTHOOK hookSystem_ = nullptr;
    HWINEVENTHOOK hookObject_ = nullptr;
};

LRESULT CALLBACK BorderEdgeWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        if (hdc) {
            const COLORREF color = static_cast<COLORREF>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            RECT rc{};
            GetClientRect(hwnd, &rc);
            SetDCBrushColor(hdc, color);
            FillRect(hdc, &rc, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            EndPaint(hwnd, &ps);
        }
        return 0;
    }
    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

ATOM EnsureBorderWindowClass() {
    static const ATOM atom = []() -> ATOM {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = BorderEdgeWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kBorderWindowClassName;
        return RegisterClassExW(&wc);
    }();
    return atom;
}

class WinShareBorderOverlay final : public ShareBorderOverlay {
public:
    WinShareBorderOverlay() {
        if (!EnsureBorderWindowClass()) return;
        const ScopedPerMonitorDpiAwareness dpi;
        const HINSTANCE hinst = GetModuleHandleW(nullptr);
        const DWORD exStyle = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW |
            WS_EX_NOACTIVATE | WS_EX_TOPMOST;
        for (auto &edge : edges_) {
            edge = CreateWindowExW(
                exStyle,
                kBorderWindowClassName,
                L"",
                WS_POPUP,
                0, 0, 1, 1,
                nullptr,
                nullptr,
                hinst,
                nullptr);
            if (!edge) continue;
            SetWindowLongPtrW(edge, GWLP_USERDATA, static_cast<LONG_PTR>(colorRef_));
            SetLayeredWindowAttributes(edge, 0, alpha_, LWA_ALPHA);
            SetWindowExcludeFromCapture(reinterpret_cast<WId>(edge), true);
        }
    }

    ~WinShareBorderOverlay() override {
        for (auto &edge : edges_) {
            if (edge) {
                DestroyWindow(edge);
                edge = nullptr;
            }
        }
    }

    void setGeometryPhysical(int x, int y, int width, int height) override {
        if (x_ == x && y_ == y && width_ == width && height_ == height) return;
        x_ = x;
        y_ = y;
        width_ = width;
        height_ = height;
        applyGeometry();
    }

    void setColor(std::uint32_t argb) override {
        const std::uint8_t nextAlpha = static_cast<std::uint8_t>((argb >> 24) & 0xffu);
        const std::uint8_t r = static_cast<std::uint8_t>((argb >> 16) & 0xffu);
        const std::uint8_t g = static_cast<std::uint8_t>((argb >> 8) & 0xffu);
        const std::uint8_t b = static_cast<std::uint8_t>(argb & 0xffu);
        const COLORREF nextColor = RGB(r, g, b);
        const BYTE resolvedAlpha = nextAlpha == 0 ? BYTE(235) : nextAlpha;
        if (nextColor == colorRef_ && resolvedAlpha == alpha_) return;
        colorRef_ = nextColor;
        alpha_ = resolvedAlpha;
        for (HWND edge : edges_) {
            if (!edge) continue;
            SetWindowLongPtrW(edge, GWLP_USERDATA, static_cast<LONG_PTR>(colorRef_));
            SetLayeredWindowAttributes(edge, 0, alpha_, LWA_ALPHA);
            InvalidateRect(edge, nullptr, FALSE);
        }
    }

    void setVisible(bool visible) override {
        if (visible_ == visible) return;
        visible_ = visible;
        applyGeometry();
    }

private:
    void applyGeometry() {
        const int t = kBorderThicknessPx;
        const bool show = visible_ && width_ > t * 2 && height_ > t * 2;
        if (!show) {
            for (HWND edge : edges_) {
                if (edge && IsWindowVisible(edge)) {
                    ShowWindow(edge, SW_HIDE);
                }
            }
            return;
        }

        const ScopedPerMonitorDpiAwareness dpi;
        const std::array<RECT, 4> rects{{
            {x_, y_, x_ + width_, y_ + t},                           // Top
            {x_, y_ + height_ - t, x_ + width_, y_ + height_},       // Bottom
            {x_, y_ + t, x_ + t, y_ + height_ - t},                  // Left (no corner overlap)
            {x_ + width_ - t, y_ + t, x_ + width_, y_ + height_ - t} // Right (no corner overlap)
        }};

        HDWP hdwp = BeginDeferWindowPos(4);
        for (std::size_t i = 0; i < edges_.size(); ++i) {
            HWND edge = edges_[i];
            if (!edge) continue;
            const RECT &r = rects[i];
            const UINT flags = SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW;
            if (hdwp) {
                hdwp = DeferWindowPos(
                    hdwp, edge, HWND_TOPMOST,
                    r.left, r.top, r.right - r.left, r.bottom - r.top, flags);
            } else {
                SetWindowPos(
                    edge, HWND_TOPMOST,
                    r.left, r.top, r.right - r.left, r.bottom - r.top, flags);
            }
        }
        if (hdwp) {
            EndDeferWindowPos(hdwp);
        }
    }

    std::array<HWND, 4> edges_{};
    int x_ = 0;
    int y_ = 0;
    int width_ = 0;
    int height_ = 0;
    COLORREF colorRef_ = RGB(34, 197, 94);
    BYTE alpha_ = 235;
    bool visible_ = false;
};

} // namespace

ShareOverlayCapabilities QueryShareOverlayCapabilities() {
    ShareOverlayCapabilities caps;
    caps.excludeFromCapture = IsWindows10Version2004OrNewer();
    caps.topEdgeFloatingDock = true;
    caps.screenRegionBorder = true;
    caps.windowRegionBorder = true;
    caps.nativeNoActivateTopMost = true;
    return caps;
}

bool SetWindowExcludeFromCapture(WId window, bool exclude) {
    const auto hwnd = reinterpret_cast<HWND>(window);
    if (!hwnd || !IsWindow(hwnd)) return false;
    if (!IsWindows10Version2004OrNewer()) return false;
    return SetWindowDisplayAffinity(hwnd, exclude ? kWdaExcludeFromCapture : kWdaNone) != FALSE;
}

void ApplyFloatingOverlayWindowStyle(WId window, bool noActivate, bool topMost) {
    const auto hwnd = reinterpret_cast<HWND>(window);
    if (!hwnd || !IsWindow(hwnd)) return;
    auto exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    exStyle |= WS_EX_TOOLWINDOW;
    if (noActivate) {
        exStyle |= WS_EX_NOACTIVATE;
    } else {
        exStyle &= ~static_cast<LONG_PTR>(WS_EX_NOACTIVATE);
    }
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, exStyle);
    SetWindowPos(
        hwnd,
        topMost ? HWND_TOPMOST : HWND_NOTOPMOST,
        0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void SetWindowTopMostNoRecreate(WId window, bool topMost) {
    const auto hwnd = reinterpret_cast<HWND>(window);
    if (!hwnd || !IsWindow(hwnd)) return;
    SetWindowPos(
        hwnd,
        topMost ? HWND_TOPMOST : HWND_NOTOPMOST,
        0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

bool SupportsInteractiveFloatingOverlay() {
    const QString platform = QGuiApplication::platformName().toLower();
    return !platform.contains(QStringLiteral("offscreen")) &&
        !platform.contains(QStringLiteral("minimal"));
}

void ApplyOwnedInteractiveOverlayWindow(WId overlayWindow, WId ownerWindow) {
    const auto hwnd = reinterpret_cast<HWND>(overlayWindow);
    const auto owner = reinterpret_cast<HWND>(ownerWindow);
    if (!hwnd || !IsWindow(hwnd)) return;

    const bool hasOwner = owner && owner != hwnd && IsWindow(owner);
    if (hasOwner) {
        SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
    }

    auto exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    exStyle |= WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    exStyle &= ~static_cast<LONG_PTR>(WS_EX_APPWINDOW);
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, exStyle);

    const bool ownerTopMost = hasOwner &&
        (GetWindowLongPtrW(owner, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    const bool overlayTopMost = (exStyle & WS_EX_TOPMOST) != 0;
    if (ownerTopMost) {
        SetWindowPos(
            hwnd,
            HWND_TOPMOST,
            0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    } else {
        if (overlayTopMost) {
            SetWindowPos(
                hwnd,
                HWND_NOTOPMOST,
                0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        SetWindowPos(
            hwnd,
            HWND_TOP,
            0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
}

void RaiseOwnedInteractiveOverlayAboveOwner(WId overlayWindow, WId ownerWindow) {
    const auto hwnd = reinterpret_cast<HWND>(overlayWindow);
    const auto owner = reinterpret_cast<HWND>(ownerWindow);
    if (!hwnd || !IsWindow(hwnd) || !IsWindowVisible(hwnd)) return;

    const bool hasOwner = owner && owner != hwnd && IsWindow(owner);
    if (hasOwner) {
        SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
    }

    const bool ownerTopMost = hasOwner &&
        (GetWindowLongPtrW(owner, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    const bool overlayTopMost = (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    if (ownerTopMost) {
        SetWindowPos(
            hwnd,
            HWND_TOPMOST,
            0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    } else {
        if (overlayTopMost) {
            SetWindowPos(
                hwnd,
                HWND_NOTOPMOST,
                0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        SetWindowPos(
            hwnd,
            HWND_TOP,
            0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void DetachOwnedInteractiveOverlayOwner(WId overlayWindow) {
    const auto hwnd = reinterpret_cast<HWND>(overlayWindow);
    if (!hwnd || !IsWindow(hwnd)) return;
    SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, 0);
}

TrackedWindowBounds QueryTrackedWindowBounds(intptr_t nativeWindowId) {
    TrackedWindowBounds result;
    const auto hwnd = reinterpret_cast<HWND>(nativeWindowId);
    if (!hwnd || !IsWindow(hwnd)) return result;
    result.valid = true;
    result.visible = IsWindowVisible(hwnd) != FALSE;
    result.minimized = IsIconic(hwnd) != FALSE;
    if (!result.visible || result.minimized) return result;

    const ScopedPerMonitorDpiAwareness dpi;
    RECT bounds{};
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof(bounds))) ||
        bounds.right <= bounds.left || bounds.bottom <= bounds.top) {
        if (!GetWindowRect(hwnd, &bounds)) {
            result.visible = false;
            return result;
        }
    }
    result.physicalLeft = bounds.left;
    result.physicalTop = bounds.top;
    result.physicalWidth = std::max(0L, bounds.right - bounds.left);
    result.physicalHeight = std::max(0L, bounds.bottom - bounds.top);
    return result;
}

PhysicalMonitorBounds QueryMonitorPhysicalBounds(const QString &screenName) {
    struct Search {
        QString name;
        PhysicalMonitorBounds found;
    } search{screenName, {}};
    if (screenName.isEmpty()) return {};
    const ScopedPerMonitorDpiAwareness dpi;
    EnumDisplayMonitors(
        nullptr,
        nullptr,
        [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
            auto *ctx = reinterpret_cast<Search *>(data);
            MONITORINFOEXW info{};
            info.cbSize = sizeof(info);
            if (!GetMonitorInfoW(monitor, &info)) return TRUE;
            if (QString::fromWCharArray(info.szDevice) == ctx->name) {
                ctx->found.valid = true;
                ctx->found.physicalLeft = info.rcMonitor.left;
                ctx->found.physicalTop = info.rcMonitor.top;
                ctx->found.physicalWidth = std::max(0L, info.rcMonitor.right - info.rcMonitor.left);
                ctx->found.physicalHeight = std::max(0L, info.rcMonitor.bottom - info.rcMonitor.top);
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.found;
}

std::unique_ptr<WindowBoundsWatcher> CreateWindowBoundsWatcher(
    intptr_t nativeWindowId,
    std::function<void()> onChanged) {
    const auto hwnd = reinterpret_cast<HWND>(nativeWindowId);
    if (!hwnd || !IsWindow(hwnd) || !onChanged) return {};
    auto watcher = std::make_unique<WinWindowBoundsWatcher>(hwnd, std::move(onChanged));
    if (!watcher->installed()) return {};
    return watcher;
}

std::unique_ptr<ShareBorderOverlay> CreateShareBorderOverlay() {
    return std::make_unique<WinShareBorderOverlay>();
}

} // namespace MeetingUI::Platform
