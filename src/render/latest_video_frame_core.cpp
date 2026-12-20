// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "latest_video_frame_core.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

namespace livekit::render {
namespace {

uint64_t AllocateIdentity() noexcept {
    // Process-wide identities make tokens from another core invalid without
    // relying on the address (which can be reused) of either core instance.
    static std::atomic<uint64_t> next{1};
    auto value = next.load(std::memory_order_relaxed);
    while (value != std::numeric_limits<uint64_t>::max()) {
        if (next.compare_exchange_weak(value, value + 1, std::memory_order_relaxed)) return value;
    }
    return 0; // Saturate permanently; never recycle an old token after wrap.
}

LatestVideoFrameCore::Clock::duration Period(uint32_t fps) {
    if (!fps) return LatestVideoFrameCore::Clock::duration::zero();
    return std::chrono::duration_cast<LatestVideoFrameCore::Clock::duration>(
        std::chrono::nanoseconds((1000000000LL + fps - 1) / fps));
}

void SortedInsertUnique(std::vector<uint64_t>& ids, uint64_t id) {
    const auto it = std::lower_bound(ids.begin(), ids.end(), id);
    if (it == ids.end() || *it != id) ids.insert(it, id);
}

void SortedErase(std::vector<uint64_t>& ids, uint64_t id) {
    const auto it = std::lower_bound(ids.begin(), ids.end(), id);
    if (it != ids.end() && *it == id) ids.erase(it);
}

} // namespace

struct LatestVideoFrameCore::State : std::enable_shared_from_this<State> {
    enum class Phase { Idle, Requested, InFlight, Ready };
    struct InputHolder {
        FrameInput::Ptr input;
        std::weak_ptr<State> state;
        size_t bytes;

        InputHolder(const FrameInput::Ptr& value, std::weak_ptr<State> owner, size_t size)
            : input(value), state(std::move(owner)), bytes(size) {}
        ~InputHolder() {
            // Destructors may block or reenter the core. Capacity is returned
            // only after its actual input reference has been released.
            input.reset();
            if (auto owner = state.lock()) {
                {
                    std::lock_guard lock(owner->mutex);
                    --owner->stats.retained_inputs;
                    owner->stats.retained_bytes -= bytes;
                }
                owner->drained.notify_all();
            }
        }
    };
    struct Consumer {
        bool retired = false;
        uint64_t binding = 0;
        uint64_t epoch = 1;
        uint32_t fps = 0;
        Phase phase = Phase::Idle;
        uint64_t last_taken_sequence = 0;
        Clock::time_point next_due{};
        std::optional<Clock::time_point> last_published;
        ReadyFrame ready;
        std::function<void()> on_ready;
    };
    struct Binding {
        std::set<uint64_t> consumers;
        uint64_t latest_sequence = 0;
        std::shared_ptr<InputHolder> pending;
        uint64_t pending_sequence = 0;
        ReadyFrame cache;
        std::optional<Clock::time_point> last_started;
        uint32_t aggregate_fps = 0;
        bool aggregate_fps_dirty = true;
        bool in_cache_set = false;
        bool in_pending_set = false;
        Clock::time_point earliest_cache_due{};
        Clock::time_point earliest_pending_due{};
    };

