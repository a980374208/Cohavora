// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "../desktop_capture.h"

#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace livekit::linux_capture {

// Native X11 capture fallback (XShm / XComposite / XRandR + XGetImage) when
// running outside a Wayland desktop-portal session. All X11 extensions are
// loaded via dlopen(RTLD_NOW | RTLD_LOCAL) so link dependencies stay on X11::X11.
class X11DesktopCapture final : public IDesktopCapture {
public:
    X11DesktopCapture();
    ~X11DesktopCapture() override;
    void Start(DesktopSource source, FrameCallback frame, EndCallback ended) override;
    void StartWithStatus(DesktopSource source, FrameCallback frame, EndCallback ended,
                         StatusCallback status) override;
    void Stop() override;
    bool SetQuality(ScreenShareQuality quality, std::uint64_t revision, QualityCallback applied) override;

private:
    struct Run;
    std::mutex mutex_;
    std::shared_ptr<Run> run_;
    std::thread worker_;
    ScreenShareQuality quality_;
    std::uint64_t revision_ = 0;
    QualityCallback quality_callback_;
};

bool X11CaptureSupported();
std::vector<DesktopSource> EnumerateX11DesktopSources();
std::optional<ScreenBinding> ResolveX11ScreenBinding(
    const DesktopSource& source,
    std::uint64_t sourceEpoch,
    std::string shareSessionId);
ScreenBindingStatus CheckX11ScreenBinding(const ScreenBinding& binding);
DesktopCaptureObservation ObserveX11Capture();

} // namespace livekit::linux_capture
