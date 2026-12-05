// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/meeting_transcript_item_delegate.h"

#include "src/ui/app_theme.h"
#include "src/ui/meeting_transcript_model.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtGui/QFontMetrics>
#include <QtGui/QPainter>
#include <QtGui/QTextOption>
#include <QtWidgets/QAbstractItemView>

#include <algorithm>
#include <vector>

namespace OpenMeeting {
namespace Theme = MeetingUI::AppTheme;

namespace {

QColor speakerAvatarColor(const QString &seed) {
    static const std::vector<QColor> kColors = {
        QColor("#4F46E5"), QColor("#059669"), QColor("#D97706"),
        QColor("#DC2626"), QColor("#7C3AED"), QColor("#0891B2"),
        QColor("#DB2777"), QColor("#2563EB")
    };
    return kColors[qHash(seed) % kColors.size()];
}

void resolveDisplayTexts(
    const MeetingTranscriptItem &item,
    LiveCaptionDisplayMode mode,
    QString &outPrimary,
    QString &outSecondary) {
    outPrimary.clear();
    outSecondary.clear();
    const QString text = item.text.trimmed();
    const QString source = item.sourceText.trimmed();
    const bool hasDistinctTranslation = item.isTranslated &&
        !source.isEmpty() && !text.isEmpty() && source != text;

    if (!hasDistinctTranslation) {
        outPrimary = text.isEmpty() ? source : text;
        return;
    }

    switch (mode) {
    case LiveCaptionDisplayMode::Bilingual:
        outPrimary = source;
        outSecondary = text;
        break;
    case LiveCaptionDisplayMode::OriginalOnly:
        outPrimary = source;
        break;
    case LiveCaptionDisplayMode::TranslatedOnly:
    default:
        outPrimary = text;
        break;
    }
}

} // namespace

MeetingTranscriptItemDelegate::MeetingTranscriptItemDelegate(QObject *parent)
    : QStyledItemDelegate(parent) {}

int MeetingTranscriptItemDelegate::effectiveWidth(const QStyleOptionViewItem &option) const {
    if (option.rect.width() > 40) {
        return option.rect.width();
    }
    if (option.widget) {
        if (const auto *view = qobject_cast<const QAbstractItemView *>(option.widget)) {
            if (view->viewport() && view->viewport()->width() > 40) {
                return view->viewport()->width();
            }
        }
        if (option.widget->width() > 40) {
            return option.widget->width();
        }
    }
    return 320;
}

MeetingTranscriptItemDelegate::ItemLayout MeetingTranscriptItemDelegate::computeLayout(
    const QRect &bounds,
    const QFont &baseFont,
    const MeetingTranscriptItem &item,
    LiveCaptionDisplayMode mode) const {
    ItemLayout layout;
    const int width = std::max(240, bounds.width());
    const int left = bounds.left();
    const int top = bounds.top();

    layout.cardRect = QRect(left + 8, top + 3, width - 16, 0);
    layout.isAgentGenerated = item.isAgentGenerated;
    layout.isLocalSpeaker = item.isLocalSpeaker;
    layout.isFinal = item.isFinal;

    QString speaker = item.speakerName.trimmed();
    if (speaker.isEmpty()) {
        speaker = item.speakerIdentity.trimmed().isEmpty()
            ? QCoreApplication::translate("MeetingUI", "Participant")
            : item.speakerIdentity.trimmed();
    }
    if (item.isLocalSpeaker && !speaker.contains(QCoreApplication::translate("MeetingUI", "(Me)"))) {
        speaker += QLatin1Char(' ') + QCoreApplication::translate("MeetingUI", "(Me)");
    }
    layout.speakerDisplay = speaker;

    layout.timeText = (item.timestampMs > 0
        ? QDateTime::fromMSecsSinceEpoch(item.timestampMs)
        : QDateTime::currentDateTime()).toString(QStringLiteral("HH:mm:ss"));

    resolveDisplayTexts(item, mode, layout.primaryText, layout.secondaryText);

    QFont headerFont = baseFont;
    headerFont.setPixelSize(12);
    headerFont.setBold(true);
    const QFontMetrics headerFm(headerFont);

    QFont badgeFont = baseFont;
    badgeFont.setPixelSize(10);
    badgeFont.setBold(true);
    const QFontMetrics badgeFm(badgeFont);

    QFont bodyFont = baseFont;
    bodyFont.setPixelSize(13);
    const QFontMetrics bodyFm(bodyFont);

    QFont secondaryFont = baseFont;
    secondaryFont.setPixelSize(12);
    const QFontMetrics secondaryFm(secondaryFont);

    const int innerLeft = layout.cardRect.left() + 10;
    const int innerRight = layout.cardRect.right() - 10;
    const int innerTop = layout.cardRect.top() + 8;

    layout.avatarRect = QRect(innerLeft, innerTop + 2, 28, 28);
    const int contentLeft = layout.avatarRect.right() + 10;

    const int timeW = badgeFm.horizontalAdvance(layout.timeText) + 8;
    layout.timeRect = QRect(innerRight - timeW, innerTop, timeW, 20);

    int rightLimit = layout.timeRect.left() - 6;
    if (!item.isFinal) {
        const QString liveTxt = QCoreApplication::translate("MeetingUI", "Live");
        const int liveW = badgeFm.horizontalAdvance(liveTxt) + 12;
        layout.liveBadgeRect = QRect(rightLimit - liveW, innerTop + 2, liveW, 16);
        rightLimit = layout.liveBadgeRect.left() - 6;
    }
    if (item.isAgentGenerated) {
        const QString aiTxt = QStringLiteral("AI");
        const int aiW = badgeFm.horizontalAdvance(aiTxt) + 12;
        layout.aiBadgeRect = QRect(rightLimit - aiW, innerTop + 2, aiW, 16);
        rightLimit = layout.aiBadgeRect.left() - 6;
    }

    const int speakerW = std::max(40, rightLimit - contentLeft);
    layout.speakerRect = QRect(contentLeft, innerTop, speakerW, 20);

    const int textW = std::max(80, innerRight - contentLeft);
    const QRect primaryBounds = bodyFm.boundingRect(
        QRect(0, 0, textW, 10000),
        Qt::TextWordWrap | Qt::AlignLeft,
        layout.primaryText);
    int y = layout.speakerRect.bottom() + 4;
    layout.primaryRect = QRect(contentLeft, y, textW, std::max(18, primaryBounds.height() + 2));
    y = layout.primaryRect.bottom() + 4;

    if (!layout.secondaryText.isEmpty()) {
        const int secTextW = std::max(60, textW - 10);
        const QRect secBounds = secondaryFm.boundingRect(
            QRect(0, 0, secTextW, 10000),
            Qt::TextWordWrap | Qt::AlignLeft,
            layout.secondaryText);
        const int secH = std::max(16, secBounds.height() + 2);
        layout.secondaryBarRect = QRect(contentLeft + 1, y + 2, 2, secH - 4);
        layout.secondaryRect = QRect(contentLeft + 9, y, secTextW, secH);
        y = layout.secondaryRect.bottom() + 4;
    }

    const int bottomY = std::max(layout.avatarRect.bottom(), y) + 6;
    layout.cardRect.setBottom(bottomY);
    layout.totalHeight = bottomY - top + 3;
    return layout;
}

QSize MeetingTranscriptItemDelegate::sizeHint(
    const QStyleOptionViewItem &option,
    const QModelIndex &index) const {
    if (!index.isValid()) {
        return QSize(320, 60);
    }
    const auto item = index.data(TranscriptEntryRole).value<MeetingTranscriptItem>();
    const auto mode = static_cast<LiveCaptionDisplayMode>(index.data(TranscriptDisplayModeRole).toInt());
    const int w = effectiveWidth(option);
    const ItemLayout layout = computeLayout(QRect(0, 0, w, 0), option.font, item, mode);
    return QSize(w, std::max(48, layout.totalHeight));
}

void MeetingTranscriptItemDelegate::paint(
    QPainter *painter,
    const QStyleOptionViewItem &option,
    const QModelIndex &index) const {
    if (!painter || !index.isValid()) {
        return;
    }
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    const auto item = index.data(TranscriptEntryRole).value<MeetingTranscriptItem>();
    const auto mode = static_cast<LiveCaptionDisplayMode>(index.data(TranscriptDisplayModeRole).toInt());
    const QRect bounds(option.rect.left(), option.rect.top(), effectiveWidth(option), option.rect.height());
    const ItemLayout layout = computeLayout(bounds, option.font, item, mode);

    const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
    const QColor cardBg = hovered
        ? Theme::color(Theme::ColorRole::Hover)
        : Theme::color(Theme::ColorRole::SurfaceAlt);
    painter->setPen(QPen(Theme::color(Theme::ColorRole::Border), 1));
    painter->setBrush(cardBg);
    painter->drawRoundedRect(layout.cardRect, 8, 8);

    // 1. Speaker initials avatar
    const QString avatarSeed = item.speakerIdentity.trimmed().isEmpty()
        ? layout.speakerDisplay
        : item.speakerIdentity.trimmed();
    painter->setPen(Qt::NoPen);
    painter->setBrush(speakerAvatarColor(avatarSeed));
    painter->drawEllipse(layout.avatarRect);

    QFont avatarFont = option.font;
    avatarFont.setPixelSize(12);
    avatarFont.setBold(true);
    painter->setFont(avatarFont);
    painter->setPen(Qt::white);
    const QString initial = layout.speakerDisplay.trimmed().isEmpty()
        ? QStringLiteral("?")
        : layout.speakerDisplay.trimmed().left(1).toUpper();
    painter->drawText(layout.avatarRect, Qt::AlignCenter, initial);

    // 2. Speaker name, badges, timestamp
    QFont headerFont = option.font;
    headerFont.setPixelSize(12);
    headerFont.setBold(true);
    painter->setFont(headerFont);
    const QFontMetrics headerFm(headerFont);
    painter->setPen(item.isLocalSpeaker
        ? Theme::color(Theme::ColorRole::Accent)
        : Theme::color(Theme::ColorRole::Text));
    painter->drawText(
        layout.speakerRect,
        Qt::AlignLeft | Qt::AlignVCenter,
        headerFm.elidedText(layout.speakerDisplay, Qt::ElideRight, layout.speakerRect.width()));

    QFont badgeFont = option.font;
    badgeFont.setPixelSize(10);
    badgeFont.setBold(true);
    painter->setFont(badgeFont);

    if (!layout.aiBadgeRect.isEmpty()) {
        QColor aiBg = Theme::color(Theme::ColorRole::AccentSoft);
        painter->setPen(Qt::NoPen);
        painter->setBrush(aiBg);
        painter->drawRoundedRect(layout.aiBadgeRect, 4, 4);
        painter->setPen(Theme::color(Theme::ColorRole::Accent));
        painter->drawText(layout.aiBadgeRect, Qt::AlignCenter, QStringLiteral("AI"));
    }

    if (!layout.liveBadgeRect.isEmpty()) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(Theme::color(Theme::ColorRole::Accent));
        painter->drawRoundedRect(layout.liveBadgeRect, 4, 4);
        painter->setPen(Theme::color(Theme::ColorRole::OnAccent));
        painter->drawText(layout.liveBadgeRect, Qt::AlignCenter,
            QCoreApplication::translate("MeetingUI", "Live"));
    }

    painter->setPen(Theme::color(Theme::ColorRole::TextMuted));
    painter->drawText(layout.timeRect, Qt::AlignRight | Qt::AlignVCenter, layout.timeText);

    // 3. Primary body
    QFont bodyFont = option.font;
    bodyFont.setPixelSize(13);
    painter->setFont(bodyFont);
    painter->setPen(item.isFinal
        ? Theme::color(Theme::ColorRole::Text)
        : Theme::color(Theme::ColorRole::TextSecondary));
    QTextOption textOpt(Qt::AlignLeft | Qt::AlignTop);
    textOpt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    painter->drawText(QRectF(layout.primaryRect), layout.primaryText, textOpt);

    // 4. Secondary translation line (when Bilingual & translated)
    if (!layout.secondaryRect.isEmpty()) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(Theme::color(Theme::ColorRole::Accent));
        painter->drawRoundedRect(layout.secondaryBarRect, 1, 1);

        QFont secFont = option.font;
        secFont.setPixelSize(12);
        painter->setFont(secFont);
        painter->setPen(Theme::color(Theme::ColorRole::TextSecondary));
        painter->drawText(QRectF(layout.secondaryRect), layout.secondaryText, textOpt);
    }

    painter->restore();
}

} // namespace OpenMeeting
