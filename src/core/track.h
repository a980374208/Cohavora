// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "../telemetry/live_resources.h"

#if defined(_WIN32)
#include <winsock2.h>
#endif
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <future>
#include <optional>
#include <string>
#include <memory>
#include <vector>
#include <functional>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <tuple>
#include "api/media_stream_interface.h"
#include "audio_frame.h"
#include "video_frame.h"
#include "video_source.h"
#include "webrtc_manager.h"
#include "video_frame_admission.h"
#include "telemetry/stats.h"

namespace webrtc {
class VideoFrame;
}

namespace livekit {

namespace render {
struct RenderFrameMetadata;
class OwnedI420Frame;
class RemoteVideoFrameEndpoint;
}

namespace detail {
std::shared_ptr<void> AcquireTrackRtcRuntime();
}

enum class TrackKind {
    Audio,
    Video,
    Unknown
};

// A signaling declaration, not proof that received media was authenticated.
enum class TrackEncryption { Unknown, None, Gcm, Custom };

enum class TrackSource {
    Unknown,
    Camera,
    Microphone,
    ScreenShareVideo,
    ScreenShareAudio
};

struct AudioPublishPolicy {
    std::string codec = "opus";
    // Zero preserves the existing unconstrained WebRTC sender bitrate.
    int max_bitrate_bps = 0;
    bool dtx = true;
    bool red = true;
    std::string stream;
};

struct ResolvedAudioPublishPlan {
    AudioPublishPolicy requested;
    AudioPublishPolicy effective;
    bool red_disabled_for_encryption = false;
    std::string error;

    bool ok() const { return error.empty(); }
};

struct VideoPreset {
    int width = 0;
    int height = 0;
    int max_bitrate_bps = 0;
    int max_fps = 30;
};

struct VideoLayerSetting {
    int width = 0;
    int height = 0;
    int max_bitrate_bps = 0;
    int max_fps = 30;
    std::string rid; // "f", "h", "q"
    double scale_resolution_down_by = 1.0;
    bool operator==(const VideoLayerSetting&) const = default;
};

// Signaling-advertised layers of one codec, not requested or received sizes.
// Keep quality and RID exactly as advertised: a highest layer need not use f.
enum class PublishedVideoQuality { Low, Medium, High };

struct PublishedVideoLayer {
    PublishedVideoQuality quality = PublishedVideoQuality::High;
    uint32_t width = 0;
    uint32_t height = 0;
    std::string rid;
    uint32_t bitrate_bps = 0; // Advertised target, zero when unspecified.

    bool operator==(const PublishedVideoLayer& other) const {
        return quality == other.quality && width == other.width &&
            height == other.height && rid == other.rid && bitrate_bps == other.bitrate_bps;
    }
};

inline std::vector<PublishedVideoLayer> NormalizePublishedVideoLayers(
    std::vector<PublishedVideoLayer> layers) {
    layers.erase(std::remove_if(layers.begin(), layers.end(), [](const auto& layer) {
        const bool known_quality = layer.quality == PublishedVideoQuality::Low ||
            layer.quality == PublishedVideoQuality::Medium ||
            layer.quality == PublishedVideoQuality::High;
        return !known_quality || layer.width == 0 || layer.height == 0;
    }), layers.end());
    std::sort(layers.begin(), layers.end(), [](const auto& left, const auto& right) {
        return std::tie(left.quality, left.width, left.height, left.rid, left.bitrate_bps) <
            std::tie(right.quality, right.width, right.height, right.rid, right.bitrate_bps);
    });
    // Conflicting targets do not create another spatial layer. Keep the
    // smallest declared value so a duplicate cannot inflate the demand.
    layers.erase(std::unique(layers.begin(), layers.end(), [](const auto& left, const auto& right) {
        return std::tie(left.quality, left.width, left.height, left.rid) ==
            std::tie(right.quality, right.width, right.height, right.rid);
    }), layers.end());
    return layers;
}

enum class BackupCodecPolicy {
    PreferRegression = 0,
    Simulcast = 1,
    Regression = 2,
};

enum class DegradationPreference {
    Disabled = 0,
    MaintainFramerate = 1,
    MaintainResolution = 2,
    Balanced = 3,
};

struct SimulcastCodecSpec {
    std::string codec = "vp8";
    std::string cid;
    std::string scalability_mode;
    std::vector<VideoLayerSetting> layers;
    bool operator==(const SimulcastCodecSpec&) const = default;
};

enum class VideoEncoderBackend {
    Default = 0,
    PreEncoded = 1,
};

enum class VideoCodecPolicy {
    Auto = 0,
    Vp8 = 1,
    H264 = 2,
    H265 = 3,
    Vp9 = 4,
    Av1 = 5,
};

enum class VideoEncodingPolicy {
    Auto = 0,
    Hardware = 1,
    Software = 2,
    PreEncoded = 3,
};

enum class VideoLayeringPolicy {
    Auto = 0,
    Single = 1,
    Simulcast = 2,
    Svc = 3,
};

enum class VideoBackupPolicy {
    Auto = 0,
    None = 1,
    PreferRegression = 2,
    Regression = 3,
    Simulcast = 4,
};

struct VideoPublishPolicy {
    VideoCodecPolicy codec = VideoCodecPolicy::Auto;
    VideoEncodingPolicy encoding = VideoEncodingPolicy::Auto;
    VideoLayeringPolicy layering = VideoLayeringPolicy::Auto;
    VideoBackupPolicy backup = VideoBackupPolicy::Auto;
    std::optional<VideoCodecPolicy> backup_codec;
    std::string scalability_mode;
    bool operator==(const VideoPublishPolicy&) const = default;
};

struct DualEncoderResourceContext {
    uint32_t logical_cpu_cores = 0;
    bool primary_hardware_accelerated = false;
    bool backup_hardware_accelerated = false;
    bool low_power_mode = false;
    uint32_t active_local_video_tracks = 0;
    uint64_t max_software_encode_mpps = 0;
    bool operator==(const DualEncoderResourceContext&) const = default;
};

enum class DualEncoderAdmissionVerdict {
    Admitted = 0,
    DowngradeToSinglePrimary = 1,
};

struct DualEncoderAdmissionResult {
    DualEncoderAdmissionVerdict verdict = DualEncoderAdmissionVerdict::Admitted;
    double primary_weighted_mpps = 0.0;
    double backup_weighted_mpps = 0.0;
    double worst_case_mpps = 0.0;
    double budget_mpps = 0.0;
    std::string reason;
};

struct LocalVideoBackupDiagnostics {
    std::string track_sid;
    std::string primary_codec;
    std::string backup_codec;
    VideoBackupPolicy backup_policy = VideoBackupPolicy::None;
    bool backup_hardware_preflighted = false;
    bool primary_active = false;
    bool backup_active = false;
    bool dual_active = false;
    uint64_t dual_active_transitions = 0;
    uint64_t regression_transitions = 0;
    int64_t dual_active_duration_ms = 0;
    int64_t backup_active_duration_ms = 0;
};

struct VideoPublishOptions {
    TrackSource source = TrackSource::Camera;
    VideoEncoderBackend video_encoder_backend = VideoEncoderBackend::Default;
    bool simulcast = true;
    std::string video_codec; // "" (unspecified: "vp8" for normal tracks, source codec for EncodedVideoSource), "auto", "vp8", "h264", "vp9", "av1", "h265"
    std::string scalability_mode = ""; // e.g. "L3T3_KEY"
    std::vector<VideoLayerSetting> layers;
    std::optional<DegradationPreference> degradation_preference;
    std::optional<FrameMetadataFeatures> frame_metadata_features;
    std::string stream;

