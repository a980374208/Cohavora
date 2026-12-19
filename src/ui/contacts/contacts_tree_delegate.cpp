// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/contacts/contacts_tree_delegate.h"

#include "src/ui/app_theme.h"
#include "src/ui/contacts/contacts_tree_model.h"
#include "src/ui/contacts/initials_avatar_painter.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtCore/QTimer>
#include <QtGui/QFontMetrics>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtWidgets/QTreeView>

#include <algorithm>
#include <cmath>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {
constexpr int kHeaderRowHeight = 36;
constexpr int kMemberRowHeight = 54;
constexpr int kNoticeRowHeight = 36;
constexpr int kDepthIndentPx = 14;

void paintChevron(QPainter &painter, const QRectF &box, double expandProgress, const QColor &color) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(color, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    const QPointF c = box.center();
    const double clamped = std::clamp(expandProgress, 0.0, 1.0);
    if (clamped > 0.001) {
        painter.translate(c);
        painter.rotate(clamped * 90.0);
        painter.translate(-c);
    }
    QPainterPath path;
    path.moveTo(c.x() - 1.8, c.y() - 3.6);
    path.lineTo(c.x() + 2.2, c.y());
    path.lineTo(c.x() - 1.8, c.y() + 3.6);
    painter.drawPath(path);
    painter.restore();
}
} // namespace

ContactsTreeDelegate::ContactsTreeDelegate(QTreeView *view, QObject *parent)
    : QStyledItemDelegate(parent)
    , _view(view) {
    _clock.start();
    if (_view) {
        _view->installEventFilter(this);
        connect(_view, &QTreeView::expanded, this, [this](const QModelIndex &index) {
            startChevronAnimation(index, true);
        });
        connect(_view, &QTreeView::collapsed, this, [this](const QModelIndex &index) {
            startChevronAnimation(index, false);
        });
    }
}

bool ContactsTreeDelegate::eventFilter(QObject *watched, QEvent *event) {
    if (watched == _view && event && (event->type() == QEvent::Hide || event->type() == QEvent::Destroy)) {
        _chevronAnims.clear();
        if (_chevronTimer) {
            _chevronTimer->stop();
        }
    }
    return QStyledItemDelegate::eventFilter(watched, event);
}

void ContactsTreeDelegate::startChevronAnimation(const QModelIndex &index, bool expanded) {
    if (!index.isValid() || !_view || !_view->isVisible() || !AppTheme::animationsEnabled()) {
        _chevronAnims.erase(std::remove_if(_chevronAnims.begin(), _chevronAnims.end(),
            [&](const ChevronAnim &anim) { return !anim.index.isValid() || anim.index == index; }),
            _chevronAnims.end());
        return;
    }
    const double target = expanded ? 1.0 : 0.0;
    const double start = chevronProgressFor(index, !expanded);
    const qint64 now = _clock.elapsed();
    for (auto &anim : _chevronAnims) {
        if (anim.index == index) {
            anim.from = start;
            anim.to = target;
            anim.startMs = now;
            if (_chevronTimer && !_chevronTimer->isActive()) {
                _chevronTimer->start();
            }
            return;
        }
    }
    if (_chevronAnims.size() >= 16) {
        _chevronAnims.erase(_chevronAnims.begin());
    }
    _chevronAnims.push_back(ChevronAnim{QPersistentModelIndex(index), start, target, now});
    if (!_chevronTimer) {
        _chevronTimer = new QTimer(this);
        _chevronTimer->setInterval(16);
        connect(_chevronTimer, &QTimer::timeout, this, [this] {
            if (!_view || !_view->isVisible() || _chevronAnims.empty()) {
                _chevronAnims.clear();
                _chevronTimer->stop();
                return;
            }
            const qint64 nowMs = _clock.elapsed();
            QRegion dirty;
            for (const auto &anim : _chevronAnims) {
                if (anim.index.isValid()) {
                    const QRect r = _view->visualRect(anim.index);
                    if (r.isValid()) {
                        dirty |= r;
                    }
                }
            }
            _chevronAnims.erase(std::remove_if(_chevronAnims.begin(), _chevronAnims.end(),
                [nowMs](const ChevronAnim &anim) {
                    return !anim.index.isValid() || (nowMs - anim.startMs) >= 140;
                }), _chevronAnims.end());
            if (_chevronAnims.empty()) {
                _chevronTimer->stop();
            }
            if (_view->viewport()) {
                if (!dirty.isEmpty()) {
                    _view->viewport()->update(dirty);
                } else {
                    _view->viewport()->update();
                }
            }
        });
    }
    if (!_chevronTimer->isActive()) {
        _chevronTimer->start();
    }
}

