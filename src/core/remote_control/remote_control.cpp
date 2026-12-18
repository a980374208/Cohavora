// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "remote_control.h"
#include "usb_hid_keymap.h"
#include "../wire_compatibility.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace livekit::remote_control {
uint64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
bool Input::valid() const {
    switch (kind) {
    case InputKind::Move: return code == 0 && !down && !extended;
    case InputKind::Button: return code >= 1 && code <= 3 && !extended;
    case InputKind::Wheel: return code != 0 && code >= -1200 && code <= 1200 && !down && !extended;
    case InputKind::Key:
        if (keyEncoding == NativeKeyEncoding::UsbHid) {
            return !extended && IsValidUsbHidUsage(static_cast<uint16_t>(code));
        }
        return code > 0 && code <= 0x7f;
    }
    return false;
}
std::string Encode(const Message& m) {
    nlohmann::json j{{"v",2},{"k",int(m.kind)},{"r",m.request},{"g",m.grant},
        {"t",m.track},{"s",m.share},{"e",m.epoch},{"q",m.sequence},
        {"c",m.challenge},{"w",m.width},{"h",m.height},{"a",m.inputEpoch},{"p",m.paused}};
    if (m.negotiatedKeys != NativeKeyEncoding::Unavailable) {
        j["ke"] = int(m.negotiatedKeys);
    }
    if (m.kind == Kind::Input) {
        if (m.input.keyEncoding == NativeKeyEncoding::UsbHid) {
            j["i"] = {int(m.input.kind),m.input.x,m.input.y,
                m.input.code,m.input.down,m.input.extended,int(m.input.keyEncoding)};
        } else {
            j["i"] = {int(m.input.kind),m.input.x,m.input.y,
                m.input.code,m.input.down,m.input.extended};
        }
    }
    return j.dump();
}
std::optional<Message> Decode(std::string_view wire) {
    if (wire.empty() || wire.size() > MaxWireBytes) return {};
    try {
        const auto j = cohavora::wire::ParseEnvelope(wire);
        if (!j.is_object() || j.size() > 32 ||
            cohavora::wire::Negotiate(j, 2) == cohavora::wire::Compatibility::Unsupported) return {};
        const auto integer = [](const nlohmann::json& v, int low, int high) {
            if (!v.is_number_integer()) throw 0;
            const auto n = v.get<int64_t>();
            if (n < low || n > high) throw 0;
            return int(n);
        };
        const auto u64 = [](const nlohmann::json& v) {
            if (!v.is_number_unsigned()) throw 0;
            return v.get<uint64_t>();
        };
        const auto str = [](const nlohmann::json& v) {
            auto s = v.get<std::string>();
            if (s.size() > 128 || s.find('\0') != std::string::npos) throw 0;
            return s;
        };
        Message m;
        m.kind = Kind(integer(j.at("k"), 0, int(Kind::InputState)));
        m.request = str(j.at("r")); m.grant = str(j.at("g"));
        m.track = str(j.at("t")); m.share = str(j.at("s"));
        m.epoch = u64(j.at("e")); m.sequence = u64(j.at("q"));
        m.challenge = u64(j.at("c"));
        m.inputEpoch = u64(j.at("a")); m.paused = j.at("p").get<bool>();
        m.width = integer(j.at("w"),0,32768); m.height = integer(j.at("h"),0,32768);
        if (j.contains("ke")) {
            m.negotiatedKeys = NativeKeyEncoding(integer(j.at("ke"), 0, int(NativeKeyEncoding::UsbHid)));
        }
        if (m.request.empty() || m.track.empty()) return {};
        if (m.kind == Kind::Input) {
            const auto& i = j.at("i");
            if (!i.is_array() || (i.size() != 6 && i.size() != 7)) return {};
            auto enc = NativeKeyEncoding::Unavailable;
            if (i.size() == 7) {
                enc = NativeKeyEncoding(integer(i[6], 0, int(NativeKeyEncoding::UsbHid)));
            }
            m.input = {InputKind(integer(i[0],0,3)), uint16_t(integer(i[1],0,65535)),
                uint16_t(integer(i[2],0,65535)), integer(i[3],-1200,1200),
                i[4].get<bool>(), i[5].get<bool>(), enc};
            if (!m.input.valid()) return {};
        }
        return m;
    } catch (...) { return {}; }
}
std::optional<AbsolutePoint> NormalizePointer(double x, double y,
        double left, double top, double width, double height) {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(left) || !std::isfinite(top) ||
        !std::isfinite(width) || !std::isfinite(height) || width <= 1 || height <= 1 ||
        x < left || y < top || x >= left+width || y >= top+height) return {};
    return AbsolutePoint{int(std::lround(std::clamp((x-left)/(width-1),0.0,1.0)*65535)),
        int(std::lround(std::clamp((y-top)/(height-1),0.0,1.0)*65535))};
}
std::optional<AbsolutePoint> MapAbsolute(uint16_t x, uint16_t y,
        const ScreenBinding& b, int vx, int vy, int vw, int vh) {
    if (vw <= 1 || vh <= 1 || b.physical_width <= 1 || b.physical_height <= 1) return {};
    const int64_t right = int64_t(b.physical_x) + b.physical_width;
    const int64_t bottom = int64_t(b.physical_y) + b.physical_height;
    if (b.physical_x < vx || b.physical_y < vy || right > int64_t(vx)+vw || bottom > int64_t(vy)+vh) return {};
    const auto axis = [](uint16_t u, int origin, int extent, int vo, int ve) {
        const auto pixel = int64_t(origin) + std::llround(double(u)*(extent-1)/65535.0);
        return int(std::llround(double(pixel-vo)*65535.0/(ve-1)));
    };
    return AbsolutePoint{axis(x,b.physical_x,b.physical_width,vx,vw),
        axis(y,b.physical_y,b.physical_height,vy,vh)};
}

