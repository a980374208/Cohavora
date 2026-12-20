// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/participants_list_model.h"

namespace OpenMeeting {

// ----------------------------------------------------
// ParticipantListModel implementation
// ----------------------------------------------------

ParticipantListModel::ParticipantListModel(QObject *parent)
    : QAbstractListModel(parent) {
}

int ParticipantListModel::rowCount(const QModelIndex &parent) const {
    if (parent.isValid()) return 0;
    return static_cast<int>(_items.size());
}

QVariant ParticipantListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_items.size())) {
        return QVariant();
    }

    const auto &item = _items[index.row()];
    switch (role) {
        case Qt::DisplayRole:
        case NameRole:
            return item.name;
        case IdentityRole:
            return item.identity;
        case IsLocalRole:
            return item.isLocal;
        case IsHostRole:
            return item.isHost;
        case IsHandRaisedRole:
            return item.isHandRaised;
        case IsAudioMutedRole:
            return item.isAudioMuted;
        case IsVideoEnabledRole:
            return item.isVideoEnabled;
        case IsSpeakingRole:
            return item.isSpeaking;
        case AudioLevelRole:
            return item.audioLevel;
        default:
            break;
    }
    return QVariant();
}

void ParticipantListModel::setParticipants(const std::vector<ParticipantInfo> &participants) {
    bool sameIdentities = participants.size() == _items.size();
    int firstChanged = -1;
    int lastChanged = -1;
    QVector<int> changedRoles;
    auto addRole = [&changedRoles](int role) {
        if (!changedRoles.contains(role)) changedRoles.push_back(role);
    };
    if (sameIdentities) {
        for (int row = 0; row != static_cast<int>(participants.size()); ++row) {
            const auto &before = _items[row];
            const auto &after = participants[row];
            if (before.identity != after.identity) {
                sameIdentities = false;
                break;
            }
            bool rowChanged = false;
            if (before.name != after.name) { rowChanged = true; addRole(Qt::DisplayRole); addRole(NameRole); }
            if (before.isLocal != after.isLocal) { rowChanged = true; addRole(IsLocalRole); }
            if (before.isHost != after.isHost) { rowChanged = true; addRole(IsHostRole); }
            if (before.isHandRaised != after.isHandRaised) { rowChanged = true; addRole(IsHandRaisedRole); }
            if (before.isAudioMuted != after.isAudioMuted) { rowChanged = true; addRole(IsAudioMutedRole); }
            if (before.isVideoEnabled != after.isVideoEnabled) { rowChanged = true; addRole(IsVideoEnabledRole); }
            if (before.isSpeaking != after.isSpeaking) { rowChanged = true; addRole(IsSpeakingRole); }
            if (before.audioLevel != after.audioLevel) { rowChanged = true; addRole(AudioLevelRole); }
            if (rowChanged) {
                if (firstChanged < 0) firstChanged = row;
                lastChanged = row;
            }
        }
    }
    if (sameIdentities) {
        // Media/speaking snapshots do not replace participant identities. Keep
        // view indexes and the scroll position, including inside a menu's loop.
        _items = participants;
        if (firstChanged >= 0) emit dataChanged(index(firstChanged), index(lastChanged), changedRoles);
        return;
    }
    beginResetModel();
    _items = participants;
    endResetModel();
}

ParticipantInfo ParticipantListModel::participantAt(int row) const {
    if (row >= 0 && row < static_cast<int>(_items.size())) {
        return _items[row];
    }
    return ParticipantInfo();
}

ParticipantInfo ParticipantListModel::findParticipantById(const QString &identity) const {
    for (const auto &item : _items) {
        if (item.identity == identity) {
            return item;
        }
    }
    return ParticipantInfo();
}

// ----------------------------------------------------
// ParticipantFilterProxyModel implementation
// ----------------------------------------------------

ParticipantFilterProxyModel::ParticipantFilterProxyModel(QObject *parent)
    : QSortFilterProxyModel(parent) {
    setDynamicSortFilter(true);
    sort(0, Qt::AscendingOrder);
}

void ParticipantFilterProxyModel::setSearchKeyword(const QString &keyword) {
    _keyword = keyword.trimmed();
    invalidateFilter();
}

bool ParticipantFilterProxyModel::filterAcceptsRow(int source_row, const QModelIndex &source_parent) const {
    if (_keyword.isEmpty()) {
        return true;
    }

    QModelIndex idx = sourceModel()->index(source_row, 0, source_parent);
    QString name = idx.data(NameRole).toString();
    QString identity = idx.data(IdentityRole).toString();

    return name.contains(_keyword, Qt::CaseInsensitive) || identity.contains(_keyword, Qt::CaseInsensitive);
}

bool ParticipantFilterProxyModel::lessThan(const QModelIndex &source_left, const QModelIndex &source_right) const {
    bool leftLocal = source_left.data(IsLocalRole).toBool();
    bool rightLocal = source_right.data(IsLocalRole).toBool();
    if (leftLocal != rightLocal) {
        return leftLocal; // Pin local user at top
    }

    bool leftHost = source_left.data(IsHostRole).toBool();
    bool rightHost = source_right.data(IsHostRole).toBool();
    if (leftHost != rightHost) {
        return leftHost; // Pin host right below local user
    }

    bool leftHandRaised = source_left.data(IsHandRaisedRole).toBool();
    bool rightHandRaised = source_right.data(IsHandRaisedRole).toBool();
    if (leftHandRaised != rightHandRaised) {
        return leftHandRaised; // Prioritize raised hands
    }

    bool leftSpeaking = source_left.data(IsSpeakingRole).toBool();
    bool rightSpeaking = source_right.data(IsSpeakingRole).toBool();
    if (leftSpeaking != rightSpeaking) {
        return leftSpeaking; // Prioritize active speaker
    }

    QString leftName = source_left.data(NameRole).toString();
    QString rightName = source_right.data(NameRole).toString();
    return leftName.localeAwareCompare(rightName) < 0;
}

} // namespace OpenMeeting
