// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "ohos_xcomponent_renderer.h"

#include "ohos_log.h"
#include "ohos_native_frame_painter.h"
#include "ohos_native_image_reader.h"
#include "ohos_render_probe.h"
#include "platform/memory_trim.h"
#include "api/video/video_frame_buffer.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <ace/xcomponent/native_interface_xcomponent.h>
#include <native_vsync/native_vsync.h>
#include <native_window/external_window.h>
#include <qos/qos.h>
#include <malloc.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <ctime>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace livekit::ohos {
namespace {

void NoopNativeRelease(void*, const lk_native_sync_token*) noexcept {}

class RenderSlot;

struct OwnedCpuSnapshot {
    uint32_t pixel_format = COHAVORA_PIXEL_FORMAT_I420;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t rotation_degrees = 0;
    uint32_t plane_count = 0;
    uint32_t color_matrix = 0;
    uint32_t color_range = 0;
    int64_t timestamp_us = 0;
    std::vector<uint8_t> plane_bytes[3];
    uint32_t plane_strides[3]{0, 0, 0};

    cohavora_video_frame_view AsView() const noexcept {
        cohavora_video_frame_view v{};
        v.struct_size = sizeof(v);
        v.pixel_format = pixel_format;
        v.width = width;
        v.height = height;
        v.rotation_degrees = rotation_degrees;
        v.plane_count = plane_count;
        v.color_matrix = color_matrix;
        v.color_range = color_range;
        v.timestamp_us = timestamp_us;
        for (uint32_t i = 0; i < std::min<uint32_t>(plane_count, 3); ++i) {
            v.planes[i].data = plane_bytes[i].data();
            v.planes[i].stride_bytes = plane_strides[i];
            v.planes[i].byte_count = static_cast<uint32_t>(plane_bytes[i].size());
        }
        return v;
    }
};

struct TrackBinding {
    const cohavora_room* room = nullptr;
    std::string participant_identity;
    std::string track_sid;
    bool is_local_camera = false;
};

class SharedGlEngine {
public:
    SharedGlEngine() = default;
    ~SharedGlEngine() {
        Shutdown();
    }

    SharedGlEngine(const SharedGlEngine&) = delete;
    SharedGlEngine& operator=(const SharedGlEngine&) = delete;

    bool IsAlive() const noexcept {
        return alive_.load(std::memory_order_acquire);
    }

    void EnsureStarted() {
        InitVSync();
    }

    void Shutdown() {
        alive_.store(false, std::memory_order_release);
        DestroyVSync();
    }

    void RecordSubmittedFrame(const std::string& slot_id,
                              const cohavora_room* room,
                              const std::string& track_sid,
                              uint32_t frame_id,
                              const CohavoraVideoFrameOps& ops) {
        if (!room || frame_id == 0 || !ops.report_presentation) {
            return;
        }
        std::weak_ptr<VSyncState>* cb_token = nullptr;
        OH_NativeVSync* vsync_to_request = nullptr;
        {
            std::lock_guard<std::mutex> lock(vsync_state_->mutex);
            if (!vsync_state_->alive.load(std::memory_order_acquire) || native_vsync_ == nullptr) {
                return;
            }
            auto it = vsync_state_->pending_by_slot.find(slot_id);
            if (it != vsync_state_->pending_by_slot.end()) {
                const PendingPresentation& prev = it->second;
                if (prev.room && prev.frame_id != 0 && prev.ops.report_presentation) {
                    cohavora_frame_presentation_v1 sup{};
                    sup.struct_size = sizeof(sup);
                    sup.frame_id = prev.frame_id;
                    sup.status = COHAVORA_PRESENTATION_SUPERSEDED;
                    sup.source = COHAVORA_PRESENTATION_SRC_EXTERNAL_NATIVE;
                    sup.present_id = prev.present_id;
                    sup.sync_refresh_count = vsync_state_->sync_refresh_count;
                    sup.presented_at_steady_us = NowSteadyUs();
                    sup.track_sid = prev.track_sid.empty() ? nullptr : prev.track_sid.c_str();
                    prev.ops.report_presentation(const_cast<cohavora_room*>(prev.room), &sup);
                }
            }
            PendingPresentation entry{};
            entry.room = room;
            entry.track_sid = track_sid;
            entry.frame_id = frame_id;
            entry.present_id = ++vsync_state_->next_present_id;
            entry.ops = ops;
            vsync_state_->pending_by_slot[slot_id] = std::move(entry);
            if (!vsync_state_->request_pending) {
                vsync_state_->request_pending = true;
                vsync_to_request = native_vsync_;
                cb_token = new std::weak_ptr<VSyncState>(vsync_state_);
            }
        }
        if (vsync_to_request != nullptr && cb_token != nullptr) {
            const int rc = OH_NativeVSync_RequestFrame(
                vsync_to_request, &SharedGlEngine::OnNativeVSyncCallback, cb_token);
            if (rc != 0) {
                delete cb_token;
                std::lock_guard<std::mutex> lock(vsync_state_->mutex);
                vsync_state_->request_pending = false;
            }
        }
    }

    void CancelPendingForSlot(const std::string& slot_id) {
        if (slot_id.empty()) return;
        std::lock_guard<std::mutex> lock(vsync_state_->mutex);
        vsync_state_->pending_by_slot.erase(slot_id);
    }

    void CancelPendingForRoom(const cohavora_room* room) {
        if (!room) return;
        std::lock_guard<std::mutex> lock(vsync_state_->mutex);
        for (auto it = vsync_state_->pending_by_slot.begin();
             it != vsync_state_->pending_by_slot.end();) {
            if (it->second.room == room) {
                it = vsync_state_->pending_by_slot.erase(it);
            } else {
                ++it;
            }
        }
    }

private:
    struct PendingPresentation {
        const cohavora_room* room = nullptr;
        std::string track_sid;
        uint32_t frame_id = 0;
        uint32_t present_id = 0;
        CohavoraVideoFrameOps ops{};
    };

    struct VSyncState {
        std::mutex mutex;
        std::atomic<bool> alive{true};
        bool stopped = false;
        bool request_pending = false;
        uint32_t next_present_id = 0;
        uint32_t sync_refresh_count = 0;
        std::unordered_map<std::string, PendingPresentation> pending_by_slot;
    };

    static int64_t NowSteadyUs() noexcept {
        return std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    static int64_t MonotonicNsToSteadyUs(long long timestamp_ns) noexcept {
        const int64_t steady_now_us = NowSteadyUs();
        if (timestamp_ns <= 0) {
            return steady_now_us;
        }
        struct timespec ts {};
        if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
            return static_cast<int64_t>(timestamp_ns / 1000LL);
        }
        const int64_t mono_now_ns =
            static_cast<int64_t>(ts.tv_sec) * 1000000000LL + static_cast<int64_t>(ts.tv_nsec);
        const int64_t delta_ns = static_cast<int64_t>(timestamp_ns) - mono_now_ns;
        constexpr int64_t kMaxPlausibleDeltaNs = 5000000000LL; // 5s sanity guard
        if (delta_ns < -kMaxPlausibleDeltaNs || delta_ns > kMaxPlausibleDeltaNs) {
            return steady_now_us;
        }
        return steady_now_us + (delta_ns / 1000LL);
    }

    static void OnNativeVSyncCallback(long long timestamp_ns, void* data) {
        std::unique_ptr<std::weak_ptr<VSyncState>> token(
            static_cast<std::weak_ptr<VSyncState>*>(data));
        if (!token) {
            return;
        }
        auto state = token->lock();
        if (!state || !state->alive.load(std::memory_order_acquire)) {
            return;
        }
        const int64_t presented_steady_us = MonotonicNsToSteadyUs(timestamp_ns);
        std::lock_guard<std::mutex> lock(state->mutex);
        state->request_pending = false;
        if (!state->alive.load(std::memory_order_acquire)) {
            state->pending_by_slot.clear();
            return;
        }
        const uint32_t refresh_count = ++state->sync_refresh_count;
        for (const auto& [_, entry] : state->pending_by_slot) {
            if (!entry.room || entry.frame_id == 0 || !entry.ops.report_presentation) {
                continue;
            }
            cohavora_frame_presentation_v1 report{};
            report.struct_size = sizeof(report);
            report.frame_id = entry.frame_id;
            report.status = COHAVORA_PRESENTATION_CONFIRMED;
            report.source = COHAVORA_PRESENTATION_SRC_EXTERNAL_NATIVE;
            report.present_id = entry.present_id;
            report.present_refresh_count = refresh_count;
            report.sync_refresh_count = refresh_count;
            report.presented_at_steady_us = presented_steady_us;
            report.track_sid = entry.track_sid.empty() ? nullptr : entry.track_sid.c_str();
            entry.ops.report_presentation(const_cast<cohavora_room*>(entry.room), &report);
        }
        state->pending_by_slot.clear();
    }

    void InitVSync() {
        std::lock_guard<std::mutex> lock(vsync_state_->mutex);
        if (vsync_state_->stopped) {
            return;
        }
        vsync_state_->alive.store(true, std::memory_order_release);
        alive_.store(true, std::memory_order_release);
        if (native_vsync_ == nullptr) {
            constexpr char kVSyncName[] = "CohavoraXComponent";
            native_vsync_ = OH_NativeVSync_Create(kVSyncName, sizeof(kVSyncName) - 1);
            if (native_vsync_ == nullptr) {
                COHAVORA_OHOS_LOGW("OH_NativeVSync_Create returned null; frame presentation VSync timestamps disabled");
            }
        }
    }

    void DestroyVSync() {
        OH_NativeVSync* to_destroy = nullptr;
        {
            std::lock_guard<std::mutex> lock(vsync_state_->mutex);
            vsync_state_->stopped = true;
            vsync_state_->alive.store(false, std::memory_order_release);
            vsync_state_->request_pending = false;
            vsync_state_->pending_by_slot.clear();
            to_destroy = std::exchange(native_vsync_, nullptr);
        }
        if (to_destroy != nullptr) {
            OH_NativeVSync_Destroy(to_destroy);
        }
    }

