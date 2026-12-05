// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace livekit::detail {

// Bounded on-demand worker pool that retires idle OS threads cleanly instead of
// spawning a process-wide permanent thread pool like asio::system_executor().
class BoundedIdleWorkerPool final {
public:
    explicit BoundedIdleWorkerPool(
        std::size_t max_workers,
        std::chrono::milliseconds idle_timeout = std::chrono::milliseconds(2000))
        : max_workers_(max_workers > 0 ? max_workers : 1),
          idle_timeout_(idle_timeout) {}

    ~BoundedIdleWorkerPool() {
        std::vector<std::thread> threads_to_join;
        {
            std::lock_guard lock(mutex_);
            stopping_ = true;
            alive_->store(false, std::memory_order_release);
            threads_to_join.reserve(workers_.size() + finished_threads_.size());
            for (auto& slot : workers_) {
                if (slot.thread.joinable()) {
                    threads_to_join.push_back(std::move(slot.thread));
                }
            }
            workers_.clear();
            for (auto& finished : finished_threads_) {
                if (finished.joinable()) {
                    threads_to_join.push_back(std::move(finished));
                }
            }
            finished_threads_.clear();
        }
        cv_.notify_all();
        for (auto& thread : threads_to_join) {
            if (!thread.joinable()) continue;
            if (thread.get_id() == std::this_thread::get_id()) {
                thread.detach();
            } else {
                thread.join();
            }
        }
    }

    BoundedIdleWorkerPool(const BoundedIdleWorkerPool&) = delete;
    BoundedIdleWorkerPool& operator=(const BoundedIdleWorkerPool&) = delete;

    template <typename Fn>
    void Post(Fn&& fn) {
        if constexpr (std::is_constructible_v<bool, const std::decay_t<Fn>&>) {
            if (!fn) return;
        }
        Enqueue(std::make_unique<TaskModel<std::decay_t<Fn>>>(std::forward<Fn>(fn)));
    }

private:
    struct TaskBase {
        virtual ~TaskBase() = default;
        virtual void Run() = 0;
    };

    template <typename Fn>
    struct TaskModel final : TaskBase {
        explicit TaskModel(Fn&& fn) : fn(std::move(fn)) {}
        explicit TaskModel(const Fn& fn) : fn(fn) {}
        void Run() override { fn(); }
        Fn fn;
    };

    struct WorkerSlot {
        std::uint64_t id = 0;
        std::thread thread;
    };

    void Enqueue(std::unique_ptr<TaskBase> task) {
        if (!task) return;
        std::vector<std::thread> retired_to_join;
        {
            std::lock_guard lock(mutex_);
            retired_to_join.swap(finished_threads_);
            if (!stopping_) {
                tasks_.push_back(std::move(task));
                if (tasks_.size() > idle_workers_ && workers_.size() < max_workers_) {
                    const std::uint64_t id = ++next_worker_id_;
                    auto alive = alive_;
                    WorkerSlot slot;
                    slot.id = id;
                    slot.thread = std::thread([this, id, alive = std::move(alive)]() mutable {
                        WorkerLoop(id, std::move(alive));
                    });
                    workers_.push_back(std::move(slot));
                }
            }
        }
        cv_.notify_one();
        for (auto& thread : retired_to_join) {
            if (!thread.joinable()) continue;
            if (thread.get_id() == std::this_thread::get_id()) {
                thread.detach();
            } else {
                thread.join();
            }
        }
    }

    void RetireWorkerLocked(std::uint64_t id) {
        for (auto it = workers_.begin(); it != workers_.end(); ++it) {
            if (it->id == id) {
                if (it->thread.joinable()) {
                    finished_threads_.push_back(std::move(it->thread));
                }
                workers_.erase(it);
                return;
            }
        }
    }

    void WorkerLoop(std::uint64_t id, std::shared_ptr<std::atomic<bool>> alive) {
        for (;;) {
            std::unique_ptr<TaskBase> task;
            {
                std::unique_lock lock(mutex_);
                ++idle_workers_;
                const bool woken = cv_.wait_for(
                    lock, idle_timeout_,
                    [this] { return stopping_ || !tasks_.empty(); });
                --idle_workers_;
                if (!woken && tasks_.empty()) {
                    if (!stopping_) {
                        RetireWorkerLocked(id);
                    }
                    return;
                }
                if (stopping_ && tasks_.empty()) {
                    return;
                }
                if (tasks_.empty()) continue;
                task = std::move(tasks_.front());
                tasks_.pop_front();
            }
            if (task) {
                try {
                    task->Run();
                } catch (...) {
                }
                task.reset();
            }
            if (!alive->load(std::memory_order_acquire)) {
                return;
            }
        }
    }

    const std::size_t max_workers_;
    const std::chrono::milliseconds idle_timeout_;
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::unique_ptr<TaskBase>> tasks_;
    std::vector<WorkerSlot> workers_;
    std::vector<std::thread> finished_threads_;
    std::size_t idle_workers_ = 0;
    std::uint64_t next_worker_id_ = 0;
    bool stopping_ = false;
};

} // namespace livekit::detail
