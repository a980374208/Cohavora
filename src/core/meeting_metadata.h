// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QString>
#include <QtCore/QStringList>
#include <cstdint>
#include <string>

namespace OpenMeeting {

struct MediaPreferences;

// Meeting detail payload (deserialized from Room Metadata)
struct MeetingDetail {
    QString meetingId;
    QString meetingName;
    QString creatorUserId;
    QString hostUserId;
    QStringList coHostUserIds;
    QString effectiveHostUserId() const {
        return hostUserId.isEmpty() ? creatorUserId : hostUserId;
    }
    bool isHostUser(const QString &uid) const {
        const QString host = effectiveHostUserId();
        return !uid.isEmpty() && !host.isEmpty() && uid == host;
    }
    bool isCoHostUser(const QString &uid) const {
        return !uid.isEmpty() && !isHostUser(uid) && coHostUserIds.contains(uid);
    }
    int64_t startTime = 0;
    int64_t endTime = 0;
    bool disableMicrophoneOnJoin = false;
    bool disableCameraOnJoin = false;
    bool canParticipantsEnableCamera = true;
    bool canParticipantsUnmuteMicrophone = true;
    bool canParticipantsShareScreen = true;
    bool lockMeeting = false;
    bool canJoinEarly = true;
};

struct InitialMediaState {
    bool microphoneEnabled = true;
    bool videoEnabled = false;
    bool hasOpenMeetingDetail = false;
    bool metadataValid = true;
    MeetingDetail detail;
};

namespace mc_detail {

enum class OpenMeetingMetadataState {
    Absent,
    Valid,
    Invalid,
};

struct ParsedOpenMeetingMetadata {
    OpenMeetingMetadataState state = OpenMeetingMetadataState::Absent;
    MeetingDetail detail;
};

[[nodiscard]] ParsedOpenMeetingMetadata ParseOpenMeetingMetadata(const std::string &metadata);
[[nodiscard]] InitialMediaState ResolveInitialMediaState(
    const std::string &metadata, const MediaPreferences &preferences);

} // namespace mc_detail
} // namespace OpenMeeting
