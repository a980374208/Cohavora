// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "core/room.h"
#include "core/whiteboard/whiteboard_runtime.h"

#include <asio.hpp>

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace livekit::whiteboard {

struct SessionConfig {
    std::string documentId;
    std::string localIdentity;
    std::string authorityIdentity;
    std::vector<PeerInstance> initialPeers;
    std::chrono::milliseconds tickInterval{50};
};

// Pure C++ strand-serialized session driver for whiteboard collaboration.
// Owns peer instance tracking, periodic ticks, reconnect recovery, and
// generation-safe retirement without any Qt or desktop UI dependencies.
class SessionController final : public std::enable_shared_from_this<SessionController> {
public:
    using ClockFn = std::function<std::uint64_t()>;
    using ProjectionCallback = std::function<void(Projection)>;
    using CommandRejectedCallback = std::function<void(const std::string&)>;

    explicit SessionController(asio::any_io_executor strand,
                               std::shared_ptr<void> executorLifetime = {},
                               ClockFn clock = {});
    ~SessionController();

    SessionController(const SessionController&) = delete;
    SessionController& operator=(const SessionController&) = delete;

    // Strand-posted entry points safe to invoke from any thread.
    void Configure(SessionConfig config,
                   Runtime::Send send,
                   ProjectionCallback onProjection,
                   CommandRejectedCallback onCommandRejected = {});
    void ConfigureForRoom(SessionConfig config,
                          std::weak_ptr<livekit::Room> room,
                          ProjectionCallback onProjection,
                          CommandRejectedCallback onCommandRejected = {});
    void SetCommandRejectedCallback(CommandRejectedCallback onCommandRejected);
    void SetAuthority(std::string authorityIdentity);
    void OnParticipantUpsert(const livekit::ParticipantKey& key,
                             const livekit::ParticipantTicket& ticket);
    void OnParticipantDeparture(const livekit::ParticipantKey& key);
    void OnDataReceived(std::string_view topic,
                        std::string payload,
                        const livekit::SenderContext& sender);
    void OnTransportReady(bool ready);
    void OnEncryptionChanged();
    void Propose(Command command);
    void ImportImage(Asset asset,
                     std::string commandId,
                     std::string pageId,
                     bool replaceCurrent);
    void SetLocked(bool locked);
    void SetWriters(bool writersOpen, std::vector<std::string> writers = {});

    // Strand-affine entry points when callers already execute inside `strand`.
    void ConfigureOnStrand(SessionConfig config,
                           Runtime::Send send,
                           ProjectionCallback onProjection,
                           CommandRejectedCallback onCommandRejected = {});
    void ConfigureForRoomOnStrand(SessionConfig config,
                                  std::weak_ptr<livekit::Room> room,
                                  ProjectionCallback onProjection,
                                  CommandRejectedCallback onCommandRejected = {});
    void SetAcceptingDataOnStrand(bool accepting);
    void RetireOnStrand();

    // Idempotent shutdown: revokes future callbacks immediately and retires
    // the runtime/timer on the strand.
    void Retire();
    bool retired() const noexcept;

private:
    template <typename Fn>
    bool post(Fn&& fn);
    std::uint64_t nowMs() const;
    void scheduleTickOnStrand();

    const std::shared_ptr<void> executorLifetime_;
    asio::any_io_executor strand_;
    ClockFn clock_;
    asio::steady_timer tickTimer_;

    mutable std::mutex gateMutex_;
    bool gateOpen_ = true;

    bool retired_ = false;
    bool acceptingData_ = true;
    std::uint64_t tickGeneration_ = 0;
    std::chrono::milliseconds tickInterval_{50};
    std::string currentAuthorityIdentity_;
    std::unique_ptr<Runtime> runtime_;
    ProjectionCallback onProjection_;
    CommandRejectedCallback onCommandRejected_;
    std::map<std::string, livekit::ParticipantKey> peers_;
    std::map<std::string, livekit::ParticipantKey> departures_;
};

// Optional RoomListener adapter for hosts that bind Whiteboard directly to a Room.
class RoomWhiteboardListener final : public livekit::RoomListener {
public:
    explicit RoomWhiteboardListener(std::weak_ptr<SessionController> controller)
        : controller_(std::move(controller)) {}

    bool ConsumesParticipantEvents() const override { return true; }
    void OnParticipantEvent(const livekit::ParticipantEvent& event) override;
    void OnDisconnected(livekit::RoomDisconnectReason reason,
                        const std::string& detail) override;
    void OnReconnecting() override;
    void OnReconnected() override;

private:
    std::weak_ptr<SessionController> controller_;
};

} // namespace livekit::whiteboard
