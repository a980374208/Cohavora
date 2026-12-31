// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "core/room.h"
#include "src/core/poll/poll_runtime.h"

#include <asio.hpp>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace livekit::poll {

struct SessionConfig {
    std::string roomSid;
    std::string localIdentity;
    std::string hostIdentity;
    bool localIsHost = false;
    bool localIsCohost = false;
    std::vector<std::string> cohostIdentities;
};

struct PollActionOutcome {
    bool ok = false;
    std::string errorCode;
    std::string pollId;
    std::uint64_t revision = 0;
    std::string safeDetail;
    bool timedOut = false;
    bool rpcFailed = false;
};

struct PollDetailOutcome {
    bool ok = false;
    std::string errorCode;
    std::string pollId;
    std::string detailJson;
    std::string safeDetail;
    bool timedOut = false;
    bool rpcFailed = false;
};

// Strand-serialized session driver for room polls (`cohavora.poll.v1`).
// Registers DataChannel RPC handlers (`cast`, `manage`, `sync`) inheriting
// Room's 64/8 admission, SHA-256 dedup, and E2EE, performs 150ms coalesced
// reliable `state` broadcasts, reconnect `sync`/`discover`, irreversible
// authority handover, and safe JSON/CSV snapshot export.
class PollSessionController final
    : public std::enable_shared_from_this<PollSessionController> {
public:
    using ClockFn = std::function<std::int64_t()>;
    using SendTopicFn = std::function<bool(
        std::string_view topic,
        std::string_view payload,
        const std::vector<std::string>& destinations)>;
    using RpcCallResultFn = std::function<void(
        bool ok,
        bool timedOut,
        std::string payload,
        std::string safeDetail)>;
    using PerformRpcFn = std::function<void(
        std::string destinationIdentity,
        std::string method,
        std::string payload,
        double timeoutSec,
        RpcCallResultFn onDone)>;

    using StateJsonCallback = std::function<void(std::string stateJson, std::uint64_t revision)>;
    using AuthorityChangedCallback =
        std::function<void(std::string hostIdentity, bool localIsAuthority)>;
    using ActionDoneCallback = std::function<void(PollActionOutcome)>;
    using DetailDoneCallback = std::function<void(PollDetailOutcome)>;
    using ExportDoneCallback = std::function<void(std::optional<std::string>)>;

    explicit PollSessionController(
        asio::any_io_executor strand,
        std::shared_ptr<void> executorLifetime = {},
        ClockFn clock = {});
    ~PollSessionController();

    PollSessionController(const PollSessionController&) = delete;
    PollSessionController& operator=(const PollSessionController&) = delete;

    // Strand-posted entry points safe to invoke from any thread.
    void Configure(
        SessionConfig config,
        SendTopicFn sendTopic,
        PerformRpcFn performRpc,
        StateJsonCallback onStateJson,
        AuthorityChangedCallback onAuthorityChanged = {});
    void ConfigureForRoom(
        SessionConfig config,
        std::weak_ptr<livekit::Room> room,
        StateJsonCallback onStateJson,
        AuthorityChangedCallback onAuthorityChanged = {});

    void SetAuthority(
        std::string hostIdentity,
        bool localIsCohost,
        std::vector<std::string> cohostIdentities = {});

    bool CreatePoll(std::string createSpecJson, ActionDoneCallback onDone);
    bool CastVote(
        std::string pollId,
        std::vector<std::int32_t> optionIndices,
        ActionDoneCallback onDone);
    bool ManagePoll(
        std::string pollId,
        cohavora::poll::PollManageAction action,
        ActionDoneCallback onDone);
    bool RequestDetail(
        std::string pollId,
        std::uint32_t offset,
        DetailDoneCallback onDone);
    bool ExportSnapshot(
        std::string pollId,
        cohavora::poll::PollExportFormat format,
        ExportDoneCallback onDone);

    void OnDataReceived(
        std::string_view topic,
        std::string payload,
        const livekit::SenderContext& sender);
    void OnTransportReady(bool ready);

    // Invoked by registered Room RPC handlers.
    asio::awaitable<std::string> HandleInboundRpc(
        std::string method,
        livekit::RpcInvocationData invocation);

    // Strand-affine entry points.
    void ConfigureOnStrand(
        SessionConfig config,
        SendTopicFn sendTopic,
        PerformRpcFn performRpc,
        StateJsonCallback onStateJson,
        AuthorityChangedCallback onAuthorityChanged = {});
    void RetireOnStrand();

    void Retire();
    bool retired() const noexcept;

private:
    template <typename Fn>
    bool post(Fn&& fn);

    std::int64_t nowMs();
    bool isCallerCohostOnStrand(std::string_view callerIdentity) const noexcept;
    void registerRoomRpcHandlersOnStrand();
    void unregisterRoomRpcHandlersOnStrand();
    void flushOrScheduleTickOnStrand();
    void scheduleTickOnStrand(std::chrono::milliseconds delay);
    void stopTickOnStrand();
    void emitLocalStateOnStrand();
    void syncOrDiscoverOnStrand(std::int64_t now);
    void sendDiscoverOnStrand(std::int64_t now);
    void sendHandoverOnStrand(const cohavora::poll::PollAuthorityTransition &transition);

    const std::shared_ptr<void> executorLifetime_;
    asio::any_io_executor strand_;
    ClockFn clock_;
    asio::steady_timer tickTimer_;
    std::int64_t lastNowMs_ = 0;

    mutable std::mutex gateMutex_;
    bool gateOpen_ = true;

    bool retired_ = false;
    bool transportReady_ = false;
    bool pendingCoalescedBroadcast_ = false;
    bool tickScheduled_ = false;
    std::uint64_t tickGeneration_ = 0;
    std::uint64_t localReqSeq_ = 0;
    std::uint64_t authorityBinding_ = 0;

    std::weak_ptr<livekit::Room> boundRoom_;
    bool rpcRegistered_ = false;
    std::string localIdentity_;
    std::set<std::string, std::less<>> cohostIdentities_;
    std::unique_ptr<cohavora::poll::PollRuntime> runtime_;
    SendTopicFn sendTopic_;
    PerformRpcFn performRpc_;
    StateJsonCallback onStateJson_;
    AuthorityChangedCallback onAuthorityChanged_;
};

class RoomPollListener final : public livekit::RoomListener {
public:
    explicit RoomPollListener(std::weak_ptr<PollSessionController> controller)
        : controller_(std::move(controller)) {}

    bool ConsumesParticipantEvents() const override { return true; }
    void OnParticipantEvent(const livekit::ParticipantEvent& event) override;
    void OnConnected() override;
    void OnReconnected() override;
    void OnDisconnected(livekit::RoomDisconnectReason reason, const std::string& detail) override;
    void OnReconnecting() override;

private:
    std::weak_ptr<PollSessionController> controller_;
};

} // namespace livekit::poll
