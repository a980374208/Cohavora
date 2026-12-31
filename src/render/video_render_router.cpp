// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "video_render_router.h"

#include <algorithm>
#include <thread>
#include <utility>
#include <vector>

namespace livekit::render {
namespace {

constexpr size_t kMaxLazyPreviewWorkers = 2;

struct LazyWorkerBudgetPool {
    std::mutex pending_mutex;
    size_t active = 0; // Guarded by pending_mutex.
    std::vector<std::weak_ptr<void>> pending_slots;
};

LazyWorkerBudgetPool& WorkerBudgetPool() noexcept {
    // Only local screen preview uses lazy producers. Allow the current preview
    // and one retiring predecessor; a stuck driver must not accumulate detached
    // workers/native frames when the user repeatedly restarts sharing. The tiny
    // admission state lives for the process, including late worker retirement.
    static auto* const pool = new LazyWorkerBudgetPool();
    return *pool;
}

template <typename T>
void EraseSlotLocked(LazyWorkerBudgetPool& pool, const std::shared_ptr<T>& slot) noexcept {
    pool.pending_slots.erase(
        std::remove_if(pool.pending_slots.begin(), pool.pending_slots.end(),
                       [&slot](const std::weak_ptr<void>& w) {
                           return w.expired() || (!w.owner_before(slot) && !slot.owner_before(w));
                       }),
        pool.pending_slots.end());
}

void PruneExpiredLocked(LazyWorkerBudgetPool& pool) noexcept {
    pool.pending_slots.erase(
        std::remove_if(pool.pending_slots.begin(), pool.pending_slots.end(),
                       [](const std::weak_ptr<void>& w) { return w.expired(); }),
        pool.pending_slots.end());
}

} // namespace

VideoRenderRouter::VideoRenderRouter(uint64_t generation, size_t max_active_tracks)
    : configured_generation_(generation),
      max_active_tracks_(max_active_tracks),
      active_generation_(generation) {}

VideoRenderRouter::~VideoRenderRouter() {
    Deactivate(configured_generation_);
}

bool VideoRenderRouter::StartLazyWorker(const std::shared_ptr<LatestFrameSlot>& slot) {
    if (slot->lazy_worker_started) return true;

    auto& pool = WorkerBudgetPool();
    bool acquired = false;
    {
        std::lock_guard<std::mutex> qlock(pool.pending_mutex);
        if (pool.active < kMaxLazyPreviewWorkers) {
            ++pool.active;
            acquired = true;
        } else if ((slot->lazy_producer || slot->retired_producer) && !slot->lazy_worker_queued) {
            PruneExpiredLocked(pool);
            try {
                pool.pending_slots.emplace_back(slot);
                slot->lazy_worker_queued = true;
            } catch (...) {
            }
        }
    }
    if (!acquired) {
        return false;
    }

    const bool was_queued = slot->lazy_worker_queued;
    slot->lazy_worker_started = true;
    slot->lazy_worker_queued = false;
    slot->permit_held = true;
    try {
        std::thread([slot] {
            RunLazyWorker(slot);
            ReleaseLazyWorkerPermit(slot);
        }).detach();
    } catch (...) {
        slot->lazy_worker_started = false;
        slot->lazy_worker_queued = was_queued;
        slot->permit_held = false;
        {
            std::lock_guard<std::mutex> qlock(pool.pending_mutex);
            if (pool.active > 0) {
                --pool.active;
            }
        }
        return false;
    }
    if (was_queued) {
        std::lock_guard<std::mutex> qlock(pool.pending_mutex);
        EraseSlotLocked(pool, slot);
    }
    return true;
}

void VideoRenderRouter::ReleaseLazyWorkerPermit(const std::shared_ptr<LatestFrameSlot>& slot) noexcept {
    bool release_now = false;
    {
        std::lock_guard<std::mutex> lock(slot->mutex);
        slot->worker_busy = false;
        if (!slot->closed && (slot->lazy_producer || slot->retired_producer)) {
            slot->lazy_worker_started = false;
            release_now = std::exchange(slot->permit_held, false);
            auto& pool = WorkerBudgetPool();
            if (!slot->lazy_worker_queued) {
                std::lock_guard<std::mutex> qlock(pool.pending_mutex);
                PruneExpiredLocked(pool);
                try {
                    pool.pending_slots.emplace_back(slot);
                    slot->lazy_worker_queued = true;
                } catch (...) {
                }
            }
        } else if (slot->permit_held) {
            slot->permit_held = false;
            release_now = true;
        }
    }
    if (release_now) {
        auto& pool = WorkerBudgetPool();
        {
            std::lock_guard<std::mutex> qlock(pool.pending_mutex);
            if (pool.active > 0) {
                --pool.active;
            }
        }
        DrainQueuedLazyWorkers();
    }
}

void VideoRenderRouter::DrainQueuedLazyWorkers() noexcept {
    auto& pool = WorkerBudgetPool();
    for (;;) {
        std::shared_ptr<LatestFrameSlot> next_slot;
        {
            std::lock_guard<std::mutex> qlock(pool.pending_mutex);
            if (pool.active >= kMaxLazyPreviewWorkers) {
                return;
            }
            while (!pool.pending_slots.empty()) {
                auto locked = std::static_pointer_cast<LatestFrameSlot>(
                    pool.pending_slots.front().lock());
                pool.pending_slots.erase(pool.pending_slots.begin());
                if (locked) {
                    next_slot = std::move(locked);
                    break;
                }
            }
            if (pool.pending_slots.empty() && pool.pending_slots.capacity() > 16) {
                std::vector<std::weak_ptr<void>>{}.swap(pool.pending_slots);
            }
        }
        if (!next_slot) {
            return;
        }
        bool spawned = false;
        {
            std::lock_guard<std::mutex> slock(next_slot->mutex);
            next_slot->lazy_worker_queued = false;
            if (!next_slot->closed && !next_slot->lazy_worker_started &&
                (next_slot->lazy_producer || next_slot->retired_producer)) {
                spawned = StartLazyWorker(next_slot);
            }
        }
        if (spawned) {
            next_slot->changed.notify_one();
        }
    }
}

void VideoRenderRouter::RunLazyWorker(std::shared_ptr<LatestFrameSlot> slot) {
    for (;;) {
        std::unique_ptr<PreviewProducer> producer;
        PreviewTarget target = PreviewTarget::Cpu;
        uint64_t epoch = 0;
        bool materialize = false;
        {
            std::unique_lock lock(slot->mutex);
            slot->worker_busy = false;
            slot->changed.wait(lock, [&] {
                return slot->closed || slot->retired_producer ||
                    (slot->lazy_producer && (slot->discard_pending ||
                     (slot->requested && !slot->frame)));
            });
            if (slot->retired_producer) {
                producer = std::move(slot->retired_producer);
                slot->worker_busy = true;
            } else if (slot->lazy_producer) {
                producer = std::move(slot->lazy_producer);
                materialize = !slot->closed && !slot->discard_pending && slot->requested;
                epoch = slot->epoch;
                target = slot->target;
                slot->discard_pending = false;
                slot->worker_busy = true;
            } else if (slot->closed) {
                break;
            }
        }

        VideoRenderFrame::Ptr frame;
        if (materialize) {
            try { frame = (*producer)(target); } catch (...) { /* Drop a failed preview. */ }
        }
        // A producer can retain a D3D texture or perform slow final release.
        // Both materialization and retirement happen outside the metadata lock.
        producer.reset();
        bool published = false;
        std::shared_ptr<std::mutex> notify_mutex;
        std::shared_ptr<std::function<void()>> notify_cb_holder;
        if (frame) {
            std::lock_guard lock(slot->mutex);
            if (!slot->closed && slot->epoch == epoch && slot->requested && !slot->frame) {
                slot->frame = {{}, std::move(frame)};
                slot->requested = false;
                published = true;
                notify_mutex = slot->notify_mutex;
                notify_cb_holder = slot->notify_callback;
            }
        }
        if (published && notify_mutex && notify_cb_holder) {
            std::function<void()> cb;
            {
                std::lock_guard cb_lock(*notify_mutex);
                cb = *notify_cb_holder;
            }
            if (cb) {
                try {
                    cb();
                } catch (...) {
                }
            }
        }
    }
}

void VideoRenderRouter::CloseSlot(const std::shared_ptr<LatestFrameSlot>& slot) {
    bool release_idle_permit = false;
    ReadyFrame discarded_frame;
    std::unique_ptr<PreviewProducer> discarded_lazy;
    std::unique_ptr<PreviewProducer> discarded_retired;
    {
        std::lock_guard lock(slot->mutex);
        slot->closed = true;
        ++slot->epoch;
        slot->requested = false;
        discarded_frame = std::exchange(slot->frame, ReadyFrame{});
        if (!slot->lazy_worker_started) {
            if (slot->lazy_worker_queued) {
                auto& pool = WorkerBudgetPool();
                std::lock_guard<std::mutex> qlock(pool.pending_mutex);
                EraseSlotLocked(pool, slot);
                slot->lazy_worker_queued = false;
            }
            // No worker owns this slot yet; retire queued producers outside locks.
            discarded_lazy = std::move(slot->lazy_producer);
            discarded_retired = std::move(slot->retired_producer);
        }
        if (slot->permit_held && !slot->worker_busy &&
            !slot->lazy_producer && !slot->retired_producer) {
            slot->permit_held = false;
            release_idle_permit = true;
        }
    }
    // The self-contained worker owns its State until its active call and all
    // pending native owners retire. The UI never joins or destroys those owners.
    slot->changed.notify_one();
    if (release_idle_permit) {
        auto& pool = WorkerBudgetPool();
        {
            std::lock_guard<std::mutex> qlock(pool.pending_mutex);
            if (pool.active > 0) {
                --pool.active;
            }
        }
        DrainQueuedLazyWorkers();
    }
}

bool VideoRenderRouter::Submit(const std::string& track_id,
                               uint64_t generation,
                               OwnedI420Frame::Ptr frame) {
    return SubmitReady(track_id, generation, {std::move(frame), {}});
}

bool VideoRenderRouter::SubmitPreview(const std::string& track_id, uint64_t generation,
                                     VideoRenderFrame::Ptr frame) {
    return SubmitReady(track_id, generation, {{}, std::move(frame)});
}

bool VideoRenderRouter::SubmitReady(const std::string& track_id, uint64_t generation, ReadyFrame frame) {
    if (track_id.empty() || !frame) {
        dropped_invalid_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    if (active_generation_.load(std::memory_order_acquire) != generation) {
        rejected_generation_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    auto slot = FindSlotForSubmit(track_id, generation);
    if (!slot) {
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(slot->mutex);
        if (slot->closed) return false;
        if (slot->frame || slot->lazy_producer) {
            replaced_before_render_.fetch_add(1, std::memory_order_relaxed);
        }
        ++slot->epoch;
        slot->requested = false;
        slot->discard_pending = true;
        slot->frame = std::move(frame);
    }
    slot->changed.notify_one();
    submitted_.fetch_add(1, std::memory_order_relaxed);
    NotifyFrameReady();
    return true;
}

bool VideoRenderRouter::SubmitLazy(const std::string& track_id,
                                   uint64_t generation,
                                   LazyFrameProducer producer) {
    if (!producer) return SubmitLazyPreview(track_id, generation, {});
    return SubmitLazyPreview(track_id, generation, [produce = std::move(producer)](PreviewTarget) {
        return VideoRenderFrame::FromI420(produce());
    });
}

bool VideoRenderRouter::SubmitLazyPreview(const std::string& track_id, uint64_t generation,
                                         PreviewProducer producer) {
    if (track_id.empty() || !producer) {
        dropped_invalid_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    if (active_generation_.load(std::memory_order_acquire) != generation) {
        rejected_generation_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    auto slot = FindSlotForSubmit(track_id, generation);
    if (!slot) {
        return false;
    }

    auto pending = std::make_unique<PreviewProducer>(std::move(producer));
    std::unique_ptr<PreviewProducer> rejected_producer;
    bool notify_worker = false;
    {
        std::lock_guard<std::mutex> lock(slot->mutex);
        if (slot->closed) return false;
        if (slot->lazy_producer && slot->retired_producer) {
            dropped_capacity_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        const bool had_pending_or_frame = bool(slot->frame) || bool(slot->lazy_producer);
        const bool moved_to_retired = bool(slot->lazy_producer);
        // Never retire an accepted GPU owner on the capture/UI caller. If the
        // retirement slot is occupied, admission above drops the new input.
        if (moved_to_retired) {
            slot->retired_producer = std::move(slot->lazy_producer);
        }
        slot->lazy_producer = std::move(pending);
        const bool previous_discard_pending = slot->discard_pending;
        slot->discard_pending = false;

        const bool started = StartLazyWorker(slot);
        if (!started && !slot->lazy_worker_queued) {
            // Worker thread creation failed and the slot is not queued. Roll back
            // only this unaccepted producer so the caller retains drop semantics.
            rejected_producer = std::move(slot->lazy_producer);
            if (moved_to_retired) {
                slot->lazy_producer = std::move(slot->retired_producer);
            }
            slot->discard_pending = previous_discard_pending;
            dropped_capacity_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }

        if (had_pending_or_frame) {
            replaced_before_render_.fetch_add(1, std::memory_order_relaxed);
        }
        notify_worker = started;
    }
    if (notify_worker) {
        slot->changed.notify_one();
    }
    submitted_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

bool VideoRenderRouter::RegisterTrackBinding(const std::string& track_id,
                                              uint64_t generation,
                                              uint64_t binding_generation) {
    if (track_id.empty() || binding_generation == 0) {
        dropped_invalid_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    if (active_generation_.load(std::memory_order_acquire) != generation) {
        rejected_generation_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    std::shared_ptr<LatestFrameSlot> slot;
    {
        std::lock_guard<std::mutex> lock(tracks_mutex_);
        if (active_generation_.load(std::memory_order_relaxed) != generation) {
            rejected_generation_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        const auto existing = tracks_.find(track_id);
        if (existing != tracks_.end()) {
            slot = existing->second;
        } else {
            if (tracks_.size() >= max_active_tracks_) {
                dropped_capacity_.fetch_add(1, std::memory_order_relaxed);
                return false;
            }
            slot = std::make_shared<LatestFrameSlot>();
            slot->notify_mutex = ready_callback_mutex_;
            slot->notify_callback = frame_ready_callback_;
            tracks_.emplace(track_id, slot);
        }
    }

    // Clear a frame left by the preceding Track while publishing the new
    // binding identity under the same lock used by SubmitBound.
    std::lock_guard<std::mutex> lock(slot->mutex);
    if (slot->closed) return false;
    ++slot->epoch;
    slot->requested = false;
    slot->discard_pending = true;
    slot->frame = {};
    slot->binding_generation = binding_generation;
    slot->changed.notify_one();
    return true;
}

bool VideoRenderRouter::SubmitBound(const std::string& track_id,
                                    uint64_t generation,
                                    uint64_t binding_generation,
                                    OwnedI420Frame::Ptr frame) {
    if (track_id.empty() || binding_generation == 0 || !frame) {
        dropped_invalid_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    if (active_generation_.load(std::memory_order_acquire) != generation) {
        rejected_generation_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    std::shared_ptr<LatestFrameSlot> slot;
    {
        std::lock_guard<std::mutex> lock(tracks_mutex_);
        if (active_generation_.load(std::memory_order_relaxed) != generation) {
            rejected_generation_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        const auto it = tracks_.find(track_id);
        if (it == tracks_.end()) {
            rejected_binding_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        slot = it->second;
    }

    {
        std::lock_guard<std::mutex> lock(slot->mutex);
        if (slot->closed || slot->binding_generation != binding_generation) {
            rejected_binding_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        if (slot->frame || slot->lazy_producer) {
            replaced_before_render_.fetch_add(1, std::memory_order_relaxed);
        }
        ++slot->epoch;
        slot->requested = false;
        slot->discard_pending = true;
        slot->frame = {std::move(frame), {}};
    }
    slot->changed.notify_one();
    submitted_.fetch_add(1, std::memory_order_relaxed);
    NotifyFrameReady();
    return true;
}

bool VideoRenderRouter::RemoveTrack(const std::string& track_id, uint64_t generation) {
    if (active_generation_.load(std::memory_order_acquire) != generation) {
        rejected_generation_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    std::shared_ptr<LatestFrameSlot> removed;
    {
        std::lock_guard<std::mutex> lock(tracks_mutex_);
        if (active_generation_.load(std::memory_order_relaxed) != generation) {
            rejected_generation_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        const auto it = tracks_.find(track_id);
        if (it == tracks_.end()) return false;
        removed = std::move(it->second);
        tracks_.erase(it);
    }
    CloseSlot(removed);
    return true;
}

OwnedI420Frame::Ptr VideoRenderRouter::TakeLatest(const std::string& track_id, uint64_t generation) {
    auto ready = TakeReady(track_id, generation, PreviewTarget::Cpu);
    return ready.render ? ready.render->ToOwnedI420() : std::move(ready.i420);
}

VideoRenderFrame::Ptr VideoRenderRouter::TakePreview(const std::string& track_id, uint64_t generation,
                                                     PreviewTarget target) {
    auto ready = TakeReady(track_id, generation, target);
    return ready.render ? std::move(ready.render) : VideoRenderFrame::FromI420(std::move(ready.i420));
}

void VideoRenderRouter::RequestPreviewRefresh(uint64_t generation) noexcept {
    if (active_generation_.load(std::memory_order_acquire) != generation) {
        return;
    }
    preview_refresh_requested_.store(true, std::memory_order_release);
}

bool VideoRenderRouter::ConsumePreviewRefreshRequest(uint64_t generation) noexcept {
    if (active_generation_.load(std::memory_order_acquire) != generation) {
        return false;
    }
    return preview_refresh_requested_.exchange(false, std::memory_order_acq_rel);
}

VideoRenderRouter::ReadyFrame VideoRenderRouter::TakeReady(const std::string& track_id, uint64_t generation,
                                                         PreviewTarget target) {
    if (active_generation_.load(std::memory_order_acquire) != generation) {
        rejected_generation_.fetch_add(1, std::memory_order_relaxed);
        return {};
    }

    std::shared_ptr<LatestFrameSlot> slot;
    {
        std::lock_guard<std::mutex> lock(tracks_mutex_);
        if (active_generation_.load(std::memory_order_relaxed) != generation) {
            rejected_generation_.fetch_add(1, std::memory_order_relaxed);
            return {};
        }
        const auto it = tracks_.find(track_id);
        if (it == tracks_.end()) {
            return {};
        }
        slot = it->second;
    }

    ReadyFrame frame;
    {
        std::lock_guard<std::mutex> lock(slot->mutex);
        if (slot->closed) return {};
        if (slot->target != target) {
            ++slot->epoch;
            slot->target = target;
        }
        frame = std::exchange(slot->frame, ReadyFrame{});
        if (target == PreviewTarget::Cpu && frame.render && frame.render->nativePreview())
            frame = {}; // The new CPU request is serviced off the UI thread.
        // One outstanding credit, even when the UI polls during a slow Map.
        // No producer or capture owner ever reaches the consuming UI thread.
        slot->requested = true;
    }
    slot->changed.notify_one();
    return frame;
}

void VideoRenderRouter::DiscardLatest(const std::string& track_id, uint64_t generation) {
    if (active_generation_.load(std::memory_order_acquire) != generation) {
        rejected_generation_.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    std::shared_ptr<LatestFrameSlot> slot;
    {
        std::lock_guard<std::mutex> lock(tracks_mutex_);
        if (active_generation_.load(std::memory_order_relaxed) != generation) {
            rejected_generation_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        const auto it = tracks_.find(track_id);
        if (it == tracks_.end()) {
            return;
        }
        slot = it->second;
    }

    std::lock_guard<std::mutex> lock(slot->mutex);
    ++slot->epoch;
    slot->requested = false;
    slot->discard_pending = true;
    slot->frame = {};
    slot->changed.notify_one();
}

void VideoRenderRouter::SetFrameReadyCallback(std::function<void()> callback) {
    std::function<void()> retired;
    {
        std::lock_guard<std::mutex> lock(*ready_callback_mutex_);
        if (active()) {
            retired = std::exchange(*frame_ready_callback_, std::move(callback));
        } else {
            retired = std::move(callback);
        }
    }
    retired = {};
}

void VideoRenderRouter::NotifyFrameReady() const noexcept {
    std::function<void()> cb;
    try {
        {
            std::lock_guard<std::mutex> lock(*ready_callback_mutex_);
            cb = *frame_ready_callback_;
        }
        if (cb && active()) {
            cb();
        }
    } catch (...) {
    }
}

void VideoRenderRouter::Deactivate(uint64_t generation) {
    uint64_t expected = generation;
    if (!active_generation_.compare_exchange_strong(expected, 0, std::memory_order_acq_rel)) {
        if (expected != 0) {
            rejected_generation_.fetch_add(1, std::memory_order_relaxed);
        }
        return;
    }
    preview_refresh_requested_.store(false, std::memory_order_release);

    std::function<void()> retired_cb;
    {
        std::lock_guard<std::mutex> cb_lock(*ready_callback_mutex_);
        retired_cb = std::exchange(*frame_ready_callback_, {});
    }
    retired_cb = {};

    std::unordered_map<std::string, std::shared_ptr<LatestFrameSlot>> closing;
    {
        std::lock_guard<std::mutex> lock(tracks_mutex_);
        closing.swap(tracks_);
    }
    for (const auto& entry : closing) {
        CloseSlot(entry.second);
    }
}

size_t VideoRenderRouter::active_track_count() const {
    std::lock_guard<std::mutex> lock(tracks_mutex_);
    return tracks_.size();
}

VideoRenderRouter::Statistics VideoRenderRouter::statistics() const noexcept {
    return {
        submitted_.load(std::memory_order_relaxed),
        replaced_before_render_.load(std::memory_order_relaxed),
        rejected_generation_.load(std::memory_order_relaxed),
        rejected_binding_.load(std::memory_order_relaxed),
        dropped_invalid_.load(std::memory_order_relaxed),
        dropped_capacity_.load(std::memory_order_relaxed),
    };
}

std::shared_ptr<VideoRenderRouter::LatestFrameSlot> VideoRenderRouter::FindSlotForSubmit(
    const std::string& track_id,
    uint64_t generation) {
    std::lock_guard<std::mutex> lock(tracks_mutex_);
    if (active_generation_.load(std::memory_order_relaxed) != generation) {
        rejected_generation_.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }

    const auto existing = tracks_.find(track_id);
    if (existing != tracks_.end()) {
        return existing->second;
    }
    if (tracks_.size() >= max_active_tracks_) {
        dropped_capacity_.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }

    auto slot = std::make_shared<LatestFrameSlot>();
    slot->notify_mutex = ready_callback_mutex_;
    slot->notify_callback = frame_ready_callback_;
    tracks_.emplace(track_id, slot);
    return slot;
}

} // namespace livekit::render
