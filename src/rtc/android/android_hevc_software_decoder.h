#pragma once

#include <memory>
#include <string>

#include "api/video_codecs/video_decoder.h"

namespace livekit::android {

std::unique_ptr<webrtc::VideoDecoder> CreateAndroidSystemSoftwareH265Decoder(
    std::string codec_name);

}  // namespace livekit::android
