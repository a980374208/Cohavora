// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/guild/voice_mute_deafen_policy.h"

namespace cohavora::guild {

VoiceSelfAudioState ToggleVoiceMicMute(VoiceSelfAudioState state) noexcept {
    if (state.self_deafened) {
        state.self_deafened = false;
        state.self_muted = false;
        state.pre_deafen_muted = false;
        return state;
    }
    state.self_muted = !state.self_muted;
    return state;
}

VoiceSelfAudioState ToggleVoiceDeafen(VoiceSelfAudioState state) noexcept {
    if (!state.self_deafened) {
        state.pre_deafen_muted = state.self_muted;
        state.self_deafened = true;
        state.self_muted = true;
        return state;
    }
    state.self_deafened = false;
    state.self_muted = state.pre_deafen_muted;
    state.pre_deafen_muted = false;
    return state;
}

} // namespace cohavora::guild
