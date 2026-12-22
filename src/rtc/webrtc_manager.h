// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <asio.hpp>
#include "api/environment/environment.h"
#include "api/peer_connection_interface.h"
#include "api/video_codecs/h264_profile_level_id.h"
#include "api/video_codecs/video_decoder.h"
#include "api/video_codecs/video_encoder_factory.h"
#include "media/audio_apm.h"
#include "media/screen_share_quality.h"
#include "rtc_base/thread.h"
#include "audio_playout_device_selection.h"
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
#include "linux/linux_encoder_capability_types.h"
#endif

namespace webrtc {
class VideoDecoderFactory;
class VideoEncoderFactory;
}

namespace livekit {

namespace diagnostic { class SdpNegotiationTrace; }

class AudioApmProcessor;
class ExecutorCallbackGate;

struct AudioDeviceInfo {
    std::string id;
    std::string name;
};

namespace detail {

// Bidirectional host audio-session gate for OS-managed audio lifecycles (e.g. iOS CallKit).
// When suspended (!active_), StartPlayout / StartRecording cache desired intent without
// activating hardware; SetActive(true) atomically starts hardware or rolls back fail-closed.
class HostAudioSessionGate {
public:
    void Reset(bool initial_active) noexcept {
        active_ = initial_active;
        playout_desired_ = false;
        recording_desired_ = false;
        has_audio_callback_ = false;
    }

    void SetHasAudioCallback(bool has_cb) noexcept {
        has_audio_callback_ = has_cb;
        if (!has_cb) {
            playout_desired_ = false;
        }
    }

    bool IsActive() const noexcept { return active_; }
    bool PlayoutDesired() const noexcept { return playout_desired_; }
    bool RecordingDesired() const noexcept { return recording_desired_; }
    void SetPlayoutDesired(bool desired) noexcept { playout_desired_ = desired; }
    void SetRecordingDesired(bool desired) noexcept { recording_desired_ = desired; }

    template <typename Device>
    int32_t StartPlayout(Device& device) {
        playout_desired_ = true;
        if (!active_) return 0;
        return device.StartPlayout();
    }

    template <typename Device>
    int32_t StopPlayout(Device& device) {
        playout_desired_ = false;
        if (device.Playing() || device.PlayoutIsInitialized()) {
            return device.StopPlayout();
        }
        return 0;
    }

    template <typename Device>
    int32_t StartRecording(Device& device) {
        recording_desired_ = true;
        if (!active_) return 0;
        return device.StartRecording();
    }

    template <typename Device>
    int32_t StopRecording(Device& device) {
        recording_desired_ = false;
        if (device.Recording() || device.RecordingIsInitialized()) {
            return device.StopRecording();
        }
        return 0;
    }

    template <typename Device>
    bool SetActive(Device& device, bool active, bool allow_recording) {
        if (!active) {
            playout_desired_ = playout_desired_ || device.Playing();
            if (allow_recording) {
                recording_desired_ = recording_desired_ || device.Recording();
            }
            active_ = false;
            if (device.Playing() || device.PlayoutIsInitialized()) {
                (void)device.StopPlayout();
            }
            if (allow_recording && (device.Recording() || device.RecordingIsInitialized())) {
                (void)device.StopRecording();
            }
            return true;
        }
        if (active_) return true;

        bool started_playout = false;
        if (playout_desired_ && has_audio_callback_ && !device.Playing()) {
            if (!device.SpeakerIsInitialized()) {
                (void)device.InitSpeaker();
            }
            if ((!device.PlayoutIsInitialized() && device.InitPlayout() != 0) ||
                device.StartPlayout() != 0 || !device.Playing()) {
                if (device.Playing()) (void)device.StopPlayout();
                active_ = false;
                return false;
            }
            started_playout = true;
        }

        if (allow_recording && recording_desired_ && !device.Recording()) {
            if ((!device.RecordingIsInitialized() && device.InitRecording() != 0) ||
                device.StartRecording() != 0 || !device.Recording()) {
                if (device.Recording()) (void)device.StopRecording();
                if (started_playout && device.Playing()) (void)device.StopPlayout();
                active_ = false;
                return false;
            }
        }

        active_ = true;
        return true;
    }

private:
    bool active_ = true;
    bool playout_desired_ = false;
    bool recording_desired_ = false;
    bool has_audio_callback_ = false;
};

} // namespace detail

#if !defined(_WIN32)
namespace detail {

// VoiceEngine starts ADM recording when it adds a send stream. Native capture
// must wait until the application explicitly selects the microphone path.
class NativeRecordingGate {
public:
    template <typename Device>
    int32_t InitRecording(Device& device) {
        return permitted_ ? device.InitRecording() : 0;
    }