Runtime::Runtime(Hooks hooks) : hooks_(std::move(hooks)) {}
Runtime::~Runtime() {
    if (lease_) lease_->valid = false;
    if (hooks_.input) hooks_.input->stop();
    if (hooks_.onPeerBound) {
        try { hooks_.onPeerBound(std::nullopt); } catch (...) {}
    }
}
Message Runtime::message(Kind k) const { auto m = scope_; m.kind = k; return m; }
Capabilities Runtime::capabilities() const {
    try {
        auto local = hooks_.capabilities ? hooks_.capabilities() : Capabilities{};
        if (!hooks_.input && local.host.available()) local.host.status = CapabilityStatus::UnsupportedPlatform;
        return local;
    }
    catch (...) { return {}; }
}
void Runtime::project(Reason reason) {
    if (hooks_.project) hooks_.project({state_,reason,peer_.identity,scope_.request,
        scope_.grant,scope_.track,scope_.width,scope_.height,
        inputStatus_.epoch,inputStatus_.paused || controllerPaused_,controllerPaused_,capabilities(),host_});
}
bool Runtime::send(Message m) {
    try {
    if (m.kind != Kind::Request && m.kind != Kind::Grant && m.kind != Kind::Deny) m.sequence = ++tx_;
    const auto wire = Encode(m);
    return hooks_.send && wire.size() <= MaxWireBytes && hooks_.send(peer_.identity,wire);
    } catch (...) { return false; }
}
void Runtime::finish(Reason reason, bool notify) {
    if (state_ == State::Idle) return;
    if (lease_) lease_->valid = false;
    if (hooks_.input) hooks_.input->stop();
    if (notify) (void)send(message(Kind::End));
    state_ = State::Idle;
    if (hooks_.onPeerBound) {
        try { hooks_.onPeerBound(std::nullopt); } catch (...) {}
    }
    project(reason);
    peer_ = {}; peerCurrent_ = {}; surface_.reset(); lease_.reset(); scope_ = {};
    tx_ = rx_ = 0; pingOutstanding_ = false; host_ = false;
    inputStatus_ = {}; focusRevision_ = 0; controllerPaused_ = false;
}
void Runtime::stop(Reason reason) { finish(reason,true); }
bool Runtime::current(uint64_t now) {
    if (state_ == State::Idle) return false;
    const auto local = capabilities();
    if (host_ ? !local.host.available() : !local.canControl()) {
        finish(Reason::Unavailable,true); return false;
    }
    if (!peerCurrent_ || !peerCurrent_()) { finish(Reason::PeerChanged,true); return false; }
    if (now >= deadline_) { finish(Reason::Timeout,true); return false; }
    if (host_ && (!hooks_.surface || hooks_.surface() != surface_)) {
        finish(Reason::Unavailable,true); return false;
    }
    if (lease_ && !lease_->permits(now)) { finish(Reason::InputStopped,true); return false; }
    return true;
}
void Runtime::request(Peer peer, Current check, std::string track, uint64_t now) {
    if (state_ != State::Idle || peer.identity.empty() || !check || !check() || track.empty()) return;
    const auto local = capabilities();
    if (!local.canControl()) { project(Reason::Unavailable); return; }
    peer_ = std::move(peer); peerCurrent_ = std::move(check);
    scope_ = {}; scope_.request = hooks_.newId(); scope_.track = std::move(track);
    if (local.controllerKeys == NativeKeyEncoding::UsbHid) {
        scope_.negotiatedKeys = NativeKeyEncoding::UsbHid;
    }
    state_ = State::Requesting; host_ = false; deadline_ = now + RequestMs;
    tx_ = rx_ = 0;
    if (hooks_.onPeerBound) {
        try { hooks_.onPeerBound(peer_); } catch (...) {}
    }
    if (!send(message(Kind::Request))) { finish(Reason::Transport,false); return; }
    project();
}
void Runtime::consent(std::string_view id, bool allow, uint64_t now) {
    if (state_ != State::AwaitingConsent || id != scope_.request || !current(now)) return;
    if (!allow) {
        auto denied = message(Kind::Deny);
        denied.challenge = static_cast<uint64_t>(Reason::Declined);
        (void)send(denied);
        finish(Reason::Declined, false);
        return;
    }
    scope_.grant = hooks_.newId();
    state_ = State::AwaitingReady; deadline_ = now + RequestMs;
    if (!send(message(Kind::Grant))) { finish(Reason::Transport,false); return; }
    project();
}
void Runtime::activate(std::string_view grant, uint64_t now) {
    if (state_ != State::AwaitingActivation || grant != scope_.grant || !current(now)) return;
    state_ = State::Controlling; deadline_ = now + LeaseMs;
    nextPing_ = now; pingOutstanding_ = false;
    if (!send(message(Kind::Ready))) { finish(Reason::Transport,false); return; }
    project();
}
void Runtime::pause(bool paused, std::string_view grant, uint64_t now) {
    if (state_ != State::Controlling || grant != scope_.grant || !current(now) || controllerPaused_ == paused) return;
    controllerPaused_ = paused;
    inputStatus_.paused = true; // Resume waits for the host's new admission token.
    auto m = message(paused ? Kind::Pause : Kind::Resume);
    m.challenge = ++focusRevision_;
    if (!send(m)) { finish(Reason::Transport,false); return; }
    project();
}
void Runtime::syncInputStatus(bool force) {
    if (state_ != State::Controlled) return;
    const auto status = hooks_.input->status();
    if (!force && status == inputStatus_) return;
    inputStatus_ = status;
    auto m = message(Kind::InputState);
    m.inputEpoch = status.epoch; m.paused = status.paused; m.challenge = focusRevision_;
    if (!send(m)) { finish(Reason::Transport,false); return; }
    project();
}
bool Runtime::matches(const Message& m, const Peer& peer) const {
    return peer == peer_ && m.request == scope_.request && m.track == scope_.track;
}
bool Runtime::rate(uint64_t now) {
    if (now - rateStart_ >= 1000) { rateStart_ = now; rateCount_ = 0; }
    return ++rateCount_ <= 180;
}
void Runtime::receive(const Message& m, Peer peer, Current check, uint64_t now) {
    if (peer.identity.empty() || peer.generation == 0 || peer.incarnation == 0 || !check || !check()) return;
    if (m.kind == Kind::Request) {
        if (m.request.empty() || !m.grant.empty() || m.sequence != 0) return;
        const auto sendStatelessDeny = [&](Reason reason) {
            if (lastReject_ && now >= lastReject_ && now - lastReject_ < 1000) return;
            lastReject_ = now;
            auto denied = m;
            denied.kind = Kind::Deny;
            denied.challenge = static_cast<uint64_t>(reason);
            try { if (hooks_.send) (void)hooks_.send(peer.identity, Encode(denied)); } catch (...) {}
        };
        if (!capabilities().host.available()) {
            if (lastRequest_ && now >= lastRequest_ && now - lastRequest_ < 2000) return;
            // A missing safety capability is rejected before consent, even if
            // the platform cannot produce a Windows screen binding at all.
            lastRequest_ = now;
            auto denied = m;
            denied.kind = Kind::Deny;
            denied.challenge = static_cast<uint64_t>(Reason::Unavailable);
            try { if (hooks_.send) (void)hooks_.send(peer.identity,Encode(denied)); } catch (...) { }
            if (state_ == State::Idle && hooks_.project) {
                Projection unavailable;
                unavailable.reason = Reason::Unavailable;
                unavailable.peer = peer.identity;
                unavailable.request = m.request;
                unavailable.track = m.track;
                unavailable.capabilities = capabilities();
                unavailable.hosting = true;
                hooks_.project(std::move(unavailable));
            }
            return;
        }
        if (state_ != State::Idle) {
            sendStatelessDeny(Reason::Busy);
            return;
        }
        if (lastRequest_ && now >= lastRequest_ && now - lastRequest_ < 2000) return;
        const auto surface = hooks_.surface ? hooks_.surface() : std::nullopt;
        if (!surface || surface->track != m.track || surface->binding.share_session_id.empty() ||
            !surface->binding.source_epoch) {
            sendStatelessDeny(Reason::Unavailable);
            return;
        }
        lastRequest_ = now;
        surface_ = surface; host_ = true; peer_ = std::move(peer); peerCurrent_ = std::move(check);
        scope_ = {}; scope_.request = m.request; scope_.track = m.track;
        scope_.share = surface->binding.share_session_id; scope_.epoch = surface->binding.source_epoch;
        scope_.width = surface->binding.physical_width; scope_.height = surface->binding.physical_height;
        if (m.negotiatedKeys == NativeKeyEncoding::UsbHid) {
            scope_.negotiatedKeys = NativeKeyEncoding::UsbHid;
        }
        state_ = State::AwaitingConsent; deadline_ = now + RequestMs; tx_ = rx_ = 0;
        if (hooks_.onPeerBound) {
            try { hooks_.onPeerBound(peer_); } catch (...) {}
        }
        project(); return;
    }
    if (!matches(m,peer) || !current(now)) return;
    if (m.kind == Kind::End || m.kind == Kind::Deny) {
        // Cancelling a pending request may precede receipt of the host's Grant.
        if (m.grant == scope_.grant || (host_ && state_ != State::Controlled && m.grant.empty())) {
            Reason reason = Reason::Cancelled;
            if (m.kind == Kind::Deny) {
                if (m.challenge == static_cast<uint64_t>(Reason::Declined)) {
                    reason = Reason::Declined;
                } else if (m.challenge == static_cast<uint64_t>(Reason::Busy)) {
                    reason = Reason::Busy;
                } else {
                    reason = Reason::Unavailable;
                }
            }
            finish(reason, false);
        }
        return;
    }
    if (state_ == State::Requesting && m.kind == Kind::Grant) {
        if (!AcceptsGrant(m)) return;
        // Consent may arrive while the controller is using a separate remote
        // desktop app to approve it. Native input starts only after the UI
        // explicitly activates the visible, focused shared video.
        scope_ = m; state_ = State::AwaitingActivation; deadline_ = now + RequestMs;
        rateStart_ = now; rateCount_ = 0;
        nextPing_ = now; pingOutstanding_ = false; tx_ = rx_ = 0;
        project(); return;
    }
    if (!MatchesGrantedSurface(scope_, m)) return;
    switch (ClassifySequence(rx_, m.sequence)) {
    case SequenceResult::Ignore: return;
    case SequenceResult::Gap: finish(Reason::Protocol,true); return;
    case SequenceResult::Accept: break;
    }
    rx_ = m.sequence;
    if (state_ == State::AwaitingReady && m.kind == Kind::Ready) {
        lease_ = std::make_shared<Lease>(); lease_->current = peerCurrent_;
        lease_->deadline = deadline_ = now + LeaseMs;
        if (!hooks_.input || !hooks_.input->start(surface_->binding,lease_)) {
            finish(Reason::InputStopped,true); return;
        }
        state_ = State::Controlled; nextPing_ = now; pingOutstanding_ = false;
        rateStart_ = now; rateCount_ = 0;
        syncInputStatus(true); return;
    }
    if (state_ != State::Controlled && state_ != State::Controlling) return;
    if (!rate(now)) { finish(Reason::Protocol,true); return; }
    if (m.kind == Kind::Ping) {
        auto reply = message(Kind::Pong); reply.challenge = m.challenge;
        if (!send(reply)) finish(Reason::Transport,false);
    } else if (m.kind == Kind::Pong) {
        if (pingOutstanding_ && m.challenge == challenge_) {
            pingOutstanding_ = false;
            if (now >= pingSent_ && now - pingSent_ < LeaseMs / 2) {
                deadline_ = now + LeaseMs;
                if (lease_) lease_->deadline = deadline_;
            } else {
                // Slow Pong cannot extend the old deadline, but clears in-flight state
                // so the next tick can issue a fresh challenge to recover the session.
                nextPing_ = now;
            }
        }
    } else if ((m.kind == Kind::Pause || m.kind == Kind::Resume) && state_ == State::Controlled) {
        if (m.challenge != focusRevision_ + 1) { finish(Reason::Protocol,true); return; }
        focusRevision_ = m.challenge; controllerPaused_ = m.kind == Kind::Pause;
        hooks_.input->pause(controllerPaused_);
        syncInputStatus(true);
    } else if (m.kind == Kind::InputState && state_ == State::Controlling) {
        switch (ClassifyInputAdmission(focusRevision_, m.challenge, inputStatus_.epoch, m.inputEpoch)) {
        case InputAdmissionResult::Ignore: return;
        case InputAdmissionResult::Revoke: finish(Reason::Protocol,true); return;
        case InputAdmissionResult::Apply: break;
        }
        inputStatus_ = {m.inputEpoch,m.paused}; project();
    } else if (m.kind == Kind::Input && state_ == State::Controlled) {
        if (!m.input.valid() || !hooks_.input->submit(m.input,m.inputEpoch)) finish(Reason::InputStopped,true);
    } else { finish(Reason::Protocol,true); }
}
void Runtime::input(const Input& input, std::string_view grant, uint64_t now, uint64_t inputEpoch) {
    if (state_ != State::Controlling || grant != scope_.grant || !current(now)) return;
    if (controllerPaused_ || inputStatus_.paused || !inputEpoch || inputEpoch != inputStatus_.epoch) return;
    if (input.kind == InputKind::Key && capabilities().controllerKeys == NativeKeyEncoding::PointerOnly) return;
    if (!input.valid() || !rate(now)) { finish(Reason::Protocol,true); return; }
    auto m = message(Kind::Input); m.input = input; m.inputEpoch = inputEpoch;
    if (!send(m)) finish(Reason::Transport,false);
}
void Runtime::tick(uint64_t now) {
    if (!current(now) || (state_ != State::Controlled && state_ != State::Controlling)) return;
    if (state_ == State::Controlled) syncInputStatus();
    if (state_ == State::Idle) return;
    const bool staleInFlightPing =
        pingOutstanding_ && now >= pingSent_ && (now - pingSent_ >= LeaseMs / 2);
    if ((now >= nextPing_ && !pingOutstanding_) || staleInFlightPing) {
        auto m = message(Kind::Ping); m.challenge = ++challenge_;
        pingOutstanding_ = true; pingSent_ = now; nextPing_ = now + HeartbeatMs;
        if (!send(m)) finish(Reason::Transport,false);
    }
}

