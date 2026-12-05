// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "api/audio/audio_device.h"
#include "api/environment/environment.h"
#include "api/scoped_refptr.h"

namespace livekit {

webrtc::scoped_refptr<webrtc::AudioDeviceModule> CreateAndroidPlayoutDevice(
    const webrtc::Environment& env);

} // namespace livekit
