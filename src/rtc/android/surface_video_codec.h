// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <media/NdkMediaCodec.h>
#include <memory>
#include <string>

namespace livekit::android {

// H.264 Surface-mode codec. The caller owns the single codec thread,
// timestamps, compressed buffers, drop policy, and the decoder's output window.
class SurfaceVideoCodec {
public:
    static std::unique_ptr<SurfaceVideoCodec> CreateEncoder(
        int width, int height, int fps, int bitrate, const char* codec_name = nullptr);
    static std::unique_ptr<SurfaceVideoCodec> CreateDecoder(
        const AMediaFormat& format, ANativeWindow* output, const char* codec_name = nullptr);
    ~SurfaceVideoCodec();
    SurfaceVideoCodec(const SurfaceVideoCodec&) = delete;
    SurfaceVideoCodec& operator=(const SurfaceVideoCodec&) = delete;
    AMediaCodec* codec() const noexcept { return codec_; }
    ANativeWindow* input_window() const noexcept { return input_; }
    bool SignalEndOfSurfaceInput() noexcept;
    std::string name() const;
private:
    explicit SurfaceVideoCodec(AMediaCodec* codec) noexcept : codec_(codec) {}
    bool Start() noexcept;
    AMediaCodec* codec_ = nullptr;
    ANativeWindow* input_ = nullptr;
    bool started_ = false;
};

} // namespace livekit::android
