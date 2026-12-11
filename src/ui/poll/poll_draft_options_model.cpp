// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/poll/poll_draft_options_model.h"

#include <QtCore/QCoreApplication>

namespace MeetingUI {

PollDraftOptionsModel::PollDraftOptionsModel(QObject *parent)
    : QAbstractListModel(parent) {
    _options.assign(cohavora::poll::kMinOptions, QString());
}

int PollDraftOptionsModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(_options.size());
}

QVariant PollDraftOptionsModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_options.size())) {
        return {};
    }
    const int row = index.row();
    switch (role) {
    case Qt::DisplayRole:
    case Qt::EditRole:
        return _options[static_cast<std::size_t>(row)];
    case IndexRole:
        return row;
    case CanRemoveRole:
        return canRemoveOption();
    case PlaceholderRole:
        return QCoreApplication::translate("MeetingUI", "Option %1").arg(row + 1);
    default:
        return {};
    }
}

bool PollDraftOptionsModel::setData(const QModelIndex &index, const QVariant &value, int role) {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_options.size())) {
        return false;
    }
    if (role != Qt::EditRole && role != Qt::DisplayRole) {
        return false;
    }
    const QString text = value.toString();
    auto &slot = _options[static_cast<std::size_t>(index.row())];
    if (slot == text) {
        return false;
    }
    slot = text;
    emit dataChanged(index, index, {Qt::DisplayRole, Qt::EditRole});
    emit optionsChanged();
    return true;
}

Qt::ItemFlags PollDraftOptionsModel::flags(const QModelIndex &index) const {
    if (!index.isValid()) {
        return Qt::NoItemFlags;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable;
}

bool PollDraftOptionsModel::addOption(const QString &initialText) {
    if (!canAddOption()) {
        return false;
    }
    const bool wasMin = !canRemoveOption();
    const int insertAt = static_cast<int>(_options.size());
    beginInsertRows(QModelIndex(), insertAt, insertAt);
    _options.push_back(initialText);
    endInsertRows();

    if (wasMin && _options.size() > cohavora::poll::kMinOptions) {
        emit dataChanged(index(0), index(insertAt), {CanRemoveRole});
    }
    emit optionsChanged();
    return true;
}

bool PollDraftOptionsModel::removeOption(int row) {
    if (!canRemoveOption() || row < 0 || row >= static_cast<int>(_options.size())) {
        return false;
    }
    beginRemoveRows(QModelIndex(), row, row);
    _options.erase(_options.begin() + row);
    endRemoveRows();

    if (!_options.empty()) {
        emit dataChanged(
            index(0),
            index(static_cast<int>(_options.size()) - 1),
            {IndexRole, CanRemoveRole, PlaceholderRole});
    }
    emit optionsChanged();
    return true;
}

void PollDraftOptionsModel::resetDefaults() {
    beginResetModel();
    _options.assign(cohavora::poll::kMinOptions, QString());
    endResetModel();
    emit optionsChanged();
}

QStringList PollDraftOptionsModel::nonEmptyOptions() const {
    QStringList out;
    for (const QString &opt : _options) {
        const QString trimmed = opt.trimmed();
        if (!trimmed.isEmpty()) {
            out.push_back(trimmed);
        }
    }
    return out;
}

int PollDraftOptionsModel::nonEmptyOptionCount() const {
    return nonEmptyOptions().size();
}

} // namespace MeetingUI
