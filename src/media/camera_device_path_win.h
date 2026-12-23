// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string_view>

namespace livekit::win {

// DirectShow display names can prefix the same MF device interface path.
inline std::string_view CameraInterfacePath(std::string_view path) {
    constexpr std::string_view prefix = "@device:pnp:";
    if (path.starts_with(prefix)) path.remove_prefix(prefix.size());
    return path.starts_with(R"(\\?\)") ? path : std::string_view{};
}

inline bool SameCameraInterface(std::string_view a, std::string_view b) {
    a = CameraInterfacePath(a);
    b = CameraInterfacePath(b);
    if (a.empty() || a.size() != b.size()) return false;
    const auto fold = [](char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : int(c); };
    for (size_t i = 0; i < a.size(); ++i) {
        if (fold(a[i]) != fold(b[i])) return false;
    }
    return true;
}

} // namespace livekit::win
