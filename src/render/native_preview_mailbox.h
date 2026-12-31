// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "core/video_capacity.h"
#include "render/video_render_frame.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QMetaObject>
#include <QtCore/QObject>
#include <QtCore/QThread>
#include <QtCore/QThreadPool>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <utility>

namespace livekit::render {

// The render owner chooses the destination. Capture/decoder threads only
// transfer a retained input. Neither conversion nor its retirement holds the
// mailbox lock. One worker invocation processes one input, then yields to peers.
class NativePreviewMailbox final {
public:
    enum class Target { Cpu, GpuPixels, Dx11 };
    using Producer = std::function<VideoRenderFrame::Ptr(Target)>;

    explicit NativePreviewMailbox(Target target = Target::Cpu)
        : state_(std::make_shared<State>()) {
        Workers().EnsureInitialized(); // Create the Qt pool on the owner, not on first capture.
        state_->target = target;
    }
    NativePreviewMailbox(const NativePreviewMailbox&) = delete;
    NativePreviewMailbox& operator=(const NativePreviewMailbox&) = delete;
    ~NativePreviewMailbox() { Retire(); }

    void SetReadyCallback(std::function<void()> ready) {
        std::lock_guard lock(state_->mutex);
        if (state_->active) state_->ready.swap(ready);
    }

    void SetTarget(Target target) {
        VideoRenderFrame::Ptr retired;
        Producer pending, replaced;
        std::lock_guard lock(state_->mutex);
        if (state_->target == target) return;
        state_->target = target;
        ++state_->epoch;
        // Release the old inputs outside the lock. A blocked old conversion
        // must not reserve both slots needed by the new target's first frame.
        pending.swap(state_->pending);
        replaced.swap(state_->retired);
        if (state_->prepared) retired = std::move(state_->latest);
    }

    // The camera manager serializes publication of the committed device's
    // first frame before reporting success. Keep that input (ready, running or
    // pending), never an older one, even if the newest input was declined.
    void CommitLatestCapture() {
        VideoRenderFrame::Ptr retired;
        Producer pending, replaced;
        std::lock_guard lock(state_->mutex);
        state_->minimum_input = state_->offered;
        if (state_->ready_input < state_->minimum_input) retired = std::move(state_->latest);
        if (state_->pending_input < state_->minimum_input) pending.swap(state_->pending);
        replaced.swap(state_->retired);
    }

    // Direct software frames are already immutable and backend-independent.
    void StoreReady(VideoRenderFrame::Ptr frame) {
        std::function<void()> ready;
        {
            std::lock_guard lock(state_->mutex);
            if (!state_->active) return;
            ++state_->offered;
            if (!frame) return;
            state_->ready_input = state_->offered;
            ++state_->epoch;
            state_->prepared = false;
            if (!state_->latest) ready = state_->ready;
            state_->latest.swap(frame);
        }
        Notify(ready);
    }

    bool Submit(Producer producer, uint64_t token = 0) {
        if (!producer) return false;
        const auto state = state_;
        {
            std::lock_guard lock(state->mutex);
            if (!state->active || (token && token <= state->last_token)) return false;
            ++state->offered;
            // Keep replacement release off the caller. With both bounded
            // slots occupied, decline this input before taking ownership.
            if (state->pending && state->retired) return false;
            if (!state->scheduled && !Workers().TryAdmit()) return false;
            if (state->pending) state->retired.swap(state->pending);
            state->pending.swap(producer);
            state->pending_input = state->offered;
            state->pending_epoch = state->epoch;
            state->pending_token = token;
            if (token) state->last_token = token;
            if (state->scheduled) return true;
            state->scheduled = true;
        }
        Schedule(state);
        return true;
    }

    VideoRenderFrame::Ptr Take(uint64_t* token = nullptr) {
        std::lock_guard lock(state_->mutex);
        if (token) *token = state_->latest_token;
        return std::move(state_->latest);
    }

    void Retire() {
        VideoRenderFrame::Ptr frame;
        std::function<void()> ready;
        std::lock_guard lock(state_->mutex);
        state_->active = false;
        frame = std::move(state_->latest);
        ready.swap(state_->ready);
        // A scheduled task owns pending inputs even if the UI owner is gone.
    }

private:
    struct State {
        std::mutex mutex;
        bool active = true;
        bool scheduled = false;
        bool prepared = false;
        Target target = Target::Cpu;
        uint64_t epoch = 1;
        uint64_t offered = 0;
        uint64_t minimum_input = 0;
        uint64_t ready_input = 0;
        uint64_t pending_input = 0;
        uint64_t pending_epoch = 0;
        uint64_t pending_token = 0;
        uint64_t latest_token = 0;
        uint64_t last_token = 0;
        Producer pending;
        Producer retired;
        VideoRenderFrame::Ptr latest;
        std::function<void()> ready;
    };

    // Keep driver waits off Qt's global pool. Bound queued owners as well as
    // executing tasks, allowing a full selection and its retiring predecessor.
    // The QThreadPool is drained and destroyed during QCoreApplication teardown
    // (aboutToQuit / qAddPostRoutine) so it never outlives Qt into C++ atexit.
    class WorkerPool final {
    public:
        WorkerPool() = default;
        ~WorkerPool() { Shutdown(); }

        WorkerPool(const WorkerPool&) = delete;
        WorkerPool& operator=(const WorkerPool&) = delete;

        void EnsureInitialized() {
            std::lock_guard lock(mutex_);
            EnsurePoolLocked();
        }

        bool IsShuttingDown() const noexcept {
            return shutting_down_.load(std::memory_order_acquire);
        }

