// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/meeting_chat_item_delegate.h"

#include "src/ui/app_theme.h"
#include "src/ui/meeting_chat_model.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QFileInfo>
#include <QtGui/QFontMetrics>
#include <QtGui/QHelpEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QTextOption>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QToolTip>

#include <algorithm>

namespace OpenMeeting {
namespace Theme = MeetingUI::AppTheme;
namespace Style = MeetingUI::Style;

namespace {

QColor avatarColorForSeed(const QString &seed) {
    return Style::avatarPaletteColor(qHash(seed));
}

QString formattedTime(qint64 timestampMs) {
    return (timestampMs > 0
        ? QDateTime::fromMSecsSinceEpoch(timestampMs)
        : QDateTime::currentDateTime()).toString(QStringLiteral("HH:mm"));
}

QString recalledLabel(const ChatMessageItem &item) {
    if (item.isMine) {
        return QCoreApplication::translate("MeetingUI", "You recalled a message");
    }
    const QString who = item.recalledByName.trimmed().isEmpty()
        ? (item.senderName.trimmed().isEmpty() ? item.senderIdentity : item.senderName.trimmed())
        : item.recalledByName.trimmed();
    return QCoreApplication::translate("MeetingUI", "%1 recalled a message").arg(who);
}

QString privateBadgeLabel(const ChatMessageItem &item) {
    if (!item.isPrivate) {
        return {};
    }
    if (item.isMine) {
        const QString target = item.recipientName.trimmed().isEmpty()
            ? item.recipientIdentity
            : item.recipientName.trimmed();
        return target.isEmpty()
            ? QCoreApplication::translate("MeetingUI", "Private")
            : QCoreApplication::translate("MeetingUI", "Private -> %1").arg(target);
    }
    return QCoreApplication::translate("MeetingUI", "Private");
}

QColor fileExtensionColor(const QString &ext) {
    return Style::fileExtensionBadgeColor(ext.toUpper());
}

} // namespace

MeetingChatItemDelegate::MeetingChatItemDelegate(QObject *parent)
    : QStyledItemDelegate(parent) {
}

int MeetingChatItemDelegate::effectiveWidth(const QStyleOptionViewItem &option) const {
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
    return 300;
}

MeetingChatItemDelegate::ItemLayout MeetingChatItemDelegate::computeLayout(
    const QRect &bounds,
    const QFont &baseFont,
    const ChatMessageItem &item,
    const QPixmap &thumbnail) const {
    ItemLayout layout;
    const int width = std::max(240, bounds.width());
    const int left = bounds.left();
    const int top = bounds.top();

    QFont metaFont = baseFont;
    metaFont.setPixelSize(11);
    const QFontMetrics metaFm(metaFont);

    QFont bodyFont = baseFont;
    bodyFont.setPixelSize(13);
    const QFontMetrics bodyFm(bodyFont);

    if (item.isRecalled) {
        const QString text = recalledLabel(item);
        const int pillW = std::min(width - 32, metaFm.horizontalAdvance(text) + 24);
        const int pillH = 24;
        layout.recalledPillRect = QRect(left + (width - pillW) / 2, top + 6, pillW, pillH);
        layout.totalHeight = pillH + 12;
        return layout;
    }

    constexpr int kSidePad = 12;
    constexpr int kTopPad = 6;
    constexpr int kBottomPad = 6;
    constexpr int kAvatarSize = 30;
    constexpr int kAvatarGap = 8;

    const int availColW = item.isMine
        ? std::max(150, width - kSidePad * 2 - 28)
        : std::max(150, width - kSidePad * 2 - kAvatarSize - kAvatarGap);
    const int colLeft = item.isMine ? (left + kSidePad + 28) : (left + kSidePad + kAvatarSize + kAvatarGap);
    const int colRight = left + width - kSidePad;

    int y = top + kTopPad;
    const QString privateText = privateBadgeLabel(item);
    const QString timeStr = formattedTime(item.timestamp);

    if (!item.isMine) {
        layout.avatarRect = QRect(left + kSidePad, y, kAvatarSize, kAvatarSize);
        const QString displayName = item.senderName.isEmpty() ? item.senderIdentity : item.senderName;
        const int timeW = metaFm.horizontalAdvance(timeStr) + 4;
        const int badgeW = privateText.isEmpty()
            ? 0
            : std::min(110, metaFm.horizontalAdvance(privateText) + 12);
        const int maxNameW = std::max(40, availColW - timeW - (badgeW > 0 ? badgeW + 6 : 0) - 8);
        const int nameW = std::min(maxNameW, metaFm.horizontalAdvance(displayName));
        layout.senderRect = QRect(colLeft, y, nameW, metaFm.height());
        int headerX = layout.senderRect.right() + 6;
        if (badgeW > 0) {
            layout.privateBadgeRect = QRect(headerX, y + 1, badgeW, metaFm.height());
            headerX = layout.privateBadgeRect.right() + 6;
        }
        layout.headerTimeRect = QRect(headerX, y, timeW, metaFm.height());
        y += metaFm.height() + 4;
    } else if (!privateText.isEmpty()) {
        const int badgeW = std::min(availColW, metaFm.horizontalAdvance(privateText) + 14);
        layout.privateBadgeRect = QRect(colRight - badgeW, y, badgeW, metaFm.height() + 2);
        y += metaFm.height() + 6;
    }

    const bool hasProgressBar = item.type != ChatMessageType::Text &&
        (item.status == MessageSendStatus::Sending || item.status == MessageSendStatus::Receiving);
    const bool showMediaStatusText = item.type != ChatMessageType::Text &&
        (item.status == MessageSendStatus::Receiving ||
         (item.status == MessageSendStatus::Failed && !item.errorMessage.isEmpty()));

    const bool useImageCard = item.type == ChatMessageType::Image &&
        (item.status == MessageSendStatus::Receiving || !thumbnail.isNull());

    if (useImageCard) {
        const QSize thumbSize = item.status == MessageSendStatus::Receiving
            ? QSize(210, 130)
            : thumbnail.size().boundedTo(QSize(210, 160));
        const int cardW = std::max(thumbSize.width() + 10, 140);
        int extraH = 0;
        if (!item.fileName.isEmpty()) {
            extraH += metaFm.height() + 4;
        }
        if (showMediaStatusText) {
            extraH += metaFm.height() + 4;
        }
        if (hasProgressBar) {
            extraH += 7;
        }
        const int cardH = thumbSize.height() + 10 + extraH;
        const int bx = item.isMine ? (colRight - cardW) : colLeft;
        layout.bubbleRect = QRect(bx, y, cardW, cardH);
        layout.imageRect = QRect(bx + 5, y + 5, thumbSize.width(), thumbSize.height());
        int curY = layout.imageRect.bottom() + 4;
        if (!item.fileName.isEmpty()) {
            layout.imageCaptionRect = QRect(bx + 6, curY, cardW - 12, metaFm.height());
            curY += metaFm.height() + 4;
        }
        if (showMediaStatusText) {
            layout.footerStatusRect = QRect(bx + 6, curY, cardW - 12, metaFm.height());
            curY += metaFm.height() + 4;
        }
        if (hasProgressBar) {
            layout.progressRect = QRect(bx + 6, curY, cardW - 12, 3);
        }
        y = layout.bubbleRect.bottom() + 4;
    } else if (item.type == ChatMessageType::File) {
        const int cardW = std::min(std::max(availColW, 210), 260);
        const int infoW = std::max(80, cardW - 20 - 36 - 8 - 28 - 8);
        const QString displayFile = item.fileName.isEmpty()
            ? QCoreApplication::translate("MeetingUI", "Unnamed File")
            : item.fileName;
        const QRect nameBounds = bodyFm.boundingRect(
            QRect(0, 0, infoW, bodyFm.height() * 2 + 4), Qt::TextWordWrap, displayFile);
        int infoH = nameBounds.height() + 2 + metaFm.height();
        if (showMediaStatusText) {
            infoH += 2 + metaFm.height();
        }
        if (hasProgressBar) {
            infoH += 6;
        }
        const int cardH = std::max(56, infoH + 16);
        const int bx = item.isMine ? (colRight - cardW) : colLeft;
        layout.bubbleRect = QRect(bx, y, cardW, cardH);
        layout.fileIconRect = QRect(bx + 10, y + (cardH - 36) / 2, 36, 36);
        const int infoLeft = layout.fileIconRect.right() + 8;
        layout.fileNameRect = QRect(infoLeft, y + 8, infoW, nameBounds.height());
        layout.fileSizeRect = QRect(infoLeft, layout.fileNameRect.bottom() + 2, infoW, metaFm.height());
        int curY = layout.fileSizeRect.bottom() + 2;
        if (showMediaStatusText) {
            layout.footerStatusRect = QRect(infoLeft, curY, infoW, metaFm.height());
            curY += metaFm.height() + 2;
        }
        if (hasProgressBar) {
            layout.progressRect = QRect(infoLeft, curY + 2, infoW, 3);
        }
        layout.fileActionRect = QRect(bx + cardW - 38, y + (cardH - 28) / 2, 28, 28);
        y = layout.bubbleRect.bottom() + 4;
    } else {
        const QString displayText = item.text.isEmpty() ? item.fileName : item.text;
        const int maxTextW = std::min(230, std::max(90, availColW - 20));
        QRect measured = bodyFm.boundingRect(
            QRect(0, 0, maxTextW, 10000), Qt::TextWordWrap | Qt::AlignLeft, displayText);
        if (measured.width() < 16) {
            measured.setWidth(16);
        }
        const int bubbleW = std::min(availColW, measured.width() + 20);
        const int bubbleH = std::max(bodyFm.height() + 16, measured.height() + 16);
        const int bx = item.isMine ? (colRight - bubbleW) : colLeft;
        layout.bubbleRect = QRect(bx, y, bubbleW, bubbleH);
        layout.textRect = layout.bubbleRect.adjusted(10, 8, -10, -8);
        y = layout.bubbleRect.bottom() + 4;
    }

    if (item.isMine) {
        const int timeW = metaFm.horizontalAdvance(timeStr);
        const QString statusStr = (item.status == MessageSendStatus::Failed)
            ? QStringLiteral("!")
            : (item.status == MessageSendStatus::Sending
                ? QCoreApplication::translate("MeetingUI", "Sending")
                : QString::fromUtf8("✓"));
        const int statusW = metaFm.horizontalAdvance(statusStr) + 4;
        const int rowH = metaFm.height() + 2;
        layout.footerStatusRect = QRect(colRight - statusW, y, statusW, rowH);
        layout.footerTimeRect = QRect(layout.footerStatusRect.left() - 6 - timeW, y, timeW, rowH);
        if (item.status == MessageSendStatus::Failed) {
            const QString retryText = QCoreApplication::translate("MeetingUI", "Retry");
            const int retryW = metaFm.horizontalAdvance(retryText) + 12;
            layout.retryRect = QRect(layout.footerTimeRect.left() - 8 - retryW, y - 1, retryW, rowH + 2);
        }
        y += rowH;
    }

    const int contentBottom = item.isMine
        ? y
        : std::max(y, layout.avatarRect.bottom());
    layout.totalHeight = (contentBottom - top) + kBottomPad;
    return layout;
}

QSize MeetingChatItemDelegate::sizeHint(
    const QStyleOptionViewItem &option,
    const QModelIndex &index) const {
    if (!index.isValid()) {
        return QSize(260, 48);
    }
    const int width = effectiveWidth(option);
    const ChatMessageItem item = index.data(ItemRole).value<ChatMessageItem>();
    const QPixmap thumb = index.data(ThumbnailRole).value<QPixmap>();
    const ItemLayout layout = computeLayout(QRect(0, 0, width, 0), option.font, item, thumb);
    return QSize(width, std::max(28, layout.totalHeight));
}

void MeetingChatItemDelegate::paint(
    QPainter *painter,
    const QStyleOptionViewItem &option,
    const QModelIndex &index) const {
    if (!painter || !index.isValid()) {
        return;
    }
    const ChatMessageItem item = index.data(ItemRole).value<ChatMessageItem>();
    const QPixmap thumb = index.data(ThumbnailRole).value<QPixmap>();
    const ItemLayout layout = computeLayout(option.rect, option.font, item, thumb);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    if (option.state & (QStyle::State_Selected | QStyle::State_MouseOver)) {
        const QColor rowFill = Theme::color(option.state & QStyle::State_Selected
            ? Theme::ColorRole::AccentSoft
            : Theme::ColorRole::Hover);
        Style::Primitives::drawPillSelection(*painter, QRectF(option.rect.adjusted(4, 2, -4, -2)), 10.0, rowFill);
    }
    if (option.state & QStyle::State_HasFocus) {
        Style::Primitives::drawFocusRing(
            *painter, QRectF(option.rect.adjusted(4, 2, -4, -2)), 10.0, Theme::color(Theme::ColorRole::Accent));
    }

    QFont metaFont = option.font;
    metaFont.setPixelSize(11);
    const QFontMetrics metaFm(metaFont);

    QFont bodyFont = option.font;
    bodyFont.setPixelSize(13);

    if (item.isRecalled) {
        QColor pillBg = Theme::color(Theme::ColorRole::SurfaceAlt);
        pillBg.setAlpha(180);
        Style::Primitives::drawPillSelection(
            *painter, QRectF(layout.recalledPillRect), 11.0, pillBg, Theme::color(Theme::ColorRole::Border));
        painter->setFont(metaFont);
        painter->setPen(Theme::color(Theme::ColorRole::TextMuted));
        painter->drawText(layout.recalledPillRect, Qt::AlignCenter, recalledLabel(item));
        painter->restore();
        return;
    }

    if (!item.isMine) {
        const QString seed = item.senderIdentity.isEmpty() ? item.senderName : item.senderIdentity;
        const QColor avColor = avatarColorForSeed(seed);
        painter->setPen(Qt::NoPen);
        painter->setBrush(avColor);
        painter->drawEllipse(layout.avatarRect);

        QString initial = item.senderName.trimmed();
        if (initial.isEmpty()) initial = item.senderIdentity.trimmed();
        initial = initial.isEmpty() ? QStringLiteral("?") : initial.left(1).toUpper();
        QFont avatarFont = option.font;
        avatarFont.setPixelSize(12);
        avatarFont.setBold(true);
        painter->setFont(avatarFont);
        painter->setPen(Style::contrastTextOn(avColor));
        painter->drawText(layout.avatarRect, Qt::AlignCenter, initial);

        painter->setFont(metaFont);
        painter->setPen(Theme::color(Theme::ColorRole::TextSecondary));
        const QString dispName = item.senderName.isEmpty() ? item.senderIdentity : item.senderName;
        painter->drawText(
            layout.senderRect,
            Qt::AlignLeft | Qt::AlignVCenter,
            metaFm.elidedText(dispName, Qt::ElideRight, layout.senderRect.width()));

        painter->setPen(Theme::color(Theme::ColorRole::TextMuted));
        painter->drawText(layout.headerTimeRect, Qt::AlignLeft | Qt::AlignVCenter, formattedTime(item.timestamp));
    }

    if (item.isPrivate && !layout.privateBadgeRect.isEmpty()) {
        QColor badgeBg = Theme::color(Theme::ColorRole::Warning);
        badgeBg.setAlpha(36);
        QColor badgeBorder = Theme::color(Theme::ColorRole::Warning);
        badgeBorder.setAlpha(150);
        Style::Primitives::drawGlassSurface(
            *painter, QRectF(layout.privateBadgeRect), 4.0, badgeBg, badgeBorder);
        QFont badgeFont = metaFont;
        badgeFont.setPixelSize(10);
        badgeFont.setBold(true);
        painter->setFont(badgeFont);
        painter->setPen(Theme::color(Theme::ColorRole::Warning));
        painter->drawText(
            layout.privateBadgeRect,
            Qt::AlignCenter,
            metaFm.elidedText(privateBadgeLabel(item), Qt::ElideRight, layout.privateBadgeRect.width() - 6));
    }

    const QColor bubbleBg = item.isMine
        ? Theme::color(Theme::ColorRole::Accent)
        : Theme::color(Theme::ColorRole::SurfaceAlt);
    QColor bubbleBorder = item.isPrivate
        ? Theme::color(Theme::ColorRole::Warning)
        : Theme::color(Theme::ColorRole::Border);
    if (item.isPrivate) {
        bubbleBorder.setAlpha(170);
    } else {
        bubbleBorder.setAlpha(100);
    }

    const bool useImageCard = item.type == ChatMessageType::Image &&
        (item.status == MessageSendStatus::Receiving || !thumb.isNull());

    if (useImageCard) {
        painter->setPen(QPen(bubbleBorder, 1));
        painter->setBrush(Theme::color(Theme::ColorRole::SurfaceAlt));
        painter->drawRoundedRect(layout.bubbleRect, 8, 8);
        if (item.status == MessageSendStatus::Receiving || thumb.isNull()) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(Theme::color(Theme::ColorRole::Surface));
            painter->drawRoundedRect(layout.imageRect, 6, 6);
            painter->setFont(metaFont);
            painter->setPen(Theme::color(Theme::ColorRole::TextMuted));
            painter->drawText(
                layout.imageRect,
                Qt::AlignCenter,
                QCoreApplication::translate("MeetingUI", "Receiving image... (%1%)").arg(item.progress));
        } else {
            painter->drawPixmap(layout.imageRect.topLeft(), thumb);
        }
        if (!layout.imageCaptionRect.isEmpty()) {
            painter->setFont(metaFont);
            painter->setPen(Theme::color(Theme::ColorRole::TextSecondary));
            painter->drawText(
                layout.imageCaptionRect,
                Qt::AlignLeft | Qt::AlignVCenter,
                metaFm.elidedText(item.fileName, Qt::ElideMiddle, layout.imageCaptionRect.width()));
        }
        if (!layout.progressRect.isEmpty()) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(Theme::color(Theme::ColorRole::Border));
            painter->drawRoundedRect(layout.progressRect, 1, 1);
            const int fillW = (layout.progressRect.width() * std::clamp(item.progress, 0, 100)) / 100;
            if (fillW > 0) {
                painter->setBrush(Theme::color(Theme::ColorRole::Accent));
                painter->drawRoundedRect(
                    QRect(layout.progressRect.left(), layout.progressRect.top(), fillW, layout.progressRect.height()),
                    1, 1);
            }
        }
    } else if (item.type == ChatMessageType::File) {
        painter->setPen(QPen(bubbleBorder, 1));
        painter->setBrush(Theme::color(Theme::ColorRole::SurfaceAlt));
        painter->drawRoundedRect(layout.bubbleRect, 8, 8);

        QString ext = QFileInfo(item.fileName).suffix().toUpper();
        if (ext.isEmpty()) ext = QCoreApplication::translate("MeetingUI", "FILE");
        QColor extColor = fileExtensionColor(ext);
        if (!extColor.isValid()) extColor = Theme::color(Theme::ColorRole::TextSecondary);
        painter->setPen(Qt::NoPen);
        painter->setBrush(extColor);
        painter->drawRoundedRect(layout.fileIconRect, 6, 6);

        QFont extFont = metaFont;
        extFont.setPixelSize(10);
        extFont.setBold(true);
        painter->setFont(extFont);
        painter->setPen(Style::contrastTextOn(extColor));
        painter->drawText(layout.fileIconRect, Qt::AlignCenter, ext.left(4));

        painter->setFont(bodyFont);
        painter->setPen(Theme::color(Theme::ColorRole::Text));
        const QString displayFile = item.fileName.isEmpty()
            ? QCoreApplication::translate("MeetingUI", "Unnamed File")
            : item.fileName;
        QTextOption wrapOpt(Qt::AlignLeft | Qt::AlignTop);
        wrapOpt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        painter->drawText(layout.fileNameRect, displayFile, wrapOpt);

        painter->setFont(metaFont);
        painter->setPen(Theme::color(Theme::ColorRole::TextMuted));
        const qint64 shownSize = item.fileSize > 0 ? item.fileSize : item.fileData.size();
        painter->drawText(layout.fileSizeRect, Qt::AlignLeft | Qt::AlignVCenter, formatChatFileSize(shownSize));

        if (!layout.progressRect.isEmpty()) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(Theme::color(Theme::ColorRole::Border));
            painter->drawRoundedRect(layout.progressRect, 1, 1);
            const int fillW = (layout.progressRect.width() * std::clamp(item.progress, 0, 100)) / 100;
            if (fillW > 0) {
                painter->setBrush(Theme::color(Theme::ColorRole::Accent));
                painter->drawRoundedRect(
                    QRect(layout.progressRect.left(), layout.progressRect.top(), fillW, layout.progressRect.height()),
                    1, 1);
            }
        }

        const bool actionEnabled = item.status != MessageSendStatus::Receiving;
        QColor btnBg = Theme::color(Theme::ColorRole::Hover);
        btnBg.setAlpha(actionEnabled ? 180 : 70);
        painter->setPen(Qt::NoPen);
        painter->setBrush(btnBg);
        painter->drawEllipse(layout.fileActionRect);
        const QString actionLabel = (item.isMine && !item.localFilePath.isEmpty())
            ? QStringLiteral("↗")
            : QStringLiteral("↓");
        painter->setPen(actionEnabled ? Theme::color(Theme::ColorRole::Text) : Theme::color(Theme::ColorRole::TextMuted));
        painter->drawText(layout.fileActionRect, Qt::AlignCenter, actionLabel);
    } else {
        painter->setPen(item.isMine && !item.isPrivate ? Qt::NoPen : QPen(bubbleBorder, 1));
        painter->setBrush(bubbleBg);
        painter->drawRoundedRect(layout.bubbleRect, 13, 13);

        painter->setFont(bodyFont);
        painter->setPen(item.isMine ? Theme::color(Theme::ColorRole::OnAccent) : Theme::color(Theme::ColorRole::Text));
        QTextOption wrapOpt(Qt::AlignLeft | Qt::AlignTop);
        wrapOpt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        painter->drawText(layout.textRect, item.text.isEmpty() ? item.fileName : item.text, wrapOpt);
    }

    if (item.isMine) {
        painter->setFont(metaFont);
        if (!layout.retryRect.isEmpty()) {
            painter->setPen(QPen(Theme::color(Theme::ColorRole::Danger), 1));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(layout.retryRect, 4, 4);
            painter->setPen(Theme::color(Theme::ColorRole::Danger));
            painter->drawText(layout.retryRect, Qt::AlignCenter, QCoreApplication::translate("MeetingUI", "Retry"));
        }
        painter->setPen(Theme::color(Theme::ColorRole::TextMuted));
        painter->drawText(layout.footerTimeRect, Qt::AlignRight | Qt::AlignVCenter, formattedTime(item.timestamp));

        const QString statusStr = (item.status == MessageSendStatus::Failed)
            ? QStringLiteral("!")
            : (item.status == MessageSendStatus::Sending
                ? QCoreApplication::translate("MeetingUI", "Sending")
                : QString::fromUtf8("✓"));
        painter->setPen(item.status == MessageSendStatus::Failed
            ? Theme::color(Theme::ColorRole::Danger)
            : Theme::color(Theme::ColorRole::Accent));
        painter->drawText(layout.footerStatusRect, Qt::AlignCenter, statusStr);
    }

    painter->restore();
}

