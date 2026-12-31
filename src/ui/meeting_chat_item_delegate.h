// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/meeting_chat_types.h"

#include <QtCore/QRect>
#include <QtWidgets/QStyledItemDelegate>

namespace OpenMeeting {

/**
 * @brief Meeting chat MVD item delegate: pure painting + hit-testing without creating bubble child widgets.
 */
class MeetingChatItemDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit MeetingChatItemDelegate(QObject *parent = nullptr);
    enum class Action { Retry, Preview, File };
    static bool canInvoke(Action action, const ChatMessageItem &item);
    bool invoke(Action action, const ChatMessageItem &item);

    void paint(
        QPainter *painter,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const override;
    QSize sizeHint(
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const override;
    bool editorEvent(
        QEvent *event,
        QAbstractItemModel *model,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) override;
    bool helpEvent(
        QHelpEvent *event,
        QAbstractItemView *view,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) override;

signals:
    void retryClicked(const QString &messageId);
    void imagePreviewRequested(const QString &messageId);
    void fileActionRequested(const QString &messageId);

private:
    struct ItemLayout {
        int totalHeight = 0;
        QRect avatarRect;
        QRect senderRect;
        QRect privateBadgeRect;
        QRect headerTimeRect;
        QRect bubbleRect;
        QRect textRect;
        QRect imageRect;
        QRect imageCaptionRect;
        QRect fileIconRect;
        QRect fileNameRect;
        QRect fileSizeRect;
        QRect fileActionRect;
        QRect progressRect;
        QRect footerStatusRect;
        QRect footerTimeRect;
        QRect retryRect;
        QRect recalledPillRect;
    };

    ItemLayout computeLayout(
        const QRect &bounds,
        const QFont &baseFont,
        const ChatMessageItem &item,
        const QPixmap &thumbnail) const;
    int effectiveWidth(const QStyleOptionViewItem &option) const;
};

} // namespace OpenMeeting
