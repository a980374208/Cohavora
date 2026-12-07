// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "api/audio/audio_device.h"
#include "api/environment/environment.h"
#include "api/scoped_refptr.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

namespace livekit::ohos {

webrtc::scoped_refptr<webrtc::AudioDeviceModule> CreateOhosAudioDeviceModule(
    const webrtc::Environment& env);

void RegisterOhosAudioDeviceHooks();

struct OhosMicCaptureConfig {
    int32_t sample_rate = 48000;
    int32_t channels = 1;
    bool initial_muted = false;
    bool enable_hardware_3a = true;
};

using OhosMicStateCallback = std::function<void(int32_t state_code, int32_t detail_code)>;
using OhosMicPcmSinkFn = std::function<void(
    const int16_t* pcm, size_t frames, int32_t sample_rate, int32_t channels)>;

// Native C++ 1-to-4 lock-free SPSC microphone capture fanout engine.
// Captures from OHAudio (VOICE_COMMUNICATION or UNPROCESSED), writes to an SPSC
// ring buffer, and dispatches on a QOS_USER_INTERACTIVE + OH_AudioWorkgroup thread
// to WebRTC AudioSource, local recorder, OfflineAsrEngine, and optional 16kHz JS sink.
class OhosMicCapture {
public:
    static std::unique_ptr<OhosMicCapture> Create(
        const OhosMicCaptureConfig& config,
        OhosMicStateCallback state_cb = nullptr);
    ~OhosMicCapture();

    OhosMicCapture(const OhosMicCapture&) = delete;
    OhosMicCapture& operator=(const OhosMicCapture&) = delete;

    bool Start();
    void Stop();
    bool IsRunning() const;

    void SetMuted(bool muted);
    bool SetHardware3A(bool enabled);
    double GetAudioLevel() const;

    void SetWebRtcAudioSink(OhosMicPcmSinkFn sink);
    void SetRecorderSink(OhosMicPcmSinkFn sink);
    void SetOfflineAsrSink(OhosMicPcmSinkFn sink);
    void SetPcm16kSink(OhosMicPcmSinkFn sink);

private:
    OhosMicCapture() = default;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace livekit::ohos
