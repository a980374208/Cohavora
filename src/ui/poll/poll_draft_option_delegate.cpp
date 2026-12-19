// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/poll/poll_draft_option_delegate.h"

#include "src/core/poll/poll_protocol.h"
#include "src/ui/app_theme.h"
#include "src/ui/poll/poll_draft_options_model.h"
#include "src/ui/style/design_tokens.h"

#include <QtCore/QEvent>
#include <QtGui/QFont>
#include <QtGui/QFontMetrics>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPalette>
#include <QtGui/QPen>
#include <QtWidgets/QLineEdit>

#include <algorithm>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {

constexpr int kRowHeight = 40;
constexpr int kFontPx = 13;

} // namespace

PollDraftOptionDelegate::PollDraftOptionDelegate(QObject *parent)
    : QStyledItemDelegate(parent) {}

QRect PollDraftOptionDelegate::cardRect(const QRect &optionRect) {
    return optionRect.adjusted(0, 3, 0, -3);
}

QRect PollDraftOptionDelegate::removeButtonRect(const QRect &card) {
    return QRect(card.right() - 28, card.top() + (card.height() - 24) / 2, 24, 24);
}

QRect PollDraftOptionDelegate::textFieldRect(const QRect &card, bool canRemove) {
    const int left = card.left() + 30;
    const int right = canRemove ? (removeButtonRect(card).left() - 6) : (card.right() - 10);
    return QRect(left, card.top() + 2, std::max(40, right - left), card.height() - 4);
}

QSize PollDraftOptionDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const {
    return QSize(std::max(220, option.rect.width()), kRowHeight);
}

void PollDraftOptionDelegate::paint(
    QPainter *painter,
    const QStyleOptionViewItem &option,
    const QModelIndex &index) const {
    if (!painter || !index.isValid()) {
        return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    const QRect card = cardRect(option.rect);
    const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
    const bool focused = option.state.testFlag(QStyle::State_HasFocus);
    const bool canRemove = index.data(PollDraftOptionsModel::CanRemoveRole).toBool();
    const int rowIdx = index.data(PollDraftOptionsModel::IndexRole).toInt();
    const QString text = index.data(Qt::DisplayRole).toString();
    const QString placeholder = index.data(PollDraftOptionsModel::PlaceholderRole).toString();

    const QColor bg = Theme::color(Theme::ColorRole::Surface);
    const QColor border = focused
        ? Theme::color(Theme::ColorRole::Accent)
        : (hovered ? Theme::color(Theme::ColorRole::TextMuted) : Theme::color(Theme::ColorRole::Border));

    painter->setPen(QPen(border, focused ? 1.5 : 1.0));
    painter->setBrush(bg);
    painter->drawRoundedRect(card, 6, 6);

    QFont f = option.font;
    f.setPixelSize(kFontPx);
    painter->setFont(f);

    const QRect numRect(card.left() + 8, card.top(), 20, card.height());
    painter->setPen(Theme::color(Theme::ColorRole::TextMuted));
    painter->drawText(numRect, Qt::AlignCenter, QString::number(rowIdx + 1) + QLatin1Char('.'));

    const QRect txtRect = textFieldRect(card, canRemove);
    const bool empty = text.trimmed().isEmpty();
    painter->setPen(empty ? Theme::color(Theme::ColorRole::TextMuted) : Theme::color(Theme::ColorRole::Text));
    const QFontMetrics fm(f);
    painter->drawText(
        txtRect,
        Qt::AlignVCenter | Qt::AlignLeft,
        fm.elidedText(empty ? placeholder : text, Qt::ElideRight, txtRect.width()));

    if (canRemove) {
        const QRect rmRect = removeButtonRect(card);
        if (hovered) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(Theme::color(Theme::ColorRole::Hover));
            painter->drawRoundedRect(rmRect, 4, 4);
        }
        painter->setPen(QPen(Theme::color(Theme::ColorRole::TextSecondary), 1.6, Qt::SolidLine, Qt::RoundCap));
        const QPoint c = rmRect.center();
        painter->drawLine(c.x() - 4, c.y() - 4, c.x() + 4, c.y() + 4);
        painter->drawLine(c.x() + 4, c.y() - 4, c.x() - 4, c.y() + 4);
    }

    painter->restore();
}

bool PollDraftOptionDelegate::editorEvent(
    QEvent *event,
    QAbstractItemModel *model,
    const QStyleOptionViewItem &option,
    const QModelIndex &index) {
    if (!event || !index.isValid()) {
        return false;
    }
    if (event->type() == QEvent::MouseButtonRelease) {
        const auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton &&
            index.data(PollDraftOptionsModel::CanRemoveRole).toBool()) {
            const QRect card = cardRect(option.rect);
            if (removeButtonRect(card).contains(me->pos())) {
                emit removeRequested(index.row());
                return true;
            }
        }
    }
    return QStyledItemDelegate::editorEvent(event, model, option, index);
}

QWidget *PollDraftOptionDelegate::createEditor(
    QWidget *parent,
    const QStyleOptionViewItem &option,
    const QModelIndex &index) const {
    auto *edit = new QLineEdit(parent);
    edit->setFrame(false);
    edit->setMaxLength(static_cast<int>(cohavora::poll::kMaxOptionCodepoints));
    edit->setPlaceholderText(index.data(PollDraftOptionsModel::PlaceholderRole).toString());
    QFont f = option.font;
    f.setPixelSize(kFontPx);
    edit->setFont(f);
    edit->setAutoFillBackground(true);
    edit->setTextMargins(2, 0, 2, 0);
    Style::setSurfaceRole(*edit, Style::SurfaceRole::InputField);
    Style::setSizeVariant(*edit, Style::SizeVariant::Compact);
    QPalette pal = edit->palette();
    pal.setColor(QPalette::Base, Theme::color(Theme::ColorRole::Surface));
    pal.setColor(QPalette::Window, Theme::color(Theme::ColorRole::Surface));
    pal.setColor(QPalette::Text, Theme::color(Theme::ColorRole::Text));
    pal.setColor(QPalette::PlaceholderText, Theme::color(Theme::ColorRole::TextMuted));
    edit->setPalette(pal);
    return edit;
}

void PollDraftOptionDelegate::setEditorData(QWidget *editor, const QModelIndex &index) const {
    if (auto *edit = qobject_cast<QLineEdit *>(editor)) {
        edit->setText(index.data(Qt::EditRole).toString());
        edit->selectAll();
    }
}

void PollDraftOptionDelegate::setModelData(
    QWidget *editor,
    QAbstractItemModel *model,
    const QModelIndex &index) const {
    if (auto *edit = qobject_cast<QLineEdit *>(editor); edit && model) {
        model->setData(index, edit->text(), Qt::EditRole);
    }
}

void PollDraftOptionDelegate::updateEditorGeometry(
    QWidget *editor,
    const QStyleOptionViewItem &option,
    const QModelIndex &index) const {
    if (!editor) {
        return;
    }
    const QRect card = cardRect(option.rect);
    const bool canRemove = index.data(PollDraftOptionsModel::CanRemoveRole).toBool();
    editor->setGeometry(textFieldRect(card, canRemove));
}

} // namespace MeetingUI
