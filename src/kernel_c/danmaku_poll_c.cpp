// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "cohavora_danmaku_poll_c.h"
#include "kernel_c_internal.h"

#include "core/danmaku/danmaku_session_controller.h"
#include "core/poll/poll_session_controller.h"

#include <asio.hpp>

#include <atomic>
#include <chrono>
#include <cstring>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cohavora::kernel_c_detail {
namespace {

class RoomLifecycleHookListener;

struct DanmakuPollRoomBinding final
    : public std::enable_shared_from_this<DanmakuPollRoomBinding> {
    explicit DanmakuPollRoomBinding(const std::shared_ptr<RoomState>& state)
        : weak_state(state), state_key(state.get()) {}

    std::weak_ptr<RoomState> weak_state;
    const RoomState* state_key = nullptr;

    std::mutex mutex;
    std::shared_ptr<RoomLifecycleHookListener> lifecycle_listener;

    std::uint64_t danmaku_epoch = 0;
    std::optional<asio::any_io_executor> danmaku_strand;
    std::shared_ptr<livekit::danmaku::DanmakuSessionController> danmaku_controller;
    std::shared_ptr<livekit::danmaku::RoomDanmakuListener> danmaku_listener;
    std::string danmaku_local_identity;

    std::uint64_t poll_epoch = 0;
    std::optional<asio::any_io_executor> poll_strand;
    std::shared_ptr<livekit::poll::PollSessionController> poll_controller;
    std::shared_ptr<livekit::poll::RoomPollListener> poll_listener;
    std::string poll_room_sid;
    std::string poll_local_identity;

    void RetireDanmaku(const std::shared_ptr<RoomState>& state) {
        std::shared_ptr<livekit::danmaku::DanmakuSessionController> controller;
        std::shared_ptr<livekit::danmaku::RoomDanmakuListener> listener;
        std::optional<asio::any_io_executor> strand;
        {
            std::lock_guard lock(mutex);
            ++danmaku_epoch;
            controller = std::move(danmaku_controller);
            listener = std::move(danmaku_listener);
            strand = std::move(danmaku_strand);
            danmaku_local_identity.clear();
        }
        if (state && state->native_room && listener) {
            state->native_room->RemoveListener(listener);
        }
        if (controller) {
            controller->Retire();
            const bool on_io_thread = state &&
                state->io_thread.joinable() &&
                std::this_thread::get_id() == state->io_thread.get_id();
            if (strand && !on_io_thread) {
                auto barrier = std::make_shared<std::promise<void>>();
                auto future = barrier->get_future();
                asio::post(*strand, [barrier] { barrier->set_value(); });
                (void)future.wait_for(std::chrono::seconds(2));
            }
        }
    }

    void RetirePoll(const std::shared_ptr<RoomState>& state) {
        std::shared_ptr<livekit::poll::PollSessionController> controller;
        std::shared_ptr<livekit::poll::RoomPollListener> listener;
        std::optional<asio::any_io_executor> strand;
        {
            std::lock_guard lock(mutex);
            ++poll_epoch;
            controller = std::move(poll_controller);
            listener = std::move(poll_listener);
            strand = std::move(poll_strand);
            poll_room_sid.clear();
            poll_local_identity.clear();
        }
        if (state && state->native_room && listener) {
            state->native_room->RemoveListener(listener);
        }
        if (controller) {
            controller->Retire();
            const bool on_io_thread = state &&
                state->io_thread.joinable() &&
                std::this_thread::get_id() == state->io_thread.get_id();
            if (strand && !on_io_thread) {
                auto barrier = std::make_shared<std::promise<void>>();
                auto future = barrier->get_future();
                asio::post(*strand, [barrier] { barrier->set_value(); });
                (void)future.wait_for(std::chrono::seconds(2));
            }
        }
    }

    void RetireAll() {
        auto state = weak_state.lock();
        RetireDanmaku(state);
        RetirePoll(state);
        std::lock_guard lock(mutex);
        lifecycle_listener.reset();
    }
};

std::mutex g_bindings_mutex;
std::unordered_map<const RoomState*, std::shared_ptr<DanmakuPollRoomBinding>> g_bindings;

void UnregisterBinding(const RoomState* key, const DanmakuPollRoomBinding* expected) {
    std::lock_guard lock(g_bindings_mutex);
    const auto it = g_bindings.find(key);
    if (it != g_bindings.end() && it->second.get() == expected) {
        g_bindings.erase(it);
    }
}

class RoomLifecycleHookListener final : public livekit::RoomListener {
public:
    explicit RoomLifecycleHookListener(std::weak_ptr<DanmakuPollRoomBinding> binding)
        : binding_(std::move(binding)) {}

