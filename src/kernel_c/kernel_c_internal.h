// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "cohavora_kernel_c.h"

#include "core/data_track.h"
#include "core/detail/bounded_idle_worker_pool.h"
#include "core/local_audio_track.h"
#include "core/local_video_track.h"
#include "core/room.h"
#include "core/whiteboard/whiteboard_session_controller.h"
#include "kernel/kernel_runtime.h"
#include "rtc/audio_source.h"
#include "rtc/video_source.h"

#include <asio.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cohavora::media {
class LocalMeetingRecorder;
}

namespace cohavora::kernel_c_detail {

namespace wb = livekit::whiteboard;

inline constexpr std::size_t kMaxTextReaderWorkers = 8;

inline bool KernelIsNullOrEmpty(const char* value) noexcept {
    return value == nullptr || value[0] == '\0';
}

template <typename T>
inline bool KernelHasValidStructSize(const T* ptr) noexcept {
    return ptr != nullptr && ptr->struct_size == sizeof(T);
}

struct TlsCallbackState {
    std::mutex mutex;
    std::condition_variable cv;
    bool active = true;
    std::size_t in_flight = 0;
    cohavora_tls_verify_fn verify_fn = nullptr;
    void* user_data = nullptr;

    void ShutdownAndDrain() {
        std::unique_lock lock(mutex);
        active = false;
        cv.wait(lock, [this] { return in_flight == 0; });
        verify_fn = nullptr;
        user_data = nullptr;
    }
};

class AbiCallbackGate final {
public:
    class Ticket final {
    public:
        Ticket() = default;
        explicit Ticket(AbiCallbackGate* gate) : gate_(gate), previous_(current_) { current_ = this; }
        Ticket(Ticket&&) = delete;
        Ticket& operator=(Ticket&&) = delete;
        Ticket(const Ticket&) = delete;
        ~Ticket() {
            if (gate_) {
                current_ = previous_;
                gate_->Leave();
            }
        }
        explicit operator bool() const noexcept { return gate_ != nullptr; }

    private:
        friend class AbiCallbackGate;
        inline static thread_local Ticket* current_ = nullptr;
        Ticket* previous_ = nullptr;
        AbiCallbackGate* gate_ = nullptr;
    };

    Ticket TryEnter(std::uint64_t expected_epoch = 0, bool check_epoch = false) {
        std::lock_guard lock(mutex_);
        if (closed_) return {};
        if (check_epoch && wb_epoch_ != expected_epoch) return {};
        ++in_flight_;
        return Ticket(this);
    }

    Ticket TryEnterMediaPlan(std::uint64_t expected_epoch) {
        std::lock_guard lock(mutex_);
        if (closed_ || media_plan_epoch_ != expected_epoch) return {};
        ++in_flight_;
        return Ticket(this);
    }

    struct WhiteboardBinding {
        std::uint64_t controller;
        std::uint64_t observer;
    };

    struct WhiteboardPolicy {
        bool locked = false;
        bool writers_open = true;
    };

    WhiteboardBinding BeginWhiteboardEpoch(bool replace_controller) {
        std::lock_guard lock(mutex_);
        ++wb_epoch_;
        if (replace_controller) {
            wb_controller_epoch_ = wb_epoch_;
            wb_policy_ = {};
        }
        return {wb_controller_epoch_, wb_epoch_};
    }

    void CloseWhiteboardEpoch() {
        std::lock_guard lock(mutex_);
        wb_controller_epoch_ = ++wb_epoch_;
        wb_policy_ = {};
    }

    // The controller strand orders policy changes. Swapping callbacks on
    // the same document does not replay its policy, so a queued projection
    // still updates the snapshot even if its observer has been replaced.
    bool PublishWhiteboardPolicy(WhiteboardBinding binding, WhiteboardPolicy policy) {
        std::lock_guard lock(mutex_);
        if (closed_ || binding.controller != wb_controller_epoch_) return false;
        wb_policy_ = policy;
        return binding.observer == wb_epoch_;
    }

    WhiteboardPolicy GetWhiteboardPolicy() {
        std::lock_guard lock(mutex_);
        return wb_policy_;
    }

