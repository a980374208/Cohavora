// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/effects/virtual_bg_item_delegate.h"

#include "src/ui/app_theme.h"
#include "src/ui/effects/virtual_bg_list_model.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QLinearGradient>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>

#include <algorithm>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {

constexpr int kCardWidth = 112;
constexpr int kCardHeight = 76;
constexpr int kCardMargin = 4;

} // namespace

VirtualBgItemDelegate::VirtualBgItemDelegate(QObject *parent)
    : QStyledItemDelegate(parent) {}

QSize VirtualBgItemDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const {
    return QSize(kCardWidth + kCardMargin * 2, kCardHeight + kCardMargin * 2);
}

QRect VirtualBgItemDelegate::cardRect(const QRect &optionRect) {
    return optionRect.adjusted(kCardMargin, kCardMargin, -kCardMargin, -kCardMargin);
}

QRect VirtualBgItemDelegate::removeBadgeRect(const QRect &card) {
    return QRect(card.right() - 20, card.top() + 5, 16, 16);
}

void VirtualBgItemDelegate::paint(
    QPainter *painter,
    const QStyleOptionViewItem &option,
    const QModelIndex &index) const {
    if (!index.isValid()) {
        return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    const QRect card = cardRect(option.rect);
    const auto kind = static_cast<VirtualBgItemKind>(index.data(VirtualBgListModel::KindRole).toInt());
    const QString title = index.data(VirtualBgListModel::TitleRole).toString();
    const bool selected = index.data(VirtualBgListModel::SelectedRole).toBool() ||
                          option.state.testFlag(QStyle::State_Selected);
    const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
    const bool available = index.data(VirtualBgListModel::AvailableRole).toBool();
    const bool isCustom = index.data(VirtualBgListModel::IsCustomRole).toBool();

    QPainterPath clipPath;
    clipPath.addRoundedRect(QRectF(card), 8.0, 8.0);

    painter->save();
    painter->setClipPath(clipPath);

    if (kind == VirtualBgItemKind::Image) {
        const QPixmap thumb = index.data(VirtualBgListModel::ThumbnailRole).value<QPixmap>();
        if (!thumb.isNull() && !card.size().isEmpty()) {
            const qreal dpr = std::max<qreal>(
                1.0,
                option.widget ? option.widget->devicePixelRatioF()
                              : (painter->device() ? painter->device()->devicePixelRatioF() : 1.0));
            const QSize physicalCardSize(
                std::max(1, qRound(card.width() * dpr)),
                std::max(1, qRound(card.height() * dpr)));
            const QString cacheKey = QStringLiteral("%1:%2x%3@%4")
                .arg(thumb.cacheKey())
                .arg(card.width())
                .arg(card.height())
                .arg(qRound(dpr * 100.0));
            QPixmap fitted = _fittedCache.value(cacheKey);
            if (fitted.isNull()) {
                QPixmap cleanThumb = thumb;
                cleanThumb.setDevicePixelRatio(1.0);
                const QSize scaledSize = cleanThumb.size().scaled(physicalCardSize, Qt::KeepAspectRatioByExpanding);
                const QPixmap scaled = cleanThumb.scaled(scaledSize, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
                const QRect srcRect(
                    std::max(0, (scaled.width() - physicalCardSize.width()) / 2),
                    std::max(0, (scaled.height() - physicalCardSize.height()) / 2),
                    physicalCardSize.width(),
                    physicalCardSize.height());
                fitted = scaled.copy(srcRect.intersected(scaled.rect()));
                fitted.setDevicePixelRatio(dpr);
                if (_fittedCache.size() >= 64) {
                    _fittedCache.clear();
                }
                _fittedCache.insert(cacheKey, fitted);
            }
            painter->drawPixmap(card, fitted);
        } else {
            painter->fillRect(card, Theme::color(Theme::ColorRole::SurfaceAlt));
        }
    } else if (kind == VirtualBgItemKind::Blur) {
        const auto blurColors = Style::virtualBgPresetColors(QStringLiteral("slate"));
        QLinearGradient grad(card.topLeft(), card.bottomRight());
        grad.setColorAt(0.0, blurColors.start);
        grad.setColorAt(1.0, blurColors.end);
        painter->fillRect(card, grad);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(255, 255, 255, 42));
        painter->drawEllipse(QPointF(card.center().x() - 14, card.center().y() - 8), 16, 16);
        painter->setBrush(QColor(255, 255, 255, 26));
        painter->drawEllipse(QPointF(card.center().x() + 14, card.center().y() - 2), 20, 20);
        painter->setBrush(QColor(255, 255, 255, 58));
        painter->drawEllipse(QPointF(card.center().x() + 2, card.center().y() - 12), 9, 9);
    } else if (kind == VirtualBgItemKind::Plugin) {
        const auto pluginColors = Style::virtualBgPresetColors(QStringLiteral("aurora"));
        QLinearGradient grad(card.topLeft(), card.bottomRight());
        grad.setColorAt(0.0, pluginColors.start);
        grad.setColorAt(1.0, pluginColors.end);
        painter->fillRect(card, grad);

        const QPointF c(card.center().x(), card.top() + 25.0);
        painter->setPen(QPen(QColor(255, 255, 255, 220), 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(QRectF(c.x() - 10.0, c.y() - 10.0, 20.0, 20.0), 4.0, 4.0);
        painter->drawLine(QPointF(c.x(), c.y() - 5.0), QPointF(c.x(), c.y() + 5.0));
        painter->drawLine(QPointF(c.x() - 5.0, c.y()), QPointF(c.x() + 5.0, c.y()));
    } else if (kind == VirtualBgItemKind::AddCustom) {
        painter->fillRect(card, hovered ? Theme::color(Theme::ColorRole::Hover) : Theme::color(Theme::ColorRole::SurfaceAlt));
        const QPointF c(card.center().x(), card.top() + 26.0);
        painter->setPen(QPen(hovered ? Theme::color(Theme::ColorRole::Accent) : Theme::color(Theme::ColorRole::TextSecondary),
                             2.0, Qt::SolidLine, Qt::RoundCap));
        painter->drawLine(QPointF(c.x() - 7.0, c.y()), QPointF(c.x() + 7.0, c.y()));
        painter->drawLine(QPointF(c.x(), c.y() - 7.0), QPointF(c.x(), c.y() + 7.0));
    } else {
        // Off
        painter->fillRect(card, hovered ? Theme::color(Theme::ColorRole::Hover) : Theme::color(Theme::ColorRole::SurfaceAlt));
        const QPointF c(card.center().x(), card.top() + 25.0);
        painter->setPen(QPen(Theme::color(Theme::ColorRole::TextSecondary), 1.8, Qt::SolidLine, Qt::RoundCap));
        painter->setBrush(Qt::NoBrush);
        painter->drawEllipse(c, 10.0, 10.0);
        painter->drawLine(QPointF(c.x() - 6.8, c.y() + 6.8), QPointF(c.x() + 6.8, c.y() - 6.8));
    }

    // Bottom label bar (translucent dark footer on rich backgrounds, clean surface label on Off/AddCustom).
    const QRect labelRect(card.left(), card.bottom() - 21, card.width(), 22);
    const bool richBg = (kind == VirtualBgItemKind::Image || kind == VirtualBgItemKind::Blur || kind == VirtualBgItemKind::Plugin);
    if (richBg) {
        painter->fillRect(labelRect, QColor(14, 18, 24, 155));
    }

    QFont labelFont = Style::fontFor(Style::TypographyRole::Caption);
    labelFont.setWeight(selected ? QFont::DemiBold : QFont::Normal);
    painter->setFont(labelFont);
    painter->setPen(richBg
        ? QColor(248, 250, 252)
        : (available ? Theme::color(Theme::ColorRole::Text) : Theme::color(Theme::ColorRole::TextMuted)));
    const QRect textBounds = labelRect.adjusted(6, 0, -6, -1);
    painter->drawText(
        textBounds,
        Qt::AlignCenter,
        painter->fontMetrics().elidedText(title, Qt::ElideRight, textBounds.width()));

    painter->restore(); // unclip

    // Outer border (selection / hover / dashed for AddCustom)
    if (kind == VirtualBgItemKind::AddCustom) {
        QPen dashPen(
            hovered ? Theme::color(Theme::ColorRole::Accent) : Theme::color(Theme::ColorRole::Border),
            1.4,
            Qt::DashLine);
        painter->setPen(dashPen);
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(QRectF(card).adjusted(0.7, 0.7, -0.7, -0.7), 8.0, 8.0);
    } else if (selected) {
        Style::Primitives::drawPillSelection(
            *painter, card, 8.0, QColor(0, 0, 0, 0), Theme::color(Theme::ColorRole::Accent));
    } else {
        const QColor borderColor = hovered ? Theme::color(Theme::ColorRole::AccentHover) : Theme::color(Theme::ColorRole::Border);
        const qreal borderWidth = hovered ? 1.5 : 1.0;
        painter->setPen(QPen(borderColor, borderWidth));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(QRectF(card).adjusted(0.7, 0.7, -0.7, -0.7), 8.0, 8.0);
    }
    if (option.state.testFlag(QStyle::State_HasFocus)) {
        Style::Primitives::drawFocusRing(*painter, card, 8.0, Theme::color(Theme::ColorRole::Accent));
    }

    // Selected checkmark badge (top-left)
    if (selected && kind != VirtualBgItemKind::AddCustom) {
        const QRectF badge(card.left() + 5.0, card.top() + 5.0, 16.0, 16.0);
        Style::Primitives::drawCheckIndicator(
            *painter, badge, true, false, hovered, !available, 1.0);
    }

    // Hover remove badge for custom images (top-right)
    if (isCustom && hovered) {
        const QRect rm = removeBadgeRect(card);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(18, 22, 28, 195));
        painter->drawEllipse(QRectF(rm));
        painter->setPen(QPen(QColor(255, 255, 255), 1.5, Qt::SolidLine, Qt::RoundCap));
        painter->drawLine(rm.left() + 5, rm.top() + 5, rm.right() - 5, rm.bottom() - 5);
        painter->drawLine(rm.right() - 5, rm.top() + 5, rm.left() + 5, rm.bottom() - 5);
    }

    painter->restore();
}

bool VirtualBgItemDelegate::editorEvent(
    QEvent *event,
    QAbstractItemModel *model,
    const QStyleOptionViewItem &option,
    const QModelIndex &index) {
    if (!event || !model || !index.isValid()) {
        return QStyledItemDelegate::editorEvent(event, model, option, index);
    }

    const auto kind = static_cast<VirtualBgItemKind>(index.data(VirtualBgListModel::KindRole).toInt());
    const bool isCustom = index.data(VirtualBgListModel::IsCustomRole).toBool();
    const bool available = index.data(VirtualBgListModel::AvailableRole).toBool();
    const QRect card = cardRect(option.rect);

    if (event->type() == QEvent::MouseButtonRelease) {
        const auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() != Qt::LeftButton || !option.rect.contains(me->pos())) {
            return false;
        }
        if (isCustom && removeBadgeRect(card).contains(me->pos())) {
            emit removeCustomImageRequested(index.data(VirtualBgListModel::IdRole).toString());
            return true;
        }
        if (kind == VirtualBgItemKind::AddCustom) {
            emit customImagePickerRequested();
            return true;
        }
        if (available) {
            model->setData(index, true, VirtualBgListModel::SelectedRole);
            return true;
        }
        return false;
    }

    if (event->type() == QEvent::KeyPress) {
        const auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Space || ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            if (kind == VirtualBgItemKind::AddCustom) {
                emit customImagePickerRequested();
                return true;
            }
            if (available) {
                model->setData(index, true, VirtualBgListModel::SelectedRole);
                return true;
            }
        } else if (ke->key() == Qt::Key_Delete && isCustom) {
            emit removeCustomImageRequested(index.data(VirtualBgListModel::IdRole).toString());
            return true;
        }
    }

    return QStyledItemDelegate::editorEvent(event, model, option, index);
}

} // namespace MeetingUI
