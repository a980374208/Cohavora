// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/danmaku/danmaku_protocol.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::danmaku {

inline constexpr std::int64_t kLocalCooldownMemberMs = 1000;
inline constexpr std::int64_t kLocalCooldownHostMs = 300;
inline constexpr std::size_t kInboundPerSenderLimit = 3;
inline constexpr std::int64_t kInboundPerSenderWindowMs = 3000;
inline constexpr std::size_t kInboundGlobalLimit = 25;
inline constexpr std::int64_t kInboundGlobalWindowMs = 1000;
inline constexpr std::size_t kDedupSlotCount = 256;
inline constexpr std::int64_t kDedupTtlMs = 5LL * 60 * 1000;
inline constexpr std::size_t kPendingQueueCap = 32;
inline constexpr std::int64_t kPendingMaxWaitMs = 1500;
inline constexpr std::size_t kMaxActiveItems = 64;
inline constexpr std::int64_t kDiscoverThrottleMs = 2000;
inline constexpr float kLaneGapPx = 24.0f;

struct DanmakuViewport {
    std::uint32_t width_px = 1280;
    std::uint32_t height_px = 720;
    std::uint32_t track_count = kDefaultTrackCount;
    std::uint32_t safe_top_inset_px = 0;
    std::uint32_t duration_ms = kDefaultScrollDurationMs;
};

struct DanmakuPolicyState {
    bool enabled = true;
    bool host_only = false;
    std::uint64_t epoch = 0;
    std::uint64_t rev = 0;
};

struct DanmakuRuntimeConfig {
    std::string local_identity;
    std::string local_display_name;
    std::string host_identity;
    bool local_is_host = false;
    bool local_is_cohost = false;
    bool local_visible = true;
};

struct DanmakuSendInput {
    DanmakuStyle style = DanmakuStyle::Scroll;
    std::int32_t color_index = 0;
    DanmakuSizeTier size_tier = DanmakuSizeTier::Normal;
    std::string text;
    float measured_width_px = 0.0f; // optional UI-measured width; 0 -> core estimate
    std::string custom_id; // optional shared message ID (e.g. for chat interop)
};

struct DanmakuLaunchedItem {
    std::int32_t track_index = 0;
    std::int64_t start_time_ms = 0;
    std::uint32_t duration_ms = kDefaultScrollDurationMs;
    float speed_px_per_sec = 0.0f;
    float estimated_width_px = 0.0f;
    std::int32_t color_index = 0;
    DanmakuSizeTier size_tier = DanmakuSizeTier::Normal;
    DanmakuStyle style = DanmakuStyle::Scroll;
    bool is_local = false;
    std::string id;
    std::string sender_identity;
    std::string sender_name;
    std::string text;
};

struct DanmakuStats {
    std::uint64_t admitted_local = 0;
    std::uint64_t admitted_remote = 0;
    std::uint64_t launched_count = 0;
    std::uint64_t dropped_rate_limit_local = 0;
    std::uint64_t dropped_rate_limit_sender = 0;
    std::uint64_t dropped_rate_limit_global = 0;
    std::uint64_t dropped_dedup = 0;
    std::uint64_t dropped_overflow = 0;
    std::uint64_t dropped_expired = 0;
    std::uint64_t dropped_policy = 0;
    std::uint64_t dropped_invalid = 0;
};

enum class DanmakuSendStatus : std::int32_t {
    Ok = 0,
    InvalidInput = 1,
    PolicyDisabled = 2,
    HostOnlyRestricted = 3,
    RateLimited = 4,
    Retired = 5,
};

struct DanmakuSendResult {
    DanmakuSendStatus status = DanmakuSendStatus::Ok;
    std::int32_t retry_after_ms = 0;
    std::optional<std::string> wire_json;
    std::optional<DanmakuLaunchedItem> launched;
    std::string item_id;
    std::string sanitized_text;
};

enum class DanmakuInboundStatus : std::int32_t {
    Admitted = 0,
    InvalidPacket = 1,
    RejectedByPolicy = 2,
    RateLimitedSender = 3,
    RateLimitedGlobal = 4,
    Duplicate = 5,
    Retired = 6,
};

struct DanmakuInboundResult {
    DanmakuInboundStatus status = DanmakuInboundStatus::Admitted;
    bool queued_or_launched = false;
    std::optional<DanmakuLaunchedItem> launched;
};

struct DanmakuPolicyInboundResult {
    bool is_discover = false;
    bool policy_changed = false;
    std::optional<std::string> reply_policy_json;
    DanmakuPolicyState policy;
};

// Fixed-capacity 256-slot contiguous open-addressing deduplication ring storing
// 32-byte SHA-256 digests of (sender_identity, item_id). Zero raw payload retention.
class DanmakuDedupRing final {
public:
    static constexpr std::size_t kSlotCount = kDedupSlotCount;

    [[nodiscard]] bool tryAdmit(
        std::string_view sender_identity,
        std::string_view item_id,
        std::int64_t now_ms);

    void clear() noexcept;
    void clearAndShrink() noexcept;
    [[nodiscard]] std::size_t capacity() const noexcept { return slots_.capacity(); }

private:
    struct Slot {
        bool occupied = false;
        std::array<std::uint8_t, 32> digest{};
        std::int64_t expires_at_ms = 0;
        std::uint64_t insert_order = 0;
    };

    std::vector<Slot> slots_;
    std::uint64_t order_ = 0;
};

// Non-overtaking multi-lane danmaku track allocator with bounded pending ring
// (capacity 32, max wait 1500ms) and bounded active pool (kMaxActiveItems = 64).
class TrackAllocator final {
public:
    TrackAllocator() = default;

