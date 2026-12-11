// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QRect>
#include <QtWidgets/QStyledItemDelegate>

namespace MeetingUI {

class PluginCatalogDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit PluginCatalogDelegate(QObject *parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool editorEvent(
        QEvent *event,
        QAbstractItemModel *model,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) override;

private:
    static QRect cardRect(const QRect &optionRect);
    static QRect toggleRect(const QRect &card);
};

} // namespace MeetingUI
