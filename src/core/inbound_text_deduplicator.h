// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "src/core/chat_attachment_core.h"

namespace cohavora::chat {

inline constexpr std::int64_t kTextDedupTtlMs = 10LL * 60 * 1000;

/**
 * Fixed-capacity 512-slot open-addressing deduplication ring for inbound chat
 * text messages. Uses contiguous std::vector storage and 32-byte binary SHA-256
 * digests (zero node allocations, zero raw message payload retention).
 */
class InboundTextDeduplicator final {
public:
    static constexpr std::size_t kSlotCount = 512;

    [[nodiscard]] bool tryAdmit(
        std::uint64_t coordinator_session,
        std::uint64_t native_room_generation,
        std::uint64_t participant_incarnation,
        std::uint64_t encryption_revision,
        std::string_view room_sid,
        std::string_view sender_identity,
        std::string_view wire_msg_id,
        std::int64_t now_ms) {
        if (wire_msg_id.empty()) {
            return true;
        }
        if (slots_.empty()) {
            slots_.resize(kSlotCount);
        }

        const Sha256Digest digest = computeKeyDigest(
            coordinator_session,
            native_room_generation,
            participant_incarnation,
            encryption_revision,
            room_sid,
            sender_identity,
            wire_msg_id);

        std::uint64_t h = 0;
        std::memcpy(&h, digest.data(), sizeof(h));
        const std::size_t start = static_cast<std::size_t>(h & (kSlotCount - 1));

        std::size_t first_reusable = kSlotCount;
        std::size_t oldest_idx = start;
        std::uint64_t oldest_order = UINT64_MAX;

        for (std::size_t step = 0; step < kSlotCount; ++step) {
            const std::size_t idx = (start + step) & (kSlotCount - 1);
            Slot& slot = slots_[idx];
            if (slot.state == SlotState::Empty) {
                if (first_reusable == kSlotCount) {
                    first_reusable = idx;
                }
                break;
            }
            if (slot.state == SlotState::Tombstone) {
                if (first_reusable == kSlotCount) {
                    first_reusable = idx;
                }
                continue;
            }
            if (slot.expires_at_ms <= now_ms) {
                slot.state = SlotState::Tombstone;
                if (first_reusable == kSlotCount) {
                    first_reusable = idx;
                }
                continue;
            }
            if (slot.digest == digest) {
                return false;
            }
            if (slot.insert_order < oldest_order) {
                oldest_order = slot.insert_order;
                oldest_idx = idx;
            }
        }

        const std::size_t target_idx =
            (first_reusable < kSlotCount) ? first_reusable : oldest_idx;
        Slot& target = slots_[target_idx];
        target.state = SlotState::Occupied;
        target.digest = digest;
        target.expires_at_ms =
            (now_ms <= (std::numeric_limits<std::int64_t>::max)() - kTextDedupTtlMs)
            ? (now_ms + kTextDedupTtlMs)
            : (std::numeric_limits<std::int64_t>::max)();
        target.insert_order = ++order_;
        return true;
    }

    void clear() noexcept {
        for (auto& slot : slots_) {
            slot.state = SlotState::Empty;
        }
        order_ = 0;
    }

    void clearAndShrink() noexcept {
        std::vector<Slot>{}.swap(slots_);
        order_ = 0;
    }

    [[nodiscard]] std::size_t capacity() const noexcept {
        return slots_.capacity();
    }

private:
    enum class SlotState : std::uint8_t {
        Empty = 0,
        Occupied = 1,
        Tombstone = 2,
    };

    struct Slot {
        SlotState state = SlotState::Empty;
        Sha256Digest digest{};
        std::int64_t expires_at_ms = 0;
        std::uint64_t insert_order = 0;
    };

    static void appendU64(std::vector<std::uint8_t>& buf, std::uint64_t v) {
        const std::size_t off = buf.size();
        buf.resize(off + sizeof(v));
        std::memcpy(buf.data() + off, &v, sizeof(v));
    }

    static void appendLengthPrefixed(std::vector<std::uint8_t>& buf, std::string_view sv) {
        const std::uint32_t len = static_cast<std::uint32_t>(sv.size());
        const std::size_t off = buf.size();
        buf.resize(off + sizeof(len) + len);
        std::memcpy(buf.data() + off, &len, sizeof(len));
        if (len > 0) {
            std::memcpy(buf.data() + off + sizeof(len), sv.data(), len);
        }
    }

    static Sha256Digest computeKeyDigest(
        std::uint64_t coordinator_session,
        std::uint64_t native_room_generation,
        std::uint64_t participant_incarnation,
        std::uint64_t encryption_revision,
        std::string_view room_sid,
        std::string_view sender_identity,
        std::string_view wire_msg_id) {
        std::vector<std::uint8_t> material;
        material.reserve(
            4 * sizeof(std::uint64_t) +
            3 * sizeof(std::uint32_t) +
            room_sid.size() + sender_identity.size() + wire_msg_id.size());
        appendU64(material, coordinator_session);
        appendU64(material, native_room_generation);
        appendU64(material, participant_incarnation);
        appendU64(material, encryption_revision);
        appendLengthPrefixed(material, room_sid);
        appendLengthPrefixed(material, sender_identity);
        appendLengthPrefixed(material, wire_msg_id);
        return ComputeSha256Bytes(material.data(), material.size());
    }

    std::vector<Slot> slots_;
    std::uint64_t order_ = 0;
};

} // namespace cohavora::chat