    std::atomic<bool> alive_{false};
    std::shared_ptr<VSyncState> vsync_state_ = std::make_shared<VSyncState>();
    OH_NativeVSync* native_vsync_ = nullptr;
};

class RenderSlot : public std::enable_shared_from_this<RenderSlot> {
public:
    RenderSlot(std::string id,
               CohavoraVideoFrameOps* shared_ops,
               std::mutex* ops_mutex,
               SharedGlEngine* engine)
        : id_(std::move(id)),
          shared_ops_(shared_ops),
          ops_mutex_(ops_mutex),
          engine_(engine) {}

    ~RenderSlot() {
        ShutdownWorker();
        std::lock_guard<std::mutex> lock(mutex_);
        frame_size_cb_ = nullptr;
    }

    void EnsureWorkerStarted() {
        std::thread stale_worker;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (worker_stopping_) {
                return;
            }
            if (worker_started_) {
                if (!worker_exited_) {
                    return;
                }
                stale_worker = std::move(worker_);
                worker_started_ = false;
                worker_exited_ = false;
            }
        }
        if (stale_worker.joinable()) {
            stale_worker.join();
        }
        if (engine_) {
            engine_->EnsureStarted();
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (worker_started_ || worker_stopping_) {
            return;
        }
        worker_started_ = true;
        worker_exited_ = false;
        render_probe::tracked_slots.fetch_add(1, std::memory_order_relaxed);
        worker_ = std::thread([this] { RunWorker(); });
    }

    void WakeWorker() {
        bool should_notify = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (worker_started_ && !worker_exited_) {
                work_pending_ = true;
                should_notify = true;
            }
        }
        if (should_notify) {
            work_cv_.notify_one();
        }
    }

