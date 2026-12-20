// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <vector>

#include <QtCore/QSize>
#include <QtGui/QImage>

#include "src/render/owned_i420_frame.h"
#include "src/render/video_render_frame.h"

namespace livekit::render {

// The sole Qt CPU rendering backend. Converts an owned video frame into an
// owned QImage (optionally downscaling large I420/NV12 frames before ARGB
// conversion for small gallery tiles); safe to invoke from a dedicated
// background conversion worker and never runs on WebRTC's media worker.
class QtCpuVideoRenderer final {
public:
    QImage Convert(const OwnedI420Frame& frame) const;
    QImage Convert(const VideoRenderFrame& frame) const;
    QImage Convert(const OwnedI420Frame& frame,
                   QSize target_hint,
                   std::vector<uint8_t>* scale_scratch = nullptr) const;
    QImage Convert(const VideoRenderFrame& frame,
                   QSize target_hint,
                   std::vector<uint8_t>* scale_scratch = nullptr) const;
};

} // namespace livekit::render