    template <typename Device>
    int32_t StartRecording(Device& device) {
        return permitted_ ? device.StartRecording() : 0;
    }

    template <typename Device>
    bool StartExplicitly(Device& device) {
        permitted_ = true;
        if (device.Recording()) return true;
        if ((!device.RecordingIsInitialized() && device.InitRecording() != 0) ||
            device.StartRecording() != 0 || !device.Recording()) {
            permitted_ = false;
            device.StopRecording();
            return false;
        }
        return true;
    }

    template <typename Device>
    bool StopExplicitly(Device& device) {
        permitted_ = false;
        if (!device.Recording() && !device.RecordingIsInitialized()) return true;
        return device.StopRecording() == 0 && !device.Recording();
    }

    void Permit() noexcept { permitted_ = true; }
    bool IsPermitted() const noexcept { return permitted_; }
    void Revoke() { permitted_ = false; }

private:
    bool permitted_ = false;
};

} // namespace detail
#endif

std::unique_ptr<webrtc::VideoEncoderFactory> CreateVideoEncoderFactory();
std::unique_ptr<webrtc::VideoDecoderFactory> CreateVideoDecoderFactory();
bool IsHardwareH264FormatSupported(const webrtc::SdpVideoFormat& format,
    bool screenshare = false);
// Advertised OpenH264 software send level: Level 5.0 for screen share
// (1440p@30) and Level 4.0 for camera (1080p@30).
std::optional<webrtc::H264Level> SoftwareH264SendLevel(bool screenshare = false);
bool IsSoftwareH264FormatSupported(const webrtc::SdpVideoFormat& format,
    bool screenshare = false);

struct DesktopCodecHooks {
    std::function<std::unique_ptr<webrtc::VideoEncoder>(
        const webrtc::Environment& env,
        const webrtc::SdpVideoFormat& format,
        int* out_retirement_failed)>
        create_d3d11_amf_video_encoder;
    std::function<std::unique_ptr<webrtc::VideoEncoder>(
        const webrtc::SdpVideoFormat& format)>
        create_d3d11_amf_hardware_encoder;
    using AmfPreflightFactory = std::function<std::unique_ptr<webrtc::VideoEncoder>(
        const webrtc::SdpVideoFormat&)>;
    std::function<AmfPreflightFactory()> make_d3d11_amf_preflight_factory;
    std::function<bool()> is_h265_decoder_available;
    std::function<std::unique_ptr<webrtc::VideoDecoder>(
        const webrtc::Environment& env,
        const webrtc::SdpVideoFormat& format)>
        create_h265_video_decoder;
    std::function<std::unique_ptr<webrtc::VideoDecoder>(
        const webrtc::Environment& env,
        const webrtc::SdpVideoFormat& format)>
        create_hardware_video_decoder;
};

void RegisterDesktopCodecHooks(DesktopCodecHooks hooks);
DesktopCodecHooks GetDesktopCodecHooks();

struct PlatformAudioDeviceHooks {
    std::function<webrtc::scoped_refptr<webrtc::AudioDeviceModule>(
        const webrtc::Environment& env)>
        create_adm;
    // true indicates the OS audio session owns route selection (e.g. iOS AVAudioSession / Android).
    bool os_managed_routing = false;
    // true defers ADM hardware start until host calls cohavora_kernel_set_audio_session_active(..., 1).
    bool require_host_audio_session_activation = false;
    // Optional default-device selector for desktop ADM backends without Windows device-role overloads.
    std::function<bool(webrtc::AudioDeviceModule& adm, bool recording)>
        select_default_device;
};

void RegisterPlatformAudioDeviceHooks(PlatformAudioDeviceHooks hooks);
PlatformAudioDeviceHooks GetPlatformAudioDeviceHooks();

#if !defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
struct VideoEncoderBackendCapability {
    bool h264 = false;
    bool h265 = false;
};

struct VideoEncoderCapabilities {
    bool ready = false;
    VideoEncoderBackendCapability amf;
    VideoEncoderBackendCapability nvenc;
    VideoEncoderBackendCapability qsv;
    VideoEncoderBackendCapability videotoolbox;
    VideoEncoderBackendCapability ohos_avcodec;
};
#endif

struct PlatformVideoCodecHooks {
    std::string backend_name;
    std::function<std::vector<webrtc::SdpVideoFormat>()> supported_encoder_formats;
    std::function<std::unique_ptr<webrtc::VideoEncoder>(
        const webrtc::Environment& env,
        const webrtc::SdpVideoFormat& format,
        int* out_retirement_failed)>
        create_encoder;
    std::function<std::vector<webrtc::SdpVideoFormat>()> supported_software_encoder_formats;
    std::function<std::unique_ptr<webrtc::VideoEncoder>(
        const webrtc::Environment& env,
        const webrtc::SdpVideoFormat& format)>
        create_software_encoder;
    std::function<std::vector<webrtc::SdpVideoFormat>()> supported_decoder_formats;
    std::function<std::unique_ptr<webrtc::VideoDecoder>(
        const webrtc::Environment& env,
        const webrtc::SdpVideoFormat& format)>
        create_decoder;
    std::function<VideoEncoderBackendCapability()> query_encoder_capability;
};

void RegisterPlatformVideoCodecHooks(PlatformVideoCodecHooks hooks);
PlatformVideoCodecHooks GetPlatformVideoCodecHooks();
bool IsPlatformVideoEncoderBackendRegistered(const std::string& backend_name);

enum class DesktopH265DecodeCapability {
    Available,
    ProviderNotRegistered,
    DecoderUnavailable,
};

DesktopH265DecodeCapability QueryDesktopH265DecodeCapability();
ScreenShareQualityConstraint EvaluateH264ScreenShareConstraint(
    webrtc::H264Level level, int fps, ScreenShareConstraintReason reason);
ScreenShareQualityConstraint EvaluateH265ScreenShareConstraint(
    std::uint8_t level, int fps);
ScreenShareQualityConstraint RecomputeScreenShareConstraintForFps(
    const ScreenShareQualityConstraint& active, int fps);
std::unique_ptr<webrtc::VideoEncoderFactory::EncoderSelectorInterface>
CreateAutoHardwareH264EncoderSelector(bool allow_vp8_fallback);
// Process-wide creation preference. Existing encoder sessions keep their backend.
// Accepted values: auto, software, amf, nvenc, qsv, vaapi, videotoolbox, ohos_avcodec; unknown values select auto.
void SetVideoEncoderPreference(const std::string& preference);
std::string GetVideoEncoderPreference();

// Reads the current snapshot without running or waiting for a hardware probe.
VideoEncoderCapabilities GetVideoEncoderCapabilities();
bool IsHardwareH264FormatSupportedForPreference(
    const webrtc::SdpVideoFormat& format,
    const std::string& preference,
    const VideoEncoderCapabilities& capabilities,
    bool screenshare = false);
// Run from a background worker; vendor initialization may block. Probes once
// per generation (initial or after InvalidateVideoEncoderCapabilities); Linux
// also tracks device pins and invalidation reasons. Availability proves
// initialization/cleanup, not successful frame encoding.
void ProbeVideoEncoderCapabilities();
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
// Invalidation is cheap and never touches a driver; refresh runs on a worker.
// Retirement failure is process-sticky and cannot be cleared by either API.
void InvalidateVideoEncoderCapabilities(
    LinuxEncoderCapabilityReason reason = LinuxEncoderCapabilityReason::DeviceChanged);
// Immutable sender-owned policy. Empty approval always freezes software; a
// hardware policy requires the exact successful preflight snapshot/formats.
// Later settings or discovery changes never select a new backend here.
std::shared_ptr<webrtc::VideoEncoderFactory> CreateLinuxPublicationVideoEncoderFactory(
    const std::string& preference,
    const VideoEncoderCapabilities& capabilities,
    const std::vector<webrtc::SdpVideoFormat>& approved_hardware_h264_formats = {});
#else
// Marks non-Linux encoder capabilities stale so the next worker call to
// ProbeVideoEncoderCapabilities() re-probes unless hardware retirement failed.
void InvalidateVideoEncoderCapabilities();
// Immutable per-sender publication factory. Freezing "software" pins
// SingleStreamVideoEncoderFactory::preference_override_ to kSoftware so a
// fallback sender never adopts process-global hardware Auto preference.
std::shared_ptr<webrtc::VideoEncoderFactory> CreatePublicationVideoEncoderFactory(
    const std::string& preference);
#endif

struct VideoEncoderPreflightLayer {
    int width = 0;
    int height = 0;
    int max_fps = 0;
    int max_bitrate_bps = 0;
};

struct VideoEncoderPreflightRequest {
    std::vector<VideoEncoderPreflightLayer> layers;
    std::vector<webrtc::SdpVideoFormat> formats;
    std::string preference;
    bool screenshare = false;
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    VideoEncoderCapabilities linux_capabilities;
#endif
};

enum class VideoEncoderPreflightStatus {
    Ready, InvalidParameters, UnsupportedFormat, Unavailable,
    InitializationFailed, NotHardware, Cancelled, TimedOut, RetirementFailed
};

enum class VideoEncoderPreflightPhase { Startup, Ceiling };

struct VideoEncoderPreflightResult {
    VideoEncoderPreflightStatus status = VideoEncoderPreflightStatus::Unavailable;
    std::vector<webrtc::SdpVideoFormat> formats;
    std::string backend;
    std::size_t failed_layer = 0;
    int codec_status = 0;
    VideoEncoderPreflightPhase phase = VideoEncoderPreflightPhase::Startup;
    std::uint32_t tested_bitrate_bps = 0;
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    VideoEncoderBackendCapability linux_capability;
#endif
    bool ok() const { return status == VideoEncoderPreflightStatus::Ready; }
};

// Call from a background executor. Success proves hardware initialization of
// every requested layer, including cleanup; it does not prove encoded output.
// Check independent groups at the startup floor and publication ceilings;
// sessions from the first group are retired before creating the second group.
// Auto checks only the first available backend in the runtime's cached order
// (Windows NVENC/QSV/AMF; Linux NVENC/QSV/VAAPI). Failure leaves codec fallback
// to the publication plan. Linux's complete group, cleanup and thread retirement
// must finish within the four-second budget; unresolved retirement fails closed.
VideoEncoderPreflightResult PreflightVideoEncoder(
    const VideoEncoderPreflightRequest& request,
    std::shared_ptr<std::atomic<bool>> cancelled = {});

namespace detail {
using VideoEncoderPreflightFactory = std::function<
    std::unique_ptr<webrtc::VideoEncoder>(const webrtc::SdpVideoFormat&)>;

// Synchronous core for an owned encoder sequence. All layers remain alive until
// the final initialization, then Release and destruction run on that sequence.
VideoEncoderPreflightResult CheckVideoEncoderPreflightFormat(
    const VideoEncoderPreflightRequest& request,
    const webrtc::SdpVideoFormat& format,
    const std::string& backend,
    const VideoEncoderPreflightFactory& factory,
    std::shared_ptr<std::atomic<bool>> cancelled = {});

void RegisterActivePreEncodedCodec(std::string_view codec_name) noexcept;
void UnregisterActivePreEncodedCodec(std::string_view codec_name) noexcept;
bool HasActivePreEncodedTracks() noexcept;
bool HasActivePreEncodedCodec(std::string_view codec_name) noexcept;

// Preserves RFC 8853 '~' pause prefixes from the local Offer's a=simulcast:send
// lines when a remote SFU Answer (e.g. LiveKit/Pion) omits '~' on a=simulcast:recv,
// preventing WebRTC's UpdateSimulcastLayerStatusInSender from un-pausing
// PreferRegression backup encodings or Dynacast-paused simulcast layers.
std::string PreserveLocallyPausedSimulcastRidsInAnswerSdp(
    std::string_view local_offer_sdp,
    const std::string& remote_answer_sdp);
} // namespace detail

bool IsVideoEncoderFormatSupported(
    const std::string& codec_name,
    const std::string& scalability_mode = {},
    const std::string& encoder_preference = {});

class WebRTCManager {
public:
    static WebRTCManager& Instance();

