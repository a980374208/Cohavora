// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "../rtc/audio_frame.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace livekit {

struct SystemAudioOutput {
    std::string id; // PulseAudio sink identity, never an ADM display index.
    std::string name;
    bool is_default = false;
};

struct SystemAudioCaptureConfig {
    std::string output_id; // Empty follows the server's default output.
    // 0 = capture all system audio excluding Cohavora's own process tree (default).
    // Non-zero = capture ONLY the specified target application process tree (e.g. shared game window PID);
    // never falls back to capturing whole-system audio if the target process is missing, exits, or fails activation.
    std::uint32_t target_process_id = 0;
};

enum class SystemAudioCapturePhase { Connecting, Ready, Failed };
enum class SystemAudioCaptureError {
    None, Unavailable, Connect, OutputUnavailable, Format, Stream, TooManyStreams
};
struct SystemAudioCaptureStatus {
    SystemAudioCapturePhase phase = SystemAudioCapturePhase::Connecting;
    SystemAudioCaptureError error = SystemAudioCaptureError::None;
};
struct SystemAudioCaptureStats {
    std::uint64_t delivered_frames = 0;
    std::uint64_t dropped_samples = 0;
    std::uint64_t excluded_streams = 0;
    std::uint64_t route_changes = 0;
};

class ISystemAudioCapture {
public:
    using FrameCallback = std::function<void(const AudioFrame&)>;
    using StatusCallback = std::function<void(SystemAudioCaptureStatus)>;
    virtual ~ISystemAudioCapture() = default;
    // Nonblocking startup. Callbacks run on capture workers, never Qt/strand.
    virtual bool Start(SystemAudioCaptureConfig, FrameCallback, StatusCallback) = 0;
    // Cleanup worker only: joins capture and delivery workers. No later callbacks.
    virtual void Stop() = 0;
    virtual SystemAudioCaptureStats stats() const = 0;
};

// Cross-platform system-audio capture contract (48 kHz stereo / 10 ms PCM).
// - Linux: PulseAudio sink-input monitors mixed for a selected output sink;
//   each input MUST have a known PID distinct from this process.
// - Windows: WASAPI Process Loopback (Build 20348+) capturing audio across all
//   playback devices while excluding this process tree.
// Always independent of screen/window video selection.
struct SystemAudioCapabilities {
    bool available = false;
    bool supports_output_selection = false;
    bool supports_target_process_capture = false;
};

std::unique_ptr<ISystemAudioCapture> CreateSystemAudioCapture();
// Bounded blocking discovery; call on a discovery/cleanup worker, never Qt.
std::vector<SystemAudioOutput> EnumerateSystemAudioOutputs();
SystemAudioCapabilities QuerySystemAudioCapabilities();
bool SystemAudioSharingAvailable();

} // namespace livekit
