// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "api/environment/environment.h"
#include "api/video_codecs/sdp_video_format.h"
#include "api/video_codecs/video_decoder.h"

#include <memory>
#include <string>
#include <vector>

namespace livekit::ohos {

struct OhosDecoderCatalog {
    bool h264_hw = false;
    bool h264_sw_system = false;
    bool h264_sw_builtin = false;
    bool h265_hw = false;
    bool h265_sw_system = false;
    bool vp8_hw = false;
    bool vp9_hw = false;
    bool av1_hw = false;
    std::string h264_hw_name;
    std::string h264_sw_system_name;
    std::string h265_hw_name;
    std::string h265_sw_system_name;
    std::string vp8_hw_name;
    std::string vp9_hw_name;
    std::string av1_hw_name;
};

OhosDecoderCatalog ProbeOhosDecoderCatalog();

std::vector<webrtc::SdpVideoFormat> OhosHardwareDecoderFormats();

std::unique_ptr<webrtc::VideoDecoder> CreateOhosHardwareVideoDecoder(
    const webrtc::Environment& env,
    const webrtc::SdpVideoFormat& format);

} // namespace livekit::ohos
