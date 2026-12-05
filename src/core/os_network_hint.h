// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

namespace cohavora::network {

enum class PathPresence { Unknown, Missing, Present };
enum class PathHint { None, Missing, Changed, AvailableAgain };

// The OS can describe a default path. Only the Room knows its connection state.
constexpr PathHint ObservePath(PathPresence previous, PathPresence current, bool differentPath) noexcept {
    if (current == PathPresence::Missing && previous != PathPresence::Missing)
        return PathHint::Missing;
    if (current == PathPresence::Present && previous == PathPresence::Missing)
        return PathHint::AvailableAgain;
    if (current == PathPresence::Present && previous == PathPresence::Present && differentPath)
        return PathHint::Changed;
    return PathHint::None;
}

} // namespace cohavora::network
