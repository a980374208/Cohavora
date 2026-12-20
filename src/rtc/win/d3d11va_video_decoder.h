// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <memory>

#include "api/environment/environment.h"
#include "api/video_codecs/sdp_video_format.h"
#include "api/video_codecs/video_decoder.h"

namespace livekit::win {

struct D3d11VaDecoderDiagnostics {
    std::uint64_t instances_created = 0;
    std::uint64_t frames_decoded_gpu = 0;
    std::uint64_t software_rescues = 0;
    std::uint64_t tdr_recoveries = 0;
};

// Probes whether a Windows Media Foundation hardware D3D11VA MFT decoder exists
// for the given SDP video format (H264, H265, VP9, AV1).
bool IsD3d11VaHardwareDecoderAvailable(const webrtc::SdpVideoFormat& format) noexcept;

// Creates a zero-copy Windows D3D11VA hardware VideoDecoder outputting shared
// D3d11Nv12FrameBuffer surfaces backed by SharedD3d11DeviceManager. Returns
// nullptr if no hardware D3D11VA decoder is available on this host.
std::unique_ptr<webrtc::VideoDecoder> CreateD3d11VaHardwareDecoder(
    const webrtc::Environment& env,
    const webrtc::SdpVideoFormat& format);

D3d11VaDecoderDiagnostics GetD3d11VaDecoderDiagnostics() noexcept;

} // namespace livekit::win