    explicit State(Config value) : config(value) {
        stats.pipeline_id = AllocateIdentity();
        const size_t initial_cap = std::min<size_t>(config.max_bindings, 256);
        cache_ready_bindings.reserve(initial_cap);
        pending_ready_bindings.reserve(initial_cap);
    }
    static void InvokeWake(const std::function<void()>& callback) noexcept {
        if (!callback) return;
        try {
            callback();
        } catch (...) {
            // A wake hook is notification only, never ownership or completion.
        }
    }
    void Wake() noexcept {
        std::function<void()> callback;
        {
            std::lock_guard lock(mutex);
            callback = wake;
        }
        InvokeWake(callback);
    }
    void SetConsumerPhase(Consumer& consumer, Phase next_phase) noexcept {
        if (consumer.phase == next_phase) return;
        if (consumer.phase == Phase::Requested) --stats.requested_consumers;
        else if (consumer.phase == Phase::Ready) --stats.ready_consumers;
        consumer.phase = next_phase;
        if (next_phase == Phase::Requested) ++stats.requested_consumers;
        else if (next_phase == Phase::Ready) ++stats.ready_consumers;
    }
    void SyncBindingSchedule(uint64_t binding_id, Binding& binding) {
        if (binding.aggregate_fps_dirty) {
            uint32_t fps = 0;
            for (const auto cid : binding.consumers) {
                const auto& c = consumers.at(cid);
                if (c.retired) continue;
                if (!c.fps) {
                    fps = 0;
                    break;
                }
                fps = std::max(fps, c.fps);
            }
            binding.aggregate_fps = fps;
            binding.aggregate_fps_dirty = false;
        }

        bool want_cache = false;
        Clock::time_point min_cache_due = Clock::time_point::max();
        if (binding.cache.frame && binding.cache.sequence == binding.latest_sequence) {
            for (const auto cid : binding.consumers) {
                const auto& c = consumers.at(cid);
                if (!c.retired && c.phase == Phase::Requested &&
                    c.last_taken_sequence < binding.cache.sequence) {
                    if (!want_cache || c.next_due < min_cache_due) {
                        min_cache_due = c.next_due;
                        want_cache = true;
                    }
                }
            }
        }
        if (want_cache) {
            binding.earliest_cache_due = min_cache_due;
            if (!binding.in_cache_set) {
                SortedInsertUnique(cache_ready_bindings, binding_id);
                binding.in_cache_set = true;
            }
        } else if (binding.in_cache_set) {
            SortedErase(cache_ready_bindings, binding_id);
            binding.in_cache_set = false;
        }

        bool want_pending = false;
        Clock::time_point min_pending_due = Clock::time_point::max();
        if (binding.pending) {
            for (const auto cid : binding.consumers) {
                const auto& c = consumers.at(cid);
                if (!c.retired && c.phase == Phase::Requested &&
                    c.last_taken_sequence < binding.pending_sequence) {
                    if (!want_pending || c.next_due < min_pending_due) {
                        min_pending_due = c.next_due;
                        want_pending = true;
                    }
                }
            }
        }
        if (want_pending) {
            const auto rate_floor = (binding.last_started && binding.aggregate_fps)
                ? (*binding.last_started + Period(binding.aggregate_fps))
                : Clock::time_point::min();
            binding.earliest_pending_due = std::max(min_pending_due, rate_floor);
            if (!binding.in_pending_set) {
                SortedInsertUnique(pending_ready_bindings, binding_id);
                binding.in_pending_set = true;
            }
        } else if (binding.in_pending_set) {
            SortedErase(pending_ready_bindings, binding_id);
            binding.in_pending_set = false;
        }
    }
    void Publish(Consumer& consumer, const ReadyFrame& frame, Clock::time_point now,
                 std::vector<std::function<void()>>* ready_callbacks = nullptr) {
        consumer.ready = frame; // Requested/InFlight never contains an owned frame.
        SetConsumerPhase(consumer, Phase::Ready);
        consumer.last_published = now;
        consumer.next_due = now + Period(consumer.fps);
        if (ready_callbacks && consumer.on_ready) {
            ready_callbacks->push_back(consumer.on_ready);
        }
    }
    bool Finish(Job& job, OwnedI420Frame::Ptr frame, Clock::time_point now, bool cancelled);

