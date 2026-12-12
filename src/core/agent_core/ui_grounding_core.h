// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace cohavora::agent_core {

enum class UiGroundingPlatform : int32_t {
    Desktop = 0,
    Android = 1,
    HarmonyOS = 2,
};

// Formats a user-facing UI label alongside its canonical tool parameter value
// (e.g. "Dark (dark)" or localized "深色 (dark)") when the two differ.
std::string FormatPreferenceDisplayWithParam(
    std::string_view display_label,
    std::string_view raw_param);

// Builds the grounded UI navigation and operations guide prompt for the target
// platform using a shared base (grounding rules, Copilot interaction model,
// contacts/org semantics, and Web Org Admin Console controls) plus
// platform-specific screens, navigation tabs, settings, and meeting toolbars.
//
// `labels_json` is an optional JSON object mapping canonical UI label keys to
// localized display strings. Missing or empty keys fall back to the platform's
// exact default English UI label.
std::string BuildUiNavigationGuidePrompt(
    UiGroundingPlatform platform,
    std::string_view labels_json = "{}",
    bool show_console_button = false);

// Builds a localized UI metadata dictionary JSON string ("uiDetails") from raw
// client preference JSON payloads, mapping each supported preference key to its
// platform-exact Settings path, localized current value, and valid options.
std::string BuildClientPreferencesUiDetailsJson(
    UiGroundingPlatform platform,
    std::string_view raw_prefs_json,
    std::string_view labels_json = "{}");

} // namespace cohavora::agent_core
