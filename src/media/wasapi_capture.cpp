// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "wasapi_capture.h"
#include "telemetry/diagnostic_pipeline.h"
#include "telemetry/perf_probe_control.h"
#include "telemetry/thread_role_metrics.h"
#include "media_converters.h"
#include "wasapi_enumerator.h"
#include <windows.h>
#include <avrt.h>
#include <wrl/implements.h>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <chrono>
#include <cstdint>

namespace livekit {

// IMMNotificationClient implementation for monitoring device hotplug and default device changes
class WasapiNotificationClient : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
    IMMNotificationClient>
{
public:
    explicit WasapiNotificationClient(std::weak_ptr<WasapiAudioCapture> capture)
        : capture_(capture) {}


    STDMETHODIMP OnDeviceStateChanged(LPCWSTR /*pwstrDeviceId*/, DWORD /*dwNewState*/) override {
        NotifyOwner();
        return S_OK;
    }

    STDMETHODIMP OnDeviceAdded(LPCWSTR /*pwstrDeviceId*/) override {
        NotifyOwner();
        return S_OK;
    }

    STDMETHODIMP OnDeviceRemoved(LPCWSTR /*pwstrDeviceId*/) override {
        NotifyOwner();
        return S_OK;
    }

    STDMETHODIMP OnDefaultDeviceChanged(EDataFlow /*flow*/, ERole /*role*/, LPCWSTR /*pwstrDefaultDeviceId*/) override {
        NotifyOwner();
        return S_OK;
    }

    STDMETHODIMP OnPropertyValueChanged(LPCWSTR /*pwstrDeviceId*/, const PROPERTYKEY /*key*/) override {
        return S_OK;
    }

private:
    void NotifyOwner() {
        if (auto cap = capture_.lock()) {
            cap->OnDeviceChangedNotification();
        }
    }

    std::weak_ptr<WasapiAudioCapture> capture_;
    std::atomic<ULONG> ref_count_;
};

std::shared_ptr<WasapiAudioCapture> WasapiAudioCapture::Create() {
    return std::make_shared<WasapiAudioCapture>();
}

WasapiAudioCapture::WasapiAudioCapture() {
    audio_event_ = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    stop_event_ = CreateEvent(nullptr, TRUE, FALSE, nullptr);
}

WasapiAudioCapture::~WasapiAudioCapture() {
    Stop();
    if (audio_event_) {
        CloseHandle(audio_event_);
        audio_event_ = nullptr;
    }
    if (stop_event_) {
        CloseHandle(stop_event_);
        stop_event_ = nullptr;
    }
}

void WasapiAudioCapture::SetVolume(float volume) noexcept {
    if (volume < 0.0f) volume = 0.0f;
    if (volume > 4.0f) volume = 4.0f;
    volume_.store(volume);
}

WasapiCaptureConfig WasapiAudioCapture::GetConfig() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    return config_;
}

bool WasapiAudioCapture::Init(const WasapiCaptureConfig& config, std::shared_ptr<AudioSource> audio_source) {
    if (config.target_sample_rate < 8000 || config.target_sample_rate > 384000 ||
        config.target_channels < 1 || config.target_channels > 8 ||
        (config.target_sample_rate / 100) <= 0) {
        spdlog::error(
            "[WasapiAudioCapture] Invalid target audio config (sample_rate={}, channels={})",
            config.target_sample_rate,
            config.target_channels);
        return false;
    }
    std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (capture_thread_.joinable()) {
        spdlog::warn("[WasapiAudioCapture] Cannot Init while running. Call Stop() first.");
        return false;
    }

    config_ = config;
    requested_device_generation_.store(1, std::memory_order_release);
    active_device_generation_.store(0, std::memory_order_release);
    notified_device_generation_.store(0, std::memory_order_release);
    audio_source_ = audio_source;
    {
        std::lock_guard<std::mutex> apm_lock(apm_mutex_);
        if (!apm_processor_) {
            apm_processor_ = AudioApmProcessor::Create();
        }
    }
    return true;
}

