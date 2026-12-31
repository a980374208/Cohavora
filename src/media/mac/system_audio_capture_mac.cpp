// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "../system_audio_capture.h"

namespace livekit {
namespace {

class MacSystemAudioCaptureUnsupported final : public ISystemAudioCapture {
public:
    bool Start(
        SystemAudioCaptureConfig config,
        FrameCallback frame,
        StatusCallback status) override {
        (void)config;
        (void)frame;
        if (status) {
            status(SystemAudioCaptureStatus{
                SystemAudioCapturePhase::Failed,
                SystemAudioCaptureError::Unavailable,
            });
        }
        return false;
    }

    void Stop() override {}

    SystemAudioCaptureStats stats() const override {
        return {};
    }
};

} // namespace

std::unique_ptr<ISystemAudioCapture> CreateSystemAudioCapture() {
    return std::make_unique<MacSystemAudioCaptureUnsupported>();
}

std::vector<SystemAudioOutput> EnumerateSystemAudioOutputs() {
    return {};
}

SystemAudioCapabilities QuerySystemAudioCapabilities() {
    return SystemAudioCapabilities{false, false, false};
}

bool SystemAudioSharingAvailable() {
    return false;
}

} // namespace livekit
