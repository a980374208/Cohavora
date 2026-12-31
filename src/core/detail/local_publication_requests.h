// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/track.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace OpenMeeting::mc_detail {

// Serialized by the coordinator owner. Only the generation, source and ID
// cross the asynchronous boundary. Neither a track nor a session is retained.
class LocalPublicationRequests final {
    using Source = livekit::TrackSource;
public:
    struct Request {
        std::uint64_t generation;
        std::uint64_t id;
        std::optional<std::uint64_t> intentRevision;
    };

    [[nodiscard]] bool pending(Source source) const noexcept {
        const auto index = slot(source);
        return index && requests_[*index].has_value();
    }

    [[nodiscard]] std::uint64_t lastIssuedId() const noexcept { return lastId_; }

    [[nodiscard]] std::optional<std::uint64_t> begin(
        std::uint64_t generation, Source source, std::uint64_t revision) noexcept {
        const auto index = slot(source);
        if (!index || !generation || requests_[*index] || lastId_ == UINT64_MAX) return {};
        requests_[*index] = Request{generation, ++lastId_, revision};
        return lastId_;
    }

    [[nodiscard]] std::optional<Request> take(
        std::uint64_t generation, Source source, std::uint64_t id) noexcept {
        const auto index = slot(source);
        if (!index) return {};
        auto& request = requests_[*index];
        if (!request || request->generation != generation || request->id != id) return {};
        return std::exchange(request, std::nullopt);
    }

    // The outstanding publication can still succeed. Its failure no longer
    // authorizes rolling back intent after a device change or reconnect.
    void revokeRollback(Source source) noexcept {
        const auto index = slot(source);
        if (index && requests_[*index]) requests_[*index]->intentRevision.reset();
    }

    void revokeRollbacks() noexcept {
        for (auto& request : requests_) {
            if (request) request->intentRevision.reset();
        }
    }

    // IDs stay monotonic across session replacement and listen-only fallback.
    void clear() noexcept { requests_ = {}; }

private:
    static constexpr std::optional<std::size_t> slot(Source source) noexcept {
        if (source == Source::Microphone) return 0;
        if (source == Source::Camera) return 1;
        return {};
    }

    std::array<std::optional<Request>, 2> requests_{};
    std::uint64_t lastId_ = 0;
};

} // namespace OpenMeeting::mc_detail