    const Config config;
    mutable std::mutex mutex;
    std::condition_variable drained;
    std::map<uint64_t, Binding> bindings;
    std::map<uint64_t, Consumer> consumers;
    std::vector<uint64_t> cache_ready_bindings;
    std::vector<uint64_t> pending_ready_bindings;
    std::vector<uint64_t> retired_consumer_ids;
    uint64_t active_job = 0;
    uint64_t last_scheduled_binding = 0;
    bool retirement_started = false;
    bool retirement_finished = false;
    Statistics stats;
    std::function<void()> wake;
};

struct LatestVideoFrameCore::Job {
    struct Recipient { uint64_t consumer; uint64_t epoch; };
    std::shared_ptr<State> state;
    std::shared_ptr<State::InputHolder> input;
    uint64_t id = 0;
    uint64_t binding = 0;
    uint64_t sequence = 0;
    std::vector<Recipient> recipients;
    bool materialize_called = false;
    bool materialize_skipped = false;
};

bool LatestVideoFrameCore::State::Finish(
        Job& job, OwnedI420Frame::Ptr frame, Clock::time_point now, bool cancelled) {
    auto retired_input = std::move(job.input);
    OwnedI420Frame::Ptr retired_cache;
    std::vector<std::function<void()>> ready_callbacks;
    bool accepted = false;
    {
        std::lock_guard lock(mutex);
        const auto binding = bindings.find(job.binding);
        const bool valid = !stats.closing && binding != bindings.end() &&
            !binding->second.consumers.empty();
        if (valid && frame && !cancelled) {
            retired_cache = std::move(binding->second.cache.frame);
            binding->second.cache = {job.sequence, std::move(frame)};
            accepted = true;
            ++stats.materializations_completed;
        } else if (cancelled) {
            ++stats.jobs_cancelled;
        } else if (!frame) {
            ++stats.materializations_failed;
        }
        for (const auto& recipient : job.recipients) {
            const auto found = consumers.find(recipient.consumer);
            if (found == consumers.end()) continue;
            auto& consumer = found->second;
            if (consumer.epoch != recipient.epoch || consumer.phase != Phase::InFlight) continue;
            if (accepted) Publish(consumer, binding->second.cache, now, &ready_callbacks);
            else SetConsumerPhase(consumer, Phase::Requested);
        }
        // A refreshed request is a different job. If the old reservation was
        // invalidated before conversion began, preserve the latest input for
        // that new request instead of losing a static screen's final update.
        if (valid && job.materialize_skipped && !binding->second.pending &&
            job.sequence == binding->second.latest_sequence) {
            const bool requested = std::any_of(
                binding->second.consumers.begin(), binding->second.consumers.end(), [&](uint64_t id) {
                    const auto& consumer = consumers.at(id);
                    return !consumer.retired && consumer.phase == Phase::Requested &&
                        consumer.last_taken_sequence < job.sequence;
                });
            if (requested) {
                binding->second.pending = std::move(retired_input);
                binding->second.pending_sequence = job.sequence;
                ++stats.pending_inputs;
            }
        }
        if (binding != bindings.end()) {
            SyncBindingSchedule(job.binding, binding->second);
        }
    }
    retired_cache.reset();
    frame.reset();
    retired_input.reset();
    std::function<void()> wake_cb;
    {
        std::lock_guard lock(mutex);
        // Keep the single global work slot occupied through native retirement.
        if (active_job == job.id) {
            active_job = 0;
            stats.in_flight_inputs = 0;
        }
        if (!retired_consumer_ids.empty() || !cache_ready_bindings.empty() ||
            (!active_job && !pending_ready_bindings.empty())) {
            wake_cb = wake;
        }
    }
    drained.notify_all();
    InvokeWake(wake_cb);
    for (const auto& cb : ready_callbacks) {
        try {
            if (cb) cb();
        } catch (...) {
        }
    }
    return accepted;
}

LatestVideoFrameCore::WorkLease::WorkLease() = default;
LatestVideoFrameCore::WorkLease::WorkLease(std::unique_ptr<Job> job)
    : job_(std::move(job)) {}
LatestVideoFrameCore::WorkLease::~WorkLease() { Cancel(); }
LatestVideoFrameCore::WorkLease::WorkLease(WorkLease&& other) noexcept
    : job_(std::move(other.job_)) {}
LatestVideoFrameCore::WorkLease& LatestVideoFrameCore::WorkLease::operator=(WorkLease&& other) noexcept {
    if (this != &other) {
        Cancel();
        job_ = std::move(other.job_);
    }
    return *this;
}
LatestVideoFrameCore::WorkLease::operator bool() const noexcept { return bool(job_); }
OwnedI420Frame::Ptr LatestVideoFrameCore::WorkLease::Materialize() noexcept {
    if (!job_ || job_->materialize_called) return {};
    job_->materialize_called = true;
    try {
        {
            std::lock_guard lock(job_->state->mutex);
            const auto& state = *job_->state;
            const bool valid_binding = !state.stats.closing && state.bindings.contains(job_->binding);
            const bool valid_request = valid_binding && std::any_of(
                job_->recipients.begin(), job_->recipients.end(), [&](const auto& recipient) {
                    const auto consumer = state.consumers.find(recipient.consumer);
                    return consumer != state.consumers.end() &&
                        consumer->second.epoch == recipient.epoch &&
                        consumer->second.phase == State::Phase::InFlight;
                });
            if (!valid_request) {
                job_->materialize_skipped = true;
                return {};
            }
        }
        const auto begin = Clock::now();
        OwnedI420Frame::Ptr frame;
        try { frame = job_->input->input->Materialize(); } catch (...) {}
        const auto elapsed = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
            Clock::now() - begin).count());
        {
            std::lock_guard lock(job_->state->mutex);
            auto& stats = job_->state->stats;
            ++stats.worker_calls;
            if (!frame) ++stats.worker_failures;
            stats.worker_wall_ns += elapsed;
            size_t bucket = 0;
            while (bucket + 1 < stats.worker_wall_histogram.size() &&
                   elapsed > (uint64_t{1000} << bucket)) ++bucket;
            ++stats.worker_wall_histogram[bucket];
        }
        return frame;
    } catch (...) {
        return {};
    }
}
bool LatestVideoFrameCore::WorkLease::Complete(OwnedI420Frame::Ptr frame, Clock::time_point now) {
    auto job = std::move(job_);
    return job && job->state->Finish(*job, std::move(frame), now, false);
}
void LatestVideoFrameCore::WorkLease::Cancel() noexcept {
    auto job = std::move(job_);
    if (job) job->state->Finish(*job, {}, Clock::time_point{}, true);
}
uint64_t LatestVideoFrameCore::WorkLease::sequence() const noexcept {
    return job_ ? job_->sequence : 0;
}

