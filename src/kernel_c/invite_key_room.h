// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "e2ee/invite_key_confirmation.h"

#include <atomic>

struct cohavora_room;

namespace livekit {
class Room;

struct RoomInviteKey {
    std::unique_ptr<InviteKeyConfirmation> exchange;
    std::weak_ptr<Room> active_room;
    std::shared_ptr<const std::atomic<uint64_t>> epoch;
    uint64_t installed = 0;
    std::string sid;

    bool usable() const;
};

std::unique_ptr<RoomInviteKey> CreateRoomInviteKey(const cohavora_room* handle);
} // namespace livekit