    // GAP-03: Backup Codec & Multi-Codec Simulcast
    std::optional<std::string> backup_codec; // e.g. "vp8", "h264"
    BackupCodecPolicy backup_codec_policy = BackupCodecPolicy::PreferRegression;
    std::vector<SimulcastCodecSpec> simulcast_codecs;
    bool auto_backup_codec = true;
    // Zero retains SDK preset behavior. The application's screen-share session
    // explicitly supplies 15/20/30; camera encoding is unaffected.
    int screen_share_fps = 0;
    // Resolved automatic policy for this sender, independent of explicit H264.
    bool auto_hardware_h264 = false;
    bool allow_vp8_fallback = false;
    // Resolved only: exact local H264 formats whose real layer parameters
    // passed hardware initialization and retirement before AddTrack.
    std::vector<webrtc::SdpVideoFormat> preflight_h264_formats;
    // Resolved only: normalized codec of an attached EncodedVideoSource so
    // ResolvePublishPlan rejects explicit video_codec conflicts before SDP.
    std::string pre_encoded_source_codec;
    // Unified 4-dimension publish policy intent (Codec / Encoding / Layering / Backup).
    // Optional to preserve backward compatibility with legacy field callers.
    std::optional<VideoPublishPolicy> policy;
    bool low_power_mode = false;
    // Optional per-RTP-encoding ceilings for raw camera and screen sources.
    // Zero leaves the codec's preset unchanged, including on republication.
    int max_framerate_fps = 0;
    int max_bitrate_bps = 0;
    bool operator==(const VideoPublishOptions&) const = default;
};

struct ResolvedVideoPublishPlan {
    VideoPublishOptions requested;
    VideoPublishOptions effective;
    std::string requested_codec;
    std::string effective_codec;
    std::string fallback_reason;
    std::string error;
    VideoPublishPolicy requested_policy;
    VideoPublishPolicy resolved_policy;
    bool backup_hardware_preflighted = false;
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
    // Frozen for this publication; later preference changes must not relabel it.
    std::string requested_backend;
    LinuxEncoderCapabilityReason backend_reason = LinuxEncoderCapabilityReason::None;
#endif

    bool ok() const { return error.empty(); }
    bool used_fallback() const {
        return ok() && requested_codec != "auto" &&
            requested_codec != effective_codec;
    }
};

class Track {
private:
#if defined(COHAVORA_LIVE_RESOURCE_DIAGNOSTICS)
    telemetry::LiveResource<telemetry::Resource::Track> live_track_;
#endif
    friend class Room;
    // Room configures the captured native track outside its mutex, then swaps
    // only the binding at the generation-protected commit. Retire the old
    // reference outside that mutex as well.
    webrtc::scoped_refptr<webrtc::MediaStreamTrackInterface> ExchangeRtcTrackBinding(
        webrtc::scoped_refptr<webrtc::MediaStreamTrackInterface> track, bool output_muted) {
        output_muted_.store(output_muted, std::memory_order_relaxed);
        if (track && !rtc_runtime_) rtc_runtime_ = detail::AcquireTrackRtcRuntime();
        return std::exchange(rtc_track_, std::move(track));
    }
    void set_output_muted(bool muted) {
        output_muted_.store(muted, std::memory_order_relaxed);
        UpdateRtcTrackEnabled();
    }
    void UpdateRtcTrackEnabled() {
        if (rtc_track_) {
            rtc_track_->set_enabled(!muted() && !playout_muted() && volume_ > 0.001);
        }
    }
    struct AudioSinkRegistry;
    struct RawAudioSinkRegistry;
    struct VideoSinkRegistry;
    struct I420VideoSinkRegistry;

public:
    struct RawAudioFrameView {
        const int16_t* samples = nullptr;
        int sample_rate = 0;
        int num_channels = 0;
        int samples_per_channel = 0;

