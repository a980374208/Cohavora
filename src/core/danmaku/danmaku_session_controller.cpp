// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "core/danmaku/danmaku_session_controller.h"

#include "core/chat_attachment_core.h"
#include "core/participant_event.h"

#include <algorithm>
#include <utility>

namespace livekit::danmaku {
namespace {

constexpr std::uint64_t kReliableHighWaterBytes = 256u * 1024u;
constexpr std::uint64_t kLossyHighWaterBytes = 64u * 1024u;

std::int64_t DefaultEpochMsClock() {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

bool IsDanmakuTopic(std::string_view topic) noexcept {
    return topic == cohavora::danmaku::kTopicFire ||
           topic == cohavora::danmaku::kTopicPolicy;
}

bool IsChatTopic(std::string_view topic) noexcept {
    return topic == "chat" ||
           topic == "lk.chat" ||
           topic == "lk-chat-topic";
}

bool IsDanmakuRelevantTopic(std::string_view topic) noexcept {
    return IsDanmakuTopic(topic) || IsChatTopic(topic);
}

std::string ResolveTrustedSenderIdentity(const livekit::SenderContext& sender) {
    if (!sender.key.identity.empty()) {
        return sender.key.identity;
    }
    return sender.transport_identity;
}

std::string ResolveSenderDisplayName(
    const livekit::SenderContext& sender,
    std::string_view fallbackIdentity) {
    if (!sender.display_name.empty()) {
        return sender.display_name;
    }
    return std::string(fallbackIdentity);
}

bool SendViaRoom(
    const std::weak_ptr<livekit::Room>& weakRoom,
    std::string_view topic,
    std::string_view payload,
    bool reliable,
    const std::vector<std::string>& destinations) {
    if (!IsDanmakuTopic(topic) || payload.empty()) {
        return false;
    }
    const std::size_t maxBytes = (topic == cohavora::danmaku::kTopicFire)
        ? cohavora::danmaku::kMaxFirePacketBytes
        : cohavora::danmaku::kMaxPolicyPacketBytes;
    if (payload.size() > maxBytes) {
        return false;
    }
    const auto room = weakRoom.lock();
    if (!room || room->retired()) {
        return false;
    }
    const std::uint64_t highWater = reliable ? kReliableHighWaterBytes : kLossyHighWaterBytes;
    if (room->GetDataChannelBufferedAmount(reliable) > highWater) {
        return false;
    }

    livekit::proto::DataPacket packet;
    auto* user = packet.mutable_user();
    user->set_topic(topic.data(), topic.size());
    user->set_payload(payload.data(), payload.size());
    for (const auto& dest : destinations) {
        if (!dest.empty()) {
            user->add_destination_identities(dest);
            packet.add_destination_identities(dest);
        }
    }
    return room->PublishDataPacket(packet, reliable);
}

} // namespace

DanmakuSessionController::DanmakuSessionController(
    asio::any_io_executor strand,
    std::shared_ptr<void> executorLifetime,
    ClockFn clock)
    : executorLifetime_(std::move(executorLifetime)),
      strand_(std::move(strand)),
      clock_(clock ? std::move(clock) : ClockFn(&DefaultEpochMsClock)),
      tickTimer_(strand_) {}

DanmakuSessionController::~DanmakuSessionController() = default;

template <typename Fn>
bool DanmakuSessionController::post(Fn&& fn) {
    std::lock_guard lock(gateMutex_);
    if (!gateOpen_) {
        return false;
    }
    asio::post(strand_, [weak = weak_from_this(), f = std::forward<Fn>(fn)]() mutable {
        if (auto self = weak.lock()) {
            f(*self);
        }
    });
    return true;
}

std::int64_t DanmakuSessionController::nowMs() {
    const std::int64_t raw = clock_ ? clock_() : DefaultEpochMsClock();
    if (raw > lastNowMs_) {
        lastNowMs_ = raw;
    }
    return lastNowMs_;
}

bool DanmakuSessionController::isSenderAuthorityOnStrand(
    std::string_view senderIdentity) const noexcept {
    if (senderIdentity.empty()) {
        return false;
    }
    if (!hostIdentity_.empty() && senderIdentity == hostIdentity_) {
        return true;
    }
    return cohostIdentities_.find(senderIdentity) != cohostIdentities_.end();
}

void DanmakuSessionController::Configure(
    SessionConfig config,
    SendFn send,
    ItemLaunchedCallback onItemLaunched,
    PolicyChangedCallback onPolicyChanged) {
    post([config = std::move(config),
          send = std::move(send),
          onItemLaunched = std::move(onItemLaunched),
          onPolicyChanged = std::move(onPolicyChanged)](DanmakuSessionController& self) mutable {
        self.ConfigureOnStrand(
            std::move(config),
            std::move(send),
            std::move(onItemLaunched),
            std::move(onPolicyChanged));
    });
}

void DanmakuSessionController::ConfigureForRoom(
    SessionConfig config,
    std::weak_ptr<livekit::Room> room,
    ItemLaunchedCallback onItemLaunched,
    PolicyChangedCallback onPolicyChanged) {
    auto initialRoom = room.lock();
    auto send = [weakRoom = std::move(room)](
                    std::string_view topic,
                    std::string_view payload,
                    bool reliable,
                    const std::vector<std::string>& destinations) {
        return SendViaRoom(weakRoom, topic, payload, reliable, destinations);
    };
    if (initialRoom) {
        const auto connState = initialRoom->connection_state();
        if (connState == livekit::ConnectionState::Connected) {
            post([](DanmakuSessionController& self) {
                if (!self.retired_) {
                    self.transportReady_ = true;
                }
            });
        }
    }
    Configure(
        std::move(config),
        std::move(send),
        std::move(onItemLaunched),
        std::move(onPolicyChanged));
}

void DanmakuSessionController::ConfigureOnStrand(
    SessionConfig config,
    SendFn send,
    ItemLaunchedCallback onItemLaunched,
    PolicyChangedCallback onPolicyChanged) {
    if (retired_ || config.localIdentity.empty()) {
        return;
    }

    if (send) {
        send_ = std::move(send);
    }
    if (onItemLaunched) {
        onItemLaunched_ = std::move(onItemLaunched);
    }
    if (onPolicyChanged) {
        onPolicyChanged_ = std::move(onPolicyChanged);
    }
    if (config.tickInterval.count() > 0) {
        tickInterval_ = (std::max)(config.tickInterval, std::chrono::milliseconds(16));
    }

    hostIdentity_ = config.hostIdentity;
    cohostIdentities_.clear();
    for (auto& cid : config.cohostIdentities) {
        if (!cid.empty()) {
            cohostIdentities_.insert(std::move(cid));
        }
    }

    cohavora::danmaku::DanmakuRuntimeConfig rtCfg;
    rtCfg.local_identity = std::move(config.localIdentity);
    rtCfg.local_display_name = std::move(config.localDisplayName);
    rtCfg.host_identity = config.hostIdentity;
    rtCfg.local_is_host = config.localIsHost ||
        (!config.hostIdentity.empty() && config.hostIdentity == rtCfg.local_identity);
    rtCfg.local_is_cohost = config.localIsCohost;
    rtCfg.local_visible = config.localVisible;

    if (!runtime_) {
        runtime_ = std::make_unique<cohavora::danmaku::DanmakuRuntime>(std::move(rtCfg));
        if (config.viewport.width_px > 0 && config.viewport.height_px > 0) {
            runtime_->setViewport(config.viewport);
        }
    } else {
        runtime_->configure(std::move(rtCfg));
        if (config.viewport.width_px > 0 && config.viewport.height_px > 0) {
            runtime_->setViewport(config.viewport);
        }
    }

    if (onPolicyChanged_) {
        onPolicyChanged_(runtime_->policy());
    }

    if (transportReady_) {
        maybeSendDiscoverOnStrand(nowMs());
    }
}

void DanmakuSessionController::UpdateViewport(cohavora::danmaku::DanmakuViewport viewport) {
    post([viewport](DanmakuSessionController& self) {
        if (self.retired_ || !self.runtime_) {
            return;
        }
        self.runtime_->setViewport(viewport);
    });
}

bool DanmakuSessionController::Send(
    cohavora::danmaku::DanmakuSendInput input,
    SendResultCallback onDone) {
    return SendWithDetails(
        std::move(input),
        onDone
            ? SendDetailCallback(
                  [onDone = std::move(onDone)](
                      cohavora::danmaku::DanmakuSendStatus status,
                      std::int32_t retryAfterMs,
                      std::string /*itemId*/,
                      std::string /*sanitizedText*/) {
                      onDone(status, retryAfterMs);
                  })
            : SendDetailCallback{});
}

bool DanmakuSessionController::SendWithDetails(
    cohavora::danmaku::DanmakuSendInput input,
    SendDetailCallback onDone) {
    const bool posted = post([input = std::move(input),
                              onDone = std::move(onDone)](DanmakuSessionController& self) mutable {
        if (self.retired_ || !self.runtime_) {
            if (onDone) {
                onDone(cohavora::danmaku::DanmakuSendStatus::Retired, 0, {}, {});
            }
            return;
        }

        const std::int64_t now = self.nowMs();
        const auto res = self.runtime_->sendLocal(input, now);
        if (res.status == cohavora::danmaku::DanmakuSendStatus::Ok && res.wire_json.has_value()) {
            if (self.send_) {
                (void)self.send_(cohavora::danmaku::kTopicFire, *res.wire_json, false, {});
            }
            if (res.launched.has_value() && self.onItemLaunched_) {
                self.onItemLaunched_(*res.launched);
            }
            if (self.runtime_->pendingQueueCount() > 0) {
                self.ensureTickScheduledOnStrand();
            }
        }
        if (onDone) {
            onDone(res.status, res.retry_after_ms, res.item_id, res.sanitized_text);
        }
    });
    return posted;
}

void DanmakuSessionController::OnLocalPublicChat(std::string messageId, std::string text) {
    if (text.empty()) {
        return;
    }
    post([messageId = std::move(messageId), text = std::move(text)](DanmakuSessionController& self) {
        if (self.retired_ || !self.runtime_) {
            return;
        }
        const auto res = self.runtime_->onChatMessage(
            self.runtime_->localIdentity(),
            self.runtime_->localDisplayName(),
            self.runtime_->localIsAuthority(),
            messageId,
            text,
            self.nowMs(),
            true);
        if (res.launched.has_value() && self.onItemLaunched_) {
            self.onItemLaunched_(*res.launched);
        }
        if (self.runtime_->pendingQueueCount() > 0) {
            self.ensureTickScheduledOnStrand();
        }
    });
}

void DanmakuSessionController::SetPolicy(bool enabled, bool hostOnly) {
    post([enabled, hostOnly](DanmakuSessionController& self) {
        if (self.retired_ || !self.runtime_) {
            return;
        }
        const auto wire = self.runtime_->setPolicy(enabled, hostOnly);
        if (wire.has_value()) {
            if (self.send_) {
                (void)self.send_(cohavora::danmaku::kTopicPolicy, *wire, true, {});
            }
            if (self.onPolicyChanged_) {
                self.onPolicyChanged_(self.runtime_->policy());
            }
        }
    });
}

void DanmakuSessionController::SetLocalVisible(bool visible) {
    post([visible](DanmakuSessionController& self) {
        if (self.retired_ || !self.runtime_) {
            return;
        }
        self.runtime_->setLocalVisible(visible);
        if (!visible) {
            self.stopTickOnStrand();
        }
    });
}

void DanmakuSessionController::SetAuthority(
    std::string hostIdentity,
    bool localIsCohost,
    std::vector<std::string> cohostIdentities) {
    post([hostIdentity = std::move(hostIdentity),
          localIsCohost,
          cohostIdentities = std::move(cohostIdentities)](DanmakuSessionController& self) mutable {
        if (self.retired_ || !self.runtime_) {
            return;
        }
        const std::uint64_t prevEpoch = self.runtime_->policy().epoch;
        self.hostIdentity_ = hostIdentity;
        self.cohostIdentities_.clear();
        for (auto& cid : cohostIdentities) {
            if (!cid.empty()) {
                self.cohostIdentities_.insert(std::move(cid));
            }
        }
        self.runtime_->setAuthority(std::move(hostIdentity), localIsCohost);
        if (self.runtime_->policy().epoch != prevEpoch) {
            self.broadcastCurrentPolicyOnStrand();
            if (self.onPolicyChanged_) {
                self.onPolicyChanged_(self.runtime_->policy());
            }
        } else if (self.transportReady_) {
            self.maybeSendDiscoverOnStrand(self.nowMs());
        }
    });
}

void DanmakuSessionController::OnDataReceived(
    std::string_view topic,
    std::string payload,
    const livekit::SenderContext& sender) {
    if (!IsDanmakuRelevantTopic(topic) ||
        sender.origin == livekit::SenderOrigin::Server ||
        !livekit::IsParticipantTicketActive(sender.ticket, sender.key)) {
        return;
    }
    post([topicStr = std::string(topic),
          payload = std::move(payload),
          sender](DanmakuSessionController& self) {
        if (self.retired_ || !self.runtime_ ||
            !sender.encryptionCurrent() ||
            !livekit::IsParticipantTicketActive(sender.ticket, sender.key)) {
            return;
        }
        const std::string senderIdentity = ResolveTrustedSenderIdentity(sender);
        if (senderIdentity.empty()) {
            return;
        }
        const bool senderIsAuth = self.isSenderAuthorityOnStrand(senderIdentity);
        const std::int64_t now = self.nowMs();

        if (topicStr == cohavora::danmaku::kTopicFire) {
            const std::string senderName = ResolveSenderDisplayName(sender, senderIdentity);
            const auto res = self.runtime_->onInboundFire(
                senderIdentity, senderName, senderIsAuth, payload, now);
            if (res.launched.has_value() && self.onItemLaunched_) {
                self.onItemLaunched_(*res.launched);
            }
            if (self.runtime_->pendingQueueCount() > 0) {
                self.ensureTickScheduledOnStrand();
            }
            return;
        }

        if (topicStr == cohavora::danmaku::kTopicPolicy) {
            const auto res = self.runtime_->onInboundPolicy(
                senderIdentity, senderIsAuth, payload, now);
            if (res.reply_policy_json.has_value() && self.send_) {
                (void)self.send_(
                    cohavora::danmaku::kTopicPolicy,
                    *res.reply_policy_json,
                    true,
                    {senderIdentity});
            }
            if (res.policy_changed && self.onPolicyChanged_) {
                self.onPolicyChanged_(res.policy);
            }
            return;
        }

        if (IsChatTopic(topicStr)) {
            if (senderIdentity == self.runtime_->localIdentity()) {
                return;
            }
            const auto parsed = cohavora::chat::ParseChatPacket(
                payload, self.runtime_->localIdentity());
            const bool isPublicChat =
                (parsed.kind == cohavora::chat::ChatPacketKind::ChatText &&
                 !parsed.is_private &&
                 parsed.to_identity.empty() &&
                 !parsed.text.empty()) ||
                (parsed.kind == cohavora::chat::ChatPacketKind::PlainText &&
                 !parsed.text.empty());
            if (!isPublicChat) {
                return;
            }
            const std::string senderName = ResolveSenderDisplayName(sender, senderIdentity);
            const auto res = self.runtime_->onChatMessage(
                senderIdentity,
                senderName,
                senderIsAuth,
                parsed.message_id,
                parsed.text,
                now,
                false);
            if (res.launched.has_value() && self.onItemLaunched_) {
                self.onItemLaunched_(*res.launched);
            }
            if (self.runtime_->pendingQueueCount() > 0) {
                self.ensureTickScheduledOnStrand();
            }
        }
    });
}

void DanmakuSessionController::OnTransportReady(bool ready) {
    post([ready](DanmakuSessionController& self) {
        if (self.retired_) {
            return;
        }
        self.transportReady_ = ready;
        if (ready && self.runtime_) {
            self.maybeSendDiscoverOnStrand(self.nowMs());
        }
    });
}

void DanmakuSessionController::maybeSendDiscoverOnStrand(std::int64_t now) {
    if (!runtime_ || !send_) {
        return;
    }
    const auto discover = runtime_->buildDiscoverPacket(now);
    if (!discover.has_value()) {
        return;
    }
    std::vector<std::string> destinations;
    if (!hostIdentity_.empty()) {
        destinations.push_back(hostIdentity_);
    }
    (void)send_(cohavora::danmaku::kTopicPolicy, *discover, true, destinations);
}

void DanmakuSessionController::broadcastCurrentPolicyOnStrand() {
    if (!runtime_ || !send_) {
        return;
    }
    const auto& pol = runtime_->policy();
    cohavora::danmaku::DanmakuPolicyPacket pkt;
    pkt.version = cohavora::danmaku::kProtocolVersion;
    pkt.discover = false;
    pkt.epoch = pol.epoch;
    pkt.rev = pol.rev;
    pkt.enabled = pol.enabled;
    pkt.host_only = pol.host_only;
    if (const auto encoded = cohavora::danmaku::EncodeDanmakuPolicy(pkt); encoded.has_value()) {
        (void)send_(cohavora::danmaku::kTopicPolicy, *encoded, true, {});
    }
}

void DanmakuSessionController::ensureTickScheduledOnStrand() {
    if (retired_ || tickScheduled_ || !runtime_) {
        return;
    }
    tickScheduled_ = true;
    const auto generation = ++tickGeneration_;
    tickTimer_.expires_after(tickInterval_);
    tickTimer_.async_wait([weak = weak_from_this(), generation](const std::error_code& ec) {
        if (ec) {
            return;
        }
        auto self = weak.lock();
        if (!self || self->retired_ || self->tickGeneration_ != generation || !self->runtime_) {
            return;
        }
        self->tickScheduled_ = false;
        const auto launched = self->runtime_->tick(self->nowMs());
        if (self->onItemLaunched_) {
            for (const auto& item : launched) {
                self->onItemLaunched_(item);
            }
        }
        if (self->runtime_->pendingQueueCount() > 0 && self->runtime_->localVisible()) {
            self->ensureTickScheduledOnStrand();
        }
    });
}

void DanmakuSessionController::stopTickOnStrand() {
    ++tickGeneration_;
    tickScheduled_ = false;
    std::error_code ignored;
    tickTimer_.cancel(ignored);
}

void DanmakuSessionController::RetireOnStrand() {
    {
        std::lock_guard lock(gateMutex_);
        gateOpen_ = false;
    }
    if (retired_) {
        return;
    }
    retired_ = true;
    transportReady_ = false;
    stopTickOnStrand();
    if (runtime_) {
        runtime_->retire();
        runtime_.reset();
    }
    send_ = {};
    onItemLaunched_ = {};
    onPolicyChanged_ = {};
    hostIdentity_.clear();
    cohostIdentities_.clear();
}

void DanmakuSessionController::Retire() {
    {
        std::lock_guard lock(gateMutex_);
        if (!gateOpen_) {
            return;
        }
        gateOpen_ = false;
    }
    asio::post(strand_, [weak = weak_from_this()]() {
        if (auto self = weak.lock()) {
            self->RetireOnStrand();
        }
    });
}

bool DanmakuSessionController::retired() const noexcept {
    std::lock_guard lock(gateMutex_);
    return !gateOpen_;
}

void RoomDanmakuListener::OnParticipantEvent(const livekit::ParticipantEvent& event) {
    auto controller = controller_.lock();
    if (!controller || controller->retired()) {
        return;
    }
    if (event.kind == livekit::ParticipantEventKind::DataReceived &&
        IsDanmakuRelevantTopic(event.topic)) {
        std::string payload(
            reinterpret_cast<const char*>(event.data.data()), event.data.size());
        controller->OnDataReceived(event.topic, std::move(payload), event.sender);
    }
}

void RoomDanmakuListener::OnConnected() {
    if (auto controller = controller_.lock()) {
        controller->OnTransportReady(true);
    }
}

void RoomDanmakuListener::OnReconnected() {
    if (auto controller = controller_.lock()) {
        controller->OnTransportReady(true);
    }
}

void RoomDanmakuListener::OnDisconnected(livekit::RoomDisconnectReason, const std::string&) {
    if (auto controller = controller_.lock()) {
        controller->OnTransportReady(false);
    }
}

void RoomDanmakuListener::OnReconnecting() {
    if (auto controller = controller_.lock()) {
        controller->OnTransportReady(false);
    }
}

} // namespace livekit::danmaku