    void ShutdownWorker() {
        std::thread to_join;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            worker_stopping_ = true;
            work_pending_ = true;
            if (worker_started_) {
                to_join = std::move(worker_);
                worker_started_ = false;
                worker_exited_ = false;
            }
        }
        work_cv_.notify_all();
        destroy_cv_.notify_all();
        if (to_join.joinable()) {
            to_join.join();
        }
        ForceClearOnEngineExit();
    }

    const std::string& id() const noexcept { return id_; }
    static OH_NativeXComponent_Callback* SharedCallback() noexcept {
        static OH_NativeXComponent_Callback cb = [] {
            OH_NativeXComponent_Callback c{};
            c.OnSurfaceCreated = &RenderSlot::OnSurfaceCreatedStatic;
            c.OnSurfaceChanged = &RenderSlot::OnSurfaceChangedStatic;
            c.OnSurfaceDestroyed = &RenderSlot::OnSurfaceDestroyedStatic;
            c.DispatchTouchEvent = &RenderSlot::OnDispatchTouchStatic;
            return c;
        }();
        return &cb;
    }

    void AttachComponent(OH_NativeXComponent* component) {
        std::lock_guard<std::mutex> lock(mutex_);
        component_ = component;
    }

    void AttachExternalWindow(OHNativeWindow* owned_window, uint64_t surface_id = 0) {
        ConfigureNativeWindow(owned_window);
        if (owned_window) {
            EnsureWorkerStarted();
        }
        std::vector<OHNativeWindow*> immediate_retired;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            component_ = nullptr;
            if (owned_window != nullptr && surface_id != 0 && surface_id != last_external_surface_id_) {
                if (external_owner_count_ > 0) {
                    stale_detach_budget_ += 2;
                    stale_unbind_budget_ += 2;
                    last_overlap_attach_ = std::chrono::steady_clock::now();
                }
                ++external_owner_count_;
                last_external_surface_id_ = surface_id;
            }
            if (owns_native_window_ && window_ != nullptr && window_ != owned_window) {
                retired_windows_.push_back(std::exchange(window_, nullptr));
            }
            window_ = owned_window;
            owns_native_window_ = (owned_window != nullptr);
            surface_ready_ = (owned_window != nullptr);
            clean_cache_pending_ = false;
            ResetFrameNotificationsLocked();
            width_ = 0;
            height_ = 0;
            stats_.surface_ready = surface_ready_;
            stats_.width = 0;
            stats_.height = 0;
            if (owned_window != nullptr) {
                if (egl_surface_ != EGL_NO_SURFACE || gl_busy_) {
                    surface_destroy_pending_ = true;
                } else {
                    immediate_retired.swap(retired_windows_);
                }
                surface_create_pending_ = true;
                redraw_requested_ = true;
            } else {
                surface_create_pending_ = false;
                if (egl_surface_ == EGL_NO_SURFACE && !gl_busy_) {
                    immediate_retired.swap(retired_windows_);
                }
            }
        }
        DestroyOwnedWindows(immediate_retired);
        if (owned_window != nullptr) {
            WakeWorker();
        }
    }

    void SetTrackBinding(const cohavora_room* room,
                         std::string participant_identity,
                         std::string track_sid,
                         bool is_local_camera = false) {
        cohavora_video_frame* dead_frame = nullptr;
        std::shared_ptr<OhosNativeImageReader::Frame> dead_native;
        bool need_wake = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const bool binding_changed =
                binding_.room != room ||
                binding_.participant_identity != participant_identity ||
                binding_.track_sid != track_sid ||
                binding_.is_local_camera != is_local_camera;
            binding_.room = room;
            binding_.participant_identity = std::move(participant_identity);
            binding_.track_sid = std::move(track_sid);
            binding_.is_local_camera = is_local_camera;
            ResetFrameNotificationsLocked();
            if (binding_changed) {
                dead_frame = std::exchange(pending_frame_, nullptr);
                dead_native = std::move(pending_native_frame_);
                pending_cpu_.reset();
                stats_.last_frame_width = 0;
                stats_.last_frame_height = 0;
                release_scratch_requested_ = true;
                clear_surface_requested_ = true;
                need_wake = (worker_started_ && !worker_exited_ && !worker_stopping_);
            }
        }
        ReleaseFrame(dead_frame, nullptr);
        dead_native.reset();
        if (need_wake) {
            WakeWorker();
        }
    }

    void ClearTrackBinding() {
        cohavora_video_frame* dead_frame = nullptr;
        std::shared_ptr<OhosNativeImageReader::Frame> dead_native;
        bool need_wake = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            binding_ = TrackBinding{};
            dead_frame = std::exchange(pending_frame_, nullptr);
            dead_native = std::move(pending_native_frame_);
            pending_cpu_.reset();
            ResetFrameNotificationsLocked();
            release_scratch_requested_ = true;
            clear_surface_requested_ = true;
            need_wake = (worker_started_ && !worker_exited_ && !worker_stopping_);
        }
        if (engine_) {
            engine_->CancelPendingForSlot(id_);
        }
        ReleaseFrame(dead_frame, nullptr);
        dead_native.reset();
        if (need_wake) {
            WakeWorker();
        }
    }

    bool ClearTrackBindingForRoomAndWait(const cohavora_room* room) {
        if (!room) return false;
        cohavora_video_frame* dead_frame = nullptr;
        std::shared_ptr<OhosNativeImageReader::Frame> dead_native;
        bool matched = false;
        bool need_wake = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (binding_.room != room) {
                return false;
            }
            matched = true;
            binding_ = TrackBinding{};
            dead_frame = std::exchange(pending_frame_, nullptr);
            dead_native = std::move(pending_native_frame_);
            pending_cpu_.reset();
            ResetFrameNotificationsLocked();
            release_scratch_requested_ = true;
            clear_surface_requested_ = true;
            need_wake = (worker_started_ && !worker_exited_ && !worker_stopping_);
        }
        if (engine_) {
            engine_->CancelPendingForSlot(id_);
        }
        ReleaseFrame(dead_frame, nullptr);
        dead_native.reset();
        if (need_wake) {
            WakeWorker();
        }
        {
            std::unique_lock<std::mutex> lock(mutex_);
            destroy_cv_.wait(lock, [this] {
                return (!gl_busy_ && !release_scratch_requested_ && !clear_surface_requested_) ||
                       !worker_started_ || worker_exited_ || worker_stopping_;
            });
        }
        if (engine_) {
            engine_->CancelPendingForSlot(id_);
        }
        return matched;
    }

    void SetFrameSizeCallback(XComponentFrameSizeCallback cb) {
        std::lock_guard<std::mutex> lock(mutex_);
        frame_size_cb_ = std::move(cb);
        ResetFrameNotificationsLocked();
    }

    bool MatchesRoom(const cohavora_room* room) const {
        std::lock_guard<std::mutex> lock(mutex_);
        return room != nullptr && binding_.room == room;
    }

    bool MatchesLocalCamera(uint64_t& generation) const {
        std::lock_guard<std::mutex> lock(mutex_);
        generation = binding_generation_;
        return binding_.is_local_camera ||
               binding_.participant_identity == "__local_camera__" ||
               binding_.track_sid == "local_camera";
    }

    bool MatchesTrack(const cohavora_room* room,
                      const std::string& participant_identity,
                      const std::string& track_sid,
                      uint64_t& generation) const {
        std::lock_guard<std::mutex> lock(mutex_);
        if (binding_.is_local_camera ||
            binding_.participant_identity == "__local_camera__" ||
            binding_.track_sid == "local_camera") {
            return false;
        }
        if (!binding_.room || binding_.room != room) return false;
        if (!binding_.participant_identity.empty() &&
            binding_.participant_identity != participant_identity) {
            return false;
        }
        if (!binding_.track_sid.empty() && binding_.track_sid != track_sid) {
            return false;
        }
        generation = binding_generation_;
        return true;
    }

    void SetRenderOptions(bool mirror_horizontal, bool fit_contain) {
        bool need_wake = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            mirror_horizontal_ = mirror_horizontal;
            fit_contain_ = fit_contain;
            redraw_requested_ = true;
            need_wake = (surface_ready_ && worker_started_ && !worker_exited_ && !worker_stopping_);
        }
        if (need_wake) {
            WakeWorker();
        }
    }

    bool SubmitFrame(cohavora_video_frame* frame, std::optional<uint64_t> expected_generation = std::nullopt) {
        if (!frame) return false;
        auto ops = SnapshotOps();
        if (!ops.retain || !ops.release_with_sync || !ops.get_view) return false;

        cohavora_video_frame* retained = ops.retain(frame);
        if (!retained) return false;

        cohavora_video_frame* dropped = nullptr;
        std::shared_ptr<OhosNativeImageReader::Frame> dropped_native;
        bool active_surface = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            active_surface = surface_ready_ && window_ != nullptr && !surface_destroy_pending_ &&
                             (!expected_generation || *expected_generation == binding_generation_);
            if (!active_surface) {
                dropped = retained;
            } else {
                dropped = std::exchange(pending_frame_, retained);
                dropped_native = std::move(pending_native_frame_);
                pending_cpu_.reset();
                ++stats_.frames_submitted;
                if (dropped || dropped_native) {
                    ++stats_.frames_dropped;
                }
            }
        }
        if (dropped) {
            ops.release_with_sync(dropped, nullptr);
        }
        dropped_native.reset();
        if (active_surface) {
            WakeWorker();
        }
        return active_surface;
    }

    bool SubmitNativeReaderFrame(std::shared_ptr<OhosNativeImageReader::Frame> frame,
                                 uint32_t rotation_degrees,
                                 std::optional<uint64_t> expected_generation = std::nullopt) {
        if (!frame) return false;
        cohavora_video_frame* dropped = nullptr;
        std::shared_ptr<OhosNativeImageReader::Frame> dropped_native;
        bool active_surface = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            active_surface = surface_ready_ && window_ != nullptr && !surface_destroy_pending_ &&
                             (!expected_generation || *expected_generation == binding_generation_);
            if (active_surface) {
                dropped = std::exchange(pending_frame_, nullptr);
                dropped_native = std::exchange(pending_native_frame_, std::move(frame));
                pending_native_rot_ = rotation_degrees;
                pending_cpu_.reset();
                ++stats_.frames_submitted;
                if (dropped || dropped_native) {
                    ++stats_.frames_dropped;
                }
            }
        }
        if (dropped) ReleaseFrame(dropped, nullptr);
        dropped_native.reset();
        if (active_surface) {
            WakeWorker();
        }
        return active_surface;
    }

    bool SubmitFrameView(const cohavora_video_frame_view& view,
                         std::optional<uint64_t> expected_generation = std::nullopt) {
        if (view.width == 0 || view.height == 0) return false;
        std::shared_ptr<OwnedCpuSnapshot> snap;
        if (view.pixel_format == COHAVORA_PIXEL_FORMAT_NATIVE && view.has_native_descriptor == 1) {
            // Synchronous native views are not retained across thread hops; prefer SubmitFrame.
            return false;
        }
        if (view.plane_count == 0 || view.plane_count > 3) return false;
        snap = std::make_shared<OwnedCpuSnapshot>();
        snap->pixel_format = view.pixel_format;
        snap->width = view.width;
        snap->height = view.height;
        snap->rotation_degrees = view.rotation_degrees;
        snap->plane_count = view.plane_count;
        snap->color_matrix = view.color_matrix;
        snap->color_range = view.color_range;
        snap->timestamp_us = view.timestamp_us;
        for (uint32_t i = 0; i < view.plane_count; ++i) {
            const auto& p = view.planes[i];
            if (!p.data || p.byte_count == 0) return false;
            snap->plane_bytes[i].assign(p.data, p.data + p.byte_count);
            snap->plane_strides[i] = p.stride_bytes;
        }

        cohavora_video_frame* dropped = nullptr;
        std::shared_ptr<OhosNativeImageReader::Frame> dropped_native;
        bool active_surface = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            active_surface = surface_ready_ && window_ != nullptr && !surface_destroy_pending_ &&
                             (!expected_generation || *expected_generation == binding_generation_);
            if (active_surface) {
                dropped = std::exchange(pending_frame_, nullptr);
                dropped_native = std::move(pending_native_frame_);
                if (pending_cpu_ || dropped || dropped_native) ++stats_.frames_dropped;
                pending_cpu_ = std::move(snap);
                ++stats_.frames_submitted;
            }
        }
        if (dropped) ReleaseFrame(dropped, nullptr);
        dropped_native.reset();
        if (active_surface) {
            WakeWorker();
        }
        return active_surface;
    }

    XComponentRenderStats GetStats() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return stats_;
    }

    uint32_t ExternalOwnerCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return external_owner_count_;
    }

    bool ConsumeStaleDetachIfSharedOrRecent() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (external_owner_count_ > 1) {
            if (stale_detach_budget_ > 0) --stale_detach_budget_;
            return true;
        }
        if (stale_detach_budget_ > 0) {
            const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - last_overlap_attach_).count();
            if (elapsed_ms >= 0 && elapsed_ms <= 500) {
                --stale_detach_budget_;
                return true;
            }
            stale_detach_budget_ = 0;
        }
        external_owner_count_ = 0;
        last_external_surface_id_ = 0;
        stale_detach_budget_ = 0;
        return false;
    }

    bool ConsumeStaleUnbindIfSharedOrRecent() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (external_owner_count_ > 1) {
            if (stale_unbind_budget_ > 0) --stale_unbind_budget_;
            return true;
        }
        if (stale_unbind_budget_ > 0) {
            const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - last_overlap_attach_).count();
            if (elapsed_ms >= 0 && elapsed_ms <= 500) {
                --stale_unbind_budget_;
                return true;
            }
            stale_unbind_budget_ = 0;
        }
        return false;
    }

    bool ReleaseExternalOwnerIfShared() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (external_owner_count_ > 1) {
            --external_owner_count_;
            return true;
        }
        external_owner_count_ = 0;
        last_external_surface_id_ = 0;
        stale_detach_budget_ = 0;
        stale_unbind_budget_ = 0;
        return false;
    }

    bool HasSharedOrRecentOverlap() const {
        std::lock_guard<std::mutex> lock(mutex_);
        if (external_owner_count_ > 1) {
            return true;
        }
        if (stale_unbind_budget_ > 0) {
            const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - last_overlap_attach_).count();
            if (elapsed_ms >= 0 && elapsed_ms <= 500) {
                return true;
            }
        }
        return false;
    }

    void ClearExternalOwnership() {
        std::lock_guard<std::mutex> lock(mutex_);
        external_owner_count_ = 0;
        last_external_surface_id_ = 0;
        stale_detach_budget_ = 0;
        stale_unbind_budget_ = 0;
    }

    void StopAndClear() {
        cohavora_video_frame* dead_frame = nullptr;
        std::shared_ptr<OhosNativeImageReader::Frame> dead_native;
        std::vector<OHNativeWindow*> dead_windows;
        bool need_wait = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            surface_ready_ = false;
            stats_.surface_ready = false;
            surface_create_pending_ = false;
            clean_cache_pending_ = false;
            ResetFrameNotificationsLocked();
            dead_frame = std::exchange(pending_frame_, nullptr);
            dead_native = std::move(pending_native_frame_);
            pending_cpu_.reset();
            if (owns_native_window_ && window_ != nullptr) {
                retired_windows_.push_back(std::exchange(window_, nullptr));
                owns_native_window_ = false;
            } else {
                window_ = nullptr;
            }
            if ((egl_surface_ != EGL_NO_SURFACE || gl_busy_) &&
                worker_started_ && !worker_exited_ && !worker_stopping_) {
                surface_destroy_pending_ = true;
                need_wait = true;
            } else {
                surface_destroy_pending_ = false;
                dead_windows.swap(retired_windows_);
            }
        }
        ReleaseFrame(dead_frame, nullptr);
        dead_native.reset();
        DestroyOwnedWindows(dead_windows);

        if (need_wait) {
            WakeWorker();
            {
                std::unique_lock<std::mutex> lock(mutex_);
                destroy_cv_.wait(lock, [this] {
                    return (!surface_destroy_pending_ && !gl_busy_) ||
                           !worker_started_ || worker_exited_ || worker_stopping_;
                });
                surface_destroy_pending_ = false;
                if (owns_native_window_ && window_ != nullptr) {
                    retired_windows_.push_back(std::exchange(window_, nullptr));
                    owns_native_window_ = false;
                } else {
                    window_ = nullptr;
                }
                dead_windows.swap(retired_windows_);
            }
            DestroyOwnedWindows(dead_windows);
        }
    }

    static void OnSurfaceShowStatic(OH_NativeXComponent* component, void* window) {
        const std::string id = ExtractId(component);
        if (auto slot = FindSlotForCallback(id)) {
            slot->HandleSurfaceShow(component, static_cast<OHNativeWindow*>(window));
        }
    }

    static void OnSurfaceHideStatic(OH_NativeXComponent* component, void* window) {
        const std::string id = ExtractId(component);
        if (auto slot = FindSlotForCallback(id)) {
            slot->HandleSurfaceHide(component, static_cast<OHNativeWindow*>(window));
        }
    }