        size_t totalSamples() const noexcept {
            return (samples_per_channel > 0 && num_channels > 0)
                ? static_cast<size_t>(samples_per_channel) * static_cast<size_t>(num_channels)
                : 0u;
        }
    };

    using AudioFrameSink = std::function<void(const AudioFrame&)>;
    using RawAudioFrameSink = std::function<void(const RawAudioFrameView&)>;
    using VideoFrameSink = std::function<void(const VideoFrame&, const VideoCaptureOptions&)>;
    using I420VideoFrameSink = std::function<void(std::shared_ptr<const render::OwnedI420Frame>)>;
    using NativeVideoFrameSink = std::function<bool(const webrtc::VideoFrame&, const render::RenderFrameMetadata&)>;
    using StatsProvider = std::function<std::optional<StatsReport>(std::chrono::milliseconds timeout)>;

private:
    struct I420VideoSinkEntry {
        I420VideoFrameSink sink;
        std::shared_ptr<VideoFrameAdmission> admission;
        std::function<bool()> valid;
        std::function<bool()> uses_retained;
        NativeVideoFrameSink native_sink;
    };

public:
    // A move-only snapshot of the consumers admitted for this specific frame.
    // Destruction on copy failure automatically cancels outstanding permits.
    class I420VideoFrameDelivery {
    public:
        I420VideoFrameDelivery() = default;
        I420VideoFrameDelivery(I420VideoFrameDelivery&&) = default;
        I420VideoFrameDelivery& operator=(I420VideoFrameDelivery&&) = default;
        I420VideoFrameDelivery(const I420VideoFrameDelivery&) = delete;
        bool empty() const {
            return std::none_of(recipients_.begin(), recipients_.end(), [](const auto& r) { return bool(r.entry); });
        }
        uint64_t rejected_rate = 0;
        uint64_t rejected_inactive = 0;
        uint64_t rejected_busy = 0;
        std::function<bool()> binding_valid;
        void Deliver(const std::shared_ptr<const render::OwnedI420Frame>& frame) {
            if (!frame) return;
            for (auto& recipient : recipients_) {
                const auto& entry = recipient.entry;
                if (!entry) continue;
                if ((!binding_valid || binding_valid()) &&
                    (!entry->valid || entry->valid()) && recipient.permit.Commit()) {
                    entry->sink(frame);
                }
            }
            recipients_.clear();
        }
        void DeliverNative(const webrtc::VideoFrame& frame, const render::RenderFrameMetadata& metadata) {
            for (auto& recipient : recipients_) {
                if (!recipient.entry || !recipient.entry->native_sink) continue;
                const auto& entry = recipient.entry;
                if ((!binding_valid || binding_valid()) &&
                    (!entry->valid || entry->valid())) {
                    if (entry->native_sink(frame, metadata)) {
                        (void)recipient.permit.Commit();
                        recipient.entry.reset();
                    }
                }
            }
        }
    private:
        friend class Track;
        struct Recipient {
            std::shared_ptr<I420VideoSinkEntry> entry;
            VideoFrameAdmission::Permit permit;
        };
        std::vector<Recipient> recipients_;
    };

    // Move-only token. Destroying or resetting it unregisters the audio sink without
    // depending on the Track object's lifetime.
    class AudioFrameSubscription {
    public:
        AudioFrameSubscription() = default;
        ~AudioFrameSubscription() { reset(); }

        AudioFrameSubscription(const AudioFrameSubscription&) = delete;
        AudioFrameSubscription& operator=(const AudioFrameSubscription&) = delete;

        AudioFrameSubscription(AudioFrameSubscription&& other) noexcept
            : registry_(std::move(other.registry_)), id_(std::exchange(other.id_, 0)) {}

        AudioFrameSubscription& operator=(AudioFrameSubscription&& other) noexcept {
            if (this != &other) {
                reset();
                registry_ = std::move(other.registry_);
                id_ = std::exchange(other.id_, 0);
            }
            return *this;
        }

        void reset() noexcept;
        bool active() const noexcept { return id_ != 0 && !registry_.expired(); }

    private:
        friend class Track;
        AudioFrameSubscription(std::weak_ptr<AudioSinkRegistry> registry, uint64_t id)
            : registry_(std::move(registry)), id_(id) {}

        std::weak_ptr<AudioSinkRegistry> registry_;
        uint64_t id_ = 0;
    };

    class RawAudioFrameSubscription {
    public:
        RawAudioFrameSubscription() = default;
        ~RawAudioFrameSubscription() { reset(); }

        RawAudioFrameSubscription(const RawAudioFrameSubscription&) = delete;
        RawAudioFrameSubscription& operator=(const RawAudioFrameSubscription&) = delete;

        RawAudioFrameSubscription(RawAudioFrameSubscription&& other) noexcept
            : registry_(std::move(other.registry_)), id_(std::exchange(other.id_, 0)) {}