    std::uint64_t BeginMediaPlanEpoch() {
        std::lock_guard lock(mutex_);
        return ++media_plan_epoch_;
    }

    void CloseMediaPlanEpoch() {
        std::lock_guard lock(mutex_);
        ++media_plan_epoch_;
    }

    bool InCallbackOnThisThread() const {
        for (auto* ticket = Ticket::current_; ticket; ticket = ticket->previous_) {
            if (ticket->gate_ == this) return true;
        }
        return false;
    }

    void CloseAndDrain() {
        std::unique_lock lock(mutex_);
        closed_ = true;
        ++wb_epoch_;
        ++media_plan_epoch_;
        cv_.wait(lock, [this] { return in_flight_ == 0; });
    }

    void CloseWithoutDrain() {
        std::lock_guard lock(mutex_);
        closed_ = true;
        ++wb_epoch_;
        ++media_plan_epoch_;
    }

private:
    void Leave() {
        std::lock_guard lock(mutex_);
        if (in_flight_ > 0) {
            --in_flight_;
        }
        cv_.notify_all();
    }

    std::mutex mutex_;
    std::condition_variable cv_;
    bool closed_ = false;
    std::uint64_t wb_epoch_ = 0;
    std::uint64_t wb_controller_epoch_ = 0;
    WhiteboardPolicy wb_policy_;
    std::uint64_t media_plan_epoch_ = 0;
    std::size_t in_flight_ = 0;
};

struct RemoteMediaSource {
    livekit::ParticipantKey participant;
    livekit::ParticipantTicket ticket;
    std::weak_ptr<livekit::RemoteParticipant> owner;
    std::string track_sid;

    bool current() const {
        return livekit::IsParticipantTicketActive(ticket, participant);
    }
};

struct MediaTrackSubscription {
    std::weak_ptr<livekit::Track> track;
    std::shared_ptr<const RemoteMediaSource> source;
    std::string audio_source_key;
    livekit::Track::I420VideoFrameSubscription video_sub;
    livekit::Track::RawAudioFrameSubscription raw_audio_sub;
};

struct RegisteredRpcBinding {
    cohavora_rpc_handler_v2_fn handler_v2 = nullptr;
    void* user_data = nullptr;
};

struct RoomState;

struct RemoteDataTrackBinding {
    std::shared_ptr<livekit::RemoteDataTrack> track;
    std::weak_ptr<livekit::RemoteParticipant> publisher;
    livekit::ParticipantTicket ticket;
    std::string publisher_sid;

    bool active() const {
        const auto member = ticket.lock();
        return track && track->IsPublished() && member &&
            member->active.load(std::memory_order_acquire) &&
            member->key.sid == publisher_sid && member->key.identity == track->publisher_identity();
    }
};

struct RemoteDataTrackSubscription {
    RemoteDataTrackBinding source;
    uint64_t id;
};

struct RemoteDataTrackStreamState final {
    std::weak_ptr<RoomState> room_state;
    std::shared_ptr<AbiCallbackGate> stream_gate = std::make_shared<AbiCallbackGate>();
    std::shared_ptr<livekit::DataTrackStream> stream;
    // Replaced under RoomState::data_mutex only after Room confirms recovery
    // of this same stream and publisher SID. Queued callbacks retain their ID.
    std::shared_ptr<const RemoteDataTrackSubscription> subscription;
    cohavora_remote_data_track_frame_fn on_frame = nullptr;
    cohavora_remote_data_track_closed_fn on_closed = nullptr;
    cohavora_remote_data_track_frame_v2_fn on_frame_v2 = nullptr;
    cohavora_remote_data_track_closed_v2_fn on_closed_v2 = nullptr;
    void* user_data = nullptr;
    std::atomic<bool> closed{false};
    std::atomic<bool> closed_notified{false};

    void Close(bool drain_gate) {
        const bool first_close = !closed.exchange(true, std::memory_order_acq_rel);
        closed_notified.store(true, std::memory_order_release);
        if (first_close && stream) {
            stream->SetFrameCallback(nullptr);
            stream->SetEosCallback(nullptr);
            stream->Close();
        }
        if (drain_gate && !stream_gate->InCallbackOnThisThread()) {
            stream_gate->CloseAndDrain();
        } else {
            stream_gate->CloseWithoutDrain();
        }
    }
};

class RemoteMediaPlanController;

struct AsyncTeardownTracker final {
    std::mutex mutex;
    std::vector<std::thread> threads;
    std::vector<std::function<void()>> pending;

