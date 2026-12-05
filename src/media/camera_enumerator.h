// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "camera_types.h"

namespace livekit {
class CameraEnumerator {
public:
    static std::vector<CameraDeviceInfo> EnumerateVideoDevices();
    static std::vector<CameraCapability> GetDeviceCapabilities(const std::string& device_path);
};
} // namespace livekit