        RawAudioFrameSubscription& operator=(RawAudioFrameSubscription&& other) noexcept {
            if (this != &other) {
                reset();
                registry_ = std::move(other.registry_);
                id_ = std::exchange(other.id_, 0);
            }
            return *this;
        }

        void reset() noexcept;
        bool active() const noexcept { return id_ != 0 && !registry_.expired(); }

    private:
        friend class Track;
        RawAudioFrameSubscription(std::weak_ptr<RawAudioSinkRegistry> registry, uint64_t id)
            : registry_(std::move(registry)), id_(id) {}

        std::weak_ptr<RawAudioSinkRegistry> registry_;
        uint64_t id_ = 0;
    };

    // Move-only token. Destroying or resetting it unregisters the video sink without
    // depending on the Track object's lifetime.
    class VideoFrameSubscription {
    public:
        VideoFrameSubscription() = default;
        ~VideoFrameSubscription() { reset(); }

        VideoFrameSubscription(const VideoFrameSubscription&) = delete;
        VideoFrameSubscription& operator=(const VideoFrameSubscription&) = delete;

        VideoFrameSubscription(VideoFrameSubscription&& other) noexcept
            : registry_(std::move(other.registry_)), id_(std::exchange(other.id_, 0)) {}

        VideoFrameSubscription& operator=(VideoFrameSubscription&& other) noexcept {
            if (this != &other) {
                reset();
                registry_ = std::move(other.registry_);
                id_ = std::exchange(other.id_, 0);
            }
            return *this;
        }

        void reset() noexcept;
        bool active() const noexcept { return id_ != 0 && !registry_.expired(); }

    private:
        friend class Track;
        VideoFrameSubscription(std::weak_ptr<VideoSinkRegistry> registry, uint64_t id)
            : registry_(std::move(registry)), id_(id) {}

        std::weak_ptr<VideoSinkRegistry> registry_;
        uint64_t id_ = 0;
    };

    // Move-only token. Destroying or resetting it unregisters the sink without
    // depending on the Track object's lifetime.
    class I420VideoFrameSubscription {
    public:
        I420VideoFrameSubscription() = default;
        ~I420VideoFrameSubscription() { reset(); }

        I420VideoFrameSubscription(const I420VideoFrameSubscription&) = delete;
        I420VideoFrameSubscription& operator=(const I420VideoFrameSubscription&) = delete;

        I420VideoFrameSubscription(I420VideoFrameSubscription&& other) noexcept
            : registry_(std::move(other.registry_)), id_(std::exchange(other.id_, 0)) {}

        I420VideoFrameSubscription& operator=(I420VideoFrameSubscription&& other) noexcept {
            if (this != &other) {
                reset();
                registry_ = std::move(other.registry_);
                id_ = std::exchange(other.id_, 0);
            }
            return *this;
        }

        void reset() noexcept;
        bool active() const noexcept { return id_ != 0 && !registry_.expired(); }

    private:
        friend class Track;
        I420VideoFrameSubscription(std::weak_ptr<I420VideoSinkRegistry> registry, uint64_t id)
            : registry_(std::move(registry)), id_(id) {}

        std::weak_ptr<I420VideoSinkRegistry> registry_;
        uint64_t id_ = 0;
    };

    Track(const std::string& sid, const std::string& name, TrackKind kind, TrackSource source = TrackSource::Unknown)
        : sid_(sid), name_(name), kind_(kind), source_(source), muted_(false) {}
    virtual ~Track() {
        std::lock_guard lock(i420_video_sink_registry_->mutex);
        for (const auto& [id, entry] : i420_video_sink_registry_->sinks) entry->admission->Deactivate();
    }

    std::string sid() const { return sid_; }
    std::string name() const { return name_; }
    TrackKind kind() const { return kind_; }
    TrackSource source() const { return source_.load(std::memory_order_relaxed); }
    void set_source(TrackSource source) { source_.store(source, std::memory_order_relaxed); }
    bool muted() const { return muted_.load(std::memory_order_relaxed); }

    // Receiver-only controls must never alter the publisher's muted state,
    // which is projected to participants and synchronized with the SFU.
    bool playout_muted() const {
        return playout_muted_.load(std::memory_order_relaxed) ||
            output_muted_.load(std::memory_order_relaxed);
    }
    void set_playout_muted(bool muted) {
        playout_muted_.store(muted, std::memory_order_relaxed);
        UpdateRtcTrackEnabled();
    }

    void set_muted(bool muted) {
        muted_.store(muted, std::memory_order_relaxed);
        UpdateRtcTrackEnabled();
    }

    void set_volume(double volume) {
        volume_ = volume;
        if (rtc_track_ && kind_ == TrackKind::Audio) {
            auto* audio_track = static_cast<webrtc::AudioTrackInterface*>(rtc_track_.get());
            if (audio_track) {
                audio_track->SetVolume(volume);
                UpdateRtcTrackEnabled();
            }
        }
    }
    double volume() const { return volume_; }

    void set_sid(const std::string& sid) { sid_ = sid; }

    std::optional<StatsReport> getStats(
        std::chrono::milliseconds timeout = std::chrono::milliseconds(2000)) const {
        StatsProvider provider;
        {
            std::lock_guard<std::mutex> lock(stats_mutex_);
            provider = stats_provider_;
        }
        if (!provider) {
            return std::nullopt;
        }
        return provider(timeout);
    }