bool WasapiAudioCapture::InitializeAudioClient() {
    CleanupAudioClient();
    const auto config = GetConfig();

    if (!enumerator_) {
        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                      __uuidof(IMMDeviceEnumerator), &enumerator_);
        if (FAILED(hr) || !enumerator_) {
            spdlog::error("[WasapiAudioCapture] Failed to create MMDeviceEnumerator, hr=0x{:08x}", static_cast<uint32_t>(hr));
            return false;
        }

        // Register global hotplug listener (detects later insertions even if no microphone is currently attached)
        if (config.auto_reconnect) {
            notify_client_ = Microsoft::WRL::Make<WasapiNotificationClient>(weak_from_this());
            enumerator_->RegisterEndpointNotificationCallback(notify_client_.Get());
        }
    }

    EDataFlow data_flow = (config.type == WasapiCaptureType::Microphone) ? eCapture : eRender;
    HRESULT hr = S_OK;

    if (config.device_id.empty()) {
        // "System default" matches the Windows default device (eConsole) rather than prioritizing the default communications device.
        hr = enumerator_->GetDefaultAudioEndpoint(data_flow, eConsole, &device_);
        if (FAILED(hr) || !device_) {
            hr = enumerator_->GetDefaultAudioEndpoint(data_flow, eMultimedia, &device_);
        }
    } else {
        // Use specified device ID
        int len = MultiByteToWideChar(CP_UTF8, 0, config.device_id.c_str(), -1, nullptr, 0);
        if (len <= 0) return false;
        std::wstring w_id(len, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, config.device_id.c_str(), -1, &w_id[0], len);
        hr = enumerator_->GetDevice(w_id.c_str(), &device_);
    }

    if (FAILED(hr) || !device_) {
        spdlog::warn("[WasapiAudioCapture] Audio device endpoint not found (no active mic/headset currently). Waiting for device insertion...");
        return false;
    }

    hr = device_->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &audio_client_);
    if (FAILED(hr) || !audio_client_) {
        spdlog::error("[WasapiAudioCapture] Failed to activate IAudioClient, hr=0x{:08x}", static_cast<uint32_t>(hr));
        return false;
    }

    hr = audio_client_->GetMixFormat(&mix_format_);
    if (FAILED(hr) || !mix_format_) {
        spdlog::error("[WasapiAudioCapture] Failed to GetMixFormat, hr=0x{:08x}", static_cast<uint32_t>(hr));
        return false;
    }

    DWORD stream_flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
    if (config.type == WasapiCaptureType::DesktopLoopback) {
        stream_flags |= AUDCLNT_STREAMFLAGS_LOOPBACK;
    }

    bool initialized_low_latency = false;
    if (config.type == WasapiCaptureType::Microphone) {
        Microsoft::WRL::ComPtr<IAudioClient3> client3;
        if (SUCCEEDED(audio_client_.As(&client3)) && client3) {
            AudioClientProperties props{};
            props.cbSize = sizeof(AudioClientProperties);
            props.bIsOffload = FALSE;
            props.eCategory = AudioCategory_Communications;
            if (apm_processor_ &&
                apm_processor_->GetPlatform3aDirective().disable_platform_ns != 0) {
                props.Options = AUDCLNT_STREAMOPTIONS_RAW;
            }
            (void)client3->SetClientProperties(&props);

            UINT32 default_period = 0;
            UINT32 fundamental_period = 0;
            UINT32 min_period = 0;
            UINT32 max_period = 0;
            if (SUCCEEDED(client3->GetSharedModeEnginePeriod(
                    mix_format_, &default_period, &fundamental_period, &min_period, &max_period)) &&
                min_period > 0 && default_period > 0) {
                const UINT32 target_period = (min_period <= default_period) ? min_period : default_period;
                const HRESULT hr3 = client3->InitializeSharedAudioStream(
                    stream_flags,
                    target_period,
                    mix_format_,
                    nullptr);
                if (SUCCEEDED(hr3)) {
                    initialized_low_latency = true;
                    spdlog::info(
                        "[WasapiAudioCapture] IAudioClient3 low-latency stream active (period={} frames, min={}, default={}, sr={}Hz)",
                        target_period, min_period, default_period, mix_format_->nSamplesPerSec);
                }
            }
        }
    }

    if (!initialized_low_latency) {
        // Low-latency ring buffer duration (10ms..40ms, default 20ms instead of 200ms).
        const int clamped_ms = std::clamp(config.buffer_duration_ms, 10, 40);
        const REFERENCE_TIME requested_duration = static_cast<REFERENCE_TIME>(clamped_ms) * 10000;
        hr = audio_client_->Initialize(
            AUDCLNT_SHAREMODE_SHARED,
            stream_flags,
            requested_duration,
            0,
            mix_format_,
            nullptr
        );
        if (FAILED(hr)) {
            spdlog::error("[WasapiAudioCapture] IAudioClient::Initialize failed, hr=0x{:08x}", static_cast<uint32_t>(hr));
            return false;
        }
    }

    hr = audio_client_->SetEventHandle(audio_event_);
    if (FAILED(hr)) {
        spdlog::error("[WasapiAudioCapture] SetEventHandle failed, hr=0x{:08x}", static_cast<uint32_t>(hr));
        return false;
    }

    hr = audio_client_->GetService(__uuidof(IAudioCaptureClient), &capture_client_);
    if (FAILED(hr) || !capture_client_) {
        spdlog::error("[WasapiAudioCapture] Failed to get IAudioCaptureClient, hr=0x{:08x}", static_cast<uint32_t>(hr));
        return false;
    }

    return true;
}

