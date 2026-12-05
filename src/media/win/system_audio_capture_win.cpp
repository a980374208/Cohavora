// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "media/system_audio_capture.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <propsys.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <avrt.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace livekit {
namespace {

using Microsoft::WRL::ComPtr;

constexpr std::uint32_t kSampleRate = 48000;
constexpr std::uint16_t kChannels = 2;
constexpr std::uint16_t kBitsPerSample = 16;
constexpr std::size_t kFrameSamplesPerChannel = 480; // 10 ms at 48 kHz
constexpr std::size_t kFrameTotalSamples = kFrameSamplesPerChannel * kChannels;
constexpr REFERENCE_TIME kBufferDurationHns = 200000; // 20 ms in 100-ns units
constexpr DWORD kActivationTimeoutMs = 3000;
constexpr DWORD kProbeTimeoutMs = 1500;
constexpr DWORD kWaitTimeoutMs = 20;
constexpr auto kSilenceKeepaliveInterval = std::chrono::milliseconds(30);
constexpr auto kProbeFailureCooldown = std::chrono::seconds(10);
constexpr std::size_t kMaxPendingSamples = kFrameTotalSamples * 20; // 200 ms bounded ceiling
constexpr int kMaxReinitAttempts = 3;

constexpr ULONG kWindows11OrWin10FeBuild = 20348;

using ActivateAudioInterfaceAsyncFn = HRESULT(WINAPI*)(
    LPCWSTR deviceInterfacePath,
    REFIID riid,
    PROPVARIANT* activationParams,
    IActivateAudioInterfaceCompletionHandler* completionHandler,
    IActivateAudioInterfaceAsyncOperation** activationOperation);

bool IsProcessLoopbackOsSupported() {
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return false;
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    auto rtl_get_version = reinterpret_cast<RtlGetVersionFn>(
        GetProcAddress(ntdll, "RtlGetVersion"));
    if (!rtl_get_version) return false;
    OSVERSIONINFOW osvi{};
    osvi.dwOSVersionInfoSize = sizeof(osvi);
    if (rtl_get_version(&osvi) != 0) return false;
    return osvi.dwMajorVersion > 10 ||
           (osvi.dwMajorVersion == 10 && osvi.dwBuildNumber >= kWindows11OrWin10FeBuild);
}

ActivateAudioInterfaceAsyncFn ResolveActivateAudioInterfaceAsync() {
    static std::once_flag once;
    static ActivateAudioInterfaceAsyncFn fn = nullptr;
    std::call_once(once, [] {
        HMODULE mmdevapi = LoadLibraryW(L"mmdevapi.dll");
        if (mmdevapi) {
            fn = reinterpret_cast<ActivateAudioInterfaceAsyncFn>(
                GetProcAddress(mmdevapi, "ActivateAudioInterfaceAsync"));
        }
    });
    return fn;
}

WAVEFORMATEX BuildCaptureFormat() {
    WAVEFORMATEX fmt{};
    fmt.wFormatTag = WAVE_FORMAT_PCM;
    fmt.nChannels = kChannels;
    fmt.nSamplesPerSec = kSampleRate;
    fmt.wBitsPerSample = kBitsPerSample;
    fmt.nBlockAlign = static_cast<WORD>(kChannels * (kBitsPerSample / 8));
    fmt.nAvgBytesPerSec = kSampleRate * fmt.nBlockAlign;
    fmt.cbSize = 0;
    return fmt;
}

SystemAudioCaptureError MapCaptureHresult(HRESULT hr) {
    if (hr == E_NOINTERFACE || hr == REGDB_E_CLASSNOTREG ||
        hr == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED)) {
        return SystemAudioCaptureError::Unavailable;
    }
    if (hr == AUDCLNT_E_UNSUPPORTED_FORMAT) {
        return SystemAudioCaptureError::Format;
    }
    if (hr == HRESULT_FROM_WIN32(ERROR_TIMEOUT)) {
        return SystemAudioCaptureError::Connect;
    }
    return SystemAudioCaptureError::Stream;
}

bool IsRecoverableStreamError(HRESULT hr) {
    return hr == AUDCLNT_E_DEVICE_INVALIDATED ||
           hr == AUDCLNT_E_RESOURCES_INVALIDATED ||
           hr == AUDCLNT_E_SERVICE_NOT_RUNNING;
}

