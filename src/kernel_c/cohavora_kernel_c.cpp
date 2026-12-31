// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "cohavora_kernel_c.h"
#include "kernel_c_internal.h"
#include "video_publish_internal.h"
#include "invite_key_room.h"

#include "src/business_c/business_c_common.h"
#include "src/core/local_meeting_recorder.h"
#include "core/data_stream.h"
#include "core/detail/server_control_listener.h"
#include "core/data_track.h"
#include "core/detail/bounded_idle_worker_pool.h"
#include "core/local_audio_track.h"
#include "core/local_video_track.h"
#include "core/operation.h"
#include "core/publication_catalog.h"
#include "core/remote_media_plan_builder.h"
#include "core/room.h"
#include "core/room_agent_caption_attributes.h"
#include "core/video_demand_policy.h"
#include "core/video_demand_types.h"
#include "core/whiteboard/whiteboard_document.h"
#include "core/whiteboard/whiteboard_protocol.h"
#include "core/whiteboard/whiteboard_session_controller.h"
#include "e2ee/frame_cryptor.h"
#include "e2ee/key_provider.h"
#include "e2ee/meeting_encryption.h"
#include "kernel/kernel_runtime.h"
#include "render/native_video_frame_contract.h"
#include "render/owned_i420_frame.h"
#include "rpc/rpc_types.h"
#include "signal/signal_client.h"
#include "rtc/audio_source.h"
#include "rtc/encoded_video_source.h"
#include "rtc/video_frame.h"
#include "rtc/video_source.h"
#include "rtc/webrtc_manager.h"
#include "signal/token_source.h"
#include "signal/websocket_client.h"
#include "api/video/i420_buffer.h"
#include "api/video/video_frame.h"
#if defined(COHAVORA_ANDROID_NATIVE_H264)
#include "rtc/android/h264_surface_decoder.h"
#endif
#include "telemetry/log_redaction.h"
#include "telemetry/perf_calibration_probe.h"
#include "telemetry/frame_trace_controller.h"
#include "telemetry/stats.h"
#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
#include "src/automation/automation_ws_server.h"
#endif

#include <new>
#include <nlohmann/json.hpp>

#include <asio.hpp>
#include <asio/ssl.hpp>
#include <openssl/bio.h>
#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <functional>
#include <future>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

struct StatsDirectExtras {
    uint64_t generation = 0;
    double rtt_ms = -1.0;
    double jitter_ms = -1.0;
    double video_recv_fps = -1.0;
};

std::mutex g_stats_extras_mutex;
std::map<
    std::weak_ptr<const cohavora::kernel_c_detail::RoomState>,
    StatsDirectExtras,
    std::owner_less<std::weak_ptr<const cohavora::kernel_c_detail::RoomState>>> g_stats_extras;

void PruneExpiredStatsExtrasLocked() {
    for (auto it = g_stats_extras.begin(); it != g_stats_extras.end();) {
        if (it->first.expired()) {
            it = g_stats_extras.erase(it);
        } else {
            ++it;
        }
    }
}

void ResetStatsExtras(const cohavora::kernel_c_detail::RoomState& state) {
    const auto key = state.weak_from_this();
    std::lock_guard lock(g_stats_extras_mutex);
    PruneExpiredStatsExtrasLocked();
    if (!key.expired()) {
        g_stats_extras.erase(key);
    }
}

void SetStatsExtras(
    const cohavora::kernel_c_detail::RoomState& state,
    uint64_t generation,
    double rtt_ms,
    double jitter_ms,
    double video_recv_fps) {
    const auto key = state.weak_from_this();
    if (key.expired()) return;
    StatsDirectExtras extras;
    extras.generation = generation;
    extras.rtt_ms = (std::isfinite(rtt_ms) && rtt_ms >= 0.0) ? rtt_ms : -1.0;
    extras.jitter_ms = (std::isfinite(jitter_ms) && jitter_ms >= 0.0) ? jitter_ms : -1.0;
    extras.video_recv_fps =
        (std::isfinite(video_recv_fps) && video_recv_fps >= 0.0) ? video_recv_fps : -1.0;
    std::lock_guard lock(g_stats_extras_mutex);
    PruneExpiredStatsExtrasLocked();
    g_stats_extras[key] = extras;
}

StatsDirectExtras GetStatsExtras(
    const cohavora::kernel_c_detail::RoomState& state,
    uint64_t generation) {
    const auto key = state.weak_from_this();
    if (key.expired()) return {};
    std::lock_guard lock(g_stats_extras_mutex);
    const auto it = g_stats_extras.find(key);
    if (it == g_stats_extras.end() || it->second.generation != generation) {
        return {};
    }
    return it->second;
}

struct FrameBudgetTelemetry {
    std::atomic<uint64_t> active_frames{0};
    std::atomic<uint64_t> peak_frames{0};
    std::atomic<uint64_t> total_created{0};
    std::atomic<uint64_t> total_released{0};
    std::atomic<uint64_t> active_native_leases{0};
    std::atomic<uint64_t> peak_native_leases{0};
    std::atomic<uint64_t> total_native_leases{0};
    std::atomic<uint64_t> total_sync_retirements{0};
    std::atomic<uint64_t> active_estimated_bytes{0};
    std::atomic<uint64_t> peak_estimated_bytes{0};

    static void UpdatePeak(std::atomic<uint64_t>& peak, uint64_t value) noexcept {
        uint64_t cur = peak.load(std::memory_order_relaxed);
        while (cur < value && !peak.compare_exchange_weak(
                                 cur, value, std::memory_order_relaxed, std::memory_order_relaxed)) {
        }
    }
};

FrameBudgetTelemetry& GetFrameBudgetTelemetry() noexcept {
    static FrameBudgetTelemetry telemetry;
    return telemetry;
}

uint64_t EstimateNativeFrameBytes(uint32_t width, uint32_t height) noexcept {
    return (static_cast<uint64_t>(width) * static_cast<uint64_t>(height) * 3u) / 2u;
}

uint64_t EstimateI420FrameBytes(const livekit::render::OwnedI420Frame& src) noexcept {
    const uint64_t h = static_cast<uint64_t>((std::max)(0, src.height()));
    const uint64_t ch = static_cast<uint64_t>((std::max)(0, src.chroma_height()));
    const uint64_t sy = static_cast<uint64_t>((std::max)(0, src.stride_y()));
    const uint64_t su = static_cast<uint64_t>((std::max)(0, src.stride_u()));
    const uint64_t sv = static_cast<uint64_t>((std::max)(0, src.stride_v()));
    return sy * h + su * ch + sv * ch;
}

} // namespace

struct cohavora_video_frame {
    std::atomic<uint32_t> ref_count{1};
    livekit::render::OwnedI420Frame::Ptr i420;
    livekit::render::RenderFrameMetadata native_render_metadata;
#if defined(COHAVORA_ANDROID_NATIVE_H264)
    std::shared_ptr<livekit::android::NativeImageReader::Frame> android_lease;
#endif
    bool has_native = false;
    lk_native_frame_descriptor native_desc{};
    webrtc::scoped_refptr<webrtc::VideoFrameBuffer> native_buffer;
    std::mutex retirement_mutex;
    livekit::render::NativeSyncRetirementAggregator retirement_syncs;
    bool counted_native_lease_ = false;
    uint64_t tracked_bytes_ = 0;

    cohavora_video_frame() noexcept {
        auto& t = GetFrameBudgetTelemetry();
        t.total_created.fetch_add(1, std::memory_order_relaxed);
        const uint64_t active = t.active_frames.fetch_add(1, std::memory_order_relaxed) + 1;
        FrameBudgetTelemetry::UpdatePeak(t.peak_frames, active);
    }

    void TrackEstimatedBytes(uint64_t bytes) noexcept {
        if (bytes == 0 || tracked_bytes_ != 0) {
            return;
        }
        tracked_bytes_ = bytes;
        auto& t = GetFrameBudgetTelemetry();
        const uint64_t active =
            t.active_estimated_bytes.fetch_add(bytes, std::memory_order_relaxed) + bytes;
        FrameBudgetTelemetry::UpdatePeak(t.peak_estimated_bytes, active);
    }

    void MarkNativeLeaseHeld(uint32_t width, uint32_t height) noexcept {
        if (!counted_native_lease_) {
            counted_native_lease_ = true;
            auto& t = GetFrameBudgetTelemetry();
            t.total_native_leases.fetch_add(1, std::memory_order_relaxed);
            const uint64_t active =
                t.active_native_leases.fetch_add(1, std::memory_order_relaxed) + 1;
            FrameBudgetTelemetry::UpdatePeak(t.peak_native_leases, active);
        }
        TrackEstimatedBytes(EstimateNativeFrameBytes(width, height));
    }

    void RecordI420Bytes() noexcept {
        if (i420) {
            TrackEstimatedBytes(EstimateI420FrameBytes(*i420));
        }
    }

    ~cohavora_video_frame() {
        native_buffer = nullptr;
        if (has_native && native_desc.release_fn) {
            const lk_native_sync_token* sync_ptr = nullptr;
            lk_native_sync_token sync_copy{};
            {
                std::lock_guard lock(retirement_mutex);
                if (const auto* single = retirement_syncs.SingleAggregatedToken()) {
                    sync_copy = *single;
                    sync_ptr = &sync_copy;
                }
            }
            native_desc.release_fn(native_desc.release_owner, sync_ptr);
        }
        auto& t = GetFrameBudgetTelemetry();
        if (tracked_bytes_ > 0) {
            t.active_estimated_bytes.fetch_sub(tracked_bytes_, std::memory_order_relaxed);
        }
        if (counted_native_lease_) {
            t.active_native_leases.fetch_sub(1, std::memory_order_relaxed);
        }
        t.active_frames.fetch_sub(1, std::memory_order_relaxed);
        t.total_released.fetch_add(1, std::memory_order_relaxed);
    }
};

