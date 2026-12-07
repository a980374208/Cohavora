// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QPersistentModelIndex>
#include <QtWidgets/QStyledItemDelegate>
#include <vector>

class QTimer;
class QTreeView;

namespace MeetingUI {

// Unified clean MVD delegate for both ContactsTreeModel and OrgDirectoryTreeModel:
// renders collapsible Group/Department header rows (with crisp vector chevron and right-aligned online/total counter),
// indented Member rows (avatar + presence dot + name + leader badge + subtitle), and inline Notice rows.
class ContactsTreeDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit ContactsTreeDelegate(QTreeView *view, QObject *parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private:
    QTreeView *_view = nullptr;
    struct ChevronAnim {
        QPersistentModelIndex index;
        double from = 0.0;
        double to = 0.0;
        qint64 startMs = 0;
    };
    void startChevronAnimation(const QModelIndex &index, bool expanded);
    double chevronProgressFor(const QModelIndex &index, bool expanded) const;
    bool eventFilter(QObject *watched, QEvent *event) override;
    mutable QTimer *_chevronTimer = nullptr;
    mutable QElapsedTimer _clock;
    mutable std::vector<ChevronAnim> _chevronAnims;
};

} // namespace MeetingUI
