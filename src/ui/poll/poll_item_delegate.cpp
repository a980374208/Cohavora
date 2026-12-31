// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/poll/poll_item_delegate.h"

#include "src/ui/app_theme.h"
#include "src/ui/poll/meeting_poll_model.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QEvent>
#include <QtCore/QPersistentModelIndex>
#include <QtGui/QFontMetrics>
#include <QtGui/QHelpEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPen>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QMenu>
#include <QAction>
#include <QtWidgets/QToolTip>

#include <algorithm>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {

constexpr int kCardSideMargin = 8;
constexpr int kInnerPadX = 12;
constexpr int kTitleFontPx = 14;
constexpr int kOptionFontPx = 13;
constexpr int kButtonFontPx = 12;
constexpr int kMetaFontPx = 11;

QString statusDisplayText(cohavora::poll::PollStatus status) {
    switch (status) {
    case cohavora::poll::PollStatus::Open:
        return QCoreApplication::translate("MeetingUI", "Live");
    case cohavora::poll::PollStatus::Closed:
        return QCoreApplication::translate("MeetingUI", "Ended");
    case cohavora::poll::PollStatus::Published:
        return QCoreApplication::translate("MeetingUI", "Published");
    case cohavora::poll::PollStatus::Cancelled:
        return QCoreApplication::translate("MeetingUI", "Cancelled");
    case cohavora::poll::PollStatus::Archived:
        return QCoreApplication::translate("MeetingUI", "Archived");
    }
    return {};
}

QColor statusColor(cohavora::poll::PollStatus status) {
    switch (status) {
    case cohavora::poll::PollStatus::Open:
        return Theme::color(Theme::ColorRole::Accent);
    case cohavora::poll::PollStatus::Closed:
        return Theme::color(Theme::ColorRole::Warning);
    case cohavora::poll::PollStatus::Published:
        return Theme::color(Theme::ColorRole::Success);
    case cohavora::poll::PollStatus::Cancelled:
        return Theme::color(Theme::ColorRole::Danger);
    case cohavora::poll::PollStatus::Archived:
        return Theme::color(Theme::ColorRole::TextMuted);
    }
    return Theme::color(Theme::ColorRole::TextMuted);
}

void drawCardSegmentBackground(
    QPainter *painter,
    const QRect &rect,
    bool roundTop,
    bool roundBottom) {
    const QColor bg = Theme::color(Theme::ColorRole::Surface);
    const QColor border = Theme::color(Theme::ColorRole::Border);

    QPainterPath path;
    constexpr qreal r = 8.0;
    const QRectF rf = QRectF(rect).adjusted(0.5, 0.0, -0.5, 0.0);

    if (roundTop && roundBottom) {
        path.addRoundedRect(rf.adjusted(0.0, 0.5, 0.0, -0.5), r, r);
    } else if (roundTop) {
        path.moveTo(rf.left(), rf.bottom());
        path.lineTo(rf.left(), rf.top() + r);
        path.quadTo(rf.left(), rf.top() + 0.5, rf.left() + r, rf.top() + 0.5);
        path.lineTo(rf.right() - r, rf.top() + 0.5);
        path.quadTo(rf.right(), rf.top() + 0.5, rf.right(), rf.top() + r);
        path.lineTo(rf.right(), rf.bottom());
        path.closeSubpath();
    } else if (roundBottom) {
        path.moveTo(rf.left(), rf.top());
        path.lineTo(rf.left(), rf.bottom() - r);
        path.quadTo(rf.left(), rf.bottom() - 0.5, rf.left() + r, rf.bottom() - 0.5);
        path.lineTo(rf.right() - r, rf.bottom() - 0.5);
        path.quadTo(rf.right(), rf.bottom() - 0.5, rf.right(), rf.bottom() - r);
        path.lineTo(rf.right(), rf.top());
        path.closeSubpath();
    } else {
        path.addRect(rf);
    }

    painter->fillPath(path, bg);
    painter->setPen(QPen(border, 1.0));
    if (roundTop) {
        painter->drawPath(path);
    } else if (roundBottom) {
        // Draw left, bottom, right without double top border.
        painter->drawLine(QPointF(rf.left(), rf.top()), QPointF(rf.left(), rf.bottom() - r));
        painter->drawLine(QPointF(rf.right(), rf.top()), QPointF(rf.right(), rf.bottom() - r));
        painter->drawLine(QPointF(rf.left() + r, rf.bottom() - 0.5), QPointF(rf.right() - r, rf.bottom() - 0.5));
        painter->drawArc(QRectF(rf.left(), rf.bottom() - 2 * r, 2 * r, 2 * r), 180 * 16, 90 * 16);
        painter->drawArc(QRectF(rf.right() - 2 * r, rf.bottom() - 2 * r, 2 * r, 2 * r), 270 * 16, 90 * 16);
    } else {
        painter->drawLine(QPointF(rf.left(), rf.top()), QPointF(rf.left(), rf.bottom()));
        painter->drawLine(QPointF(rf.right(), rf.top()), QPointF(rf.right(), rf.bottom()));
    }
}

} // namespace

