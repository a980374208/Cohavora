// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <QtGui/QImage>

#include "src/core/track.h"
#include "src/core/participant_event.h"
#include "../core/video_capacity.h"
#include "src/render/qt_cpu_video_renderer.h"
#include "src/render/video_render_router.h"
#include "src/render/local_video_render_input.h"
#include "src/render/remote_video_frame_pipeline.h"

namespace livekit::render {

// UI-owned session that binds Track control-plane events to a single selected
// backend. Frame callbacks capture only State weak_ptr plus generation.
class VideoRenderSession final {
public:
    enum class Backend {
        QtCpu,
        Gpu,
    };

    using FrameReadyCallback = std::function<void(
        const std::string& identity,
        const QImage& image,
        VideoRenderFrame::Ptr frame)>;
    using GpuFrameReadyCallback = std::function<void(const std::string& render_key, VideoRenderFrame::Ptr frame)>;

    enum class AttachResult {
        Attached,
        AlreadyBound,
        CapacityExceeded,
        StaleBinding,
        StaleSelection,
        Inactive,
        InvalidTrack,
    };

    struct RemoteTrackSelection {
        TrackKey key;
        TrackTicket ticket;
        MediaBindingKey media_binding_key;
        MediaBindingTicket media_binding_ticket;
        std::shared_ptr<Track> track;
        std::string identity;
        std::string render_key;
        uint32_t max_fps = 0; // No rate ceiling; latest semantics preserve an accepted tail.
    };

    struct SelectionResult {
        uint64_t coordinator_session = 0;
        uint64_t policy_revision = 0;
        size_t requested = 0;
        size_t attached = 0;
        std::vector<std::pair<std::string, AttachResult>> tracks;
    };

    // These counters report render activity for UI diagnostics.
    // They deliberately describe work that reached the selected backend, rather
    // than the producer-side Router counters alone.
    struct Statistics {
        VideoRenderRouter::Statistics router;
        uint64_t delivered_to_gpu = 0;
        uint64_t delivered_to_qt_cpu = 0;
        uint64_t qt_cpu_conversion_failures = 0;
        uint64_t rejected_track_attachments = 0;
        uint64_t track_frames_received = 0;
        uint64_t lease_rejected_frames = 0;
        size_t attached_track_count = 0;
        Backend backend = Backend::QtCpu;
    };

    explicit VideoRenderSession(FrameReadyCallback frame_ready_callback,
                                size_t max_active_tracks = kMaximumRemoteVideoTracks);
    ~VideoRenderSession();

    VideoRenderSession(const VideoRenderSession&) = delete;
    VideoRenderSession& operator=(const VideoRenderSession&) = delete;

    // render_key identifies a view independently of the participant (camera
    // and screen share must not overwrite one another).
    AttachResult AttachRemoteTrack(const std::shared_ptr<Track>& track, const std::string& identity,
                                   const std::string& render_key = {});
    SelectionResult ApplySelection(
        uint64_t coordinator_session,
        uint64_t policy_revision,
        const std::vector<RemoteTrackSelection>& selection);
    void RemoveTrack(const std::string& track_id);
    void RemoveTracksForIdentity(const std::string& identity);
    void RenderLatestFrames();
    void AttachLocalSource(const std::shared_ptr<VideoSource>& source, const std::string& render_key = "local");
    void DetachLocalSource();
    // UI-thread-only common dispatch, also used by the existing screen mailbox.
    void RenderFrame(const std::string& render_key, VideoRenderFrame::Ptr frame);
    void SetFrameReadyNotification(std::function<void()> callback);
    void SetAsyncCpuConversionEnabled(bool enabled);
    void SetTargetSizeHint(const std::string& render_key, QSize physical_size);
    void ClearTargetSizeHints();
    void UseGpuBackend(GpuFrameReadyCallback frame_ready_callback, bool accepts_dx11_native_frames = true);
    void UseQtCpuBackend();
    void Deactivate();