    std::future<std::optional<StatsReport>> getStatsAsync(
        std::chrono::milliseconds timeout = std::chrono::milliseconds(2000)) const {
        StatsProvider provider;
        {
            std::lock_guard<std::mutex> lock(stats_mutex_);
            provider = stats_provider_;
        }
        if (!provider) {
            std::promise<std::optional<StatsReport>> p;
            p.set_value(std::nullopt);
            return p.get_future();
        }
        return std::async(std::launch::async, [provider = std::move(provider), timeout]() {
            return provider(timeout);
        });
    }

    void set_stats_provider(StatsProvider provider) {
        std::lock_guard<std::mutex> lock(stats_mutex_);
        stats_provider_ = std::move(provider);
    }

    void clear_stats_provider() {
        StatsProvider retired;
        {
            std::lock_guard<std::mutex> lock(stats_mutex_);
            retired = std::move(stats_provider_);
            stats_provider_ = {};
        }
    }

    void RetainRtcRuntime(std::shared_ptr<void> runtime) {
        if (runtime && !rtc_runtime_) rtc_runtime_ = std::move(runtime);
    }

    webrtc::scoped_refptr<webrtc::MediaStreamTrackInterface> rtc_track() const { return rtc_track_; }
    void set_rtc_track(webrtc::scoped_refptr<webrtc::MediaStreamTrackInterface> rtc_track) {
        if (rtc_track && !rtc_runtime_) rtc_runtime_ = detail::AcquireTrackRtcRuntime();
        rtc_track_ = std::move(rtc_track);
        if (rtc_track_) {
            UpdateRtcTrackEnabled();
            if (kind_ == TrackKind::Audio) {
                auto* audio_track = static_cast<webrtc::AudioTrackInterface*>(rtc_track_.get());
                if (audio_track) {
                    audio_track->SetVolume(volume_);
                }
            }
        }
    }

    void addAudioSink(AudioFrameSink sink) {
        std::lock_guard<std::mutex> lock(sink_mutex_);
        if (sink) {
            audio_sinks_.push_back(std::move(sink));
            legacy_audio_sink_count_.store(audio_sinks_.size(), std::memory_order_release);
        }
    }

    AudioFrameSubscription subscribeAudioFrames(AudioFrameSink sink) {
        if (!sink) return {};
        auto registry = audio_sink_registry_;
        std::lock_guard<std::mutex> lock(registry->mutex);
        const uint64_t id = registry->next_id++;
        registry->sinks.emplace(id, std::move(sink));
        registry->count.store(registry->sinks.size(), std::memory_order_release);
        return AudioFrameSubscription(registry, id);
    }

    RawAudioFrameSubscription subscribeRawAudioFrames(RawAudioFrameSink sink) {
        if (!sink) return {};
        auto registry = raw_audio_sink_registry_;
        std::lock_guard<std::mutex> lock(registry->mutex);
        const uint64_t id = registry->next_id++;
        registry->sinks.emplace(id, std::move(sink));
        registry->count.store(registry->sinks.size(), std::memory_order_release);
        return RawAudioFrameSubscription(registry, id);
    }

    bool hasOwnedAudioSinks() const noexcept {
        return legacy_audio_sink_count_.load(std::memory_order_acquire) > 0 ||
            (audio_sink_registry_ &&
             audio_sink_registry_->count.load(std::memory_order_acquire) > 0);
    }

    bool hasRawAudioSinks() const noexcept {
        return raw_audio_sink_registry_ &&
            raw_audio_sink_registry_->count.load(std::memory_order_acquire) > 0;
    }

    bool hasAudioSinks() const noexcept {
        return hasOwnedAudioSinks() || hasRawAudioSinks();
    }

    void addVideoSink(VideoFrameSink sink) {
        std::lock_guard<std::mutex> lock(sink_mutex_);
        if (sink) video_sinks_.push_back(sink);
    }

    VideoFrameSubscription subscribeVideoFrames(VideoFrameSink sink) {
        if (!sink) return {};
        auto registry = video_sink_registry_;
        std::lock_guard<std::mutex> lock(registry->mutex);
        const uint64_t id = registry->next_id++;
        registry->sinks.emplace(id, std::move(sink));
        return VideoFrameSubscription(registry, id);
    }

    I420VideoFrameSubscription subscribeI420VideoFrames(
            I420VideoFrameSink sink,
            std::shared_ptr<VideoFrameAdmission> admission = {},
            std::function<bool()> valid = {}, std::function<bool()> uses_retained = {},
            NativeVideoFrameSink native_sink = {}) {
        if (!sink) return {};

        auto registry = i420_video_sink_registry_;
        std::lock_guard<std::mutex> lock(registry->mutex);
        const uint64_t id = registry->next_id++;
        if (!admission) admission = std::make_shared<VideoFrameAdmission>();
        registry->sinks.emplace(id, std::make_shared<I420VideoSinkEntry>(
            I420VideoSinkEntry{std::move(sink), std::move(admission), std::move(valid), std::move(uses_retained),
                std::move(native_sink)}));
        return I420VideoFrameSubscription(registry, id);
    }

