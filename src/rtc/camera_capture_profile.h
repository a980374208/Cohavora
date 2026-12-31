// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "video_source.h"

#include <cstdint>
#include <limits>
#include <memory>

namespace livekit {

// One capture pipeline, serialized by its owner. A preview can change size;
// a bound sender needs a new publication before it can deliver another size.
class CameraCaptureProfile {
public:
    bool select(std::uint32_t width, std::uint32_t height) noexcept {
        constexpr std::uint32_t limit = (std::numeric_limits<std::int32_t>::max)();
        if (!width || !height || width > limit || height > limit) return false;
        const auto size = (std::uint64_t{width} << 32) | height;
        if (bound_ && size != selected_) return false;
        selected_ = size;
        return true;
    }

    // The caller holds the source handle lock, before exposing or starting the
    // capture. Only correct a pristine, exclusively owned source. Keep the lease
    // through Stop/Start so a second Create cannot resize it before frame one.
    bool bind(const std::shared_ptr<VideoSource>& source) noexcept {
        if (!source || !selected_ || bound_) return false;
        if (source->dimensions_.load(std::memory_order_acquire) != selected_) {
            if (source.use_count() != 1 || source->captured_frame_count() != 0) return false;
            source->dimensions_.store(selected_, std::memory_order_release);
        }
        bound_ = source;
        return true;
    }

private:
    std::uint64_t selected_ = 0;
    std::shared_ptr<VideoSource> bound_;
};

} // namespace livekit