    ~RoomLifecycleHookListener() override {
        Cleanup();
    }

    void OnRoomEos() override {
        Cleanup();
    }

private:
    void Cleanup() {
        if (cleaned_.exchange(true, std::memory_order_acq_rel)) {
            return;
        }
        if (auto binding = binding_.lock()) {
            UnregisterBinding(binding->state_key, binding.get());
            binding->RetireAll();
        }
    }

    std::weak_ptr<DanmakuPollRoomBinding> binding_;
    std::atomic<bool> cleaned_{false};
};

std::shared_ptr<DanmakuPollRoomBinding> FindBinding(const std::shared_ptr<RoomState>& state) {
    if (!state) return nullptr;
    std::lock_guard lock(g_bindings_mutex);
    const auto it = g_bindings.find(state.get());
    if (it == g_bindings.end()) {
        return nullptr;
    }
    return it->second;
}

std::shared_ptr<DanmakuPollRoomBinding> GetOrCreateBinding(
    const std::shared_ptr<RoomState>& state) {
    if (!state) return nullptr;
    std::shared_ptr<DanmakuPollRoomBinding> binding;
    bool created = false;
    {
        std::lock_guard lock(g_bindings_mutex);
        for (auto it = g_bindings.begin(); it != g_bindings.end();) {
            if (it->second->weak_state.expired()) {
                it = g_bindings.erase(it);
            } else {
                ++it;
            }
        }
        auto it = g_bindings.find(state.get());
        if (it != g_bindings.end()) {
            binding = it->second;
        } else {
            binding = std::make_shared<DanmakuPollRoomBinding>(state);
            g_bindings.emplace(state.get(), binding);
            created = true;
        }
    }
    if (created && state->native_room) {
        auto hook = std::make_shared<RoomLifecycleHookListener>(binding);
        {
            std::lock_guard lock(binding->mutex);
            binding->lifecycle_listener = hook;
        }
        state->native_room->AddListener(hook);
    }
    return binding;
}

cohavora_status MapDanmakuSendStatus(cohavora::danmaku::DanmakuSendStatus st) noexcept {
    switch (st) {
    case cohavora::danmaku::DanmakuSendStatus::Ok:
        return COHAVORA_STATUS_OK;
    case cohavora::danmaku::DanmakuSendStatus::InvalidInput:
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    case cohavora::danmaku::DanmakuSendStatus::RateLimited:
        return COHAVORA_STATUS_QUEUE_FULL;
    case cohavora::danmaku::DanmakuSendStatus::PolicyDisabled:
    case cohavora::danmaku::DanmakuSendStatus::HostOnlyRestricted:
    case cohavora::danmaku::DanmakuSendStatus::Retired:
        return COHAVORA_STATUS_INVALID_STATE;
    }
    return COHAVORA_STATUS_INTERNAL_ERROR;
}

cohavora_status MapPollActionStatus(const livekit::poll::PollActionOutcome& out) noexcept {
    if (out.ok) {
        return COHAVORA_STATUS_OK;
    }
    if (out.timedOut) {
        return COHAVORA_STATUS_TIMEOUT;
    }
    if (out.rpcFailed) {
        return COHAVORA_STATUS_RPC_ERROR;
    }
    if (out.errorCode == "poll_not_found") {
        return COHAVORA_STATUS_NOT_FOUND;
    }
    if (out.errorCode == "invalid_spec" ||
        out.errorCode == "invalid_title" ||
        out.errorCode == "invalid_option_count" ||
        out.errorCode == "invalid_option_text" ||
        out.errorCode == "invalid_choice_bounds" ||
        out.errorCode == "invalid_choice_mode" ||
        out.errorCode == "invalid_visibility" ||
        out.errorCode == "invalid_duration" ||
        out.errorCode == "invalid_argument" ||
        out.errorCode == "invalid_option_selection" ||
        out.errorCode == "invalid_request" ||
        out.errorCode == "missing_spec" ||
        out.errorCode == "unknown_action" ||
        out.errorCode == "payload_too_large") {
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    }
    return COHAVORA_STATUS_INVALID_STATE;
}

cohavora_status MapPollDetailStatus(const livekit::poll::PollDetailOutcome& out) noexcept {
    if (out.ok) {
        return COHAVORA_STATUS_OK;
    }
    if (out.timedOut) {
        return COHAVORA_STATUS_TIMEOUT;
    }
    if (out.rpcFailed) {
        return COHAVORA_STATUS_RPC_ERROR;
    }
    if (out.errorCode == "poll_not_found") {
        return COHAVORA_STATUS_NOT_FOUND;
    }
    if (out.errorCode == "invalid_argument" || out.errorCode == "invalid_request") {
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    }
    return COHAVORA_STATUS_INVALID_STATE;
}

template <typename T>
struct SyncPromiseBridge final {
    std::promise<T> promise;
    std::atomic<bool> settled{false};
    T fallback{};