private:
    friend class SharedGlEngine;

    static void ConfigureNativeWindow(OHNativeWindow* window) {
        if (!window) return;
        OH_NativeWindow_NativeWindowHandleOpt(
            window, SET_SOURCE_TYPE, static_cast<int32_t>(OH_SURFACE_SOURCE_VIDEO));
    }

    static void DestroyOwnedWindows(std::vector<OHNativeWindow*>& windows) {
        for (OHNativeWindow* w : windows) {
            if (w) {
                OH_NativeWindow_DestroyNativeWindow(w);
            }
        }
        windows.clear();
    }

    static std::string ExtractId(OH_NativeXComponent* component) {
        if (!component) return {};
        char buf[OH_XCOMPONENT_ID_LEN_MAX + 1]{};
        uint64_t len = OH_XCOMPONENT_ID_LEN_MAX + 1;
        if (OH_NativeXComponent_GetXComponentId(component, buf, &len) != 0) {
            return {};
        }
        buf[OH_XCOMPONENT_ID_LEN_MAX] = '\0';
        return std::string(buf);
    }

    static void OnSurfaceCreatedStatic(OH_NativeXComponent* component, void* window) {
        const std::string id = ExtractId(component);
        if (id.empty()) return;
        OhosXComponentRendererRegistry::Instance().RegisterNativeXComponent(component);
        if (auto slot = FindSlotForCallback(id)) {
            slot->HandleSurfaceCreated(component, static_cast<OHNativeWindow*>(window));
        }
    }

    static void OnSurfaceChangedStatic(OH_NativeXComponent* component, void* window) {
        const std::string id = ExtractId(component);
        if (auto slot = FindSlotForCallback(id)) {
            slot->HandleSurfaceChanged(component, static_cast<OHNativeWindow*>(window));
        }
    }

    static void OnSurfaceDestroyedStatic(OH_NativeXComponent* component, void* window) {
        const std::string id = ExtractId(component);
        if (auto slot = FindSlotForCallback(id)) {
            slot->HandleSurfaceDestroyed(component, static_cast<OHNativeWindow*>(window));
        }
    }

    static void OnDispatchTouchStatic(OH_NativeXComponent*, void*) {}

    static std::shared_ptr<RenderSlot> FindSlotForCallback(const std::string& id);

    void HandleSurfaceCreated(OH_NativeXComponent* component, OHNativeWindow* window) {
        uint64_t w = 0;
        uint64_t h = 0;
        if (component && window) {
            OH_NativeXComponent_GetXComponentSize(component, window, &w, &h);
        }
        ConfigureNativeWindow(window);
        if (window) {
            EnsureWorkerStarted();
        }
        std::vector<OHNativeWindow*> immediate_retired;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (owns_native_window_ && window_ != nullptr && window_ != window) {
                retired_windows_.push_back(std::exchange(window_, nullptr));
                owns_native_window_ = false;
            }
            component_ = component;
            window_ = window;
            owns_native_window_ = false;
            surface_ready_ = (window != nullptr);
            clean_cache_pending_ = false;
            ResetFrameNotificationsLocked();
            width_ = static_cast<int32_t>(w);
            height_ = static_cast<int32_t>(h);
            stats_.surface_ready = surface_ready_;
            stats_.width = width_;
            stats_.height = height_;
            if (window != nullptr) {
                if (egl_surface_ != EGL_NO_SURFACE || gl_busy_) {
                    surface_destroy_pending_ = true;
                } else {
                    immediate_retired.swap(retired_windows_);
                }
                surface_create_pending_ = true;
                redraw_requested_ = true;
            } else {
                surface_create_pending_ = false;
                if (egl_surface_ == EGL_NO_SURFACE && !gl_busy_) {
                    immediate_retired.swap(retired_windows_);
                }
            }
        }
        DestroyOwnedWindows(immediate_retired);
        if (window != nullptr) {
            WakeWorker();
        }
    }

    void HandleSurfaceChanged(OH_NativeXComponent* component, OHNativeWindow* window) {
        uint64_t w = 0;
        uint64_t h = 0;
        if (component && window) {
            OH_NativeXComponent_GetXComponentSize(component, window, &w, &h);
        }
        bool should_wake = false;
        std::vector<OHNativeWindow*> immediate_retired;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (component_ != nullptr && component != nullptr && component_ != component) {
                return;
            }
            if (window != window_ && window != nullptr) {
                ConfigureNativeWindow(window);
                if (owns_native_window_ && window_ != nullptr) {
                    retired_windows_.push_back(std::exchange(window_, nullptr));
                    owns_native_window_ = false;
                }
                if (egl_surface_ != EGL_NO_SURFACE || gl_busy_) {
                    surface_destroy_pending_ = true;
                } else {
                    immediate_retired.swap(retired_windows_);
                }
                surface_create_pending_ = true;
                surface_ready_ = true;
                stats_.surface_ready = true;
            }
            window_ = window;
            owns_native_window_ = false;
            width_ = static_cast<int32_t>(w);
            height_ = static_cast<int32_t>(h);
            stats_.width = width_;
            stats_.height = height_;
            redraw_requested_ = true;
            should_wake = (window_ != nullptr);
        }
        DestroyOwnedWindows(immediate_retired);
        if (should_wake) {
            EnsureWorkerStarted();
            WakeWorker();
        }
    }

    void HandleSurfaceShow(OH_NativeXComponent* component, OHNativeWindow* window) {
        bool should_wake = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (component_ != nullptr && component != nullptr && component_ != component) {
                return;
            }
            if (window != nullptr && window_ == window) {
                clean_cache_pending_ = false;
                redraw_requested_ = true;
                should_wake = surface_ready_;
            }
        }
        if (should_wake) {
            WakeWorker();
        }
    }

    void HandleSurfaceHide(OH_NativeXComponent* component, OHNativeWindow* window) {
        OHNativeWindow* direct_clean_win = nullptr;
        bool should_wake = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (component_ != nullptr && component != nullptr && component_ != component) {
                return;
            }
            if (window_ != nullptr && window != nullptr && window_ != window) {
                return;
            }
            OHNativeWindow* target = window ? window : window_;
            if (!target) {
                return;
            }
            if (worker_started_ && !worker_exited_ && !worker_stopping_) {
                clean_cache_pending_ = true;
                should_wake = true;
            } else if (!gl_busy_) {
                direct_clean_win = target;
            }
        }
        if (direct_clean_win) {
            OH_NativeWindow_CleanCache(direct_clean_win);
        }
        if (should_wake) {
            WakeWorker();
        }
    }

    void HandleSurfaceDestroyed(OH_NativeXComponent* component, OHNativeWindow* window) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (component_ != nullptr && component != nullptr && component_ != component) {
                return;
            }
            if (window_ != nullptr && window != nullptr && window_ != window) {
                return;
            }
        }
        StopAndClear();
    }

    CohavoraVideoFrameOps SnapshotOps() const {
        std::lock_guard<std::mutex> lock(*ops_mutex_);
        return *shared_ops_;
    }

    void ReleaseFrame(cohavora_video_frame* frame, const lk_native_sync_token* sync) const {
        if (!frame) return;
        auto ops = SnapshotOps();
        if (ops.release_with_sync) {
            ops.release_with_sync(frame, sync);
        }
    }

    void ForceClearOnEngineExit() {
        cohavora_video_frame* dead_frame = nullptr;
        std::shared_ptr<OhosNativeImageReader::Frame> dead_native;
        std::vector<OHNativeWindow*> dead_windows;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            surface_create_pending_ = false;
            surface_destroy_pending_ = false;
            clean_cache_pending_ = false;
            gl_busy_ = false;
            egl_surface_ = EGL_NO_SURFACE;
            if (owns_native_window_ && window_ != nullptr) {
                retired_windows_.push_back(std::exchange(window_, nullptr));
                owns_native_window_ = false;
            } else {
                window_ = nullptr;
            }
            dead_windows.swap(retired_windows_);
            dead_frame = std::exchange(pending_frame_, nullptr);
            dead_native = std::move(pending_native_frame_);
            pending_cpu_.reset();
        }
        ReleaseFrame(dead_frame, nullptr);
        dead_native.reset();
        DestroyOwnedWindows(dead_windows);
        destroy_cv_.notify_all();
    }

    bool HasPendingWorkLocked() const {
        if (surface_destroy_pending_ || clean_cache_pending_ || !retired_windows_.empty() ||
            release_scratch_requested_ || clear_surface_requested_) {
            return true;
        }
        if (surface_create_pending_ && surface_ready_ && window_ != nullptr &&
            egl_surface_ == EGL_NO_SURFACE) {
            return true;
        }
        if (pending_frame_ != nullptr || pending_native_frame_ != nullptr || pending_cpu_ != nullptr) {
            return true;
        }
        return false;
    }

    void RunWorker();

    std::string id_;
    CohavoraVideoFrameOps* shared_ops_ = nullptr;
    std::mutex* ops_mutex_ = nullptr;
    SharedGlEngine* engine_ = nullptr;

    OH_NativeXComponent* component_ = nullptr;
    OHNativeWindow* window_ = nullptr;
    bool owns_native_window_ = false;
    std::vector<OHNativeWindow*> retired_windows_;
    EGLSurface egl_surface_ = EGL_NO_SURFACE;

    mutable std::mutex mutex_;
    std::condition_variable work_cv_;
    std::condition_variable destroy_cv_;
    std::thread worker_;
    bool worker_started_ = false;
    bool worker_stopping_ = false;
    bool worker_exited_ = false;
    bool work_pending_ = false;
    bool surface_ready_ = false;
    bool surface_create_pending_ = false;
    bool surface_destroy_pending_ = false;
    bool clean_cache_pending_ = false;
    bool gl_busy_ = false;
    bool redraw_requested_ = false;
    bool release_scratch_requested_ = false;
    bool clear_surface_requested_ = false;
    int32_t width_ = 0;
    int32_t height_ = 0;
    bool mirror_horizontal_ = false;
    bool fit_contain_ = true;

    void ResetFrameNotificationsLocked() {
        ++binding_generation_;
        frame_size_binding_.reset();
        last_notified_w_ = 0;
        last_notified_h_ = 0;
    }

    TrackBinding binding_{};
    uint64_t binding_generation_ = 0;
    cohavora_video_frame* pending_frame_ = nullptr;
    std::shared_ptr<OhosNativeImageReader::Frame> pending_native_frame_;
    uint32_t pending_native_rot_ = 0;
    std::shared_ptr<OwnedCpuSnapshot> pending_cpu_;
    XComponentFrameSizeCallback frame_size_cb_;
    std::shared_ptr<XComponentFrameSizeBinding> frame_size_binding_;
    int32_t last_notified_w_ = 0;
    int32_t last_notified_h_ = 0;
    bool logged_draw_fail_ = false;
    uint64_t last_external_surface_id_ = 0;
    uint32_t external_owner_count_ = 0;
    uint32_t stale_detach_budget_ = 0;
    uint32_t stale_unbind_budget_ = 0;
    std::chrono::steady_clock::time_point last_overlap_attach_{};
    XComponentRenderStats stats_{};
};