void ControllerInputShaper::reset() noexcept {
    pendingMove_.reset();
    pendingWheel_.reset();
    lastMoveMs_.reset();
    lastWheelMs_.reset();
}

void ControllerInputShaper::emitMove(Batch& batch, uint64_t nowMs) {
    if (!pendingMove_ || batch.count >= MaxBatchItems) return;
    batch.items[batch.count++] = *pendingMove_;
    pendingMove_.reset();
    lastMoveMs_ = nowMs;
}

void ControllerInputShaper::emitWheelSlice(Batch& batch, uint64_t nowMs) {
    if (!pendingWheel_ || pendingWheel_->delta == 0 || batch.count >= MaxBatchItems) return;
    const int slice = std::clamp(pendingWheel_->delta, -WheelSliceMax, WheelSliceMax);
    Input out;
    out.kind = InputKind::Wheel;
    out.x = pendingWheel_->x;
    out.y = pendingWheel_->y;
    out.code = slice;
    batch.items[batch.count++] = out;
    pendingWheel_->delta -= slice;
    if (pendingWheel_->delta == 0) {
        pendingWheel_.reset();
    }
    lastWheelMs_ = nowMs;
}

ControllerInputShaper::Batch ControllerInputShaper::flushBeforeEdge(uint64_t nowMs) {
    Batch batch;
    if (pendingMove_) {
        emitMove(batch, nowMs);
    }
    if (pendingWheel_ && pendingWheel_->delta != 0) {
        emitWheelSlice(batch, nowMs);
    }
    return batch;
}

