// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/plugin/api/cohavora_audio_effect_api.h"
#include "src/plugin/api/cohavora_plugin_api.h"

namespace cohavora::plugin {

inline constexpr const char* kBuiltinAudioDenoisePluginId = "cohavora.builtin.audio_denoise";

// Returns the static pure-C11 audio effect descriptor for the built-in
// offline RNNoise + optional GTCRN streaming denoiser.
const cohavora_audio_effect_descriptor_v1* GetBuiltinAudioDenoiseDescriptor() noexcept;

// Registers the built-in audio denoise plugin via the supplied host API table.
cohavora_plugin_result RegisterBuiltinAudioDenoisePlugin(
    const cohavora_plugin_host_api_v1* host) noexcept;

} // namespace cohavora::plugin