    I420VideoFrameDelivery prepareI420VideoDelivery(VideoFrameAdmission::Clock::time_point time,
                                                   bool retained_selected = false) {
        I420VideoFrameDelivery delivery;
        std::vector<std::shared_ptr<I420VideoSinkEntry>> entries;
        {
            std::lock_guard lock(i420_video_sink_registry_->mutex);
            entries.reserve(i420_video_sink_registry_->sinks.size());
            for (const auto& [id, entry] : i420_video_sink_registry_->sinks) entries.push_back(entry);
        }
        delivery.recipients_.reserve(entries.size());
        for (auto& entry : entries) {
            if (retained_selected && entry->uses_retained && entry->uses_retained()) continue;
            if (entry->valid && !entry->valid()) {
                ++delivery.rejected_inactive;
                continue;
            }
            VideoFrameAdmission::Rejection reason;
            auto permit = entry->admission->TryAcquire(time, reason);
            if (permit) {
                delivery.recipients_.push_back({std::move(entry), std::move(*permit)});
            } else if (reason == VideoFrameAdmission::Rejection::Rate) {
                ++delivery.rejected_rate;
            } else if (reason == VideoFrameAdmission::Rejection::Busy) {
                ++delivery.rejected_busy;
            } else {
                ++delivery.rejected_inactive;
            }
        }
        return delivery;
    }

    void notifyRawAudioFrame(const RawAudioFrameView& view) {
        if (!hasRawAudioSinks() || !view.samples || view.totalSamples() == 0) return;
        std::vector<RawAudioFrameSink> managed_sinks;
        if (auto registry = raw_audio_sink_registry_) {
            std::lock_guard<std::mutex> lock(registry->mutex);
            managed_sinks.reserve(registry->sinks.size());
            for (const auto& [id, sink] : registry->sinks) {
                (void)id;
                managed_sinks.push_back(sink);
            }
        }
        for (const auto& s : managed_sinks) s(view);
    }

    void notifyOwnedAudioSinks(const AudioFrame& frame) {
        if (!hasOwnedAudioSinks()) return;
        std::vector<AudioFrameSink> sinks;
        if (legacy_audio_sink_count_.load(std::memory_order_acquire) > 0) {
            std::lock_guard<std::mutex> lock(sink_mutex_);
            sinks = audio_sinks_;
        }
        std::vector<AudioFrameSink> managed_sinks;
        if (auto registry = audio_sink_registry_;
            registry && registry->count.load(std::memory_order_acquire) > 0) {
            std::lock_guard<std::mutex> lock(registry->mutex);
            managed_sinks.reserve(registry->sinks.size());
            for (const auto& [id, sink] : registry->sinks) {
                managed_sinks.push_back(sink);
            }
        }
        for (const auto& s : sinks) s(frame);
        for (const auto& s : managed_sinks) s(frame);
    }

    void notifyAudioFrame(const AudioFrame& frame) {
        if (hasRawAudioSinks() && !frame.data().empty()) {
            RawAudioFrameView view;
            view.samples = frame.data().data();
            view.sample_rate = frame.sampleRate();
            view.num_channels = frame.numChannels();
            view.samples_per_channel = frame.samplesPerChannel();
            notifyRawAudioFrame(view);
        }
        notifyOwnedAudioSinks(frame);
    }

    void notifyNativeAudioData(const RawAudioFrameView& view) {
        const size_t total = view.totalSamples();
        if (!view.samples || total == 0) return;
        if (hasRawAudioSinks()) {
            notifyRawAudioFrame(view);
        }
        if (hasOwnedAudioSinks()) {
            AudioFrame frame(
                std::vector<int16_t>(view.samples, view.samples + total),
                view.sample_rate,
                view.num_channels,
                view.samples_per_channel);
            notifyOwnedAudioSinks(frame);
        }
    }

    void setRemoteVideoEndpoint(const std::shared_ptr<render::RemoteVideoFrameEndpoint>& endpoint) {
        std::lock_guard lock(i420_video_sink_registry_->mutex);
        remote_video_endpoint_ = endpoint;
    }
    std::shared_ptr<render::RemoteVideoFrameEndpoint> remoteVideoEndpoint() const {
        std::lock_guard lock(i420_video_sink_registry_->mutex);
        return remote_video_endpoint_.lock();
    }

    void notifyVideoFrame(const VideoFrame& frame, const VideoCaptureOptions& options) {
        std::vector<VideoFrameSink> sinks;
        {
            std::lock_guard<std::mutex> lock(sink_mutex_);
            sinks = video_sinks_;
        }
        std::vector<VideoFrameSink> managed_sinks;
        if (auto registry = video_sink_registry_) {
            std::lock_guard<std::mutex> lock(registry->mutex);
            managed_sinks.reserve(registry->sinks.size());
            for (const auto& [id, sink] : registry->sinks) {
                (void)id;
                managed_sinks.push_back(sink);
            }
        }
        for (const auto& s : sinks) s(frame, options);
        for (const auto& s : managed_sinks) s(frame, options);
    }

    void notifyI420VideoFrame(std::shared_ptr<const render::OwnedI420Frame> frame) {
        if (!frame) return;

        auto registry = i420_video_sink_registry_;
        std::vector<std::shared_ptr<I420VideoSinkEntry>> sinks;
        {
            std::lock_guard<std::mutex> lock(registry->mutex);
            sinks.reserve(registry->sinks.size());
            for (const auto& [id, sink] : registry->sinks) {
                sinks.push_back(sink);
            }
        }
        // Already-owned callers retain their delivery contract. Admission is
        // applied by the native producer before it converts or copies pixels.
        for (const auto& entry : sinks) {
            if (entry->admission->active()) entry->sink(frame);
        }
    }

private:
    struct AudioSinkRegistry {
        std::mutex mutex;
        uint64_t next_id = 1;
        std::atomic<size_t> count{0};
        std::unordered_map<uint64_t, AudioFrameSink> sinks;
    };

