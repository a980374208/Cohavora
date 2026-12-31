// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/guild/workspace_mode_policy.h"

namespace cohavora::guild {
namespace {

constexpr bool IsAsciiSpace(unsigned char ch) noexcept {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\f' || ch == '\v';
}

constexpr unsigned char ToLowerAscii(unsigned char ch) noexcept {
    return (ch >= 'A' && ch <= 'Z') ? static_cast<unsigned char>(ch - 'A' + 'a') : ch;
}

constexpr std::string_view TrimAscii(std::string_view sv) noexcept {
    size_t start = 0;
    while (start < sv.size() && IsAsciiSpace(static_cast<unsigned char>(sv[start]))) {
        ++start;
    }
    size_t end = sv.size();
    while (end > start && IsAsciiSpace(static_cast<unsigned char>(sv[end - 1]))) {
        --end;
    }
    return sv.substr(start, end - start);
}

constexpr bool EqualsIgnoreCaseAscii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (ToLowerAscii(static_cast<unsigned char>(a[i])) !=
            ToLowerAscii(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

} // namespace

std::string_view WorkspaceModeToString(WorkspaceMode mode) noexcept {
    switch (NormalizeWorkspaceMode(static_cast<int32_t>(mode))) {
    case WorkspaceMode::Channel:
        return "channel";
    case WorkspaceMode::Meeting:
    default:
        return "meeting";
    }
}

WorkspaceMode WorkspaceModeFromString(std::string_view raw) noexcept {
    const std::string_view trimmed = TrimAscii(raw);
    if (EqualsIgnoreCaseAscii(trimmed, "channel")) {
        return WorkspaceMode::Channel;
    }
    return WorkspaceMode::Meeting;
}

} // namespace cohavora::guild