LatestVideoFrameCore::LatestVideoFrameCore() : LatestVideoFrameCore(Config{}) {}
LatestVideoFrameCore::LatestVideoFrameCore(Config config) : state_(std::make_shared<State>(config)) {}
LatestVideoFrameCore::~LatestVideoFrameCore() { BeginClose(); }

std::optional<LatestVideoFrameCore::BindingToken> LatestVideoFrameCore::AddBinding() {
    std::optional<BindingToken> result;
    {
        std::lock_guard lock(state_->mutex);
        if (state_->stats.closing) return {};
        if (state_->bindings.size() >= state_->config.max_bindings) {
            ++state_->stats.capacity_rejections;
            return {};
        }
        const auto id = AllocateIdentity();
        if (!id) { state_->stats.closing = true; return {}; }
        state_->bindings.emplace(id, State::Binding{});
        result = BindingToken{id};
    }
    return result;
}

bool LatestVideoFrameCore::RemoveBinding(BindingToken token) {
    std::optional<State::Binding> retired;
    std::map<uint64_t, State::Consumer> retired_consumers;
    std::function<void()> wake_cb;
    {
        std::lock_guard lock(state_->mutex);
        const auto found = state_->bindings.find(token.id);
        if (found == state_->bindings.end()) return false;
        if (found->second.in_cache_set) SortedErase(state_->cache_ready_bindings, token.id);
        if (found->second.in_pending_set) SortedErase(state_->pending_ready_bindings, token.id);
        if (found->second.pending) --state_->stats.pending_inputs;
        retired.emplace(std::move(found->second));
        state_->bindings.erase(found);
        for (const auto id : retired->consumers) {
            auto node = state_->consumers.extract(id);
            if (!node.empty()) {
                state_->SetConsumerPhase(node.mapped(), State::Phase::Idle);
                retired_consumers.insert(std::move(node));
            }
        }
        wake_cb = state_->wake;
    }
    retired_consumers.clear();
    retired.reset();
    State::InvokeWake(wake_cb);
    return true;
}

std::optional<LatestVideoFrameCore::ConsumerToken> LatestVideoFrameCore::AddConsumer(
        BindingToken binding, uint32_t max_fps, Clock::time_point now) {
    std::optional<ConsumerToken> result;
    std::function<void()> wake_cb;
    {
        std::lock_guard lock(state_->mutex);
        const auto found = state_->bindings.find(binding.id);
        if (state_->stats.closing || found == state_->bindings.end()) return {};
        if (state_->consumers.size() >= state_->config.max_consumers) {
            ++state_->stats.capacity_rejections;
            return {};
        }
        const auto id = AllocateIdentity();
        if (!id) { state_->stats.closing = true; return {}; }
        State::Consumer consumer;
        consumer.binding = binding.id;
        consumer.fps = max_fps;
        consumer.next_due = now;
        found->second.consumers.insert(id);
        decltype(state_->consumers)::iterator inserted;
        try {
            inserted = state_->consumers.emplace(id, std::move(consumer)).first;
        } catch (...) {
            found->second.consumers.erase(id);
            throw;
        }
        state_->SetConsumerPhase(inserted->second, State::Phase::Requested);
        found->second.aggregate_fps_dirty = true;
        state_->SyncBindingSchedule(binding.id, found->second);
        if (found->second.in_cache_set || (found->second.in_pending_set && !state_->active_job)) {
            wake_cb = state_->wake;
        }
        result = ConsumerToken{id};
    }
    State::InvokeWake(wake_cb);
    return result;
}

