// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "desktop_capture.h"
#include "linux/wayland_screencast.h"
#include "linux/x11_capture.h"

namespace livekit {
namespace {
bool UseX11Backend() {
    return !linux_capture::WaylandCaptureSupported() && linux_capture::X11CaptureSupported();
}
} // namespace

bool DesktopCaptureSupported() {
    return linux_capture::WaylandCaptureSupported() || linux_capture::X11CaptureSupported();
}

std::vector<DesktopSource> EnumerateDesktopSources() {
    if (linux_capture::WaylandCaptureSupported()) {
        // These are capture intents, not a synthetic list of desktop identities.
        // The system picker supplies the actual authorized screen/window.
        return {
            {DesktopSourceKind::Screen, 0, "Choose a screen in the system dialog"},
            {DesktopSourceKind::Window, 0, "Choose a window in the system dialog"}
        };
    }
    if (linux_capture::X11CaptureSupported()) {
        return linux_capture::EnumerateX11DesktopSources();
    }
    return {};
}

std::unique_ptr<IDesktopCapture> CreateDesktopCapture() {
    if (UseX11Backend()) {
        return std::make_unique<linux_capture::X11DesktopCapture>();
    }
    return std::make_unique<linux_capture::WaylandScreencast>();
}

std::unique_ptr<IDesktopCapture> CreateDesktopCaptureForProbe(DesktopCaptureProbeOptions) {
    return CreateDesktopCapture();
}

DesktopCaptureObservation ObserveDesktopCapture() {
    const auto wayland = linux_capture::ObserveWaylandCapture();
    const auto x11 = linux_capture::ObserveX11Capture();
    if (UseX11Backend()) {
        return (x11.frames > 0 || x11.failures > 0 || wayland.frames == 0) ? x11 : wayland;
    }
    if (wayland.frames > 0 || wayland.failures > 0) {
        return wayland;
    }
    return (x11.frames > 0 || x11.failures > 0) ? x11 : wayland;
}

std::optional<ScreenBinding> ResolveScreenBinding(
    const DesktopSource& source,
    std::uint64_t sourceEpoch,
    std::string shareSessionId) {
    if (UseX11Backend()) {
        return linux_capture::ResolveX11ScreenBinding(source, sourceEpoch, std::move(shareSessionId));
    }
    return {};
}

ScreenBindingStatus CheckScreenBinding(const ScreenBinding& binding) {
    if (UseX11Backend()) {
        return linux_capture::CheckX11ScreenBinding(binding);
    }
    return ScreenBindingStatus::Unavailable;
}

bool ValidateScreenBinding(const ScreenBinding& binding) {
    return CheckScreenBinding(binding) == ScreenBindingStatus::Valid;
}
}
