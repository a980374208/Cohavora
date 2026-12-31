// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "media_diagnostic_config.h"

#if COHAVORA_ENABLE_MEDIA_DIAGNOSTICS
#include "api/peer_connection_interface.h"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>

namespace livekit {
class Room;
namespace telemetry {

// Only the disposable local publisher fixture registers this experiment.
inline std::atomic<bool> diagnostic_smooth_pacing{false};

// Lives on the publisher observer. A replacement PC starts with a new sample.
struct PublisherPacing {
    using Config = webrtc::PeerConnectionInterface::RTCConfiguration;
    bool requested = false;
    std::int64_t at_ns = 0;
    std::optional<webrtc::TimeDelta> interval;

    template<class Apply>
    auto WithConfiguration(const Config& base, Apply apply) const {
        if (!requested) return apply(base);
        auto publisher = base;
        // Immutable after creation. Reapply the SDK readback on 0-RTT reuse
        // and ICE restart, even if the registration has since gone away.
        publisher.pacer_burst_interval = at_ns ? interval : webrtc::TimeDelta::Zero();
        return apply(publisher);
    }

    template<class Peer>
    void Created(Peer& peer) {
        if (!requested || at_ns) return;
        interval = peer.GetConfiguration().pacer_burst_interval;
        at_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    bool applied() const { return requested && at_ns > 0 && interval && interval->IsZero(); }
};

std::optional<PublisherPacing> ReadPublisherPacing(Room& room, std::uint64_t generation);
} // namespace telemetry
} // namespace livekit
#endif
