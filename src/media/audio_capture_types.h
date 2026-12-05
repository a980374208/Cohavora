// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>
#include <vector>
#include <cstdint>

namespace livekit {

enum class AudioCaptureType {
    Microphone = 0,    // Microphone / input audio capture (eCapture)
    DesktopLoopback = 1 // Speaker loopback / system desktop audio capture (eRender with AUDCLNT_STREAMFLAGS_LOOPBACK)
};

struct AudioCaptureDeviceInfo {
    std::string id;            // Device Endpoint ID string
    std::string name;          // Friendly display name (e.g., "Realtek High Definition Audio")
    bool is_default = false;   // Whether this is the current system default device
    AudioCaptureType flow = AudioCaptureType::Microphone; // Input capture or output loopback
    uint32_t default_sample_rate = 48000;
    uint16_t default_channels = 2;
};

struct MicrophoneCaptureConfig {
    std::string device_id;     // Automatically use the system default device when empty
    AudioCaptureType type = AudioCaptureType::Microphone;
    int target_sample_rate = 48000; // Target resampled output sample rate (e.g., 48000Hz)
    int target_channels = 2;       // Target channel count (1: mono, 2: stereo)
    int buffer_duration_ms = 20;   // Internal audio buffer period (default 20ms)
    bool auto_reconnect = true;    // Automatically recover when the default device changes or on hotplug
};

} // namespace livekit