bool LatestVideoFrameCore::RemoveConsumer(ConsumerToken token) {
    std::optional<State::Consumer> retired;
    std::shared_ptr<State::InputHolder> retired_input;
    OwnedI420Frame::Ptr retired_cache;
    std::function<void()> wake_cb;
    {
        std::lock_guard lock(state_->mutex);
        const auto found = state_->consumers.find(token.id);
        if (found == state_->consumers.end()) return false;
        const uint64_t binding_id = found->second.binding;
        auto& binding = state_->bindings.at(binding_id);
        binding.consumers.erase(token.id);
        state_->SetConsumerPhase(found->second, State::Phase::Idle);
        retired.emplace(std::move(found->second));
        state_->consumers.erase(found);
        if (binding.consumers.empty()) {
            if (binding.pending) --state_->stats.pending_inputs;
            retired_input = std::move(binding.pending);
            retired_cache = std::move(binding.cache.frame);
            binding.cache.sequence = 0;
        }
        binding.aggregate_fps_dirty = true;
        state_->SyncBindingSchedule(binding_id, binding);
        wake_cb = state_->wake;
    }
    retired.reset();
    retired_cache.reset();
    retired_input.reset();
    State::InvokeWake(wake_cb);
    return true;
}

bool LatestVideoFrameCore::UpdateConsumerFps(ConsumerToken token, uint32_t max_fps) {
    std::function<void()> wake_cb;
    {
        std::lock_guard lock(state_->mutex);
        const auto found = state_->consumers.find(token.id);
        if (state_->stats.closing || found == state_->consumers.end() || found->second.retired) return false;
        auto& consumer = found->second;
        if (consumer.fps == max_fps) return true;
        consumer.fps = max_fps;
        ++consumer.epoch;
        if (consumer.phase == State::Phase::InFlight) state_->SetConsumerPhase(consumer, State::Phase::Requested);
        consumer.next_due = consumer.last_published
            ? *consumer.last_published + Period(max_fps) : Clock::time_point{};
        auto& binding = state_->bindings.at(consumer.binding);
        binding.aggregate_fps_dirty = true;
        state_->SyncBindingSchedule(consumer.binding, binding);
        if (binding.in_cache_set || (binding.in_pending_set && !state_->active_job)) {
            wake_cb = state_->wake;
        }
    }
    State::InvokeWake(wake_cb);
    return true;
}

bool LatestVideoFrameCore::RetireConsumer(ConsumerToken token) {
    OwnedI420Frame::Ptr owned;
    std::function<void()> retired_cb;
    std::function<void()> wake_cb;
    {
        std::lock_guard lock(state_->mutex);
        const auto found = state_->consumers.find(token.id);
        if (found == state_->consumers.end()) return false;
        auto& consumer = found->second;
        const bool newly_retired = !consumer.retired;
        consumer.retired = true;
        ++consumer.epoch;
        state_->SetConsumerPhase(consumer, State::Phase::Idle);
        owned = std::move(consumer.ready.frame);
        retired_cb = std::move(consumer.on_ready);
        if (newly_retired) state_->retired_consumer_ids.push_back(token.id);
        auto& binding = state_->bindings.at(consumer.binding);
        binding.aggregate_fps_dirty = true;
        state_->SyncBindingSchedule(consumer.binding, binding);
        wake_cb = state_->wake;
    }
    retired_cb = {};
    owned.reset();
    State::InvokeWake(wake_cb);
    return true;
}

void LatestVideoFrameCore::SetConsumerReadyCallback(
        ConsumerToken token, std::function<void()> callback) {
    std::function<void()> retired;
    std::function<void()> immediate;
    {
        std::lock_guard lock(state_->mutex);
        const auto found = state_->consumers.find(token.id);
        if (state_->stats.closing || found == state_->consumers.end() || found->second.retired) {
            retired = std::move(callback);
        } else {
            auto& consumer = found->second;
            retired = std::exchange(consumer.on_ready, std::move(callback));
            if (consumer.phase == State::Phase::Ready && consumer.on_ready) {
                immediate = consumer.on_ready;
            }
        }
    }
    retired = {};
    if (immediate) {
        try {
            immediate();
        } catch (...) {
        }
    }
}