class ProcessLoopbackCompletionHandler final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
    IActivateAudioInterfaceCompletionHandler,
    Microsoft::WRL::FtmBase> {
public:
    ProcessLoopbackCompletionHandler()
        : done_event_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}

    ~ProcessLoopbackCompletionHandler() override {
        if (done_event_) {
            CloseHandle(done_event_);
            done_event_ = nullptr;
        }
    }

    HANDLE done_event() const noexcept { return done_event_; }

    STDMETHOD(ActivateCompleted)(IActivateAudioInterfaceAsyncOperation* operation) override {
        if (!operation) {
            {
                std::lock_guard lock(mutex_);
                hr_ = E_INVALIDARG;
            }
            if (done_event_) SetEvent(done_event_);
            return S_OK;
        }
        HRESULT activate_hr = E_FAIL;
        ComPtr<IUnknown> unknown;
        HRESULT hr = operation->GetActivateResult(&activate_hr, &unknown);
        ComPtr<IAudioClient> client;
        if (SUCCEEDED(hr)) hr = activate_hr;
        if (SUCCEEDED(hr) && unknown) hr = unknown.As(&client);
        if (SUCCEEDED(hr) && !client) hr = E_NOINTERFACE;
        {
            std::lock_guard lock(mutex_);
            hr_ = hr;
            client_ = std::move(client);
        }
        if (done_event_) SetEvent(done_event_);
        return S_OK;
    }

    HRESULT TakeResult(ComPtr<IAudioClient>& out_client) {
        std::lock_guard lock(mutex_);
        out_client = client_;
        return hr_;
    }

private:
    HANDLE done_event_ = nullptr;
    std::mutex mutex_;
    HRESULT hr_ = E_PENDING;
    ComPtr<IAudioClient> client_;
};

HRESULT ActivateRawProcessLoopbackClient(
    ActivateAudioInterfaceAsyncFn activate_fn,
    DWORD timeout_ms,
    HANDLE stop_event,
    ComPtr<IAudioClient>& out_client,
    bool* out_cancelled) {
    if (out_cancelled) *out_cancelled = false;
    out_client.Reset();
    if (!activate_fn) return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);

    auto handler = Microsoft::WRL::Make<ProcessLoopbackCompletionHandler>();
    if (!handler || !handler->done_event()) return E_OUTOFMEMORY;

    AUDIOCLIENT_ACTIVATION_PARAMS params{};
    params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    params.ProcessLoopbackParams.TargetProcessId = GetCurrentProcessId();
    params.ProcessLoopbackParams.ProcessLoopbackMode =
        PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE;

    PROPVARIANT activate_params{};
    PropVariantInit(&activate_params);
    activate_params.vt = VT_BLOB;
    activate_params.blob.cbSize = sizeof(params);
    activate_params.blob.pBlobData = reinterpret_cast<BYTE*>(&params);

    ComPtr<IActivateAudioInterfaceAsyncOperation> async_op;
    HRESULT hr = activate_fn(
        VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,
        __uuidof(IAudioClient),
        &activate_params,
        handler.Get(),
        &async_op);
    if (FAILED(hr)) return hr;

    if (stop_event) {
        HANDLE handles[2] = {stop_event, handler->done_event()};
        const DWORD wait_rc = WaitForMultipleObjects(2, handles, FALSE, timeout_ms);
        if (wait_rc == WAIT_OBJECT_0) {
            if (out_cancelled) *out_cancelled = true;
            return E_ABORT;
        }
        if (wait_rc != WAIT_OBJECT_0 + 1) {
            return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        }
    } else {
        const DWORD wait_rc = WaitForSingleObject(handler->done_event(), timeout_ms);
        if (wait_rc != WAIT_OBJECT_0) {
            return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        }
    }
    return handler->TakeResult(out_client);
}

