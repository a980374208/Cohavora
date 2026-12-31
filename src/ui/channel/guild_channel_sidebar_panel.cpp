// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/channel/guild_channel_sidebar_panel.h"

#include "src/core/guild/dnd_schedule_policy.h"
#include "src/ui/contacts/initials_avatar_painter.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QSettings>
#include <QtGui/QClipboard>
#include <QtGui/QCursor>
#include <QtGui/QFontMetrics>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>

namespace MeetingUI {

// ---------------------------------------------------------------------------
// GuildChannelTreeDelegate
// ---------------------------------------------------------------------------

GuildChannelTreeDelegate::GuildChannelTreeDelegate(QTreeView *treeView, QObject *parent)
    : QStyledItemDelegate(parent)
    , _treeView(treeView) {}

QRect GuildChannelTreeDelegate::categoryAddButtonRect(const QRect &itemRect) {
    return QRect(itemRect.right() - 28, itemRect.center().y() - 10, 20, 20);
}

QRect GuildChannelTreeDelegate::categoryEditButtonRect(const QRect &itemRect) {
    return QRect(itemRect.right() - 50, itemRect.center().y() - 10, 20, 20);
}

QRect GuildChannelTreeDelegate::textChannelEditRect(const QRect &itemRect) {
    const QRect card = itemRect.adjusted(16, 2, -8, -2);
    return QRect(card.right() - 28, card.top() + 3, 22, 22);
}

QRect GuildChannelTreeDelegate::textChannelInviteRect(const QRect &itemRect, bool canManage) {
    const QRect card = itemRect.adjusted(16, 2, -8, -2);
    const int x = canManage ? (card.right() - 54) : (card.right() - 28);
    return QRect(x, card.top() + 3, 22, 22);
}

QRect GuildChannelTreeDelegate::voiceChannelEditRect(const QRect &itemRect) {
    const QRect card = itemRect.adjusted(16, 2, -8, -2);
    return QRect(card.right() - 28, card.center().y() - 11, 22, 22);
}

QRect GuildChannelTreeDelegate::voiceChannelInviteRect(const QRect &itemRect, bool canManage) {
    const QRect card = itemRect.adjusted(16, 2, -8, -2);
    const int x = canManage ? (card.right() - 54) : (card.right() - 28);
    return QRect(x, card.center().y() - 11, 22, 22);
}

bool GuildChannelTreeDelegate::hitsActionButton(
        const QModelIndex &index,
        const QRect &itemRect,
        const QPoint &pos) {
    if (!index.isValid() || !itemRect.contains(pos)) {
        return false;
    }
    const auto kind = static_cast<ChannelTreeNodeKind>(index.data(TreeNodeKindRole).toInt());
    if (kind == ChannelTreeNodeKind::Category) {
        const bool canCreate = index.data(TreeCanCreateInCategoryRole).toBool();
        const bool canManage = index.data(TreeCanManageNodeRole).toBool();
        const QString catId = index.data(TreeChannelIdRole).toString();
        const bool isRealCategory = !catId.isEmpty() && !catId.startsWith(QStringLiteral("__builtin_"));
        if (canCreate && categoryAddButtonRect(itemRect).contains(pos)) {
            return true;
        }
        if (canManage && isRealCategory) {
            const QRect editRect = canCreate
                ? categoryEditButtonRect(itemRect)
                : categoryAddButtonRect(itemRect);
            if (editRect.contains(pos)) {
                return true;
            }
        }
        return false;
    }
    if (kind == ChannelTreeNodeKind::TextChannel) {
        const int unread = index.data(TreeUnreadCountRole).toInt();
        const bool muted = index.data(TreeIsMutedRole).toBool();
        const bool canInvite = index.data(TreeCanInviteRole).toBool();
        const bool canManage = index.data(TreeCanManageNodeRole).toBool();
        if (unread <= 0 || muted) {
            if (canManage && textChannelEditRect(itemRect).contains(pos)) return true;
            if (canInvite && textChannelInviteRect(itemRect, canManage).contains(pos)) return true;
        }
        return false;
    }
    if (kind == ChannelTreeNodeKind::VoiceChannel) {
        const bool canInvite = index.data(TreeCanInviteRole).toBool();
        const bool canManage = index.data(TreeCanManageNodeRole).toBool();
        if (canManage && voiceChannelEditRect(itemRect).contains(pos)) return true;
        if (canInvite && voiceChannelInviteRect(itemRect, canManage).contains(pos)) return true;
        return false;
    }
    return false;
}

QSize GuildChannelTreeDelegate::sizeHint(
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const {
    const auto kind = static_cast<ChannelTreeNodeKind>(index.data(TreeNodeKindRole).toInt());
    switch (kind) {
    case ChannelTreeNodeKind::Category:
        return QSize(option.rect.width(), 30);
    case ChannelTreeNodeKind::TextChannel:
        return QSize(option.rect.width(), 46);
    case ChannelTreeNodeKind::VoiceChannel:
        return QSize(option.rect.width(), 36);
    case ChannelTreeNodeKind::VoiceMember:
        return QSize(option.rect.width(), 30);
    default:
        return QSize(option.rect.width(), 30);
    }
}

void GuildChannelTreeDelegate::paint(
        QPainter *painter,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const {
    if (!painter || !index.isValid()) {
        return;
    }
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
    const auto kind = static_cast<ChannelTreeNodeKind>(index.data(TreeNodeKindRole).toInt());
    const bool hovered = (option.state & QStyle::State_MouseOver) != 0;
    const bool hasFocus = (option.state & QStyle::State_HasFocus) != 0;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    if (kind == ChannelTreeNodeKind::Category) {
        const QRect r = option.rect;
        const bool expanded = !_treeView || _treeView->isExpanded(index);
        const bool canCreate = index.data(TreeCanCreateInCategoryRole).toBool();
        const bool canManage = index.data(TreeCanManageNodeRole).toBool();
        const QString catId = index.data(TreeChannelIdRole).toString();
        const bool isRealCategory = !catId.isEmpty() && !catId.startsWith(QStringLiteral("__builtin_"));
        const QPixmap &chev = _icons.pixmap(
            expanded ? ChannelUi::Glyph::ChevronDown : ChannelUi::Glyph::ChevronRight,
            12,
            pal.textMuted,
            dpr);
        painter->drawPixmap(r.left() + 10, r.center().y() - 6, chev);

        int rightLimit = r.right() - 10;
        if (canCreate) {
            const QRect addRect = categoryAddButtonRect(r);
            if (hovered) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(pal.hoverBg);
                painter->drawRoundedRect(QRectF(addRect), 5.0, 5.0);
            }
            const QPixmap &plus = _icons.pixmap(
                ChannelUi::Glyph::Plus, 12, hovered ? pal.textPrimary : pal.textMuted, dpr);
            painter->drawPixmap(addRect.center().x() - 6, addRect.center().y() - 6, plus);
            rightLimit = addRect.left() - 4;
        }
        if (hovered && canManage && isRealCategory) {
            const QRect editRect = canCreate ? categoryEditButtonRect(r) : categoryAddButtonRect(r);
            painter->setPen(Qt::NoPen);
            painter->setBrush(pal.hoverBg);
            painter->drawRoundedRect(QRectF(editRect), 5.0, 5.0);
            const QPixmap &gear = _icons.pixmap(
                ChannelUi::Glyph::SettingsGear, 12, pal.textPrimary, dpr);
            painter->drawPixmap(editRect.center().x() - 6, editRect.center().y() - 6, gear);
            rightLimit = editRect.left() - 4;
        }

        painter->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
        painter->setPen(hovered ? pal.textSecondary : pal.textMuted);
        const int textLeft = r.left() + 26;
        const QRect textRect(textLeft, r.top(), std::max(0, rightLimit - textLeft), r.height());
        const QFontMetrics fm(painter->font());
        painter->drawText(
            textRect,
            Qt::AlignVCenter | Qt::AlignLeft,
            fm.elidedText(index.data(TreeTitleRole).toString(), Qt::ElideRight, textRect.width()));
        if (hasFocus) {
            Style::Primitives::drawFocusRing(*painter, QRectF(r.adjusted(4, 1, -4, -1)), 6.0, pal.lime);
        }
        painter->restore();
        return;
    }

    if (kind == ChannelTreeNodeKind::TextChannel) {
        const QRect card = option.rect.adjusted(16, 2, -8, -2);
        const bool selected = index.data(TreeIsSelectedTextRole).toBool();
        const bool muted = index.data(TreeIsMutedRole).toBool();
        const bool followed = index.data(TreeIsFollowedRole).toBool();
        const bool locked = index.data(TreeIsLockedRole).toBool();
        const bool canInvite = index.data(TreeCanInviteRole).toBool();
        const bool canManage = index.data(TreeCanManageNodeRole).toBool();
        const int unread = index.data(TreeUnreadCountRole).toInt();

        if (selected || hovered) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(selected ? pal.selectedBg : pal.hoverBg);
            painter->drawRoundedRect(QRectF(card), 8.0, 8.0);
        }

        const QColor titleCol = muted
            ? pal.textMuted
            : ((selected || unread > 0 || hovered) ? pal.textPrimary : pal.textSecondary);
        const QPixmap &hashPix = _icons.pixmap(
            ChannelUi::Glyph::Hash, 15, selected ? pal.lime : titleCol, dpr);
        painter->drawPixmap(card.left() + 9, card.top() + 5, hashPix);

        int rightEdge = card.right() - 8;
        const int line1CenterY = card.top() + 13;

        if (unread > 0 && !muted) {
            const QString badge = unread > 99 ? QStringLiteral("99+") : QString::number(unread);
            const int bw = ChannelUi::paintPillBadge(
                *painter, rightEdge, line1CenterY, badge, pal.danger, Qt::white, 15, 10);
            rightEdge -= (bw + 4);
        } else if (hovered && (canManage || canInvite)) {
            if (canManage) {
                const QRect editRect = textChannelEditRect(option.rect);
                const QPixmap &gearPix = _icons.pixmap(ChannelUi::Glyph::SettingsGear, 14, pal.textSecondary, dpr);
                painter->drawPixmap(editRect.center().x() - 7, editRect.center().y() - 7, gearPix);
                rightEdge = editRect.left() - 4;
            }
            if (canInvite) {
                const QRect invRect = textChannelInviteRect(option.rect, canManage);
                const QPixmap &invPix = _icons.pixmap(ChannelUi::Glyph::UserPlus, 14, pal.textSecondary, dpr);
                painter->drawPixmap(invRect.center().x() - 7, invRect.center().y() - 7, invPix);
                rightEdge = invRect.left() - 4;
            }
        }

        if (locked) {
            rightEdge -= 13;
            const QPixmap &lockPix = _icons.pixmap(ChannelUi::Glyph::Lock, 11, pal.warning, dpr);
            painter->drawPixmap(rightEdge, line1CenterY - 5, lockPix);
            rightEdge -= 3;
        }
        if (muted) {
            rightEdge -= 13;
            const QPixmap &bellPix = _icons.pixmap(ChannelUi::Glyph::BellOff, 11, pal.textMuted, dpr);
            painter->drawPixmap(rightEdge, line1CenterY - 5, bellPix);
            rightEdge -= 3;
        }
        if (followed) {
            rightEdge -= 13;
            const QPixmap &starPix = _icons.pixmap(ChannelUi::Glyph::StarFilled, 11, pal.warning, dpr);
            painter->drawPixmap(rightEdge, line1CenterY - 5, starPix);
            rightEdge -= 3;
        }

        // Line 1: # Channel name (aligned vertically with VoiceChannel title)
        painter->setFont(ChannelUi::pixelFont(13, (selected || unread > 0) ? QFont::DemiBold : QFont::Medium));
        painter->setPen(titleCol);
        const int textLeft = card.left() + 29;
        const int titleW = std::max(0, rightEdge - textLeft);
        const QFontMetrics titleFm(painter->font());
        painter->drawText(
            QRect(textLeft, card.top() + 4, titleW, 18),
            Qt::AlignVCenter | Qt::AlignLeft,
            titleFm.elidedText(index.data(TreeTitleRole).toString(), Qt::ElideRight, titleW));

        // Line 2: Latest message single-line preview
        QString preview = index.data(TreePreviewRole).toString().trimmed();
        if (preview.isEmpty()) {
            preview = QCoreApplication::translate("MeetingUI", "No new messages");
        }
        painter->setFont(ChannelUi::pixelFont(11, QFont::Normal));
        painter->setPen((unread > 0 && !muted) ? pal.textSecondary : pal.textMuted);
        const QFontMetrics prevFm(painter->font());
        const int prevW = std::max(0, card.right() - 8 - textLeft);
        painter->drawText(
            QRect(textLeft, card.top() + 23, prevW, 16),
            Qt::AlignVCenter | Qt::AlignLeft,
            prevFm.elidedText(preview, Qt::ElideRight, prevW));

        if (hasFocus) {
            Style::Primitives::drawFocusRing(*painter, QRectF(card), 8.0, pal.lime);
        }
        painter->restore();
        return;
    }

    if (kind == ChannelTreeNodeKind::VoiceChannel) {
        // Reserve 16px outer left gutter for collapse chevron so the hover card stays right of the
        // chevron and speaker/title never shift horizontally between normal and hovered states.
        const QRect card = option.rect.adjusted(16, 2, -8, -2);
        const bool activeVoice = index.data(TreeIsActiveVoiceRole).toBool();
        const bool locatedFlash = index.data(TreeIsLocatedFlashRole).toBool();
        const bool muted = index.data(TreeIsMutedRole).toBool();
        const bool followed = index.data(TreeIsFollowedRole).toBool();
        const bool locked = index.data(TreeIsLockedRole).toBool();
        const bool canInvite = index.data(TreeCanInviteRole).toBool();
        const bool canManage = index.data(TreeCanManageNodeRole).toBool();
        const bool hasLive = index.data(TreeHasLiveShareRole).toBool();
        const int unread = index.data(TreeUnreadCountRole).toInt();
        const int memberCount = index.data(TreeVoiceMemberCountRole).toInt();
        const int userLimit = index.data(TreeVoiceUserLimitRole).toInt();

        if (locatedFlash) {
            painter->setPen(QPen(pal.lime, 1.5));
            painter->setBrush(pal.limeSoft);
            painter->drawRoundedRect(QRectF(card), 8.0, 8.0);
        } else if (activeVoice) {
            painter->setPen(QPen(pal.lime, 1.0));
            painter->setBrush(pal.limeSoft);
            painter->drawRoundedRect(QRectF(card), 8.0, 8.0);
        } else if (hovered) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(pal.hoverBg);
            painter->drawRoundedRect(QRectF(card), 8.0, 8.0);
        }

        // Outer left chevron: visible when hovered or when voice channel has occupants.
        if (hovered || memberCount > 0) {
            const bool expanded = (memberCount > 0)
                ? (!_treeView || _treeView->isExpanded(index))
                : !index.data(TreeIsCollapsedPrefRole).toBool();
            const QPixmap &chev = _icons.pixmap(
                expanded ? ChannelUi::Glyph::ChevronDown : ChannelUi::Glyph::ChevronRight,
                11,
                hovered ? pal.textSecondary : pal.textMuted,
                dpr);
            painter->drawPixmap(option.rect.left() + 3, card.center().y() - 5, chev);
        }

        const QColor spkCol = activeVoice
            ? pal.success
            : (muted ? pal.textMuted : (hovered ? pal.textPrimary : pal.textSecondary));
        const QPixmap &spkPix = _icons.pixmap(ChannelUi::Glyph::Speaker, 15, spkCol, dpr);
        painter->drawPixmap(card.left() + 9, card.center().y() - 7, spkPix);

        int rightEdge = card.right() - 8;

        if (hovered && (canManage || canInvite)) {
            // Hovered state replaces occupancy count with [UserPlus] [SettingsGear].
            if (canManage) {
                const QRect editRect = voiceChannelEditRect(option.rect);
                const QPixmap &gearPix = _icons.pixmap(ChannelUi::Glyph::SettingsGear, 14, pal.textSecondary, dpr);
                painter->drawPixmap(editRect.center().x() - 7, editRect.center().y() - 7, gearPix);
                rightEdge = editRect.left() - 4;
            }
            if (canInvite) {
                const QRect invRect = voiceChannelInviteRect(option.rect, canManage);
                const QPixmap &invPix = _icons.pixmap(ChannelUi::Glyph::UserPlus, 14, pal.textSecondary, dpr);
                painter->drawPixmap(invRect.center().x() - 7, invRect.center().y() - 7, invPix);
                rightEdge = invRect.left() - 4;
            }
        } else {
            // Normal state displays zero-padded occupancy counter e.g. "00/25".
            const QString countStr = QStringLiteral("%1/%2")
                .arg(memberCount, 2, 10, QLatin1Char('0'))
                .arg(std::max(0, userLimit), 2, 10, QLatin1Char('0'));
            painter->setFont(ChannelUi::pixelFont(12, QFont::Normal));
            painter->setPen(activeVoice ? pal.lime : pal.textMuted);
            const QFontMetrics cfm(painter->font());
            const int cw = cfm.horizontalAdvance(countStr);
            painter->drawText(
                QRect(rightEdge - cw, card.top(), cw, card.height()),
                Qt::AlignVCenter | Qt::AlignRight,
                countStr);
            rightEdge -= (cw + 6);
        }

        if (locked) {
            rightEdge -= 12;
            const QPixmap &lockPix = _icons.pixmap(ChannelUi::Glyph::Lock, 11, pal.warning, dpr);
            painter->drawPixmap(rightEdge, card.center().y() - 5, lockPix);
            rightEdge -= 4;
        }
        if (unread > 0 && !muted) {
            const QString badge = unread > 99 ? QStringLiteral("99+") : QString::number(unread);
            const int bw = ChannelUi::paintPillBadge(
                *painter, rightEdge, card.center().y(), badge, pal.danger, Qt::white, 15, 10);
            rightEdge -= (bw + 5);
        }
        if (hasLive) {
            const int lw = ChannelUi::paintPillBadge(
                *painter, rightEdge, card.center().y(),
                QStringLiteral("LIVE"), pal.danger, Qt::white, 15, 10);
            rightEdge -= (lw + 5);
        }
        if (muted) {
            rightEdge -= 12;
            const QPixmap &bellPix = _icons.pixmap(ChannelUi::Glyph::BellOff, 11, pal.textMuted, dpr);
            painter->drawPixmap(rightEdge, card.center().y() - 5, bellPix);
            rightEdge -= 3;
        }
        if (followed) {
            rightEdge -= 12;
            const QPixmap &starPix = _icons.pixmap(ChannelUi::Glyph::StarFilled, 11, pal.warning, dpr);
            painter->drawPixmap(rightEdge, card.center().y() - 5, starPix);
            rightEdge -= 3;
        }

        painter->setFont(ChannelUi::pixelFont(13, (activeVoice || (unread > 0 && !muted)) ? QFont::DemiBold : QFont::Medium));
        painter->setPen((activeVoice || hovered || (unread > 0 && !muted)) ? pal.textPrimary : (muted ? pal.textMuted : pal.textSecondary));
        const int textLeft = card.left() + 29;
        const int titleW = std::max(0, rightEdge - textLeft);
        const QFontMetrics tfm(painter->font());
        painter->drawText(
            QRect(textLeft, card.top(), titleW, card.height()),
            Qt::AlignVCenter | Qt::AlignLeft,
            tfm.elidedText(index.data(TreeTitleRole).toString(), Qt::ElideRight, titleW));

        if (hasFocus) {
            Style::Primitives::drawFocusRing(*painter, QRectF(card), 8.0, pal.lime);
        }
        painter->restore();
        return;
    }

