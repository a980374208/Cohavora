// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "api/environment/environment.h"
#include "api/video_codecs/sdp_video_format.h"
#include "api/video_codecs/video_encoder.h"

#include <memory>
#include <vector>

namespace livekit::android {

std::vector<webrtc::SdpVideoFormat> H264EncoderFormats();

std::unique_ptr<webrtc::VideoEncoder> CreateAndroidH264HardwareEncoder(
    const webrtc::Environment& env,
    const webrtc::SdpVideoFormat& format);

} // namespace livekit::android
