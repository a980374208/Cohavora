// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/meeting_transcript_types.h"
#include "src/net/session_manager.h"

#include <QtCore/QAbstractListModel>
#include <QtCore/QPair>
#include <QtCore/QSortFilterProxyModel>
#include <QtCore/QString>
#include <QtCore/QVector>

namespace OpenMeeting {

enum TranscriptItemRoles {
    TranscriptSegmentIdRole = Qt::UserRole + 1,
    TranscriptSpeakerIdentityRole,
    TranscriptSpeakerNameRole,
    TranscriptTextRole,
    TranscriptSourceTextRole,
    TranscriptLanguageRole,
    TranscriptSourceLanguageRole,
    TranscriptTimestampMsRole,
    TranscriptIsFinalRole,
    TranscriptIsLocalSpeakerRole,
    TranscriptIsAgentGeneratedRole,
    TranscriptIsTranslatedRole,
    TranscriptDisplayModeRole,
    TranscriptEntryRole
};

/**
 * @brief Real-time multi-party transcript record data model (MVD architecture; supports incremental merging of interim results by segmentId and 5000-entry cap pruning).
 */
class MeetingTranscriptModel final : public QAbstractListModel {
    Q_OBJECT
public:
    static constexpr int kMaxTranscriptEntries = 5000;

    explicit MeetingTranscriptModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    void upsertEntry(const MeetingTranscriptItem &item);
    void setEntries(const QVector<MeetingTranscriptItem> &entries);
    void clear();

    void setDisplayMode(LiveCaptionDisplayMode mode);
    [[nodiscard]] LiveCaptionDisplayMode displayMode() const { return _displayMode; }

    [[nodiscard]] const QVector<MeetingTranscriptItem> &entries() const { return _entries; }
    [[nodiscard]] QVector<QPair<QString, QString>> distinctSpeakers() const;

signals:
    void speakersChanged();

private:
    static QString resolveSpeakerKey(const MeetingTranscriptItem &item);
    static QString resolveSpeakerDisplayName(const MeetingTranscriptItem &item);
    bool rebuildSpeakerIndex();

    QVector<MeetingTranscriptItem> _entries;
    QVector<QPair<QString, QString>> _speakers;
    LiveCaptionDisplayMode _displayMode = LiveCaptionDisplayMode::Bilingual;
};

/**
 * @brief Multi-party transcript search and speaker filter proxy model.
 */
class MeetingTranscriptFilterProxyModel final : public QSortFilterProxyModel {
    Q_OBJECT
public:
    explicit MeetingTranscriptFilterProxyModel(QObject *parent = nullptr);

    void setSearchQuery(const QString &query);
    [[nodiscard]] QString searchQuery() const { return _searchQuery; }

    void setSpeakerFilter(const QString &speakerKey);
    [[nodiscard]] QString speakerFilter() const { return _speakerFilter; }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    QString _searchQuery;
    QString _speakerFilter;
};

} // namespace OpenMeeting
