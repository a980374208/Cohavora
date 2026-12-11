// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "local_video_track.h"
#include "kernel/kernel_runtime.h"
#include "webrtc_manager.h"
#include "rtc_video_source.h"
#include "rtc/encoded_video_source.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <set>
#include <stdexcept>
#include <string_view>

namespace livekit {

namespace {

std::string CodecName(std::string_view codec) {
    std::string normalized;
    normalized.reserve(codec.size());
    for (unsigned char ch : codec) {
        if (!std::isspace(ch)) {
            normalized.push_back(static_cast<char>(std::tolower(ch)));
        }
    }
    constexpr std::string_view kVideoPrefix = "video/";
    if (normalized.rfind(kVideoPrefix, 0) == 0) {
        normalized.erase(0, kVideoPrefix.size());
    }
    return normalized;
}

void ApplyTrackSourcePublishRules(
    VideoPublishOptions& requested,
    TrackSource source_type,
    const std::shared_ptr<VideoSource>& source) {
    requested.source = source_type;
    if (auto encoded = std::dynamic_pointer_cast<EncodedVideoSource>(source)) {
        requested.video_encoder_backend = VideoEncoderBackend::PreEncoded;
        requested.pre_encoded_source_codec = encoded->codec_name();
        const auto normalized = CodecName(requested.video_codec);
        if (normalized.empty() || normalized == "auto" ||
            normalized == encoded->codec_name()) {
            requested.video_codec = encoded->codec_name();
        }
        requested.simulcast = false;
        requested.backup_codec.reset();
        requested.auto_backup_codec = false;
    } else {
        requested.pre_encoded_source_codec.clear();
        if (requested.video_encoder_backend != VideoEncoderBackend::PreEncoded &&
            CodecName(requested.video_codec).empty()) {
            requested.video_codec = "vp8";
        }
    }
}

std::string DesiredPreEncodedRegistrationCodec(const VideoPublishOptions& requested) {
    if (requested.video_encoder_backend != VideoEncoderBackend::PreEncoded &&
        requested.pre_encoded_source_codec.empty()) {
        return {};
    }
    if (!requested.pre_encoded_source_codec.empty()) {
        return CodecName(requested.pre_encoded_source_codec);
    }
    const auto normalized = CodecName(requested.video_codec);
    if (normalized == "auto") {
        return {};
    }
    return normalized;
}

} // namespace

LocalVideoTrack::LocalVideoTrack(const std::string& sid, const std::string& name, std::shared_ptr<VideoSource> source,
                                 TrackSource source_type,
                                 const VideoPublishOptions& options)
    : Track(sid, name, TrackKind::Video, source_type), source_(source) {
    const auto [w, h] = source_ ? source_->dimensions() : std::pair{1280, 720};
    requested_publish_options_ = options;
    ApplyTrackSourcePublishRules(requested_publish_options_, source_type, source_);
    UpdatePreEncodedRegistrationLocked(
        DesiredPreEncodedRegistrationCodec(requested_publish_options_));
    publish_options_ = ComputeMultiCodecSimulcastOptions(
        w, h, requested_publish_options_);
}

LocalVideoTrack::~LocalVideoTrack() {
    std::lock_guard lock(options_mutex_);
    UpdatePreEncodedRegistrationLocked({});
}

void LocalVideoTrack::UpdatePreEncodedRegistrationLocked(
    const std::string& desired_codec) noexcept {
    if (registered_pre_encoded_codec_ == desired_codec) {
        return;
    }
    if (!registered_pre_encoded_codec_.empty()) {
        detail::UnregisterActivePreEncodedCodec(registered_pre_encoded_codec_);
        registered_pre_encoded_codec_.clear();
    }
    if (!desired_codec.empty()) {
        detail::RegisterActivePreEncodedCodec(desired_codec);
        registered_pre_encoded_codec_ = desired_codec;
    }
}

void LocalVideoTrack::set_publish_options(const VideoPublishOptions& options) {
    std::lock_guard lock(options_mutex_);
    ++publish_options_revision_;
    requested_publish_options_ = options;
    ApplyTrackSourcePublishRules(requested_publish_options_, Track::source(), source_);
    UpdatePreEncodedRegistrationLocked(
        DesiredPreEncodedRegistrationCodec(requested_publish_options_));
    const auto [width, height] = source_ ? source_->dimensions() : std::pair{1280,720};
    publish_options_ = ComputeMultiCodecSimulcastOptions(
        width, height, requested_publish_options_);
}

void LocalVideoTrack::SetScreenShareProfile(ScreenShareFrameProfile profile) {
    if (Track::source() != TrackSource::ScreenShareVideo || !profile.quality.valid() ||
        profile.width < 2 || profile.height < 2) throw std::invalid_argument("invalid screen profile");
    std::lock_guard lock(options_mutex_);
    ++publish_options_revision_;
    screen_profile_ = profile;
    requested_publish_options_.screen_share_fps = profile.quality.fps;
    publish_options_ = ComputeMultiCodecSimulcastOptions(profile.width, profile.height, requested_publish_options_);
}

VideoFrameDiagnostics LocalVideoTrack::frame_diagnostics() const noexcept {
    webrtc::scoped_refptr<RtcVideoSource> rtc_source;
    {
        std::lock_guard lock(rtc_source_mutex_);
        rtc_source = rtc_source_;
    }
    // No WebRTC thread hop is needed to read the bridge's counters.
    if (rtc_source) return rtc_source->frame_diagnostics();
    VideoFrameDiagnostics result;
    result.source_available = static_cast<bool>(source_);
    if (source_) result.source_frames = source_->captured_frame_count();
    return result;
}

void LocalVideoTrack::set_rtc_source_for_diagnostics(webrtc::scoped_refptr<RtcVideoSource> source) {
    std::shared_ptr<telemetry::LocalVideoActivityProbe> telemetry_probe;
    webrtc::scoped_refptr<RtcVideoSource> installed;
    {
        std::lock_guard lock(rtc_source_mutex_);
        rtc_source_.swap(source);
        installed = rtc_source_;
        telemetry_probe = publish_telemetry_probe_;
    }
    if (installed) installed->SetTelemetryProbe(std::move(telemetry_probe));
    // Release a replaced source outside the lock: disconnect can wait for a
    // frame already being delivered to WebRTC.
}

webrtc::scoped_refptr<RtcVideoSource> LocalVideoTrack::rtc_source() const {
    std::lock_guard lock(rtc_source_mutex_);
    return rtc_source_;
}

void LocalVideoTrack::set_publish_telemetry_probe(
    std::shared_ptr<telemetry::LocalVideoActivityProbe> probe) {
    webrtc::scoped_refptr<RtcVideoSource> source;
    {
        std::lock_guard lock(rtc_source_mutex_);
        publish_telemetry_probe_ = probe;
        source = rtc_source_;
    }
    if (source) source->SetTelemetryProbe(std::move(probe));
}

namespace {

// Default encoding policy from client-sdk-cpp's Rust core:
// livekit/src/room/options.rs @ a0c91f5ae2309f3911c4a5d5843f385e6f20846a.
// Presets choose bitrate/fps and lower layers; the top layer keeps source size.
constexpr VideoPreset kCamera169[] = {
    {160, 90, 90000, 15}, {320, 180, 160000, 15},
    {384, 216, 180000, 15}, {640, 360, 450000, 20},
    {960, 540, 800000, 25}, {1280, 720, 1700000, 30},
    {1920, 1080, 3000000, 30}, {2560, 1440, 5000000, 30},
    {3840, 2160, 8000000, 30},
};
constexpr VideoPreset kCamera43[] = {
    {160, 120, 80000, 15}, {240, 180, 100000, 15},
    {320, 240, 150000, 15}, {480, 360, 225000, 20},
    {640, 480, 300000, 20}, {720, 540, 450000, 25},
    {960, 720, 1500000, 30}, {1440, 1080, 2500000, 30},
    {1920, 1440, 3500000, 30},
};
constexpr VideoPreset kScreenShare[] = {
    // Legacy SDK bitrate baseline at 15 FPS; screen_share_fps explicitly
    // scales the application budget and frame-rate cap.
    {640, 360, 500000, 15}, {1280, 720, 1000000, 15},
    {1920, 1080, 1500000, 15}, {3840, 2160, 3000000, 15},
};

template <size_t N>
VideoPreset EncodingPreset(const VideoPreset (&presets)[N], int size) {
    for (const auto& preset : presets) {
        // Rust uses a strict > here, including at exact preset boundaries.
        if (preset.width > size) return preset;
    }
    return presets[N - 1];
}

std::set<std::string> CodecSet(const std::vector<std::string>& codecs) {
    std::set<std::string> result;
    for (const auto& codec : codecs) {
        const auto normalized = CodecName(codec);
        if (!normalized.empty()) result.insert(normalized);
    }
    return result;
}

} // namespace

VideoPublishOptions LocalVideoTrack::ComputeSimulcastOptions(int width, int height, const VideoPublishOptions& input_options) {
    VideoPublishOptions opts = input_options;
    const bool is_pre_encoded =
        opts.video_encoder_backend == VideoEncoderBackend::PreEncoded ||
        !opts.pre_encoded_source_codec.empty();
    if (!is_pre_encoded && CodecName(opts.video_codec).empty()) {
        opts.video_codec = "vp8";
    }
    const auto codec = CodecName(opts.video_codec);
    const auto pre_encoded_src_codec = CodecName(opts.pre_encoded_source_codec);
    const bool has_pre_encoded_conflict =
        !pre_encoded_src_codec.empty() && !codec.empty() &&
        codec != "auto" && codec != pre_encoded_src_codec;
    if (is_pre_encoded) {
        opts.video_encoder_backend = VideoEncoderBackend::PreEncoded;
        opts.simulcast = false;
        opts.backup_codec.reset();
        opts.auto_backup_codec = false;
        if (codec != "h265") {
            opts.scalability_mode.clear();
        }
    }
    if (codec == "h265" && !has_pre_encoded_conflict) {
        if (!opts.scalability_mode.empty() && opts.scalability_mode != "L1T1")
            throw std::invalid_argument("H265 supports only SRST/L1T1");
        // The HEVC backend accepts one spatial/temporal stream. Converge the
        // RTP topology before Room creates its send encodings, including calls
        // made before the local/server codec intersection is known.
        opts.simulcast = false;
        opts.scalability_mode = "L1T1";
    }
    if (width <= 0 || height <= 0) {
        width = 1280;
        height = 720;
    }

    const int max_size = std::max(width, height);
    const int min_size = std::min(width, height);
    const float aspect = static_cast<float>(max_size) / min_size;
    const bool is_16_9 = std::abs(aspect - 16.0f / 9.0f) < std::abs(aspect - 4.0f / 3.0f);
    const bool screenshare = opts.source == TrackSource::ScreenShareVideo;
    auto original = screenshare ? EncodingPreset(kScreenShare, max_size)
        : (is_16_9 ? EncodingPreset(kCamera169, max_size) : EncodingPreset(kCamera43, max_size));
    original.width = width;
    original.height = height;
    if (screenshare && opts.screen_share_fps != 0) {
        if (opts.screen_share_fps != 15 && opts.screen_share_fps != 20 && opts.screen_share_fps != 30)
            throw std::invalid_argument("invalid screen frame rate");
        // Interpolate by actual pixels so portrait/ultrawide/small sources do
        // not inherit the next larger preset's bitrate solely from one edge.
        constexpr std::pair<int64_t,int64_t> anchors[] = {
            {0,150000}, {640LL*360,500000}, {1280LL*720,1000000},
            {1920LL*1080,2000000}, {2560LL*1440,3500000}, {3840LL*2160,6000000}};
        const int64_t pixels = int64_t(width) * height;
        int64_t bitrate = anchors[5].second;
        for (size_t i = 1; i < std::size(anchors); ++i) if (pixels <= anchors[i].first) {
            const auto [low_pixels, low_rate] = anchors[i-1];
            const auto [high_pixels, high_rate] = anchors[i];
            bitrate = low_rate + (high_rate-low_rate)*(pixels-low_pixels)/(high_pixels-low_pixels);
            break;
        }
        original.max_bitrate_bps = int(std::min<int64_t>(12000000, bitrate * opts.screen_share_fps / 15));
        original.max_fps = opts.screen_share_fps;
    }
    // VP8 ScreenshareLayers caches its target FPS at construction. Reserve
    // the supported ceiling so a same-size 15/20 -> 30 change does not remain
    // capped at the old rate. Capture cadence still enforces the user target.
    if (screenshare && opts.screen_share_fps > 0 && codec == "vp8") original.max_fps = 30;
    // The reference adjusts only the source encoding, not the lower presets.
    if (codec == "av1") {
        original.max_bitrate_bps = static_cast<int>(static_cast<float>(original.max_bitrate_bps) * 0.7f);
    } else if (codec == "vp9") {
        original.max_bitrate_bps = static_cast<int>(static_cast<float>(original.max_bitrate_bps) * 0.85f);
    }

    // Keep the Rust low-to-high preset order until RID assignment is complete.
    // An explicit SVC mode uses one RTP encoding; codecs do not imply a mode.
    std::vector<VideoPreset> presets;
    if (opts.simulcast && opts.scalability_mode.empty() && max_size >= 480) {
        if (screenshare) {
            const int target_fps = opts.screen_share_fps > 0 ? opts.screen_share_fps : original.max_fps;
            const int low_bitrate = std::max(150000,
                original.max_bitrate_bps / (4 * (target_fps / 3)));
            presets.push_back({width / 2, height / 2, low_bitrate, 3});
        } else {
            const auto& camera = is_16_9 ? kCamera169 : kCamera43;
            if (max_size >= 960) presets.push_back(camera[1]); // 180p
            presets.push_back(camera[3]); // 360p, also the lower of two layers
        }
    }
    presets.push_back(original);

    opts.layers.clear();
    constexpr char kRids[] = {'q', 'h', 'f'};
    for (size_t i = 0; i < presets.size(); ++i) {
        const auto& preset = presets[i];
        const double scale = std::max(1.0,
            static_cast<double>(min_size) / std::min(preset.width, preset.height));
        // Match WebRTC's ScaleResolutionDownBy rounding: truncation can hide
        // an odd runtime dimension from the hardware parameter preflight.
        opts.layers.push_back({static_cast<int>(std::round(width / scale)),
            static_cast<int>(std::round(height / scale)),
            preset.max_bitrate_bps, preset.max_fps, std::string(1, kRids[i]), scale});
    }
    // Match Rust into_rtp_encodings: f/h/q for three, h/q for two, q for one.
    std::reverse(opts.layers.begin(), opts.layers.end());
    return opts;
}

VideoPublishOptions LocalVideoTrack::ComputeMultiCodecSimulcastOptions(int width, int height, const VideoPublishOptions& input_options) {
    VideoPublishOptions opts = ComputeSimulcastOptions(width, height, input_options);

    const auto codec_lower = CodecName(opts.video_codec);

    SimulcastCodecSpec primary_spec;
    primary_spec.codec = opts.video_codec;
    primary_spec.scalability_mode = opts.scalability_mode;
    primary_spec.layers = opts.layers;
    opts.simulcast_codecs = { primary_spec };

    // When primary codec is advanced (AV1 or VP9) and backup codec is enabled, compute fallback codec layers (e.g. VP8 / H264)
    if (opts.simulcast && (codec_lower == "av1" || codec_lower == "vp9") && (opts.auto_backup_codec || opts.backup_codec.has_value())) {
        std::string backup_codec_name = opts.backup_codec.value_or("vp8");
        VideoPublishOptions backup_input = input_options;
        backup_input.video_codec = backup_codec_name;
        backup_input.scalability_mode = "";
        backup_input.backup_codec = std::nullopt;
        backup_input.auto_backup_codec = false;

        VideoPublishOptions backup_computed = ComputeSimulcastOptions(width, height, backup_input);
        SimulcastCodecSpec backup_spec;
        backup_spec.codec = backup_codec_name;
        backup_spec.layers = backup_computed.layers;
        opts.simulcast_codecs.push_back(backup_spec);
        opts.backup_codec = backup_codec_name;
    }

    return opts;
}

int LocalVideoTrack::SpatialLayersFromScalabilityMode(const std::string& mode) {
    if (mode.size() < 2 || (mode[0] != 'L' && mode[0] != 'l')) return 1;
    int layers = 0;
    for (size_t index = 1; index < mode.size(); ++index) {
        if (!std::isdigit(static_cast<unsigned char>(mode[index]))) break;
        layers = layers * 10 + (mode[index] - '0');
    }
    return std::max(1, layers);
}

std::vector<VideoLayerSetting> LocalVideoTrack::ComputeSignalLayers(
    const SimulcastCodecSpec& spec) {
    const int spatial_layers = SpatialLayersFromScalabilityMode(
        spec.scalability_mode);
    if (spatial_layers <= 1 || spec.layers.size() != 1) return spec.layers;

    const auto& source = spec.layers.front();
    std::vector<VideoLayerSetting> result;
    result.reserve(static_cast<size_t>(spatial_layers));
    for (int index = 0; index < spatial_layers; ++index) {
        const int scale = 1 << (spatial_layers - 1 - index);
        result.push_back({
            std::max(1, source.width / scale),
            std::max(1, source.height / scale),
            source.max_bitrate_bps / spatial_layers,
            source.max_fps,
            {},
            static_cast<double>(scale),
        });
    }
    return result;
}

ResolvedVideoPublishPlan LocalVideoTrack::ResolvePublishPlan(
    int width,
    int height,
    const VideoPublishOptions& requested_options,
    const std::vector<std::string>& local_sender_codecs,
    const std::vector<std::string>& server_enabled_codecs,
    bool prefer_hardware_h264) {
    ResolvedVideoPublishPlan plan;
    plan.requested = requested_options;
    plan.requested.preflight_h264_formats.clear();
    const bool is_pre_encoded =
        requested_options.video_encoder_backend == VideoEncoderBackend::PreEncoded ||
        !requested_options.pre_encoded_source_codec.empty();
    if (!is_pre_encoded && CodecName(plan.requested.video_codec).empty()) {
        plan.requested.video_codec = "vp8";
    }
    plan.requested_codec = CodecName(plan.requested.video_codec);
    if (plan.requested_codec.empty()) plan.requested_codec = "auto";

    const auto local = CodecSet(local_sender_codecs);
    const auto server = CodecSet(server_enabled_codecs);
    const auto allowed = [&](const std::string& codec) {
        return local.contains(codec) &&
            (server_enabled_codecs.empty() || server.contains(codec));
    };

    if (is_pre_encoded) {
        const auto source_codec = CodecName(requested_options.pre_encoded_source_codec);
        if (!source_codec.empty()) {
            if (plan.requested_codec == "auto") {
                plan.requested_codec = source_codec;
            } else if (plan.requested_codec != source_codec) {
                plan.error = "requested pre-encoded video_codec '" + plan.requested_codec +
                    "' conflicts with EncodedVideoSource codec '" + source_codec + "'";
                return plan;
            }
        }
        if (plan.requested_codec == "auto") {
            plan.error = "PreEncoded video backend requires an explicit video_codec";
            return plan;
        }
        if (!allowed(plan.requested_codec)) {
            plan.error = "requested pre-encoded codec " + plan.requested_codec +
                " is unavailable in the local/server publish intersection";
            return plan;
        }
        plan.effective = requested_options;
        plan.effective.video_encoder_backend = VideoEncoderBackend::PreEncoded;
        plan.effective_codec = plan.requested_codec;
        plan.effective.video_codec = plan.effective_codec;
        plan.effective.simulcast = false;
        plan.effective.backup_codec.reset();
        plan.effective.auto_backup_codec = false;
        plan.effective.auto_hardware_h264 = false;
        plan.effective.allow_vp8_fallback = false;
        plan.effective.preflight_h264_formats.clear();
        if (plan.effective_codec == "h265") {
            if (!plan.effective.scalability_mode.empty() &&
                plan.effective.scalability_mode != "L1T1") {
                plan.error = "H265 supports only SRST/L1T1";
                return plan;
            }
            plan.effective.scalability_mode = "L1T1";
        } else {
            plan.effective.scalability_mode.clear();
        }
        plan.effective = ComputeMultiCodecSimulcastOptions(width, height, plan.effective);
        return plan;
    }

    const bool screenshare = requested_options.source == TrackSource::ScreenShareVideo;
    constexpr std::array<const char*, 4> kCameraFallbackOrder{
        "vp8", "h264", "vp9", "av1"};
    constexpr std::array<const char*, 4> kScreenShareAutoOrder{
        "vp9", "vp8", "av1", "h264"};
    const auto& auto_order = screenshare ? kScreenShareAutoOrder : kCameraFallbackOrder;
    const bool auto_hardware_h264 = plan.requested_codec == "auto" &&
        prefer_hardware_h264 && allowed("h264");
    plan.effective_codec = plan.requested_codec;
    if (auto_hardware_h264) {
        plan.effective_codec = "h264";
    } else if (plan.requested_codec == "auto") {
        const auto selected = std::find_if(
            auto_order.begin(), auto_order.end(),
            [&](const char* codec) { return allowed(codec); });
        if (selected == auto_order.end()) {
            plan.error = "no video codec is available in the local/server publish intersection";
            return plan;
        }
        plan.effective_codec = *selected;
    } else if (!allowed(plan.effective_codec)) {
        const auto fallback = std::find_if(
            kCameraFallbackOrder.begin(), kCameraFallbackOrder.end(),
            [&](const char* codec) { return allowed(codec); });
        if (fallback == kCameraFallbackOrder.end()) {
            plan.error = "no video codec is available in the local/server publish intersection";
            return plan;
        }
        plan.effective_codec = *fallback;
        plan.fallback_reason = "requested codec " + plan.requested_codec +
            " is unavailable in the local/server publish intersection";
    }

    plan.effective = requested_options;
    plan.effective.video_codec = plan.effective_codec;
    // These flags are derived from the current plan, never inherited from
    // caller input or a previous resolution after reconnect.
    plan.effective.auto_hardware_h264 = auto_hardware_h264;
    plan.effective.preflight_h264_formats.clear();
    // After publication the negotiated H264 codec keeps its software fallback;
    // preflight may instead resolve VP9/VP8 before any SFU metadata is sent.
    plan.effective.allow_vp8_fallback = false;
    if (plan.requested_codec != "auto" && plan.used_fallback()) {
        plan.effective.scalability_mode.clear();
    }

    const bool auto_screenshare_single_stream = screenshare &&
        plan.requested_codec == "auto" &&
        (plan.effective_codec == "vp9" || plan.effective_codec == "av1") &&
        !requested_options.backup_codec.has_value();
    if (auto_screenshare_single_stream) {
        // Automatic screen share uses single-stream VP9/AV1 without spawning a
        // second backup encoder, keeping CPU load bounded and E2EE compatible.
        plan.effective.simulcast = false;
        if (plan.effective_codec == "av1" && plan.effective.scalability_mode.empty()) {
            plan.effective.scalability_mode = "L1T1";
        }
    }

    if (plan.effective_codec == "h265") {
        if (!plan.effective.scalability_mode.empty() &&
            plan.effective.scalability_mode != "L1T1") {
            plan.error = "H265 supports only SRST/L1T1";
            return plan;
        }
        // Apply the HEVC contract only after codec resolution, so a server
        // fallback to VP8/H264 keeps the requested simulcast topology.
        plan.effective.simulcast = false;
        plan.effective.scalability_mode = "L1T1";
    } else if (!plan.effective.scalability_mode.empty()) {
        const bool svc_codec = plan.effective_codec == "vp9" ||
            plan.effective_codec == "av1";
        if (!svc_codec || !IsVideoEncoderFormatSupported(
                plan.effective_codec, plan.effective.scalability_mode)) {
            plan.error = "scalability mode " + plan.effective.scalability_mode +
                " is not supported for " + plan.effective_codec;
            return plan;
        }
    }

    const bool wants_backup = !auto_screenshare_single_stream &&
        plan.effective.simulcast &&
        (plan.effective_codec == "vp9" || plan.effective_codec == "av1") &&
        (requested_options.auto_backup_codec || requested_options.backup_codec.has_value());
    std::optional<std::string> backup;
    if (wants_backup && requested_options.backup_codec.has_value()) {
        const auto explicit_backup = CodecName(*requested_options.backup_codec);
        if (explicit_backup == plan.effective_codec || !allowed(explicit_backup)) {
            plan.error = "requested backup codec is not a distinct codec in the local/server publish intersection";
            return plan;
        }
        backup = explicit_backup;
    } else if (wants_backup) {
        for (const auto* candidate : {"vp8", "h264"}) {
            if (plan.effective_codec != candidate && allowed(candidate)) {
                backup = candidate;
                break;
            }
        }
    }

    plan.effective.backup_codec.reset();
    plan.effective.auto_backup_codec = false;
    plan.effective = ComputeMultiCodecSimulcastOptions(
        width, height, plan.effective);
    if (backup.has_value()) {
        VideoPublishOptions backup_options = requested_options;
        backup_options.video_codec = *backup;
        backup_options.scalability_mode.clear();
        backup_options.backup_codec.reset();
        backup_options.auto_backup_codec = false;
        const auto computed = ComputeSimulcastOptions(
            width, height, backup_options);
        plan.effective.simulcast_codecs.push_back({
            *backup, {}, {}, computed.layers});
        plan.effective.backup_codec = *backup;
    }
    plan.effective.auto_backup_codec = requested_options.auto_backup_codec;
    return plan;
}

ResolvedVideoPublishPlan LocalVideoTrack::ResolveHardwarePreflightFallback(
    int width,
    int height,
    const ResolvedVideoPublishPlan& original_plan,
    const std::vector<std::string>& local_sender_codecs,
    const std::vector<std::string>& server_enabled_codecs) {
    const auto local = CodecSet(local_sender_codecs);
    const auto server = CodecSet(server_enabled_codecs);
    auto failed = original_plan;
    failed.effective.auto_hardware_h264 = false;
    failed.effective.allow_vp8_fallback = false;
    failed.effective.preflight_h264_formats.clear();
    failed.requested.preflight_h264_formats.clear();
    if (original_plan.requested.video_encoder_backend == VideoEncoderBackend::PreEncoded ||
        !original_plan.requested.pre_encoded_source_codec.empty()) {
        failed.error = "pre-encoded video track cannot fall back to a different codec";
        return failed;
    }
    const bool screenshare_auto =
        original_plan.requested.source == TrackSource::ScreenShareVideo &&
        original_plan.requested_codec == "auto";
    const auto allowed = [&](const char* codec) {
        return local.contains(codec) &&
            (server_enabled_codecs.empty() || server.contains(codec));
    };
    const char* selected = nullptr;
    if (screenshare_auto) {
        for (const char* candidate : {"vp9", "vp8", "av1"}) {
            if (allowed(candidate)) {
                selected = candidate;
                break;
            }
        }
    } else if (allowed("vp8")) {
        selected = "vp8";
    }
    if (!selected) {
        failed.error = screenshare_auto
            ? "hardware H264 preflight failed and no fallback codec is available in the local/server publish intersection"
            : "hardware H264 preflight failed and VP8 is unavailable in the local/server publish intersection";
        return failed;
    }
    auto options = original_plan.requested;
    options.video_codec = selected;
    options.scalability_mode.clear();
    options.backup_codec.reset();
    options.auto_backup_codec = false;
    if (screenshare_auto && (std::string_view(selected) == "vp9" || std::string_view(selected) == "av1")) {
        options.simulcast = false;
        if (std::string_view(selected) == "av1") {
            options.scalability_mode = "L1T1";
        }
    }
    auto fallback = ResolvePublishPlan(width, height, options,
        local_sender_codecs, server_enabled_codecs, false);
    fallback.requested = failed.requested;
    fallback.requested_codec = original_plan.requested_codec;
    fallback.fallback_reason = "hardware H264 preflight failed before publication";
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    fallback.requested_backend = original_plan.requested_backend;
    fallback.backend_reason = original_plan.backend_reason;
#endif
    return fallback;
}

VideoPublishOptions LocalVideoTrack::DefaultVp8SimulcastOptions(int width, int height) {
    VideoPublishOptions opts;
    opts.source = TrackSource::Camera;
    opts.simulcast = true;
    opts.video_codec = "vp8";
    return ComputeMultiCodecSimulcastOptions(width, height, opts);
}

std::shared_ptr<LocalVideoTrack> LocalVideoTrack::createLocalVideoTrack(const std::string& name,
                                                                      const std::shared_ptr<VideoSource>& source,
                                                                      TrackSource source_type,
                                                                      const VideoPublishOptions& options) {
    std::string sid = "TR_VID_" + name;
    auto track = std::make_shared<LocalVideoTrack>(sid, name, source, source_type, options);
    if (source) {
        source->addSink([weak = std::weak_ptr<LocalVideoTrack>(track)](const VideoFrame& frame, const VideoCaptureOptions& cap_options) {
            if (auto track = weak.lock(); track && !track->muted()) {
                track->notifyVideoFrame(frame, cap_options);
            }
        });

        if (WebRTCManager::Instance().factory()) {
            auto rtc_runtime = KernelRuntime::Acquire();
            auto factory = WebRTCManager::Instance().factory();
            auto* signaling = WebRTCManager::Instance().signaling_thread();
            if (rtc_runtime && factory && signaling) {
                track->RetainRtcRuntime(std::move(rtc_runtime));
                // MediaStreamTrack proxies are created and primarily accessed on
                // the PeerConnection signaling thread.
                signaling->BlockingCall([&]() {
                    auto rtc_src = RtcVideoSource::Create(source, source_type == TrackSource::ScreenShareVideo);
                    track->set_rtc_source_for_diagnostics(rtc_src);
                    auto rtc_video_track = factory->CreateVideoTrack(rtc_src, name);
                    track->set_rtc_track(rtc_video_track);
                });
            }
        }
    }
    return track;
}

} // namespace livekit
