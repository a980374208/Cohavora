// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/core/meeting_transcript_types.h"
#include "src/net/session_manager.h"

#include <QtCore/QRect>
#include <QtWidgets/QStyledItemDelegate>

namespace OpenMeeting {

/**
 * @brief Real-time multi-party transcript MVD item delegate: purely paints speaker avatar, badge, timestamp, and bilingual source/translated text without creating row widgets.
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
