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
#include <numeric>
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

VideoCodecPolicy ParseVideoCodecPolicy(std::string_view codec) {
    const auto normalized = CodecName(codec);
    if (normalized == "vp8") return VideoCodecPolicy::Vp8;
    if (normalized == "h264") return VideoCodecPolicy::H264;
    if (normalized == "h265") return VideoCodecPolicy::H265;
    if (normalized == "vp9") return VideoCodecPolicy::Vp9;
    if (normalized == "av1") return VideoCodecPolicy::Av1;
    return VideoCodecPolicy::Auto;
}

std::string CodecStringFromPolicy(VideoCodecPolicy policy) {
    switch (policy) {
    case VideoCodecPolicy::Vp8: return "vp8";
    case VideoCodecPolicy::H264: return "h264";
    case VideoCodecPolicy::H265: return "h265";
    case VideoCodecPolicy::Vp9: return "vp9";
    case VideoCodecPolicy::Av1: return "av1";
    case VideoCodecPolicy::Auto: return "auto";
    }
    return "auto";
}

VideoBackupPolicy VideoBackupPolicyFromLegacy(BackupCodecPolicy policy) noexcept {
    switch (policy) {
    case BackupCodecPolicy::PreferRegression: return VideoBackupPolicy::PreferRegression;
    case BackupCodecPolicy::Simulcast: return VideoBackupPolicy::Simulcast;
    case BackupCodecPolicy::Regression: return VideoBackupPolicy::Regression;
    }
    return VideoBackupPolicy::PreferRegression;
}

BackupCodecPolicy LegacyBackupPolicyFromUnified(VideoBackupPolicy policy) noexcept {
    switch (policy) {
    case VideoBackupPolicy::Simulcast: return BackupCodecPolicy::Simulcast;
    case VideoBackupPolicy::Regression: return BackupCodecPolicy::Regression;
    case VideoBackupPolicy::PreferRegression:
    case VideoBackupPolicy::Auto:
    case VideoBackupPolicy::None:
        return BackupCodecPolicy::PreferRegression;
    }
    return BackupCodecPolicy::PreferRegression;
}

void NormalizeRequestedVideoPublishOptions(VideoPublishOptions& opts) {
    if (!opts.policy.has_value()) {
        return;
    }
    const auto& policy = *opts.policy;
    if (policy.encoding == VideoEncodingPolicy::PreEncoded) {
        opts.video_encoder_backend = VideoEncoderBackend::PreEncoded;
    }
    if (policy.codec != VideoCodecPolicy::Auto) {
        opts.video_codec = CodecStringFromPolicy(policy.codec);
    } else if (CodecName(opts.video_codec).empty()) {
        opts.video_codec = "auto";
    }
    if (!policy.scalability_mode.empty()) {
        opts.scalability_mode = policy.scalability_mode;
    }
    if (policy.layering == VideoLayeringPolicy::Single) {
        opts.simulcast = false;
    } else if (policy.layering == VideoLayeringPolicy::Simulcast) {
        opts.simulcast = true;
    } else if (policy.layering == VideoLayeringPolicy::Svc) {
        opts.simulcast = false;
        if (opts.scalability_mode.empty()) {
            opts.scalability_mode =
                opts.source == TrackSource::ScreenShareVideo ? "L1T3" : "L3T3_KEY";
        }
    }
    if (policy.backup == VideoBackupPolicy::None) {
        opts.backup_codec.reset();
        opts.auto_backup_codec = false;
    } else if (policy.backup == VideoBackupPolicy::PreferRegression ||
               policy.backup == VideoBackupPolicy::Regression ||
               policy.backup == VideoBackupPolicy::Simulcast) {
        opts.backup_codec_policy = LegacyBackupPolicyFromUnified(policy.backup);
        if (policy.backup_codec.has_value() &&
            *policy.backup_codec != VideoCodecPolicy::Auto) {
            opts.backup_codec = CodecStringFromPolicy(*policy.backup_codec);
        } else if (!opts.backup_codec.has_value()) {
            opts.auto_backup_codec = true;
        }
    } else if (policy.backup_codec.has_value() &&
               *policy.backup_codec != VideoCodecPolicy::Auto) {
        opts.backup_codec = CodecStringFromPolicy(*policy.backup_codec);
    }
}

void ApplyTrackSourcePublishRules(
    VideoPublishOptions& requested,
    TrackSource source_type,
    const std::shared_ptr<VideoSource>& source) {
    requested.source = source_type;
    NormalizeRequestedVideoPublishOptions(requested);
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

struct ScalabilityModeSpec {
    std::string_view canonical;
    int spatial_layers;
    int temporal_layers;
    bool three_to_two_ratio;
    std::string_view limited_max_1;
    std::string_view limited_max_2;
};

// Matches pinned WebRTC 7f7e8b66d8 modules/video_coding/svc/scalability_mode_util.cc
// and modules/video_coding/svc/create_scalability_structure.cc.
constexpr ScalabilityModeSpec kStandardScalabilityModes[] = {
    {"L1T1", 1, 1, false, "L1T1", "L1T1"},
    {"L1T2", 1, 2, false, "L1T2", "L1T2"},
    {"L1T3", 1, 3, false, "L1T3", "L1T3"},
    {"L2T1", 2, 1, false, "L1T1", "L2T1"},
    {"L2T1h", 2, 1, true, "L1T1", "L2T1h"},
    {"L2T1_KEY", 2, 1, false, "L1T1", "L2T1_KEY"},
    {"L2T2", 2, 2, false, "L1T2", "L2T2"},
    {"L2T2h", 2, 2, true, "L1T2", "L2T2h"},
    {"L2T2_KEY", 2, 2, false, "L1T2", "L2T2_KEY"},
    {"L2T2_KEY_SHIFT", 2, 2, false, "L1T2", "L2T2_KEY_SHIFT"},
    {"L2T3", 2, 3, false, "L1T3", "L2T3"},
    {"L2T3h", 2, 3, true, "L1T3", "L2T3h"},
    {"L2T3_KEY", 2, 3, false, "L1T3", "L2T3_KEY"},
    {"L3T1", 3, 1, false, "L1T1", "L2T1"},
    {"L3T1h", 3, 1, true, "L1T1", "L2T1h"},
    {"L3T1_KEY", 3, 1, false, "L1T1", "L2T1_KEY"},
    {"L3T2", 3, 2, false, "L1T2", "L2T2"},
    {"L3T2h", 3, 2, true, "L1T2", "L2T2h"},
    {"L3T2_KEY", 3, 2, false, "L1T2", "L2T2_KEY"},
    {"L3T3", 3, 3, false, "L1T3", "L2T3"},
    {"L3T3h", 3, 3, true, "L1T3", "L2T3h"},
    {"L3T3_KEY", 3, 3, false, "L1T3", "L2T3_KEY"},
    {"S2T1", 2, 1, false, "L1T1", "S2T1"},
    {"S2T1h", 2, 1, true, "L1T1", "S2T1h"},
    {"S2T2", 2, 2, false, "L1T2", "S2T2"},
    {"S2T2h", 2, 2, true, "L1T2", "S2T2h"},
    {"S2T3", 2, 3, false, "L1T3", "S2T3"},
    {"S2T3h", 2, 3, true, "L1T3", "S2T3h"},
    {"S3T1", 3, 1, false, "L1T1", "S2T1"},
    {"S3T1h", 3, 1, true, "L1T1", "S2T1h"},
    {"S3T2", 3, 2, false, "L1T2", "S2T2"},
    {"S3T2h", 3, 2, true, "L1T2", "S2T2h"},
    {"S3T3", 3, 3, false, "L1T3", "S2T3"},
    {"S3T3h", 3, 3, true, "L1T3", "S2T3h"},
};

std::string_view TrimAsciiWhitespace(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
        text.remove_suffix(1);
    }
    return text;
}

