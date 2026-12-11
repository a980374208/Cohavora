// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/effects/plugin_catalog_delegate.h"

#include "src/plugin/api/cohavora_plugin_api.h"
#include "src/ui/app_theme.h"
#include "src/ui/effects/plugin_catalog_model.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>

#include <algorithm>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {

constexpr int kRowHeight = 68;
constexpr int kToggleWidth = 38;
constexpr int kToggleHeight = 20;

int drawPillBadge(
    QPainter *painter,
    const QFont &badgeFont,
    int x,
    int y,
    const QString &text,
    const QColor &bgColor,
    const QColor &fgColor) {
    if (text.isEmpty()) {
        return 0;
    }
    const QFontMetrics fm(badgeFont);
    const int width = fm.horizontalAdvance(text) + 12;
    const QRect rect(x, y, width, 18);

    painter->save();
    painter->setFont(badgeFont);
    painter->setPen(Qt::NoPen);
    painter->setBrush(bgColor);
    painter->drawRoundedRect(rect, 4, 4);
    painter->setPen(fgColor);
    painter->drawText(rect, Qt::AlignCenter, text);
    painter->restore();
    return width + 6;
}

} // namespace

PluginCatalogDelegate::PluginCatalogDelegate(QObject *parent)
    : QStyledItemDelegate(parent) {}

QSize PluginCatalogDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const {
    return QSize(option.rect.width(), kRowHeight);
}

QRect PluginCatalogDelegate::cardRect(const QRect &optionRect) {
    return optionRect.adjusted(4, 3, -4, -3);
}

QRect PluginCatalogDelegate::toggleRect(const QRect &card) {
    return QRect(
        card.right() - kToggleWidth - 12,
        card.top() + (card.height() - kToggleHeight) / 2,
        kToggleWidth,
        kToggleHeight);
}