    WebRTCManager(const WebRTCManager&) = delete;
    WebRTCManager& operator=(const WebRTCManager&) = delete;

    bool Initialize();
    void Deinitialize();
    void TrimThreadHeaps();

    webrtc::Thread* network_thread() const { return network_thread_.get(); }
    webrtc::Thread* worker_thread() const { return worker_thread_.get(); }
    webrtc::Thread* signaling_thread() const { return signaling_thread_.get(); }

    webrtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> factory() const { return factory_; }
    webrtc::scoped_refptr<webrtc::AudioDeviceModule> adm() const { return adm_; }

    // Connect speaker downstream playout reference stream to APM 3A
    void SetApmProcessor(std::shared_ptr<AudioApmProcessor> processor);
    std::shared_ptr<AudioApmProcessor> apm_processor() const;
    void ResetApmProcessor();
    void ConfigureNativeUplinkAudioProcessing(const ApmConfig& config);
    UplinkNoiseSuppressionStatus GetNativeUplinkNoiseSuppressionStatus() const;

    // The numeric overload accepts an ADM index, never a WASAPI enumeration index.
    bool SetPlayoutDevice(uint16_t index);
    // Empty ID follows the platform default. Windows IDs are ADM endpoint
    // GUIDs; Linux nonempty IDs bind an index to its current name.
    bool SetPlayoutDeviceById(const std::string& device_id);
    // Reports the endpoint retained after a failed switch and whether the
    // native output stream is actually playing.
    PlayoutSwitchResult SwitchPlayoutDeviceById(const std::string& device_id);
#if defined(_WIN32)
    using WindowsPlayoutObserver = std::function<void(std::string, std::wstring, bool)>;
    void ObserveWindowsPlayout(std::weak_ptr<WindowsPlayoutObserver> observer);
    void ApplyWindowsPlayoutPreferenceOnJoin(const std::string& device_id);
#endif
    std::vector<AudioDeviceInfo> ListRecordingDevices();
    std::vector<AudioDeviceInfo> ListPlayoutDevices();
    // Empty ID follows the Linux system default. On Windows native recording
    // remains disabled in favour of the existing WASAPI capture path.
    bool SetRecordingDeviceById(const std::string& device_id);
    bool EnsureRecording();
    // Read native ADM state after a failed switch or publication change.
    bool RecordingActive();
    // Idempotent after leave or before ADM initialization.
    bool StopRecording();
    // Success means that the output stream actually started, not just selected.
    // Reject startup until a PeerConnection has registered the audio callback.
    bool EnsurePlayout();
    // Bidirectional host activation gate for OS-managed audio sessions (CallKit/interruptions).
    bool SetHostAudioSessionActive(bool active);
    bool IsHostAudioSessionActive() const;