void RenderSlot::RunWorker() {
    OH_QoS_SetThreadQoS(QOS_USER_INTERACTIVE);

    EGLDisplay display = EGL_NO_DISPLAY;
    EGLConfig config = nullptr;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface egl_surface = EGL_NO_SURFACE;
    std::unique_ptr<OhosNativeFramePainter> painter;
    bool context_bound = false;
    bool egl_initialized = false;

    auto destroy_gl_surface_and_context = [&]() {
        const bool had_egl = egl_initialized || display != EGL_NO_DISPLAY ||
                             context != EGL_NO_CONTEXT || egl_surface != EGL_NO_SURFACE ||
                             painter != nullptr;
        if (painter) {
            if (!context_bound && display != EGL_NO_DISPLAY &&
                egl_surface != EGL_NO_SURFACE && context != EGL_NO_CONTEXT) {
                if (eglMakeCurrent(display, egl_surface, egl_surface, context) == EGL_TRUE) {
                    context_bound = true;
                }
            }
            painter.reset();
        }
        if (display != EGL_NO_DISPLAY) {
            if (context_bound) {
                glFinish();
                eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
                context_bound = false;
            }
            if (egl_surface != EGL_NO_SURFACE) {
                eglDestroySurface(display, egl_surface);
                egl_surface = EGL_NO_SURFACE;
            }
            if (context != EGL_NO_CONTEXT) {
                eglDestroyContext(display, context);
                context = EGL_NO_CONTEXT;
            }
            ReleaseOhosEglDisplay(display);
            display = EGL_NO_DISPLAY;
        }
        config = nullptr;
        if (egl_initialized) {
            egl_initialized = false;
            render_probe::egl_cleanups.fetch_add(1, std::memory_order_relaxed);
            render_probe::egl_active.fetch_sub(1, std::memory_order_relaxed);
        }
        if (had_egl) {
            (void)mallopt(M_FLUSH_THREAD_CACHE, 0);
        }
    };

    for (;;) {
        {
            std::unique_lock<std::mutex> lock(mutex_);
            work_cv_.wait(lock, [this] {
                return worker_stopping_ || work_pending_;
            });
            if (worker_stopping_) {
                break;
            }
            work_pending_ = false;
        }

        // Phase 1: Destroy any pending surface+context safely, or unbind for hide clean-cache.
        bool had_destroy = false;
        std::vector<OHNativeWindow*> windows_to_destroy;
        OHNativeWindow* window_to_clean = nullptr;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (surface_destroy_pending_) {
                had_destroy = true;
                egl_surface_ = EGL_NO_SURFACE;
                gl_busy_ = true;
            } else {
                windows_to_destroy.swap(retired_windows_);
                if (clean_cache_pending_ && window_ != nullptr) {
                    clean_cache_pending_ = false;
                    window_to_clean = window_;
                    gl_busy_ = true;
                } else {
                    clean_cache_pending_ = false;
                }
            }
        }
        if (had_destroy) {
            destroy_gl_surface_and_context();
            {
                std::lock_guard<std::mutex> lock(mutex_);
                surface_destroy_pending_ = false;
                gl_busy_ = false;
                if (!surface_ready_) {
                    if (owns_native_window_ && window_ != nullptr) {
                        retired_windows_.push_back(std::exchange(window_, nullptr));
                        owns_native_window_ = false;
                    } else {
                        window_ = nullptr;
                    }
                }
                windows_to_destroy.swap(retired_windows_);
                if (clean_cache_pending_ && window_ != nullptr && surface_ready_) {
                    clean_cache_pending_ = false;
                    window_to_clean = window_;
                } else {
                    clean_cache_pending_ = false;
                }
            }
            DestroyOwnedWindows(windows_to_destroy);
            if (window_to_clean) {
                OH_NativeWindow_CleanCache(window_to_clean);
            }
            destroy_cv_.notify_all();
        } else {
            DestroyOwnedWindows(windows_to_destroy);
            if (window_to_clean) {
                if (context_bound && display != EGL_NO_DISPLAY) {
                    glFinish();
                    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
                    context_bound = false;
                }
                OH_NativeWindow_CleanCache(window_to_clean);
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    gl_busy_ = false;
                }
                destroy_cv_.notify_all();
            }
        }

        // Phase 2: Create per-slot persistent EGLContext + window surface ONCE and keep bound.
        OHNativeWindow* win = nullptr;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (surface_create_pending_ &&
                !surface_destroy_pending_ &&
                surface_ready_ &&
                window_ != nullptr &&
                egl_surface_ == EGL_NO_SURFACE) {
                win = window_;
                surface_create_pending_ = false;
                gl_busy_ = true;
            }
        }
        if (win) {
            destroy_gl_surface_and_context();
            bool create_ok = false;
            display = AcquireOhosEglDisplay();
            if (display != EGL_NO_DISPLAY) {
                if (eglBindAPI(EGL_OPENGL_ES_API) != EGL_TRUE) {
                    COHAVORA_OHOS_LOGW("XComponent slot %{public}s eglBindAPI failed: 0x%{public}x",
                                       id_.c_str(), static_cast<unsigned>(eglGetError()));
                }
                static constexpr EGLint kConfigAttribs[] = {
                    EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
                    EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
                    EGL_RED_SIZE, 8,
                    EGL_GREEN_SIZE, 8,
                    EGL_BLUE_SIZE, 8,
                    EGL_ALPHA_SIZE, 8,
                    EGL_NONE
                };
                EGLint num_configs = 0;
                if (eglChooseConfig(display, kConfigAttribs, &config, 1, &num_configs) == EGL_TRUE &&
                    num_configs > 0 && config != nullptr) {
                    static constexpr EGLint kCtxAttribsEs2[] = {
                        EGL_CONTEXT_CLIENT_VERSION, 2,
                        EGL_NONE
                    };
                    context = eglCreateContext(display, config, EGL_NO_CONTEXT, kCtxAttribsEs2);
                    if (context != EGL_NO_CONTEXT) {
                        egl_surface = eglCreateWindowSurface(
                            display, config, reinterpret_cast<EGLNativeWindowType>(win), nullptr);
                        if (egl_surface != EGL_NO_SURFACE &&
                            eglMakeCurrent(display, egl_surface, egl_surface, context) == EGL_TRUE) {
                            context_bound = true;
                            painter = OhosNativeFramePainter::Create(display);
                            if (painter) {
                                static std::atomic<bool> logged_win_gl{false};
                                if (!logged_win_gl.exchange(true, std::memory_order_acq_rel)) {
                                    const char* gl_ren =
                                        reinterpret_cast<const char*>(glGetString(GL_RENDERER));
                                    const char* gl_v =
                                        reinterpret_cast<const char*>(glGetString(GL_VERSION));
                                    COHAVORA_OHOS_LOGI(
                                        "Per-slot XComponent GL initialized: renderer=%{public}s, version=%{public}s",
                                        gl_ren ? gl_ren : "",
                                        gl_v ? gl_v : "");
                                }
                                eglSwapInterval(display, 0);
                                glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
                                glClear(GL_COLOR_BUFFER_BIT);
                                eglSwapBuffers(display, egl_surface);
                                egl_initialized = true;
                                render_probe::egl_inits.fetch_add(1, std::memory_order_relaxed);
                                render_probe::egl_active.fetch_add(1, std::memory_order_relaxed);
                                create_ok = true;
                            }
                        }
                    }
                }
            }
            if (!create_ok) {
                destroy_gl_surface_and_context();
            }

            bool destroyed_mid_create = false;
            bool superseded_by_new_surface = false;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (surface_destroy_pending_ || !surface_ready_) {
                    destroyed_mid_create = true;
                    superseded_by_new_surface = surface_ready_ && surface_create_pending_;
                } else {
                    egl_surface_ = create_ok ? egl_surface : EGL_NO_SURFACE;
                    gl_busy_ = false;
                }
            }
            if (!destroyed_mid_create) {
                destroy_cv_.notify_all();
                if (!create_ok) {
                    COHAVORA_OHOS_LOGE(
                        "XComponent per-slot EGL init/surface create failed for %{public}s (err=0x%{public}x)",
                        id_.c_str(), static_cast<unsigned>(eglGetError()));
                }
            } else {
                destroy_gl_surface_and_context();
                std::vector<OHNativeWindow*> dead_wins;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    egl_surface_ = EGL_NO_SURFACE;
                    surface_destroy_pending_ = false;
                    gl_busy_ = false;
                    if (!superseded_by_new_surface) {
                        if (owns_native_window_ && window_ != nullptr) {
                            retired_windows_.push_back(std::exchange(window_, nullptr));
                            owns_native_window_ = false;
                        } else {
                            window_ = nullptr;
                        }
                    }
                    dead_wins.swap(retired_windows_);
                }
                DestroyOwnedWindows(dead_wins);
                destroy_cv_.notify_all();
            }
        }

        // Phase 3: Render pending frame / release scratch buffers with ZERO per-frame eglMakeCurrent.
        cohavora_video_frame* frame = nullptr;
        std::shared_ptr<OhosNativeImageReader::Frame> native_frame;
        uint32_t native_rot = 0;
        std::shared_ptr<OwnedCpuSnapshot> cpu_snap;
        int32_t vp_w = 0;
        int32_t vp_h = 0;
        bool mirror = false;
        bool fit = true;
        bool clear_scratch = false;
        bool clear_surface = false;
        bool can_render = false;
        const cohavora_room* bound_room = nullptr;
        std::string bound_track_sid;
        uint64_t captured_gen = 0;

        {
            std::lock_guard<std::mutex> lock(mutex_);
            clear_scratch = release_scratch_requested_;
            frame = std::exchange(pending_frame_, nullptr);
            native_frame = std::move(pending_native_frame_);
            native_rot = pending_native_rot_;
            cpu_snap = std::exchange(pending_cpu_, nullptr);
            redraw_requested_ = false;

            const bool surface_usable = !surface_destroy_pending_ &&
                                        surface_ready_ &&
                                        egl_surface_ != EGL_NO_SURFACE &&
                                        egl_surface != EGL_NO_SURFACE;
            can_render = surface_usable &&
                         painter != nullptr &&
                         (frame != nullptr || native_frame != nullptr || cpu_snap != nullptr);
            if (can_render) {
                vp_w = width_;
                vp_h = height_;
                mirror = mirror_horizontal_;
                fit = fit_contain_;
                bound_room = binding_.room;
                bound_track_sid = binding_.track_sid;
                captured_gen = binding_generation_;
                clear_surface_requested_ = false;
                gl_busy_ = true;
            } else {
                release_scratch_requested_ = false;
                if (clear_surface_requested_) {
                    clear_surface_requested_ = false;
                    if (surface_usable) {
                        clear_surface = true;
                        gl_busy_ = true;
                    }
                }
            }
        }

        if (clear_scratch) {
            if (painter && context_bound) {
                painter->ReleaseScratchBuffers();
                (void)mallopt(M_FLUSH_THREAD_CACHE, 0);
            }
            if (!can_render && !clear_surface) {
                destroy_cv_.notify_all();
            }
        }

        if (clear_surface) {
            if (!context_bound) {
                if (display != EGL_NO_DISPLAY && egl_surface != EGL_NO_SURFACE &&
                    context != EGL_NO_CONTEXT &&
                    eglMakeCurrent(display, egl_surface, egl_surface, context) == EGL_TRUE) {
                    context_bound = true;
                }
            }
            if (context_bound) {
                glDisable(GL_SCISSOR_TEST);
                glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
                glClear(GL_COLOR_BUFFER_BIT);
                eglSwapBuffers(display, egl_surface);
            }
            {
                std::lock_guard<std::mutex> lock(mutex_);
                gl_busy_ = false;
            }
            destroy_cv_.notify_all();
        }

        if (can_render) {
            // Only rebind if HandleSurfaceHide previously unbound this context for CleanCache.
            if (!context_bound) {
                if (display == EGL_NO_DISPLAY || egl_surface == EGL_NO_SURFACE ||
                    context == EGL_NO_CONTEXT ||
                    eglMakeCurrent(display, egl_surface, egl_surface, context) != EGL_TRUE) {
                    if (frame) {
                        ReleaseFrame(frame, nullptr);
                    }
                    native_frame.reset();
                    {
                        std::lock_guard<std::mutex> lock(mutex_);
                        release_scratch_requested_ = false;
                        gl_busy_ = false;
                    }
                    destroy_cv_.notify_all();
                    continue;
                }
                context_bound = true;
            }

            if (vp_w <= 0 || vp_h <= 0) {
                EGLint sw = 0;
                EGLint sh = 0;
                eglQuerySurface(display, egl_surface, EGL_WIDTH, &sw);
                eglQuerySurface(display, egl_surface, EGL_HEIGHT, &sh);
                vp_w = sw;
                vp_h = sh;
            }

            const auto start_t = std::chrono::steady_clock::now();
            bool drawn = false;
            bool is_hw = false;
            int32_t f_w = 0;
            int32_t f_h = 0;
            uint32_t f_rot = 0;

            if (frame) {
                auto ops = SnapshotOps();
                cohavora_video_frame_view view{};
                view.struct_size = sizeof(view);
                const cohavora_status view_rc = ops.get_view
                    ? ops.get_view(frame, &view)
                    : COHAVORA_STATUS_INVALID_STATE;
                if (view_rc == COHAVORA_STATUS_OK && vp_w > 0 && vp_h > 0) {
                    f_w = static_cast<int32_t>(view.width);
                    f_h = static_cast<int32_t>(view.height);
                    f_rot = view.rotation_degrees;
                    is_hw = (view.pixel_format == COHAVORA_PIXEL_FORMAT_NATIVE);
                    drawn = painter->DrawFrameView(view, vp_w, vp_h, mirror, fit);
                    if (drawn) {
                        const bool submitted = eglSwapBuffers(display, egl_surface) == EGL_TRUE;
                        if (submitted) {
                            if (ops.notify_rendered) {
                                const auto draw_us = std::chrono::duration_cast<std::chrono::microseconds>(
                                    std::chrono::steady_clock::now() - start_t).count();
                                ops.notify_rendered(frame, draw_us);
                            }
                            if (engine_ && bound_room != nullptr && ops.get_metadata &&
                                ops.report_presentation) {
                                bool binding_still_valid = false;
                                {
                                    std::lock_guard<std::mutex> lock(mutex_);
                                    binding_still_valid =
                                        (binding_generation_ == captured_gen &&
                                         binding_.room == bound_room);
                                }
                                if (binding_still_valid) {
                                    cohavora_video_frame_metadata meta{};
                                    meta.struct_size = sizeof(meta);
                                    if (ops.get_metadata(frame, &meta) == COHAVORA_STATUS_OK &&
                                        meta.has_frame_id != 0 && meta.frame_id != 0) {
                                        engine_->RecordSubmittedFrame(
                                            id_, bound_room, bound_track_sid, meta.frame_id, ops);
                                    }
                                }
                            }
                        }
                        logged_draw_fail_ = false;
                    } else if (!logged_draw_fail_) {
                        logged_draw_fail_ = true;
                        COHAVORA_OHOS_LOGE(
                            "XComponent DrawFrameView failed: id=%{public}s, pf=%{public}u, %{public}ux%{public}u, planes=%{public}u, vp=%{public}dx%{public}d, glErr=0x%{public}x",
                            id_.c_str(), view.pixel_format, view.width, view.height,
                            view.plane_count, vp_w, vp_h, static_cast<unsigned>(glGetError()));
                    }
                } else if (!logged_draw_fail_) {
                    logged_draw_fail_ = true;
                    COHAVORA_OHOS_LOGE(
                        "XComponent frame skip: id=%{public}s, view_rc=%{public}d, vp=%{public}dx%{public}d",
                        id_.c_str(), static_cast<int32_t>(view_rc), vp_w, vp_h);
                }
                const lk_native_sync_token* tok_ptr = nullptr;
                SyncFd ret;
                lk_native_sync_token tok{};
                if (is_hw && drawn) {
                    ret = painter->ExportRetirementFence();
                    if (ret.get() >= 0) {
                        tok.struct_size = sizeof(tok);
                        tok.sync_kind = LK_NATIVE_SYNC_POSIX_SYNC_FD;
                        tok.fd = ret.get();
                        tok_ptr = &tok;
                    }
                }
                ReleaseFrame(frame, tok_ptr);
                native_frame.reset();
            } else if (native_frame) {
                if (vp_w > 0 && vp_h > 0) {
                    if (painter->is_emulator_dgles()) {
                        if (auto i420 = native_frame->CopyToI420()) {
                            const int iw = i420->width();
                            const int ih = i420->height();
                            const int sy = i420->StrideY();
                            const int su = i420->StrideU();
                            const int sv = i420->StrideV();
                            if (iw > 0 && ih > 0 && sy > 0 && su > 0 && sv > 0) {
                                const uint32_t ch = static_cast<uint32_t>((ih + 1) / 2);
                                cohavora_video_frame_view view{};
                                view.struct_size = sizeof(view);
                                view.pixel_format = COHAVORA_PIXEL_FORMAT_I420;
                                view.width = static_cast<uint32_t>(iw);
                                view.height = static_cast<uint32_t>(ih);
                                view.rotation_degrees = native_rot;
                                view.plane_count = 3;
                                view.planes[0].data = i420->DataY();
                                view.planes[0].stride_bytes = static_cast<uint32_t>(sy);
                                view.planes[0].byte_count =
                                    static_cast<uint32_t>(sy) * static_cast<uint32_t>(ih);
                                view.planes[1].data = i420->DataU();
                                view.planes[1].stride_bytes = static_cast<uint32_t>(su);
                                view.planes[1].byte_count = static_cast<uint32_t>(su) * ch;
                                view.planes[2].data = i420->DataV();
                                view.planes[2].stride_bytes = static_cast<uint32_t>(sv);
                                view.planes[2].byte_count = static_cast<uint32_t>(sv) * ch;
                                f_w = iw;
                                f_h = ih;
                                f_rot = native_rot;
                                is_hw = false;
                                drawn = painter->DrawCpuView(view, vp_w, vp_h, mirror, fit);
                                if (drawn) {
                                    eglSwapBuffers(display, egl_surface);
                                    logged_draw_fail_ = false;
                                }
                            }
                        }
                        native_frame.reset();
                    } else {
                        cohavora_video_frame_view view{};
                        view.struct_size = sizeof(view);
                        view.pixel_format = COHAVORA_PIXEL_FORMAT_NATIVE;
                        view.has_native_descriptor = 1;
                        view.native_descriptor = native_frame->descriptor();
                        view.native_descriptor.release_fn = &NoopNativeRelease;
                        view.native_descriptor.release_owner = nullptr;
                        view.native_descriptor.rotation_degrees = native_rot;
                        view.width = view.native_descriptor.width;
                        view.height = view.native_descriptor.height;
                        view.rotation_degrees = native_rot;
                        view.color_matrix = view.native_descriptor.color_matrix;
                        view.color_range = view.native_descriptor.color_range;
                        view.timestamp_us = view.native_descriptor.timestamp_us;
                        f_w = static_cast<int32_t>(view.width);
                        f_h = static_cast<int32_t>(view.height);
                        f_rot = view.rotation_degrees;
                        is_hw = true;
                        drawn = painter->DrawFrameView(view, vp_w, vp_h, mirror, fit);
                        if (drawn) {
                            eglSwapBuffers(display, egl_surface);
                            logged_draw_fail_ = false;
                        } else if (!logged_draw_fail_) {
                            logged_draw_fail_ = true;
                            COHAVORA_OHOS_LOGE(
                                "XComponent local native DrawFrameView failed: id=%{public}s, %{public}ux%{public}u, vp=%{public}dx%{public}d, glErr=0x%{public}x",
                                id_.c_str(), view.width, view.height, vp_w, vp_h,
                                static_cast<unsigned>(glGetError()));
                        }
                        SyncFd ret = painter->ExportRetirementFence();
                        lk_native_sync_token tok{};
                        const lk_native_sync_token* tok_ptr = nullptr;
                        if (ret.get() >= 0) {
                            tok.struct_size = sizeof(tok);
                            tok.sync_kind = LK_NATIVE_SYNC_POSIX_SYNC_FD;
                            tok.fd = ret.get();
                            tok_ptr = &tok;
                        }
                        native_frame->AccumulateRetirementFence(tok_ptr);
                        native_frame.reset();
                    }
                } else {
                    native_frame.reset();
                }
            } else if (cpu_snap && vp_w > 0 && vp_h > 0) {
                cohavora_video_frame_view view = cpu_snap->AsView();
                f_w = static_cast<int32_t>(view.width);
                f_h = static_cast<int32_t>(view.height);
                f_rot = view.rotation_degrees;
                drawn = painter->DrawFrameView(view, vp_w, vp_h, mirror, fit);
                if (drawn) {
                    eglSwapBuffers(display, egl_surface);
                }
            }

            const auto elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - start_t).count();
            const uint64_t cpu_completed = painter->completed_on_cpu();
            const int32_t norm_rot = (static_cast<int32_t>(f_rot % 360u) + 360) % 360;
            const bool swapped = (norm_rot == 90 || norm_rot == 270);
            const int32_t eff_w = swapped ? f_h : f_w;
            const int32_t eff_h = swapped ? f_w : f_h;
            XComponentFrameSizeCallback size_cb;
            std::weak_ptr<XComponentFrameSizeBinding> size_binding;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (clear_scratch) {
                    release_scratch_requested_ = false;
                }
                gl_busy_ = false;
                if (drawn && captured_gen == binding_generation_) {
                    ++stats_.frames_rendered;
                    if (is_hw) ++stats_.hw_frames;
                    else ++stats_.cpu_frames;
                    stats_.completed_on_cpu = cpu_completed;
                    if (vp_w > 0 && vp_h > 0) {
                        stats_.width = vp_w;
                        stats_.height = vp_h;
                    }
                    stats_.last_frame_width = eff_w > 0 ? eff_w : f_w;
                    stats_.last_frame_height = eff_h > 0 ? eff_h : f_h;
                    stats_.last_render_duration_us = elapsed_us;
                    if (frame_size_cb_ && eff_w > 0 && eff_h > 0 &&
                        (eff_w != last_notified_w_ || eff_h != last_notified_h_)) {
                        if (!frame_size_binding_) {
                            frame_size_binding_ = std::make_shared<XComponentFrameSizeBinding>();
                        }
                        size_binding = frame_size_binding_;
                        last_notified_w_ = eff_w;
                        last_notified_h_ = eff_h;
                        size_cb = frame_size_cb_;
                    }
                }
            }
            destroy_cv_.notify_all();
            if (size_cb && eff_w > 0 && eff_h > 0) {
                size_cb(eff_w, eff_h, std::move(size_binding));
            }
        } else {
            if (frame) {
                ReleaseFrame(frame, nullptr);
            }
            native_frame.reset();
        }

        // Keep loop awake if new work arrived while rendering.
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!work_pending_ && HasPendingWorkLocked()) {
                work_pending_ = true;
            }
        }
    }

    destroy_gl_surface_and_context();
    eglReleaseThread();
    ForceClearOnEngineExit();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        worker_exited_ = true;
    }
    render_probe::tracked_slots.fetch_sub(1, std::memory_order_relaxed);
    destroy_cv_.notify_all();
}

} // namespace