double ContactsTreeDelegate::chevronProgressFor(const QModelIndex &index, bool expanded) const {
    const double fallback = expanded ? 1.0 : 0.0;
    if (!index.isValid() || _chevronAnims.empty()) {
        return fallback;
    }
    const qint64 now = _clock.elapsed();
    for (const auto &anim : _chevronAnims) {
        if (anim.index == index) {
            const double t = std::clamp(static_cast<double>(now - anim.startMs) / 140.0, 0.0, 1.0);
            const double inv = 1.0 - t;
            const double eased = 1.0 - (inv * inv * inv);
            return anim.from + (anim.to - anim.from) * eased;
        }
    }
    return fallback;
}

QSize ContactsTreeDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const {
    const auto kind = static_cast<ContactsTreeNodeKind>(index.data(TreeNodeKindRole).toInt());
    switch (kind) {
    case ContactsTreeNodeKind::Group:
    case ContactsTreeNodeKind::Department:
        return QSize(option.rect.width(), kHeaderRowHeight);
    case ContactsTreeNodeKind::Notice:
    case ContactsTreeNodeKind::LoadMore:
        return QSize(option.rect.width(), kNoticeRowHeight);
    case ContactsTreeNodeKind::Member:
    default:
        return QSize(option.rect.width(), kMemberRowHeight);
    }
}