bool EqualsIgnoreCaseAscii(std::string_view left, std::string_view right) {
    if (left.size() != right.size()) return false;
    for (size_t i = 0; i < left.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(left[i])) !=
            std::tolower(static_cast<unsigned char>(right[i]))) {
            return false;
        }
    }
    return true;
}

const ScalabilityModeSpec* FindScalabilityModeSpec(std::string_view mode) {
    const auto trimmed = TrimAsciiWhitespace(mode);
    if (trimmed.empty()) return nullptr;
    for (const auto& entry : kStandardScalabilityModes) {
        if (EqualsIgnoreCaseAscii(trimmed, entry.canonical)) {
            return &entry;
        }
    }
    return nullptr;
}

// Matches WebRTC 7f7e8b66d8 VP9 (svc_config.cc) and AV1 (av1_svc_config.cc)
// minimum spatial layer dimensions (240 long side, 135 short side).
int MaxSvcSpatialLayersForDimensions(int width, int height) {
    const int eff_w = width > 0 ? width : 1280;
    const int eff_h = height > 0 ? height : 720;
    const bool is_landscape = eff_w >= eff_h;
    const int min_w = is_landscape ? 240 : 135;
    const int min_h = is_landscape ? 135 : 240;
    const int fit_horz = static_cast<int>(
        std::floor(1.0 + std::max(0.0, std::log2(static_cast<double>(eff_w) / min_w))));
    const int fit_vert = static_cast<int>(
        std::floor(1.0 + std::max(0.0, std::log2(static_cast<double>(eff_h) / min_h))));
    return std::max(1, std::min(fit_horz, fit_vert));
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
    if (!is_pre_encoded && !opts.scalability_mode.empty() &&
        (codec == "vp9" || codec == "av1")) {
        opts.scalability_mode = ClampScalabilityModeForGeometry(
            codec, opts.source, width, height, opts.scalability_mode);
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
    // LibaomAv1Encoder does not implement multi-stream simulcast
    // (libaom_av1_encoder.cc:302): keep AV1 on a single RTP encoding while
    // allowing backup VP8/H264 to compute multi-RID simulcast independently.
    std::vector<VideoPreset> presets;
    if (opts.simulcast && opts.scalability_mode.empty() &&
        codec != "av1" && max_size >= 480) {
        if (screenshare) {
            const int target_fps = opts.screen_share_fps > 0 ? opts.screen_share_fps : original.max_fps;
            const int low_bitrate = std::max(150000,
                original.max_bitrate_bps / (4 * (target_fps / 3)));
            presets.push_back({width / 2, height / 2, low_bitrate, 3});
        } else {
            const auto& camera = is_16_9 ? kCamera169 : kCamera43;
            // Scaling uses the short edge. A 360p preset on a 640x360 source
            // would send both RIDs at full resolution, leaving no spatial downgrade.
            if (min_size > camera[3].height) {
                if (max_size >= 960) presets.push_back(camera[1]); // 180p
                presets.push_back(camera[3]); // 360p
            } else if (min_size > camera[1].height) {
                presets.push_back(camera[1]);
            } else if (min_size > camera[0].height) {
                presets.push_back(camera[0]);
            }
        }
    }
    presets.push_back(original);

    opts.layers.clear();
    constexpr char kRids[] = {'q', 'h', 'f'};
    for (size_t i = 0; i < presets.size(); ++i) {
        auto preset = presets[i];
        // Apply application ceilings after deriving every preset. A cap on
        // the full layer must not change how a lower RID is calculated.
        if (!is_pre_encoded && (screenshare || opts.source == TrackSource::Camera)) {
            if (opts.max_framerate_fps > 0)
                preset.max_fps = std::min(preset.max_fps, opts.max_framerate_fps);
            if (opts.max_bitrate_bps > 0)
                preset.max_bitrate_bps = std::min(preset.max_bitrate_bps, opts.max_bitrate_bps);
        }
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

void LocalVideoTrack::ClampSimulcastLayersToMaxCount(
    int width,
    int height,
    std::size_t max_layers,
    VideoPublishOptions& opts) {
    if (max_layers == 0 || !opts.simulcast || opts.layers.size() <= max_layers) {
        return;
    }
    // opts.layers is ordered highest-to-lowest (f/h/q for 3 layers, h/q for 2).
    if (max_layers == 1) {
        VideoLayerSetting full = opts.layers.front();
        if (width > 0 && height > 0) {
            full.width = width;
            full.height = height;
        }
        full.rid = "q";
        full.scale_resolution_down_by = 1.0;
        opts.simulcast = false;
        opts.layers = { full };
    } else if (max_layers == 2 && opts.layers.size() >= 3) {
        // Preserve full resolution on "h" and middle (e.g. 360p) preset on "q"
        // to match ComputeSimulcastOptions' 2-layer topology (h/q).
        VideoLayerSetting high_layer = opts.layers.front();
        if (width > 0 && height > 0) {
            high_layer.width = width;
            high_layer.height = height;
        }
        high_layer.rid = "h";
        high_layer.scale_resolution_down_by = 1.0;

        VideoLayerSetting low_layer = opts.layers[1];
        low_layer.rid = "q";
        opts.layers = { high_layer, low_layer };
    } else {
        opts.layers.resize(max_layers);
    }

    if (!opts.simulcast_codecs.empty()) {
        opts.simulcast_codecs[0].layers = opts.layers;
    }
}

VideoPublishOptions LocalVideoTrack::ComputeMultiCodecSimulcastOptions(int width, int height, const VideoPublishOptions& input_options) {
    VideoPublishOptions normalized_input = input_options;
    NormalizeRequestedVideoPublishOptions(normalized_input);
    VideoPublishOptions opts = ComputeSimulcastOptions(width, height, normalized_input);

    const auto codec_lower = CodecName(opts.video_codec);

    SimulcastCodecSpec primary_spec;
    primary_spec.codec = opts.video_codec;
    primary_spec.scalability_mode = opts.scalability_mode;
    primary_spec.layers = opts.layers;
    opts.simulcast_codecs = { primary_spec };

    const bool is_pre_encoded =
        opts.video_encoder_backend == VideoEncoderBackend::PreEncoded ||
        !opts.pre_encoded_source_codec.empty();
    const bool explicit_backup_none = normalized_input.policy.has_value() &&
        normalized_input.policy->backup == VideoBackupPolicy::None;
    const bool explicit_policy_backup = normalized_input.policy.has_value() &&
        (normalized_input.policy->backup == VideoBackupPolicy::PreferRegression ||
         normalized_input.policy->backup == VideoBackupPolicy::Regression ||
         normalized_input.policy->backup == VideoBackupPolicy::Simulcast);

    // Decouple primary layering (e.g. single-RTP SVC with simulcast=false) from backup
    // codec attachment: explicit backup_codec or unified policy backup still attaches a
    // backup codec with independent simulcast RIDs, while legacy simulcast=false without
    // explicit backup keeps single-codec behavior.
    const bool wants_backup = !is_pre_encoded && !explicit_backup_none &&
        (codec_lower == "av1" || codec_lower == "vp9") &&
        (opts.backup_codec.has_value() || explicit_policy_backup ||
         (opts.simulcast && opts.auto_backup_codec));
    if (wants_backup) {
        std::string backup_codec_name = opts.backup_codec.value_or("vp8");
        VideoPublishOptions backup_input = normalized_input;
        backup_input.policy.reset();
        backup_input.video_codec = backup_codec_name;
        backup_input.simulcast = true;
        backup_input.scalability_mode.clear();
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

std::string LocalVideoTrack::CanonicalizeScalabilityMode(std::string_view mode) {
    const auto trimmed = TrimAsciiWhitespace(mode);
    if (trimmed.empty()) return {};
    if (const auto* spec = FindScalabilityModeSpec(trimmed)) {
        return std::string(spec->canonical);
    }
    return std::string(trimmed);
}

std::string LocalVideoTrack::ClampScalabilityModeForGeometry(
    std::string_view codec,
    TrackSource source,
    int width,
    int height,
    std::string_view requested_mode) {
    const auto trimmed = TrimAsciiWhitespace(requested_mode);
    if (trimmed.empty()) return {};
    const auto* spec = FindScalabilityModeSpec(trimmed);
    if (!spec) {
        return std::string(trimmed);
    }
    const auto normalized_codec = CodecName(codec);
    if (normalized_codec != "vp9" && normalized_codec != "av1") {
        return std::string(spec->canonical);
    }
    // Pinned WebRTC 7f7e8b66d8 LibvpxVp9Encoder::InitEncode rejects multi-spatial-layer
    // VP9 on VideoCodecMode::kScreensharing (flexibleMode=false for single SSRC and
    // temporal+spatial screenshare unimplemented). Preserve temporal layering only.
    const int max_spatial =
        (normalized_codec == "vp9" && source == TrackSource::ScreenShareVideo)
            ? 1
            : MaxSvcSpatialLayersForDimensions(width, height);
    if (max_spatial >= spec->spatial_layers) {
        return std::string(spec->canonical);
    }
    if (max_spatial <= 1) {
        return std::string(spec->limited_max_1);
    }
    return std::string(spec->limited_max_2);
}

int LocalVideoTrack::SpatialLayersFromScalabilityMode(const std::string& mode) {
    if (mode.size() < 2 ||
        (mode[0] != 'L' && mode[0] != 'l' && mode[0] != 'S' && mode[0] != 's')) {
        return 1;
    }
    int layers = 0;
    for (size_t index = 1; index < mode.size(); ++index) {
        if (!std::isdigit(static_cast<unsigned char>(mode[index]))) break;
        layers = layers * 10 + (mode[index] - '0');
    }
    return std::max(1, layers);
}

int LocalVideoTrack::TemporalLayersFromScalabilityMode(const std::string& mode) {
    if (mode.size() < 4 ||
        (mode[0] != 'L' && mode[0] != 'l' && mode[0] != 'S' && mode[0] != 's')) {
        return 1;
    }
    size_t index = 1;
    while (index < mode.size() &&
           std::isdigit(static_cast<unsigned char>(mode[index]))) {
        ++index;
    }
    if (index == 1 || index + 1 >= mode.size() ||
        (mode[index] != 'T' && mode[index] != 't')) {
        return 1;
    }
    ++index;
    int temporal_layers = 0;
    bool parsed_digit = false;
    for (; index < mode.size(); ++index) {
        if (!std::isdigit(static_cast<unsigned char>(mode[index]))) break;
        temporal_layers = temporal_layers * 10 + (mode[index] - '0');
        parsed_digit = true;
    }
    return parsed_digit ? std::max(1, temporal_layers) : 1;
}

std::string LocalVideoTrack::ClassifyPublishMode(
    const VideoPublishOptions& effective) {
    if (effective.simulcast && effective.layers.size() > 1) {
        return "simulcast";
    }
    if (effective.scalability_mode.empty()) {
        return "single";
    }
    std::string lower_mode = effective.scalability_mode;
    std::transform(lower_mode.begin(), lower_mode.end(), lower_mode.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (lower_mode == "l1t1") {
        return "single";
    }
    const int spatial = SpatialLayersFromScalabilityMode(effective.scalability_mode);
    const int temporal = TemporalLayersFromScalabilityMode(effective.scalability_mode);
    if (spatial > 1) {
        return "spatial_svc";
    }
    if (temporal > 1) {
        return "temporal_svc";
    }
    return "single";
}

std::vector<VideoLayerSetting> LocalVideoTrack::ComputeSignalLayers(
    const SimulcastCodecSpec& spec) {
    const auto* mode_spec = FindScalabilityModeSpec(spec.scalability_mode);
    const int spatial_layers = mode_spec
        ? mode_spec->spatial_layers
        : SpatialLayersFromScalabilityMode(spec.scalability_mode);
    if (spatial_layers <= 1 || spec.layers.size() != 1) return spec.layers;

    const bool three_to_two = mode_spec && mode_spec->three_to_two_ratio;
    std::vector<int> nums(static_cast<size_t>(spatial_layers), 1);
    std::vector<int> dens(static_cast<size_t>(spatial_layers), 1);
    if (three_to_two && spatial_layers == 2) {
        nums = {2, 1};
        dens = {3, 1};
    } else if (three_to_two && spatial_layers == 3) {
        nums = {4, 2, 1};
        dens = {9, 3, 1};
    } else {
        for (int index = 0; index < spatial_layers; ++index) {
            nums[static_cast<size_t>(index)] = 1;
            dens[static_cast<size_t>(index)] = 1 << (spatial_layers - 1 - index);
        }
    }

    const auto& source = spec.layers.front();
    const int src_w = std::max(1, source.width);
    const int src_h = std::max(1, source.height);
    const auto codec = CodecName(spec.codec);

    int base_w = src_w;
    int base_h = src_h;
    if (codec == "vp9") {
        // Matches WebRTC 7f7e8b66d8 ConfigureSvcNormalVideo (svc_config.cc:110-119):
        // align top layer dimensions down to a multiple of lcm(scaling_factor_den).
        int required_divisibility = 1;
        for (int den : dens) {
            required_divisibility = std::lcm(required_divisibility, den);
        }
        if (required_divisibility > 1) {
            if (base_w >= required_divisibility) {
                base_w -= base_w % required_divisibility;
            }
            if (base_h >= required_divisibility) {
                base_h -= base_h % required_divisibility;
            }
        }
    }

    std::vector<VideoLayerSetting> result;
    result.reserve(static_cast<size_t>(spatial_layers));
    for (int index = 0; index < spatial_layers; ++index) {
        const int num = nums[static_cast<size_t>(index)];
        const int den = dens[static_cast<size_t>(index)];
        const int layer_w = std::max(1, (base_w * num) / den);
        const int layer_h = std::max(1, (base_h * num) / den);
        result.push_back({
            layer_w,
            layer_h,
            0,
            source.max_fps,
            {},
            static_cast<double>(den) / static_cast<double>(num),
        });
    }

    // LiveKit-aligned target bitrate per spatial layer (monotonic LOW < MEDIUM < HIGH):
    // exact ceil(top_bps / 3^(N-1-i)) for 2:1 modes, generalized via area^(log(3)/log(4))
    // for 3:2 ('h'-suffix) modes, with a 30 kbps floor matching WebRTC kMinVp9SvcBitrateKbps.
    const int64_t top_bps = std::max<int64_t>(0, source.max_bitrate_bps);
    const int64_t top_pixels = std::max<int64_t>(
        1, static_cast<int64_t>(result.back().width) * result.back().height);
    const int64_t min_floor_bps = std::min<int64_t>(30000, top_bps);
    static const double kAreaBitrateExponent = std::log(3.0) / std::log(4.0);
    for (int index = 0; index < spatial_layers; ++index) {
        auto& layer = result[static_cast<size_t>(index)];
        if (top_bps <= 0) {
            layer.max_bitrate_bps = 0;
            continue;
        }
        if (index + 1 == spatial_layers) {
            layer.max_bitrate_bps = static_cast<int>(top_bps);
            continue;
        }
        int64_t target_bps = top_bps;
        if (!three_to_two) {
            int64_t divisor = 1;
            for (int step = 0; step < spatial_layers - 1 - index; ++step) {
                divisor *= 3;
            }
            target_bps = (top_bps + divisor - 1) / divisor;
        } else {
            const int64_t layer_pixels = std::max<int64_t>(
                1, static_cast<int64_t>(layer.width) * layer.height);
            const double area_ratio =
                static_cast<double>(top_pixels) / static_cast<double>(layer_pixels);
            const double divisor = std::max(1.0, std::pow(area_ratio, kAreaBitrateExponent));
            target_bps = static_cast<int64_t>(std::ceil(static_cast<double>(top_bps) / divisor));
        }
        target_bps = std::clamp(target_bps, min_floor_bps, top_bps);
        layer.max_bitrate_bps = static_cast<int>(target_bps);
    }
    return result;
}

const char* LocalVideoTrack::VideoCodecPolicyName(VideoCodecPolicy policy) noexcept {
    switch (policy) {
    case VideoCodecPolicy::Auto: return "auto";
    case VideoCodecPolicy::Vp8: return "vp8";
    case VideoCodecPolicy::H264: return "h264";
    case VideoCodecPolicy::H265: return "h265";
    case VideoCodecPolicy::Vp9: return "vp9";
    case VideoCodecPolicy::Av1: return "av1";
    }
    return "auto";
}

const char* LocalVideoTrack::VideoEncodingPolicyName(VideoEncodingPolicy policy) noexcept {
    switch (policy) {
    case VideoEncodingPolicy::Auto: return "auto";
    case VideoEncodingPolicy::Hardware: return "hardware";
    case VideoEncodingPolicy::Software: return "software";
    case VideoEncodingPolicy::PreEncoded: return "pre_encoded";
    }
    return "auto";
}

const char* LocalVideoTrack::VideoLayeringPolicyName(VideoLayeringPolicy policy) noexcept {
    switch (policy) {
    case VideoLayeringPolicy::Auto: return "auto";
    case VideoLayeringPolicy::Single: return "single";
    case VideoLayeringPolicy::Simulcast: return "simulcast";
    case VideoLayeringPolicy::Svc: return "svc";
    }
    return "auto";
}

const char* LocalVideoTrack::VideoBackupPolicyName(VideoBackupPolicy policy) noexcept {
    switch (policy) {
    case VideoBackupPolicy::Auto: return "auto";
    case VideoBackupPolicy::None: return "none";
    case VideoBackupPolicy::PreferRegression: return "prefer_regression";
    case VideoBackupPolicy::Regression: return "regression";
    case VideoBackupPolicy::Simulcast: return "simulcast";
    }
    return "auto";
}

VideoPublishPolicy LocalVideoTrack::DeriveRequestedVideoPublishPolicy(
    const VideoPublishOptions& options) {
    if (options.policy.has_value()) {
        VideoPublishPolicy result = *options.policy;
        if (result.codec == VideoCodecPolicy::Auto && !options.video_codec.empty()) {
            result.codec = ParseVideoCodecPolicy(options.video_codec);
        }
        if (result.encoding == VideoEncodingPolicy::Auto &&
            (options.video_encoder_backend == VideoEncoderBackend::PreEncoded ||
             !options.pre_encoded_source_codec.empty())) {
            result.encoding = VideoEncodingPolicy::PreEncoded;
        }
        if (result.scalability_mode.empty() && !options.scalability_mode.empty()) {
            result.scalability_mode = options.scalability_mode;
        }
        if (!result.backup_codec.has_value() && options.backup_codec.has_value()) {
            result.backup_codec = ParseVideoCodecPolicy(*options.backup_codec);
        }
        return result;
    }

    VideoPublishPolicy derived;
    derived.codec = ParseVideoCodecPolicy(options.video_codec);
    if (options.video_encoder_backend == VideoEncoderBackend::PreEncoded ||
        !options.pre_encoded_source_codec.empty()) {
        derived.encoding = VideoEncodingPolicy::PreEncoded;
    } else {
        derived.encoding = VideoEncodingPolicy::Auto;
    }
    derived.scalability_mode = options.scalability_mode;
    if (!options.scalability_mode.empty() &&
        CanonicalizeScalabilityMode(options.scalability_mode) != "L1T1") {
        derived.layering = VideoLayeringPolicy::Svc;
    } else if (!options.simulcast) {
        derived.layering = VideoLayeringPolicy::Single;
    } else {
        derived.layering = VideoLayeringPolicy::Auto;
    }
    if (options.backup_codec.has_value()) {
        derived.backup = VideoBackupPolicyFromLegacy(options.backup_codec_policy);
        derived.backup_codec = ParseVideoCodecPolicy(*options.backup_codec);
    } else if (!options.auto_backup_codec) {
        derived.backup = VideoBackupPolicy::None;
    } else {
        derived.backup = VideoBackupPolicy::Auto;
    }
    return derived;
}

VideoPublishPolicy LocalVideoTrack::DeriveResolvedVideoPublishPolicy(
    const VideoPublishOptions& effective,
    bool hardware_accelerated) {
    VideoPublishPolicy resolved;
    const auto codec = CodecName(effective.video_codec);
    resolved.codec = ParseVideoCodecPolicy(codec);
    if (effective.video_encoder_backend == VideoEncoderBackend::PreEncoded ||
        !effective.pre_encoded_source_codec.empty()) {
        resolved.encoding = VideoEncodingPolicy::PreEncoded;
    } else if (hardware_accelerated || effective.auto_hardware_h264 ||
               (codec == "h264" && !effective.preflight_h264_formats.empty())) {
        resolved.encoding = VideoEncodingPolicy::Hardware;
    } else if (codec == "vp8" || codec == "vp9" || codec == "av1") {
        resolved.encoding = VideoEncodingPolicy::Software;
    } else if (effective.policy.has_value() &&
               effective.policy->encoding != VideoEncodingPolicy::Auto) {
        resolved.encoding = effective.policy->encoding;
    } else {
        resolved.encoding = VideoEncodingPolicy::Auto;
    }

    const auto mode = ClassifyPublishMode(effective);
    if (mode == "simulcast") {
        resolved.layering = VideoLayeringPolicy::Simulcast;
    } else if (mode == "spatial_svc" || mode == "temporal_svc") {
        resolved.layering = VideoLayeringPolicy::Svc;
    } else {
        resolved.layering = VideoLayeringPolicy::Single;
    }
    resolved.scalability_mode = effective.scalability_mode;

    if (effective.simulcast_codecs.size() > 1) {
        resolved.backup = VideoBackupPolicyFromLegacy(effective.backup_codec_policy);
        resolved.backup_codec = ParseVideoCodecPolicy(effective.simulcast_codecs[1].codec);
    } else {
        resolved.backup = VideoBackupPolicy::None;
        resolved.backup_codec.reset();
    }
    return resolved;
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
    NormalizeRequestedVideoPublishOptions(plan.requested);
    const bool is_pre_encoded =
        plan.requested.video_encoder_backend == VideoEncoderBackend::PreEncoded ||
        !plan.requested.pre_encoded_source_codec.empty();
    if (!is_pre_encoded && CodecName(plan.requested.video_codec).empty()) {
        plan.requested.video_codec = "vp8";
    }
    plan.requested_codec = CodecName(plan.requested.video_codec);
    if (plan.requested_codec.empty()) plan.requested_codec = "auto";
    plan.requested_policy = DeriveRequestedVideoPublishPolicy(plan.requested);

    const bool explicit_software = plan.requested.policy.has_value() &&
        plan.requested.policy->encoding == VideoEncodingPolicy::Software;
    if (explicit_software) {
        prefer_hardware_h264 = false;
    }

    const auto local = CodecSet(local_sender_codecs);
    const auto server = CodecSet(server_enabled_codecs);
    const auto allowed = [&](const std::string& codec) {
        return local.contains(codec) &&
            (server_enabled_codecs.empty() || server.contains(codec));
    };

    if (is_pre_encoded) {
        const auto source_codec = CodecName(plan.requested.pre_encoded_source_codec);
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
        plan.effective = plan.requested;
        plan.effective.policy.reset();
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
        plan.resolved_policy = DeriveResolvedVideoPublishPolicy(plan.effective, false);
        return plan;
    }

    const bool screenshare = plan.requested.source == TrackSource::ScreenShareVideo;
    const bool policy_requests_svc = plan.requested.policy.has_value() &&
        plan.requested.policy->layering == VideoLayeringPolicy::Svc;
    const bool policy_requests_single = plan.requested.policy.has_value() &&
        plan.requested.policy->layering == VideoLayeringPolicy::Single;
    const bool policy_requests_simulcast = plan.requested.policy.has_value() &&
        plan.requested.policy->layering == VideoLayeringPolicy::Simulcast;
    const bool policy_backup_none = plan.requested.policy.has_value() &&
        plan.requested.policy->backup == VideoBackupPolicy::None;
    const bool policy_backup_explicit = plan.requested.policy.has_value() &&
        (plan.requested.policy->backup == VideoBackupPolicy::PreferRegression ||
         plan.requested.policy->backup == VideoBackupPolicy::Regression ||
         plan.requested.policy->backup == VideoBackupPolicy::Simulcast);

    if (policy_requests_single && !plan.requested.scalability_mode.empty() &&
        CanonicalizeScalabilityMode(plan.requested.scalability_mode) != "L1T1") {
        plan.error = "VideoLayeringPolicy::Single conflicts with multi-layer scalability mode '" +
            plan.requested.scalability_mode + "'";
        return plan;
    }

    constexpr std::array<const char*, 4> kCameraFallbackOrder{
        "vp8", "h264", "vp9", "av1"};
    constexpr std::array<const char*, 4> kScreenShareAutoOrder{
        "vp9", "vp8", "av1", "h264"};
    constexpr std::array<const char*, 2> kSvcAutoOrder{"vp9", "av1"};
    const auto& auto_order = screenshare ? kScreenShareAutoOrder : kCameraFallbackOrder;
    const bool auto_hardware_h264 = plan.requested_codec == "auto" &&
        !policy_requests_svc && prefer_hardware_h264 && allowed("h264");
    plan.effective_codec = plan.requested_codec;
    if (auto_hardware_h264) {
        plan.effective_codec = "h264";
    } else if (plan.requested_codec == "auto" && policy_requests_svc) {
        const auto selected = std::find_if(
            kSvcAutoOrder.begin(), kSvcAutoOrder.end(),
            [&](const char* codec) { return allowed(codec); });
        if (selected == kSvcAutoOrder.end()) {
            plan.error = "VideoLayeringPolicy::Svc requires VP9 or AV1 in the local/server publish intersection";
            return plan;
        }
        plan.effective_codec = *selected;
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

    if (policy_requests_simulcast && !plan.used_fallback() &&
        (plan.effective_codec == "av1" || plan.effective_codec == "h265")) {
        plan.error = "VideoLayeringPolicy::Simulcast is not supported for " +
            plan.effective_codec + " (use Single or Svc)";
        return plan;
    }

    plan.effective = plan.requested;
    plan.effective.policy.reset();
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
        !policy_requests_svc &&
        !policy_backup_explicit &&
        (plan.effective_codec == "vp9" || plan.effective_codec == "av1") &&
        !plan.requested.backup_codec.has_value();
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
        plan.effective.scalability_mode =
            CanonicalizeScalabilityMode(plan.effective.scalability_mode);
        const bool svc_codec = plan.effective_codec == "vp9" ||
            plan.effective_codec == "av1";
        if (!svc_codec || !IsVideoEncoderFormatSupported(
                plan.effective_codec, plan.effective.scalability_mode)) {
            plan.error = "scalability mode " + plan.effective.scalability_mode +
                " is not supported for " + plan.effective_codec;
            return plan;
        }
        const auto clamped_mode = ClampScalabilityModeForGeometry(
            plan.effective_codec, plan.effective.source, width, height,
            plan.effective.scalability_mode);
        if (!IsVideoEncoderFormatSupported(plan.effective_codec, clamped_mode)) {
            plan.error = "clamped scalability mode " + clamped_mode +
                " is not supported for " + plan.effective_codec;
            return plan;
        }
        plan.effective.scalability_mode = clamped_mode;
    }

    const bool wants_backup = !auto_screenshare_single_stream &&
        !policy_backup_none &&
        (plan.effective_codec == "vp9" || plan.effective_codec == "av1") &&
        (plan.requested.backup_codec.has_value() || policy_backup_explicit ||
         (plan.effective.simulcast && plan.requested.auto_backup_codec));
    std::optional<std::string> backup;
    if (wants_backup && plan.requested.backup_codec.has_value()) {
        const auto explicit_backup = CodecName(*plan.requested.backup_codec);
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
        VideoPublishOptions backup_options = plan.requested;
        backup_options.policy.reset();
        backup_options.video_codec = *backup;
        backup_options.simulcast = true;
        backup_options.scalability_mode.clear();
        backup_options.backup_codec.reset();
        backup_options.auto_backup_codec = false;
        const auto computed = ComputeSimulcastOptions(
            width, height, backup_options);
        plan.effective.simulcast_codecs.push_back({
            *backup, {}, {}, computed.layers});
        plan.effective.backup_codec = *backup;
    }
    plan.effective.auto_backup_codec = plan.requested.auto_backup_codec;
    plan.resolved_policy = DeriveResolvedVideoPublishPolicy(
        plan.effective, plan.effective.auto_hardware_h264);
    if (explicit_software && plan.resolved_policy.encoding == VideoEncodingPolicy::Auto) {
        plan.resolved_policy.encoding = VideoEncodingPolicy::Software;
    }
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
    failed.backup_hardware_preflighted = false;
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
    options.policy.reset();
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
    fallback.requested_policy = original_plan.requested_policy;
    fallback.fallback_reason = "hardware H264 preflight failed before publication";
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    fallback.requested_backend = original_plan.requested_backend;
    fallback.backend_reason = original_plan.backend_reason;
#endif
    return fallback;
}

ResolvedVideoPublishPlan LocalVideoTrack::ResolveBackupHardwarePreflightFallback(
    int width,
    int height,
    const ResolvedVideoPublishPlan& original_plan,
    const std::vector<std::string>& local_sender_codecs,
    const std::vector<std::string>& server_enabled_codecs,
    bool allow_software_h264) {
    ResolvedVideoPublishPlan updated = original_plan;
    updated.effective.preflight_h264_formats.clear();
    updated.backup_hardware_preflighted = false;
    if (!updated.ok() || updated.effective.simulcast_codecs.size() <= 1) {
        return updated;
    }
    const auto local = CodecSet(local_sender_codecs);
    const auto server = CodecSet(server_enabled_codecs);
    const auto allowed = [&](const std::string& codec) {
        return local.contains(codec) &&
            (server_enabled_codecs.empty() || server.contains(codec));
    };

    const bool explicit_backup_requested =
        original_plan.requested.backup_codec.has_value() ||
        (original_plan.requested.policy.has_value() &&
         original_plan.requested.policy->backup != VideoBackupPolicy::Auto &&
         original_plan.requested.policy->backup != VideoBackupPolicy::None);

    if (updated.effective_codec != "vp8" && allowed("vp8")) {
        VideoPublishOptions backup_options = original_plan.requested;
        backup_options.policy.reset();
        backup_options.video_codec = "vp8";
        backup_options.simulcast = true;
        backup_options.scalability_mode.clear();
        backup_options.backup_codec.reset();
        backup_options.auto_backup_codec = false;
        const auto computed = ComputeSimulcastOptions(width, height, backup_options);
        updated.effective.simulcast_codecs.resize(1);
        updated.effective.simulcast_codecs.push_back({"vp8", {}, {}, computed.layers});
        updated.effective.backup_codec = "vp8";
        updated.fallback_reason =
            "backup hardware H264 preflight failed; switched backup codec to vp8";
        updated.resolved_policy = DeriveResolvedVideoPublishPolicy(
            updated.effective, updated.effective.auto_hardware_h264);
        return updated;
    }

    if (allow_software_h264 && allowed("h264")) {
        updated.fallback_reason =
            "backup hardware H264 preflight failed; constrained backup H264 to software";
        updated.resolved_policy = DeriveResolvedVideoPublishPolicy(
            updated.effective, updated.effective.auto_hardware_h264);
        return updated;
    }

    if (!explicit_backup_requested) {
        updated.effective.simulcast_codecs.resize(1);
        updated.effective.backup_codec.reset();
        updated.fallback_reason =
            "backup hardware H264 preflight failed; disabled backup codec";
        updated.resolved_policy = DeriveResolvedVideoPublishPolicy(
            updated.effective, updated.effective.auto_hardware_h264);
        return updated;
    }

    updated.error =
        "backup hardware H264 preflight failed and no fallback backup codec is available in the local/server publish intersection";
    return updated;
}

namespace {

double CodecSoftwareComplexityWeight(std::string_view codec, TrackSource source) noexcept {
    const bool screenshare = source == TrackSource::ScreenShareVideo;
    if (codec == "av1") return screenshare ? 1.8 : 2.4;
    if (codec == "vp9") return screenshare ? 1.3 : 1.6;
    if (codec == "h264") return 1.15;
    if (codec == "h265") return 2.2;
    return 1.0; // vp8 baseline
}

double SpecPixelRateMpps(const SimulcastCodecSpec& spec) {
    const auto effective_layers = LocalVideoTrack::ComputeSignalLayers(spec);
    double total_pps = 0.0;
    for (const auto& layer : effective_layers) {
        if (layer.width <= 0 || layer.height <= 0 || layer.max_fps <= 0) continue;
        total_pps += static_cast<double>(layer.width) *
                     static_cast<double>(layer.height) *
                     static_cast<double>(layer.max_fps);
    }
    return total_pps / 1'000'000.0;
}

double DefaultSoftwareDualEncodeBudgetMpps(const DualEncoderResourceContext& ctx) noexcept {
    if (ctx.max_software_encode_mpps > 0) {
        return static_cast<double>(ctx.max_software_encode_mpps);
    }
    double base = 220.0;
    if (ctx.logical_cpu_cores > 0) {
        if (ctx.logical_cpu_cores <= 2) base = 25.0;
        else if (ctx.logical_cpu_cores <= 4) base = 65.0;
        else if (ctx.logical_cpu_cores <= 6) base = 110.0;
        else if (ctx.logical_cpu_cores <= 8) base = 155.0;
        else base = 220.0;
    }
    // Each additional active local video publication consumes part of the shared budget.
    const double active_scale = std::max(0.4, 1.0 - 0.25 * static_cast<double>(ctx.active_local_video_tracks));
    return base * active_scale;
}

} // namespace

DualEncoderAdmissionResult LocalVideoTrack::EvaluateDualEncoderAdmission(
    const ResolvedVideoPublishPlan& plan,
    const DualEncoderResourceContext& context) {
    DualEncoderAdmissionResult result;
    result.budget_mpps = DefaultSoftwareDualEncodeBudgetMpps(context);
    if (!plan.ok() || plan.effective.simulcast_codecs.size() <= 1) {
        result.verdict = DualEncoderAdmissionVerdict::Admitted;
        result.reason = "single_encoder_publication";
        return result;
    }

    const auto& primary = plan.effective.simulcast_codecs[0];
    const auto& backup = plan.effective.simulcast_codecs[1];
    const auto primary_codec = CodecName(primary.codec);
    const auto backup_codec = CodecName(backup.codec);

    result.primary_weighted_mpps = context.primary_hardware_accelerated
        ? 0.0
        : SpecPixelRateMpps(primary) *
              CodecSoftwareComplexityWeight(primary_codec, plan.effective.source);
    result.backup_weighted_mpps = context.backup_hardware_accelerated
        ? 0.0
        : SpecPixelRateMpps(backup) *
              CodecSoftwareComplexityWeight(backup_codec, plan.effective.source);
    result.worst_case_mpps = result.primary_weighted_mpps + result.backup_weighted_mpps;

    const bool low_power = context.low_power_mode || plan.effective.low_power_mode;
    if (low_power) {
        result.verdict = DualEncoderAdmissionVerdict::DowngradeToSinglePrimary;
        result.reason = "low_power_mode_disallows_dual_encoder";
        return result;
    }

    const bool permanent_simulcast =
        plan.effective.backup_codec_policy == BackupCodecPolicy::Simulcast;
    const double limit_mpps = permanent_simulcast
        ? result.budget_mpps
        : (context.max_software_encode_mpps > 0 ? result.budget_mpps : result.budget_mpps * 1.5);
    if (result.worst_case_mpps > limit_mpps) {
        result.verdict = DualEncoderAdmissionVerdict::DowngradeToSinglePrimary;
        result.reason = permanent_simulcast
            ? "simultaneous_dual_encoder_budget_exceeded"
            : "worst_case_dual_encoder_transition_budget_exceeded";
        return result;
    }

    result.verdict = DualEncoderAdmissionVerdict::Admitted;
    result.reason = "dual_encoder_within_budget";
    return result;
}

ResolvedVideoPublishPlan LocalVideoTrack::ApplyDualEncoderResourceGovernance(
    int width,
    int height,
    const ResolvedVideoPublishPlan& original_plan,
    const DualEncoderResourceContext& context,
    const std::vector<std::string>& local_sender_codecs,
    const std::vector<std::string>& server_enabled_codecs,
    bool prefer_hardware_h264) {
    if (!original_plan.ok() || original_plan.effective.simulcast_codecs.size() <= 1) {
        return original_plan;
    }
    const auto admission = EvaluateDualEncoderAdmission(original_plan, context);
    if (admission.verdict == DualEncoderAdmissionVerdict::Admitted) {
        return original_plan;
    }

    const auto local = CodecSet(local_sender_codecs);
    const auto server = CodecSet(server_enabled_codecs);
    const auto allowed = [&](const std::string& codec) {
        return local.contains(codec) &&
            (server_enabled_codecs.empty() || server.contains(codec));
    };

    std::string chosen_codec;
    if (prefer_hardware_h264 && allowed("h264")) {
        chosen_codec = "h264";
    } else if (original_plan.effective.backup_codec.has_value() &&
               allowed(CodecName(*original_plan.effective.backup_codec))) {
        chosen_codec = CodecName(*original_plan.effective.backup_codec);
    } else {
        for (const auto* candidate : {"h264", "vp8"}) {
            if (allowed(candidate)) {
                chosen_codec = candidate;
                break;
            }
        }
    }
    if (chosen_codec.empty()) {
        // No compatible single-codec alternative is available; drop backup so at least
        // one encoder remains rather than running two unaffordable encoders.
        ResolvedVideoPublishPlan single_primary = original_plan;
        single_primary.effective.simulcast_codecs.resize(1);
        single_primary.effective.backup_codec.reset();
        single_primary.effective.preflight_h264_formats.clear();
        single_primary.backup_hardware_preflighted = false;
        single_primary.fallback_reason =
            "dual-encoder resource budget exceeded (" + admission.reason + "); disabled backup codec";
        single_primary.resolved_policy = DeriveResolvedVideoPublishPolicy(
            single_primary.effective, single_primary.effective.auto_hardware_h264);
        return single_primary;
    }

    VideoPublishOptions downgraded = original_plan.requested;
    downgraded.policy.reset();
    downgraded.video_codec = chosen_codec;
    downgraded.scalability_mode.clear();
    downgraded.simulcast = true;
    downgraded.backup_codec.reset();
    downgraded.auto_backup_codec = false;
    auto resolved = ResolvePublishPlan(
        width, height, downgraded, local_sender_codecs, server_enabled_codecs,
        chosen_codec == "h264" && prefer_hardware_h264);
    if (!resolved.ok()) {
        return original_plan;
    }
    if (chosen_codec == "h264" && original_plan.backup_hardware_preflighted &&
        !original_plan.effective.preflight_h264_formats.empty()) {
        resolved.effective.preflight_h264_formats = original_plan.effective.preflight_h264_formats;
        resolved.resolved_policy = DeriveResolvedVideoPublishPolicy(resolved.effective, true);
    }
    resolved.requested = original_plan.requested;
    resolved.requested_codec = original_plan.requested_codec;
    resolved.requested_policy = original_plan.requested_policy;
    resolved.backup_hardware_preflighted = false;
    resolved.fallback_reason =
        "dual-encoder resource budget exceeded (" + admission.reason +
        "); selected compatible single primary codec";
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    resolved.requested_backend = original_plan.requested_backend;
    resolved.backend_reason = original_plan.backend_reason;
#endif
    return resolved;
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
        VideoSource::FrameSink relay = [weak = std::weak_ptr<LocalVideoTrack>(track)](const VideoFrame& frame, const VideoCaptureOptions& cap_options) {
            if (auto track = weak.lock(); track && !track->muted()) {
                track->notifyVideoFrame(frame, cap_options);
            }
        };
        // A camera source can outlive multiple canceled publications. Do not
        // accumulate an expired callback for every retry on that same source.
        if (source_type == TrackSource::Camera) {
            track->camera_subscription_ = source->subscribe(std::move(relay));
        } else {
            source->addSink(std::move(relay));
        }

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