bool MeetingChatItemDelegate::canInvoke(Action action, const ChatMessageItem &item) {
    if (item.id.isEmpty() || item.isRecalled || item.status == MessageSendStatus::Receiving) return false;
    switch (action) {
    case Action::Retry: return item.isMine && item.status == MessageSendStatus::Failed;
    case Action::Preview: return item.type == ChatMessageType::Image &&
        (!item.fileData.isEmpty() || !item.localFilePath.isEmpty());
    case Action::File: return item.type == ChatMessageType::File;
    }
    return false;
}

bool MeetingChatItemDelegate::invoke(Action action, const ChatMessageItem &item) {
    if (!canInvoke(action, item)) return false;
    switch (action) {
    case Action::Retry: emit retryClicked(item.id); break;
    case Action::Preview: emit imagePreviewRequested(item.id); break;
    case Action::File: emit fileActionRequested(item.id); break;
    }
    return true;
}

bool MeetingChatItemDelegate::editorEvent(
    QEvent *event,
    QAbstractItemModel * /*model*/,
    const QStyleOptionViewItem &option,
    const QModelIndex &index) {
    if (!event || !index.isValid()) {
        return false;
    }
    if (event->type() != QEvent::MouseButtonRelease) {
        return false;
    }
    const auto *mouse = static_cast<const QMouseEvent *>(event);
    if (mouse->button() != Qt::LeftButton) {
        return false;
    }
    const ChatMessageItem item = index.data(ItemRole).value<ChatMessageItem>();
    if (item.isRecalled) {
        return false;
    }
    const QPixmap thumb = index.data(ThumbnailRole).value<QPixmap>();
    const ItemLayout layout = computeLayout(option.rect, option.font, item, thumb);
    const QPoint pos = mouse->pos();

    if (layout.retryRect.contains(pos)) return invoke(Action::Retry, item);
    if (layout.imageRect.contains(pos)) return invoke(Action::Preview, item);
    if (layout.fileActionRect.contains(pos)) return invoke(Action::File, item);
    return false;
}

bool MeetingChatItemDelegate::helpEvent(
    QHelpEvent *event,
    QAbstractItemView *view,
    const QStyleOptionViewItem &option,
    const QModelIndex &index) {
    if (!event || !view || !index.isValid() || event->type() != QEvent::ToolTip) {
        return QStyledItemDelegate::helpEvent(event, view, option, index);
    }
    const ChatMessageItem item = index.data(ItemRole).value<ChatMessageItem>();
    const QPixmap thumb = index.data(ThumbnailRole).value<QPixmap>();
    const ItemLayout layout = computeLayout(option.rect, option.font, item, thumb);
    const QPoint pos = event->pos();

    if (item.status == MessageSendStatus::Failed && !item.errorMessage.isEmpty() &&
        (layout.retryRect.contains(pos) || layout.footerStatusRect.contains(pos))) {
        QToolTip::showText(event->globalPos(), item.errorMessage, view);
        return true;
    }
    if (!item.fileName.isEmpty() && (layout.fileNameRect.contains(pos) || layout.imageCaptionRect.contains(pos))) {
        QToolTip::showText(event->globalPos(), item.fileName, view);
        return true;
    }
    QToolTip::hideText();
    return true;
}

} // namespace OpenMeeting