HRESULT ActivateAndInitializeProcessLoopback(
    DWORD timeout_ms,
    HANDLE stop_event,
    ComPtr<IAudioClient>& out_client,
    bool* out_cancelled) {
    if (out_cancelled) *out_cancelled = false;
    out_client.Reset();
    if (!IsProcessLoopbackOsSupported()) {
        return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
    }
    auto activate_fn = ResolveActivateAudioInterfaceAsync();
    if (!activate_fn) {
        return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
    }

    ComPtr<IAudioClient> client;
    HRESULT hr = ActivateRawProcessLoopbackClient(
        activate_fn, timeout_ms, stop_event, client, out_cancelled);
    if (FAILED(hr) || !client) return hr;

    WAVEFORMATEX fmt = BuildCaptureFormat();
    constexpr DWORD kAutoConvertFlags =
        AUDCLNT_STREAMFLAGS_LOOPBACK |
        AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
        AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    hr = client->Initialize(
        AUDCLNT_SHAREMODE_SHARED, kAutoConvertFlags, kBufferDurationHns, 0, &fmt, nullptr);
    if (hr == E_INVALIDARG || hr == AUDCLNT_E_UNSUPPORTED_FORMAT) {
        // Re-activate on a clean client and try Process Loopback without
        // AUTOCONVERTPCM in case a specific build rejects those flags. Never
        // fall back to Endpoint Loopback.
        client.Reset();
        hr = ActivateRawProcessLoopbackClient(
            activate_fn, timeout_ms, stop_event, client, out_cancelled);
        if (FAILED(hr) || !client) return hr;
        constexpr DWORD kPlainFlags =
            AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
        hr = client->Initialize(
            AUDCLNT_SHAREMODE_SHARED, kPlainFlags, kBufferDurationHns, 0, &fmt, nullptr);
    }
    if (FAILED(hr)) return hr;

    out_client = std::move(client);
    return S_OK;
}

bool RunProcessLoopbackCapabilityProbe() {
    if (!IsProcessLoopbackOsSupported() || !ResolveActivateAudioInterfaceAsync()) {
        return false;
    }
    bool ok = false;
    HRESULT probe_hr = E_FAIL;
    std::thread probe_thread([&] {
        const HRESULT co_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const bool should_uninit = SUCCEEDED(co_hr);
        if (FAILED(co_hr) && co_hr != RPC_E_CHANGED_MODE) {
            probe_hr = co_hr;
            return;
        }
        {
            ComPtr<IAudioClient> client;
            bool cancelled = false;
            probe_hr = ActivateAndInitializeProcessLoopback(
                kProbeTimeoutMs, nullptr, client, &cancelled);
            ok = SUCCEEDED(probe_hr) && client;
        }
        if (should_uninit) {
            CoUninitialize();
        }
    });
    probe_thread.join();
    if (!ok) {
        spdlog::warn("[SystemAudioWin] Process Loopback probe failed (hr=0x{:08x})",
                     static_cast<std::uint32_t>(probe_hr));
    } else {
        spdlog::info("[SystemAudioWin] Process Loopback capability probe succeeded (48kHz stereo PCM)");
    }
    return ok;
}

class WinProcessLoopbackAudioCapture final : public ISystemAudioCapture {
public:
    ~WinProcessLoopbackAudioCapture() override { Stop(); }

    bool Start(SystemAudioCaptureConfig, FrameCallback frame, StatusCallback status) override {
        if (!frame || !status) return false;
        std::lock_guard lifecycle_lock(lifecycle_mutex_);
        if (worker_.joinable() || stop_event_ != nullptr) return false;

        stop_requested_.store(false, std::memory_order_release);
        delivered_frames_.store(0, std::memory_order_relaxed);
        dropped_samples_.store(0, std::memory_order_relaxed);
        route_changes_.store(0, std::memory_order_relaxed);

        stop_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!stop_event_) return false;

        frame_cb_ = std::move(frame);
        status_cb_ = std::move(status);
        worker_ = std::thread([this] { CaptureLoop(); });
        return true;
    }

    void Stop() override {
        std::lock_guard lifecycle_lock(lifecycle_mutex_);
        stop_requested_.store(true, std::memory_order_release);
        if (stop_event_) {
            SetEvent(stop_event_);
        }
        if (worker_.joinable()) {
            worker_.join();
        }
        if (stop_event_) {
            CloseHandle(stop_event_);
            stop_event_ = nullptr;
        }
        frame_cb_ = {};
        status_cb_ = {};
    }

    SystemAudioCaptureStats stats() const override {
        SystemAudioCaptureStats value;
        value.delivered_frames = delivered_frames_.load(std::memory_order_relaxed);
        value.dropped_samples = dropped_samples_.load(std::memory_order_relaxed);
        value.route_changes = route_changes_.load(std::memory_order_relaxed);
        return value;
    }