        bool TryAdmit() {
            {
                std::lock_guard lock(mutex_);
                if (!EnsurePoolLocked()) {
                    return false;
                }
            }
            if (admitted_.fetch_add(1, std::memory_order_relaxed) <
                2 * (kMaximumRemoteVideoTracks + 1)) {
                if (!IsShuttingDown()) {
                    return true;
                }
            }
            admitted_.fetch_sub(1, std::memory_order_relaxed);
            return false;
        }

        void ReleaseAdmission() noexcept {
            admitted_.fetch_sub(1, std::memory_order_relaxed);
        }

        template <typename F>
        bool StartTask(F &&task) {
            std::lock_guard lock(mutex_);
            if (shutting_down_.load(std::memory_order_relaxed) || !pool_) {
                return false;
            }
            pool_->start(std::forward<F>(task));
            return true;
        }

        void Shutdown() {
            std::unique_ptr<QThreadPool> retiring;
            QMetaObject::Connection conn;
            {
                std::lock_guard lock(mutex_);
                shutting_down_.store(true, std::memory_order_release);
                conn = std::exchange(quit_conn_, {});
                retiring = std::move(pool_);
            }
            if (conn) {
                QObject::disconnect(conn);
            }
            if (retiring) {
                retiring->waitForDone();
                retiring.reset();
            }
        }

    private:
        static void PostRoutine() {
            Workers().Shutdown();
        }

        bool EnsurePoolLocked() {
            auto *app = QCoreApplication::instance();
            if (app) {
                if (app != bound_app_) {
                    // First QCoreApplication (or a fresh QCoreApplication in a multi-test binary).
                    if (quit_conn_) {
                        QObject::disconnect(quit_conn_);
                        quit_conn_ = {};
                    }
                    bound_app_ = app;
                    shutting_down_.store(false, std::memory_order_release);
                    if (!pool_) {
                        pool_ = std::make_unique<QThreadPool>();
                        pool_->setMaxThreadCount(2);
                    }
                    if (pool_->thread() != app->thread() &&
                        pool_->thread() == QThread::currentThread()) {
                        pool_->moveToThread(app->thread());
                    }
                    quit_conn_ = QObject::connect(
                        app, &QCoreApplication::aboutToQuit,
                        app, [] { Workers().Shutdown(); },
                        Qt::DirectConnection);
                    QObject::connect(
                        app, &QObject::destroyed,
                        app, [app] {
                            std::lock_guard lock(Workers().mutex_);
                            if (Workers().bound_app_ == app) {
                                Workers().bound_app_ = nullptr;
                            }
                        },
                        Qt::DirectConnection);
                    qAddPostRoutine(&WorkerPool::PostRoutine);
                } else if (shutting_down_.load(std::memory_order_relaxed)) {
                    return false;
                }
                return pool_ != nullptr;
            }

            // No live QCoreApplication: if we previously bound to one, we are past
            // ~QCoreApplication() in late C++ teardown and must refuse recreation.
            if (bound_app_ != nullptr || shutting_down_.load(std::memory_order_relaxed)) {
                return false;
            }
            if (!pool_) {
                pool_ = std::make_unique<QThreadPool>();
                pool_->setMaxThreadCount(2);
            }
            return true;
        }

        std::mutex mutex_;
        std::atomic<bool> shutting_down_{false};
        std::atomic<unsigned> admitted_{0};
        const QCoreApplication *bound_app_ = nullptr;
        QMetaObject::Connection quit_conn_;
        std::unique_ptr<QThreadPool> pool_;
    };

    static WorkerPool& Workers() {
        static WorkerPool workers;
        return workers;
    }
    static void Notify(const std::function<void()>& ready) noexcept {
        try { if (ready) ready(); } catch (...) {}
    }
    static void Schedule(const std::shared_ptr<State>& state) {
        const bool started = Workers().StartTask([state] {
            Producer producer, retired;
            Target target;
            uint64_t epoch, token, input;
            bool prepare;
            const bool shuttingDownAtStart = Workers().IsShuttingDown();
            {
                std::lock_guard lock(state->mutex);
                producer.swap(state->pending);
                retired.swap(state->retired);
                target = state->target;
                epoch = state->pending_epoch;
                token = state->pending_token;
                input = state->pending_input;
                prepare = !shuttingDownAtStart && producer && state->active &&
                    state->epoch == epoch && input >= state->minimum_input;
            }
            retired = {};
            VideoRenderFrame::Ptr frame;
            if (prepare) {
                try { frame = producer(target); } catch (...) { /* Drop a failed preview. */ }
            }
            producer = {};
            std::function<void()> ready;
            Producer droppedPending, droppedRetired;
            bool again;
            {
                std::lock_guard lock(state->mutex);
                const bool shuttingDownNow = Workers().IsShuttingDown();
                if (!shuttingDownNow && frame && state->active &&
                    epoch == state->epoch && input >= state->minimum_input) {
                    if (!state->latest) ready = state->ready;
                    state->latest.swap(frame);
                    state->ready_input = input;
                    state->latest_token = token;
                    state->prepared = true;
                }
                if (shuttingDownNow) {
                    droppedPending.swap(state->pending);
                    droppedRetired.swap(state->retired);
                    again = false;
                } else {
                    again = bool(state->pending);
                }
                state->scheduled = again;
            }
            droppedPending = {};
            droppedRetired = {};
            if (again) Schedule(state);
            else Workers().ReleaseAdmission();
            Notify(ready);
        });
        if (!started) {
            Producer droppedPending, droppedRetired;
            {
                std::lock_guard lock(state->mutex);
                state->scheduled = false;
                droppedPending.swap(state->pending);
                droppedRetired.swap(state->retired);
            }
            droppedPending = {};
            droppedRetired = {};
            Workers().ReleaseAdmission();
        }
    }

    const std::shared_ptr<State> state_;
};

} // namespace livekit::render