LatestVideoFrameCore::OfferResult LatestVideoFrameCore::Offer(
        BindingToken token, const FrameInput::Ptr& input, uint64_t sequence) {
    if (!input || !sequence) return OfferResult::InvalidInput;
    const auto bytes = input->RetainedBytes();
    if (!bytes) return OfferResult::InvalidInput;
    std::shared_ptr<State::InputHolder> retired;
    std::function<void()> wake_cb;
    {
        std::lock_guard lock(state_->mutex);
        if (state_->stats.closing) return OfferResult::Closed;
        const auto found = state_->bindings.find(token.id);
        if (found == state_->bindings.end()) return OfferResult::InvalidBinding;
        auto& binding = found->second;
        if (binding.consumers.empty()) return OfferResult::NoDemand;
        if (sequence <= binding.latest_sequence) return OfferResult::StaleSequence;
        if (state_->stats.retained_inputs >= state_->config.max_retained_inputs ||
            bytes > state_->config.max_retained_bytes ||
            state_->stats.retained_bytes > state_->config.max_retained_bytes - bytes) {
            ++state_->stats.capacity_rejections;
            ++state_->stats.input_capacity_rejected;
            return OfferResult::CapacityExceeded;
        }
        auto retained = std::make_shared<State::InputHolder>(input, state_, bytes);
        ++state_->stats.retained_inputs;
        state_->stats.retained_bytes += bytes;
        state_->stats.peak_retained_inputs = std::max(
            state_->stats.peak_retained_inputs, state_->stats.retained_inputs);
        state_->stats.peak_retained_bytes = std::max(
            state_->stats.peak_retained_bytes, state_->stats.retained_bytes);
        ++state_->stats.offers_accepted;
        if (binding.pending) ++state_->stats.pending_replaced;
        else ++state_->stats.pending_inputs;
        retired = std::exchange(binding.pending, std::move(retained));
        binding.pending_sequence = sequence;
        binding.latest_sequence = sequence;
        state_->SyncBindingSchedule(token.id, binding);
        if (!state_->active_job && binding.in_pending_set) {
            wake_cb = state_->wake;
        }
    }
    retired.reset();
    State::InvokeWake(wake_cb);
    return OfferResult::Accepted;
}

bool LatestVideoFrameCore::Request(ConsumerToken token, Clock::time_point now) {
    std::function<void()> wake_cb;
    {
        std::lock_guard lock(state_->mutex);
        const auto found = state_->consumers.find(token.id);
        if (state_->stats.closing || found == state_->consumers.end() || found->second.retired) return false;
        auto& consumer = found->second;
        if (consumer.phase == State::Phase::Idle) {
            ++consumer.epoch;
            state_->SetConsumerPhase(consumer, State::Phase::Requested);
            consumer.next_due = std::max(consumer.next_due, now);
            auto& binding = state_->bindings.at(consumer.binding);
            state_->SyncBindingSchedule(consumer.binding, binding);
            if (binding.in_cache_set || (binding.in_pending_set && !state_->active_job)) {
                wake_cb = state_->wake;
            }
        }
    }
    State::InvokeWake(wake_cb);
    return true;
}

bool LatestVideoFrameCore::CancelRequest(ConsumerToken token) {
    OwnedI420Frame::Ptr retired;
    {
        std::lock_guard lock(state_->mutex);
        const auto found = state_->consumers.find(token.id);
        if (state_->stats.closing || found == state_->consumers.end()) return false;
        auto& consumer = found->second;
        ++consumer.epoch;
        state_->SetConsumerPhase(consumer, State::Phase::Idle);
        retired = std::move(consumer.ready.frame);
        consumer.ready.sequence = 0;
        auto& binding = state_->bindings.at(consumer.binding);
        state_->SyncBindingSchedule(consumer.binding, binding);
    }
    retired.reset();
    return true;
}

bool LatestVideoFrameCore::Refresh(ConsumerToken token, Clock::time_point now) {
    OwnedI420Frame::Ptr retired;
    std::function<void()> wake_cb;
    {
        std::lock_guard lock(state_->mutex);
        const auto found = state_->consumers.find(token.id);
        if (state_->stats.closing || found == state_->consumers.end() || found->second.retired) return false;
        auto& consumer = found->second;
        ++consumer.epoch;
        state_->SetConsumerPhase(consumer, State::Phase::Requested);
        consumer.next_due = now;
        consumer.last_taken_sequence = 0; // Explicit refresh may replay the static latest cache.
        retired = std::move(consumer.ready.frame);
        consumer.ready.sequence = 0;
        auto& binding = state_->bindings.at(consumer.binding);
        state_->SyncBindingSchedule(consumer.binding, binding);
        if (binding.in_cache_set || (binding.in_pending_set && !state_->active_job)) {
            wake_cb = state_->wake;
        }
    }
    retired.reset();
    State::InvokeWake(wake_cb);
    return true;
}