private:
    struct ScopedComInit {
        HRESULT hr = E_FAIL;
        bool should_uninit = false;
        ScopedComInit() : hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {
            should_uninit = SUCCEEDED(hr);
        }
        ~ScopedComInit() {
            if (should_uninit) {
                CoUninitialize();
            }
        }
    };

    struct ScopedMmcss {
        HANDLE handle = nullptr;
        ScopedMmcss() {
            DWORD task_index = 0;
            handle = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task_index);
            if (!handle) {
                task_index = 0;
                handle = AvSetMmThreadCharacteristicsW(L"Audio", &task_index);
            }
        }
        ~ScopedMmcss() {
            if (handle) {
                AvRevertMmThreadCharacteristics(handle);
                handle = nullptr;
            }
        }
    };

    struct ScopedHandle {
        HANDLE handle = nullptr;
        ~ScopedHandle() {
            if (handle) {
                CloseHandle(handle);
                handle = nullptr;
            }
        }
    };

    void EmitStatus(SystemAudioCapturePhase phase, SystemAudioCaptureError error) {
        if (status_cb_ && !stop_requested_.load(std::memory_order_acquire)) {
            status_cb_(SystemAudioCaptureStatus{phase, error});
        }
    }

    void CaptureLoop() {
        ScopedComInit com;
        if (FAILED(com.hr) && com.hr != RPC_E_CHANGED_MODE) {
            spdlog::warn("[SystemAudioWin] CoInitializeEx failed (hr=0x{:08x})",
                         static_cast<std::uint32_t>(com.hr));
            EmitStatus(SystemAudioCapturePhase::Failed, SystemAudioCaptureError::Connect);
            return;
        }

        ScopedMmcss mmcss;
        EmitStatus(SystemAudioCapturePhase::Connecting, SystemAudioCaptureError::None);

        std::vector<std::int16_t> pending;
        pending.reserve(kFrameTotalSamples * 4);
        int reinit_attempts = 0;
        bool ready_emitted = false;
        SystemAudioCaptureError terminal_error = SystemAudioCaptureError::None;

        while (!stop_requested_.load(std::memory_order_acquire)) {
            ComPtr<IAudioClient> audio_client;
            ComPtr<IAudioCaptureClient> capture_client;
            ScopedHandle packet_event;

            bool cancelled = false;
            HRESULT hr = ActivateAndInitializeProcessLoopback(
                kActivationTimeoutMs, stop_event_, audio_client, &cancelled);
            if (stop_requested_.load(std::memory_order_acquire) || cancelled) {
                break;
            }
            if (FAILED(hr) || !audio_client) {
                spdlog::warn("[SystemAudioWin] Process Loopback activation/init failed (hr=0x{:08x}, attempt={})",
                             static_cast<std::uint32_t>(hr), reinit_attempts);
                if (IsRecoverableStreamError(hr) && reinit_attempts < kMaxReinitAttempts) {
                    ++reinit_attempts;
                    route_changes_.fetch_add(1, std::memory_order_relaxed);
                    WaitForSingleObject(stop_event_, 150);
                    continue;
                }
                terminal_error = MapCaptureHresult(hr);
                break;
            }

            packet_event.handle = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            if (!packet_event.handle) {
                terminal_error = SystemAudioCaptureError::Stream;
                break;
            }
            hr = audio_client->SetEventHandle(packet_event.handle);
            if (SUCCEEDED(hr)) {
                hr = audio_client->GetService(__uuidof(IAudioCaptureClient), &capture_client);
            }
            if (SUCCEEDED(hr) && capture_client) {
                hr = audio_client->Start();
            }
            if (FAILED(hr) || !capture_client) {
                spdlog::warn("[SystemAudioWin] Process Loopback stream start failed (hr=0x{:08x})",
                             static_cast<std::uint32_t>(hr));
                if (IsRecoverableStreamError(hr) && reinit_attempts < kMaxReinitAttempts) {
                    ++reinit_attempts;
                    route_changes_.fetch_add(1, std::memory_order_relaxed);
                    WaitForSingleObject(stop_event_, 150);
                    continue;
                }
                terminal_error = MapCaptureHresult(hr);
                break;
            }

            reinit_attempts = 0;
            if (!ready_emitted) {
                ready_emitted = true;
                EmitStatus(SystemAudioCapturePhase::Ready, SystemAudioCaptureError::None);
            }

            auto last_frame_time = std::chrono::steady_clock::now();
            bool need_reinit = false;

            while (!stop_requested_.load(std::memory_order_acquire)) {
                HANDLE wait_handles[2] = {stop_event_, packet_event.handle};
                const DWORD wait_rc = WaitForMultipleObjects(2, wait_handles, FALSE, kWaitTimeoutMs);
                if (wait_rc == WAIT_OBJECT_0 || stop_requested_.load(std::memory_order_acquire)) {
                    break;
                }

                UINT32 next_packet_frames = 0;
                hr = capture_client->GetNextPacketSize(&next_packet_frames);
                if (FAILED(hr)) {
                    spdlog::warn("[SystemAudioWin] GetNextPacketSize failed (hr=0x{:08x})",
                                 static_cast<std::uint32_t>(hr));
                    if (IsRecoverableStreamError(hr) && reinit_attempts < kMaxReinitAttempts) {
                        need_reinit = true;
                    } else {
                        terminal_error = SystemAudioCaptureError::Stream;
                    }
                    break;
                }

                while (next_packet_frames > 0 && !stop_requested_.load(std::memory_order_acquire)) {
                    BYTE* data = nullptr;
                    UINT32 num_frames = 0;
                    DWORD flags = 0;
                    hr = capture_client->GetBuffer(&data, &num_frames, &flags, nullptr, nullptr);
                    if (hr == AUDCLNT_S_BUFFER_EMPTY) {
                        break;
                    }
                    if (FAILED(hr)) {
                        spdlog::warn("[SystemAudioWin] GetBuffer failed (hr=0x{:08x})",
                                     static_cast<std::uint32_t>(hr));
                        if (IsRecoverableStreamError(hr) && reinit_attempts < kMaxReinitAttempts) {
                            need_reinit = true;
                        } else {
                            terminal_error = SystemAudioCaptureError::Stream;
                        }
                        break;
                    }

                    const std::size_t total_samples = static_cast<std::size_t>(num_frames) * kChannels;
                    if (total_samples > 0) {
                        if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || data == nullptr) {
                            pending.insert(pending.end(), total_samples, 0);
                        } else {
                            const auto* samples = reinterpret_cast<const std::int16_t*>(data);
                            pending.insert(pending.end(), samples, samples + total_samples);
                        }
                    }

                    const HRESULT release_hr = capture_client->ReleaseBuffer(num_frames);
                    if (FAILED(release_hr)) {
                        spdlog::warn("[SystemAudioWin] ReleaseBuffer failed (hr=0x{:08x})",
                                     static_cast<std::uint32_t>(release_hr));
                        if (IsRecoverableStreamError(release_hr) && reinit_attempts < kMaxReinitAttempts) {
                            need_reinit = true;
                        } else {
                            terminal_error = SystemAudioCaptureError::Stream;
                        }
                        break;
                    }

                    if (pending.size() > kMaxPendingSamples) {
                        const std::size_t excess_frames =
                            (pending.size() - kMaxPendingSamples + kFrameTotalSamples - 1) / kFrameTotalSamples;
                        const std::size_t drop_samples = excess_frames * kFrameTotalSamples;
                        pending.erase(pending.begin(), pending.begin() + static_cast<std::ptrdiff_t>(drop_samples));
                        dropped_samples_.fetch_add(drop_samples, std::memory_order_relaxed);
                    }

                    std::size_t offset = 0;
                    while (!stop_requested_.load(std::memory_order_acquire) &&
                           pending.size() - offset >= kFrameTotalSamples) {
                        std::vector<std::int16_t> pcm(
                            pending.begin() + static_cast<std::ptrdiff_t>(offset),
                            pending.begin() + static_cast<std::ptrdiff_t>(offset + kFrameTotalSamples));
                        offset += kFrameTotalSamples;
                        AudioFrame frame(
                            std::move(pcm),
                            static_cast<int>(kSampleRate),
                            static_cast<int>(kChannels),
                            static_cast<int>(kFrameSamplesPerChannel));
                        if (frame_cb_) {
                            frame_cb_(frame);
                        }
                        delivered_frames_.fetch_add(1, std::memory_order_relaxed);
                        last_frame_time = std::chrono::steady_clock::now();
                    }
                    if (offset > 0) {
                        pending.erase(pending.begin(), pending.begin() + static_cast<std::ptrdiff_t>(offset));
                    }

                    hr = capture_client->GetNextPacketSize(&next_packet_frames);
                    if (FAILED(hr)) {
                        spdlog::warn("[SystemAudioWin] GetNextPacketSize failed (hr=0x{:08x})",
                                     static_cast<std::uint32_t>(hr));
                        if (IsRecoverableStreamError(hr) && reinit_attempts < kMaxReinitAttempts) {
                            need_reinit = true;
                        } else {
                            terminal_error = SystemAudioCaptureError::Stream;
                        }
                        break;
                    }
                }

                if (need_reinit || terminal_error != SystemAudioCaptureError::None ||
                    stop_requested_.load(std::memory_order_acquire)) {
                    break;
                }

                // Fallback keepalive: if a driver suspends idle packets cleanly without
                // error, deliver a 10 ms silent frame so the 5000 ms startup gate completes.
                if (wait_rc == WAIT_TIMEOUT && pending.size() < kFrameTotalSamples &&
                    std::chrono::steady_clock::now() - last_frame_time >= kSilenceKeepaliveInterval) {
                    AudioFrame silence(
                        std::vector<std::int16_t>(kFrameTotalSamples, 0),
                        static_cast<int>(kSampleRate),
                        static_cast<int>(kChannels),
                        static_cast<int>(kFrameSamplesPerChannel));
                    if (frame_cb_) {
                        frame_cb_(silence);
                    }
                    delivered_frames_.fetch_add(1, std::memory_order_relaxed);
                    last_frame_time = std::chrono::steady_clock::now();
                }
            }

            audio_client->Stop();
            capture_client.Reset();
            audio_client.Reset();
            pending.clear();

            if (need_reinit && !stop_requested_.load(std::memory_order_acquire)) {
                ++reinit_attempts;
                route_changes_.fetch_add(1, std::memory_order_relaxed);
                WaitForSingleObject(stop_event_, 150);
                continue;
            }
            break;
        }

        // Release internal PCM scratch capacity on exit per heap-growth guards.
        std::vector<std::int16_t>{}.swap(pending);

        if (terminal_error != SystemAudioCaptureError::None &&
            !stop_requested_.load(std::memory_order_acquire)) {
            EmitStatus(SystemAudioCapturePhase::Failed, terminal_error);
        }
    }

    std::mutex lifecycle_mutex_;
    FrameCallback frame_cb_;
    StatusCallback status_cb_;
    HANDLE stop_event_ = nullptr;
    std::thread worker_;
    std::atomic<bool> stop_requested_{false};
    std::atomic<std::uint64_t> delivered_frames_{0};
    std::atomic<std::uint64_t> dropped_samples_{0};
    std::atomic<std::uint64_t> route_changes_{0};
};

