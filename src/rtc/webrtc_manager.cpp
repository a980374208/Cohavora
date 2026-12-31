// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#if defined(_WIN32)
#include <winsock2.h>
#endif
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#include <asio.hpp>
#include "webrtc_manager.h"
#include "encoded_video_source.h"
#include "render/native_video_frame_contract.h"
#include "auto_hardware_video_encoder.h"
#include "bounded_encoder_worker.h"
#include "final_h264_level_guard.h"
#include "h265_level_constraints.h"
#include "retained_vp8_decoder.h"
#include "telemetry/diagnostic_pipeline.h"
#include "telemetry/diagnostic_audio_mixer.h"
#include "telemetry/perf_probe_control.h"
#include "telemetry/sdp_negotiation_trace.h"
#include "telemetry/received_decode_diagnostic.h"
#include "telemetry/live_resources.h"
#include "telemetry/thread_role_metrics.h"
#include "core/executor_lifetime.h"
#include "platform/memory_trim.h"
#include "audio_playout_device_selection.h"
#include "audio_playout_transport.h"
#include "media/audio_apm.h"
#include "rtc_base/ssl_adapter.h"
#include "api/create_modular_peer_connection_factory.h"
#include "api/enable_media.h"
#include "api/rtc_event_log/rtc_event_log_factory.h"
#ifndef WEBRTC_EXCLUDE_AUDIO_PROCESSING_MODULE
#include "api/audio/builtin_audio_processing_builder.h"
#endif
#include "system_wrappers/include/clock.h"
#include "api/audio_codecs/builtin_audio_decoder_factory.h"
#include "api/audio_codecs/builtin_audio_encoder_factory.h"
#include "api/video/i420_buffer.h"
#include "api/video/video_frame.h"
#include "api/video_codecs/video_encoder_factory.h"
#include "api/video_codecs/video_decoder_factory.h"
#include "modules/video_coding/include/video_error_codes.h"
#include "api/video_codecs/builtin_video_encoder_factory.h"
#include "api/video_codecs/builtin_video_decoder_factory.h"
#include "api/video_codecs/sdp_video_format.h"
#include "api/video_codecs/h264_profile_level_id.h"
#include "api/sequence_checker.h"
#include "api/field_trials_view.h"
#include "rtc_base/logging.h"

#include "api/environment/environment_factory.h"
#include "api/audio/audio_device.h"
#include "api/audio/create_audio_device_module.h"
#if defined(__ANDROID__)
#include "android/audio_device_android.h"
#include "android/h264_mediacodec_encoder.h"
#endif
#if defined(__OHOS__)
#include "ohos/audio_device_ohos.h"
#endif
#if defined(COHAVORA_ANDROID_NATIVE_H264)
#include <android/log.h>
#include "android/h264_surface_decoder.h"
#include "api/video_codecs/video_decoder_software_fallback_wrapper.h"
#endif
#include "modules/video_coding/codecs/vp8/include/vp8.h"
#include "modules/video_coding/codecs/vp9/include/vp9.h"
#include "modules/video_coding/codecs/h264/include/h264.h"
#include "modules/video_coding/codecs/av1/dav1d_decoder.h"
#if !defined(COHAVORA_DISABLE_LIBAOM_AV1_ENCODER)
#include "modules/video_coding/codecs/av1/av1_svc_config.h"
#include "modules/video_coding/codecs/av1/libaom_av1_encoder.h"
#endif
#include "modules/video_coding/svc/scalability_mode_util.h"
#include "media/engine/simulcast_encoder_adapter.h"
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
#include "linux/linux_video_encoder.h"
#include "linux/linux_encoder_capability_cache.h"
#endif
#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
#include "media/engine/internal_encoder_factory.h"
#include "modules/video_coding/codecs/external/backend_video_encoder.h"
#include "modules/video_coding/codecs/external/hardware_encoder_probe.h"
#include "modules/video_coding/codecs/external/amf_video_encoder.h"
#include "modules/video_coding/codecs/external/amf_video_encoder_backend.h"
#include "modules/video_coding/codecs/external/nvenc_video_encoder.h"
#include "modules/video_coding/codecs/external/nvenc_video_encoder_backend.h"
#include "modules/video_coding/codecs/external/qsv_video_encoder.h"
#include "modules/video_coding/codecs/external/qsv_video_encoder_backend.h"
#if defined(COHAVORA_HAS_X265_ENCODER)
#include "modules/video_coding/codecs/external/x265_video_encoder.h"
#endif
#elif defined(COHAVORA_HAS_X265_ENCODER)
#include "modules/video_coding/codecs/external/backend_video_encoder.h"
#include "modules/video_coding/codecs/external/x265_video_encoder.h"
#elif defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
#include "modules/video_coding/codecs/external/backend_video_encoder.h"
#endif
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <limits>
#include <string_view>
#if defined(_WIN32)
#include <objbase.h>
#include <mmdeviceapi.h>
#else
#include <strings.h>
#endif

namespace webrtc {
namespace webrtc_checks_impl {
    void FatalLog(char const* file, int line) {}
}
}

#include "rtc/sampled_codec_observers.h"

namespace livekit {

namespace {

int CompareCodecName(const char* left, const char* right) {
#if defined(_WIN32)
    return _stricmp(left, right);
#else
    return strcasecmp(left, right);
#endif
}

enum class EncoderPreference {
    kAuto, kSoftware, kAmf, kNvenc, kQsv, kVideoToolbox, kOhosAvCodec, kPreEncoded
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    , kVaapi
#endif
};
std::atomic<EncoderPreference> video_encoder_preference{EncoderPreference::kAuto};

enum VideoEncoderCapabilityFlag : unsigned {
    kCapabilitiesReady = 1u << 0,
    kAmfH264 = 1u << 1,
    kAmfH265 = 1u << 2,
    kNvencH264 = 1u << 3,
    kNvencH265 = 1u << 4,
    kQsvH264 = 1u << 5,
    kQsvH265 = 1u << 6,
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    kVaapiH264 = 1u << 7,
#endif
};

#if !defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
std::atomic<unsigned> video_encoder_capability_flags{0};
std::mutex video_encoder_capability_probe_mutex;
std::mutex video_encoder_capability_commit_mutex;
std::atomic<uint64_t> video_encoder_capability_generation{1};
std::atomic<uint64_t> video_encoder_capability_probed_generation{0};
#else
VideoEncoderCapabilities CompiledLinuxEncoderCapabilities(
        LinuxEncoderCapabilityReason reason = LinuxEncoderCapabilityReason::NotProbed) {
    VideoEncoderCapabilities result;
    const auto compiled = [reason](auto& backend) { backend.compiled = true; backend.reason = reason; };
#if defined(COHAVORA_HAS_LINUX_NVENC)
    compiled(result.nvenc);
#endif
#if defined(COHAVORA_HAS_LINUX_QSV)
    compiled(result.qsv);
#endif
#if defined(COHAVORA_HAS_LINUX_VAAPI)
    compiled(result.vaapi);
#endif
    return result;
}
detail::LinuxEncoderCapabilityCache<VideoEncoderCapabilities>& LinuxEncoderCapabilitiesCache() {
    static auto* cache = new detail::LinuxEncoderCapabilityCache<VideoEncoderCapabilities>(
        CompiledLinuxEncoderCapabilities(), &PreserveLinuxEncoderDevicePins);
    return *cache;
}
#endif

EncoderPreference ParseEncoderPreference(const std::string& preference) {
    if (CompareCodecName(preference.c_str(), "software") == 0) return EncoderPreference::kSoftware;
#if defined(_WIN32)
    if (CompareCodecName(preference.c_str(), "amf") == 0) return EncoderPreference::kAmf;
#endif
    if (CompareCodecName(preference.c_str(), "nvenc") == 0) return EncoderPreference::kNvenc;
    if (CompareCodecName(preference.c_str(), "qsv") == 0) return EncoderPreference::kQsv;
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    if (CompareCodecName(preference.c_str(), "vaapi") == 0) return EncoderPreference::kVaapi;
#endif
    if (CompareCodecName(preference.c_str(), "videotoolbox") == 0) return EncoderPreference::kVideoToolbox;
    if (CompareCodecName(preference.c_str(), "ohos_avcodec") == 0) return EncoderPreference::kOhosAvCodec;
    if (CompareCodecName(preference.c_str(), "pre_encoded") == 0 ||
        CompareCodecName(preference.c_str(), "pre-encoded") == 0) return EncoderPreference::kPreEncoded;
    return EncoderPreference::kAuto;
}

const char* PreferenceName(EncoderPreference preference) {
    switch (preference) {
    case EncoderPreference::kSoftware: return "software";
    case EncoderPreference::kAmf: return "amf";
    case EncoderPreference::kNvenc: return "nvenc";
    case EncoderPreference::kQsv: return "qsv";
    case EncoderPreference::kVideoToolbox: return "videotoolbox";
    case EncoderPreference::kOhosAvCodec: return "ohos_avcodec";
    case EncoderPreference::kPreEncoded: return "pre_encoded";
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    case EncoderPreference::kVaapi: return "vaapi";
#endif
    default: return "auto";
    }
}

bool CodecNameEquals(const webrtc::SdpVideoFormat& format, const char* expected) {
    return CompareCodecName(format.name.c_str(), expected) == 0;
}

void EmitEncoderFormat(const webrtc::SdpVideoFormat& format,
                       diagnostic::VideoFormatSource source) {
    const auto projected = detail::ProjectH264Format(format.name, format.parameters);
    if (!projected) return;
    diagnostic::VideoFormatDiagnosticRow row;
    row.source = source;
    row.profile_level_id = projected->profile_level_id;
    row.profile = projected->profile;
    row.level = projected->level;
    row.packetization_mode = projected->packetization_mode;
    row.level_asymmetry = projected->level_asymmetry;
    row.valid = projected->valid;
    row.profile_level_defaulted = projected->profile_level_defaulted;
    diagnostic::Event event;
    event.SetVideoFormat(row);
    event.thread_role = diagnostic::ThreadRole::Rtc;
    diagnostic::EmitBusinessEvent(event);
}

bool H265SendingAvailable() {
    return livekit::QueryDesktopH265DecodeCapability() ==
        livekit::DesktopH265DecodeCapability::Available;
}

// Guard WebRTC against sub-millisecond monotonic clock regressions observed
// on SMP virtualized kernels while keeping NTP conversion intact.
class MonotonicClampedClock final : public webrtc::Clock {
public:
    explicit MonotonicClampedClock(webrtc::Clock* base) : base_(base) {}

    webrtc::Timestamp CurrentTime() override {
        const int64_t raw_us = base_->CurrentTime().us();
        int64_t prev = last_us_.load(std::memory_order_acquire);
        while (raw_us > prev) {
            if (last_us_.compare_exchange_weak(
                    prev, raw_us, std::memory_order_acq_rel, std::memory_order_acquire)) {
                return webrtc::Timestamp::Micros(raw_us);
            }
        }
        return webrtc::Timestamp::Micros(prev);
    }

    webrtc::NtpTime ConvertTimestampToNtpTime(webrtc::Timestamp timestamp) override {
        return base_->ConvertTimestampToNtpTime(timestamp);
    }

private:
    webrtc::Clock* base_;
    std::atomic<int64_t> last_us_{std::numeric_limits<int64_t>::min()};
};

webrtc::Clock* GetMonotonicClampedClock() {
    static auto* const clock = new MonotonicClampedClock(webrtc::Clock::GetRealTimeClock());
    return clock;
}

#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
class EncoderPreferenceTrials final : public webrtc::FieldTrialsView {
public:
    EncoderPreferenceTrials(const webrtc::Environment& original,
                            EncoderPreference preference)
        : original_(original), preference_(preference) {}

    std::string Lookup(absl::string_view key) const override {
        if (key == "WebRTC-H264-HardwareEncoder" ||
            key == "WebRTC-H265-HardwareEncoder") {
            switch (preference_) {
            case EncoderPreference::kAmf: return "AMF";
            case EncoderPreference::kNvenc: return "NVENC";
            case EncoderPreference::kQsv: return "QSV";
            case EncoderPreference::kSoftware: return "Disabled";
            default: return "auto";
            }
        }
        if (key == "WebRTC-H265-Encoder") {
            return preference_ == EncoderPreference::kSoftware ? "x265" : "auto";
        }
        return original_.field_trials().Lookup(key);
    }

    std::unique_ptr<webrtc::FieldTrialsView> CreateCopy() const override {
        return std::make_unique<EncoderPreferenceTrials>(*this);
    }

private:
    // Keep every delegated utility alive, including field trials supplied by
    // the caller. The new environment owns this immutable overlay.
    webrtc::Environment original_;
    EncoderPreference preference_;
};

webrtc::Environment EncoderEnvironment(const webrtc::Environment& original,
                                      EncoderPreference preference) {
    webrtc::EnvironmentFactory factory(original);
    std::unique_ptr<const webrtc::FieldTrialsView> trials =
        std::make_unique<EncoderPreferenceTrials>(original, preference);
    factory.Set(std::move(trials));
    return factory.Create();
}

bool HardwareRetirementFailed() {
    return webrtc::external_encoder::HardwareEncoderProbes().CheckAny() ==
        webrtc::external_encoder::Status::kRetirementFailed;
}

bool IsAmfH264Level5Format(const webrtc::SdpVideoFormat& format) {
    if (!CodecNameEquals(format, "H264")) return false;
    const auto mode = format.parameters.find("packetization-mode");
    const auto profile = webrtc::ParseSdpForH264ProfileLevelId(format.parameters);
    return mode != format.parameters.end() && mode->second == "1" && profile &&
        profile->profile == webrtc::H264Profile::kProfileConstrainedBaseline &&
        profile->level == webrtc::H264Level::kLevel5;
}

const std::vector<webrtc::SdpVideoFormat>& CachedBackendFormats() {
    // Discovery may initialize hardware. Run it once per process, rather than
    // on every settings/UI capability query. Creation still checks live state.
    static const auto formats = [] {
        try {
            auto formats = webrtc::InternalEncoderFactory().GetSupportedFormats();
            // The SDK's Level 4.0 hardware format is Baseline. LiveKit's
            // default matching profile is Constrained Baseline (42e0xx).
            // Put the matching Level 5.0 format ahead of the SDK's Level 3.1
            // format because WebRTC treats levels of the same profile as one codec.
            const webrtc::SdpVideoFormat amf_probe("H264", {
                {"profile-level-id", "420032"}, {"packetization-mode", "1"},
                {"level-asymmetry-allowed", "1"}});
            if (webrtc::ProbeAmfVideoEncoderAvailability(amf_probe) ==
                    webrtc::external_encoder::Status::kOk) {
                auto screen_format = amf_probe;
                screen_format.parameters["profile-level-id"] = "42e032";
                formats.insert(formats.begin(), std::move(screen_format));
            }
            return formats;
        } catch (...) {
            // Cache failure too: a later UI read must not retry discovery.
            return std::vector<webrtc::SdpVideoFormat>{};
        }
    }();
    return formats;
}
#endif

bool IsSoftwareScreenShareH264Level5Format(const webrtc::SdpVideoFormat& format) {
    if (CompareCodecName(format.name.c_str(), "H264") != 0) return false;
    const auto mode = format.parameters.find("packetization-mode");
    const auto profile = webrtc::ParseSdpForH264ProfileLevelId(format.parameters);
    return mode != format.parameters.end() && mode->second == "1" && profile &&
        profile->profile == webrtc::H264Profile::kProfileConstrainedBaseline &&
        profile->level == webrtc::H264Level::kLevel5;
}

std::vector<webrtc::SdpVideoFormat> BuildSoftwareH264Formats() {
    auto base = webrtc::SupportedH264Codecs(true);
    if (base.empty()) return base;
    std::vector<webrtc::SdpVideoFormat> result;
    // Advertise Constrained Baseline Level 5.0 (42e032) ahead of lower levels
    // so WebRTC's CodecVendor exposes 42e032 for screen share (matching LiveKit's
    // 42e0xx profile), while camera software plans clamp to Level 4.0 via
    // SoftwareH264SendLevel(false). Advertise Baseline Level 4.0 (420028) ahead
    // of 42001f as well, and retain all base formats for direct lookup.
    result.push_back(webrtc::CreateH264Format(
        webrtc::H264Profile::kProfileConstrainedBaseline,
        webrtc::H264Level::kLevel5, "1", true));
    result.push_back(webrtc::CreateH264Format(
        webrtc::H264Profile::kProfileBaseline,
        webrtc::H264Level::kLevel4, "1", true));
    result.push_back(webrtc::CreateH264Format(
        webrtc::H264Profile::kProfileConstrainedBaseline,
        webrtc::H264Level::kLevel4, "1", true));
    result.push_back(webrtc::CreateH264Format(
        webrtc::H264Profile::kProfileConstrainedBaseline,
        webrtc::H264Level::kLevel4, "0", true));
    result.push_back(webrtc::CreateH264Format(
        webrtc::H264Profile::kProfileBaseline,
        webrtc::H264Level::kLevel4, "0", true));
    for (auto& format : base) {
        if (std::none_of(result.begin(), result.end(), [&](const auto& existing) {
                return existing.name == format.name &&
                    existing.parameters == format.parameters;
            })) {
            result.push_back(std::move(format));
        }
    }
    return result;
}

#if defined(COHAVORA_HAS_BACKEND_ENCODERS) || defined(COHAVORA_HAS_X265_ENCODER) || defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
const std::vector<webrtc::SdpVideoFormat>& CachedSoftwareFormats() {
    static const auto formats = [] {
        try {
            auto result = BuildSoftwareH264Formats();
#if defined(COHAVORA_HAS_X265_ENCODER)
            // Explicit software intent must not initialize a vendor GPU backend.
            for (const char* level : {"120", "93"}) {
                webrtc::SdpVideoFormat h265("H265", {{"profile-id", "1"},
                    {"tier-flag", "0"}, {"level-id", level}, {"tx-mode", "SRST"}});
                if (webrtc::IsX265VideoEncoderAvailable(h265)) {
                    result.push_back(std::move(h265));
                    break;
                }
            }
#endif
            return result;
        } catch (...) {
            return std::vector<webrtc::SdpVideoFormat>{};
        }
    }();
    return formats;
}

std::vector<webrtc::SdpVideoFormat> BackendFormats(EncoderPreference preference) {
    if (preference == EncoderPreference::kSoftware ||
        preference == EncoderPreference::kPreEncoded) return CachedSoftwareFormats();
#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
    if (HardwareRetirementFailed()) return {};
    return CachedBackendFormats();
#elif defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    if (detail::LinuxHardwareEncoderRetirementFailed()) return {};
    auto formats = CachedSoftwareFormats();
    if (preference != EncoderPreference::kAuto) {
        // Linux hardware currently supports H.264 only; keep explicit hardware
        // intent eligible for same-codec software fallback when no GPU exists.
        std::erase_if(formats, [](const auto& format) {
            return !CodecNameEquals(format, "H264");
        });
    }
    return formats;
#else
    if (preference == EncoderPreference::kAuto) return CachedSoftwareFormats();
    return {};
#endif
}

void LogBackendCreation(const webrtc::SdpVideoFormat& format,
                        EncoderPreference preference,
                        const webrtc::VideoEncoder* encoder) {
    if (!encoder) {
        RTC_LOG(LS_WARNING) << "Product encoder codec=" << format.name
            << " requested=" << PreferenceName(preference)
            << " effective=unavailable";
        return;
    }
    const auto info = encoder->GetEncoderInfo();
    RTC_LOG(LS_INFO) << "Product encoder codec=" << format.name
        << " requested=" << PreferenceName(preference)
        << " effective=" << info.implementation_name
        << " hardware=" << info.is_hardware_accelerated;
    // This is construction metadata, not an assertion that InitEncode or an
    // actual hardware frame has succeeded. SDK wrappers log runtime fallback.
}

#endif

void EmitRtcLifecycle(diagnostic::RtcStatus status) noexcept {
    diagnostic::Event event;
    event.kind = diagnostic::EventKind::RtcLifecycle;
    event.thread_role = diagnostic::ThreadRole::Rtc;
    event.rtc_status = status;
    diagnostic::EmitBusinessEvent(event);
}

std::atomic<bool> platform_codec_hardware_retirement_failed{false};

std::vector<webrtc::SdpVideoFormat> PlatformEncoderFormats(const PlatformVideoCodecHooks& hooks) {
    if (!hooks.supported_encoder_formats) return {};
    try {
        return hooks.supported_encoder_formats();
    } catch (...) {
        return {};
    }
}

std::vector<webrtc::SdpVideoFormat> PlatformDecoderFormats(const PlatformVideoCodecHooks& hooks) {
    if (!hooks.supported_decoder_formats) return {};
    try {
        return hooks.supported_decoder_formats();
    } catch (...) {
        return {};
    }
}

std::vector<webrtc::SdpVideoFormat> PlatformSoftwareEncoderFormats(
        const PlatformVideoCodecHooks& hooks) {
    if (!hooks.supported_software_encoder_formats) return {};
    try {
        return hooks.supported_software_encoder_formats();
    } catch (...) {
        return {};
    }
}

webrtc::VideoEncoderFactory::CodecSupport PlatformH26xCodecSupport(
        const webrtc::SdpVideoFormat& format,
        const std::optional<std::string>& scalability_mode) {
    if (CodecNameEquals(format, "H265")) {
        return {.is_supported = !scalability_mode || *scalability_mode == "L1T1"};
    }
    if (!scalability_mode) return {.is_supported = true};
    const auto mode = webrtc::ScalabilityModeFromString(*scalability_mode);
    return {.is_supported = mode && webrtc::H264Encoder::SupportsScalabilityMode(*mode)};
}

bool MatchesRegisteredPlatformCodecBackend(
        EncoderPreference preference,
        const PlatformVideoCodecHooks& hooks) {
    if (hooks.backend_name.empty()) return false;
    return CompareCodecName(PreferenceName(preference), hooks.backend_name.c_str()) == 0;
}

bool IsExplicitPlatformCodecPreference(EncoderPreference preference) {
    return preference == EncoderPreference::kVideoToolbox ||
           preference == EncoderPreference::kOhosAvCodec;
}

std::atomic<std::uint32_t> g_pre_encoded_total{0};
std::atomic<std::uint32_t> g_pre_encoded_h264{0};
std::atomic<std::uint32_t> g_pre_encoded_h265{0};
std::atomic<std::uint32_t> g_pre_encoded_vp8{0};
std::atomic<std::uint32_t> g_pre_encoded_vp9{0};
std::atomic<std::uint32_t> g_pre_encoded_av1{0};

std::atomic<std::uint32_t>* PreEncodedCodecCounter(std::string_view codec_name) noexcept {
    char buf[16] = {};
    std::size_t len = 0;
    for (unsigned char ch : codec_name) {
        if (std::isspace(ch)) continue;
        if (len >= sizeof(buf) - 1) return nullptr;
        buf[len++] = static_cast<char>(std::tolower(ch));
    }
    std::string_view norm(buf, len);
    constexpr std::string_view kVideoPrefix = "video/";
    if (norm.rfind(kVideoPrefix, 0) == 0) {
        norm.remove_prefix(kVideoPrefix.size());
    }
    if (norm == "h264") return &g_pre_encoded_h264;
    if (norm == "h265") return &g_pre_encoded_h265;
    if (norm == "vp8") return &g_pre_encoded_vp8;
    if (norm == "vp9") return &g_pre_encoded_vp9;
    if (norm == "av1") return &g_pre_encoded_av1;
    return nullptr;
}

bool HasFormatNamed(
        const std::vector<webrtc::SdpVideoFormat>& formats,
        const char* expected_name) {
    return std::any_of(formats.begin(), formats.end(),
        [&](const webrtc::SdpVideoFormat& format) {
            return CodecNameEquals(format, expected_name);
        });
}

std::vector<webrtc::SdpVideoFormat> PreEncodedFallbackH264Formats() {
    auto formats = BuildSoftwareH264Formats();
    if (!formats.empty()) return formats;
    formats.push_back(webrtc::CreateH264Format(
        webrtc::H264Profile::kProfileConstrainedBaseline,
        webrtc::H264Level::kLevel5, "1", true));
    formats.push_back(webrtc::CreateH264Format(
        webrtc::H264Profile::kProfileBaseline,
        webrtc::H264Level::kLevel4, "1", true));
    formats.push_back(webrtc::CreateH264Format(
        webrtc::H264Profile::kProfileConstrainedBaseline,
        webrtc::H264Level::kLevel4, "1", true));
    formats.push_back(webrtc::CreateH264Format(
        webrtc::H264Profile::kProfileConstrainedBaseline,
        webrtc::H264Level::kLevel3_1, "1", true));
    return formats;
}

webrtc::SdpVideoFormat PreEncodedFallbackH265Format() {
    webrtc::SdpVideoFormat h265("H265", webrtc::CodecParameterMap{
        {"profile-id", "1"}, {"tier-flag", "0"},
        {"level-id", "153"}, {"tx-mode", "SRST"}});
    h265.scalability_modes = {webrtc::ScalabilityMode::kL1T1};
    return h265;
}

bool IsValidFormatForPreEncodedRouting(const webrtc::SdpVideoFormat& format) {
    if (CodecNameEquals(format, "AV1")) {
        const std::vector<webrtc::SdpVideoFormat> supported{
            webrtc::SdpVideoFormat::AV1Profile0()};
        return format.IsCodecInList(supported);
    }
    if (CodecNameEquals(format, "VP9")) {
        const auto supported = webrtc::SupportedVP9Codecs(false);
        return supported.empty() || format.IsCodecInList(supported);
    }
    return CodecNameEquals(format, "VP8") ||
           CodecNameEquals(format, "H264") ||
           CodecNameEquals(format, "H265");
}

// Dual-mode encoder wrapper used only when at least one EncodedVideoSource /
// PreEncoded LocalVideoTrack is active for this codec. Keeps
// supports_native_handle=true until the first frame (or multi-stream simulcast
// InitEncode) locks the sender into either zero-copy pre-encoded pass-through
// or the regular hardware/software encoder without triggering premature ToI420()
// black-frame conversion in WebRTC's VideoStreamEncoder.
class PreEncodedRoutingVideoEncoder final : public webrtc::VideoEncoder {
public:
    using RegularEncoderCreator = std::function<std::unique_ptr<webrtc::VideoEncoder>()>;

    PreEncodedRoutingVideoEncoder(
        std::unique_ptr<webrtc::VideoEncoder> pass_through,
        RegularEncoderCreator create_regular,
        std::shared_ptr<const void> keepalive = {})
        : keepalive_(std::move(keepalive))
        , pass_through_(std::move(pass_through))
        , create_regular_(std::move(create_regular))
        , pass_through_info_(pass_through_ ? pass_through_->GetEncoderInfo() : DefaultPreEncodedInfo()) {
        pass_through_info_.supports_native_handle = true;
    }

    ~PreEncodedRoutingVideoEncoder() override = default;

    int InitEncode(
        const webrtc::VideoCodec* codec_settings,
        const Settings& settings) override {
        if (!codec_settings) {
            return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
        }
        const auto current_mode = mode_.load(std::memory_order_acquire);
        if (current_mode == RouteMode::kPreEncoded) {
            return pass_through_
                ? pass_through_->InitEncode(codec_settings, settings)
                : WEBRTC_VIDEO_CODEC_ERROR;
        }
        // Pre-encoded publications never use >1 simulcast stream; lock normal
        // simulcast camera/screen senders immediately at InitEncode time.
        if (current_mode == RouteMode::kRegular ||
            codec_settings->numberOfSimulcastStreams > 1) {
            if (!EnsureRegularEncoderCreated()) {
                return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
            }
            const int rc = regular_encoder_->InitEncode(codec_settings, settings);
            RefreshRegularInfo();
            if (current_mode != RouteMode::kRegular && rc >= 0) {
                RetirePassThrough();
                mode_.store(RouteMode::kRegular, std::memory_order_release);
                ReplayPendingControlToRegular();
            }
            return rc;
        }

        if (!pass_through_) {
            return WEBRTC_VIDEO_CODEC_ERROR;
        }
        const int rc = pass_through_->InitEncode(codec_settings, settings);
        if (rc < 0) {
            return rc;
        }
        saved_codec_ = *codec_settings;
        saved_settings_.emplace(settings);
        has_saved_init_ = true;
        return rc;
    }

    int32_t RegisterEncodeCompleteCallback(
        webrtc::EncodedImageCallback* callback) override {
        callback_ = callback;
        if (pass_through_) {
            pass_through_->RegisterEncodeCompleteCallback(callback);
        }
        if (regular_encoder_) {
            return regular_encoder_->RegisterEncodeCompleteCallback(callback);
        }
        return WEBRTC_VIDEO_CODEC_OK;
    }

    void SetFecControllerOverride(
        webrtc::FecControllerOverride* fec_controller_override) override {
        fec_controller_ = fec_controller_override;
        if (regular_encoder_) {
            regular_encoder_->SetFecControllerOverride(fec_controller_override);
        }
    }