std::optional<LatestVideoFrameCore::ReadyFrame> LatestVideoFrameCore::TakeReadyAndRequest(
        ConsumerToken token, Clock::time_point now) {
    std::optional<ReadyFrame> result;
    std::function<void()> wake_cb;
    {
        std::lock_guard lock(state_->mutex);
        const auto found = state_->consumers.find(token.id);
        if (state_->stats.closing || found == state_->consumers.end()) return {};
        auto& consumer = found->second;
        if (consumer.phase != State::Phase::Ready) return {};
        result = std::move(consumer.ready);
        consumer.ready = {};
        consumer.last_taken_sequence = result->sequence;
        ++consumer.epoch;
        state_->SetConsumerPhase(consumer, State::Phase::Requested);
        consumer.next_due = std::max(consumer.next_due, now);
        auto& binding = state_->bindings.at(consumer.binding);
        state_->SyncBindingSchedule(consumer.binding, binding);
        if (binding.in_cache_set || (binding.in_pending_set && !state_->active_job)) {
            wake_cb = state_->wake;
        }
    }
    State::InvokeWake(wake_cb);
    return result;
}

LatestVideoFrameCore::WorkLease LatestVideoFrameCore::TryStart(Clock::time_point now) {
    std::unique_ptr<Job> job;
    std::vector<std::function<void()>> ready_callbacks;
    std::function<void()> wake_cb;
    for (;;) {
        std::vector<uint64_t> retired;
        {
            std::lock_guard lock(state_->mutex);
            if (!state_->retired_consumer_ids.empty()) {
                retired.swap(state_->retired_consumer_ids);
            } else {
                if (state_->stats.closing) return {};
                // A new consumer or a slower consumer can receive the final frame from
                // this cache without converting the native buffer a second time.
                bool cached_delivery = false;
                for (size_t i = 0; i < state_->cache_ready_bindings.size();) {
                    const uint64_t bid = state_->cache_ready_bindings[i];
                    auto& binding = state_->bindings.at(bid);
                    if (binding.earliest_cache_due > now) {
                        ++i;
                        continue;
                    }
                    bool delivered_this = false;
                    for (const auto consumer_id : binding.consumers) {
                        auto& consumer = state_->consumers.at(consumer_id);
                        if (!consumer.retired && consumer.phase == State::Phase::Requested &&
                            consumer.next_due <= now &&
                            consumer.last_taken_sequence < binding.cache.sequence) {
                            state_->Publish(consumer, binding.cache, now, &ready_callbacks);
                            delivered_this = true;
                            cached_delivery = true;
                        }
                    }
                    if (delivered_this) {
                        state_->SyncBindingSchedule(bid, binding);
                        if (!binding.in_cache_set) continue;
                    }
                    ++i;
                }
                if (!state_->active_job && !state_->pending_ready_bindings.empty()) {
                    const auto& dirty = state_->pending_ready_bindings;
                    const auto first = std::upper_bound(
                        dirty.begin(), dirty.end(), state_->last_scheduled_binding);
                    uint64_t selected_id = 0;
                    for (auto it = first; it != dirty.end(); ++it) {
                        if (state_->bindings.at(*it).earliest_pending_due <= now) {
                            selected_id = *it;
                            break;
                        }
                    }
                    if (!selected_id) {
                        for (auto it = dirty.begin(); it != first; ++it) {
                            if (state_->bindings.at(*it).earliest_pending_due <= now) {
                                selected_id = *it;
                                break;
                            }
                        }
                    }
                    if (selected_id) {
                        auto& binding = state_->bindings.at(selected_id);
                        const auto job_id = AllocateIdentity();
                        if (!job_id) { state_->stats.closing = true; return {}; }
                        job = std::make_unique<Job>();
                        job->state = state_;
                        job->id = job_id;
                        job->binding = selected_id;
                        job->sequence = binding.pending_sequence;
                        job->recipients.reserve(binding.consumers.size());
                        for (const auto id : binding.consumers) {
                            auto& consumer = state_->consumers.at(id);
                            if (!consumer.retired && consumer.phase == State::Phase::Requested &&
                                consumer.next_due <= now &&
                                consumer.last_taken_sequence < job->sequence) {
                                job->recipients.push_back({id, consumer.epoch});
                                state_->SetConsumerPhase(consumer, State::Phase::InFlight);
                            }
                        }
                        job->input = std::move(binding.pending);
                        --state_->stats.pending_inputs;
                        binding.last_started = now;
                        state_->SyncBindingSchedule(selected_id, binding);
                        state_->active_job = job->id;
                        state_->last_scheduled_binding = job->binding;
                        state_->stats.in_flight_inputs = 1;
                        ++state_->stats.materializations_started;
                    }
                }
                if (cached_delivery &&
                    (!state_->cache_ready_bindings.empty() ||
                     (!state_->active_job && !state_->pending_ready_bindings.empty()))) {
                    wake_cb = state_->wake;
                }
                break;
            }
        }
        for (const auto id : retired) RemoveConsumer({id});
    }
    State::InvokeWake(wake_cb);
    for (const auto& cb : ready_callbacks) {
        try {
            if (cb) cb();
        } catch (...) {
        }
    }
    return WorkLease(std::move(job));
}

