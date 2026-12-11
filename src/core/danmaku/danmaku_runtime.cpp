// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/danmaku/danmaku_runtime.h"

#include <openssl/evp.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

namespace cohavora::danmaku {
namespace {

constexpr std::size_t kMaxSenderRateBuckets = 256;

std::array<std::uint8_t, 32> Sha256OfParts(
    std::string_view part1,
    std::string_view part2 = {}) noexcept {
    std::array<std::uint8_t, 32> digest{};
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (!ctx) {
        return digest;
    }
    if (EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr) == 1) {
        const auto len1 = static_cast<std::uint32_t>(part1.size());
        EVP_DigestUpdate(ctx, &len1, sizeof(len1));
        if (!part1.empty()) {
            EVP_DigestUpdate(ctx, part1.data(), part1.size());
        }
        const auto len2 = static_cast<std::uint32_t>(part2.size());
        EVP_DigestUpdate(ctx, &len2, sizeof(len2));
        if (!part2.empty()) {
            EVP_DigestUpdate(ctx, part2.data(), part2.size());
        }
        unsigned int out_len = 0;
        EVP_DigestFinal_ex(ctx, digest.data(), &out_len);
    }
    EVP_MD_CTX_free(ctx);
    return digest;
}

std::string MakeLocalDanmakuId(std::uint64_t seq, std::int64_t now_ms) {
    char buf[48];
    const auto ts_part = static_cast<unsigned long long>(now_ms >= 0 ? (now_ms & 0xFFFFFFLL) : 0LL);
    const int n = std::snprintf(
        buf,
        sizeof(buf),
        "d_%llu_%llx",
        static_cast<unsigned long long>(seq),
        ts_part);
    if (n <= 0) {
        return "d_0";
    }
    return std::string(buf, static_cast<std::size_t>(n));
}

SanitizedTextResult SanitizeChatTextForDanmaku(std::string_view raw) {
    SanitizedTextResult fast = SanitizeDanmakuText(raw);
    if (fast.ok) {
        return fast;
    }
    // Truncate long public chat messages safely at UTF-8 codepoint boundaries to <= 80 codepoints.
    std::string normalized;
    normalized.reserve(std::min<std::size_t>(raw.size(), kMaxFirePacketBytes));
    bool pending_space = false;
    bool has_non_space = false;
    std::size_t codepoints = 0;
    bool truncated = false;
    for (std::size_t i = 0; i < raw.size();) {
        const unsigned char b0 = static_cast<unsigned char>(raw[i]);
        std::size_t seq_len = 1;
        std::uint32_t cp = b0;
        if (b0 < 0x80u) {
            seq_len = 1;
        } else if ((b0 & 0xE0u) == 0xC0u && i + 1 < raw.size()) {
            const unsigned char b1 = static_cast<unsigned char>(raw[i + 1]);
            if ((b1 & 0xC0u) == 0x80u) {
                seq_len = 2;
                cp = ((b0 & 0x1Fu) << 6) | (b1 & 0x3Fu);
            } else {
                ++i;
                continue;
            }
        } else if ((b0 & 0xF0u) == 0xE0u && i + 2 < raw.size()) {
            const unsigned char b1 = static_cast<unsigned char>(raw[i + 1]);
            const unsigned char b2 = static_cast<unsigned char>(raw[i + 2]);
            if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
                seq_len = 3;
                cp = ((b0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu);
            } else {
                ++i;
                continue;
            }
        } else if ((b0 & 0xF8u) == 0xF0u && i + 3 < raw.size()) {
            const unsigned char b1 = static_cast<unsigned char>(raw[i + 1]);
            const unsigned char b2 = static_cast<unsigned char>(raw[i + 2]);
            const unsigned char b3 = static_cast<unsigned char>(raw[i + 3]);
            if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u) {
                seq_len = 4;
                cp = ((b0 & 0x07u) << 18) | ((b1 & 0x3Fu) << 12) | ((b2 & 0x3Fu) << 6) | (b3 & 0x3Fu);
            } else {
                ++i;
                continue;
            }
        } else {
            ++i;
            continue;
        }
        i += seq_len;

        if (cp < 0x20u && cp != '\t' && cp != '\n' && cp != '\r') continue;
        if (cp == 0x7Fu || (cp >= 0x80u && cp <= 0x9Fu)) continue;
        if (cp == 0xFEFFu || (cp >= 0x202Au && cp <= 0x202Eu) || (cp >= 0x2066u && cp <= 0x2069u)) continue;

        if (cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == 0x3000u) {
            if (has_non_space) pending_space = true;
            continue;
        }
        const std::size_t extra_cp = pending_space ? 2u : 1u;
        if (codepoints + extra_cp > kMaxTextCodepoints - 1u) {
            truncated = true;
            break;
        }
        if (pending_space) {
            normalized.push_back(' ');
            ++codepoints;
            pending_space = false;
        }
        if (normalized.size() + seq_len + 3u > kMaxFirePacketBytes) {
            truncated = true;
            break;
        }
        normalized.append(raw.substr(i - seq_len, seq_len));
        ++codepoints;
        has_non_space = true;
    }
    if (truncated && !normalized.empty()) {
        normalized.append("\xE2\x80\xA6");
    }
    return SanitizeDanmakuText(normalized);
}

