// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QHash>
#include <QtCore/QRect>
#include <QtCore/QString>
#include <QtGui/QPixmap>
#include <QtWidgets/QStyledItemDelegate>

namespace MeetingUI {

class VirtualBgItemDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit VirtualBgItemDelegate(QObject *parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool editorEvent(
        QEvent *event,
        QAbstractItemModel *model,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) override;

signals:
    void customImagePickerRequested();
    void removeCustomImageRequested(const QString &itemId);

private:
    static QRect cardRect(const QRect &optionRect);
    static QRect removeBadgeRect(const QRect &card);

    mutable QHash<QString, QPixmap> _fittedCache;
};

} // namespace MeetingUI