ControllerInputShaper::Batch ControllerInputShaper::offer(
        const Input& input, uint64_t nowMs, bool softBackpressure) {
    Batch batch;
    switch (input.kind) {
    case InputKind::Move: {
        if (!input.valid()) return batch;
        pendingMove_ = input;
        if (!softBackpressure &&
            (!lastMoveMs_ || (nowMs >= *lastMoveMs_ && nowMs - *lastMoveMs_ >= MoveIntervalMs))) {
            emitMove(batch, nowMs);
        }
        return batch;
    }
    case InputKind::Wheel: {
        if (input.down || input.extended || input.code == 0) return batch;
        const int prev = pendingWheel_ ? pendingWheel_->delta : 0;
        const int64_t sum = static_cast<int64_t>(prev) + static_cast<int64_t>(input.code);
        const int clamped = static_cast<int>(std::clamp<int64_t>(sum, -WheelAccumMax, WheelAccumMax));
        if (clamped == 0) {
            pendingWheel_.reset();
            return batch;
        }
        pendingWheel_ = PendingWheel{input.x, input.y, clamped};
        if (!softBackpressure &&
            (!lastWheelMs_ || (nowMs >= *lastWheelMs_ && nowMs - *lastWheelMs_ >= WheelIntervalMs))) {
            emitWheelSlice(batch, nowMs);
        }
        return batch;
    }
    case InputKind::Button:
    case InputKind::Key: {
        if (!input.valid()) return batch;
        batch = flushBeforeEdge(nowMs);
        if (batch.count < MaxBatchItems) {
            batch.items[batch.count++] = input;
            if (input.kind == InputKind::Button) {
                lastMoveMs_ = nowMs;
            }
        }
        return batch;
    }
    }
    return batch;
}

ControllerInputShaper::Batch ControllerInputShaper::flush(
        uint64_t nowMs, bool softBackpressure) {
    Batch batch;
    if (softBackpressure) return batch;
    if (pendingMove_ &&
        (!lastMoveMs_ || (nowMs >= *lastMoveMs_ && nowMs - *lastMoveMs_ >= MoveIntervalMs))) {
        emitMove(batch, nowMs);
    }
    if (pendingWheel_ && pendingWheel_->delta != 0 &&
        (!lastWheelMs_ || (nowMs >= *lastWheelMs_ && nowMs - *lastWheelMs_ >= WheelIntervalMs))) {
        emitWheelSlice(batch, nowMs);
    }
    return batch;
}
} // namespace livekit::remote_control
