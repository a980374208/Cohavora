// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/poll/poll_protocol.h"

#include <QtCore/QAbstractListModel>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include <vector>

namespace MeetingUI {

class PollDraftOptionsModel final : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role {
        IndexRole = Qt::UserRole + 1,
        CanRemoveRole,
        PlaceholderRole,
    };

    explicit PollDraftOptionsModel(QObject *parent = nullptr);
    ~PollDraftOptionsModel() override = default;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    bool addOption(const QString &initialText = {});
    bool removeOption(int row);
    void resetDefaults();

    [[nodiscard]] bool canAddOption() const noexcept {
        return _options.size() < cohavora::poll::kMaxOptions;
    }
    [[nodiscard]] bool canRemoveOption() const noexcept {
        return _options.size() > cohavora::poll::kMinOptions;
    }
    [[nodiscard]] QStringList nonEmptyOptions() const;
    [[nodiscard]] int nonEmptyOptionCount() const;

signals:
    void optionsChanged();

private:
    std::vector<QString> _options;
};

} // namespace MeetingUI
