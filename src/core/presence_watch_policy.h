// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cohavora::presence {

enum class ViewportSource : std::int32_t {
    Page = 0,
    Picker = 1,
};

struct WatchDispatchPlan {
    bool should_send = false;
    std::vector<std::string> fixed_ids;
    std::vector<std::string> viewport_ids;
};

/**
 * Pure C++ presence watch batching, deduplication, sorting, capacity capping,
 * Picker-over-Page priority, and 150ms coalesce window shared across hosts.
 */
class PresenceWatchCoordinator final {
public:
    static constexpr std::size_t kMaxFixedIds = 500;
    static constexpr std::size_t kMaxViewportIds = 200;
    static constexpr std::int64_t kCoalesceWindowMs = 150;

    [[nodiscard]] std::uint64_t authGeneration() const noexcept { return auth_generation_; }
    [[nodiscard]] const std::vector<std::string> &fixedIds() const noexcept { return fixed_ids_; }
    [[nodiscard]] std::vector<std::string> effectiveViewportIds() const;

    void Reset(std::uint64_t auth_gen);

    WatchDispatchPlan SetFixedIds(
        std::uint64_t auth_gen,
        std::vector<std::string> ids,
        bool stream_connected);

    std::int64_t SetViewportIds(
        std::uint64_t auth_gen,
        ViewportSource source,
        std::vector<std::string> ids,
        std::int64_t now_ms);

    std::int64_t ClearViewportSource(
        std::uint64_t auth_gen,
        ViewportSource source,
        std::int64_t now_ms);

    [[nodiscard]] std::int64_t NextDueDelayMs(std::int64_t now_ms) const noexcept;

    WatchDispatchPlan FlushIfDue(
        std::uint64_t auth_gen,
        std::int64_t now_ms,
        bool stream_connected,
        bool force = false);

    WatchDispatchPlan OnStreamConnected(std::uint64_t auth_gen);
    void OnStreamDisconnected(std::uint64_t auth_gen);

private:
    static std::vector<std::string> normalizeSortedCapped(
        std::vector<std::string> ids,
        std::size_t cap);

    std::uint64_t auth_generation_ = 0;
    std::vector<std::string> fixed_ids_;
    std::vector<std::string> page_ids_;
    std::vector<std::string> picker_ids_;
    bool has_picker_ = false;
    std::vector<std::string> last_sent_fixed_;
    std::vector<std::string> last_sent_viewport_;
    bool has_sent_fixed_ = false;
    bool has_sent_viewport_ = false;
    bool viewport_dirty_ = false;
    std::int64_t coalesce_deadline_ms_ = 0;
};

} // namespace cohavora::presence
