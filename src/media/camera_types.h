// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>
#include <vector>
#include <cstdint>
#include "video_frame.h"

namespace livekit {

enum class CameraPixelFormat {
    Unknown = 0,
    YUY2,
    NV12,
    RGB24,
    ARGB32,
    MJPEG,
    UYVY,
    I420
};

struct CameraCapability {
    int width = 0;
    int height = 0;
    int min_fps = 0;
    int max_fps = 0;
    CameraPixelFormat format = CameraPixelFormat::Unknown;
    std::int64_t min_frame_interval = 0; // 100-nanoseconds unit
    std::int64_t max_frame_interval = 0;
};

struct CameraDeviceInfo {
    std::string name;          // Friendly display name (e.g., "Integrated Camera")
    std::string path;          // Hardware DevicePath / Moniker string
    bool is_default = false;
    std::vector<CameraCapability> capabilities;
};

struct CameraCaptureConfig {
    std::string device_path;   // Device path (opens the first available camera when empty)
    int width = 1280;          // Requested resolution width
    int height = 720;          // Requested resolution height
    int fps = 30;              // Requested frame rate (e.g., 30, 60)
    CameraPixelFormat preferred_format = CameraPixelFormat::NV12; // Preferred capture pixel format
    VideoBufferType output_format = VideoBufferType::RGBA;      // Converted output format for LiveKit
    bool flip_vertically = false;                               // Vertical flip correction
    bool auto_reconnect = true;                                 // Auto-reconnect on device hotplug
};

} // namespace livekit
