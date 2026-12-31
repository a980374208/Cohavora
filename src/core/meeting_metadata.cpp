// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/meeting_metadata.h"
#include "src/core/moderation/meeting_moderation_codec.h"
#include "src/net/session_manager.h"

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QVariant>
#include <limits>
#include <utility>

namespace OpenMeeting::mc_detail {

static bool ReadOptionalString(
        const QJsonObject &object, const char *key, QString *value) {
    if (!object.contains(key)) return true;
    const auto candidate = object.value(key);
    if (!candidate.isString()) return false;
    *value = candidate.toString();
    return true;
}

static bool ReadOptionalInt64(
        const QJsonObject &object, const char *key, int64_t *value) {
    if (!object.contains(key)) return true;
    const auto candidate = object.value(key);
    if (candidate.isDouble()) {
        *value = candidate.toVariant().toLongLong();
        return true;
    }
    if (candidate.isString()) {
        bool ok = false;
        const auto parsed = candidate.toString().toLongLong(&ok);
        if (ok) {
            *value = parsed;
            return true;
        }
    }
    return false;
}

static bool ReadOptionalBool(
        const QJsonObject &object, const char *key, bool *value) {
    if (!object.contains(key)) return true;
    const auto candidate = object.value(key);
    if (!candidate.isBool()) return false;
    *value = candidate.toBool();
    return true;
}

static bool ReadOptionalObject(
        const QJsonObject &object, const char *key, QJsonObject *value) {
    if (!object.contains(key)) return true;
    const auto candidate = object.value(key);
    if (!candidate.isObject()) return false;
    *value = candidate.toObject();
    return true;
}

ParsedOpenMeetingMetadata ParseOpenMeetingMetadata(const std::string &metadata) {
    ParsedOpenMeetingMetadata result;
    if (metadata.empty()) return result;

    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(
        QByteArray::fromRawData(metadata.data(), static_cast<int>(metadata.size())), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) return result;

    const auto root = document.object();
    if (!root.contains(QStringLiteral("detail"))) return result;
    result.state = OpenMeetingMetadataState::Invalid;
    if (!root.value(QStringLiteral("detail")).isObject()) return result;

    const auto detailObject = root.value(QStringLiteral("detail")).toObject();
    QJsonObject info;
    QJsonObject setting;
    QJsonObject systemGenerated;
    QJsonObject creatorDefined;
    if (!ReadOptionalObject(detailObject, "info", &info) ||
        !ReadOptionalObject(detailObject, "setting", &setting) ||
        !ReadOptionalObject(info, "systemGenerated", &systemGenerated) ||
        !ReadOptionalObject(info, "creatorDefinedMeeting", &creatorDefined)) {
        return result;
    }

    auto parsed = MeetingDetail{};
    parsed.canJoinEarly = false;
    int64_t scheduledTime = 0;
    int64_t duration = 0;
    if (!ReadOptionalString(systemGenerated, "meetingID", &parsed.meetingId) ||
        !ReadOptionalString(systemGenerated, "creatorUserID", &parsed.creatorUserId) ||
        !ReadOptionalInt64(systemGenerated, "startTime", &parsed.startTime) ||
        !ReadOptionalString(creatorDefined, "title", &parsed.meetingName) ||
        !ReadOptionalString(creatorDefined, "hostUserID", &parsed.hostUserId) ||
        !ReadOptionalInt64(creatorDefined, "scheduledTime", &scheduledTime) ||
        !ReadOptionalInt64(creatorDefined, "meetingDuration", &duration)) {
        return result;
    }

    if (parsed.startTime == 0) parsed.startTime = scheduledTime;
    if (parsed.endTime == 0 && parsed.startTime > 0 && duration > 0 &&
        duration <= std::numeric_limits<int64_t>::max() - parsed.startTime) {
        parsed.endTime = parsed.startTime + duration;
    }
    if (parsed.hostUserId.isEmpty()) parsed.hostUserId = parsed.creatorUserId;

    if (!ReadOptionalBool(setting, "disableMicrophoneOnJoin", &parsed.disableMicrophoneOnJoin) ||
        !ReadOptionalBool(setting, "disableCameraOnJoin", &parsed.disableCameraOnJoin) ||
        !ReadOptionalBool(setting, "lockMeeting", &parsed.lockMeeting) ||
        !ReadOptionalBool(setting, "canParticipantJoinMeetingEarly", &parsed.canJoinEarly)) {
        return result;
    }

    const auto authority = cohavora::moderation::ParseRoomAuthorityMetadata(metadata);
    if (authority.valid) {
        parsed.coHostUserIds.clear();
        for (const auto &cid : authority.cohost_user_ids) {
            const QString qcid = QString::fromStdString(cid);
            if (!qcid.isEmpty() && qcid != parsed.effectiveHostUserId() &&
                !parsed.coHostUserIds.contains(qcid)) {
                parsed.coHostUserIds.push_back(qcid);
            }
        }
        parsed.canParticipantsEnableCamera = authority.can_participants_enable_camera;
        parsed.canParticipantsUnmuteMicrophone = authority.can_participants_unmute_microphone;
        parsed.canParticipantsShareScreen = authority.can_participants_share_screen;
    }

    result.state = OpenMeetingMetadataState::Valid;
    result.detail = std::move(parsed);
    return result;
}

InitialMediaState ResolveInitialMediaState(
        const std::string &metadata,
        const MediaPreferences &preferences) {
    InitialMediaState result;
    result.microphoneEnabled = preferences.enableMicrophone;
    result.videoEnabled = preferences.enableVideo;

    const auto parsed = ParseOpenMeetingMetadata(metadata);
    result.hasOpenMeetingDetail = parsed.state != OpenMeetingMetadataState::Absent;
    result.metadataValid = parsed.state != OpenMeetingMetadataState::Invalid;
    if (parsed.state == OpenMeetingMetadataState::Invalid) {
        result.microphoneEnabled = false;
        result.videoEnabled = false;
        return result;
    }
    if (parsed.state == OpenMeetingMetadataState::Valid) {
        result.detail = parsed.detail;
        result.microphoneEnabled = preferences.enableMicrophone &&
            !parsed.detail.disableMicrophoneOnJoin;
        result.videoEnabled = preferences.enableVideo &&
            !parsed.detail.disableCameraOnJoin;
    }
    return result;
}

} // namespace OpenMeeting::mc_detail
