// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/meeting_transcript_types.h"

#include <QtCore/QString>
#include <QtCore/QVector>

namespace OpenMeeting {

/**
 * @brief Atomically persist multi-speaker transcripts and post-meeting structured minutes scoped by account and meeting ID, with Markdown export support.
 */
class MeetingTranscriptStore final {
public:
    explicit MeetingTranscriptStore(QString baseDirectory = {});

    [[nodiscard]] static QString resolveBaseDirectory();
    [[nodiscard]] static QString accountScopeKey(
        bool loggedIn, const QString &userId, const QString &serviceUrl);

    [[nodiscard]] QString archiveFilePath(
        const QString &accountScope, const QString &meetingId) const;
    [[nodiscard]] bool hasArchive(
        const QString &accountScope, const QString &meetingId) const;
    [[nodiscard]] MeetingTranscriptArchive loadArchive(
        const QString &accountScope,
        const QString &meetingId,
        bool *writable = nullptr,
        bool *wasPlaintextOut = nullptr) const;
    bool saveArchive(
        const QString &accountScope,
        const QString &meetingId,
        const MeetingTranscriptArchive &archive) const;
    bool saveMinutes(
        const QString &accountScope,
        const QString &meetingId,
        const MeetingMinutesDocument &minutes) const;
    bool deleteArchive(
        const QString &accountScope, const QString &meetingId) const;

    [[nodiscard]] static QString exportTranscriptMarkdown(
        const QString &meetingTitle,
        const QString &meetingId,
        const QVector<MeetingTranscriptItem> &entries);
    [[nodiscard]] static QString exportFullArchiveMarkdown(
        const MeetingTranscriptArchive &archive);

private:
    QString _baseDirectory;
};

} // namespace OpenMeeting