void ContactsTreeDelegate::paint(
        QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    const auto kind = static_cast<ContactsTreeNodeKind>(index.data(TreeNodeKindRole).toInt());
    const int depth = std::max(0, index.data(TreeDepthRole).toInt());
    const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
    const bool selected = option.state.testFlag(QStyle::State_Selected);
    const bool focused = option.state.testFlag(QStyle::State_HasFocus);
    const auto gp = Style::resolveGlassPalette();

    if (kind == ContactsTreeNodeKind::Group || kind == ContactsTreeNodeKind::Department) {
        const QRect rowRect = option.rect.adjusted(6, 1, -6, -1);
        if (hovered) {
            Style::Primitives::drawGlassSurface(
                *painter, rowRect, 7.0, Theme::color(Theme::ColorRole::Hover), gp.borderSubtle);
        }
        if (focused) {
            Style::Primitives::drawFocusRing(*painter, rowRect, 7.0, Theme::color(Theme::ColorRole::Accent));
        }

        const int indent = depth * kDepthIndentPx;
        const bool expanded = _view && _view->isExpanded(index);
        const QRectF chevRect(rowRect.left() + 6 + indent, rowRect.top() + (rowRect.height() - 14) / 2.0, 14, 14);
        paintChevron(*painter, chevRect, chevronProgressFor(index, expanded), Theme::color(Theme::ColorRole::TextMuted));

        const QString rightText = index.data(TreeRightTextRole).toString();
        int rightReserved = 8;
        if (!rightText.isEmpty()) {
            const QFont &countFont = Style::fontFor(Style::TypographyRole::Caption);
            painter->setFont(countFont);
            const QFontMetrics cfm(countFont);
            const int rw = cfm.horizontalAdvance(rightText);
            const QRect rightRect(rowRect.right() - 10 - rw, rowRect.top(), rw + 2, rowRect.height());
            painter->setPen(Theme::color(Theme::ColorRole::TextMuted));
            painter->drawText(rightRect, Qt::AlignRight | Qt::AlignVCenter, rightText);
            rightReserved = rw + 18;
        }

        const QString title = index.data(TreeTitleRole).toString();
        painter->setFont(Style::fontFor(Style::TypographyRole::Body));
        painter->setPen(Theme::color(Theme::ColorRole::Text));
        const int textLeft = static_cast<int>(chevRect.right()) + 6;
        const int textWidth = std::max(24, rowRect.right() - rightReserved - textLeft);
        const QRect titleRect(textLeft, rowRect.top(), textWidth, rowRect.height());
        painter->drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter,
                          painter->fontMetrics().elidedText(title, Qt::ElideRight, textWidth));
        painter->restore();
        return;
    }

    const bool loadMore = kind == ContactsTreeNodeKind::LoadMore;
    if (kind == ContactsTreeNodeKind::Notice || loadMore) {
        const QRect rowRect = option.rect.adjusted(6, 1, -6, -1);
        if (loadMore && (hovered || selected)) {
            Style::Primitives::drawGlassSurface(
                *painter, rowRect, 7.0, Theme::color(Theme::ColorRole::Hover), gp.borderSubtle);
        }
        if (focused) {
            Style::Primitives::drawFocusRing(*painter, rowRect, 7.0, Theme::color(Theme::ColorRole::Accent));
        }
        const int textLeft = rowRect.left() + 18 + std::max(0, depth - 1) * kDepthIndentPx;
        const int textWidth = std::max(40, rowRect.right() - 10 - textLeft);
        painter->setFont(Style::fontFor(Style::TypographyRole::Caption));
        painter->setPen(Theme::color(loadMore ? Theme::ColorRole::Accent : Theme::ColorRole::TextMuted));
        const QString text = index.data(TreeTitleRole).toString();
        painter->drawText(QRect(textLeft, rowRect.top(), textWidth, rowRect.height()),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          painter->fontMetrics().elidedText(text, Qt::ElideRight, textWidth));
        painter->restore();
        return;
    }

    // Member row
    const QRect card = option.rect.adjusted(6, 2, -6, -2);
    QColor bg = Theme::color(Theme::ColorRole::Surface);
    if (selected) {
        bg = Theme::color(Theme::ColorRole::AccentSoft);
        Style::Primitives::drawPillSelection(
            *painter, card, 8.0, bg, Theme::color(Theme::ColorRole::Accent));
    } else if (hovered) {
        bg = Theme::color(Theme::ColorRole::Hover);
        Style::Primitives::drawGlassSurface(*painter, card, 8.0, bg, gp.borderSubtle);
    }
    if (focused) {
        Style::Primitives::drawFocusRing(*painter, card, 8.0, Theme::color(Theme::ColorRole::Accent));
    }

    const QString userId = index.data(TreeNodeIdRole).toString();
    const QString name = index.data(TreeTitleRole).toString();
    const QString subtitle = index.data(TreeSubtitleRole).toString();
    const bool isLeader = index.data(TreeIsLeaderRole).toBool();
    const bool isSelf = index.data(TreeIsSelfRole).toBool();
    const bool isBlocked = index.data(TreeIsBlockedRole).toBool();
    const auto presence = static_cast<OpenMeeting::PresenceStatus>(
        index.data(TreePresenceRole).toInt());

    const int leftIndent = 14 + std::max(0, depth - 1) * kDepthIndentPx;
    const QRectF avatarRect(card.left() + leftIndent, card.top() + (card.height() - 34) / 2.0, 34, 34);
    InitialsAvatarPainter::paintAvatar(*painter, avatarRect, userId, name, presence, bg);

    const int textLeft = static_cast<int>(avatarRect.right()) + 10;
    const int textRight = card.right() - 10;

    QString badgeText;
    if (isLeader) {
        badgeText = QCoreApplication::translate("MeetingUI", "Lead");
    } else if (isBlocked) {
        badgeText = QCoreApplication::translate("MeetingUI", "Blocked");
    }

    int badgeReserved = 0;
    if (!badgeText.isEmpty()) {
        const QFontMetrics bfm(Style::fontFor(Style::TypographyRole::Caption));
        const int bw = bfm.horizontalAdvance(badgeText) + 12;
        const QRect badgeRect(textRight - bw, card.top() + 8, bw, 17);
        if (isBlocked) {
            Style::Primitives::drawBadge(
                *painter, badgeRect, badgeText,
                Style::withOpacity(Theme::color(Theme::ColorRole::Danger), 0.14f),
                Theme::color(Theme::ColorRole::Danger));
        } else {
            Style::Primitives::drawBadge(
                *painter, badgeRect, badgeText,
                selected ? Theme::color(Theme::ColorRole::Surface) : Theme::color(Theme::ColorRole::AccentSoft),
                Theme::color(Theme::ColorRole::Accent));
        }
        badgeReserved = bw + 6;
    }

    painter->setFont(Style::fontFor(selected ? Style::TypographyRole::BodyMedium : Style::TypographyRole::Body));
    painter->setPen(selected ? Theme::color(Theme::ColorRole::Accent) : Theme::color(Theme::ColorRole::Text));
    const QString displayTitle = isSelf
        ? QCoreApplication::translate("MeetingUI", "%1 (Me)").arg(name)
        : name;
    const QRect nameRect(textLeft, card.top() + 6, std::max(20, textRight - textLeft - badgeReserved), 20);
    painter->drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter,
                      painter->fontMetrics().elidedText(displayTitle, Qt::ElideRight, nameRect.width()));

    painter->setFont(Style::fontFor(Style::TypographyRole::Caption));
    const QString statusText = InitialsAvatarPainter::presenceLabel(presence);
    const QString subLine = subtitle.isEmpty() ? statusText : (statusText + QStringLiteral(" · ") + subtitle);
    painter->setPen(presence == OpenMeeting::PresenceStatus::InMeeting
        ? Theme::color(Theme::ColorRole::Danger)
        : Theme::color(Theme::ColorRole::TextMuted));
    const QRect subRect(textLeft, card.top() + 27, std::max(20, textRight - textLeft), 17);
    painter->drawText(subRect, Qt::AlignLeft | Qt::AlignVCenter,
                      painter->fontMetrics().elidedText(subLine, Qt::ElideRight, subRect.width()));

    painter->restore();
}

} // namespace MeetingUI
