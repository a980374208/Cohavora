// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "media/desktop_media_providers.h"

#include "media/uplink_noise_suppressor.h"
#include "rtc/webrtc_manager.h"

#if defined(_WIN32)
#include "media/d3d11_nv12_frame_buffer.h"
#include "rtc/win/d3d11va_video_decoder.h"
#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
#include "rtc/d3d11_amf_video_encoder.h"
#endif
#endif

#if defined(COHAVORA_HAS_H265_DECODER)
#include "rtc/h265_video_decoder.h"
#endif

#include <mutex>

namespace livekit {

void RegisterDesktopMediaProviders() {
    static std::once_flag once;
    std::call_once(once, [] {
#if defined(_WIN32)
        RegisterD3d11Nv12FrameMapper();
#endif

        DesktopCodecHooks codec_hooks;
#if defined(_WIN32) && defined(COHAVORA_HAS_BACKEND_ENCODERS)
        codec_hooks.create_d3d11_amf_video_encoder =
            [](const webrtc::Environment& env,
               const webrtc::SdpVideoFormat& format,
               int* out_retirement_failed) {
                webrtc::external_encoder::Status status =
                    webrtc::external_encoder::Status::kUnavailable;
                auto encoder = CreateD3d11AmfVideoEncoder(env, format, &status);
                if (out_retirement_failed) {
                    *out_retirement_failed =
                        status == webrtc::external_encoder::Status::kRetirementFailed ? 1 : 0;
                }
                return encoder;
            };
        codec_hooks.create_d3d11_amf_hardware_encoder =
            [](const webrtc::SdpVideoFormat& format) {
                return CreateD3d11AmfHardwareEncoder(format);
            };
        codec_hooks.make_d3d11_amf_preflight_factory = MakeD3d11AmfPreflightFactory;
#endif
#if defined(COHAVORA_HAS_H265_DECODER)
        codec_hooks.is_h265_decoder_available = []() {
            return IsH265DecoderAvailable();
        };
        codec_hooks.create_h265_video_decoder =
            [](const webrtc::Environment& env, const webrtc::SdpVideoFormat& format) {
                return CreateH265VideoDecoder(env, format);
            };
#endif
#if defined(_WIN32)
        codec_hooks.create_hardware_video_decoder =
            [](const webrtc::Environment& env, const webrtc::SdpVideoFormat& format) {
                return win::CreateD3d11VaHardwareDecoder(env, format);
            };
#endif
        RegisterDesktopCodecHooks(std::move(codec_hooks));

        SetAudioFilterPluginDiscoveryPolicy(AudioFilterPluginDiscoveryPolicy{
            /*.allow_filesystem_scan=*/true,
            /*.allow_env_override=*/true,
        });
    });
}

} // namespace livekit
