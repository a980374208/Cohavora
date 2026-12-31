// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "media_diagnostic_config.h"

#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
#include "api/audio/audio_mixer.h"
#include "api/scoped_refptr.h"
#include <atomic>

namespace livekit::telemetry {
// An opt-in, process-resident factory. A null factory leaves SDK defaults intact.
using DiagnosticAudioMixerFactory = webrtc::scoped_refptr<webrtc::AudioMixer> (*)();
inline std::atomic<DiagnosticAudioMixerFactory> diagnostic_audio_mixer_factory{nullptr};
} // namespace livekit::telemetry
#endif