DanmakuViewport NormalizeViewport(const DanmakuViewport& vp) noexcept {
    DanmakuViewport out = vp;
    out.width_px = (std::max)(out.width_px, 64u);
    out.height_px = (std::max)(out.height_px, 64u);
    out.track_count = std::clamp(out.track_count, 1u, 24u);
    out.duration_ms = (std::max)(out.duration_ms, 500u);
    return out;
}

bool IsPriorityItem(const DanmakuLaunchedItem& item) noexcept {
    return item.is_local || item.style == DanmakuStyle::TopPinned;
}

} // namespace

bool DanmakuDedupRing::tryAdmit(
    std::string_view sender_identity,
    std::string_view item_id,
    std::int64_t now_ms) {
    if (item_id.empty()) {
        return false;
    }
    if (slots_.empty()) {
        slots_.resize(kSlotCount);
    }

    const auto digest = Sha256OfParts(sender_identity, item_id);
    std::uint64_t h = 0;
    std::memcpy(&h, digest.data(), sizeof(h));
    const std::size_t start = static_cast<std::size_t>(h & (kSlotCount - 1));

    std::size_t first_reusable = kSlotCount;
    std::size_t oldest_idx = start;
    std::uint64_t oldest_order = UINT64_MAX;

    for (std::size_t step = 0; step < kSlotCount; ++step) {
        const std::size_t idx = (start + step) & (kSlotCount - 1);
        Slot& slot = slots_[idx];
        if (!slot.occupied) {
            if (first_reusable == kSlotCount) {
                first_reusable = idx;
            }
            break;
        }
        if (slot.expires_at_ms <= now_ms) {
            slot.occupied = false;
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
    target.occupied = true;
    target.digest = digest;
    target.expires_at_ms = now_ms + kDedupTtlMs;
    target.insert_order = ++order_;
    return true;
}

void DanmakuDedupRing::clear() noexcept {
    for (auto& slot : slots_) {
        slot.occupied = false;
    }
    order_ = 0;
}

void DanmakuDedupRing::clearAndShrink() noexcept {
    std::vector<Slot>{}.swap(slots_);
    order_ = 0;
}

void TrackAllocator::setViewport(const DanmakuViewport& viewport) {
    const DanmakuViewport normalized = NormalizeViewport(viewport);
    const bool track_count_changed = normalized.track_count != scroll_lanes_.size();
    viewport_ = normalized;
    if (track_count_changed) {
        scroll_lanes_.resize(viewport_.track_count);
    }
}

void TrackAllocator::pruneExpiredActive(std::int64_t now_ms) noexcept {
    std::erase_if(active_end_times_, [now_ms](std::int64_t end_ms) {
        return end_ms <= now_ms;
    });
}

void TrackAllocator::pruneExpiredPending(
    std::int64_t now_ms,
    std::uint64_t* out_dropped_expired) noexcept {
    auto it = pending_queue_.begin();
    while (it != pending_queue_.end()) {
        if (now_ms - it->queued_at_ms > kPendingMaxWaitMs) {
            it = pending_queue_.erase(it);
            if (out_dropped_expired) {
                ++(*out_dropped_expired);
            }
        } else {
            ++it;
        }
    }
}

std::optional<std::int32_t> TrackAllocator::tryAssignLane(
    const DanmakuLaunchedItem& item,
    std::int64_t now_ms) const noexcept {
    if (item.style == DanmakuStyle::TopPinned) {
        if (!pinned_lane_.has_last ||
            now_ms >= pinned_lane_.start_time_ms + static_cast<std::int64_t>(pinned_lane_.duration_ms)) {
            return 0;
        }
        return std::nullopt;
    }

    const double vp_width = static_cast<double>(viewport_.width_px);
    const double duration_s = static_cast<double>(viewport_.duration_ms) / 1000.0;
    const double item_width = static_cast<double>(
        item.estimated_width_px > 0.0f
            ? item.estimated_width_px
            : EstimateTextWidthPx(item.text, item.size_tier));
    const double v_new = (vp_width + item_width) / duration_s;

    for (std::size_t lane_idx = 0; lane_idx < scroll_lanes_.size(); ++lane_idx) {
        const LaneState& prev = scroll_lanes_[lane_idx];
        if (!prev.has_last) {
            return static_cast<std::int32_t>(lane_idx);
        }
        const std::int64_t prev_end_ms = prev.start_time_ms + static_cast<std::int64_t>(prev.duration_ms);
        if (now_ms >= prev_end_ms) {
            return static_cast<std::int32_t>(lane_idx);
        }
        if (now_ms <= prev.start_time_ms) {
            continue;
        }

        const double elapsed_s = static_cast<double>(now_ms - prev.start_time_ms) / 1000.0;
        const double v_prev = static_cast<double>(prev.speed_px_per_sec);
        const double x_prev = vp_width - v_prev * elapsed_s;

        // 1. Current non-overlap condition at right entry boundary.
        if (x_prev + static_cast<double>(prev.width_px) + static_cast<double>(kLaneGapPx) > vp_width) {
            continue;
        }

        // 2. Non-overtaking condition before prev exits the left boundary.
        if (v_new > v_prev && v_prev > 0.0) {
            const double t_remain_s = (x_prev + static_cast<double>(prev.width_px)) / v_prev;
            if (t_remain_s > 0.0 &&
                v_new * t_remain_s > vp_width - static_cast<double>(kLaneGapPx)) {
                continue;
            }
        }

        return static_cast<std::int32_t>(lane_idx);
    }

    return std::nullopt;
}

void TrackAllocator::recordLaunch(
    DanmakuLaunchedItem& item,
    std::int32_t track_index,
    std::int64_t now_ms) {
    if (item.estimated_width_px <= 0.0f) {
        item.estimated_width_px = EstimateTextWidthPx(item.text, item.size_tier);
    }
    item.track_index = track_index;
    item.start_time_ms = now_ms;

    if (item.style == DanmakuStyle::TopPinned) {
        item.duration_ms = kTopPinnedDurationMs;
        item.speed_px_per_sec = 0.0f;
        pinned_lane_.has_last = true;
        pinned_lane_.start_time_ms = now_ms;
        pinned_lane_.duration_ms = kTopPinnedDurationMs;
        pinned_lane_.speed_px_per_sec = 0.0f;
        pinned_lane_.width_px = item.estimated_width_px;
    } else {
        item.duration_ms = viewport_.duration_ms;
        const float duration_s = static_cast<float>(viewport_.duration_ms) / 1000.0f;
        item.speed_px_per_sec = (static_cast<float>(viewport_.width_px) + item.estimated_width_px) / duration_s;
        if (track_index >= 0 && static_cast<std::size_t>(track_index) < scroll_lanes_.size()) {
            LaneState& lane = scroll_lanes_[static_cast<std::size_t>(track_index)];
            lane.has_last = true;
            lane.start_time_ms = now_ms;
            lane.duration_ms = viewport_.duration_ms;
            lane.speed_px_per_sec = item.speed_px_per_sec;
            lane.width_px = item.estimated_width_px;
        }
    }

    active_end_times_.push_back(now_ms + static_cast<std::int64_t>(item.duration_ms));
}

TrackAllocator::SubmitOutcome TrackAllocator::submit(
    DanmakuLaunchedItem candidate,
    std::int64_t now_ms,
    std::uint64_t* out_dropped_overflow,
    std::uint64_t* out_dropped_expired) {
    SubmitOutcome outcome;
    pruneExpiredActive(now_ms);
    pruneExpiredPending(now_ms, out_dropped_expired);

    if (candidate.estimated_width_px <= 0.0f) {
        candidate.estimated_width_px = EstimateTextWidthPx(candidate.text, candidate.size_tier);
    }

    if (active_end_times_.size() < kMaxActiveItems) {
        if (const auto lane = tryAssignLane(candidate, now_ms); lane.has_value()) {
            recordLaunch(candidate, *lane, now_ms);
            outcome.launched_now = true;
            outcome.launched = std::move(candidate);
            return outcome;
        }
    }

    if (pending_queue_.size() >= kPendingQueueCap) {
        if (!IsPriorityItem(candidate)) {
            outcome.dropped_overflow = true;
            if (out_dropped_overflow) {
                ++(*out_dropped_overflow);
            }
            return outcome;
        }
        // Priority item (local or host TopPinned): evict oldest non-priority queued item first.
        auto victim = std::find_if(
            pending_queue_.begin(),
            pending_queue_.end(),
            [](const PendingItem& p) { return !IsPriorityItem(p.item); });
        if (victim == pending_queue_.end()) {
            victim = pending_queue_.begin();
        }
        pending_queue_.erase(victim);
        if (out_dropped_overflow) {
            ++(*out_dropped_overflow);
        }
    }

    pending_queue_.push_back(PendingItem{std::move(candidate), now_ms});
    outcome.queued = true;
    return outcome;
}

std::vector<DanmakuLaunchedItem> TrackAllocator::tick(
    std::int64_t now_ms,
    std::uint64_t* out_dropped_expired) {
    std::vector<DanmakuLaunchedItem> launched;
    pruneExpiredActive(now_ms);
    pruneExpiredPending(now_ms, out_dropped_expired);

    auto it = pending_queue_.begin();
    while (it != pending_queue_.end() && active_end_times_.size() < kMaxActiveItems) {
        if (const auto lane = tryAssignLane(it->item, now_ms); lane.has_value()) {
            DanmakuLaunchedItem ready = std::move(it->item);
            it = pending_queue_.erase(it);
            recordLaunch(ready, *lane, now_ms);
            launched.push_back(std::move(ready));
        } else {
            ++it;
        }
    }
    return launched;
}

std::size_t TrackAllocator::activeCount(std::int64_t now_ms) {
    pruneExpiredActive(now_ms);
    return active_end_times_.size();
}

void TrackAllocator::clear() noexcept {
    for (auto& lane : scroll_lanes_) {
        lane = LaneState{};
    }
    pinned_lane_ = LaneState{};
    active_end_times_.clear();
    pending_queue_.clear();
}

void TrackAllocator::clearAndShrink() noexcept {
    clear();
    std::vector<std::int64_t>{}.swap(active_end_times_);
    std::vector<PendingItem>{}.swap(pending_queue_);
}

DanmakuRuntime::DanmakuRuntime(DanmakuRuntimeConfig config)
    : config_(std::move(config)) {}

void DanmakuRuntime::configure(DanmakuRuntimeConfig config) {
    config_ = std::move(config);
    retired_ = false;
    if (!config_.local_visible) {
        allocator_.clear();
    }
}

void DanmakuRuntime::setViewport(const DanmakuViewport& viewport) {
    allocator_.setViewport(viewport);
}

void DanmakuRuntime::setLocalVisible(bool visible) {
    config_.local_visible = visible;
    if (!visible) {
        allocator_.clear();
    }
}

void DanmakuRuntime::setAuthority(std::string host_identity, bool local_is_cohost) {
    const bool was_host = config_.local_is_host;
    config_.host_identity = std::move(host_identity);
    config_.local_is_host =
        !config_.host_identity.empty() && config_.host_identity == config_.local_identity;
    config_.local_is_cohost = local_is_cohost;

    if (!was_host && config_.local_is_host) {
        ++policy_.epoch;
        ++policy_.rev;
    }
}

std::size_t DanmakuRuntime::activeItemCount(std::int64_t now_ms) {
    return allocator_.activeCount(now_ms);
}

bool DanmakuRuntime::checkAndRecordSenderRate(std::string_view sender_identity, std::int64_t now_ms) {
    const auto digest = Sha256OfParts(sender_identity);
    std::size_t free_idx = sender_buckets_.size();
    std::size_t oldest_idx = 0;
    std::int64_t oldest_seen = INT64_MAX;

    for (std::size_t i = 0; i < sender_buckets_.size(); ++i) {
        SenderRateBucket& bucket = sender_buckets_[i];
        if (!bucket.occupied) {
            if (free_idx == sender_buckets_.size()) {
                free_idx = i;
            }
            continue;
        }
        // Pop expired entries in this bucket
        while (bucket.count > 0 &&
               now_ms - bucket.timestamps[bucket.head] >= kInboundPerSenderWindowMs) {
            bucket.head = static_cast<std::uint8_t>((bucket.head + 1) % kInboundPerSenderLimit);
            --bucket.count;
        }
        if (bucket.sender_digest == digest) {
            bucket.last_seen_ms = now_ms;
            if (bucket.count >= kInboundPerSenderLimit) {
                return false;
            }
            const std::size_t tail =
                (static_cast<std::size_t>(bucket.head) + bucket.count) % kInboundPerSenderLimit;
            bucket.timestamps[tail] = now_ms;
            ++bucket.count;
            return true;
        }
        if (bucket.count == 0 && now_ms - bucket.last_seen_ms >= kInboundPerSenderWindowMs) {
            bucket.occupied = false;
            if (free_idx == sender_buckets_.size()) {
                free_idx = i;
            }
            continue;
        }
        if (bucket.last_seen_ms < oldest_seen) {
            oldest_seen = bucket.last_seen_ms;
            oldest_idx = i;
        }
    }

    std::size_t target_idx = free_idx;
    if (target_idx == sender_buckets_.size()) {
        if (sender_buckets_.size() < kMaxSenderRateBuckets) {
            sender_buckets_.emplace_back();
        } else {
            target_idx = oldest_idx;
        }
    }
    SenderRateBucket& target = sender_buckets_[target_idx];
    target.occupied = true;
    target.sender_digest = digest;
    target.head = 0;
    target.count = 1;
    target.timestamps[0] = now_ms;
    target.last_seen_ms = now_ms;
    return true;
}

bool DanmakuRuntime::checkAndRecordGlobalRate(std::int64_t now_ms) noexcept {
    while (global_count_ > 0 &&
           now_ms - global_timestamps_[global_head_] >= kInboundGlobalWindowMs) {
        global_head_ = (global_head_ + 1) % kInboundGlobalLimit;
        --global_count_;
    }
    if (global_count_ >= kInboundGlobalLimit) {
        return false;
    }
    const std::size_t tail = (global_head_ + global_count_) % kInboundGlobalLimit;
    global_timestamps_[tail] = now_ms;
    ++global_count_;
    return true;
}

DanmakuSendResult DanmakuRuntime::sendLocal(const DanmakuSendInput& input, std::int64_t now_ms) {
    DanmakuSendResult result;
    if (retired_) {
        result.status = DanmakuSendStatus::Retired;
        return result;
    }
    if (!policy_.enabled) {
        ++stats_.dropped_policy;
        result.status = DanmakuSendStatus::PolicyDisabled;
        return result;
    }
    if (policy_.host_only && !localIsAuthority()) {
        ++stats_.dropped_policy;
        result.status = DanmakuSendStatus::HostOnlyRestricted;
        return result;
    }
    if (input.color_index < kMinColorIndex || input.color_index > kMaxColorIndex) {
        ++stats_.dropped_invalid;
        result.status = DanmakuSendStatus::InvalidInput;
        return result;
    }

    const SanitizedTextResult sanitized = SanitizeDanmakuText(input.text);
    if (!sanitized.ok) {
        ++stats_.dropped_invalid;
        result.status = DanmakuSendStatus::InvalidInput;
        return result;
    }

    const std::int64_t cooldown_ms =
        localIsAuthority() ? kLocalCooldownHostMs : kLocalCooldownMemberMs;
    if (last_local_send_ms_ >= 0 && now_ms - last_local_send_ms_ < cooldown_ms) {
        ++stats_.dropped_rate_limit_local;
        result.status = DanmakuSendStatus::RateLimited;
        result.retry_after_ms = static_cast<std::int32_t>(cooldown_ms - (now_ms - last_local_send_ms_));
        return result;
    }

    const DanmakuStyle effective_style =
        (input.style == DanmakuStyle::TopPinned && localIsAuthority())
            ? DanmakuStyle::TopPinned
            : DanmakuStyle::Scroll;

    const std::uint64_t next_seq = ++local_seq_;
    DanmakuFirePacket pkt;
    pkt.version = kProtocolVersion;
    pkt.id = (!input.custom_id.empty() && IsValidDanmakuId(input.custom_id))
        ? input.custom_id
        : MakeLocalDanmakuId(next_seq, now_ms);
    pkt.seq = next_seq;
    pkt.ts_ms = now_ms;
    pkt.text = sanitized.text;
    pkt.style = effective_style;
    pkt.color_index = input.color_index;
    pkt.size_tier = input.size_tier;

    const auto wire = EncodeDanmakuFire(pkt);
    if (!wire.has_value()) {
        ++stats_.dropped_invalid;
        result.status = DanmakuSendStatus::InvalidInput;
        return result;
    }

    last_local_send_ms_ = now_ms;
    ++stats_.admitted_local;
    (void)dedup_ring_.tryAdmit(config_.local_identity, pkt.id, now_ms);

    result.status = DanmakuSendStatus::Ok;
    result.wire_json = *wire;
    result.item_id = pkt.id;
    result.sanitized_text = pkt.text;

    if (config_.local_visible) {
        DanmakuLaunchedItem candidate;
        candidate.id = pkt.id;
        candidate.sender_identity = config_.local_identity;
        candidate.sender_name =
            config_.local_display_name.empty() ? config_.local_identity : config_.local_display_name;
        candidate.text = pkt.text;
        candidate.style = pkt.style;
        candidate.color_index = pkt.color_index;
        candidate.size_tier = pkt.size_tier;
        candidate.is_local = true;
        candidate.estimated_width_px = input.measured_width_px > 0.0f
            ? input.measured_width_px
            : EstimateTextWidthPx(pkt.text, pkt.size_tier);

        const auto submit = allocator_.submit(
            std::move(candidate),
            now_ms,
            &stats_.dropped_overflow,
            &stats_.dropped_expired);
        if (submit.launched_now && submit.launched.has_value()) {
            ++stats_.launched_count;
            result.launched = submit.launched;
        }
    }

    return result;
}

DanmakuInboundResult DanmakuRuntime::onInboundFire(
    std::string_view sender_identity,
    std::string_view sender_name,
    bool sender_is_host_or_cohost,
    std::string_view raw_json,
    std::int64_t now_ms) {
    DanmakuInboundResult result;
    if (retired_) {
        result.status = DanmakuInboundStatus::Retired;
        return result;
    }
    if (sender_identity.empty()) {
        ++stats_.dropped_invalid;
        result.status = DanmakuInboundStatus::InvalidPacket;
        return result;
    }
    if (!policy_.enabled || (policy_.host_only && !sender_is_host_or_cohost)) {
        ++stats_.dropped_policy;
        result.status = DanmakuInboundStatus::RejectedByPolicy;
        return result;
    }

    const auto pkt = DecodeDanmakuFire(raw_json);
    if (!pkt.has_value()) {
        ++stats_.dropped_invalid;
        result.status = DanmakuInboundStatus::InvalidPacket;
        return result;
    }

    if (!dedup_ring_.tryAdmit(sender_identity, pkt->id, now_ms)) {
        ++stats_.dropped_dedup;
        result.status = DanmakuInboundStatus::Duplicate;
        return result;
    }

    if (!checkAndRecordSenderRate(sender_identity, now_ms)) {
        ++stats_.dropped_rate_limit_sender;
        result.status = DanmakuInboundStatus::RateLimitedSender;
        return result;
    }

    if (!checkAndRecordGlobalRate(now_ms)) {
        ++stats_.dropped_rate_limit_global;
        result.status = DanmakuInboundStatus::RateLimitedGlobal;
        return result;
    }

    ++stats_.admitted_remote;
    result.status = DanmakuInboundStatus::Admitted;

    if (!config_.local_visible) {
        return result;
    }

    DanmakuLaunchedItem candidate;
    candidate.id = pkt->id;
    candidate.sender_identity = std::string(sender_identity);
    candidate.sender_name =
        sender_name.empty() ? std::string(sender_identity) : std::string(sender_name);
    candidate.text = pkt->text;
    candidate.style =
        (pkt->style == DanmakuStyle::TopPinned && sender_is_host_or_cohost)
            ? DanmakuStyle::TopPinned
            : DanmakuStyle::Scroll;
    candidate.color_index = pkt->color_index;
    candidate.size_tier = pkt->size_tier;
    candidate.is_local = (!config_.local_identity.empty() && sender_identity == config_.local_identity);
    candidate.estimated_width_px = EstimateTextWidthPx(pkt->text, pkt->size_tier);

    const auto submit = allocator_.submit(
        std::move(candidate),
        now_ms,
        &stats_.dropped_overflow,
        &stats_.dropped_expired);
    result.queued_or_launched = submit.launched_now || submit.queued;
    if (submit.launched_now && submit.launched.has_value()) {
        ++stats_.launched_count;
        result.launched = submit.launched;
    }
    return result;
}

DanmakuInboundResult DanmakuRuntime::onChatMessage(
    std::string_view sender_identity,
    std::string_view sender_name,
    bool sender_is_host_or_cohost,
    std::string_view message_id,
    std::string_view raw_text,
    std::int64_t now_ms,
    bool is_local) {
    DanmakuInboundResult result;
    if (retired_) {
        result.status = DanmakuInboundStatus::Retired;
        return result;
    }
    if (sender_identity.empty()) {
        ++stats_.dropped_invalid;
        result.status = DanmakuInboundStatus::InvalidPacket;
        return result;
    }
    if (!policy_.enabled || (policy_.host_only && !sender_is_host_or_cohost)) {
        ++stats_.dropped_policy;
        result.status = DanmakuInboundStatus::RejectedByPolicy;
        return result;
    }

    const SanitizedTextResult sanitized = SanitizeChatTextForDanmaku(raw_text);
    if (!sanitized.ok) {
        ++stats_.dropped_invalid;
        result.status = DanmakuInboundStatus::InvalidPacket;
        return result;
    }

    const std::string dedup_id = message_id.empty()
        ? ("chat-" + std::to_string(now_ms) + "-" + std::to_string(++local_seq_))
        : std::string(message_id);
    if (!dedup_ring_.tryAdmit(sender_identity, dedup_id, now_ms)) {
        ++stats_.dropped_dedup;
        result.status = DanmakuInboundStatus::Duplicate;
        return result;
    }

    if (!is_local) {
        if (!checkAndRecordSenderRate(sender_identity, now_ms)) {
            ++stats_.dropped_rate_limit_sender;
            result.status = DanmakuInboundStatus::RateLimitedSender;
            return result;
        }
        if (!checkAndRecordGlobalRate(now_ms)) {
            ++stats_.dropped_rate_limit_global;
            result.status = DanmakuInboundStatus::RateLimitedGlobal;
            return result;
        }
        ++stats_.admitted_remote;
    } else {
        ++stats_.admitted_local;
    }
    result.status = DanmakuInboundStatus::Admitted;

    if (!config_.local_visible) {
        return result;
    }

    DanmakuLaunchedItem candidate;
    candidate.id = dedup_id;
    candidate.sender_identity = std::string(sender_identity);
    candidate.sender_name =
        sender_name.empty() ? std::string(sender_identity) : std::string(sender_name);
    candidate.text = sanitized.text;
    candidate.style = DanmakuStyle::Scroll;
    candidate.color_index = 0;
    candidate.size_tier = DanmakuSizeTier::Normal;
    candidate.is_local = is_local || (!config_.local_identity.empty() && sender_identity == config_.local_identity);
    candidate.estimated_width_px = EstimateTextWidthPx(sanitized.text, DanmakuSizeTier::Normal);

    const auto submit = allocator_.submit(
        std::move(candidate),
        now_ms,
        &stats_.dropped_overflow,
        &stats_.dropped_expired);
    result.queued_or_launched = submit.launched_now || submit.queued;
    if (submit.launched_now && submit.launched.has_value()) {
        ++stats_.launched_count;
        result.launched = submit.launched;
    }
    return result;
}

std::optional<std::string> DanmakuRuntime::setPolicy(bool enabled, bool host_only) {
    if (retired_ || !localIsAuthority()) {
        return std::nullopt;
    }
    policy_.enabled = enabled;
    policy_.host_only = host_only;
    ++policy_.rev;

    DanmakuPolicyPacket pkt;
    pkt.version = kProtocolVersion;
    pkt.discover = false;
    pkt.epoch = policy_.epoch;
    pkt.rev = policy_.rev;
    pkt.enabled = policy_.enabled;
    pkt.host_only = policy_.host_only;
    return EncodeDanmakuPolicy(pkt);
}

std::optional<std::string> DanmakuRuntime::buildDiscoverPacket(std::int64_t now_ms) {
    if (retired_ || config_.local_is_host) {
        return std::nullopt;
    }
    if (last_discover_sent_ms_ >= 0 && now_ms - last_discover_sent_ms_ < kDiscoverThrottleMs) {
        return std::nullopt;
    }
    last_discover_sent_ms_ = now_ms;
    DanmakuPolicyPacket pkt;
    pkt.version = kProtocolVersion;
    pkt.discover = true;
    return EncodeDanmakuPolicy(pkt);
}

DanmakuPolicyInboundResult DanmakuRuntime::onInboundPolicy(
    std::string_view sender_identity,
    bool sender_is_host_or_cohost,
    std::string_view raw_json,
    std::int64_t now_ms) {
    DanmakuPolicyInboundResult result;
    result.policy = policy_;
    if (retired_ || sender_identity.empty()) {
        return result;
    }

    const auto pkt = DecodeDanmakuPolicy(raw_json);
    if (!pkt.has_value()) {
        return result;
    }

    if (pkt->discover) {
        result.is_discover = true;
        if (config_.local_is_host &&
            (last_discover_reply_ms_ < 0 || now_ms - last_discover_reply_ms_ >= 200)) {
            last_discover_reply_ms_ = now_ms;
            DanmakuPolicyPacket reply;
            reply.version = kProtocolVersion;
            reply.discover = false;
            reply.epoch = policy_.epoch;
            reply.rev = policy_.rev;
            reply.enabled = policy_.enabled;
            reply.host_only = policy_.host_only;
            result.reply_policy_json = EncodeDanmakuPolicy(reply);
        }
        return result;
    }

    if (!sender_is_host_or_cohost) {
        return result;
    }

    const bool newer = (pkt->epoch > policy_.epoch) ||
                       (pkt->epoch == policy_.epoch && pkt->rev > policy_.rev);
    if (newer) {
        policy_.epoch = pkt->epoch;
        policy_.rev = pkt->rev;
        policy_.enabled = pkt->enabled;
        policy_.host_only = pkt->host_only;
        result.policy_changed = true;
        result.policy = policy_;
    }
    return result;
}

std::vector<DanmakuLaunchedItem> DanmakuRuntime::tick(std::int64_t now_ms) {
    if (retired_ || !config_.local_visible) {
        return {};
    }
    auto launched = allocator_.tick(now_ms, &stats_.dropped_expired);
    stats_.launched_count += launched.size();
    return launched;
}

void DanmakuRuntime::retire() noexcept {
    retired_ = true;
    allocator_.clearAndShrink();
    dedup_ring_.clearAndShrink();
    std::vector<SenderRateBucket>{}.swap(sender_buckets_);
    global_head_ = 0;
    global_count_ = 0;
}

} // namespace cohavora::danmaku
