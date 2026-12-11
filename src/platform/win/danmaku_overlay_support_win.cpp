// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/win/danmaku_overlay_support_win.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace MeetingUI::Platform {
namespace {

constexpr DWORD kWdaNone = 0x00000000;
constexpr DWORD kWdaExcludeFromCapture = 0x00000011;

bool IsWindows10Version2004OrNewer() {
    static const bool supported = []() {
        using RtlGetVersionFn = LONG(WINAPI *)(OSVERSIONINFOW *);
        const auto ntdll = GetModuleHandleW(L"ntdll.dll");
        const auto getVersion = ntdll
            ? reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"))
            : nullptr;
        if (!getVersion) {
            return false;
        }
        OSVERSIONINFOW info{};
        info.dwOSVersionInfoSize = sizeof(info);
        if (getVersion(&info) < 0) {
            return false;
        }
        return info.dwMajorVersion > 10 ||
            (info.dwMajorVersion == 10 && info.dwBuildNumber >= 19041);
    }();
    return supported;
}

} // namespace

void ApplyDanmakuOverlayWindow(WId overlayWindow, WId ownerWindow) {
    const auto hwnd = reinterpret_cast<HWND>(overlayWindow);
    const auto owner = reinterpret_cast<HWND>(ownerWindow);
    if (!hwnd || !IsWindow(hwnd)) {
        return;
    }

    if (owner && owner != hwnd && IsWindow(owner)) {
        SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
    }

    auto exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    exStyle |= WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE;
    exStyle &= ~static_cast<LONG_PTR>(WS_EX_APPWINDOW);
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, exStyle);

    EnableWindow(hwnd, FALSE);

    // Explicitly use HWND_TOP (owner-relative z-order) instead of HWND_TOPMOST.
    SetWindowPos(
        hwnd,
        HWND_TOP,
        0,
        0,
        0,
        0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void DetachDanmakuOverlayOwner(WId overlayWindow) {
    const auto hwnd = reinterpret_cast<HWND>(overlayWindow);
    if (!hwnd || !IsWindow(hwnd)) {
        return;
    }
    SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, 0);
}

void RaiseDanmakuOverlayAboveOwner(WId overlayWindow, WId ownerWindow) {
    const auto hwnd = reinterpret_cast<HWND>(overlayWindow);
    const auto owner = reinterpret_cast<HWND>(ownerWindow);
    if (!hwnd || !IsWindow(hwnd)) {
        return;
    }
    if (owner && owner != hwnd && IsWindow(owner)) {
        SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
    }
    if (IsWindowVisible(hwnd)) {
        SetWindowPos(
            hwnd,
            HWND_TOP,
            0,
            0,
            0,
            0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

bool SetDanmakuOverlayExcludeFromCapture(WId overlayWindow, bool exclude) {
    const auto hwnd = reinterpret_cast<HWND>(overlayWindow);
    if (!hwnd || !IsWindow(hwnd) || !IsWindows10Version2004OrNewer()) {
        return false;
    }
    return SetWindowDisplayAffinity(hwnd, exclude ? kWdaExcludeFromCapture : kWdaNone) != FALSE;
}

bool HandleDanmakuOverlayNativeEvent(void *message, long *result) {
    const auto *native = static_cast<const MSG *>(message);
    if (!native || !result) {
        return false;
    }
    if (native->message == WM_NCHITTEST) {
        *result = HTTRANSPARENT;
        return true;
    }
    if (native->message == WM_MOUSEACTIVATE) {
        *result = MA_NOACTIVATE;
        return true;
    }
    // Never intercept WM_DESTROY / WM_NCDESTROY so ScopedUiaWindowCleanup executes unimpeded.
    return false;
}

} // namespace MeetingUI::Platform