    int32_t Release() override {
        int32_t rc = WEBRTC_VIDEO_CODEC_OK;
        if (pass_through_) {
            rc = pass_through_->Release();
        }
        if (regular_encoder_) {
            rc = regular_encoder_->Release();
        }
        has_saved_init_ = false;
        saved_settings_.reset();
        saved_rates_.reset();
        saved_loss_rate_.reset();
        saved_rtt_ms_.reset();
        return rc;
    }

    int32_t Encode(
        const webrtc::VideoFrame& frame,
        const std::vector<webrtc::VideoFrameType>* frame_types) override {
        const auto buffer = frame.video_frame_buffer();
        if (!buffer) {
            return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
        }
        const bool is_pre_encoded =
            buffer->type() == webrtc::VideoFrameBuffer::Type::kNative &&
            buffer->storage_representation() == kPreEncodedVideoStorageRepresentation;
        const auto current_mode = mode_.load(std::memory_order_acquire);

        if (is_pre_encoded) {
            if (current_mode == RouteMode::kRegular) {
                return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
            }
            if (current_mode == RouteMode::kUndecided) {
                if (!has_saved_init_ || !pass_through_) {
                    return WEBRTC_VIDEO_CODEC_UNINITIALIZED;
                }
                if (regular_encoder_) {
                    regular_encoder_->Release();
                    regular_encoder_.reset();
                }
                create_regular_ = {};
                mode_.store(RouteMode::kPreEncoded, std::memory_order_release);
            }
            if (!pass_through_) {
                return WEBRTC_VIDEO_CODEC_UNINITIALIZED;
            }
            const int32_t rc = pass_through_->Encode(frame, frame_types);
            if (rc == WEBRTC_VIDEO_CODEC_OK && saved_rates_.has_value()) {
                pass_through_->SetRates(*saved_rates_);
                saved_rates_.reset();
            }
            return rc;
        }

        if (current_mode == RouteMode::kPreEncoded) {
            return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
        }
        if (current_mode == RouteMode::kUndecided) {
            if (!has_saved_init_ || !saved_settings_.has_value()) {
                return WEBRTC_VIDEO_CODEC_UNINITIALIZED;
            }
            if (!EnsureRegularEncoderCreated()) {
                return WEBRTC_VIDEO_CODEC_ERR_PARAMETER;
            }
            const int init_rc = regular_encoder_->InitEncode(&saved_codec_, *saved_settings_);
            if (init_rc < 0) {
                regular_encoder_.reset();
                return init_rc;
            }
            RetirePassThrough();
            RefreshRegularInfo();
            mode_.store(RouteMode::kRegular, std::memory_order_release);
            ReplayPendingControlToRegular();
        }
        if (!regular_encoder_) {
            return WEBRTC_VIDEO_CODEC_UNINITIALIZED;
        }

        if (buffer->type() == webrtc::VideoFrameBuffer::Type::kNative) {
            bool supports_native = false;
            {
                std::lock_guard lock(info_mutex_);
                supports_native = cached_regular_info_.supports_native_handle;
            }
            if (!supports_native) {
                auto i420 = buffer->ToI420();
                if (!i420) {
                    return WEBRTC_VIDEO_CODEC_ERROR;
                }
                webrtc::VideoFrame converted(frame);
                converted.set_video_frame_buffer(i420);
                const int32_t rc = regular_encoder_->Encode(converted, frame_types);
                RefreshRegularInfo();
                return rc;
            }
        }
        const int32_t rc = regular_encoder_->Encode(frame, frame_types);
        RefreshRegularInfo();
        return rc;
    }

    void SetRates(const RateControlParameters& parameters) override {
        const auto current_mode = mode_.load(std::memory_order_acquire);
        if (current_mode == RouteMode::kPreEncoded) {
            if (pass_through_) pass_through_->SetRates(parameters);
            return;
        }
        if (current_mode == RouteMode::kRegular) {
            if (regular_encoder_) {
                regular_encoder_->SetRates(parameters);
                RefreshRegularInfo();
            }
            return;
        }
        saved_rates_.emplace(parameters);
    }

    void OnPacketLossRateUpdate(float packet_loss_rate) override {
        if (mode_.load(std::memory_order_acquire) == RouteMode::kRegular) {
            if (regular_encoder_) regular_encoder_->OnPacketLossRateUpdate(packet_loss_rate);
            return;
        }
        saved_loss_rate_ = packet_loss_rate;
    }

    void OnRttUpdate(int64_t rtt_ms) override {
        if (mode_.load(std::memory_order_acquire) == RouteMode::kRegular) {
            if (regular_encoder_) regular_encoder_->OnRttUpdate(rtt_ms);
            return;
        }
        saved_rtt_ms_ = rtt_ms;
    }

    void OnLossNotification(const LossNotification& loss_notification) override {
        if (mode_.load(std::memory_order_acquire) == RouteMode::kRegular && regular_encoder_) {
            regular_encoder_->OnLossNotification(loss_notification);
        }
    }

    EncoderInfo GetEncoderInfo() const override {
        if (mode_.load(std::memory_order_acquire) == RouteMode::kRegular) {
            std::lock_guard lock(info_mutex_);
            return cached_regular_info_;
        }
        return pass_through_info_;
    }

private:
    enum class RouteMode : std::uint8_t {
        kUndecided = 0,
        kPreEncoded = 1,
        kRegular = 2,
    };

    static EncoderInfo DefaultPreEncodedInfo() {
        EncoderInfo info;
        info.implementation_name = "CohavoraPreEncodedPassThrough";
        info.supports_native_handle = true;
        info.has_trusted_rate_controller = true;
        info.scaling_settings = ScalingSettings::kOff;
        info.is_hardware_accelerated = false;
        info.supports_simulcast = false;
        return info;
    }

    bool EnsureRegularEncoderCreated() {
        if (regular_encoder_) return true;
        if (!create_regular_) return false;
        regular_encoder_ = create_regular_();
        if (!regular_encoder_) return false;
        if (fec_controller_.has_value()) {
            regular_encoder_->SetFecControllerOverride(*fec_controller_);
        }
        if (callback_) {
            regular_encoder_->RegisterEncodeCompleteCallback(callback_);
        }
        return true;
    }

    void RetirePassThrough() {
        if (pass_through_) {
            pass_through_->Release();
            pass_through_.reset();
        }
        create_regular_ = {};
    }

    void ReplayPendingControlToRegular() {
        if (!regular_encoder_) return;
        if (saved_rates_.has_value()) {
            regular_encoder_->SetRates(*saved_rates_);
            saved_rates_.reset();
            RefreshRegularInfo();
        }
        if (saved_loss_rate_.has_value()) {
            regular_encoder_->OnPacketLossRateUpdate(*saved_loss_rate_);
            saved_loss_rate_.reset();
        }
        if (saved_rtt_ms_.has_value()) {
            regular_encoder_->OnRttUpdate(*saved_rtt_ms_);
            saved_rtt_ms_.reset();
        }
    }

    void RefreshRegularInfo() {
        if (!regular_encoder_) return;
        auto info = regular_encoder_->GetEncoderInfo();
        std::lock_guard lock(info_mutex_);
        cached_regular_info_ = std::move(info);
    }

    // Must outlive regular_encoder_ (which may borrow simulcast_factory_).
    std::shared_ptr<const void> keepalive_;
    std::unique_ptr<webrtc::VideoEncoder> pass_through_;
    std::unique_ptr<webrtc::VideoEncoder> regular_encoder_;
    RegularEncoderCreator create_regular_;
    EncoderInfo pass_through_info_;

    mutable std::mutex info_mutex_;
    EncoderInfo cached_regular_info_;
    std::atomic<RouteMode> mode_{RouteMode::kUndecided};

    bool has_saved_init_ = false;
    webrtc::VideoCodec saved_codec_{};
    std::optional<Settings> saved_settings_;
    webrtc::EncodedImageCallback* callback_ = nullptr;
    std::optional<webrtc::FecControllerOverride*> fec_controller_;
    std::optional<RateControlParameters> saved_rates_;
    std::optional<float> saved_loss_rate_;
    std::optional<int64_t> saved_rtt_ms_;
};

class SingleStreamVideoEncoderFactory : public webrtc::VideoEncoderFactory {
public:
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    explicit SingleStreamVideoEncoderFactory(bool enable_pre_encoded_routing = false)
        : enable_pre_encoded_routing_(enable_pre_encoded_routing) {}
    SingleStreamVideoEncoderFactory(EncoderPreference preference,
                                   detail::LinuxHardwareEncoderPlan plan,
                                   bool enable_pre_encoded_routing = false)
        : frozen_preference_(preference),
          frozen_linux_plan_(std::move(plan)),
          enable_pre_encoded_routing_(enable_pre_encoded_routing) {}
#else
    explicit SingleStreamVideoEncoderFactory(
        bool stable_formats = false,
        std::optional<EncoderPreference> preference_override = std::nullopt,
        bool enable_pre_encoded_routing = false)
        : stable_formats_(stable_formats),
          preference_override_(preference_override),
          enable_pre_encoded_routing_(enable_pre_encoded_routing) {}
#endif
    std::vector<webrtc::SdpVideoFormat> GetSupportedFormats() const override {
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
        const auto preference = CurrentPreference();
#else
        const auto preference = preference_override_.value_or(
            video_encoder_preference.load(std::memory_order_relaxed));
#endif
        if (preference == EncoderPreference::kPreEncoded) {
            return CreatePreEncodedVideoEncoderFactory()->GetSupportedFormats();
        }
        std::vector<webrtc::SdpVideoFormat> formats{
            webrtc::SdpVideoFormat("VP8")};
        const auto platform_hooks = GetPlatformVideoCodecHooks();
        const bool explicit_platform = IsExplicitPlatformCodecPreference(preference);
        const bool platform_retired =
            platform_codec_hardware_retirement_failed.load(std::memory_order_acquire);
        const bool allow_platform_formats =
            !platform_retired &&
            preference != EncoderPreference::kSoftware &&
            !platform_hooks.backend_name.empty() &&
            (preference == EncoderPreference::kAuto ||
             MatchesRegisteredPlatformCodecBackend(preference, platform_hooks));
        if (allow_platform_formats) {
            for (auto& format : PlatformEncoderFormats(platform_hooks)) {
                if ((CodecNameEquals(format, "H264") || CodecNameEquals(format, "H265")) &&
                    !format.IsCodecInList(formats)) {
                    formats.push_back(std::move(format));
                }
            }
        }
        if (!explicit_platform) {
#if defined(COHAVORA_HAS_BACKEND_ENCODERS) || defined(COHAVORA_HAS_X265_ENCODER) || defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
            const auto append_backend_formats = [&](const std::vector<webrtc::SdpVideoFormat>& source) {
                for (auto format : source) {
                    if (CodecNameEquals(format, "H264")) {
                        if (!format.IsCodecInList(formats)) {
                            formats.push_back(std::move(format));
                        }
                    } else if (CodecNameEquals(format, "H265") &&
                               webrtc::IsBackendH265FormatSupported(format) &&
                               H265SendingAvailable()) {
                        format.scalability_modes = {webrtc::ScalabilityMode::kL1T1};
                        if (!format.IsCodecInList(formats)) {
                            formats.push_back(std::move(format));
                        }
                    }
                }
            };
#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
            if (stable_formats_) {
                append_backend_formats(CachedBackendFormats());
                append_backend_formats(CachedSoftwareFormats());
            } else {
                append_backend_formats(BackendFormats(preference));
            }
#else
            append_backend_formats(BackendFormats(preference));
#endif
#else
            if (webrtc::H264Encoder::IsSupported()) {
                auto h264 = BuildSoftwareH264Formats();
                for (auto& format : h264) {
                    if (!format.IsCodecInList(formats)) {
                        formats.push_back(std::move(format));
                    }
                }
            }
#if defined(__ANDROID__)
            if (preference != EncoderPreference::kSoftware) {
                for (auto& format : android::H264EncoderFormats()) {
                    if (!format.IsCodecInList(formats)) {
                        formats.push_back(std::move(format));
                    }
                }
            }
#endif
            for (auto& format : PlatformSoftwareEncoderFormats(platform_hooks)) {
                if ((CodecNameEquals(format, "H264") || CodecNameEquals(format, "H265")) &&
                    !format.IsCodecInList(formats)) {
                    formats.push_back(std::move(format));
                }
            }
#endif
        }
        if (detail::HasActivePreEncodedCodec("h264") && !HasFormatNamed(formats, "H264")) {
            auto fallback_h264 = PreEncodedFallbackH264Formats();
            formats.insert(formats.end(),
                std::make_move_iterator(fallback_h264.begin()),
                std::make_move_iterator(fallback_h264.end()));
        }
        if (detail::HasActivePreEncodedCodec("h265") && !HasFormatNamed(formats, "H265")) {
            formats.push_back(PreEncodedFallbackH265Format());
        }
        const auto vp9 = webrtc::SupportedVP9Codecs(true);
        formats.insert(formats.end(), vp9.begin(), vp9.end());
        if (detail::HasActivePreEncodedCodec("vp9") && !HasFormatNamed(formats, "VP9")) {
            webrtc::SdpVideoFormat fallback_vp9("VP9", webrtc::CodecParameterMap{{"profile-id", "0"}});
            fallback_vp9.scalability_modes = {webrtc::ScalabilityMode::kL1T1};
            formats.push_back(std::move(fallback_vp9));
        }
        if (detail::HasActivePreEncodedCodec("av1") && !HasFormatNamed(formats, "AV1")) {
            auto av1 = webrtc::SdpVideoFormat::AV1Profile0();
            av1.scalability_modes.push_back(webrtc::ScalabilityMode::kL1T1);
            formats.push_back(std::move(av1));
        }
        return formats;
    }

    CodecSupport QueryCodecSupport(
        const webrtc::SdpVideoFormat& format,
        std::optional<std::string> scalability_mode) const override {
        auto support = QueryRegularCodecSupport(format, scalability_mode);
        if (!support.is_supported &&
            detail::HasActivePreEncodedCodec(format.name) &&
            (!scalability_mode.has_value() || *scalability_mode == "L1T1") &&
            format.IsCodecInList(GetSupportedFormats())) {
            support.is_supported = true;
        }
        return support;
    }

    CodecSupport QueryRegularCodecSupport(
        const webrtc::SdpVideoFormat& format,
        std::optional<std::string> scalability_mode) const {
        CodecSupport support;
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
        const auto preference = CurrentPreference();
#else
        const auto preference = preference_override_.value_or(
            video_encoder_preference.load(std::memory_order_relaxed));
#endif
        if (preference == EncoderPreference::kPreEncoded) {
            return CreatePreEncodedVideoEncoderFactory()->QueryCodecSupport(format, scalability_mode);
        }
        if (CodecNameEquals(format, "H264") || CodecNameEquals(format, "H265")) {
            const auto platform_hooks = GetPlatformVideoCodecHooks();
            const bool platform_retired =
                platform_codec_hardware_retirement_failed.load(std::memory_order_acquire);
            const auto platform_formats = PlatformEncoderFormats(platform_hooks);
            if (IsExplicitPlatformCodecPreference(preference)) {
                if (platform_retired ||
                    !MatchesRegisteredPlatformCodecBackend(preference, platform_hooks) ||
                    !format.IsCodecInList(platform_formats)) {
                    return {};
                }
                return PlatformH26xCodecSupport(format, scalability_mode);
            }
            if (preference == EncoderPreference::kAuto &&
                !platform_retired &&
                !platform_hooks.backend_name.empty() &&
                format.IsCodecInList(platform_formats)) {
                return PlatformH26xCodecSupport(format, scalability_mode);
            }
        }
#if defined(COHAVORA_HAS_BACKEND_ENCODERS) || defined(COHAVORA_HAS_X265_ENCODER) || defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
        if (CodecNameEquals(format, "H264") || CodecNameEquals(format, "H265")) {
            if (!format.IsCodecInList(GetSupportedFormats())) return {};
            if (CodecNameEquals(format, "H265")) {
                return {.is_supported = webrtc::IsBackendH265FormatSupported(format) &&
                    (!scalability_mode || *scalability_mode == "L1T1")};
            }
            if (!scalability_mode) return {.is_supported = true};
            const auto mode = webrtc::ScalabilityModeFromString(*scalability_mode);
            return {.is_supported = mode && webrtc::H264Encoder::SupportsScalabilityMode(*mode)};
        }
#endif
        if (CompareCodecName(format.name.c_str(), "VP9") == 0) {
            if (!format.IsCodecInList(webrtc::SupportedVP9Codecs(false))) return {};
            if (!scalability_mode) return {.is_supported = true};
            const auto mode = webrtc::ScalabilityModeFromString(*scalability_mode);
            return {.is_supported = mode && webrtc::VP9Encoder::SupportsScalabilityMode(*mode)};
        }
        if (CodecNameEquals(format, "H264") || CodecNameEquals(format, "H265")) {
            const auto platform_hooks = GetPlatformVideoCodecHooks();
            const auto sw_formats = PlatformSoftwareEncoderFormats(platform_hooks);
            if (!sw_formats.empty() && format.IsCodecInList(sw_formats)) {
                return PlatformH26xCodecSupport(format, scalability_mode);
            }
            if (CodecNameEquals(format, "H264") &&
                (
#if defined(__ANDROID__)
                    true ||
#endif
                    webrtc::H264Encoder::IsSupported())) {
                return PlatformH26xCodecSupport(format, scalability_mode);
            }
            return {};
        }
        support.is_supported = CompareCodecName(format.name.c_str(), "VP8") == 0;
        return support;
    }

    std::unique_ptr<webrtc::VideoEncoder> Create(
        const webrtc::Environment& env,
        const webrtc::SdpVideoFormat& format) override {
        EmitEncoderFormat(format, diagnostic::VideoFormatSource::EncoderLayerFactory);
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
        const auto preference = CurrentPreference();
#else
        const auto preference = preference_override_.value_or(
            video_encoder_preference.load(std::memory_order_relaxed));
#endif
        if (preference == EncoderPreference::kPreEncoded) {
            return CreatePassThroughVideoEncoder(format);
        }
        if (enable_pre_encoded_routing_ && detail::HasActivePreEncodedCodec(format.name)) {
            if (!IsValidFormatForPreEncodedRouting(format)) {
                return nullptr;
            }
            auto pass_through = CreatePassThroughVideoEncoder(format);
            if (pass_through) {
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
                auto copy_factory = std::make_shared<SingleStreamVideoEncoderFactory>(
                    CurrentPreference(),
                    frozen_linux_plan_.value_or(detail::ResolveLinuxHardwareEncoderPlan("software", {})),
                    false);
#else
                auto copy_factory = std::make_shared<SingleStreamVideoEncoderFactory>(
                    stable_formats_, preference_override_, false);
#endif
                return std::make_unique<PreEncodedRoutingVideoEncoder>(
                    std::move(pass_through),
                    [copy_factory, env, format]() {
                        return copy_factory->Create(env, format);
                    },
                    copy_factory);
            }
        }
        if (CompareCodecName(format.name.c_str(), "VP8") == 0) {
            return webrtc::CreateVp8Encoder(env);
        }
        if (CodecNameEquals(format, "H264") || CodecNameEquals(format, "H265")) {
            const auto platform_hooks = GetPlatformVideoCodecHooks();
            const bool explicit_platform =
                IsExplicitPlatformCodecPreference(preference) ||
                MatchesRegisteredPlatformCodecBackend(preference, platform_hooks);
            if (explicit_platform) {
                if (!MatchesRegisteredPlatformCodecBackend(preference, platform_hooks) ||
                    !platform_hooks.create_encoder ||
                    platform_codec_hardware_retirement_failed.load(std::memory_order_acquire)) {
                    return nullptr;
                }
                const auto platform_formats = PlatformEncoderFormats(platform_hooks);
                if (!platform_formats.empty() && !format.IsCodecInList(platform_formats)) {
                    return nullptr;
                }
                int retirement_failed = 0;
                auto encoder = platform_hooks.create_encoder(env, format, &retirement_failed);
                if (retirement_failed != 0) {
                    platform_codec_hardware_retirement_failed.store(true, std::memory_order_release);
                }
                const auto policy = render::EvaluateHardwareEncoderFailurePolicy(
                    PreferenceName(preference),
                    retirement_failed != 0 ||
                        platform_codec_hardware_retirement_failed.load(std::memory_order_acquire));
                if (!encoder || policy != render::HardwareEncoderFailureAction::FallbackToSoftware) {
                    if (!encoder || retirement_failed != 0) return nullptr;
                }
                if (encoder && CodecNameEquals(format, "H264")) {
                    return std::make_unique<detail::FinalH264LevelGuard>(
                        std::move(encoder), format, true);
                }
                return encoder;
            }
            if (preference == EncoderPreference::kAuto &&
                !platform_hooks.backend_name.empty() &&
                platform_hooks.create_encoder) {
                if (platform_codec_hardware_retirement_failed.load(std::memory_order_acquire)) {
                    return nullptr;
                }
                const auto platform_formats = PlatformEncoderFormats(platform_hooks);
                if (platform_formats.empty() || format.IsCodecInList(platform_formats)) {
                    int retirement_failed = 0;
                    auto encoder = platform_hooks.create_encoder(env, format, &retirement_failed);
                    if (retirement_failed != 0) {
                        platform_codec_hardware_retirement_failed.store(true, std::memory_order_release);
                    }
                    const auto policy = render::EvaluateHardwareEncoderFailurePolicy(
                        "auto",
                        retirement_failed != 0 ||
                            platform_codec_hardware_retirement_failed.load(std::memory_order_acquire));
                    if (policy == render::HardwareEncoderFailureAction::FailClosedHardwareRetired) {
                        return nullptr;
                    }
                    if (encoder) {
                        if (CodecNameEquals(format, "H264")) {
                            return std::make_unique<detail::FinalH264LevelGuard>(
                                std::move(encoder), format, true);
                        }
                        return encoder;
                    }
                }
            }
        }
#if defined(COHAVORA_HAS_BACKEND_ENCODERS) || defined(COHAVORA_HAS_X265_ENCODER) || defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
        if (CodecNameEquals(format, "H264") || CodecNameEquals(format, "H265")) {
            if (!format.IsCodecInList(BackendFormats(preference)) ||
                (CodecNameEquals(format, "H265") &&
                 (!webrtc::IsBackendH265FormatSupported(format) ||
                  !H265SendingAvailable()))) {
                RTC_LOG(LS_WARNING) << "Product encoder codec=" << format.name
                    << " requested=" << PreferenceName(preference)
                    << " effective=unavailable reason=format_or_capability_unavailable";
                return nullptr;
            }
#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
            const auto selected_env = EncoderEnvironment(env, preference);
#else
            const auto& selected_env = env;
#endif
            std::unique_ptr<webrtc::VideoEncoder> encoder;
            if (CodecNameEquals(format, "H264")
#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
                && preference == EncoderPreference::kSoftware
#endif
            ) {
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
                encoder = detail::CreateLinuxH264VideoEncoder(
                    selected_env, format, frozen_linux_plan_ ? *frozen_linux_plan_ :
                        detail::ResolveLinuxHardwareEncoderPlan("software", {}));
#else
                encoder = webrtc::CreateH264Encoder(
                    selected_env, webrtc::H264EncoderSettings::Parse(format));
#endif
            } else {
#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
                const auto codec_hooks = GetDesktopCodecHooks();
                const auto capabilities = GetVideoEncoderCapabilities();
                const bool use_d3d11_amf =
                    !HardwareRetirementFailed() &&
                    codec_hooks.create_d3d11_amf_video_encoder &&
                    (preference == EncoderPreference::kAmf ||
                     (preference == EncoderPreference::kAuto &&
                      ((CodecNameEquals(format, "H264") &&
                        !capabilities.nvenc.h264 && !capabilities.qsv.h264 &&
                        capabilities.amf.h264) ||
                       (CodecNameEquals(format, "H265") &&
                        !capabilities.nvenc.h265 && !capabilities.qsv.h265 &&
                        capabilities.amf.h265))));
                if (use_d3d11_amf) {
                    int retirement_failed = 0;
                    encoder = codec_hooks.create_d3d11_amf_video_encoder(
                        selected_env, format, &retirement_failed);
                    if (retirement_failed != 0 || HardwareRetirementFailed()) {
                        encoder.reset();
                    } else if (!encoder && preference == EncoderPreference::kAuto) {
                        encoder = webrtc::InternalEncoderFactory().Create(
                            selected_env, format);
                    }
                } else {
                    // InternalEncoderFactory returns one encoder, without another
                    // SimulcastEncoderAdapter. SDK policy owns vendor and fallback.
                    encoder = webrtc::InternalEncoderFactory().Create(selected_env, format);
                }
#elif defined(COHAVORA_HAS_X265_ENCODER)
                encoder = webrtc::CreateX265VideoEncoder(selected_env, format);
#endif
            }
            LogBackendCreation(format, preference, encoder.get());
            if (encoder && CodecNameEquals(format, "H264"))
                return std::make_unique<detail::FinalH264LevelGuard>(std::move(encoder), format, true);
            return encoder;
        }
#else
#if defined(__ANDROID__)
        if (CompareCodecName(format.name.c_str(), "H264") == 0) {
            std::unique_ptr<webrtc::VideoEncoder> encoder;
            if (preference == EncoderPreference::kSoftware) {
                if (webrtc::H264Encoder::IsSupported()) {
                    encoder = webrtc::CreateH264Encoder(
                        env, webrtc::H264EncoderSettings::Parse(format));
                }
            } else {
                encoder = android::CreateAndroidH264HardwareEncoder(env, format);
            }
            if (encoder) {
                return std::make_unique<detail::FinalH264LevelGuard>(
                    std::move(encoder), format, true);
            }
        }
#else
        if (CompareCodecName(format.name.c_str(), "H264") == 0) {
            std::unique_ptr<webrtc::VideoEncoder> encoder;
            if (webrtc::H264Encoder::IsSupported()) {
                encoder = webrtc::CreateH264Encoder(
                    env, webrtc::H264EncoderSettings::Parse(format));
            }
            if (!encoder) {
                const auto platform_hooks = GetPlatformVideoCodecHooks();
                const auto sw_formats = PlatformSoftwareEncoderFormats(platform_hooks);
                if (platform_hooks.create_software_encoder &&
                    !sw_formats.empty() && format.IsCodecInList(sw_formats)) {
                    encoder = platform_hooks.create_software_encoder(env, format);
                }
            }
            if (encoder) {
                return std::make_unique<detail::FinalH264LevelGuard>(
                    std::move(encoder), format, true);
            }
        }
        if (CodecNameEquals(format, "H265")) {
            const auto platform_hooks = GetPlatformVideoCodecHooks();
            const auto sw_formats = PlatformSoftwareEncoderFormats(platform_hooks);
            if (platform_hooks.create_software_encoder &&
                !sw_formats.empty() && format.IsCodecInList(sw_formats)) {
                return platform_hooks.create_software_encoder(env, format);
            }
        }
#endif
#endif
        if (CompareCodecName(format.name.c_str(), "VP9") == 0 &&
            format.IsCodecInList(webrtc::SupportedVP9Codecs(false))) {
            const auto profile = webrtc::ParseSdpForVP9Profile(format.parameters)
                .value_or(webrtc::VP9Profile::kProfile0);
            return webrtc::CreateVp9Encoder(env, {.profile = profile});
        }
        return nullptr;
    }

private:
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    EncoderPreference CurrentPreference() const {
        if (frozen_preference_) return *frozen_preference_;
        return EncoderPreference::kSoftware;
    }
    std::optional<EncoderPreference> frozen_preference_;
    std::optional<detail::LinuxHardwareEncoderPlan> frozen_linux_plan_;
#else
    bool stable_formats_ = false;
    std::optional<EncoderPreference> preference_override_;
#endif
    bool enable_pre_encoded_routing_ = false;
};

#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
// SimulcastEncoderAdapter retains a borrowed factory pointer for later layer
// reconstruction. Own that immutable per-encoder factory for the adapter's
// entire lifetime; member order retires the adapter before its factory.
class LinuxOwnedSimulcastEncoder final : public webrtc::VideoEncoder {
public:
    LinuxOwnedSimulcastEncoder(std::unique_ptr<webrtc::VideoEncoderFactory> factory,
                              std::unique_ptr<webrtc::VideoEncoder> encoder)
        : factory_(std::move(factory)), encoder_(std::move(encoder)) {}

