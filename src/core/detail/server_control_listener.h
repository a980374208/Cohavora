// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/room.h"

namespace livekit::detail {

// Optional extension: keep the public RoomListener vtable unchanged.
class DataOriginListener : public RoomListener {
public:
    virtual void OnDataWithOrigin(const SenderContext& sender,
                                  const std::vector<uint8_t>& payload,
                                  std::shared_ptr<RemoteParticipant> participant,
                                  const std::string& topic) = 0;
};

// An admitted server control can be followed immediately by a terminal Leave.
// Offer it before participant queue retirement, without changing RoomListener ABI
// or the ordered delivery of ordinary participant events.
class ServerControlListener : public RoomListener {
public:
    virtual void OnServerControlAccepted(const SenderContext &sender,
                                         const std::vector<uint8_t> &payload) = 0;
};

} // namespace livekit::detail
