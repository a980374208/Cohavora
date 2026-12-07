// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/desktop_notification.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace MeetingUI::Platform {
namespace {

using GetCurrentPackageFullNameFn = LONG(WINAPI *)(UINT32 *, PWSTR);

bool HasPackageIdentity() {
    HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    if (!kernel32) {
        return false;
    }
    const auto fn = reinterpret_cast<GetCurrentPackageFullNameFn>(
        GetProcAddress(kernel32, "GetCurrentPackageFullName"));
    if (!fn) {
        return false;
    }
    UINT32 length = 0;
    const LONG rc = fn(&length, nullptr);
    return rc == ERROR_INSUFFICIENT_BUFFER;
}

} // namespace

DesktopNotificationCapabilities QueryDesktopNotificationCapabilities() {
    DesktopNotificationCapabilities caps;
    if (HasPackageIdentity()) {
        caps.nativeToastSupported = false;
        caps.supportsActivationCallback = false;
        caps.backendName = QStringLiteral("win32-packaged-tray-fallback");
    } else {
        caps.nativeToastSupported = false;
        caps.supportsActivationCallback = false;
        caps.backendName = QStringLiteral("win32-unpackaged-tray-fallback");
    }
    return caps;
}

void SetDesktopNotificationActionCallback(DesktopNotificationActionCallback callback) {
    Q_UNUSED(callback);
}

void DismissNativeDesktopNotification(const QString &requestId) {
    Q_UNUSED(requestId);
}

bool PostNativeDesktopNotification(const DesktopNotificationRequest &request) {
    Q_UNUSED(request);
    // Unpackaged Win32 executables deliver Action Center notifications through
    // Shell_NotifyIconW (QSystemTrayIcon::showMessage) which also supports
    // click activation without requiring COM Toast activator registration.
    return false;
}

} // namespace MeetingUI::Platform
