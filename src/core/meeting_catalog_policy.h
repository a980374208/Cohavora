// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace cohavora::catalog {

std::string NormalizeMeetingIdentifier(std::string_view raw);

bool MatchesActiveMeeting(
    std::string_view session_active_id,
    std::string_view session_active_code,
    std::string_view engine_active_id,
    std::string_view engine_active_code,
    std::string_view candidate_id,
    std::string_view candidate_code);

struct RefreshBeginResult {
    bool accepted = false;
    bool ignored_stale = false;
    std::uint64_t generation = 0;
};

struct RefreshCompleteResult {
    bool accepted = false;
    bool commit_snapshot = false;
    bool deferred_due_to_write = false;
    bool ignored_stale = false;
    bool clear_loading = false;
    bool pending_refresh = false;
};

struct WriteBeginResult {
    bool accepted = false;
    bool ignored_stale = false;
    std::uint64_t write_id = 0;
};

struct WriteCompleteResult {
    bool accepted = false;
    bool ignored_stale = false;
    bool should_refresh_upcoming = false;
    bool should_refresh_history = false;
};

/**
 * Pure C++ state coordinator for upcoming/history/detail meeting catalog
 * refreshes, write-in-flight coalescing, and active room projection.
 */
class MeetingCatalogCoordinator final {
public:
    static constexpr std::size_t kMaxDetailEntries = 512;

    [[nodiscard]] std::uint64_t authGeneration() const noexcept { return auth_generation_; }
    [[nodiscard]] std::uint64_t upcomingGeneration() const noexcept { return upcoming_generation_; }
    [[nodiscard]] std::uint64_t historyGeneration() const noexcept { return history_generation_; }
    [[nodiscard]] std::size_t inFlightWriteCount() const noexcept { return active_writes_.size(); }
    [[nodiscard]] bool upcomingRefreshPending() const noexcept { return upcoming_refresh_pending_; }
    [[nodiscard]] const std::string &activeMeetingId() const noexcept { return active_meeting_id_; }
    [[nodiscard]] const std::string &activeMeetingCode() const noexcept { return active_meeting_code_; }
    [[nodiscard]] std::uint64_t staleResponseCount() const noexcept { return stale_response_count_; }

    void ResetForAuthGeneration(std::uint64_t auth_gen);

    RefreshBeginResult BeginUpcomingRefresh(std::uint64_t auth_gen);
    RefreshCompleteResult CompleteUpcomingRefresh(
        std::uint64_t auth_gen,
        std::uint64_t list_gen,
        bool ok);

    RefreshBeginResult BeginHistoryRefresh(std::uint64_t auth_gen);
    RefreshCompleteResult CompleteHistoryRefresh(
        std::uint64_t auth_gen,
        std::uint64_t list_gen,
        bool ok);

    RefreshBeginResult BeginDetailRefresh(
        std::uint64_t auth_gen,
        const std::string &meeting_id);
    RefreshCompleteResult CompleteDetailRefresh(
        std::uint64_t auth_gen,
        const std::string &meeting_id,
        std::uint64_t detail_gen,
        bool ok);

    WriteBeginResult BeginWriteOperation(std::uint64_t auth_gen);
    WriteCompleteResult CompleteWriteOperation(
        std::uint64_t auth_gen,
        std::uint64_t write_id,
        bool ok,
        bool also_refresh_history = false);

    bool SetActiveMeeting(
        std::uint64_t auth_gen,
        const std::string &meeting_id,
        const std::string &meeting_code);

private:
    std::uint64_t auth_generation_ = 0;
    std::uint64_t upcoming_generation_ = 0;
    std::uint64_t min_valid_upcoming_gen_ = 0;
    std::uint64_t history_generation_ = 0;
    std::uint64_t min_valid_history_gen_ = 0;
    std::uint64_t detail_seq_ = 0;
    std::uint64_t upcoming_detail_watermark_ = 0;
    std::uint64_t write_seq_ = 0;
    std::unordered_set<std::uint64_t> active_writes_;
    bool upcoming_refresh_pending_ = false;
    bool history_refresh_pending_ = false;
    std::uint64_t stale_response_count_ = 0;
    std::unordered_map<std::string, std::uint64_t> detail_generations_;
    std::string active_meeting_id_;
    std::string active_meeting_code_;
};

} // namespace cohavora::catalog
