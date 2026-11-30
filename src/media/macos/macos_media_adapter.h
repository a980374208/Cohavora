#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "render/api/render_native_frame_contract.h"
#include "render/native_video_frame_contract.h"

namespace livekit::macos {

// Platform-isolated desktop adapter contracts for macOS arm64.
// Implementations belong strictly in *_mac.mm translation units on Darwin hosts
// and must not leak Objective-C / AppKit / Metal headers into cohavora_kernel_rtc.

struct MacOsAudioDeviceDescriptor {
    std::string device_id;
    std::string localized_name;
    uint32_t nominal_sample_rate_hz = 48000;
    uint32_t channel_count = 1;
    bool is_default = false;
};

class IMacOsAudioAdapter {
public:
    virtual ~IMacOsAudioAdapter() = default;
    virtual std::vector<MacOsAudioDeviceDescriptor> EnumerateInputDevices() const = 0;
    virtual std::vector<MacOsAudioDeviceDescriptor> EnumerateOutputDevices() const = 0;
    virtual bool StartVoiceProcessingCapture(const std::string& device_id) = 0;
    virtual void StopVoiceProcessingCapture() = 0;
};

class IMacOsCameraAdapter {
public:
    using FrameCallback = std::function<void(const lk_native_frame_descriptor&)>;
    virtual ~IMacOsCameraAdapter() = default;
    virtual bool StartCapture(
        const std::string& device_id,
        uint32_t width,
        uint32_t height,
        uint32_t fps,
        FrameCallback callback) = 0;
    virtual void StopCapture() = 0;
};

class IMacOsScreenCaptureAdapter {
public:
    using FrameCallback = std::function<void(const lk_native_frame_descriptor&)>;
    virtual ~IMacOsScreenCaptureAdapter() = default;
    // ScreenCaptureKit SCStream source -> CVPixelBuffer (LK_NATIVE_FRAME_METAL_CVPIXELBUFFER)
    // paired with MTLSharedEvent (LK_NATIVE_SYNC_METAL_SHARED_EVENT).
    virtual bool StartScreenStream(
        uint64_t display_or_window_id,
        uint32_t target_fps,
        FrameCallback callback) = 0;
    virtual void StopScreenStream() = 0;
};

struct MacOsVideoToolboxCapabilities {
    bool h264_hw_encode = false;
    bool h265_hw_encode = false;
    bool h265_hw_decode = false;
    bool supports_cvpixelbuffer_zero_copy = false;
};

// Queries VideoToolbox encoder/decoder availability on Apple Silicon and checks
// failure handling against EvaluateHardwareEncoderFailurePolicy("videotoolbox", ...).
class IMacOsHardwareCodecAdapter {
public:
    virtual ~IMacOsHardwareCodecAdapter() = default;
    virtual MacOsVideoToolboxCapabilities QueryCapabilities() const = 0;
    virtual render::HardwareEncoderFailureAction FailurePolicyForPreference(
        const std::string& preference,
        bool hardware_retirement_failed) const noexcept {
        return render::EvaluateHardwareEncoderFailurePolicy(
            preference, hardware_retirement_failed);
    }
};

} // namespace livekit::macos