    int InitEncode(const webrtc::VideoCodec* codec, const Settings& settings) override {
        return encoder_->InitEncode(codec, settings);
    }
    int32_t RegisterEncodeCompleteCallback(webrtc::EncodedImageCallback* callback) override {
        return encoder_->RegisterEncodeCompleteCallback(callback);
    }
    int32_t Release() override { return encoder_->Release(); }
    int32_t Encode(const webrtc::VideoFrame& frame,
                   const std::vector<webrtc::VideoFrameType>* types) override {
        return encoder_->Encode(frame, types);
    }
    void SetRates(const RateControlParameters& rates) override { encoder_->SetRates(rates); }
    void SetFecControllerOverride(webrtc::FecControllerOverride* controller) override {
        encoder_->SetFecControllerOverride(controller);
    }
    void OnPacketLossRateUpdate(float loss) override { encoder_->OnPacketLossRateUpdate(loss); }
    void OnRttUpdate(int64_t rtt) override { encoder_->OnRttUpdate(rtt); }
    void OnLossNotification(const LossNotification& loss) override {
        encoder_->OnLossNotification(loss);
    }
    EncoderInfo GetEncoderInfo() const override { return encoder_->GetEncoderInfo(); }

private:
    std::unique_ptr<webrtc::VideoEncoderFactory> factory_;
    std::unique_ptr<webrtc::VideoEncoder> encoder_;
};
#endif

class CustomVideoEncoderFactory : public webrtc::VideoEncoderFactory {
public:
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    // The process factory advertises codecs but never opts a sender into a GPU.
    // Only an immutable publication factory installed before negotiation can
    // create hardware after first-frame-driven SDK configuration.
    CustomVideoEncoderFactory()
        : CustomVideoEncoderFactory(EncoderPreference::kSoftware,
              detail::ResolveLinuxHardwareEncoderPlan("software", {}), {}) {}
    CustomVideoEncoderFactory(EncoderPreference preference,
                             detail::LinuxHardwareEncoderPlan plan,
                             std::vector<webrtc::SdpVideoFormat> approved)
        : linux_preference_(preference), linux_plan_(std::move(plan)),
          linux_approved_h264_(std::move(approved)),
          simulcast_factory_(std::make_shared<SingleStreamVideoEncoderFactory>(preference, linux_plan_, false)) {}
#else
    explicit CustomVideoEncoderFactory(
        bool stable_process_capabilities = false,
        std::optional<EncoderPreference> preference_override = std::nullopt)
        : preference_override_(preference_override),
          simulcast_factory_(std::make_shared<SingleStreamVideoEncoderFactory>(
              stable_process_capabilities, preference_override, false)) {
#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
        if (stable_process_capabilities) {
            // Factory and PeerConnection CodecVendors cache independently.
            // Advertise the same union for every room; publication preflight
            // and Create() still enforce the currently selected backend.
            stable_formats_ = CachedBackendFormats();
            for (const auto& format : CachedSoftwareFormats()) {
                if (std::none_of(stable_formats_.begin(), stable_formats_.end(),
                        [&](const auto& existing) {
                            return existing.name == format.name &&
                                existing.parameters == format.parameters;
                        })) {
                    if (IsSoftwareScreenShareH264Level5Format(format)) {
                        // Place 42e032 ahead of lower-level Constrained Baseline
                        // formats (e.g. 42e01f on non-AMF hosts) so CodecVendor
                        // advertises Level 5.0 for software screen sharing.
                        stable_formats_.insert(stable_formats_.begin(), format);
                    } else {
                        stable_formats_.push_back(format);
                    }
                }
            }
            std::erase_if(stable_formats_, [](const auto& format) {
                return CodecNameEquals(format, "H265") &&
                    (!webrtc::IsBackendH265FormatSupported(format) || !H265SendingAvailable());
            });
            for (auto& format : stable_formats_) {
                if (CodecNameEquals(format, "H265"))
                    format.scalability_modes = {webrtc::ScalabilityMode::kL1T1};
            }
        }
#endif
    }
#endif

    std::vector<webrtc::SdpVideoFormat> GetSupportedFormats() const override {
        std::vector<webrtc::SdpVideoFormat> formats;

        // Preserve codec preference order. VP9 single-stream/SVC passes through
        // the adapter; multiple independent RIDs can fall back to one encoder
        // per stream when native VP9 rejects unequal simulcast frame rates.
        const auto legacy_formats = stable_formats_.empty()
            ? simulcast_factory_->GetSupportedFormats() : stable_formats_;
        AppendFormatsNamed(formats, legacy_formats, "VP8");
        if (detail::HasActivePreEncodedCodec("vp8") && !HasFormatNamed(formats, "VP8")) {
            formats.emplace_back("VP8");
        }
        AppendFormatsNamed(formats, legacy_formats, "H264");
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
        if (!linux_plan_.software_only) {
            std::erase_if(formats, [&](const auto& format) {
                return CodecNameEquals(format, "H264") &&
                    std::none_of(linux_approved_h264_.begin(), linux_approved_h264_.end(),
                        [&](const auto& approved) {
                            return format.parameters == approved.parameters;
                        });
            });
        }
#endif
        if (detail::HasActivePreEncodedCodec("h264") && !HasFormatNamed(formats, "H264")) {
            auto fallback_h264 = PreEncodedFallbackH264Formats();
            formats.insert(formats.end(),
                std::make_move_iterator(fallback_h264.begin()),
                std::make_move_iterator(fallback_h264.end()));
        }
        AppendFormatsNamed(formats, legacy_formats, "H265");
        if (detail::HasActivePreEncodedCodec("h265") && !HasFormatNamed(formats, "H265")) {
            formats.push_back(PreEncodedFallbackH265Format());
        }
        const auto vp9_formats = webrtc::SupportedVP9Codecs(true);
        formats.insert(formats.end(), vp9_formats.begin(), vp9_formats.end());
        if (detail::HasActivePreEncodedCodec("vp9") && !HasFormatNamed(formats, "VP9")) {
            webrtc::SdpVideoFormat fallback_vp9("VP9", webrtc::CodecParameterMap{{"profile-id", "0"}});
            fallback_vp9.scalability_modes = {webrtc::ScalabilityMode::kL1T1};
            formats.push_back(std::move(fallback_vp9));
        }
#if !defined(COHAVORA_DISABLE_LIBAOM_AV1_ENCODER)
        // SetParameters validates an explicit mode against the advertised RTP
        // capability. Keep it consistent with QueryCodecSupport and libaom.
        // Avoid crossing the webrtc.lib ABI boundary with absl::InlinedVector
        // in function signatures (absl inline namespace differs on Windows).
        auto av1 = webrtc::SdpVideoFormat::AV1Profile0();
        for (const auto mode : webrtc::kAllScalabilityModes) {
            if (webrtc::LibaomAv1EncoderSupportsScalabilityMode(mode)) {
                av1.scalability_modes.push_back(mode);
            }
        }
        formats.push_back(std::move(av1));
#else
        if (detail::HasActivePreEncodedCodec("av1") && !HasFormatNamed(formats, "AV1")) {
            auto av1 = webrtc::SdpVideoFormat::AV1Profile0();
            av1.scalability_modes.push_back(webrtc::ScalabilityMode::kL1T1);
            formats.push_back(std::move(av1));
        }
#endif
        return formats;
    }

    std::vector<webrtc::SdpVideoFormat> GetImplementations() const override {
        // Create() owns hardware selection and same-codec software fallback.
        // Keep the RTP codec consistent with the publication's SFU metadata.
        return GetSupportedFormats();
    }

    CodecSupport QueryCodecSupport(
        const webrtc::SdpVideoFormat& format,
        std::optional<std::string> scalability_mode) const override {
        auto support = QueryRegularCodecSupport(format, scalability_mode);
        if (!support.is_supported &&
            detail::HasActivePreEncodedCodec(format.name) &&
            (!scalability_mode.has_value() || *scalability_mode == "L1T1") &&
            format.IsCodecInList(GetSupportedFormats())) {
            support.is_supported = true;
        }
        return support;
    }

    CodecSupport QueryRegularCodecSupport(
        const webrtc::SdpVideoFormat& format,
        std::optional<std::string> scalability_mode) const {
        if (CodecNameEquals(format, "VP8") || CodecNameEquals(format, "H264") ||
            CodecNameEquals(format, "H265")) {
            if (!stable_formats_.empty() &&
                (CodecNameEquals(format, "H264") || CodecNameEquals(format, "H265"))) {
                if (!format.IsCodecInList(GetSupportedFormats())) return {};
                if (!scalability_mode) return {.is_supported = true};
                if (CodecNameEquals(format, "H265"))
                    return {.is_supported = *scalability_mode == "L1T1"};
                const auto mode = webrtc::ScalabilityModeFromString(*scalability_mode);
                return {.is_supported = mode && webrtc::H264Encoder::SupportsScalabilityMode(*mode)};
            }
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
            if (CodecNameEquals(format, "H264") && !format.IsCodecInList(GetSupportedFormats())) return {};
#endif
            return simulcast_factory_->QueryCodecSupport(format, scalability_mode);
        }
        if (CodecNameEquals(format, "VP9")) {
            const auto supported_formats = webrtc::SupportedVP9Codecs(false);
            if (!format.IsCodecInList(supported_formats)) return {};
            if (!scalability_mode.has_value()) return {.is_supported = true};
            const auto parsed_mode = webrtc::ScalabilityModeFromString(*scalability_mode);
            return {.is_supported = parsed_mode.has_value() &&
                webrtc::VP9Encoder::SupportsScalabilityMode(*parsed_mode)};
        }
#if !defined(COHAVORA_DISABLE_LIBAOM_AV1_ENCODER)
        if (CodecNameEquals(format, "AV1")) {
            const std::vector<webrtc::SdpVideoFormat> supported{
                webrtc::SdpVideoFormat::AV1Profile0()};
            if (!format.IsCodecInList(supported)) return {};
            if (!scalability_mode.has_value()) return {.is_supported = true};
            const auto parsed_mode = webrtc::ScalabilityModeFromString(*scalability_mode);
            return {.is_supported = parsed_mode.has_value() &&
                webrtc::LibaomAv1EncoderSupportsScalabilityMode(*parsed_mode)};
        }
#endif
        return {};
    }

    std::unique_ptr<webrtc::VideoEncoder> Create(
        const webrtc::Environment& env,
        const webrtc::SdpVideoFormat& format) override {
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
        const auto preference = linux_preference_;
#else
        const auto preference = preference_override_.value_or(
            video_encoder_preference.load(std::memory_order_relaxed));
#endif
        if (preference == EncoderPreference::kPreEncoded) {
            return CreatePassThroughVideoEncoder(format);
        }
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
        const bool expect_hw = ExpectHardwareEncoder(preference, format, linux_plan_);
#else
        const bool expect_hw = ExpectHardwareEncoder(preference, format);
#endif
        if (detail::HasActivePreEncodedCodec(format.name)) {
            if (!IsValidFormatForPreEncodedRouting(format)) {
                return nullptr;
            }
            auto pass_through = CreatePassThroughVideoEncoder(format);
            if (pass_through) {
                auto simulcast_factory = simulcast_factory_;
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
                const auto linux_pref = linux_preference_;
                const auto linux_plan = linux_plan_;
                const auto linux_approved = linux_approved_h264_;
                return std::make_unique<PreEncodedRoutingVideoEncoder>(
                    std::move(pass_through),
                    [env, format, simulcast_factory, linux_pref, linux_plan, linux_approved, expect_hw]() {
                        return WrapSampledEncoder(
                            CreateRegularEncoderWithState(
                                env, format, simulcast_factory.get(),
                                linux_pref, linux_plan, linux_approved),
                            expect_hw);
                    },
                    simulcast_factory);
#else
                const auto pref_override = preference_override_;
                return std::make_unique<PreEncodedRoutingVideoEncoder>(
                    std::move(pass_through),
                    [env, format, simulcast_factory, pref_override, expect_hw]() {
                        return WrapSampledEncoder(
                            CreateRegularEncoderWithState(
                                env, format, simulcast_factory.get(), pref_override),
                            expect_hw);
                    },
                    simulcast_factory);
#endif
            }
        }
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
        auto encoder = CreateRegularEncoderWithState(
            env, format, simulcast_factory_.get(),
            linux_preference_, linux_plan_, linux_approved_h264_);
#else
        auto encoder = CreateRegularEncoderWithState(
            env, format, simulcast_factory_.get(), preference_override_);
#endif
        return WrapSampledEncoder(std::move(encoder), expect_hw);
    }

private:
    static bool ExpectHardwareEncoder(
        EncoderPreference preference,
        const webrtc::SdpVideoFormat& format
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
        , const detail::LinuxHardwareEncoderPlan& linux_plan
#endif
    ) {
        if (!CodecNameEquals(format, "H264") && !CodecNameEquals(format, "H265")) {
            return false;
        }
        if (preference == EncoderPreference::kSoftware ||
            preference == EncoderPreference::kPreEncoded) {
            return false;
        }
        if (preference != EncoderPreference::kAuto) {
            return true;
        }
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
        return !linux_plan.software_only;
#else
        const auto platform_hooks = GetPlatformVideoCodecHooks();
        if (platform_hooks.create_encoder) {
            const auto platform_formats = PlatformEncoderFormats(platform_hooks);
            if (platform_formats.empty() || format.IsCodecInList(platform_formats)) {
                return true;
            }
        }
#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
        const auto capabilities = GetVideoEncoderCapabilities();
        if (!capabilities.ready) {
            return true;
        }
        if (CodecNameEquals(format, "H264")) {
            return capabilities.nvenc.h264 || capabilities.qsv.h264 || capabilities.amf.h264 ||
                   capabilities.videotoolbox.h264 || capabilities.ohos_avcodec.h264;
        }
        return capabilities.nvenc.h265 || capabilities.qsv.h265 || capabilities.amf.h265 ||
               capabilities.videotoolbox.h265 || capabilities.ohos_avcodec.h265;
#elif defined(__ANDROID__)
        return true;
#else
        return false;
#endif
#endif
    }

    static std::unique_ptr<webrtc::VideoEncoder> WrapSampledEncoder(
        std::unique_ptr<webrtc::VideoEncoder> encoder,
        bool expect_hw) {
        if (!encoder) return nullptr;
        if (expect_hw && !telemetry::CodecTimingProbe::Global().suppressed()) {
            telemetry::CodecTimingProbe::Global().encode.SetExpectedHardware(true);
        }
        return std::make_unique<telemetry::sampled::Encoder>(std::move(encoder), expect_hw);
    }
    static std::unique_ptr<webrtc::VideoEncoder> CreateRegularEncoderWithState(
        const webrtc::Environment& env,
        const webrtc::SdpVideoFormat& format,
        webrtc::VideoEncoderFactory* simulcast_factory,
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
        EncoderPreference linux_preference,
        const detail::LinuxHardwareEncoderPlan& linux_plan,
        const std::vector<webrtc::SdpVideoFormat>& linux_approved_h264
#else
        std::optional<EncoderPreference> preference_override
#endif
    ) {
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
        const auto preference = linux_preference;
#else
        const auto preference = preference_override.value_or(
            video_encoder_preference.load(std::memory_order_relaxed));
#endif
        if (CodecNameEquals(format, "H264") || CodecNameEquals(format, "H265")) {
            const auto platform_hooks = GetPlatformVideoCodecHooks();
            const bool platform_retired =
                platform_codec_hardware_retirement_failed.load(std::memory_order_acquire);
            if (IsExplicitPlatformCodecPreference(preference)) {
                if (platform_retired ||
                    !MatchesRegisteredPlatformCodecBackend(preference, platform_hooks) ||
                    !platform_hooks.create_encoder) {
                    return nullptr;
                }
                const auto platform_formats = PlatformEncoderFormats(platform_hooks);
                if (!platform_formats.empty() && !format.IsCodecInList(platform_formats)) {
                    return nullptr;
                }
            } else if (preference == EncoderPreference::kAuto &&
                       !platform_hooks.backend_name.empty() &&
                       platform_retired) {
                return nullptr;
            }
        }
        if (CodecNameEquals(format, "H265")) {
            // HEVC backend contract is SRST/L1T1. Do not wrap it in simulcast.
            return simulcast_factory ? simulcast_factory->Create(env, format) : nullptr;
        }
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
        if (CodecNameEquals(format, "H264")) {
            if (!linux_plan.software_only && (detail::LinuxHardwareEncoderRetirementFailed() ||
                linux_plan.generation != GetVideoEncoderCapabilities().generation))
                return nullptr;
            if (!linux_plan.software_only && std::none_of(linux_approved_h264.begin(), linux_approved_h264.end(),
                [&](const auto& approved) { return approved.parameters == format.parameters; })) return nullptr;
            auto factory = std::make_unique<SingleStreamVideoEncoderFactory>(
                linux_preference, linux_plan, false);
            auto adapter = std::make_unique<webrtc::SimulcastEncoderAdapter>(
                env, factory.get(), nullptr, format);
            auto encoder = std::make_unique<LinuxOwnedSimulcastEncoder>(
                std::move(factory), std::move(adapter));
            EmitEncoderFormat(format, diagnostic::VideoFormatSource::EncoderFactory);
            return std::make_unique<detail::FinalH264LevelGuard>(std::move(encoder), format);
        }
#endif
        if (CodecNameEquals(format, "VP8") || CodecNameEquals(format, "H264")) {
            if (!simulcast_factory) return nullptr;
            auto encoder = std::make_unique<webrtc::SimulcastEncoderAdapter>(
                env, simulcast_factory, nullptr, format);
            if (CodecNameEquals(format, "H264")) {
                EmitEncoderFormat(format, diagnostic::VideoFormatSource::EncoderFactory);
                return std::make_unique<detail::FinalH264LevelGuard>(std::move(encoder), format);
            }
            return encoder;
        }
#if !defined(COHAVORA_DISABLE_LIBAOM_AV1_ENCODER)
        if (CodecNameEquals(format, "AV1")) {
            const std::vector<webrtc::SdpVideoFormat> supported{
                webrtc::SdpVideoFormat::AV1Profile0()};
            if (!format.IsCodecInList(supported)) return nullptr;
            return webrtc::CreateLibaomAv1Encoder(env);
        }
#endif
        if (CodecNameEquals(format, "VP9")) {
            if (!simulcast_factory) return nullptr;
            const auto supported_formats = webrtc::SupportedVP9Codecs(false);
            if (!format.IsCodecInList(supported_formats)) return nullptr;
            return std::make_unique<webrtc::SimulcastEncoderAdapter>(
                env, simulcast_factory, nullptr, format);
        }
        return nullptr;
    }
    static bool CodecNameEquals(
        const webrtc::SdpVideoFormat& format,
        const char* expected) {
        return CompareCodecName(format.name.c_str(), expected) == 0;
    }

    static void AppendFormatsNamed(
        std::vector<webrtc::SdpVideoFormat>& destination,
        const std::vector<webrtc::SdpVideoFormat>& source,
        const char* codec_name) {
        for (const auto& format : source) {
            if (CodecNameEquals(format, codec_name)) {
                destination.push_back(format);
            }
        }
    }

#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    EncoderPreference linux_preference_;
    detail::LinuxHardwareEncoderPlan linux_plan_;
    std::vector<webrtc::SdpVideoFormat> linux_approved_h264_;
#else
    std::optional<EncoderPreference> preference_override_;
#endif
    std::vector<webrtc::SdpVideoFormat> stable_formats_;
    std::shared_ptr<webrtc::VideoEncoderFactory> simulcast_factory_;
};

bool BuiltinSoftwareH264DecoderAvailable() {
    static const bool available = []() {
        if (!webrtc::H264Decoder::IsSupported()) return false;
        auto dec = webrtc::H264Decoder::Create();
        if (!dec) return false;
        webrtc::VideoDecoder::Settings settings;
        settings.set_codec_type(webrtc::kVideoCodecH264);
        const bool ok = dec->Configure(settings);
        dec->Release();
        return ok;
    }();
    return available;
}

#if defined(COHAVORA_LIVE_RESOURCE_DIAGNOSTICS)
// One logical decoder per successful factory result, including HW/SW fallback.
// Preserve the callback identity and both Decode overloads. Release is not destruction.
class CountedDecoder final : public webrtc::VideoDecoder {
    telemetry::LiveResource<telemetry::Resource::Decoder> live_decoder_;
    std::unique_ptr<webrtc::VideoDecoder> inner_;
public:
    explicit CountedDecoder(std::unique_ptr<webrtc::VideoDecoder> inner) noexcept
        : inner_(std::move(inner)) {}
    bool Configure(const Settings& settings) override { return inner_->Configure(settings); }
    int32_t Decode(const webrtc::EncodedImage& image, int64_t time) override {
        return inner_->Decode(image, time);
    }
    int32_t Decode(const webrtc::EncodedImage& image, bool missing, int64_t time) override {
        return inner_->Decode(image, missing, time);
    }
    int32_t RegisterDecodeCompleteCallback(webrtc::DecodedImageCallback* cb) override {
        return inner_->RegisterDecodeCompleteCallback(cb);
    }
    int32_t Release() override { return inner_->Release(); }
    DecoderInfo GetDecoderInfo() const override { return inner_->GetDecoderInfo(); }
    const char* ImplementationName() const override { return inner_->ImplementationName(); }
};
#endif

class HardwareWithRescueVideoDecoder final : public webrtc::VideoDecoder {
public:
    HardwareWithRescueVideoDecoder(
        std::unique_ptr<webrtc::VideoDecoder> hardware,
        std::unique_ptr<webrtc::VideoDecoder> software)
        : hw_(std::move(hardware)), sw_(std::move(software)) {}

    ~HardwareWithRescueVideoDecoder() override {
        Release();
    }

    bool Configure(const Settings& settings) override {
        settings_ = settings;
        has_settings_ = true;
        use_software_ = false;
        if (hw_ && hw_->Configure(settings)) {
            if (callback_) {
                hw_->RegisterDecodeCompleteCallback(callback_);
            }
            return true;
        }
        return SwitchToSoftware();
    }

    int32_t Decode(const webrtc::EncodedImage& input_image, int64_t render_time_ms) override {
        if (!use_software_ && hw_) {
            const int32_t rc = hw_->Decode(input_image, render_time_ms);
            if (rc != -13) {
                return rc;
            }
            if (!SwitchToSoftware()) {
                return rc;
            }
        }
        return sw_ ? sw_->Decode(input_image, render_time_ms) : WEBRTC_VIDEO_CODEC_UNINITIALIZED;
    }

    int32_t RegisterDecodeCompleteCallback(webrtc::DecodedImageCallback* callback) override {
        callback_ = callback;
        if (use_software_) {
            return sw_ ? sw_->RegisterDecodeCompleteCallback(callback) : WEBRTC_VIDEO_CODEC_OK;
        }
        return hw_ ? hw_->RegisterDecodeCompleteCallback(callback) : WEBRTC_VIDEO_CODEC_OK;
    }

    int32_t Release() override {
        int32_t rc = WEBRTC_VIDEO_CODEC_OK;
        if (hw_) rc = hw_->Release();
        if (sw_) (void)sw_->Release();
        return rc;
    }

    DecoderInfo GetDecoderInfo() const override {
        if (!use_software_ && hw_) return hw_->GetDecoderInfo();
        if (sw_) return sw_->GetDecoderInfo();
        return {};
    }

private:
    bool SwitchToSoftware() {
        if (!sw_ || !has_settings_) return false;
        if (hw_) (void)hw_->Release();
        use_software_ = true;
        if (!sw_->Configure(settings_)) return false;
        if (callback_) {
            sw_->RegisterDecodeCompleteCallback(callback_);
        }
        return true;
    }

    std::unique_ptr<webrtc::VideoDecoder> hw_;
    std::unique_ptr<webrtc::VideoDecoder> sw_;
    webrtc::DecodedImageCallback* callback_ = nullptr;
    Settings settings_;
    bool has_settings_ = false;
    bool use_software_ = false;
};

class CustomVideoDecoderFactory : public webrtc::VideoDecoderFactory {
public:
    std::vector<webrtc::SdpVideoFormat> GetSupportedFormats() const override {
        std::vector<webrtc::SdpVideoFormat> formats;
        formats.push_back(webrtc::SdpVideoFormat("VP8"));
        for (const auto& format : webrtc::SupportedVP9DecoderCodecs()) {
            formats.push_back(format);
        }
        if (BuiltinSoftwareH264DecoderAvailable()) {
            for (const auto& f : webrtc::SupportedH264DecoderCodecs()) {
                formats.push_back(f);
            }
        }
#if defined(COHAVORA_ANDROID_NATIVE_H264)
        for (auto& format : android::H264SurfaceFormats()) {
            if (!format.IsCodecInList(formats)) formats.push_back(std::move(format));
        }
        for (auto& format : android::H265DecoderFormats()) {
            if (!format.IsCodecInList(formats)) formats.push_back(std::move(format));
        }
#endif
        const auto platform_hooks = GetPlatformVideoCodecHooks();
        for (auto& format : PlatformDecoderFormats(platform_hooks)) {
            if (!format.IsCodecInList(formats)) formats.push_back(std::move(format));
        }
        formats.push_back(webrtc::SdpVideoFormat::AV1Profile0());
        formats.push_back(webrtc::SdpVideoFormat::AV1Profile1());
        if (H265SendingAvailable()) {
            webrtc::SdpVideoFormat h265("H265", webrtc::CodecParameterMap{
                {"profile-id", "1"}, {"tier-flag", "0"},
                {"level-id", "120"}, {"tx-mode", "SRST"}});
            if (!h265.IsCodecInList(formats)) {
                formats.push_back(std::move(h265));
            }
        }
        return formats;
    }

