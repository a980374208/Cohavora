// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "video_render_session.h"

#if defined(_WIN32)
#include "api/video/video_frame.h"
#include "platform/win/shared_d3d11_device_manager.h"
#include "render/native_screen_preview_win.h"
#endif

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace livekit::render {

#if defined(_WIN32)
namespace {
// Called only by the preparation worker. Even the adapter lookup may take a
// device-manager lock. A mismatched or unavailable adapter requires pixels.
bool CanPreviewOnDx11(const webrtc::VideoFrameBuffer* buffer) {
    const auto* native = D3d11Nv12FrameBuffer::FromVideoFrameBuffer(buffer);
    if (!native) return false;
    const auto luid = native->adapter_luid();
    LUID render{};
    return (luid.LowPart || luid.HighPart) &&
        win::SharedD3d11DeviceManager::Instance().GetDefaultAdapterLuid(&render) &&
        render.LowPart == luid.LowPart && render.HighPart == luid.HighPart;
}
} // namespace
#endif

VideoRenderFrame::Ptr LocalVideoRenderInput::PrepareNativeCapture(
        const VideoFrame& frame, const VideoCaptureOptions& options,
        [[maybe_unused]] NativePreviewMailbox::Target target) {
#if defined(_WIN32)
    if (target == NativePreviewMailbox::Target::Dx11 && CanPreviewOnDx11(frame.videoFrameBuffer().get())) {
        const auto angle = static_cast<int>(options.rotation);
        if (angle != 0 && angle != 90 && angle != 180 && angle != 270) return {};
        const auto rtc = webrtc::VideoFrame::Builder()
            .set_video_frame_buffer(frame.videoFrameBuffer())
            .set_rotation(static_cast<webrtc::VideoRotation>(angle))
            .set_timestamp_us(options.timestamp_us)
            .build();
        if (auto native = NativeScreenPreview::CreateFromRtcFrame(rtc, {})) return native;
    }
#endif
    return VideoRenderFrame::FromCapture(frame, options);
}

struct VideoRenderSession::CpuConversionQueue {
    // Only the current slot owns its epoch. In-flight conversions and drained
    // batches must not keep an old destination alive across a key reuse.
    struct Epoch {
        std::string track_id;
        uint64_t binding_generation;
        bool local;
    };

    struct Slot {
        std::string key;
        std::shared_ptr<const Epoch> epoch;
        VideoRenderFrame::Ptr pending;
        QSize pending_hint;
        bool has_completed = false;
        QImage completed_image;
        VideoRenderFrame::Ptr completed_frame;
    };

    struct CompletedItem {
        std::string key;
        std::weak_ptr<const Epoch> epoch;
        QImage image;
        VideoRenderFrame::Ptr frame;
    };

    explicit CpuConversionQueue(std::weak_ptr<State> weak_state, size_t max_slots_value)
        : weak_state_(std::move(weak_state)), max_slots_(max_slots_value) {
        slots_.reserve(std::min<size_t>(max_slots_, 64u));
    }

    ~CpuConversionQueue() {
        Shutdown();
    }

    void Enqueue(const std::string& key, VideoRenderFrame::Ptr frame, QSize hint,
                 const std::string& track_id, uint64_t binding_generation, bool local) {
        if (key.empty() || !frame) return;
        std::unique_lock<std::mutex> lock(mutex_);
        if (stopping_ || !cpu_active_) return;
        Slot* slot = FindSlotLocked(key);
        if (!slot) {
            if (slots_.size() < max_slots_) {
                slots_.emplace_back();
                slot = &slots_.back();
            } else {
                for (auto& candidate : slots_) {
                    if (!candidate.pending && !candidate.has_completed) {
                        slot = &candidate;
                        break;
                    }
                }
            }
        }
        if (!slot) return;
        if (!slot->epoch || slot->key != key || slot->epoch->track_id != track_id ||
            slot->epoch->binding_generation != binding_generation || slot->epoch->local != local) {
            *slot = Slot{key, std::make_shared<const Epoch>(Epoch{track_id, binding_generation, local})};
        }
        slot->pending = std::move(frame);
        slot->pending_hint = hint;
        if (!worker_.joinable()) {
            worker_ = std::thread([this] { WorkerLoop(); });
        }
        lock.unlock();
        cv_.notify_one();
    }

    void DrainCompleted(std::vector<CompletedItem>& out) {
        out.clear();
        std::lock_guard<std::mutex> lock(mutex_);
        if (!cpu_active_) return;
        for (auto& slot : slots_) {
            if (slot.has_completed && slot.epoch) {
                out.push_back({slot.key, slot.epoch, std::move(slot.completed_image), std::move(slot.completed_frame)});
                slot.has_completed = false;
                slot.completed_image = {};
                slot.completed_frame.reset();
            }
        }
    }

    void InvalidateKey(const std::string& key) {
        if (key.empty()) return;
        std::lock_guard<std::mutex> lock(mutex_);
        if (auto* slot = FindSlotLocked(key)) {
            *slot = Slot{key};
        }
    }

    void PurgeAndPauseForGpu() {
        std::unique_lock<std::mutex> lock(mutex_);
        cpu_active_ = false;
        trim_scratch_ = true;
        slots_.clear();
        rr_cursor_ = 0;
        const bool wake = worker_.joinable();
        lock.unlock();
        if (wake) cv_.notify_one();
    }

    void ResumeForCpu() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!stopping_) {
            cpu_active_ = true;
        }
    }

    void Shutdown() {
        std::thread to_join;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
            cpu_active_ = false;
            slots_.clear();
            rr_cursor_ = 0;
            to_join = std::move(worker_);
        }
        cv_.notify_all();
        if (to_join.joinable() && to_join.get_id() != std::this_thread::get_id()) {
            to_join.join();
        }
    }

