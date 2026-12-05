// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/camera_device_monitor.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbt.h>

#include <QtCore/QTimer>

namespace MeetingUI::Platform {
namespace {

constexpr wchar_t kCameraDeviceWindowClassName[] = L"CohavoraCameraDeviceMonitorWindow";
constexpr int kHotplugDebounceMs = 250;

// Inline category GUIDs avoid pulling <ks.h> / <ksmedia.h> header ordering issues.
// KSCATEGORY_VIDEO_CAMERA: {E5323777-F976-4F5B-9B55-B94699C46E44}
constexpr GUID kKsCategoryVideoCamera = {
    0xE5323777, 0xF976, 0x4F5B, {0x9B, 0x55, 0xB9, 0x46, 0x99, 0xC4, 0x6E, 0x44}
};
// KSCATEGORY_CAPTURE: {65E8773D-8F56-11D0-A3B9-00A0C9223196}
constexpr GUID kKsCategoryCapture = {
    0x65E8773D, 0x8F56, 0x11D0, {0xA3, 0xB9, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96}
};

class CameraDeviceMonitorWin final : public CameraDeviceMonitor {
public:
    explicit CameraDeviceMonitorWin(QObject *parent = nullptr)
        : CameraDeviceMonitor(parent) {
        _debounceTimer.setSingleShot(true);
        _debounceTimer.setInterval(kHotplugDebounceMs);
        connect(&_debounceTimer, &QTimer::timeout, this, &CameraDeviceMonitor::devicesChanged);
    }

    ~CameraDeviceMonitorWin() override {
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
            kCameraDeviceWindowClassName,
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

        _videoCameraNotify = registerInterfaceNotify(_hwnd, kKsCategoryVideoCamera);
        _captureNotify = registerInterfaceNotify(_hwnd, kKsCategoryCapture);
        if (!_videoCameraNotify && !_captureNotify) {
            SetWindowLongPtrW(_hwnd, GWLP_USERDATA, 0);
            DestroyWindow(_hwnd);
            _hwnd = nullptr;
            _supported = false;
            return false;
        }

        _started = true;
        _supported = true;
        return true;
    }

    void stop() override {
        _debounceTimer.stop();
        if (_videoCameraNotify) {
            UnregisterDeviceNotification(_videoCameraNotify);
            _videoCameraNotify = nullptr;
        }
        if (_captureNotify) {
            UnregisterDeviceNotification(_captureNotify);
            _captureNotify = nullptr;
        }
        if (_hwnd) {
            SetWindowLongPtrW(_hwnd, GWLP_USERDATA, 0);
            DestroyWindow(_hwnd);
            _hwnd = nullptr;
        }
        _started = false;
    }

    [[nodiscard]] bool isSupported() const override {
        return _supported;
    }

    void scheduleDevicesChanged() {
        _debounceTimer.start();
    }

private:
    static HDEVNOTIFY registerInterfaceNotify(HWND hwnd, const GUID &interfaceGuid) {
        DEV_BROADCAST_DEVICEINTERFACE_W filter{};
        filter.dbcc_size = sizeof(filter);
        filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
        filter.dbcc_classguid = interfaceGuid;
        return RegisterDeviceNotificationW(
            hwnd,
            &filter,
            DEVICE_NOTIFY_WINDOW_HANDLE);
    }

    static ATOM ensureWindowClassRegistered() {
        static ATOM atom = 0;
        if (atom != 0) {
            return atom;
        }
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kCameraDeviceWindowClassName;
        wc.lpfnWndProc = &CameraDeviceMonitorWin::wndProc;
        atom = RegisterClassExW(&wc);
        if (atom == 0 && GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            WNDCLASSEXW existing{};
            existing.cbSize = sizeof(existing);
            if (GetClassInfoExW(wc.hInstance, kCameraDeviceWindowClassName, &existing)) {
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
        auto *self = reinterpret_cast<CameraDeviceMonitorWin *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_DEVICECHANGE && self) {
            if ((wParam == DBT_DEVICEARRIVAL || wParam == DBT_DEVICEREMOVECOMPLETE) && lParam != 0) {
                const auto *hdr = reinterpret_cast<const DEV_BROADCAST_HDR *>(lParam);
                if (hdr->dbch_devicetype == DBT_DEVTYP_DEVICEINTERFACE) {
                    self->scheduleDevicesChanged();
                }
            }
            return TRUE;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    QTimer _debounceTimer;
    HWND _hwnd = nullptr;
    HDEVNOTIFY _videoCameraNotify = nullptr;
    HDEVNOTIFY _captureNotify = nullptr;
    bool _started = false;
    bool _supported = true;
};

} // namespace

std::unique_ptr<CameraDeviceMonitor> CreateCameraDeviceMonitor(QObject *parent) {
    return std::make_unique<CameraDeviceMonitorWin>(parent);
}

} // namespace MeetingUI::Platform