PollItemDelegate::PollItemDelegate(QObject *parent)
    : QStyledItemDelegate(parent) {}

int PollItemDelegate::effectiveWidth(const QStyleOptionViewItem &option) const {
    if (option.rect.width() > 60) {
        return option.rect.width();
    }
    if (option.widget) {
        if (const auto *view = qobject_cast<const QAbstractItemView *>(option.widget)) {
            if (view->viewport() && view->viewport()->width() > 60) {
                return view->viewport()->width();
            }
        }
        if (option.widget->width() > 60) {
            return option.widget->width();
        }
    }
    return 320;
}

QFont PollItemDelegate::fixedFont(const QFont &base, int px, bool bold) const {
    QFont f = base;
    f.setPixelSize(px);
    f.setBold(bold);
    return f;
}

QString PollItemDelegate::formatCountdown(qint64 deadlineMs) const {
    if (deadlineMs <= 0) {
        return {};
    }
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const qint64 remainSec = std::max<qint64>(0, (deadlineMs - nowMs + 999) / 1000);
    const qint64 mins = remainSec / 60;
    const qint64 secs = remainSec % 60;
    return QCoreApplication::translate("MeetingUI", "%1:%2 left")
        .arg(mins, 2, 10, QLatin1Char('0'))
        .arg(secs, 2, 10, QLatin1Char('0'));
}

std::vector<PollItemDelegate::FooterButton> PollItemDelegate::footerActions(const QModelIndex &index) const {
    std::vector<FooterButton> buttons;
    const bool canInteract = index.data(MeetingPollModel::CanInteractOptionRole).toBool();
    const bool canSubmit = index.data(MeetingPollModel::CanSubmitVoteRole).toBool();
    const bool isUpdate = index.data(MeetingPollModel::IsSubmitUpdateRole).toBool();
    const bool isAuthority = index.data(MeetingPollModel::LocalIsAuthorityRole).toBool();
    const bool anonymous = index.data(MeetingPollModel::AnonymousRole).toBool();
    const bool countsVisible = index.data(MeetingPollModel::CountsVisibleRole).toBool();
    const int totalVoters = index.data(MeetingPollModel::TotalVotersRole).toInt();
    const auto status = static_cast<cohavora::poll::PollStatus>(
        index.data(MeetingPollModel::StatusRole).toInt());

    if (canInteract) {
        buttons.push_back(FooterButton{
            FooterButtonKind::SubmitVote,
            isUpdate
                ? QCoreApplication::translate("MeetingUI", "Update Vote")
                : QCoreApplication::translate("MeetingUI", "Submit Vote"),
            {},
            true,
            false,
            canSubmit,
        });
    }

    if (isAuthority) {
        switch (status) {
        case cohavora::poll::PollStatus::Open:
            buttons.push_back(FooterButton{
                FooterButtonKind::ClosePoll,
                QCoreApplication::translate("MeetingUI", "End Poll"),
                {},
                false,
                false,
                true,
            });
            buttons.push_back(FooterButton{
                FooterButtonKind::CancelPoll,
                QCoreApplication::translate("MeetingUI", "Cancel"),
                {},
                false,
                true,
                true,
            });
            break;
        case cohavora::poll::PollStatus::Closed:
            buttons.push_back(FooterButton{
                FooterButtonKind::PublishPoll,
                QCoreApplication::translate("MeetingUI", "Publish"),
                {},
                true,
                false,
                true,
            });
            buttons.push_back(FooterButton{
                FooterButtonKind::ArchivePoll,
                QCoreApplication::translate("MeetingUI", "Archive"),
                {},
                false,
                false,
                true,
            });
            break;
        case cohavora::poll::PollStatus::Published:
            buttons.push_back(FooterButton{
                FooterButtonKind::UnpublishPoll,
                QCoreApplication::translate("MeetingUI", "Hide Results"),
                {},
                false,
                false,
                true,
            });
            buttons.push_back(FooterButton{
                FooterButtonKind::ArchivePoll,
                QCoreApplication::translate("MeetingUI", "Archive"),
                {},
                false,
                false,
                true,
            });
            break;
        case cohavora::poll::PollStatus::Cancelled:
            buttons.push_back(FooterButton{
                FooterButtonKind::ArchivePoll,
                QCoreApplication::translate("MeetingUI", "Archive"),
                {},
                false,
                false,
                true,
            });
            break;
        case cohavora::poll::PollStatus::Archived:
            break;
        }
    }

    if (!anonymous && countsVisible && totalVoters > 0) {
        buttons.push_back(FooterButton{
            FooterButtonKind::ShowVoters,
            QCoreApplication::translate("MeetingUI", "Voters"),
            {},
            false,
            false,
            true,
        });
    }

    buttons.push_back(FooterButton{
        FooterButtonKind::ExportMenu,
        QCoreApplication::translate("MeetingUI", "Export"),
        {},
        false,
        false,
        true,
    });

    return buttons;
}

