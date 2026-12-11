// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QRect>
#include <QtWidgets/QStyledItemDelegate>

namespace MeetingUI {

class PollDraftOptionDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit PollDraftOptionDelegate(QObject *parent = nullptr);
    ~PollDraftOptionDelegate() override = default;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(
        QPainter *painter,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const override;
    bool editorEvent(
        QEvent *event,
        QAbstractItemModel *model,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) override;

    QWidget *createEditor(
        QWidget *parent,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const override;
    void setEditorData(QWidget *editor, const QModelIndex &index) const override;
    void setModelData(
        QWidget *editor,
        QAbstractItemModel *model,
        const QModelIndex &index) const override;
    void updateEditorGeometry(
        QWidget *editor,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const override;

signals:
    void removeRequested(int row);

private:
    static QRect cardRect(const QRect &optionRect);
    static QRect removeButtonRect(const QRect &card);
    static QRect textFieldRect(const QRect &card, bool canRemove);
};

} // namespace MeetingUI