    std::unique_ptr<webrtc::VideoDecoder> Create(
        const webrtc::Environment& env,
        const webrtc::SdpVideoFormat& format) override {
        const auto observed = [](std::unique_ptr<webrtc::VideoDecoder> decoder, bool expect_hw) {
            if (decoder) {
                if (expect_hw && !telemetry::CodecTimingProbe::Global().suppressed()) {
                    telemetry::CodecTimingProbe::Global().decode.SetExpectedHardware(true);
                }
                decoder = std::make_unique<telemetry::sampled::Decoder>(
                    std::move(decoder), expect_hw);
            }
#if defined(COHAVORA_LIVE_RESOURCE_DIAGNOSTICS)
            if (decoder) decoder = std::make_unique<CountedDecoder>(std::move(decoder));
#endif
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
            return telemetry::WithReceivedDecodeDiagnostic(std::move(decoder));
#else
            return decoder;
#endif
        };
        const auto platform_hooks = GetPlatformVideoCodecHooks();
        bool platform_hw_expected = false;
        if (platform_hooks.create_decoder) {
            const auto platform_formats = PlatformDecoderFormats(platform_hooks);
            if (platform_formats.empty() || format.IsCodecInList(platform_formats)) {
                platform_hw_expected = true;
                if (auto hw = platform_hooks.create_decoder(env, format)) {
                    return observed(std::move(hw), true);
                }
            }
        }
        if (CompareCodecName(format.name.c_str(), "VP8") == 0) {
            auto sw = render::CreateRetainedVp8Decoder(env);
#if defined(COHAVORA_ANDROID_NATIVE_H264)
            if (auto hw = android::CreateAndroidHardwareDecoder(webrtc::kVideoCodecVP8, format)) {
                __android_log_print(ANDROID_LOG_INFO, "CohavoraDecoderFactory",
                    "CreateVideoDecoder codec=VP8 path=hw+sw_fallback");
                return observed(webrtc::CreateVideoDecoderSoftwareFallbackWrapper(
                    env, std::move(sw), std::move(hw)), true);
            }
            __android_log_print(ANDROID_LOG_INFO, "CohavoraDecoderFactory",
                "CreateVideoDecoder codec=VP8 path=sw_direct");
#endif
            return observed(std::move(sw), platform_hw_expected);
        }
        const auto desktop_hooks = GetDesktopCodecHooks();
        const bool desktop_hw_expected = static_cast<bool>(desktop_hooks.create_hardware_video_decoder);
        const auto wrap_hw = [&desktop_hooks, &env, &format](
                                 std::unique_ptr<webrtc::VideoDecoder> sw) -> std::unique_ptr<webrtc::VideoDecoder> {
            if (desktop_hooks.create_hardware_video_decoder) {
                if (auto hw = desktop_hooks.create_hardware_video_decoder(env, format)) {
                    if (sw) {
                        return std::make_unique<HardwareWithRescueVideoDecoder>(std::move(hw), std::move(sw));
                    }
                    return hw;
                }
            }
            return sw;
        };
        if (CompareCodecName(format.name.c_str(), "VP9") == 0) {
            const auto supported_formats = webrtc::SupportedVP9DecoderCodecs();
            if (!format.IsCodecInList(supported_formats)) return nullptr;
            auto sw = webrtc::VP9Decoder::Create();
#if defined(COHAVORA_ANDROID_NATIVE_H264)
            if (auto hw = android::CreateAndroidHardwareDecoder(webrtc::kVideoCodecVP9, format)) {
                __android_log_print(ANDROID_LOG_INFO, "CohavoraDecoderFactory",
                    "CreateVideoDecoder codec=VP9 path=hw+sw_fallback");
                return observed(webrtc::CreateVideoDecoderSoftwareFallbackWrapper(
                    env, std::move(sw), std::move(hw)), true);
            }
            __android_log_print(ANDROID_LOG_INFO, "CohavoraDecoderFactory",
                "CreateVideoDecoder codec=VP9 path=sw_direct");
#endif
            return observed(wrap_hw(std::move(sw)), desktop_hw_expected || platform_hw_expected);
        }
        if (CompareCodecName(format.name.c_str(), "H264") == 0) {
#if defined(COHAVORA_ANDROID_NATIVE_H264)
            if (format.IsCodecInList(android::H264SurfaceFormats())) {
                auto hw = android::CreateH264SurfaceDecoder();
                auto sw = BuiltinSoftwareH264DecoderAvailable()
                    ? webrtc::H264Decoder::Create()
                    : nullptr;
                if (hw && sw) {
                    __android_log_print(ANDROID_LOG_INFO, "CohavoraDecoderFactory",
                        "CreateVideoDecoder codec=H264 path=hw+sw_fallback");
                    return observed(webrtc::CreateVideoDecoderSoftwareFallbackWrapper(
                        env, std::move(sw), std::move(hw)), true);
                }
                __android_log_print(ANDROID_LOG_INFO, "CohavoraDecoderFactory",
                    "CreateVideoDecoder codec=H264 path=%s", hw ? "hw_only" : (sw ? "sw_only" : "none"));
                if (hw) return observed(std::move(hw), true);
                return observed(std::move(sw), true);
            }
#endif
            auto sw = BuiltinSoftwareH264DecoderAvailable()
                ? webrtc::H264Decoder::Create()
                : nullptr;
            return observed(wrap_hw(std::move(sw)), desktop_hw_expected || platform_hw_expected);
        }
        if (CodecNameEquals(format, "H265")) {
#if defined(COHAVORA_ANDROID_NATIVE_H264)
            if (auto android_h265 = android::CreateAndroidH265Decoder(env, format)) {
                __android_log_print(ANDROID_LOG_INFO, "CohavoraDecoderFactory",
                    "CreateVideoDecoder codec=H265 path=android_h265 impl=%s",
                    android_h265->GetDecoderInfo().implementation_name.c_str());
                return observed(std::move(android_h265), true);
            }
            __android_log_print(ANDROID_LOG_INFO, "CohavoraDecoderFactory",
                "CreateVideoDecoder codec=H265 path=none");
#endif
            auto sw = desktop_hooks.create_h265_video_decoder
                ? desktop_hooks.create_h265_video_decoder(env, format)
                : nullptr;
            return observed(wrap_hw(std::move(sw)), desktop_hw_expected || platform_hw_expected);
        }
        if (CompareCodecName(format.name.c_str(), "AV1") == 0) {
            const std::vector<webrtc::SdpVideoFormat> supported{
                webrtc::SdpVideoFormat::AV1Profile0(),
                webrtc::SdpVideoFormat::AV1Profile1()};
            if (!format.IsCodecInList(supported)) return nullptr;
            auto sw = webrtc::CreateDav1dDecoder(env);
#if defined(COHAVORA_ANDROID_NATIVE_H264)
            if (auto hw = android::CreateAndroidHardwareDecoder(webrtc::kVideoCodecAV1, format)) {
                __android_log_print(ANDROID_LOG_INFO, "CohavoraDecoderFactory",
                    "CreateVideoDecoder codec=AV1 path=hw+sw_fallback");
                return observed(webrtc::CreateVideoDecoderSoftwareFallbackWrapper(
                    env, std::move(sw), std::move(hw)), true);
            }
            __android_log_print(ANDROID_LOG_INFO, "CohavoraDecoderFactory",
                "CreateVideoDecoder codec=AV1 path=sw_direct");
#endif
            return observed(wrap_hw(std::move(sw)), desktop_hw_expected || platform_hw_expected);
        }
        return nullptr;
    }
};

} // namespace

static std::mutex& CodecHooksMutex() {
    static auto* const mutex = new std::mutex();
    return *mutex;
}

static DesktopCodecHooks& StoredCodecHooks() {
    static auto* const hooks = new DesktopCodecHooks();
    return *hooks;
}

void RegisterDesktopCodecHooks(DesktopCodecHooks hooks) {
    std::lock_guard<std::mutex> lock(CodecHooksMutex());
    auto& stored = StoredCodecHooks();
    if (hooks.create_d3d11_amf_video_encoder) {
        stored.create_d3d11_amf_video_encoder =
            std::move(hooks.create_d3d11_amf_video_encoder);
    }
    if (hooks.create_d3d11_amf_hardware_encoder) {
        stored.create_d3d11_amf_hardware_encoder =
            std::move(hooks.create_d3d11_amf_hardware_encoder);
    }
    if (hooks.make_d3d11_amf_preflight_factory) {
        stored.make_d3d11_amf_preflight_factory =
            std::move(hooks.make_d3d11_amf_preflight_factory);
    }
    if (hooks.is_h265_decoder_available) {
        stored.is_h265_decoder_available =
            std::move(hooks.is_h265_decoder_available);
    }
    if (hooks.create_h265_video_decoder) {
        stored.create_h265_video_decoder =
            std::move(hooks.create_h265_video_decoder);
    }
    if (hooks.create_hardware_video_decoder) {
        stored.create_hardware_video_decoder =
            std::move(hooks.create_hardware_video_decoder);
    }
}

DesktopCodecHooks GetDesktopCodecHooks() {
    std::lock_guard<std::mutex> lock(CodecHooksMutex());
    return StoredCodecHooks();
}

DesktopH265DecodeCapability QueryDesktopH265DecodeCapability() {
    const auto hooks = GetDesktopCodecHooks();
    if (!hooks.is_h265_decoder_available || !hooks.create_h265_video_decoder) {
        return DesktopH265DecodeCapability::ProviderNotRegistered;
    }
    return hooks.is_h265_decoder_available() ? DesktopH265DecodeCapability::Available
                                            : DesktopH265DecodeCapability::DecoderUnavailable;
}

static std::mutex& PlatformAudioHooksMutex() {
    static auto* const mutex = new std::mutex();
    return *mutex;
}

static PlatformAudioDeviceHooks& StoredPlatformAudioHooks() {
    static auto* const hooks = new PlatformAudioDeviceHooks();
    return *hooks;
}

static std::mutex& PlatformVideoHooksMutex() {
    static auto* const mutex = new std::mutex();
    return *mutex;
}

static PlatformVideoCodecHooks& StoredPlatformVideoHooks() {
    static auto* const hooks = new PlatformVideoCodecHooks();
    return *hooks;
}

void RegisterPlatformAudioDeviceHooks(PlatformAudioDeviceHooks hooks) {
    std::lock_guard<std::mutex> lock(PlatformAudioHooksMutex());
    StoredPlatformAudioHooks() = std::move(hooks);
}

PlatformAudioDeviceHooks GetPlatformAudioDeviceHooks() {
    std::lock_guard<std::mutex> lock(PlatformAudioHooksMutex());
    return StoredPlatformAudioHooks();
}

void RegisterPlatformVideoCodecHooks(PlatformVideoCodecHooks hooks) {
    std::lock_guard<std::mutex> lock(PlatformVideoHooksMutex());
    StoredPlatformVideoHooks() = std::move(hooks);
    platform_codec_hardware_retirement_failed.store(false, std::memory_order_release);
}

PlatformVideoCodecHooks GetPlatformVideoCodecHooks() {
    std::lock_guard<std::mutex> lock(PlatformVideoHooksMutex());
    return StoredPlatformVideoHooks();
}

bool IsPlatformVideoEncoderBackendRegistered(const std::string& backend_name) {
    if (backend_name.empty()) return false;
    const auto hooks = GetPlatformVideoCodecHooks();
    return !hooks.backend_name.empty() &&
        CompareCodecName(hooks.backend_name.c_str(), backend_name.c_str()) == 0 &&
        (static_cast<bool>(hooks.create_encoder) ||
         static_cast<bool>(hooks.supported_encoder_formats) ||
         static_cast<bool>(hooks.query_encoder_capability));
}

namespace detail {

int32_t PlayoutAudioTransportWrapper::RecordedDataIsAvailable(
    const void* audioSamples,
    size_t nSamples,
    size_t nBytesPerSample,
    size_t nChannels,
    uint32_t samplesPerSec,
    uint32_t totalDelayMS,
    int32_t clockDrift,
    uint32_t currentMicLevel,
    bool keyPressed,
    uint32_t& newMicLevel) {
    if (inner_) {
        return inner_->RecordedDataIsAvailable(audioSamples, nSamples, nBytesPerSample,
                                               nChannels, samplesPerSec, totalDelayMS,
                                               clockDrift, currentMicLevel, keyPressed, newMicLevel);
    }
    return 0;
}

int32_t PlayoutAudioTransportWrapper::NeedMorePlayData(
    size_t nSamples,
    size_t nBytesPerSample,
    size_t nChannels,
    uint32_t samplesPerSec,
    void* audioSamples,
    size_t& nSamplesOut,
    int64_t* elapsed_time_ms,
    int64_t* ntp_time_ms) {
    if (!inner_) {
        nSamplesOut = 0;
        return -1;
    }
    int32_t res = inner_->NeedMorePlayData(nSamples, nBytesPerSample, nChannels,
                                            samplesPerSec, audioSamples, nSamplesOut,
                                            elapsed_time_ms, ntp_time_ms);
    // ADM's legacy names are misleading: nBytesPerSample is bytes per
    // interleaved frame, and nSamplesOut counts all channels' PCM samples.
    if (res == 0 && audioSamples && nSamplesOut > 0 && nChannels > 0 &&
        nBytesPerSample == sizeof(int16_t) * nChannels) {
        const size_t output_frames = std::min(nSamplesOut / nChannels, nSamples);
        const size_t output_samples = output_frames * nChannels;
        warmup_.Process(static_cast<int16_t*>(audioSamples), output_samples,
                        nChannels, samplesPerSec);

        // Feed downstream speaker playout audio as the reverse reference signal into APM (AEC echo cancellation)
        auto apm = WebRTCManager::Instance().apm_processor();
        if (apm) {
            const int16_t* pcm = static_cast<const int16_t*>(audioSamples);
            std::vector<int16_t> render_pcm(pcm, pcm + output_samples);
            AudioFrame render_frame(std::move(render_pcm),
                                    static_cast<int>(samplesPerSec),
                                    static_cast<int>(nChannels),
                                    static_cast<int>(output_frames));
            apm->ProcessRenderFrame(render_frame);
        }
    }
    return res;
}

void PlayoutAudioTransportWrapper::PullRenderData(
    int bits_per_sample,
    int sample_rate,
    size_t number_of_channels,
    size_t number_of_frames,
    void* audio_data,
    int64_t* elapsed_time_ms,
    int64_t* ntp_time_ms) {
    if (inner_) {
        inner_->PullRenderData(bits_per_sample, sample_rate, number_of_channels,
                               number_of_frames, audio_data, elapsed_time_ms, ntp_time_ms);
        if (bits_per_sample == 16 && audio_data) {
            const size_t total_samples = number_of_frames * number_of_channels;
            warmup_.Process(static_cast<int16_t*>(audio_data),
                            total_samples,
                            number_of_channels,
                            static_cast<uint32_t>(sample_rate));

            auto apm = WebRTCManager::Instance().apm_processor();
            if (apm) {
                const int16_t* pcm = static_cast<const int16_t*>(audio_data);
                std::vector<int16_t> render_pcm(pcm, pcm + total_samples);
                AudioFrame render_frame(std::move(render_pcm),
                                        sample_rate,
                                        static_cast<int>(number_of_channels),
                                        static_cast<int>(number_of_frames));
                apm->ProcessRenderFrame(render_frame);
            }
        }
    }
}

} // namespace detail

namespace {

class PlayoutOnlyAudioDeviceModule : public webrtc::AudioDeviceModule {
public:
    explicit PlayoutOnlyAudioDeviceModule(webrtc::scoped_refptr<webrtc::AudioDeviceModule> inner)
        : inner_(inner) {}

    ~PlayoutOnlyAudioDeviceModule() override = default;

    int32_t ActiveAudioLayer(AudioLayer* audioLayer) const override {
        return inner_ ? inner_->ActiveAudioLayer(audioLayer) : -1;
    }

    int32_t RegisterAudioCallback(webrtc::AudioTransport* audioCallback) override {
        if (!inner_) return -1;
        if (audioCallback) {
            auto wrapper = std::make_unique<detail::PlayoutAudioTransportWrapper>(audioCallback);
            const int32_t result = inner_->RegisterAudioCallback(wrapper.get());
            if (result == 0) {
                transport_wrapper_ = std::move(wrapper);
            }
            audio_session_gate_.SetHasAudioCallback(result == 0);
            return result;
        }

        // The native render thread retains this raw pointer. Unregister it
        // before releasing the wrapper, otherwise teardown can race a callback.
        const int32_t result = inner_->RegisterAudioCallback(nullptr);
        if (result == 0) {
            transport_wrapper_.reset();
            audio_session_gate_.SetHasAudioCallback(false);
        }
        return result;
    }

    int32_t Init() override {
        return inner_ ? inner_->Init() : 0;
    }

    int32_t Terminate() override {
#if !defined(_WIN32)
        // VoiceEngine terminates whenever the last PeerConnection goes away,
        // but this ADM belongs to the process-wide factory. The packaged Pulse
        // backend cannot restart its threads after Terminate/Init (quit_ stays
        // set). VoiceEngine already stops both streams and unregisters its
        // transport before this call; retain the idle native device until the
        // manager releases the factory and performs the final shutdown.
        return 0;
#else
        return inner_ ? inner_->Terminate() : 0;
#endif
    }

    int32_t ShutdownNative() {
        return inner_ ? inner_->Terminate() : 0;
    }

    bool Initialized() const override {
        return inner_ ? inner_->Initialized() : true;
    }

    // Keep native playout and the render-reference callback on both platforms.
    int16_t PlayoutDevices() override {
        return inner_ ? inner_->PlayoutDevices() : 0;
    }

    int32_t PlayoutDeviceName(uint16_t index, char name[webrtc::kAdmMaxDeviceNameSize], char guid[webrtc::kAdmMaxGuidSize]) override {
        return inner_ ? inner_->PlayoutDeviceName(index, name, guid) : -1;
    }

    int32_t SetPlayoutDevice(uint16_t index) override {
        if (transport_wrapper_) transport_wrapper_->ResetWarmup();
        return inner_ ? inner_->SetPlayoutDevice(index) : 0;
    }

    int32_t SetPlayoutDevice(WindowsDeviceType device) override {
        if (transport_wrapper_) transport_wrapper_->ResetWarmup();
        return inner_ ? inner_->SetPlayoutDevice(device) : 0;
    }

    int32_t PlayoutIsAvailable(bool* available) override {
        return inner_ ? inner_->PlayoutIsAvailable(available) : 0;
    }

    int32_t InitPlayout() override {
        return inner_ ? inner_->InitPlayout() : 0;
    }

    bool PlayoutIsInitialized() const override {
        return inner_ ? inner_->PlayoutIsInitialized() : false;
    }

    bool HasAudioCallback() const {
        return transport_wrapper_ != nullptr;
    }

    void ConfigureAudioSessionGate(bool os_managed, bool initial_active) {
        os_managed_ = os_managed;
        audio_session_gate_.Reset(initial_active);
    }

    bool IsHostAudioSessionActive() const noexcept {
        return audio_session_gate_.IsActive();
    }

    bool SetHostAudioSessionActive(bool active) {
        if (!inner_) return true;
        if (!os_managed_) {
            audio_session_gate_.Reset(active);
            return true;
        }
        if (active && transport_wrapper_) {
            transport_wrapper_->ResetWarmup();
        }
#if defined(_WIN32)
        constexpr bool kAllowRecording = false;
#else
        const bool kAllowRecording = recording_gate_.IsPermitted();
#endif
        return audio_session_gate_.SetActive(*inner_, active, kAllowRecording);
    }

    int32_t StartPlayout() override {
        // Windows ADM can copy an unfilled render buffer when no callback is
        // registered. Never start its native render thread in that state.
        if (!inner_ || !HasAudioCallback()) return -1;
        transport_wrapper_->ResetWarmup();
        return os_managed_ ? audio_session_gate_.StartPlayout(*inner_) : inner_->StartPlayout();
    }

    int32_t StopPlayout() override {
        if (!inner_) return 0;
        return os_managed_ ? audio_session_gate_.StopPlayout(*inner_) : inner_->StopPlayout();
    }

    bool Playing() const override {
        return inner_ ? inner_->Playing() : false;
    }

    int32_t InitSpeaker() override {
        return inner_ ? inner_->InitSpeaker() : 0;
    }

    bool SpeakerIsInitialized() const override {
        return inner_ ? inner_->SpeakerIsInitialized() : false;
    }

    int32_t SpeakerVolumeIsAvailable(bool* available) override {
        return inner_ ? inner_->SpeakerVolumeIsAvailable(available) : 0;
    }

    int32_t SetSpeakerVolume(uint32_t volume) override {
        return inner_ ? inner_->SetSpeakerVolume(volume) : 0;
    }

    int32_t SpeakerVolume(uint32_t* volume) const override {
        return inner_ ? inner_->SpeakerVolume(volume) : 0;
    }

    int32_t MaxSpeakerVolume(uint32_t* maxVolume) const override {
        return inner_ ? inner_->MaxSpeakerVolume(maxVolume) : 0;
    }

    int32_t MinSpeakerVolume(uint32_t* minVolume) const override {
        return inner_ ? inner_->MinSpeakerVolume(minVolume) : 0;
    }

    int32_t SpeakerMuteIsAvailable(bool* available) override {
        return inner_ ? inner_->SpeakerMuteIsAvailable(available) : 0;
    }

    int32_t SetSpeakerMute(bool enable) override {
        return inner_ ? inner_->SetSpeakerMute(enable) : 0;
    }

    int32_t SpeakerMute(bool* enabled) const override {
        return inner_ ? inner_->SpeakerMute(enabled) : 0;
    }

    int32_t StereoPlayoutIsAvailable(bool* available) const override {
        return inner_ ? inner_->StereoPlayoutIsAvailable(available) : 0;
    }

    int32_t SetStereoPlayout(bool enable) override {
        return inner_ ? inner_->SetStereoPlayout(enable) : 0;
    }

    int32_t StereoPlayout(bool* enabled) const override {
        return inner_ ? inner_->StereoPlayout(enabled) : 0;
    }

    int32_t PlayoutDelay(uint16_t* delayMS) const override {
        return inner_ ? inner_->PlayoutDelay(delayMS) : 0;
    }

    std::optional<Stats> GetStats() const override {
        return inner_ ? inner_->GetStats() : std::nullopt;
    }

    // Windows uses the application's WASAPI capture. Linux uses the native
    // PulseAudio/ALSA ADM for microphone capture and audio-track sending.
#if defined(_WIN32)
    int16_t RecordingDevices() override { return 0; }
    int32_t RecordingDeviceName(uint16_t, char[webrtc::kAdmMaxDeviceNameSize], char[webrtc::kAdmMaxGuidSize]) override { return -1; }
    int32_t SetRecordingDevice(uint16_t) override { return 0; }
    int32_t SetRecordingDevice(WindowsDeviceType) override { return 0; }
    int32_t RecordingIsAvailable(bool* available) override { if (available) *available = false; return 0; }
    int32_t InitRecording() override { return 0; }
    bool RecordingIsInitialized() const override { return false; }
    int32_t StartRecording() override { return 0; }
    int32_t StopRecording() override { return 0; }
    bool Recording() const override { return false; }
    int32_t InitMicrophone() override { return 0; }
    bool MicrophoneIsInitialized() const override { return false; }
    int32_t MicrophoneVolumeIsAvailable(bool* available) override { if (available) *available = false; return 0; }
    int32_t SetMicrophoneVolume(uint32_t) override { return 0; }
    int32_t MicrophoneVolume(uint32_t*) const override { return 0; }
    int32_t MaxMicrophoneVolume(uint32_t*) const override { return 0; }
    int32_t MinMicrophoneVolume(uint32_t*) const override { return 0; }
    int32_t MicrophoneMuteIsAvailable(bool* available) override { if (available) *available = false; return 0; }
    int32_t SetMicrophoneMute(bool) override { return 0; }
    int32_t MicrophoneMute(bool*) const override { return 0; }
    int32_t StereoRecordingIsAvailable(bool* available) const override { if (available) *available = false; return 0; }
    int32_t SetStereoRecording(bool) override { return 0; }
    int32_t StereoRecording(bool* enabled) const override { if (enabled) *enabled = false; return 0; }
#else
    int16_t RecordingDevices() override { return inner_ ? inner_->RecordingDevices() : 0; }
    int32_t RecordingDeviceName(uint16_t index,
                                char name[webrtc::kAdmMaxDeviceNameSize],
                                char guid[webrtc::kAdmMaxGuidSize]) override {
        return inner_ ? inner_->RecordingDeviceName(index, name, guid) : -1;
    }
    int32_t SetRecordingDevice(uint16_t index) override {
        return inner_ ? inner_->SetRecordingDevice(index) : -1;
    }
    int32_t SetRecordingDevice(WindowsDeviceType device) override {
        return inner_ ? inner_->SetRecordingDevice(device) : -1;
    }
    int32_t RecordingIsAvailable(bool* available) override {
        return inner_ ? inner_->RecordingIsAvailable(available) : -1;
    }
    int32_t InitRecording() override {
        return inner_ ? recording_gate_.InitRecording(*inner_) : -1;
    }
    bool RecordingIsInitialized() const override {
        return inner_ && inner_->RecordingIsInitialized();
    }
    int32_t StartRecording() override {
        if (!inner_) return -1;
        if (os_managed_ && !audio_session_gate_.IsActive()) {
            return recording_gate_.IsPermitted() ? audio_session_gate_.StartRecording(*inner_) : 0;
        }
        return recording_gate_.StartRecording(*inner_);
    }
    int32_t StopRecording() override {
        if (os_managed_) audio_session_gate_.SetRecordingDesired(false);
        return inner_ ? inner_->StopRecording() : -1;
    }
    bool Recording() const override { return inner_ && inner_->Recording(); }
    bool StartNativeRecording() {
        if (!inner_) return false;
        if (os_managed_ && !audio_session_gate_.IsActive()) {
            recording_gate_.Permit();
            return audio_session_gate_.StartRecording(*inner_) == 0;
        }
        const bool ok = recording_gate_.StartExplicitly(*inner_);
        if (os_managed_ && ok) audio_session_gate_.SetRecordingDesired(true);
        return ok;
    }
    bool StopNativeRecording() {
        if (os_managed_) audio_session_gate_.SetRecordingDesired(false);
        return !inner_ || recording_gate_.StopExplicitly(*inner_);
    }
    void RevokeNativeRecording() {
        if (os_managed_) audio_session_gate_.SetRecordingDesired(false);
        recording_gate_.Revoke();
    }
    int32_t InitMicrophone() override { return inner_ ? inner_->InitMicrophone() : -1; }
    bool MicrophoneIsInitialized() const override {
        return inner_ && inner_->MicrophoneIsInitialized();
    }
    int32_t MicrophoneVolumeIsAvailable(bool* available) override {
        return inner_ ? inner_->MicrophoneVolumeIsAvailable(available) : -1;
    }
    int32_t SetMicrophoneVolume(uint32_t volume) override {
        return inner_ ? inner_->SetMicrophoneVolume(volume) : -1;
    }
    int32_t MicrophoneVolume(uint32_t* volume) const override {
        return inner_ ? inner_->MicrophoneVolume(volume) : -1;
    }
    int32_t MaxMicrophoneVolume(uint32_t* max_volume) const override {
        return inner_ ? inner_->MaxMicrophoneVolume(max_volume) : -1;
    }
    int32_t MinMicrophoneVolume(uint32_t* min_volume) const override {
        return inner_ ? inner_->MinMicrophoneVolume(min_volume) : -1;
    }
    int32_t MicrophoneMuteIsAvailable(bool* available) override {
        return inner_ ? inner_->MicrophoneMuteIsAvailable(available) : -1;
    }
    int32_t SetMicrophoneMute(bool muted) override {
        return inner_ ? inner_->SetMicrophoneMute(muted) : -1;
    }
    int32_t MicrophoneMute(bool* muted) const override {
        return inner_ ? inner_->MicrophoneMute(muted) : -1;
    }
    int32_t StereoRecordingIsAvailable(bool* available) const override {
        return inner_ ? inner_->StereoRecordingIsAvailable(available) : -1;
    }
    int32_t SetStereoRecording(bool enabled) override {
        return inner_ ? inner_->SetStereoRecording(enabled) : -1;
    }
    int32_t StereoRecording(bool* enabled) const override {
        return inner_ ? inner_->StereoRecording(enabled) : -1;
    }
#endif