    // VoiceMember child row
    const QRect row = option.rect.adjusted(30, 1, -8, -1);
    const bool speaking = index.data(TreeMemberSpeakingRole).toBool();
    const bool selfMuted = index.data(TreeMemberSelfMutedRole).toBool();
    const bool selfDeafened = index.data(TreeMemberSelfDeafenedRole).toBool();
    const bool serverMuted = index.data(TreeMemberServerMutedRole).toBool();
    const bool locallyMuted = index.data(TreeMemberLocallyMutedRole).toBool();
    const bool streaming = index.data(TreeMemberScreenSharingRole).toBool();

    if (hovered) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(pal.hoverBg);
        painter->drawRoundedRect(QRectF(row), 6.0, 6.0);
    }

    const QString userId = index.data(TreeMemberUserIdRole).toString();
    const QString dispName = index.data(TreeMemberDisplayNameRole).toString();
    const QRectF avatarRect(row.left() + 6.0, row.center().y() - 10.0, 20.0, 20.0);

    if (speaking) {
        painter->setPen(QPen(pal.success, 1.8));
        painter->setBrush(Qt::NoBrush);
        painter->drawEllipse(avatarRect.adjusted(-1.5, -1.5, 1.5, 1.5));
    }
    InitialsAvatarPainter::paintAvatar(
        *painter,
        avatarRect,
        userId.isEmpty() ? dispName : userId,
        dispName);

    int rightEdge = row.right() - 6;

    // Side-by-side dual audio status icons: when BOTH muted and deafened are active,
    // paintDualAudioStatusIcons draws BOTH [MicMuted] and [Deafened] side by side!
    const bool effectiveMuted = selfMuted || serverMuted || selfDeafened;
    const int audioIconsW = ChannelUi::paintDualAudioStatusIcons(
        *painter,
        _icons,
        rightEdge,
        row.center().y(),
        12,
        effectiveMuted,
        selfDeafened,
        pal.danger,
        dpr);
    if (audioIconsW > 0) {
        rightEdge -= (audioIconsW + 5);
    }

    if (streaming) {
        const int sw = ChannelUi::paintPillBadge(
            *painter,
            rightEdge,
            row.center().y(),
            QCoreApplication::translate("MeetingUI", "LIVE"),
            pal.danger,
            Qt::white,
            15,
            10);
        rightEdge -= (sw + 5);
    }

    if (locallyMuted) {
        const int lmw = ChannelUi::paintPillBadge(
            *painter,
            rightEdge,
            row.center().y(),
            QCoreApplication::translate("MeetingUI", "Muted Locally"),
            pal.cardAltBg,
            pal.textMuted,
            15,
            10);
        rightEdge -= (lmw + 4);
    }

    painter->setFont(ChannelUi::pixelFont(12, speaking ? QFont::DemiBold : QFont::Normal));
    painter->setPen(speaking ? pal.textPrimary : pal.textSecondary);
    const int textLeft = qRound(avatarRect.right() + 7.0);
    const int nameW = std::max(0, rightEdge - textLeft);
    const QFontMetrics nfm(painter->font());
    painter->drawText(
        QRect(textLeft, row.top(), nameW, row.height()),
        Qt::AlignVCenter | Qt::AlignLeft,
        nfm.elidedText(dispName, Qt::ElideRight, nameW));

    if (hasFocus) {
        Style::Primitives::drawFocusRing(*painter, QRectF(row), 6.0, pal.lime);
    }
    painter->restore();
}

