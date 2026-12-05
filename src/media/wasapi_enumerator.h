// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <vector>
#include <string>
#include <memory>
#include "wasapi_types.h"

namespace livekit {

class WasapiEnumerator {
public:
    // Enumerate all currently enabled microphone / audio input devices
    static std::vector<WasapiDeviceInfo> EnumerateInputDevices();

    // Enumerate all currently enabled speaker / headphone output devices (for desktop audio loopback capture)
    static std::vector<WasapiDeviceInfo> EnumerateOutputDevices();

    // Get the current system default audio input device
    static WasapiDeviceInfo GetDefaultInputDevice();

    // Get the current system default audio output device
    static WasapiDeviceInfo GetDefaultOutputDevice();

    // Look up device info by device ID
    static bool GetDeviceInfo(const std::string& device_id, WasapiCaptureType type, WasapiDeviceInfo& out_info);
};

} // namespace livekit
