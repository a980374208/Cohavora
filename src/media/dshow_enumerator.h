// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <vector>
#include <string>
#include <memory>
#include "dshow_types.h"

namespace livekit {

class DShowEnumerator {
public:
    // Enumerate all DirectShow video input devices on the system (cameras, USB capture cards, OBS Virtual Camera, etc.)
    static std::vector<DShowDeviceInfo> EnumerateVideoDevices();

    // Enumerate all resolutions, frame rates, and pixel formats supported by the specified video device
    static std::vector<DShowCapability> GetDeviceCapabilities(const std::string& device_path);

    // Get the system default / first available video capture device
    static DShowDeviceInfo GetDefaultVideoDevice();

    // Format device info and capability table for display
    static std::string DumpDeviceInfo(const DShowDeviceInfo& info);

    // Pin kswdmcap.ax once already loaded in the process. Windows' kswdmcap.ax
    // invokes WPP_INIT_TRACING across all 18 COM class templates in DllInitClasses
    // while overwriting a single RegHandle, leaking 17 EtwRegistration handles on
    // every COM idle unload/reload cycle.
    static void PinLoadedKswdmcapModule();
};

} // namespace livekit