void PluginCatalogDelegate::paint(
    QPainter *painter,
    const QStyleOptionViewItem &option,
    const QModelIndex &index) const {
    if (!index.isValid()) {
        return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    const QRect card = cardRect(option.rect);
    const bool selected = option.state.testFlag(QStyle::State_Selected);
    const bool hovered = option.state.testFlag(QStyle::State_MouseOver);

    const QString displayName = index.data(PluginCatalogModel::DisplayNameRole).toString();
    const QString pluginId = index.data(PluginCatalogModel::PluginIdRole).toString();
    const QString version = index.data(PluginCatalogModel::VersionRole).toString();
    const QString moduleLabel = index.data(PluginCatalogModel::ModuleLabelRole).toString();
    const std::uint32_t capsMask = index.data(PluginCatalogModel::CapabilitiesMaskRole).toUInt();
    const bool isBuiltin = index.data(PluginCatalogModel::IsBuiltinRole).toBool();
    const bool isSigned = index.data(PluginCatalogModel::IsSignedVerifiedRole).toBool();
    const bool isQuarantined = index.data(PluginCatalogModel::IsQuarantinedRole).toBool();
    const bool safeModeBlocked = index.data(PluginCatalogModel::SafeModeBlockedRole).toBool();
    const bool isPack = index.data(PluginCatalogModel::IsPackRole).toBool();
    const bool active = index.data(PluginCatalogModel::ActiveRole).toBool();
    const bool e2eeRequired = index.data(PluginCatalogModel::E2eeRequiredRole).toBool();
    const bool toggleAllowed = index.data(PluginCatalogModel::ToggleAllowedRole).toBool();

    QColor bg = Theme::color(Theme::ColorRole::Surface);
    if (selected) {
        bg = Theme::color(Theme::ColorRole::AccentSoft);
    } else if (hovered) {
        bg = Theme::color(Theme::ColorRole::Hover);
    }

    painter->setPen(QPen(
        selected ? Theme::color(Theme::ColorRole::Accent) : Theme::color(Theme::ColorRole::Border),
        selected ? 1.5 : 1.0));
    painter->setBrush(bg);
    painter->drawRoundedRect(card, 8, 8);

    const QRect swRect = toggleRect(card);
    const int contentLeft = card.left() + 12;
    const int contentRight = swRect.left() - 12;

    // Top row: title + version
    QFont titleFont = option.font;
    titleFont.setPixelSize(13);
    titleFont.setBold(true);
    painter->setFont(titleFont);
    painter->setPen(toggleAllowed ? Theme::color(Theme::ColorRole::Text) : Theme::color(Theme::ColorRole::TextMuted));

    const QString titleWithVer = version.isEmpty()
        ? displayName
        : QStringLiteral("%1  v%2").arg(displayName, version);
    const QRect titleRect(contentLeft, card.top() + 8, std::max(40, contentRight - contentLeft), 20);
    painter->drawText(
        titleRect,
        Qt::AlignLeft | Qt::AlignVCenter,
        painter->fontMetrics().elidedText(titleWithVer, Qt::ElideRight, titleRect.width()));

    // Bottom row: E2EE badge + quarantine/safe-mode badge + capability + module label
    QFont badgeFont = option.font;
    badgeFont.setPixelSize(11);

    int cursorX = contentLeft;
    const int badgeY = card.top() + 34;

    if (isQuarantined) {
        QColor softDanger = Theme::color(Theme::ColorRole::Danger);
        softDanger.setAlpha(38);
        cursorX += drawPillBadge(
            painter,
            badgeFont,
            cursorX,
            badgeY,
            QCoreApplication::translate("MeetingUI", "Quarantined"),
            softDanger,
            Theme::color(Theme::ColorRole::Danger));
    } else if (safeModeBlocked) {
        QColor softWarn = Theme::color(Theme::ColorRole::Warning);
        softWarn.setAlpha(38);
        cursorX += drawPillBadge(
            painter,
            badgeFont,
            cursorX,
            badgeY,
            QCoreApplication::translate("MeetingUI", "Safe Mode"),
            softWarn,
            Theme::color(Theme::ColorRole::Warning));
    }

    if (isBuiltin) {
        QColor softSuccess = Theme::color(Theme::ColorRole::Success);
        softSuccess.setAlpha(36);
        cursorX += drawPillBadge(
            painter,
            badgeFont,
            cursorX,
            badgeY,
            QCoreApplication::translate("MeetingUI", "Built-in · E2EE"),
            softSuccess,
            Theme::color(Theme::ColorRole::Success));
    } else if (isSigned) {
        QColor softSuccess = Theme::color(Theme::ColorRole::Success);
        softSuccess.setAlpha(36);
        cursorX += drawPillBadge(
            painter,
            badgeFont,
            cursorX,
            badgeY,
            QCoreApplication::translate("MeetingUI", "Signed · E2EE"),
            softSuccess,
            Theme::color(Theme::ColorRole::Success));
    } else {
        QColor softWarn = e2eeRequired
            ? Theme::color(Theme::ColorRole::Danger)
            : Theme::color(Theme::ColorRole::Warning);
        softWarn.setAlpha(36);
        cursorX += drawPillBadge(
            painter,
            badgeFont,
            cursorX,
            badgeY,
            e2eeRequired
                ? QCoreApplication::translate("MeetingUI", "Unsigned · E2EE Blocked")
                : QCoreApplication::translate("MeetingUI", "Unsigned"),
            softWarn,
            e2eeRequired ? Theme::color(Theme::ColorRole::Danger) : Theme::color(Theme::ColorRole::Warning));
    }

    QString capLabel;
    if (isPack) {
        capLabel = QCoreApplication::translate("MeetingUI", ".chvpack");
    } else if ((capsMask & COHAVORA_PLUGIN_CAP_VIDEO_EFFECT) && (capsMask & COHAVORA_PLUGIN_CAP_AUDIO_EFFECT)) {
        capLabel = QCoreApplication::translate("MeetingUI", "Audio+Video");
    } else if (capsMask & COHAVORA_PLUGIN_CAP_VIDEO_EFFECT) {
        capLabel = QCoreApplication::translate("MeetingUI", "Video");
    } else if (capsMask & COHAVORA_PLUGIN_CAP_AUDIO_EFFECT) {
        capLabel = QCoreApplication::translate("MeetingUI", "Audio");
    } else if (capsMask & COHAVORA_PLUGIN_CAP_INFERENCE_PROVIDER) {
        capLabel = QCoreApplication::translate("MeetingUI", "Inference");
    }
    if (!capLabel.isEmpty() && cursorX + 52 < contentRight) {
        cursorX += drawPillBadge(
            painter,
            badgeFont,
            cursorX,
            badgeY,
            capLabel,
            Theme::color(Theme::ColorRole::SurfaceAlt),
            Theme::color(Theme::ColorRole::TextSecondary));
    }

    const QString meta = !moduleLabel.isEmpty() ? moduleLabel : pluginId;
    if (!meta.isEmpty() && cursorX + 36 < contentRight) {
        QFont metaFont = option.font;
        metaFont.setPixelSize(11);
        painter->setFont(metaFont);
        painter->setPen(Theme::color(Theme::ColorRole::TextMuted));
        const QRect metaRect(cursorX + 2, badgeY, contentRight - cursorX - 2, 18);
        painter->drawText(
            metaRect,
            Qt::AlignLeft | Qt::AlignVCenter,
            painter->fontMetrics().elidedText(meta, Qt::ElideRight, metaRect.width()));
    }

    // Interactive pill toggle switch
    QColor trackColor;
    if (!toggleAllowed) {
        trackColor = Theme::color(Theme::ColorRole::SurfaceAlt);
    } else if (active) {
        trackColor = Theme::color(Theme::ColorRole::Accent);
    } else {
        trackColor = Theme::color(Theme::ColorRole::Border);
    }

    painter->setPen(Qt::NoPen);
    painter->setBrush(trackColor);
    painter->drawRoundedRect(QRectF(swRect), kToggleHeight / 2.0, kToggleHeight / 2.0);

    const qreal knobSize = kToggleHeight - 4.0;
    const qreal knobX = active
        ? (swRect.right() - knobSize - 2.0)
        : (swRect.left() + 2.0);
    const qreal knobY = swRect.top() + 2.0;
    painter->setBrush(toggleAllowed
        ? Theme::color(Theme::ColorRole::Surface)
        : Theme::color(Theme::ColorRole::TextMuted));
    painter->drawEllipse(QRectF(knobX, knobY, knobSize, knobSize));

    painter->restore();
}

bool PluginCatalogDelegate::editorEvent(
    QEvent *event,
    QAbstractItemModel *model,
    const QStyleOptionViewItem &option,
    const QModelIndex &index) {
    if (!event || !model || !index.isValid()) {
        return QStyledItemDelegate::editorEvent(event, model, option, index);
    }

    const QRect card = cardRect(option.rect);
    const QRect swRect = toggleRect(card).adjusted(-6, -6, 6, 6);

    if (event->type() == QEvent::MouseButtonRelease) {
        const auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton && swRect.contains(me->pos())) {
            const bool cur = index.data(PluginCatalogModel::ActiveRole).toBool();
            model->setData(index, !cur, PluginCatalogModel::ActiveRole);
            return true;
        }
    } else if (event->type() == QEvent::MouseButtonDblClick) {
        const bool cur = index.data(PluginCatalogModel::ActiveRole).toBool();
        model->setData(index, !cur, PluginCatalogModel::ActiveRole);
        return true;
    } else if (event->type() == QEvent::KeyPress) {
        const auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Space || ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            const bool cur = index.data(PluginCatalogModel::ActiveRole).toBool();
            model->setData(index, !cur, PluginCatalogModel::ActiveRole);
            return true;
        }
    }

    return QStyledItemDelegate::editorEvent(event, model, option, index);
}

} // namespace MeetingUI