bool GuildChannelTreeDelegate::editorEvent(
        QEvent *event,
        QAbstractItemModel *,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) {
    if (!event || !index.isValid()) {
        return false;
    }
    const QEvent::Type t = event->type();
    if (t != QEvent::MouseButtonPress &&
        t != QEvent::MouseButtonDblClick &&
        t != QEvent::MouseButtonRelease) {
        return false;
    }
    auto *me = static_cast<QMouseEvent *>(event);
    if (me->button() != Qt::LeftButton) {
        return false;
    }
    if (!hitsActionButton(index, option.rect, me->pos())) {
        return false;
    }
    if (t != QEvent::MouseButtonRelease) {
        return true;
    }

    const auto kind = static_cast<ChannelTreeNodeKind>(index.data(TreeNodeKindRole).toInt());
    if (kind == ChannelTreeNodeKind::Category) {
        const bool canCreate = index.data(TreeCanCreateInCategoryRole).toBool();
        const bool canManage = index.data(TreeCanManageNodeRole).toBool();
        const QString catId = index.data(TreeChannelIdRole).toString();
        const bool isRealCategory = !catId.isEmpty() && !catId.startsWith(QStringLiteral("__builtin_"));
        if (canCreate && categoryAddButtonRect(option.rect).contains(me->pos())) {
            const QString parentCat = isRealCategory ? catId : QString();
            emit createChannelClicked(
                index.data(TreeGuildIdRole).toString(),
                index.data(TreeChannelKindStringRole).toString(),
                parentCat);
            return true;
        }
        if (canManage && isRealCategory) {
            const QRect editRect = canCreate
                ? categoryEditButtonRect(option.rect)
                : categoryAddButtonRect(option.rect);
            if (editRect.contains(me->pos())) {
                emit editChannelClicked(index.data(TreeGuildIdRole).toString(), catId);
                return true;
            }
        }
    } else if (kind == ChannelTreeNodeKind::TextChannel) {
        const int unread = index.data(TreeUnreadCountRole).toInt();
        const bool muted = index.data(TreeIsMutedRole).toBool();
        const bool canInvite = index.data(TreeCanInviteRole).toBool();
        const bool canManage = index.data(TreeCanManageNodeRole).toBool();
        if (unread <= 0 || muted) {
            if (canManage && textChannelEditRect(option.rect).contains(me->pos())) {
                emit editChannelClicked(
                    index.data(TreeGuildIdRole).toString(),
                    index.data(TreeChannelIdRole).toString());
                return true;
            }
            if (canInvite && textChannelInviteRect(option.rect, canManage).contains(me->pos())) {
                emit quickInviteClicked(
                    index.data(TreeGuildIdRole).toString(),
                    index.data(TreeChannelIdRole).toString(),
                    index.data(TreeTitleRole).toString());
                return true;
            }
        }
    } else if (kind == ChannelTreeNodeKind::VoiceChannel) {
        const bool canInvite = index.data(TreeCanInviteRole).toBool();
        const bool canManage = index.data(TreeCanManageNodeRole).toBool();
        if (canManage && voiceChannelEditRect(option.rect).contains(me->pos())) {
            emit editChannelClicked(
                index.data(TreeGuildIdRole).toString(),
                index.data(TreeChannelIdRole).toString());
            return true;
        }
        if (canInvite && voiceChannelInviteRect(option.rect, canManage).contains(me->pos())) {
            emit quickInviteClicked(
                index.data(TreeGuildIdRole).toString(),
                index.data(TreeChannelIdRole).toString(),
                index.data(TreeTitleRole).toString());
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// GuildChannelSidebarPanel
// ---------------------------------------------------------------------------

GuildChannelSidebarPanel::GuildChannelSidebarPanel(QWidget *parent)
    : QWidget(parent) {
    setObjectName(QStringLiteral("channelGuildSidebarPanel"));

    _voiceSingleClickTimer.setSingleShot(true);
    _voiceSingleClickTimer.setInterval(kVoiceSingleClickDebounceMs);
    connect(&_voiceSingleClickTimer, &QTimer::timeout,
            this, &GuildChannelSidebarPanel::onVoiceSingleClickTimeout);

    _idCopiedRestoreTimer.setSingleShot(true);
    _idCopiedRestoreTimer.setInterval(1500);
    connect(&_idCopiedRestoreTimer, &QTimer::timeout, this, [this] {
        if (_guildIdChipBtn && !_currentGuildCode.isEmpty()) {
            _guildIdChipBtn->setText(QStringLiteral("ID: %1").arg(_currentGuildCode));
        }
    });

    _locateFlashTimer.setSingleShot(true);
    _locateFlashTimer.setInterval(1500);
    connect(&_locateFlashTimer, &QTimer::timeout, this, [this] {
        if (_treeModel) {
            _treeModel->setLocatedFlashChannelId(QString());
        }
    });

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 2);
    root->setSpacing(0);

    // Server Header (64px two-row Oopz style)
    auto *header = new QWidget(this);
    header->setFixedHeight(64);
    auto *headerCol = new QVBoxLayout(header);
    headerCol->setContentsMargins(14, 8, 10, 6);
    headerCol->setSpacing(4);

    auto *topRow = new QHBoxLayout();
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(6);

    _guildNameLabel = new QLabel(header);
    _guildNameLabel->setFont(ChannelUi::pixelFont(14, QFont::Bold));
    _guildNameLabel->setCursor(Qt::PointingHandCursor);
    _guildNameLabel->installEventFilter(this);
    topRow->addWidget(_guildNameLabel, 0, Qt::AlignVCenter);

    _guildDndIconLabel = new QLabel(header);
    _guildDndIconLabel->setFixedSize(14, 14);
    _guildDndIconLabel->hide();
    topRow->addWidget(_guildDndIconLabel, 0, Qt::AlignVCenter);

    topRow->addStretch(1);

    _guildMenuBtn = new QPushButton(header);
    _guildMenuBtn->setObjectName(QStringLiteral("channelGuildMenuButton"));
    _guildMenuBtn->setFixedSize(26, 26);
    _guildMenuBtn->setCursor(Qt::PointingHandCursor);
    _guildMenuBtn->setFlat(true);
    connect(_guildMenuBtn, &QPushButton::clicked, this, [this] {
        if (_currentGuildId.isEmpty()) return;
        const QPoint anchor = _guildMenuBtn->mapToGlobal(QPoint(0, _guildMenuBtn->height() + 4));
        emit serverMenuRequested(_currentGuildId, anchor);
    });
    topRow->addWidget(_guildMenuBtn, 0, Qt::AlignVCenter);
    headerCol->addLayout(topRow);

    auto *metaRow = new QHBoxLayout();
    metaRow->setContentsMargins(0, 0, 0, 0);
    metaRow->setSpacing(6);

    _guildIdChipBtn = new QPushButton(header);
    _guildIdChipBtn->setObjectName(QStringLiteral("channelGuildIdChipButton"));
    _guildIdChipBtn->setFixedHeight(20);
    _guildIdChipBtn->setCursor(Qt::PointingHandCursor);
    connect(_guildIdChipBtn, &QPushButton::clicked, this, [this] {
        if (_currentGuildCode.isEmpty()) return;
        if (auto *cb = QGuiApplication::clipboard()) {
            cb->setText(_currentGuildId);
        }
        _guildIdChipBtn->setText(QCoreApplication::translate("MeetingUI", "ID Copied"));
        _idCopiedRestoreTimer.start();
    });
    metaRow->addWidget(_guildIdChipBtn, 0, Qt::AlignVCenter);

    _regionChipLabel = new QLabel(header);
    _regionChipLabel->setFixedHeight(20);
    _regionChipLabel->setContentsMargins(7, 0, 7, 0);
    _regionChipLabel->setFont(ChannelUi::pixelFont(11, QFont::Medium));
    metaRow->addWidget(_regionChipLabel, 0, Qt::AlignVCenter);

    metaRow->addStretch(1);

    _quickSearchBtn = new QPushButton(header);
    _quickSearchBtn->setObjectName(QStringLiteral("channelGuildQuickSwitcherBtn"));
    _quickSearchBtn->setFixedSize(22, 22);
    _quickSearchBtn->setCursor(Qt::PointingHandCursor);
    _quickSearchBtn->setFlat(true);
    connect(_quickSearchBtn, &QPushButton::clicked, this, &GuildChannelSidebarPanel::quickSwitcherRequested);
    metaRow->addWidget(_quickSearchBtn, 0, Qt::AlignVCenter);

    headerCol->addLayout(metaRow);
    root->addWidget(header);

    // Core Channel Tree View (100% MVD)
    _treeView = new QTreeView(this);
    _treeView->setObjectName(QStringLiteral("channelGuildChannelTreeView"));
    _treeView->setHeaderHidden(true);
    _treeView->setRootIsDecorated(false);
    _treeView->setIndentation(0);
    _treeView->setExpandsOnDoubleClick(false); // Iron rule: double-click joins voice, never toggles tree!
    _treeView->setFrameShape(QFrame::NoFrame);
    _treeView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _treeView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _treeView->setSelectionMode(QAbstractItemView::NoSelection);
    _treeView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _treeView->setMouseTracking(true);
    _treeView->setUniformRowHeights(false);
    _treeView->setContextMenuPolicy(Qt::CustomContextMenu);
    _treeView->viewport()->setAutoFillBackground(false);

    _treeModel = new GuildChannelTreeModel(_treeView);
    _treeDelegate = new GuildChannelTreeDelegate(_treeView, _treeView);
    _treeView->setModel(_treeModel);
    _treeView->setItemDelegate(_treeDelegate);
    _treeView->installEventFilter(this);

    connect(_treeDelegate, &GuildChannelTreeDelegate::createChannelClicked,
            this, &GuildChannelSidebarPanel::createChannelRequested);
    connect(_treeDelegate, &GuildChannelTreeDelegate::quickInviteClicked,
            this, &GuildChannelSidebarPanel::inviteToChannelRequested);
    connect(_treeDelegate, &GuildChannelTreeDelegate::editChannelClicked,
            this, &GuildChannelSidebarPanel::editChannelRequested);

    connect(_treeView, &QTreeView::clicked,
            this, &GuildChannelSidebarPanel::onTreeClicked);
    connect(_treeView, &QTreeView::doubleClicked,
            this, &GuildChannelSidebarPanel::onTreeDoubleClicked);
    connect(_treeView, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const auto [idx, globalPos] = ChannelUi::resolveContextMenuTarget(_treeView, pos);
        if (!idx.isValid()) return;
        const auto kind = static_cast<ChannelTreeNodeKind>(idx.data(TreeNodeKindRole).toInt());
        const QString guildId = idx.data(TreeGuildIdRole).toString();

        if (kind == ChannelTreeNodeKind::Category) {
            const QString catId = idx.data(TreeChannelIdRole).toString();
            const bool isBuiltin = catId.isEmpty() || catId.startsWith(QStringLiteral("__builtin_"));
            emit categoryContextMenuRequested(
                guildId,
                catId,
                isBuiltin,
                _treeView->isExpanded(idx),
                globalPos);
        } else if (kind == ChannelTreeNodeKind::TextChannel || kind == ChannelTreeNodeKind::VoiceChannel) {
            emit channelContextMenuRequested(
                guildId,
                idx.data(TreeChannelIdRole).toString(),
                kind == ChannelTreeNodeKind::VoiceChannel,
                globalPos);
        } else if (kind == ChannelTreeNodeKind::VoiceMember) {
            emit memberContextMenuRequested(
                guildId,
                idx.data(TreeMemberUserIdRole).toString(),
                idx.data(TreeMemberDisplayNameRole).toString(),
                idx.data(TreeChannelIdRole).toString(),
                globalPos);
        }
    });

    root->addWidget(_treeView, 1);

    retranslateUi();
    refreshTheme();
}

void GuildChannelSidebarPanel::syncGuildSnapshot(
        const OpenMeeting::GuildSnapshot *guild,
        const QString &selectedTextChannelId,
        bool textLayoutActive,
        const QString &activeVoiceChannelId,
        const QString &selfUserId,
        const QSet<QString> &speakingUserIds,
        const QSet<QString> &locallyMutedUserIds,
        qint64 nowMs) {
    if (!isVisible()) {
        return;
    }
    const QString nextGuildId = guild ? guild->guildId : QString();
    const bool guildSwitched = (_currentGuildId != nextGuildId);
    _currentGuildId = nextGuildId;

    if (guild) {
        const QFontMetrics fm(_guildNameLabel->font());
        _guildNameLabel->setText(fm.elidedText(guild->name, Qt::ElideRight, 175));

        const bool muted = cohavora::guild::IsDndMutedAt(guild->muteUntilMs, nowMs);
        _guildDndIconLabel->setVisible(muted);

        _currentGuildCode = guild->guildId.left(8);
        if (!_idCopiedRestoreTimer.isActive()) {
            _guildIdChipBtn->setText(QStringLiteral("ID: %1").arg(_currentGuildCode));
        }
        const QString region = guild->regionTag.trimmed().isEmpty()
            ? QCoreApplication::translate("MeetingUI", "Self-Hosted Node")
            : guild->regionTag.trimmed();
        _regionChipLabel->setText(region);
    } else {
        _guildNameLabel->setText(QCoreApplication::translate("MeetingUI", "No Server Selected"));
        if (_guildDndIconLabel->isVisible()) {
            _guildDndIconLabel->hide();
        }
        _currentGuildCode.clear();
        _guildIdChipBtn->setText(QStringLiteral("ID: --"));
        _regionChipLabel->setText(QCoreApplication::translate("MeetingUI", "Self-Hosted Node"));
    }

    // Track whether any newly populated voice channel gained children while expanded
    QSet<QString> previouslyChildlessVoiceIds;
    if (!guildSwitched && _treeModel) {
        for (const QModelIndex &catIdx : _treeModel->categoryIndices()) {
            const int rows = _treeModel->rowCount(catIdx);
            for (int r = 0; r < rows; ++r) {
                const QModelIndex chIdx = _treeModel->index(r, 0, catIdx);
                if (static_cast<ChannelTreeNodeKind>(chIdx.data(TreeNodeKindRole).toInt()) ==
                        ChannelTreeNodeKind::VoiceChannel &&
                    _treeModel->rowCount(chIdx) == 0 &&
                    !chIdx.data(TreeIsCollapsedPrefRole).toBool()) {
                    previouslyChildlessVoiceIds.insert(chIdx.data(TreeChannelIdRole).toString());
                }
            }
        }
    }

    if (_treeModel) {
        _treeModel->setHideMutedChannels(isHideMutedChannelsEnabled(nextGuildId));
    }
    _treeModel->syncGuildSnapshot(
        guild,
        selectedTextChannelId,
        textLayoutActive,
        activeVoiceChannelId,
        selfUserId,
        speakingUserIds,
        locallyMutedUserIds,
        nowMs);

    if (guildSwitched && !nextGuildId.isEmpty()) {
        _voiceSingleClickTimer.stop();
        _pendingClickVoiceChannelId.clear();
        applyInitialExpansionForGuild(nextGuildId);
    } else if (!previouslyChildlessVoiceIds.isEmpty()) {
        for (const QString &vcId : previouslyChildlessVoiceIds) {
            const QModelIndex idx = _treeModel->findChannelIndex(vcId);
            if (idx.isValid() && _treeModel->rowCount(idx) > 0 && !idx.data(TreeIsCollapsedPrefRole).toBool()) {
                _treeView->setExpanded(idx, true);
            }
        }
    }
    _treeView->viewport()->update();
}

void GuildChannelSidebarPanel::applyInitialExpansionForGuild(const QString &guildId) {
    _lastExpandedInitGuildId = guildId;
    if (!_treeModel || !_treeView) {
        return;
    }
    for (const QModelIndex &catIdx : _treeModel->categoryIndices()) {
        const bool catCollapsed = catIdx.data(TreeIsCollapsedPrefRole).toBool();
        _treeView->setExpanded(catIdx, !catCollapsed);
        const int rows = _treeModel->rowCount(catIdx);
        for (int r = 0; r < rows; ++r) {
            const QModelIndex chIdx = _treeModel->index(r, 0, catIdx);
            if (static_cast<ChannelTreeNodeKind>(chIdx.data(TreeNodeKindRole).toInt()) ==
                ChannelTreeNodeKind::VoiceChannel) {
                const bool vcCollapsed = chIdx.data(TreeIsCollapsedPrefRole).toBool();
                _treeView->setExpanded(chIdx, !vcCollapsed);
            }
        }
    }
}

bool GuildChannelSidebarPanel::eventFilter(QObject *watched, QEvent *event) {
    if (watched == _guildNameLabel && event && event->type() == QEvent::MouseButtonRelease) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton && !_currentGuildId.isEmpty()) {
            const QPoint anchor = _guildNameLabel->mapToGlobal(QPoint(0, _guildNameLabel->height() + 8));
            emit serverMenuRequested(_currentGuildId, anchor);
            return true;
        }
    }
    if (watched == _treeView && _treeView && event && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (!ke->isAutoRepeat() &&
            (ke->key() == Qt::Key_Menu ||
             (ke->key() == Qt::Key_F10 && (ke->modifiers() & Qt::ShiftModifier)))) {
            const QModelIndex idx = _treeView->currentIndex();
            if (idx.isValid()) {
                const auto kind = static_cast<ChannelTreeNodeKind>(idx.data(TreeNodeKindRole).toInt());
                const QString guildId = idx.data(TreeGuildIdRole).toString();
                const QRect vr = _treeView->visualRect(idx);
                const QPoint globalPos = _treeView->viewport()->mapToGlobal(
                    vr.isValid() ? vr.center() : _treeView->viewport()->rect().center());
                if (kind == ChannelTreeNodeKind::Category) {
                    const QString catId = idx.data(TreeChannelIdRole).toString();
                    const bool isBuiltin = catId.isEmpty() || catId.startsWith(QStringLiteral("__builtin_"));
                    emit categoryContextMenuRequested(
                        guildId,
                        catId,
                        isBuiltin,
                        _treeView->isExpanded(idx),
                        globalPos);
                    return true;
                }
                if (kind == ChannelTreeNodeKind::TextChannel || kind == ChannelTreeNodeKind::VoiceChannel) {
                    emit channelContextMenuRequested(
                        guildId,
                        idx.data(TreeChannelIdRole).toString(),
                        kind == ChannelTreeNodeKind::VoiceChannel,
                        globalPos);
                    return true;
                }
                if (kind == ChannelTreeNodeKind::VoiceMember) {
                    emit memberContextMenuRequested(
                        guildId,
                        idx.data(TreeMemberUserIdRole).toString(),
                        idx.data(TreeMemberDisplayNameRole).toString(),
                        idx.data(TreeChannelIdRole).toString(),
                        globalPos);
                    return true;
                }
            }
        }
        if (!ke->isAutoRepeat() &&
            (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter || ke->key() == Qt::Key_Space)) {
            QModelIndex idx = _treeView->currentIndex();
            if (!idx.isValid() && _treeModel && _treeModel->rowCount() > 0) {
                idx = _treeModel->index(0, 0);
                _treeView->setCurrentIndex(idx);
            }
            if (idx.isValid()) {
                const auto kind = static_cast<ChannelTreeNodeKind>(idx.data(TreeNodeKindRole).toInt());
                const QString guildId = idx.data(TreeGuildIdRole).toString();
                const QString channelId = idx.data(TreeChannelIdRole).toString();
                if (kind == ChannelTreeNodeKind::Category) {
                    _treeView->setExpanded(idx, !_treeView->isExpanded(idx));
                    _treeView->viewport()->update();
                    return true;
                }
                if (kind == ChannelTreeNodeKind::TextChannel) {
                    if (!guildId.isEmpty() && !channelId.isEmpty()) {
                        emit textChannelSelected(guildId, channelId);
                        return true;
                    }
                } else if (kind == ChannelTreeNodeKind::VoiceChannel) {
                    onTreeDoubleClicked(idx);
                    return true;
                } else if (kind == ChannelTreeNodeKind::VoiceMember) {
                    if (idx.data(TreeMemberScreenSharingRole).toBool() && !guildId.isEmpty() && !channelId.isEmpty()) {
                        emit liveMemberWatchRequested(
                            guildId,
                            channelId,
                            idx.data(TreeMemberUserIdRole).toString());
                        return true;
                    }
                    const QRect vr = _treeView->visualRect(idx);
                    const QPoint globalPos = _treeView->viewport()->mapToGlobal(
                        vr.isValid() ? vr.center() : QPoint(12, 12));
                    emit memberContextMenuRequested(
                        guildId,
                        idx.data(TreeMemberUserIdRole).toString(),
                        idx.data(TreeMemberDisplayNameRole).toString(),
                        channelId,
                        globalPos);
                    return true;
                }
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void GuildChannelSidebarPanel::onTreeClicked(const QModelIndex &index) {
    if (!index.isValid()) {
        return;
    }
    if (_treeView && _treeView->viewport()) {
        const QPoint vpPos = _treeView->viewport()->mapFromGlobal(QCursor::pos());
        if (GuildChannelTreeDelegate::hitsActionButton(index, _treeView->visualRect(index), vpPos)) {
            return;
        }
    }
    const auto kind = static_cast<ChannelTreeNodeKind>(index.data(TreeNodeKindRole).toInt());
    const QString guildId = index.data(TreeGuildIdRole).toString();
    const QString channelId = index.data(TreeChannelIdRole).toString();

    if (kind == ChannelTreeNodeKind::Category) {
        _treeView->setExpanded(index, !_treeView->isExpanded(index));
        _treeView->viewport()->update();
        return;
    }

    if (kind == ChannelTreeNodeKind::TextChannel) {
        emit textChannelSelected(guildId, channelId);
        return;
    }

    if (kind == ChannelTreeNodeKind::VoiceChannel) {
        // 220ms single-click debounce: toggles member subtree collapse/expand only if
        // no double-click arrives within 220ms!
        _pendingClickGuildId = guildId;
        _pendingClickVoiceChannelId = channelId;
        _voiceSingleClickTimer.start();
        return;
    }

    if (kind == ChannelTreeNodeKind::VoiceMember &&
        index.data(TreeMemberScreenSharingRole).toBool()) {
        const QString memberId = index.data(TreeMemberUserIdRole).toString();
        if (!guildId.isEmpty() && !channelId.isEmpty() && !memberId.isEmpty()) {
            emit liveMemberWatchRequested(guildId, channelId, memberId);
        }
        return;
    }
}

void GuildChannelSidebarPanel::onTreeDoubleClicked(const QModelIndex &index) {
    if (!index.isValid()) {
        return;
    }
    if (_treeView && _treeView->viewport()) {
        const QPoint vpPos = _treeView->viewport()->mapFromGlobal(QCursor::pos());
        if (GuildChannelTreeDelegate::hitsActionButton(index, _treeView->visualRect(index), vpPos)) {
            return;
        }
    }
    const auto kind = static_cast<ChannelTreeNodeKind>(index.data(TreeNodeKindRole).toInt());
    if (kind == ChannelTreeNodeKind::VoiceChannel) {
        _voiceSingleClickTimer.stop();
        _pendingClickGuildId.clear();
        _pendingClickVoiceChannelId.clear();

        const QString guildId = index.data(TreeGuildIdRole).toString();
        const QString channelId = index.data(TreeChannelIdRole).toString();
        if (!guildId.isEmpty() && !channelId.isEmpty()) {
            const bool wasCollapsedInView = !_treeView->isExpanded(index);
            const bool hadCollapsedPref = index.data(TreeIsCollapsedPrefRole).toBool();
            // Ensure member list is expanded locally and write back collapsed=false if it had been
            // collapsed (including via a slow 220ms~500ms double-click single-click timeout).
            _treeView->setExpanded(index, true);
            if (wasCollapsedInView) {
                _treeView->viewport()->update();
            }
            if (hadCollapsedPref) {
                emit voiceChannelCollapsedToggled(guildId, channelId, false);
                if (_treeModel) {
                    const QModelIndex refreshed = _treeModel->findChannelIndex(channelId);
                    if (refreshed.isValid()) {
                        _treeView->setExpanded(refreshed, true);
                    }
                }
            }
            emit voiceChannelJoinRequested(guildId, channelId);
            if (_treeModel) {
                const QModelIndex afterJoinIdx = _treeModel->findChannelIndex(channelId);
                if (afterJoinIdx.isValid()) {
                    _treeView->setExpanded(afterJoinIdx, true);
                }
            }
        }
    } else if (kind == ChannelTreeNodeKind::VoiceMember &&
               index.data(TreeMemberScreenSharingRole).toBool()) {
        const QString guildId = index.data(TreeGuildIdRole).toString();
        const QString channelId = index.data(TreeChannelIdRole).toString();
        const QString memberId = index.data(TreeMemberUserIdRole).toString();
        if (!guildId.isEmpty() && !channelId.isEmpty() && !memberId.isEmpty()) {
            emit liveMemberWatchRequested(guildId, channelId, memberId);
        }
    }
}

void GuildChannelSidebarPanel::onVoiceSingleClickTimeout() {
    const QString guildId = _pendingClickGuildId;
    const QString channelId = _pendingClickVoiceChannelId;
    _pendingClickGuildId.clear();
    _pendingClickVoiceChannelId.clear();

    if (guildId.isEmpty() || channelId.isEmpty() || guildId != _currentGuildId || !_treeModel) {
        return;
    }
    const QModelIndex idx = _treeModel->findChannelIndex(channelId);
    if (!idx.isValid()) {
        return;
    }
    const bool currentlyCollapsed = (_treeModel->rowCount(idx) > 0)
        ? !_treeView->isExpanded(idx)
        : idx.data(TreeIsCollapsedPrefRole).toBool();
    const bool nextExpanded = currentlyCollapsed;
    _treeView->setExpanded(idx, nextExpanded);
    _treeView->viewport()->update();
    emit voiceChannelCollapsedToggled(guildId, channelId, !nextExpanded);
}

void GuildChannelSidebarPanel::collapseAllCategories() {
    if (!_treeModel || !_treeView) return;
    for (const QModelIndex &catIdx : _treeModel->categoryIndices()) {
        _treeView->setExpanded(catIdx, false);
    }
    _treeView->viewport()->update();
}

void GuildChannelSidebarPanel::expandAllCategories() {
    if (!_treeModel || !_treeView) return;
    for (const QModelIndex &catIdx : _treeModel->categoryIndices()) {
        _treeView->setExpanded(catIdx, true);
    }
    _treeView->viewport()->update();
}

void GuildChannelSidebarPanel::setVoiceChannelCollapsed(const QString &channelId, bool collapsed) {
    if (!_treeModel || !_treeView) return;
    const QModelIndex idx = _treeModel->findChannelIndex(channelId);
    if (!idx.isValid()) return;
    _treeView->setExpanded(idx, !collapsed);
    _treeView->viewport()->update();
}

bool GuildChannelSidebarPanel::isVoiceChannelCollapsed(const QString &channelId) const {
    if (!_treeModel || !_treeView) return false;
    const QModelIndex idx = _treeModel->findChannelIndex(channelId);
    return idx.isValid() ? !_treeView->isExpanded(idx) : false;
}

bool GuildChannelSidebarPanel::isHideMutedChannelsEnabled(const QString &guildId) const {
    if (guildId.isEmpty()) return false;
    const auto it = _hideMutedCache.constFind(guildId);
    if (it != _hideMutedCache.cend()) {
        return it.value();
    }
    QSettings settings;
    const bool val = settings.value(QStringLiteral("channel/hideMuted_%1").arg(guildId), false).toBool();
    const_cast<GuildChannelSidebarPanel *>(this)->_hideMutedCache.insert(guildId, val);
    return val;
}

void GuildChannelSidebarPanel::setHideMutedChannelsEnabled(const QString &guildId, bool hide) {
    if (guildId.isEmpty()) return;
    const bool prev = isHideMutedChannelsEnabled(guildId);
    if (prev != hide) {
        _hideMutedCache.insert(guildId, hide);
        QSettings settings;
        settings.setValue(QStringLiteral("channel/hideMuted_%1").arg(guildId), hide);
    }
    if (guildId == _currentGuildId && _treeModel) {
        _treeModel->setHideMutedChannels(hide);
    }
}

void GuildChannelSidebarPanel::locateVoiceChannel(const QString &channelId) {
    if (!_treeModel || !_treeView || channelId.isEmpty()) return;
    const QModelIndex idx = _treeModel->findChannelIndex(channelId);
    if (!idx.isValid()) return;
    if (idx.parent().isValid()) {
        _treeView->setExpanded(idx.parent(), true);
    }
    _treeView->setExpanded(idx, true);
    _treeView->scrollTo(idx, QAbstractItemView::PositionAtCenter);
    _treeModel->setLocatedFlashChannelId(channelId);
    _locateFlashTimer.start();
}

void GuildChannelSidebarPanel::refreshTheme() {
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = devicePixelRatioF();

    if (_guildNameLabel) {
        _guildNameLabel->setStyleSheet(
            QStringLiteral("color: %1; background: transparent;").arg(pal.textPrimary.name()));
    }
    if (_guildDndIconLabel) {
        _guildDndIconLabel->setPixmap(
            _icons.pixmap(ChannelUi::Glyph::BellOff, 13, pal.textMuted, dpr));
    }
    if (_guildMenuBtn) {
        _guildMenuBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::MenuBars, 15, pal.textSecondary, dpr)));
        _guildMenuBtn->setIconSize(QSize(15, 15));
    }
    if (_guildIdChipBtn) {
        _guildIdChipBtn->setFont(ChannelUi::pixelFont(11, QFont::Medium));
        _guildIdChipBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 5px; padding: 0 7px; }"
            "QPushButton:hover { background: %4; color: %5; }")
            .arg(ChannelUi::qss(pal.cardBg),
                 pal.textMuted.name(),
                 ChannelUi::qss(pal.borderSubtle),
                 ChannelUi::qss(pal.hoverBg),
                 pal.textPrimary.name()));
    }
    if (_regionChipLabel) {
        _regionChipLabel->setStyleSheet(QStringLiteral(
            "background: %1; color: %2; border: 1px solid %3; border-radius: 5px;")
            .arg(ChannelUi::qss(pal.cardBg),
                 pal.textSecondary.name(),
                 ChannelUi::qss(pal.borderSubtle)));
    }
    if (_quickSearchBtn) {
        _quickSearchBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::Search, 13, pal.textSecondary, dpr)));
        _quickSearchBtn->setIconSize(QSize(13, 13));
    }
    if (_treeView && _treeView->viewport()) {
        _treeView->viewport()->update();
    }
    update();
}

void GuildChannelSidebarPanel::retranslateUi() {
    setAccessibleName(QCoreApplication::translate("MeetingUI", "Server Channel Tree Sidebar"));
    if (_guildMenuBtn) {
        _guildMenuBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Server Menu"));
        _guildMenuBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Server Menu"));
    }
    if (_guildIdChipBtn) {
        _guildIdChipBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Click to copy server ID"));
        _guildIdChipBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Copy Server ID"));
    }
    if (_quickSearchBtn) {
        _quickSearchBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Quick Switcher (Ctrl+K)"));
        _quickSearchBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Quick Switcher (Ctrl+K)"));
    }
    if (_treeView) {
        _treeView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Text and Voice Channels Tree"));
    }
}

} // namespace MeetingUI