    // Thread-safe cross-thread SDP negotiation helper
    void CreateOffer(
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc,
        asio::any_io_executor executor,
        std::function<void(const std::string& sdp, const std::string& error)> callback,
        bool ice_restart = false,
        std::shared_ptr<ExecutorCallbackGate> callback_gate = {},
        std::shared_ptr<diagnostic::SdpNegotiationTrace> trace = {});

    void CreateAnswer(
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc,
        asio::any_io_executor executor,
        std::function<void(const std::string& sdp, const std::string& error)> callback,
        std::shared_ptr<ExecutorCallbackGate> callback_gate = {},
        std::shared_ptr<diagnostic::SdpNegotiationTrace> trace = {});

    void SetRemoteDescription(
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc,
        const std::string& type,
        const std::string& sdp,
        asio::any_io_executor executor,
        std::function<void(const std::string& error)> callback,
        std::shared_ptr<ExecutorCallbackGate> callback_gate = {},
        std::shared_ptr<diagnostic::SdpNegotiationTrace> trace = {});

    void SetLocalDescription(
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc,
        const std::string& type,
        const std::string& sdp,
        asio::any_io_executor executor,
        std::function<void(const std::string& error)> callback,
        std::shared_ptr<ExecutorCallbackGate> callback_gate = {},
        std::shared_ptr<diagnostic::SdpNegotiationTrace> trace = {});

private:
#if defined(_WIN32)
    struct WindowsDefaultPlayoutWatcher;
#endif
    WebRTCManager() = default;
    ~WebRTCManager();
    friend class KernelRuntime;
    bool AcquireRuntimeLease();
    void ReleaseRuntimeLease();
    bool InitializeLocked();
    void DeinitializeLocked();
    bool legacy_owner_ = false;
    std::size_t runtime_leases_ = 0;
    // Called only on the ADM worker thread.
    bool RefreshDefaultPlayoutOnWorker();
#if defined(_WIN32)
    PlayoutSwitchResult SwitchWindowsPlayoutOnWorker(const std::string& device_id);
    void PublishWindowsPlayoutOnWorker();
    void StartDefaultPlayoutWatcherOnWorker();
    void StopDefaultPlayoutWatcherOnWorker();
    std::wstring QueryDefaultPlayoutDeviceIdOnWorker() const;
#else
    bool RefreshDefaultRecordingOnWorker();
#endif

private:
    std::mutex mutex_;
    bool initialized_ = false;
    bool ssl_initialized_ = false;

