// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "ohos_xcomponent_renderer.h"

#include "ohos_log.h"
#include "ohos_native_frame_painter.h"
#include "ohos_native_image_reader.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <ace/xcomponent/native_interface_xcomponent.h>
#include <native_vsync/native_vsync.h>
#include <native_window/external_window.h>
#include <qos/qos.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <ctime>
#include <memory>
#include <mutex>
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
        std::thread stale_worker;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) {
                return;
            }
            if (started_) {
                if (!worker_exited_) {
                    return;
                }
                stale_worker = std::move(worker_);
                started_ = false;
                worker_exited_ = false;
            }
        }
        if (stale_worker.joinable()) {
            stale_worker.join();
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (started_ || stopping_) {
            return;
        }
        started_ = true;
        worker_exited_ = false;
        alive_.store(true, std::memory_order_release);
        worker_ = std::thread([this] { Run(); });
    }

    void WakeSlot(std::shared_ptr<RenderSlot> slot) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_ || !alive_.load(std::memory_order_acquire)) {
                return;
            }
            if (slot) {
                const bool exists = std::any_of(
                    tracked_slots_.begin(),
                    tracked_slots_.end(),
                    [&](const std::shared_ptr<RenderSlot>& s) { return s.get() == slot.get(); });
                if (!exists) {
                    tracked_slots_.push_back(std::move(slot));
                }
            }
            work_pending_ = true;
        }
        work_cv_.notify_one();
    }

    void Shutdown() {
        std::thread to_join;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (started_) {
                stopping_ = true;
                work_pending_ = true;
                to_join = std::move(worker_);
            } else {
                stopping_ = true;
            }
        }
        work_cv_.notify_all();
        if (to_join.joinable()) {
            to_join.join();
        }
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
        vsync_state_->alive.store(true, std::memory_order_release);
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
            vsync_state_->alive.store(false, std::memory_order_release);
            vsync_state_->request_pending = false;
            vsync_state_->pending_by_slot.clear();
            to_destroy = std::exchange(native_vsync_, nullptr);
        }
        if (to_destroy != nullptr) {
            OH_NativeVSync_Destroy(to_destroy);
        }
    }

    bool InitEgl();
    void CleanupEgl();
    void Run();

    std::mutex mutex_;
    std::condition_variable work_cv_;
    std::thread worker_;
    bool started_ = false;
    bool stopping_ = false;
    bool worker_exited_ = false;
    bool work_pending_ = false;
    std::atomic<bool> alive_{false};
    std::vector<std::shared_ptr<RenderSlot>> tracked_slots_;
    std::shared_ptr<VSyncState> vsync_state_ = std::make_shared<VSyncState>();
    OH_NativeVSync* native_vsync_ = nullptr;

    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLConfig config_ = nullptr;
    EGLContext context_ = EGL_NO_CONTEXT;
    EGLSurface pbuffer_surface_ = EGL_NO_SURFACE;
    std::unique_ptr<OhosNativeFramePainter> painter_;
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
        cohavora_video_frame* dead_frame = nullptr;
        std::shared_ptr<OhosNativeImageReader::Frame> dead_native;
        std::vector<OHNativeWindow*> dead_windows;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            dead_frame = std::exchange(pending_frame_, nullptr);
            dead_native = std::move(pending_native_frame_);
            pending_cpu_.reset();
            frame_size_cb_ = nullptr;
            if (owns_native_window_ && window_ != nullptr) {
                retired_windows_.push_back(std::exchange(window_, nullptr));
                owns_native_window_ = false;
            } else {
                window_ = nullptr;
            }
            dead_windows.swap(retired_windows_);
        }
        ReleaseFrame(dead_frame, nullptr);
        dead_native.reset();
        DestroyOwnedWindows(dead_windows);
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
        if (owned_window && engine_) {
            engine_->EnsureStarted();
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
            last_notified_w_ = 0;
            last_notified_h_ = 0;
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
        if (owned_window != nullptr && engine_) {
            if (auto self = weak_from_this().lock()) {
                engine_->WakeSlot(std::move(self));
            }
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
            ++binding_generation_;
            last_notified_w_ = 0;
            last_notified_h_ = 0;
            if (binding_changed) {
                dead_frame = std::exchange(pending_frame_, nullptr);
                dead_native = std::move(pending_native_frame_);
                pending_cpu_.reset();
                stats_.last_frame_width = 0;
                stats_.last_frame_height = 0;
                release_scratch_requested_ = true;
                need_wake = (engine_ != nullptr && engine_->IsAlive());
            }
        }
        ReleaseFrame(dead_frame, nullptr);
        dead_native.reset();
        if (need_wake) {
            if (auto self = weak_from_this().lock()) {
                engine_->WakeSlot(std::move(self));
            }
        }
    }

    void ClearTrackBinding() {
        cohavora_video_frame* dead_frame = nullptr;
        std::shared_ptr<OhosNativeImageReader::Frame> dead_native;
        bool need_wake = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            binding_ = TrackBinding{};
            ++binding_generation_;
            dead_frame = std::exchange(pending_frame_, nullptr);
            dead_native = std::move(pending_native_frame_);
            pending_cpu_.reset();
            last_notified_w_ = 0;
            last_notified_h_ = 0;
            release_scratch_requested_ = true;
            need_wake = (engine_ != nullptr && engine_->IsAlive());
        }
        if (engine_) {
            engine_->CancelPendingForSlot(id_);
        }
        ReleaseFrame(dead_frame, nullptr);
        dead_native.reset();
        if (need_wake) {
            if (auto self = weak_from_this().lock()) {
                engine_->WakeSlot(std::move(self));
            }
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
            ++binding_generation_;
            dead_frame = std::exchange(pending_frame_, nullptr);
            dead_native = std::move(pending_native_frame_);
            pending_cpu_.reset();
            last_notified_w_ = 0;
            last_notified_h_ = 0;
            release_scratch_requested_ = true;
            need_wake = (engine_ != nullptr && engine_->IsAlive());
        }
        if (engine_) {
            engine_->CancelPendingForSlot(id_);
        }
        ReleaseFrame(dead_frame, nullptr);
        dead_native.reset();
        if (need_wake) {
            if (auto self = weak_from_this().lock()) {
                engine_->WakeSlot(std::move(self));
            }
        }
        {
            std::unique_lock<std::mutex> lock(mutex_);
            destroy_cv_.wait(lock, [this] {
                return !gl_busy_ || !engine_ || !engine_->IsAlive();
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
        last_notified_w_ = 0;
        last_notified_h_ = 0;
    }

    bool MatchesRoom(const cohavora_room* room) const {
        std::lock_guard<std::mutex> lock(mutex_);
        return room != nullptr && binding_.room == room;
    }

    bool MatchesLocalCamera() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return binding_.is_local_camera ||
               binding_.participant_identity == "__local_camera__" ||
               binding_.track_sid == "local_camera";
    }

    bool MatchesTrack(const cohavora_room* room,
                      const std::string& participant_identity,
                      const std::string& track_sid) const {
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
        return true;
    }

    void SetRenderOptions(bool mirror_horizontal, bool fit_contain) {
        bool need_wake = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            mirror_horizontal_ = mirror_horizontal;
            fit_contain_ = fit_contain;
            redraw_requested_ = true;
            need_wake = (surface_ready_ && engine_ != nullptr && engine_->IsAlive());
        }
        if (need_wake) {
            if (auto self = weak_from_this().lock()) {
                engine_->WakeSlot(std::move(self));
            }
        }
    }

    bool SubmitFrame(cohavora_video_frame* frame) {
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
            active_surface = surface_ready_ && window_ != nullptr && !surface_destroy_pending_;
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
        if (active_surface && engine_) {
            if (auto self = weak_from_this().lock()) {
                engine_->WakeSlot(std::move(self));
            }
        }
        return active_surface;
    }

    bool SubmitNativeReaderFrame(std::shared_ptr<OhosNativeImageReader::Frame> frame,
                                 uint32_t rotation_degrees) {
        if (!frame) return false;
        cohavora_video_frame* dropped = nullptr;
        std::shared_ptr<OhosNativeImageReader::Frame> dropped_native;
        bool active_surface = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            active_surface = surface_ready_ && window_ != nullptr && !surface_destroy_pending_;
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
        if (active_surface && engine_) {
            if (auto self = weak_from_this().lock()) {
                engine_->WakeSlot(std::move(self));
            }
        }
        return active_surface;
    }

    bool SubmitFrameView(const cohavora_video_frame_view& view) {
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
            active_surface = surface_ready_ && window_ != nullptr && !surface_destroy_pending_;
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
        if (active_surface && engine_) {
            if (auto self = weak_from_this().lock()) {
                engine_->WakeSlot(std::move(self));
            }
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
            last_notified_w_ = 0;
            last_notified_h_ = 0;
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
                engine_ && engine_->IsAlive()) {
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

        if (need_wait && engine_) {
            if (auto self = weak_from_this().lock()) {
                engine_->WakeSlot(std::move(self));
            }
            {
                std::unique_lock<std::mutex> lock(mutex_);
                destroy_cv_.wait(lock, [this] {
                    return (!surface_destroy_pending_ && !gl_busy_) ||
                           !engine_ || !engine_->IsAlive();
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
        if (window && engine_) {
            engine_->EnsureStarted();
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
            last_notified_w_ = 0;
            last_notified_h_ = 0;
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
        if (window != nullptr && engine_) {
            if (auto self = weak_from_this().lock()) {
                engine_->WakeSlot(std::move(self));
            }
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
        if (should_wake && engine_) {
            if (auto self = weak_from_this().lock()) {
                engine_->WakeSlot(std::move(self));
            }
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
        if (should_wake && engine_) {
            if (auto self = weak_from_this().lock()) {
                engine_->WakeSlot(std::move(self));
            }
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
            if (engine_ && engine_->IsAlive()) {
                clean_cache_pending_ = true;
                should_wake = true;
            } else if (!gl_busy_) {
                direct_clean_win = target;
            }
        }
        if (direct_clean_win) {
            OH_NativeWindow_CleanCache(direct_clean_win);
        }
        if (should_wake && engine_) {
            if (auto self = weak_from_this().lock()) {
                engine_->WakeSlot(std::move(self));
            }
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

    bool HasPendingEngineWork() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return surface_destroy_pending_ || surface_create_pending_ ||
               clean_cache_pending_ || !retired_windows_.empty() ||
               pending_frame_ != nullptr || pending_native_frame_ != nullptr ||
               pending_cpu_ != nullptr || release_scratch_requested_;
    }

    bool CanDetachFromEngine() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return !surface_ready_ &&
               egl_surface_ == EGL_NO_SURFACE &&
               !surface_create_pending_ &&
               !surface_destroy_pending_ &&
               !clean_cache_pending_ &&
               retired_windows_.empty() &&
               !gl_busy_ &&
               pending_frame_ == nullptr &&
               pending_native_frame_ == nullptr &&
               pending_cpu_ == nullptr &&
               !release_scratch_requested_;
    }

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
    std::condition_variable destroy_cv_;
    bool surface_ready_ = false;
    bool surface_create_pending_ = false;
    bool surface_destroy_pending_ = false;
    bool clean_cache_pending_ = false;
    bool gl_busy_ = false;
    bool redraw_requested_ = false;
    bool release_scratch_requested_ = false;
    int32_t width_ = 0;
    int32_t height_ = 0;
    bool mirror_horizontal_ = false;
    bool fit_contain_ = true;

    TrackBinding binding_{};
    uint64_t binding_generation_ = 0;
    cohavora_video_frame* pending_frame_ = nullptr;
    std::shared_ptr<OhosNativeImageReader::Frame> pending_native_frame_;
    uint32_t pending_native_rot_ = 0;
    std::shared_ptr<OwnedCpuSnapshot> pending_cpu_;
    XComponentFrameSizeCallback frame_size_cb_;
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

bool SharedGlEngine::InitEgl() {
    display_ = AcquireOhosEglDisplay();
    if (display_ == EGL_NO_DISPLAY) {
        COHAVORA_OHOS_LOGE("Shared XComponent EGL init failed");
        display_ = EGL_NO_DISPLAY;
        return false;
    }
    if (eglBindAPI(EGL_OPENGL_ES_API) != EGL_TRUE) {
        COHAVORA_OHOS_LOGW("Shared XComponent eglBindAPI(EGL_OPENGL_ES_API) failed: 0x%{public}x",
                           static_cast<unsigned>(eglGetError()));
    }

    static constexpr EGLint kConfigAttribs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    EGLint num_configs = 0;
    if (eglChooseConfig(display_, kConfigAttribs, &config_, 1, &num_configs) != EGL_TRUE ||
        num_configs <= 0 || !config_) {
        COHAVORA_OHOS_LOGE("Shared XComponent eglChooseConfig failed: 0x%{public}x",
                           static_cast<unsigned>(eglGetError()));
        CleanupEgl();
        return false;
    }

    static constexpr EGLint kCtxAttribsEs2[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    context_ = eglCreateContext(display_, config_, EGL_NO_CONTEXT, kCtxAttribsEs2);
    if (context_ == EGL_NO_CONTEXT) {
        COHAVORA_OHOS_LOGE("Shared XComponent eglCreateContext(ES2) failed: 0x%{public}x",
                           static_cast<unsigned>(eglGetError()));
        CleanupEgl();
        return false;
    }

    static constexpr EGLint kPbufferAttribs[] = {
        EGL_WIDTH, 1,
        EGL_HEIGHT, 1,
        EGL_NONE
    };
    pbuffer_surface_ = eglCreatePbufferSurface(display_, config_, kPbufferAttribs);
    if (pbuffer_surface_ == EGL_NO_SURFACE ||
        eglMakeCurrent(display_, pbuffer_surface_, pbuffer_surface_, context_) != EGL_TRUE) {
        COHAVORA_OHOS_LOGE("Shared XComponent pbuffer/MakeCurrent failed: 0x%{public}x",
                           static_cast<unsigned>(eglGetError()));
        CleanupEgl();
        return false;
    }

    painter_ = OhosNativeFramePainter::Create(display_);
    if (!painter_) {
        COHAVORA_OHOS_LOGE("Shared XComponent OhosNativeFramePainter::Create failed");
        CleanupEgl();
        return false;
    }

    InitVSync();
    COHAVORA_OHOS_LOGI("Shared XComponent GL engine initialized (requested_es=2)");
    return true;
}

void SharedGlEngine::CleanupEgl() {
    DestroyVSync();
    if (display_ != EGL_NO_DISPLAY) {
        if (pbuffer_surface_ != EGL_NO_SURFACE && context_ != EGL_NO_CONTEXT) {
            eglMakeCurrent(display_, pbuffer_surface_, pbuffer_surface_, context_);
        }
        painter_.reset();
        eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (pbuffer_surface_ != EGL_NO_SURFACE) {
            eglDestroySurface(display_, pbuffer_surface_);
            pbuffer_surface_ = EGL_NO_SURFACE;
        }
        if (context_ != EGL_NO_CONTEXT) {
            eglDestroyContext(display_, context_);
            context_ = EGL_NO_CONTEXT;
        }
        ReleaseOhosEglDisplay(display_);
        display_ = EGL_NO_DISPLAY;
    } else {
        painter_.reset();
    }
    config_ = nullptr;
}

void SharedGlEngine::Run() {
    OH_QoS_SetThreadQoS(QOS_USER_INTERACTIVE);
    if (!InitEgl()) {
        std::vector<std::shared_ptr<RenderSlot>> to_clear;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            alive_.store(false, std::memory_order_release);
            worker_exited_ = true;
            to_clear.swap(tracked_slots_);
        }
        for (const auto& slot : to_clear) {
            if (slot) slot->ForceClearOnEngineExit();
        }
        return;
    }

    for (;;) {
        std::vector<std::shared_ptr<RenderSlot>> work_slots;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            work_cv_.wait(lock, [this] {
                return stopping_ || work_pending_;
            });
            if (stopping_) {
                break;
            }
            work_pending_ = false;
            work_slots = tracked_slots_;
        }

        // Phase 1: Destroy any pending surfaces safely (pbuffer current before eglDestroySurface).
        for (const auto& slot : work_slots) {
            if (!slot) continue;
            EGLSurface surf_to_destroy = EGL_NO_SURFACE;
            bool had_destroy = false;
            std::vector<OHNativeWindow*> windows_to_destroy;
            OHNativeWindow* window_to_clean = nullptr;
            {
                std::lock_guard<std::mutex> lock(slot->mutex_);
                if (slot->surface_destroy_pending_) {
                    had_destroy = true;
                    surf_to_destroy = std::exchange(slot->egl_surface_, EGL_NO_SURFACE);
                    slot->gl_busy_ = true;
                } else {
                    windows_to_destroy.swap(slot->retired_windows_);
                    if (slot->clean_cache_pending_ && slot->window_ != nullptr) {
                        slot->clean_cache_pending_ = false;
                        window_to_clean = slot->window_;
                        slot->gl_busy_ = true;
                    } else {
                        slot->clean_cache_pending_ = false;
                    }
                }
            }
            if (had_destroy) {
                if (surf_to_destroy != EGL_NO_SURFACE) {
                    eglMakeCurrent(display_, pbuffer_surface_, pbuffer_surface_, context_);
                    eglDestroySurface(display_, surf_to_destroy);
                }

                {
                    std::lock_guard<std::mutex> lock(slot->mutex_);
                    slot->surface_destroy_pending_ = false;
                    slot->gl_busy_ = false;
                    if (!slot->surface_ready_) {
                        if (slot->owns_native_window_ && slot->window_ != nullptr) {
                            slot->retired_windows_.push_back(std::exchange(slot->window_, nullptr));
                            slot->owns_native_window_ = false;
                        } else {
                            slot->window_ = nullptr;
                        }
                    }
                    windows_to_destroy.swap(slot->retired_windows_);
                    if (slot->clean_cache_pending_ && slot->window_ != nullptr &&
                        slot->surface_ready_) {
                        slot->clean_cache_pending_ = false;
                        window_to_clean = slot->window_;
                    } else {
                        slot->clean_cache_pending_ = false;
                    }
                }
                RenderSlot::DestroyOwnedWindows(windows_to_destroy);
                if (window_to_clean) {
                    OH_NativeWindow_CleanCache(window_to_clean);
                }
                slot->destroy_cv_.notify_all();
            } else {
                RenderSlot::DestroyOwnedWindows(windows_to_destroy);
                if (window_to_clean) {
                    eglMakeCurrent(display_, pbuffer_surface_, pbuffer_surface_, context_);
                    OH_NativeWindow_CleanCache(window_to_clean);
                    {
                        std::lock_guard<std::mutex> lock(slot->mutex_);
                        slot->gl_busy_ = false;
                    }
                    slot->destroy_cv_.notify_all();
                }
            }
        }

        // Phase 2: Create any pending surfaces.
        for (const auto& slot : work_slots) {
            if (!slot) continue;
            OHNativeWindow* win = nullptr;
            {
                std::lock_guard<std::mutex> lock(slot->mutex_);
                if (slot->surface_create_pending_ &&
                    !slot->surface_destroy_pending_ &&
                    slot->surface_ready_ &&
                    slot->window_ != nullptr &&
                    slot->egl_surface_ == EGL_NO_SURFACE) {
                    win = slot->window_;
                    slot->surface_create_pending_ = false;
                    slot->gl_busy_ = true;
                }
            }
            if (!win) continue;

            EGLSurface new_surf = eglCreateWindowSurface(
                display_, config_, reinterpret_cast<EGLNativeWindowType>(win), nullptr);
            if (new_surf != EGL_NO_SURFACE) {
                if (eglMakeCurrent(display_, new_surf, new_surf, context_) == EGL_TRUE) {
                    static std::atomic<bool> logged_win_gl{false};
                    if (!logged_win_gl.exchange(true, std::memory_order_acq_rel)) {
                        const char* gl_ren = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
                        const char* gl_v = reinterpret_cast<const char*>(glGetString(GL_VERSION));
                        COHAVORA_OHOS_LOGI(
                            "Shared XComponent window surface GL: renderer=%{public}s, version=%{public}s",
                            gl_ren ? gl_ren : "",
                            gl_v ? gl_v : "");
                    }
                    eglSwapInterval(display_, 0);
                    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
                    glClear(GL_COLOR_BUFFER_BIT);
                    eglSwapBuffers(display_, new_surf);
                    eglMakeCurrent(display_, pbuffer_surface_, pbuffer_surface_, context_);
                } else {
                    eglMakeCurrent(display_, pbuffer_surface_, pbuffer_surface_, context_);
                    eglDestroySurface(display_, new_surf);
                    new_surf = EGL_NO_SURFACE;
                }
            }

            bool destroyed_mid_create = false;
            bool superseded_by_new_surface = false;
            {
                std::lock_guard<std::mutex> lock(slot->mutex_);
                if (slot->surface_destroy_pending_ || !slot->surface_ready_) {
                    destroyed_mid_create = true;
                    superseded_by_new_surface = slot->surface_ready_ && slot->surface_create_pending_;
                } else {
                    slot->egl_surface_ = new_surf;
                    slot->gl_busy_ = false;
                }
            }
            if (!destroyed_mid_create) {
                slot->destroy_cv_.notify_all();
            }
            if (destroyed_mid_create) {
                if (new_surf != EGL_NO_SURFACE) {
                    eglMakeCurrent(display_, pbuffer_surface_, pbuffer_surface_, context_);
                    eglDestroySurface(display_, new_surf);
                }
                std::vector<OHNativeWindow*> windows_to_destroy;
                {
                    std::lock_guard<std::mutex> lock(slot->mutex_);
                    slot->egl_surface_ = EGL_NO_SURFACE;
                    slot->surface_destroy_pending_ = false;
                    slot->gl_busy_ = false;
                    if (!superseded_by_new_surface) {
                        if (slot->owns_native_window_ && slot->window_ != nullptr) {
                            slot->retired_windows_.push_back(std::exchange(slot->window_, nullptr));
                            slot->owns_native_window_ = false;
                        } else {
                            slot->window_ = nullptr;
                        }
                    }
                    windows_to_destroy.swap(slot->retired_windows_);
                }
                RenderSlot::DestroyOwnedWindows(windows_to_destroy);
                slot->destroy_cv_.notify_all();
            } else if (new_surf == EGL_NO_SURFACE) {
                COHAVORA_OHOS_LOGE("XComponent eglCreateWindowSurface/MakeCurrent failed for %{public}s",
                                   slot->id_.c_str());
            }
        }

        // Phase 3: Render pending frames / release scratch buffers across active slots.
        bool switched_to_slot_surface = false;
        for (const auto& slot : work_slots) {
            if (!slot) continue;
            cohavora_video_frame* frame = nullptr;
            std::shared_ptr<OhosNativeImageReader::Frame> native_frame;
            uint32_t native_rot = 0;
            std::shared_ptr<OwnedCpuSnapshot> cpu_snap;
            EGLSurface surf = EGL_NO_SURFACE;
            int32_t vp_w = 0;
            int32_t vp_h = 0;
            bool mirror = false;
            bool fit = true;
            bool clear_scratch = false;
            bool can_render = false;
            const cohavora_room* bound_room = nullptr;
            std::string bound_track_sid;
            uint64_t captured_gen = 0;

            {
                std::lock_guard<std::mutex> lock(slot->mutex_);
                clear_scratch = std::exchange(slot->release_scratch_requested_, false);
                frame = std::exchange(slot->pending_frame_, nullptr);
                native_frame = std::move(slot->pending_native_frame_);
                native_rot = slot->pending_native_rot_;
                cpu_snap = std::exchange(slot->pending_cpu_, nullptr);
                slot->redraw_requested_ = false;

                can_render = !slot->surface_destroy_pending_ &&
                             slot->surface_ready_ &&
                             slot->egl_surface_ != EGL_NO_SURFACE &&
                             (frame != nullptr || native_frame != nullptr || cpu_snap != nullptr);
                if (can_render) {
                    surf = slot->egl_surface_;
                    vp_w = slot->width_;
                    vp_h = slot->height_;
                    mirror = slot->mirror_horizontal_;
                    fit = slot->fit_contain_;
                    bound_room = slot->binding_.room;
                    bound_track_sid = slot->binding_.track_sid;
                    captured_gen = slot->binding_generation_;
                    slot->gl_busy_ = true;
                }
            }

            if (clear_scratch) {
                if (switched_to_slot_surface) {
                    eglMakeCurrent(display_, pbuffer_surface_, pbuffer_surface_, context_);
                    switched_to_slot_surface = false;
                }
                painter_->ReleaseScratchBuffers();
            }

            if (!can_render) {
                if (frame) {
                    slot->ReleaseFrame(frame, nullptr);
                }
                native_frame.reset();
                continue;
            }

            if (eglMakeCurrent(display_, surf, surf, context_) != EGL_TRUE) {
                if (frame) {
                    slot->ReleaseFrame(frame, nullptr);
                }
                native_frame.reset();
                {
                    std::lock_guard<std::mutex> lock(slot->mutex_);
                    slot->gl_busy_ = false;
                }
                slot->destroy_cv_.notify_all();
                continue;
            }
            switched_to_slot_surface = true;

            if (vp_w <= 0 || vp_h <= 0) {
                EGLint sw = 0;
                EGLint sh = 0;
                eglQuerySurface(display_, surf, EGL_WIDTH, &sw);
                eglQuerySurface(display_, surf, EGL_HEIGHT, &sh);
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
                auto ops = slot->SnapshotOps();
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
                    drawn = painter_->DrawFrameView(view, vp_w, vp_h, mirror, fit);
                    if (drawn) {
                        const bool submitted = eglSwapBuffers(display_, surf) == EGL_TRUE;
                        if (submitted) {
                            if (ops.notify_rendered) {
                                const auto draw_us = std::chrono::duration_cast<std::chrono::microseconds>(
                                    std::chrono::steady_clock::now() - start_t).count();
                                ops.notify_rendered(frame, draw_us);
                            }
                            if (bound_room != nullptr && ops.get_metadata && ops.report_presentation) {
                                bool binding_still_valid = false;
                                {
                                    std::lock_guard<std::mutex> lock(slot->mutex_);
                                    binding_still_valid =
                                        (slot->binding_generation_ == captured_gen &&
                                         slot->binding_.room == bound_room);
                                }
                                if (binding_still_valid) {
                                    cohavora_video_frame_metadata meta{};
                                    meta.struct_size = sizeof(meta);
                                    if (ops.get_metadata(frame, &meta) == COHAVORA_STATUS_OK &&
                                        meta.has_frame_id != 0 && meta.frame_id != 0) {
                                        RecordSubmittedFrame(
                                            slot->id_, bound_room, bound_track_sid, meta.frame_id, ops);
                                    }
                                }
                            }
                        }
                        slot->logged_draw_fail_ = false;
                    } else if (!slot->logged_draw_fail_) {
                        slot->logged_draw_fail_ = true;
                        COHAVORA_OHOS_LOGE(
                            "XComponent DrawFrameView failed: id=%{public}s, pf=%{public}u, %{public}ux%{public}u, planes=%{public}u, vp=%{public}dx%{public}d, glErr=0x%{public}x",
                            slot->id_.c_str(), view.pixel_format, view.width, view.height,
                            view.plane_count, vp_w, vp_h, static_cast<unsigned>(glGetError()));
                    }
                } else if (!slot->logged_draw_fail_) {
                    slot->logged_draw_fail_ = true;
                    COHAVORA_OHOS_LOGE(
                        "XComponent frame skip: id=%{public}s, view_rc=%{public}d, vp=%{public}dx%{public}d",
                        slot->id_.c_str(), static_cast<int32_t>(view_rc), vp_w, vp_h);
                }
                const lk_native_sync_token* tok_ptr = nullptr;
                SyncFd ret;
                lk_native_sync_token tok{};
                if (is_hw && drawn) {
                    ret = painter_->ExportRetirementFence();
                    if (ret.get() >= 0) {
                        tok.struct_size = sizeof(tok);
                        tok.sync_kind = LK_NATIVE_SYNC_POSIX_SYNC_FD;
                        tok.fd = ret.get();
                        tok_ptr = &tok;
                    }
                }
                slot->ReleaseFrame(frame, tok_ptr);
                native_frame.reset();
            } else if (native_frame) {
                if (vp_w > 0 && vp_h > 0) {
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
                    drawn = painter_->DrawFrameView(view, vp_w, vp_h, mirror, fit);
                    if (drawn) {
                        eglSwapBuffers(display_, surf);
                        slot->logged_draw_fail_ = false;
                    } else if (!slot->logged_draw_fail_) {
                        slot->logged_draw_fail_ = true;
                        COHAVORA_OHOS_LOGE(
                            "XComponent local native DrawFrameView failed: id=%{public}s, %{public}ux%{public}u, vp=%{public}dx%{public}d, glErr=0x%{public}x",
                            slot->id_.c_str(), view.width, view.height, vp_w, vp_h, static_cast<unsigned>(glGetError()));
                    }
                }
                SyncFd ret = painter_->ExportRetirementFence();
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
            } else if (cpu_snap && vp_w > 0 && vp_h > 0) {
                cohavora_video_frame_view view = cpu_snap->AsView();
                f_w = static_cast<int32_t>(view.width);
                f_h = static_cast<int32_t>(view.height);
                f_rot = view.rotation_degrees;
                drawn = painter_->DrawFrameView(view, vp_w, vp_h, mirror, fit);
                if (drawn) {
                    eglSwapBuffers(display_, surf);
                }
            }

            const auto elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - start_t).count();
            const uint64_t cpu_completed = painter_->completed_on_cpu();
            const int32_t norm_rot = (static_cast<int32_t>(f_rot % 360u) + 360) % 360;
            const bool swapped = (norm_rot == 90 || norm_rot == 270);
            const int32_t eff_w = swapped ? f_h : f_w;
            const int32_t eff_h = swapped ? f_w : f_h;
            XComponentFrameSizeCallback size_cb;
            {
                std::lock_guard<std::mutex> lock(slot->mutex_);
                slot->gl_busy_ = false;
                if (drawn) {
                    ++slot->stats_.frames_rendered;
                    if (is_hw) ++slot->stats_.hw_frames;
                    else ++slot->stats_.cpu_frames;
                    slot->stats_.completed_on_cpu = cpu_completed;
                    if (vp_w > 0 && vp_h > 0) {
                        slot->stats_.width = vp_w;
                        slot->stats_.height = vp_h;
                    }
                    slot->stats_.last_frame_width = eff_w > 0 ? eff_w : f_w;
                    slot->stats_.last_frame_height = eff_h > 0 ? eff_h : f_h;
                    slot->stats_.last_render_duration_us = elapsed_us;
                    if (eff_w > 0 && eff_h > 0 &&
                        (eff_w != slot->last_notified_w_ || eff_h != slot->last_notified_h_)) {
                        slot->last_notified_w_ = eff_w;
                        slot->last_notified_h_ = eff_h;
                        size_cb = slot->frame_size_cb_;
                    }
                }
            }
            slot->destroy_cv_.notify_all();
            if (size_cb && eff_w > 0 && eff_h > 0) {
                size_cb(eff_w, eff_h);
            }
        }

        if (switched_to_slot_surface) {
            eglMakeCurrent(display_, pbuffer_surface_, pbuffer_surface_, context_);
        }

        // Prune idle destroyed slots and ensure any newly arrived work keeps the loop awake.
        {
            std::lock_guard<std::mutex> lock(mutex_);
            tracked_slots_.erase(
                std::remove_if(
                    tracked_slots_.begin(),
                    tracked_slots_.end(),
                    [](const std::shared_ptr<RenderSlot>& s) {
                        return !s || s->CanDetachFromEngine();
                    }),
                tracked_slots_.end());
            if (!work_pending_) {
                for (const auto& s : tracked_slots_) {
                    if (s && s->HasPendingEngineWork()) {
                        work_pending_ = true;
                        break;
                    }
                }
            }
        }
    }

    // Shutdown cleanup: destroy any remaining slot surfaces while display/context are valid.
    std::vector<std::shared_ptr<RenderSlot>> remaining;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        alive_.store(false, std::memory_order_release);
        remaining.swap(tracked_slots_);
    }
    eglMakeCurrent(display_, pbuffer_surface_, pbuffer_surface_, context_);
    for (const auto& slot : remaining) {
        if (!slot) continue;
        EGLSurface surf = EGL_NO_SURFACE;
        {
            std::lock_guard<std::mutex> lock(slot->mutex_);
            surf = std::exchange(slot->egl_surface_, EGL_NO_SURFACE);
        }
        if (surf != EGL_NO_SURFACE) {
            eglDestroySurface(display_, surf);
        }
        slot->ForceClearOnEngineExit();
    }
    CleanupEgl();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        worker_exited_ = true;
    }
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
        }
        for (const auto& slot : all_slots) {
            slot->StopAndClear();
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
        }
    }
    COHAVORA_OHOS_LOGI("UnregisterXComponent id=%{public}s", xcomponent_id.c_str());
    UntrackSlotForCallback(xcomponent_id);
    if (dead) {
        dead->SetFrameSizeCallback(nullptr);
        dead->StopAndClear();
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
    std::vector<std::shared_ptr<RenderSlot>> matching;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        for (const auto& [_, slot] : impl_->slots) {
            if (slot && slot->MatchesLocalCamera()) {
                matching.push_back(slot);
            }
        }
    }
    size_t consumed = 0;
    for (const auto& slot : matching) {
        if (slot->SubmitNativeReaderFrame(frame, rotation_degrees)) {
            ++consumed;
        }
    }
    return consumed;
}

size_t OhosXComponentRendererRegistry::DispatchLocalCameraCpuView(
    const cohavora_video_frame_view& view) {
    std::vector<std::shared_ptr<RenderSlot>> matching;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        for (const auto& [_, slot] : impl_->slots) {
            if (slot && slot->MatchesLocalCamera()) {
                matching.push_back(slot);
            }
        }
    }
    size_t consumed = 0;
    for (const auto& slot : matching) {
        if (slot->SubmitFrameView(view)) {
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
}

size_t OhosXComponentRendererRegistry::DispatchRoomFrame(
    const cohavora_room* room,
    const std::string& participant_identity,
    const std::string& track_sid,
    cohavora_video_frame* frame) {
    if (!room || !frame) return 0;
    std::vector<std::shared_ptr<RenderSlot>> matching;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        for (const auto& [_, slot] : impl_->slots) {
            if (slot && slot->MatchesTrack(room, participant_identity, track_sid)) {
                matching.push_back(slot);
            }
        }
    }
    size_t consumed = 0;
    for (const auto& slot : matching) {
        if (slot->SubmitFrame(frame)) {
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
