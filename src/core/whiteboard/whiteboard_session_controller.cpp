// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "core/whiteboard/whiteboard_session_controller.h"

#include "core/participant_event.h"
#include "core/whiteboard/whiteboard_protocol.h"
#include "core/whiteboard/whiteboard_transport.h"

#include <algorithm>
#include <utility>

namespace livekit::whiteboard {
namespace {

constexpr std::size_t kMaxTrackedDepartures = 512;

std::uint64_t DefaultEpochMsClock() {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}

std::string PeerIdentityFor(const livekit::ParticipantKey& key) {
    return key.identity.empty() ? key.sid : key.identity;
}

} // namespace

SessionController::SessionController(asio::any_io_executor strand,
                                     std::shared_ptr<void> executorLifetime,
                                     ClockFn clock)
    : executorLifetime_(std::move(executorLifetime)),
      strand_(std::move(strand)),
      clock_(clock ? std::move(clock) : ClockFn(&DefaultEpochMsClock)),
      tickTimer_(strand_) {}

SessionController::~SessionController() = default;

template <typename Fn>
bool SessionController::post(Fn&& fn) {
    std::lock_guard lock(gateMutex_);
    if (!gateOpen_) return false;
    asio::post(strand_, [weak = weak_from_this(), f = std::forward<Fn>(fn)]() mutable {
        if (auto self = weak.lock()) {
            f(*self);
        }
    });
    return true;
}

std::uint64_t SessionController::nowMs() const {
    return clock_ ? clock_() : DefaultEpochMsClock();
}

void SessionController::Configure(SessionConfig config,
                                  Runtime::Send send,
                                  ProjectionCallback onProjection,
                                  CommandRejectedCallback onCommandRejected) {
    post([config = std::move(config), send = std::move(send),
          onProjection = std::move(onProjection),
          onCommandRejected = std::move(onCommandRejected)](SessionController& self) mutable {
        self.ConfigureOnStrand(std::move(config), std::move(send),
                               std::move(onProjection), std::move(onCommandRejected));
    });
}

void SessionController::ConfigureForRoom(SessionConfig config,
                                         std::weak_ptr<livekit::Room> room,
                                         ProjectionCallback onProjection,
                                         CommandRejectedCallback onCommandRejected) {
    post([config = std::move(config), room = std::move(room),
          onProjection = std::move(onProjection),
          onCommandRejected = std::move(onCommandRejected)](SessionController& self) mutable {
        self.ConfigureForRoomOnStrand(std::move(config), std::move(room),
                                      std::move(onProjection), std::move(onCommandRejected));
    });
}

void SessionController::SetCommandRejectedCallback(CommandRejectedCallback onCommandRejected) {
    post([onCommandRejected = std::move(onCommandRejected)](SessionController& self) mutable {
        if (self.retired_) return;
        self.onCommandRejected_ = std::move(onCommandRejected);
    });
}

void SessionController::ConfigureForRoomOnStrand(SessionConfig config,
                                                 std::weak_ptr<livekit::Room> room,
                                                 ProjectionCallback onProjection,
                                                 CommandRejectedCallback onCommandRejected) {
    auto transport = std::make_shared<RoomTransport>(std::move(room));
    auto send = [transport](std::string_view topic, std::string_view payload,
                            const std::vector<std::string>& destinations) {
        return transport->send(topic, payload, destinations);
    };
    ConfigureOnStrand(std::move(config), std::move(send),
                      std::move(onProjection), std::move(onCommandRejected));
}

void SessionController::ConfigureOnStrand(SessionConfig config,
                                          Runtime::Send send,
                                          ProjectionCallback onProjection,
                                          CommandRejectedCallback onCommandRejected) {
    if (retired_ || !acceptingData_ || config.documentId.empty() ||
        config.localIdentity.empty() || config.authorityIdentity.empty()) {
        return;
    }

    const auto now = nowMs();
    if (onProjection) {
        onProjection_ = std::move(onProjection);
    }
    if (onCommandRejected) {
        onCommandRejected_ = std::move(onCommandRejected);
    }
    if (runtime_) {
        currentAuthorityIdentity_ = config.authorityIdentity;
        runtime_->setAuthority(config.authorityIdentity, now);
        return;
    }
    if (config.tickInterval.count() > 0) {
        tickInterval_ = (std::max)(config.tickInterval, std::chrono::milliseconds(10));
    }

    currentAuthorityIdentity_ = config.authorityIdentity;
    RuntimeConfig runtimeConfig;
    runtimeConfig.documentId = std::move(config.documentId);
    runtimeConfig.localIdentity = std::move(config.localIdentity);
    runtimeConfig.authorityIdentity = currentAuthorityIdentity_;
    runtimeConfig.localIsAuthority = (runtimeConfig.localIdentity == currentAuthorityIdentity_);

    auto project = [weak = weak_from_this()](Projection value) {
        auto self = weak.lock();
        if (!self || self->retired_ || !self->acceptingData_ || !self->onProjection_) return;
        self->onProjection_(std::move(value));
    };

    runtime_ = std::make_unique<Runtime>(
        std::move(runtimeConfig), std::move(send), std::move(project));

    for (const auto& peer : config.initialPeers) {
        runtime_->observePeer(peer);
    }
    for (const auto& [identity, key] : peers_) {
        runtime_->observePeer({identity, key.native_room_generation, key.incarnation});
    }
    runtime_->start(now);
    for (const auto& [identity, key] : departures_) {
        if (identity == currentAuthorityIdentity_) {
            runtime_->peerLeft({identity, key.native_room_generation, key.incarnation});
        }
    }

    ++tickGeneration_;
    scheduleTickOnStrand();
}

void SessionController::SetAuthority(std::string authorityIdentity) {
    post([authorityIdentity = std::move(authorityIdentity)](SessionController& self) mutable {
        if (self.retired_ || !self.acceptingData_ || !self.runtime_ ||
            authorityIdentity.empty()) {
            return;
        }
        self.currentAuthorityIdentity_ = authorityIdentity;
        self.runtime_->setAuthority(std::move(authorityIdentity), self.nowMs());
    });
}

void SessionController::OnParticipantUpsert(const livekit::ParticipantKey& key,
                                            const livekit::ParticipantTicket& ticket) {
    if (!livekit::IsParticipantTicketActive(ticket, key)) return;
    post([key, ticket](SessionController& self) {
        if (self.retired_ || !self.acceptingData_ ||
            !livekit::IsParticipantTicketActive(ticket, key)) {
            return;
        }
        const std::string identity = PeerIdentityFor(key);
        self.peers_[identity] = key;
        self.departures_.erase(identity);
        if (self.runtime_) {
            self.runtime_->observePeer({identity, key.native_room_generation, key.incarnation});
        }
    });
}

void SessionController::OnParticipantDeparture(const livekit::ParticipantKey& key) {
    post([key](SessionController& self) {
        if (self.retired_) return;
        const std::string identity = PeerIdentityFor(key);
        const auto current = self.peers_.find(identity);
        if (current == self.peers_.end() || current->second == key) {
            self.peers_.erase(identity);
        }
        self.departures_[identity] = key;
        if (self.departures_.size() > kMaxTrackedDepartures) {
            self.departures_.erase(self.departures_.begin());
        }
        if (self.runtime_) {
            self.runtime_->peerLeft({identity, key.native_room_generation, key.incarnation});
        }
    });
}

void SessionController::OnDataReceived(std::string_view topic,
                                       std::string payload,
                                       const livekit::SenderContext& sender) {
    if (!isWhiteboardTopic(topic) || sender.origin == livekit::SenderOrigin::Server ||
        !livekit::IsParticipantTicketActive(sender.ticket, sender.key)) {
        return;
    }
    post([topicStr = std::string(topic), payload = std::move(payload),
          sender](SessionController& self) {
        if (self.retired_ || !self.acceptingData_ || !sender.encryptionCurrent() ||
            !livekit::IsParticipantTicketActive(sender.ticket, sender.key)) {
            return;
        }
        const PeerInstance peer{
            PeerIdentityFor(sender.key),
            sender.key.native_room_generation,
            sender.key.incarnation};
        self.peers_[peer.identity] = sender.key;
        self.departures_.erase(peer.identity);
        if (!self.runtime_) return;
        self.runtime_->observePeer(peer);
        self.runtime_->receive(topicStr, payload, peer, self.nowMs());
    });
}

void SessionController::OnTransportReady(bool ready) {
    post([ready](SessionController& self) {
        if (self.retired_ || !self.runtime_) return;
        self.runtime_->setTransportReady(ready, ready ? self.nowMs() : 0);
    });
}

void SessionController::OnEncryptionChanged() {
    post([](SessionController& self) {
        if (self.retired_ || !self.acceptingData_ || !self.runtime_) return;
        self.runtime_->encryptionChanged(self.nowMs());
    });
}

void SessionController::Propose(Command command) {
    const std::string rejectedId = command.id;
    const bool queued = post([command = std::move(command), rejectedId](SessionController& self) mutable {
        if (self.retired_) return;
        if (self.acceptingData_ && self.runtime_) {
            self.runtime_->propose(std::move(command), self.nowMs());
            return;
        }
        if (self.acceptingData_ && self.onCommandRejected_) {
            self.onCommandRejected_(rejectedId);
        }
    });
    if (!queued && onCommandRejected_) {
        // Gate already revoked: never emit callbacks after shutdown/retire.
    }
}

void SessionController::ImportImage(Asset asset,
                                    std::string commandId,
                                    std::string pageId,
                                    bool replaceCurrent) {
    post([asset = std::move(asset), commandId = std::move(commandId),
          pageId = std::move(pageId), replaceCurrent](SessionController& self) mutable {
        if (self.retired_ || !self.acceptingData_ || !self.runtime_) return;
        self.runtime_->importImage(
            std::move(asset), std::move(commandId), std::move(pageId),
            replaceCurrent, self.nowMs());
    });
}

void SessionController::SetLocked(bool locked) {
    post([locked](SessionController& self) {
        if (self.retired_ || !self.acceptingData_ || !self.runtime_) return;
        self.runtime_->setLocked(locked, self.nowMs());
    });
}

void SessionController::SetWriters(bool writersOpen, std::vector<std::string> writers) {
    post([writersOpen, writers = std::move(writers)](SessionController& self) mutable {
        if (self.retired_ || !self.acceptingData_ || !self.runtime_) return;
        self.runtime_->setWriters(writersOpen, std::move(writers), self.nowMs());
    });
}

void SessionController::SetAcceptingDataOnStrand(bool accepting) {
    acceptingData_ = accepting;
}

void SessionController::RetireOnStrand() {
    {
        std::lock_guard lock(gateMutex_);
        gateOpen_ = false;
    }
    if (retired_) return;
    retired_ = true;
    acceptingData_ = false;
    ++tickGeneration_;
    std::error_code ignored;
    tickTimer_.cancel(ignored);
    if (runtime_) {
        runtime_->retire();
        runtime_.reset();
    }
    onProjection_ = {};
    onCommandRejected_ = {};
    peers_.clear();
    departures_.clear();
}

void SessionController::Retire() {
    {
        std::lock_guard lock(gateMutex_);
        if (!gateOpen_) return;
        gateOpen_ = false;
    }
    asio::post(strand_, [weak = weak_from_this()] {
        if (auto self = weak.lock()) {
            self->RetireOnStrand();
        }
    });
}

bool SessionController::retired() const noexcept {
    std::lock_guard lock(gateMutex_);
    return !gateOpen_;
}

void SessionController::scheduleTickOnStrand() {
    if (retired_) return;
    const auto generation = tickGeneration_;
    tickTimer_.expires_after(tickInterval_);
    tickTimer_.async_wait([weak = weak_from_this(), generation](const std::error_code& error) {
        if (error) return;
        auto self = weak.lock();
        if (!self || self->retired_ || self->tickGeneration_ != generation || !self->runtime_) {
            return;
        }
        self->runtime_->tick(self->nowMs());
        self->scheduleTickOnStrand();
    });
}

void RoomWhiteboardListener::OnParticipantEvent(const livekit::ParticipantEvent& event) {
    auto controller = controller_.lock();
    if (!controller || controller->retired()) return;
    if (event.kind == livekit::ParticipantEventKind::DataReceived &&
        isWhiteboardTopic(event.topic)) {
        std::string payload(
            reinterpret_cast<const char*>(event.data.data()), event.data.size());
        controller->OnDataReceived(event.topic, std::move(payload), event.sender);
        return;
    }
    if (event.kind == livekit::ParticipantEventKind::Upsert) {
        controller->OnParticipantUpsert(event.participant.key, event.participant.ticket);
    } else if (event.kind == livekit::ParticipantEventKind::Departure) {
        controller->OnParticipantDeparture(event.participant.key);
    }
}

void RoomWhiteboardListener::OnDisconnected(livekit::RoomDisconnectReason, const std::string&) {
    if (auto controller = controller_.lock()) {
        controller->OnTransportReady(false);
    }
}

void RoomWhiteboardListener::OnReconnecting() {
    if (auto controller = controller_.lock()) {
        controller->OnTransportReady(false);
    }
}

void RoomWhiteboardListener::OnReconnected() {
    if (auto controller = controller_.lock()) {
        controller->OnTransportReady(true);
    }
}

} // namespace livekit::whiteboard
