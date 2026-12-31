// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include "track.h"
#include "video_source.h"
#include "screen_share_quality.h"
#include "api/media_stream_interface.h"

namespace livekit {

class RtcVideoSource;
namespace telemetry { struct LocalVideoActivityProbe; }

class LocalVideoTrack : public Track {
public:
    static std::shared_ptr<LocalVideoTrack> createLocalVideoTrack(const std::string& name,
                                                                  const std::shared_ptr<VideoSource>& source,
                                                                  TrackSource source_type = TrackSource::Camera,
                                                                  const VideoPublishOptions& options = VideoPublishOptions());

    LocalVideoTrack(const std::string& sid, const std::string& name, std::shared_ptr<VideoSource> source,
                    TrackSource source_type = TrackSource::Camera,
                    const VideoPublishOptions& options = VideoPublishOptions());
    ~LocalVideoTrack() override;

    std::shared_ptr<VideoSource> source() const { return source_; }
    // Input used to plan the committed camera sender, before any negotiated
    // output ceiling. A reconnect can reuse the same track at a new size.
    std::pair<int, int> committed_camera_dimensions() const noexcept {
        const auto value = committed_camera_dimensions_.load(std::memory_order_acquire);
        return {int(value >> 32), int(value & 0xffffffff)};
    }
    VideoFrameDiagnostics frame_diagnostics() const noexcept;
    // Bind the exact native bridge at normal or delayed RTC-track creation.
    void set_rtc_source_for_diagnostics(webrtc::scoped_refptr<RtcVideoSource> source);
    webrtc::scoped_refptr<RtcVideoSource> rtc_source() const;
    void set_publish_telemetry_probe(
        std::shared_ptr<telemetry::LocalVideoActivityProbe> probe);

    void set_publish_options(const VideoPublishOptions& options);
    VideoPublishOptions publish_options() const { std::lock_guard lock(options_mutex_); return publish_options_; }
    VideoPublishOptions requested_publish_options() const { std::lock_guard lock(options_mutex_); return requested_publish_options_; }
    uint64_t publish_options_revision() const { std::lock_guard lock(options_mutex_); return publish_options_revision_; }
    void SetScreenShareProfile(ScreenShareFrameProfile profile);
    std::optional<ScreenShareFrameProfile> screen_share_profile() const {
        std::lock_guard lock(options_mutex_); return screen_profile_;
    }

    void mute() { set_muted(true); }
    void unmute() { set_muted(false); }

    static VideoPublishOptions ComputeSimulcastOptions(int width, int height, const VideoPublishOptions& input_options);
    static VideoPublishOptions ComputeMultiCodecSimulcastOptions(int width, int height, const VideoPublishOptions& input_options);
    static void ClampSimulcastLayersToMaxCount(
        int width,
        int height,
        std::size_t max_layers,
        VideoPublishOptions& opts);
    static ResolvedVideoPublishPlan ResolvePublishPlan(
        int width,
        int height,
        const VideoPublishOptions& requested_options,
        const std::vector<std::string>& local_sender_codecs,
        const std::vector<std::string>& server_enabled_codecs,
        bool prefer_hardware_h264 = false);
    static ResolvedVideoPublishPlan ResolveHardwarePreflightFallback(
        int width,
        int height,
        const ResolvedVideoPublishPlan& original_plan,
        const std::vector<std::string>& local_sender_codecs,
        const std::vector<std::string>& server_enabled_codecs);
    static ResolvedVideoPublishPlan ResolveBackupHardwarePreflightFallback(
        int width,
        int height,
        const ResolvedVideoPublishPlan& original_plan,
        const std::vector<std::string>& local_sender_codecs,
        const std::vector<std::string>& server_enabled_codecs,
        bool allow_software_h264 = false);
    static DualEncoderAdmissionResult EvaluateDualEncoderAdmission(
        const ResolvedVideoPublishPlan& plan,
        const DualEncoderResourceContext& context);
    static ResolvedVideoPublishPlan ApplyDualEncoderResourceGovernance(
        int width,
        int height,
        const ResolvedVideoPublishPlan& original_plan,
        const DualEncoderResourceContext& context,
        const std::vector<std::string>& local_sender_codecs,
        const std::vector<std::string>& server_enabled_codecs,
        bool prefer_hardware_h264 = false);
    static const char* VideoCodecPolicyName(VideoCodecPolicy policy) noexcept;
    static const char* VideoEncodingPolicyName(VideoEncodingPolicy policy) noexcept;
    static const char* VideoLayeringPolicyName(VideoLayeringPolicy policy) noexcept;
    static const char* VideoBackupPolicyName(VideoBackupPolicy policy) noexcept;
    static VideoPublishPolicy DeriveRequestedVideoPublishPolicy(
        const VideoPublishOptions& options);
    static VideoPublishPolicy DeriveResolvedVideoPublishPolicy(
        const VideoPublishOptions& effective,
        bool hardware_accelerated = false);
    static std::vector<VideoLayerSetting> ComputeSignalLayers(
        const SimulcastCodecSpec& spec);
    static std::string CanonicalizeScalabilityMode(std::string_view mode);
    static std::string ClampScalabilityModeForGeometry(
        std::string_view codec,
        TrackSource source,
        int width,
        int height,
        std::string_view requested_mode);
    static int SpatialLayersFromScalabilityMode(const std::string& mode);
    static int TemporalLayersFromScalabilityMode(const std::string& mode);
    static std::string ClassifyPublishMode(const VideoPublishOptions& effective);
    static VideoPublishOptions DefaultVp8SimulcastOptions(int width, int height);

private:
    friend class Room;
    friend class ParticipantSnapshotRoomInspectionAccess;
    void CommitCameraDimensions(std::pair<int, int> input) noexcept {
        if (Track::source() == TrackSource::Camera && input.first > 0 && input.second > 0) {
            committed_camera_dimensions_.store(
                (uint64_t(uint32_t(input.first)) << 32) | uint32_t(input.second), std::memory_order_release);
        }
    }
    void UpdatePreEncodedRegistrationLocked(const std::string& desired_codec) noexcept;

    std::shared_ptr<VideoSource> source_;
    mutable std::mutex rtc_source_mutex_;
    webrtc::scoped_refptr<RtcVideoSource> rtc_source_;
    std::shared_ptr<telemetry::LocalVideoActivityProbe> publish_telemetry_probe_;
    VideoPublishOptions requested_publish_options_;
    VideoPublishOptions publish_options_;
    std::string registered_pre_encoded_codec_;
    mutable std::mutex options_mutex_;
    uint64_t publish_options_revision_ = 1;
    std::optional<ScreenShareFrameProfile> screen_profile_;
    std::atomic<std::uint64_t> committed_camera_dimensions_{0};
    std::shared_ptr<VideoSource::Subscription> camera_subscription_;
};

} // namespace livekit