void WasapiAudioCapture::CleanupAudioClient() {
    if (audio_client_) {
        audio_client_->Stop();
        audio_client_.Reset();
    }
    capture_client_.Reset();
    device_.Reset();

    if (mix_format_) {
        CoTaskMemFree(mix_format_);
        mix_format_ = nullptr;
    }
}

void WasapiAudioCapture::OnDeviceChangedNotification() {
    spdlog::info("[WasapiAudioCapture] Audio endpoint / device change event received (Headset/Mic plugged or default device changed).");
    device_changed_.store(true);
    if (audio_event_) {
        SetEvent(audio_event_);
    }
}

bool WasapiAudioCapture::SwitchDevice(const std::string& device_id) {
    return SwitchDeviceTracked(device_id) != 0;
}

std::uint64_t WasapiAudioCapture::SwitchDeviceTracked(
        const std::string& device_id) {
    std::lock_guard<std::mutex> lock(state_mutex_);
    if (config_.device_id == device_id && is_running_.load()) {
        return active_device_generation_.load(std::memory_order_acquire);
    }
    config_.device_id = device_id;
    const auto generation = requested_device_generation_.fetch_add(
        1, std::memory_order_acq_rel) + 1;
    spdlog::info("[WasapiAudioCapture] Switching microphone device (device={})",
                 device_id.empty() ? "default" : "selected");
    OnDeviceChangedNotification();
    return generation;
}

bool WasapiAudioCapture::Start() {
    std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
    if (capture_thread_.joinable()) return is_running_.load();
    if (!audio_event_ || !stop_event_ || !audio_source_) return false;

    ResetEvent(audio_event_);
    ResetEvent(stop_event_);
    stop_requested_.store(false);
    device_changed_.store(false);
    std::unique_lock<std::mutex> startup_lock(startup_mutex_);
    startup_complete_ = false;

    try {
        capture_thread_ = std::thread(&WasapiAudioCapture::CaptureThreadLoop, this);
    } catch (...) {
        spdlog::error("[WasapiAudioCapture] Failed to start capture worker thread");
        return false;
    }
    if (!startup_condition_.wait_for(startup_lock, std::chrono::seconds(3),
                                     [this] { return startup_complete_; })) {
        spdlog::warn("[WasapiAudioCapture] Initial device startup timed out; awaiting device state notification.");
        return false;
    }
    return is_running_.load();
}

