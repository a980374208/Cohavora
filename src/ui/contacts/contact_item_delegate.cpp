// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/contacts/contact_item_delegate.h"

#include "src/ui/app_theme.h"
#include "src/ui/contacts/contact_list_model.h"
#include "src/ui/contacts/initials_avatar_painter.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

ContactItemDelegate::ContactItemDelegate(QObject *parent)
    : QStyledItemDelegate(parent) {}

QSize ContactItemDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const {
    return QSize(option.rect.width(), 58);
}

void ContactItemDelegate::paint(
        QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    const QRect card = option.rect.adjusted(6, 3, -6, -3);
    const bool checkable = index.flags().testFlag(Qt::ItemIsUserCheckable);
    const bool checked = checkable && index.data(ContactCheckedRole).toBool();
    const bool selected = option.state.testFlag(QStyle::State_Selected);
    const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
    const bool focused = option.state.testFlag(QStyle::State_HasFocus);
    const bool enabled = option.state.testFlag(QStyle::State_Enabled);

    const auto gp = Style::resolveGlassPalette();
    if (selected || checked) {
        Style::Primitives::drawPillSelection(
            *painter, card, 8.0,
            Theme::color(Theme::ColorRole::AccentSoft),
            Theme::color(Theme::ColorRole::Accent));
    } else if (hovered) {
        Style::Primitives::drawGlassSurface(
            *painter, card, 8.0, Theme::color(Theme::ColorRole::Hover), gp.borderSubtle);
    } else {
        Style::Primitives::drawGlassSurface(
            *painter, card, 8.0, gp.card, gp.borderSubtle, gp.highlightInner);
    }
    if (focused) {
        Style::Primitives::drawFocusRing(*painter, card, 8.0, Theme::color(Theme::ColorRole::Accent));
    }
    const QColor dotBorder = (selected || checked)
        ? Theme::color(Theme::ColorRole::AccentSoft)
        : (hovered ? Theme::color(Theme::ColorRole::Hover) : Theme::color(Theme::ColorRole::Surface));

    int leftCursor = card.left() + 10;
    if (checkable) {
        const QRectF boxRect(leftCursor, card.top() + (card.height() - 18) / 2.0, 18, 18);
        Style::Primitives::drawCheckIndicator(
            *painter, boxRect, checked, false, hovered && !selected, !enabled, checked ? 1.0 : 0.0);
        leftCursor += 28;
    }

    const QString userId = index.data(ContactUserIdRole).toString();
    const QString name = index.data(ContactDisplayNameRole).toString();
    const QString subtitle = index.data(ContactSubtitleRole).toString();
    const QString badge = index.data(ContactBadgeRole).toString();
    const bool isFav = index.data(ContactIsFavoriteRole).toBool();
    const auto presence = static_cast<OpenMeeting::PresenceStatus>(
        index.data(ContactPresenceRole).toInt());

    const QRectF avatarRect(leftCursor, card.top() + (card.height() - 36) / 2.0, 36, 36);
    InitialsAvatarPainter::paintAvatar(*painter, avatarRect, userId, name, presence, dotBorder);

    const int textLeft = static_cast<int>(avatarRect.right()) + 12;
    const int textRight = card.right() - 10;

    painter->setFont(Style::fontFor(Style::TypographyRole::BodyMedium));
    painter->setPen(Theme::color(Theme::ColorRole::Text));

    QString displayTitle = isFav ? (QStringLiteral("★ ") + name) : name;
    int badgeWidth = 0;
    if (!badge.isEmpty()) {
        const QFontMetrics bfm(Style::fontFor(Style::TypographyRole::Caption));
        badgeWidth = bfm.horizontalAdvance(badge) + 14;
        const QRect badgeRect(textRight - badgeWidth, card.top() + 8, badgeWidth, 18);
        Style::Primitives::drawBadge(
            *painter, badgeRect, badge,
            Theme::color(Theme::ColorRole::SurfaceAlt),
            Theme::color(Theme::ColorRole::TextSecondary));
        badgeWidth += 6;
    }

    const QRect nameRect(textLeft, card.top() + 7, std::max(20, textRight - textLeft - badgeWidth), 20);
    painter->setFont(Style::fontFor(Style::TypographyRole::BodyMedium));
    painter->setPen(Theme::color(Theme::ColorRole::Text));
    painter->drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter,
                      painter->fontMetrics().elidedText(displayTitle, Qt::ElideRight, nameRect.width()));

    painter->setFont(Style::fontFor(Style::TypographyRole::Caption));
    const QString statusText = InitialsAvatarPainter::presenceLabel(presence);
    const QString subLine = subtitle.isEmpty() ? statusText : (statusText + QStringLiteral(" · ") + subtitle);
    painter->setPen(presence == OpenMeeting::PresenceStatus::InMeeting
        ? Theme::color(Theme::ColorRole::Danger)
        : Theme::color(Theme::ColorRole::TextMuted));
    const QRect subRect(textLeft, card.top() + 29, std::max(20, textRight - textLeft), 18);
    painter->drawText(subRect, Qt::AlignLeft | Qt::AlignVCenter,
                      painter->fontMetrics().elidedText(subLine, Qt::ElideRight, subRect.width()));

    painter->restore();
}

bool ContactItemDelegate::editorEvent(
        QEvent *event,
        QAbstractItemModel *model,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) {
    if (!event || !model || !index.isValid() || !index.flags().testFlag(Qt::ItemIsUserCheckable)) {
        return QStyledItemDelegate::editorEvent(event, model, option, index);
    }
    if (event->type() == QEvent::MouseButtonRelease) {
        const auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton && option.rect.contains(me->pos())) {
            const bool next = !index.data(ContactCheckedRole).toBool();
            model->setData(index, next, ContactCheckedRole);
            return true;
        }
    } else if (event->type() == QEvent::MouseButtonDblClick) {
        return true;
    } else if (event->type() == QEvent::KeyPress) {
        const auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Space || ke->key() == Qt::Key_Select) {
            const bool next = !index.data(ContactCheckedRole).toBool();
            model->setData(index, next, ContactCheckedRole);
            return true;
        }
    }
    return false;
}

} // namespace MeetingUI