    void setViewport(const DanmakuViewport& viewport);
    [[nodiscard]] const DanmakuViewport& viewport() const noexcept { return viewport_; }

    struct SubmitOutcome {
        bool launched_now = false;
        bool queued = false;
        bool dropped_overflow = false;
        std::optional<DanmakuLaunchedItem> launched;
    };

    SubmitOutcome submit(
        DanmakuLaunchedItem candidate,
        std::int64_t now_ms,
        std::uint64_t* out_dropped_overflow = nullptr,
        std::uint64_t* out_dropped_expired = nullptr);

    std::vector<DanmakuLaunchedItem> tick(
        std::int64_t now_ms,
        std::uint64_t* out_dropped_expired = nullptr);

    [[nodiscard]] std::size_t activeCount(std::int64_t now_ms);
    [[nodiscard]] std::size_t pendingCount() const noexcept { return pending_queue_.size(); }

    void clear() noexcept;
    void clearAndShrink() noexcept;

private:
    struct LaneState {
        bool has_last = false;
        std::int64_t start_time_ms = 0;
        std::uint32_t duration_ms = 0;
        float speed_px_per_sec = 0.0f;
        float width_px = 0.0f;
    };

    struct PendingItem {
        DanmakuLaunchedItem item;
        std::int64_t queued_at_ms = 0;
    };

    void pruneExpiredActive(std::int64_t now_ms) noexcept;
    void pruneExpiredPending(std::int64_t now_ms, std::uint64_t* out_dropped_expired) noexcept;
    [[nodiscard]] std::optional<std::int32_t> tryAssignLane(
        const DanmakuLaunchedItem& item,
        std::int64_t now_ms) const noexcept;
    void recordLaunch(DanmakuLaunchedItem& item, std::int32_t track_index, std::int64_t now_ms);

    DanmakuViewport viewport_{};
    std::vector<LaneState> scroll_lanes_{std::vector<LaneState>(kDefaultTrackCount)};
    LaneState pinned_lane_{};
    std::vector<std::int64_t> active_end_times_;
    std::vector<PendingItem> pending_queue_;
};

class DanmakuRuntime final {
public:
    explicit DanmakuRuntime(DanmakuRuntimeConfig config = {});

    void configure(DanmakuRuntimeConfig config);
    void setViewport(const DanmakuViewport& viewport);
    void setLocalVisible(bool visible);
    void setAuthority(std::string host_identity, bool local_is_cohost);

    [[nodiscard]] bool localVisible() const noexcept { return config_.local_visible; }
    [[nodiscard]] const std::string& localIdentity() const noexcept { return config_.local_identity; }
    [[nodiscard]] const std::string& localDisplayName() const noexcept { return config_.local_display_name; }
    [[nodiscard]] bool localIsAuthority() const noexcept {
        return config_.local_is_host || config_.local_is_cohost;
    }
    [[nodiscard]] const DanmakuPolicyState& policy() const noexcept { return policy_; }
    [[nodiscard]] const DanmakuViewport& viewport() const noexcept { return allocator_.viewport(); }
    [[nodiscard]] const DanmakuStats& stats() const noexcept { return stats_; }
    [[nodiscard]] std::size_t activeItemCount(std::int64_t now_ms);
    [[nodiscard]] std::size_t pendingQueueCount() const noexcept { return allocator_.pendingCount(); }

    DanmakuSendResult sendLocal(const DanmakuSendInput& input, std::int64_t now_ms);

    DanmakuInboundResult onInboundFire(
        std::string_view sender_identity,
        std::string_view sender_name,
        bool sender_is_host_or_cohost,
        std::string_view raw_json,
        std::int64_t now_ms);

    DanmakuInboundResult onChatMessage(
        std::string_view sender_identity,
        std::string_view sender_name,
        bool sender_is_host_or_cohost,
        std::string_view message_id,
        std::string_view raw_text,
        std::int64_t now_ms,
        bool is_local = false);

    std::optional<std::string> setPolicy(bool enabled, bool host_only);
    std::optional<std::string> buildDiscoverPacket(std::int64_t now_ms);

    DanmakuPolicyInboundResult onInboundPolicy(
        std::string_view sender_identity,
        bool sender_is_host_or_cohost,
        std::string_view raw_json,
        std::int64_t now_ms);

    std::vector<DanmakuLaunchedItem> tick(std::int64_t now_ms);
    void retire() noexcept;

private:
    struct SenderRateBucket {
        bool occupied = false;
        std::array<std::uint8_t, 32> sender_digest{};
        std::array<std::int64_t, kInboundPerSenderLimit> timestamps{};
        std::uint8_t head = 0;
        std::uint8_t count = 0;
        std::int64_t last_seen_ms = 0;
    };

    bool checkAndRecordSenderRate(std::string_view sender_identity, std::int64_t now_ms);
    bool checkAndRecordGlobalRate(std::int64_t now_ms) noexcept;

    DanmakuRuntimeConfig config_;
    DanmakuPolicyState policy_;
    bool retired_ = false;
    std::uint64_t local_seq_ = 0;
    std::int64_t last_local_send_ms_ = -1;
    std::int64_t last_discover_sent_ms_ = -1;
    std::int64_t last_discover_reply_ms_ = -1;

    std::array<std::int64_t, kInboundGlobalLimit> global_timestamps_{};
    std::size_t global_head_ = 0;
    std::size_t global_count_ = 0;

    std::vector<SenderRateBucket> sender_buckets_;
    DanmakuDedupRing dedup_ring_;
    TrackAllocator allocator_;
    DanmakuStats stats_{};
};

} // namespace cohavora::danmaku
