// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

namespace cohavora::guild {

struct VoiceSelfAudioState {
    bool self_muted = false;
    bool self_deafened = false;
    bool pre_deafen_muted = false;

    constexpr bool operator==(const VoiceSelfAudioState&) const noexcept = default;
};

// If currently deafened, clicking mic unmute simultaneously clears self_deafened = false
// and sets self_muted = false; otherwise toggles self_muted normally.
VoiceSelfAudioState ToggleVoiceMicMute(VoiceSelfAudioState state) noexcept;

// Enabling self_deafened saves pre_deafen_muted = state.self_muted and forces
// self_muted = true (both icons shown side-by-side). Disabling self_deafened clears
// self_deafened = false and restores self_muted = pre_deafen_muted.
VoiceSelfAudioState ToggleVoiceDeafen(VoiceSelfAudioState state) noexcept;

} // namespace cohavora::guild
