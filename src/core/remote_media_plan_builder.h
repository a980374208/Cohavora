// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "publication_catalog.h"
#include "video_demand_policy.h"
#include "video_demand_types.h"

#include <cstdint>
#include <optional>

namespace livekit {

inline RemoteMediaPlan BuildRemoteMediaPlan(
    uint64_t coordinator_session,
    const PublicationCatalogSnapshot& catalog,
    const VideoDemandPlan& demand,
    const std::optional<RemoteMediaRecoveryRequest>& recovery = std::nullopt) {
    RemoteMediaPlan result;
    result.coordinator_session = coordinator_session;
    result.native_room_generation = catalog.native_room_generation;
    result.catalog_revision = catalog.catalog_revision;
    result.policy_revision = demand.policy_revision;
    if (recovery) {
        result.recovery_epoch = recovery->recovery_epoch;
        result.recovery_token = recovery->recovery_token;
    }
    size_t total_known_publications = 0;
    for (const auto& participant : catalog.participants) {
        total_known_publications += participant.publications.size();
    }
    result.known_publications.reserve(total_known_publications);
    for (const auto& participant : catalog.participants) {
        for (const auto& publication : participant.publications) {
            result.known_publications.push_back(publication.key);
        }
    }
    result.audio = demand.selected_audio;
    result.video.reserve(demand.selected_video.size());
    for (const auto& key : demand.selected_video) {
        const auto* seat = demand.FindMediaSeat(key);
        if (!seat) continue;
        RemoteTrackDemand track;
        track.key = key;
        track.policy_revision = demand.policy_revision;
        track.subscribed = true;
        track.enabled = true;
        track.width = seat->subscription_width;
        track.height = seat->subscription_height;
        track.quality = seat->quality;
        track.selected_layer_quality = seat->selected_layer_quality;
        track.max_fps = VideoSubscriptionMaxFps(track.width, track.height);
        track.priority = seat->priority;
        result.video.push_back(std::move(track));
    }
    return result;
}

} // namespace livekit
