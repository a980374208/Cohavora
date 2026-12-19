// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtWidgets/QStyledItemDelegate>

namespace MeetingUI {

class ThemeGalleryDelegate final : public QStyledItemDelegate {
  Q_OBJECT
public:
  explicit ThemeGalleryDelegate(QObject *parent = nullptr);
  QSize sizeHint(const QStyleOptionViewItem &option,
                 const QModelIndex &index) const override;
  void paint(QPainter *painter, const QStyleOptionViewItem &option,
             const QModelIndex &index) const override;
};

} // namespace MeetingUI