struct OhosXComponentRendererRegistry::Impl {
    mutable std::mutex mutex;
    std::mutex ops_mutex;
    CohavoraVideoFrameOps ops{};
    std::unique_ptr<SharedGlEngine> engine = std::make_unique<SharedGlEngine>();
    std::unordered_map<std::string, std::shared_ptr<RenderSlot>> slots;

    ~Impl() {
        std::vector<std::shared_ptr<RenderSlot>> all_slots;
        {
            std::lock_guard<std::mutex> lock(mutex);
            for (auto& [_, slot] : slots) {
                if (slot) all_slots.push_back(std::move(slot));
            }
            slots.clear();
            render_probe::registered_slots.store(0, std::memory_order_relaxed);
        }
        for (const auto& slot : all_slots) {
            slot->ShutdownWorker();
        }
        all_slots.clear();
        if (engine) {
            engine->Shutdown();
            engine.reset();
        }
    }

    std::shared_ptr<RenderSlot> FindSlot(const std::string& id) const {
        std::lock_guard<std::mutex> lock(mutex);
        auto it = slots.find(id);
        return it != slots.end() ? it->second : nullptr;
    }

    std::shared_ptr<RenderSlot> GetOrCreateSlot(const std::string& id) {
        std::lock_guard<std::mutex> lock(mutex);
        auto& slot = slots[id];
        if (!slot) {
            slot = std::make_shared<RenderSlot>(id, &ops, &ops_mutex, engine.get());
            render_probe::registered_slots.store(
                static_cast<int64_t>(slots.size()), std::memory_order_relaxed);
        }
        return slot;
    }
};

