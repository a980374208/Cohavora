// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <string_view>

namespace cohavora::guild {

enum class WorkspaceMode : int32_t {
    Meeting = 0,
    Channel = 1,
};

constexpr WorkspaceMode NormalizeWorkspaceMode(int32_t raw) noexcept {
    return raw == static_cast<int32_t>(WorkspaceMode::Channel)
        ? WorkspaceMode::Channel
        : WorkspaceMode::Meeting;
}

std::string_view WorkspaceModeToString(WorkspaceMode mode) noexcept;
WorkspaceMode WorkspaceModeFromString(std::string_view raw) noexcept;

constexpr bool NeedsWorkspaceModeRestart(
    WorkspaceMode active,
    WorkspaceMode configured) noexcept {
    return NormalizeWorkspaceMode(static_cast<int32_t>(active)) !=
        NormalizeWorkspaceMode(static_cast<int32_t>(configured));
}

} // namespace cohavora::guild
