// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cohavora::guild {

struct HistoryEntry {
    std::string id;
    std::int64_t seq;
    bool deleted;
};

// A latest-page request owns the covered range. A live change during that request
// takes precedence even if a deletion left no row in the local cache.
inline std::vector<std::size_t> PlanMessageHistory(
    const std::vector<HistoryEntry>& current,
    const std::vector<HistoryEntry>& page,
    const std::unordered_set<std::string>& changed,
    bool hasMore) {
    const auto first = std::min_element(page.begin(), page.end(), [](const auto& a, const auto& b) {
        return a.seq < b.seq;
    });
    std::unordered_map<std::string, std::size_t> byId;
    auto put = [&](const HistoryEntry& item, std::size_t index) {
        if (item.deleted) byId.erase(item.id);
        else byId.insert_or_assign(item.id, index);
    };
    for (std::size_t i = 0; i < current.size(); ++i) {
        const auto& item = current[i];
        if (changed.contains(item.id) || (hasMore && (first == page.end() || item.seq < first->seq))) {
            put(item, i);
        }
    }
    for (std::size_t i = 0; i < page.size(); ++i) {
        if (!changed.contains(page[i].id)) put(page[i], current.size() + i);
    }
    std::vector<std::size_t> result;
    result.reserve(byId.size());
    for (const auto& entry : byId) result.push_back(entry.second);
    auto seq = [&](std::size_t i) {
        return i < current.size() ? current[i].seq : page[i - current.size()].seq;
    };
    std::sort(result.begin(), result.end(), [&](auto a, auto b) {
        return seq(a) != seq(b) ? seq(a) < seq(b) : a < b;
    });
    return result;
}

} // namespace cohavora::guild
