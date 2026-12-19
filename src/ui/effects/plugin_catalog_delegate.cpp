// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/effects/plugin_catalog_delegate.h"

#include "src/plugin/api/cohavora_plugin_api.h"
#include "src/ui/app_theme.h"
#include "src/ui/effects/plugin_catalog_model.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"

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
    int x,
    int y,
    const QString &text,
    const QColor &bgColor,
    const QColor &fgColor) {
    if (text.isEmpty()) {
        return 0;
    }
    const QFontMetrics fm(Style::fontFor(Style::TypographyRole::Caption));
    const int width = fm.horizontalAdvance(text) + 12;
    const QRect rect(x, y, width, 18);
    Style::Primitives::drawBadge(*painter, rect, text, bgColor, fgColor);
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

    const auto gp = Style::resolveGlassPalette();
    if (selected) {
        Style::Primitives::drawPillSelection(
            *painter, card, 8.0,
            Theme::color(Theme::ColorRole::AccentSoft),
            Theme::color(Theme::ColorRole::Accent));
    } else if (hovered) {
        Style::Primitives::drawGlassSurface(
            *painter, card, 8.0, Theme::color(Theme::ColorRole::Hover), gp.borderSubtle);
    } else {
        Style::Primitives::drawGlassSurface(
            *painter, card, 8.0, gp.card, gp.border, gp.highlightInner);
    }
    if (option.state.testFlag(QStyle::State_HasFocus)) {
        Style::Primitives::drawFocusRing(*painter, card, 8.0, Theme::color(Theme::ColorRole::Accent));
    }

    const QRect swRect = toggleRect(card);
    const int contentLeft = card.left() + 12;
    const int contentRight = swRect.left() - 12;

    // Top row: title + version
    painter->setFont(Style::fontFor(Style::TypographyRole::BodyMedium));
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
    int cursorX = contentLeft;
    const int badgeY = card.top() + 34;

    if (isQuarantined) {
        cursorX += drawPillBadge(
            painter,
            cursorX,
            badgeY,
            QCoreApplication::translate("MeetingUI", "Quarantined"),
            Style::withOpacity(Theme::color(Theme::ColorRole::Danger), 0.15f),
            Theme::color(Theme::ColorRole::Danger));
    } else if (safeModeBlocked) {
        cursorX += drawPillBadge(
            painter,
            cursorX,
            badgeY,
            QCoreApplication::translate("MeetingUI", "Safe Mode"),
            Style::withOpacity(Theme::color(Theme::ColorRole::Warning), 0.15f),
            Theme::color(Theme::ColorRole::Warning));
    }

    if (isBuiltin) {
        cursorX += drawPillBadge(
            painter,
            cursorX,
            badgeY,
            QCoreApplication::translate("MeetingUI", "Built-in · E2EE"),
            Style::withOpacity(Theme::color(Theme::ColorRole::Success), 0.14f),
            Theme::color(Theme::ColorRole::Success));
    } else if (isSigned) {
        cursorX += drawPillBadge(
            painter,
            cursorX,
            badgeY,
            QCoreApplication::translate("MeetingUI", "Signed · E2EE"),
            Style::withOpacity(Theme::color(Theme::ColorRole::Success), 0.14f),
            Theme::color(Theme::ColorRole::Success));
    } else {
        cursorX += drawPillBadge(
            painter,
            cursorX,
            badgeY,
            e2eeRequired
                ? QCoreApplication::translate("MeetingUI", "Unsigned · E2EE Blocked")
                : QCoreApplication::translate("MeetingUI", "Unsigned"),
            Style::withOpacity(
                e2eeRequired ? Theme::color(Theme::ColorRole::Danger) : Theme::color(Theme::ColorRole::Warning),
                0.14f),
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
            cursorX,
            badgeY,
            capLabel,
            Theme::color(Theme::ColorRole::SurfaceAlt),
            Theme::color(Theme::ColorRole::TextSecondary));
    }

    const QString meta = !moduleLabel.isEmpty() ? moduleLabel : pluginId;
    if (!meta.isEmpty() && cursorX + 36 < contentRight) {
        painter->setFont(Style::fontFor(Style::TypographyRole::Caption));
        painter->setPen(Theme::color(Theme::ColorRole::TextMuted));
        const QRect metaRect(cursorX + 2, badgeY, contentRight - cursorX - 2, 18);
        painter->drawText(
            metaRect,
            Qt::AlignLeft | Qt::AlignVCenter,
            painter->fontMetrics().elidedText(meta, Qt::ElideRight, metaRect.width()));
    }

    // Interactive pill toggle switch
    Style::Primitives::drawSwitch(
        *painter,
        QRectF(swRect),
        active,
        hovered && toggleAllowed,
        false,
        !toggleAllowed,
        active ? 1.0 : 0.0);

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
