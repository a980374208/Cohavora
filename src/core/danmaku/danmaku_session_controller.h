// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "core/room.h"
#include "src/core/danmaku/danmaku_runtime.h"

#include <asio.hpp>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace livekit::danmaku {

struct SessionConfig {
    std::string localIdentity;
    std::string localDisplayName;
    std::string hostIdentity;
    bool localIsHost = false;
    bool localIsCohost = false;
    bool localVisible = true;
    std::vector<std::string> cohostIdentities;
    cohavora::danmaku::DanmakuViewport viewport{};
    std::chrono::milliseconds tickInterval{50};
};

// Strand-serialized session driver for room danmaku (`cohavora.danmaku.v1`).
// Binds to livekit::Room DataPacket (lossy `fire`, reliable `policy`) and E2EE,
// emitting `onItemLaunched` strictly once per item launch (zero 60fps FFI).
class DanmakuSessionController final
    : public std::enable_shared_from_this<DanmakuSessionController> {
public:
    using ClockFn = std::function<std::int64_t()>;
    using SendFn = std::function<bool(
        std::string_view topic,
        std::string_view payload,
        bool reliable,
        const std::vector<std::string>& destinations)>;
    using ItemLaunchedCallback =
        std::function<void(const cohavora::danmaku::DanmakuLaunchedItem&)>;
    using PolicyChangedCallback =
        std::function<void(const cohavora::danmaku::DanmakuPolicyState&)>;
    using SendResultCallback =
        std::function<void(cohavora::danmaku::DanmakuSendStatus, std::int32_t retryAfterMs)>;
    using SendDetailCallback =
        std::function<void(cohavora::danmaku::DanmakuSendStatus,
                           std::int32_t retryAfterMs,
                           std::string itemId,
                           std::string sanitizedText)>;

    explicit DanmakuSessionController(
        asio::any_io_executor strand,
        std::shared_ptr<void> executorLifetime = {},
        ClockFn clock = {});
    ~DanmakuSessionController();

    DanmakuSessionController(const DanmakuSessionController&) = delete;
    DanmakuSessionController& operator=(const DanmakuSessionController&) = delete;

    // Strand-posted entry points safe to invoke from any thread.
    void Configure(
        SessionConfig config,
        SendFn send,
        ItemLaunchedCallback onItemLaunched,
        PolicyChangedCallback onPolicyChanged = {});
    void ConfigureForRoom(
        SessionConfig config,
        std::weak_ptr<livekit::Room> room,
        ItemLaunchedCallback onItemLaunched,
        PolicyChangedCallback onPolicyChanged = {});
    void UpdateViewport(cohavora::danmaku::DanmakuViewport viewport);
    bool Send(
        cohavora::danmaku::DanmakuSendInput input,
        SendResultCallback onDone = {});
    bool SendWithDetails(
        cohavora::danmaku::DanmakuSendInput input,
        SendDetailCallback onDone = {});
    void OnLocalPublicChat(std::string messageId, std::string text);
    void SetPolicy(bool enabled, bool hostOnly);
    void SetLocalVisible(bool visible);
    void SetAuthority(
        std::string hostIdentity,
        bool localIsCohost,
        std::vector<std::string> cohostIdentities = {});

    void OnDataReceived(
        std::string_view topic,
        std::string payload,
        const livekit::SenderContext& sender);
    void OnTransportReady(bool ready);

    // Strand-affine entry points.
    void ConfigureOnStrand(
        SessionConfig config,
        SendFn send,
        ItemLaunchedCallback onItemLaunched,
        PolicyChangedCallback onPolicyChanged = {});
    void RetireOnStrand();

    // Idempotent shutdown: revokes callbacks immediately and clears/shrinks all buffers.
    void Retire();
    bool retired() const noexcept;

private:
    template <typename Fn>
    bool post(Fn&& fn);

    std::int64_t nowMs();
    void ensureTickScheduledOnStrand();
    void stopTickOnStrand();
    bool isSenderAuthorityOnStrand(std::string_view senderIdentity) const noexcept;
    void maybeSendDiscoverOnStrand(std::int64_t now);
    void broadcastCurrentPolicyOnStrand();

    const std::shared_ptr<void> executorLifetime_;
    asio::any_io_executor strand_;
    ClockFn clock_;
    asio::steady_timer tickTimer_;
    std::int64_t lastNowMs_ = 0;

    mutable std::mutex gateMutex_;
    bool gateOpen_ = true;

    bool retired_ = false;
    bool transportReady_ = false;
    std::uint64_t tickGeneration_ = 0;
    bool tickScheduled_ = false;
    std::chrono::milliseconds tickInterval_{50};

    std::string hostIdentity_;
    std::set<std::string, std::less<>> cohostIdentities_;
    std::unique_ptr<cohavora::danmaku::DanmakuRuntime> runtime_;
    SendFn send_;
    ItemLaunchedCallback onItemLaunched_;
    PolicyChangedCallback onPolicyChanged_;
};

class RoomDanmakuListener final : public livekit::RoomListener {
public:
    explicit RoomDanmakuListener(std::weak_ptr<DanmakuSessionController> controller)
        : controller_(std::move(controller)) {}

    bool ConsumesParticipantEvents() const override { return true; }
    void OnParticipantEvent(const livekit::ParticipantEvent& event) override;
    void OnConnected() override;
    void OnReconnected() override;
    void OnDisconnected(livekit::RoomDisconnectReason reason, const std::string& detail) override;
    void OnReconnecting() override;

private:
    std::weak_ptr<DanmakuSessionController> controller_;
};

} // namespace livekit::danmaku
