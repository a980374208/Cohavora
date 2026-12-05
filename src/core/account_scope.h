// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>
#include <string_view>

namespace cohavora::account {

// Hosts validate and encode the HTTP endpoint before deriving a local key.
std::string ServiceAccountScope(std::string_view endpoint, std::string_view account);

enum class SavedSessionDecision { Invalid = 0, ManualOnly = 1, Restore = 2 };

constexpr SavedSessionDecision EvaluateSavedSession(bool bindingMatches, bool hasToken,
                                                    bool automatic, bool autoLoginAllowed) noexcept {
    if (!bindingMatches || !hasToken) return SavedSessionDecision::Invalid;
    if (automatic && !autoLoginAllowed) return SavedSessionDecision::ManualOnly;
    return SavedSessionDecision::Restore;
}

}