namespace {

namespace wb = livekit::whiteboard;
using namespace cohavora::kernel_c_detail;

constexpr std::size_t kMaxTlsChainDepth = 16;
constexpr std::size_t kMaxTlsDerCertBytes = 64 * 1024;
constexpr std::size_t kMaxPemBundleBytes = 2 * 1024 * 1024;
constexpr std::size_t kMaxRpcResponsePayloadBytes = 64 * 1024;
constexpr std::size_t kMaxConcurrentTextReaders = 64;

using BioPtr = std::unique_ptr<BIO, decltype(&BIO_free)>;
using X509Ptr = std::unique_ptr<X509, decltype(&X509_free)>;
using X509StorePtr = std::unique_ptr<X509_STORE, decltype(&X509_STORE_free)>;

bool IsNullOrEmpty(const char* value) noexcept {
    return value == nullptr || value[0] == '\0';
}

template <typename T>
bool HasValidStructSize(const T* ptr) noexcept {
    return ptr != nullptr && ptr->struct_size == sizeof(T);
}

bool IsDefaultZeroTlsConfig(const cohavora_tls_trust_config& cfg) noexcept {
    return cfg.struct_size == 0 &&
           cfg.mode == COHAVORA_TLS_TRUST_SYSTEM_DEFAULT &&
           cfg.ca_pem == nullptr &&
           cfg.ca_pem_len == 0 &&
           cfg.verify_fn == nullptr &&
           cfg.verify_user_data == nullptr;
}

std::string NormalizeAsciiLower(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (unsigned char ch : input) {
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

cohavora_connection_state MapConnectionState(livekit::ConnectionState state) noexcept {
    switch (state) {
    case livekit::ConnectionState::Disconnected:
        return COHAVORA_CONNECTION_DISCONNECTED;
    case livekit::ConnectionState::Connecting:
        return COHAVORA_CONNECTION_CONNECTING;
    case livekit::ConnectionState::Connected:
        return COHAVORA_CONNECTION_CONNECTED;
    case livekit::ConnectionState::Reconnecting:
        return COHAVORA_CONNECTION_RECONNECTING;
    }
    return COHAVORA_CONNECTION_DISCONNECTED;
}

cohavora_whiteboard_state MapWhiteboardState(wb::CollaborationState state) noexcept {
    switch (state) {
    case wb::CollaborationState::Synchronizing:
        return COHAVORA_WHITEBOARD_SYNCHRONIZING;
    case wb::CollaborationState::Ready:
        return COHAVORA_WHITEBOARD_READY;
    case wb::CollaborationState::ReadOnly:
        return COHAVORA_WHITEBOARD_READ_ONLY;
    case wb::CollaborationState::Frozen:
        return COHAVORA_WHITEBOARD_FROZEN;
    case wb::CollaborationState::Retired:
        return COHAVORA_WHITEBOARD_RETIRED;
    }
    return COHAVORA_WHITEBOARD_RETIRED;
}

std::optional<wb::CommandKind> ParseWhiteboardCommandKind(int32_t kind) noexcept {
    switch (kind) {
    case COHAVORA_WB_CMD_ADD:
        return wb::CommandKind::Add;
    case COHAVORA_WB_CMD_ERASE:
        return wb::CommandKind::Erase;
    case COHAVORA_WB_CMD_UNDO:
        return wb::CommandKind::Undo;
    case COHAVORA_WB_CMD_REDO:
        return wb::CommandKind::Redo;
    case COHAVORA_WB_CMD_CLEAR:
        return wb::CommandKind::Clear;
    case COHAVORA_WB_CMD_ADD_PAGE:
        return wb::CommandKind::AddPage;
    case COHAVORA_WB_CMD_SELECT_PAGE:
        return wb::CommandKind::SelectPage;
    default:
        return std::nullopt;
    }
}

std::optional<wb::ObjectKind> ParseWhiteboardObjectKind(int32_t kind) noexcept {
    switch (kind) {
    case COHAVORA_WB_OBJECT_PEN:
        return wb::ObjectKind::Pen;
    case COHAVORA_WB_OBJECT_HIGHLIGHTER:
        return wb::ObjectKind::Highlighter;
    case COHAVORA_WB_OBJECT_LINE:
        return wb::ObjectKind::Line;
    case COHAVORA_WB_OBJECT_RECTANGLE:
        return wb::ObjectKind::Rectangle;
    case COHAVORA_WB_OBJECT_ELLIPSE:
        return wb::ObjectKind::Ellipse;
    case COHAVORA_WB_OBJECT_ARROW:
        return wb::ObjectKind::Arrow;
    case COHAVORA_WB_OBJECT_TEXT:
        return wb::ObjectKind::Text;
    default:
        return std::nullopt;
    }
}

void CopyAsciiTruncated(char* dst, size_t cap, std::string_view src) noexcept {
    if (!dst || cap == 0) return;
    const size_t n = std::min(cap - 1, src.size());
    if (n > 0) std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

std::string ExtractCodecShortName(const std::vector<livekit::CodecStats>& codecs, std::string_view codec_id) {
    if (codec_id.empty()) return {};
    for (const auto& codec : codecs) {
        if (codec.id == codec_id && codec.mime_type_available && !codec.mime_type.empty()) {
            const auto slash = codec.mime_type.find('/');
            return (slash != std::string::npos && slash + 1 < codec.mime_type.size())
                ? codec.mime_type.substr(slash + 1)
                : codec.mime_type;
        }
    }
    return {};
}

int32_t MapParticipantKind(livekit::ParticipantKind kind) noexcept {
    switch (kind) {
    case livekit::ParticipantKind::Standard:
        return COHAVORA_PARTICIPANT_KIND_STANDARD;
    case livekit::ParticipantKind::Ingress:
        return COHAVORA_PARTICIPANT_KIND_INGRESS;
    case livekit::ParticipantKind::Egress:
        return COHAVORA_PARTICIPANT_KIND_EGRESS;
    case livekit::ParticipantKind::Sip:
        return COHAVORA_PARTICIPANT_KIND_SIP;
    case livekit::ParticipantKind::Agent:
        return COHAVORA_PARTICIPANT_KIND_AGENT;
    case livekit::ParticipantKind::Connector:
        return COHAVORA_PARTICIPANT_KIND_CONNECTOR;
    case livekit::ParticipantKind::Bridge:
        return COHAVORA_PARTICIPANT_KIND_BRIDGE;
    case livekit::ParticipantKind::Unknown:
        return COHAVORA_PARTICIPANT_KIND_UNKNOWN;
    }
    return COHAVORA_PARTICIPANT_KIND_UNKNOWN;
}

int32_t MapTrackKind(livekit::TrackKind kind) noexcept {
    switch (kind) {
    case livekit::TrackKind::Audio:
        return COHAVORA_TRACK_KIND_AUDIO;
    case livekit::TrackKind::Video:
        return COHAVORA_TRACK_KIND_VIDEO;
    case livekit::TrackKind::Unknown:
        return COHAVORA_TRACK_KIND_UNKNOWN;
    }
    return COHAVORA_TRACK_KIND_UNKNOWN;
}

int32_t MapTrackSource(livekit::TrackSource source) noexcept {
    switch (source) {
    case livekit::TrackSource::Camera:
        return COHAVORA_TRACK_SOURCE_CAMERA;
    case livekit::TrackSource::Microphone:
        return COHAVORA_TRACK_SOURCE_MICROPHONE;
    case livekit::TrackSource::ScreenShareVideo:
        return COHAVORA_TRACK_SOURCE_SCREEN_SHARE_VIDEO;
    case livekit::TrackSource::ScreenShareAudio:
        return COHAVORA_TRACK_SOURCE_SCREEN_SHARE_AUDIO;
    case livekit::TrackSource::Unknown:
        return COHAVORA_TRACK_SOURCE_UNKNOWN;
    }
    return COHAVORA_TRACK_SOURCE_UNKNOWN;
}

std::optional<livekit::TrackSource> ParseTrackSource(int32_t value) noexcept {
    switch (value) {
    case COHAVORA_TRACK_SOURCE_UNKNOWN:
        return livekit::TrackSource::Unknown;
    case COHAVORA_TRACK_SOURCE_CAMERA:
        return livekit::TrackSource::Camera;
    case COHAVORA_TRACK_SOURCE_MICROPHONE:
        return livekit::TrackSource::Microphone;
    case COHAVORA_TRACK_SOURCE_SCREEN_SHARE_VIDEO:
        return livekit::TrackSource::ScreenShareVideo;
    case COHAVORA_TRACK_SOURCE_SCREEN_SHARE_AUDIO:
        return livekit::TrackSource::ScreenShareAudio;
    default:
        return std::nullopt;
    }
}

std::optional<livekit::VideoLayoutMode> ParseVideoLayoutMode(int32_t value) noexcept {
    switch (value) {
    case COHAVORA_VIDEO_LAYOUT_AUTO:
        return livekit::VideoLayoutMode::Auto;
    case COHAVORA_VIDEO_LAYOUT_GRID:
        return livekit::VideoLayoutMode::Grid;
    case COHAVORA_VIDEO_LAYOUT_SPEAKER:
        return livekit::VideoLayoutMode::Speaker;
    case COHAVORA_VIDEO_LAYOUT_PIP:
        return livekit::VideoLayoutMode::PictureInPicture;
    default:
        return std::nullopt;
    }
}

int32_t MapVideoLayoutMode(livekit::VideoLayoutMode mode) noexcept {
    switch (mode) {
    case livekit::VideoLayoutMode::Auto:
        return COHAVORA_VIDEO_LAYOUT_AUTO;
    case livekit::VideoLayoutMode::Grid:
        return COHAVORA_VIDEO_LAYOUT_GRID;
    case livekit::VideoLayoutMode::Speaker:
        return COHAVORA_VIDEO_LAYOUT_SPEAKER;
    case livekit::VideoLayoutMode::PictureInPicture:
        return COHAVORA_VIDEO_LAYOUT_PIP;
    }
    return COHAVORA_VIDEO_LAYOUT_AUTO;
}

std::optional<livekit::SpeakerLayout> ParseSpeakerLayout(int32_t value) noexcept {
    switch (value) {
    case COHAVORA_SPEAKER_LAYOUT_RIGHT:
        return livekit::SpeakerLayout::Right;
    case COHAVORA_SPEAKER_LAYOUT_TOP:
        return livekit::SpeakerLayout::Top;
    case COHAVORA_SPEAKER_LAYOUT_TOP_LEFT:
        return livekit::SpeakerLayout::TopLeft;
    case COHAVORA_SPEAKER_LAYOUT_BOTTOM_LEFT:
        return livekit::SpeakerLayout::BottomLeft;
    case COHAVORA_SPEAKER_LAYOUT_FLOATING:
        return livekit::SpeakerLayout::Floating;
    default:
        return std::nullopt;
    }
}

std::optional<livekit::StageContent> ParseStageContent(int32_t value) noexcept {
    switch (value) {
    case COHAVORA_STAGE_CONTENT_VIDEO:
        return livekit::StageContent::Video;
    case COHAVORA_STAGE_CONTENT_WHITEBOARD:
        return livekit::StageContent::Whiteboard;
    default:
        return std::nullopt;
    }
}

std::optional<std::optional<livekit::LocalVideoTarget>> ParseLocalVideoTarget(int32_t value) noexcept {
    switch (value) {
    case COHAVORA_LOCAL_VIDEO_NONE:
        return std::optional<livekit::LocalVideoTarget>{};
    case COHAVORA_LOCAL_VIDEO_CAMERA:
        return std::optional<livekit::LocalVideoTarget>{livekit::LocalVideoTarget::Camera};
    case COHAVORA_LOCAL_VIDEO_SCREEN_SHARE:
        return std::optional<livekit::LocalVideoTarget>{livekit::LocalVideoTarget::ScreenShare};
    default:
        return std::nullopt;
    }
}

int32_t MapSeatRole(livekit::VideoSeatRole role) noexcept {
    switch (role) {
    case livekit::VideoSeatRole::Grid:
        return COHAVORA_VIDEO_SEAT_GRID;
    case livekit::VideoSeatRole::Main:
        return COHAVORA_VIDEO_SEAT_MAIN;
    case livekit::VideoSeatRole::Sidebar:
        return COHAVORA_VIDEO_SEAT_SIDEBAR;
    case livekit::VideoSeatRole::PictureInPicture:
        return COHAVORA_VIDEO_SEAT_PIP;
    }
    return COHAVORA_VIDEO_SEAT_GRID;
}

int32_t MapQualityTier(livekit::VideoQualityTier quality) noexcept {
    switch (quality) {
    case livekit::VideoQualityTier::None:
        return COHAVORA_VIDEO_QUALITY_NONE;
    case livekit::VideoQualityTier::P180:
        return COHAVORA_VIDEO_QUALITY_P180;
    case livekit::VideoQualityTier::P360:
        return COHAVORA_VIDEO_QUALITY_P360;
    case livekit::VideoQualityTier::P720:
        return COHAVORA_VIDEO_QUALITY_P720;
    case livekit::VideoQualityTier::P1080:
        return COHAVORA_VIDEO_QUALITY_P1080;
    case livekit::VideoQualityTier::P1440:
        return COHAVORA_VIDEO_QUALITY_P1440;
    case livekit::VideoQualityTier::P2160:
        return COHAVORA_VIDEO_QUALITY_P2160;
    }
    return COHAVORA_VIDEO_QUALITY_NONE;
}

int32_t MapControlRejectionReason(livekit::ControlRejectionReason reason) noexcept {
    switch (reason) {
    case livekit::ControlRejectionReason::None:
        return COHAVORA_CONTROL_REJECTION_NONE;
    case livekit::ControlRejectionReason::StaleSession:
        return COHAVORA_CONTROL_REJECTION_STALE_SESSION;
    case livekit::ControlRejectionReason::StaleRoomGeneration:
        return COHAVORA_CONTROL_REJECTION_STALE_ROOM_GENERATION;
    case livekit::ControlRejectionReason::StaleCatalog:
        return COHAVORA_CONTROL_REJECTION_STALE_CATALOG;
    case livekit::ControlRejectionReason::StalePolicy:
        return COHAVORA_CONTROL_REJECTION_STALE_POLICY;
    case livekit::ControlRejectionReason::MissingPublication:
        return COHAVORA_CONTROL_REJECTION_MISSING_PUBLICATION;
    case livekit::ControlRejectionReason::PermissionDenied:
        return COHAVORA_CONTROL_REJECTION_PERMISSION_DENIED;
    case livekit::ControlRejectionReason::Retired:
        return COHAVORA_CONTROL_REJECTION_RETIRED;
    case livekit::ControlRejectionReason::InvalidDemand:
        return COHAVORA_CONTROL_REJECTION_INVALID_DEMAND;
    case livekit::ControlRejectionReason::StaleRecovery:
        return COHAVORA_CONTROL_REJECTION_STALE_RECOVERY;
    }
    return COHAVORA_CONTROL_REJECTION_INVALID_DEMAND;
}

struct OwnedTrackTarget {
    std::string participant_identity;
    std::string publication_sid;
    livekit::TrackSource preferred_source = livekit::TrackSource::Unknown;
};

struct OwnedDetachedShareViewport {
    bool active = false;
    bool visible = false;
    bool minimized = false;
    int width = 0;
    int height = 0;
    double device_pixel_ratio = 1.0;
    OwnedTrackTarget track;
};

struct OwnedViewportIntent {
    uint64_t view_revision = 0;
    livekit::VideoLayoutMode mode = livekit::VideoLayoutMode::Auto;
    livekit::SpeakerLayout speaker_layout = livekit::SpeakerLayout::Right;
    livekit::StageContent stage_content = livekit::StageContent::Video;
    uint32_t page = 0;
    uint32_t page_size = 9;
    int stage_width = 0;
    int stage_height = 0;
    double device_pixel_ratio = 1.0;
    bool remote_video_enabled = true;
    bool window_visible = true;
    bool minimized = false;
    bool speaking_only = false;
    bool local_participant_present = false;
    bool local_screen_share_present = false;
    std::optional<livekit::LocalVideoTarget> pinned_local;
    OwnedTrackTarget pinned;
    OwnedTrackTarget selected_share;
    OwnedDetachedShareViewport detached_share;
};

std::optional<OwnedTrackTarget> CopyTrackTarget(const cohavora_track_target& src) {
    auto parsed_src = ParseTrackSource(src.preferred_source);
    if (!parsed_src) return std::nullopt;
    OwnedTrackTarget out;
    if (src.participant_identity) out.participant_identity = src.participant_identity;
    if (src.publication_sid) out.publication_sid = src.publication_sid;
    out.preferred_source = *parsed_src;
    return out;
}

std::optional<OwnedViewportIntent> ValidateAndCopyViewportIntent(
    const cohavora_viewport_intent* src) {
    if (!HasValidStructSize(src) || src->stage_width < 0 || src->stage_height < 0) {
        return std::nullopt;
    }
    const auto mode = ParseVideoLayoutMode(src->layout_mode);
    const auto speaker = ParseSpeakerLayout(src->speaker_layout);
    const auto stage = ParseStageContent(src->stage_content);
    const auto local_target = ParseLocalVideoTarget(src->pinned_local_target);
    const auto pinned = CopyTrackTarget(src->pinned);
    const auto share = CopyTrackTarget(src->selected_share);
    const auto detached = CopyTrackTarget(src->detached_share.track);
    if (!mode || !speaker || !stage || !local_target ||
        !pinned || !share || !detached ||
        src->detached_share.width < 0 || src->detached_share.height < 0) {
        return std::nullopt;
    }
    OwnedViewportIntent out;
    out.view_revision = src->view_revision;
    out.mode = *mode;
    out.speaker_layout = *speaker;
    out.stage_content = *stage;
    out.page = src->page;
    out.page_size = src->page_size;
    out.stage_width = src->stage_width;
    out.stage_height = src->stage_height;
    out.device_pixel_ratio = (std::isfinite(src->device_pixel_ratio) && src->device_pixel_ratio > 0.0)
        ? src->device_pixel_ratio : 1.0;
    out.remote_video_enabled = (src->remote_video_enabled != 0);
    out.window_visible = (src->window_visible != 0);
    out.minimized = (src->minimized != 0);
    out.speaking_only = (src->speaking_only != 0);
    out.local_participant_present = (src->local_participant_present != 0);
    out.local_screen_share_present = (src->local_screen_share_present != 0);
    out.pinned_local = *local_target;
    out.pinned = *pinned;
    out.selected_share = *share;
    out.detached_share.active = (src->detached_share.active != 0);
    out.detached_share.visible = (src->detached_share.visible != 0);
    out.detached_share.minimized = (src->detached_share.minimized != 0);
    out.detached_share.width = src->detached_share.width;
    out.detached_share.height = src->detached_share.height;
    out.detached_share.device_pixel_ratio =
        (std::isfinite(src->detached_share.device_pixel_ratio) &&
         src->detached_share.device_pixel_ratio > 0.0)
            ? src->detached_share.device_pixel_ratio : 1.0;
    out.detached_share.track = *detached;
    return out;
}

std::optional<livekit::TrackKey> ResolveOwnedTrackTarget(
    const livekit::PublicationCatalogSnapshot& catalog,
    const OwnedTrackTarget& target,
    bool allow_placeholder_for_pin) {
    if (catalog.native_room_generation == 0 || target.participant_identity.empty()) {
        return std::nullopt;
    }
    const livekit::PublicationCatalogParticipant* matched_participant = nullptr;
    for (const auto& participant : catalog.participants) {
        if (participant.is_agent) continue;
        if (participant.key.native_room_generation == catalog.native_room_generation &&
            participant.key.identity == target.participant_identity) {
            matched_participant = &participant;
            break;
        }
    }
    if (!matched_participant) return std::nullopt;
    if (!target.publication_sid.empty()) {
        for (const auto& pub : matched_participant->publications) {
            if (pub.key.publication_sid == target.publication_sid) {
                return pub.key;
            }
        }
        return std::nullopt;
    }
    if (target.preferred_source != livekit::TrackSource::Unknown) {
        for (const auto& pub : matched_participant->publications) {
            if (pub.kind == livekit::TrackKind::Video &&
                pub.source == target.preferred_source) {
                return pub.key;
            }
        }
    }
    for (const auto& pub : matched_participant->publications) {
        if (pub.kind == livekit::TrackKind::Video &&
            pub.source == livekit::TrackSource::Camera) {
            return pub.key;
        }
    }
    for (const auto& pub : matched_participant->publications) {
        if (pub.kind == livekit::TrackKind::Video) {
            return pub.key;
        }
    }
    if (allow_placeholder_for_pin) {
        return livekit::TrackKey{matched_participant->key, 0, {}};
    }
    return std::nullopt;
}

livekit::ViewportIntent MaterializeViewportIntent(
    uint64_t coordinator_session,
    const livekit::PublicationCatalogSnapshot& catalog,
    const OwnedViewportIntent& owned) {
    livekit::ViewportIntent intent;
    intent.coordinator_session = coordinator_session;
    intent.view_revision = owned.view_revision;
    intent.catalog_revision = catalog.catalog_revision;
    intent.mode = owned.mode;
    intent.speaker_layout = owned.speaker_layout;
    intent.stage_content = owned.stage_content;
    intent.page = owned.page;
    intent.page_size = owned.page_size;
    intent.stage_rect = livekit::LogicalViewport{0, 0, owned.stage_width, owned.stage_height};
    intent.device_pixel_ratio = owned.device_pixel_ratio;
    intent.remote_video_enabled = owned.remote_video_enabled;
    intent.window_visible = owned.window_visible;
    intent.minimized = owned.minimized;
    intent.speaking_only = owned.speaking_only;
    intent.local_participant_present = owned.local_participant_present;
    intent.local_screen_share_present = owned.local_screen_share_present;
    intent.pinned_local = owned.pinned_local;
    intent.pinned = ResolveOwnedTrackTarget(catalog, owned.pinned, true);
    intent.selected_share = ResolveOwnedTrackTarget(catalog, owned.selected_share, false);
    if (owned.detached_share.active) {
        livekit::DetachedShareViewport detached;
        detached.surface_id = 1;
        detached.local = false;
        detached.visible = owned.detached_share.visible;
        detached.minimized = owned.detached_share.minimized;
        detached.rect = livekit::LogicalViewport{
            0, 0, owned.detached_share.width, owned.detached_share.height};
        detached.device_pixel_ratio = owned.detached_share.device_pixel_ratio;
        OwnedTrackTarget share_target = owned.detached_share.track;
        if (share_target.preferred_source == livekit::TrackSource::Unknown) {
            share_target.preferred_source = livekit::TrackSource::ScreenShareVideo;
        }
        detached.track = ResolveOwnedTrackTarget(catalog, share_target, false);
        intent.detached_share = std::move(detached);
    }
    return intent;
}

std::optional<livekit::EncryptionType> ParseEncryptionType(int32_t value) noexcept {
    switch (value) {
    case COHAVORA_E2EE_ENCRYPTION_NONE:
        return livekit::EncryptionType::NONE;
    case COHAVORA_E2EE_ENCRYPTION_GCM:
        return livekit::EncryptionType::GCM;
    case COHAVORA_E2EE_ENCRYPTION_CUSTOM:
        return livekit::EncryptionType::CUSTOM;
    default:
        return std::nullopt;
    }
}

int32_t MapEncryptionType(livekit::EncryptionType type) noexcept {
    switch (type) {
    case livekit::EncryptionType::NONE:
        return COHAVORA_E2EE_ENCRYPTION_NONE;
    case livekit::EncryptionType::GCM:
        return COHAVORA_E2EE_ENCRYPTION_GCM;
    case livekit::EncryptionType::CUSTOM:
        return COHAVORA_E2EE_ENCRYPTION_CUSTOM;
    }
    return COHAVORA_E2EE_ENCRYPTION_NONE;
}

int32_t MapEncryptionState(livekit::EncryptionState state) noexcept {
    switch (state) {
    case livekit::EncryptionState::NEW:
        return COHAVORA_E2EE_STATE_NEW;
    case livekit::EncryptionState::OK:
        return COHAVORA_E2EE_STATE_OK;
    case livekit::EncryptionState::ENCRYPTION_FAILED:
        return COHAVORA_E2EE_STATE_ENCRYPTION_FAILED;
    case livekit::EncryptionState::DECRYPTION_FAILED:
        return COHAVORA_E2EE_STATE_DECRYPTION_FAILED;
    case livekit::EncryptionState::MISSING_KEY:
        return COHAVORA_E2EE_STATE_MISSING_KEY;
    case livekit::EncryptionState::INTERNAL_ERROR:
        return COHAVORA_E2EE_STATE_INTERNAL_ERROR;
    case livekit::EncryptionState::KEY_RATCHETED:
        return COHAVORA_E2EE_STATE_KEY_RATCHETED;
    }
    return COHAVORA_E2EE_STATE_INTERNAL_ERROR;
}

std::pair<cohavora_status, std::string> MapOperationError(
    const livekit::OperationError& err,
    cohavora_status default_status = COHAVORA_STATUS_CONNECT_FAILED) {
    const std::string stage = livekit::secure_log::SanitizeForOutput(err.stage());
    switch (err.code()) {
    case livekit::OperationErrorCode::Cancelled:
    case livekit::OperationErrorCode::SessionClosed:
        return {COHAVORA_STATUS_CANCELLED, stage.empty() ? "cancelled" : "cancelled:" + stage};
    case livekit::OperationErrorCode::InvalidState:
    case livekit::OperationErrorCode::SessionInvalid:
        return {COHAVORA_STATUS_INVALID_STATE, stage.empty() ? "invalid_state" : "invalid_state:" + stage};
    case livekit::OperationErrorCode::EncryptionFailed:
        if (livekit::IsE2eeMediaBackendAvailable()) {
            return {COHAVORA_STATUS_E2EE_FAILED, stage.empty() ? "e2ee_failed" : "e2ee_failed:" + stage};
        }
        return {COHAVORA_STATUS_E2EE_UNAVAILABLE, stage.empty() ? "e2ee_unavailable" : "e2ee_unavailable:" + stage};
    case livekit::OperationErrorCode::EncryptionCodecUnsupported:
        return {COHAVORA_STATUS_UNSUPPORTED, stage.empty() ? "e2ee_codec_unsupported" : "e2ee_codec_unsupported:" + stage};
    case livekit::OperationErrorCode::EncryptionKeyUnavailable:
        return {COHAVORA_STATUS_E2EE_FAILED, stage.empty() ? "e2ee_key_unavailable" : "e2ee_key_unavailable:" + stage};
    case livekit::OperationErrorCode::JoinTimeout:
    case livekit::OperationErrorCode::PeerConnectionTimeout:
    case livekit::OperationErrorCode::TrackPublishTimeout:
    case livekit::OperationErrorCode::TrackUnpublishTimeout:
        return {COHAVORA_STATUS_TIMEOUT, stage.empty() ? "timed_out" : "timed_out:" + stage};
    default:
        return {default_status, stage.empty() ? "operation_failed" : "operation_failed:" + stage};
    }
}

std::pair<cohavora_status, std::string> MapConnectException(const std::exception_ptr& ep) {
    try {
        if (ep) {
            std::rethrow_exception(ep);
        }
    } catch (const livekit::OperationError& err) {
        return MapOperationError(err, COHAVORA_STATUS_CONNECT_FAILED);
    } catch (const std::system_error& err) {
        if (err.code() == asio::error::operation_aborted) {
            return {COHAVORA_STATUS_CANCELLED, "operation_aborted"};
        }
        return {COHAVORA_STATUS_CONNECT_FAILED,
                livekit::secure_log::ErrorCodeSummary(
                    "connect", err.code().value(), err.code().category().name())};
    } catch (...) {
        return {COHAVORA_STATUS_CONNECT_FAILED,
                livekit::secure_log::ExceptionSummary("room_connect")};
    }
    return {COHAVORA_STATUS_INTERNAL_ERROR, "internal_error"};
}

cohavora_status MapPublishDataTrackError(livekit::PublishDataTrackErrorCode code) noexcept {
    switch (code) {
    case livekit::PublishDataTrackErrorCode::Timeout:
        return COHAVORA_STATUS_TIMEOUT;
    case livekit::PublishDataTrackErrorCode::Disconnected:
        return COHAVORA_STATUS_DISCONNECTED;
    case livekit::PublishDataTrackErrorCode::InvalidName:
    case livekit::PublishDataTrackErrorCode::InvalidHandle:
    case livekit::PublishDataTrackErrorCode::DuplicateName:
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    case livekit::PublishDataTrackErrorCode::NotAllowed:
        return COHAVORA_STATUS_INVALID_STATE;
    case livekit::PublishDataTrackErrorCode::LimitReached:
        return COHAVORA_STATUS_QUEUE_FULL;
    default:
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status MapSubscribeDataTrackError(livekit::SubscribeDataTrackErrorCode code) noexcept {
    switch (code) {
    case livekit::SubscribeDataTrackErrorCode::Timeout:
        return COHAVORA_STATUS_TIMEOUT;
    case livekit::SubscribeDataTrackErrorCode::Disconnected:
        return COHAVORA_STATUS_DISCONNECTED;
    case livekit::SubscribeDataTrackErrorCode::Unpublished:
        return COHAVORA_STATUS_NOT_FOUND;
    case livekit::SubscribeDataTrackErrorCode::InvalidHandle:
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    default:
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status MapTryPushError(livekit::LocalDataTrackTryPushErrorCode code) noexcept {
    switch (code) {
    case livekit::LocalDataTrackTryPushErrorCode::QueueFull:
        return COHAVORA_STATUS_QUEUE_FULL;
    case livekit::LocalDataTrackTryPushErrorCode::EncryptionFailed:
        return COHAVORA_STATUS_E2EE_FAILED;
    case livekit::LocalDataTrackTryPushErrorCode::TrackUnpublished:
        return COHAVORA_STATUS_INVALID_STATE;
    case livekit::LocalDataTrackTryPushErrorCode::InvalidHandle:
    case livekit::LocalDataTrackTryPushErrorCode::PayloadTooLarge:
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    default:
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

// Parse all X.509 certificates from a PEM buffer. Returns an empty vector if
// any invalid bytes are present or no certificate was parsed.
std::vector<X509Ptr> ParsePemCertificates(std::string_view pem) {
    std::vector<X509Ptr> certs;
    if (pem.empty() || pem.size() > kMaxPemBundleBytes) {
        return certs;
    }

    BioPtr bio(BIO_new_mem_buf(pem.data(), static_cast<int>(pem.size())), BIO_free);
    if (!bio) {
        return certs;
    }

    ERR_clear_error();
    while (true) {
        X509Ptr cert(PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr), X509_free);
        if (!cert) {
            const unsigned long err = ERR_peek_last_error();
            if (ERR_GET_REASON(err) == PEM_R_NO_START_LINE && !certs.empty()) {
                ERR_clear_error();
                break;
            }
            ERR_clear_error();
            certs.clear();
            return certs;
        }
        certs.push_back(std::move(cert));
    }
    ERR_clear_error();
    return certs;
}

bool ValidateCertValidityWindow(const X509* cert) noexcept {
    if (!cert) return false;
    const ASN1_TIME* not_before = X509_get0_notBefore(cert);
    const ASN1_TIME* not_after = X509_get0_notAfter(cert);
    if (!not_before || !not_after) return false;
    return X509_cmp_current_time(not_before) < 0 && X509_cmp_current_time(not_after) > 0;
}

bool ValidateLeafHostnameOrIp(X509* leaf, const char* host) noexcept {
    if (!leaf || IsNullOrEmpty(host)) return false;
    std::error_code ip_ec;
    (void)asio::ip::make_address(host, ip_ec);
    if (!ip_ec) {
        return X509_check_ip_asc(leaf, host, 0) == 1;
    }
    return X509_check_host(leaf, host, std::strlen(host), 0, nullptr) == 1;
}

bool SerializeDerCert(X509* cert, std::vector<uint8_t>& out_der) {
    if (!cert) return false;
    const int len = i2d_X509(cert, nullptr);
    if (len <= 0 || static_cast<std::size_t>(len) > kMaxTlsDerCertBytes) {
        return false;
    }
    out_der.resize(static_cast<std::size_t>(len));
    unsigned char* dst = out_der.data();
    return i2d_X509(cert, &dst) == len;
}

struct InFlightGuard {
    TlsCallbackState* state;
    ~InFlightGuard() {
        std::lock_guard lock(state->mutex);
        if (state->in_flight > 0) {
            --state->in_flight;
        }
        state->cv.notify_all();
    }
};

void FreeTlsCallbackStateExData(
    void* /*parent*/, void* ptr, CRYPTO_EX_DATA* /*ad*/,
    int /*idx*/, long /*argl*/, void* /*argp*/) {
    delete static_cast<std::shared_ptr<TlsCallbackState>*>(ptr);
}

int TlsCallbackStateExIndex() {
    static const int idx = SSL_CTX_get_ex_new_index(
        0, nullptr, nullptr, nullptr, &FreeTlsCallbackStateExData);
    return idx;
}

int HostTlsCertVerifyCallback(X509_STORE_CTX* store_ctx, void* arg) {
    auto* raw_state = static_cast<TlsCallbackState*>(arg);
    if (!store_ctx || !raw_state) {
        return 0;
    }

    cohavora_tls_verify_fn verify_fn = nullptr;
    void* user_data = nullptr;
    {
        std::lock_guard lock(raw_state->mutex);
        if (!raw_state->active || !raw_state->verify_fn) {
            X509_STORE_CTX_set_error(store_ctx, X509_V_ERR_APPLICATION_VERIFICATION);
            return 0;
        }
        ++raw_state->in_flight;
        verify_fn = raw_state->verify_fn;
        user_data = raw_state->user_data;
    }
    InFlightGuard guard{raw_state};

    SSL* ssl = static_cast<SSL*>(
        X509_STORE_CTX_get_ex_data(store_ctx, SSL_get_ex_data_X509_STORE_CTX_idx()));
    const char* host = ssl ? SSL_get_servername(ssl, TLSEXT_NAMETYPE_host_name) : nullptr;
    X509* leaf = X509_STORE_CTX_get0_cert(store_ctx);
    if (!leaf || IsNullOrEmpty(host)) {
        X509_STORE_CTX_set_error(store_ctx, X509_V_ERR_HOSTNAME_MISMATCH);
        return 0;
    }
    if (!ValidateCertValidityWindow(leaf)) {
        X509_STORE_CTX_set_error(store_ctx, X509_V_ERR_CERT_HAS_EXPIRED);
        return 0;
    }
    if (!ValidateLeafHostnameOrIp(leaf, host)) {
        X509_STORE_CTX_set_error(store_ctx, X509_V_ERR_HOSTNAME_MISMATCH);
        return 0;
    }

    std::vector<std::vector<uint8_t>> chain_ders;
    chain_ders.reserve(4);
    std::vector<uint8_t> leaf_der;
    if (!SerializeDerCert(leaf, leaf_der)) {
        X509_STORE_CTX_set_error(store_ctx, X509_V_ERR_APPLICATION_VERIFICATION);
        return 0;
    }
    chain_ders.push_back(std::move(leaf_der));

    STACK_OF(X509)* untrusted = X509_STORE_CTX_get0_untrusted(store_ctx);
    if (untrusted) {
        const int count = sk_X509_num(untrusted);
        for (int i = 0; i < count && chain_ders.size() < kMaxTlsChainDepth; ++i) {
            X509* cert = sk_X509_value(untrusted, i);
            if (!cert) continue;
            std::vector<uint8_t> der;
            if (!SerializeDerCert(cert, der)) {
                X509_STORE_CTX_set_error(store_ctx, X509_V_ERR_APPLICATION_VERIFICATION);
                return 0;
            }
            if (der == chain_ders.front()) {
                continue;
            }
            if (!ValidateCertValidityWindow(cert)) {
                X509_STORE_CTX_set_error(store_ctx, X509_V_ERR_CERT_HAS_EXPIRED);
                return 0;
            }
            chain_ders.push_back(std::move(der));
        }
    }

    std::vector<const uint8_t*> ptrs;
    std::vector<size_t> lens;
    ptrs.reserve(chain_ders.size());
    lens.reserve(chain_ders.size());
    for (const auto& item : chain_ders) {
        ptrs.push_back(item.data());
        lens.push_back(item.size());
    }

    int32_t trusted = 0;
    try {
        trusted = verify_fn(host, ptrs.data(), lens.data(), chain_ders.size(), user_data);
    } catch (...) {
        trusted = 0;
    }
    if (trusted != 1) {
        X509_STORE_CTX_set_error(store_ctx, X509_V_ERR_APPLICATION_VERIFICATION);
        return 0;
    }

    X509_STORE_CTX_set_error(store_ctx, X509_V_OK);
    return 1;
}

struct RemoteMediaPlanStatusSummary {
    uint64_t native_room_generation = 0;
    uint64_t catalog_revision = 0;
    uint64_t policy_revision = 0;
    uint64_t view_revision = 0;
    uint32_t page = 0;
    uint32_t page_count = 1;
    int32_t effective_mode = COHAVORA_VIDEO_LAYOUT_AUTO;
    uint8_t accepted = 0;
    uint8_t pending_reconnect = 0;
    uint8_t pending_send = 0;
    int32_t rejection_reason = COHAVORA_CONTROL_REJECTION_NONE;
    size_t selected_video_count = 0;
    size_t selected_audio_count = 0;
};

livekit::RpcHandler MakeRpcBridgeHandlerV2(
    std::weak_ptr<RoomState> weak_state,
    std::string method_name,
    cohavora_rpc_handler_v2_fn handler,
    void* user_data) {
    return [weak_state, method_name = std::move(method_name), handler, user_data](
               const livekit::RpcInvocationData& inv) -> asio::awaitable<std::string> {
        auto owner = weak_state.lock();
        if (!owner) {
            throw livekit::RpcError(livekit::RpcErrorCode::NETWORK_ERROR, "Room destroyed");
        }
        auto ticket = owner->gate->TryEnter();
        if (!ticket) {
            throw livekit::RpcError(livekit::RpcErrorCode::NETWORK_ERROR, "Room retired");
        }

        cohavora_rpc_invocation c_inv{};
        c_inv.struct_size = sizeof(c_inv);
        c_inv.request_id = inv.request_id.c_str();
        c_inv.caller_identity = inv.caller_identity.c_str();
        c_inv.method = method_name.c_str();
        c_inv.payload = inv.payload.data();
        c_inv.payload_len = inv.payload.size();
        const double clamped_ms = std::max(0.0, inv.response_timeout_sec * 1000.0);
        c_inv.response_timeout_ms = clamped_ms > static_cast<double>(UINT32_MAX)
            ? UINT32_MAX
            : static_cast<uint32_t>(clamped_ms);

        std::string payload_buf(kMaxRpcResponsePayloadBytes, '\0');
        std::string error_buf(512, '\0');
        std::string error_data_buf(livekit::RpcPacket::kMaxPayloadBytes, '\0');
        cohavora_rpc_handler_result_v2 c_res{};
        c_res.struct_size = sizeof(c_res);
        c_res.rpc_error_code = 0;
        c_res.out_payload_buf = payload_buf.data();
        c_res.out_payload_cap = payload_buf.size();
        c_res.out_payload_len = 0;
        c_res.out_error_buf = error_buf.data();
        c_res.out_error_cap = error_buf.size();
        c_res.out_error_data_buf = error_data_buf.data();
        c_res.out_error_data_cap = error_data_buf.size();
        c_res.out_error_data_len = 0;

        const cohavora_status status = handler(&c_inv, &c_res, user_data);
        if (status == COHAVORA_STATUS_OK && c_res.rpc_error_code == 0) {
            if (c_res.out_payload_len > payload_buf.size()) {
                throw livekit::RpcError(
                    livekit::RpcErrorCode::RESPONSE_PAYLOAD_TOO_LARGE,
                    "RPC handler output length exceeded capacity");
            }
            payload_buf.resize(c_res.out_payload_len);
            co_return payload_buf;
        }

        error_buf.resize(::strnlen(error_buf.data(), error_buf.size()));
        const std::string safe_err = error_buf.empty()
            ? std::string("RPC handler rejected call")
            : livekit::secure_log::SanitizeForOutput(error_buf);
        const size_t clamped_err_data_len =
            std::min(c_res.out_error_data_len, error_data_buf.size());
        std::string error_data = error_data_buf.substr(0, clamped_err_data_len);
        const auto code = c_res.rpc_error_code != 0
            ? static_cast<livekit::RpcErrorCode>(c_res.rpc_error_code)
            : livekit::RpcErrorCode::APPLICATION_ERROR;
        throw livekit::RpcError(code, safe_err, std::move(error_data));
    };
}

void BindPendingRpcsToLocalParticipant(
    RoomState& state,
    const std::shared_ptr<livekit::LocalParticipant>& local) {
    if (!local) return;
    std::vector<std::pair<std::string, RegisteredRpcBinding>> copy;
    {
        std::lock_guard lock(state.rpc_mutex);
        copy.reserve(state.registered_rpcs.size());
        for (const auto& [method, binding] : state.registered_rpcs) {
            copy.emplace_back(method, binding);
        }
    }
    std::weak_ptr<RoomState> weak_state = state.weak_from_this();
    for (const auto& [method, binding] : copy) {
        if (binding.handler_v2) {
            local->registerRpcMethod(
                method,
                MakeRpcBridgeHandlerV2(weak_state, method, binding.handler_v2, binding.user_data));
        }
    }
}

bool BindRemoteTrackSubscriptions(
    const std::shared_ptr<RoomState>& state,
    const std::shared_ptr<livekit::Track>& track,
    const std::shared_ptr<const RemoteMediaSource>& source);

// Drop subscriptions under the media lock, but let their sinks drain outside it.
void RetireInactiveMediaSubscriptions(RoomState& state) {
    std::vector<MediaTrackSubscription> retired;
    std::lock_guard lock(state.media_mutex);
    for (auto it = state.media_subs.begin(); it != state.media_subs.end();) {
        if (it->second.source->current() && !it->second.track.expired()) {
            ++it;
        } else {
            retired.push_back(std::move(it->second));
            it = state.media_subs.erase(it);
        }
    }
}

void PruneFinishedTextReadersLocked(RoomState& state) {
    auto& readers = state.active_text_readers;
    readers.erase(
        std::remove_if(readers.begin(), readers.end(),
                       [](const std::shared_ptr<livekit::TextStreamReader>& reader) {
                           return !reader || reader->is_closed() || reader->is_failed();
                       }),
        readers.end());
}

std::string ResolveCurrentLocalTrackSidLocked(const RoomState& state, const std::string& sid) {
    auto it = state.republished_track_sids.find(sid);
    return (it != state.republished_track_sids.end() && !it->second.empty()) ? it->second : sid;
}

using DataSubscription = std::shared_ptr<const RemoteDataTrackSubscription>;

DataSubscription NewDataSubscription(RemoteDataTrackBinding source) {
    static std::atomic<uint64_t> next_id{1};
    auto id = next_id.fetch_add(1, std::memory_order_relaxed);
    if (!id) id = next_id.fetch_add(1, std::memory_order_relaxed);
    return std::make_shared<const RemoteDataTrackSubscription>(
        RemoteDataTrackSubscription{std::move(source), id});
}

// Called without any Room locks held. Never look up a delayed frame by
// identity alone, including when a full restart restored the same stream.
DataSubscription CurrentDataSubscription(
    const std::shared_ptr<RemoteDataTrackStreamState>& state, uint64_t expected_id = 0) {
    if (!state || state->closed.load(std::memory_order_acquire) ||
        state->closed_notified.load(std::memory_order_acquire) ||
        state->stream->IsClosed() || state->stream->IsEos()) return {};
    auto owner = state->room_state.lock();
    if (!owner) return {};
    std::lock_guard lock(owner->data_mutex);
    const auto& sub = state->subscription;
    if (!sub || (expected_id && sub->id != expected_id) || !sub->source.active()) return {};
    const auto found = owner->remote_data_tracks.find(sub->source.track->sid());
    if (found == owner->remote_data_tracks.end() || found->second.track != sub->source.track) return {};
    return sub;
}

void InstallDataStreamCallbacks(const std::shared_ptr<RemoteDataTrackStreamState>& state,
                                uint64_t subscription_id) {
    // DataTrackStream owns these functions. Weak captures let an interrupted
    // subscription setup unwind without retaining its stream and callback data.
    std::weak_ptr<RemoteDataTrackStreamState> weak = state;
    if (state->on_frame || state->on_frame_v2) {
        state->stream->SetFrameCallback([weak, subscription_id](const livekit::DataTrackFrame& frame) {
            auto current = weak.lock();
            if (!current) return;
            auto ticket = current->stream_gate->TryEnter();
            if (!ticket) return;
            auto owner = current->room_state.lock();
            if (!owner) return;
            auto room_ticket = owner->gate->TryEnter();
            if (!room_ticket) return;
            const auto sub = CurrentDataSubscription(current, subscription_id);
            if (!sub) return;
            const auto& track = sub->source.track;
            const auto* data = frame.payload.empty() ? nullptr : frame.payload.data();
            const uint8_t has_ts = frame.user_timestamp.has_value() ? 1u : 0u;
            const uint64_t ts = frame.user_timestamp.value_or(0u);
            if (current->on_frame_v2) {
                current->on_frame_v2(track->publisher_identity().c_str(), sub->source.publisher_sid.c_str(),
                    track->sid().c_str(), sub->id, data, frame.payload.size(), has_ts, ts, current->user_data);
            } else {
                current->on_frame(track->publisher_identity().c_str(), track->sid().c_str(),
                    data, frame.payload.size(), has_ts, ts, current->user_data);
            }
        });
    }
    if (state->on_closed || state->on_closed_v2) {
        state->stream->SetEosCallback([weak, subscription_id](std::optional<livekit::SubscribeDataTrackError> err) {
            auto current = weak.lock();
            if (!current) return;
            auto ticket = current->stream_gate->TryEnter();
            if (!ticket || current->closed.load(std::memory_order_acquire)) return;
            auto owner = current->room_state.lock();
            if (!owner) return;
            auto room_ticket = owner->gate->TryEnter();
            if (!room_ticket) return;
            DataSubscription sub;
            {
                std::lock_guard lock(owner->data_mutex);
                sub = current->subscription;
                if (!sub || sub->id != subscription_id) return;
                // A batch can publish a successor before ending the old stream.
                // v2 still identifies its own terminal by subscription and SID.
                // Legacy listeners only see the track SID and cannot distinguish it.
                if (!current->on_closed_v2) {
                    const auto it = owner->remote_data_tracks.find(sub->source.track->sid());
                    if (it != owner->remote_data_tracks.end() && it->second.track != sub->source.track) return;
                }
                if (current->closed_notified.exchange(true, std::memory_order_acq_rel)) return;
            }
            const auto status = err ? MapSubscribeDataTrackError(err->code) : COHAVORA_STATUS_OK;
            const std::string detail = err ? livekit::secure_log::SanitizeForOutput(err->message) : "ended";
            const auto& track = sub->source.track;
            if (current->on_closed_v2) {
                current->on_closed_v2(track->publisher_identity().c_str(), sub->source.publisher_sid.c_str(),
                    track->sid().c_str(), sub->id, status, detail.c_str(), current->user_data);
            } else {
                current->on_closed(track->sid().c_str(), status, detail.c_str(), current->user_data);
            }
        });
    }
}

void RestoreDataSubscriptions(const std::shared_ptr<RoomState>& owner) {
    const auto& room = owner->native_room;
    if (!room) return;
    std::vector<std::pair<std::shared_ptr<RemoteDataTrackStreamState>, DataSubscription>> pending;
    {
        std::lock_guard lock(owner->data_mutex);
        std::erase_if(owner->remote_data_tracks, [](const auto& item) { return !item.second.active(); });
        for (const auto& weak : owner->active_remote_data_streams) {
            if (auto state = weak.lock(); state && state->subscription && !state->subscription->source.active())
                pending.emplace_back(state, state->subscription);
        }
    }
    for (const auto& [state, old] : pending) {
        if (state->closed.load() || state->stream->IsEos()) continue;
        const auto track = room->remote_data_track_for_stream(state->stream);
        if (!track || track->publisher_identity() != old->source.track->publisher_identity()) continue;
        const auto publisher = room->remote_participant(track->publisher_identity());
        if (!publisher || publisher->get_data_track(track->sid()) != track) continue;
        const auto member = room->remote_participant_ticket(publisher).lock();
        if (!member || member->key.sid != old->source.publisher_sid) continue;
        auto next = NewDataSubscription({track, publisher, member, member->key.sid});
        {
            std::lock_guard lock(owner->data_mutex);
            if (state->closed.load() || state->subscription != old || !next->source.active()) continue;
            auto [it, inserted] = owner->remote_data_tracks.try_emplace(track->sid(), next->source);
            if (!inserted && it->second.track != track) continue;
            state->subscription = next;
        }
        InstallDataStreamCallbacks(state, next->id);
    }
}

class CAbiRoomListener final : public livekit::detail::DataOriginListener {
public:
    explicit CAbiRoomListener(std::weak_ptr<RoomState> state) : state_(std::move(state)) {}

    void OnConnectionStateChanged(livekit::ConnectionState state) override {
        auto owner = state_.lock();
        if (!owner) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        if (state == livekit::ConnectionState::Connected && owner->native_room) {
            if (auto local = owner->native_room->local_participant()) {
                BindPendingRpcsToLocalParticipant(*owner, local);
            }
        }
        const auto cb = owner->room_callbacks.on_connection_state_changed;
        void* const user_data = owner->room_callbacks.user_data;
        if (cb) {
            cb(MapConnectionState(state), user_data);
        }
    }

    void OnConnected() override {
        auto owner = state_.lock();
        if (!owner) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        if (owner->native_room) {
            if (auto local = owner->native_room->local_participant()) {
                BindPendingRpcsToLocalParticipant(*owner, local);
            }
        }
        const auto cb = owner->room_callbacks.on_connected;
        void* const user_data = owner->room_callbacks.user_data;
        if (cb) {
            cb(user_data);
        }
    }

    void OnDisconnected(livekit::RoomDisconnectReason reason, const std::string&) override {
        auto owner = state_.lock();
        if (!owner) return;
        RetireInactiveMediaSubscriptions(*owner);
        {
            std::lock_guard stats_lock(owner->stats_mutex);
            owner->stats_baseline.Reset();
            ResetStatsExtras(*owner);
        }
        std::vector<std::shared_ptr<RemoteDataTrackStreamState>> streams_to_close;
        {
            std::lock_guard lock(owner->data_mutex);
            owner->remote_data_tracks.clear();
            for (const auto& weak_s : owner->active_remote_data_streams) {
                if (auto s = weak_s.lock()) {
                    streams_to_close.push_back(std::move(s));
                }
            }
            owner->active_remote_data_streams.clear();
        }
        for (auto& s : streams_to_close) {
            s->Close(false);
        }
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        const auto cb = owner->room_callbacks.on_disconnected;
        void* const user_data = owner->room_callbacks.user_data;
        if (cb) {
            const char* detail = livekit::ToString(reason);
            cb(static_cast<int32_t>(reason), detail ? detail : "Unknown", user_data);
        }
    }

    void OnReconnecting() override {
        auto owner = state_.lock();
        if (!owner) return;
        {
            std::lock_guard stats_lock(owner->stats_mutex);
            owner->stats_baseline.Reset();
            ResetStatsExtras(*owner);
        }
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        std::vector<std::shared_ptr<livekit::LocalAudioTrack>> tracks;
        std::vector<std::shared_ptr<livekit::LocalVideoTrack>> video_tracks;
        {
            std::lock_guard lock(owner->state_mutex);
            std::erase_if(owner->mute_on_reconnect_tracks, [&](const auto& entry) {
                auto track = entry.lock();
                if (!track) return true;
                tracks.push_back(std::move(track));
                return false;
            });
            std::erase_if(owner->mute_on_reconnect_video_tracks, [&](const auto& entry) {
                auto track = entry.lock();
                if (!track) return true;
                video_tracks.push_back(std::move(track));
                return false;
            });
        }
        for (const auto& track : tracks) track->mute();
        for (const auto& track : video_tracks) track->mute();
        const auto cb = owner->room_callbacks.on_reconnecting;
        void* const user_data = owner->room_callbacks.user_data;
        if (cb) {
            cb(user_data);
        }
    }

    void OnReconnected() override {
        auto owner = state_.lock();
        if (!owner) return;
        RetireInactiveMediaSubscriptions(*owner);
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        RestoreDataSubscriptions(owner);
        if (owner->native_room) {
            if (auto local = owner->native_room->local_participant()) {
                const auto active_tracks = local->tracks();
                {
                    std::lock_guard lock(owner->state_mutex);
                    std::erase_if(owner->republished_track_sids, [&active_tracks](const auto& entry) {
                        const auto it = active_tracks.find(entry.second);
                        return it == active_tracks.end() || !it->second || !it->second->track();
                    });
                }
                BindPendingRpcsToLocalParticipant(*owner, local);
            }
        }
        const auto cb = owner->room_callbacks.on_reconnected;
        void* const user_data = owner->room_callbacks.user_data;
        if (cb) {
            cb(user_data);
        }
    }

    void OnLocalTrackRepublished(
        const std::string& previous_sid,
        std::shared_ptr<livekit::TrackPublication> publication) override {
        auto owner = state_.lock();
        if (!owner || previous_sid.empty() || !publication) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        const std::string new_sid = publication->sid();
        if (new_sid.empty() || new_sid == previous_sid) return;
        std::lock_guard lock(owner->state_mutex);
        for (auto& [orig, current] : owner->republished_track_sids) {
            if (current == previous_sid) {
                current = new_sid;
            }
        }
        owner->republished_track_sids[previous_sid] = new_sid;
    }

    void OnLocalTrackUnpublished(
        std::shared_ptr<livekit::TrackPublication> publication) override {
        auto owner = state_.lock();
        if (!owner || !publication) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        const std::string unpublished_sid = publication->sid();
        if (unpublished_sid.empty()) return;
        std::lock_guard lock(owner->state_mutex);
        std::erase_if(owner->republished_track_sids, [&](const auto& entry) {
            return entry.first == unpublished_sid || entry.second == unpublished_sid;
        });
    }

    void OnParticipantDisconnected(std::shared_ptr<livekit::RemoteParticipant>) override {
        if (auto owner = state_.lock()) RetireInactiveMediaSubscriptions(*owner);
    }

    void OnTrackSubscribed(
        std::shared_ptr<livekit::Track> track,
        std::shared_ptr<livekit::TrackPublication> publication,
        std::shared_ptr<livekit::RemoteParticipant> participant) override {
        auto owner = state_.lock();
        if (!owner || !track) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;

        if (!participant || !owner->native_room) return;
        const auto member = owner->native_room->remote_participant_ticket(participant).lock();
        if (!member || !member->active.load(std::memory_order_acquire)) return;
        const auto source = std::make_shared<const RemoteMediaSource>(RemoteMediaSource{
            member->key, member, participant, publication ? publication->sid() : track->sid()});
        const auto& p_id = source->participant.identity;
        const auto& p_sid = source->participant.sid;
        const auto& t_sid = source->track_sid;
        if (p_id.find('\0') != std::string::npos || p_sid.find('\0') != std::string::npos ||
            t_sid.find('\0') != std::string::npos || !BindRemoteTrackSubscriptions(owner, track, source)) return;

        cohavora_room_media_callbacks cb{};
        cohavora_room_media_callbacks_v2 cb2{};
        {
            std::lock_guard lock(owner->media_mutex);
            const auto it = owner->media_subs.find(track.get());
            if (it == owner->media_subs.end() || it->second.source != source || !source->current()) return;
            cb = owner->media_callbacks;
            cb2 = owner->media_callbacks_v2;
        }
        if (cb2.on_remote_track_subscribed) {
            cb2.on_remote_track_subscribed(p_id.c_str(), p_sid.c_str(), t_sid.c_str(),
                MapTrackKind(track->kind()), MapTrackSource(track->source()), cb2.user_data);
        } else if (cb.on_remote_track_subscribed) {
            cb.on_remote_track_subscribed(
                p_id.c_str(),
                t_sid.c_str(),
                MapTrackKind(track->kind()),
                MapTrackSource(track->source()),
                cb.user_data);
        }
    }

    void OnTrackUnsubscribed(
        std::shared_ptr<livekit::Track> track,
        std::shared_ptr<livekit::TrackPublication> publication,
        std::shared_ptr<livekit::RemoteParticipant> participant) override {
        auto owner = state_.lock();
        if (!owner || !track) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;

        MediaTrackSubscription removed;
        cohavora_room_media_callbacks cb{};
        cohavora_room_media_callbacks_v2 cb2{};
        {
            std::lock_guard lock(owner->media_mutex);
            cb = owner->media_callbacks;
            cb2 = owner->media_callbacks_v2;
            const auto it = owner->media_subs.find(track.get());
            if (it == owner->media_subs.end() || it->second.source->owner.lock() != participant ||
                (publication && it->second.source->track_sid != publication->sid())) return;
            removed = std::move(it->second);
            owner->media_subs.erase(it);
        }
        removed.video_sub.reset();
        removed.raw_audio_sub.reset();

        const auto& p_id = removed.source->participant.identity;
        const auto& t_sid = removed.source->track_sid;
        if (cb2.on_remote_track_unsubscribed) {
            cb2.on_remote_track_unsubscribed(p_id.c_str(), removed.source->participant.sid.c_str(),
                t_sid.c_str(), MapTrackKind(track->kind()), cb2.user_data);
        } else if (cb.on_remote_track_unsubscribed) {
            cb.on_remote_track_unsubscribed(
                p_id.c_str(),
                t_sid.c_str(),
                MapTrackKind(track->kind()),
                cb.user_data);
        }
    }

    void OnDataWithOrigin(
        const livekit::SenderContext& sender,
        const std::vector<uint8_t>& payload,
        std::shared_ptr<livekit::RemoteParticipant> participant,
        const std::string& topic) override {
        auto owner = state_.lock();
        if (!owner) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;

        cohavora_room_data_callbacks cb{};
        cohavora_data_received_v2_fn typed = nullptr;
        cohavora_data_received_v3_fn typed_v3 = nullptr;
        {
            std::lock_guard lock(owner->data_mutex);
            cb = owner->data_callbacks;
            typed = owner->data_received_v2;
            typed_v3 = owner->data_callbacks_v3.on_data_received;
        }
        if (!typed && !typed_v3 && !cb.on_data_received) return;
        // Do not let a C string conversion change a topic or identity.
        if (topic.find('\0') != std::string::npos) return;
        const auto* bytes = payload.empty() ? nullptr : payload.data();
        if (typed || typed_v3) {
            uint32_t origin = COHAVORA_SENDER_UNKNOWN;
            switch (sender.origin) {
            case livekit::SenderOrigin::Server: origin = COHAVORA_SENDER_SERVER; break;
            case livekit::SenderOrigin::Remote: origin = COHAVORA_SENDER_REMOTE; break;
            case livekit::SenderOrigin::Local: origin = COHAVORA_SENDER_LOCAL; break;
            case livekit::SenderOrigin::Unresolved: origin = COHAVORA_SENDER_UNRESOLVED; break;
            }
            const auto& id = sender.key.identity.empty() ? sender.transport_identity : sender.key.identity;
            if (id.find('\0') != std::string::npos) return;
            if (typed_v3) {
                const auto& sid = sender.key.sid;
                if (sid.find('\0') != std::string::npos) return;
                if ((origin == COHAVORA_SENDER_REMOTE || origin == COHAVORA_SENDER_LOCAL) &&
                    (!livekit::IsParticipantTicketActive(sender.ticket, sender.key) ||
                     (!sender.transport_sid.empty() && sender.transport_sid != sid) ||
                     (!sender.transport_identity.empty() && sender.transport_identity != id))) return;
                typed_v3(origin, id.c_str(), id.size(), sid.c_str(), sid.size(),
                    topic.c_str(), topic.size(), bytes, payload.size(), cb.user_data);
            } else {
                typed(origin, id.c_str(), id.size(), topic.c_str(), topic.size(), bytes, payload.size(), cb.user_data);
            }
        } else {
            const std::string id = participant ? participant->identity() : std::string{};
            if (id.find('\0') != std::string::npos) return;
            cb.on_data_received(id.c_str(), topic.c_str(), bytes, payload.size(), cb.user_data);
        }
    }

    void OnTranscriptionReceived(
        const livekit::TranscriptionEvent& event,
        std::shared_ptr<livekit::Participant> participant,
        std::shared_ptr<livekit::TrackPublication> publication) override {
        auto owner = state_.lock();
        if (!owner) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        cohavora_room_data_callbacks cb{};
        cohavora_transcription_segment_v3_fn typed = nullptr;
        {
            std::lock_guard lock(owner->data_mutex);
            cb = owner->data_callbacks;
            typed = owner->data_callbacks_v3.on_transcription_segment;
        }
        if (!typed && !cb.on_transcription_segment) return;
        const auto speaker = !event.transcribed_participant_identity.empty()
            ? event.transcribed_participant_identity
            : (participant ? participant->identity() : event.sender_identity);
        std::string speaker_sid;
        std::shared_ptr<const livekit::MembershipState> member;
        if (typed && participant) {
            // A track lookup may fall back to the current identity when the
            // old track has gone. Never label its speech with a successor SID.
            if (!owner->native_room || speaker != participant->identity() ||
                (!event.track_sid.empty() && (!publication || publication->sid() != event.track_sid ||
                    participant->get_publication(event.track_sid) != publication))) return;
            if (const auto remote = std::dynamic_pointer_cast<livekit::RemoteParticipant>(participant)) {
                member = owner->native_room->remote_participant_ticket(remote).lock();
                if (!member || member->key.identity != speaker) return;
                speaker_sid = member->key.sid;
            } else {
                if (owner->native_room->local_participant() != participant) return;
                speaker_sid = participant->sid();
            }
        }
        if (typed && (speaker.find('\0') != std::string::npos || speaker_sid.find('\0') != std::string::npos)) return;
        for (const auto& segment : event.segments) {
            if (typed) {
                if (member && !member->active.load(std::memory_order_acquire)) return;
                typed(speaker.c_str(), speaker_sid.c_str(), segment.id.c_str(), segment.text.c_str(),
                    segment.source_text.c_str(), segment.language.c_str(), segment.first_received_time_ms,
                    segment.is_final, segment.is_translated, cb.user_data);
                continue;
            }
            cb.on_transcription_segment(
                speaker.c_str(), segment.id.c_str(), segment.text.c_str(),
                segment.source_text.c_str(), segment.language.c_str(),
                segment.first_received_time_ms, segment.is_final, segment.is_translated, cb.user_data);
        }
    }

    void OnSipDtmfReceived(
        uint32_t code,
        const std::string& digit,
        std::shared_ptr<livekit::RemoteParticipant> participant) override {
        auto owner = state_.lock();
        if (!owner) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        cohavora_room_data_callbacks cb{};
        {
            std::lock_guard lock(owner->data_mutex);
            cb = owner->data_callbacks;
        }
        if (cb.on_sip_dtmf_received) {
            const std::string p_id = participant ? participant->identity() : std::string{};
            cb.on_sip_dtmf_received(p_id.c_str(), code, digit.c_str(), cb.user_data);
        }
    }

    void OnTextStreamOpened(
        std::shared_ptr<livekit::TextStreamReader> reader,
        std::shared_ptr<livekit::Participant> participant) override {
        auto owner = state_.lock();
        if (!owner || !reader) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;

        auto info = reader->info();
        std::string p_id = participant ? participant->identity() : std::move(info.sender_identity);
        std::string p_sid = participant ? participant->sid() : std::string{};
        const auto remote = std::dynamic_pointer_cast<livekit::RemoteParticipant>(participant);
        const auto member = remote && owner->native_room
            ? owner->native_room->remote_participant_ticket(remote) : livekit::ParticipantTicket{};
        std::string topic = std::move(info.topic);
        std::string stream_id = std::move(info.stream_id);
        livekit::detail::BoundedIdleWorkerPool* pool = nullptr;
        bool limit_reached = false;
        {
            std::lock_guard lock(owner->data_mutex);
            if ((!owner->data_callbacks.on_text_stream_received && !owner->data_callbacks_v3.on_text_stream_received) ||
                !owner->text_reader_pool) {
                return;
            }
            PruneFinishedTextReadersLocked(*owner);
            if (owner->active_text_readers.size() >= kMaxConcurrentTextReaders) {
                limit_reached = true;
            } else {
                owner->active_text_readers.push_back(reader);
                pool = owner->text_reader_pool.get();
            }
        }
        if (limit_reached) {
            reader->OnStreamError("too_many_concurrent_text_streams");
            return;
        }
        if (!pool) return;

        std::weak_ptr<RoomState> weak_state = owner;
        pool->Post([weak_state, reader, p_id = std::move(p_id), p_sid = std::move(p_sid),
                    is_remote = bool(remote), member,
                    topic = std::move(topic), stream_id = std::move(stream_id)]() {
            struct ActiveReaderGuard {
                std::weak_ptr<RoomState> weak_owner;
                std::shared_ptr<livekit::TextStreamReader> target;
                ~ActiveReaderGuard() {
                    if (auto live = weak_owner.lock()) {
                        std::lock_guard lock(live->data_mutex);
                        auto& list = live->active_text_readers;
                        list.erase(std::remove(list.begin(), list.end(), target), list.end());
                    }
                }
            } guard{weak_state, reader};

            std::string text;
            try {
                text = reader->ReadAll();
            } catch (...) {
                // Cancellation and stream limits terminate only this reader.
                return;
            }
            auto live_owner = weak_state.lock();
            if (!live_owner) return;
            auto inner_ticket = live_owner->gate->TryEnter();
            if (!inner_ticket) return;
            cohavora_room_data_callbacks cb{};
            cohavora_text_stream_received_v3_fn typed = nullptr;
            {
                std::lock_guard lock(live_owner->data_mutex);
                cb = live_owner->data_callbacks;
                typed = live_owner->data_callbacks_v3.on_text_stream_received;
                if (topic == "lk.transcription" &&
                    (cb.on_transcription_segment || live_owner->data_callbacks_v3.on_transcription_segment)) return;
            }
            if (typed) {
                if (is_remote) {
                    const auto bound = member.lock();
                    if (!bound || !bound->active.load(std::memory_order_acquire) ||
                        bound->key.sid != p_sid || bound->key.identity != p_id) return;
                }
                if (p_id.find('\0') != std::string::npos || p_sid.find('\0') != std::string::npos ||
                    topic.find('\0') != std::string::npos || stream_id.find('\0') != std::string::npos) return;
                typed(p_id.c_str(), p_sid.c_str(), topic.c_str(), stream_id.c_str(),
                    text.data(), text.size(), cb.user_data);
            } else if (cb.on_text_stream_received) {
                cb.on_text_stream_received(
                    p_id.c_str(),
                    topic.c_str(),
                    stream_id.c_str(),
                    text.data(),
                    text.size(),
                    cb.user_data);
            }
        });
    }

    void OnDataTrackPublished(
        std::shared_ptr<livekit::RemoteParticipant> participant,
        std::shared_ptr<livekit::RemoteDataTrack> track) override {
        auto owner = state_.lock();
        if (!owner || !track || !participant) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket || !owner->native_room) return;
        const auto member = owner->native_room->remote_participant_ticket(participant).lock();
        if (!member || member->key.identity != track->publisher_identity() ||
            member->key.identity.find('\0') != std::string::npos ||
            member->key.sid.find('\0') != std::string::npos ||
            track->sid().find('\0') != std::string::npos) return;
        cohavora_room_data_callbacks cb{};
        cohavora_remote_data_track_published_v3_fn typed = nullptr;
        {
            std::lock_guard lock(owner->data_mutex);
            if (!member->active.load(std::memory_order_acquire) || !track->IsPublished()) return;
            owner->remote_data_tracks[track->sid()] = {track, participant, member, member->key.sid};
            cb = owner->data_callbacks;
            typed = owner->data_callbacks_v3.on_remote_data_track_published;
        }
        if (typed) {
            typed(member->key.identity.c_str(), member->key.sid.c_str(), track->sid().c_str(),
                  track->name().c_str(), track->uses_e2ee() ? 1 : 0, cb.user_data);
        } else if (cb.on_remote_data_track_published) {
            cb.on_remote_data_track_published(
                member->key.identity.c_str(),
                track->sid().c_str(),
                track->name().c_str(),
                track->uses_e2ee() ? 1 : 0,
                cb.user_data);
        }
    }

    void OnDataTrackUnpublished(
        std::shared_ptr<livekit::RemoteParticipant> participant,
        const std::string& sid) override {
        auto owner = state_.lock();
        if (!owner) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket || !participant) return;
        const auto p_id = participant->identity();
        const auto p_sid = participant->sid();
        if (p_id.find('\0') != std::string::npos || p_sid.find('\0') != std::string::npos ||
            sid.find('\0') != std::string::npos) return;
        cohavora_room_data_callbacks cb{};
        cohavora_remote_data_track_unpublished_v3_fn typed = nullptr;
        {
            std::lock_guard lock(owner->data_mutex);
            typed = owner->data_callbacks_v3.on_remote_data_track_unpublished;
            if (const auto it = owner->remote_data_tracks.find(sid); it != owner->remote_data_tracks.end()) {
                // Room can announce a new publisher before retiring the old one
                // in the same batch. Only v3 can disambiguate the old removal.
                if (it->second.publisher.lock() == participant) owner->remote_data_tracks.erase(it);
                else if (!typed) return;
            }
            cb = owner->data_callbacks;
        }
        if (typed) {
            typed(p_id.c_str(), p_sid.c_str(), sid.c_str(), cb.user_data);
        } else if (cb.on_remote_data_track_unpublished) {
            cb.on_remote_data_track_unpublished(
                p_id.c_str(),
                sid.c_str(),
                cb.user_data);
        }
    }

    void OnE2eeStateChanged(
        const std::string& participant_identity,
        const std::string& track_sid,
        livekit::EncryptionState state) override {
        auto owner = state_.lock();
        if (!owner) return;
        auto ticket = owner->gate->TryEnter();
        if (!ticket) return;
        cohavora_room_e2ee_callbacks cb{};
        {
            std::lock_guard lock(owner->e2ee_mutex);
            cb = owner->e2ee_callbacks;
        }
        if (cb.on_e2ee_state_changed) {
            cb.on_e2ee_state_changed(
                participant_identity.c_str(),
                track_sid.c_str(),
                MapEncryptionState(state),
                cb.user_data);
        }
    }

private:
    std::weak_ptr<RoomState> state_;
};

bool NeedsRemoteAudioRawTapLocked(const RoomState& state) noexcept {
    const bool need_pcm_cb =
        (state.media_callbacks.on_remote_audio_frame || state.media_callbacks_v2.on_remote_audio_frame) &&
        state.remote_audio_pcm_enabled.load(std::memory_order_acquire);
    return need_pcm_cb || !state.attached_recorder.expired() ||
        state.on_remote_voice_activity || state.on_remote_voice_activity_v2;
}

livekit::Track::RawAudioFrameSubscription BuildRemoteAudioRawSubscription(
    const std::shared_ptr<RoomState>& state,
    const std::shared_ptr<livekit::Track>& track,
    const std::shared_ptr<const RemoteMediaSource>& source,
    const std::string& audio_source_key) {
    if (!state || !track) return {};
    std::weak_ptr<RoomState> weak_state = state;
    auto next_voice_notify_ns = std::make_shared<std::atomic<int64_t>>(0);
    return track->subscribeRawAudioFrames(
        [weak_state, source, key = track.get(), audio_source_key, next_voice_notify_ns](
            const livekit::Track::RawAudioFrameView& frame) {
            auto owner = weak_state.lock();
            if (!owner || !frame.samples) return;
            const size_t total_samples = frame.totalSamples();
            if (total_samples == 0) return;
            auto ticket = owner->gate->TryEnter();
            if (!ticket) return;

            cohavora_room_media_callbacks cb{};
            cohavora_room_media_callbacks_v2 cb2{};
            bool deliver_pcm = false;
            cohavora_remote_voice_activity_fn voice_cb = nullptr;
            cohavora_remote_voice_activity_v2_fn voice_cb2 = nullptr;
            void* voice_ud = nullptr;
            std::shared_ptr<cohavora::media::LocalMeetingRecorder> recorder;
            {
                std::lock_guard lock(owner->media_mutex);
                const auto it = owner->media_subs.find(key);
                if (it == owner->media_subs.end() || it->second.source != source || !source->current()) return;
                cb = owner->media_callbacks;
                cb2 = owner->media_callbacks_v2;
                deliver_pcm = (cb.on_remote_audio_frame || cb2.on_remote_audio_frame) &&
                    owner->remote_audio_pcm_enabled.load(std::memory_order_acquire);
                voice_cb = owner->on_remote_voice_activity;
                voice_cb2 = owner->on_remote_voice_activity_v2;
                voice_ud = owner->remote_voice_activity_user_data;
                recorder = owner->attached_recorder.lock();
            }
            if (recorder) {
                recorder->FeedRemotePcm(
                    audio_source_key,
                    frame.samples,
                    static_cast<size_t>(frame.samples_per_channel),
                    frame.sample_rate,
                    frame.num_channels);
            }
            const auto& p_id = source->participant.identity;
            const auto& p_sid = source->participant.sid;
            const auto& t_sid = source->track_sid;
            if ((voice_cb || voice_cb2) && !p_id.empty()) {
                int32_t peak = 0;
                const size_t step = (std::max)(size_t{1}, total_samples / size_t{32});
                for (size_t idx = 0; idx < total_samples; idx += step) {
                    const int32_t v = std::abs(static_cast<int32_t>(frame.samples[idx]));
                    if (v > peak) peak = v;
                }
                if (peak > 800) {
                    const auto now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count();
                    const int64_t due_ns = next_voice_notify_ns->load(std::memory_order_relaxed);
                    if (now_ns >= due_ns) {
                        constexpr int64_t kVoiceHoldRefreshNs = 250LL * 1000LL * 1000LL;
                        next_voice_notify_ns->store(now_ns + kVoiceHoldRefreshNs, std::memory_order_relaxed);
                        if (voice_cb2) {
                            voice_cb2(p_id.c_str(), p_sid.c_str(), t_sid.c_str(), 1u, voice_ud);
                        } else {
                            voice_cb(p_id.c_str(), t_sid.c_str(), 1u, voice_ud);
                        }
                    }
                }
            }
            if (!deliver_pcm || !source->current()) return;

            cohavora_audio_frame_view view{};
            view.struct_size = sizeof(view);
            view.samples = frame.samples;
            view.samples_per_channel = static_cast<size_t>(frame.samples_per_channel);
            view.sample_rate = frame.sample_rate;
            view.num_channels = frame.num_channels;
            if (cb2.on_remote_audio_frame) {
                cb2.on_remote_audio_frame(p_id.c_str(), p_sid.c_str(), t_sid.c_str(), &view, cb2.user_data);
            } else {
                cb.on_remote_audio_frame(p_id.c_str(), t_sid.c_str(), &view, cb.user_data);
            }
        });
}

void ReconcileAllRemoteAudioSubscriptions(const std::shared_ptr<RoomState>& state) {
    if (!state) return;
    std::vector<livekit::Track::RawAudioFrameSubscription> retired;
    {
        std::lock_guard lock(state->media_mutex);
        const bool need_tap = NeedsRemoteAudioRawTapLocked(*state);
        for (auto& [raw_ptr, sub] : state->media_subs) {
            (void)raw_ptr;
            auto track = sub.track.lock();
            if (!track || track->kind() != livekit::TrackKind::Audio) continue;
            if (!need_tap) {
                if (sub.raw_audio_sub.active()) {
                    retired.push_back(std::move(sub.raw_audio_sub));
                }
            } else if (!sub.raw_audio_sub.active()) {
                sub.raw_audio_sub = BuildRemoteAudioRawSubscription(
                    state, track, sub.source, sub.audio_source_key);
            }
        }
    }
    retired.clear();
}

bool BindRemoteTrackSubscriptions(
    const std::shared_ptr<RoomState>& state,
    const std::shared_ptr<livekit::Track>& track,
    const std::shared_ptr<const RemoteMediaSource>& source) {
    if (!state || !track || !source->current()) return false;
    std::weak_ptr<RoomState> weak_state = state;

    MediaTrackSubscription sub;
    sub.track = track;
    sub.source = source;
    if (track->kind() == livekit::TrackKind::Video) {
        const auto deliver_video = [weak_state, source, key = track.get()](std::unique_ptr<cohavora_video_frame> handle) {
                auto owner = weak_state.lock();
                if (!owner) return;
                auto ticket = owner->gate->TryEnter();
                if (!ticket) return;

                cohavora_room_media_callbacks cb{};
                cohavora_room_media_callbacks_v2 cb2{};
                {
                    std::lock_guard lock(owner->media_mutex);
                    const auto it = owner->media_subs.find(key);
                    if (it == owner->media_subs.end() || it->second.source != source || !source->current()) return;
                    cb = owner->media_callbacks;
                    cb2 = owner->media_callbacks_v2;
                }
                const auto& p_id = source->participant.identity;
                const auto& t_sid = source->track_sid;
                if (cb2.on_remote_video_frame) {
                    cb2.on_remote_video_frame(p_id.c_str(), source->participant.sid.c_str(),
                        t_sid.c_str(), handle.release(), cb2.user_data);
                } else if (cb.on_remote_video_frame) {
                    cb.on_remote_video_frame(p_id.c_str(), t_sid.c_str(), handle.release(), cb.user_data);
                }
        };
        sub.video_sub = track->subscribeI420VideoFrames(
            [deliver_video](livekit::render::OwnedI420Frame::Ptr frame) {
                if (!frame) return;
                auto handle = std::make_unique<cohavora_video_frame>();
                handle->i420 = std::move(frame);
                handle->RecordI420Bytes();
                deliver_video(std::move(handle));
            }
#if defined(COHAVORA_ANDROID_NATIVE_H264)
            , {}, {}, {}, [deliver_video](const webrtc::VideoFrame& frame,
                                  const livekit::render::RenderFrameMetadata& metadata) -> bool {
                auto lease = livekit::android::GetAndroidImageLease(frame);
                if (!lease) return false;
                auto handle = std::make_unique<cohavora_video_frame>();
                handle->native_render_metadata = metadata;
                handle->native_desc = lease->descriptor();
                handle->native_desc.timestamp_us = frame.timestamp_us();
                handle->native_desc.rotation_degrees = static_cast<uint32_t>(frame.rotation());
                handle->android_lease = std::move(lease);
                handle->MarkNativeLeaseHeld(
                    handle->native_desc.width, handle->native_desc.height);
                deliver_video(std::move(handle));
                return true;
            }
#else
            , {}, {}, {}, [deliver_video](const webrtc::VideoFrame& frame,
                                  const livekit::render::RenderFrameMetadata& metadata) -> bool {
                const auto extractor = livekit::GetNativeVideoFrameExtractor();
                if (!extractor) return false;
                lk_native_frame_descriptor desc{};
                if (!extractor(frame, &desc)) return false;
                if (!livekit::render::ValidateNativeFrameDescriptor(desc)) {
                    if (desc.release_fn) desc.release_fn(desc.release_owner, nullptr);
                    return false;
                }
                desc.timestamp_us = frame.timestamp_us();
                desc.rotation_degrees = static_cast<uint32_t>(frame.rotation());
                auto handle = std::make_unique<cohavora_video_frame>();
                handle->native_render_metadata = metadata;
                handle->has_native = true;
                handle->native_desc = desc;
                handle->native_buffer = frame.video_frame_buffer();
                handle->MarkNativeLeaseHeld(desc.width, desc.height);
                deliver_video(std::move(handle));
                return true;
            }
#endif
        );
    } else if (track->kind() == livekit::TrackKind::Audio) {
        const auto& p_id = source->participant.identity;
        const auto& t_sid = source->track_sid;
        sub.audio_source_key.reserve(p_id.size() + 1u + t_sid.size());
        sub.audio_source_key.append(p_id);
        sub.audio_source_key.push_back(':');
        sub.audio_source_key.append(t_sid);
    } else {
        return false;
    }

    MediaTrackSubscription previous;
    {
        std::lock_guard lock(state->media_mutex);
        if (!source->current()) return false;
        if (track->kind() == livekit::TrackKind::Audio && NeedsRemoteAudioRawTapLocked(*state)) {
            sub.raw_audio_sub = BuildRemoteAudioRawSubscription(
                state, track, source, sub.audio_source_key);
        }
        if (auto it = state->media_subs.find(track.get()); it != state->media_subs.end()) {
            previous = std::move(it->second);
            it->second = std::move(sub);
        } else {
            state->media_subs.emplace(track.get(), std::move(sub));
        }
    }
    previous.video_sub.reset();
    previous.raw_audio_sub.reset();
    return true;
}

void EmitCompletion(
    const std::shared_ptr<AbiCallbackGate>& gate,
    cohavora_completion_fn cb,
    void* user_data,
    cohavora_status status,
    const char* safe_detail) {
    if (!cb || !gate) return;
    auto ticket = gate->TryEnter();
    if (!ticket) return;
    cb(status, safe_detail ? safe_detail : "", user_data);
}

void RetireWhiteboardOnState(RoomState& state) {
    std::shared_ptr<wb::SessionController> controller;
    std::shared_ptr<wb::RoomWhiteboardListener> listener;
    std::optional<asio::any_io_executor> strand;
    {
        std::lock_guard lock(state.wb_mutex);
        state.gate->CloseWhiteboardEpoch();
        controller = std::move(state.wb_controller);
        listener = std::move(state.wb_listener);
        strand = std::move(state.wb_strand);
        state.wb_document_id.clear();
        state.wb_local_identity.clear();
    }

    if (state.native_room && listener) {
        state.native_room->RemoveListener(listener);
    }
    if (controller) {
        controller->Retire();
        const bool on_io_thread =
            state.io_thread.joinable() &&
            std::this_thread::get_id() == state.io_thread.get_id();
        if (strand && !on_io_thread) {
            std::promise<void> barrier;
            auto future = barrier.get_future();
            asio::post(*strand, [&] { barrier.set_value(); });
            future.wait();
        }
    }
}

} // namespace

namespace cohavora::kernel_c_detail {
class RemoteMediaPlanController final
    : public std::enable_shared_from_this<RemoteMediaPlanController> {
public:
    static constexpr uint64_t kCoordinatorSession = 1;

    RemoteMediaPlanController(
        std::weak_ptr<RoomState> weak_state,
        asio::any_io_executor strand,
        livekit::VideoDemandPolicyConfig policy_cfg,
        std::chrono::milliseconds coalesce_window,
        uint64_t media_plan_epoch,
        cohavora_remote_media_callbacks callbacks,
        decltype(cohavora_remote_media_callbacks_v2::on_catalog_changed) catalog_v2)
        : weak_state_(std::move(weak_state)),
          strand_(std::move(strand)),
          coalesce_window_(coalesce_window),
          media_plan_epoch_(media_plan_epoch),
          callbacks_(callbacks),
          catalog_v2_(catalog_v2),
          catalog_(kCoordinatorSession),
          policy_(kCoordinatorSession, policy_cfg),
          coalesce_timer_(strand_),
          reconcile_timer_(strand_) {}

    bool retired() const noexcept {
        return retired_.load(std::memory_order_acquire);
    }

    void EnqueueParticipantEvent(const livekit::ParticipantEvent& event) {
        if (retired()) return;
        bool should_post = false;
        {
            std::lock_guard lock(event_mutex_);
            if (retired()) return;
            pending_events_.push_back(event);
            if (!drain_posted_) {
                drain_posted_ = true;
                should_post = true;
            }
        }
        if (should_post) {
            auto self = shared_from_this();
            asio::post(strand_, [self] { self->DrainEventsOnStrand(); });
        }
    }

    void SubmitSpeakers(std::vector<livekit::ActiveSpeakerInfo> speakers) {
        if (retired()) return;
        auto self = shared_from_this();
        asio::post(strand_, [self, speakers = std::move(speakers)]() mutable {
            if (!self->accepting_ || self->retired()) return;
            const auto now = livekit::VideoDemandPolicy::Clock::now();
            if (self->policy_.UpdateSpeakers(speakers, now)) {
                self->SyncPendingCatalogOnStrand(now);
                self->ApplyPlanIfReadyOnStrand(now);
            }
        });
    }

    void SubmitViewportIntent(OwnedViewportIntent intent) {
        if (retired()) return;
        auto self = shared_from_this();
        asio::post(strand_, [self, intent = std::move(intent)]() mutable {
            if (!self->accepting_ || self->retired()) return;
            const auto now = livekit::VideoDemandPolicy::Clock::now();
            self->latest_intent_ = std::move(intent);
            self->SyncPendingCatalogOnStrand(now);
            self->UpdatePolicyViewportOnStrand(now);
            self->ApplyPlanIfReadyOnStrand(now);
        });
    }

    void UpdateBudget(uint32_t video_budget,
                      uint32_t default_grid_page_size,
                      uint32_t sidebar_limit) {
        if (retired()) return;
        auto self = shared_from_this();
        asio::post(strand_, [self, video_budget, default_grid_page_size, sidebar_limit] {
            if (!self->accepting_ || self->retired()) return;
            const auto now = livekit::VideoDemandPolicy::Clock::now();
            if (self->policy_.UpdateBudget(
                    video_budget, default_grid_page_size, sidebar_limit)) {
                self->SyncPendingCatalogOnStrand(now);
                self->ApplyPlanIfReadyOnStrand(now);
            }
        });
    }

    void RequestRecovery(livekit::RemoteMediaRecoveryRequest request) {
        if (retired()) return;
        auto self = shared_from_this();
        asio::post(strand_, [self, request = std::move(request)]() mutable {
            if (!self->accepting_ || self->retired() ||
                request.coordinator_session != kCoordinatorSession ||
                request.native_room_generation == 0) {
                return;
            }
            const auto current_gen = self->catalog_.snapshot().native_room_generation;
            if (current_gen == request.native_room_generation &&
                !self->catalog_dirty_ && !self->coalesce_active_) {
                const auto now = livekit::VideoDemandPolicy::Clock::now();
                self->ApplyPlanOnStrand(now, request);
                return;
            }
            if (current_gen > request.native_room_generation) return;
            if (self->pending_recovery_ &&
                request.recovery_epoch <= self->pending_recovery_->recovery_epoch) {
                return;
            }
            self->pending_recovery_ = std::move(request);
        });
    }

    void Retire() {
        retired_.store(true, std::memory_order_release);
        {
            std::lock_guard lock(event_mutex_);
            pending_events_.clear();
            drain_posted_ = false;
        }
        auto self = shared_from_this();
        asio::post(strand_, [self] {
            self->accepting_ = false;
            std::error_code ignored;
            self->coalesce_timer_.cancel(ignored);
            self->reconcile_timer_.cancel(ignored);
            self->coalesce_active_ = false;
            self->catalog_dirty_ = false;
            self->pending_recovery_.reset();
            self->policy_.Retire();
            self->catalog_.Retire();
        });
    }

    RemoteMediaPlanStatusSummary ReadSummary() const {
        std::lock_guard lock(status_mutex_);
        return summary_;
    }

private:
    void DrainEventsOnStrand() {
        std::vector<livekit::ParticipantEvent> batch;
        {
            std::lock_guard lock(event_mutex_);
            batch.swap(pending_events_);
            drain_posted_ = false;
        }
        if (!accepting_ || retired() || batch.empty()) return;
        bool any_applied = false;
        for (const auto& event : batch) {
            if (catalog_.Apply(event) == livekit::CatalogApplyResult::Applied) {
                any_applied = true;
            }
        }
        if (!any_applied) return;
        catalog_dirty_ = true;
        if (coalesce_window_.count() <= 0) {
            FlushCatalogOnStrand();
            return;
        }
        if (coalesce_active_) return;
        coalesce_active_ = true;
        coalesce_timer_.expires_after(coalesce_window_);
        std::weak_ptr<RemoteMediaPlanController> weak_self = shared_from_this();
        coalesce_timer_.async_wait([weak_self](const std::error_code& error) {
            if (error) return;
            if (auto self = weak_self.lock()) {
                self->coalesce_active_ = false;
                self->FlushCatalogOnStrand();
            }
        });
    }

    void SyncPendingCatalogOnStrand(livekit::VideoDemandPolicy::TimePoint now) {
        if (!catalog_dirty_ && !coalesce_active_) return;
        std::error_code ignored;
        coalesce_timer_.cancel(ignored);
        coalesce_active_ = false;
        if (!catalog_dirty_) return;
        catalog_dirty_ = false;
        policy_.UpdateCatalog(catalog_.snapshot());
        EmitCatalogChangedOnStrand();
        UpdatePolicyViewportOnStrand(now);
    }

    void FlushCatalogOnStrand() {
        if (!accepting_ || retired() || !catalog_dirty_) return;
        catalog_dirty_ = false;
        const auto now = livekit::VideoDemandPolicy::Clock::now();
        policy_.UpdateCatalog(catalog_.snapshot());
        EmitCatalogChangedOnStrand();
        if (latest_intent_) {
            UpdatePolicyViewportOnStrand(now);
        }
        std::optional<livekit::RemoteMediaRecoveryRequest> recovery;
        if (pending_recovery_) {
            const auto gen = catalog_.snapshot().native_room_generation;
            if (gen == pending_recovery_->native_room_generation) {
                recovery = std::move(*pending_recovery_);
                pending_recovery_.reset();
            } else if (gen > pending_recovery_->native_room_generation) {
                pending_recovery_.reset();
            }
        }
        if (recovery) {
            ApplyPlanOnStrand(now, recovery);
        } else {
            ApplyPlanIfReadyOnStrand(now);
        }
    }

    void UpdatePolicyViewportOnStrand(livekit::VideoDemandPolicy::TimePoint now) {
        if (!latest_intent_) return;
        auto materialized = MaterializeViewportIntent(
            kCoordinatorSession, catalog_.snapshot(), *latest_intent_);
        policy_.UpdateViewport(materialized, now);
    }

    void ScheduleNextReconcileOnStrand(livekit::VideoDemandPolicy::TimePoint now) {
        std::error_code ignored;
        reconcile_timer_.cancel(ignored);
        const auto next = policy_.NextReconcileAt(now);
        if (!next || !accepting_ || retired() || *next <= now) return;
        reconcile_timer_.expires_at(*next);
        std::weak_ptr<RemoteMediaPlanController> weak_self = shared_from_this();
        reconcile_timer_.async_wait([weak_self](const std::error_code& error) {
            if (error) return;
            if (auto self = weak_self.lock()) {
                if (!self->accepting_ || self->retired()) return;
                self->ApplyPlanIfReadyOnStrand(livekit::VideoDemandPolicy::Clock::now());
            }
        });
    }

    void ApplyPlanIfReadyOnStrand(livekit::VideoDemandPolicy::TimePoint now) {
        if (!accepting_ || retired()) return;
        if (catalog_.snapshot().native_room_generation == 0) {
            return;
        }
        std::optional<livekit::RemoteMediaRecoveryRequest> recovery;
        if (pending_recovery_ &&
            catalog_.snapshot().native_room_generation ==
                pending_recovery_->native_room_generation) {
            recovery = std::move(*pending_recovery_);
            pending_recovery_.reset();
        }
        ApplyPlanOnStrand(now, recovery);
    }

    void ApplyPlanOnStrand(
        livekit::VideoDemandPolicy::TimePoint now,
        const std::optional<livekit::RemoteMediaRecoveryRequest>& recovery) {
        if (!accepting_ || retired()) return;
        const auto& catalog = catalog_.snapshot();
        if (catalog.native_room_generation == 0) return;

        const auto& demand = policy_.Reconcile(now);
        auto plan = livekit::BuildRemoteMediaPlan(
            kCoordinatorSession, catalog, demand, recovery);
        ScheduleNextReconcileOnStrand(now);

        auto owner = weak_state_.lock();
        if (!owner || !owner->native_room || owner->native_room->retired()) return;
        const auto apply_res = owner->native_room->ApplyRemoteMediaPlan(plan);

        const bool changed_or_error = !apply_res.accepted ||
            !last_applied_accepted_ ||
            last_applied_generation_ != apply_res.native_room_generation ||
            last_applied_catalog_ != demand.catalog_revision ||
            last_applied_policy_ != demand.policy_revision ||
            last_applied_view_ != demand.view_revision ||
            recovery.has_value();

        last_applied_accepted_ = apply_res.accepted;
        last_applied_generation_ = apply_res.native_room_generation;
        last_applied_catalog_ = demand.catalog_revision;
        last_applied_policy_ = demand.policy_revision;
        last_applied_view_ = demand.view_revision;

        std::vector<std::string> identities;
        std::vector<std::string> sids;
        std::vector<cohavora_planned_video_track> tracks;
        identities.reserve(demand.selected_video.size());
        sids.reserve(demand.selected_video.size());
        tracks.reserve(demand.selected_video.size());
        for (const auto& key : demand.selected_video) {
            const auto* seat = demand.FindMediaSeat(key);
            if (!seat) continue;
            identities.push_back(key.participant.identity);
            sids.push_back(key.publication_sid);
            cohavora_planned_video_track item{};
            item.participant_identity = identities.back().c_str();
            item.publication_sid = sids.back().c_str();
            item.source = MapTrackSource(seat->source);
            item.role = MapSeatRole(seat->role);
            item.width = seat->subscription_width;
            item.height = seat->subscription_height;
            item.quality = MapQualityTier(seat->quality);
            item.max_fps = livekit::VideoSubscriptionMaxFps(
                seat->subscription_width, seat->subscription_height);
            item.priority = seat->priority;
            tracks.push_back(item);
        }

        RemoteMediaPlanStatusSummary summary;
        summary.native_room_generation = apply_res.native_room_generation;
        summary.catalog_revision = demand.catalog_revision;
        summary.policy_revision = demand.policy_revision;
        summary.view_revision = demand.view_revision;
        summary.page = demand.page;
        summary.page_count = demand.page_count;
        summary.effective_mode = MapVideoLayoutMode(demand.mode);
        summary.accepted = apply_res.accepted ? 1 : 0;
        summary.pending_reconnect = apply_res.pending_reconnect ? 1 : 0;
        summary.pending_send = apply_res.pending_send ? 1 : 0;
        summary.rejection_reason = MapControlRejectionReason(apply_res.reason);
        summary.selected_video_count = tracks.size();
        summary.selected_audio_count = demand.selected_audio.size();

        {
            std::lock_guard lock(status_mutex_);
            summary_ = summary;
        }

        if (!changed_or_error || !callbacks_.on_plan_applied) return;
        auto ticket = owner->gate->TryEnterMediaPlan(media_plan_epoch_);
        if (!ticket || retired()) return;

        cohavora_remote_media_plan_result c_res{};
        c_res.struct_size = sizeof(c_res);
        c_res.native_room_generation = summary.native_room_generation;
        c_res.catalog_revision = summary.catalog_revision;
        c_res.policy_revision = summary.policy_revision;
        c_res.view_revision = summary.view_revision;
        c_res.page = summary.page;
        c_res.page_count = summary.page_count;
        c_res.effective_mode = summary.effective_mode;
        c_res.accepted = summary.accepted;
        c_res.pending_reconnect = summary.pending_reconnect;
        c_res.pending_send = summary.pending_send;
        c_res.rejection_reason = summary.rejection_reason;
        c_res.selected_video = tracks.empty() ? nullptr : tracks.data();
        c_res.selected_video_count = tracks.size();
        c_res.selected_audio_count = summary.selected_audio_count;
        callbacks_.on_plan_applied(&c_res, callbacks_.user_data);
    }

    void EmitCatalogChangedOnStrand() {
        if ((!callbacks_.on_catalog_changed && !catalog_v2_) || !accepting_ || retired()) return;
        auto owner = weak_state_.lock();
        if (!owner) return;
        auto ticket = owner->gate->TryEnterMediaPlan(media_plan_epoch_);
        if (!ticket || retired()) return;

        const auto& catalog = catalog_.snapshot();
        std::vector<std::string> storage;
        std::vector<cohavora_remote_publication_view> views;
        std::vector<cohavora_remote_publication_view_v2> views_v2;
        size_t total_pubs = 0;
        for (const auto& p : catalog.participants) {
            if (!p.is_agent) total_pubs += p.publications.size();
        }
        storage.reserve(total_pubs * (catalog_v2_ ? 4 : 3));
        if (catalog_v2_) views_v2.reserve(total_pubs);
        else views.reserve(total_pubs);
        for (const auto& participant : catalog.participants) {
            if (participant.is_agent) continue;
            if (catalog_v2_ && (!livekit::IsParticipantTicketActive(participant.ticket, participant.key) ||
                participant.key.sid.find('\0') != std::string::npos ||
                participant.key.identity.find('\0') != std::string::npos)) continue;
            for (const auto& pub : participant.publications) {
                if (catalog_v2_ && pub.key.publication_sid.find('\0') != std::string::npos) continue;
                storage.push_back(participant.key.identity);
                const char* id_ptr = storage.back().c_str();
                storage.push_back(participant.display_name);
                const char* name_ptr = storage.back().c_str();
                storage.push_back(pub.key.publication_sid);
                const char* sid_ptr = storage.back().c_str();
                cohavora_remote_publication_view view{};
                view.participant_identity = id_ptr;
                view.participant_name = name_ptr;
                view.publication_sid = sid_ptr;
                view.kind = MapTrackKind(pub.kind);
                view.source = MapTrackSource(pub.source);
                view.muted = pub.muted ? 1 : 0;
                view.subscription_allowed = pub.subscription_allowed ? 1 : 0;
                view.media_available = pub.media_available ? 1 : 0;
                view.source_width = pub.source_width;
                view.source_height = pub.source_height;
                if (catalog_v2_) {
                    storage.push_back(participant.key.sid);
                    views_v2.push_back({view, storage.back().c_str()});
                } else {
                    views.push_back(view);
                }
            }
        }
        if (catalog_v2_) {
            catalog_v2_(catalog.native_room_generation, catalog.catalog_revision,
                views_v2.empty() ? nullptr : views_v2.data(), views_v2.size(), callbacks_.user_data);
            return;
        }
        callbacks_.on_catalog_changed(
            catalog.native_room_generation,
            catalog.catalog_revision,
            views.empty() ? nullptr : views.data(),
            views.size(),
            callbacks_.user_data);
    }

    std::weak_ptr<RoomState> weak_state_;
    asio::any_io_executor strand_;
    std::chrono::milliseconds coalesce_window_;
    uint64_t media_plan_epoch_ = 0;
    cohavora_remote_media_callbacks callbacks_{};
    decltype(cohavora_remote_media_callbacks_v2::on_catalog_changed) catalog_v2_ = nullptr;

    std::atomic<bool> retired_{false};
    std::mutex event_mutex_;
    std::vector<livekit::ParticipantEvent> pending_events_;
    bool drain_posted_ = false;

    mutable std::mutex status_mutex_;
    RemoteMediaPlanStatusSummary summary_{};

    livekit::PublicationCatalog catalog_;
    livekit::VideoDemandPolicy policy_;
    asio::steady_timer coalesce_timer_;
    asio::steady_timer reconcile_timer_;
    bool accepting_ = true;
    bool catalog_dirty_ = false;
    bool coalesce_active_ = false;
    std::optional<OwnedViewportIntent> latest_intent_;
    std::optional<livekit::RemoteMediaRecoveryRequest> pending_recovery_;
    bool last_applied_accepted_ = false;
    uint64_t last_applied_generation_ = 0;
    uint64_t last_applied_catalog_ = 0;
    uint64_t last_applied_policy_ = 0;
    uint64_t last_applied_view_ = 0;
};
} // namespace cohavora::kernel_c_detail

namespace {

class CAbiDemandRoomListener final : public livekit::RoomListener {
public:
    explicit CAbiDemandRoomListener(std::weak_ptr<RemoteMediaPlanController> controller)
        : controller_(std::move(controller)) {}

    bool ConsumesParticipantEvents() const override { return true; }

    void OnParticipantEvent(const livekit::ParticipantEvent& event) override {
        auto controller = controller_.lock();
        if (!controller || controller->retired()) return;
        if (livekit::PublicationCatalog::Consumes(event.kind)) {
            controller->EnqueueParticipantEvent(event);
        }
        if (event.kind == livekit::ParticipantEventKind::ActiveSpeakers) {
            controller->SubmitSpeakers(event.speakers);
        }
    }

private:
    std::weak_ptr<RemoteMediaPlanController> controller_;
};

void RetireRemoteMediaPlanOnState(RoomState& state) {
    std::shared_ptr<RemoteMediaPlanController> controller;
    std::shared_ptr<livekit::RoomListener> listener;
    std::optional<asio::any_io_executor> strand;
    {
        std::lock_guard lock(state.media_plan_mutex);
        state.gate->CloseMediaPlanEpoch();
        controller = std::move(state.media_plan_controller);
        listener = std::move(state.media_plan_listener);
        strand = std::move(state.media_plan_strand);
    }

    if (state.native_room) {
        state.native_room->SetRemoteMediaRecoveryHandler({});
        if (listener) {
            state.native_room->RemoveListener(listener);
        }
    }
    if (controller) {
        controller->Retire();
        const bool on_io_thread =
            state.io_thread.joinable() &&
            std::this_thread::get_id() == state.io_thread.get_id();
        if (strand && !on_io_thread) {
            std::promise<void> barrier;
            auto future = barrier.get_future();
            asio::post(*strand, [&] { barrier.set_value(); });
            future.wait();
        }
    }
}

void CloseAndDrainTextReaders(RoomState& state) {
    std::vector<std::shared_ptr<livekit::TextStreamReader>> readers;
    std::unique_ptr<livekit::detail::BoundedIdleWorkerPool> pool;
    {
        std::lock_guard lock(state.data_mutex);
        readers = std::move(state.active_text_readers);
        state.active_text_readers.clear();
        state.data_callbacks = {};
        state.data_received_v2 = nullptr;
        state.data_callbacks_v3 = {};
        pool = std::move(state.text_reader_pool);
    }
    for (const auto& reader : readers) {
        if (reader) {
            reader->OnStreamError("room_closed");
        }
    }
    pool.reset();
}

void TeardownRoomState(
    std::shared_ptr<void> owned_room,
    std::shared_ptr<RoomState> state,
    void (*closed)(void*),
    void* context) {
    if (!state) {
        owned_room.reset();
        if (closed) closed(context);
        return;
    }

    const bool on_io_thread =
        state->io_thread.joinable() &&
        std::this_thread::get_id() == state->io_thread.get_id();
    if (on_io_thread || state->gate->InCallbackOnThisThread()) {
        state->gate->CloseWithoutDrain();
        auto tracker = state->teardown_tracker;
        auto finish = [owned = std::move(owned_room), s = std::move(state), closed, context]() mutable {
            TeardownRoomState(std::move(owned), std::move(s), closed, context);
        };
        if (tracker) {
            tracker->Spawn(std::move(finish));
        } else {
            std::thread(std::move(finish)).detach();
        }
        return;
    }

    state->gate->CloseAndDrain();
    ResetStatsExtras(*state);
    CloseAndDrainTextReaders(*state);

    std::vector<std::shared_ptr<RemoteDataTrackStreamState>> dt_streams;
    {
        std::lock_guard lock(state->data_mutex);
        state->remote_data_tracks.clear();
        for (const auto& weak_s : state->active_remote_data_streams) {
            if (auto s = weak_s.lock()) {
                dt_streams.push_back(std::move(s));
            }
        }
        state->active_remote_data_streams.clear();
    }
    for (auto& s : dt_streams) {
        s->Close(true);
    }
    dt_streams.clear();

    std::unordered_map<const livekit::Track*, MediaTrackSubscription> subs;
    {
        std::lock_guard lock(state->media_mutex);
        subs = std::move(state->media_subs);
        state->media_subs.clear();
        state->media_callbacks = {};
        state->media_callbacks_v2 = {};
        state->on_remote_voice_activity = nullptr;
        state->on_remote_voice_activity_v2 = nullptr;
        state->remote_voice_activity_user_data = nullptr;
        state->attached_recorder.reset();
    }
    for (auto& [ptr, entry] : subs) {
        (void)ptr;
        entry.video_sub.reset();
        entry.raw_audio_sub.reset();
    }
    subs.clear();

    {
        std::lock_guard lock(state->e2ee_mutex);
        state->e2ee_callbacks = {};
    }
    {
        std::lock_guard lock(state->rpc_mutex);
        state->registered_rpcs.clear();
    }

    RetireWhiteboardOnState(*state);
    RetireRemoteMediaPlanOnState(*state);
    if (state->native_room && state->room_listener) {
        state->native_room->RemoveListener(state->room_listener);
    }
    if (state->native_room) {
        state->native_room->Retire();
    }

    state->work_guard.reset();
    if (state->io_thread.joinable()) {
        state->io_thread.join();
    }

    state->room_listener.reset();
    state->native_room.reset();
    state->teardown_tracker.reset();
    state->runtime_lease.reset();
    owned_room.reset();
    state.reset();
    if (closed) closed(context);
}

bool ValidatePlaneView(
    const cohavora_video_plane_view& plane,
    uint32_t expected_rows,
    uint32_t expected_row_bytes) noexcept {
    if (!plane.data || expected_rows == 0 || expected_row_bytes == 0 ||
        plane.stride_bytes < expected_row_bytes) {
        return false;
    }
    const uint64_t span =
        static_cast<uint64_t>(expected_rows - 1) * plane.stride_bytes + expected_row_bytes;
    return static_cast<uint64_t>(plane.byte_count) >= span;
}

void CopyPlaneRows(
    uint8_t* dst,
    uint32_t dst_stride,
    const uint8_t* src,
    uint32_t src_stride,
    uint32_t rows,
    uint32_t row_bytes) noexcept {
    if (dst_stride == row_bytes && src_stride == row_bytes) {
        std::memcpy(dst, src, static_cast<size_t>(rows) * row_bytes);
        return;
    }
    for (uint32_t r = 0; r < rows; ++r) {
        std::memcpy(
            dst + static_cast<size_t>(r) * dst_stride,
            src + static_cast<size_t>(r) * src_stride,
            row_bytes);
    }
}

uint32_t SafePlaneSpan(uint32_t stride, uint32_t rows, uint32_t row_bytes) noexcept {
    if (rows == 0 || row_bytes == 0 || stride < row_bytes) return 0;
    const uint64_t span = static_cast<uint64_t>(rows - 1) * stride + row_bytes;
    return span > UINT32_MAX ? 0 : static_cast<uint32_t>(span);
}

bool ParseRotationDegrees(uint32_t degrees, livekit::VideoRotation& out) noexcept {
    switch (degrees) {
    case 0:
        out = livekit::VideoRotation::VIDEO_ROTATION_0;
        return true;
    case 90:
        out = livekit::VideoRotation::VIDEO_ROTATION_90;
        return true;
    case 180:
        out = livekit::VideoRotation::VIDEO_ROTATION_180;
        return true;
    case 270:
        out = livekit::VideoRotation::VIDEO_ROTATION_270;
        return true;
    default:
        return false;
    }
}

} // namespace

void cohavora_video_source_mute_on_reconnect(cohavora_video_source* source) {
    if (source) source->mute_on_reconnect.store(true);
}

void cohavora_audio_source_mute_on_reconnect(cohavora_audio_source* source) {
    if (source) source->mute_on_reconnect.store(true);
}

uint32_t cohavora_kernel_abi_version(void) {
    return COHAVORA_KERNEL_C_ABI_VERSION;
}

const char* cohavora_kernel_abi_tag(void) {
    return COHAVORA_KERNEL_C_ABI_TAG;
}

cohavora_status cohavora_kernel_init(
    const cohavora_kernel_config* config,
    cohavora_kernel_runtime** out_runtime) {
    try {
        if (!out_runtime) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        *out_runtime = nullptr;

        if (config && !HasValidStructSize(config)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        livekit::KernelRuntimeConfig runtime_cfg;
        std::shared_ptr<TlsCallbackState> callback_state;


        if (config) {
            runtime_cfg.initialize_webrtc = (config->disable_webrtc_init == 0);
            if (!IsNullOrEmpty(config->platform_identity.os) ||
                !IsNullOrEmpty(config->platform_identity.os_version) ||
                !IsNullOrEmpty(config->platform_identity.device_model)) {
                auto identity = livekit::DefaultClientPlatformIdentity();
                if (!IsNullOrEmpty(config->platform_identity.os)) {
                    identity.os = config->platform_identity.os;
                }
                if (!IsNullOrEmpty(config->platform_identity.os_version)) {
                    identity.os_version = config->platform_identity.os_version;
                }
                if (!IsNullOrEmpty(config->platform_identity.device_model)) {
                    identity.device_model = config->platform_identity.device_model;
                }
                runtime_cfg.platform_identity = std::move(identity);
            }

            const auto& tls = config->tls_trust;
            if (!IsDefaultZeroTlsConfig(tls)) {
                if (tls.struct_size != sizeof(cohavora_tls_trust_config)) {
                    return COHAVORA_STATUS_TLS_POLICY_INVALID;
                }
                if (tls.mode == COHAVORA_TLS_TRUST_SYSTEM_DEFAULT) {
                    // An empty policy selects the system trust store.
                } else if (tls.mode == COHAVORA_TLS_TRUST_PEM_BUNDLE) {
                    if (!tls.ca_pem || tls.ca_pem_len == 0) {
                        return COHAVORA_STATUS_TLS_POLICY_INVALID;
                    }
                    const std::string pem_copy(tls.ca_pem, tls.ca_pem_len);
                    auto parsed = ParsePemCertificates(pem_copy);
                    if (parsed.empty()) {
                        return COHAVORA_STATUS_TLS_POLICY_INVALID;
                    }
                    runtime_cfg.tls_trust_policy =
                        [pem_copy](asio::ssl::context& ssl_ctx) -> bool {
                        SSL_CTX* native = ssl_ctx.native_handle();
                        if (!native) return false;
                        auto certs = ParsePemCertificates(pem_copy);
                        if (certs.empty()) return false;
                        X509StorePtr store(X509_STORE_new(), X509_STORE_free);
                        if (!store) return false;
                        for (const auto& cert : certs) {
                            if (X509_STORE_add_cert(store.get(), cert.get()) != 1) {
                                return false;
                            }
                        }
                        SSL_CTX_set_cert_store(native, store.release());
                        ERR_clear_error();
                        return true;
                    };
                } else if (tls.mode == COHAVORA_TLS_TRUST_HOST_CALLBACK) {
                    if (!tls.verify_fn) {
                        return COHAVORA_STATUS_TLS_POLICY_INVALID;
                    }
                    callback_state = std::make_shared<TlsCallbackState>();
                    callback_state->verify_fn = tls.verify_fn;
                    callback_state->user_data = tls.verify_user_data;
                    runtime_cfg.tls_trust_policy =
                        [callback_state](asio::ssl::context& ssl_ctx) -> bool {
                        SSL_CTX* native = ssl_ctx.native_handle();
                        const int ex_idx = TlsCallbackStateExIndex();
                        if (!native || ex_idx < 0) return false;
                        auto* holder = new std::shared_ptr<TlsCallbackState>(callback_state);
                        if (SSL_CTX_set_ex_data(native, ex_idx, holder) != 1) {
                            delete holder;
                            return false;
                        }
                        SSL_CTX_set_cert_verify_callback(
                            native, &HostTlsCertVerifyCallback, callback_state.get());
                        return true;
                    };
                } else {
                    return COHAVORA_STATUS_TLS_POLICY_INVALID;
                }
            }
        }

        auto lease = livekit::KernelRuntime::Acquire(runtime_cfg);
        if (!lease) {
            if (callback_state) {
                callback_state->ShutdownAndDrain();
            }
            return COHAVORA_STATUS_INIT_FAILED;
        }

        auto handle = std::make_unique<cohavora_kernel_runtime>();
        handle->lease = std::move(lease);
        handle->tls_callback_state = std::move(callback_state);
        handle->teardown_tracker = std::make_shared<AsyncTeardownTracker>();
        *out_runtime = handle.release();
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_kernel_shutdown(cohavora_kernel_runtime* runtime) {
    try {
        if (!runtime) return;
        std::unique_ptr<cohavora_kernel_runtime> owned(runtime);
        if (owned->teardown_tracker) {
            owned->teardown_tracker->JoinAll();
            owned->teardown_tracker.reset();
        }
        if (owned->tls_callback_state) {
            owned->tls_callback_state->ShutdownAndDrain();
            owned->tls_callback_state.reset();
        }
        owned->lease.reset();
    } catch (...) {
    }
}

cohavora_status cohavora_kernel_set_audio_session_active(
    cohavora_kernel_runtime* runtime,
    uint8_t active) {
    try {
        if (!runtime || !runtime->lease) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        return livekit::WebRTCManager::Instance().SetHostAudioSessionActive(active != 0)
            ? COHAVORA_STATUS_OK
            : COHAVORA_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

int32_t cohavora_kernel_e2ee_backend_available(void) {
    return livekit::IsE2eeMediaBackendAvailable() ? 1 : 0;
}

uint64_t cohavora_kernel_capabilities(void) {
    uint64_t caps = COHAVORA_CAP_VIEWPORT_MEDIA_PLAN |
        COHAVORA_CAP_WHITEBOARD_V1 |
        COHAVORA_CAP_CHAT_ATTACHMENTS |
        COHAVORA_CAP_NATIVE_VIDEO_PUSH;
    if (livekit::IsE2eeMediaBackendAvailable()) {
        caps |= COHAVORA_CAP_E2EE_CONTROLLED_RECOVERY;
    }
    if (livekit::IsPlatformVideoEncoderBackendRegistered("videotoolbox")) {
        caps |= COHAVORA_CAP_HW_VIDEOTOOLBOX;
    }
    if (livekit::IsPlatformVideoEncoderBackendRegistered("ohos_avcodec")) {
        caps |= COHAVORA_CAP_HW_OHOS_AVCODEC;
    }
    caps |= COHAVORA_CAP_SAMPLED_FRAME_TRACE_V1 |
        COHAVORA_CAP_DIRECT_BUFFER_V4 |
        COHAVORA_CAP_FLATBUFFERS_EVENTS_V4;
    return caps;
}

cohavora_status cohavora_kernel_set_video_encoder_preference(const char* preference) {
    try {
        if (IsNullOrEmpty(preference)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const std::string norm = NormalizeAsciiLower(preference);
        if (norm == "auto" || norm == "software") {
            livekit::SetVideoEncoderPreference(norm);
            return COHAVORA_STATUS_OK;
        }
        if (norm == "nvenc" || norm == "qsv") {
#if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__) && !defined(__OHOS__))
            livekit::SetVideoEncoderPreference(norm);
            return COHAVORA_STATUS_OK;
#else
            return COHAVORA_STATUS_UNSUPPORTED;
#endif
        }
        if (norm == "amf") {
#if defined(_WIN32)
            livekit::SetVideoEncoderPreference(norm);
            return COHAVORA_STATUS_OK;
#else
            return COHAVORA_STATUS_UNSUPPORTED;
#endif
        }
        if (norm == "vaapi") {
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
            livekit::SetVideoEncoderPreference(norm);
            return COHAVORA_STATUS_OK;
#else
            return COHAVORA_STATUS_UNSUPPORTED;
#endif
        }
        if (norm == "videotoolbox" || norm == "ohos_avcodec") {
            if (livekit::IsPlatformVideoEncoderBackendRegistered(norm)) {
                livekit::SetVideoEncoderPreference(norm);
                return COHAVORA_STATUS_OK;
            }
            return COHAVORA_STATUS_UNSUPPORTED;
        }
        if (norm == "mediacodec") {
            return COHAVORA_STATUS_UNSUPPORTED;
        }
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_kernel_get_video_encoder_preference(char* out_buf, size_t out_cap) {
    try {
        if (!out_buf || out_cap == 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const std::string pref = livekit::GetVideoEncoderPreference();
        if (pref.size() + 1 > out_cap) {
            return COHAVORA_STATUS_BUFFER_TOO_SMALL;
        }
        std::memcpy(out_buf, pref.c_str(), pref.size() + 1);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_kernel_get_video_encoder_capabilities(
    cohavora_video_encoder_capabilities* out_caps) {
    try {
        if (!HasValidStructSize(out_caps)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::memset(out_caps, 0, sizeof(*out_caps));
        out_caps->struct_size = sizeof(*out_caps);
        const auto caps = livekit::GetVideoEncoderCapabilities();
        out_caps->ready = caps.ready ? 1 : 0;
        out_caps->amf_h264 = caps.amf.h264 ? 1 : 0;
        out_caps->amf_h265 = caps.amf.h265 ? 1 : 0;
        out_caps->nvenc_h264 = caps.nvenc.h264 ? 1 : 0;
        out_caps->nvenc_h265 = caps.nvenc.h265 ? 1 : 0;
        out_caps->qsv_h264 = caps.qsv.h264 ? 1 : 0;
        out_caps->qsv_h265 = caps.qsv.h265 ? 1 : 0;
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
        out_caps->vaapi_h264 = caps.vaapi.h264 ? 1 : 0;
#else
        out_caps->videotoolbox_h264 = caps.videotoolbox.h264 ? 1 : 0;
        out_caps->videotoolbox_h265 = caps.videotoolbox.h265 ? 1 : 0;
        out_caps->ohos_avcodec_h264 = caps.ohos_avcodec.h264 ? 1 : 0;
        out_caps->ohos_avcodec_h265 = caps.ohos_avcodec.h265 ? 1 : 0;
#endif
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_kernel_invalidate_video_encoder_capabilities(void) {
    try {
        livekit::InvalidateVideoEncoderCapabilities();
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_kernel_probe_video_encoder_capabilities(void) {
    try {
        livekit::ProbeVideoEncoderCapabilities();
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_kernel_get_frame_budget_snapshot(
    cohavora_frame_budget_snapshot* out_snapshot) {
    try {
        if (!HasValidStructSize(out_snapshot)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::memset(out_snapshot, 0, sizeof(*out_snapshot));
        out_snapshot->struct_size = sizeof(*out_snapshot);
        const auto& t = GetFrameBudgetTelemetry();
        out_snapshot->active_video_frames = t.active_frames.load(std::memory_order_relaxed);
        out_snapshot->peak_video_frames = t.peak_frames.load(std::memory_order_relaxed);
        out_snapshot->total_video_frames_created =
            t.total_created.load(std::memory_order_relaxed);
        out_snapshot->total_video_frames_released =
            t.total_released.load(std::memory_order_relaxed);
        out_snapshot->active_native_leases =
            t.active_native_leases.load(std::memory_order_relaxed);
        out_snapshot->peak_native_leases =
            t.peak_native_leases.load(std::memory_order_relaxed);
        out_snapshot->total_native_leases =
            t.total_native_leases.load(std::memory_order_relaxed);
        out_snapshot->total_sync_retirements =
            t.total_sync_retirements.load(std::memory_order_relaxed);
        out_snapshot->active_estimated_bytes =
            t.active_estimated_bytes.load(std::memory_order_relaxed);
        out_snapshot->peak_estimated_bytes =
            t.peak_estimated_bytes.load(std::memory_order_relaxed);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_create(
    cohavora_kernel_runtime* runtime,
    const cohavora_room_callbacks* callbacks,
    cohavora_room** out_room) {
    try {
        if (!runtime || !runtime->lease || !out_room) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        *out_room = nullptr;

        if (callbacks && !HasValidStructSize(callbacks)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        auto state = std::make_shared<RoomState>(runtime->lease);
        state->teardown_tracker = runtime->teardown_tracker;
        if (callbacks) {
            state->room_callbacks = *callbacks;
        }
        state->native_room = livekit::Room::Create(state->io_ctx->get_executor(), state->io_ctx);
        if (!state->native_room) {
            return COHAVORA_STATUS_INIT_FAILED;
        }
        state->room_listener = std::make_shared<CAbiRoomListener>(state);
        state->native_room->AddListener(state->room_listener);
        state->StartIoThread();

        auto room_handle = std::make_unique<cohavora_room>();
        room_handle->state = std::move(state);
        *out_room = room_handle.release();
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_prepare_caption_agent(cohavora_room* room) {
    try {
        if (!room || !room->state) return COHAVORA_STATUS_INVALID_ARGUMENT;
        auto state = room->state;
        std::lock_guard lock(state->state_mutex);
        if (state->destroyed || state->connect_in_flight || !state->native_room ||
            state->native_room->retired() ||
            state->native_room->connection_state() != livekit::ConnectionState::Disconnected) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        state->caption_agent = true;
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_publish_agent_caption_ex(
    cohavora_room* room, const char* speaker, const char* track, const char* segment,
    const char* text, const char* language, uint8_t is_final,
    uint8_t is_translated, const char* source_text, const char* source_language) {
    try {
        if (!room || !room->state || IsNullOrEmpty(speaker) || IsNullOrEmpty(segment) ||
            IsNullOrEmpty(text) || std::strlen(text) > 4096 ||
            (source_text && std::strlen(source_text) > 4096)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::shared_ptr<livekit::LocalParticipant> local;
        {
            const auto& state = room->state;
            std::lock_guard lock(state->state_mutex);
            if (!state->caption_agent || state->destroyed || !state->native_room ||
                state->native_room->connection_state() != livekit::ConnectionState::Connected) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            local = state->native_room->local_participant();
        }
        if (!local) return COHAVORA_STATUS_INVALID_STATE;
        const auto attrs = cohavora::caption::RoomAgentAttributes(
            segment, speaker, language ? language : "", track ? track : "", is_final != 0,
            is_translated != 0, (is_translated && source_text) ? source_text : "",
            source_language ? source_language : "");
        (void)local->SendText(text, "lk.transcription", attrs);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

namespace {

struct CohavoraConnectOptionsAbiBaseline {
    uint32_t struct_size;
    const char* url;
    const char* token;
    uint32_t connect_timeout_ms;
    uint8_t auto_subscribe;
    uint8_t allow_insecure_transport;
    uint8_t signaling_only;
    uint8_t reserved_v1_pad;
    uint8_t adaptive_stream;
    uint8_t auto_subscribe_data_track;
    uint8_t has_extended_options;
    uint8_t enable_packet_trailer;
    uint8_t reserved_ext[4];
    const cohavora_rtc_config* rtc_config;
};

static_assert(sizeof(cohavora_connect_options) == sizeof(CohavoraConnectOptionsAbiBaseline),
              "cohavora_connect_options sizeof must remain ABI-frozen");
static_assert(offsetof(cohavora_connect_options, rtc_config) ==
                  offsetof(CohavoraConnectOptionsAbiBaseline, rtc_config),
              "cohavora_connect_options.rtc_config offset must remain ABI-frozen");
static_assert(offsetof(cohavora_connect_options, rtc_config) ==
                  offsetof(cohavora_connect_options, adaptive_stream) + 8u,
              "cohavora_connect_options extended flags block must remain 8 bytes");

} // namespace

cohavora_status cohavora_room_connect_async(
    cohavora_room* room,
    const cohavora_connect_options* options,
    cohavora_completion_fn on_complete,
    void* user_data) {
    try {
        if (!room || !room->state || !options ||
            !HasValidStructSize(options) ||
            IsNullOrEmpty(options->url) || IsNullOrEmpty(options->token)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        std::optional<livekit::RtcConfig> parsed_rtc_config;
        if (options->rtc_config != nullptr) {
            const cohavora_rtc_config* rtc = options->rtc_config;
            if (!HasValidStructSize(rtc) ||
                rtc->ice_server_count > 32u ||
                (rtc->ice_server_count > 0 && rtc->ice_servers == nullptr) ||
                rtc->ice_transport_type < COHAVORA_ICE_TRANSPORT_ALL ||
                rtc->ice_transport_type > COHAVORA_ICE_TRANSPORT_NO_HOST ||
                rtc->continual_gathering_policy < COHAVORA_GATHER_ONCE ||
                rtc->continual_gathering_policy > COHAVORA_GATHER_CONTINUALLY) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            livekit::RtcConfig cfg;
            cfg.ice_transport_type = static_cast<livekit::IceTransportType>(rtc->ice_transport_type);
            cfg.continual_gathering_policy =
                static_cast<livekit::ContinualGatheringPolicy>(rtc->continual_gathering_policy);
            cfg.force_relay = (rtc->force_relay != 0);
            cfg.ice_servers.reserve(rtc->ice_server_count);
            for (uint32_t i = 0; i < rtc->ice_server_count; ++i) {
                const cohavora_ice_server& srv = rtc->ice_servers[i];
                if (!HasValidStructSize(&srv) ||
                    srv.url_count == 0 ||
                    srv.url_count > 16u ||
                    srv.urls == nullptr) {
                    return COHAVORA_STATUS_INVALID_ARGUMENT;
                }
                livekit::IceServer out_srv;
                out_srv.urls.reserve(srv.url_count);
                for (uint32_t u = 0; u < srv.url_count; ++u) {
                    if (IsNullOrEmpty(srv.urls[u]) || std::strlen(srv.urls[u]) > 1024u) {
                        return COHAVORA_STATUS_INVALID_ARGUMENT;
                    }
                    out_srv.urls.emplace_back(srv.urls[u]);
                }
                if (srv.username) out_srv.username = srv.username;
                if (srv.credential) out_srv.password = srv.credential;
                cfg.ice_servers.push_back(std::move(out_srv));
            }
            parsed_rtc_config = std::move(cfg);
        }

        auto state = room->state;
        bool caption_agent = false;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->connect_in_flight ||
                state->disconnect_in_flight || !state->native_room ||
                state->native_room->retired() ||
                state->native_room->connection_state() != livekit::ConnectionState::Disconnected) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            state->connect_in_flight = true;
            caption_agent = state->caption_agent;
        }
        {
            std::lock_guard stats_lock(state->stats_mutex);
            state->stats_baseline.Reset();
            ResetStatsExtras(*state);
        }

        livekit::SignalOptions sig_opts;
        sig_opts.tls_trust_policy = state->runtime_lease->tls_policy();
        sig_opts.auto_subscribe = (options->auto_subscribe != 0);
        sig_opts.allow_insecure_transport = (options->allow_insecure_transport != 0);
        sig_opts.create_webrtc_pc = (options->signaling_only == 0);
        if (options->has_adaptive_stream != 0 ||
            options->has_auto_subscribe_data_track != 0) {
            if (options->has_adaptive_stream != 0) {
                sig_opts.adaptive_stream = (options->adaptive_stream != 0);
            }
            if (options->has_auto_subscribe_data_track != 0) {
                sig_opts.auto_subscribe_data_track =
                    (options->auto_subscribe_data_track != 0);
            }
        } else if (options->has_extended_options != 0) {
            sig_opts.adaptive_stream = (options->adaptive_stream != 0);
            sig_opts.auto_subscribe_data_track = (options->auto_subscribe_data_track != 0);
        }
        if (options->has_enable_packet_trailer != 0) {
            sig_opts.enable_packet_trailer = (options->enable_packet_trailer != 0);
        } else if (options->enable_packet_trailer != 0) {
            sig_opts.enable_packet_trailer = true;
        }
        if (parsed_rtc_config.has_value()) {
            sig_opts.rtc_config = std::move(parsed_rtc_config);
        }
        if (caption_agent) {
            sig_opts.auto_subscribe = false;
            sig_opts.auto_subscribe_data_track = false;
            sig_opts.single_peer_connection = true;
            sig_opts.create_webrtc_pc = true;
            sig_opts.eager_publish_data_channel = true;
        }
        if (options->connect_timeout_ms > 0) {
            sig_opts.connect_timeout = std::chrono::milliseconds(options->connect_timeout_ms);
        }

        std::string url(options->url);
        std::string token(options->token);
        std::weak_ptr<RoomState> weak_state = state;

        asio::co_spawn(
            state->io_ctx->get_executor(),
            [weak_state, url = std::move(url), token = std::move(token),
             sig_opts = std::move(sig_opts), caption_agent, on_complete, user_data]() mutable
                -> asio::awaitable<void> {
                auto owner = weak_state.lock();
                if (!owner) co_return;

                cohavora_status final_status = COHAVORA_STATUS_OK;
                std::string safe_detail = "connected";
                try {
                    co_await owner->native_room->ConnectAsync(
                        std::move(url), std::move(token), std::move(sig_opts));
                    if (caption_agent) {
                        if (auto local = owner->native_room->local_participant()) {
                            local->SetAttribute("lk.agent.state", "listening");
                        }
                    }
                } catch (...) {
                    auto mapped = MapConnectException(std::current_exception());
                    final_status = mapped.first;
                    safe_detail = std::move(mapped.second);
                }

                {
                    std::lock_guard lock(owner->state_mutex);
                    owner->connect_in_flight = false;
                }

                if (final_status != COHAVORA_STATUS_OK) {
                    if (auto ticket = owner->gate->TryEnter()) {
                        const auto on_err = owner->room_callbacks.on_error;
                        void* const err_user = owner->room_callbacks.user_data;
                        if (on_err) {
                            on_err(final_status, safe_detail.c_str(), err_user);
                        }
                    }
                }
                EmitCompletion(owner->gate, on_complete, user_data, final_status, safe_detail.c_str());
            },
            asio::detached);

        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_disconnect_async(
    cohavora_room* room,
    cohavora_completion_fn on_complete,
    void* user_data) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight ||
                !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            state->disconnect_in_flight = true;
        }
        {
            std::lock_guard stats_lock(state->stats_mutex);
            state->stats_baseline.Reset();
            ResetStatsExtras(*state);
        }

        std::weak_ptr<RoomState> weak_state = state;
        asio::co_spawn(
            state->io_ctx->get_executor(),
            [weak_state, on_complete, user_data]() -> asio::awaitable<void> {
                auto owner = weak_state.lock();
                if (!owner) co_return;

                cohavora_status final_status = COHAVORA_STATUS_OK;
                std::string safe_detail = "disconnected";
                try {
                    co_await owner->native_room->DisconnectAsync(
                        livekit::RoomDisconnectReason::UserLeave);
                } catch (...) {
                    final_status = COHAVORA_STATUS_INTERNAL_ERROR;
                    safe_detail = livekit::secure_log::ExceptionSummary("room_disconnect");
                }

                {
                    std::lock_guard lock(owner->state_mutex);
                    owner->disconnect_in_flight = false;
                }

                EmitCompletion(owner->gate, on_complete, user_data, final_status, safe_detail.c_str());
            },
            asio::detached);

        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_visit_participants_v3(
    const cohavora_room* room, cohavora_participant_visitor_v3_fn visit, void* user_data) {
    try {
        if (!room || !room->state || !visit) return COHAVORA_STATUS_INVALID_ARGUMENT;
        const auto state = room->state;
        std::shared_ptr<livekit::Room> native;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight) return COHAVORA_STATUS_INVALID_STATE;
            native = state->native_room;
        }
        auto ticket = state->gate->TryEnter();
        if (!native || !ticket) return COHAVORA_STATUS_INVALID_STATE;
        const auto local = native->local_participant();
        const auto remote = native->remote_participants();
        auto deliver = [&](const auto& participant, bool is_local) {
            if (!participant) return;
            const auto snapshot = participant->SnapshotState();
            const auto name = livekit::ResolveParticipantDisplayName(snapshot);
            const auto kind = MapParticipantKind(snapshot.kind);
            if (!snapshot.identity.empty()) {
                visit(snapshot.identity.c_str(), name.c_str(), is_local ? 1u : 0u, kind, snapshot.sid.c_str(), user_data);
            }
        };
        deliver(local, true);
        for (const auto& [sid, participant] : remote) deliver(participant, false);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

uint8_t cohavora_room_has_remote_participant_v1(
    const cohavora_room* room, const char* participant_identity, const char* participant_sid) {
    try {
        if (!room || !room->state || IsNullOrEmpty(participant_identity) || IsNullOrEmpty(participant_sid)) return 0;
        const auto state = room->state;
        std::shared_ptr<livekit::Room> native;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight) return 0;
            native = state->native_room;
        }
        const auto ticket = state->gate->TryEnter();
        return native && ticket && native->has_remote_participant(participant_identity, participant_sid) ? 1u : 0u;
    } catch (...) {
        return 0;
    }
}

bool livekit::RoomInviteKey::usable() const {
    if (!epoch) return true;
    const auto room = active_room.lock();
    return room && room->connection_state() == livekit::ConnectionState::Connected &&
        epoch->load() == installed && room->room_info().sid == sid;
}

std::unique_ptr<livekit::RoomInviteKey> livekit::CreateRoomInviteKey(const cohavora_room* handle) {
    if (!handle || !handle->state) return {};
    const auto state = handle->state;
    std::shared_ptr<livekit::Room> native;
    {
        std::lock_guard lock(state->state_mutex);
        if (state->destroyed || state->disconnect_in_flight) return {};
        native = state->native_room;
    }
    const auto ticket = state->gate->TryEnter();
    const auto manager = native && ticket ? native->e2ee_manager() : nullptr;
    if (!manager || !manager->enabled() || !manager->key_provider()) return {};
    auto result = std::make_unique<RoomInviteKey>();
    result->epoch = manager->key_provider()->MediaInstallEpoch();
    result->installed = result->epoch->load();
    result->active_room = native;
    result->sid = native->room_info().sid;
    if (result->installed % 2 || result->sid.empty() || !result->usable()) return {};
    struct WipedKey {
        std::vector<uint8_t> bytes;
        ~WipedKey() { if (!bytes.empty()) OPENSSL_cleanse(bytes.data(), bytes.size()); }
    } key{manager->ExportSharedKey()};
    result->exchange = InviteKeyConfirmation::Create(true, key.bytes);
    return result->exchange && result->usable() ? std::move(result) : nullptr;
}

cohavora_status cohavora_room_get_sid(
    const cohavora_room* room,
    char* out_buf,
    size_t out_cap) {
    try {
        if (!room || !room->state || !out_buf || out_cap == 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto state = room->state;
        std::shared_ptr<livekit::Room> native;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight) return COHAVORA_STATUS_INVALID_STATE;
            native = state->native_room;
        }
        auto ticket = state->gate->TryEnter();
        if (!native || !ticket) return COHAVORA_STATUS_INVALID_STATE;
        const std::string sid = native->room_info().sid;
        if (sid.size() + 1 > out_cap) return COHAVORA_STATUS_BUFFER_TOO_SMALL;
        std::memcpy(out_buf, sid.c_str(), sid.size() + 1);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_get_metadata(
    const cohavora_room* room,
    char* out_buf,
    size_t out_cap) {
    try {
        if (!room || !room->state || !out_buf || out_cap == 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto state = room->state;
        std::shared_ptr<livekit::Room> native;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight) return COHAVORA_STATUS_INVALID_STATE;
            native = state->native_room;
        }
        auto ticket = state->gate->TryEnter();
        if (!native || !ticket) return COHAVORA_STATUS_INVALID_STATE;
        const std::string metadata = native->room_info().metadata;
        if (metadata.size() + 1 > out_cap) return COHAVORA_STATUS_BUFFER_TOO_SMALL;
        std::memcpy(out_buf, metadata.c_str(), metadata.size() + 1);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_get_session_generation(
    const cohavora_room* room,
    uint64_t* out_generation) {
    try {
        if (!room || !room->state || !out_generation) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        *out_generation = 0;
        const auto state = room->state;
        std::shared_ptr<livekit::Room> native;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            native = state->native_room;
        }
        auto ticket = state->gate->TryEnter();
        if (!native || !ticket || native->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        *out_generation = native->session_generation();
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_resolve_local_track_sid(
    const cohavora_room* room,
    const char* track_sid,
    char* out_buf,
    size_t out_cap) {
    try {
        if (!room || !room->state || IsNullOrEmpty(track_sid) || !out_buf || out_cap == 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        out_buf[0] = '\0';
        const auto state = room->state;
        std::shared_ptr<livekit::Room> native;
        const std::string query_sid(track_sid);
        std::string mapped_sid;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight) return COHAVORA_STATUS_INVALID_STATE;
            native = state->native_room;
            mapped_sid = ResolveCurrentLocalTrackSidLocked(*state, query_sid);
        }
        auto ticket = state->gate->TryEnter();
        if (!native || !ticket) return COHAVORA_STATUS_INVALID_STATE;
        const auto local = native->local_participant();
        if (!local) return COHAVORA_STATUS_INVALID_STATE;
        auto pub = local->get_publication(mapped_sid);
        if ((!pub || !pub->track()) && mapped_sid != query_sid) {
            pub = local->get_publication(query_sid);
        }
        if (!pub || !pub->track() || pub->sid().empty()) {
            if (native->connection_state() == livekit::ConnectionState::Connected) {
                std::lock_guard lock(state->state_mutex);
                if (!state->destroyed && state->native_room == native) {
                    std::erase_if(state->republished_track_sids, [&](const auto& entry) {
                        return entry.first == query_sid || entry.second == query_sid ||
                            entry.first == mapped_sid || entry.second == mapped_sid;
                    });
                }
            }
            return COHAVORA_STATUS_NOT_FOUND;
        }
        const std::string current_sid = pub->sid();
        if (current_sid.size() + 1 > out_cap) return COHAVORA_STATUS_BUFFER_TOO_SMALL;
        std::memcpy(out_buf, current_sid.c_str(), current_sid.size() + 1);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_connection_state cohavora_room_connection_state(const cohavora_room* room) {
    try {
        if (!room || !room->state || !room->state->native_room) {
            return COHAVORA_CONNECTION_DISCONNECTED;
        }
        return MapConnectionState(room->state->native_room->connection_state());
    } catch (...) {
        return COHAVORA_CONNECTION_DISCONNECTED;
    }
}

void cohavora_room_destroy(cohavora_room* room) {
    cohavora_room_destroy_with_completion(room, nullptr, nullptr);
}

void cohavora_room_destroy_with_completion(cohavora_room* room, void (*closed)(void*), void* context) {
    try {
        if (!room) return;
        std::shared_ptr<cohavora_room> owned(room);
        auto state = owned->state;
        if (!state) return;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed) return;
            state->destroyed = true;
        }
        TeardownRoomState(std::move(owned), std::move(state), closed, context);
    } catch (...) {
    }
}

cohavora_status cohavora_whiteboard_derive_document_id(
    const char* meeting_id,
    const char* room_sid,
    char* out_buf,
    size_t out_cap) {
    try {
        if (!meeting_id || !room_sid || !out_buf || out_cap == 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const std::string doc_id = wb::deriveDocumentId(meeting_id, room_sid);
        if (doc_id.size() + 1 > out_cap) {
            return COHAVORA_STATUS_BUFFER_TOO_SMALL;
        }
        std::memcpy(out_buf, doc_id.c_str(), doc_id.size() + 1);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_whiteboard_configure(
    cohavora_room* room,
    const cohavora_whiteboard_config* config,
    const cohavora_whiteboard_callbacks* callbacks) {
    try {
        if (!room || !room->state || !HasValidStructSize(config) ||
            IsNullOrEmpty(config->document_id) ||
            IsNullOrEmpty(config->local_identity) ||
            IsNullOrEmpty(config->authority_identity)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (callbacks && !HasValidStructSize(callbacks)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }

        wb::SessionConfig session_cfg;
        session_cfg.documentId = config->document_id;
        session_cfg.localIdentity = config->local_identity;
        session_cfg.authorityIdentity = config->authority_identity;
        if (config->tick_interval_ms > 0) {
            session_cfg.tickInterval = std::chrono::milliseconds(config->tick_interval_ms);
        }

        const auto cb = callbacks ? *callbacks : cohavora_whiteboard_callbacks{};
        // Serialize epoch changes and the corresponding posts to the controller strand.
        std::lock_guard lock(state->wb_mutex);
        const bool replace_controller = !state->wb_controller || state->wb_controller->retired() ||
            state->wb_document_id != session_cfg.documentId ||
            state->wb_local_identity != session_cfg.localIdentity;
        const auto binding = state->gate->BeginWhiteboardEpoch(replace_controller);
        if (replace_controller) {
            if (state->wb_listener) state->native_room->RemoveListener(state->wb_listener);
            if (state->wb_controller) state->wb_controller->Retire();
            state->wb_strand = asio::make_strand(*state->io_ctx);
            state->wb_controller = std::make_shared<wb::SessionController>(*state->wb_strand);
            state->wb_listener = std::make_shared<wb::RoomWhiteboardListener>(state->wb_controller);
            state->native_room->AddListener(state->wb_listener);
        }
        state->wb_document_id = session_cfg.documentId;
        state->wb_local_identity = session_cfg.localIdentity;
        const std::string doc_id_copy = session_cfg.documentId;
        std::weak_ptr<RoomState> weak_state = state;

        state->wb_controller->ConfigureForRoom(
            std::move(session_cfg),
            state->native_room,
            [weak_state, binding, doc_id_copy, cb](wb::Projection projection) {
                auto owner = weak_state.lock();
                if (!owner) return;
                if (!owner->gate->PublishWhiteboardPolicy(
                        binding, {projection.locked, projection.writersOpen}) || !cb.on_projection) return;

                std::string active_page_id;
                std::uint64_t active_page_epoch = 0;
                std::uint64_t interaction_epoch = 0;
                if (!projection.snapshot.empty()) {
                    if (auto doc = wb::Document::fromJson(projection.snapshot)) {
                        const auto ctx = doc->context();
                        active_page_id = ctx.pageId;
                        active_page_epoch = ctx.pageEpoch;
                        interaction_epoch = ctx.interactionEpoch;
                    }
                }

                cohavora_whiteboard_projection c_proj{};
                c_proj.struct_size = sizeof(c_proj);
                c_proj.sequence = projection.sequence;
                c_proj.state = static_cast<int32_t>(MapWhiteboardState(projection.state));
                c_proj.can_edit = projection.canEdit ? 1 : 0;
                c_proj.can_admin = projection.canAdmin ? 1 : 0;
                c_proj.has_content = projection.hasContent ? 1 : 0;
                c_proj.document_id = doc_id_copy.c_str();
                c_proj.local_identity = projection.localIdentity.c_str();
                c_proj.authority_identity = projection.authorityIdentity.c_str();
                c_proj.active_page_id = active_page_id.c_str();
                c_proj.active_page_epoch = active_page_epoch;
                c_proj.interaction_epoch = interaction_epoch;
                c_proj.snapshot_json = projection.snapshot.c_str();
                c_proj.snapshot_json_len = projection.snapshot.size();
                c_proj.locked = projection.locked ? 1 : 0;
                c_proj.writers_open = projection.writersOpen ? 1 : 0;
                // The observer may have changed while parsing the snapshot.
                auto ticket = owner->gate->TryEnter(binding.observer, true);
                if (!ticket) return;
                cb.on_projection(&c_proj, cb.user_data);
            },
            [weak_state, binding, cb](const std::string& command_id) {
                auto owner = weak_state.lock();
                if (!owner) return;
                auto ticket = owner->gate->TryEnter(binding.observer, true);
                if (!ticket) return;

                if (cb.on_command_rejected) {
                    cb.on_command_rejected(command_id.c_str(), cb.user_data);
                }
            });

        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_whiteboard_submit_stroke(
    cohavora_room* room,
    const cohavora_whiteboard_stroke* stroke) {
    try {
        if (!room || !room->state || !HasValidStructSize(stroke) ||
            IsNullOrEmpty(stroke->command_id) ||
            IsNullOrEmpty(stroke->object_id) ||
            IsNullOrEmpty(stroke->page_id) ||
            !stroke->points || stroke->point_count == 0 ||
            stroke->point_count > wb::Document::MaxStrokePoints) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (stroke->width < 0.0 || !std::isfinite(stroke->width)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        std::shared_ptr<wb::SessionController> controller;
        std::string document_id;
        std::string local_identity;
        {
            std::lock_guard lock(room->state->state_mutex);
            if (room->state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        {
            std::lock_guard lock(room->state->wb_mutex);
            controller = room->state->wb_controller;
            document_id = room->state->wb_document_id;
            local_identity = room->state->wb_local_identity;
        }
        if (!controller || controller->retired() || document_id.empty() || local_identity.empty()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        wb::Command cmd;
        cmd.id = stroke->command_id;
        cmd.actor = local_identity;
        cmd.context.documentId = std::move(document_id);
        cmd.context.pageId = stroke->page_id;
        cmd.context.pageEpoch = stroke->page_epoch;
        cmd.context.interactionEpoch = stroke->interaction_epoch;
        cmd.kind = wb::CommandKind::Add;
        cmd.object.id = stroke->object_id;
        cmd.object.author = std::move(local_identity);
        cmd.object.kind = wb::ObjectKind::Pen;
        cmd.object.color = stroke->color_argb & UINT32_C(0x00ffffff);
        cmd.object.width = (stroke->width > 0.0) ? stroke->width : 4.0;
        cmd.object.points.reserve(stroke->point_count);
        for (size_t i = 0; i < stroke->point_count; ++i) {
            const auto& pt = stroke->points[i];
            if (!std::isfinite(pt.x) || !std::isfinite(pt.y)) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            cmd.object.points.push_back(wb::Point{pt.x, pt.y});
        }

        controller->Propose(std::move(cmd));
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_whiteboard_submit_command(
    cohavora_room* room,
    const cohavora_whiteboard_command* command) {
    try {
        if (!room || !room->state || !HasValidStructSize(command) ||
            IsNullOrEmpty(command->command_id) ||
            IsNullOrEmpty(command->page_id)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto parsed_cmd = ParseWhiteboardCommandKind(command->command_kind);
        if (!parsed_cmd) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        std::shared_ptr<wb::SessionController> controller;
        std::string document_id;
        std::string local_identity;
        {
            std::lock_guard lock(room->state->state_mutex);
            if (room->state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        {
            std::lock_guard lock(room->state->wb_mutex);
            controller = room->state->wb_controller;
            document_id = room->state->wb_document_id;
            local_identity = room->state->wb_local_identity;
        }
        if (!controller || controller->retired() || document_id.empty() || local_identity.empty()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        wb::Command cmd;
        cmd.id = command->command_id;
        cmd.actor = local_identity;
        cmd.context.documentId = std::move(document_id);
        cmd.context.pageId = command->page_id;
        cmd.context.pageEpoch = command->page_epoch;
        cmd.context.interactionEpoch = command->interaction_epoch;
        cmd.kind = *parsed_cmd;

        if (*parsed_cmd == wb::CommandKind::Add) {
            if (IsNullOrEmpty(command->object_id) ||
                !command->points || command->point_count == 0 ||
                command->point_count > wb::Document::MaxStrokePoints ||
                command->width < 0.0 || !std::isfinite(command->width)) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            const auto parsed_obj = ParseWhiteboardObjectKind(command->object_kind);
            if (!parsed_obj) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            cmd.object.id = command->object_id;
            cmd.object.author = std::move(local_identity);
            cmd.object.kind = *parsed_obj;
            cmd.object.color = command->color_argb & UINT32_C(0x00ffffff);
            cmd.object.width = (command->width > 0.0) ? command->width : 4.0;
            cmd.object.fontSize = (std::isfinite(command->font_size) &&
                                   command->font_size >= 8.0 &&
                                   command->font_size <= 96.0)
                ? command->font_size
                : 28.0;
            if (*parsed_obj == wb::ObjectKind::Text) {
                if (IsNullOrEmpty(command->text)) {
                    return COHAVORA_STATUS_INVALID_ARGUMENT;
                }
                cmd.object.text = command->text;
            }
            cmd.object.points.reserve(command->point_count);
            for (size_t i = 0; i < command->point_count; ++i) {
                const auto& pt = command->points[i];
                if (!std::isfinite(pt.x) || !std::isfinite(pt.y)) {
                    return COHAVORA_STATUS_INVALID_ARGUMENT;
                }
                cmd.object.points.push_back(wb::Point{pt.x, pt.y});
            }
        } else if (*parsed_cmd == wb::CommandKind::Erase ||
                   *parsed_cmd == wb::CommandKind::Redo ||
                   *parsed_cmd == wb::CommandKind::AddPage ||
                   *parsed_cmd == wb::CommandKind::SelectPage) {
            if (IsNullOrEmpty(command->target_id)) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            cmd.target = command->target_id;
        }

        controller->Propose(std::move(cmd));
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_whiteboard_set_locked(cohavora_room* room, int32_t locked) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::shared_ptr<wb::SessionController> controller;
        {
            std::lock_guard lock(room->state->state_mutex);
            if (room->state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        {
            std::lock_guard lock(room->state->wb_mutex);
            controller = room->state->wb_controller;
        }
        if (!controller || controller->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        controller->SetLocked(locked != 0);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_whiteboard_set_writers_open(cohavora_room* room, int32_t open) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::shared_ptr<wb::SessionController> controller;
        {
            std::lock_guard lock(room->state->state_mutex);
            if (room->state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        {
            std::lock_guard lock(room->state->wb_mutex);
            controller = room->state->wb_controller;
        }
        if (!controller || controller->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        controller->SetWriters(open != 0, {});
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_whiteboard_get_policy(
    const cohavora_room* room,
    uint8_t* out_locked,
    uint8_t* out_writers_open) {
    try {
        if (!room || !room->state || (!out_locked && !out_writers_open)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        {
            std::lock_guard lock(room->state->state_mutex);
            if (room->state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        const auto policy = room->state->gate->GetWhiteboardPolicy();
        if (out_locked) *out_locked = policy.locked ? 1 : 0;
        if (out_writers_open) *out_writers_open = policy.writers_open ? 1 : 0;
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_room_whiteboard_retire(cohavora_room* room) {
    try {
        if (!room || !room->state) return;
        RetireWhiteboardOnState(*room->state);
    } catch (...) {
    }
}

static cohavora_status ConfigureRemoteMediaPlan(
    cohavora_room* room,
    const cohavora_remote_media_plan_config* config,
    const cohavora_remote_media_callbacks* callbacks,
    decltype(cohavora_remote_media_callbacks_v2::on_catalog_changed) catalog_v2) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (config && !HasValidStructSize(config)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (callbacks && !HasValidStructSize(callbacks)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        auto state = room->state;
        std::shared_ptr<livekit::Room> native;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->connect_in_flight ||
                state->disconnect_in_flight || !state->native_room ||
                state->native_room->retired() ||
                state->native_room->connection_state() !=
                    livekit::ConnectionState::Disconnected) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            native = state->native_room;
        }

        livekit::VideoDemandPolicyConfig policy_cfg{};
        std::chrono::milliseconds coalesce_window{15};
        if (config) {
            if (config->video_budget > 0) {
                policy_cfg.video_budget = std::min<uint32_t>(
                    config->video_budget, livekit::kMaximumRemoteVideoTracks);
            }
            if (config->default_grid_page_size > 0) {
                policy_cfg.default_grid_page_size = config->default_grid_page_size;
            }
            if (config->sidebar_limit > 0) {
                policy_cfg.sidebar_limit = std::min<uint32_t>(
                    config->sidebar_limit, livekit::kMaximumRemoteVideoTracks);
            }
            if (config->coalesce_window_ms > 0) {
                coalesce_window = std::chrono::milliseconds(config->coalesce_window_ms);
            }
        }
        const auto cb = callbacks ? *callbacks : cohavora_remote_media_callbacks{};

        std::shared_ptr<RemoteMediaPlanController> old_controller;
        std::shared_ptr<livekit::RoomListener> old_listener;
        std::optional<asio::any_io_executor> old_strand;
        {
            std::lock_guard lock(state->media_plan_mutex);
            state->gate->CloseMediaPlanEpoch();
            old_controller = std::move(state->media_plan_controller);
            old_listener = std::move(state->media_plan_listener);
            old_strand = std::move(state->media_plan_strand);
        }
        if (native) {
            native->SetRemoteMediaRecoveryHandler({});
            if (old_listener) {
                native->RemoveListener(old_listener);
            }
        }
        if (old_controller) {
            old_controller->Retire();
            const bool on_io_thread =
                state->io_thread.joinable() &&
                std::this_thread::get_id() == state->io_thread.get_id();
            if (old_strand && !on_io_thread) {
                std::promise<void> barrier;
                auto future = barrier.get_future();
                asio::post(*old_strand, [&] { barrier.set_value(); });
                future.wait();
            }
        }

        std::shared_ptr<RemoteMediaPlanController> created;
        {
            std::lock_guard lock(state->media_plan_mutex);
            const auto epoch = state->gate->BeginMediaPlanEpoch();
            auto strand = asio::make_strand(*state->io_ctx);
            created = std::make_shared<RemoteMediaPlanController>(
                state, strand, policy_cfg, coalesce_window, epoch, cb, catalog_v2);
            auto listener = std::make_shared<CAbiDemandRoomListener>(created);
            state->media_plan_strand = strand;
            state->media_plan_controller = created;
            state->media_plan_listener = listener;
            native->AddListener(listener);
            native->SetRemoteMediaRecoveryHandler(
                [weak_ctrl = std::weak_ptr<RemoteMediaPlanController>(created)](
                    const livekit::RemoteMediaRecoveryRequest& request) {
                    if (auto ctrl = weak_ctrl.lock()) {
                        ctrl->RequestRecovery(request);
                    }
                });
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_configure_remote_media_plan(
    cohavora_room* room, const cohavora_remote_media_plan_config* config,
    const cohavora_remote_media_callbacks* callbacks) {
    return ConfigureRemoteMediaPlan(room, config, callbacks, nullptr);
}

cohavora_status cohavora_room_configure_remote_media_plan_v2(
    cohavora_room* room, const cohavora_remote_media_plan_config* config,
    const cohavora_remote_media_callbacks_v2* callbacks) {
    if (!callbacks) return ConfigureRemoteMediaPlan(room, config, nullptr, nullptr);
    if (!HasValidStructSize(callbacks)) return COHAVORA_STATUS_INVALID_ARGUMENT;
    const cohavora_remote_media_callbacks common{
        sizeof(cohavora_remote_media_callbacks), callbacks->user_data, callbacks->on_plan_applied, nullptr};
    return ConfigureRemoteMediaPlan(room, config, &common, callbacks->on_catalog_changed);
}

cohavora_status cohavora_room_update_remote_media_plan_budget(
    cohavora_room* room,
    uint32_t video_budget,
    uint32_t default_grid_page_size,
    uint32_t sidebar_limit) {
    try {
        if (!room || !room->state || video_budget == 0u ||
            default_grid_page_size == 0u || sidebar_limit == 0u) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight ||
                !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        std::shared_ptr<RemoteMediaPlanController> controller;
        {
            std::lock_guard lock(state->media_plan_mutex);
            controller = state->media_plan_controller;
        }
        if (!controller || controller->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        controller->UpdateBudget(
            std::min<uint32_t>(video_budget, livekit::kMaximumRemoteVideoTracks),
            default_grid_page_size,
            std::min<uint32_t>(sidebar_limit, livekit::kMaximumRemoteVideoTracks));
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_submit_viewport_intent(
    cohavora_room* room,
    const cohavora_viewport_intent* intent) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto copied = ValidateAndCopyViewportIntent(intent);
        if (!copied) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight ||
                !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        std::shared_ptr<RemoteMediaPlanController> controller;
        {
            std::lock_guard lock(state->media_plan_mutex);
            controller = state->media_plan_controller;
        }
        if (!controller || controller->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        controller->SubmitViewportIntent(std::move(*copied));
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_get_remote_media_plan_status(
    const cohavora_room* room,
    cohavora_remote_media_plan_result* out_result) {
    try {
        if (!room || !room->state || !HasValidStructSize(out_result)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        std::shared_ptr<RemoteMediaPlanController> controller;
        {
            std::lock_guard lock(state->media_plan_mutex);
            controller = state->media_plan_controller;
        }
        if (!controller || controller->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        const auto summary = controller->ReadSummary();
        std::memset(out_result, 0, sizeof(*out_result));
        out_result->struct_size = sizeof(*out_result);
        out_result->native_room_generation = summary.native_room_generation;
        out_result->catalog_revision = summary.catalog_revision;
        out_result->policy_revision = summary.policy_revision;
        out_result->view_revision = summary.view_revision;
        out_result->page = summary.page;
        out_result->page_count = summary.page_count;
        out_result->effective_mode = summary.effective_mode;
        out_result->accepted = summary.accepted;
        out_result->pending_reconnect = summary.pending_reconnect;
        out_result->pending_send = summary.pending_send;
        out_result->rejection_reason = summary.rejection_reason;
        out_result->selected_video = nullptr;
        out_result->selected_video_count = summary.selected_video_count;
        out_result->selected_audio_count = summary.selected_audio_count;
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

namespace {

constexpr auto kStatsWindowLifetime = std::chrono::seconds(10);
constexpr std::size_t kMaxAudioJbBaselineStreams = 64;

cohavora_qos_tier ComputeUnifiedQosTier(double rtt_ms, double loss_pct) noexcept {
    const bool has_rtt = std::isfinite(rtt_ms) && rtt_ms >= 0.0;
    const bool has_loss = std::isfinite(loss_pct) && loss_pct >= 0.0;
    if (!has_rtt && !has_loss) {
        return COHAVORA_QOS_TIER_UNKNOWN;
    }
    const double eff_rtt = has_rtt ? rtt_ms : 0.0;
    const double eff_loss = has_loss ? loss_pct : 0.0;
    if (eff_rtt > 600.0 || eff_loss >= 15.0) return COHAVORA_QOS_TIER_CRITICAL;
    if (eff_rtt > 350.0 || eff_loss >= 8.0) return COHAVORA_QOS_TIER_POOR;
    if (eff_rtt > 180.0 || eff_loss >= 3.0) return COHAVORA_QOS_TIER_FAIR;
    if (eff_rtt > 80.0 || eff_loss >= 1.0) return COHAVORA_QOS_TIER_GOOD;
    return COHAVORA_QOS_TIER_EXCELLENT;
}

struct StatsAggregationMeta {
    int64_t native_timestamp_ms = 0;
    bool has_inbound_pkts = false;
    bool has_inbound_lost = false;
    double max_remote_fraction_lost = -1.0;
    bool has_audio_samples = false;
    double video_recv_fps = -1.0;
    std::string video_encoder_impl;
    std::string video_decoder_impl;
    std::unordered_map<std::string, cohavora::kernel_c_detail::AudioJbBaseline> audio_jb_streams;
};

StatsAggregationMeta FillBaseRoomStatsSnapshot(
    const livekit::RoomStatsReport& report,
    cohavora_room_stats_snapshot& out_stats) {
    StatsAggregationMeta meta;
    std::memset(&out_stats, 0, sizeof(out_stats));
    out_stats.struct_size = sizeof(out_stats);
    out_stats.timestamp_ms = report.timestamp_ms;
    out_stats.rtt_ms = -1.0;
    out_stats.jitter_ms = -1.0;
    out_stats.packet_loss_percent = -1.0;
    out_stats.available_outgoing_bitrate_bps =
        (std::isfinite(report.available_outgoing_bitrate) && report.available_outgoing_bitrate > 0.0)
            ? report.available_outgoing_bitrate
            : -1.0;
    out_stats.audio_jitter_buffer_delay_ms = -1.0;
    out_stats.total_bytes_sent = report.total_bytes_sent;
    out_stats.total_bytes_received = report.total_bytes_received;
    out_stats.peer_connection_count = report.actual_peer_connection_count;
    out_stats.successful_peer_connection_count = report.successful_peer_connection_count;

    const auto has_explicit_zero_rtt = [&](livekit::StatsReport::PeerRole target) {
        for (const auto& sr : report.reports) {
            if (sr.peer_role != livekit::StatsReport::PeerRole::Shared && sr.peer_role != target) {
                continue;
            }
            for (const auto& cp : sr.candidate_pairs) {
                if (cp.current_pair && cp.current_round_trip_time_available &&
                    cp.current_round_trip_time == 0.0) {
                    return true;
                }
            }
        }
        return false;
    };

    if (std::isfinite(report.publisher_rtt_ms) &&
        (report.publisher_rtt_ms > 0.0 ||
         (report.publisher_rtt_ms == 0.0 &&
          has_explicit_zero_rtt(livekit::StatsReport::PeerRole::Publisher)))) {
        out_stats.rtt_ms = report.publisher_rtt_ms;
    } else if (std::isfinite(report.subscriber_rtt_ms) &&
               (report.subscriber_rtt_ms > 0.0 ||
                (report.subscriber_rtt_ms == 0.0 &&
                 has_explicit_zero_rtt(livekit::StatsReport::PeerRole::Subscriber)))) {
        out_stats.rtt_ms = report.subscriber_rtt_ms;
    }

    uint64_t best_send_pixels = 0;
    double best_send_fps = -1.0;
    uint64_t best_recv_pixels = 0;
    double best_recv_fps = -1.0;
    bool has_audio_jb = false;
    bool has_audio_concealed = false;
    bool has_audio_total = false;

    for (std::size_t pc = 0; pc < report.reports.size(); ++pc) {
        const auto& sr = report.reports[pc];
        if (sr.timestamp_ms > meta.native_timestamp_ms) {
            meta.native_timestamp_ms = sr.timestamp_ms;
        }
        if (out_stats.rtt_ms < 0.0) {
            for (const auto& ri : sr.remote_inbound_rtp) {
                if (ri.round_trip_time_available &&
                    std::isfinite(ri.round_trip_time) &&
                    ri.round_trip_time >= 0.0) {
                    out_stats.rtt_ms = ri.round_trip_time * 1000.0;
                    break;
                }
            }
        }
        for (const auto& ri : sr.remote_inbound_rtp) {
            if (ri.fraction_lost_available &&
                std::isfinite(ri.fraction_lost) &&
                ri.fraction_lost >= 0.0) {
                meta.max_remote_fraction_lost =
                    std::max(meta.max_remote_fraction_lost, ri.fraction_lost);
            }
        }

        if (out_stats.transport_protocol[0] == '\0') {
            for (const auto& cp : sr.candidate_pairs) {
                if (!cp.current_pair) continue;
                std::string proto;
                for (const auto& ic : sr.ice_candidates) {
                    if (ic.id == cp.local_candidate_id) {
                        if (ic.candidate_type_available && ic.candidate_type == "relay") {
                            proto = "relay";
                        } else if (ic.protocol_available && !ic.protocol.empty()) {
                            proto = ic.protocol;
                        }
                        break;
                    }
                }
                if (!proto.empty()) {
                    CopyAsciiTruncated(out_stats.transport_protocol, sizeof(out_stats.transport_protocol), proto);
                    break;
                }
            }
        }

        for (const auto& ob : sr.outbound_rtp) {
            if (ob.packets_sent_available) {
                out_stats.outbound_packets_sent += ob.packets_sent;
            }
            if (ob.retransmitted_packets_sent_available) {
                out_stats.retransmitted_packets_sent += ob.retransmitted_packets_sent;
            }
            if (ob.kind == "video") {
                const uint64_t pixels = (ob.frame_width_available && ob.frame_height_available)
                    ? static_cast<uint64_t>(ob.frame_width) * ob.frame_height
                    : 0u;
                const double fps = (ob.frames_per_second_available &&
                    std::isfinite(ob.frames_per_second) && ob.frames_per_second >= 0.0)
                    ? ob.frames_per_second
                    : -1.0;
                if (pixels > best_send_pixels ||
                    (pixels == best_send_pixels &&
                     (fps > best_send_fps ||
                      (fps == best_send_fps && pixels == 0 && out_stats.video_send_codec[0] == '\0')))) {
                    best_send_pixels = pixels;
                    best_send_fps = fps;
                    out_stats.video_send_width = ob.frame_width_available ? ob.frame_width : 0u;
                    out_stats.video_send_height = ob.frame_height_available ? ob.frame_height : 0u;
                    out_stats.video_send_fps = fps >= 0.0 ? fps : 0.0;
                    if (ob.power_efficient_encoder_available) {
                        out_stats.power_efficient_encoder = ob.power_efficient_encoder ? 1 : 0;
                    }
                    if (ob.encoder_implementation_available) {
                        meta.video_encoder_impl = ob.encoder_implementation;
                        CopyAsciiTruncated(out_stats.video_encoder_impl, sizeof(out_stats.video_encoder_impl), ob.encoder_implementation);
                    }
                    if (ob.quality_limitation_reason_available) {
                        CopyAsciiTruncated(out_stats.quality_limitation_reason, sizeof(out_stats.quality_limitation_reason), ob.quality_limitation_reason);
                    }
                    if (ob.codec_id_available) {
                        const auto cname = ExtractCodecShortName(sr.codecs, ob.codec_id);
                        if (!cname.empty()) {
                            CopyAsciiTruncated(out_stats.video_send_codec, sizeof(out_stats.video_send_codec), cname);
                        }
                    }
                }
            } else if (ob.kind == "audio" && out_stats.audio_codec[0] == '\0' && ob.codec_id_available) {
                const auto cname = ExtractCodecShortName(sr.codecs, ob.codec_id);
                if (!cname.empty()) {
                    CopyAsciiTruncated(out_stats.audio_codec, sizeof(out_stats.audio_codec), cname);
                }
            }
        }

        const auto peer_prefix = "audio/" + sr.PeerKey(pc) + "/";
        for (const auto& ib : sr.inbound_rtp) {
            if (ib.packets_received_available) {
                out_stats.inbound_packets_received += ib.packets_received;
                meta.has_inbound_pkts = true;
            }
            if (ib.packets_lost_available && ib.packets_lost >= 0) {
                out_stats.inbound_packets_lost += ib.packets_lost;
                meta.has_inbound_lost = true;
            }
            if (ib.jitter_available && std::isfinite(ib.jitter) && ib.jitter >= 0.0) {
                out_stats.jitter_ms = std::max(out_stats.jitter_ms, ib.jitter * 1000.0);
            }
            if (ib.kind == "video") {
                if (ib.freeze_count_available) {
                    out_stats.video_freeze_count += ib.freeze_count;
                }
                if (ib.frames_dropped_available) {
                    out_stats.video_frames_dropped += ib.frames_dropped;
                }
                const uint64_t pixels = (ib.frame_width_available && ib.frame_height_available)
                    ? static_cast<uint64_t>(ib.frame_width) * ib.frame_height
                    : 0u;
                const double fps = (ib.frames_per_second_available &&
                    std::isfinite(ib.frames_per_second) && ib.frames_per_second >= 0.0)
                    ? ib.frames_per_second
                    : -1.0;
                if (pixels > best_recv_pixels ||
                    (pixels == best_recv_pixels &&
                     (fps > best_recv_fps ||
                      (fps == best_recv_fps && pixels == 0 && out_stats.video_recv_codec[0] == '\0')))) {
                    best_recv_pixels = pixels;
                    best_recv_fps = fps;
                    out_stats.video_recv_width = ib.frame_width_available ? ib.frame_width : 0u;
                    out_stats.video_recv_height = ib.frame_height_available ? ib.frame_height : 0u;
                    out_stats.video_recv_fps = fps >= 0.0 ? fps : 0.0;
                    if (ib.power_efficient_decoder_available) {
                        out_stats.power_efficient_decoder = ib.power_efficient_decoder ? 1 : 0;
                    }
                    if (ib.decoder_implementation_available) {
                        meta.video_decoder_impl = ib.decoder_implementation;
                        CopyAsciiTruncated(out_stats.video_decoder_impl, sizeof(out_stats.video_decoder_impl), ib.decoder_implementation);
                    }
                    if (ib.codec_id_available) {
                        const auto cname = ExtractCodecShortName(sr.codecs, ib.codec_id);
                        if (!cname.empty()) {
                            CopyAsciiTruncated(out_stats.video_recv_codec, sizeof(out_stats.video_recv_codec), cname);
                        }
                    }
                }
            } else if (ib.kind == "audio") {
                if (out_stats.audio_codec[0] == '\0' && ib.codec_id_available) {
                    const auto cname = ExtractCodecShortName(sr.codecs, ib.codec_id);
                    if (!cname.empty()) {
                        CopyAsciiTruncated(out_stats.audio_codec, sizeof(out_stats.audio_codec), cname);
                    }
                }
                if (ib.jitter_buffer_delay_available &&
                    ib.jitter_buffer_emitted_count_available &&
                    std::isfinite(ib.jitter_buffer_delay) &&
                    ib.jitter_buffer_delay >= 0.0) {
                    if (!has_audio_jb && ib.jitter_buffer_emitted_count > 0) {
                        out_stats.audio_jitter_buffer_delay_ms =
                            (ib.jitter_buffer_delay / static_cast<double>(ib.jitter_buffer_emitted_count)) * 1000.0;
                        has_audio_jb = true;
                    }
                    if (meta.audio_jb_streams.size() < kMaxAudioJbBaselineStreams) {
                        meta.audio_jb_streams.emplace(
                            peer_prefix + ib.id,
                            cohavora::kernel_c_detail::AudioJbBaseline{
                                ib.jitter_buffer_delay,
                                ib.jitter_buffer_emitted_count});
                    }
                }
                if (ib.concealed_samples_available) {
                    out_stats.audio_concealed_samples += ib.concealed_samples;
                    has_audio_concealed = true;
                }
                if (ib.total_samples_received_available) {
                    out_stats.audio_total_samples += ib.total_samples_received;
                    has_audio_total = true;
                }
            }
        }
    }

    meta.has_audio_samples = has_audio_concealed && has_audio_total;
    meta.video_recv_fps = best_recv_fps;

    if (meta.has_inbound_pkts && meta.has_inbound_lost) {
        const uint64_t total_expected =
            out_stats.inbound_packets_received + static_cast<uint64_t>(out_stats.inbound_packets_lost);
        if (total_expected > 0) {
            out_stats.packet_loss_percent = std::clamp(
                (static_cast<double>(out_stats.inbound_packets_lost) * 100.0) / static_cast<double>(total_expected),
                0.0,
                100.0);
        }
    } else if (meta.max_remote_fraction_lost >= 0.0) {
        out_stats.packet_loss_percent = std::clamp(meta.max_remote_fraction_lost * 100.0, 0.0, 100.0);
    }
    return meta;
}

void PopulateRoomStatsSnapshotV2(
    cohavora::kernel_c_detail::RoomState& state,
    uint64_t generation,
    const livekit::RoomStatsReport& report,
    std::chrono::steady_clock::time_point steady_now,
    cohavora_room_stats_snapshot_v2& out_stats) {
    std::memset(&out_stats, 0, sizeof(out_stats));
    out_stats.struct_size = sizeof(out_stats);
    out_stats.uplink_kbps = -1.0;
    out_stats.downlink_kbps = -1.0;
    out_stats.window_packet_loss_percent = -1.0;
    out_stats.window_audio_jitter_buffer_delay_ms = -1.0;
    out_stats.window_audio_concealment_percent = -1.0;
    out_stats.quality_tier = static_cast<uint8_t>(COHAVORA_QOS_TIER_UNKNOWN);

    auto meta = FillBaseRoomStatsSnapshot(report, out_stats.base);
    CopyAsciiTruncated(out_stats.video_encoder_impl, sizeof(out_stats.video_encoder_impl), meta.video_encoder_impl);
    CopyAsciiTruncated(out_stats.video_decoder_impl, sizeof(out_stats.video_decoder_impl), meta.video_decoder_impl);
    const auto& base = out_stats.base;
    out_stats.native_timestamp_ms = meta.native_timestamp_ms;
    out_stats.monotonic_sampled_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(steady_now.time_since_epoch()).count();

    const bool has_inbound_pair = meta.has_inbound_pkts && meta.has_inbound_lost;
    const double remote_loss_fallback = (!has_inbound_pair && meta.max_remote_fraction_lost >= 0.0)
        ? std::clamp(meta.max_remote_fraction_lost * 100.0, 0.0, 100.0)
        : -1.0;

    std::lock_guard stats_lock(state.stats_mutex);
    auto& baseline = state.stats_baseline;

    if (baseline.initialized &&
        (baseline.generation != generation ||
         steady_now < baseline.observed_at)) {
        baseline.Reset();
        ResetStatsExtras(state);
    }

    const bool cached_report = baseline.initialized &&
        out_stats.native_timestamp_ms > 0 &&
        baseline.native_timestamp_ms > 0 &&
        out_stats.native_timestamp_ms == baseline.native_timestamp_ms;

    if (cached_report) {
        out_stats.stats_cached_report = 1u;
        if (baseline.has_last_window &&
            steady_now >= baseline.last_fresh_window_at &&
            steady_now - baseline.last_fresh_window_at <= kStatsWindowLifetime) {
            out_stats.window_ready = 1u;
            out_stats.uplink_kbps = baseline.last_uplink_kbps;
            out_stats.downlink_kbps = baseline.last_downlink_kbps;
            out_stats.window_packet_loss_percent = baseline.last_window_loss_pct;
            out_stats.window_audio_jitter_buffer_delay_ms = baseline.last_window_audio_jb_ms;
            out_stats.window_audio_concealment_percent = baseline.last_window_audio_concealment_pct;
        } else if (remote_loss_fallback >= 0.0) {
            out_stats.window_packet_loss_percent = remote_loss_fallback;
        }
        out_stats.quality_tier = static_cast<uint8_t>(ComputeUnifiedQosTier(
            base.rtt_ms, out_stats.window_packet_loss_percent));
        return;
    }

    if (baseline.initialized &&
        steady_now - baseline.observed_at > kStatsWindowLifetime) {
        baseline.Reset();
        ResetStatsExtras(state);
    }

    double elapsed_sec = -1.0;
    if (baseline.initialized) {
        if (out_stats.native_timestamp_ms > 0 && baseline.native_timestamp_ms > 0) {
            elapsed_sec = static_cast<double>(out_stats.native_timestamp_ms - baseline.native_timestamp_ms) / 1000.0;
        } else {
            elapsed_sec = std::chrono::duration<double>(steady_now - baseline.observed_at).count();
        }
    }

    const double max_window_sec =
        std::chrono::duration<double>(kStatsWindowLifetime).count();
    if (!baseline.initialized || elapsed_sec <= 0.0 || elapsed_sec > max_window_sec) {
        if (remote_loss_fallback >= 0.0) {
            out_stats.window_packet_loss_percent = remote_loss_fallback;
        }
        baseline.has_last_window = false;
        baseline.last_uplink_kbps = -1.0;
        baseline.last_downlink_kbps = -1.0;
        baseline.last_window_loss_pct = -1.0;
        baseline.last_window_audio_jb_ms = -1.0;
        baseline.last_window_audio_concealment_pct = -1.0;
    } else {
        if (elapsed_sec > 0.05) {
            if (base.total_bytes_sent >= baseline.bytes_sent) {
                out_stats.uplink_kbps =
                    (static_cast<double>(base.total_bytes_sent - baseline.bytes_sent) * 8.0) / elapsed_sec / 1000.0;
            }
            if (base.total_bytes_received >= baseline.bytes_received) {
                out_stats.downlink_kbps =
                    (static_cast<double>(base.total_bytes_received - baseline.bytes_received) * 8.0) / elapsed_sec / 1000.0;
            }
        }
        if (has_inbound_pair && baseline.has_inbound_packets &&
            base.inbound_packets_received >= baseline.inbound_packets_received &&
            base.inbound_packets_lost >= baseline.inbound_packets_lost) {
            const uint64_t d_recv = base.inbound_packets_received - baseline.inbound_packets_received;
            const uint64_t d_lost = static_cast<uint64_t>(base.inbound_packets_lost - baseline.inbound_packets_lost);
            const uint64_t d_total = d_recv + d_lost;
            if (d_total > 0) {
                out_stats.window_packet_loss_percent =
                    std::clamp((static_cast<double>(d_lost) * 100.0) / static_cast<double>(d_total), 0.0, 100.0);
            }
        } else if (remote_loss_fallback >= 0.0) {
            out_stats.window_packet_loss_percent = remote_loss_fallback;
        }

        double jb_delay_sum = 0.0;
        uint64_t jb_emitted_sum = 0;
        for (const auto& [k, cur] : meta.audio_jb_streams) {
            const auto it = baseline.audio_jb_streams.find(k);
            if (it == baseline.audio_jb_streams.end()) continue;
            const auto& prev = it->second;
            if (cur.total_delay >= prev.total_delay && cur.emitted_count > prev.emitted_count) {
                jb_delay_sum += (cur.total_delay - prev.total_delay);
                jb_emitted_sum += (cur.emitted_count - prev.emitted_count);
            }
        }
        if (jb_emitted_sum > 0) {
            out_stats.window_audio_jitter_buffer_delay_ms =
                (jb_delay_sum / static_cast<double>(jb_emitted_sum)) * 1000.0;
        }

        if (meta.has_audio_samples && baseline.has_audio_samples &&
            base.audio_total_samples > baseline.audio_total_samples &&
            base.audio_concealed_samples >= baseline.audio_concealed_samples) {
            const uint64_t d_concealed = base.audio_concealed_samples - baseline.audio_concealed_samples;
            const uint64_t d_audio_total = base.audio_total_samples - baseline.audio_total_samples;
            out_stats.window_audio_concealment_percent =
                std::clamp((static_cast<double>(d_concealed) * 100.0) / static_cast<double>(d_audio_total), 0.0, 100.0);
        }

        out_stats.window_ready = 1u;
        baseline.has_last_window = true;
        baseline.last_fresh_window_at = steady_now;
        baseline.last_uplink_kbps = out_stats.uplink_kbps;
        baseline.last_downlink_kbps = out_stats.downlink_kbps;
        baseline.last_window_loss_pct = out_stats.window_packet_loss_percent;
        baseline.last_window_audio_jb_ms = out_stats.window_audio_jitter_buffer_delay_ms;
        baseline.last_window_audio_concealment_pct = out_stats.window_audio_concealment_percent;
    }

    baseline.initialized = true;
    baseline.generation = generation;
    baseline.native_timestamp_ms = out_stats.native_timestamp_ms;
    baseline.observed_at = steady_now;
    baseline.bytes_sent = base.total_bytes_sent;
    baseline.bytes_received = base.total_bytes_received;
    baseline.has_inbound_packets = has_inbound_pair;
    baseline.inbound_packets_received = base.inbound_packets_received;
    baseline.inbound_packets_lost = base.inbound_packets_lost;
    baseline.has_audio_samples = meta.has_audio_samples;
    baseline.audio_concealed_samples = base.audio_concealed_samples;
    baseline.audio_total_samples = base.audio_total_samples;
    baseline.audio_jb_streams = std::move(meta.audio_jb_streams);
    SetStatsExtras(state, generation, base.rtt_ms, base.jitter_ms, meta.video_recv_fps);

    out_stats.quality_tier = static_cast<uint8_t>(ComputeUnifiedQosTier(
        base.rtt_ms, out_stats.window_packet_loss_percent));
}

} // namespace

cohavora_status cohavora_room_get_stats_snapshot_v2(
    const cohavora_room* room,
    cohavora_room_stats_snapshot_v2* out_stats) {
    try {
        if (!room || !room->state || !HasValidStructSize(out_stats)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto state = room->state;
        std::shared_ptr<livekit::Room> native;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            native = state->native_room;
        }
        auto ticket = state->gate->TryEnter();
        if (!native || !ticket) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        const uint64_t gen_before = native->session_generation();
        const auto report = native->GetStatsSync();
        if (native->session_generation() != gen_before ||
            report.reports.empty() ||
            report.successful_peer_connection_count != report.actual_peer_connection_count) {
            return report.timed_out_peer_connection_count > 0
                ? COHAVORA_STATUS_TIMEOUT : COHAVORA_STATUS_INVALID_STATE;
        }

        PopulateRoomStatsSnapshotV2(
            *state, gen_before, report, std::chrono::steady_clock::now(), *out_stats);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_get_pipeline_latency_snapshot_v2(
    const cohavora_room* room,
    char* out_json,
    size_t out_capacity,
    size_t* out_required_bytes) {
    try {
        if (!room || !room->state || (!out_json && !out_required_bytes)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto state = room->state;
        auto ticket = state->gate->TryEnter();
        if (!ticket) return COHAVORA_STATUS_INVALID_STATE;
        std::shared_ptr<livekit::Room> native;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight) return COHAVORA_STATUS_INVALID_STATE;
            native = state->native_room;
        }
        if (!native) return COHAVORA_STATUS_INVALID_STATE;
        const auto json = native->PipelineLatencyStructuredJson();
        const size_t required = json.size() + 1;
        if (out_required_bytes) {
            *out_required_bytes = required;
        }
        if (!out_json || out_capacity < required) {
            return COHAVORA_STATUS_BUFFER_TOO_SMALL;
        }
        std::memcpy(out_json, json.c_str(), required);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

static_assert(static_cast<int32_t>(livekit::telemetry::FrameTraceMode::Off) == COHAVORA_FRAME_TRACE_OFF);
static_assert(static_cast<int32_t>(livekit::telemetry::FrameTraceMode::Normal) == COHAVORA_FRAME_TRACE_NORMAL);
static_assert(static_cast<int32_t>(livekit::telemetry::FrameTraceMode::Diagnostic) == COHAVORA_FRAME_TRACE_DIAGNOSTIC);
static_assert(static_cast<int32_t>(livekit::telemetry::PresentationStatus::Pending) == COHAVORA_PRESENTATION_PENDING);
static_assert(static_cast<int32_t>(livekit::telemetry::PresentationStatus::Reset) == COHAVORA_PRESENTATION_RESET);
static_assert(static_cast<int32_t>(livekit::telemetry::PresentationSource::None) == COHAVORA_PRESENTATION_SRC_NONE);
static_assert(static_cast<int32_t>(livekit::telemetry::PresentationSource::ExternalNative) == COHAVORA_PRESENTATION_SRC_EXTERNAL_NATIVE);

cohavora_status cohavora_room_set_frame_trace_config_v1(
    cohavora_room* room,
    const cohavora_frame_trace_config_v1* config) {
    try {
        if (!room || !room->state || !config ||
            config->struct_size != sizeof(cohavora_frame_trace_config_v1) ||
            config->mode < COHAVORA_FRAME_TRACE_OFF ||
            config->mode > COHAVORA_FRAME_TRACE_DIAGNOSTIC ||
            config->target_track_count > livekit::telemetry::kMaxFrameTraceTargetTracks ||
            (config->target_track_count > 0 && !config->target_track_sids)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        livekit::telemetry::FrameTraceConfig native_cfg;
        native_cfg.mode = static_cast<livekit::telemetry::FrameTraceMode>(config->mode);
        native_cfg.sample_interval_ms = config->sample_interval_ms;
        native_cfg.diagnostic_duration_ms = config->diagnostic_duration_ms;
        native_cfg.max_bytes_per_sec = config->max_bytes_per_sec;
        native_cfg.sfu_trailer_strip_verified = (config->sfu_trailer_strip_verified != 0);
        native_cfg.target_track_sids.reserve(config->target_track_count);
        for (uint8_t i = 0; i < config->target_track_count; ++i) {
            const char* sid = config->target_track_sids[i];
            if (!sid || !livekit::telemetry::IsValidFrameTraceTrackSid(sid)) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            native_cfg.target_track_sids.emplace_back(sid);
        }
        const auto state = room->state;
        auto ticket = state->gate->TryEnter();
        if (!ticket) return COHAVORA_STATUS_INVALID_STATE;
        std::shared_ptr<livekit::Room> native;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight) return COHAVORA_STATUS_INVALID_STATE;
            native = state->native_room;
        }
        if (!native) return COHAVORA_STATUS_INVALID_STATE;
        return native->SetFrameTraceConfig(native_cfg)
            ? COHAVORA_STATUS_OK
            : COHAVORA_STATUS_INVALID_STATE;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_get_frame_trace_snapshot_v1(
    const cohavora_room* room,
    char* out_json,
    size_t out_capacity,
    size_t* out_required_bytes) {
    try {
        if (!room || !room->state || (!out_json && !out_required_bytes)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto state = room->state;
        auto ticket = state->gate->TryEnter();
        if (!ticket) return COHAVORA_STATUS_INVALID_STATE;
        std::shared_ptr<livekit::Room> native;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight) return COHAVORA_STATUS_INVALID_STATE;
            native = state->native_room;
        }
        if (!native) return COHAVORA_STATUS_INVALID_STATE;
        const auto json = native->FrameTraceSnapshotJson();
        const size_t required = json.size() + 1;
        if (out_required_bytes) {
            *out_required_bytes = required;
        }
        if (!out_json || out_capacity < required) {
            return COHAVORA_STATUS_BUFFER_TOO_SMALL;
        }
        std::memcpy(out_json, json.c_str(), required);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_report_frame_presentation_v1(
    cohavora_room* room,
    const cohavora_frame_presentation_v1* report) {
    try {
        if (!room || !room->state || !report ||
            report->struct_size != sizeof(cohavora_frame_presentation_v1) ||
            report->frame_id == 0 ||
            report->status < COHAVORA_PRESENTATION_PENDING ||
            report->status > COHAVORA_PRESENTATION_RESET ||
            report->source < COHAVORA_PRESENTATION_SRC_NONE ||
            report->source > COHAVORA_PRESENTATION_SRC_EXTERNAL_NATIVE) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (report->track_sid &&
            !livekit::telemetry::IsValidFrameTraceTrackSid(report->track_sid)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        livekit::telemetry::FramePresentationReport native_report;
        native_report.frame_id = report->frame_id;
        native_report.status = static_cast<livekit::telemetry::PresentationStatus>(report->status);
        native_report.source = static_cast<livekit::telemetry::PresentationSource>(report->source);
        native_report.present_id = report->present_id;
        native_report.present_refresh_count = report->present_refresh_count;
        native_report.sync_refresh_count = report->sync_refresh_count;
        native_report.presented_at_steady_us = report->presented_at_steady_us;
        if (report->track_sid) {
            native_report.track_sid = report->track_sid;
        }
        const auto state = room->state;
        auto ticket = state->gate->TryEnter();
        if (!ticket) return COHAVORA_STATUS_INVALID_STATE;
        std::shared_ptr<livekit::Room> native;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight) return COHAVORA_STATUS_INVALID_STATE;
            native = state->native_room;
        }
        if (!native) return COHAVORA_STATUS_INVALID_STATE;
        return native->ReportFramePresentation(native_report)
            ? COHAVORA_STATUS_OK
            : COHAVORA_STATUS_INVALID_STATE;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_video_frame_notify_rendered_v1(const cohavora_video_frame* frame, int64_t draw_us) {
    if (!frame) return;
    try {
        const auto& metadata = frame->i420 ? frame->i420->render_metadata() : frame->native_render_metadata;
        const auto now = livekit::render::RenderFrameMetadata::Clock::now();
        metadata.NotifyRenderStage("draw_submit", std::chrono::microseconds(draw_us), now);
        metadata.NotifyRendered("mobile_surface_submit", now);
    } catch (...) {
        // A telemetry consumer must never interrupt the renderer.
    }
}

cohavora_status cohavora_video_frame_get_view(
    const cohavora_video_frame* frame,
    cohavora_video_frame_view* out_view) {
    try {
        if (!frame || !out_view) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (out_view->struct_size != sizeof(cohavora_video_frame_view)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::memset(out_view, 0, sizeof(*out_view));
        out_view->struct_size = sizeof(*out_view);
#if defined(COHAVORA_ANDROID_NATIVE_H264)
        if (frame->android_lease) {
            const auto& desc = frame->native_desc;
            out_view->pixel_format = COHAVORA_PIXEL_FORMAT_NATIVE;
            out_view->width = desc.width;
            out_view->height = desc.height;
            out_view->rotation_degrees = desc.rotation_degrees;
            out_view->color_matrix = desc.color_matrix;
            out_view->color_range = desc.color_range;
            out_view->timestamp_us = desc.timestamp_us;
            out_view->has_native_descriptor = 1;
            out_view->native_descriptor = desc;
            return COHAVORA_STATUS_OK;
        }
#endif
        if (frame->has_native) {
            const auto& desc = frame->native_desc;
            out_view->pixel_format = COHAVORA_PIXEL_FORMAT_NATIVE;
            out_view->width = desc.width;
            out_view->height = desc.height;
            out_view->rotation_degrees = desc.rotation_degrees;
            out_view->color_matrix = desc.color_matrix;
            out_view->color_range = desc.color_range;
            out_view->timestamp_us = desc.timestamp_us;
            out_view->has_native_descriptor = 1;
            out_view->native_descriptor = desc;
            return COHAVORA_STATUS_OK;
        }
        if (!frame->i420) return COHAVORA_STATUS_INVALID_ARGUMENT;
        const auto& src = *frame->i420;
        out_view->pixel_format = COHAVORA_PIXEL_FORMAT_I420;
        out_view->width = static_cast<uint32_t>(src.width());
        out_view->height = static_cast<uint32_t>(src.height());
        out_view->rotation_degrees = static_cast<uint32_t>(src.rotation());
        out_view->plane_count = 3;
        out_view->color_matrix = static_cast<uint32_t>(src.color_space().matrix);
        out_view->color_range = static_cast<uint32_t>(src.color_space().range);
        out_view->timestamp_us = src.timestamp_us();

        const uint32_t cw = static_cast<uint32_t>(src.chroma_width());
        const uint32_t ch = static_cast<uint32_t>(src.chroma_height());
        out_view->planes[0] = {
            src.data_y(),
            static_cast<uint32_t>(src.stride_y()),
            out_view->width,
            out_view->height,
            SafePlaneSpan(static_cast<uint32_t>(src.stride_y()), out_view->height, out_view->width)};
        out_view->planes[1] = {
            src.data_u(),
            static_cast<uint32_t>(src.stride_u()),
            cw,
            ch,
            SafePlaneSpan(static_cast<uint32_t>(src.stride_u()), ch, cw)};
        out_view->planes[2] = {
            src.data_v(),
            static_cast<uint32_t>(src.stride_v()),
            cw,
            ch,
            SafePlaneSpan(static_cast<uint32_t>(src.stride_v()), ch, cw)};
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_video_frame_get_metadata(
    const cohavora_video_frame* frame,
    cohavora_video_frame_metadata* out_metadata) {
    try {
        if (!frame || !HasValidStructSize(out_metadata)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::memset(out_metadata, 0, sizeof(*out_metadata));
        out_metadata->struct_size = sizeof(*out_metadata);
        const auto& opt_meta = frame->i420
                                   ? frame->i420->render_metadata().packet_metadata
                                   : frame->native_render_metadata.packet_metadata;
        if (!opt_meta.has_value() || opt_meta->empty()) {
            return COHAVORA_STATUS_NOT_FOUND;
        }
        const auto& meta = *opt_meta;
        if (meta.user_timestamp_us.has_value()) {
            out_metadata->has_user_timestamp_us = 1u;
            out_metadata->user_timestamp_us = *meta.user_timestamp_us;
        }
        if (meta.frame_id.has_value()) {
            out_metadata->has_frame_id = 1u;
            out_metadata->frame_id = *meta.frame_id;
        }
        if (meta.user_data.has_value() && !meta.user_data->empty()) {
            out_metadata->user_data_len = static_cast<uint32_t>(meta.user_data->size());
            out_metadata->user_data = meta.user_data->data();
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_video_frame* cohavora_video_frame_copy_i420(cohavora_video_frame* frame) {
    if (!frame) return nullptr;
    if (frame->i420) return cohavora_video_frame_retain(frame);
#if defined(COHAVORA_ANDROID_NATIVE_H264)
    try {
        if (!frame->android_lease) return nullptr;
        auto buffer = frame->android_lease->CopyToI420();
        if (!buffer) return nullptr;
        auto out = std::make_unique<cohavora_video_frame>();
        out->i420 = livekit::render::OwnedI420Frame::CopyFromPlanes(
            buffer->width(), buffer->height(), buffer->DataY(), buffer->StrideY(),
            buffer->DataU(), buffer->StrideU(), buffer->DataV(), buffer->StrideV(),
            frame->native_desc.timestamp_us, static_cast<livekit::VideoRotation>(frame->native_desc.rotation_degrees), {}, frame->native_render_metadata);
        if (!out->i420) return nullptr;
        out->RecordI420Bytes();
        return out.release();
    } catch (...) {}
#endif
    if (frame->has_native && frame->native_buffer) {
        try {
            auto buffer = frame->native_buffer->ToI420();
            if (!buffer) return nullptr;
            auto out = std::make_unique<cohavora_video_frame>();
            out->i420 = livekit::render::OwnedI420Frame::CopyFromPlanes(
                buffer->width(), buffer->height(), buffer->DataY(), buffer->StrideY(),
                buffer->DataU(), buffer->StrideU(), buffer->DataV(), buffer->StrideV(),
                frame->native_desc.timestamp_us,
                static_cast<livekit::VideoRotation>(frame->native_desc.rotation_degrees), {}, frame->native_render_metadata);
            if (!out->i420) return nullptr;
            out->RecordI420Bytes();
            return out.release();
        } catch (...) {}
    }
    return nullptr;
}

cohavora_video_frame* cohavora_video_frame_retain(cohavora_video_frame* frame) {
    if (frame) {
        frame->ref_count.fetch_add(1, std::memory_order_relaxed);
    }
    return frame;
}

void cohavora_video_frame_release(cohavora_video_frame* frame) {
    cohavora_video_frame_release_with_sync(frame, nullptr);
}

void cohavora_video_frame_release_with_sync(
    cohavora_video_frame* frame,
    const lk_native_sync_token* retirement_sync) {
    try {
        if (!frame) return;
#if defined(COHAVORA_ANDROID_NATIVE_H264)
        if (frame->android_lease) frame->android_lease->AccumulateRetirementFence(retirement_sync);
#else
        if (!frame->has_native) (void)retirement_sync;
#endif
        if (frame->has_native && retirement_sync &&
            retirement_sync->struct_size == sizeof(lk_native_sync_token)) {
            std::lock_guard lock(frame->retirement_mutex);
            if (frame->retirement_syncs.Record(retirement_sync)) {
                GetFrameBudgetTelemetry().total_sync_retirements.fetch_add(
                    1, std::memory_order_relaxed);
            }
        }
        const uint32_t prev = frame->ref_count.fetch_sub(1, std::memory_order_acq_rel);
        if (prev == 1) delete frame;
    } catch (...) {
    }
}

cohavora_status cohavora_video_source_create(
    cohavora_kernel_runtime* runtime,
    int32_t width,
    int32_t height,
    cohavora_video_source** out_source) {
    try {
        if (!runtime || !runtime->lease || !out_source || width <= 0 || height <= 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        *out_source = nullptr;
        auto handle = std::make_unique<cohavora_video_source>();
        handle->runtime_lease = runtime->lease;
        handle->source = std::make_shared<livekit::VideoSource>(width, height);
        *out_source = handle.release();
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_video_source_push_frame_with_metadata(
    cohavora_video_source* source,
    const cohavora_video_frame_view* frame,
    const cohavora_video_frame_metadata* metadata) {
    try {
        if (!source || !source->source || !HasValidStructSize(frame) ||
            frame->width == 0 || frame->height == 0 ||
            frame->width > static_cast<uint32_t>((std::numeric_limits<int>::max)()) ||
            frame->height > static_cast<uint32_t>((std::numeric_limits<int>::max)())) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::optional<livekit::VideoFrameMetadata> parsed_metadata;
        if (metadata != nullptr) {
            if (!HasValidStructSize(metadata) ||
                metadata->user_data_len > livekit::VideoFrameMetadata::kMaxUserDataBytes ||
                (metadata->user_data_len > 0 && metadata->user_data == nullptr)) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            livekit::VideoFrameMetadata tmp;
            if (metadata->has_user_timestamp_us != 0) tmp.user_timestamp_us = metadata->user_timestamp_us;
            if (metadata->has_frame_id != 0) tmp.frame_id = metadata->frame_id;
            if (metadata->user_data_len > 0) {
                tmp.user_data.emplace(metadata->user_data, metadata->user_data + metadata->user_data_len);
            }
            if (!tmp.empty()) parsed_metadata = std::move(tmp);
        }
        livekit::VideoRotation rot = livekit::VideoRotation::VIDEO_ROTATION_0;
        if (!ParseRotationDegrees(frame->rotation_degrees, rot)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        const int w = static_cast<int>(frame->width);
        const int h = static_cast<int>(frame->height);
        const uint32_t cw = (frame->width + 1u) / 2u;
        const uint32_t ch = (frame->height + 1u) / 2u;

        livekit::VideoFrame out;
        if (frame->pixel_format == COHAVORA_PIXEL_FORMAT_I420) {
            if (frame->plane_count != 3 ||
                !ValidatePlaneView(frame->planes[0], frame->height, frame->width) ||
                !ValidatePlaneView(frame->planes[1], ch, cw) ||
                !ValidatePlaneView(frame->planes[2], ch, cw)) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            out = livekit::VideoFrame::createUninit(w, h, livekit::VideoBufferType::I420);
            out.data();
            const auto dp = out.planeInfos();
            if (dp.size() != 3) return COHAVORA_STATUS_INTERNAL_ERROR;
            CopyPlaneRows(reinterpret_cast<uint8_t*>(dp[0].data_ptr), dp[0].stride,
                          frame->planes[0].data, frame->planes[0].stride_bytes, frame->height, frame->width);
            CopyPlaneRows(reinterpret_cast<uint8_t*>(dp[1].data_ptr), dp[1].stride,
                          frame->planes[1].data, frame->planes[1].stride_bytes, ch, cw);
            CopyPlaneRows(reinterpret_cast<uint8_t*>(dp[2].data_ptr), dp[2].stride,
                          frame->planes[2].data, frame->planes[2].stride_bytes, ch, cw);
        } else if (frame->pixel_format == COHAVORA_PIXEL_FORMAT_NV12) {
            if (frame->plane_count != 2 ||
                !ValidatePlaneView(frame->planes[0], frame->height, frame->width) ||
                !ValidatePlaneView(frame->planes[1], ch, cw * 2u)) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            out = livekit::VideoFrame::createUninit(w, h, livekit::VideoBufferType::NV12);
            out.data();
            const auto dp = out.planeInfos();
            if (dp.size() != 2) return COHAVORA_STATUS_INTERNAL_ERROR;
            CopyPlaneRows(reinterpret_cast<uint8_t*>(dp[0].data_ptr), dp[0].stride,
                          frame->planes[0].data, frame->planes[0].stride_bytes, frame->height, frame->width);
            CopyPlaneRows(reinterpret_cast<uint8_t*>(dp[1].data_ptr), dp[1].stride,
                          frame->planes[1].data, frame->planes[1].stride_bytes, ch, cw * 2u);
        } else if (frame->pixel_format == COHAVORA_PIXEL_FORMAT_RGBA ||
                   frame->pixel_format == COHAVORA_PIXEL_FORMAT_BGRA) {
            if (frame->width > UINT32_MAX / 4u || frame->plane_count != 1 ||
                !ValidatePlaneView(frame->planes[0], frame->height, frame->width * 4u)) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            const auto vtype = frame->pixel_format == COHAVORA_PIXEL_FORMAT_RGBA
                ? livekit::VideoBufferType::RGBA
                : livekit::VideoBufferType::BGRA;
            out = livekit::VideoFrame::createUninit(w, h, vtype);
            out.data();
            const auto dp = out.planeInfos();
            if (dp.empty()) return COHAVORA_STATUS_INTERNAL_ERROR;
            CopyPlaneRows(reinterpret_cast<uint8_t*>(dp[0].data_ptr), dp[0].stride,
                          frame->planes[0].data, frame->planes[0].stride_bytes, frame->height, frame->width * 4u);
        } else if (frame->pixel_format == COHAVORA_PIXEL_FORMAT_NATIVE) {
            if (frame->has_native_descriptor != 1 ||
                frame->plane_count != 0 ||
                !livekit::render::ValidateNativeFrameDescriptor(frame->native_descriptor) ||
                frame->native_descriptor.width != frame->width ||
                frame->native_descriptor.height != frame->height) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            const auto factory = livekit::GetNativeVideoBufferFactory(
                frame->native_descriptor.frame_kind);
            if (!factory) {
                return COHAVORA_STATUS_UNSUPPORTED;
            }
            auto native_buf = factory(frame->native_descriptor);
            if (!native_buf) {
                return COHAVORA_STATUS_INTERNAL_ERROR;
            }
            out = livekit::VideoFrame(
                std::move(native_buf), livekit::VideoBufferType::NV12);
        } else {
            return COHAVORA_STATUS_UNSUPPORTED;
        }

        livekit::VideoCaptureOptions opts{};
        opts.timestamp_us = frame->timestamp_us;
        opts.rotation = rot;
        opts.metadata = std::move(parsed_metadata);
        source->source->captureFrame(out, opts);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_video_source_push_frame(
    cohavora_video_source* source,
    const cohavora_video_frame_view* frame) {
    return cohavora_video_source_push_frame_with_metadata(source, frame, nullptr);
}

cohavora_status cohavora_encoded_video_source_create(
    cohavora_kernel_runtime* runtime,
    int32_t width,
    int32_t height,
    const char* codec,
    cohavora_video_source** out_source) {
    try {
        if (!runtime || !runtime->lease || !out_source || width <= 0 || height <= 0 ||
            IsNullOrEmpty(codec)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        *out_source = nullptr;
        auto enc_src = livekit::EncodedVideoSource::Create(width, height, codec);
        if (!enc_src) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto handle = std::make_unique<cohavora_video_source>();
        handle->runtime_lease = runtime->lease;
        handle->source = std::move(enc_src);
        *out_source = handle.release();
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_encoded_video_source_push(
    cohavora_video_source* source,
    const cohavora_encoded_video_packet* packet) {
    try {
        auto enc_src = source
            ? std::dynamic_pointer_cast<livekit::EncodedVideoSource>(source->source)
            : nullptr;
        if (!enc_src || !HasValidStructSize(packet) || !packet->data || packet->data_len == 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        livekit::VideoRotation rot = livekit::VideoRotation::VIDEO_ROTATION_0;
        if (packet->encoded_width < 0 || packet->encoded_height < 0 ||
            !ParseRotationDegrees(packet->rotation_degrees, rot)) {
            enc_src->RejectAccessUnit();
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::optional<livekit::VideoFrameMetadata> parsed_meta;
        if (packet->metadata != nullptr) {
            const auto* m = packet->metadata;
            if (!HasValidStructSize(m) ||
                m->user_data_len > livekit::VideoFrameMetadata::kMaxUserDataBytes ||
                (m->user_data_len > 0 && m->user_data == nullptr)) {
                enc_src->RejectAccessUnit();
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            livekit::VideoFrameMetadata tmp;
            if (m->has_user_timestamp_us != 0) tmp.user_timestamp_us = m->user_timestamp_us;
            if (m->has_frame_id != 0) tmp.frame_id = m->frame_id;
            if (m->user_data_len > 0) tmp.user_data.emplace(m->user_data, m->user_data + m->user_data_len);
            if (!tmp.empty()) parsed_meta = std::move(tmp);
        }
        if (packet->data_len > livekit::EncodedVideoSource::kMaxPendingBytes) {
            enc_src->RejectAccessUnit();
            return COHAVORA_STATUS_QUEUE_FULL;
        }
        livekit::EncodedVideoPacket pkt;
        pkt.data.assign(packet->data, packet->data + packet->data_len);
        pkt.timestamp_us = packet->timestamp_us;
        pkt.rtp_timestamp = packet->rtp_timestamp;
        pkt.is_key_frame = (packet->is_key_frame != 0);
        pkt.encoded_width = packet->encoded_width;
        pkt.encoded_height = packet->encoded_height;
        pkt.rotation = rot;
        pkt.metadata = std::move(parsed_meta);
        switch (enc_src->TryPushEncodedFrame(std::move(pkt))) {
            case livekit::EncodedPushResult::Accepted: return COHAVORA_STATUS_OK;
            case livekit::EncodedPushResult::QueueFull: return COHAVORA_STATUS_QUEUE_FULL;
            case livekit::EncodedPushResult::WaitingForKey: return COHAVORA_STATUS_INVALID_STATE;
            case livekit::EncodedPushResult::Invalid: return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        return COHAVORA_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_encoded_video_source_take_feedback(
    cohavora_video_source* source,
    cohavora_encoded_video_feedback* out_feedback) {
    try {
        auto enc_src = source
            ? std::dynamic_pointer_cast<livekit::EncodedVideoSource>(source->source)
            : nullptr;
        if (!enc_src || !HasValidStructSize(out_feedback)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::memset(out_feedback, 0, sizeof(*out_feedback));
        out_feedback->struct_size = sizeof(*out_feedback);
        auto fb = enc_src->TakeFeedback();
        if (!fb.has_value()) {
            return COHAVORA_STATUS_NOT_FOUND;
        }
        out_feedback->request_key_frame = fb->request_key_frame ? 1u : 0u;
        if (fb->target_bitrate_bps.has_value()) {
            out_feedback->has_target_bitrate_bps = 1u;
            out_feedback->target_bitrate_bps = *fb->target_bitrate_bps;
        }
        if (fb->target_fps.has_value()) {
            out_feedback->has_target_fps = 1u;
            out_feedback->target_fps = *fb->target_fps;
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_video_source_destroy(cohavora_video_source* source) {
    delete source;
}

cohavora_status cohavora_audio_source_create(
    cohavora_kernel_runtime* runtime,
    int32_t sample_rate,
    int32_t num_channels,
    int32_t queue_size_ms,
    cohavora_audio_source** out_source) {
    try {
        if (!runtime || !runtime->lease || !out_source ||
            sample_rate <= 0 || num_channels <= 0 || queue_size_ms < 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        *out_source = nullptr;
        auto handle = std::make_unique<cohavora_audio_source>();
        handle->runtime_lease = runtime->lease;
        handle->source = std::make_shared<livekit::AudioSource>(
            sample_rate, num_channels, queue_size_ms);
        *out_source = handle.release();
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_audio_source_push_pcm(
    cohavora_audio_source* source,
    const cohavora_audio_frame_view* frame,
    int32_t timeout_ms) {
    try {
        if (!source || !source->source || !HasValidStructSize(frame) ||
            !frame->samples || frame->samples_per_channel == 0 ||
            frame->sample_rate <= 0 || frame->num_channels <= 0 ||
            frame->samples_per_channel > static_cast<size_t>((std::numeric_limits<int>::max)())) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const size_t ch = static_cast<size_t>(frame->num_channels);
        if (frame->samples_per_channel > (std::numeric_limits<size_t>::max)() / ch) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const size_t total = frame->samples_per_channel * ch;
        std::vector<int16_t> copy(frame->samples, frame->samples + total);
        livekit::AudioFrame af(
            std::move(copy),
            frame->sample_rate,
            frame->num_channels,
            static_cast<int>(frame->samples_per_channel));
        source->source->captureFrame(af, timeout_ms);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_audio_source_destroy(cohavora_audio_source* source) {
    delete source;
}

static cohavora_status SetMediaCallbacks(
    cohavora_room* room,
    const cohavora_room_media_callbacks* callbacks,
    const cohavora_room_media_callbacks_v2* callbacks_v2) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if ((callbacks && !HasValidStructSize(callbacks)) ||
            (callbacks_v2 && !HasValidStructSize(callbacks_v2))) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::lock_guard lock(room->state->state_mutex);
        if (room->state->destroyed) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        {
            std::lock_guard media_lock(room->state->media_mutex);
            room->state->media_callbacks = callbacks ? *callbacks : cohavora_room_media_callbacks{};
            room->state->media_callbacks_v2 = callbacks_v2 ? *callbacks_v2 : cohavora_room_media_callbacks_v2{};
        }
        ReconcileAllRemoteAudioSubscriptions(room->state);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_set_media_callbacks(
    cohavora_room* room, const cohavora_room_media_callbacks* callbacks) {
    return SetMediaCallbacks(room, callbacks, nullptr);
}

cohavora_status cohavora_room_set_media_callbacks_v2(
    cohavora_room* room, const cohavora_room_media_callbacks_v2* callbacks) {
    return SetMediaCallbacks(room, nullptr, callbacks);
}

cohavora_status cohavora_room_set_remote_audio_pcm_enabled(
    cohavora_room* room,
    uint8_t enabled) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::lock_guard lock(room->state->state_mutex);
        if (room->state->destroyed) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        room->state->remote_audio_pcm_enabled.store(enabled != 0, std::memory_order_release);
        ReconcileAllRemoteAudioSubscriptions(room->state);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

static cohavora_status SetRemoteVoiceActivityCallback(
    cohavora_room* room,
    cohavora_remote_voice_activity_fn on_voice_activity,
    cohavora_remote_voice_activity_v2_fn on_voice_activity_v2,
    void* user_data) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::lock_guard lock(room->state->state_mutex);
        if (room->state->destroyed) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        {
            std::lock_guard media_lock(room->state->media_mutex);
            room->state->on_remote_voice_activity = on_voice_activity;
            room->state->on_remote_voice_activity_v2 = on_voice_activity_v2;
            room->state->remote_voice_activity_user_data = on_voice_activity || on_voice_activity_v2 ? user_data : nullptr;
        }
        ReconcileAllRemoteAudioSubscriptions(room->state);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_set_remote_voice_activity_callback(
    cohavora_room* room, cohavora_remote_voice_activity_fn on_voice_activity, void* user_data) {
    return SetRemoteVoiceActivityCallback(room, on_voice_activity, nullptr, user_data);
}

cohavora_status cohavora_room_set_remote_voice_activity_callback_v2(
    cohavora_room* room, cohavora_remote_voice_activity_v2_fn on_voice_activity, void* user_data) {
    return SetRemoteVoiceActivityCallback(room, nullptr, on_voice_activity, user_data);
}

cohavora_status cohavora_room_attach_recorder(
    cohavora_room* room,
    struct cohavora_recorder* recorder) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::shared_ptr<cohavora::media::LocalMeetingRecorder> shared_recorder;
        if (recorder != nullptr) {
            shared_recorder = cohavora::business_c::GetRecorderShared(recorder);
            if (!shared_recorder) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
        }
        std::lock_guard lock(room->state->state_mutex);
        if (room->state->destroyed) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        {
            std::lock_guard media_lock(room->state->media_mutex);
            room->state->attached_recorder = std::move(shared_recorder);
        }
        ReconcileAllRemoteAudioSubscriptions(room->state);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_publish_video_track_async(
    cohavora_room* room,
    cohavora_video_source* source,
    const cohavora_video_publish_options* options,
    cohavora_track_publish_fn on_complete,
    void* user_data) {
    return cohavora::kernel_c_detail::PublishVideoTrackAsync(
        room, source, options, {}, on_complete, user_data);
}

cohavora_status cohavora::kernel_c_detail::PublishVideoTrackAsync(
    cohavora_room* room,
    cohavora_video_source* source,
    const cohavora_video_publish_options* options,
    RawVideoPublishLimits limits,
    cohavora_track_publish_fn on_complete,
    void* user_data) {
    try {
        if (!room || !room->state || !source || !source->source || !HasValidStructSize(options) ||
            IsNullOrEmpty(options->track_name) || !limits.valid()) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto parsed_src = ParseTrackSource(options->source);
        if (!parsed_src || (*parsed_src != livekit::TrackSource::Camera &&
                            *parsed_src != livekit::TrackSource::ScreenShareVideo &&
                            *parsed_src != livekit::TrackSource::Unknown)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        livekit::VideoPublishOptions vopts{};
        if ((options->frame_metadata_flags & ~0x07u) != 0u ||
            options->encoder_backend > COHAVORA_VIDEO_ENCODER_BACKEND_PRE_ENCODED) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const bool is_encoded_src =
            (std::dynamic_pointer_cast<livekit::EncodedVideoSource>(source->source) != nullptr);
        if (options->encoder_backend == COHAVORA_VIDEO_ENCODER_BACKEND_PRE_ENCODED &&
            !is_encoded_src) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        vopts.source = *parsed_src == livekit::TrackSource::Unknown
            ? livekit::TrackSource::Camera
            : *parsed_src;
        vopts.video_encoder_backend =
            (options->encoder_backend == COHAVORA_VIDEO_ENCODER_BACKEND_PRE_ENCODED || is_encoded_src)
                ? livekit::VideoEncoderBackend::PreEncoded
                : livekit::VideoEncoderBackend::Default;
        if (!is_encoded_src) {
            vopts.max_framerate_fps = static_cast<int>(limits.fps);
            vopts.max_bitrate_bps = static_cast<int>(limits.max_bitrate_bps);
        }
        vopts.simulcast = (options->simulcast != 0);
        if (options->frame_metadata_flags != 0u) {
            livekit::FrameMetadataFeatures feat;
            feat.user_timestamp = (options->frame_metadata_flags & COHAVORA_FRAME_META_USER_TIMESTAMP) != 0u;
            feat.frame_id = (options->frame_metadata_flags & COHAVORA_FRAME_META_FRAME_ID) != 0u;
            feat.user_data = (options->frame_metadata_flags & COHAVORA_FRAME_META_USER_DATA) != 0u;
            vopts.frame_metadata_features = feat;
        }
        if (vopts.source == livekit::TrackSource::ScreenShareVideo) {
            vopts.screen_share_fps = 30;
            vopts.degradation_preference = livekit::DegradationPreference::MaintainResolution;
        }
        if (!IsNullOrEmpty(options->video_codec)) {
            vopts.video_codec = options->video_codec;
        }
        std::string track_name(options->track_name);
        auto src_sp = source->source;
        const bool mute_on_reconnect = source->mute_on_reconnect.load();
        std::weak_ptr<RoomState> weak_state = state;

        asio::co_spawn(
            state->io_ctx->get_executor(),
            [weak_state, src_sp = std::move(src_sp), track_name = std::move(track_name),
             vopts = std::move(vopts), mute_on_reconnect, on_complete, user_data]() mutable -> asio::awaitable<void> {
                auto owner = weak_state.lock();
                if (!owner) co_return;
                cohavora_status final_status = COHAVORA_STATUS_OK;
                std::string sid;
                std::string safe_detail = "published";
                try {
                    auto local = owner->native_room ? owner->native_room->local_participant() : nullptr;
                    if (!local) {
                        final_status = COHAVORA_STATUS_INVALID_STATE;
                        safe_detail = "local_participant_unavailable";
                    } else {
                        auto track = livekit::LocalVideoTrack::createLocalVideoTrack(
                            track_name, src_sp, vopts.source, vopts);
                        if (track && mute_on_reconnect) {
                            std::lock_guard lock(owner->state_mutex);
                            owner->mute_on_reconnect_video_tracks.push_back(track);
                        }
                        auto pub = co_await local->PublishTrackAsync(std::move(track));
                        sid = pub ? pub->sid() : "";
                    }
                } catch (const livekit::OperationError& err) {
                    auto mapped = MapOperationError(err, COHAVORA_STATUS_INTERNAL_ERROR);
                    final_status = mapped.first;
                    safe_detail = std::move(mapped.second);
                } catch (...) {
                    final_status = COHAVORA_STATUS_INTERNAL_ERROR;
                    safe_detail = livekit::secure_log::ExceptionSummary("publish_video");
                }
                if (on_complete) {
                    if (auto ticket = owner->gate->TryEnter()) {
                        on_complete(final_status, sid.c_str(), safe_detail.c_str(), user_data);
                    }
                }
            },
            asio::detached);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_publish_audio_track_async(
    cohavora_room* room,
    cohavora_audio_source* source,
    const cohavora_audio_publish_options* options,
    cohavora_track_publish_fn on_complete,
    void* user_data) {
    try {
        if (!room || !room->state || !source || !source->source || !HasValidStructSize(options) ||
            IsNullOrEmpty(options->track_name) || options->max_bitrate_bps < 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto parsed_src = ParseTrackSource(options->source);
        if (!parsed_src || (*parsed_src != livekit::TrackSource::Microphone &&
                            *parsed_src != livekit::TrackSource::ScreenShareAudio &&
                            *parsed_src != livekit::TrackSource::Unknown)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        livekit::AudioPublishPolicy policy{};
        if (!IsNullOrEmpty(options->codec)) {
            policy.codec = options->codec;
        }
        policy.max_bitrate_bps = options->max_bitrate_bps;
        policy.dtx = (options->dtx != 0);
        policy.red = (options->red != 0);
        const auto resolved_src = *parsed_src == livekit::TrackSource::Unknown
            ? livekit::TrackSource::Microphone
            : *parsed_src;
        std::string track_name(options->track_name);
        auto src_sp = source->source;
        const bool mute_on_reconnect = source->mute_on_reconnect.load();
        std::weak_ptr<RoomState> weak_state = state;

        asio::co_spawn(
            state->io_ctx->get_executor(),
            [weak_state, src_sp = std::move(src_sp), track_name = std::move(track_name),
             policy = std::move(policy), resolved_src, mute_on_reconnect, on_complete, user_data]() mutable
                -> asio::awaitable<void> {
                auto owner = weak_state.lock();
                if (!owner) co_return;
                cohavora_status final_status = COHAVORA_STATUS_OK;
                std::string sid;
                std::string safe_detail = "published";
                try {
                    auto local = owner->native_room ? owner->native_room->local_participant() : nullptr;
                    if (!local) {
                        final_status = COHAVORA_STATUS_INVALID_STATE;
                        safe_detail = "local_participant_unavailable";
                    } else {
                        auto track = livekit::LocalAudioTrack::createLocalAudioTrack(
                            track_name, src_sp, policy);
                        if (track) {
                            track->set_source(resolved_src);
                            if (mute_on_reconnect) {
                                std::lock_guard lock(owner->state_mutex);
                                owner->mute_on_reconnect_tracks.push_back(track);
                            }
                        }
                        auto pub = co_await local->PublishTrackAsync(std::move(track));
                        sid = pub ? pub->sid() : "";
                    }
                } catch (const livekit::OperationError& err) {
                    auto mapped = MapOperationError(err, COHAVORA_STATUS_INTERNAL_ERROR);
                    final_status = mapped.first;
                    safe_detail = std::move(mapped.second);
                } catch (...) {
                    final_status = COHAVORA_STATUS_INTERNAL_ERROR;
                    safe_detail = livekit::secure_log::ExceptionSummary("publish_audio");
                }
                if (on_complete) {
                    if (auto ticket = owner->gate->TryEnter()) {
                        on_complete(final_status, sid.c_str(), safe_detail.c_str(), user_data);
                    }
                }
            },
            asio::detached);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

static cohavora_status SetLocalTrackMutedAsync(
    cohavora_room* room,
    std::string sid,
    std::shared_ptr<livekit::AudioSource> audio_source,
    std::shared_ptr<livekit::VideoSource> video_source,
    uint8_t muted,
    cohavora_completion_fn on_complete,
    void* user_data) {
    try {
        if (!room || !room->state || (sid.empty() && !audio_source && !video_source) || muted > 1) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto state = room->state;
        std::shared_ptr<livekit::Room> native;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight || !state->native_room ||
                state->native_room->retired()) return COHAVORA_STATUS_INVALID_STATE;
            native = state->native_room;
        }
        if (!native->Post([weak = std::weak_ptr<RoomState>(state), room_ref = std::weak_ptr<livekit::Room>(native),
                              sid = std::move(sid), audio_source = std::move(audio_source),
                              video_source = std::move(video_source), muted, on_complete, user_data] {
            auto owner = weak.lock();
            const auto native = room_ref.lock();
            if (!owner || !native) return;
            auto ticket = owner->gate->TryEnter();
            if (!ticket) return;
            cohavora_status status = COHAVORA_STATUS_INVALID_STATE;
            const char* detail = "room_not_connected";
            try {
                bool can_apply;
                {
                    std::lock_guard lock(owner->state_mutex);
                    can_apply = !owner->destroyed && !owner->disconnect_in_flight && owner->native_room == native;
                }
                if (can_apply && native->connection_state() == livekit::ConnectionState::Connected) {
                    const auto local = native->local_participant();
                    std::shared_ptr<livekit::TrackPublication> publication;
                    if (local && !audio_source && !video_source) {
                        publication = local->get_publication(sid);
                        if (!publication) {
                            std::string resolved_sid;
                            {
                                std::lock_guard lock(owner->state_mutex);
                                resolved_sid = ResolveCurrentLocalTrackSidLocked(*owner, sid);
                            }
                            if (!resolved_sid.empty() && resolved_sid != sid) {
                                publication = local->get_publication(resolved_sid);
                            }
                        }
                    }
                    if (local && audio_source) {
                        for (const auto& [key, candidate] : local->tracks()) {
                            const auto track = candidate
                                ? std::dynamic_pointer_cast<livekit::LocalAudioTrack>(candidate->track()) : nullptr;
                            if (track && track->source() == audio_source) {
                                publication = candidate;
                                break;
                            }
                        }
                    }
                    if (local && video_source && !publication) {
                        for (const auto& [key, candidate] : local->tracks()) {
                            const auto track = candidate
                                ? std::dynamic_pointer_cast<livekit::LocalVideoTrack>(candidate->track()) : nullptr;
                            if (track && track->source() == video_source) {
                                publication = candidate;
                                break;
                            }
                        }
                    }
                    if (publication && publication->track()) {
                        local->SetMuted(publication->sid(), muted != 0);
                        status = COHAVORA_STATUS_OK;
                        detail = "mute_applied";
                    } else {
                        status = COHAVORA_STATUS_NOT_FOUND;
                        detail = "local_track_not_found";
                    }
                }
            } catch (...) {
                status = COHAVORA_STATUS_INTERNAL_ERROR;
                detail = "mute_failed";
            }
            if (on_complete) on_complete(status, detail, user_data);
        })) return COHAVORA_STATUS_INVALID_STATE;
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_set_local_track_muted_async(
    cohavora_room* room, const char* track_sid, uint8_t muted,
    cohavora_completion_fn on_complete, void* user_data) {
    try {
        return SetLocalTrackMutedAsync(room, track_sid ? track_sid : "", {}, {}, muted, on_complete, user_data);
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_set_local_audio_muted_async(
    cohavora_room* room, cohavora_audio_source* source, uint8_t muted,
    cohavora_completion_fn on_complete, void* user_data) {
    return SetLocalTrackMutedAsync(room, {}, source ? source->source : nullptr, {}, muted, on_complete, user_data);
}

cohavora_status cohavora_room_set_local_video_muted_async(
    cohavora_room* room, cohavora_video_source* source, uint8_t muted,
    cohavora_completion_fn on_complete, void* user_data) {
    return SetLocalTrackMutedAsync(room, {}, {}, source ? source->source : nullptr, muted, on_complete, user_data);
}

cohavora_status cohavora_room_set_audio_output_muted(
    cohavora_room* room, uint8_t muted) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::shared_ptr<livekit::Room> native_room;
        {
            std::lock_guard lock(room->state->state_mutex);
            if (room->state->destroyed || !room->state->native_room || room->state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            native_room = room->state->native_room;
        }
        native_room->SetAudioOutputMuted(muted != 0);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_is_audio_output_muted(
    cohavora_room* room, uint8_t* out_muted) {
    try {
        if (!room || !room->state || !out_muted) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::shared_ptr<livekit::Room> native_room;
        {
            std::lock_guard lock(room->state->state_mutex);
            if (room->state->destroyed || !room->state->native_room || room->state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            native_room = room->state->native_room;
        }
        *out_muted = native_room->IsAudioOutputMuted() ? 1 : 0;
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_set_participant_volume(
    cohavora_room* room,
    const char* participant_identity,
    double volume) {
    try {
        if (!room || !room->state || IsNullOrEmpty(participant_identity) || !std::isfinite(volume)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const double clamped = volume < 0.0 ? 0.0 : (volume > 2.0 ? 2.0 : volume);
        std::shared_ptr<livekit::Room> native_room;
        {
            std::lock_guard lock(room->state->state_mutex);
            if (room->state->destroyed || !room->state->native_room || room->state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            native_room = room->state->native_room;
        }
        native_room->SetParticipantVolume(participant_identity, clamped);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_set_participant_muted(
    cohavora_room* room,
    const char* participant_identity,
    uint8_t muted) {
    try {
        if (!room || !room->state || IsNullOrEmpty(participant_identity)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::shared_ptr<livekit::Room> native_room;
        {
            std::lock_guard lock(room->state->state_mutex);
            if (room->state->destroyed || !room->state->native_room || room->state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            native_room = room->state->native_room;
        }
        native_room->SetParticipantMuted(participant_identity, muted != 0);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_unpublish_track_async(
    cohavora_room* room,
    const char* track_sid,
    cohavora_completion_fn on_complete,
    void* user_data) {
    try {
        if (!room || !room->state || IsNullOrEmpty(track_sid)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        std::string sid_copy(track_sid);
        std::string orig_sid = sid_copy;
        std::weak_ptr<RoomState> weak_state = state;
        asio::co_spawn(
            state->io_ctx->get_executor(),
            [weak_state, sid_copy = std::move(sid_copy), orig_sid = std::move(orig_sid), on_complete, user_data]() mutable
                -> asio::awaitable<void> {
                auto owner = weak_state.lock();
                if (!owner) co_return;
                cohavora_status final_status = COHAVORA_STATUS_OK;
                std::string safe_detail = "unpublished";
                try {
                    auto local = owner->native_room ? owner->native_room->local_participant() : nullptr;
                    if (!local) {
                        final_status = COHAVORA_STATUS_INVALID_STATE;
                        safe_detail = "local_participant_unavailable";
                    } else {
                        if (!local->get_publication(sid_copy)) {
                            std::lock_guard lock(owner->state_mutex);
                            sid_copy = ResolveCurrentLocalTrackSidLocked(*owner, sid_copy);
                        }
                        co_await local->UnpublishTrackAsync(sid_copy);
                        std::lock_guard lock(owner->state_mutex);
                        std::erase_if(owner->republished_track_sids, [&](const auto& entry) {
                            return entry.first == orig_sid || entry.first == sid_copy || entry.second == sid_copy;
                        });
                    }
                } catch (const livekit::OperationError& err) {
                    auto mapped = MapOperationError(err, COHAVORA_STATUS_INTERNAL_ERROR);
                    final_status = mapped.first;
                    safe_detail = std::move(mapped.second);
                } catch (...) {
                    final_status = COHAVORA_STATUS_INTERNAL_ERROR;
                    safe_detail = livekit::secure_log::ExceptionSummary("unpublish_track");
                }
                EmitCompletion(owner->gate, on_complete, user_data, final_status, safe_detail.c_str());
            },
            asio::detached);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

static_assert(offsetof(cohavora_room_data_callbacks, struct_size) == 0u,
              "cohavora_room_data_callbacks.struct_size must be first field");
static_assert(sizeof(void*) != 8u || sizeof(cohavora_room_data_callbacks) == 64u,
              "cohavora_room_data_callbacks 64-bit sizeof must remain ABI-frozen");

static cohavora_status SetDataCallbacks(
    cohavora_room* room, const cohavora_room_data_callbacks* callbacks,
    cohavora_data_received_v2_fn typed, const cohavora_room_data_callbacks_v3* typed_v3 = nullptr) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (callbacks && !HasValidStructSize(callbacks)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::lock_guard lock(room->state->state_mutex);
        if (room->state->destroyed) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::lock_guard data_lock(room->state->data_mutex);
        room->state->data_received_v2 = typed;
        room->state->data_callbacks_v3 = typed_v3 ? *typed_v3 : cohavora_room_data_callbacks_v3{};
        room->state->data_callbacks = callbacks ? *callbacks : cohavora_room_data_callbacks{};
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_set_data_callbacks(
    cohavora_room* room, const cohavora_room_data_callbacks* callbacks) {
    return SetDataCallbacks(room, callbacks, nullptr);
}

cohavora_status cohavora_room_set_data_callbacks_v2(
    cohavora_room* room, const cohavora_room_data_callbacks_v2* callbacks) {
    if (!callbacks) return SetDataCallbacks(room, nullptr, nullptr);
    if (!HasValidStructSize(callbacks) || !HasValidStructSize(&callbacks->common) ||
        callbacks->common.on_data_received) return COHAVORA_STATUS_INVALID_ARGUMENT;
    return SetDataCallbacks(room, &callbacks->common, callbacks->on_data_received);
}

cohavora_status cohavora_room_set_data_callbacks_v3(
    cohavora_room* room, const cohavora_room_data_callbacks_v3* callbacks) {
    if (!callbacks) return SetDataCallbacks(room, nullptr, nullptr);
    if (!HasValidStructSize(callbacks) || !HasValidStructSize(&callbacks->common) ||
        callbacks->common.on_data_received ||
        (callbacks->common.on_transcription_segment && callbacks->on_transcription_segment) ||
        (callbacks->common.on_remote_data_track_published && callbacks->on_remote_data_track_published) ||
        (callbacks->common.on_remote_data_track_unpublished && callbacks->on_remote_data_track_unpublished) ||
        (callbacks->common.on_text_stream_received && callbacks->on_text_stream_received)) {
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    }
    return SetDataCallbacks(room, &callbacks->common, nullptr, callbacks);
}

cohavora_status cohavora_room_get_reliable_buffered_amount(cohavora_room* room, uint64_t* bytes) {
    if (!room || !room->state || !bytes) return COHAVORA_STATUS_INVALID_ARGUMENT;
    try {
        std::lock_guard lock(room->state->state_mutex);
        if (room->state->destroyed || !room->state->native_room ||
            room->state->native_room->retired()) return COHAVORA_STATUS_INVALID_STATE;
        *bytes = room->state->native_room->GetDataChannelBufferedAmount(true);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_publish_data(
    cohavora_room* room,
    const cohavora_data_publish_options* options,
    const uint8_t* payload,
    size_t payload_len) {
    try {
        if (!room || !room->state || (payload_len > 0 && !payload)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (options && !HasValidStructSize(options)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::lock_guard lock(room->state->state_mutex);
        if (room->state->destroyed || !room->state->native_room ||
            room->state->native_room->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        bool reliable = true;
        std::string topic;
        std::vector<std::string> destinations;
        if (options) {
            reliable = (options->reliable != 0);
            if (options->topic) topic = options->topic;
            if (options->destination_count > 0) {
                if (!options->destination_identities) {
                    return COHAVORA_STATUS_INVALID_ARGUMENT;
                }
                destinations.reserve(options->destination_count);
                for (size_t i = 0; i < options->destination_count; ++i) {
                    if (IsNullOrEmpty(options->destination_identities[i])) {
                        return COHAVORA_STATUS_INVALID_ARGUMENT;
                    }
                    destinations.emplace_back(options->destination_identities[i]);
                }
            }
        }
        std::vector<uint8_t> buf;
        if (payload_len > 0) {
            buf.assign(payload, payload + payload_len);
        }
        const bool ok = room->state->native_room->PublishData(
            buf, reliable, destinations, topic);
        return ok ? COHAVORA_STATUS_OK : COHAVORA_STATUS_INVALID_STATE;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_send_text(
    cohavora_room* room,
    const char* topic,
    const char* text,
    size_t text_len) {
    try {
        if (!room || !room->state || (text_len > 0 && !text)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        std::shared_ptr<livekit::LocalParticipant> local;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            local = state->native_room->local_participant();
        }
        if (!local) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        const std::string topic_str = topic ? std::string(topic) : std::string{};
        const std::string text_str = text_len > 0 ? std::string(text, text_len) : std::string{};
        try {
            (void)local->SendText(text_str, topic_str);
            return COHAVORA_STATUS_OK;
        } catch (const livekit::OperationError& err) {
            return MapOperationError(err, COHAVORA_STATUS_INTERNAL_ERROR).first;
        }
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_publish_dtmf(
    cohavora_room* room,
    uint32_t code,
    const char* digit,
    const char* const* destination_identities,
    size_t destination_count) {
    try {
        if (!room || !room->state || (destination_count > 0 && !destination_identities)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto canonical = livekit::NormalizeSipDtmfDigit(
            code, digit ? std::string_view(digit) : std::string_view{});
        if (!canonical) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::vector<std::string> destinations;
        destinations.reserve(destination_count);
        for (size_t i = 0; i < destination_count; ++i) {
            if (IsNullOrEmpty(destination_identities[i])) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            destinations.emplace_back(destination_identities[i]);
        }
        std::shared_ptr<livekit::Room> native_room;
        {
            std::lock_guard lock(room->state->state_mutex);
            if (room->state->destroyed || !room->state->native_room ||
                room->state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            native_room = room->state->native_room;
        }
        const auto status = native_room->PublishDtmfDetailed(code, *canonical, destinations);
        switch (status) {
        case livekit::Room::PublishDtmfStatus::Accepted:
            return COHAVORA_STATUS_OK;
        case livekit::Room::PublishDtmfStatus::InvalidArgument:
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        case livekit::Room::PublishDtmfStatus::EncryptionUnsupported:
            return COHAVORA_STATUS_UNSUPPORTED;
        case livekit::Room::PublishDtmfStatus::Unavailable:
        default:
            return COHAVORA_STATUS_INVALID_STATE;
        }
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_publish_data_track_async(
    cohavora_room* room,
    const cohavora_data_track_publish_options* options,
    cohavora_data_track_publish_fn on_complete,
    void* user_data) {
    try {
        if (!room || !room->state || !HasValidStructSize(options) ||
            IsNullOrEmpty(options->name)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        livekit::DataTrackPublishOptions pub_opts;
        pub_opts.name = options->name;
        std::weak_ptr<RoomState> weak_state = state;

        asio::co_spawn(
            state->io_ctx->get_executor(),
            [weak_state, pub_opts = std::move(pub_opts), on_complete, user_data]() mutable
                -> asio::awaitable<void> {
                auto owner = weak_state.lock();
                if (!owner) co_return;
                cohavora_status final_status = COHAVORA_STATUS_OK;
                std::string safe_detail = "published";
                cohavora_local_data_track* out_handle = nullptr;
                try {
                    auto local = owner->native_room ? owner->native_room->local_participant() : nullptr;
                    if (!local) {
                        final_status = COHAVORA_STATUS_INVALID_STATE;
                        safe_detail = "local_participant_unavailable";
                    } else {
                        auto res = co_await local->PublishDataTrackAsync(std::move(pub_opts));
                        if (res.ok()) {
                            auto holder = std::make_unique<cohavora_local_data_track>();
                            holder->track = std::move(res.value());
                            out_handle = holder.release();
                        } else {
                            final_status = MapPublishDataTrackError(res.error().code);
                            safe_detail = livekit::secure_log::SanitizeForOutput(res.error().message);
                        }
                    }
                } catch (...) {
                    final_status = COHAVORA_STATUS_INTERNAL_ERROR;
                    safe_detail = livekit::secure_log::ExceptionSummary("publish_data_track");
                }
                if (on_complete) {
                    if (auto ticket = owner->gate->TryEnter()) {
                        on_complete(final_status, out_handle, safe_detail.c_str(), user_data);
                    } else {
                        delete out_handle;
                    }
                } else {
                    delete out_handle;
                }
            },
            asio::detached);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_data_track_try_push(
    cohavora_local_data_track* track,
    const uint8_t* payload,
    size_t payload_len,
    uint8_t has_user_timestamp,
    uint64_t user_timestamp) {
    try {
        if (!track || !track->track || (payload_len > 0 && !payload)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const std::optional<uint64_t> ts = has_user_timestamp
            ? std::optional<uint64_t>(user_timestamp)
            : std::nullopt;
        const auto res = track->track->TryPush(payload, payload_len, ts);
        return res.ok() ? COHAVORA_STATUS_OK : MapTryPushError(res.error().code);
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_data_track_sid(
    const cohavora_local_data_track* track,
    char* out_buf,
    size_t out_cap) {
    try {
        if (!track || !track->track || !out_buf || out_cap == 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const std::string sid = track->track->sid();
        if (sid.size() + 1 > out_cap) {
            return COHAVORA_STATUS_BUFFER_TOO_SMALL;
        }
        std::memcpy(out_buf, sid.c_str(), sid.size() + 1);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_data_track_unpublish(cohavora_local_data_track* track) {
    try {
        if (track && track->track) {
            track->track->UnpublishDataTrack();
        }
    } catch (...) {
    }
}

void cohavora_data_track_destroy(cohavora_local_data_track* track) {
    delete track;
}

static cohavora_status SubscribeDataTrackAsync(
    cohavora_room* room,
    const char* track_sid,
    const cohavora_data_track_subscribe_options* options,
    cohavora_remote_data_track_frame_fn on_frame,
    cohavora_remote_data_track_closed_fn on_closed,
    cohavora_remote_data_track_frame_v2_fn on_frame_v2,
    cohavora_remote_data_track_closed_v2_fn on_closed_v2,
    void* stream_user_data,
    cohavora_remote_data_track_subscribe_fn on_complete,
    void* complete_user_data) {
    try {
        if (!room || !room->state || IsNullOrEmpty(track_sid)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (options) {
            if (!HasValidStructSize(options)) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            if (options->has_target_fps &&
                (!std::isfinite(options->target_fps) ||
                 options->target_fps <= 0.0 ||
                 options->target_fps > static_cast<double>(UINT32_MAX))) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
        }

        const auto state = room->state;
        std::shared_ptr<livekit::Room> native_room;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            native_room = state->native_room;
        }

        const std::string sid(track_sid);
        RemoteDataTrackBinding binding;
        {
            std::lock_guard data_lock(state->data_mutex);
            if (auto it = state->remote_data_tracks.find(sid); it != state->remote_data_tracks.end()) {
                if (it->second.active()) binding = it->second;
                else state->remote_data_tracks.erase(it);
            }
        }
        if (!binding.track) {
            const auto remotes = native_room->remote_participants();
            for (const auto& [id, rp] : remotes) {
                if (!rp) continue;
                if (auto found = rp->get_data_track(sid)) {
                    auto member = native_room->remote_participant_ticket(rp).lock();
                    if (!member || member->key.sid != id ||
                        id.find('\0') != std::string::npos ||
                        member->key.identity.find('\0') != std::string::npos) continue;
                    binding = {found, rp, member, id};
                    std::lock_guard data_lock(state->data_mutex);
                    if (!binding.active()) return COHAVORA_STATUS_NOT_FOUND;
                    auto [it, inserted] = state->remote_data_tracks.try_emplace(sid, binding);
                    if (!inserted && it->second.track != found) return COHAVORA_STATUS_NOT_FOUND;
                    break;
                }
            }
        }
        if (!binding.track) {
            return COHAVORA_STATUS_NOT_FOUND;
        }

        livekit::DataTrackSubscribeOptions sub_opts;
        if (options) {
            if (options->buffer_size > 0) {
                sub_opts.buffer_size = options->buffer_size;
            }
            if (options->has_target_fps) {
                const long long rounded = std::llround(options->target_fps);
                sub_opts.target_fps = static_cast<uint32_t>(
                    std::max<long long>(1LL, rounded));
            }
            if (options->max_partial_frames > 0) {
                binding.track->SetPipelineOptions(
                    livekit::DataTrackPipelineOptions{options->max_partial_frames});
            }
        }

        std::weak_ptr<RoomState> weak_state = state;
        asio::co_spawn(
            state->io_ctx->get_executor(),
            [weak_state, binding = std::move(binding), sub_opts,
             on_frame, on_closed, on_frame_v2, on_closed_v2, stream_user_data,
             on_complete, complete_user_data]() mutable -> asio::awaitable<void> {
                auto owner = weak_state.lock();
                if (!owner) co_return;

                cohavora_status final_status = COHAVORA_STATUS_OK;
                std::string safe_detail = "subscribed";
                cohavora_remote_data_track_stream* out_handle = nullptr;

                try {
                    auto res = co_await binding.track->SubscribeAsync(std::move(sub_opts));
                    if (res.ok() && res.value()) {
                        auto stream_state = std::make_shared<RemoteDataTrackStreamState>();
                        stream_state->room_state = owner;
                        stream_state->stream = res.value();
                        const auto sub = NewDataSubscription(std::move(binding));
                        stream_state->subscription = sub;
                        stream_state->on_frame = on_frame;
                        stream_state->on_closed = on_closed;
                        stream_state->on_frame_v2 = on_frame_v2;
                        stream_state->on_closed_v2 = on_closed_v2;
                        stream_state->user_data = stream_user_data;
                        {
                            std::lock_guard data_lock(owner->data_mutex);
                            std::erase_if(owner->active_remote_data_streams, [](const auto& w) { return w.expired(); });
                            owner->active_remote_data_streams.push_back(stream_state);
                        }
                        if (!CurrentDataSubscription(stream_state, sub->id)) {
                            stream_state->Close(false);
                            final_status = COHAVORA_STATUS_CANCELLED;
                            safe_detail = "subscription_retired";
                        } else {
                            auto holder = std::make_unique<cohavora_remote_data_track_stream>();
                            holder->state = stream_state;
                            InstallDataStreamCallbacks(stream_state, sub->id);
                            out_handle = holder.release();
                        }
                    } else if (!res.ok()) {
                        final_status = MapSubscribeDataTrackError(res.error().code);
                        safe_detail = livekit::secure_log::SanitizeForOutput(res.error().message);
                    } else {
                        final_status = COHAVORA_STATUS_INTERNAL_ERROR;
                        safe_detail = "subscribe_stream_null";
                    }
                } catch (...) {
                    final_status = COHAVORA_STATUS_INTERNAL_ERROR;
                    safe_detail = livekit::secure_log::ExceptionSummary("subscribe_data_track");
                }

                if (on_complete) {
                    if (auto ticket = owner->gate->TryEnter()) {
                        on_complete(final_status, out_handle, safe_detail.c_str(), complete_user_data);
                    } else if (out_handle) {
                        if (out_handle->state) out_handle->state->Close(false);
                        delete out_handle;
                    }
                } else if (out_handle) {
                    if (out_handle->state) out_handle->state->Close(false);
                    delete out_handle;
                }
            },
            asio::detached);

        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_subscribe_data_track_async(
    cohavora_room* room, const char* track_sid, const cohavora_data_track_subscribe_options* options,
    cohavora_remote_data_track_frame_fn on_frame, cohavora_remote_data_track_closed_fn on_closed,
    void* stream_user_data, cohavora_remote_data_track_subscribe_fn on_complete, void* complete_user_data) {
    return SubscribeDataTrackAsync(room, track_sid, options, on_frame, on_closed, nullptr, nullptr,
                                   stream_user_data, on_complete, complete_user_data);
}

cohavora_status cohavora_room_subscribe_data_track_async_v2(
    cohavora_room* room, const char* track_sid, const cohavora_data_track_subscribe_options* options,
    cohavora_remote_data_track_frame_v2_fn on_frame, cohavora_remote_data_track_closed_v2_fn on_closed,
    void* stream_user_data, cohavora_remote_data_track_subscribe_fn on_complete, void* complete_user_data) {
    return SubscribeDataTrackAsync(room, track_sid, options, nullptr, nullptr, on_frame, on_closed,
                                   stream_user_data, on_complete, complete_user_data);
}

uint64_t cohavora_remote_data_track_subscription_id_v1(const cohavora_remote_data_track_stream* stream) {
    try {
        if (!stream || !stream->state) return 0;
        auto owner = stream->state->room_state.lock();
        if (!owner) return 0;
        std::lock_guard lock(owner->data_mutex);
        return stream->state->subscription ? stream->state->subscription->id : 0;
    } catch (...) {
        return 0;
    }
}

uint8_t cohavora_remote_data_track_is_current_v1(const cohavora_remote_data_track_stream* stream) {
    try {
        return stream && CurrentDataSubscription(stream->state) ? 1u : 0u;
    } catch (...) {
        return 0;
    }
}

cohavora_status cohavora_remote_data_track_set_pipeline_options(
    cohavora_remote_data_track_stream* stream,
    uint32_t max_partial_frames) {
    try {
        if (!stream || !stream->state || max_partial_frames == 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto sub = CurrentDataSubscription(stream->state);
        if (!sub) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        sub->source.track->SetPipelineOptions(
            livekit::DataTrackPipelineOptions{max_partial_frames});
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_remote_data_track_close(cohavora_remote_data_track_stream* stream) {
    try {
        if (stream && stream->state) {
            stream->state->Close(true);
        }
    } catch (...) {
    }
}

void cohavora_remote_data_track_destroy(cohavora_remote_data_track_stream* stream) {
    try {
        if (stream) {
            if (stream->state) {
                stream->state->Close(true);
            }
            delete stream;
        }
    } catch (...) {
    }
}

cohavora_status cohavora_room_register_rpc_method_v2(
    cohavora_room* room,
    const char* method_name,
    cohavora_rpc_handler_v2_fn handler,
    void* user_data) {
    try {
        if (!room || !room->state || IsNullOrEmpty(method_name) || !handler) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        std::shared_ptr<livekit::LocalParticipant> local;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            local = state->native_room->local_participant();
        }
        std::string method(method_name);
        {
            std::lock_guard rpc_lock(state->rpc_mutex);
            RegisteredRpcBinding binding;
            binding.handler_v2 = handler;
            binding.user_data = user_data;
            state->registered_rpcs[method] = binding;
        }
        if (local) {
            local->registerRpcMethod(
                method, MakeRpcBridgeHandlerV2(state, method, handler, user_data));
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_unregister_rpc_method(
    cohavora_room* room,
    const char* method_name) {
    try {
        if (!room || !room->state || IsNullOrEmpty(method_name)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        std::shared_ptr<livekit::LocalParticipant> local;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            if (state->native_room) {
                local = state->native_room->local_participant();
            }
        }
        std::string method(method_name);
        {
            std::lock_guard rpc_lock(state->rpc_mutex);
            state->registered_rpcs.erase(method);
        }
        if (local) {
            local->unregisterRpcMethod(method);
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_perform_rpc_v2_async(
    cohavora_room* room,
    const char* destination_identity,
    const char* method_name,
    const char* payload,
    size_t payload_len,
    uint32_t timeout_ms,
    cohavora_rpc_response_v2_fn on_complete,
    void* user_data) {
    try {
        if (!room || !room->state || IsNullOrEmpty(destination_identity) ||
            IsNullOrEmpty(method_name) || (payload_len > 0 && !payload)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        std::string dest(destination_identity);
        std::string method(method_name);
        std::string body = payload_len > 0 ? std::string(payload, payload_len) : std::string{};
        const double timeout_sec = timeout_ms > 0 ? static_cast<double>(timeout_ms) / 1000.0 : 15.0;
        std::weak_ptr<RoomState> weak_state = state;

        asio::co_spawn(
            state->io_ctx->get_executor(),
            [weak_state, dest = std::move(dest), method = std::move(method),
             body = std::move(body), timeout_sec, on_complete, user_data]() mutable
                -> asio::awaitable<void> {
                auto owner = weak_state.lock();
                if (!owner) co_return;
                cohavora_status final_status = COHAVORA_STATUS_OK;
                int32_t rpc_err_code = 0;
                std::string resp_payload;
                std::string safe_detail = "ok";
                std::string resp_error_data;
                try {
                    auto local = owner->native_room ? owner->native_room->local_participant() : nullptr;
                    if (!local) {
                        final_status = COHAVORA_STATUS_INVALID_STATE;
                        safe_detail = "local_participant_unavailable";
                    } else {
                        resp_payload = co_await local->performRpc(dest, method, body, timeout_sec);
                    }
                } catch (const livekit::RpcError& err) {
                    rpc_err_code = static_cast<int32_t>(err.code());
                    final_status = (err.code() == livekit::RpcErrorCode::TIMEOUT ||
                                    err.code() == livekit::RpcErrorCode::CONNECTION_TIMEOUT)
                        ? COHAVORA_STATUS_TIMEOUT
                        : COHAVORA_STATUS_RPC_ERROR;
                    safe_detail = livekit::secure_log::SanitizeForOutput(err.message());
                    resp_error_data = err.data();
                } catch (...) {
                    final_status = COHAVORA_STATUS_INTERNAL_ERROR;
                    safe_detail = livekit::secure_log::ExceptionSummary("perform_rpc_v2");
                }
                if (on_complete) {
                    if (auto ticket = owner->gate->TryEnter()) {
                        on_complete(
                            final_status,
                            rpc_err_code,
                            resp_payload.data(),
                            resp_payload.size(),
                            safe_detail.c_str(),
                            resp_error_data.data(),
                            resp_error_data.size(),
                            user_data);
                    }
                }
            },
            asio::detached);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_set_e2ee_callbacks(
    cohavora_room* room,
    const cohavora_room_e2ee_callbacks* callbacks) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (callbacks && !HasValidStructSize(callbacks)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::lock_guard lock(room->state->state_mutex);
        if (room->state->destroyed) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::lock_guard e2ee_lock(room->state->e2ee_mutex);
        room->state->e2ee_callbacks = callbacks ? *callbacks : cohavora_room_e2ee_callbacks{};
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_e2ee_enable(
    cohavora_room* room,
    const cohavora_e2ee_options* options) {
    try {
        if (!room || !room->state || !HasValidStructSize(options) ||
            (options->shared_key_len > 0 && !options->shared_key)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto enc_type = ParseEncryptionType(options->encryption_type);
        if (!enc_type) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (!livekit::IsE2eeMediaBackendAvailable() &&
            *enc_type != livekit::EncryptionType::NONE) {
            return COHAVORA_STATUS_E2EE_UNAVAILABLE;
        }

        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }

        livekit::KeyProviderOptions kp_opts;
        kp_opts.shared_key = (options->shared_key_mode != 0);
        if (options->key_ring_size > 0) {
            kp_opts.key_ring_size = options->key_ring_size;
        }
        if (options->key_index < 0 || options->key_index >= kp_opts.key_ring_size) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        auto kp = std::make_shared<livekit::KeyProvider>(kp_opts);
        if (options->shared_key && options->shared_key_len > 0) {
            std::vector<uint8_t> key(
                options->shared_key, options->shared_key + options->shared_key_len);
            struct WipeGuard {
                std::vector<uint8_t>& buf;
                ~WipeGuard() {
                    if (!buf.empty()) OPENSSL_cleanse(buf.data(), buf.size());
                }
            } wipe{key};
            kp->SetSharedKey(key, options->key_index);
        }

        livekit::E2eeOptions e2ee_opts;
        e2ee_opts.encryption_type = *enc_type;
        e2ee_opts.key_provider = std::move(kp);
        e2ee_opts.data_packet_key_index = options->key_index;
        e2ee_opts.media_key_index = options->key_index;

        try {
            state->native_room->EnableE2ee(e2ee_opts);
            return COHAVORA_STATUS_OK;
        } catch (const livekit::OperationError& err) {
            return MapOperationError(err, COHAVORA_STATUS_E2EE_FAILED).first;
        } catch (const std::logic_error&) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_e2ee_set_shared_key(
    cohavora_room* room,
    const uint8_t* key,
    size_t key_len,
    int32_t key_index) {
    try {
        if (!room || !room->state || (key_len > 0 && !key) || key_index < 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        std::shared_ptr<livekit::E2eeManager> mgr;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            mgr = state->native_room->e2ee_manager();
        }
        if (!mgr || !mgr->key_provider()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::vector<uint8_t> key_vec;
        struct WipeGuard {
            std::vector<uint8_t>& buf;
            ~WipeGuard() {
                if (!buf.empty()) OPENSSL_cleanse(buf.data(), buf.size());
            }
        } wipe{key_vec};
        if (key_len > 0) {
            key_vec.assign(key, key + key_len);
        }
        try {
            mgr->SetSharedKey(key_vec, key_index);
            return COHAVORA_STATUS_OK;
        } catch (const std::exception&) {
            return COHAVORA_STATUS_E2EE_FAILED;
        }
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_e2ee_ratchet_shared_key(
    cohavora_room* room,
    int32_t key_index,
    uint8_t* out_key_buf,
    size_t out_key_cap,
    size_t* out_key_len) {
    try {
        if (!room || !room->state || key_index < 0 ||
            (out_key_buf && out_key_cap == 0)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        std::shared_ptr<livekit::E2eeManager> mgr;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            mgr = state->native_room->e2ee_manager();
        }
        if (!mgr || !mgr->key_provider()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        if (out_key_buf && out_key_cap < 32) {
            if (out_key_len) *out_key_len = 32;
            return COHAVORA_STATUS_BUFFER_TOO_SMALL;
        }
        auto derived = mgr->RatchetSharedKey(key_index);
        struct WipeGuard {
            std::vector<uint8_t>& buf;
            ~WipeGuard() {
                if (!buf.empty()) OPENSSL_cleanse(buf.data(), buf.size());
            }
        } wipe{derived};
        if (derived.empty()) {
            return COHAVORA_STATUS_E2EE_FAILED;
        }
        if (out_key_len) {
            *out_key_len = derived.size();
        }
        if (out_key_buf) {
            if (out_key_cap < derived.size()) {
                return COHAVORA_STATUS_BUFFER_TOO_SMALL;
            }
            std::memcpy(out_key_buf, derived.data(), derived.size());
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_e2ee_get_status(
    cohavora_room* room,
    cohavora_e2ee_status* out_status) {
    try {
        if (!room || !room->state || !HasValidStructSize(out_status)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        std::shared_ptr<livekit::Room> native_room;
        std::shared_ptr<livekit::E2eeManager> mgr;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            native_room = state->native_room;
            mgr = native_room->e2ee_manager();
        }
        std::memset(out_status, 0, sizeof(*out_status));
        out_status->struct_size = sizeof(*out_status);
        out_status->backend_available = livekit::IsE2eeMediaBackendAvailable() ? 1 : 0;
        if (!mgr) {
            out_status->enabled = 0;
            out_status->encryption_type = COHAVORA_E2EE_ENCRYPTION_NONE;
            return COHAVORA_STATUS_OK;
        }

        const auto dp_state = mgr->data_packet_state();
        out_status->enabled = mgr->enabled() ? 1 : 0;
        out_status->encryption_type = MapEncryptionType(mgr->encryption_type());
        out_status->policy_revision = dp_state.policy_revision;
        if (auto kp = mgr->key_provider()) {
            if (auto epoch = kp->MediaInstallEpoch()) {
                out_status->install_epoch = epoch->load(std::memory_order_acquire);
            }
        }
        const auto obs_list = mgr->media_observations();
        uint64_t latest_gen = 0;
        for (const auto& obs : obs_list) {
            if (obs && !obs->retired.load(std::memory_order_acquire) &&
                obs->generation > latest_gen) {
                latest_gen = obs->generation;
            }
        }
        if (latest_gen != 0) {
            const auto media_status = mgr->ReadMediaStatus(latest_gen);
            out_status->active_track_count = static_cast<uint32_t>(media_status.tracks.size());
            uint32_t protected_count = 0;
            for (const auto& t : media_status.tracks) {
                if (t.protected_after_current_install) {
                    ++protected_count;
                }
            }
            out_status->protected_track_count = protected_count;
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_e2ee_recover_shared_key(
    cohavora_room* room,
    const uint8_t* key,
    size_t key_len,
    uint64_t expected_generation) {
    std::vector<uint8_t> material;
    auto wipe_material = [&]() noexcept {
        if (!material.empty()) {
            OPENSSL_cleanse(material.data(), material.size());
            material.clear();
        }
    };
    std::shared_ptr<livekit::MeetingSecretHandle> secret;
    auto revoke_secret = [&]() noexcept {
        wipe_material();
        if (secret) {
            secret->Revoke();
            secret.reset();
        }
    };
    try {
        if (!room || !room->state || !key || key_len == 0 || key_len > 4096) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        material.assign(key, key + key_len);
        try {
            secret = livekit::MeetingSecretHandle::Create(std::move(material));
            wipe_material();
        } catch (const livekit::EncryptionRequestException&) {
            revoke_secret();
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (!livekit::IsE2eeMediaBackendAvailable()) {
            revoke_secret();
            return COHAVORA_STATUS_E2EE_UNAVAILABLE;
        }
        if (expected_generation == 0) {
            revoke_secret();
            return COHAVORA_STATUS_INVALID_STATE;
        }
        auto state = room->state;
        std::shared_ptr<livekit::Room> native;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->connect_in_flight || state->disconnect_in_flight) {
                revoke_secret();
                return COHAVORA_STATUS_INVALID_STATE;
            }
            native = state->native_room;
        }
        auto ticket = state->gate->TryEnter();
        if (!native || !ticket || native->retired()) {
            revoke_secret();
            return COHAVORA_STATUS_INVALID_STATE;
        }
        if (native->connection_state() != livekit::ConnectionState::Connected ||
            native->session_generation() != expected_generation) {
            revoke_secret();
            return COHAVORA_STATUS_INVALID_STATE;
        }
        if (!native->RecoverE2eeSharedKey(secret, expected_generation)) {
            const bool state_ok =
                !native->retired() &&
                native->connection_state() == livekit::ConnectionState::Connected &&
                native->session_generation() == expected_generation;
            revoke_secret();
            return state_ok ? COHAVORA_STATUS_E2EE_FAILED : COHAVORA_STATUS_INVALID_STATE;
        }
        revoke_secret();
        return COHAVORA_STATUS_OK;
    } catch (...) {
        revoke_secret();
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

namespace {

struct TokenSourceState final : public std::enable_shared_from_this<TokenSourceState> {
    std::shared_ptr<livekit::KernelRuntime> runtime_lease;
    std::shared_ptr<AsyncTeardownTracker> teardown_tracker;
    std::shared_ptr<asio::ssl::context> ssl_ctx;
    std::shared_ptr<asio::io_context> io_ctx;
    asio::executor_work_guard<asio::io_context::executor_type> work_guard;
    std::thread io_thread;
    std::shared_ptr<AbiCallbackGate> gate;
    std::shared_ptr<livekit::IConfigurableTokenSource> source;
    std::shared_ptr<livekit::CachingTokenSource> caching;
    std::mutex mutex;
    std::condition_variable drain_cv;
    std::size_t active_fetches = 0;
    bool destroyed = false;

    TokenSourceState(std::shared_ptr<livekit::KernelRuntime> lease,
                     std::shared_ptr<AsyncTeardownTracker> tracker,
                     std::shared_ptr<asio::ssl::context> ssl)
        : runtime_lease(std::move(lease))
        , teardown_tracker(std::move(tracker))
        , ssl_ctx(std::move(ssl))
        , io_ctx(std::make_shared<asio::io_context>())
        , work_guard(asio::make_work_guard(*io_ctx))
        , gate(std::make_shared<AbiCallbackGate>()) {}

    void StartIoThread() {
        io_thread = std::thread([ctx = io_ctx] { ctx->run(); });
    }

    void ResetOwnedResources() noexcept {
        work_guard.reset();
        source.reset();
        caching.reset();
        io_ctx.reset();
        ssl_ctx.reset();
        runtime_lease.reset();
    }
};

cohavora_status MapTokenErrorStatus(livekit::TokenSourceErrorCode code) noexcept {
    switch (code) {
    case livekit::TokenSourceErrorCode::Ok:
        return COHAVORA_STATUS_OK;
    case livekit::TokenSourceErrorCode::InvalidArgument:
    case livekit::TokenSourceErrorCode::InvalidUrl:
    case livekit::TokenSourceErrorCode::PolicyRejected:
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    case livekit::TokenSourceErrorCode::Timeout:
        return COHAVORA_STATUS_TIMEOUT;
    case livekit::TokenSourceErrorCode::Cancelled:
        return COHAVORA_STATUS_CANCELLED;
    case livekit::TokenSourceErrorCode::NetworkError:
    case livekit::TokenSourceErrorCode::HttpStatusError:
    case livekit::TokenSourceErrorCode::InvalidResponse:
    default:
        return COHAVORA_STATUS_CONNECT_FAILED;
    }
}

bool ParseTokenRequestOptionsJson(const char* raw_json, livekit::TokenRequestOptions& out) noexcept {
    if (IsNullOrEmpty(raw_json)) {
        out = livekit::TokenRequestOptions{};
        return true;
    }
    return livekit::ParseTokenRequestOptionsJson(std::string_view(raw_json), out);
}

} // namespace

struct cohavora_token_source {
    std::shared_ptr<TokenSourceState> state;
};

cohavora_status cohavora_token_source_create_endpoint(
    cohavora_kernel_runtime* runtime,
    const cohavora_token_endpoint_options* options,
    cohavora_token_source** out_source) {
    try {
        if (!runtime || !runtime->lease || !HasValidStructSize(options) ||
            IsNullOrEmpty(options->url) || !out_source) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        *out_source = nullptr;

        livekit::TokenEndpointOptions ep_opts;
        ep_opts.url = options->url;
        ep_opts.method = !IsNullOrEmpty(options->method) ? std::string(options->method) : std::string("POST");
        ep_opts.timeout = std::chrono::milliseconds(options->timeout_ms > 0 ? options->timeout_ms : 5000u);
        ep_opts.url_policy.allow_insecure = (options->allow_insecure_transport != 0);
        ep_opts.url_policy.require_secure = !ep_opts.url_policy.allow_insecure;

        std::error_code admission_ec;
        if (!livekit::AdmitCredentialUrl(
                ep_opts.url, livekit::CredentialUrlKind::Http, ep_opts.url_policy, admission_ec)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        if (!IsNullOrEmpty(options->headers_json)) {
            const auto hj = nlohmann::json::parse(options->headers_json, nullptr, false);
            if (hj.is_discarded() || !hj.is_object()) {
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            for (auto it = hj.begin(); it != hj.end(); ++it) {
                if (!it.value().is_string()) {
                    return COHAVORA_STATUS_INVALID_ARGUMENT;
                }
                ep_opts.headers.emplace_back(it.key(), it.value().get<std::string>());
            }
        }

        std::shared_ptr<asio::ssl::context> ssl_ctx;
        if (const auto& policy = runtime->lease->tls_policy(); policy) {
            ssl_ctx = std::make_shared<asio::ssl::context>(asio::ssl::context::tls_client);
            livekit::EnsureSystemCertificatesLoaded(*ssl_ctx, policy);
        }

        auto state = std::make_shared<TokenSourceState>(
            runtime->lease, runtime->teardown_tracker, ssl_ctx);
        auto endpoint = std::make_shared<livekit::EndpointTokenSource>(
            std::move(ep_opts), ssl_ctx.get());
        if (options->cache_refresh_margin_s > 0u) {
            state->caching = std::make_shared<livekit::CachingTokenSource>(
                std::static_pointer_cast<livekit::IConfigurableTokenSource>(endpoint),
                std::chrono::seconds(options->cache_refresh_margin_s));
            state->source = state->caching;
        } else {
            state->source = std::move(endpoint);
        }
        state->StartIoThread();

        auto handle = std::make_unique<cohavora_token_source>();
        handle->state = std::move(state);
        *out_source = handle.release();
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_token_source_fetch_async(
    cohavora_token_source* source,
    const char* request_options_json,
    cohavora_token_fetch_fn on_complete,
    void* user_data) {
    try {
        if (!source || !source->state || !on_complete) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        livekit::TokenRequestOptions req_opts;
        if (!ParseTokenRequestOptionsJson(request_options_json, req_opts)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = source->state;
        std::shared_ptr<livekit::IConfigurableTokenSource> src;
        std::shared_ptr<asio::io_context> io_ctx;
        {
            std::lock_guard lock(state->mutex);
            if (state->destroyed || !state->source || !state->io_ctx) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            src = state->source;
            io_ctx = state->io_ctx;
            ++state->active_fetches;
        }

        struct FetchActivityGuard {
            std::weak_ptr<TokenSourceState> weak;
            explicit FetchActivityGuard(std::weak_ptr<TokenSourceState> w) noexcept
                : weak(std::move(w)) {}
            ~FetchActivityGuard() {
                if (auto s = weak.lock()) {
                    {
                        std::lock_guard lock(s->mutex);
                        if (s->active_fetches > 0) {
                            --s->active_fetches;
                        }
                    }
                    s->drain_cv.notify_all();
                }
            }
        };

        std::weak_ptr<TokenSourceState> weak_state = state;
        auto activity_guard = std::make_shared<FetchActivityGuard>(weak_state);
        state.reset();

        asio::co_spawn(
            io_ctx->get_executor(),
            [weak_state, activity_guard = std::move(activity_guard), src = std::move(src),
             req_opts = std::move(req_opts), on_complete, user_data]() mutable
                -> asio::awaitable<void> {
                auto keep_activity = std::move(activity_guard);
                (void)keep_activity;
                if (weak_state.expired()) {
                    co_return;
                }
                cohavora_status st = COHAVORA_STATUS_OK;
                int32_t http_status = 0;
                std::string server_url;
                std::string token;
                std::string p_name;
                std::string r_name;
                std::string detail = "ok";
                struct TokenScrubber {
                    std::string& buf;
                    ~TokenScrubber() {
                        if (!buf.empty()) {
                            OPENSSL_cleanse(buf.data(), buf.size());
                        }
                    }
                } scrub_token{token};
                try {
                    auto res = co_await src->Fetch(req_opts);
                    http_status = res.error.http_status;
                    if (res.ok()) {
                        server_url = std::move(res.response->server_url);
                        token = std::move(res.response->participant_token);
                        if (!res.response->participant_token.empty()) {
                            OPENSSL_cleanse(res.response->participant_token.data(),
                                            res.response->participant_token.size());
                        }
                        if (res.response->participant_name) p_name = *res.response->participant_name;
                        if (res.response->room_name) r_name = *res.response->room_name;
                    } else {
                        st = MapTokenErrorStatus(res.error.code);
                        detail = res.error.safe_message.empty()
                            ? std::string("token fetch failed")
                            : livekit::secure_log::SanitizeForOutput(res.error.safe_message);
                    }
                } catch (...) {
                    st = COHAVORA_STATUS_INTERNAL_ERROR;
                    detail = livekit::secure_log::ExceptionSummary("token_fetch");
                }
                if (auto owner = weak_state.lock()) {
                    if (auto ticket = owner->gate->TryEnter()) {
                        on_complete(st, http_status, server_url.c_str(), token.c_str(),
                                    p_name.c_str(), r_name.c_str(), detail.c_str(), user_data);
                    }
                }
            },
            asio::detached);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_token_source_invalidate(cohavora_token_source* source) {
    try {
        if (!source || !source->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::lock_guard lock(source->state->mutex);
        if (source->state->destroyed) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        if (source->state->caching) {
            source->state->caching->Invalidate();
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_token_source_destroy(cohavora_token_source* source) {
    try {
        if (!source) return;
        std::unique_ptr<cohavora_token_source> owned(source);
        auto state = std::move(owned->state);
        owned.reset();
        if (!state) return;

        std::shared_ptr<livekit::IConfigurableTokenSource> src;
        {
            std::lock_guard lock(state->mutex);
            if (state->destroyed) return;
            state->destroyed = true;
            src = state->source;
        }

        const bool on_io_thread =
            state->io_thread.joinable() &&
            state->io_thread.get_id() == std::this_thread::get_id();
        const bool in_callback =
            state->gate && state->gate->InCallbackOnThisThread();

        if (on_io_thread || in_callback) {
            if (state->gate) {
                state->gate->CloseWithoutDrain();
            }
            if (src) {
                src->Cancel();
                src.reset();
            }
            state->work_guard.reset();
            if (state->io_ctx) {
                state->io_ctx->stop();
            }
            if (state->io_thread.joinable()) {
                auto thread_ptr = std::make_shared<std::thread>(std::move(state->io_thread));
                auto tracker = state->teardown_tracker;
                auto finalize = [s = std::move(state), thread_ptr]() mutable {
                    if (thread_ptr && thread_ptr->joinable()) {
                        thread_ptr->join();
                    }
                    if (s) {
                        s->ResetOwnedResources();
                    }
                };
                if (tracker) {
                    try {
                        tracker->Spawn(finalize);
                        return;
                    } catch (...) {
                    }
                }
                std::thread(std::move(finalize)).detach();
            } else {
                state->ResetOwnedResources();
                state->teardown_tracker.reset();
            }
            return;
        }

        if (src) {
            src->Cancel();
            src.reset();
        }
        state->work_guard.reset();
        {
            std::unique_lock lock(state->mutex);
            state->drain_cv.wait_for(
                lock,
                std::chrono::milliseconds(200),
                [&state]() { return state->active_fetches == 0; });
        }
        if (state->gate) {
            state->gate->CloseAndDrain();
        }
        if (state->io_ctx) {
            state->io_ctx->stop();
        }
        if (state->io_thread.joinable()) {
            state->io_thread.join();
        }
        state->ResetOwnedResources();
        state->teardown_tracker.reset();
    } catch (...) {
    }
}

#if defined(COHAVORA_ENABLE_AUTOMATION_WS)
struct cohavora_automation_ws_request {
    cohavora::automation::CompleteFn complete;
    std::atomic<bool> completed{false};
};

struct cohavora_automation_ws_server {
    cohavora::automation::AutomationWsServer server;
};

uint8_t cohavora_automation_ws_is_supported(void) {
    return 1u;
}

cohavora_automation_ws_server* cohavora_automation_ws_create(void) {
    return new (std::nothrow) cohavora_automation_ws_server();
}

cohavora_status cohavora_automation_ws_start(
    cohavora_automation_ws_server* server,
    uint16_t port,
    const char* secret,
    const char* ready_file_path,
    cohavora_automation_ws_request_fn request_cb,
    void* user_data) {
    try {
        if (!server || IsNullOrEmpty(secret) || !request_cb) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (server->server.IsRunning()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        cohavora::automation::ServerConfig cfg;
        cfg.bind_address = "127.0.0.1";
        cfg.port = port;
        cfg.secret = secret;
        cfg.ready_file_path = ready_file_path ? ready_file_path : "";

        std::string err;
        const bool started = server->server.Start(
            std::move(cfg),
            [request_cb, user_data](
                std::string_view req_type,
                const nlohmann::json& req_data,
                cohavora::automation::CompleteFn complete) {
                auto* req = new (std::nothrow) cohavora_automation_ws_request{
                    std::move(complete),
                    false,
                };
                if (!req) {
                    return;
                }
                try {
                    const std::string type_copy(req_type);
                    const std::string data_json = req_data.is_object()
                        ? req_data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace)
                        : std::string("{}");
                    request_cb(req, type_copy.c_str(), data_json.c_str(), user_data);
                } catch (...) {
                    cohavora_automation_ws_complete_request(
                        req,
                        0u,
                        static_cast<int32_t>(cohavora::automation::RequestStatusCode::InternalError),
                        "Host request callback threw an exception.",
                        nullptr);
                }
            },
            &err);
        return started ? COHAVORA_STATUS_OK : COHAVORA_STATUS_INIT_FAILED;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_automation_ws_complete_request(
    cohavora_automation_ws_request* request,
    uint8_t ok,
    int32_t status_code,
    const char* comment,
    const char* response_data_json) {
    std::unique_ptr<cohavora_automation_ws_request> owned(request);
    if (!owned) {
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    }
    try {
        if (!owned->completed.exchange(true, std::memory_order_acq_rel) && owned->complete) {
            nlohmann::json payload = nlohmann::json::object();
            if (!IsNullOrEmpty(response_data_json)) {
                auto parsed = nlohmann::json::parse(response_data_json, nullptr, false);
                if (!parsed.is_discarded() && parsed.is_object()) {
                    payload = std::move(parsed);
                }
            }
            owned->complete(cohavora::automation::RequestOutcome{
                ok != 0u,
                static_cast<cohavora::automation::RequestStatusCode>(status_code),
                comment ? std::string(comment) : std::string{},
                std::move(payload),
            });
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

uint16_t cohavora_automation_ws_bound_port(const cohavora_automation_ws_server* server) {
    if (!server) {
        return 0u;
    }
    return server->server.BoundPort();
}

cohavora_status cohavora_automation_ws_publish_event(
    cohavora_automation_ws_server* server,
    uint32_t subscription_bit,
    const char* event_type,
    const char* event_data_json) {
    try {
        if (!server || IsNullOrEmpty(event_type)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto category = static_cast<cohavora::automation::EventSubscription>(subscription_bit);
        if (!server->server.HasSubscribers(category)) {
            return COHAVORA_STATUS_OK;
        }
        server->server.PublishEvent(category, event_type, [event_data_json]() {
            if (!IsNullOrEmpty(event_data_json)) {
                auto parsed = nlohmann::json::parse(event_data_json, nullptr, false);
                if (!parsed.is_discarded() && parsed.is_object()) {
                    return parsed;
                }
            }
            return nlohmann::json::object();
        });
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_automation_ws_stop(cohavora_automation_ws_server* server) {
    if (server) {
        server->server.Stop();
    }
}

void cohavora_automation_ws_destroy(cohavora_automation_ws_server* server) {
    if (server) {
        server->server.Stop();
        delete server;
    }
}
#else
struct cohavora_automation_ws_request {
    int unused = 0;
};

struct cohavora_automation_ws_server {
    int unused = 0;
};

uint8_t cohavora_automation_ws_is_supported(void) {
    return 0u;
}

cohavora_automation_ws_server* cohavora_automation_ws_create(void) {
    return nullptr;
}

cohavora_status cohavora_automation_ws_start(
    cohavora_automation_ws_server* /*server*/,
    uint16_t /*port*/,
    const char* /*secret*/,
    const char* /*ready_file_path*/,
    cohavora_automation_ws_request_fn /*request_cb*/,
    void* /*user_data*/) {
    return COHAVORA_STATUS_UNSUPPORTED;
}

cohavora_status cohavora_automation_ws_complete_request(
    cohavora_automation_ws_request* request,
    uint8_t /*ok*/,
    int32_t /*status_code*/,
    const char* /*comment*/,
    const char* /*response_data_json*/) {
    delete request;
    return COHAVORA_STATUS_UNSUPPORTED;
}

uint16_t cohavora_automation_ws_bound_port(const cohavora_automation_ws_server* /*server*/) {
    return 0u;
}

cohavora_status cohavora_automation_ws_publish_event(
    cohavora_automation_ws_server* /*server*/,
    uint32_t /*subscription_bit*/,
    const char* /*event_type*/,
    const char* /*event_data_json*/) {
    return COHAVORA_STATUS_UNSUPPORTED;
}

void cohavora_automation_ws_stop(cohavora_automation_ws_server* /*server*/) {}

void cohavora_automation_ws_destroy(cohavora_automation_ws_server* server) {
    delete server;
}
#endif

namespace {

uint64_t Fnv1aHashIdentityV4(std::string_view identity) noexcept {
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : identity) {
        h ^= static_cast<uint64_t>(c);
        h *= 1099511628211ULL;
    }
    return h;
}

} // namespace

cohavora_status cohavora_room_fill_direct_telemetry_v4(
    const cohavora_room* room,
    cohavora_direct_telemetry_view_v4* out_view) {
    try {
        if (!room || !room->state || !out_view ||
            out_view->struct_size != sizeof(cohavora_direct_telemetry_view_v4)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto state = room->state;
        std::shared_ptr<livekit::Room> native;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            native = state->native_room;
        }
        auto ticket = state->gate->TryEnter();
        if (!native || !ticket) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        const auto steady_now = std::chrono::steady_clock::now();
        std::memset(out_view, 0, sizeof(*out_view));
        out_view->struct_size = sizeof(cohavora_direct_telemetry_view_v4);
        out_view->room_generation = native->session_generation();
        out_view->monotonic_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            steady_now.time_since_epoch()).count();
        out_view->rtt_ms = -1.0f;
        out_view->jitter_ms = -1.0f;
        out_view->tx_kbps = -1.0f;
        out_view->rx_kbps = -1.0f;
        out_view->packet_loss_ppm = std::numeric_limits<uint32_t>::max();
        out_view->fps_x100 = std::numeric_limits<uint32_t>::max();
        out_view->audio_concealed_ppm = std::numeric_limits<uint32_t>::max();
        if (native->connection_state() == livekit::ConnectionState::Connected) {
            out_view->flags |= 1u;
        }

        static std::atomic<uint64_t> g_telemetry_seq{0};
        out_view->sequence = g_telemetry_seq.fetch_add(1u, std::memory_order_relaxed) + 1u;

        std::lock_guard stats_lock(state->stats_mutex);
        const auto& b = state->stats_baseline;
        const bool same_gen = b.initialized && b.generation == out_view->room_generation;
        if (same_gen) {
            const auto extras = GetStatsExtras(*state, out_view->room_generation);
            if (std::isfinite(extras.rtt_ms) && extras.rtt_ms >= 0.0) {
                out_view->rtt_ms = static_cast<float>(extras.rtt_ms);
            }
            if (std::isfinite(extras.jitter_ms) && extras.jitter_ms >= 0.0) {
                out_view->jitter_ms = static_cast<float>(extras.jitter_ms);
            }
            if (std::isfinite(extras.video_recv_fps) && extras.video_recv_fps >= 0.0) {
                out_view->fps_x100 = static_cast<uint32_t>(std::clamp(
                    std::llround(extras.video_recv_fps * 100.0),
                    0LL,
                    static_cast<long long>(std::numeric_limits<uint32_t>::max() - 1u)));
            }
        }
        const bool window_fresh = same_gen && b.has_last_window &&
            steady_now >= b.last_fresh_window_at &&
            steady_now - b.last_fresh_window_at <= kStatsWindowLifetime;
        if (window_fresh) {
            out_view->flags |= 2u;
            if (std::isfinite(b.last_uplink_kbps) && b.last_uplink_kbps >= 0.0) {
                out_view->tx_kbps = static_cast<float>(b.last_uplink_kbps);
            }
            if (std::isfinite(b.last_downlink_kbps) && b.last_downlink_kbps >= 0.0) {
                out_view->rx_kbps = static_cast<float>(b.last_downlink_kbps);
            }
            if (std::isfinite(b.last_window_loss_pct) && b.last_window_loss_pct >= 0.0) {
                out_view->packet_loss_ppm = static_cast<uint32_t>(
                    std::clamp(b.last_window_loss_pct * 10000.0, 0.0, 1000000.0));
            }
            if (std::isfinite(b.last_window_audio_concealment_pct) &&
                b.last_window_audio_concealment_pct >= 0.0) {
                out_view->audio_concealed_ppm = static_cast<uint32_t>(
                    std::clamp(b.last_window_audio_concealment_pct * 10000.0, 0.0, 1000000.0));
            }
        }
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_fill_direct_audio_levels_v4(
    const cohavora_room* room,
    cohavora_direct_audio_level_slot_v4* out_slots,
    size_t max_slots,
    size_t* out_count) {
    try {
        if (!room || !room->state || !out_count || (max_slots > 0 && !out_slots)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        *out_count = 0;
        const auto state = room->state;
        std::shared_ptr<livekit::Room> native;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || state->disconnect_in_flight) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
            native = state->native_room;
        }
        auto ticket = state->gate->TryEnter();
        if (!native || !ticket) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        size_t written = 0;
        auto push_participant = [&](const auto& participant, bool is_local) {
            if (!participant || written >= max_slots) {
                return;
            }
            const auto snap = participant->SnapshotState();
            if (snap.identity.empty()) {
                return;
            }
            bool audio_muted = true;
            for (const auto& pub : snap.publications) {
                if (pub.kind == livekit::TrackKind::Audio) {
                    audio_muted = pub.muted;
                    break;
                }
            }
            auto& slot = out_slots[written++];
            slot.participant_hash = Fnv1aHashIdentityV4(snap.identity);
            slot.audio_level_q15 = static_cast<uint16_t>(
                std::clamp(snap.audio_level, 0.0f, 1.0f) * 32767.0f);
            slot.speaking = snap.speaking ? 1u : 0u;
            slot.muted = audio_muted ? 1u : 0u;
            slot.is_local = is_local ? 1u : 0u;
            slot.reserved[0] = 0;
            slot.reserved[1] = 0;
            slot.reserved[2] = 0;
        };

        push_participant(native->local_participant(), true);
        const auto remotes = native->remote_participants();
        for (const auto& [sid, participant] : remotes) {
            (void)sid;
            push_participant(participant, false);
        }
        *out_count = written;
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_run_perf_calibration_json(
    uint32_t flags,
    char* out_json,
    size_t out_capacity,
    size_t* out_written) {
    try {
        if (!out_written || (out_capacity > 0 && !out_json)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        *out_written = 0;
        livekit::telemetry::PerfCalibrationOptions options;
        if (flags != 0) {
            options.run_cpu = (flags & 1u) != 0;
            options.run_gpu = (flags & 2u) != 0;
            options.run_media = (flags & 4u) != 0;
        }
        const auto receipt = livekit::telemetry::RunPerfCalibrationProbe(options);
        const auto json = livekit::telemetry::PerfCalibrationReceiptToJson(receipt);
        *out_written = json.size();
        if (out_capacity < json.size() + 1u) {
            return COHAVORA_STATUS_BUFFER_TOO_SMALL;
        }
        std::memcpy(out_json, json.data(), json.size());
        out_json[json.size()] = '\0';
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

namespace livekit::c_abi_internal_test {
TlsTrustPolicyFn RuntimeTrust(cohavora_kernel_runtime* runtime) { return runtime->lease->tls_policy(); }

std::shared_ptr<livekit::Room> GetNativeRoom(cohavora_room* room) {
    return (room && room->state) ? room->state->native_room : nullptr;
}

std::shared_ptr<livekit::RoomListener> GetRoomListener(cohavora_room* room) {
    return (room && room->state) ? room->state->room_listener : nullptr;
}

cohavora_video_frame* ExtractRemoteNativeVideoFrame(const webrtc::VideoFrame& frame) {
    const auto extractor = livekit::GetNativeVideoFrameExtractor();
    if (!extractor) return nullptr;
    lk_native_frame_descriptor desc{};
    if (!extractor(frame, &desc)) return nullptr;
    if (!livekit::render::ValidateNativeFrameDescriptor(desc)) {
        if (desc.release_fn) desc.release_fn(desc.release_owner, nullptr);
        return nullptr;
    }
    desc.timestamp_us = frame.timestamp_us();
    desc.rotation_degrees = static_cast<uint32_t>(frame.rotation());
    auto handle = std::make_unique<cohavora_video_frame>();
    handle->has_native = true;
    handle->native_desc = desc;
    handle->native_buffer = frame.video_frame_buffer();
    handle->MarkNativeLeaseHeld(desc.width, desc.height);
    return handle.release();
}

cohavora_video_frame* WrapNativeDescriptor(
    const lk_native_frame_descriptor& desc) {
    if (!livekit::render::ValidateNativeFrameDescriptor(desc)) {
        return nullptr;
    }
    auto handle = std::make_unique<cohavora_video_frame>();
    handle->has_native = true;
    handle->native_desc = desc;
    handle->MarkNativeLeaseHeld(desc.width, desc.height);
    return handle.release();
}

} // namespace livekit::c_abi_internal_test