    struct RawAudioSinkRegistry {
        std::mutex mutex;
        uint64_t next_id = 1;
        std::atomic<size_t> count{0};
        std::unordered_map<uint64_t, RawAudioFrameSink> sinks;
    };

    struct VideoSinkRegistry {
        std::mutex mutex;
        uint64_t next_id = 1;
        std::unordered_map<uint64_t, VideoFrameSink> sinks;
    };

    struct I420VideoSinkRegistry {
        std::mutex mutex;
        uint64_t next_id = 1;
        std::unordered_map<uint64_t, std::shared_ptr<I420VideoSinkEntry>> sinks;
    };

    std::string sid_;
    std::string name_;
    TrackKind kind_;
    std::atomic<TrackSource> source_;
    std::atomic<bool> muted_;
    std::atomic<bool> playout_muted_{false};
    std::atomic<bool> output_muted_{false};
    double volume_ = 1.0;

    // Must outlive rtc_track_ whose WebRTC proxy destructor posts to signaling_thread_.
    std::shared_ptr<void> rtc_runtime_;
    webrtc::scoped_refptr<webrtc::MediaStreamTrackInterface> rtc_track_;

    std::mutex sink_mutex_;
    std::atomic<size_t> legacy_audio_sink_count_{0};
    std::vector<AudioFrameSink> audio_sinks_;
    std::vector<VideoFrameSink> video_sinks_;
    std::shared_ptr<AudioSinkRegistry> audio_sink_registry_ = std::make_shared<AudioSinkRegistry>();
    std::shared_ptr<RawAudioSinkRegistry> raw_audio_sink_registry_ = std::make_shared<RawAudioSinkRegistry>();
    std::shared_ptr<VideoSinkRegistry> video_sink_registry_ = std::make_shared<VideoSinkRegistry>();
    std::shared_ptr<I420VideoSinkRegistry> i420_video_sink_registry_ = std::make_shared<I420VideoSinkRegistry>();
    std::weak_ptr<render::RemoteVideoFrameEndpoint> remote_video_endpoint_;
    mutable std::mutex stats_mutex_;
    StatsProvider stats_provider_;
};

inline void Track::AudioFrameSubscription::reset() noexcept {
    const uint64_t id = std::exchange(id_, 0);
    if (auto registry = registry_.lock()) {
        std::lock_guard<std::mutex> lock(registry->mutex);
        registry->sinks.erase(id);
        registry->count.store(registry->sinks.size(), std::memory_order_release);
    }
    registry_.reset();
}

inline void Track::RawAudioFrameSubscription::reset() noexcept {
    const uint64_t id = std::exchange(id_, 0);
    if (auto registry = registry_.lock()) {
        std::lock_guard<std::mutex> lock(registry->mutex);
        registry->sinks.erase(id);
        registry->count.store(registry->sinks.size(), std::memory_order_release);
    }
    registry_.reset();
}

inline void Track::VideoFrameSubscription::reset() noexcept {
    const uint64_t id = std::exchange(id_, 0);
    if (auto registry = registry_.lock()) {
        std::lock_guard<std::mutex> lock(registry->mutex);
        registry->sinks.erase(id);
    }
    registry_.reset();
}

inline void Track::I420VideoFrameSubscription::reset() noexcept {
    const uint64_t id = std::exchange(id_, 0);
    if (auto registry = registry_.lock()) {
        std::lock_guard<std::mutex> lock(registry->mutex);
        if (const auto it = registry->sinks.find(id); it != registry->sinks.end()) {
            it->second->admission->Deactivate();
        }
        registry->sinks.erase(id);
    }
    registry_.reset();
}

class TrackPublication {
public:
    enum class SubscriptionError {
        None,
        CodecUnsupported,
        TrackNotFound,
        Unknown,
        EncryptionRequired,
    };

    enum class StreamState {
        Active,
        Paused,
        Unknown,
    };

    struct StateSnapshot {
        std::string sid;
        std::string name;
        std::shared_ptr<Track> track;
        TrackKind kind = TrackKind::Unknown;
        TrackSource source = TrackSource::Unknown;
        bool muted = false;
        StreamState stream_state = StreamState::Active;
        bool subscription_allowed = true;
        SubscriptionError subscription_error = SubscriptionError::None;
        TrackEncryption encryption = TrackEncryption::Unknown;
        // Signaling-advertised source size, not a requested or received size.
        // Both zero means the source dimensions are unknown.
        uint32_t source_width = 0;
        uint32_t source_height = 0;
        std::vector<PublishedVideoLayer> published_video_layers;
    };

    TrackPublication(std::shared_ptr<Track> track, const std::string& sid, const std::string& name)
        : track_(track), sid_(sid), name_(name) {}
    TrackPublication(const TrackPublication& other) {
        const auto snapshot = other.SnapshotState();
        track_ = snapshot.track;
        sid_ = snapshot.sid;
        name_ = snapshot.name;
        stream_state_ = snapshot.stream_state;
        subscription_allowed_ = snapshot.subscription_allowed;
        subscription_error_ = snapshot.subscription_error;
        encryption_ = snapshot.encryption;
        source_width_ = snapshot.source_width;
        source_height_ = snapshot.source_height;
        published_video_layers_ = snapshot.published_video_layers;
    }
    TrackPublication& operator=(const TrackPublication& other) {
        if (this == &other) return *this;
        const auto snapshot = other.SnapshotState();
        std::lock_guard<std::mutex> lock(state_mutex_);
        track_ = snapshot.track;
        sid_ = snapshot.sid;
        name_ = snapshot.name;
        stream_state_ = snapshot.stream_state;
        subscription_allowed_ = snapshot.subscription_allowed;
        subscription_error_ = snapshot.subscription_error;
        encryption_ = snapshot.encryption;
        source_width_ = snapshot.source_width;
        source_height_ = snapshot.source_height;
        published_video_layers_ = snapshot.published_video_layers;
        return *this;
    }
    virtual ~TrackPublication() = default;