    bool BuiltInAECIsAvailable() const override { return false; }
    bool BuiltInAGCIsAvailable() const override { return false; }
    bool BuiltInNSIsAvailable() const override { return false; }
    int32_t EnableBuiltInAEC(bool) override { return 0; }
    int32_t EnableBuiltInAGC(bool) override { return 0; }
    int32_t EnableBuiltInNS(bool) override { return 0; }

private:
    webrtc::scoped_refptr<webrtc::AudioDeviceModule> inner_;
    std::unique_ptr<detail::PlayoutAudioTransportWrapper> transport_wrapper_;
    bool os_managed_ = false;
    detail::HostAudioSessionGate audio_session_gate_;
#if !defined(_WIN32)
    detail::NativeRecordingGate recording_gate_;
#endif
};

struct EnumeratedAudioDevice {
    uint16_t index = 0;
    AudioDeviceInfo info;
};

#if !defined(_WIN32)
std::string EncodeAdmDeviceName(const std::string& name) {
    constexpr char kHex[] = "0123456789abcdef";
    std::string encoded;
    encoded.reserve(name.size() * 2);
    for (unsigned char byte : name) {
        encoded.push_back(kHex[byte >> 4]);
        encoded.push_back(kHex[byte & 0x0f]);
    }
    return encoded;
}
#endif

std::vector<EnumeratedAudioDevice> EnumerateAudioDevices(
        webrtc::AudioDeviceModule& device, bool recording) {
    std::vector<EnumeratedAudioDevice> result;
    const int16_t count = recording ? device.RecordingDevices() : device.PlayoutDevices();
    for (int16_t index = 0; index < count; ++index) {
        char name[webrtc::kAdmMaxDeviceNameSize] = {};
        char guid[webrtc::kAdmMaxGuidSize] = {};
        const auto status = recording
            ? device.RecordingDeviceName(static_cast<uint16_t>(index), name, guid)
            : device.PlayoutDeviceName(static_cast<uint16_t>(index), name, guid);
        if (status != 0 || !name[0]) continue;
        AudioDeviceInfo info;
        info.name = name;
#if defined(_WIN32)
        info.id = guid;
#else
        // Linux PulseAudio and ALSA return empty GUIDs. Encode raw ADM name
        // bytes as ASCII so Qt's UTF-8 conversion cannot change the ID.
        if (index != 0) {
            info.id = "adm-index:" + std::to_string(index) + ":" +
                EncodeAdmDeviceName(info.name);
        }
#endif
        result.push_back({static_cast<uint16_t>(index), std::move(info)});
    }
    return result;
}

#if !defined(_WIN32)
std::optional<uint16_t> FindAudioDeviceIndex(
        webrtc::AudioDeviceModule& device, bool recording,
        const std::string& device_id) {
    for (const auto& entry : EnumerateAudioDevices(device, recording)) {
        if (entry.info.id == device_id) return entry.index;
    }
    return std::nullopt;
}

std::optional<std::string> AudioDeviceIdentityAtIndex(
        webrtc::AudioDeviceModule& device, bool recording, uint16_t index) {
    for (const auto& entry : EnumerateAudioDevices(device, recording)) {
        if (entry.index == index) {
            // The public default ID is empty; rollback still needs its name.
            return "adm-index:" + std::to_string(index) + ":" +
                EncodeAdmDeviceName(entry.info.name);
        }
    }
    return std::nullopt;
}
#endif

} // namespace

void SetVideoEncoderPreference(const std::string& preference) {
    const auto selected = ParseEncoderPreference(preference);
    const auto previous = video_encoder_preference.exchange(selected, std::memory_order_relaxed);
    if (previous != selected) {
        RTC_LOG(LS_INFO) << "Product video encoder preference=" << PreferenceName(selected)
            << " appliesTo=new_encoders";
    }
}

std::string GetVideoEncoderPreference() {
    return PreferenceName(video_encoder_preference.load(std::memory_order_relaxed));
}

VideoEncoderCapabilities GetVideoEncoderCapabilities() {
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    auto& cache = LinuxEncoderCapabilitiesCache();
    if (detail::LinuxHardwareEncoderRetirementFailed())
        cache.Seal(CompiledLinuxEncoderCapabilities(LinuxEncoderCapabilityReason::RetirementFailed));
    return cache.Read();
#else
    VideoEncoderCapabilities result;
    const auto flags = video_encoder_capability_flags.load(std::memory_order_acquire);
    result.ready = (flags & kCapabilitiesReady) != 0;
#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
    // Match the factory's fail-closed rule after unresolved SDK cleanup.
    // This only reads coordinator state; it never waits for probe completion.
    if (HardwareRetirementFailed()) return result;
#endif
    if (result.ready) {
        result.amf = {(flags & kAmfH264) != 0, (flags & kAmfH265) != 0};
        result.nvenc = {(flags & kNvencH264) != 0, (flags & kNvencH265) != 0};
        result.qsv = {(flags & kQsvH264) != 0, (flags & kQsvH265) != 0};
    }
    const auto platform_hooks = GetPlatformVideoCodecHooks();
    const bool is_videotoolbox =
        CompareCodecName(platform_hooks.backend_name.c_str(), "videotoolbox") == 0;
    const bool is_ohos_avcodec =
        CompareCodecName(platform_hooks.backend_name.c_str(), "ohos_avcodec") == 0;
    if (is_videotoolbox || is_ohos_avcodec) {
        result.ready = true;
        if (!platform_codec_hardware_retirement_failed.load(std::memory_order_acquire) &&
            platform_hooks.query_encoder_capability) {
            const auto platform_cap = platform_hooks.query_encoder_capability();
            if (is_videotoolbox) {
                result.videotoolbox = platform_cap;
            } else {
                result.ohos_avcodec = platform_cap;
            }
        }
    }
    return result;
#endif
}

#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
void InvalidateVideoEncoderCapabilities(LinuxEncoderCapabilityReason reason) {
    auto& cache = LinuxEncoderCapabilitiesCache();
    if (detail::LinuxHardwareEncoderRetirementFailed())
        cache.Seal(CompiledLinuxEncoderCapabilities(LinuxEncoderCapabilityReason::RetirementFailed));
    else
        cache.Invalidate(CompiledLinuxEncoderCapabilities(reason));
}
#else
void InvalidateVideoEncoderCapabilities() {
    std::lock_guard<std::mutex> commit_lock(video_encoder_capability_commit_mutex);
#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
    if (HardwareRetirementFailed()) {
        video_encoder_capability_flags.store(kCapabilitiesReady, std::memory_order_release);
        video_encoder_capability_probed_generation.store(
            video_encoder_capability_generation.load(std::memory_order_acquire),
            std::memory_order_release);
        return;
    }
#endif
    if (platform_codec_hardware_retirement_failed.load(std::memory_order_acquire)) {
        video_encoder_capability_flags.store(kCapabilitiesReady, std::memory_order_release);
        video_encoder_capability_probed_generation.store(
            video_encoder_capability_generation.load(std::memory_order_acquire),
            std::memory_order_release);
        return;
    }
    video_encoder_capability_generation.fetch_add(1, std::memory_order_acq_rel);
    video_encoder_capability_flags.store(0, std::memory_order_release);
}
#endif

void ProbeVideoEncoderCapabilities() {
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    auto& cache = LinuxEncoderCapabilitiesCache();
    if (detail::LinuxHardwareEncoderRetirementFailed()) {
        cache.Seal(CompiledLinuxEncoderCapabilities(LinuxEncoderCapabilityReason::RetirementFailed));
        return;
    }
    const auto ticket = cache.Begin();
    if (!ticket) return;
    const auto pinned = cache.Read();
    if (pinned.generation != ticket->generation || ticket->cancelled->load(std::memory_order_acquire)) return;
    auto completed = CompiledLinuxEncoderCapabilities(LinuxEncoderCapabilityReason::UnknownUnavailable);
    try {
        (void)CachedSoftwareFormats();
        const auto probed = detail::ProbeLinuxHardwareVideoEncoderCapabilities(pinned, ticket->cancelled);
        completed.nvenc = probed.nvenc;
        completed.qsv = probed.qsv;
        completed.vaapi = probed.vaapi;
    } catch (...) {}
    if (detail::LinuxHardwareEncoderRetirementFailed())
        cache.Seal(CompiledLinuxEncoderCapabilities(LinuxEncoderCapabilityReason::RetirementFailed));
    else
        cache.Commit(*ticket, std::move(completed));
#else
    std::lock_guard<std::mutex> lock(video_encoder_capability_probe_mutex);
    const uint64_t target_gen =
        video_encoder_capability_generation.load(std::memory_order_acquire);
    if (video_encoder_capability_probed_generation.load(std::memory_order_acquire) == target_gen) {
        return;
    }
    unsigned flags = kCapabilitiesReady;
#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
    try {
        // Settings also reads these capability caches. Initialize both here
        // so rebuilding the codec choices never starts discovery on the UI.
        (void)CachedBackendFormats();
        (void)CachedSoftwareFormats();
        const webrtc::SdpVideoFormat h264("H264", {
            {"level-asymmetry-allowed", "1"},
            {"packetization-mode", "1"},
            {"profile-level-id", "42001f"}});
        const webrtc::SdpVideoFormat h265("H265", {
            {"profile-id", "1"}, {"tier-flag", "0"},
            {"level-id", "93"}, {"tx-mode", "SRST"}});
        const bool h265_sending = H265SendingAvailable();
        const auto probe = [&](auto probe_backend, unsigned h264_flag, unsigned h265_flag) {
            // Probe APIs initialize only the named vendor, without software or
            // another vendor as fallback. Coordinator calls are serialized.
            if (HardwareRetirementFailed()) return;
            if (probe_backend(h264, nullptr) == webrtc::external_encoder::Status::kOk) {
                flags |= h264_flag;
            }
            if (h265_sending && !HardwareRetirementFailed() &&
                probe_backend(h265, nullptr) == webrtc::external_encoder::Status::kOk) {
                flags |= h265_flag;
            }
        };
        probe(webrtc::ProbeAmfVideoEncoderAvailability, kAmfH264, kAmfH265);
        probe(webrtc::ProbeNvencVideoEncoderAvailability, kNvencH264, kNvencH265);
        probe(webrtc::ProbeQsvVideoEncoderAvailability, kQsvH264, kQsvH265);
        if (HardwareRetirementFailed()) flags = kCapabilitiesReady;
    } catch (...) {
        // Complete pending UI requests even if discovery could not finish.
        flags = kCapabilitiesReady;
    }
#elif defined(COHAVORA_HAS_X265_ENCODER)
    // Software discovery must not set any vendor hardware capability bits.
    (void)CachedSoftwareFormats();
#endif
    std::lock_guard<std::mutex> commit_lock(video_encoder_capability_commit_mutex);
    bool retired = platform_codec_hardware_retirement_failed.load(std::memory_order_acquire);
#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
    retired = retired || HardwareRetirementFailed();
#endif
    if (retired) {
        video_encoder_capability_flags.store(kCapabilitiesReady, std::memory_order_release);
        video_encoder_capability_probed_generation.store(
            video_encoder_capability_generation.load(std::memory_order_acquire),
            std::memory_order_release);
    } else if (video_encoder_capability_generation.load(std::memory_order_acquire) == target_gen) {
        // Publish a complete snapshot only if still on the probed generation.
        // UI readers keep seeing ready=false until then.
        video_encoder_capability_flags.store(flags, std::memory_order_release);
        video_encoder_capability_probed_generation.store(target_gen, std::memory_order_release);
    }
#endif
}

namespace {

using PreflightStatus = VideoEncoderPreflightStatus;

bool PreflightCancelled(const std::shared_ptr<std::atomic<bool>>& cancelled) {
    return cancelled && cancelled->load(std::memory_order_acquire);
}

std::optional<std::size_t> InvalidPreflightLayer(
        const VideoEncoderPreflightRequest& request) {
    if (request.layers.empty() || request.layers.size() > webrtc::kMaxSimulcastStreams) {
        return 0;
    }
    for (std::size_t index = 0; index < request.layers.size(); ++index) {
        const auto& layer = request.layers[index];
        if (layer.width <= 0 || layer.height <= 0 || layer.width % 2 || layer.height % 2 ||
            layer.width > std::numeric_limits<std::uint16_t>::max() ||
            layer.height > std::numeric_limits<std::uint16_t>::max() ||
            std::int64_t(layer.width) * layer.height > std::numeric_limits<int>::max() ||
            layer.max_fps <= 0 || layer.max_bitrate_bps <= 0) {
            return index;
        }
    }
    return std::nullopt;
}

bool IsPreflightH264Format(const webrtc::SdpVideoFormat& format) {
#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
    if (IsAmfH264Level5Format(format)) return true;
#endif
    if (!CodecNameEquals(format, "H264")) return false;
    const auto mode = format.parameters.find("packetization-mode");
    const auto profile = webrtc::ParseSdpForH264ProfileLevelId(format.parameters);
    return mode != format.parameters.end() && mode->second == "1" && profile &&
        profile->profile == webrtc::H264Profile::kProfileBaseline &&
        profile->level != webrtc::H264Level::kLevel1_b;
}

struct PreflightEncoderProgress {
    // A request has at most three layers and int-valued positive bitrate caps.
    // Their rounded-up kbps values fit 22 bits. Keep the complete codec status,
    // actual tested bitrate, layer and phase in one coherent timeout snapshot.
    static constexpr std::uint64_t kBitrateMask = (std::uint64_t{1} << 22) - 1;
    std::atomic<std::uint64_t> snapshot{0};

    void Publish(std::size_t layer, int status, VideoEncoderPreflightPhase phase,
                 std::uint32_t bitrate_bps) noexcept {
        snapshot.store(static_cast<std::uint32_t>(status) |
            (std::uint64_t(bitrate_bps / 1000) << 32) |
            (std::uint64_t(layer) << 54) |
            (std::uint64_t(phase == VideoEncoderPreflightPhase::Ceiling) << 56),
            std::memory_order_release);
    }

    void ApplyTo(VideoEncoderPreflightResult& result) const noexcept {
        const auto value = snapshot.load(std::memory_order_acquire);
        result.codec_status = static_cast<std::int32_t>(static_cast<std::uint32_t>(value));
        result.tested_bitrate_bps =
            static_cast<std::uint32_t>((value >> 32) & kBitrateMask) * 1000;
        result.failed_layer = static_cast<std::size_t>((value >> 54) & 3);
        result.phase = (value >> 56) & 1 ? VideoEncoderPreflightPhase::Ceiling
                                        : VideoEncoderPreflightPhase::Startup;
    }
};

// Constructed empty on the caller, then only accessed by the worker. In
// particular, a blocked InitEncode/Release retains all of its sibling sessions
// here until that same owner can finish retirement and destroy the group.
class PreflightEncoderGroup final {
public:
    explicit PreflightEncoderGroup(
            std::shared_ptr<PreflightEncoderProgress> progress = {})
        : progress_(std::move(progress)) {}
    ~PreflightEncoderGroup() { Retire(); }

    VideoEncoderPreflightResult Check(
            const VideoEncoderPreflightRequest& request,
            const webrtc::SdpVideoFormat& format,
            const std::string& backend,
            const detail::VideoEncoderPreflightFactory& factory,
            const std::shared_ptr<std::atomic<bool>>& cancelled) {
        Retire();
        if (result_.status == PreflightStatus::RetirementFailed) return result_;
        result_ = {};
        result_.backend = backend;
        if (PreflightCancelled(cancelled)) {
            result_.status = PreflightStatus::Cancelled;
            return result_;
        }
        if (const auto invalid = InvalidPreflightLayer(request)) {
            result_.status = PreflightStatus::InvalidParameters;
            result_.failed_layer = *invalid;
            return result_;
        }
        if (!IsPreflightH264Format(format)) {
            result_.status = PreflightStatus::UnsupportedFormat;
            return result_;
        }
        if (!factory) return result_;

        try {
            encoders_.reserve(request.layers.size());
            result_.status = PreflightStatus::Ready;
            for (const auto phase : {VideoEncoderPreflightPhase::Startup,
                                     VideoEncoderPreflightPhase::Ceiling}) {
                result_.phase = phase;
                for (std::size_t index = 0; index < request.layers.size(); ++index) {
                    result_.failed_layer = index;
                    const auto& layer = request.layers[index];
                    const auto ceiling_kbps = static_cast<unsigned>(
                        (std::uint64_t(layer.max_bitrate_bps) + 999) / 1000);
                    const auto startup_bps = std::min(30000, layer.max_bitrate_bps);
                    const auto start_kbps = phase == VideoEncoderPreflightPhase::Startup
                        ? static_cast<unsigned>((std::uint64_t(startup_bps) + 999) / 1000)
                        : ceiling_kbps;
                    result_.tested_bitrate_bps = start_kbps * 1000;
                    PublishProgress(index, WEBRTC_VIDEO_CODEC_OK, phase,
                                    result_.tested_bitrate_bps);
                    if (PreflightCancelled(cancelled)) {
                        result_.status = PreflightStatus::Cancelled;
                        break;
                    }
                    auto encoder = factory(format);
                    if (!encoder) {
                        result_.status = PreflightStatus::Unavailable;
                        break;
                    }
                    encoders_.push_back({std::move(encoder), result_.tested_bitrate_bps});
                    webrtc::VideoCodec codec;
                    codec.codecType = webrtc::kVideoCodecH264;
                    codec.width = static_cast<std::uint16_t>(layer.width);
                    codec.height = static_cast<std::uint16_t>(layer.height);
                    codec.maxFramerate = static_cast<std::uint32_t>(layer.max_fps);
                    // Each group uses a fresh InitEncode, with the real ceiling
                    // retained while separately checking the startup floor.
                    codec.startBitrate = start_kbps;
                    codec.maxBitrate = ceiling_kbps;
                    codec.minBitrate = 1;
                    codec.active = true;
                    codec.numberOfSimulcastStreams = 0;
                    codec.simulcastStream[0].numberOfTemporalLayers = 1;
                    codec.mode = request.screenshare ? webrtc::VideoCodecMode::kScreensharing
                                                     : webrtc::VideoCodecMode::kRealtimeVideo;
                    codec.SetScalabilityMode(webrtc::ScalabilityMode::kL1T1);
                    *codec.H264() = webrtc::VideoEncoder::GetDefaultH264Settings();
                    codec.H264()->numberOfTemporalLayers = 1;
                    const webrtc::VideoEncoder::Settings settings(
                        webrtc::VideoEncoder::Capabilities(false), 1, 1200);
                    result_.codec_status = encoders_.back().encoder->InitEncode(&codec, settings);
                    PublishProgress(index, result_.codec_status, phase,
                                    result_.tested_bitrate_bps);
                    if (result_.codec_status != WEBRTC_VIDEO_CODEC_OK) {
                        result_.status = PreflightStatus::InitializationFailed;
                        break;
                    }
                    if (!encoders_.back().encoder->GetEncoderInfo().is_hardware_accelerated) {
                        result_.status = PreflightStatus::NotHardware;
                        break;
                    }
                }
                // Retain the complete concurrent group through its last Init,
                // then retire every session before the next group is created.
                Retire();
                if (result_.status != PreflightStatus::RetirementFailed &&
                    PreflightCancelled(cancelled)) {
                    result_.status = PreflightStatus::Cancelled;
                }
                if (!result_.ok()) break;
            }
        } catch (...) {
            result_.status = PreflightStatus::InitializationFailed;
        }

        // An exception during creation/initialization still retires the partial
        // group, including an encoder whose InitEncode did not succeed.
        Retire();
        if (result_.status != PreflightStatus::RetirementFailed &&
            PreflightCancelled(cancelled)) {
            result_.status = PreflightStatus::Cancelled;
        }
        if (result_.ok()) result_.formats = {format};
        return result_;
    }

    VideoEncoderPreflightResult Close() {
        Retire();
        return result_;
    }

private:
    void PublishProgress(std::size_t layer, int status,
                         VideoEncoderPreflightPhase phase,
                         std::uint32_t bitrate_bps) noexcept {
        if (!progress_) return;
        progress_->Publish(layer, status, phase, bitrate_bps);
    }

    void Retire() noexcept {
        for (std::size_t index = 0; index < encoders_.size(); ++index) {
            int status = WEBRTC_VIDEO_CODEC_ERROR;
            const auto bitrate_bps = encoders_[index].bitrate_bps;
            PublishProgress(index, WEBRTC_VIDEO_CODEC_OK, result_.phase, bitrate_bps);
            try { status = encoders_[index].encoder->Release(); } catch (...) {}
            PublishProgress(index, status, result_.phase, bitrate_bps);
            if (status != WEBRTC_VIDEO_CODEC_OK &&
                result_.status != PreflightStatus::RetirementFailed) {
                result_.status = PreflightStatus::RetirementFailed;
                result_.failed_layer = index;
                result_.codec_status = status;
                result_.tested_bitrate_bps = bitrate_bps;
                result_.formats.clear();
            }
        }
        encoders_.clear();
    }

    struct OwnedEncoder {
        std::unique_ptr<webrtc::VideoEncoder> encoder;
        std::uint32_t bitrate_bps;
    };
    std::vector<OwnedEncoder> encoders_;
    VideoEncoderPreflightResult result_;
    std::shared_ptr<PreflightEncoderProgress> progress_;
};

} // namespace

VideoEncoderPreflightResult detail::CheckVideoEncoderPreflightFormat(
        const VideoEncoderPreflightRequest& request,
        const webrtc::SdpVideoFormat& format,
        const std::string& backend,
        const VideoEncoderPreflightFactory& factory,
        std::shared_ptr<std::atomic<bool>> cancelled) {
    PreflightEncoderGroup group;
    return group.Check(request, format, backend, factory, cancelled);
}

VideoEncoderPreflightResult PreflightVideoEncoder(
        const VideoEncoderPreflightRequest& request,
        std::shared_ptr<std::atomic<bool>> cancelled) {
    VideoEncoderPreflightResult result;
    if (PreflightCancelled(cancelled)) {
        result.status = PreflightStatus::Cancelled;
        return result;
    }
    if (const auto invalid = InvalidPreflightLayer(request)) {
        result.status = PreflightStatus::InvalidParameters;
        result.failed_layer = *invalid;
        return result;
    }
    std::vector<webrtc::SdpVideoFormat> formats;
    for (const auto& format : request.formats) {
        if (IsPreflightH264Format(format)) formats.push_back(format);
    }
    if (formats.empty()) {
        result.status = PreflightStatus::UnsupportedFormat;
        return result;
    }
#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
    if (HardwareRetirementFailed()) {
        result.status = PreflightStatus::RetirementFailed;
        return result;
    }
    const auto capabilities = GetVideoEncoderCapabilities();
    if (!capabilities.ready) return result;
    using Vendor = webrtc::external_encoder::HardwareEncoderVendor;
    struct Candidate {
        Vendor vendor;
        const char* name;
        bool available;
        detail::VideoEncoderPreflightFactory factory;
    };
    const std::vector<Candidate> candidates{
        {Vendor::kNvenc, "nvenc", capabilities.nvenc.h264,
         [](const webrtc::SdpVideoFormat& format) {
             return webrtc::CreateBackendVideoEncoder(
                 format, webrtc::external_encoder::CreateNvencH264Backend());
         }},
        {Vendor::kQsv, "qsv", capabilities.qsv.h264,
         [](const webrtc::SdpVideoFormat& format) {
             return webrtc::CreateBackendVideoEncoder(
                 format, webrtc::external_encoder::CreateQsvH264Backend());
         }},
        {Vendor::kAmf, "amf", capabilities.amf.h264,
         [](const webrtc::SdpVideoFormat& format) {
             const auto codec_hooks = GetDesktopCodecHooks();
             if (codec_hooks.create_d3d11_amf_hardware_encoder) {
                 return codec_hooks.create_d3d11_amf_hardware_encoder(format);
             }
             return webrtc::CreateBackendVideoEncoder(
                 format, webrtc::external_encoder::CreateAmfH264Backend());
         }}
    };
    const bool automatic = request.preference.empty() ||
        CompareCodecName(request.preference.c_str(), "auto") == 0;
    if (!automatic &&
        std::none_of(candidates.begin(), candidates.end(), [&](const auto& candidate) {
            return CompareCodecName(request.preference.c_str(), candidate.name) == 0;
        })) {
        return result;
    }

    using Worker = detail::BoundedEncoderWorker<PreflightEncoderGroup,
                                               VideoEncoderPreflightResult>;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
    const auto remaining = [&] {
        return std::max(std::chrono::milliseconds::zero(),
            std::chrono::duration_cast<std::chrono::milliseconds>(
                deadline - std::chrono::steady_clock::now()));
    };
    const auto quarantine = [](const Candidate& candidate) {
        webrtc::external_encoder::HardwareEncoderProbes().RecordRetirementFailure(
            candidate.vendor, "hardware parameter preflight retirement unconfirmed");
    };
    try {
        const auto progress = std::make_shared<PreflightEncoderProgress>();
        Worker worker(std::make_unique<PreflightEncoderGroup>(progress),
            [](PreflightEncoderGroup& group) { return group.Close(); });
        const Candidate* attempted = nullptr;
        for (const auto& candidate : candidates) {
            if (!candidate.available || (!automatic &&
                CompareCodecName(request.preference.c_str(), candidate.name) != 0)) {
                continue;
            }
            for (const auto& format : formats) {
                if (IsAmfH264Level5Format(format) &&
                    (!request.screenshare || candidate.vendor != Vendor::kAmf)) continue;
                if (PreflightCancelled(cancelled)) {
                    result.status = PreflightStatus::Cancelled;
                    return result;
                }
                if (HardwareRetirementFailed()) {
                    result.status = PreflightStatus::RetirementFailed;
                    return result;
                }
                if (remaining() <= std::chrono::milliseconds::zero()) {
                    if (attempted) quarantine(*attempted);
                    result.status = PreflightStatus::TimedOut;
                    return result;
                }
                // Every capture is owned; a deadline cannot leave references to
                // the caller's request, cancellation state, or stack frame.
                attempted = &candidate;
                progress->snapshot.store(0, std::memory_order_release);
                auto reply = worker.Invoke(
                    [request, format, backend = std::string(candidate.name),
                     vendor = candidate.vendor, factory = candidate.factory,
                     cancelled](PreflightEncoderGroup& group) {
                        // Serialize the complete real-parameter session group
                        // with discovery probes, including its final cleanup.
                        // Run is called only here, never inside a backend.
                        VideoEncoderPreflightResult checked;
                        const auto status =
                            webrtc::external_encoder::HardwareEncoderProbes().Run(
                                vendor, nullptr, [&](std::string*) {
                                    auto scoped_factory = factory;
                                    if (vendor == Vendor::kAmf) {
                                        const auto hooks = GetDesktopCodecHooks();
                                        if (hooks.make_d3d11_amf_preflight_factory) {
                                            scoped_factory = hooks.make_d3d11_amf_preflight_factory();
                                        }
                                    }
                                    checked = group.Check(
                                        request, format, backend, scoped_factory, cancelled);
                                    using Status = webrtc::external_encoder::Status;
                                    return checked.status == PreflightStatus::RetirementFailed
                                        ? Status::kRetirementFailed
                                        : (checked.ok() ? Status::kOk : Status::kUnavailable);
                                });
                        if (status == webrtc::external_encoder::Status::kRetirementFailed) {
                            checked.status = PreflightStatus::RetirementFailed;
                            checked.backend = backend;
                            checked.formats.clear();
                        }
                        return checked;
                    }, remaining());
                if (reply.wait != Worker::Wait::kCompleted || !reply.value) {
                    quarantine(candidate);
                    result.backend = candidate.name;
                    progress->ApplyTo(result);
                    result.status = reply.wait == Worker::Wait::kTimedOut
                        ? PreflightStatus::TimedOut : PreflightStatus::RetirementFailed;
                    return result;
                }
                result = std::move(*reply.value);
                if (result.status == PreflightStatus::RetirementFailed) {
                    quarantine(candidate);
                    return result;
                }
                if (HardwareRetirementFailed()) {
                    result.status = PreflightStatus::RetirementFailed;
                    result.formats.clear();
                    return result;
                }
                if (result.ok() || result.status == PreflightStatus::Cancelled) {
                    const auto closed = worker.Close(remaining());
                    if (closed.wait != Worker::Wait::kCompleted || !closed.value ||
                        closed.value->status == PreflightStatus::RetirementFailed) {
                        quarantine(candidate);
                        result.status = closed.wait == Worker::Wait::kTimedOut
                            ? PreflightStatus::TimedOut : PreflightStatus::RetirementFailed;
                        result.formats.clear();
                    } else if (HardwareRetirementFailed()) {
                        result.status = PreflightStatus::RetirementFailed;
                        result.formats.clear();
                    } else if (PreflightCancelled(cancelled)) {
                        result.status = PreflightStatus::Cancelled;
                        result.formats.clear();
                    }
                    return result;
                }
            }
            // Mirror the backend selected by the runtime's cached capability
            // order. Trying another vendor here could approve AMF/QSV while
            // the actual Auto factory still creates NVENC. The caller owns
            // the codec fallback after this selected backend's formats fail.
            break;
        }
        // Ordinary failures already retired their complete encoder group. Also
        // await worker destruction before returning an exhausted-candidate result.
        const auto closed = worker.Close(remaining());
        if (closed.wait != Worker::Wait::kCompleted || !closed.value ||
            closed.value->status == PreflightStatus::RetirementFailed) {
            if (attempted) quarantine(*attempted);
            result.status = closed.wait == Worker::Wait::kTimedOut
                ? PreflightStatus::TimedOut : PreflightStatus::RetirementFailed;
            result.formats.clear();
        } else if (HardwareRetirementFailed()) {
            result.status = PreflightStatus::RetirementFailed;
            result.formats.clear();
        } else if (PreflightCancelled(cancelled)) {
            result.status = PreflightStatus::Cancelled;
            result.formats.clear();
        }
    } catch (...) {
        result.status = PreflightStatus::Unavailable;
        result.formats.clear();
    }
#elif defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    auto linux_request = request;
    if (linux_request.linux_capabilities.generation == 0)
        linux_request.linux_capabilities = GetVideoEncoderCapabilities();
    return detail::PreflightLinuxHardwareVideoEncoder(linux_request, std::move(cancelled));
#endif
    return result;
}

std::unique_ptr<webrtc::VideoEncoderFactory> CreateVideoEncoderFactory() {
    return std::make_unique<CustomVideoEncoderFactory>();
}

#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
std::shared_ptr<webrtc::VideoEncoderFactory> CreateLinuxPublicationVideoEncoderFactory(
        const std::string& preference, const VideoEncoderCapabilities& capabilities,
        const std::vector<webrtc::SdpVideoFormat>& approved_hardware_h264_formats) {
    if (approved_hardware_h264_formats.empty()) return std::make_shared<CustomVideoEncoderFactory>();
    const auto plan = detail::ResolveLinuxHardwareEncoderPlan(preference, capabilities);
    if (plan.software_only || plan.backend == detail::LinuxHardwareEncoderBackend::None ||
        !plan.device.valid || capabilities.generation != GetVideoEncoderCapabilities().generation ||
        std::any_of(approved_hardware_h264_formats.begin(), approved_hardware_h264_formats.end(),
            [](const auto& format) { return !detail::IsLinuxHardwareH264FormatSupported(format); })) return {};
    const auto selected = plan.backend == detail::LinuxHardwareEncoderBackend::Nvenc ? EncoderPreference::kNvenc :
        (plan.backend == detail::LinuxHardwareEncoderBackend::Qsv ? EncoderPreference::kQsv : EncoderPreference::kVaapi);
    return std::make_shared<CustomVideoEncoderFactory>(selected, plan, approved_hardware_h264_formats);
}
#else
std::shared_ptr<webrtc::VideoEncoderFactory> CreatePublicationVideoEncoderFactory(
        const std::string& preference) {
    const auto parsed = ParseEncoderPreference(preference);
    return std::make_shared<CustomVideoEncoderFactory>(false, parsed);
}
#endif

bool IsHardwareH264FormatSupportedForPreference(
        const webrtc::SdpVideoFormat& format,
        const std::string& preference,
        const VideoEncoderCapabilities& capabilities,
        [[maybe_unused]] bool screenshare) {
    const auto parsed_pref = ParseEncoderPreference(preference);
    if (parsed_pref == EncoderPreference::kSoftware) return false;
    if (IsExplicitPlatformCodecPreference(parsed_pref) ||
        parsed_pref == EncoderPreference::kAuto) {
        const auto platform_hooks = GetPlatformVideoCodecHooks();
        const bool is_videotoolbox =
            CompareCodecName(platform_hooks.backend_name.c_str(), "videotoolbox") == 0;
        const bool is_ohos_avcodec =
            CompareCodecName(platform_hooks.backend_name.c_str(), "ohos_avcodec") == 0;
        const bool matches_preference =
            parsed_pref == EncoderPreference::kAuto
                ? (is_videotoolbox || is_ohos_avcodec)
                : MatchesRegisteredPlatformCodecBackend(parsed_pref, platform_hooks);
        if (!platform_codec_hardware_retirement_failed.load(std::memory_order_acquire) &&
            matches_preference &&
            CodecNameEquals(format, "H264")) {
            const auto platform_formats = PlatformEncoderFormats(platform_hooks);
            if (!platform_formats.empty()) {
                return format.IsCodecInList(platform_formats);
            }
#if !defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
            if (capabilities.ready) {
                if (is_videotoolbox && capabilities.videotoolbox.h264) {
                    return true;
                }
                if (is_ohos_avcodec && capabilities.ohos_avcodec.h264) {
                    return true;
                }
            }
#endif
        }
        if (IsExplicitPlatformCodecPreference(parsed_pref)) {
            return false;
        }
    }
#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
    if (webrtc::IsBackendH264FormatSupported(format)) return true;
    if (!screenshare || !IsAmfH264Level5Format(format)) return false;
    return capabilities.ready && capabilities.amf.h264 &&
        (parsed_pref == EncoderPreference::kAmf ||
         (parsed_pref == EncoderPreference::kAuto &&
          !capabilities.nvenc.h264 && !capabilities.qsv.h264));
#elif defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    (void)capabilities;
    return detail::IsLinuxHardwareH264FormatSupported(format);
#elif defined(__ANDROID__)
    (void)capabilities;
    return CompareCodecName(format.name.c_str(), "H264") == 0;
#else
    (void)format;
    (void)capabilities;
    return false;
#endif
}

bool IsHardwareH264FormatSupported(const webrtc::SdpVideoFormat& format,
                                  bool screenshare) {
    return IsHardwareH264FormatSupportedForPreference(
        format, GetVideoEncoderPreference(), GetVideoEncoderCapabilities(), screenshare);
}

std::optional<webrtc::H264Level> SoftwareH264SendLevel(bool screenshare) {
    if (!webrtc::H264Encoder::IsSupported() || webrtc::SupportedH264Codecs(true).empty()) {
        return std::nullopt;
    }
    return screenshare ? webrtc::H264Level::kLevel5 : webrtc::H264Level::kLevel4;
}

bool IsSoftwareH264FormatSupported(const webrtc::SdpVideoFormat& format, bool screenshare) {
    if (CompareCodecName(format.name.c_str(), "H264") != 0) return false;
    const auto max_level = SoftwareH264SendLevel(screenshare);
    if (!max_level) return false;
    const auto parsed = webrtc::ParseSdpForH264ProfileLevelId(format.parameters);
    if (!parsed) return false;
    if (parsed->profile != webrtc::H264Profile::kProfileConstrainedBaseline &&
        parsed->profile != webrtc::H264Profile::kProfileBaseline) {
        return false;
    }
    return parsed->level <= *max_level;
}

ScreenShareQualityConstraint EvaluateH264ScreenShareConstraint(
        webrtc::H264Level level, int fps, ScreenShareConstraintReason reason) {
    ScreenShareQualityConstraint result;
    result.codec = "h264";
    result.level_idc = static_cast<int>(level);
    const auto rate = static_cast<std::uint32_t>(fps > 0 ? fps : 20);
    struct Tier { ScreenShareResolution res; int width; int height; };
    constexpr std::array<Tier, 4> kTiers{{
        {ScreenShareResolution::P2160, 3840, 2160},
        {ScreenShareResolution::P1440, 2560, 1440},
        {ScreenShareResolution::P1080, 1920, 1080},
        {ScreenShareResolution::P720, 1280, 720},
    }};
    for (const auto& tier : kTiers) {
        if (detail::CheckH264LevelConstraints(level, tier.width, tier.height, rate) ==
            detail::H264LevelConstraintStatus::Supported) {
            if (tier.res == ScreenShareResolution::P2160) {
                result.reason = ScreenShareConstraintReason::None;
                return result;
            }
            result.reason = reason;
            result.max_resolution = tier.res;
            result.max_width = tier.width;
            result.max_height = tier.height;
            return result;
        }
    }
    result.reason = reason;
    result.max_resolution = ScreenShareResolution::P720;
    result.max_width = 1280;
    result.max_height = 720;
    return result;
}

ScreenShareQualityConstraint EvaluateH265ScreenShareConstraint(
        std::uint8_t level, int fps) {
    ScreenShareQualityConstraint result;
    result.codec = "h265";
    result.level_idc = static_cast<int>(level);
    const auto rate = static_cast<std::uint32_t>(fps > 0 ? fps : 20);
    struct Tier { ScreenShareResolution res; int width; int height; };
    constexpr std::array<Tier, 4> kTiers{{
        {ScreenShareResolution::P2160, 3840, 2160},
        {ScreenShareResolution::P1440, 2560, 1440},
        {ScreenShareResolution::P1080, 1920, 1080},
        {ScreenShareResolution::P720, 1280, 720},
    }};
    for (const auto& tier : kTiers) {
        if (detail::CheckH265LevelConstraints(level, tier.width, tier.height, rate) ==
            detail::H265LevelConstraintStatus::Supported) {
            if (tier.res == ScreenShareResolution::P2160) {
                result.reason = ScreenShareConstraintReason::None;
                return result;
            }
            result.reason = ScreenShareConstraintReason::H265Level;
            result.max_resolution = tier.res;
            result.max_width = tier.width;
            result.max_height = tier.height;
            return result;
        }
    }
    result.reason = ScreenShareConstraintReason::H265Level;
    result.max_resolution = ScreenShareResolution::P720;
    result.max_width = 1280;
    result.max_height = 720;
    return result;
}

ScreenShareQualityConstraint RecomputeScreenShareConstraintForFps(
        const ScreenShareQualityConstraint& active, int fps) {
    if (active.reason == ScreenShareConstraintReason::None || active.level_idc <= 0) {
        return active;
    }
    if (active.reason == ScreenShareConstraintReason::H265Level) {
        return EvaluateH265ScreenShareConstraint(
            static_cast<std::uint8_t>(active.level_idc), fps);
    }
    return EvaluateH264ScreenShareConstraint(
        static_cast<webrtc::H264Level>(active.level_idc), fps, active.reason);
}

std::unique_ptr<webrtc::VideoEncoderFactory::EncoderSelectorInterface>
CreateAutoHardwareH264EncoderSelector(bool allow_vp8_fallback) {
    return std::make_unique<detail::AutoHardwareH264EncoderSelector>(allow_vp8_fallback);
}

std::unique_ptr<webrtc::VideoDecoderFactory> CreateVideoDecoderFactory() {
    return std::make_unique<CustomVideoDecoderFactory>();
}

namespace detail {
std::unique_ptr<webrtc::VideoEncoderFactory> CreateVideoEncoderFactoryForPreference(
        const std::string& preference) {
    if (preference.empty()) {
        return CreateVideoEncoderFactory();
    }
    const auto parsed = ParseEncoderPreference(preference);
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    const auto linux_plan = ResolveLinuxHardwareEncoderPlan(preference, {});
    return std::make_unique<CustomVideoEncoderFactory>(
        parsed, linux_plan, std::vector<webrtc::SdpVideoFormat>{});
#else
    return std::make_unique<CustomVideoEncoderFactory>(false, parsed);
#endif
}

std::unique_ptr<webrtc::VideoEncoderFactory> CreateSingleStreamVideoEncoderFactoryForPreference(
        const std::string& preference) {
    const auto parsed = preference.empty()
        ? std::optional<EncoderPreference>{}
        : std::optional<EncoderPreference>{ParseEncoderPreference(preference)};
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    if (parsed) {
        return std::make_unique<SingleStreamVideoEncoderFactory>(
            *parsed, ResolveLinuxHardwareEncoderPlan(preference, {}), true);
    }
    return std::make_unique<SingleStreamVideoEncoderFactory>(true);
#else
    return std::make_unique<SingleStreamVideoEncoderFactory>(false, parsed, true);
#endif
}

void RegisterActivePreEncodedCodec(std::string_view codec_name) noexcept {
    if (auto* counter = PreEncodedCodecCounter(codec_name)) {
        counter->fetch_add(1, std::memory_order_acq_rel);
        g_pre_encoded_total.fetch_add(1, std::memory_order_acq_rel);
    }
}

void UnregisterActivePreEncodedCodec(std::string_view codec_name) noexcept {
    if (auto* counter = PreEncodedCodecCounter(codec_name)) {
        std::uint32_t current = counter->load(std::memory_order_acquire);
        while (current > 0) {
            if (counter->compare_exchange_weak(
                    current, current - 1,
                    std::memory_order_acq_rel,
                    std::memory_order_acquire)) {
                std::uint32_t total = g_pre_encoded_total.load(std::memory_order_acquire);
                while (total > 0 &&
                       !g_pre_encoded_total.compare_exchange_weak(
                           total, total - 1,
                           std::memory_order_acq_rel,
                           std::memory_order_acquire)) {
                }
                break;
            }
        }
    }
}

bool HasActivePreEncodedTracks() noexcept {
    return g_pre_encoded_total.load(std::memory_order_acquire) > 0;
}

bool HasActivePreEncodedCodec(std::string_view codec_name) noexcept {
    if (const auto* counter = PreEncodedCodecCounter(codec_name)) {
        return counter->load(std::memory_order_acquire) > 0;
    }
    return false;
}
} // namespace detail

namespace {

// PeerConnectionFactory caches its internal CodecVendor snapshot once at
// construction time. Forward GetRtpSenderCapabilities(VIDEO) so active
// pre-encoded tracks (e.g. H.265 on hosts without a regular H.265 encoder) are
// dynamically reflected in sender capability queries without advertising them
// when no pre-encoded track is active.
class PreEncodedAwarePeerConnectionFactory : public webrtc::PeerConnectionFactoryInterface {
public:
    explicit PreEncodedAwarePeerConnectionFactory(
        webrtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> inner,
        webrtc::Thread* network_thread = nullptr)
        : inner_(std::move(inner))
        , network_thread_(network_thread) {}

