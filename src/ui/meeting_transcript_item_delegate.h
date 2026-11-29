#pragma once

#include "src/core/meeting_transcript_types.h"
#include "src/net/session_manager.h"

#include <QtCore/QRect>
#include <QtWidgets/QStyledItemDelegate>

namespace OpenMeeting {

/**
 * @brief 多人实时转写 MVD 行委托：纯绘制说话人头像、标签、时间戳、双语原译文，不创建行控件。
 */
class MeetingTranscriptItemDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit MeetingTranscriptItemDelegate(QObject *parent = nullptr);

    void paint(
        QPainter *painter,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const override;
    QSize sizeHint(
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const override;

private:
    struct ItemLayout {
        int totalHeight = 0;
        QRect cardRect;
        QRect avatarRect;
        QRect speakerRect;
        QRect aiBadgeRect;
        QRect liveBadgeRect;
        QRect timeRect;
        QRect primaryRect;
        QRect secondaryBarRect;
        QRect secondaryRect;
        QString speakerDisplay;
        QString primaryText;
        QString secondaryText;
        QString timeText;
        bool isAgentGenerated = false;
        bool isLocalSpeaker = false;
        bool isFinal = true;
    };

    [[nodiscard]] int effectiveWidth(const QStyleOptionViewItem &option) const;
    [[nodiscard]] ItemLayout computeLayout(
        const QRect &bounds,
        const QFont &baseFont,
        const MeetingTranscriptItem &item,
        LiveCaptionDisplayMode mode) const;
};

} // namespace OpenMeeting
