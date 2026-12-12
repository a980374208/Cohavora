// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "surface_video_codec.h"
#include "media_resource_probe.h"

#include <android/native_window.h>

namespace livekit::android {
namespace {
constexpr auto kMime = "video/avc";
constexpr int kColorFormatSurface = 0x7f000789;
}

std::unique_ptr<SurfaceVideoCodec> SurfaceVideoCodec::CreateEncoder(
        int width, int height, int fps, int bitrate, const char* codec_name) {
    if (width <= 0 || height <= 0 || fps <= 0 || bitrate <= 0) return {};
    if (__builtin_available(android 26, *)) {
        auto codec = std::unique_ptr<SurfaceVideoCodec>(new SurfaceVideoCodec(
            codec_name ? AMediaCodec_createCodecByName(codec_name)
                       : AMediaCodec_createEncoderByType(kMime)));
        if (codec->codec_) media_codecs.acquire();
        std::unique_ptr<AMediaFormat, decltype(&AMediaFormat_delete)> format(
            AMediaFormat_new(), AMediaFormat_delete);
        if (!codec->codec_ || !format) return {};
        AMediaFormat_setString(format.get(), AMEDIAFORMAT_KEY_MIME, kMime);
        AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_WIDTH, width);
        AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_HEIGHT, height);
        AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_FRAME_RATE, fps);
        AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_BIT_RATE, bitrate);
        AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_COLOR_FORMAT, kColorFormatSurface);
        AMediaFormat_setInt32(format.get(), AMEDIAFORMAT_KEY_I_FRAME_INTERVAL, 1);
        if (AMediaCodec_configure(codec->codec_, format.get(), nullptr, nullptr,
                                  AMEDIACODEC_CONFIGURE_FLAG_ENCODE) != AMEDIA_OK ||
            AMediaCodec_createInputSurface(codec->codec_, &codec->input_) != AMEDIA_OK) return {};
        if (codec->input_) input_windows.acquire();
        if (!codec->Start()) return {};
        return codec;
    }
    return {};
}

std::unique_ptr<SurfaceVideoCodec> SurfaceVideoCodec::CreateDecoder(
        const AMediaFormat& format, ANativeWindow* output, const char* codec_name) {
    if (!output) return {};
    const char* mime = nullptr;
    if (!AMediaFormat_getString(const_cast<AMediaFormat*>(&format), AMEDIAFORMAT_KEY_MIME, &mime) ||
        !mime) {
        mime = kMime;
    }
    auto codec = std::unique_ptr<SurfaceVideoCodec>(new SurfaceVideoCodec(
        codec_name ? AMediaCodec_createCodecByName(codec_name)
                   : AMediaCodec_createDecoderByType(mime)));
    if (codec->codec_) media_codecs.acquire();
    if (!codec->codec_ ||
        AMediaCodec_configure(codec->codec_, &format, output, nullptr, 0) != AMEDIA_OK ||
        !codec->Start()) return {};
    return codec;
}

bool SurfaceVideoCodec::Start() noexcept {
    started_ = AMediaCodec_start(codec_) == AMEDIA_OK;
    return started_;
}

bool SurfaceVideoCodec::SignalEndOfSurfaceInput() noexcept {
    if (__builtin_available(android 26, *)) {
        return started_ && input_ && AMediaCodec_signalEndOfInputStream(codec_) == AMEDIA_OK;
    }
    return false;
}

SurfaceVideoCodec::~SurfaceVideoCodec() {
    if (started_) AMediaCodec_stop(codec_);
    if (codec_) AMediaCodec_delete(codec_);
    if (codec_) media_codecs.release();
    if (input_) {
        ANativeWindow_release(input_);
        input_windows.release();
    }
}

std::string SurfaceVideoCodec::name() const {
    if (__builtin_available(android 28, *)) {
        char* name = nullptr;
        if (AMediaCodec_getName(codec_, &name) == AMEDIA_OK && name) {
            try {
                std::string value(name);
                AMediaCodec_releaseName(codec_, name);
                return value;
            } catch (...) {
                AMediaCodec_releaseName(codec_, name);
                throw;
            }
        }
    }
    return {};
}
} // namespace livekit::android