    void SetOptions(const Options& options) override {
        inner_->SetOptions(options);
    }

    webrtc::RTCErrorOr<webrtc::scoped_refptr<webrtc::PeerConnectionInterface>>
    CreatePeerConnectionOrError(
        const webrtc::PeerConnectionInterface::RTCConfiguration& configuration,
        webrtc::PeerConnectionDependencies dependencies) override {
        if (network_thread_ && telemetry::PerfProbeControl::Global().enabled()) {
            network_thread_->PostTask([]() {
                if (telemetry::PerfProbeControl::Global().enabled()) {
                    telemetry::EnsureCurrentThreadRoleRegistered(telemetry::ThreadRole::NetworkIo);
                }
            });
        }
        return inner_->CreatePeerConnectionOrError(
            configuration, std::move(dependencies));
    }

    webrtc::RtpCapabilities GetRtpSenderCapabilities(webrtc::MediaType kind) const override {
        auto caps = inner_->GetRtpSenderCapabilities(kind);
        if (kind != webrtc::MediaType::VIDEO || !detail::HasActivePreEncodedTracks()) {
            return caps;
        }
        const auto encoder_factory = CreateVideoEncoderFactory();
        if (!encoder_factory) {
            return caps;
        }
        const auto initial_codecs = caps.codecs;
        const auto resiliency_it = std::find_if(caps.codecs.begin(), caps.codecs.end(),
            [](const webrtc::RtpCodecCapability& c) { return c.IsResiliencyCodec(); });
        auto insert_offset = std::distance(caps.codecs.begin(), resiliency_it);
        for (const auto& format : encoder_factory->GetSupportedFormats()) {
            if (!detail::HasActivePreEncodedCodec(format.name)) {
                continue;
            }
            const bool family_present_initially = std::any_of(
                initial_codecs.begin(), initial_codecs.end(),
                [&](const webrtc::RtpCodecCapability& existing) {
                    return existing.IsMediaCodec() &&
                        CompareCodecName(existing.name.c_str(), format.name.c_str()) == 0;
                });
            if (family_present_initially) {
                continue;
            }
            const bool exact_duplicate = std::any_of(caps.codecs.begin(), caps.codecs.end(),
                [&](const webrtc::RtpCodecCapability& existing) {
                    return existing.IsMediaCodec() &&
                        CompareCodecName(existing.name.c_str(), format.name.c_str()) == 0 &&
                        existing.parameters == format.parameters;
                });
            if (exact_duplicate) {
                continue;
            }
            webrtc::RtpCodecCapability cap;
            cap.name = format.name;
            cap.kind = webrtc::MediaType::VIDEO;
            cap.clock_rate = 90000;
            cap.parameters = format.parameters;
            for (const auto& mode : format.scalability_modes) {
                cap.scalability_modes.push_back(mode);
            }
            caps.codecs.insert(caps.codecs.begin() + insert_offset, std::move(cap));
            ++insert_offset;
        }
        return caps;
    }

    webrtc::RtpCapabilities GetRtpReceiverCapabilities(webrtc::MediaType kind) const override {
        return inner_->GetRtpReceiverCapabilities(kind);
    }

    webrtc::scoped_refptr<webrtc::MediaStreamInterface> CreateLocalMediaStream(
        const std::string& stream_id) override {
        return inner_->CreateLocalMediaStream(stream_id);
    }

    webrtc::scoped_refptr<webrtc::AudioSourceInterface> CreateAudioSource(
        const webrtc::AudioOptions& options) override {
        return inner_->CreateAudioSource(options);
    }

    webrtc::scoped_refptr<webrtc::VideoTrackInterface> CreateVideoTrack(
        webrtc::scoped_refptr<webrtc::VideoTrackSourceInterface> source,
        absl::string_view label) override {
        return inner_->CreateVideoTrack(std::move(source), label);
    }

    webrtc::scoped_refptr<webrtc::AudioTrackInterface> CreateAudioTrack(
        const std::string& label,
        webrtc::AudioSourceInterface* source) override {
        return inner_->CreateAudioTrack(label, source);
    }

    bool StartAecDump(FILE* file, int64_t max_size_bytes) override {
        return inner_->StartAecDump(file, max_size_bytes);
    }

    void StopAecDump() override {
        inner_->StopAecDump();
    }

private:
    webrtc::scoped_refptr<webrtc::PeerConnectionFactoryInterface> inner_;
    webrtc::Thread* network_thread_ = nullptr;
};

} // namespace

bool IsVideoEncoderFormatSupported(
    const std::string& codec_name,
    const std::string& scalability_mode,
    const std::string& encoder_preference) {
    auto factory = detail::CreateVideoEncoderFactoryForPreference(encoder_preference);
    const auto formats = factory->GetSupportedFormats();
    for (const auto& format : formats) {
        if (CompareCodecName(format.name.c_str(), codec_name.c_str()) != 0) continue;
        const auto mode = scalability_mode.empty()
            ? std::optional<std::string>{}
            : std::optional<std::string>{scalability_mode};
        if (factory->QueryCodecSupport(format, mode).is_supported) return true;
    }
    return false;
}

WebRTCManager& WebRTCManager::Instance() {
    static WebRTCManager instance;
    return instance;
}

WebRTCManager::~WebRTCManager() {
    Deinitialize();
}

#include "rtc_base/logging.h"
bool WebRTCManager::Initialize() {
    std::lock_guard<std::mutex> lock(mutex_);
    legacy_owner_ = InitializeLocked();
    return legacy_owner_;
}

bool WebRTCManager::AcquireRuntimeLease() {
    std::lock_guard lock(mutex_);
    if (!InitializeLocked()) return false;
    ++runtime_leases_;
    return true;
}

void WebRTCManager::ReleaseRuntimeLease() {
    std::lock_guard lock(mutex_);
    if (--runtime_leases_ == 0 && !legacy_owner_) DeinitializeLocked();
}

bool WebRTCManager::InitializeLocked() {
    if (initialized_) {
        return true;
    }

    // Ensure COM multithreaded apartment is balanced on the caller thread during setup
#if defined(_WIN32)
    struct ScopedComMtaGuard {
        bool should_uninit = false;
        ScopedComMtaGuard() noexcept {
            const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            should_uninit = SUCCEEDED(hr);
        }
        ~ScopedComMtaGuard() {
            if (should_uninit) {
                CoUninitialize();
            }
        }
    } com_guard;
#endif

    // Suppress native WebRTC log output
    webrtc::LogMessage::LogToDebug(webrtc::LS_NONE);
    webrtc::LogMessage::SetLogToStderr(false);

    EmitRtcLifecycle(diagnostic::RtcStatus::Starting);
    if (!webrtc::InitializeSSL()) {
        EmitRtcLifecycle(diagnostic::RtcStatus::SslFailed);
        return false;
    }
    ssl_initialized_ = true;

    network_thread_ = webrtc::Thread::CreateWithSocketServer();
    worker_thread_ = webrtc::Thread::Create();
    signaling_thread_ = webrtc::Thread::Create();

    const bool network_started = network_thread_ && network_thread_->Start();
    const bool worker_started = network_started && worker_thread_ && worker_thread_->Start();
    const bool signaling_started = worker_started && signaling_thread_ && signaling_thread_->Start();
    if (!signaling_started) {
        EmitRtcLifecycle(diagnostic::RtcStatus::ThreadsFailed);
        if (worker_started) worker_thread_->Stop();
        if (network_started) network_thread_->Stop();
        signaling_thread_.reset();
        worker_thread_.reset();
        network_thread_.reset();
        webrtc::CleanupSSL();
        ssl_initialized_ = false;
        return false;
    }

    network_thread_->PostTask([]() {
        if (telemetry::PerfProbeControl::Global().enabled()) {
            telemetry::EnsureCurrentThreadRoleRegistered(telemetry::ThreadRole::NetworkIo);
        }
    });

    auto audio_encoder_factory = webrtc::CreateBuiltinAudioEncoderFactory();
    auto audio_decoder_factory = webrtc::CreateBuiltinAudioDecoderFactory();
#if defined(COHAVORA_HAS_BACKEND_ENCODERS)
    auto video_encoder_factory = std::make_unique<CustomVideoEncoderFactory>(true);
#else
    auto video_encoder_factory = CreateVideoEncoderFactory();
#endif
    auto video_decoder_factory = CreateVideoDecoderFactory();

    auto env = webrtc::CreateEnvironment(GetMonotonicClampedClock());
    const auto audio_hooks = GetPlatformAudioDeviceHooks();
    os_managed_audio_routing_ = false;
    // Windows ADM owns a ScopedCOMInitializer. Construct it on the same
    // worker that runs Init/Terminate and releases the final ADM reference.
    // Creating it on a transient caller thread unbalances COM at teardown.
    worker_thread_->BlockingCall([this, &env, &audio_hooks]() {
        webrtc::scoped_refptr<webrtc::AudioDeviceModule> raw_adm;
        if (audio_hooks.create_adm) {
            raw_adm = audio_hooks.create_adm(env);
        } else {
#if defined(__ANDROID__)
            raw_adm = CreateAndroidPlayoutDevice(env);
#elif defined(__OHOS__)
            raw_adm = livekit::ohos::CreateOhosAudioDeviceModule(env);
#else
            raw_adm = webrtc::CreateAudioDeviceModule(
                env, webrtc::AudioDeviceModule::kPlatformDefaultAudio);
#endif
        }
        if (raw_adm) {
            adm_ = webrtc::make_ref_counted<PlayoutOnlyAudioDeviceModule>(raw_adm);
            if (adm_) {
                const bool ready = adm_->Init() == 0;
                bool use_os_managed_routing = audio_hooks.os_managed_routing;
#if defined(__ANDROID__) || defined(__OHOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
                if (!audio_hooks.create_adm) {
                    use_os_managed_routing = true;
                }
#endif
                os_managed_audio_routing_ = use_os_managed_routing;
#if defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
                constexpr bool kIosTarget = true;
#else
                constexpr bool kIosTarget = false;
#endif
                const bool require_activation = use_os_managed_routing &&
                    (audio_hooks.require_host_audio_session_activation || kIosTarget);
                const bool initial_active = !require_activation;
                static_cast<PlayoutOnlyAudioDeviceModule*>(adm_.get())
                    ->ConfigureAudioSessionGate(use_os_managed_routing, initial_active);
                host_audio_session_active_.store(initial_active, std::memory_order_release);
                if (use_os_managed_routing) {
                    if (!ready) {
                        EmitRtcLifecycle(diagnostic::RtcStatus::PlayoutDeviceFailed);
                        adm_ = nullptr;
                        return;
                    }
                    playout_device_selected_ = true;
                    playout_device_is_default_ = true;
#if !defined(_WIN32)
                    recording_device_selected_ = true;
                    recording_device_is_default_ = true;
#endif
                    playout_device_index_ = 0;
                    return;
                }
                if (audio_hooks.select_default_device) {
                    const bool playout_selected =
                        ready && audio_hooks.select_default_device(*adm_, false);
                    const bool recording_selected =
                        ready && audio_hooks.select_default_device(*adm_, true);
                    if (!playout_selected) {
                        EmitRtcLifecycle(diagnostic::RtcStatus::PlayoutDeviceFailed);
                    }
                    playout_device_selected_ = playout_selected;
                    playout_device_is_default_ = true;
                    playout_device_index_ = 0;
#if defined(_WIN32)
                    windows_default_playout_should_resume_ = false;
                    windows_default_playout_id_.clear();
                    recording_device_index_ = 0;
                    recording_device_selected_ = recording_selected;
#else
                    recording_device_index_ = 0;
                    recording_device_identity_ = recording_selected
                        ? AudioDeviceIdentityAtIndex(*adm_, true, 0) : std::nullopt;
                    recording_device_selected_ = recording_selected;
                    playout_device_identity_ = playout_selected
                        ? AudioDeviceIdentityAtIndex(*adm_, false, 0) : std::nullopt;
#endif
                    return;
                }
#if defined(_WIN32)
                // Match the Windows default playback role used by settings.
                const bool playout_selected = ready &&
                    adm_->SetPlayoutDevice(webrtc::AudioDeviceModule::kDefaultDevice) == 0;
                if (!playout_selected) {
                    EmitRtcLifecycle(diagnostic::RtcStatus::PlayoutDeviceFailed);
                }
                playout_device_selected_ = playout_selected;
                playout_device_is_default_ = true;
                windows_default_playout_should_resume_ = false;
                StartDefaultPlayoutWatcherOnWorker();
                windows_default_playout_id_ = playout_selected
                    ? QueryDefaultPlayoutDeviceIdOnWorker() : std::wstring{};
#elif defined(__APPLE__)
                // macOS CoreAudio ADM: validate enumerated device availability before selecting index 0.
                const bool has_playout = ready && adm_->PlayoutDevices() > 0;
                const bool playout_selected = has_playout &&
                    adm_->SetPlayoutDevice(uint16_t{0}) == 0;
                const bool has_recording = ready && adm_->RecordingDevices() > 0;
                const bool recording_selected = has_recording &&
                    adm_->SetRecordingDevice(uint16_t{0}) == 0;
                recording_device_index_ = 0;
                recording_device_identity_ = recording_selected
                    ? AudioDeviceIdentityAtIndex(*adm_, true, 0) : std::nullopt;
                recording_device_selected_ = recording_device_identity_.has_value();
                playout_device_identity_ = playout_selected
                    ? AudioDeviceIdentityAtIndex(*adm_, false, 0) : std::nullopt;
                if (!playout_selected) {
                    EmitRtcLifecycle(diagnostic::RtcStatus::PlayoutDeviceFailed);
                }
                playout_device_selected_ = playout_device_identity_.has_value();
                playout_device_is_default_ = true;
#elif defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__)
                // Linux ADM has no WindowsDeviceType overload. Index zero is
                // the PulseAudio/ALSA system default for each direction.
                const bool playout_selected = ready &&
                    adm_->SetPlayoutDevice(uint16_t{0}) == 0;
                const bool recording_selected = ready &&
                    adm_->SetRecordingDevice(uint16_t{0}) == 0;
                recording_device_index_ = 0;
                recording_device_identity_ = recording_selected
                    ? AudioDeviceIdentityAtIndex(*adm_, true, 0) : std::nullopt;
                recording_device_selected_ = recording_device_identity_.has_value();
                playout_device_identity_ = playout_selected
                    ? AudioDeviceIdentityAtIndex(*adm_, false, 0) : std::nullopt;
                if (!playout_selected) {
                    EmitRtcLifecycle(diagnostic::RtcStatus::PlayoutDeviceFailed);
                }
                playout_device_selected_ = playout_device_identity_.has_value();
                playout_device_is_default_ = true;
#else
                EmitRtcLifecycle(diagnostic::RtcStatus::PlayoutDeviceFailed);
                playout_device_selected_ = false;
                playout_device_is_default_ = false;
                recording_device_selected_ = false;
#endif
                playout_device_index_ = 0;
            }
        }
    });

    if ((os_managed_audio_routing_ || audio_hooks.create_adm) && !adm_) {
        EmitRtcLifecycle(diagnostic::RtcStatus::FactoryFailed);
        DeinitializeLocked();
        return false;
    }

#if !defined(_WIN32)
    webrtc::scoped_refptr<webrtc::AudioProcessing> initial_engine_apm;
    {
        std::lock_guard<std::mutex> apm_lock(engine_apm_mutex_);
        engine_uplink_suppressor_ = std::make_shared<UplinkNoiseSuppressor>();
        auto post_processor = CreateWebRtcUplinkPostProcessor(
            engine_uplink_suppressor_,
            [this]() { ScheduleNativeUplinkApmFallbackReapply(); });
        webrtc::BuiltinAudioProcessingBuilder apm_builder;
        apm_builder.SetCapturePostProcessing(std::move(post_processor));
        engine_apm_ = apm_builder.Build(env);
        ApplyNativeUplinkApmConfigLocked();
        initial_engine_apm = engine_apm_;
    }
#endif

    webrtc::PeerConnectionFactoryDependencies pcf_deps;
    pcf_deps.network_thread = network_thread_.get();
    pcf_deps.worker_thread = worker_thread_.get();
    pcf_deps.signaling_thread = signaling_thread_.get();
    pcf_deps.event_log_factory = std::make_unique<telemetry::sampled::Factory>();
    pcf_deps.env = env;
    if (network_thread_) {
        pcf_deps.socket_factory = network_thread_->socketserver();
    }
    pcf_deps.adm = adm_;
#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
    if (const auto factory = telemetry::diagnostic_audio_mixer_factory.load(std::memory_order_acquire))
        pcf_deps.audio_mixer = factory();
#endif
    pcf_deps.audio_encoder_factory = std::move(audio_encoder_factory);
    pcf_deps.audio_decoder_factory = std::move(audio_decoder_factory);
#if !defined(_WIN32)
    if (initial_engine_apm != nullptr) {
        pcf_deps.audio_processing_builder =
            webrtc::CustomAudioProcessing(std::move(initial_engine_apm));
    } else
#endif
    {
#ifndef WEBRTC_EXCLUDE_AUDIO_PROCESSING_MODULE
        pcf_deps.audio_processing_builder =
            std::make_unique<webrtc::BuiltinAudioProcessingBuilder>();
#endif
    }
    pcf_deps.video_encoder_factory = std::move(video_encoder_factory);
    pcf_deps.video_decoder_factory = std::move(video_decoder_factory);
    webrtc::EnableMedia(pcf_deps);

    auto raw_factory = webrtc::CreateModularPeerConnectionFactory(std::move(pcf_deps));
    factory_ = raw_factory
        ? webrtc::make_ref_counted<PreEncodedAwarePeerConnectionFactory>(
              std::move(raw_factory), network_thread_.get())
        : nullptr;

    if (!factory_) {
        EmitRtcLifecycle(diagnostic::RtcStatus::FactoryFailed);
        DeinitializeLocked();
        return false;
    }

    // This SDK initializes VoiceEngine and registers its AudioTransport when
    // the first PeerConnection is created, not when the factory is created.
    // Keep output closed until the native receive path or EnsurePlayout starts
    // it after that registration; otherwise Windows can play unfilled PCM.

    initialized_ = true;
    EmitRtcLifecycle(diagnostic::RtcStatus::Ready);
    return true;
}

#if defined(_WIN32)
struct WebRTCManager::WindowsDefaultPlayoutWatcher {
    struct SharedState {
        std::mutex mutex;
        webrtc::Thread* worker_thread = nullptr;
        WebRTCManager* owner = nullptr;
        bool active = false;
        bool refresh_pending = false;
    };

    class NotificationClient final : public IMMNotificationClient {
    public:
        explicit NotificationClient(std::shared_ptr<SharedState> state)
            : state_(std::move(state)) {}

        ULONG STDMETHODCALLTYPE AddRef() override {
            return static_cast<ULONG>(
                ref_count_.fetch_add(1, std::memory_order_relaxed) + 1);
        }

        ULONG STDMETHODCALLTYPE Release() override {
            const ULONG next = static_cast<ULONG>(
                ref_count_.fetch_sub(1, std::memory_order_acq_rel) - 1);
            if (next == 0) {
                delete this;
            }
            return next;
        }

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
            if (!ppvObject) return E_POINTER;
            if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
                *ppvObject = static_cast<IMMNotificationClient*>(this);
                AddRef();
                return S_OK;
            }
            *ppvObject = nullptr;
            return E_NOINTERFACE;
        }

        HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return QueueRefresh(); }

        HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return QueueRefresh(); }

        HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return QueueRefresh(); }

        HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(
                LPCWSTR, const PROPERTYKEY) override {
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(
                EDataFlow flow, ERole role, LPCWSTR /*pwstrDefaultDeviceId*/) override {
            return flow == eRender && role == eConsole ? QueueRefresh() : S_OK;
        }

    private:
        HRESULT QueueRefresh() {
            std::lock_guard<std::mutex> lock(state_->mutex);
            if (!state_->active || !state_->worker_thread || !state_->owner ||
                state_->refresh_pending) {
                return S_OK;
            }
            state_->refresh_pending = true;
            struct RefreshTask {
                std::shared_ptr<SharedState> state;
                WebRTCManager* owner = nullptr;
            };
            auto* task = new RefreshTask{state_, state_->owner};
            // Keep the cross-library task capture pointer-only, as in the existing ABI boundary.
            state_->worker_thread->PostTask([task]() {
                std::unique_ptr<RefreshTask> owned(task);
                {
                    std::lock_guard<std::mutex> task_lock(owned->state->mutex);
                    owned->state->refresh_pending = false;
                    if (!owned->state->active) return;
                }
                owned->owner->RefreshDefaultPlayoutOnWorker();
                owned->owner->PublishWindowsPlayoutOnWorker();
            });
            return S_OK;
        }

        std::atomic<long> ref_count_{1};
        std::shared_ptr<SharedState> state_;
    };

    std::shared_ptr<SharedState> state;
    IMMDeviceEnumerator* enumerator = nullptr;
    NotificationClient* client = nullptr;
    bool registered = false;
};

