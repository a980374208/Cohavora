// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/meeting_catalog_policy.h"

#include <cctype>

namespace cohavora::catalog {

std::string NormalizeMeetingIdentifier(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char ch : raw) {
        if (std::isspace(ch) || ch == '-' || ch == '_') continue;
        if (ch < 0x80) {
            out.push_back(static_cast<char>(std::toupper(ch)));
        } else {
            out.push_back(static_cast<char>(ch));
        }
    }
    return out;
}

bool MatchesActiveMeeting(
    std::string_view session_active_id,
    std::string_view session_active_code,
    std::string_view engine_active_id,
    std::string_view engine_active_code,
    std::string_view candidate_id,
    std::string_view candidate_code) {
    const std::string target_id = NormalizeMeetingIdentifier(candidate_id);
    const std::string target_code = NormalizeMeetingIdentifier(candidate_code);
    if (target_id.empty() && target_code.empty()) return false;

    const auto matches_target = [&](std::string_view active_norm) {
        return !active_norm.empty() &&
            ((!target_id.empty() && active_norm == target_id) ||
             (!target_code.empty() && active_norm == target_code));
    };

    return matches_target(NormalizeMeetingIdentifier(session_active_id)) ||
        matches_target(NormalizeMeetingIdentifier(session_active_code)) ||
        matches_target(NormalizeMeetingIdentifier(engine_active_id)) ||
        matches_target(NormalizeMeetingIdentifier(engine_active_code));
}

void MeetingCatalogCoordinator::ResetForAuthGeneration(std::uint64_t auth_gen) {
    auth_generation_ = auth_gen;
    ++upcoming_generation_;
    min_valid_upcoming_gen_ = upcoming_generation_ + 1;
    ++history_generation_;
    min_valid_history_gen_ = history_generation_ + 1;
    ++detail_seq_;
    ++write_seq_;
    active_writes_.clear();
    upcoming_refresh_pending_ = false;
    history_refresh_pending_ = false;
    std::unordered_map<std::string, std::uint64_t>{}.swap(detail_generations_);
    active_meeting_id_.clear();
    active_meeting_code_.clear();
}

RefreshBeginResult MeetingCatalogCoordinator::BeginUpcomingRefresh(std::uint64_t auth_gen) {
    if (auth_gen != auth_generation_) {
        ++stale_response_count_;
        return {false, true, 0};
    }
    ++upcoming_generation_;
    upcoming_detail_watermark_ = detail_seq_;
    if (active_writes_.empty()) upcoming_refresh_pending_ = false;
    return {true, false, upcoming_generation_};
}

RefreshCompleteResult MeetingCatalogCoordinator::CompleteUpcomingRefresh(
    std::uint64_t auth_gen,
    std::uint64_t list_gen,
    bool ok) {
    if (auth_gen != auth_generation_ || list_gen != upcoming_generation_) {
        ++stale_response_count_;
        return {false, false, false, true, false, upcoming_refresh_pending_};
    }
    ++upcoming_generation_;
    if (!active_writes_.empty() || list_gen < min_valid_upcoming_gen_) {
        upcoming_refresh_pending_ = true;
        return {true, false, true, false, true, true};
    }
    if (ok) {
        // A newly committed list supersedes detail reads already in flight
        // when it started. A failed or deferred list cannot retire those reads.
        std::erase_if(detail_generations_, [this](const auto &entry) {
            return entry.second <= upcoming_detail_watermark_;
        });
        return {true, true, false, false, true, upcoming_refresh_pending_};
    }
    return {true, false, false, false, true, upcoming_refresh_pending_};
}

RefreshBeginResult MeetingCatalogCoordinator::BeginHistoryRefresh(std::uint64_t auth_gen) {
    if (auth_gen != auth_generation_) {
        ++stale_response_count_;
        return {false, true, 0};
    }
    ++history_generation_;
    if (active_writes_.empty()) history_refresh_pending_ = false;
    return {true, false, history_generation_};
}

