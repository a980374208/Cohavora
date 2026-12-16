// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>

namespace livekit::telemetry {

inline constexpr char kFrameTraceTopic[] = "cohavora.telemetry.ft.v1";

enum class PresentationStatus : std::uint8_t {
    Pending = 0,
    Confirmed = 1,
    Superseded = 2,
    Disjoint = 3,
    Occluded = 4,
    Timeout = 5,
    Unsupported = 6,
    Reset = 7,
};

enum class PresentationSource : std::uint8_t {
    None = 0,
    DxgiGetFrameStatistics = 1,
    WaylandPresentationTime = 2,
    MetalPresentedTime = 3,
    ExternalNative = 4,
};

} // namespace livekit::telemetry