void WebRTCManager::StartDefaultPlayoutWatcherOnWorker() {
    StopDefaultPlayoutWatcherOnWorker();
    if (!worker_thread_) return;

    IMMDeviceEnumerator* enumerator = nullptr;
    const HRESULT hr = CoCreateInstance(
        __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
        __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));
    if (FAILED(hr) || !enumerator) {
        return;
    }

    auto watcher = std::make_unique<WindowsDefaultPlayoutWatcher>();
    watcher->state = std::make_shared<WindowsDefaultPlayoutWatcher::SharedState>();
    watcher->state->worker_thread = worker_thread_.get();
    watcher->state->owner = this;
    watcher->state->active = true;
    watcher->enumerator = enumerator;
    watcher->client = new WindowsDefaultPlayoutWatcher::NotificationClient(watcher->state);
    if (SUCCEEDED(enumerator->RegisterEndpointNotificationCallback(watcher->client))) {
        watcher->registered = true;
    } else {
        watcher->state->active = false;
        watcher->client->Release();
        watcher->client = nullptr;
    }
    default_playout_watcher_ = std::move(watcher);
}

void WebRTCManager::StopDefaultPlayoutWatcherOnWorker() {
    if (!default_playout_watcher_) return;
    if (default_playout_watcher_->state) {
        std::lock_guard<std::mutex> lock(default_playout_watcher_->state->mutex);
        default_playout_watcher_->state->active = false;
        default_playout_watcher_->state->worker_thread = nullptr;
        default_playout_watcher_->state->owner = nullptr;
    }
    if (default_playout_watcher_->enumerator && default_playout_watcher_->client &&
        default_playout_watcher_->registered) {
        default_playout_watcher_->enumerator->UnregisterEndpointNotificationCallback(
            default_playout_watcher_->client);
        default_playout_watcher_->registered = false;
    }
    if (default_playout_watcher_->client) {
        default_playout_watcher_->client->Release();
        default_playout_watcher_->client = nullptr;
    }
    if (default_playout_watcher_->enumerator) {
        default_playout_watcher_->enumerator->Release();
        default_playout_watcher_->enumerator = nullptr;
    }
    default_playout_watcher_.reset();
}

std::wstring WebRTCManager::QueryDefaultPlayoutDeviceIdOnWorker() const {
    IMMDeviceEnumerator* enumerator = default_playout_watcher_
        ? default_playout_watcher_->enumerator : nullptr;
    IMMDeviceEnumerator* temp_enumerator = nullptr;
    if (!enumerator) {
        if (FAILED(CoCreateInstance(
                __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                __uuidof(IMMDeviceEnumerator),
                reinterpret_cast<void**>(&temp_enumerator))) || !temp_enumerator) {
            return {};
        }
        enumerator = temp_enumerator;
    }

    std::wstring device_id;
    IMMDevice* device = nullptr;
    if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) && device) {
        LPWSTR raw_id = nullptr;
        if (SUCCEEDED(device->GetId(&raw_id)) && raw_id) {
            device_id.assign(raw_id);
            CoTaskMemFree(raw_id);
        }
        device->Release();
    }
    if (temp_enumerator) {
        temp_enumerator->Release();
    }
    return device_id;
}

bool WebRTCManager::RefreshDefaultPlayoutOnWorker() {
    if (!adm_) return false;
    if (os_managed_audio_routing_) return true;

    const auto* playout = static_cast<PlayoutOnlyAudioDeviceModule*>(adm_.get());
    if (!playout->HasAudioCallback()) {
        windows_default_playout_should_resume_ = false;
    }

    const bool was_playing = adm_->Playing();
    if (was_playing) {
        windows_default_playout_should_resume_ = true;
    }

    const auto stop_and_forget = [this] {
        if (adm_->Playing() || adm_->PlayoutIsInitialized()) {
            adm_->StopPlayout();
        }
        windows_effective_explicit_playout_id_.clear();
        windows_default_playout_id_.clear();
        playout_device_selected_ = false;
        return false;
    };
    const auto preferred = windows_explicit_playout_preference_.empty() ? std::nullopt
        : detail::FindPlayoutDeviceIndex(*adm_, windows_explicit_playout_preference_);
    if (preferred && (!playout_device_selected_ ||
        windows_effective_explicit_playout_id_ != windows_explicit_playout_preference_)) {
        playout_device_selected_ = false;
        windows_effective_explicit_playout_id_.clear();
        windows_default_playout_id_.clear();
        if (detail::ApplyPlayoutDevice(*adm_, preferred, [this] { ResetApmProcessor(); }) &&
            detail::FindPlayoutDeviceIndex(*adm_, windows_explicit_playout_preference_) == preferred) {
            windows_effective_explicit_playout_id_ = windows_explicit_playout_preference_;
            playout_device_selected_ = true;
        }
    }

    if (!preferred || !playout_device_selected_) {
        const auto current_default_id = QueryDefaultPlayoutDeviceIdOnWorker();
        if (current_default_id.empty()) return stop_and_forget();
        const bool same_default = playout_device_selected_ && !windows_default_playout_id_.empty() &&
            _wcsicmp(current_default_id.c_str(), windows_default_playout_id_.c_str()) == 0;
        if (!same_default) {
            if (!detail::ApplyPlayoutDevice(*adm_, std::nullopt, [this] { ResetApmProcessor(); }) ||
                _wcsicmp(QueryDefaultPlayoutDeviceIdOnWorker().c_str(), current_default_id.c_str()) != 0) {
                return stop_and_forget();
            }
            windows_effective_explicit_playout_id_.clear();
            windows_default_playout_id_ = current_default_id;
            playout_device_selected_ = true;
        }
    }

    if (!adm_->Playing() && windows_default_playout_should_resume_ &&
        playout->HasAudioCallback()) {
        if (!adm_->PlayoutIsInitialized()) {
            if (adm_->InitSpeaker() != 0 || adm_->InitPlayout() != 0) {
                return false;
            }
        }
        return adm_->StartPlayout() == 0 && adm_->Playing();
    }
    return true;
}

void WebRTCManager::ObserveWindowsPlayout(std::weak_ptr<WindowsPlayoutObserver> observer) {
    windows_playout_observer_.store(std::move(observer), std::memory_order_release);
}

void WebRTCManager::ApplyWindowsPlayoutPreferenceOnJoin(const std::string& device_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!adm_ || !worker_thread_) return;
    worker_thread_->BlockingCall([this, &device_id] {
        windows_explicit_playout_preference_ = device_id;
        RefreshDefaultPlayoutOnWorker();
        PublishWindowsPlayoutOnWorker();
    });
}

void WebRTCManager::PublishWindowsPlayoutOnWorker() {
    if (const auto observer = windows_playout_observer_.load(std::memory_order_acquire).lock()) {
        const bool available = adm_ && playout_device_selected_ && adm_->Playing() &&
            static_cast<PlayoutOnlyAudioDeviceModule*>(adm_.get())->HasAudioCallback();
        (*observer)(windows_effective_explicit_playout_id_, windows_default_playout_id_, available);
    }
}

PlayoutSwitchResult WebRTCManager::SwitchWindowsPlayoutOnWorker(const std::string& device_id) {
    const auto state = [this](bool applied, PlayoutSelection selection, PlayoutFailureStage stage) {
        return PlayoutSwitchResult{
            applied, selection, adm_->Playing(), adm_->PlayoutIsInitialized(), stage};
    };
    if (device_id.empty() ? QueryDefaultPlayoutDeviceIdOnWorker().empty()
                          : !detail::FindPlayoutDeviceIndex(*adm_, device_id)) {
        return state(false, playout_device_selected_ ? PlayoutSelection::Previous
                                                     : PlayoutSelection::Unknown,
                     PlayoutFailureStage::Resolve);
    }

    const auto previous = windows_explicit_playout_preference_;
    windows_explicit_playout_preference_ = device_id;
    if (RefreshDefaultPlayoutOnWorker() &&
        (device_id.empty() ? !windows_default_playout_id_.empty()
                           : windows_effective_explicit_playout_id_ == device_id)) {
        playout_device_is_default_ = device_id.empty();
        PublishWindowsPlayoutOnWorker();
        return state(true, PlayoutSelection::Requested, PlayoutFailureStage::None);
    }

    windows_explicit_playout_preference_ = previous;
    const bool restored = RefreshDefaultPlayoutOnWorker() &&
        (previous.empty() ? !windows_default_playout_id_.empty()
                          : windows_effective_explicit_playout_id_ == previous);
    PublishWindowsPlayoutOnWorker();
    return state(false, restored ? PlayoutSelection::Previous : PlayoutSelection::Unknown,
                 restored ? PlayoutFailureStage::Verify : PlayoutFailureStage::Rollback);
}
#else
bool WebRTCManager::RefreshDefaultPlayoutOnWorker() {
    if (os_managed_audio_routing_) return adm_ != nullptr;
    if (!playout_device_is_default_) return playout_device_selected_;
    const auto identity = AudioDeviceIdentityAtIndex(*adm_, false, 0);
    if (playout_device_selected_ && identity &&
        identity == playout_device_identity_) return true;

    // Force a real switch when index zero now names a different default.
    const auto previous = playout_device_selected_
        ? std::optional<uint16_t>(playout_device_index_) : std::nullopt;
    const auto result = detail::ApplyPlayoutDeviceWithRollback(
        *adm_, uint16_t{0}, previous, [this] { ResetApmProcessor(); },
        [](uint16_t) { return false; });
    if (!result.applied || !identity ||
        AudioDeviceIdentityAtIndex(*adm_, false, 0) != identity) {
        adm_->StopPlayout();
        playout_device_selected_ = false;
        playout_device_identity_.reset();
        return false;
    }
    playout_device_index_ = 0;
    playout_device_identity_ = identity;
    playout_device_selected_ = true;
    return true;
}

bool WebRTCManager::RefreshDefaultRecordingOnWorker() {
    if (os_managed_audio_routing_) return adm_ != nullptr;
    if (!recording_device_is_default_) return recording_device_selected_;
    const auto identity = AudioDeviceIdentityAtIndex(*adm_, true, 0);
    if (recording_device_selected_ && identity &&
        identity == recording_device_identity_) return true;

    auto* native = static_cast<PlayoutOnlyAudioDeviceModule*>(adm_.get());
    const bool was_recording = recording_device_selected_ && adm_->Recording();
    const auto fail = [this, native]() {
        native->RevokeNativeRecording();
        adm_->StopRecording();
        recording_device_selected_ = false;
        recording_device_identity_.reset();
        return false;
    };
    native->RevokeNativeRecording();
    if ((adm_->Recording() || adm_->RecordingIsInitialized()) &&
        (adm_->StopRecording() != 0 || adm_->Recording())) return fail();
    if (!identity || adm_->SetRecordingDevice(uint16_t{0}) != 0 ||
        AudioDeviceIdentityAtIndex(*adm_, true, 0) != identity) return fail();
    recording_device_index_ = 0;
    recording_device_identity_ = identity;
    recording_device_selected_ = true;
    if (was_recording && !native->StartNativeRecording()) return fail();
    if (AudioDeviceIdentityAtIndex(*adm_, true, 0) != identity) return fail();
    ResetApmProcessor();
    return true;
}
#endif

bool WebRTCManager::SetPlayoutDevice(uint16_t index) {
#if !defined(_WIN32)
    std::optional<std::string> device_id;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!adm_ || !worker_thread_) return false;
        device_id = worker_thread_->BlockingCall([this, index]() -> std::optional<std::string> {
            for (const auto& device : EnumerateAudioDevices(*adm_, false)) {
                if (device.index == index) return device.info.id;
            }
            return std::nullopt;
        });
    }
    return device_id && SwitchPlayoutDeviceById(*device_id).applied;
#else
    std::lock_guard<std::mutex> lock(mutex_);
    if (!adm_ || !worker_thread_) return false;
    return worker_thread_->BlockingCall([this, index]() {
        for (const auto& entry : EnumerateAudioDevices(*adm_, false)) {
            if (entry.index == index && !entry.info.id.empty()) {
                return SwitchWindowsPlayoutOnWorker(entry.info.id).applied;
            }
        }
        return false;
    });
#endif
}

bool WebRTCManager::SetPlayoutDeviceById(const std::string& device_id) {
    return SwitchPlayoutDeviceById(device_id).applied;
}

PlayoutSwitchResult WebRTCManager::SwitchPlayoutDeviceById(
        const std::string& device_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!adm_ || !worker_thread_) return {};
    // BlockingCall completes before device_id goes out of scope. Keep its
    // closure small and trivially copyable across the packaged WebRTC ABI.
    return worker_thread_->BlockingCall([this, &device_id]() {
#if defined(_WIN32)
        return SwitchWindowsPlayoutOnWorker(device_id);
#else
        if (playout_device_is_default_ &&
            (playout_device_selected_ || device_id.empty()) &&
            !RefreshDefaultPlayoutOnWorker()) {
            if (device_id.empty() || adm_->Playing()) {
                return PlayoutSwitchResult{false, PlayoutSelection::Unknown,
                    adm_->Playing(), adm_->PlayoutIsInitialized(),
                    PlayoutFailureStage::Rollback};
            }
        }
        const auto previous_current = [this]() {
            return playout_device_selected_ && playout_device_identity_ &&
                AudioDeviceIdentityAtIndex(*adm_, false, playout_device_index_) ==
                    playout_device_identity_;
        };
        const auto forget_previous = [this]() {
            playout_device_selected_ = false;
            playout_device_identity_.reset();
        };
        if (playout_device_selected_ && !previous_current()) forget_previous();
        const auto unresolved = [this, &previous_current]() {
            if (!playout_device_selected_ &&
                (adm_->Playing() || adm_->PlayoutIsInitialized()) &&
                (adm_->StopPlayout() != 0 || adm_->Playing())) {
                return PlayoutSwitchResult{false, PlayoutSelection::Unknown,
                    adm_->Playing(), adm_->PlayoutIsInitialized(), PlayoutFailureStage::Stop};
            }
            return PlayoutSwitchResult{false, previous_current()
                ? PlayoutSelection::Previous : PlayoutSelection::Unknown,
                adm_->Playing(), adm_->PlayoutIsInitialized(), PlayoutFailureStage::Resolve};
        };
        const auto index = FindAudioDeviceIndex(*adm_, false, device_id);
        if (!index) return unresolved();
        const auto requested_identity = AudioDeviceIdentityAtIndex(*adm_, false, *index);
        if (!requested_identity ||
            (!device_id.empty() && *requested_identity != device_id)) {
            return unresolved();
        }
        const auto previous = playout_device_selected_
            ? std::optional<uint16_t>(playout_device_index_) : std::nullopt;
        auto result = detail::ApplyPlayoutDeviceWithRollback(
            *adm_, *index, previous, [this] { ResetApmProcessor(); },
            [this](uint16_t old_index) {
                return playout_device_identity_ &&
                    AudioDeviceIdentityAtIndex(*adm_, false, old_index) ==
                        playout_device_identity_;
            });
        if (result.selection == PlayoutSelection::Requested) {
            if (AudioDeviceIdentityAtIndex(*adm_, false, *index) == requested_identity) {
                playout_device_index_ = *index;
                playout_device_identity_ = requested_identity;
                playout_device_selected_ = true;
                playout_device_is_default_ = device_id.empty();
            } else {
                adm_->StopPlayout();
                forget_previous();
                result = {false, PlayoutSelection::Unknown, adm_->Playing(),
                          adm_->PlayoutIsInitialized(), PlayoutFailureStage::Rollback};
            }
        } else if (result.selection == PlayoutSelection::Previous && !previous_current()) {
            adm_->StopPlayout();
            forget_previous();
            result = {false, PlayoutSelection::Unknown, adm_->Playing(),
                      adm_->PlayoutIsInitialized(), PlayoutFailureStage::Rollback};
        } else if (result.selection == PlayoutSelection::Unknown) {
            adm_->StopPlayout();
            forget_previous();
            result.playing = adm_->Playing();
            result.initialized = adm_->PlayoutIsInitialized();
        }
        return result;
#endif
    });
}

std::vector<AudioDeviceInfo> WebRTCManager::ListRecordingDevices() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!adm_ || !worker_thread_) return {};
    return worker_thread_->BlockingCall([this]() {
        std::vector<AudioDeviceInfo> result;
        for (auto& entry : EnumerateAudioDevices(*adm_, true)) {
            result.push_back(std::move(entry.info));
        }
        return result;
    });
}

std::vector<AudioDeviceInfo> WebRTCManager::ListPlayoutDevices() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!adm_ || !worker_thread_) return {};
    return worker_thread_->BlockingCall([this]() {
        std::vector<AudioDeviceInfo> result;
        for (auto& entry : EnumerateAudioDevices(*adm_, false)) {
            result.push_back(std::move(entry.info));
        }
        return result;
    });
}

bool WebRTCManager::SetRecordingDeviceById(const std::string& device_id) {
#if defined(_WIN32)
    (void)device_id;
    return false;
#else
    std::lock_guard<std::mutex> lock(mutex_);
    if (!adm_ || !worker_thread_) return false;
    return worker_thread_->BlockingCall([this, &device_id]() {
        if (recording_device_is_default_ &&
            (recording_device_selected_ || device_id.empty()) &&
            !RefreshDefaultRecordingOnWorker() &&
            (device_id.empty() || adm_->Recording())) return false;
        auto* native = static_cast<PlayoutOnlyAudioDeviceModule*>(adm_.get());
        const auto previous_current = [this]() {
            return recording_device_selected_ && recording_device_identity_ &&
                AudioDeviceIdentityAtIndex(*adm_, true, recording_device_index_) ==
                    recording_device_identity_;
        };
        const auto fail_closed = [this, native]() {
            native->RevokeNativeRecording();
            const bool stopped = (!adm_->Recording() && !adm_->RecordingIsInitialized()) ||
                (adm_->StopRecording() == 0 && !adm_->Recording());
            recording_device_selected_ = false;
            recording_device_identity_.reset();
            return stopped;
        };
        const auto selected = FindAudioDeviceIndex(*adm_, true, device_id);
        const bool restart_after_stale = recording_device_selected_ &&
            !previous_current() && adm_->Recording();
        if (recording_device_selected_ && !previous_current() && !fail_closed()) {
            return false;
        }
        if (!recording_device_selected_ && adm_->Recording() && !fail_closed()) {
            return false;
        }
        if (!selected) return false;
        const auto requested_identity = AudioDeviceIdentityAtIndex(*adm_, true, *selected);
        if (!requested_identity ||
            (!device_id.empty() && *requested_identity != device_id)) {
            return false;
        }

        const bool was_initialized = adm_->RecordingIsInitialized();
        const bool was_recording = adm_->Recording();
        const auto previous_index = recording_device_index_;
        const bool had_selection = recording_device_selected_;
        if (had_selection && *selected == previous_index &&
            requested_identity == recording_device_identity_) return true;
        if ((was_initialized || was_recording) && adm_->StopRecording() != 0) {
            if (!previous_current()) fail_closed();
            return false;
        }

        const auto restore_previous = [&]() {
            if (!had_selection || !previous_current() ||
                adm_->SetRecordingDevice(previous_index) != 0) {
                fail_closed();
                return;
            }
            if (was_initialized || was_recording) {
                if (adm_->InitRecording() != 0 ||
                    (was_recording &&
                     (adm_->StartRecording() != 0 || !adm_->Recording()))) {
                    fail_closed();
                    return;
                }
            }
            if (!previous_current()) fail_closed();
        };

        if (adm_->SetRecordingDevice(*selected) != 0) {
            restore_previous();
            return false;
        }
        if ((was_initialized || was_recording) &&
            (adm_->InitRecording() != 0 ||
             (was_recording && (adm_->StartRecording() != 0 || !adm_->Recording())))) {
            adm_->StopRecording();
            restore_previous();
            return false;
        }
        if (AudioDeviceIdentityAtIndex(*adm_, true, *selected) != requested_identity) {
            fail_closed();
            return false;
        }
        recording_device_index_ = *selected;
        recording_device_identity_ = requested_identity;
        recording_device_selected_ = true;
        recording_device_is_default_ = device_id.empty();
        if (restart_after_stale &&
            (!native->StartNativeRecording() ||
             AudioDeviceIdentityAtIndex(*adm_, true, *selected) != requested_identity)) {
            fail_closed();
            return false;
        }
        ResetApmProcessor();
        return true;
    });
#endif
}

bool WebRTCManager::EnsureRecording() {
#if defined(_WIN32)
    return false;
#else
    std::lock_guard<std::mutex> lock(mutex_);
    if (!adm_ || !worker_thread_) return false;
    return worker_thread_->BlockingCall([this]() {
        auto* native = static_cast<PlayoutOnlyAudioDeviceModule*>(adm_.get());
        if (os_managed_audio_routing_) {
            recording_device_selected_ = true;
            return native->StartNativeRecording();
        }
        if (recording_device_is_default_ && !RefreshDefaultRecordingOnWorker()) {
            return false;
        }
        if (!recording_device_is_default_ && recording_device_selected_ &&
            (!recording_device_identity_ ||
             AudioDeviceIdentityAtIndex(*adm_, true, recording_device_index_) !=
                 recording_device_identity_)) {
            native->RevokeNativeRecording();
            adm_->StopRecording();
            recording_device_selected_ = false;
            recording_device_identity_.reset();
            return false;
        }
        if (!recording_device_selected_ && adm_->Recording()) {
            native->RevokeNativeRecording();
            adm_->StopRecording();
            return false;
        }
        if (!recording_device_selected_) return false;
        return native->StartNativeRecording();
    });
#endif
}

bool WebRTCManager::RecordingActive() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!adm_ || !worker_thread_) return false;
    return worker_thread_->BlockingCall([this]() {
#if !defined(_WIN32)
        if (!os_managed_audio_routing_) {
            if (recording_device_is_default_ && recording_device_selected_ &&
                !RefreshDefaultRecordingOnWorker()) return false;
            if (!recording_device_is_default_ && recording_device_selected_ &&
                (!recording_device_identity_ ||
                 AudioDeviceIdentityAtIndex(*adm_, true, recording_device_index_) !=
                     recording_device_identity_)) {
                static_cast<PlayoutOnlyAudioDeviceModule*>(adm_.get())
                    ->RevokeNativeRecording();
                adm_->StopRecording();
                recording_device_selected_ = false;
                recording_device_identity_.reset();
                return false;
            }
            if (!recording_device_selected_) {
                if (adm_->Recording()) {
                    static_cast<PlayoutOnlyAudioDeviceModule*>(adm_.get())
                        ->RevokeNativeRecording();
                    adm_->StopRecording();
                }
                return false;
            }
        }
#endif
        return adm_->Recording();
    });
}

bool WebRTCManager::StopRecording() {
#if defined(_WIN32)
    return true;
#else
    std::lock_guard<std::mutex> lock(mutex_);
    if (!adm_) return true;
    if (!worker_thread_) return false;
    return worker_thread_->BlockingCall([this]() {
        return static_cast<PlayoutOnlyAudioDeviceModule*>(adm_.get())
            ->StopNativeRecording();
    });
#endif
}

bool WebRTCManager::EnsurePlayout() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!adm_ || !worker_thread_) return false;
    return worker_thread_->BlockingCall([this]() {
#if defined(_WIN32)
        const auto finish = [this](bool playing) {
            PublishWindowsPlayoutOnWorker();
            return playing;
        };
#else
        const auto finish = [](bool playing) { return playing; };
#endif
        if (os_managed_audio_routing_) {
            playout_device_selected_ = true;
        } else {
#if defined(_WIN32)
            if (!RefreshDefaultPlayoutOnWorker()) {
                return finish(false);
            }
#else
            if (playout_device_is_default_ && !RefreshDefaultPlayoutOnWorker()) {
                return false;
            }
            if (!playout_device_is_default_ && playout_device_selected_ &&
                (!playout_device_identity_ ||
                 AudioDeviceIdentityAtIndex(*adm_, false, playout_device_index_) !=
                     playout_device_identity_)) {
                adm_->StopPlayout();
                playout_device_selected_ = false;
                playout_device_identity_.reset();
                return false;
            }
            if (!playout_device_selected_) {
                if (adm_->Playing()) adm_->StopPlayout();
                return false;
            }
#endif
        }
        // The ADM wrapper tracks AudioTransport registration on both platforms.
        // Keep output closed until a PeerConnection binds that callback.
        const auto* playout = static_cast<PlayoutOnlyAudioDeviceModule*>(adm_.get());
        if (!playout->HasAudioCallback()) return finish(false);
        if (os_managed_audio_routing_ && !playout->IsHostAudioSessionActive()) {
            (void)adm_->StartPlayout();
            return finish(true);
        }
        if (adm_->Playing()) {
#if defined(_WIN32)
            windows_default_playout_should_resume_ = true;
#endif
            return finish(true);
        }
        if (!adm_->PlayoutIsInitialized()) {
#if defined(_WIN32)
            if (adm_->InitSpeaker() != 0) return finish(false);
#endif
            if (adm_->InitPlayout() != 0) return finish(false);
        }
        const bool playing = adm_->StartPlayout() == 0 && adm_->Playing();
#if defined(_WIN32)
        if (playing) {
            windows_default_playout_should_resume_ = true;
        }
#endif
        return finish(playing);
    });
}

bool WebRTCManager::SetHostAudioSessionActive(bool active) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_ || !adm_ || !worker_thread_) {
        host_audio_session_active_.store(active, std::memory_order_release);
        return true;
    }
    const auto apply = [this, active]() -> bool {
        auto* adm = static_cast<PlayoutOnlyAudioDeviceModule*>(adm_.get());
        return adm ? adm->SetHostAudioSessionActive(active) : false;
    };
    const bool ok = worker_thread_->IsCurrent()
        ? apply()
        : worker_thread_->BlockingCall(apply);
    host_audio_session_active_.store(ok ? active : false, std::memory_order_release);
    if (!ok) {
        EmitRtcLifecycle(diagnostic::RtcStatus::PlayoutDeviceFailed);
    }
    return ok;
}

bool WebRTCManager::IsHostAudioSessionActive() const {
    return host_audio_session_active_.load(std::memory_order_acquire);
}

void WebRTCManager::Deinitialize() {
    std::lock_guard<std::mutex> lock(mutex_);
    legacy_owner_ = false;
    if (runtime_leases_ == 0) DeinitializeLocked();
}

void WebRTCManager::TrimThreadHeaps() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_) return;
    auto trim_task = []() { cohavora::platform::TrimProcessHeap(); };
    if (worker_thread_) worker_thread_->PostTask(trim_task);
    if (network_thread_) {
        network_thread_->PostTask([]() {
            if (telemetry::PerfProbeControl::Global().enabled()) {
                telemetry::EnsureCurrentThreadRoleRegistered(telemetry::ThreadRole::NetworkIo);
            }
            cohavora::platform::TrimProcessHeap();
        });
    }
    if (signaling_thread_) signaling_thread_->PostTask(trim_task);
}

void WebRTCManager::DeinitializeLocked() {
    if (!ssl_initialized_ && !initialized_) return;

#if defined(_WIN32)
    if (default_playout_watcher_) {
        if (worker_thread_) {
            worker_thread_->BlockingCall([this]() {
                StopDefaultPlayoutWatcherOnWorker();
            });
        } else {
            StopDefaultPlayoutWatcherOnWorker();
        }
    }
    windows_default_playout_id_.clear();
    windows_explicit_playout_preference_.clear();
    windows_effective_explicit_playout_id_.clear();
    windows_default_playout_should_resume_ = false;
#endif

    // Stop native callbacks before destroying the VoiceEngine/AudioTransport.
    if (adm_) {
        if (worker_thread_) {
            worker_thread_->BlockingCall([this]() {
#if !defined(_WIN32)
                static_cast<PlayoutOnlyAudioDeviceModule*>(adm_.get())
                    ->RevokeNativeRecording();
#endif
                if (adm_->Playing()) {
                    adm_->StopPlayout();
                }
                if (adm_->Recording()) {
                    adm_->StopRecording();
                }
            });
        } else {
#if !defined(_WIN32)
            static_cast<PlayoutOnlyAudioDeviceModule*>(adm_.get())
                ->RevokeNativeRecording();
#endif
            if (adm_->Playing()) {
                adm_->StopPlayout();
            }
            if (adm_->Recording()) {
                adm_->StopRecording();
            }
        }
    }

    factory_ = nullptr;
#if !defined(_WIN32)
    {
        std::lock_guard<std::mutex> apm_lock(engine_apm_mutex_);
        engine_apm_ = nullptr;
        engine_uplink_suppressor_.reset();
    }
#endif

    if (adm_) {
        if (worker_thread_) {
            worker_thread_->BlockingCall([this]() {
                adm_->RegisterAudioCallback(nullptr);
                static_cast<PlayoutOnlyAudioDeviceModule*>(adm_.get())
                    ->ShutdownNative();
                adm_ = nullptr;
            });
        } else {
            adm_->RegisterAudioCallback(nullptr);
            static_cast<PlayoutOnlyAudioDeviceModule*>(adm_.get())
                ->ShutdownNative();
            adm_ = nullptr;
        }
    }

    if (signaling_thread_) {
        signaling_thread_->BlockingCall([]() {});
    }
    if (worker_thread_) {
        worker_thread_->BlockingCall([]() {});
    }
    if (network_thread_) {
        network_thread_->BlockingCall([]() {});
    }

    if (signaling_thread_) {
        signaling_thread_->Stop();
        signaling_thread_.reset();
    }
    if (worker_thread_) {
        worker_thread_->Stop();
        worker_thread_.reset();
    }
    if (network_thread_) {
        network_thread_->Stop();
        network_thread_.reset();
    }

    if (ssl_initialized_) webrtc::CleanupSSL();
    ssl_initialized_ = false;
    initialized_ = false;
    playout_device_selected_ = false;
    playout_device_index_ = 0;
    recording_device_selected_ = false;
    recording_device_index_ = 0;
    os_managed_audio_routing_ = false;
    host_audio_session_active_.store(true, std::memory_order_release);
#if !defined(_WIN32)
    playout_device_identity_.reset();
    recording_device_identity_.reset();
    playout_device_is_default_ = true;
    recording_device_is_default_ = true;
#endif
    EmitRtcLifecycle(diagnostic::RtcStatus::Stopped);
}