    std::string sid() const {
        std::lock_guard<std::mutex> lock(state_mutex_);
        return sid_;
    }
    std::string name() const {
        std::lock_guard<std::mutex> lock(state_mutex_);
        return name_;
    }
    std::shared_ptr<Track> track() const {
        std::lock_guard<std::mutex> lock(state_mutex_);
        return track_;
    }
    using TrackAttachedObserver = std::function<void(const std::shared_ptr<Track>&)>;
    void addTrackAttachedObserver(TrackAttachedObserver observer) {
        if (!observer) return;
        std::shared_ptr<Track> current;
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            track_attached_observers_.push_back(observer);
            current = track_;
        }
        if (current) {
            observer(current);
        }
    }
    void set_track(std::shared_ptr<Track> track) {
        std::vector<TrackAttachedObserver> observers;
        std::shared_ptr<Track> attached = std::move(track);
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            track_ = attached;
            if (attached) {
                observers = track_attached_observers_;
            }
        }
        for (const auto& observer : observers) {
            if (observer) observer(attached);
        }
    }
    void set_source_dimensions(uint32_t width, uint32_t height) {
        // Legacy dimension-only refresh carries no layer declaration.
        set_source_video_info(width, height, {});
    }
    void set_source_video_info(uint32_t width, uint32_t height,
                               std::vector<PublishedVideoLayer> layers) {
        layers = NormalizePublishedVideoLayers(std::move(layers));
        std::lock_guard<std::mutex> lock(state_mutex_);
        source_width_ = width && height ? width : 0;
        source_height_ = width && height ? height : 0;
        published_video_layers_ = std::move(layers);
    }
    bool muted() const {
        const auto value = track();
        return value ? value->muted() : false;
    }

    StreamState stream_state() const {
        std::lock_guard<std::mutex> lock(state_mutex_);
        return stream_state_;
    }
    void set_stream_state(StreamState state) {
        std::lock_guard<std::mutex> lock(state_mutex_);
        stream_state_ = state;
    }

    // The server can temporarily deny a subscription for a participant/track
    // pair. Keep that state on the real publication even before the remote
    // publication-control unification work lands.
    bool subscription_allowed() const {
        std::lock_guard<std::mutex> lock(state_mutex_);
        return subscription_allowed_;
    }
    void set_subscription_allowed(bool allowed) {
        std::lock_guard<std::mutex> lock(state_mutex_);
        subscription_allowed_ = allowed;
    }

    SubscriptionError subscription_error() const {
        std::lock_guard<std::mutex> lock(state_mutex_);
        return subscription_error_;
    }
    void set_subscription_error(SubscriptionError error) {
        std::lock_guard<std::mutex> lock(state_mutex_);
        subscription_error_ = error;
    }

    StateSnapshot SnapshotState() const {
        StateSnapshot snapshot;
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            snapshot.sid = sid_;
            snapshot.name = name_;
            snapshot.track = track_;
            snapshot.stream_state = stream_state_;
            snapshot.subscription_allowed = subscription_allowed_;
            snapshot.subscription_error = subscription_error_;
            snapshot.encryption = encryption_;
            snapshot.source_width = source_width_;
            snapshot.source_height = source_height_;
            snapshot.published_video_layers = published_video_layers_;
        }
        if (snapshot.track) {
            snapshot.kind = snapshot.track->kind();
            snapshot.source = snapshot.track->source();
            snapshot.muted = snapshot.track->muted();
        }
        return snapshot;
    }

    TrackEncryption encryption() const {
        std::lock_guard<std::mutex> lock(state_mutex_);
        return encryption_;
    }
    void set_encryption(TrackEncryption encryption) {
        std::lock_guard<std::mutex> lock(state_mutex_);
        encryption_ = encryption;
    }

private:
    mutable std::mutex state_mutex_;
    std::shared_ptr<Track> track_;
    std::string sid_;
    std::string name_;
    StreamState stream_state_{StreamState::Active};
    bool subscription_allowed_{true};
    SubscriptionError subscription_error_{SubscriptionError::None};
    TrackEncryption encryption_{TrackEncryption::Unknown};
    uint32_t source_width_ = 0;
    uint32_t source_height_ = 0;
    std::vector<PublishedVideoLayer> published_video_layers_;
    std::vector<TrackAttachedObserver> track_attached_observers_;
};

inline const char* ToString(TrackPublication::SubscriptionError error) {
    switch (error) {
    case TrackPublication::SubscriptionError::None:
        return "None";
    case TrackPublication::SubscriptionError::Unknown:
        return "Unknown";
    case TrackPublication::SubscriptionError::CodecUnsupported:
        return "CodecUnsupported";
    case TrackPublication::SubscriptionError::TrackNotFound:
        return "TrackNotFound";
    case TrackPublication::SubscriptionError::EncryptionRequired:
        return "EncryptionRequired";
    }
    return "Unknown";
}

} // namespace livekit