namespace {
std::mutex& SlotLookupMutex() {
    static auto* const m = new std::mutex();
    return *m;
}

std::unordered_map<std::string, std::weak_ptr<RenderSlot>>& SlotLookupMap() {
    static auto* const m = new std::unordered_map<std::string, std::weak_ptr<RenderSlot>>();
    return *m;
}

void TrackSlotForCallback(const std::string& id, const std::shared_ptr<RenderSlot>& slot) {
    std::lock_guard<std::mutex> lock(SlotLookupMutex());
    SlotLookupMap()[id] = slot;
}

void UntrackSlotForCallback(const std::string& id) {
    std::lock_guard<std::mutex> lock(SlotLookupMutex());
    SlotLookupMap().erase(id);
}

std::shared_ptr<RenderSlot> RenderSlot::FindSlotForCallback(const std::string& id) {
    std::lock_guard<std::mutex> lock(SlotLookupMutex());
    auto& m = SlotLookupMap();
    auto it = m.find(id);
    return it != m.end() ? it->second.lock() : nullptr;
}
} // namespace

OhosXComponentRendererRegistry& OhosXComponentRendererRegistry::Instance() {
    static auto* const instance = new OhosXComponentRendererRegistry();
    return *instance;
}

OhosXComponentRendererRegistry::OhosXComponentRendererRegistry()
    : impl_(std::make_unique<Impl>()) {}

OhosXComponentRendererRegistry::~OhosXComponentRendererRegistry() = default;

void OhosXComponentRendererRegistry::SetFrameOps(const CohavoraVideoFrameOps& ops) {
    std::lock_guard<std::mutex> lock(impl_->ops_mutex);
    impl_->ops = ops;
}

bool OhosXComponentRendererRegistry::RegisterNativeXComponent(OH_NativeXComponent* component) {
    if (!component) return false;
    char id_buf[OH_XCOMPONENT_ID_LEN_MAX + 1]{};
    uint64_t id_size = OH_XCOMPONENT_ID_LEN_MAX + 1;
    if (OH_NativeXComponent_GetXComponentId(component, id_buf, &id_size) != 0) {
        return false;
    }
    id_buf[OH_XCOMPONENT_ID_LEN_MAX] = '\0';
    const std::string id(id_buf);
    if (id.empty()) return false;

    auto slot = impl_->GetOrCreateSlot(id);
    TrackSlotForCallback(id, slot);
    slot->AttachComponent(component);
    OH_NativeXComponent_ExpectedRateRange ltpo_range{1, 60, 30};
    OH_NativeXComponent_SetExpectedFrameRateRange(component, &ltpo_range);
    OH_NativeXComponent_RegisterSurfaceShowCallback(component, &RenderSlot::OnSurfaceShowStatic);
    OH_NativeXComponent_RegisterSurfaceHideCallback(component, &RenderSlot::OnSurfaceHideStatic);
    const int32_t reg_res = OH_NativeXComponent_RegisterCallback(component, RenderSlot::SharedCallback());
    if (reg_res != 0) {
        COHAVORA_OHOS_LOGW("OH_NativeXComponent_RegisterCallback failed for %{public}s: %{public}d",
                           id.c_str(), reg_res);
    } else {
        COHAVORA_OHOS_LOGI("Registered XComponent id=%{public}s", id.c_str());
    }
    return true;
}

bool OhosXComponentRendererRegistry::AttachSurfaceById(
    const std::string& xcomponent_id, uint64_t surface_id) {
    if (xcomponent_id.empty() || surface_id == 0) {
        return false;
    }
    OHNativeWindow* win = nullptr;
    const int32_t rc = OH_NativeWindow_CreateNativeWindowFromSurfaceId(surface_id, &win);
    if (rc != 0 || !win) {
        COHAVORA_OHOS_LOGW(
            "OH_NativeWindow_CreateNativeWindowFromSurfaceId failed id=%{public}s surface=%{public}llu rc=%{public}d",
            xcomponent_id.c_str(),
            static_cast<unsigned long long>(surface_id),
            rc);
        return false;
    }
    auto slot = impl_->GetOrCreateSlot(xcomponent_id);
    TrackSlotForCallback(xcomponent_id, slot);
    slot->AttachExternalWindow(win, surface_id);
    COHAVORA_OHOS_LOGI(
        "Attached surfaceId=%{public}llu to XComponent id=%{public}s (owners=%{public}u)",
        static_cast<unsigned long long>(surface_id),
        xcomponent_id.c_str(),
        slot->ExternalOwnerCount());
    return true;
}

