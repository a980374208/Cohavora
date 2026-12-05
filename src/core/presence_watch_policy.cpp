// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/presence_watch_policy.h"

#include <algorithm>
#include <cctype>
#include <utility>

namespace cohavora::presence {
namespace {

std::string trimAscii(std::string value) {
    auto is_space = [](unsigned char ch) { return std::isspace(ch) != 0; };
    while (!value.empty() && is_space(static_cast<unsigned char>(value.front()))) {
        value.erase(value.begin());
    }
    while (!value.empty() && is_space(static_cast<unsigned char>(value.back()))) {
        value.pop_back();
    }
    return value;
}

} // namespace

std::vector<std::string> PresenceWatchCoordinator::normalizeSortedCapped(
    std::vector<std::string> ids,
    std::size_t cap) {
    // Priority order is defined by caller truncation; dedupe in order before capping, then sort.
    std::vector<std::string> out;
    out.reserve((std::min)(ids.size(), cap));
    for (auto &raw : ids) {
        std::string trimmed = trimAscii(std::move(raw));
        if (trimmed.empty()) continue;
        if (std::find(out.begin(), out.end(), trimmed) != out.end()) continue;
        out.push_back(std::move(trimmed));
        if (out.size() >= cap) break;
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<std::string> PresenceWatchCoordinator::effectiveViewportIds() const {
    return has_picker_ ? picker_ids_ : page_ids_;
}

void PresenceWatchCoordinator::Reset(std::uint64_t auth_gen) {
    auth_generation_ = auth_gen;
    fixed_ids_.clear();
    page_ids_.clear();
    picker_ids_.clear();
    has_picker_ = false;
    last_sent_fixed_.clear();
    last_sent_viewport_.clear();
    has_sent_fixed_ = false;
    has_sent_viewport_ = false;
    viewport_dirty_ = false;
    coalesce_deadline_ms_ = 0;
}

WatchDispatchPlan PresenceWatchCoordinator::SetFixedIds(
    std::uint64_t auth_gen,
    std::vector<std::string> ids,
    bool stream_connected) {
    if (auth_gen != auth_generation_) return {};
    fixed_ids_ = normalizeSortedCapped(std::move(ids), kMaxFixedIds);
    if (!stream_connected) return {};
    if (has_sent_fixed_ && fixed_ids_ == last_sent_fixed_) {
        return {};
    }
    has_sent_fixed_ = true;
    has_sent_viewport_ = true;
    last_sent_fixed_ = fixed_ids_;
    last_sent_viewport_ = effectiveViewportIds();
    viewport_dirty_ = false;
    coalesce_deadline_ms_ = 0;
    return {true, last_sent_fixed_, last_sent_viewport_};
}

std::int64_t PresenceWatchCoordinator::SetViewportIds(
    std::uint64_t auth_gen,
    ViewportSource source,
    std::vector<std::string> ids,
    std::int64_t now_ms) {
    if (auth_gen != auth_generation_) return -1;
    std::vector<std::string> normalized = normalizeSortedCapped(std::move(ids), kMaxViewportIds);
    if (source == ViewportSource::Picker) {
        if (has_picker_ && picker_ids_ == normalized) return NextDueDelayMs(now_ms);
        has_picker_ = true;
        picker_ids_ = std::move(normalized);
    } else {
        if (page_ids_ == normalized) return NextDueDelayMs(now_ms);
        page_ids_ = std::move(normalized);
        if (has_picker_) {
            return NextDueDelayMs(now_ms);
        }
    }
    viewport_dirty_ = true;
    coalesce_deadline_ms_ = now_ms + kCoalesceWindowMs;
    return kCoalesceWindowMs;
}

std::int64_t PresenceWatchCoordinator::ClearViewportSource(
    std::uint64_t auth_gen,
    ViewportSource source,
    std::int64_t now_ms) {
    if (auth_gen != auth_generation_) return -1;
    if (source == ViewportSource::Picker) {
        if (!has_picker_) return NextDueDelayMs(now_ms);
        has_picker_ = false;
        picker_ids_.clear();
    } else {
        if (page_ids_.empty()) return NextDueDelayMs(now_ms);
        page_ids_.clear();
        if (has_picker_) {
            return NextDueDelayMs(now_ms);
        }
    }
    viewport_dirty_ = true;
    coalesce_deadline_ms_ = now_ms + kCoalesceWindowMs;
    return kCoalesceWindowMs;
}

std::int64_t PresenceWatchCoordinator::NextDueDelayMs(std::int64_t now_ms) const noexcept {
    if (!viewport_dirty_) return -1;
    if (now_ms >= coalesce_deadline_ms_) return 0;
    return coalesce_deadline_ms_ - now_ms;
}

WatchDispatchPlan PresenceWatchCoordinator::FlushIfDue(
    std::uint64_t auth_gen,
    std::int64_t now_ms,
    bool stream_connected,
    bool force) {
    if (auth_gen != auth_generation_ || !stream_connected) return {};
    if (!force) {
        if (!viewport_dirty_ || now_ms < coalesce_deadline_ms_) return {};
    }
    std::vector<std::string> next_viewport = effectiveViewportIds();
    viewport_dirty_ = false;
    coalesce_deadline_ms_ = 0;
    if (!force && has_sent_viewport_ &&
        next_viewport == last_sent_viewport_) {
        return {};
    }
    if (force && has_sent_viewport_ &&
        fixed_ids_ == last_sent_fixed_ &&
        next_viewport == last_sent_viewport_) {
        return {};
    }
    has_sent_fixed_ = true;
    has_sent_viewport_ = true;
    last_sent_fixed_ = fixed_ids_;
    last_sent_viewport_ = std::move(next_viewport);
    return {true, last_sent_fixed_, last_sent_viewport_};
}

WatchDispatchPlan PresenceWatchCoordinator::OnStreamConnected(std::uint64_t auth_gen) {
    if (auth_gen != auth_generation_) return {};
    has_sent_fixed_ = false;
    has_sent_viewport_ = false;
    last_sent_fixed_.clear();
    last_sent_viewport_.clear();
    viewport_dirty_ = false;
    coalesce_deadline_ms_ = 0;
    std::vector<std::string> next_viewport = effectiveViewportIds();
    if (fixed_ids_.empty() && next_viewport.empty()) {
        return {};
    }
    has_sent_fixed_ = true;
    has_sent_viewport_ = true;
    last_sent_fixed_ = fixed_ids_;
    last_sent_viewport_ = std::move(next_viewport);
    return {true, last_sent_fixed_, last_sent_viewport_};
}

void PresenceWatchCoordinator::OnStreamDisconnected(std::uint64_t auth_gen) {
    if (auth_gen != auth_generation_) return;
    has_sent_fixed_ = false;
    has_sent_viewport_ = false;
    last_sent_fixed_.clear();
    last_sent_viewport_.clear();
}

} // namespace cohavora::presence