struct CapabilityProbeCache {
    std::mutex mutex;
    bool permanently_unavailable = false;
    bool cached_available = false;
    bool has_result = false;
    std::chrono::steady_clock::time_point next_retry{};
};

CapabilityProbeCache& ProbeCache() {
    static CapabilityProbeCache cache;
    return cache;
}

} // namespace

std::unique_ptr<ISystemAudioCapture> CreateSystemAudioCapture() {
    return std::make_unique<WinProcessLoopbackAudioCapture>();
}

std::vector<SystemAudioOutput> EnumerateSystemAudioOutputs() {
    // Windows Process Loopback captures across all active render devices while
    // excluding the current process tree, so per-speaker enumeration is unused.
    return {};
}

SystemAudioCapabilities QuerySystemAudioCapabilities() {
    auto& cache = ProbeCache();
    {
        std::lock_guard lock(cache.mutex);
        if (cache.permanently_unavailable) {
            return SystemAudioCapabilities{false, false};
        }
        if (cache.has_result && cache.cached_available) {
            return SystemAudioCapabilities{true, false};
        }
        if (cache.has_result && std::chrono::steady_clock::now() < cache.next_retry) {
            return SystemAudioCapabilities{false, false};
        }
    }

    if (!IsProcessLoopbackOsSupported() || !ResolveActivateAudioInterfaceAsync()) {
        std::lock_guard lock(cache.mutex);
        cache.permanently_unavailable = true;
        cache.has_result = true;
        cache.cached_available = false;
        return SystemAudioCapabilities{false, false};
    }

    const bool probed_ok = RunProcessLoopbackCapabilityProbe();
    {
        std::lock_guard lock(cache.mutex);
        cache.has_result = true;
        cache.cached_available = probed_ok;
        if (!probed_ok) {
            cache.next_retry = std::chrono::steady_clock::now() + kProbeFailureCooldown;
        }
    }
    return SystemAudioCapabilities{probed_ok, false};
}

bool SystemAudioSharingAvailable() {
    return QuerySystemAudioCapabilities().available;
}

} // namespace livekit