    std::thread (*start)(const std::function<void()>&) =
        [](const std::function<void()>& task) { return std::thread(task); };

    void Spawn(std::function<void()> fn) {
        std::lock_guard lock(mutex);
        // Allocate the slot before launching. Keep the owner intact until a
        // worker has actually been started, including on a transient failure.
        fn = [task = std::move(fn)] {
            try { task(); } catch (...) {}
        };
        threads.emplace_back();
        for (int attempt = 0; attempt < 2; ++attempt) {
            try {
                threads.back() = start(fn);
                return;
            } catch (const std::system_error&) {
            }
        }
        // Cannot drain the caller's own callback. Retain for shutdown.
        threads.pop_back();
        pending.push_back(std::move(fn));
    }

    void JoinAll() {
        for (;;) {
            std::vector<std::thread> batch;
            std::vector<std::function<void()>> retry;
            {
                std::lock_guard lock(mutex);
                batch.swap(threads);
                retry.swap(pending);
            }
            if (batch.empty() && retry.empty()) break;
            for (auto& task : retry) task();
            for (auto& t : batch) {
                if (t.joinable()) {
                    if (t.get_id() == std::this_thread::get_id()) {
                        t.detach();
                    } else {
                        t.join();
                    }
                }
            }
        }
    }
};

struct AudioJbBaseline {
    double total_delay = 0.0;
    uint64_t emitted_count = 0;
};

struct StatsDeltaBaseline {
    bool initialized = false;
    uint64_t generation = 0;
    int64_t native_timestamp_ms = 0;
    std::chrono::steady_clock::time_point observed_at{};
    std::chrono::steady_clock::time_point last_fresh_window_at{};
    uint64_t bytes_sent = 0;
    uint64_t bytes_received = 0;
    bool has_inbound_packets = false;
    uint64_t inbound_packets_received = 0;
    int64_t inbound_packets_lost = 0;
    bool has_audio_samples = false;
    uint64_t audio_concealed_samples = 0;
    uint64_t audio_total_samples = 0;
    std::unordered_map<std::string, AudioJbBaseline> audio_jb_streams;
    bool has_last_window = false;
    double last_uplink_kbps = -1.0;
    double last_downlink_kbps = -1.0;
    double last_window_loss_pct = -1.0;
    double last_window_audio_jb_ms = -1.0;
    double last_window_audio_concealment_pct = -1.0;

    void Reset() { *this = StatsDeltaBaseline{}; }
};

struct RoomState final : public std::enable_shared_from_this<RoomState> {
    explicit RoomState(std::shared_ptr<livekit::KernelRuntime> lease)
        : runtime_lease(std::move(lease)),
          io_ctx(std::make_shared<asio::io_context>()),
          work_guard(asio::make_work_guard(*io_ctx)),
          gate(std::make_shared<AbiCallbackGate>()),
          text_reader_pool(
              std::make_unique<livekit::detail::BoundedIdleWorkerPool>(kMaxTextReaderWorkers)) {}

    void StartIoThread() {
        io_thread = std::thread([ctx = io_ctx] { ctx->run(); });
    }

    std::shared_ptr<livekit::KernelRuntime> runtime_lease;
    std::shared_ptr<AsyncTeardownTracker> teardown_tracker;
    std::shared_ptr<asio::io_context> io_ctx;
    asio::executor_work_guard<asio::io_context::executor_type> work_guard;
    std::thread io_thread;

    std::shared_ptr<livekit::Room> native_room;
    std::shared_ptr<livekit::RoomListener> room_listener;
    std::shared_ptr<AbiCallbackGate> gate;

    std::mutex state_mutex;
    bool destroyed = false;
    bool connect_in_flight = false;
    bool caption_agent = false;
    bool disconnect_in_flight = false;
    std::vector<std::weak_ptr<livekit::LocalAudioTrack>> mute_on_reconnect_tracks;
    std::vector<std::weak_ptr<livekit::LocalVideoTrack>> mute_on_reconnect_video_tracks;
    std::unordered_map<std::string, std::string> republished_track_sids;