void WasapiAudioCapture::Stop() {
    std::lock_guard<std::mutex> lifecycle_lock(lifecycle_mutex_);
    stop_requested_.store(true);
    if (stop_event_) {
        SetEvent(stop_event_);
    }

    if (capture_thread_.joinable()) {
        capture_thread_.join();
    }
    std::vector<int16_t>{}.swap(capture_chunk_scratch_);
    is_running_.store(false);
    active_device_generation_.store(0, std::memory_order_release);
}

void WasapiAudioCapture::SetCaptureStateCallback(std::function<void(bool)> callback) {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    capture_state_callback_ = std::move(callback);
}

void WasapiAudioCapture::SetDeviceFrameCallback(
        std::function<void(std::uint64_t)> callback) {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    device_frame_callback_ = std::move(callback);
}

void WasapiAudioCapture::NotifyFirstDeviceFrame() {
    const auto generation = active_device_generation_.load(std::memory_order_acquire);
    if (generation == 0) return;
    auto notified = notified_device_generation_.load(std::memory_order_acquire);
    while (generation > notified &&
           !notified_device_generation_.compare_exchange_weak(
               notified, generation, std::memory_order_acq_rel)) {
    }
    if (generation <= notified) return;
    std::function<void(std::uint64_t)> callback;
    {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        callback = device_frame_callback_;
    }
    if (callback) callback(generation);
}

void WasapiAudioCapture::SetCaptureRunning(bool running, bool force_notification) {
    const bool changed = is_running_.exchange(running) != running;
    if (!changed && !force_notification) return;
    std::function<void(bool)> callback;
    {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        callback = capture_state_callback_;
    }
    if (callback) callback(running);
}