std::vector<PollItemDelegate::FooterButton> PollItemDelegate::computeFooterButtons(
    const QRect &cardRect,
    const QFont &baseFont,
    const QModelIndex &index,
    int *outTotalHeight) const {
    auto buttons = footerActions(index);
    const QFont btnFont = fixedFont(baseFont, kButtonFontPx, true);
    const QFontMetrics fm(btnFont);
    constexpr int kBtnHeight = 26;
    constexpr int kBtnGapX = 6;
    constexpr int kBtnGapY = 6;

    const int leftBound = cardRect.left() + kInnerPadX;
    const int rightBound = cardRect.right() - kInnerPadX;
    int x = leftBound;
    int y = cardRect.top() + 6;

    for (FooterButton &btn : buttons) {
        const int btnW = std::min(
            std::max(54, fm.horizontalAdvance(btn.label) + 18),
            std::max(54, rightBound - leftBound));
        if (x > leftBound && x + btnW > rightBound) {
            x = leftBound;
            y += kBtnHeight + kBtnGapY;
        }
        btn.rect = QRect(x, y, btnW, kBtnHeight);
        x += btnW + kBtnGapX;
    }

    if (outTotalHeight) {
        const int usedBottom = buttons.empty() ? 8 : (y + kBtnHeight - cardRect.top() + 10);
        *outTotalHeight = usedBottom + 8; // +8 bottom gap between cards
    }
    return buttons;
}

QSize PollItemDelegate::sizeHint(
    const QStyleOptionViewItem &option,
    const QModelIndex &index) const {
    if (!index.isValid()) {
        return {};
    }
    const int width = effectiveWidth(option);
    const int cardW = std::max(200, width - kCardSideMargin * 2);
    const auto kind = static_cast<PollRowKind>(index.data(MeetingPollModel::RowKindRole).toInt());

    if (kind == PollRowKind::HistorySectionHeader) {
        return QSize(width, 34);
    }

    if (kind == PollRowKind::PollHeader) {
        const QFont titleFont = fixedFont(option.font, kTitleFontPx, true);
        const QFontMetrics titleFm(titleFont);
        const QFont metaFont = fixedFont(option.font, kMetaFontPx, false);
        const QFontMetrics metaFm(metaFont);

        const QString title = index.data(MeetingPollModel::TitleRole).toString();
        const int statusReserveW = 84;
        const int textW = std::max(100, cardW - kInnerPadX * 2 - statusReserveW);
        const QRect titleBound = titleFm.boundingRect(
            QRect(0, 0, textW, 2000),
            Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop,
            title);
        const int h = 10 + std::max(titleFm.height(), titleBound.height()) + 6 + metaFm.height() + 8 + 6;
        return QSize(width, h);
    }

    if (kind == PollRowKind::PollOption) {
        const QFont optFont = fixedFont(option.font, kOptionFontPx, false);
        const QFontMetrics optFm(optFont);
        const QFont metaFont = fixedFont(option.font, kMetaFontPx, false);
        const QFontMetrics metaFm(metaFont);

        const QString text = index.data(MeetingPollModel::OptionTextRole).toString();
        const bool countsVisible = index.data(MeetingPollModel::CountsVisibleRole).toBool();
        const QStringList voters = index.data(MeetingPollModel::SampleVotersRole).toStringList();
        const int rightStatW = countsVisible ? 84 : 0;
        const int textW = std::max(100, cardW - kInnerPadX * 2 - 26 - rightStatW - 12);
        const QRect textBound = optFm.boundingRect(
            QRect(0, 0, textW, 2000),
            Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop,
            text);
        int h = std::max(36, textBound.height() + 14);
        if (!voters.isEmpty()) {
            h += metaFm.height() + 4;
        }
        return QSize(width, h + 6);
    }

    // PollFooter
    int totalH = 44;
    const QRect card(kCardSideMargin, 0, cardW, 200);
    computeFooterButtons(card, option.font, index, &totalH);
    return QSize(width, totalH);
}

