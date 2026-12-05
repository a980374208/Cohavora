// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/meeting_transcript_model.h"

#include <QtCore/QDateTime>
#include <QtCore/QHash>
#include <QtCore/QSet>

#include <algorithm>

namespace OpenMeeting {

namespace {

bool hasDisplayableText(const MeetingTranscriptItem &item) {
    return !item.text.trimmed().isEmpty() || !item.sourceText.trimmed().isEmpty();
}

} // namespace

MeetingTranscriptModel::MeetingTranscriptModel(QObject *parent)
    : QAbstractListModel(parent) {}

int MeetingTranscriptModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : _entries.size();
}

QVariant MeetingTranscriptModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= _entries.size()) {
        return {};
    }
    const auto &item = _entries.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case TranscriptTextRole:
        return item.text;
    case TranscriptSegmentIdRole:
        return item.segmentId;
    case TranscriptSpeakerIdentityRole:
        return item.speakerIdentity;
    case TranscriptSpeakerNameRole:
        return resolveSpeakerDisplayName(item);
    case TranscriptSourceTextRole:
        return item.sourceText;
    case TranscriptLanguageRole:
        return item.language;
    case TranscriptSourceLanguageRole:
        return item.sourceLanguage;
    case TranscriptTimestampMsRole:
        return item.timestampMs;
    case TranscriptIsFinalRole:
        return item.isFinal;
    case TranscriptIsLocalSpeakerRole:
        return item.isLocalSpeaker;
    case TranscriptIsAgentGeneratedRole:
        return item.isAgentGenerated;
    case TranscriptIsTranslatedRole:
        return item.isTranslated;
    case TranscriptDisplayModeRole:
        return static_cast<int>(_displayMode);
    case TranscriptEntryRole:
        return QVariant::fromValue(item);
    default:
        return {};
    }
}

void MeetingTranscriptModel::upsertEntry(const MeetingTranscriptItem &item) {
    if (!hasDisplayableText(item)) {
        return;
    }

    MeetingTranscriptItem normalized = item;
    normalized.segmentId = normalized.segmentId.trimmed();
    normalized.speakerIdentity = normalized.speakerIdentity.trimmed();
    normalized.speakerName = resolveSpeakerDisplayName(normalized);
    if (normalized.timestampMs <= 0) {
        normalized.timestampMs = QDateTime::currentMSecsSinceEpoch();
    }

    int existingIdx = -1;
    const QString segId = normalized.segmentId.trimmed();
    if (!segId.isEmpty()) {
        for (int i = _entries.size() - 1; i >= 0; --i) {
            const auto &cand = _entries.at(i);
            if (cand.segmentId == segId) {
                const bool speakerMatch = cand.speakerIdentity == normalized.speakerIdentity;
                if (speakerMatch) {
                    existingIdx = i;
                    break;
                }
            }
        }
    }

    bool speakersChangedNow = false;
    bool rebuildSpeakers = false;
    if (existingIdx >= 0) {
        if (_entries[existingIdx].isFinal && !normalized.isFinal) return;
        rebuildSpeakers = normalized.speakerName != _entries[existingIdx].speakerName;
        normalized.timestampMs = _entries[existingIdx].timestampMs;
        _entries[existingIdx] = std::move(normalized);
        const QModelIndex idx = index(existingIdx, 0);
        emit dataChanged(idx, idx);
    } else {
        QString evictedSpeaker;
        if (_entries.size() >= kMaxTranscriptEntries) {
            const int excess = _entries.size() - kMaxTranscriptEntries + 1;
            const QString first = resolveSpeakerKey(_entries.front());
            if (first != resolveSpeakerKey(_entries.at(excess))) evictedSpeaker = first;
            beginRemoveRows(QModelIndex(), 0, excess - 1);
            _entries.erase(_entries.begin(), _entries.begin() + excess);
            endRemoveRows();
        }
        const int row = _entries.size();
        beginInsertRows(QModelIndex(), row, row);
        _entries.push_back(std::move(normalized));
        endInsertRows();
        if (!evictedSpeaker.isEmpty()) {
            // Only the first speaker can move or disappear when the oldest row leaves.
            QSet<QString> preceding;
            bool found = false;
            for (int i = 0; i < row; ++i) {
                const auto key = resolveSpeakerKey(_entries.at(i));
                if (key == evictedSpeaker) {
                    found = true;
                    break;
                }
                preceding.insert(key);
            }
            auto speaker = _speakers.takeFirst();
            if (found) _speakers.insert(preceding.size(), speaker);
            speakersChangedNow = true;
        }
        const auto &added = _entries.back();
        const QString key = resolveSpeakerKey(added);
        auto speaker = std::find_if(_speakers.begin(), _speakers.end(),
            [&](const auto &pair) { return pair.first == key; });
        if (speaker == _speakers.end()) {
            _speakers.push_back({key, added.speakerName});
            speakersChangedNow = true;
        } else if (speaker->second != added.speakerName) {
            speaker->second = added.speakerName;
            speakersChangedNow = true;
        }
    }

    if (speakersChangedNow || (rebuildSpeakers && rebuildSpeakerIndex())) {
        emit speakersChanged();
    }
}

