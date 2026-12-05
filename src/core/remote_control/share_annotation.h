// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <string_view>

namespace cohavora::annotation {

inline constexpr std::string_view Topic = "cohavora.annotation.v2";
inline constexpr auto MaxPacketBytes = 64 * 1024;

// The caller supplies the identity from the authenticated data-channel sender.
// Only the share owner can declare that its marks are already in the video.
constexpr bool validEnvelope(std::string_view sender, std::string_view owner,
                             std::string_view track, std::uint64_t revision, bool inVideo) {
    const auto identifier = [](std::string_view value) {
        return !value.empty() && value.size() <= 128 &&
            value.find('\0') == std::string_view::npos &&
            value.find_first_not_of(" \t\r\n") != std::string_view::npos;
    };
    return identifier(sender) && identifier(owner) && identifier(track) &&
        revision > 0 && (!inVideo || sender == owner);
}

constexpr bool shouldProject(std::string_view selectedOwner, std::string_view selectedTrack,
                             std::string_view owner, std::string_view track,
                             std::uint64_t previous, std::uint64_t revision, bool inVideo) {
    return owner == selectedOwner && track == selectedTrack && revision > previous && !inVideo;
}

} // namespace cohavora::annotation
