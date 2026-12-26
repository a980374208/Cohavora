// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <string>
#include <memory>
#include <atomic>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <vector>
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <wrl/client.h>
#include "wasapi_types.h"
#include "audio_source.h"
#include "audio_apm.h"

namespace livekit {

class WasapiNotificationClient;

class WasapiAudioCapture : public std::enable_shared_from_this<WasapiAudioCapture> {
public:
    static std::shared_ptr<WasapiAudioCapture> Create();

    WasapiAudioCapture();
    ~WasapiAudioCapture();

    WasapiAudioCapture(const WasapiAudioCapture&) = delete;
    WasapiAudioCapture& operator=(const WasapiAudioCapture&) = delete;

    // Initialize capturer
    bool Init(const WasapiCaptureConfig& config, std::shared_ptr<AudioSource> audio_source);

    // Wait for initial device startup result; returns false when no device is present while keeping hotplug monitoring active.
    bool Start();

    // Stop audio capture
    void Stop();

    // Whether the device has started successfully (an active background watcher thread alone does not imply device availability).
    bool IsRunning() const noexcept { return is_running_.load(); }

    // Capture thread notifies actual device state; callback must not block or invoke Start/Stop directly.
    // Qt callers must queue back to the session/UI owner and verify that the session is still valid.
    void SetCaptureStateCallback(std::function<void(bool)> callback);
    // Fires once for the first real 10 ms PCM frame produced by each selected
    // device generation. Synthetic loopback keepalive frames do not qualify.
    void SetDeviceFrameCallback(std::function<void(std::uint64_t)> callback);

    // Mute and volume control
    void SetMute(bool mute) noexcept { is_muted_.store(mute); }
    bool IsMuted() const noexcept { return is_muted_.load(); }

    void SetVolume(float volume) noexcept;
    float GetVolume() const noexcept { return volume_.load(); }

    // APM 3A (AEC/ANS/AGC) audio processing control
    void EnableApm(const ApmConfig& config = {}) {
        auto proc = AudioApmProcessor::Create(config);
        std::lock_guard<std::mutex> lock(apm_mutex_);
        apm_processor_ = std::move(proc);
    }
    void DisableApm() {
        std::lock_guard<std::mutex> lock(apm_mutex_);
        apm_processor_.reset();
    }
    std::shared_ptr<AudioApmProcessor> apm_processor() const {
        std::lock_guard<std::mutex> lock(apm_mutex_);
        return apm_processor_;
    }

    // Get current capture configuration
    WasapiCaptureConfig GetConfig() const;

    // Restart notification entry point on device hotplug or default device switch
    void OnDeviceChangedNotification();

    // Dynamically hot-switch input audio device (empty string selects system default microphone)
    bool SwitchDevice(const std::string& device_id);
    std::uint64_t SwitchDeviceTracked(const std::string& device_id);
    std::uint64_t activeDeviceGeneration() const noexcept {
        return active_device_generation_.load(std::memory_order_acquire);
    }

private:
    bool InitializeAudioClient();
    void CleanupAudioClient();
    void CaptureThreadLoop();
    void SetCaptureRunning(bool running, bool force_notification = false);
    void NotifyFirstDeviceFrame();

    WasapiCaptureConfig config_;
    std::shared_ptr<AudioSource> audio_source_;

    std::atomic<bool> is_running_{false};
    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> is_muted_{false};
    std::atomic<bool> device_changed_{false};
    std::atomic<float> volume_{1.0f};

    std::thread capture_thread_;
    std::mutex lifecycle_mutex_;
    mutable std::mutex state_mutex_;
    std::mutex startup_mutex_;
    std::condition_variable startup_condition_;
    bool startup_complete_{false};
    std::mutex callback_mutex_;
    std::function<void(bool)> capture_state_callback_;
    std::function<void(std::uint64_t)> device_frame_callback_;
    std::atomic<std::uint64_t> requested_device_generation_{1};
    std::atomic<std::uint64_t> active_device_generation_{0};
    std::atomic<std::uint64_t> notified_device_generation_{0};

    // Windows Core Audio COM interfaces
    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator_;
    Microsoft::WRL::ComPtr<IMMDevice> device_;
    Microsoft::WRL::ComPtr<IAudioClient> audio_client_;
    Microsoft::WRL::ComPtr<IAudioCaptureClient> capture_client_;
    WAVEFORMATEX* mix_format_{nullptr};

    HANDLE audio_event_{nullptr};
    HANDLE stop_event_{nullptr};

    // Hotplug listener
    Microsoft::WRL::ComPtr<WasapiNotificationClient> notify_client_;

    // WebRTC APM 3A processing module
    mutable std::mutex apm_mutex_;
    std::shared_ptr<AudioApmProcessor> apm_processor_;

    // Reusable 10ms capture chunk buffer owned by capture_thread_ and released via swap on stop.
    std::vector<int16_t> capture_chunk_scratch_;
};

} // namespace livekit