RefreshCompleteResult MeetingCatalogCoordinator::CompleteHistoryRefresh(
    std::uint64_t auth_gen,
    std::uint64_t list_gen,
    bool ok) {
    if (auth_gen != auth_generation_ || list_gen != history_generation_) {
        ++stale_response_count_;
        return {false, false, false, true, false, history_refresh_pending_};
    }
    ++history_generation_;
    if (!active_writes_.empty() || list_gen < min_valid_history_gen_) {
        history_refresh_pending_ = true;
        return {true, false, true, false, true, true};
    }
    return {true, ok, false, false, true, history_refresh_pending_};
}

RefreshBeginResult MeetingCatalogCoordinator::BeginDetailRefresh(
    std::uint64_t auth_gen,
    const std::string &meeting_id) {
    const std::string key = NormalizeMeetingIdentifier(meeting_id);
    if (auth_gen != auth_generation_ || key.empty()) {
        if (auth_gen != auth_generation_) ++stale_response_count_;
        return {false, auth_gen != auth_generation_, 0};
    }
    if (!active_writes_.empty()) return {false, false, 0};
    if (detail_generations_.size() >= kMaxDetailEntries) {
        detail_generations_.clear();
    }
    const std::uint64_t gen = ++detail_seq_;
    detail_generations_[key] = gen;
    return {true, false, gen};
}

RefreshCompleteResult MeetingCatalogCoordinator::CompleteDetailRefresh(
    std::uint64_t auth_gen,
    const std::string &meeting_id,
    std::uint64_t detail_gen,
    bool ok) {
    const std::string key = NormalizeMeetingIdentifier(meeting_id);
    const auto it = detail_generations_.find(key);
    if (auth_gen != auth_generation_ || it == detail_generations_.end() || it->second != detail_gen) {
        ++stale_response_count_;
        return {false, false, false, true, false, false};
    }
    detail_generations_.erase(it);
    return {true, ok, false, false, true, false};
}

WriteBeginResult MeetingCatalogCoordinator::BeginWriteOperation(std::uint64_t auth_gen) {
    if (auth_gen != auth_generation_) {
        ++stale_response_count_;
        return {false, true, 0};
    }
    // Writes are catalog-wide here. The caller supplies no affected meeting ID.
    detail_generations_.clear();
    active_writes_.insert(++write_seq_);
    min_valid_upcoming_gen_ = upcoming_generation_ + 1;
    min_valid_history_gen_ = history_generation_ + 1;
    return {true, false, write_seq_};
}

WriteCompleteResult MeetingCatalogCoordinator::CompleteWriteOperation(
    std::uint64_t auth_gen,
    std::uint64_t write_id,
    bool ok,
    bool also_refresh_history) {
    if (auth_gen != auth_generation_ || !active_writes_.erase(write_id)) {
        ++stale_response_count_;
        return {false, true, false, false};
    }
    // A read started while the write was pending can also return a stale snapshot.
    min_valid_upcoming_gen_ = upcoming_generation_ + 1;
    min_valid_history_gen_ = history_generation_ + 1;
    if (ok) {
        upcoming_refresh_pending_ = true;
        if (also_refresh_history) history_refresh_pending_ = true;
    }
    WriteCompleteResult res{true, false, false, false};
    if (active_writes_.empty()) {
        res.should_refresh_upcoming = upcoming_refresh_pending_;
        upcoming_refresh_pending_ = false;
        res.should_refresh_history = history_refresh_pending_;
        history_refresh_pending_ = false;
    }
    return res;
}

bool MeetingCatalogCoordinator::SetActiveMeeting(
    std::uint64_t auth_gen,
    const std::string &meeting_id,
    const std::string &meeting_code) {
    if (auth_gen != auth_generation_) {
        ++stale_response_count_;
        return false;
    }
    active_meeting_id_ = meeting_id;
    active_meeting_code_ = NormalizeMeetingIdentifier(meeting_code);
    return true;
}

} // namespace cohavora::catalog