void MeetingTranscriptModel::setEntries(const QVector<MeetingTranscriptItem> &entries) {
    beginResetModel();
    _entries.clear();
    _entries.reserve(std::min<qsizetype>(entries.size(), kMaxTranscriptEntries));
    QHash<QPair<QString, QString>, int> segmentRows;
    for (const auto &raw : entries) {
        if (!hasDisplayableText(raw)) {
            continue;
        }
        MeetingTranscriptItem item = raw;
        item.segmentId = item.segmentId.trimmed();
        item.speakerIdentity = item.speakerIdentity.trimmed();
        item.speakerName = resolveSpeakerDisplayName(item);
        if (item.timestampMs <= 0) {
            item.timestampMs = QDateTime::currentMSecsSinceEpoch();
        }
        int existingIdx = -1;
        if (!item.segmentId.isEmpty()) {
            const auto key = qMakePair(item.speakerIdentity, item.segmentId);
            existingIdx = segmentRows.value(key, -1);
            if (existingIdx < 0) segmentRows.insert(key, _entries.size());
        }
        if (existingIdx >= 0) {
            if (_entries[existingIdx].isFinal && !item.isFinal) continue;
            item.timestampMs = _entries[existingIdx].timestampMs;
            _entries[existingIdx] = std::move(item);
        } else {
            _entries.push_back(std::move(item));
        }
    }
    if (_entries.size() > kMaxTranscriptEntries) {
        _entries.erase(_entries.begin(), _entries.end() - kMaxTranscriptEntries);
    }
    rebuildSpeakerIndex();
    endResetModel();
    emit speakersChanged();
}

void MeetingTranscriptModel::clear() {
    if (_entries.isEmpty()) {
        return;
    }
    beginResetModel();
    _entries.clear();
    _speakers.clear();
    endResetModel();
    emit speakersChanged();
}

void MeetingTranscriptModel::setDisplayMode(LiveCaptionDisplayMode mode) {
    if (_displayMode == mode) {
        return;
    }
    _displayMode = mode;
    if (!_entries.isEmpty()) {
        emit dataChanged(index(0, 0), index(_entries.size() - 1, 0));
    }
}

QVector<QPair<QString, QString>> MeetingTranscriptModel::distinctSpeakers() const {
    return _speakers;
}

QString MeetingTranscriptModel::resolveSpeakerKey(const MeetingTranscriptItem &item) {
    const QString id = item.speakerIdentity.trimmed();
    if (!id.isEmpty()) {
        return id;
    }
    return resolveSpeakerDisplayName(item);
}

QString MeetingTranscriptModel::resolveSpeakerDisplayName(const MeetingTranscriptItem &item) {
    const QString name = item.speakerName.trimmed();
    if (!name.isEmpty()) {
        return name;
    }
    const QString id = item.speakerIdentity.trimmed();
    if (!id.isEmpty()) {
        return id;
    }
    return QStringLiteral("Participant");
}

bool MeetingTranscriptModel::rebuildSpeakerIndex() {
    QVector<QPair<QString, QString>> next;
    QHash<QString, int> pos;
    for (const auto &entry : _entries) {
        const QString key = resolveSpeakerKey(entry);
        const QString disp = resolveSpeakerDisplayName(entry);
        auto it = pos.constFind(key);
        if (it == pos.constEnd()) {
            pos.insert(key, next.size());
            next.push_back({key, disp});
        } else if (!entry.speakerName.trimmed().isEmpty()) {
            next[it.value()].second = disp;
        }
    }
    if (next == _speakers) {
        return false;
    }
    _speakers = std::move(next);
    return true;
}

MeetingTranscriptFilterProxyModel::MeetingTranscriptFilterProxyModel(QObject *parent)
    : QSortFilterProxyModel(parent) {}

void MeetingTranscriptFilterProxyModel::setSearchQuery(const QString &query) {
    const QString clean = query.trimmed();
    if (_searchQuery == clean) {
        return;
    }
    _searchQuery = clean;
    invalidateFilter();
}

void MeetingTranscriptFilterProxyModel::setSpeakerFilter(const QString &speakerKey) {
    const QString clean = speakerKey.trimmed();
    if (_speakerFilter == clean) {
        return;
    }
    _speakerFilter = clean;
    invalidateFilter();
}

bool MeetingTranscriptFilterProxyModel::filterAcceptsRow(
    int sourceRow, const QModelIndex &sourceParent) const {
    const QAbstractItemModel *model = sourceModel();
    if (!model) {
        return true;
    }
    const QModelIndex idx = model->index(sourceRow, 0, sourceParent);
    if (!idx.isValid()) {
        return false;
    }
    const QString speakerId = idx.data(TranscriptSpeakerIdentityRole).toString().trimmed();
    const QString speakerName = idx.data(TranscriptSpeakerNameRole).toString().trimmed();
    if (!_speakerFilter.isEmpty()) {
        const QString effectiveKey = speakerId.isEmpty() ? speakerName : speakerId;
        if (effectiveKey != _speakerFilter && speakerName != _speakerFilter) {
            return false;
        }
    }
    if (_searchQuery.isEmpty()) {
        return true;
    }
    const QString text = idx.data(TranscriptTextRole).toString();
    const QString sourceText = idx.data(TranscriptSourceTextRole).toString();
    return speakerName.contains(_searchQuery, Qt::CaseInsensitive) ||
        text.contains(_searchQuery, Qt::CaseInsensitive) ||
        sourceText.contains(_searchQuery, Qt::CaseInsensitive);
}

} // namespace OpenMeeting