private:
    Slot* FindSlotLocked(const std::string& key) noexcept {
        for (auto& slot : slots_) {
            if (slot.key == key) return &slot;
        }
        return nullptr;
    }

    bool HasPendingLocked() const noexcept {
        for (const auto& slot : slots_) {
            if (slot.pending) return true;
        }
        return false;
    }

    void WorkerLoop() {
        QtCpuVideoRenderer renderer;
        std::vector<uint8_t> scale_scratch;
        for (;;) {
            std::string key;
            std::weak_ptr<const Epoch> epoch;
            VideoRenderFrame::Ptr frame;
            QSize hint;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [this] {
                    return stopping_ || trim_scratch_ || (cpu_active_ && HasPendingLocked());
                });
                if (stopping_) break;
                if (trim_scratch_) {
                    trim_scratch_ = false;
                    std::vector<uint8_t>{}.swap(scale_scratch);
                }
                if (!cpu_active_ || slots_.empty()) continue;
                const size_t n = slots_.size();
                size_t picked = n;
                for (size_t offset = 0; offset < n; ++offset) {
                    const size_t idx = (rr_cursor_ + offset) % n;
                    if (slots_[idx].pending) {
                        picked = idx;
                        break;
                    }
                }
                if (picked == n) continue;
                rr_cursor_ = (picked + 1u) % n;
                key = slots_[picked].key;
                epoch = slots_[picked].epoch;
                frame = std::move(slots_[picked].pending);
                hint = slots_[picked].pending_hint;
            }

            const auto state = weak_state_.lock();
            if (!state || !state->active.load(std::memory_order_acquire) || !frame) {
                continue;
            }
            const auto convert_started_at = std::chrono::steady_clock::now();
            QImage image = renderer.Convert(*frame, hint, &scale_scratch);
            frame->NotifyRenderStage(
                "qt_cpu_convert",
                std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - convert_started_at));

            bool should_notify = false;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (!stopping_ && cpu_active_) {
                    if (auto* slot = FindSlotLocked(key); slot && slot->epoch && slot->epoch == epoch.lock()) {
                        if (!image.isNull()) {
                            slot->completed_image = std::move(image);
                            slot->completed_frame = std::move(frame);
                            slot->has_completed = true;
                            should_notify = true;
                        } else {
                            state->qt_cpu_conversion_failures.fetch_add(1, std::memory_order_relaxed);
                        }
                    }
                }
            }
            if (should_notify) {
                state->NotifyFrameReady();
            }
        }
        std::vector<uint8_t>{}.swap(scale_scratch);
    }

    std::weak_ptr<State> weak_state_;
    const size_t max_slots_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    std::vector<Slot> slots_;
    size_t rr_cursor_ = 0;
    bool stopping_ = false;
    bool cpu_active_ = true;
    bool trim_scratch_ = false;
};