void WasapiAudioCapture::CaptureThreadLoop() {
    HRESULT hr_co = E_FAIL;
    HANDLE mmcss_handle = nullptr;
    bool startup_completed = false;
    const auto emit_capture_state = [](diagnostic::Outcome outcome,
                                       diagnostic::DeviceSwitchReason reason) {
        diagnostic::Event event;
        event.kind = diagnostic::EventKind::DeviceCaptureTerminal;
        event.thread_role = diagnostic::ThreadRole::Media;
        event.media_kind = diagnostic::MediaKind::Audio;
        event.outcome = outcome;
        event.device_switch_reason = reason;
        diagnostic::EmitBusinessEvent(event);
    };
    auto complete_startup = [this, &startup_completed]() {
        if (startup_completed) return;
        startup_completed = true;
        {
            std::lock_guard<std::mutex> lock(startup_mutex_);
            startup_complete_ = true;
        }
        startup_condition_.notify_all();
    };
    const auto cleanup_all = [&]() noexcept {
        try {
            CleanupAudioClient();
        } catch (...) {
        }
        try {
            SetCaptureRunning(false);
        } catch (...) {
        }
        complete_startup();
        try {
            if (enumerator_ && notify_client_) {
                enumerator_->UnregisterEndpointNotificationCallback(notify_client_.Get());
                notify_client_.Reset();
            }
            enumerator_.Reset();
        } catch (...) {
        }
        if (mmcss_handle) {
            AvRevertMmThreadCharacteristics(mmcss_handle);
            mmcss_handle = nullptr;
        }
        if (SUCCEEDED(hr_co)) {
            CoUninitialize();
            hr_co = E_FAIL;
        }
        std::vector<int16_t>{}.swap(capture_chunk_scratch_);
    };

    try {
    if (telemetry::PerfProbeControl::Global().enabled()) {
        telemetry::EnsureCurrentThreadRoleRegistered(telemetry::ThreadRole::AudioPipeline);
    }
    hr_co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const auto config = GetConfig();
    if (FAILED(hr_co)) {
        spdlog::error("[WasapiAudioCapture] COM initialization failed, hr=0x{:08x}", static_cast<uint32_t>(hr_co));
        SetCaptureRunning(false, true);
        cleanup_all();
        return;
    }

    // Register thread with MMCSS for high-priority Pro Audio capture scheduling
    DWORD task_index = 0;
    mmcss_handle = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_index);
    if (!mmcss_handle) {
        spdlog::debug("[WasapiAudioCapture] AvSetMmThreadCharacteristicsW Pro Audio fallback to Audio");
        mmcss_handle = AvSetMmThreadCharacteristicsW(L"Audio", &task_index);
    }

    auto flush_stale_packets = [this]() {
        if (!capture_client_) return;
        UINT32 stale_packets = 0;
        if (SUCCEEDED(capture_client_->GetNextPacketSize(&stale_packets))) {
            while (stale_packets > 0) {
                BYTE* pStale = nullptr;
                UINT32 staleFrames = 0;
                DWORD staleFlags = 0;
                if (SUCCEEDED(capture_client_->GetBuffer(&pStale, &staleFrames, &staleFlags, nullptr, nullptr))) {
                    capture_client_->ReleaseBuffer(staleFrames);
                } else {
                    break;
                }
                if (FAILED(capture_client_->GetNextPacketSize(&stale_packets))) break;
            }
        }
    };

    std::vector<int16_t> fifo_buffer;
    fifo_buffer.reserve(8192);
    size_t fifo_read_offset = 0;
    std::vector<int16_t> pcm_out;
    pcm_out.reserve(4096);
    auto fifo_available = [&]() noexcept -> size_t {
        return fifo_buffer.size() - fifo_read_offset;
    };
    auto fifo_consume = [&](size_t count) noexcept {
        fifo_read_offset += count;
        if (fifo_read_offset >= fifo_buffer.size()) {
            fifo_buffer.clear();
            fifo_read_offset = 0;
        } else if (fifo_read_offset >= 4096 && fifo_read_offset * 2 >= fifo_buffer.size()) {
            const size_t rem = fifo_buffer.size() - fifo_read_offset;
            std::memmove(fifo_buffer.data(), fifo_buffer.data() + fifo_read_offset, rem * sizeof(int16_t));
            fifo_buffer.resize(rem);
            fifo_read_offset = 0;
        }
    };
    const int frames_per_10ms = config.target_sample_rate / 100;
    if (frames_per_10ms <= 0 || config.target_channels <= 0) {
        spdlog::error("[WasapiAudioCapture] Invalid 10ms frame parameters (rate={}, channels={})",
                      config.target_sample_rate, config.target_channels);
        complete_startup();
        return;
    }
    const size_t samples_per_10ms =
        static_cast<size_t>(frames_per_10ms) * static_cast<size_t>(config.target_channels);
    const uint64_t warmup_total_frames = std::max<uint64_t>(
        1, static_cast<uint64_t>(config.target_sample_rate) * 200 / 1000);
    uint64_t warmup_frames_processed = 0;
    auto last_packet_time = std::chrono::steady_clock::now();
    auto restart_audio_client = [&]() {
        const auto restart_generation = requested_device_generation_.load(
            std::memory_order_acquire);
        SetCaptureRunning(false);
        active_device_generation_.store(0, std::memory_order_release);
        fifo_buffer.clear();
        fifo_read_offset = 0;
        warmup_frames_processed = 0;
        bool started = false;
        if (!stop_requested_.load() && InitializeAudioClient()) {
            flush_stale_packets();
            const HRESULT hr = audio_client_->Start();
            started = SUCCEEDED(hr);
            if (!started) {
                spdlog::error("[WasapiAudioCapture] IAudioClient::Start failed, hr=0x{:08x}", static_cast<uint32_t>(hr));
            }
        }
        if (!started) CleanupAudioClient();
        if (started) {
            active_device_generation_.store(
                restart_generation, std::memory_order_release);
        }
        last_packet_time = std::chrono::steady_clock::now();
        SetCaptureRunning(started, true);
        return started;
    };

    // Attempt initial setup (if no microphone is plugged in yet, keep the watcher thread alive waiting for insertion)
    if (!restart_audio_client()) {
        spdlog::info("[WasapiAudioCapture] No audio device on startup. Background watcher is listening for hotplug...");
    }
    complete_startup();

    HANDLE wait_handles[2] = { stop_event_, audio_event_ };

    while (!stop_requested_.load()) {
        if (telemetry::PerfProbeControl::Global().enabled()) {
            telemetry::EnsureCurrentThreadRoleRegistered(telemetry::ThreadRole::AudioPipeline);
        }
        DWORD wait_res = WaitForMultipleObjects(2, wait_handles, FALSE, 20); // 20ms timeout

        if (wait_res == WAIT_OBJECT_0) {
            // Stop requested
            break;
        }
        if (wait_res == WAIT_FAILED) {
            spdlog::error("[WasapiAudioCapture] Capture event wait failed, error={}", GetLastError());
            break;
        }

        if (device_changed_.exchange(false)) {
            spdlog::info("[WasapiAudioCapture] Device changed event triggered. Re-initializing audio client to new default device...");
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            if (restart_audio_client()) {
                spdlog::info("[WasapiAudioCapture] Audio client successfully restarted on newly plugged/selected device!");
            }
            continue;
        }

        if (!capture_client_ || !audio_client_) {
            continue;
        }

        UINT32 next_packet_size = 0;
        HRESULT hr = capture_client_->GetNextPacketSize(&next_packet_size);

        if (FAILED(hr)) {
            SetCaptureRunning(false);
            // Device may have been disconnected or require re-initialization
            if (config.auto_reconnect && (hr == AUDCLNT_E_DEVICE_INVALIDATED || hr == AUDCLNT_E_RESOURCES_INVALIDATED || hr == AUDCLNT_E_SERVICE_NOT_RUNNING)) {
                spdlog::warn("[WasapiAudioCapture] Audio device invalidated (hr=0x{:08x}). Attempting to re-initialize...", static_cast<uint32_t>(hr));
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                restart_audio_client();
            } else {
                CleanupAudioClient();
            }
            continue;
        }

        bool captured_any = false;
        while (next_packet_size > 0 && !stop_requested_.load()) {
            BYTE* pData = nullptr;
            UINT32 numFramesAvailable = 0;
            DWORD flags = 0;
            UINT64 devPos = 0;
            UINT64 qpcPos = 0;

            hr = capture_client_->GetBuffer(&pData, &numFramesAvailable, &flags, &devPos, &qpcPos);
            if (SUCCEEDED(hr)) {
                captured_any = true;
                last_packet_time = std::chrono::steady_clock::now();

                bool is_silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) || is_muted_.load();
                float current_vol = volume_.load();

                pcm_out.clear();
                if (!is_silent && pData) {
                    MediaConverters::ProcessWasapiAudioBuffer(
                        pData,
                        numFramesAvailable,
                        mix_format_,
                        config.target_sample_rate,
                        config.target_channels,
                        pcm_out
                    );

                    // Apply software volume scaling
                    if (std::abs(current_vol - 1.0f) > 0.01f) {
                        for (auto& sample : pcm_out) {
                            float scaled = sample * current_vol;
                            if (scaled > 32767.0f) scaled = 32767.0f;
                            else if (scaled < -32768.0f) scaled = -32768.0f;
                            sample = static_cast<int16_t>(scaled);
                        }
                    }
                } else {
                    // Fill with zeros while muted
                    uint32_t target_frames = static_cast<uint32_t>(
                        static_cast<uint64_t>(numFramesAvailable) * config.target_sample_rate / mix_format_->nSamplesPerSec);
                    if (target_frames == 0) target_frames = 1;
                    pcm_out.assign(target_frames * config.target_channels, 0);
                }

                // Track elapsed duration by actual audio frames rather than WASAPI packet count. Silent packets
                // also advance the device warmup window so late speech is not erroneously faded in again.
                if (!pcm_out.empty() && warmup_frames_processed < warmup_total_frames) {
                    const size_t channels = std::max(1, config.target_channels);
                    const size_t frames = pcm_out.size() / channels;
                    for (size_t frame = 0; frame < frames; ++frame) {
                        const uint64_t numerator = std::min(warmup_frames_processed,
                                                            warmup_total_frames);
                        for (size_t channel = 0; channel < channels; ++channel) {
                            const size_t index = frame * channels + channel;
                            const int64_t scaled = static_cast<int64_t>(pcm_out[index]) *
                                                   static_cast<int64_t>(numerator) /
                                                   static_cast<int64_t>(warmup_total_frames);
                            pcm_out[index] = static_cast<int16_t>(scaled);
                        }
                        if (warmup_frames_processed < warmup_total_frames) {
                            ++warmup_frames_processed;
                        }
                    }
                }

                if (!pcm_out.empty()) {
                    fifo_buffer.insert(fifo_buffer.end(), pcm_out.begin(), pcm_out.end());
                }

                hr = capture_client_->ReleaseBuffer(numFramesAvailable);
            }
            if (FAILED(hr)) break;

            hr = capture_client_->GetNextPacketSize(&next_packet_size);
            if (FAILED(hr)) break;
        }
        if (FAILED(hr)) {
            SetCaptureRunning(false);
            CleanupAudioClient();
            fifo_buffer.clear();
            fifo_read_offset = 0;
            device_changed_.store(config.auto_reconnect);
            continue;
        }

        // Slice uniformly into 10ms chunks for APM and WebRTC AudioSource (WebRTC/APM strictly requires 10ms frames)
        std::shared_ptr<AudioApmProcessor> apm;
        {
            std::lock_guard<std::mutex> apm_lock(apm_mutex_);
            apm = apm_processor_;
        }
        while (samples_per_10ms > 0 && fifo_available() >= samples_per_10ms && audio_source_) {
            const int16_t* slice_begin = fifo_buffer.data() + fifo_read_offset;
            capture_chunk_scratch_.assign(slice_begin, slice_begin + samples_per_10ms);
            fifo_consume(samples_per_10ms);

            AudioFrame frame(std::move(capture_chunk_scratch_), config.target_sample_rate, config.target_channels, frames_per_10ms);
            if (apm) {
                AudioFrame processed = apm->ProcessCaptureFrame(frame);
                audio_source_->captureFrame(processed);
            } else {
                audio_source_->captureFrame(frame);
            }
            capture_chunk_scratch_ = std::move(frame.data());
            NotifyFirstDeviceFrame();
        }

        // Microphone capture watchdog: if no audio packet arrives for over 1s (common when headset hotplug silently stalls the driver), hot-reconnect automatically
        if (!captured_any && config.type == WasapiCaptureType::Microphone && config.auto_reconnect) {
            auto now = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_packet_time).count();
            if (elapsed >= 1000) {
                last_packet_time = now;
                emit_capture_state(diagnostic::Outcome::Failure,
                    diagnostic::DeviceSwitchReason::CaptureStalled);
                if (restart_audio_client()) {
                    emit_capture_state(diagnostic::Outcome::Success,
                        diagnostic::DeviceSwitchReason::Completed);
                }
            }
        }

        // In Loopback mode, WASAPI emits no audio packets when no application is playing sound.
        // Following OBS behavior: if >40ms elapses with no data, inject 20ms of silence to keep the WebRTC clock synchronized.
        if (!captured_any && config.type == WasapiCaptureType::DesktopLoopback) {
            auto now = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_packet_time).count();
            if (elapsed >= 40) {
                last_packet_time = now;
                fifo_buffer.insert(fifo_buffer.end(), samples_per_10ms * 2, 0);
                while (fifo_available() >= samples_per_10ms && audio_source_) {
                    const int16_t* slice_begin = fifo_buffer.data() + fifo_read_offset;
                    capture_chunk_scratch_.assign(slice_begin, slice_begin + samples_per_10ms);
                    fifo_consume(samples_per_10ms);

                    AudioFrame silent_frame(std::move(capture_chunk_scratch_), config.target_sample_rate, config.target_channels, frames_per_10ms);
                    audio_source_->captureFrame(silent_frame);
                    capture_chunk_scratch_ = std::move(silent_frame.data());
                }
            }
        }
    }
    } catch (...) {
        spdlog::error("[WasapiAudioCapture] Unhandled exception in capture worker loop");
        try {
            emit_capture_state(diagnostic::Outcome::Failure,
                diagnostic::DeviceSwitchReason::CaptureStalled);
        } catch (...) {
        }
        try {
            SetCaptureRunning(false, true);
        } catch (...) {
        }
    }

    cleanup_all();
}

} // namespace livekit
