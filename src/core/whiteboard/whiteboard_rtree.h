// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace livekit::whiteboard {

struct Box2d {
    double min_x = 0.0;
    double min_y = 0.0;
    double max_x = 0.0;
    double max_y = 0.0;

    [[nodiscard]] bool Intersects(const Box2d& o) const noexcept {
        return !(max_x < o.min_x || min_x > o.max_x ||
                 max_y < o.min_y || min_y > o.max_y);
    }

    [[nodiscard]] bool ContainsPoint(double x, double y, double pad) const noexcept {
        return x >= (min_x - pad) && x <= (max_x + pad) &&
               y >= (min_y - pad) && y <= (max_y + pad);
    }

    void Expand(const Box2d& o) noexcept {
        if (o.min_x < min_x) min_x = o.min_x;
        if (o.min_y < min_y) min_y = o.min_y;
        if (o.max_x > max_x) max_x = o.max_x;
        if (o.max_y > max_y) max_y = o.max_y;
    }

    [[nodiscard]] double CenterX() const noexcept { return 0.5 * (min_x + max_x); }
    [[nodiscard]] double CenterY() const noexcept { return 0.5 * (min_y + max_y); }
};

// Cache-friendly flat 2D STR-packed R-tree spatial index.
// QueryPoint and QueryRect use a fixed stack buffer (zero per-query heap allocations).
class WhiteboardRTree {
public:
    static constexpr std::uint32_t kLeafCapacity = 16;

    struct Entry {
        Box2d box;
        std::uint32_t id = 0;
    };

    void Clear() noexcept {
        nodes_.clear();
        entries_.clear();
        overflow_.clear();
        root_ = kInvalidNode;
    }

    [[nodiscard]] std::size_t Size() const noexcept {
        return entries_.size() + overflow_.size();
    }

    void Build(std::vector<Entry> items) {
        nodes_.clear();
        overflow_.clear();
        entries_ = std::move(items);
        if (entries_.empty()) {
            root_ = kInvalidNode;
            return;
        }
        nodes_.reserve((entries_.size() / kLeafCapacity + 2u) * 2u);
        root_ = BuildSubtree(0u, static_cast<std::uint32_t>(entries_.size()), 0u);
    }

    void Insert(std::uint32_t id, const Box2d& box) {
        overflow_.push_back(Entry{box, id});
        // Periodically compact overflow into the packed tree to preserve O(log N) queries.
        if (overflow_.size() >= 64u) {
            Compact();
        }
    }

    void Compact() {
        if (overflow_.empty()) {
            return;
        }
        std::vector<Entry> merged;
        merged.reserve(entries_.size() + overflow_.size());
        merged.insert(merged.end(), entries_.begin(), entries_.end());
        merged.insert(merged.end(), overflow_.begin(), overflow_.end());
        Build(std::move(merged));
    }

    template <typename Fn>
    void QueryPoint(double x, double y, double pad, Fn&& fn) const {
        if (root_ != kInvalidNode) {
            std::uint32_t stack[64];
            std::uint32_t sp = 0;
            stack[sp++] = root_;
            while (sp > 0) {
                const Node& n = nodes_[stack[--sp]];
                if (!n.box.ContainsPoint(x, y, pad)) {
                    continue;
                }
                if (n.is_leaf) {
                    const std::uint32_t end = n.first + n.count;
                    for (std::uint32_t i = n.first; i < end; ++i) {
                        if (entries_[i].box.ContainsPoint(x, y, pad)) {
                            fn(entries_[i].id);
                        }
                    }
                } else {
                    if (n.right != kInvalidNode && sp < 64u) {
                        stack[sp++] = n.right;
                    }
                    if (n.left != kInvalidNode && sp < 64u) {
                        stack[sp++] = n.left;
                    }
                }
            }
        }
        for (const auto& e : overflow_) {
            if (e.box.ContainsPoint(x, y, pad)) {
                fn(e.id);
            }
        }
    }

    template <typename Fn>
    void QueryRect(const Box2d& rect, Fn&& fn) const {
        if (root_ != kInvalidNode) {
            std::uint32_t stack[64];
            std::uint32_t sp = 0;
            stack[sp++] = root_;
            while (sp > 0) {
                const Node& n = nodes_[stack[--sp]];
                if (!n.box.Intersects(rect)) {
                    continue;
                }
                if (n.is_leaf) {
                    const std::uint32_t end = n.first + n.count;
                    for (std::uint32_t i = n.first; i < end; ++i) {
                        if (entries_[i].box.Intersects(rect)) {
                            fn(entries_[i].id);
                        }
                    }
                } else {
                    if (n.right != kInvalidNode && sp < 64u) {
                        stack[sp++] = n.right;
                    }
                    if (n.left != kInvalidNode && sp < 64u) {
                        stack[sp++] = n.left;
                    }
                }
            }
        }
        for (const auto& e : overflow_) {
            if (e.box.Intersects(rect)) {
                fn(e.id);
            }
        }
    }

private:
    static constexpr std::uint32_t kInvalidNode = (std::numeric_limits<std::uint32_t>::max)();

    struct Node {
        Box2d box{};
        std::uint32_t left = kInvalidNode;
        std::uint32_t right = kInvalidNode;
        std::uint32_t first = 0;
        std::uint32_t count = 0;
        bool is_leaf = false;
    };

    std::uint32_t BuildSubtree(std::uint32_t begin, std::uint32_t end, std::uint32_t depth) {
        const std::uint32_t count = end - begin;
        const std::uint32_t node_idx = static_cast<std::uint32_t>(nodes_.size());
        nodes_.push_back(Node{});

        Box2d bounds = entries_[begin].box;
        for (std::uint32_t i = begin + 1u; i < end; ++i) {
            bounds.Expand(entries_[i].box);
        }

        if (count <= kLeafCapacity || depth >= 28u) {
            nodes_[node_idx].box = bounds;
            nodes_[node_idx].first = begin;
            nodes_[node_idx].count = count;
            nodes_[node_idx].is_leaf = true;
            return node_idx;
        }

        const bool split_x = (bounds.max_x - bounds.min_x) >= (bounds.max_y - bounds.min_y);
        const std::uint32_t mid = begin + (count / 2u);
        std::nth_element(
            entries_.begin() + begin,
            entries_.begin() + mid,
            entries_.begin() + end,
            [split_x](const Entry& a, const Entry& b) {
                return split_x ? (a.box.CenterX() < b.box.CenterX())
                               : (a.box.CenterY() < b.box.CenterY());
            });

        const std::uint32_t left_idx = BuildSubtree(begin, mid, depth + 1u);
        const std::uint32_t right_idx = BuildSubtree(mid, end, depth + 1u);
        nodes_[node_idx].box = bounds;
        nodes_[node_idx].left = left_idx;
        nodes_[node_idx].right = right_idx;
        nodes_[node_idx].is_leaf = false;
        return node_idx;
    }

    std::vector<Node> nodes_;
    std::vector<Entry> entries_;
    std::vector<Entry> overflow_;
    std::uint32_t root_ = kInvalidNode;
};

} // namespace livekit::whiteboard
