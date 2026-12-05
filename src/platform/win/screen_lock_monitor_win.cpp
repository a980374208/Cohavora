// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/screen_lock_monitor.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wtsapi32.h>

namespace MeetingUI::Platform {
namespace {

constexpr wchar_t kScreenLockWindowClassName[] = L"CohavoraScreenLockMonitorWindow";

class ScreenLockMonitorWin final : public ScreenLockMonitor {
public:
    explicit ScreenLockMonitorWin(QObject *parent = nullptr)
        : ScreenLockMonitor(parent) {
    }

    ~ScreenLockMonitorWin() override {
        stop();
    }

    bool start() override {
        if (_started) {
            return _supported;
        }
        if (ensureWindowClassRegistered() == 0) {
            _supported = false;
            return false;
        }
        _hwnd = CreateWindowExW(
            WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            kScreenLockWindowClassName,
            L"",
            WS_POPUP,
            0,
            0,
            0,
            0,
            nullptr,
            nullptr,
            GetModuleHandleW(nullptr),
            this);
        if (!_hwnd) {
            _supported = false;
            return false;
        }
        if (!WTSRegisterSessionNotification(_hwnd, NOTIFY_FOR_THIS_SESSION)) {
            SetWindowLongPtrW(_hwnd, GWLP_USERDATA, 0);
            DestroyWindow(_hwnd);
            _hwnd = nullptr;
            _supported = false;
            return false;
        }
        _registered = true;
        _started = true;
        _supported = true;
        return true;
    }

    void stop() override {
        if (_hwnd) {
            if (_registered) {
                WTSUnRegisterSessionNotification(_hwnd);
                _registered = false;
            }
            SetWindowLongPtrW(_hwnd, GWLP_USERDATA, 0);
            DestroyWindow(_hwnd);
            _hwnd = nullptr;
        }
        _started = false;
    }

    [[nodiscard]] bool isLocked() const override {
        return _locked;
    }

    [[nodiscard]] bool isSupported() const override {
        return _supported;
    }

    void handleSessionLock(bool locked) {
        if (_locked == locked) {
            return;
        }
        _locked = locked;
        emit lockStateChanged(_locked);
    }

private:
    static ATOM ensureWindowClassRegistered() {
        static ATOM atom = 0;
        if (atom != 0) {
            return atom;
        }
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kScreenLockWindowClassName;
        wc.lpfnWndProc = &ScreenLockMonitorWin::wndProc;
        atom = RegisterClassExW(&wc);
        if (atom == 0 && GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            WNDCLASSEXW existing{};
            existing.cbSize = sizeof(existing);
            if (GetClassInfoExW(wc.hInstance, kScreenLockWindowClassName, &existing)) {
                atom = 1;
            }
        }
        return atom;
    }

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        if (msg == WM_NCCREATE) {
            auto *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        auto *self = reinterpret_cast<ScreenLockMonitorWin *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_WTSSESSION_CHANGE && self) {
            if (wParam == WTS_SESSION_LOCK) {
                self->handleSessionLock(true);
            } else if (wParam == WTS_SESSION_UNLOCK) {
                self->handleSessionLock(false);
            }
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    HWND _hwnd = nullptr;
    bool _registered = false;
    bool _started = false;
    bool _supported = true;
    bool _locked = false;
};

} // namespace

std::unique_ptr<ScreenLockMonitor> CreateScreenLockMonitor(QObject *parent) {
    return std::make_unique<ScreenLockMonitorWin>(parent);
}

} // namespace MeetingUI::Platform