    cohavora_room_callbacks room_callbacks{};

    std::mutex wb_mutex;
    std::shared_ptr<wb::SessionController> wb_controller;
    std::shared_ptr<wb::RoomWhiteboardListener> wb_listener;
    std::optional<asio::any_io_executor> wb_strand;
    std::string wb_document_id;
    std::string wb_local_identity;

    std::mutex media_plan_mutex;
    std::shared_ptr<RemoteMediaPlanController> media_plan_controller;
    std::shared_ptr<livekit::RoomListener> media_plan_listener;
    std::optional<asio::any_io_executor> media_plan_strand;

    std::mutex media_mutex;
    cohavora_room_media_callbacks media_callbacks{};
    cohavora_room_media_callbacks_v2 media_callbacks_v2{};
    std::atomic<bool> remote_audio_pcm_enabled{true};
    cohavora_remote_voice_activity_fn on_remote_voice_activity = nullptr;
    cohavora_remote_voice_activity_v2_fn on_remote_voice_activity_v2 = nullptr;
    void* remote_voice_activity_user_data = nullptr;
    std::weak_ptr<cohavora::media::LocalMeetingRecorder> attached_recorder;
    std::unordered_map<const livekit::Track*, MediaTrackSubscription> media_subs;

    std::mutex data_mutex;
    cohavora_room_data_callbacks data_callbacks{};
    cohavora_data_received_v2_fn data_received_v2 = nullptr;
    cohavora_room_data_callbacks_v3 data_callbacks_v3{};
    std::vector<std::shared_ptr<livekit::TextStreamReader>> active_text_readers;
    std::unique_ptr<livekit::detail::BoundedIdleWorkerPool> text_reader_pool;
    std::unordered_map<std::string, RemoteDataTrackBinding> remote_data_tracks;
    std::vector<std::weak_ptr<RemoteDataTrackStreamState>> active_remote_data_streams;

    std::mutex e2ee_mutex;
    cohavora_room_e2ee_callbacks e2ee_callbacks{};

    std::mutex rpc_mutex;
    std::unordered_map<std::string, RegisteredRpcBinding> registered_rpcs;

    std::mutex stats_mutex;
    StatsDeltaBaseline stats_baseline;
};

} // namespace cohavora::kernel_c_detail

struct cohavora_kernel_runtime {
    std::shared_ptr<livekit::KernelRuntime> lease;
    std::shared_ptr<cohavora::kernel_c_detail::TlsCallbackState> tls_callback_state;
    std::shared_ptr<cohavora::kernel_c_detail::AsyncTeardownTracker> teardown_tracker;
};

struct cohavora_room {
    std::shared_ptr<cohavora::kernel_c_detail::RoomState> state;
};

struct cohavora_video_source {
    std::shared_ptr<livekit::KernelRuntime> runtime_lease;
    std::shared_ptr<livekit::VideoSource> source;
    std::atomic<bool> mute_on_reconnect{false};
};

namespace cohavora::kernel_c_detail {

inline std::shared_ptr<livekit::VideoSource> ExtractNativeVideoSource(
    cohavora_video_source* handle) noexcept {
    return handle ? handle->source : nullptr;
}

inline std::shared_ptr<livekit::VideoSource> ExtractNativeVideoSourceFromOpaqueHandle(
    std::intptr_t opaque_handle) noexcept {
    return ExtractNativeVideoSource(reinterpret_cast<cohavora_video_source*>(opaque_handle));
}

} // namespace cohavora::kernel_c_detail

struct cohavora_audio_source {
    std::shared_ptr<livekit::KernelRuntime> runtime_lease;
    std::shared_ptr<livekit::AudioSource> source;
    std::atomic<bool> mute_on_reconnect{false};
};

struct cohavora_local_data_track {
    std::shared_ptr<livekit::LocalDataTrack> track;
};

struct cohavora_remote_data_track_stream {
    std::shared_ptr<cohavora::kernel_c_detail::RemoteDataTrackStreamState> state;
};
