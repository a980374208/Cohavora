// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "api/video_codecs/video_decoder.h"
#include "api/video_codecs/sdp_video_format.h"
#include "rtc/android/native_image_reader.h"

namespace livekit::android {

std::vector<webrtc::SdpVideoFormat> H264SurfaceFormats();
std::unique_ptr<webrtc::VideoDecoder> CreateH264SurfaceDecoder();
std::shared_ptr<NativeImageReader::Frame> GetAndroidImageLease(const webrtc::VideoFrame& frame);

} // namespace livekit::android
