// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/meeting_metadata.h"
#include "src/core/moderation/meeting_moderation_codec.h"
#include "src/core/track.h"

#include <string>
#include <vector>

namespace OpenMeeting::mc_detail {

// Evaluate a single metadata snapshot. No participant, Room or session owner
// is retained. Live track grants remain a separate prerequisite at the caller.
inline bool AuthorizeMeetingAction(const MeetingDetail &detail,
                                   bool originIsServer,
                                   const QString &senderIdentity,
                                   const QString &claimedOperatorId,
                                   const QString &targetIdentity,
                                   int actionKind) {
    if (actionKind < static_cast<int>(cohavora::moderation::ModerationActionKind::KickOffNotify) ||
        actionKind > static_cast<int>(cohavora::moderation::ModerationActionKind::Spotlight)) {
        return false;
    }
    std::vector<std::string> cohosts;
    cohosts.reserve(static_cast<size_t>(detail.coHostUserIds.size()));
    for (const auto &cid : detail.coHostUserIds) {
        cohosts.push_back(cid.toStdString());
    }
    return cohavora::moderation::AuthorizeModerationAction(
        originIsServer,
        senderIdentity.toStdString(),
        claimedOperatorId.toStdString(),
        targetIdentity.toStdString(),
        detail.effectiveHostUserId().toStdString(),
        cohosts,
        static_cast<cohavora::moderation::ModerationActionKind>(actionKind));
}

inline bool CanModerateParticipant(const MeetingDetail &detail,
                                   const QString &operatorId,
                                   const QString &targetUserId) {
    const auto actor = operatorId.trimmed();
    const auto target = targetUserId.trimmed();
    if (actor.isEmpty() || target.isEmpty() || actor == target ||
        target.startsWith(QStringLiteral("lk-agent-"))) return false;
    return AuthorizeMeetingAction(detail, false, actor, actor, target,
        static_cast<int>(cohavora::moderation::ModerationActionKind::StreamOperate));
}

inline bool MetadataAllowsPublication(const MeetingDetail &detail,
                                      const QString &currentMeetingId,
                                      const QString &actor,
                                      livekit::TrackSource source) {
    if (!detail.meetingId.isEmpty() &&
        (currentMeetingId.isEmpty() || detail.meetingId == currentMeetingId) &&
        !detail.isHostUser(actor) && !detail.isCoHostUser(actor)) {
        switch (source) {
        case livekit::TrackSource::Camera:
            return detail.canParticipantsEnableCamera;
        case livekit::TrackSource::Microphone:
            return detail.canParticipantsUnmuteMicrophone;
        case livekit::TrackSource::ScreenShareVideo:
        case livekit::TrackSource::ScreenShareAudio:
            return detail.canParticipantsShareScreen;
        case livekit::TrackSource::Unknown:
            break;
        }
    }
    return true;
}

} // namespace OpenMeeting::mc_detail
