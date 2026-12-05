// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/system_power_monitor.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace MeetingUI::Platform {
namespace {

constexpr wchar_t kSystemPowerWindowClassName[] = L"CohavoraSystemPowerMonitorWindow";

class SystemPowerMonitorWin final : public SystemPowerMonitor {
public:
    explicit SystemPowerMonitorWin(QObject *parent = nullptr)
        : SystemPowerMonitor(parent) {
    }

    ~SystemPowerMonitorWin() override {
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
        // Top-level hidden WS_POPUP window (never HWND_MESSAGE) is required for WM_POWERBROADCAST.
        _hwnd = CreateWindowExW(
            WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            kSystemPowerWindowClassName,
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
        _started = true;
        _supported = true;
        return true;
    }

    void stop() override {
        if (_hwnd) {
            SetWindowLongPtrW(_hwnd, GWLP_USERDATA, 0);
            DestroyWindow(_hwnd);
            _hwnd = nullptr;
        }
        _started = false;
    }

    [[nodiscard]] bool isSuspended() const override {
        return _suspended;
    }

    [[nodiscard]] bool isSupported() const override {
        return _supported;
    }

    void handlePowerBroadcast(WPARAM wParam) {
        if (wParam == PBT_APMSUSPEND) {
            if (_suspended) {
                return;
            }
            _suspended = true;
            emit systemSuspending();
        } else if (wParam == PBT_APMRESUMESUSPEND || wParam == PBT_APMRESUMEAUTOMATIC) {
            if (!_suspended) {
                return;
            }
            _suspended = false;
            emit systemResumed();
        }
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
        wc.lpszClassName = kSystemPowerWindowClassName;
        wc.lpfnWndProc = &SystemPowerMonitorWin::wndProc;
        atom = RegisterClassExW(&wc);
        if (atom == 0 && GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            WNDCLASSEXW existing{};
            existing.cbSize = sizeof(existing);
            if (GetClassInfoExW(wc.hInstance, kSystemPowerWindowClassName, &existing)) {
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
        auto *self = reinterpret_cast<SystemPowerMonitorWin *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_POWERBROADCAST && self) {
            self->handlePowerBroadcast(wParam);
            return TRUE;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    HWND _hwnd = nullptr;
    bool _started = false;
    bool _supported = true;
    bool _suspended = false;
};

} // namespace

std::unique_ptr<SystemPowerMonitor> CreateSystemPowerMonitor(QObject *parent) {
    return std::make_unique<SystemPowerMonitorWin>(parent);
}

} // namespace MeetingUI::Platform
