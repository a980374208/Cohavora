// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "core/poll/poll_session_controller.h"

#include "core/participant_event.h"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace livekit::poll {
namespace {

constexpr std::uint64_t kReliableHighWaterBytes = 256u * 1024u;
constexpr double kDefaultRpcTimeoutSec = 10.0;
constexpr std::chrono::milliseconds kCoalescePollInterval{50};
constexpr std::chrono::milliseconds kDeadlineWatchInterval{250};

std::int64_t DefaultEpochMsClock() {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

bool IsPollTopic(std::string_view topic) noexcept {
    return topic == cohavora::poll::kTopicState ||
           topic == cohavora::poll::kTopicDiscover;
}

std::string ResolveTrustedSenderIdentity(const livekit::SenderContext& sender) {
    if (!sender.key.identity.empty()) {
        return sender.key.identity;
    }
    return sender.transport_identity;
}

std::string MakeCastRequestId(std::uint64_t seq, std::int64_t nowMs) {
    char buf[48];
    const auto ts = static_cast<unsigned long long>(nowMs >= 0 ? (nowMs & 0xFFFFFFLL) : 0LL);
    const int n = std::snprintf(
        buf,
        sizeof(buf),
        "pcast_%llu_%llx",
        static_cast<unsigned long long>(seq),
        ts);
    if (n <= 0) {
        return "pcast_0";
    }
    return std::string(buf, static_cast<std::size_t>(n));
}

bool SendTopicViaRoom(
    const std::weak_ptr<livekit::Room>& weakRoom,
    std::string_view topic,
    std::string_view payload,
    const std::vector<std::string>& destinations) {
    if (!IsPollTopic(topic) || payload.empty()) {
        return false;
    }
    const std::size_t maxBytes = (topic == cohavora::poll::kTopicState)
        ? cohavora::poll::kMaxStatePacketBytes
        : cohavora::poll::kMaxDiscoverPacketBytes;
    if (payload.size() > maxBytes) {
        return false;
    }
    const auto room = weakRoom.lock();
    if (!room || room->retired()) {
        return false;
    }
    if (room->GetDataChannelBufferedAmount(true) > kReliableHighWaterBytes) {
        return false;
    }

    livekit::proto::DataPacket packet;
    auto* user = packet.mutable_user();
    user->set_topic(topic.data(), topic.size());
    user->set_payload(payload.data(), payload.size());
    for (const auto& dest : destinations) {
        if (!dest.empty()) {
            packet.add_destination_identities(dest);
        }
    }
    return room->PublishDataPacket(packet, true);
}

struct PendingRpcBridge {
    std::function<void(std::optional<std::string>)> complete;

    ~PendingRpcBridge() {
        if (complete) {
            auto fn = std::move(complete);
            complete = {};
            fn(std::nullopt);
        }
    }

    void Finish(std::optional<std::string> res) {
        if (complete) {
            auto fn = std::move(complete);
            complete = {};
            fn(std::move(res));
        }
    }
};

} // namespace

PollSessionController::PollSessionController(
    asio::any_io_executor strand,
    std::shared_ptr<void> executorLifetime,
    ClockFn clock)
    : executorLifetime_(std::move(executorLifetime)),
      strand_(std::move(strand)),
      clock_(clock ? std::move(clock) : ClockFn(&DefaultEpochMsClock)),
      tickTimer_(strand_) {}

PollSessionController::~PollSessionController() = default;

template <typename Fn>
bool PollSessionController::post(Fn&& fn) {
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

std::int64_t PollSessionController::nowMs() {
    const std::int64_t raw = clock_ ? clock_() : DefaultEpochMsClock();
    if (raw > lastNowMs_) {
        lastNowMs_ = raw;
    }
    return lastNowMs_;
}

bool PollSessionController::isCallerCohostOnStrand(
    std::string_view callerIdentity) const noexcept {
    if (callerIdentity.empty()) {
        return false;
    }
    return cohostIdentities_.find(callerIdentity) != cohostIdentities_.end();
}

void PollSessionController::Configure(
    SessionConfig config,
    SendTopicFn sendTopic,
    PerformRpcFn performRpc,
    StateJsonCallback onStateJson,
    AuthorityChangedCallback onAuthorityChanged) {
    post([config = std::move(config),
          sendTopic = std::move(sendTopic),
          performRpc = std::move(performRpc),
          onStateJson = std::move(onStateJson),
          onAuthorityChanged = std::move(onAuthorityChanged)](PollSessionController& self) mutable {
        self.ConfigureOnStrand(
            std::move(config),
            std::move(sendTopic),
            std::move(performRpc),
            std::move(onStateJson),
            std::move(onAuthorityChanged));
    });
}

void PollSessionController::ConfigureForRoom(
    SessionConfig config,
    std::weak_ptr<livekit::Room> room,
    StateJsonCallback onStateJson,
    AuthorityChangedCallback onAuthorityChanged) {
    post([room](PollSessionController& self) {
        self.boundRoom_ = room;
    });
    auto sendTopic = [weakRoom = room](
                         std::string_view topic,
                         std::string_view payload,
                         const std::vector<std::string>& destinations) {
        return SendTopicViaRoom(weakRoom, topic, payload, destinations);
    };
    auto performRpc = [weakRoom = room, strand = strand_](
                          std::string destinationIdentity,
                          std::string method,
                          std::string payload,
                          double timeoutSec,
                          RpcCallResultFn onDone) {
        const auto lockedRoom = weakRoom.lock();
        if (!lockedRoom || lockedRoom->retired()) {
            if (onDone) {
                onDone(false, false, {}, "room_unavailable");
            }
            return;
        }
        const auto local = lockedRoom->local_participant();
        if (!local) {
            if (onDone) {
                onDone(false, false, {}, "local_participant_unavailable");
            }
            return;
        }
        asio::co_spawn(
            strand,
            [weakRoom,
             dest = std::move(destinationIdentity),
             method = std::move(method),
             payload = std::move(payload),
             timeoutSec,
             onDone = std::move(onDone)]() mutable -> asio::awaitable<void> {
                const auto currentRoom = weakRoom.lock();
                if (!currentRoom || currentRoom->retired()) {
                    if (onDone) {
                        onDone(false, false, {}, "room_retired");
                    }
                    co_return;
                }
                const auto currentLocal = currentRoom->local_participant();
                if (!currentLocal) {
                    if (onDone) {
                        onDone(false, false, {}, "local_participant_unavailable");
                    }
                    co_return;
                }
                try {
                    std::string resp = co_await currentLocal->performRpc(
                        dest, method, payload, timeoutSec);
                    if (onDone) {
                        onDone(true, false, std::move(resp), "ok");
                    }
                } catch (const livekit::RpcError& err) {
                    const bool timedOut =
                        err.code() == livekit::RpcErrorCode::TIMEOUT ||
                        err.code() == livekit::RpcErrorCode::CONNECTION_TIMEOUT;
                    if (onDone) {
                        onDone(false, timedOut, {}, err.message());
                    }
                } catch (...) {
                    if (onDone) {
                        onDone(false, false, {}, "rpc_failed");
                    }
                }
            },
            asio::detached);
    };

    if (auto lockedRoom = room.lock()) {
        if (lockedRoom->connection_state() == livekit::ConnectionState::Connected) {
            post([](PollSessionController& self) {
                if (!self.retired_) {
                    self.transportReady_ = true;
                }
            });
        }
    }

    Configure(
        std::move(config),
        std::move(sendTopic),
        std::move(performRpc),
        std::move(onStateJson),
        std::move(onAuthorityChanged));
}

void PollSessionController::ConfigureOnStrand(
    SessionConfig config,
    SendTopicFn sendTopic,
    PerformRpcFn performRpc,
    StateJsonCallback onStateJson,
    AuthorityChangedCallback onAuthorityChanged) {
    if (retired_ || config.localIdentity.empty()) {
        return;
    }

    if (sendTopic) {
        sendTopic_ = std::move(sendTopic);
    }
    if (performRpc) {
        performRpc_ = std::move(performRpc);
    }
    if (onStateJson) {
        onStateJson_ = std::move(onStateJson);
    }
    if (onAuthorityChanged) {
        onAuthorityChanged_ = std::move(onAuthorityChanged);
    }

    cohostIdentities_.clear();
    for (auto& cid : config.cohostIdentities) {
        if (!cid.empty()) {
            cohostIdentities_.insert(std::move(cid));
        }
    }

    ++authorityBinding_;
    localIdentity_ = config.localIdentity;
    cohavora::poll::PollRuntimeConfig rtCfg;
    rtCfg.room_sid = std::move(config.roomSid);
    rtCfg.local_identity = std::move(config.localIdentity);
    rtCfg.host_identity = std::move(config.hostIdentity);
    rtCfg.local_is_host = config.localIsHost ||
        (!rtCfg.host_identity.empty() && rtCfg.host_identity == rtCfg.local_identity);
    rtCfg.local_is_cohost = config.localIsCohost;

    if (!runtime_) {
        runtime_ = std::make_unique<cohavora::poll::PollRuntime>(std::move(rtCfg));
    } else {
        const auto transition = runtime_->configure(std::move(rtCfg), nowMs());
        sendHandoverOnStrand(transition);
    }

    registerRoomRpcHandlersOnStrand();
    emitLocalStateOnStrand();
    if (onAuthorityChanged_) {
        onAuthorityChanged_(runtime_->hostIdentity(), runtime_->localIsAuthority());
    }

    if (transportReady_ && !runtime_->localIsPrimaryHost()) {
        syncOrDiscoverOnStrand(nowMs());
    }
    flushOrScheduleTickOnStrand();
}

void PollSessionController::registerRoomRpcHandlersOnStrand() {
    const auto room = boundRoom_.lock();
    if (!room || room->retired()) {
        return;
    }
    const auto local = room->local_participant();
    if (!local) {
        return;
    }

    auto makeHandler = [weak = weak_from_this()](std::string method) -> livekit::RpcHandler {
        return [weak, method = std::move(method)](const livekit::RpcInvocationData& inv)
                   -> asio::awaitable<std::string> {
            auto self = weak.lock();
            if (!self || self->retired()) {
                throw livekit::RpcError(livekit::RpcErrorCode::REJECTED, "poll_retired");
            }
            co_return co_await self->HandleInboundRpc(method, inv);
        };
    };

    local->registerRpcMethod(
        std::string(cohavora::poll::kRpcCast),
        makeHandler(std::string(cohavora::poll::kRpcCast)));
    local->registerRpcMethod(
        std::string(cohavora::poll::kRpcManage),
        makeHandler(std::string(cohavora::poll::kRpcManage)));
    local->registerRpcMethod(
        std::string(cohavora::poll::kRpcSync),
        makeHandler(std::string(cohavora::poll::kRpcSync)));
    rpcRegistered_ = true;
}

void PollSessionController::unregisterRoomRpcHandlersOnStrand() {
    if (!rpcRegistered_) {
        return;
    }
    rpcRegistered_ = false;
    if (const auto room = boundRoom_.lock()) {
        if (const auto local = room->local_participant()) {
            local->unregisterRpcMethod(std::string(cohavora::poll::kRpcCast));
            local->unregisterRpcMethod(std::string(cohavora::poll::kRpcManage));
            local->unregisterRpcMethod(std::string(cohavora::poll::kRpcSync));
        }
    }
}

asio::awaitable<std::string> PollSessionController::HandleInboundRpc(
    std::string method,
    livekit::RpcInvocationData invocation) {
    auto res = co_await asio::async_initiate<
        decltype(asio::use_awaitable),
        void(std::optional<std::string>)>(
        [self = shared_from_this(),
         method = std::move(method),
         invocation = std::move(invocation)](auto handler) mutable {
            auto handler_ptr = std::make_shared<std::decay_t<decltype(handler)>>(std::move(handler));
            auto bridge = std::make_shared<PendingRpcBridge>();
            bridge->complete = [handler_ptr](std::optional<std::string> out) mutable {
                (*handler_ptr)(std::move(out));
            };

            const bool posted = self->post([bridge,
                                            method = std::move(method),
                                            invocation = std::move(invocation)](
                                               PollSessionController& ctrl) mutable {
                if (ctrl.retired_ || !ctrl.runtime_) {
                    bridge->Finish(std::nullopt);
                    return;
                }
                const std::int64_t now = ctrl.nowMs();
                if (method == cohavora::poll::kRpcCast) {
                    const std::uint64_t prevRev = ctrl.runtime_->roomRevision();
                    std::string out = ctrl.runtime_->handleCastRpc(
                        invocation.caller_identity, invocation.payload, now);
                    if (ctrl.runtime_->roomRevision() != prevRev) {
                        ctrl.pendingCoalescedBroadcast_ = true;
                        ctrl.flushOrScheduleTickOnStrand();
                    }
                    bridge->Finish(std::move(out));
                    return;
                }

                if (method == cohavora::poll::kRpcManage) {
                    const std::uint64_t prevRev = ctrl.runtime_->roomRevision();
                    const bool isCohost =
                        ctrl.isCallerCohostOnStrand(invocation.caller_identity);
                    const bool wasPending = ctrl.runtime_->handoverPending();
                    std::string out = ctrl.runtime_->handleManageRpc(
                        invocation.caller_identity, isCohost, invocation.payload, now);
                    if (wasPending && !ctrl.runtime_->handoverPending() && ctrl.onAuthorityChanged_) {
                        ctrl.onAuthorityChanged_(ctrl.runtime_->hostIdentity(), ctrl.runtime_->localIsAuthority());
                    }
                    if (ctrl.runtime_->roomRevision() != prevRev) {
                        ctrl.pendingCoalescedBroadcast_ = true;
                        ctrl.flushOrScheduleTickOnStrand();
                    }
                    bridge->Finish(std::move(out));
                    return;
                }

                if (method == cohavora::poll::kRpcSync) {
                    const bool isCohost =
                        ctrl.isCallerCohostOnStrand(invocation.caller_identity);
                    auto out = ctrl.runtime_->handleSyncRpc(
                        invocation.caller_identity, isCohost, invocation.payload, now);
                    bridge->Finish(std::move(out));
                    return;
                }

                bridge->Finish(std::nullopt);
            });

            if (!posted) {
                bridge->Finish(std::nullopt);
            }
        },
        asio::use_awaitable);

    if (!res.has_value()) {
        throw livekit::RpcError(livekit::RpcErrorCode::REJECTED, "not_poll_authority");
    }
    co_return *res;
}

void PollSessionController::sendHandoverOnStrand(
    const cohavora::poll::PollAuthorityTransition &transition) {
    const auto targetNewHost = runtime_->hostIdentity();
    if (transition.handover_manage_rpc_json.has_value() &&
        !targetNewHost.empty() &&
        performRpc_) {
        performRpc_(
            targetNewHost,
            std::string(cohavora::poll::kRpcManage),
            *transition.handover_manage_rpc_json,
            kDefaultRpcTimeoutSec,
            [weak = weak_from_this(), binding = authorityBinding_, targetNewHost,
             snapshot = *transition.handover_manage_rpc_json](
                    bool ok, bool timedOut, std::string, std::string) mutable {
                // The receiver consumes the old authority exactly once. A lost
                // response may be retried once, only within the same binding.
                if (ok || !timedOut) return;
                if (auto ctrl = weak.lock()) {
                    ctrl->post([binding, targetNewHost, snapshot = std::move(snapshot)](
                                   PollSessionController& current) mutable {
                        if (current.retired_ || !current.runtime_ || !current.performRpc_ ||
                            current.authorityBinding_ != binding ||
                            current.runtime_->hostIdentity() != targetNewHost) return;
                        current.performRpc_(targetNewHost, std::string(cohavora::poll::kRpcManage),
                            std::move(snapshot), kDefaultRpcTimeoutSec,
                            [](bool, bool, std::string, std::string) {});
                    });
                }
            });
    }
}

void PollSessionController::SetAuthority(
    std::string hostIdentity,
    bool localIsCohost,
    std::vector<std::string> cohostIdentities) {
    post([hostIdentity = std::move(hostIdentity),
          localIsCohost,
          cohostIdentities = std::move(cohostIdentities)](PollSessionController& self) mutable {
        if (self.retired_ || !self.runtime_) {
            return;
        }
        self.cohostIdentities_.clear();
        for (auto& cid : cohostIdentities) {
            if (!cid.empty()) {
                self.cohostIdentities_.insert(std::move(cid));
            }
        }

        const std::string targetNewHost = hostIdentity;
        if (targetNewHost != self.runtime_->hostIdentity()) ++self.authorityBinding_;
        const auto transition = self.runtime_->setAuthority(
            std::move(hostIdentity), localIsCohost, self.nowMs());

        self.sendHandoverOnStrand(transition);

        if (self.runtime_->localIsPrimaryHost()) {
            self.registerRoomRpcHandlersOnStrand();
            self.pendingCoalescedBroadcast_ = true;
            self.flushOrScheduleTickOnStrand();
        } else {
            self.pendingCoalescedBroadcast_ = false;
            self.stopTickOnStrand();
            if (self.transportReady_) {
                self.syncOrDiscoverOnStrand(self.nowMs());
            }
        }

        if (self.onAuthorityChanged_) {
            self.onAuthorityChanged_(
                self.runtime_->hostIdentity(), transition.local_is_authority);
        }
        self.emitLocalStateOnStrand();
    });
}

bool PollSessionController::CreatePoll(
    std::string createSpecJson,
    ActionDoneCallback onDone) {
    return post([createSpecJson = std::move(createSpecJson),
                 onDone = std::move(onDone)](PollSessionController& self) mutable {
        PollActionOutcome outcome;
        if (self.retired_ || !self.runtime_) {
            outcome.errorCode = "retired";
            outcome.safeDetail = "poll_retired";
            if (onDone) onDone(std::move(outcome));
            return;
        }

        std::string parseErr;
        auto spec = cohavora::poll::ParsePollCreateSpecJson(createSpecJson, &parseErr);
        if (!spec.has_value()) {
            outcome.errorCode = parseErr.empty() ? "invalid_spec" : parseErr;
            outcome.safeDetail = outcome.errorCode;
            if (onDone) onDone(std::move(outcome));
            return;
        }

        const std::int64_t now = self.nowMs();
        if (self.runtime_->localIsPrimaryHost()) {
            const auto res = self.runtime_->createPoll(
                std::move(*spec),
                self.localIdentity_,
                true,
                now);
            outcome.ok = res.ok;
            outcome.errorCode = res.error_code;
            outcome.pollId = res.poll_id;
            outcome.revision = res.revision;
            outcome.safeDetail = res.ok ? "ok" : res.error_code;
            if (res.ok) {
                self.pendingCoalescedBroadcast_ = true;
                self.flushOrScheduleTickOnStrand();
            }
            if (onDone) onDone(std::move(outcome));
            return;
        }

        if (!self.runtime_->localIsAuthority() ||
            self.runtime_->hostIdentity().empty() ||
            !self.performRpc_) {
            outcome.errorCode = "unauthorized";
            outcome.safeDetail = "unauthorized";
            if (onDone) onDone(std::move(outcome));
            return;
        }

        cohavora::poll::PollManageRpcRequest req;
        req.version = cohavora::poll::kProtocolVersion;
        req.action = "create";
        req.create_spec = std::move(*spec);
        const auto wire = cohavora::poll::EncodeManageRpcRequest(req);
        if (!wire.has_value()) {
            outcome.errorCode = "payload_too_large";
            outcome.safeDetail = "payload_too_large";
            if (onDone) onDone(std::move(outcome));
            return;
        }

        self.performRpc_(
            self.runtime_->hostIdentity(),
            std::string(cohavora::poll::kRpcManage),
            *wire,
            kDefaultRpcTimeoutSec,
            [weak = self.weak_from_this(),
             onDone = std::move(onDone)](bool rpcOk, bool timedOut, std::string respJson, std::string detail) mutable {
                PollActionOutcome out;
                auto locked = weak.lock();
                if (!locked || locked->retired_) {
                    out.errorCode = "retired";
                    out.safeDetail = "poll_retired";
                    if (onDone) onDone(std::move(out));
                    return;
                }
                if (!rpcOk) {
                    out.rpcFailed = true;
                    out.timedOut = timedOut;
                    out.errorCode = timedOut ? "timeout" : "rpc_failed";
                    out.safeDetail = std::move(detail);
                    if (onDone) onDone(std::move(out));
                    return;
                }
                const auto parsed = cohavora::poll::DecodeManageRpcResponse(respJson);
                if (!parsed.has_value()) {
                    out.errorCode = "invalid_response";
                    out.safeDetail = "invalid_response";
                    if (onDone) onDone(std::move(out));
                    return;
                }
                out.ok = parsed->ok;
                out.errorCode = parsed->error_code;
                out.pollId = parsed->poll_id;
                out.revision = parsed->revision;
                out.safeDetail = parsed->ok ? "ok" : parsed->error_code;
                if (onDone) onDone(std::move(out));
            });
    });
}

bool PollSessionController::CastVote(
    std::string pollId,
    std::vector<std::int32_t> optionIndices,
    ActionDoneCallback onDone) {
    return post([pollId = std::move(pollId),
                 optionIndices = std::move(optionIndices),
                 onDone = std::move(onDone)](PollSessionController& self) mutable {
        PollActionOutcome outcome;
        outcome.pollId = pollId;
        if (self.retired_ || !self.runtime_) {
            outcome.errorCode = "retired";
            outcome.safeDetail = "poll_retired";
            if (onDone) onDone(std::move(outcome));
            return;
        }

        const std::int64_t now = self.nowMs();
        const std::string reqId = MakeCastRequestId(++self.localReqSeq_, now);

        if (self.runtime_->localIsPrimaryHost()) {
            const auto res = self.runtime_->castVote(
                pollId, optionIndices, reqId, self.localIdentity_, now);
            outcome.ok = res.ok;
            outcome.errorCode = res.error_code;
            outcome.pollId = res.poll_id;
            outcome.revision = res.revision;
            outcome.safeDetail = res.ok ? "ok" : res.error_code;
            if (res.ok) {
                self.emitLocalStateOnStrand();
                self.pendingCoalescedBroadcast_ = true;
                self.flushOrScheduleTickOnStrand();
            }
            if (onDone) onDone(std::move(outcome));
            return;
        }

        if (self.runtime_->hostIdentity().empty() || !self.performRpc_) {
            outcome.errorCode = "host_unavailable";
            outcome.safeDetail = "host_unavailable";
            if (onDone) onDone(std::move(outcome));
            return;
        }

        cohavora::poll::PollCastRpcRequest req;
        req.version = cohavora::poll::kProtocolVersion;
        req.poll_id = pollId;
        req.option_indices = std::move(optionIndices);
        req.req_id = reqId;
        const auto wire = cohavora::poll::EncodeCastRpcRequest(req);
        if (!wire.has_value()) {
            outcome.errorCode = "invalid_argument";
            outcome.safeDetail = "invalid_argument";
            if (onDone) onDone(std::move(outcome));
            return;
        }

        self.performRpc_(
            self.runtime_->hostIdentity(),
            std::string(cohavora::poll::kRpcCast),
            *wire,
            kDefaultRpcTimeoutSec,
            [weak = self.weak_from_this(),
             pollId,
             onDone = std::move(onDone)](bool rpcOk, bool timedOut, std::string respJson, std::string detail) mutable {
                PollActionOutcome out;
                out.pollId = pollId;
                auto locked = weak.lock();
                if (!locked || locked->retired_ || !locked->runtime_) {
                    out.errorCode = "retired";
                    out.safeDetail = "poll_retired";
                    if (onDone) onDone(std::move(out));
                    return;
                }
                if (!rpcOk) {
                    out.rpcFailed = true;
                    out.timedOut = timedOut;
                    out.errorCode = timedOut ? "timeout" : "rpc_failed";
                    out.safeDetail = std::move(detail);
                    if (onDone) onDone(std::move(out));
                    return;
                }
                const auto parsed = cohavora::poll::DecodeCastRpcResponse(respJson);
                if (!parsed.has_value()) {
                    out.errorCode = "invalid_response";
                    out.safeDetail = "invalid_response";
                    if (onDone) onDone(std::move(out));
                    return;
                }
                if (parsed->ok) {
                    locked->runtime_->applyLocalCastResponse(*parsed);
                    locked->emitLocalStateOnStrand();
                }
                out.ok = parsed->ok;
                out.errorCode = parsed->error_code;
                out.pollId = parsed->poll_id.empty() ? pollId : parsed->poll_id;
                out.revision = parsed->revision;
                out.safeDetail = parsed->ok ? "ok" : parsed->error_code;
                if (onDone) onDone(std::move(out));
            });
    });
}

bool PollSessionController::ManagePoll(
    std::string pollId,
    cohavora::poll::PollManageAction action,
    ActionDoneCallback onDone) {
    return post([pollId = std::move(pollId),
                 action,
                 onDone = std::move(onDone)](PollSessionController& self) mutable {
        PollActionOutcome outcome;
        outcome.pollId = pollId;
        if (self.retired_ || !self.runtime_) {
            outcome.errorCode = "retired";
            outcome.safeDetail = "poll_retired";
            if (onDone) onDone(std::move(outcome));
            return;
        }

        const std::int64_t now = self.nowMs();
        if (self.runtime_->localIsPrimaryHost()) {
            const auto res = self.runtime_->managePoll(
                pollId, action, self.localIdentity_, true, now);
            outcome.ok = res.ok;
            outcome.errorCode = res.error_code;
            outcome.pollId = res.poll_id;
            outcome.revision = res.revision;
            outcome.safeDetail = res.ok ? "ok" : res.error_code;
            if (res.ok) {
                self.pendingCoalescedBroadcast_ = true;
                self.flushOrScheduleTickOnStrand();
            }
            if (onDone) onDone(std::move(outcome));
            return;
        }

        if (!self.runtime_->localIsAuthority() ||
            self.runtime_->hostIdentity().empty() ||
            !self.performRpc_) {
            outcome.errorCode = "unauthorized";
            outcome.safeDetail = "unauthorized";
            if (onDone) onDone(std::move(outcome));
            return;
        }

        cohavora::poll::PollManageRpcRequest req;
        req.version = cohavora::poll::kProtocolVersion;
        req.action = std::string(cohavora::poll::PollManageActionToWire(action));
        req.poll_id = pollId;
        const auto wire = cohavora::poll::EncodeManageRpcRequest(req);
        if (!wire.has_value()) {
            outcome.errorCode = "invalid_argument";
            outcome.safeDetail = "invalid_argument";
            if (onDone) onDone(std::move(outcome));
            return;
        }

        self.performRpc_(
            self.runtime_->hostIdentity(),
            std::string(cohavora::poll::kRpcManage),
            *wire,
            kDefaultRpcTimeoutSec,
            [weak = self.weak_from_this(),
             pollId,
             onDone = std::move(onDone)](bool rpcOk, bool timedOut, std::string respJson, std::string detail) mutable {
                PollActionOutcome out;
                out.pollId = pollId;
                auto locked = weak.lock();
                if (!locked || locked->retired_) {
                    out.errorCode = "retired";
                    out.safeDetail = "poll_retired";
                    if (onDone) onDone(std::move(out));
                    return;
                }
                if (!rpcOk) {
                    out.rpcFailed = true;
                    out.timedOut = timedOut;
                    out.errorCode = timedOut ? "timeout" : "rpc_failed";
                    out.safeDetail = std::move(detail);
                    if (onDone) onDone(std::move(out));
                    return;
                }
                const auto parsed = cohavora::poll::DecodeManageRpcResponse(respJson);
                if (!parsed.has_value()) {
                    out.errorCode = "invalid_response";
                    out.safeDetail = "invalid_response";
                    if (onDone) onDone(std::move(out));
                    return;
                }
                out.ok = parsed->ok;
                out.errorCode = parsed->error_code;
                out.pollId = parsed->poll_id.empty() ? pollId : parsed->poll_id;
                out.revision = parsed->revision;
                out.safeDetail = parsed->ok ? "ok" : parsed->error_code;
                if (onDone) onDone(std::move(out));
            });
    });
}

bool PollSessionController::RequestDetail(
    std::string pollId,
    std::uint32_t offset,
    DetailDoneCallback onDone) {
    return post([pollId = std::move(pollId),
                 offset,
                 onDone = std::move(onDone)](PollSessionController& self) mutable {
        PollDetailOutcome outcome;
        outcome.pollId = pollId;
        if (self.retired_ || !self.runtime_) {
            outcome.errorCode = "retired";
            outcome.safeDetail = "poll_retired";
            if (onDone) onDone(std::move(outcome));
            return;
        }

        cohavora::poll::PollSyncRpcRequest req;
        req.version = cohavora::poll::kProtocolVersion;
        req.known_rev = self.runtime_->roomRevision();
        req.detail_poll_id = pollId;
        req.detail_offset = offset;
        const auto wire = cohavora::poll::EncodeSyncRpcRequest(req);
        if (!wire.has_value()) {
            outcome.errorCode = "invalid_argument";
            outcome.safeDetail = "invalid_argument";
            if (onDone) onDone(std::move(outcome));
            return;
        }

        const auto acceptDetail = [offset](const cohavora::poll::PollSyncRpcResponse& response,
                                           const std::string& expectedPollId) {
            return response.detail_poll_id == expectedPollId &&
                !response.detail_option_voters.empty() &&
                response.detail_next_offset >= offset &&
                (!response.detail_has_more || response.detail_next_offset > offset);
        };
        if (self.runtime_->localIsPrimaryHost()) {
            const auto respJson = self.runtime_->handleSyncRpc(
                self.localIdentity_,
                false,
                *wire,
                self.nowMs());
            if (!respJson.has_value()) {
                outcome.errorCode = "unavailable";
                outcome.safeDetail = "unavailable";
                if (onDone) onDone(std::move(outcome));
                return;
            }
            const auto parsed = cohavora::poll::DecodeSyncRpcResponse(*respJson);
            if (!parsed || !parsed->ok || !acceptDetail(*parsed, pollId)) {
                outcome.errorCode = parsed && !parsed->ok ? parsed->error_code : "invalid_response";
                outcome.safeDetail = outcome.errorCode;
                if (onDone) onDone(std::move(outcome));
                return;
            }
            outcome.ok = true;
            outcome.detailJson = *respJson;
            outcome.safeDetail = "ok";
            if (onDone) onDone(std::move(outcome));
            return;
        }

        if (self.runtime_->hostIdentity().empty() || !self.performRpc_) {
            outcome.errorCode = "host_unavailable";
            outcome.safeDetail = "host_unavailable";
            if (onDone) onDone(std::move(outcome));
            return;
        }

        self.performRpc_(
            self.runtime_->hostIdentity(),
            std::string(cohavora::poll::kRpcSync),
            *wire,
            kDefaultRpcTimeoutSec,
            [weak = self.weak_from_this(),
             pollId,
             acceptDetail,
             onDone = std::move(onDone)](bool rpcOk, bool timedOut, std::string respJson, std::string detail) mutable {
                PollDetailOutcome out;
                out.pollId = pollId;
                auto locked = weak.lock();
                if (!locked || locked->retired_ || !locked->runtime_) {
                    out.errorCode = "retired";
                    out.safeDetail = "poll_retired";
                    if (onDone) onDone(std::move(out));
                    return;
                }
                if (!rpcOk) {
                    out.rpcFailed = true;
                    out.timedOut = timedOut;
                    out.errorCode = timedOut ? "timeout" : "rpc_failed";
                    out.safeDetail = std::move(detail);
                    if (onDone) onDone(std::move(out));
                    return;
                }
                const auto parsed = cohavora::poll::DecodeSyncRpcResponse(respJson);
                if (!parsed || (parsed->ok && !acceptDetail(*parsed, pollId))) {
                    out.errorCode = "invalid_response";
                    out.safeDetail = "invalid_response";
                    if (onDone) onDone(std::move(out));
                    return;
                }
                out.ok = parsed->ok;
                out.errorCode = parsed->error_code;
                out.detailJson = std::move(respJson);
                out.safeDetail = parsed->ok ? "ok" : parsed->error_code;
                if (onDone) onDone(std::move(out));
            });
    });
}

bool PollSessionController::ExportSnapshot(
    std::string pollId,
    cohavora::poll::PollExportFormat format,
    ExportDoneCallback onDone) {
    return post([pollId = std::move(pollId),
                 format,
                 onDone = std::move(onDone)](PollSessionController& self) mutable {
        if (self.retired_ || !self.runtime_) {
            if (onDone) onDone(std::nullopt);
            return;
        }
        auto exported = self.runtime_->exportPollSnapshot(pollId, format);
        if (onDone) {
            onDone(std::move(exported));
        }
    });
}

void PollSessionController::OnDataReceived(
    std::string_view topic,
    std::string payload,
    const livekit::SenderContext& sender) {
    if (!IsPollTopic(topic) ||
        sender.origin == livekit::SenderOrigin::Server ||
        !livekit::IsParticipantTicketActive(sender.ticket, sender.key)) {
        return;
    }
    post([topicStr = std::string(topic),
          payload = std::move(payload),
          sender](PollSessionController& self) {
        if (self.retired_ || !self.runtime_ ||
            !sender.encryptionCurrent() ||
            !livekit::IsParticipantTicketActive(sender.ticket, sender.key)) {
            return;
        }
        const std::string senderIdentity = ResolveTrustedSenderIdentity(sender);
        if (senderIdentity.empty()) {
            return;
        }
        const std::int64_t now = self.nowMs();

        if (topicStr == cohavora::poll::kTopicDiscover) {
            const auto reply = self.runtime_->onInboundDiscover(senderIdentity, payload, now);
            if (reply.has_value() && self.sendTopic_) {
                (void)self.sendTopic_(cohavora::poll::kTopicState, *reply, {senderIdentity});
            }
            return;
        }

        if (topicStr == cohavora::poll::kTopicState) {
            if (self.runtime_->onInboundState(senderIdentity, payload, now)) {
                self.emitLocalStateOnStrand();
            }
        }
    });
}

void PollSessionController::OnTransportReady(bool ready) {
    post([ready](PollSessionController& self) {
        if (self.retired_) {
            return;
        }
        self.transportReady_ = ready;
        if (!ready || !self.runtime_) {
            return;
        }
        self.registerRoomRpcHandlersOnStrand();
        if (!self.runtime_->localIsPrimaryHost()) {
            self.syncOrDiscoverOnStrand(self.nowMs());
        } else {
            self.flushOrScheduleTickOnStrand();
        }
    });
}

void PollSessionController::syncOrDiscoverOnStrand(std::int64_t now) {
    if (!runtime_ || runtime_->localIsPrimaryHost()) {
        return;
    }
    const std::string hostId = runtime_->hostIdentity();
    if (!hostId.empty() && performRpc_) {
        cohavora::poll::PollSyncRpcRequest req;
        req.version = cohavora::poll::kProtocolVersion;
        req.known_rev = runtime_->roomRevision();
        if (const auto wire = cohavora::poll::EncodeSyncRpcRequest(req); wire.has_value()) {
            performRpc_(
                hostId,
                std::string(cohavora::poll::kRpcSync),
                *wire,
                kDefaultRpcTimeoutSec,
                [weak = weak_from_this()](bool rpcOk, bool, std::string respJson, std::string) {
                    auto locked = weak.lock();
                    if (!locked || locked->retired_ || !locked->runtime_) {
                        return;
                    }
                    if (!rpcOk) {
                        locked->sendDiscoverOnStrand(locked->nowMs());
                        return;
                    }
                    const auto parsed = cohavora::poll::DecodeSyncRpcResponse(respJson);
                    if (parsed.has_value() && parsed->ok) {
                        locked->runtime_->applySyncResponse(*parsed);
                        locked->emitLocalStateOnStrand();
                    } else {
                        locked->sendDiscoverOnStrand(locked->nowMs());
                    }
                });
            return;
        }
    }
    sendDiscoverOnStrand(now);
}

void PollSessionController::sendDiscoverOnStrand(std::int64_t now) {
    if (!runtime_ || !sendTopic_) {
        return;
    }
    const auto discover = runtime_->buildDiscoverPacket(now);
    if (!discover.has_value()) {
        return;
    }
    std::vector<std::string> destinations;
    if (!runtime_->hostIdentity().empty()) {
        destinations.push_back(runtime_->hostIdentity());
    }
    (void)sendTopic_(cohavora::poll::kTopicDiscover, *discover, destinations);
}

void PollSessionController::emitLocalStateOnStrand() {
    if (retired_ || !runtime_ || !onStateJson_) {
        return;
    }
    onStateJson_(runtime_->buildLocalStateJson(), runtime_->roomRevision());
}

void PollSessionController::flushOrScheduleTickOnStrand() {
    if (retired_ || !runtime_ || !runtime_->localIsPrimaryHost() || runtime_->handoverPending()) {
        stopTickOnStrand();
        return;
    }
    const auto tickRes = runtime_->tick(nowMs());
    if (tickRes.broadcast_state_json.has_value()) {
        pendingCoalescedBroadcast_ = false;
        if (sendTopic_) {
            (void)sendTopic_(cohavora::poll::kTopicState, *tickRes.broadcast_state_json, {});
        }
        emitLocalStateOnStrand();
    }

    if (pendingCoalescedBroadcast_) {
        scheduleTickOnStrand(kCoalescePollInterval);
    } else if (runtime_->pollCount() > 0) {
        scheduleTickOnStrand(kDeadlineWatchInterval);
    } else {
        stopTickOnStrand();
    }
}

void PollSessionController::scheduleTickOnStrand(std::chrono::milliseconds delay) {
    if (retired_ || !runtime_ || !runtime_->localIsPrimaryHost()) {
        return;
    }
    if (tickScheduled_) {
        // If we need a faster coalesce tick while a slower deadline watch was armed, re-arm.
        if (delay > kCoalescePollInterval) {
            return;
        }
    }
    tickScheduled_ = true;
    const auto generation = ++tickGeneration_;
    tickTimer_.expires_after(delay);
    tickTimer_.async_wait([weak = weak_from_this(), generation](const std::error_code& ec) {
        if (ec) {
            return;
        }
        auto self = weak.lock();
        if (!self || self->retired_ || self->tickGeneration_ != generation || !self->runtime_) {
            return;
        }
        self->tickScheduled_ = false;
        self->flushOrScheduleTickOnStrand();
    });
}

void PollSessionController::stopTickOnStrand() {
    ++tickGeneration_;
    tickScheduled_ = false;
    std::error_code ignored;
    tickTimer_.cancel(ignored);
}

void PollSessionController::RetireOnStrand() {
    {
        std::lock_guard lock(gateMutex_);
        gateOpen_ = false;
    }
    if (retired_) {
        return;
    }
    retired_ = true;
    transportReady_ = false;
    pendingCoalescedBroadcast_ = false;
    stopTickOnStrand();
    unregisterRoomRpcHandlersOnStrand();
    if (runtime_) {
        runtime_->retire();
        runtime_.reset();
    }
    sendTopic_ = {};
    performRpc_ = {};
    onStateJson_ = {};
    onAuthorityChanged_ = {};
    localIdentity_.clear();
    cohostIdentities_.clear();
    boundRoom_.reset();
}

void PollSessionController::Retire() {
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

bool PollSessionController::retired() const noexcept {
    std::lock_guard lock(gateMutex_);
    return !gateOpen_;
}

void RoomPollListener::OnParticipantEvent(const livekit::ParticipantEvent& event) {
    auto controller = controller_.lock();
    if (!controller || controller->retired()) {
        return;
    }
    if (event.kind == livekit::ParticipantEventKind::DataReceived &&
        IsPollTopic(event.topic)) {
        std::string payload(
            reinterpret_cast<const char*>(event.data.data()), event.data.size());
        controller->OnDataReceived(event.topic, std::move(payload), event.sender);
    }
}

void RoomPollListener::OnConnected() {
    if (auto controller = controller_.lock()) {
        controller->OnTransportReady(true);
    }
}

void RoomPollListener::OnReconnected() {
    if (auto controller = controller_.lock()) {
        controller->OnTransportReady(true);
    }
}

void RoomPollListener::OnDisconnected(livekit::RoomDisconnectReason, const std::string&) {
    if (auto controller = controller_.lock()) {
        controller->OnTransportReady(false);
    }
}

void RoomPollListener::OnReconnecting() {
    if (auto controller = controller_.lock()) {
        controller->OnTransportReady(false);
    }
}

} // namespace livekit::poll