VideoRenderSession::VideoRenderSession(FrameReadyCallback frame_ready_callback,
                                       size_t max_active_tracks)
    : state_(std::make_shared<State>(NextGeneration(), max_active_tracks)),
      max_active_tracks_(max_active_tracks),
      frame_ready_callback_(frame_ready_callback
          ? std::make_shared<const FrameReadyCallback>(std::move(frame_ready_callback)) : nullptr) {
    std::weak_ptr<State> weak_state = state_;
    auto notify = [weak_state]() {
        if (auto state = weak_state.lock()) {
            state->NotifyFrameReady();
        }
    };
    state_->router->SetFrameReadyCallback(notify);
    local_input_.SetReadyCallback(std::move(notify));
}

VideoRenderSession::~VideoRenderSession() {
    Deactivate();
}

VideoRenderSession::AttachResult VideoRenderSession::AttachRemoteTrack(
        const std::shared_ptr<Track>& track,
        const std::string& identity,
        const std::string& render_key) {
    RemoteTrackSelection selection;
    selection.track = track;
    selection.identity = identity;
    selection.render_key = render_key;
    return AttachSelection(selection, false);
}

VideoRenderSession::SelectionResult VideoRenderSession::ApplySelection(
        uint64_t coordinator_session,
        uint64_t policy_revision,
        const std::vector<RemoteTrackSelection>& selection) {
    SelectionResult result;
    result.coordinator_session = coordinator_session;
    result.policy_revision = policy_revision;
    result.requested = selection.size();

    const auto state = state_;
    if (!state || !state->active.load(std::memory_order_acquire)) {
        for (const auto& value : selection) {
            result.tracks.emplace_back(value.key.publication_sid, AttachResult::Inactive);
        }
        return result;
    }
    if (selection_coordinator_session_ != 0 &&
        (selection_coordinator_session_ != coordinator_session ||
         policy_revision < selection_policy_revision_)) {
        for (const auto& value : selection) {
            result.tracks.emplace_back(
                value.key.publication_sid, AttachResult::StaleSelection);
        }
        result.attached = tracks_.size();
        return result;
    }

    std::unordered_map<std::string, const RemoteTrackSelection*> requested;
    requested.reserve(selection.size());
    for (const auto& value : selection) {
        if (!value.key.publication_sid.empty()) {
            requested.emplace(value.key.publication_sid, &value);
        }
    }

    std::vector<std::string> removed;
    removed.reserve(tracks_.size());
    for (const auto& [track_id, binding] : tracks_) {
        const auto desired = requested.find(track_id);
        if (desired == requested.end() || !binding.validates_lease ||
            binding.key != desired->second->key ||
            binding.media_binding_key != desired->second->media_binding_key ||
            binding.track.lock() != desired->second->track) {
            removed.push_back(track_id);
        }
    }
    for (const auto& track_id : removed) RemoveTrack(track_id);

    selection_coordinator_session_ = coordinator_session;
    selection_policy_revision_ = policy_revision;
    result.tracks.reserve(selection.size());
    for (const auto& value : selection) {
        const auto attach = AttachSelection(value, true);
        result.tracks.emplace_back(value.key.publication_sid, attach);
    }
    result.attached = tracks_.size();
    return result;
}