std::optional<LatestVideoFrameCore::Clock::time_point> LatestVideoFrameCore::NextWakeup(
        Clock::time_point now) const {
    std::optional<Clock::time_point> next;
    std::lock_guard lock(state_->mutex);
    if (state_->stats.closing) return {};
    for (const auto bid : state_->cache_ready_bindings) {
        const auto due = std::max(now, state_->bindings.at(bid).earliest_cache_due);
        if (!next || due < *next) next = due;
    }
    if (!state_->active_job) {
        for (const auto bid : state_->pending_ready_bindings) {
            const auto due = std::max(now, state_->bindings.at(bid).earliest_pending_due);
            if (!next || due < *next) next = due;
        }
    }
    return next;
}

void LatestVideoFrameCore::SetWakeCallback(std::function<void()> callback) {
    std::function<void()> retired;
    std::function<void()> wake_cb;
    {
        std::lock_guard lock(state_->mutex);
        retired = std::exchange(state_->wake, std::move(callback));
        wake_cb = state_->wake;
    }
    retired = {};
    State::InvokeWake(wake_cb);
}

LatestVideoFrameCore::Statistics LatestVideoFrameCore::statistics() const {
    std::lock_guard lock(state_->mutex);
    auto result = state_->stats;
    result.bindings = state_->bindings.size();
    result.consumers = state_->consumers.size();
    return result;
}

void LatestVideoFrameCore::CloseAdmission() {
    std::function<void()> wake_cb;
    {
        std::lock_guard lock(state_->mutex);
        state_->stats.closing = true;
        wake_cb = state_->wake;
    }
    State::InvokeWake(wake_cb);
}

void LatestVideoFrameCore::BeginClose() {
    std::map<uint64_t, State::Binding> retired_bindings;
    std::map<uint64_t, State::Consumer> retired_consumers;
    std::function<void()> wake_cb;
    {
        std::lock_guard lock(state_->mutex);
        if (state_->retirement_started) return;
        state_->stats.closing = true;
        state_->retirement_started = true;
        retired_bindings.swap(state_->bindings);
        retired_consumers.swap(state_->consumers);
        state_->cache_ready_bindings.clear();
        state_->pending_ready_bindings.clear();
        state_->retired_consumer_ids.clear();
        state_->stats.pending_inputs = 0;
        state_->stats.requested_consumers = 0;
        state_->stats.ready_consumers = 0;
    }
    retired_consumers.clear();
    retired_bindings.clear();
    {
        std::lock_guard lock(state_->mutex);
        state_->retirement_finished = true;
        wake_cb = state_->wake;
    }
    state_->drained.notify_all();
    State::InvokeWake(wake_cb);
}

void LatestVideoFrameCore::Drain() {
    std::unique_lock lock(state_->mutex);
    state_->drained.wait(lock, [&] {
        return state_->retirement_finished && !state_->stats.retained_inputs && !state_->active_job;
    });
}

bool LatestVideoFrameCore::DrainFor(std::chrono::milliseconds timeout) {
    std::unique_lock lock(state_->mutex);
    return state_->drained.wait_for(lock, timeout, [&] {
        return state_->retirement_finished && !state_->stats.retained_inputs && !state_->active_job;
    });
}

} // namespace livekit::render