    explicit SyncPromiseBridge(T fb) : fallback(std::move(fb)) {}

    void Set(T value) {
        if (!settled.exchange(true, std::memory_order_acq_rel)) {
            promise.set_value(std::move(value));
        }
    }

    ~SyncPromiseBridge() {
        if (!settled.exchange(true, std::memory_order_acq_rel)) {
            promise.set_value(std::move(fallback));
        }
    }
};

} // namespace
} // namespace cohavora::kernel_c_detail

using namespace cohavora::kernel_c_detail;

cohavora_status cohavora_room_danmaku_configure(
    cohavora_room* room,
    const cohavora_danmaku_config* config,
    const cohavora_danmaku_callbacks* callbacks) {
    try {
        if (!room || !room->state || !KernelHasValidStructSize(config) ||
            KernelIsNullOrEmpty(config->local_identity)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (callbacks && !KernelHasValidStructSize(callbacks)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }

        auto binding = GetOrCreateBinding(state);
        if (!binding) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        livekit::danmaku::SessionConfig session_cfg;
        session_cfg.localIdentity = config->local_identity;
        session_cfg.localDisplayName = config->local_display_name
            ? std::string(config->local_display_name)
            : std::string{};
        session_cfg.hostIdentity = config->host_identity
            ? std::string(config->host_identity)
            : std::string{};
        session_cfg.localIsHost = config->local_is_host != 0;
        session_cfg.localIsCohost = config->local_is_cohost != 0;
        session_cfg.localVisible = config->local_visible != 0;
        if (session_cfg.localIsHost && session_cfg.hostIdentity.empty()) {
            session_cfg.hostIdentity = session_cfg.localIdentity;
        }

        const auto cb = callbacks ? *callbacks : cohavora_danmaku_callbacks{};

        std::shared_ptr<livekit::danmaku::DanmakuSessionController> controller;
        std::uint64_t epoch = 0;
        {
            std::lock_guard lock(binding->mutex);
            epoch = ++binding->danmaku_epoch;
            if (!binding->danmaku_controller || binding->danmaku_controller->retired() ||
                binding->danmaku_local_identity != session_cfg.localIdentity) {
                if (binding->danmaku_listener && state->native_room) {
                    state->native_room->RemoveListener(binding->danmaku_listener);
                }
                if (binding->danmaku_controller) {
                    binding->danmaku_controller->Retire();
                }
                binding->danmaku_strand = asio::make_strand(*state->io_ctx);
                binding->danmaku_controller =
                    std::make_shared<livekit::danmaku::DanmakuSessionController>(
                        *binding->danmaku_strand);
                binding->danmaku_listener =
                    std::make_shared<livekit::danmaku::RoomDanmakuListener>(
                        binding->danmaku_controller);
                state->native_room->AddListener(binding->danmaku_listener);
            }
            binding->danmaku_local_identity = session_cfg.localIdentity;
            controller = binding->danmaku_controller;
        }

        std::weak_ptr<RoomState> weak_state = state;
        std::weak_ptr<DanmakuPollRoomBinding> weak_binding = binding;

        controller->ConfigureForRoom(
            std::move(session_cfg),
            state->native_room,
            [weak_state, weak_binding, epoch, cb](
                const cohavora::danmaku::DanmakuLaunchedItem& launched) {
                auto owner = weak_state.lock();
                auto b = weak_binding.lock();
                if (!owner || !b || !cb.on_item_launched) return;
                auto ticket = owner->gate->TryEnter();
                if (!ticket) return;
                {
                    std::lock_guard lock(b->mutex);
                    if (b->danmaku_epoch != epoch) return;
                }

                cohavora_danmaku_launched_item item{};
                item.struct_size = sizeof(item);
                item.track_index = launched.track_index;
                item.start_time_ms = launched.start_time_ms;
                item.duration_ms = launched.duration_ms;
                item.speed_px_per_sec = launched.speed_px_per_sec;
                item.estimated_width_px = launched.estimated_width_px;
                item.color_index = launched.color_index;
                item.size_tier = static_cast<int32_t>(launched.size_tier);
                item.style = static_cast<int32_t>(launched.style);
                item.is_local = launched.is_local ? 1u : 0u;
                item.id = launched.id.c_str();
                item.sender_identity = launched.sender_identity.c_str();
                item.sender_name = launched.sender_name.c_str();
                item.text = launched.text.c_str();
                cb.on_item_launched(&item, cb.user_data);
            },
            [weak_state, weak_binding, epoch, cb](
                const cohavora::danmaku::DanmakuPolicyState& policy) {
                auto owner = weak_state.lock();
                auto b = weak_binding.lock();
                if (!owner || !b || !cb.on_policy_changed) return;
                auto ticket = owner->gate->TryEnter();
                if (!ticket) return;
                {
                    std::lock_guard lock(b->mutex);
                    if (b->danmaku_epoch != epoch) return;
                }
                cb.on_policy_changed(
                    policy.enabled ? 1u : 0u,
                    policy.host_only ? 1u : 0u,
                    policy.epoch,
                    policy.rev,
                    cb.user_data);
            });

        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_danmaku_update_viewport(
    cohavora_room* room,
    const cohavora_danmaku_viewport* viewport) {
    try {
        if (!room || !room->state || !KernelHasValidStructSize(viewport)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        auto binding = FindBinding(state);
        if (!binding) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::shared_ptr<livekit::danmaku::DanmakuSessionController> controller;
        {
            std::lock_guard lock(binding->mutex);
            controller = binding->danmaku_controller;
        }
        if (!controller || controller->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        cohavora::danmaku::DanmakuViewport vp;
        vp.width_px = viewport->width_px;
        vp.height_px = viewport->height_px;
        vp.track_count = viewport->track_count;
        vp.safe_top_inset_px = viewport->safe_top_inset_px;
        vp.duration_ms = viewport->duration_ms;
        controller->UpdateViewport(vp);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_danmaku_send(
    cohavora_room* room,
    const cohavora_danmaku_send_input* input,
    int32_t* out_retry_after_ms) {
    try {
        if (out_retry_after_ms) {
            *out_retry_after_ms = 0;
        }
        if (!room || !room->state || !KernelHasValidStructSize(input) ||
            KernelIsNullOrEmpty(input->text)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (input->style != COHAVORA_DANMAKU_STYLE_SCROLL &&
            input->style != COHAVORA_DANMAKU_STYLE_TOP_PINNED) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (input->size_tier != COHAVORA_DANMAKU_SIZE_NORMAL &&
            input->size_tier != COHAVORA_DANMAKU_SIZE_LARGE) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        const bool on_io_thread =
            state->io_thread.joinable() &&
            std::this_thread::get_id() == state->io_thread.get_id();
        if (on_io_thread) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        auto binding = FindBinding(state);
        if (!binding) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::shared_ptr<livekit::danmaku::DanmakuSessionController> controller;
        {
            std::lock_guard lock(binding->mutex);
            controller = binding->danmaku_controller;
        }
        if (!controller || controller->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        cohavora::danmaku::DanmakuSendInput req;
        req.style = static_cast<cohavora::danmaku::DanmakuStyle>(input->style);
        req.color_index = input->color_index;
        req.size_tier = static_cast<cohavora::danmaku::DanmakuSizeTier>(input->size_tier);
        req.text = input->text;

        using Outcome = std::pair<cohavora::danmaku::DanmakuSendStatus, int32_t>;
        auto bridge = std::make_shared<SyncPromiseBridge<Outcome>>(
            Outcome{cohavora::danmaku::DanmakuSendStatus::Retired, 0});
        auto future = bridge->promise.get_future();
        if (!controller->Send(
                std::move(req),
                [bridge](cohavora::danmaku::DanmakuSendStatus st, int32_t retry_ms) {
                    bridge->Set(Outcome{st, retry_ms});
                })) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        const auto [status, retry_after_ms] = future.get();
        if (out_retry_after_ms) {
            *out_retry_after_ms = retry_after_ms;
        }
        return MapDanmakuSendStatus(status);
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_danmaku_set_policy(
    cohavora_room* room,
    uint8_t enabled,
    uint8_t host_only) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        auto binding = FindBinding(state);
        if (!binding) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::shared_ptr<livekit::danmaku::DanmakuSessionController> controller;
        {
            std::lock_guard lock(binding->mutex);
            controller = binding->danmaku_controller;
        }
        if (!controller || controller->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        controller->SetPolicy(enabled != 0, host_only != 0);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_danmaku_set_local_visible(
    cohavora_room* room,
    uint8_t visible) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        auto binding = FindBinding(state);
        if (!binding) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::shared_ptr<livekit::danmaku::DanmakuSessionController> controller;
        {
            std::lock_guard lock(binding->mutex);
            controller = binding->danmaku_controller;
        }
        if (!controller || controller->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        controller->SetLocalVisible(visible != 0);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_danmaku_on_local_chat(
    cohavora_room* room,
    const char* message_id,
    const char* text) {
    try {
        if (!room || !room->state || !text) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        auto binding = FindBinding(state);
        if (!binding) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::shared_ptr<livekit::danmaku::DanmakuSessionController> controller;
        {
            std::lock_guard lock(binding->mutex);
            controller = binding->danmaku_controller;
        }
        if (!controller || controller->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        controller->OnLocalPublicChat(message_id ? message_id : "", text);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_danmaku_set_authority(
    cohavora_room* room,
    const char* host_identity,
    uint8_t local_is_cohost) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        auto binding = FindBinding(state);
        if (!binding) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::shared_ptr<livekit::danmaku::DanmakuSessionController> controller;
        {
            std::lock_guard lock(binding->mutex);
            controller = binding->danmaku_controller;
        }
        if (!controller || controller->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        controller->SetAuthority(
            host_identity ? std::string(host_identity) : std::string{},
            local_is_cohost != 0);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_room_danmaku_retire(cohavora_room* room) {
    try {
        if (!room || !room->state) return;
        auto state = room->state;
        if (auto binding = FindBinding(state)) {
            binding->RetireDanmaku(state);
        }
    } catch (...) {
    }
}

cohavora_status cohavora_room_poll_configure(
    cohavora_room* room,
    const cohavora_poll_config* config,
    const cohavora_poll_callbacks* callbacks) {
    try {
        if (!room || !room->state || !KernelHasValidStructSize(config) ||
            KernelIsNullOrEmpty(config->local_identity)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (callbacks && !KernelHasValidStructSize(callbacks)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }

        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed || !state->native_room || state->native_room->retired()) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }

        auto binding = GetOrCreateBinding(state);
        if (!binding) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        livekit::poll::SessionConfig session_cfg;
        session_cfg.roomSid = config->room_sid ? std::string(config->room_sid) : std::string{};
        session_cfg.localIdentity = config->local_identity;
        session_cfg.hostIdentity = config->host_identity
            ? std::string(config->host_identity)
            : std::string{};
        session_cfg.localIsHost = config->local_is_host != 0;
        session_cfg.localIsCohost = config->local_is_cohost != 0;
        if (session_cfg.localIsHost && session_cfg.hostIdentity.empty()) {
            session_cfg.hostIdentity = session_cfg.localIdentity;
        }

        const auto cb = callbacks ? *callbacks : cohavora_poll_callbacks{};

        std::shared_ptr<livekit::poll::PollSessionController> controller;
        std::uint64_t epoch = 0;
        {
            std::lock_guard lock(binding->mutex);
            epoch = ++binding->poll_epoch;
            if (!binding->poll_controller || binding->poll_controller->retired() ||
                binding->poll_room_sid != session_cfg.roomSid ||
                binding->poll_local_identity != session_cfg.localIdentity) {
                if (binding->poll_listener && state->native_room) {
                    state->native_room->RemoveListener(binding->poll_listener);
                }
                if (binding->poll_controller) {
                    binding->poll_controller->Retire();
                }
                binding->poll_strand = asio::make_strand(*state->io_ctx);
                binding->poll_controller =
                    std::make_shared<livekit::poll::PollSessionController>(*binding->poll_strand);
                binding->poll_listener =
                    std::make_shared<livekit::poll::RoomPollListener>(binding->poll_controller);
                state->native_room->AddListener(binding->poll_listener);
            }
            binding->poll_room_sid = session_cfg.roomSid;
            binding->poll_local_identity = session_cfg.localIdentity;
            controller = binding->poll_controller;
        }

        std::weak_ptr<RoomState> weak_state = state;
        std::weak_ptr<DanmakuPollRoomBinding> weak_binding = binding;

        controller->ConfigureForRoom(
            std::move(session_cfg),
            state->native_room,
            [weak_state, weak_binding, epoch, cb](std::string state_json, std::uint64_t revision) {
                auto owner = weak_state.lock();
                auto b = weak_binding.lock();
                if (!owner || !b || !cb.on_state_json) return;
                auto ticket = owner->gate->TryEnter();
                if (!ticket) return;
                {
                    std::lock_guard lock(b->mutex);
                    if (b->poll_epoch != epoch) return;
                }
                cb.on_state_json(state_json.c_str(), revision, cb.user_data);
            },
            [weak_state, weak_binding, epoch, cb](
                std::string host_identity,
                bool local_is_authority) {
                auto owner = weak_state.lock();
                auto b = weak_binding.lock();
                if (!owner || !b || !cb.on_authority_changed) return;
                auto ticket = owner->gate->TryEnter();
                if (!ticket) return;
                {
                    std::lock_guard lock(b->mutex);
                    if (b->poll_epoch != epoch) return;
                }
                cb.on_authority_changed(
                    host_identity.c_str(),
                    local_is_authority ? 1u : 0u,
                    cb.user_data);
            });

        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_poll_set_authority(
    cohavora_room* room,
    const char* host_identity,
    uint8_t local_is_cohost) {
    try {
        if (!room || !room->state) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        auto binding = FindBinding(state);
        if (!binding) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::shared_ptr<livekit::poll::PollSessionController> controller;
        {
            std::lock_guard lock(binding->mutex);
            controller = binding->poll_controller;
        }
        if (!controller || controller->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        controller->SetAuthority(
            host_identity ? std::string(host_identity) : std::string{},
            local_is_cohost != 0);
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_poll_create_async(
    cohavora_room* room,
    const char* create_json,
    cohavora_poll_action_done_fn on_done,
    void* user_data) {
    try {
        if (!room || !room->state || KernelIsNullOrEmpty(create_json)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        auto binding = FindBinding(state);
        if (!binding) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::shared_ptr<livekit::poll::PollSessionController> controller;
        std::uint64_t epoch = 0;
        {
            std::lock_guard lock(binding->mutex);
            controller = binding->poll_controller;
            epoch = binding->poll_epoch;
        }
        if (!controller || controller->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        std::weak_ptr<RoomState> weak_state = state;
        std::weak_ptr<DanmakuPollRoomBinding> weak_binding = binding;
        const bool queued = controller->CreatePoll(
            std::string(create_json),
            [weak_state, weak_binding, epoch, on_done, user_data](
                livekit::poll::PollActionOutcome out) {
                auto owner = weak_state.lock();
                auto b = weak_binding.lock();
                if (!owner || !b || !on_done) return;
                auto ticket = owner->gate->TryEnter();
                if (!ticket) return;
                {
                    std::lock_guard lock(b->mutex);
                    if (b->poll_epoch != epoch) return;
                }
                on_done(
                    MapPollActionStatus(out),
                    out.pollId.c_str(),
                    out.safeDetail.c_str(),
                    user_data);
            });
        return queued ? COHAVORA_STATUS_OK : COHAVORA_STATUS_INVALID_STATE;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_poll_cast_vote_async(
    cohavora_room* room,
    const char* poll_id,
    const int32_t* option_indices,
    size_t count,
    cohavora_poll_action_done_fn on_done,
    void* user_data) {
    try {
        if (!room || !room->state || KernelIsNullOrEmpty(poll_id) ||
            !option_indices || count == 0 || count > cohavora::poll::kMaxOptions) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        auto binding = FindBinding(state);
        if (!binding) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::shared_ptr<livekit::poll::PollSessionController> controller;
        std::uint64_t epoch = 0;
        {
            std::lock_guard lock(binding->mutex);
            controller = binding->poll_controller;
            epoch = binding->poll_epoch;
        }
        if (!controller || controller->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        std::vector<std::int32_t> indices(option_indices, option_indices + count);
        std::weak_ptr<RoomState> weak_state = state;
        std::weak_ptr<DanmakuPollRoomBinding> weak_binding = binding;
        const bool queued = controller->CastVote(
            std::string(poll_id),
            std::move(indices),
            [weak_state, weak_binding, epoch, on_done, user_data](
                livekit::poll::PollActionOutcome out) {
                auto owner = weak_state.lock();
                auto b = weak_binding.lock();
                if (!owner || !b || !on_done) return;
                auto ticket = owner->gate->TryEnter();
                if (!ticket) return;
                {
                    std::lock_guard lock(b->mutex);
                    if (b->poll_epoch != epoch) return;
                }
                on_done(
                    MapPollActionStatus(out),
                    out.pollId.c_str(),
                    out.safeDetail.c_str(),
                    user_data);
            });
        return queued ? COHAVORA_STATUS_OK : COHAVORA_STATUS_INVALID_STATE;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_poll_manage_async(
    cohavora_room* room,
    const char* poll_id,
    int32_t action_kind,
    cohavora_poll_action_done_fn on_done,
    void* user_data) {
    try {
        if (!room || !room->state || KernelIsNullOrEmpty(poll_id) ||
            action_kind < COHAVORA_POLL_ACTION_CLOSE ||
            action_kind > COHAVORA_POLL_ACTION_ARCHIVE) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        auto binding = FindBinding(state);
        if (!binding) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::shared_ptr<livekit::poll::PollSessionController> controller;
        std::uint64_t epoch = 0;
        {
            std::lock_guard lock(binding->mutex);
            controller = binding->poll_controller;
            epoch = binding->poll_epoch;
        }
        if (!controller || controller->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        std::weak_ptr<RoomState> weak_state = state;
        std::weak_ptr<DanmakuPollRoomBinding> weak_binding = binding;
        const bool queued = controller->ManagePoll(
            std::string(poll_id),
            static_cast<cohavora::poll::PollManageAction>(action_kind),
            [weak_state, weak_binding, epoch, on_done, user_data](
                livekit::poll::PollActionOutcome out) {
                auto owner = weak_state.lock();
                auto b = weak_binding.lock();
                if (!owner || !b || !on_done) return;
                auto ticket = owner->gate->TryEnter();
                if (!ticket) return;
                {
                    std::lock_guard lock(b->mutex);
                    if (b->poll_epoch != epoch) return;
                }
                on_done(
                    MapPollActionStatus(out),
                    out.pollId.c_str(),
                    out.safeDetail.c_str(),
                    user_data);
            });
        return queued ? COHAVORA_STATUS_OK : COHAVORA_STATUS_INVALID_STATE;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_poll_request_detail_async(
    cohavora_room* room,
    const char* poll_id,
    cohavora_poll_detail_done_fn on_done,
    void* user_data) {
    return cohavora_room_poll_request_detail_page_async(room, poll_id, 0, on_done, user_data);
}

cohavora_status cohavora_room_poll_request_detail_page_async(
    cohavora_room* room,
    const char* poll_id,
    uint32_t offset,
    cohavora_poll_detail_done_fn on_done,
    void* user_data) {
    try {
        if (!room || !room->state || KernelIsNullOrEmpty(poll_id)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        auto binding = FindBinding(state);
        if (!binding) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::shared_ptr<livekit::poll::PollSessionController> controller;
        std::uint64_t epoch = 0;
        {
            std::lock_guard lock(binding->mutex);
            controller = binding->poll_controller;
            epoch = binding->poll_epoch;
        }
        if (!controller || controller->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        std::weak_ptr<RoomState> weak_state = state;
        std::weak_ptr<DanmakuPollRoomBinding> weak_binding = binding;
        const bool queued = controller->RequestDetail(
            std::string(poll_id),
            offset,
            [weak_state, weak_binding, epoch, on_done, user_data](
                livekit::poll::PollDetailOutcome out) {
                auto owner = weak_state.lock();
                auto b = weak_binding.lock();
                if (!owner || !b || !on_done) return;
                auto ticket = owner->gate->TryEnter();
                if (!ticket) return;
                {
                    std::lock_guard lock(b->mutex);
                    if (b->poll_epoch != epoch) return;
                }
                on_done(
                    MapPollDetailStatus(out),
                    out.pollId.c_str(),
                    out.detailJson.c_str(),
                    out.safeDetail.c_str(),
                    user_data);
            });
        return queued ? COHAVORA_STATUS_OK : COHAVORA_STATUS_INVALID_STATE;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

cohavora_status cohavora_room_poll_export_snapshot(
    cohavora_room* room,
    const char* poll_id,
    int32_t format,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    try {
        if (out_len) {
            *out_len = 0;
        }
        if (!room || !room->state || KernelIsNullOrEmpty(poll_id) ||
            (format != COHAVORA_POLL_EXPORT_JSON && format != COHAVORA_POLL_EXPORT_CSV) ||
            (out_cap > 0 && !out_buf)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto state = room->state;
        {
            std::lock_guard lock(state->state_mutex);
            if (state->destroyed) {
                return COHAVORA_STATUS_INVALID_STATE;
            }
        }
        const bool on_io_thread =
            state->io_thread.joinable() &&
            std::this_thread::get_id() == state->io_thread.get_id();
        if (on_io_thread) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        auto binding = FindBinding(state);
        if (!binding) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        std::shared_ptr<livekit::poll::PollSessionController> controller;
        {
            std::lock_guard lock(binding->mutex);
            controller = binding->poll_controller;
        }
        if (!controller || controller->retired()) {
            return COHAVORA_STATUS_INVALID_STATE;
        }

        auto bridge = std::make_shared<SyncPromiseBridge<std::optional<std::string>>>(std::nullopt);
        auto future = bridge->promise.get_future();
        if (!controller->ExportSnapshot(
                std::string(poll_id),
                static_cast<cohavora::poll::PollExportFormat>(format),
                [bridge](std::optional<std::string> res) {
                    bridge->Set(std::move(res));
                })) {
            return COHAVORA_STATUS_INVALID_STATE;
        }
        const auto exported = future.get();
        if (!exported.has_value()) {
            return COHAVORA_STATUS_NOT_FOUND;
        }
        if (out_len) {
            *out_len = exported->size();
        }
        if (!out_buf || out_cap < exported->size() + 1u) {
            return COHAVORA_STATUS_BUFFER_TOO_SMALL;
        }
        if (!exported->empty()) {
            std::memcpy(out_buf, exported->data(), exported->size());
        }
        out_buf[exported->size()] = '\0';
        return COHAVORA_STATUS_OK;
    } catch (...) {
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_room_poll_retire(cohavora_room* room) {
    try {
        if (!room || !room->state) return;
        auto state = room->state;
        if (auto binding = FindBinding(state)) {
            binding->RetirePoll(state);
        }
    } catch (...) {
    }
}
