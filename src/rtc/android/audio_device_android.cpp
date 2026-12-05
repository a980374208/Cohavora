// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "audio_device_android.h"

#include <memory>
#include <utility>

#include "api/audio/audio_device_defines.h"
#include "sdk/android/src/jni/audio_device/audio_common.h"
#include "sdk/android/src/jni/audio_device/audio_device_module.h"
#include "sdk/android/src/jni/audio_device/opensles_player.h"
#include "sdk/android/src/jni/audio_device/opensles_recorder.h"

namespace livekit {

webrtc::scoped_refptr<webrtc::AudioDeviceModule> CreateAndroidPlayoutDevice(
    const webrtc::Environment& env) {
    // The kernel supplies capture PCM through its host-owned audio source.
    // OpenSL ES handles system-routed playout without a Java application context.
    constexpr int sample_rate = 48000;
    const webrtc::AudioParameters parameters(sample_rate, 1, sample_rate / 100);
    webrtc::scoped_refptr<webrtc::jni::OpenSLEngineManager> engine(
        new webrtc::jni::OpenSLEngineManager());
    auto input = std::make_unique<webrtc::jni::OpenSLESRecorder>(parameters, engine);
    auto output = std::make_unique<webrtc::jni::OpenSLESPlayer>(parameters, std::move(engine));
    return webrtc::jni::CreateAudioDeviceModuleFromInputAndOutput(
        env, webrtc::AudioDeviceModule::kAndroidOpenSLESAudio,
        false, false, webrtc::jni::kLowLatencyModeDelayEstimateInMilliseconds,
        std::move(input), std::move(output));
}

} // namespace livekit
