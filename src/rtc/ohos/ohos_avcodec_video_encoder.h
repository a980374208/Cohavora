// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "api/environment/environment.h"
#include "api/video_codecs/sdp_video_format.h"
#include "api/video_codecs/video_encoder.h"
#include "rtc/webrtc_manager.h"

#include <memory>
#include <string>
#include <vector>

namespace livekit::ohos {

struct OhosEncoderCatalog {
    bool h264_hw = false;
    bool h264_sw_system = false;
    bool h264_sw_openh264 = false;
    bool h265_hw = false;
    bool h265_sw_system = false;
    bool vp8_sw = true;
    bool vp9_sw = true;
    bool av1_sw = true;
    std::string h264_hw_name;
    std::string h264_sw_system_name;
    std::string h265_hw_name;
    std::string h265_sw_system_name;
};

// Probes HarmonyOS AVCodec HW/SW and WebRTC SW encoder availability.
VideoEncoderBackendCapability ProbeOhosHardwareEncoderCapability();
OhosEncoderCatalog ProbeOhosEncoderCatalog();

std::vector<webrtc::SdpVideoFormat> OhosHardwareEncoderFormats();
std::vector<webrtc::SdpVideoFormat> OhosSoftwareEncoderFormats();

std::unique_ptr<webrtc::VideoEncoder> CreateOhosHardwareVideoEncoder(
    const webrtc::Environment& env,
    const webrtc::SdpVideoFormat& format,
    int* out_retirement_failed);

std::unique_ptr<webrtc::VideoEncoder> CreateOhosSoftwareVideoEncoder(
    const webrtc::Environment& env,
    const webrtc::SdpVideoFormat& format);

// Registers the "ohos_avcodec" backend (both encoder and decoder) with livekit::RegisterPlatformVideoCodecHooks.
void RegisterOhosVideoCodecHooks();

} // namespace livekit::ohos