using CreateSdpCompletion = CancellableExecutorCallback<std::string, std::string>;
using SetSdpCompletion = CancellableExecutorCallback<std::string>;

// All state reads are on the WebRTC signaling thread, at the actual call/callback.
diagnostic::SdpState SdpStateOf(webrtc::PeerConnectionInterface* pc) {
    using P = webrtc::PeerConnectionInterface;
    using S = diagnostic::SdpState;
    switch (pc->signaling_state()) {
    case P::kStable: return S::Stable;
    case P::kHaveLocalOffer: return S::HaveLocalOffer;
    case P::kHaveLocalPrAnswer: return S::HaveLocalPranswer;
    case P::kHaveRemoteOffer: return S::HaveRemoteOffer;
    case P::kHaveRemotePrAnswer: return S::HaveRemotePranswer;
    case P::kClosed: return S::Closed;
    }
    return S::Unknown;
}

class RtcSdpOperation final {
public:
    RtcSdpOperation(webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc,
                    std::shared_ptr<diagnostic::SdpNegotiationTrace> trace,
                    diagnostic::SdpAction action,
                    diagnostic::SdpDescription description = diagnostic::SdpDescription::Unknown)
        : pc_(std::move(pc)), trace_(std::move(trace)), action_(action), description_(description), before_(SdpStateOf(pc_.get())) {
        if (trace_) trace_->Record(action_, diagnostic::SdpPhase::Started,
            before_, before_, diagnostic::SdpReason::None, 0, diagnostic::ThreadRole::Rtc, description_);
    }
    void Complete(diagnostic::SdpPhase phase, diagnostic::SdpReason reason = diagnostic::SdpReason::None,
                  int error = 0) {
        if (!trace_) return;
        trace_->Record(action_, phase, before_, SdpStateOf(pc_.get()), reason, error,
            diagnostic::ThreadRole::Rtc, description_);
        if (phase == diagnostic::SdpPhase::Failed)
            trace_->Finish(diagnostic::Outcome::Failure, reason);
        if (phase == diagnostic::SdpPhase::Rejected)
            trace_->Finish(diagnostic::Outcome::Cancelled, reason);
    }
    bool traced() const { return bool(trace_); }
private:
    const webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc_;
    const std::shared_ptr<diagnostic::SdpNegotiationTrace> trace_;
    const diagnostic::SdpAction action_;
    const diagnostic::SdpDescription description_;
    const diagnostic::SdpState before_;
};

class CreateSdpObserverProxy : public webrtc::CreateSessionDescriptionObserver {
public:
    static webrtc::scoped_refptr<CreateSdpObserverProxy> Create(
        std::shared_ptr<CreateSdpCompletion> completion,
        diagnostic::Stage stage, std::shared_ptr<RtcSdpOperation> operation) {
        return webrtc::make_ref_counted<CreateSdpObserverProxy>(
            std::move(completion), stage, std::move(operation));
    }

    CreateSdpObserverProxy(
        std::shared_ptr<CreateSdpCompletion> completion,
        diagnostic::Stage stage, std::shared_ptr<RtcSdpOperation> operation)
        : completion_(std::move(completion)), stage_(stage), operation_(std::move(operation)) {}

    void OnSuccess(webrtc::SessionDescriptionInterface* desc) override {
        const bool pending = completion_->pending();
        operation_->Complete(pending ? diagnostic::SdpPhase::Completed : diagnostic::SdpPhase::Rejected,
            pending ? diagnostic::SdpReason::None : diagnostic::SdpReason::GenerationExpired);
        std::string sdp;
        desc->ToString(&sdp);
        delete desc;
        completion_->Complete(std::move(sdp), "");
    }

    void OnFailure(webrtc::RTCError error) override {
        const bool pending = completion_->pending();
        operation_->Complete(pending ? diagnostic::SdpPhase::Failed : diagnostic::SdpPhase::Rejected,
            pending ? diagnostic::SdpReason::RtcError : diagnostic::SdpReason::GenerationExpired,
            static_cast<int>(error.type()));
        diagnostic::Event event;
        event.kind = diagnostic::EventKind::RtcSdpFailed;
        event.thread_role = diagnostic::ThreadRole::Rtc;
        event.stage = stage_;
        event.error_layer = diagnostic::ErrorLayer::Rtc;
        event.rtc_error_type = static_cast<int>(error.type());
        if (!operation_->traced()) diagnostic::EmitBusinessEvent(event);
        std::string err_msg = error.message();
        completion_->Complete("", std::move(err_msg));
    }

private:
    std::shared_ptr<CreateSdpCompletion> completion_;
    diagnostic::Stage stage_;
    std::shared_ptr<RtcSdpOperation> operation_;
};

class SetSdpObserverProxy : public webrtc::SetSessionDescriptionObserver {
public:
    static webrtc::scoped_refptr<SetSdpObserverProxy> Create(
        std::shared_ptr<SetSdpCompletion> completion,
        diagnostic::Stage stage, std::shared_ptr<RtcSdpOperation> operation) {
        return webrtc::make_ref_counted<SetSdpObserverProxy>(
            std::move(completion), stage, std::move(operation));
    }

    SetSdpObserverProxy(
        std::shared_ptr<SetSdpCompletion> completion,
        diagnostic::Stage stage, std::shared_ptr<RtcSdpOperation> operation)
        : completion_(std::move(completion)), stage_(stage), operation_(std::move(operation)) {}

    void OnSuccess() override {
        const bool pending = completion_->pending();
        operation_->Complete(pending ? diagnostic::SdpPhase::Completed : diagnostic::SdpPhase::Rejected,
            pending ? diagnostic::SdpReason::None : diagnostic::SdpReason::GenerationExpired);
        completion_->Complete("");
    }

    void OnFailure(webrtc::RTCError error) override {
        const bool pending = completion_->pending();
        operation_->Complete(pending ? diagnostic::SdpPhase::Failed : diagnostic::SdpPhase::Rejected,
            pending ? diagnostic::SdpReason::RtcError : diagnostic::SdpReason::GenerationExpired,
            static_cast<int>(error.type()));
        diagnostic::Event event;
        event.kind = diagnostic::EventKind::RtcSdpFailed;
        event.thread_role = diagnostic::ThreadRole::Rtc;
        event.stage = stage_;
        event.error_layer = diagnostic::ErrorLayer::Rtc;
        event.rtc_error_type = static_cast<int>(error.type());
        if (!operation_->traced()) diagnostic::EmitBusinessEvent(event);
        std::string err_msg = error.message();
        completion_->Complete(std::move(err_msg));
    }

private:
    std::shared_ptr<SetSdpCompletion> completion_;
    diagnostic::Stage stage_;
    std::shared_ptr<RtcSdpOperation> operation_;
};

void WebRTCManager::CreateOffer(
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc,
    asio::any_io_executor executor,
    std::function<void(const std::string& sdp, const std::string& error)> callback,
    bool ice_restart,
    std::shared_ptr<ExecutorCallbackGate> callback_gate,
    std::shared_ptr<diagnostic::SdpNegotiationTrace> trace) {
    if (!callback_gate) callback_gate = std::make_shared<ExecutorCallbackGate>(executor);
    auto completion = CreateSdpCompletion::Create(
        std::move(callback_gate), std::move(callback), "", "operation cancelled");
    
    struct TaskParams {
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc;
        std::shared_ptr<CreateSdpCompletion> completion;
        std::shared_ptr<diagnostic::SdpNegotiationTrace> trace;
        bool ice_restart;
    };
    auto* p = new TaskParams{pc, std::move(completion), std::move(trace), ice_restart};
    // Keep the cross-library task capture pointer-only, as in the existing ABI boundary.
    signaling_thread_->PostTask([p]() {
        std::unique_ptr<TaskParams> owned(p);
        const auto& trace = p->trace;
        if (!p->completion->pending()) {
            if (trace) {
                trace->Record(diagnostic::SdpAction::CreateOffer, diagnostic::SdpPhase::Rejected,
                    diagnostic::SdpState::Unknown, diagnostic::SdpState::Unknown,
                    diagnostic::SdpReason::GenerationExpired, 0, diagnostic::ThreadRole::Rtc);
                trace->Finish(diagnostic::Outcome::Cancelled, diagnostic::SdpReason::GenerationExpired);
            }
            return;
        }
        auto operation = std::make_shared<RtcSdpOperation>(p->pc, trace, diagnostic::SdpAction::CreateOffer);
        auto observer = CreateSdpObserverProxy::Create(
            p->completion, diagnostic::Stage::CreateOffer, operation);
        webrtc::PeerConnectionInterface::RTCOfferAnswerOptions options;
        options.ice_restart = p->ice_restart;
        p->pc->CreateOffer(observer.get(), options);
    });
}

void WebRTCManager::CreateAnswer(
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc,
    asio::any_io_executor executor,
    std::function<void(const std::string& sdp, const std::string& error)> callback,
    std::shared_ptr<ExecutorCallbackGate> callback_gate,
    std::shared_ptr<diagnostic::SdpNegotiationTrace> trace) {
    if (!callback_gate) callback_gate = std::make_shared<ExecutorCallbackGate>(executor);
    auto completion = CreateSdpCompletion::Create(
        std::move(callback_gate), std::move(callback), "", "operation cancelled");
    
    struct TaskParams {
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc;
        std::shared_ptr<CreateSdpCompletion> completion;
        std::shared_ptr<diagnostic::SdpNegotiationTrace> trace;
    };
    auto* p = new TaskParams{pc, std::move(completion), std::move(trace)};
    // Keep the cross-library task capture pointer-only, as in the existing ABI boundary.
    signaling_thread_->PostTask([p]() {
        std::unique_ptr<TaskParams> owned(p);
        const auto& trace = p->trace;
        if (!p->completion->pending()) {
            if (trace) {
                trace->Record(diagnostic::SdpAction::CreateAnswer, diagnostic::SdpPhase::Rejected,
                    diagnostic::SdpState::Unknown, diagnostic::SdpState::Unknown,
                    diagnostic::SdpReason::GenerationExpired, 0, diagnostic::ThreadRole::Rtc);
                trace->Finish(diagnostic::Outcome::Cancelled, diagnostic::SdpReason::GenerationExpired);
            }
            return;
        }
        auto operation = std::make_shared<RtcSdpOperation>(p->pc, trace, diagnostic::SdpAction::CreateAnswer);
        auto observer = CreateSdpObserverProxy::Create(
            p->completion, diagnostic::Stage::CreateAnswer, operation);
        webrtc::PeerConnectionInterface::RTCOfferAnswerOptions options;
        p->pc->CreateAnswer(observer.get(), options);
    });
}

namespace detail {

std::string PreserveLocallyPausedSimulcastRidsInAnswerSdp(
    std::string_view local_offer_sdp,
    const std::string& remote_answer_sdp) {
    if (remote_answer_sdp.find("a=simulcast:") == std::string::npos ||
        local_offer_sdp.find("a=simulcast:") == std::string_view::npos ||
        local_offer_sdp.find('~') == std::string_view::npos) {
        return remote_answer_sdp;
    }

    auto split_tokens = [](std::string_view text) {
        std::vector<std::string_view> tokens;
        size_t pos = 0;
        while (pos < text.size()) {
            while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t')) ++pos;
            const size_t start = pos;
            while (pos < text.size() && text[pos] != ' ' && text[pos] != '\t') ++pos;
            if (pos > start) tokens.push_back(text.substr(start, pos - start));
        }
        return tokens;
    };

    auto strip_cr = [](std::string_view line) {
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        return line;
    };

    std::map<std::string, std::vector<std::string>> paused_by_mid;
    {
        std::string current_mid;
        std::vector<std::string> current_paused;
        bool in_media = false;
        auto flush_block = [&]() {
            if (in_media && !current_mid.empty() && !current_paused.empty()) {
                auto& dst = paused_by_mid[current_mid];
                for (const auto& rid : current_paused) {
                    if (std::find(dst.begin(), dst.end(), rid) == dst.end()) {
                        dst.push_back(rid);
                    }
                }
            }
            current_mid.clear();
            current_paused.clear();
        };

        size_t line_start = 0;
        while (line_start < local_offer_sdp.size()) {
            const size_t nl = local_offer_sdp.find('\n', line_start);
            const size_t line_end = (nl == std::string_view::npos) ? local_offer_sdp.size() : nl;
            const std::string_view line = strip_cr(local_offer_sdp.substr(line_start, line_end - line_start));
            line_start = (nl == std::string_view::npos) ? local_offer_sdp.size() : (nl + 1);

            if (line.starts_with("m=")) {
                flush_block();
                in_media = true;
                continue;
            }
            if (!in_media) continue;
            if (line.starts_with("a=mid:")) {
                current_mid = std::string(line.substr(6));
            } else if (line.starts_with("a=simulcast:")) {
                const auto tokens = split_tokens(line.substr(12));
                for (size_t i = 0; i + 1 < tokens.size(); i += 2) {
                    if (tokens[i] != "send") continue;
                    const std::string_view list = tokens[i + 1];
                    size_t pos = 0;
                    while (pos < list.size()) {
                        size_t next = list.find_first_of(";,", pos);
                        if (next == std::string_view::npos) next = list.size();
                        const std::string_view item = list.substr(pos, next - pos);
                        if (item.size() > 1 && item[0] == '~') {
                            current_paused.emplace_back(item.substr(1));
                        }
                        pos = (next == list.size()) ? list.size() : (next + 1);
                    }
                }
            }
        }
        flush_block();
    }

    if (paused_by_mid.empty()) {
        return remote_answer_sdp;
    }

    std::vector<std::string_view> blocks;
    {
        size_t block_start = 0;
        size_t pos = 0;
        while (pos < remote_answer_sdp.size()) {
            const size_t nl = remote_answer_sdp.find('\n', pos);
            const size_t line_end = (nl == std::string_view::npos) ? remote_answer_sdp.size() : nl;
            const std::string_view line = std::string_view(remote_answer_sdp).substr(pos, line_end - pos);
            if (pos > block_start && line.starts_with("m=")) {
                blocks.push_back(std::string_view(remote_answer_sdp).substr(block_start, pos - block_start));
                block_start = pos;
            }
            pos = (nl == std::string_view::npos) ? remote_answer_sdp.size() : (nl + 1);
        }
        if (block_start < remote_answer_sdp.size()) {
            blocks.push_back(std::string_view(remote_answer_sdp).substr(block_start));
        }
    }

    bool modified = false;
    std::string out;
    out.reserve(remote_answer_sdp.size() + 32);

    for (const std::string_view block : blocks) {
        if (!block.starts_with("m=")) {
            out.append(block);
            continue;
        }
        std::string mid;
        size_t pos = 0;
        while (pos < block.size()) {
            const size_t nl = block.find('\n', pos);
            const size_t line_end = (nl == std::string_view::npos) ? block.size() : nl;
            const std::string_view line = strip_cr(block.substr(pos, line_end - pos));
            pos = (nl == std::string_view::npos) ? block.size() : (nl + 1);
            if (line.starts_with("a=mid:")) {
                mid = std::string(line.substr(6));
                break;
            }
        }
        const auto it = paused_by_mid.find(mid);
        if (it == paused_by_mid.end()) {
            out.append(block);
            continue;
        }
        const auto& paused_rids = it->second;

        pos = 0;
        while (pos < block.size()) {
            const size_t nl = block.find('\n', pos);
            const size_t raw_end = (nl == std::string_view::npos) ? block.size() : (nl + 1);
            const std::string_view raw_line = block.substr(pos, raw_end - pos);
            pos = raw_end;

            std::string_view body = raw_line;
            std::string_view eol;
            if (body.ends_with("\r\n")) {
                eol = "\r\n";
                body.remove_suffix(2);
            } else if (body.ends_with("\n")) {
                eol = "\n";
                body.remove_suffix(1);
            } else if (body.ends_with("\r")) {
                eol = "\r";
                body.remove_suffix(1);
            }

            if (!body.starts_with("a=simulcast:")) {
                out.append(raw_line);
                continue;
            }

            const auto tokens = split_tokens(body.substr(12));
            if (tokens.size() != 2 && tokens.size() != 4) {
                out.append(raw_line);
                continue;
            }

            std::string rebuilt = "a=simulcast:";
            bool line_changed = false;
            for (size_t i = 0; i < tokens.size(); ++i) {
                if (i > 0) rebuilt.push_back(' ');
                if (i > 0 && tokens[i - 1] == "recv") {
                    const std::string_view list = tokens[i];
                    size_t lpos = 0;
                    while (lpos < list.size()) {
                        size_t sep = list.find_first_of(";,", lpos);
                        const bool has_sep = (sep != std::string_view::npos);
                        if (!has_sep) sep = list.size();
                        const std::string_view item = list.substr(lpos, sep - lpos);
                        if (!item.empty() && item[0] != '~' &&
                            std::find(paused_rids.begin(), paused_rids.end(), std::string(item)) != paused_rids.end()) {
                            rebuilt.push_back('~');
                            line_changed = true;
                        }
                        rebuilt.append(item);
                        if (has_sep) rebuilt.push_back(list[sep]);
                        lpos = has_sep ? (sep + 1) : list.size();
                    }
                } else {
                    rebuilt.append(tokens[i]);
                }
            }
            if (line_changed) {
                modified = true;
                out.append(rebuilt);
                out.append(eol);
            } else {
                out.append(raw_line);
            }
        }
    }

    return modified ? out : remote_answer_sdp;
}

} // namespace detail

void WebRTCManager::SetRemoteDescription(
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc,
    const std::string& type,
    const std::string& sdp,
    asio::any_io_executor executor,
    std::function<void(const std::string& error)> callback,
    std::shared_ptr<ExecutorCallbackGate> callback_gate,
    std::shared_ptr<diagnostic::SdpNegotiationTrace> trace) {
    if (!callback_gate) callback_gate = std::make_shared<ExecutorCallbackGate>(executor);
    auto completion = SetSdpCompletion::Create(
        std::move(callback_gate), std::move(callback), "operation cancelled");
    
    struct TaskParams {
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc;
        std::string type;
        std::string sdp;
        std::shared_ptr<SetSdpCompletion> completion;
        std::shared_ptr<diagnostic::SdpNegotiationTrace> trace;
    };
    auto* p = new TaskParams{pc, type, sdp, std::move(completion), std::move(trace)};
    // Keep the cross-library task capture pointer-only, as in the existing ABI boundary.
    signaling_thread_->PostTask([p]() {
        std::unique_ptr<TaskParams> owned(p);
        const auto& trace = p->trace;
        if (!p->completion->pending()) {
            if (trace) {
                trace->Record(diagnostic::SdpAction::SetRemote, diagnostic::SdpPhase::Rejected,
                    diagnostic::SdpState::Unknown, diagnostic::SdpState::Unknown,
                    diagnostic::SdpReason::GenerationExpired, 0, diagnostic::ThreadRole::Rtc);
                trace->Finish(diagnostic::Outcome::Cancelled, diagnostic::SdpReason::GenerationExpired);
            }
            return;
        }
        auto operation = std::make_shared<RtcSdpOperation>(p->pc, trace, diagnostic::SdpAction::SetRemote,
            p->type == "answer" ? diagnostic::SdpDescription::Answer : diagnostic::SdpDescription::Offer);
        webrtc::SdpParseError err;
        webrtc::SdpType sdp_type = (p->type == "answer") ? webrtc::SdpType::kAnswer : webrtc::SdpType::kOffer;
        std::string effective_sdp = p->sdp;
        if (sdp_type == webrtc::SdpType::kAnswer && p->pc) {
            const auto* local_desc = p->pc->pending_local_description()
                ? p->pc->pending_local_description()
                : p->pc->local_description();
            std::string local_sdp;
            if (local_desc && local_desc->ToString(&local_sdp)) {
                effective_sdp = detail::PreserveLocallyPausedSimulcastRidsInAnswerSdp(
                    local_sdp, p->sdp);
            }
        }
        std::unique_ptr<webrtc::SessionDescriptionInterface> session_desc =
            webrtc::CreateSessionDescription(sdp_type, effective_sdp, &err);
        
        if (!session_desc) {
            operation->Complete(diagnostic::SdpPhase::Failed, diagnostic::SdpReason::ParseError);
            std::string err_msg = err.description;
            p->completion->Complete(std::move(err_msg));
            return;
        }

        auto observer = SetSdpObserverProxy::Create(
            p->completion, diagnostic::Stage::SetRemoteDescription, operation);
        p->pc->SetRemoteDescription(observer.get(), session_desc.release());
    });
}

void WebRTCManager::SetLocalDescription(
    webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc,
    const std::string& type,
    const std::string& sdp,
    asio::any_io_executor executor,
    std::function<void(const std::string& error)> callback,
    std::shared_ptr<ExecutorCallbackGate> callback_gate,
    std::shared_ptr<diagnostic::SdpNegotiationTrace> trace) {
    if (!callback_gate) callback_gate = std::make_shared<ExecutorCallbackGate>(executor);
    auto completion = SetSdpCompletion::Create(
        std::move(callback_gate), std::move(callback), "operation cancelled");
    
    struct TaskParams {
        webrtc::scoped_refptr<webrtc::PeerConnectionInterface> pc;
        std::string type;
        std::string sdp;
        std::shared_ptr<SetSdpCompletion> completion;
        std::shared_ptr<diagnostic::SdpNegotiationTrace> trace;
    };
    auto* p = new TaskParams{pc, type, sdp, std::move(completion), std::move(trace)};
    // Keep the cross-library task capture pointer-only, as in the existing ABI boundary.
    signaling_thread_->PostTask([p]() {
        std::unique_ptr<TaskParams> owned(p);
        const auto& trace = p->trace;
        if (!p->completion->pending()) {
            if (trace) {
                trace->Record(diagnostic::SdpAction::SetLocal, diagnostic::SdpPhase::Rejected,
                    diagnostic::SdpState::Unknown, diagnostic::SdpState::Unknown,
                    diagnostic::SdpReason::GenerationExpired, 0, diagnostic::ThreadRole::Rtc);
                trace->Finish(diagnostic::Outcome::Cancelled, diagnostic::SdpReason::GenerationExpired);
            }
            return;
        }
        auto operation = std::make_shared<RtcSdpOperation>(p->pc, trace, diagnostic::SdpAction::SetLocal,
            p->type == "answer" ? diagnostic::SdpDescription::Answer : diagnostic::SdpDescription::Offer);
        webrtc::SdpParseError err;
        webrtc::SdpType sdp_type = (p->type == "answer") ? webrtc::SdpType::kAnswer : webrtc::SdpType::kOffer;
        std::unique_ptr<webrtc::SessionDescriptionInterface> session_desc =
            webrtc::CreateSessionDescription(sdp_type, p->sdp, &err);
        
        if (!session_desc) {
            operation->Complete(diagnostic::SdpPhase::Failed, diagnostic::SdpReason::ParseError);
            std::string err_msg = err.description;
            p->completion->Complete(std::move(err_msg));
            return;
        }

        auto observer = SetSdpObserverProxy::Create(
            p->completion, diagnostic::Stage::SetLocalDescription, operation);
        p->pc->SetLocalDescription(observer.get(), session_desc.release());
    });
}

void WebRTCManager::SetApmProcessor(std::shared_ptr<AudioApmProcessor> processor) {
    std::lock_guard<std::mutex> lock(apm_mutex_);
    apm_processor_ = std::move(processor);
}

std::shared_ptr<AudioApmProcessor> WebRTCManager::apm_processor() const {
    std::lock_guard<std::mutex> lock(apm_mutex_);
    return apm_processor_;
}

void WebRTCManager::ResetApmProcessor() {
    auto apm = apm_processor();
    if (apm) {
        apm->Reset();
    }
#if !defined(_WIN32)
    std::lock_guard<std::mutex> apm_lock(engine_apm_mutex_);
    if (engine_uplink_suppressor_) {
        engine_uplink_suppressor_->Reset();
    }
    ApplyNativeUplinkApmConfigLocked();
#endif
}

void WebRTCManager::ConfigureNativeUplinkAudioProcessing(const ApmConfig& config) {
#if defined(_WIN32)
    if (auto apm = apm_processor()) {
        apm->ApplyConfig(config);
    }
#else
    std::lock_guard<std::mutex> apm_lock(engine_apm_mutex_);
    engine_apm_config_ = config;
    if (engine_uplink_suppressor_) {
        UplinkNoiseSuppressionConfig ns_cfg;
        ns_cfg.mode = config.enable_ans ? config.ns_mode : NoiseSuppressionMode::Off;
        ns_cfg.plugin_module_id = config.ai_filter_module_id;
        ns_cfg.plugin_library_path = config.ai_filter_library_path;
        ns_cfg.plugin_options_json = config.ai_filter_options_json.empty()
            ? std::string("{}")
            : config.ai_filter_options_json;
        engine_uplink_suppressor_->Configure(ns_cfg);
    }
    ApplyNativeUplinkApmConfigLocked();
#endif
}

UplinkNoiseSuppressionStatus WebRTCManager::GetNativeUplinkNoiseSuppressionStatus() const {
#if defined(_WIN32)
    if (auto apm = apm_processor()) {
        return apm->GetNoiseSuppressionStatus();
    }
    return ProbeAiNoiseFilterAvailability();
#else
    std::lock_guard<std::mutex> apm_lock(engine_apm_mutex_);
    if (engine_uplink_suppressor_) {
        return engine_uplink_suppressor_->status();
    }
    return ProbeAiNoiseFilterAvailability(
        engine_apm_config_.ai_filter_module_id,
        engine_apm_config_.ai_filter_library_path);
#endif
}

#if !defined(_WIN32)
void WebRTCManager::ApplyNativeUplinkApmConfigLocked() {
    if (!engine_apm_) {
        return;
    }
    const bool use_ai_plugin = engine_apm_config_.enable_ans &&
        engine_apm_config_.ns_mode == NoiseSuppressionMode::AiEnhanced &&
        engine_uplink_suppressor_ &&
        engine_uplink_suppressor_->status().active_backend == ActiveNoiseSuppressionBackend::AiFilterPlugin;

    webrtc::AudioProcessing::Config apm_cfg = engine_apm_->GetConfig();
    apm_cfg.echo_canceller.enabled = engine_apm_config_.enable_aec;
    apm_cfg.echo_canceller.mobile_mode = false;
    if (!engine_apm_config_.enable_ans || engine_apm_config_.ns_mode == NoiseSuppressionMode::Off) {
        apm_cfg.noise_suppression.enabled = false;
    } else if (engine_apm_config_.ns_mode == NoiseSuppressionMode::AiEnhanced) {
        if (use_ai_plugin) {
            apm_cfg.noise_suppression.enabled = false;
        } else {
            apm_cfg.noise_suppression.enabled = true;
            apm_cfg.noise_suppression.level = webrtc::AudioProcessing::Config::NoiseSuppression::kVeryHigh;
        }
    } else {
        apm_cfg.noise_suppression.enabled = true;
        apm_cfg.noise_suppression.level = webrtc::AudioProcessing::Config::NoiseSuppression::kHigh;
    }
    apm_cfg.gain_controller1.enabled = engine_apm_config_.enable_agc;
    apm_cfg.high_pass_filter.enabled = engine_apm_config_.enable_hpf;
    engine_apm_->ApplyConfig(apm_cfg);
}

void WebRTCManager::ScheduleNativeUplinkApmFallbackReapply() {
    if (!worker_thread_) {
        return;
    }
    worker_thread_->PostTask([this]() {
        std::lock_guard<std::mutex> apm_lock(engine_apm_mutex_);
        ApplyNativeUplinkApmConfigLocked();
    });
}
#endif

} // namespace livekit
