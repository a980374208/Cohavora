// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <memory>
#include <vector>

#include "api/environment/environment.h"
#include "api/video/video_codec_type.h"
#include "api/video_codecs/video_decoder.h"
#include "api/video_codecs/sdp_video_format.h"
#include "rtc/android/native_image_reader.h"

namespace livekit::android {

std::vector<webrtc::SdpVideoFormat> H264SurfaceFormats();
std::vector<webrtc::SdpVideoFormat> H265DecoderFormats();
std::unique_ptr<webrtc::VideoDecoder> CreateH264SurfaceDecoder();
std::unique_ptr<webrtc::VideoDecoder> CreateAndroidHardwareDecoder(
    webrtc::VideoCodecType codec_type, const webrtc::SdpVideoFormat& format);
std::unique_ptr<webrtc::VideoDecoder> CreateAndroidH265Decoder(
    const webrtc::Environment& env, const webrtc::SdpVideoFormat& format);
std::shared_ptr<NativeImageReader::Frame> GetAndroidImageLease(const webrtc::VideoFrame& frame);

} // namespace livekit::android