    Backend backend() const noexcept { return backend_; }
    bool active() const noexcept;
    uint64_t generation() const noexcept;
    Statistics statistics() const noexcept;

private:
    struct State {
        State(uint64_t generation_value, size_t max_active_tracks)
            : generation(generation_value), router(std::make_shared<VideoRenderRouter>(generation_value, max_active_tracks)) {}

        const uint64_t generation;
        std::atomic<bool> active{true};
        std::atomic<bool> gpu_backend_active{false};
        std::atomic<bool> gpu_accepts_dx11_native{false};
        std::shared_ptr<VideoRenderRouter> router;
        std::atomic<uint64_t> delivered_to_gpu{0};
        std::atomic<uint64_t> delivered_to_qt_cpu{0};
        std::atomic<uint64_t> qt_cpu_conversion_failures{0};
        std::atomic<uint64_t> rejected_track_attachments{0};
        std::atomic<uint64_t> track_frames_received{0};
        std::atomic<uint64_t> lease_rejected_frames{0};
        std::atomic<uint64_t> next_track_binding_generation{1};
        std::mutex notify_mutex;
        std::function<void()> frame_ready_notification;

        void NotifyFrameReady() noexcept {
            if (!active.load(std::memory_order_acquire)) return;
            std::function<void()> cb;
            try {
                {
                    std::lock_guard<std::mutex> lock(notify_mutex);
                    cb = frame_ready_notification;
                }
                if (cb && active.load(std::memory_order_acquire)) {
                    cb();
                }
            } catch (...) {
            }
        }
    };

    struct NativeFrameMailbox {
        std::mutex mutex;
        VideoRenderFrame::Ptr latest;
        uint64_t latest_token = 0;

        void Store(VideoRenderFrame::Ptr frame, uint64_t token) {
            std::lock_guard<std::mutex> lock(mutex);
            latest = std::move(frame);
            latest_token = token;
        }

        VideoRenderFrame::Ptr Take(uint64_t* out_token = nullptr) {
            std::lock_guard<std::mutex> lock(mutex);
            if (out_token) *out_token = latest_token;
            return std::move(latest);
        }
    };

    struct TrackBinding {
        std::string identity;
        std::string render_key;
        std::weak_ptr<Track> track;
        TrackKey key;
        TrackTicket ticket;
        MediaBindingKey media_binding_key;
        MediaBindingTicket media_binding_ticket;
        bool validates_lease = false;
        uint64_t binding_generation = 0;
        Track::I420VideoFrameSubscription subscription;
        std::shared_ptr<VideoFrameAdmission> admission;
        std::shared_ptr<RemoteVideoFrameConsumer> native_consumer;
        std::weak_ptr<RemoteVideoFrameEndpoint> native_endpoint;
        std::shared_ptr<NativeFrameMailbox> native_gpu_mailbox;
        uint64_t last_frame_token = 0;
    };

    struct CpuConversionQueue;

    static uint64_t NextGeneration();
    AttachResult AttachSelection(const RemoteTrackSelection& selection,
                                 bool validates_lease);
    bool BindingLeaseActive(const TrackBinding& binding) const;
    bool UseAsyncCpuConversion() const noexcept;
    void DrainCompletedCpuFrames();
    void InvalidateCpuKey(const std::string& render_key);
    QSize LookupTargetSizeHint(const std::string& render_key) const;

    std::shared_ptr<State> state_;
    std::unordered_map<std::string, TrackBinding> tracks_;
    const size_t max_active_tracks_;
    QtCpuVideoRenderer cpu_renderer_;
    std::unique_ptr<CpuConversionQueue> cpu_queue_;
    std::unordered_map<std::string, QSize> target_size_hints_;
    FrameReadyCallback frame_ready_callback_;
    GpuFrameReadyCallback gpu_frame_ready_callback_;
    LocalVideoRenderInput local_input_;
    std::weak_ptr<VideoSource> local_source_;
    std::string local_render_key_;
    Backend backend_ = Backend::QtCpu;
    bool has_frame_ready_notification_ = false;
    bool force_async_cpu_conversion_ = false;
    uint64_t selection_coordinator_session_ = 0;
    uint64_t selection_policy_revision_ = 0;
};

} // namespace livekit::render