void PollItemDelegate::paint(
    QPainter *painter,
    const QStyleOptionViewItem &option,
    const QModelIndex &index) const {
    if (!painter || !index.isValid()) {
        return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    const auto paintFocus = [&](const QRect &rect) {
        if (!option.state.testFlag(QStyle::State_HasFocus)) return;
        painter->setPen(QPen(Theme::color(Theme::ColorRole::Accent), 2.0));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(rect.adjusted(1, 1, -1, -1), 6, 6);
    };
    const auto kind = static_cast<PollRowKind>(index.data(MeetingPollModel::RowKindRole).toInt());

    if (kind == PollRowKind::HistorySectionHeader) {
        const int count = index.data(MeetingPollModel::HistoryCountRole).toInt();
        const bool expanded = index.data(MeetingPollModel::HistoryExpandedRole).toBool();
        const QRect pill = option.rect.adjusted(kCardSideMargin, 4, -kCardSideMargin, -4);
        painter->setPen(QPen(Theme::color(Theme::ColorRole::Border), 1.0));
        painter->setBrush(option.state.testFlag(QStyle::State_MouseOver)
            ? Theme::color(Theme::ColorRole::Hover)
            : Theme::color(Theme::ColorRole::SurfaceAlt));
        painter->drawRoundedRect(pill, 6, 6);

        const QFont f = fixedFont(option.font, kButtonFontPx, true);
        painter->setFont(f);
        painter->setPen(Theme::color(Theme::ColorRole::TextSecondary));
        const QString chevron = expanded ? QStringLiteral("▾ ") : QStringLiteral("▸ ");
        const QString label = chevron + QCoreApplication::translate("MeetingUI", "History (%1)").arg(count);
        painter->drawText(pill.adjusted(10, 0, -10, 0), Qt::AlignVCenter | Qt::AlignLeft, label);
        paintFocus(pill);
        painter->restore();
        return;
    }

    if (kind == PollRowKind::PollHeader) {
        const QRect card = option.rect.adjusted(kCardSideMargin, 6, -kCardSideMargin, 0);
        drawCardSegmentBackground(painter, card, true, false);
        paintFocus(card);

        const auto status = static_cast<cohavora::poll::PollStatus>(
            index.data(MeetingPollModel::StatusRole).toInt());
        const QString badgeText = statusDisplayText(status);
        const QColor badgeColor = statusColor(status);

        const QFont badgeFont = fixedFont(option.font, kMetaFontPx, true);
        const QFontMetrics badgeFm(badgeFont);
        const int badgeW = std::max(44, badgeFm.horizontalAdvance(badgeText) + 14);
        const QRect badgeRect(card.right() - kInnerPadX - badgeW, card.top() + 10, badgeW, 20);

        QColor badgeBg = badgeColor;
        badgeBg.setAlpha(32);
        painter->setPen(Qt::NoPen);
        painter->setBrush(badgeBg);
        painter->drawRoundedRect(badgeRect, 10, 10);
        painter->setFont(badgeFont);
        painter->setPen(badgeColor);
        painter->drawText(badgeRect, Qt::AlignCenter, badgeText);

        const QFont titleFont = fixedFont(option.font, kTitleFontPx, true);
        const QString title = index.data(MeetingPollModel::TitleRole).toString();
        const QRect titleRect(
            card.left() + kInnerPadX,
            card.top() + 10,
            std::max(60, badgeRect.left() - (card.left() + kInnerPadX) - 8),
            card.height() - 30);
        painter->setFont(titleFont);
        painter->setPen(Theme::color(Theme::ColorRole::Text));
        QRect usedTitleRect;
        painter->drawText(
            titleRect,
            Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop,
            title,
            &usedTitleRect);

        const auto mode = static_cast<cohavora::poll::PollChoiceMode>(
            index.data(MeetingPollModel::ChoiceModeRole).toInt());
        const int minC = index.data(MeetingPollModel::MinChoicesRole).toInt();
        const int maxC = index.data(MeetingPollModel::MaxChoicesRole).toInt();
        const bool anon = index.data(MeetingPollModel::AnonymousRole).toBool();
        const int totalVoters = index.data(MeetingPollModel::TotalVotersRole).toInt();
        const qint64 deadlineMs = index.data(MeetingPollModel::DeadlineMsRole).toLongLong();

        QStringList metaParts;
        if (mode == cohavora::poll::PollChoiceMode::SingleChoice) {
            metaParts << QCoreApplication::translate("MeetingUI", "Single choice");
        } else {
            metaParts << QCoreApplication::translate("MeetingUI", "Multi (%1-%2)").arg(minC).arg(maxC);
        }
        metaParts << (anon
            ? QCoreApplication::translate("MeetingUI", "Anonymous")
            : QCoreApplication::translate("MeetingUI", "Named"));
        metaParts << QCoreApplication::translate("MeetingUI", "%1 voted").arg(totalVoters);
        if (status == cohavora::poll::PollStatus::Open && deadlineMs > 0) {
            const QString cd = formatCountdown(deadlineMs);
            if (!cd.isEmpty()) {
                metaParts << cd;
            }
        }

        const QFont metaFont = fixedFont(option.font, kMetaFontPx, false);
        const QFontMetrics metaFm(metaFont);
        const int metaY = std::max(card.top() + 10 + usedTitleRect.height() + 6, card.bottom() - metaFm.height() - 6);
        const QRect metaRect(
            card.left() + kInnerPadX,
            metaY,
            card.width() - kInnerPadX * 2,
            metaFm.height());
        painter->setFont(metaFont);
        painter->setPen(Theme::color(Theme::ColorRole::TextSecondary));
        painter->drawText(
            metaRect,
            Qt::AlignVCenter | Qt::AlignLeft,
            metaFm.elidedText(metaParts.join(QStringLiteral(" · ")), Qt::ElideRight, metaRect.width()));

        painter->restore();
        return;
    }

    if (kind == PollRowKind::PollOption) {
        const QRect card = option.rect.adjusted(kCardSideMargin, 0, -kCardSideMargin, 0);
        drawCardSegmentBackground(painter, card, false, false);

        const QRect pill = card.adjusted(kInnerPadX, 3, -kInnerPadX, -3);
        const bool canInteract = index.data(MeetingPollModel::CanInteractOptionRole).toBool();
        const bool draftSelected = index.data(MeetingPollModel::IsDraftSelectedRole).toBool();
        const bool isMyOption = index.data(MeetingPollModel::IsMyOptionRole).toBool();
        const bool countsVisible = index.data(MeetingPollModel::CountsVisibleRole).toBool();
        const int count = index.data(MeetingPollModel::OptionCountRole).toInt();
        const double pct = index.data(MeetingPollModel::OptionPercentageRole).toDouble();
        const auto mode = static_cast<cohavora::poll::PollChoiceMode>(
            index.data(MeetingPollModel::ChoiceModeRole).toInt());
        const bool hovered = canInteract && option.state.testFlag(QStyle::State_MouseOver);

        QColor pillBg = Theme::color(Theme::ColorRole::SurfaceAlt);
        if (hovered) {
            pillBg = Theme::color(Theme::ColorRole::Hover);
        }
        const QColor borderCol = draftSelected
            ? Theme::color(Theme::ColorRole::Accent)
            : Theme::color(Theme::ColorRole::Border);

        painter->setPen(QPen(borderCol, draftSelected ? 1.5 : 1.0));
        painter->setBrush(pillBg);
        painter->drawRoundedRect(pill, 6, 6);

        if (countsVisible && pct > 0.0) {
            const double ratio = std::clamp(pct / 100.0, 0.0, 1.0);
            const QRect fillRect(
                pill.left() + 1,
                pill.top() + 1,
                std::max(4, static_cast<int>((pill.width() - 2) * ratio)),
                pill.height() - 2);
            QColor barCol = isMyOption
                ? Theme::color(Theme::ColorRole::Accent)
                : Theme::color(Theme::ColorRole::TextMuted);
            barCol.setAlpha(isMyOption ? 44 : 26);
            QPainterPath clip;
            clip.addRoundedRect(QRectF(pill).adjusted(1.0, 1.0, -1.0, -1.0), 5.0, 5.0);
            painter->save();
            painter->setClipPath(clip);
            painter->fillRect(fillRect, barCol);
            painter->restore();
        }

        // Selection indicator (radio circle or checkbox square).
        const QRect indicatorRect(pill.left() + 10, pill.top() + 10, 16, 16);
        const bool checkedVisual = draftSelected || (!canInteract && isMyOption);
        painter->setPen(QPen(
            checkedVisual ? Theme::color(Theme::ColorRole::Accent) : Theme::color(Theme::ColorRole::TextMuted),
            1.6));
        painter->setBrush(checkedVisual ? Theme::color(Theme::ColorRole::Accent) : Qt::NoBrush);
        if (mode == cohavora::poll::PollChoiceMode::SingleChoice) {
            painter->drawEllipse(indicatorRect);
            if (checkedVisual) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(Theme::color(Theme::ColorRole::OnAccent));
                painter->drawEllipse(indicatorRect.adjusted(5, 5, -5, -5));
            }
        } else {
            painter->drawRoundedRect(indicatorRect, 4, 4);
            if (checkedVisual) {
                painter->setPen(QPen(Theme::color(Theme::ColorRole::OnAccent), 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter->drawLine(
                    QPointF(indicatorRect.left() + 3.5, indicatorRect.center().y() + 0.5),
                    QPointF(indicatorRect.center().x() - 0.5, indicatorRect.bottom() - 4.0));
                painter->drawLine(
                    QPointF(indicatorRect.center().x() - 0.5, indicatorRect.bottom() - 4.0),
                    QPointF(indicatorRect.right() - 3.5, indicatorRect.top() + 4.5));
            }
        }

        const QFont metaFont = fixedFont(option.font, kMetaFontPx, true);
        const QFontMetrics metaFm(metaFont);
        int rightReserve = 10;
        if (countsVisible) {
            const QString statStr = QStringLiteral("%1 (%2%)")
                .arg(count)
                .arg(QString::number(pct, 'f', 0));
            const int statW = metaFm.horizontalAdvance(statStr) + 8;
            const QRect statRect(pill.right() - 8 - statW, pill.top() + 8, statW, 20);
            painter->setFont(metaFont);
            painter->setPen(isMyOption
                ? Theme::color(Theme::ColorRole::Accent)
                : Theme::color(Theme::ColorRole::TextSecondary));
            painter->drawText(statRect, Qt::AlignVCenter | Qt::AlignRight, statStr);
            rightReserve += statW + 6;
        } else if (isMyOption) {
            const QString votedStr = QCoreApplication::translate("MeetingUI", "Voted");
            const int vw = metaFm.horizontalAdvance(votedStr) + 12;
            const QRect votedRect(pill.right() - 8 - vw, pill.top() + 9, vw, 18);
            QColor vbg = Theme::color(Theme::ColorRole::AccentSoft);
            painter->setPen(Qt::NoPen);
            painter->setBrush(vbg);
            painter->drawRoundedRect(votedRect, 9, 9);
            painter->setFont(metaFont);
            painter->setPen(Theme::color(Theme::ColorRole::Accent));
            painter->drawText(votedRect, Qt::AlignCenter, votedStr);
            rightReserve += vw + 6;
        }

        const QFont optFont = fixedFont(option.font, kOptionFontPx, checkedVisual);
        const QString text = index.data(MeetingPollModel::OptionTextRole).toString();
        const QRect textRect(
            indicatorRect.right() + 8,
            pill.top() + 7,
            std::max(40, pill.right() - rightReserve - (indicatorRect.right() + 8)),
            pill.height() - 14);
        painter->setFont(optFont);
        painter->setPen(Theme::color(Theme::ColorRole::Text));
        QRect usedTextRect;
        painter->drawText(
            textRect,
            Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop,
            text,
            &usedTextRect);

        const QStringList voters = index.data(MeetingPollModel::SampleVotersRole).toStringList();
        if (!voters.isEmpty()) {
            const QFont voterFont = fixedFont(option.font, kMetaFontPx, false);
            const QFontMetrics voterFm(voterFont);
            const QRect voterRect(
                textRect.left(),
                usedTextRect.bottom() + 3,
                pill.right() - 10 - textRect.left(),
                voterFm.height());
            painter->setFont(voterFont);
            painter->setPen(Theme::color(Theme::ColorRole::TextMuted));
            painter->drawText(
                voterRect,
                Qt::AlignVCenter | Qt::AlignLeft,
                voterFm.elidedText(voters.join(QStringLiteral(", ")), Qt::ElideRight, voterRect.width()));
        }

        paintFocus(card);
        painter->restore();
        return;
    }

    // PollFooter
    const QRect card = option.rect.adjusted(kCardSideMargin, 0, -kCardSideMargin, -8);
    drawCardSegmentBackground(painter, card, false, true);

    const std::vector<FooterButton> buttons = computeFooterButtons(card, option.font, index);
    const QFont btnFont = fixedFont(option.font, kButtonFontPx, true);
    painter->setFont(btnFont);

    for (const FooterButton &btn : buttons) {
        QColor bg = Theme::color(Theme::ColorRole::SurfaceAlt);
        QColor fg = Theme::color(Theme::ColorRole::Text);
        QColor border = Theme::color(Theme::ColorRole::Border);

        if (btn.primary) {
            bg = btn.enabled
                ? Theme::color(Theme::ColorRole::Accent)
                : Theme::color(Theme::ColorRole::SurfaceAlt);
            fg = btn.enabled
                ? Theme::color(Theme::ColorRole::OnAccent)
                : Theme::color(Theme::ColorRole::TextMuted);
            border = btn.enabled ? bg : Theme::color(Theme::ColorRole::Border);
        } else if (btn.danger) {
            fg = Theme::color(Theme::ColorRole::Danger);
            border = Theme::color(Theme::ColorRole::Danger);
            border.setAlpha(120);
        } else if (!btn.enabled) {
            fg = Theme::color(Theme::ColorRole::TextMuted);
        }

        painter->setPen(QPen(border, 1.0));
        painter->setBrush(bg);
        painter->drawRoundedRect(btn.rect, 6, 6);
        painter->setPen(fg);
        painter->drawText(btn.rect, Qt::AlignCenter, btn.label);
    }

    paintFocus(card);
    painter->restore();
}

void PollItemDelegate::populateActions(QMenu &menu, const QModelIndex &footer, const QPoint &globalPos) {
    const QPersistentModelIndex row(footer);
    const auto pollId = row.data(MeetingPollModel::PollIdRole).toString();
    for (const auto &button : footerActions(footer)) {
        auto *action = menu.addAction(button.label);
        action->setEnabled(button.enabled);
        connect(action, &QAction::triggered, this, [this, row, pollId, globalPos, kind = button.kind] {
            if (!row.isValid() || row.data(MeetingPollModel::PollIdRole).toString() != pollId ||
                row.data(MeetingPollModel::RowKindRole).toInt() != static_cast<int>(PollRowKind::PollFooter)) return;
            const auto current = footerActions(row);
            if (std::any_of(current.begin(), current.end(), [kind](const auto &entry) {
                    return entry.kind == kind && entry.enabled;
                })) invokeAction(kind, pollId, globalPos);
        });
    }
}

void PollItemDelegate::invokeAction(FooterButtonKind kind, const QString &pollId, const QPoint &globalPos) {
    using Action = cohavora::poll::PollManageAction;
    switch (kind) {
    case FooterButtonKind::SubmitVote: emit submitVoteRequested(pollId); break;
    case FooterButtonKind::ClosePoll: emit manageActionRequested(pollId, Action::Close); break;
    case FooterButtonKind::PublishPoll: emit manageActionRequested(pollId, Action::Publish); break;
    case FooterButtonKind::UnpublishPoll: emit manageActionRequested(pollId, Action::Unpublish); break;
    case FooterButtonKind::CancelPoll: emit manageActionRequested(pollId, Action::Cancel); break;
    case FooterButtonKind::ArchivePoll: emit manageActionRequested(pollId, Action::Archive); break;
    case FooterButtonKind::ShowVoters: emit detailRequested(pollId); break;
    case FooterButtonKind::ExportMenu: emit exportRequested(pollId, globalPos); break;
    }
}

bool PollItemDelegate::editorEvent(
    QEvent *event,
    QAbstractItemModel *,
    const QStyleOptionViewItem &option,
    const QModelIndex &index) {
    if (!event || !index.isValid()) {
        return false;
    }

    const auto kind = static_cast<PollRowKind>(index.data(MeetingPollModel::RowKindRole).toInt());
    const QString pollId = index.data(MeetingPollModel::PollIdRole).toString();

    if (event->type() == QEvent::KeyPress) {
        const auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Space || ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            if (ke->isAutoRepeat()) return true;
            if (kind == PollRowKind::PollFooter && index.data(MeetingPollModel::CanSubmitVoteRole).toBool()) {
                invokeAction(FooterButtonKind::SubmitVote, pollId, {});
                return true;
            }
            if (kind == PollRowKind::HistorySectionHeader) {
                emit historyToggleRequested();
                return true;
            }
            if (kind == PollRowKind::PollOption &&
                index.data(MeetingPollModel::CanInteractOptionRole).toBool()) {
                emit optionToggled(pollId, index.data(MeetingPollModel::OptionIndexRole).toInt());
                return true;
            }
        }
        return false;
    }

    if (event->type() != QEvent::MouseButtonRelease) {
        return false;
    }
    const auto *me = static_cast<QMouseEvent *>(event);
    if (me->button() != Qt::LeftButton) {
        return false;
    }

    if (kind == PollRowKind::HistorySectionHeader) {
        const QRect pill = option.rect.adjusted(kCardSideMargin, 4, -kCardSideMargin, -4);
        if (pill.contains(me->pos())) {
            emit historyToggleRequested();
            return true;
        }
        return false;
    }

    if (kind == PollRowKind::PollOption) {
        if (!index.data(MeetingPollModel::CanInteractOptionRole).toBool()) {
            return false;
        }
        const QRect pill = option.rect.adjusted(kCardSideMargin + kInnerPadX, 3, -(kCardSideMargin + kInnerPadX), -3);
        if (pill.contains(me->pos())) {
            emit optionToggled(pollId, index.data(MeetingPollModel::OptionIndexRole).toInt());
            return true;
        }
        return false;
    }

    if (kind == PollRowKind::PollFooter) {
        const QRect card = option.rect.adjusted(kCardSideMargin, 0, -kCardSideMargin, -8);
        const std::vector<FooterButton> buttons = computeFooterButtons(card, option.font, index);
        for (const FooterButton &btn : buttons) {
            if (!btn.enabled || !btn.rect.contains(me->pos())) {
                continue;
            }
            invokeAction(btn.kind, pollId, me->globalPos());
            return true;
        }
    }

    return false;
}

bool PollItemDelegate::helpEvent(
    QHelpEvent *event,
    QAbstractItemView *view,
    const QStyleOptionViewItem &,
    const QModelIndex &index) {
    if (!event || !view || !index.isValid() || event->type() != QEvent::ToolTip) {
        return false;
    }
    const auto kind = static_cast<PollRowKind>(index.data(MeetingPollModel::RowKindRole).toInt());
    if (kind == PollRowKind::PollOption) {
        const QStringList voters = index.data(MeetingPollModel::SampleVotersRole).toStringList();
        if (!voters.isEmpty()) {
            QToolTip::showText(
                event->globalPos(),
                voters.join(QStringLiteral(", ")),
                view);
            return true;
        }
    }
    return false;
}

} // namespace MeetingUI