VideoRenderSession::AttachResult VideoRenderSession::AttachSelection(
        const RemoteTrackSelection& selection,
        bool validates_lease) {
    const auto& track = selection.track;
    const auto& identity = selection.identity;
    const auto& render_key = selection.render_key;
    if (!track || track->kind() != TrackKind::Video || identity.empty()) {
        return AttachResult::InvalidTrack;
    }
    if (validates_lease &&
        (selection.key.publication_sid.empty() ||
         selection.key.publication_sid != track->sid() ||
         selection.media_binding_key.track != selection.key ||
         !IsTrackTicketActive(selection.ticket, selection.key) ||
         !IsMediaBindingTicketActive(
             selection.media_binding_ticket, selection.media_binding_key))) {
        return AttachResult::StaleBinding;
    }
    const auto state = state_;
    if (!state || !state->active.load(std::memory_order_acquire)) {
        return AttachResult::Inactive;
    }

    const std::string track_id = track->sid();
    if (track_id.empty()) {
        return AttachResult::InvalidTrack;
    }
    const auto max_fps = track->source() == TrackSource::Camera ? selection.max_fps : 0;
    const auto native_endpoint = track->remoteVideoEndpoint();

    // A full Room reconnect can recreate the Track object while preserving its
    // SID.  Keeping the old RAII token in that case silently routes every new
    // frame to a dead source.  Replace only when the object actually changed;
    // repeated control-plane notifications for the same object stay idempotent.
    const auto existing = tracks_.find(track_id);
    if (existing != tracks_.end()) {
        if (existing->second.track.lock() == track &&
            existing->second.native_endpoint.lock() == native_endpoint &&
            existing->second.render_key == (render_key.empty() ? identity : render_key) &&
            existing->second.validates_lease == validates_lease &&
            (!validates_lease ||
             (existing->second.key == selection.key &&
              existing->second.media_binding_key == selection.media_binding_key &&
              BindingLeaseActive(existing->second)))) {
            existing->second.admission->SetMaxFps(max_fps);
            if (existing->second.native_consumer) existing->second.native_consumer->SetMaxFps(max_fps);
            return AttachResult::AlreadyBound;
        }
        const std::string old_render_key = existing->second.render_key;
        state->router->RemoveTrack(track_id, state->generation);
        if (existing->second.native_mailbox) existing->second.native_mailbox->Retire();
        ++state->render_revision;
        tracks_.erase(existing);
        InvalidateCpuKey(old_render_key);
    } else if (tracks_.size() >= max_active_tracks_) {
        state->rejected_track_attachments.fetch_add(1, std::memory_order_relaxed);
        return AttachResult::CapacityExceeded;
    }

    const uint64_t generation = state->generation;
    const uint64_t binding_generation = state->next_track_binding_generation.fetch_add(
        1, std::memory_order_relaxed);
    if (!state->router->RegisterTrackBinding(track_id, generation, binding_generation)) {
        state->rejected_track_attachments.fetch_add(1, std::memory_order_relaxed);
        return AttachResult::CapacityExceeded;
    }
    std::weak_ptr<State> weak_state = state;
    const auto track_key = selection.key;
    const auto track_ticket = selection.ticket;
    const auto media_binding_key = selection.media_binding_key;
    const auto media_binding_ticket = selection.media_binding_ticket;
    auto admission = std::make_shared<VideoFrameAdmission>(max_fps);
    const auto valid = [weak_state, weak_track = std::weak_ptr<Track>(track),
                        validates_lease, track_key, track_ticket,
                        media_binding_key, media_binding_ticket] {
        const auto state = weak_state.lock();
        const auto track = weak_track.lock();
        return state && state->active.load(std::memory_order_acquire) && track && !track->muted() &&
            (!validates_lease || (IsTrackTicketActive(track_ticket, track_key) &&
                IsMediaBindingTicketActive(media_binding_ticket, media_binding_key)));
    };
    std::shared_ptr<RemoteVideoFrameConsumer> native_consumer;
    if (native_endpoint) {
        native_consumer = native_endpoint->Subscribe(max_fps, valid);
        if (native_consumer) {
            native_consumer->SetReadyCallback([weak_state]() {
                if (auto state = weak_state.lock()) {
                    state->NotifyFrameReady();
                }
            });
        }
    }
    std::shared_ptr<NativePreviewMailbox> native_mailbox;
    Track::NativeVideoFrameSink native_gpu_sink;
#if defined(_WIN32)
    native_mailbox = std::make_shared<NativePreviewMailbox>(target_);
    native_mailbox->SetReadyCallback([weak_state] {
        if (const auto state = weak_state.lock()) state->NotifyFrameReady();
    });
    native_gpu_sink = [weak_state, admission, lease = std::make_shared<decltype(valid)>(valid),
                       weak_mailbox = std::weak_ptr<NativePreviewMailbox>(native_mailbox)](
                          const webrtc::VideoFrame& rtc_frame,
                          const RenderFrameMetadata& metadata) -> bool {
        const auto input = rtc_frame.video_frame_buffer();
        if (!input || input->type() != webrtc::VideoFrameBuffer::Type::kNative) return false;
        // Declining a native frame here makes Track map it synchronously.
        // A retired or saturated render recipient must consume its own drop.
        const auto state = weak_state.lock();
        const auto mailbox = weak_mailbox.lock();
        if (!state || !mailbox || !admission->active() || !(*lease)()) return true;
        if (mailbox->Submit([rtc_frame, metadata, lease, admission](NativePreviewMailbox::Target target)
                                -> VideoRenderFrame::Ptr {
                if (!admission->active() || !(*lease)()) return {};
                VideoRenderFrame::Ptr frame;
                if (target == NativePreviewMailbox::Target::Dx11 &&
                    CanPreviewOnDx11(rtc_frame.video_frame_buffer().get())) {
                    frame = NativeScreenPreview::CreateFromRtcFrame(rtc_frame, metadata);
                }
                if (!frame && admission->active() && (*lease)()) {
                    frame = VideoRenderFrame::FromI420(OwnedI420Frame::CopyFrom(rtc_frame, metadata));
                }
                return admission->active() && (*lease)() ? frame : nullptr;
            }, metadata.frame_token)) {
            state->track_frames_received.fetch_add(1, std::memory_order_relaxed);
        }
        return true;
    };
#endif
    auto subscription = track->subscribeI420VideoFrames(
        [weak_state, track_id, generation, binding_generation, validates_lease, admission,
         track_key, track_ticket, media_binding_key, media_binding_ticket](OwnedI420Frame::Ptr frame) {
            const auto state = weak_state.lock();
            if (!state || !state->active.load(std::memory_order_acquire) || !admission->active()) {
                return;
            }
            state->track_frames_received.fetch_add(1, std::memory_order_relaxed);
            if (validates_lease &&
                (!IsTrackTicketActive(track_ticket, track_key) ||
                 !IsMediaBindingTicketActive(
                     media_binding_ticket, media_binding_key))) {
                state->lease_rejected_frames.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            state->router->SubmitBound(track_id, generation, binding_generation, std::move(frame));
        }, admission, valid, [weak = std::weak_ptr<RemoteVideoFrameConsumer>(native_consumer)] {
            const auto consumer = weak.lock();
            return consumer && consumer->active();
        }, std::move(native_gpu_sink));
    if (!subscription.active()) {
        state->router->RemoveTrack(track_id, generation);
        return AttachResult::InvalidTrack;
    }

    ++state->render_revision;
    tracks_.emplace(track_id, TrackBinding{identity, render_key.empty() ? identity : render_key,
        track, selection.key, selection.ticket, selection.media_binding_key,
        selection.media_binding_ticket, validates_lease, binding_generation,
        std::move(subscription), std::move(admission), std::move(native_consumer), native_endpoint,
        std::move(native_mailbox)});
    return AttachResult::Attached;
}

void VideoRenderSession::RemoveTrack(const std::string& track_id) {
    const auto state = state_;
    if (!state) {
        return;
    }
    state->router->RemoveTrack(track_id, state->generation);
    if (const auto it = tracks_.find(track_id); it != tracks_.end()) {
        const std::string removed_key = it->second.render_key;
        if (it->second.native_mailbox) it->second.native_mailbox->Retire();
        ++state->render_revision;
        tracks_.erase(it);
        InvalidateCpuKey(removed_key);
    }
}

void VideoRenderSession::RemoveTracksForIdentity(const std::string& identity) {
    std::vector<std::string> track_ids;
    track_ids.reserve(tracks_.size());
    for (const auto& [track_id, binding] : tracks_) {
        if (binding.identity == identity) {
            track_ids.push_back(track_id);
        }
    }
    for (const auto& track_id : track_ids) {
        RemoveTrack(track_id);
    }
}

void VideoRenderSession::RenderLatestFrames() {
    const auto state = state_;
    if (!state || !state->active.load(std::memory_order_acquire)) {
        return;
    }
    if (backend() == Backend::QtCpu && cpu_queue_) {
        DrainCompletedCpuFrames();
        if (!state->active.load(std::memory_order_acquire)) return;
    }

    // A synchronous renderer can unbind the current track or destroy the
    // session. Check only the retained state before advancing the iterator.
    const auto revision = state->render_revision;
    const auto current = [&] {
        return state->active.load(std::memory_order_acquire) && revision == state->render_revision;
    };
    for (auto& [track_id, binding] : tracks_) {
        if (!BindingLeaseActive(binding)) {
            if (binding.native_consumer) binding.native_consumer->Retire();
            if (binding.native_mailbox) binding.native_mailbox->Retire();
            continue;
        }
        auto frame = state->router->TakeLatest(track_id, state->generation);
        const auto track = binding.track.lock();
        uint64_t prepared_token = 0;
        auto prepared = binding.native_mailbox ? binding.native_mailbox->Take(&prepared_token) : nullptr;
        if (track && !track->muted() && binding.native_consumer) {
            if (auto native = binding.native_consumer->Take()) {
                state->track_frames_received.fetch_add(1, std::memory_order_relaxed);
                if (!frame || native->render_metadata().frame_token >= frame->render_metadata().frame_token)
                    frame = std::move(native);
            }
        }
        if (!track || track->muted() || !BindingLeaseActive(binding)) {
            continue;
        }
        if (prepared && (!frame || prepared_token >= frame->render_metadata().frame_token)) {
            if (prepared_token && prepared_token <= binding.last_frame_token) continue;
            binding.last_frame_token = prepared_token;
            RenderFrameFromSource(binding.render_key, std::move(prepared),
                                  track_id, binding.binding_generation, false);
            if (!current()) return;
            continue;
        }
        if (!frame) {
            continue;
        }
        const auto token = frame->render_metadata().frame_token;
        if (token && token <= binding.last_frame_token) continue;
        binding.last_frame_token = token;
        RenderFrameFromSource(binding.render_key, VideoRenderFrame::FromI420(std::move(frame)),
                              track_id, binding.binding_generation, false);
        if (!current()) return;
    }
    if (auto local = local_input_.TakeLatest()) {
        RenderFrameFromSource(local_render_key_, std::move(local), {}, 0, true);
        if (!current()) return;
    }

    if (backend() == Backend::QtCpu && cpu_queue_) {
        DrainCompletedCpuFrames();
    }
}

bool VideoRenderSession::BindingLeaseActive(const TrackBinding& binding) const {
    return !binding.validates_lease ||
        (IsTrackTicketActive(binding.ticket, binding.key) &&
         IsMediaBindingTicketActive(
             binding.media_binding_ticket, binding.media_binding_key));
}

bool VideoRenderSession::UseAsyncCpuConversion() const noexcept {
    return has_frame_ready_notification_ || force_async_cpu_conversion_;
}

void VideoRenderSession::DrainCompletedCpuFrames() {
    const auto state = state_;
    if (!state || !state->active.load(std::memory_order_acquire) || !cpu_queue_ ||
        backend() != Backend::QtCpu || !frame_ready_callback_) {
        return;
    }
    std::vector<CpuConversionQueue::CompletedItem> completed;
    cpu_queue_->DrainCompleted(completed);
    const auto callback = frame_ready_callback_;
    for (auto& item : completed) {
        if (!state->active.load(std::memory_order_acquire) || backend() != Backend::QtCpu) {
            break;
        }
        if (item.image.isNull()) continue;
        // An earlier callback in this very batch can switch backends, replace
        // a source, or revoke the next track. Never call out under the queue lock.
        {
            const auto epoch = item.epoch.lock();
            if (!epoch) continue;
            if (!epoch->track_id.empty()) {
                const auto it = tracks_.find(epoch->track_id);
                if (it == tracks_.end() || it->second.binding_generation != epoch->binding_generation ||
                    it->second.render_key != item.key) continue;
                const auto track = it->second.track.lock();
                if (!track || track->muted()) continue;
                if (!BindingLeaseActive(it->second)) {
                    state->lease_rejected_frames.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
            } else if (epoch->local && (local_render_key_ != item.key || local_source_.expired())) {
                continue;
            }
        }
        (*callback)(item.key, item.image, std::move(item.frame));
        state->delivered_to_qt_cpu.fetch_add(1, std::memory_order_relaxed);
    }
}

void VideoRenderSession::InvalidateCpuKey(const std::string& render_key) {
    if (cpu_queue_ && !render_key.empty()) {
        cpu_queue_->InvalidateKey(render_key);
    }
}

QSize VideoRenderSession::LookupTargetSizeHint(const std::string& render_key) const {
    const auto it = target_size_hints_.find(render_key);
    return it != target_size_hints_.end() ? it->second : QSize{};
}

void VideoRenderSession::AttachLocalSource(const std::shared_ptr<VideoSource>& source, const std::string& key) {
    if (!active() || key.empty()) return;
    const bool same_source = (local_source_.lock() == source);
    const bool same_key = (local_render_key_ == key);
    if (!same_key || !same_source) {
        ++state_->render_revision;
        if (!local_render_key_.empty()) InvalidateCpuKey(local_render_key_);
        InvalidateCpuKey(key);
    }
    if (!same_key) local_input_.Detach();
    local_render_key_ = key;
    local_source_ = source;
    local_input_.Attach(source);
}

void VideoRenderSession::DetachLocalSource() {
    if (state_ && !local_render_key_.empty()) ++state_->render_revision;
    local_input_.Detach();
    if (!local_render_key_.empty()) {
        InvalidateCpuKey(local_render_key_);
    }
    local_source_.reset();
    local_render_key_.clear();
}

void VideoRenderSession::RenderFrame(const std::string& key, VideoRenderFrame::Ptr frame) {
    RenderFrameFromSource(key, std::move(frame), {}, 0, false);
}

void VideoRenderSession::RenderFrameFromSource(const std::string& key, VideoRenderFrame::Ptr frame,
                                              const std::string& track_id, uint64_t binding_generation, bool local) {
    const auto state = state_;
    if (!state || !state->active.load(std::memory_order_acquire) || !frame || key.empty()) return;
    if (backend() == Backend::Gpu) {
        if (const auto callback = gpu_frame_ready_callback_) {
            const auto target_key = key;
            (*callback)(target_key, std::move(frame));
            state->delivered_to_gpu.fetch_add(1, std::memory_order_relaxed);
        }
    } else if (const auto callback = frame_ready_callback_) {
        const QSize hint = LookupTargetSizeHint(key);
        if (UseAsyncCpuConversion()) {
            if (!cpu_queue_) {
                cpu_queue_ = std::make_unique<CpuConversionQueue>(state, max_active_tracks_ + 4u);
            }
            cpu_queue_->Enqueue(key, std::move(frame), hint, track_id, binding_generation, local);
            return;
        }
        const auto revision = state->render_revision;
        const auto target_key = key;
        const auto convert_started_at = std::chrono::steady_clock::now();
        const auto image = cpu_renderer_.Convert(*frame, hint);
        frame->NotifyRenderStage(
            "qt_cpu_convert",
            std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - convert_started_at));
        if (!state->active.load(std::memory_order_acquire) || revision != state->render_revision) return;
        if (!image.isNull()) {
            if (!track_id.empty()) {
                const auto it = tracks_.find(track_id);
                if (it == tracks_.end() || it->second.binding_generation != binding_generation) return;
                const auto track = it->second.track.lock();
                if (!track || track->muted() || !BindingLeaseActive(it->second)) return;
            }
            (*callback)(target_key, image, std::move(frame));
            state->delivered_to_qt_cpu.fetch_add(1, std::memory_order_relaxed);
        } else {
            state->qt_cpu_conversion_failures.fetch_add(1, std::memory_order_relaxed);
        }
    }
}

void VideoRenderSession::SetFrameReadyNotification(std::function<void()> callback) {
    const auto state = state_;
    if (!state || !state->active.load(std::memory_order_acquire)) {
        return;
    }
    has_frame_ready_notification_ = static_cast<bool>(callback);
    std::function<void()> retired;
    {
        std::lock_guard<std::mutex> lock(state->notify_mutex);
        retired = std::exchange(state->frame_ready_notification, std::move(callback));
    }
    retired = {};
}

void VideoRenderSession::SetAsyncCpuConversionEnabled(bool enabled) {
    force_async_cpu_conversion_ = enabled;
}

void VideoRenderSession::SetTargetSizeHint(const std::string& render_key, QSize physical_size) {
    if (render_key.empty()) return;
    if (physical_size.width() <= 0 || physical_size.height() <= 0) {
        target_size_hints_.erase(render_key);
    } else {
        target_size_hints_[render_key] = physical_size;
    }
}

void VideoRenderSession::ClearTargetSizeHints() {
    target_size_hints_.clear();
}

void VideoRenderSession::SetPreviewTarget(NativePreviewMailbox::Target target) {
    if (target_ != target) ++state_->render_revision;
    target_ = target;
    local_input_.SetTarget(target);
    for (auto& [track_id, binding] : tracks_) {
        if (binding.native_mailbox) binding.native_mailbox->SetTarget(target);
    }
}

void VideoRenderSession::UseGpuBackend(GpuFrameReadyCallback frame_ready_callback,
                                       bool accepts_dx11_native_frames) {
    if (!state_ || !state_->active.load(std::memory_order_acquire) || !frame_ready_callback) {
        return;
    }
    if (cpu_queue_) {
        cpu_queue_->PurgeAndPauseForGpu();
    }
    gpu_frame_ready_callback_ = std::make_shared<const GpuFrameReadyCallback>(std::move(frame_ready_callback));
    SetPreviewTarget(accepts_dx11_native_frames
        ? NativePreviewMailbox::Target::Dx11 : NativePreviewMailbox::Target::GpuPixels);
}

void VideoRenderSession::UseQtCpuBackend() {
    if (!state_ || !state_->active.load(std::memory_order_acquire)) {
        return;
    }
    SetPreviewTarget(NativePreviewMailbox::Target::Cpu);
    gpu_frame_ready_callback_ = {};
    if (cpu_queue_) {
        cpu_queue_->ResumeForCpu();
    }
}

void VideoRenderSession::Deactivate() {
    DetachLocalSource();
    auto state = std::move(state_);
    if (state) {
        state->active.store(false, std::memory_order_release);
    }
    for (auto& [track_id, binding] : tracks_) {
        if (binding.native_mailbox) binding.native_mailbox->Retire();
    }
    if (cpu_queue_) {
        cpu_queue_->Shutdown();
        cpu_queue_.reset();
    }
    target_size_hints_.clear();
    has_frame_ready_notification_ = false;
    if (!state) {
        return;
    }

    std::function<void()> retired_notify;
    {
        std::lock_guard<std::mutex> lock(state->notify_mutex);
        retired_notify = std::exchange(state->frame_ready_notification, {});
    }
    retired_notify = {};
    local_input_.SetReadyCallback({});
    state->router->Deactivate(state->generation);
    tracks_.clear();
    selection_coordinator_session_ = 0;
    selection_policy_revision_ = 0;
    frame_ready_callback_ = {};
    gpu_frame_ready_callback_ = {};
}

bool VideoRenderSession::active() const noexcept {
    return state_ && state_->active.load(std::memory_order_acquire);
}

uint64_t VideoRenderSession::generation() const noexcept {
    return state_ ? state_->generation : 0;
}

VideoRenderSession::Statistics VideoRenderSession::statistics() const noexcept {
    const auto state = state_;
    if (!state) {
        return {};
    }
    return {
        state->router->statistics(),
        state->delivered_to_gpu.load(std::memory_order_relaxed),
        state->delivered_to_qt_cpu.load(std::memory_order_relaxed),
        state->qt_cpu_conversion_failures.load(std::memory_order_relaxed),
        state->rejected_track_attachments.load(std::memory_order_relaxed),
        state->track_frames_received.load(std::memory_order_relaxed),
        state->lease_rejected_frames.load(std::memory_order_relaxed),
        tracks_.size(),
        backend(),
    };
}

uint64_t VideoRenderSession::NextGeneration() {
    static std::atomic<uint64_t> next_generation{1};
    return next_generation.fetch_add(1, std::memory_order_relaxed);
}

} // namespace livekit::render