void OhosXComponentRendererRegistry::DetachSurface(const std::string& xcomponent_id) {
    if (xcomponent_id.empty()) return;
    if (auto slot = impl_->FindSlot(xcomponent_id)) {
        const uint32_t owners = slot->ExternalOwnerCount();
        if (slot->ConsumeStaleDetachIfSharedOrRecent()) {
            COHAVORA_OHOS_LOGI("DetachSurface id=%{public}s ignored stale/shared (owners=%{public}u)",
                               xcomponent_id.c_str(), owners);
            return;
        }
        COHAVORA_OHOS_LOGI("DetachSurface id=%{public}s clearing (owners=%{public}u)",
                           xcomponent_id.c_str(), owners);
        slot->StopAndClear();
    }
}

void OhosXComponentRendererRegistry::UnregisterXComponent(const std::string& xcomponent_id) {
    if (xcomponent_id.empty()) return;
    std::shared_ptr<RenderSlot> dead;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        auto it = impl_->slots.find(xcomponent_id);
        if (it != impl_->slots.end() && it->second) {
            if (it->second->ReleaseExternalOwnerIfShared()) {
                COHAVORA_OHOS_LOGI(
                    "UnregisterXComponent id=%{public}s kept active (remaining owners=%{public}u)",
                    xcomponent_id.c_str(),
                    it->second->ExternalOwnerCount());
                return;
            }
            dead = std::move(it->second);
            impl_->slots.erase(it);
            render_probe::registered_slots.store(
                static_cast<int64_t>(impl_->slots.size()), std::memory_order_relaxed);
        }
    }
    COHAVORA_OHOS_LOGI("UnregisterXComponent id=%{public}s", xcomponent_id.c_str());
    UntrackSlotForCallback(xcomponent_id);
    if (dead) {
        dead->SetFrameSizeCallback(nullptr);
        dead->ShutdownWorker();
    }
}

bool OhosXComponentRendererRegistry::SubmitFrame(
    const std::string& xcomponent_id, cohavora_video_frame* frame) {
    auto slot = impl_->FindSlot(xcomponent_id);
    return slot ? slot->SubmitFrame(frame) : false;
}

bool OhosXComponentRendererRegistry::SubmitFrameView(
    const std::string& xcomponent_id, const cohavora_video_frame_view& view) {
    auto slot = impl_->FindSlot(xcomponent_id);
    return slot ? slot->SubmitFrameView(view) : false;
}

bool OhosXComponentRendererRegistry::SubmitNativeReaderFrame(
    const std::string& xcomponent_id,
    std::shared_ptr<OhosNativeImageReader::Frame> frame,
    uint32_t rotation_degrees) {
    auto slot = impl_->FindSlot(xcomponent_id);
    return slot ? slot->SubmitNativeReaderFrame(std::move(frame), rotation_degrees) : false;
}

size_t OhosXComponentRendererRegistry::DispatchLocalCameraFrame(
    std::shared_ptr<OhosNativeImageReader::Frame> frame,
    uint32_t rotation_degrees) {
    if (!frame) return 0;
    std::vector<std::pair<std::shared_ptr<RenderSlot>, uint64_t>> matching;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        for (const auto& [_, slot] : impl_->slots) {
            uint64_t generation = 0;
            if (slot && slot->MatchesLocalCamera(generation)) {
                matching.emplace_back(slot, generation);
            }
        }
    }
    size_t consumed = 0;
    for (const auto& [slot, generation] : matching) {
        if (slot->SubmitNativeReaderFrame(frame, rotation_degrees, generation)) {
            ++consumed;
        }
    }
    return consumed;
}

size_t OhosXComponentRendererRegistry::DispatchLocalCameraCpuView(
    const cohavora_video_frame_view& view) {
    std::vector<std::pair<std::shared_ptr<RenderSlot>, uint64_t>> matching;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        for (const auto& [_, slot] : impl_->slots) {
            uint64_t generation = 0;
            if (slot && slot->MatchesLocalCamera(generation)) {
                matching.emplace_back(slot, generation);
            }
        }
    }
    size_t consumed = 0;
    for (const auto& [slot, generation] : matching) {
        if (slot->SubmitFrameView(view, generation)) {
            ++consumed;
        }
    }
    return consumed;
}

void OhosXComponentRendererRegistry::BindTrackTarget(
    const std::string& xcomponent_id,
    const cohavora_room* room,
    const std::string& participant_identity,
    const std::string& track_sid,
    bool is_local_camera) {
    if (xcomponent_id.empty()) return;
    auto slot = impl_->GetOrCreateSlot(xcomponent_id);
    slot->SetTrackBinding(room, participant_identity, track_sid, is_local_camera);
}

void OhosXComponentRendererRegistry::SetFrameSizeCallback(
    const std::string& xcomponent_id, XComponentFrameSizeCallback cb) {
    if (xcomponent_id.empty()) return;
    if (cb) {
        auto slot = impl_->GetOrCreateSlot(xcomponent_id);
        slot->SetFrameSizeCallback(std::move(cb));
    } else if (auto slot = impl_->FindSlot(xcomponent_id)) {
        if (slot->HasSharedOrRecentOverlap()) {
            return;
        }
        slot->SetFrameSizeCallback(nullptr);
    }
}

void OhosXComponentRendererRegistry::UnbindTrackTarget(const std::string& xcomponent_id) {
    if (auto slot = impl_->FindSlot(xcomponent_id)) {
        if (slot->ConsumeStaleUnbindIfSharedOrRecent()) {
            COHAVORA_OHOS_LOGI("UnbindTrackTarget id=%{public}s ignored stale/shared", xcomponent_id.c_str());
            return;
        }
        slot->ClearTrackBinding();
    }
}

void OhosXComponentRendererRegistry::UnbindAllForRoom(const cohavora_room* room) {
    if (!room) return;
    if (impl_->engine) {
        impl_->engine->CancelPendingForRoom(room);
    }
    std::vector<std::shared_ptr<RenderSlot>> all_slots;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        all_slots.reserve(impl_->slots.size());
        for (const auto& [_, slot] : impl_->slots) {
            if (slot) all_slots.push_back(slot);
        }
    }
    for (const auto& slot : all_slots) {
        slot->ClearTrackBindingForRoomAndWait(room);
    }
    if (impl_->engine) {
        impl_->engine->CancelPendingForRoom(room);
    }
    cohavora::platform::TrimProcessHeap();
}

size_t OhosXComponentRendererRegistry::DispatchRoomFrame(
    const cohavora_room* room,
    const std::string& participant_identity,
    const std::string& track_sid,
    cohavora_video_frame* frame) {
    if (!room || !frame) return 0;
    std::vector<std::pair<std::shared_ptr<RenderSlot>, uint64_t>> matching;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        for (const auto& [_, slot] : impl_->slots) {
            uint64_t generation = 0;
            if (slot && slot->MatchesTrack(room, participant_identity, track_sid, generation)) {
                matching.emplace_back(slot, generation);
            }
        }
    }
    size_t consumed = 0;
    for (const auto& [slot, generation] : matching) {
        if (slot->SubmitFrame(frame, generation)) {
            ++consumed;
        }
    }
    return consumed;
}

void OhosXComponentRendererRegistry::SetRenderOptions(
    const std::string& xcomponent_id,
    bool mirror_horizontal,
    bool fit_contain) {
    if (auto slot = impl_->GetOrCreateSlot(xcomponent_id)) {
        slot->SetRenderOptions(mirror_horizontal, fit_contain);
    }
}

XComponentRenderStats OhosXComponentRendererRegistry::GetStats(
    const std::string& xcomponent_id) const {
    if (xcomponent_id.empty()) {
        std::vector<std::shared_ptr<RenderSlot>> all_slots;
        {
            std::lock_guard<std::mutex> lock(impl_->mutex);
            all_slots.reserve(impl_->slots.size());
            for (const auto& [_, slot] : impl_->slots) {
                if (slot) all_slots.push_back(slot);
            }
        }
        XComponentRenderStats agg{};
        for (const auto& slot : all_slots) {
            const auto st = slot->GetStats();
            if (st.surface_ready) {
                ++agg.active_surfaces;
            }
            agg.frames_submitted += st.frames_submitted;
            agg.frames_rendered += st.frames_rendered;
            agg.frames_dropped += st.frames_dropped;
            agg.hw_frames += st.hw_frames;
            agg.cpu_frames += st.cpu_frames;
            agg.completed_on_cpu += st.completed_on_cpu;
            agg.last_render_duration_us =
                std::max(agg.last_render_duration_us, st.last_render_duration_us);
        }
        agg.surface_ready = agg.active_surfaces > 0;
        return agg;
    }
    if (auto slot = impl_->FindSlot(xcomponent_id)) {
        auto st = slot->GetStats();
        st.active_surfaces = st.surface_ready ? 1u : 0u;
        return st;
    }
    const std::string prefix = xcomponent_id + "_";
    std::shared_ptr<RenderSlot> fallback_slot;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        for (const auto& [key, slot] : impl_->slots) {
            if (!slot || key.size() <= prefix.size() ||
                key.compare(0, prefix.size(), prefix) != 0) {
                continue;
            }
            if (!fallback_slot) {
                fallback_slot = slot;
            }
            if (slot->GetStats().surface_ready) {
                fallback_slot = slot;
                break;
            }
        }
    }
    if (fallback_slot) {
        auto st = fallback_slot->GetStats();
        st.active_surfaces = st.surface_ready ? 1u : 0u;
        return st;
    }
    return {};
}

} // namespace livekit::ohos