    std::unique_ptr<webrtc::Thread> network_thread_;
    std::unique_ptr<webrtc::Thread> worker_thread_;
    std::unique_ptr<webrtc::Thread> signaling_thread_;

    webrtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> factory_;
    webrtc::scoped_refptr<webrtc::AudioDeviceModule> adm_;
    uint16_t playout_device_index_ = 0;
    bool playout_device_selected_ = false;
    bool playout_device_is_default_ = true;
    uint16_t recording_device_index_ = 0;
    bool recording_device_selected_ = false;
    bool os_managed_audio_routing_ = false;
    std::atomic<bool> host_audio_session_active_{true};
#if defined(_WIN32)
    std::unique_ptr<WindowsDefaultPlayoutWatcher> default_playout_watcher_;
    std::atomic<std::weak_ptr<WindowsPlayoutObserver>> windows_playout_observer_;
    std::string windows_explicit_playout_preference_;
    std::string windows_effective_explicit_playout_id_;
    std::wstring windows_default_playout_id_;
    bool windows_default_playout_should_resume_ = false;
#else
    std::optional<std::string> playout_device_identity_;
    std::optional<std::string> recording_device_identity_;
    bool recording_device_is_default_ = true;
#endif

    mutable std::mutex apm_mutex_;
    std::shared_ptr<AudioApmProcessor> apm_processor_;
#if !defined(_WIN32)
    void ApplyNativeUplinkApmConfigLocked();
    void ScheduleNativeUplinkApmFallbackReapply();
    mutable std::mutex engine_apm_mutex_;
    webrtc::scoped_refptr<webrtc::AudioProcessing> engine_apm_;
    std::shared_ptr<UplinkNoiseSuppressor> engine_uplink_suppressor_;
    ApmConfig engine_apm_config_;
#endif
};

} // namespace livekit
