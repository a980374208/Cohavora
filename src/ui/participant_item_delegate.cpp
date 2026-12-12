// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/app_theme.h"
#include <algorithm>
#include <QtCore/QCoreApplication>
#include "src/ui/participant_item_delegate.h"
#include "src/ui/participants_list_model.h"

#include <QtGui/QPainterPath>
#include <QtCore/QCryptographicHash>

namespace OpenMeeting {
namespace Theme = MeetingUI::AppTheme;

static const QColor AVATAR_COLORS[] = {
    QColor("#2563EB"), // Blue
    QColor("#059669"), // Green
    QColor("#7C3AED"), // Purple
    QColor("#DB2777"), // Pink
    QColor("#D97706"), // Orange
    QColor("#0891B2")  // Cyan
};

ParticipantItemDelegate::ParticipantItemDelegate(QObject *parent)
    : QStyledItemDelegate(parent) {
}

QSize ParticipantItemDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &/*index*/) const {
    return QSize(option.rect.width(), 48);
}

QRect ParticipantItemDelegate::getMicRect(const QRect &itemRect) const {
    int size = 22;
    int y = itemRect.top() + (itemRect.height() - size) / 2;
    int x = itemRect.right() - 76;
    return QRect(x, y, size, size);
}

QRect ParticipantItemDelegate::getCameraRect(const QRect &itemRect) const {
    int size = 22;
    int y = itemRect.top() + (itemRect.height() - size) / 2;
    int x = itemRect.right() - 50;
    return QRect(x, y, size, size);
}

QRect ParticipantItemDelegate::getMoreRect(const QRect &itemRect) const {
    int size = 22;
    int y = itemRect.top() + (itemRect.height() - size) / 2;
    int x = itemRect.right() - 26;
    return QRect(x, y, size, size);
}

void ParticipantItemDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    const QRect rect = option.rect;

    // 1. Paint hover and selection background
    if (option.state & (QStyle::State_Selected | QStyle::State_MouseOver | QStyle::State_HasFocus)) {
        painter->setBrush(Theme::color(option.state & QStyle::State_Selected
            ? Theme::ColorRole::AccentSoft : Theme::ColorRole::Hover));
        painter->setPen(option.state & QStyle::State_HasFocus
            ? QPen(Theme::color(Theme::ColorRole::Accent)) : QPen(Qt::NoPen));
        painter->drawRoundedRect(rect.adjusted(4, 2, -2, -2), 10, 10);
    }

    // Fetch item data properties
    QString name = index.data(NameRole).toString();
    QString identity = index.data(IdentityRole).toString();
    bool isLocal = index.data(IsLocalRole).toBool();
    bool isHost = index.data(IsHostRole).toBool();
    bool isHandRaised = index.data(IsHandRaisedRole).toBool();
    bool isAudioMuted = index.data(IsAudioMutedRole).toBool();
    bool isVideoEnabled = index.data(IsVideoEnabledRole).toBool();
    bool isSpeaking = index.data(IsSpeakingRole).toBool();

    // 2. Draw left circular avatar (32px diameter)
    int avatarSize = 32;
    QRect avatarRect(rect.left() + 10, rect.top() + (rect.height() - avatarSize) / 2, avatarSize, avatarSize);
    drawAvatar(painter, avatarRect, name.isEmpty() ? identity : name, isSpeaking);

    // 3. Compute text area and draw display name and role badges
    int textStartX = avatarRect.right() + 10;
    int rightControlsWidth = 84; // Reserve width for right-side mic, camera, and more buttons
    int maxTextWidth = rect.width() - textStartX - rightControlsWidth - 10;

    QFont nameFont = option.font;
    nameFont.setPointSize(10);
    painter->setFont(nameFont);
    QFontMetrics fm(nameFont);

    // Build suffix text: "(Me)" and Host
    QString suffix = "";
    if (isLocal) {
        suffix += QCoreApplication::translate("MeetingUI", " (Me)");
    }

    int suffixWidth = fm.horizontalAdvance(suffix);
    const auto hostText = QCoreApplication::translate("MeetingUI", "Host");
    auto tagFont = nameFont;
    tagFont.setPixelSize(11);
    tagFont.setWeight(QFont::DemiBold);
    const int hostTagWidth = isHost ? QFontMetrics(tagFont).horizontalAdvance(hostText) + 20 : 0;
    int handTagWidth = isHandRaised ? 28 : 0;
    int availableForName = maxTextWidth - suffixWidth - hostTagWidth - handTagWidth;
    availableForName = std::max(0, availableForName);

    QString elidedName = fm.elidedText(name.isEmpty() ? identity : name, Qt::ElideRight, availableForName);

    int textY = rect.top() + (rect.height() + fm.ascent() - fm.descent()) / 2;

    // Draw name (primary text)
    painter->setPen(Theme::color(Theme::ColorRole::Text));
    painter->drawText(textStartX, textY, elidedName);
    int currentX = textStartX + fm.horizontalAdvance(elidedName);

    // Draw "(Me)"
    if (isLocal) {
        painter->setPen(Theme::color(Theme::ColorRole::TextMuted));
        painter->drawText(currentX, textY, suffix);
        currentX += suffixWidth;
    }

    // Draw Host pill badge
    if (isHost) {
        currentX += 6;
        const int tagH = 21;
        const int tagW = hostTagWidth - 6;
        int tagY = rect.top() + (rect.height() - tagH) / 2;
        QRect tagRect(currentX, tagY, tagW, tagH);

        painter->setPen(Qt::NoPen);
        painter->setBrush(Theme::color(Theme::ColorRole::AccentSoft));
        painter->drawRoundedRect(tagRect, 7, 7);
        painter->setFont(tagFont);
        painter->setPen(Theme::color(Theme::ColorRole::Accent));
        painter->drawText(tagRect, Qt::AlignCenter, hostText);
        currentX += tagW;
    }

    if (isHandRaised) {
        currentX += 4;
        int badgeH = 18;
        int badgeW = 24;
        int badgeY = rect.top() + (rect.height() - badgeH) / 2;
        QRect handRect(currentX, badgeY, badgeW, badgeH);
        auto handBorder = Theme::color(Theme::ColorRole::Warning);
        handBorder.setAlpha(160);
        auto handBg = handBorder;
        handBg.setAlpha(45);
        painter->setPen(handBorder);
        painter->setBrush(handBg);
        painter->drawRoundedRect(handRect, 4, 4);

        QFont handFont = nameFont;
        handFont.setPointSize(9);
        painter->setFont(handFont);
        painter->setPen(Theme::color(Theme::ColorRole::Warning));
        painter->drawText(handRect, Qt::AlignCenter, QString::fromUtf8("\xE2\x9C\x8B"));
    }

    // 4. Draw right-side action icons
    drawMicIcon(painter, getMicRect(rect), isAudioMuted, isSpeaking);
    drawCameraIcon(painter, getCameraRect(rect), isVideoEnabled);
    drawMoreIcon(painter, getMoreRect(rect));

    painter->restore();
}

void ParticipantItemDelegate::drawAvatar(QPainter *painter, const QRect &rect, const QString &name, bool isSpeaking) const {
    painter->save();

    // Speaking glow ring
    if (isSpeaking) {
        painter->setPen(QPen(Theme::color(Theme::ColorRole::Success), 2.0));
        painter->setBrush(Qt::NoBrush);
        painter->drawEllipse(rect.adjusted(-1, -1, 1, 1));
    }

    // Circular background fill color
    uint hashVal = qHash(name);
    QColor bgColor = AVATAR_COLORS[hashVal % (sizeof(AVATAR_COLORS) / sizeof(AVATAR_COLORS[0]))];

    painter->setPen(Qt::NoPen);
    painter->setBrush(bgColor);
    painter->drawEllipse(rect);

    // Extract name initials
    QString initials = "?";
    if (!name.isEmpty()) {
        if (name.at(0).isLetter() && name.at(0).toLatin1() != 0) {
            initials = QString(name.at(0).toUpper());
        } else {
            // For CJK and other non-Latin scripts, take the last 1-2 characters
            initials = name.right(name.length() > 2 ? 2 : 1);
        }
    }

    QFont f = painter->font();
    f.setPointSize(initials.length() > 1 ? 8 : 10);
    f.setBold(true);
    painter->setFont(f);
    painter->setPen(Qt::white);
    painter->drawText(rect, Qt::AlignCenter, initials);

    painter->restore();
}

void ParticipantItemDelegate::drawMicIcon(QPainter *painter, const QRect &rect, bool isMuted, bool isSpeaking) const {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    QColor color = isMuted ? Theme::color(Theme::ColorRole::Danger) : (isSpeaking ? Theme::color(Theme::ColorRole::Success) : Theme::color(Theme::ColorRole::TextSecondary));
    painter->setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter->setBrush(isMuted ? Qt::NoBrush : QBrush(color));

    int cx = rect.center().x();
    int cy = rect.center().y();

    // Microphone capsule
    QRect capsuleRect(cx - 3, cy - 6, 6, 9);
    painter->drawRoundedRect(capsuleRect, 3, 3);

    // Microphone cradle arc and base stand
    painter->setBrush(Qt::NoBrush);
    painter->drawArc(cx - 5, cy - 4, 10, 8, 0, -180 * 16);
    painter->drawLine(cx, cy + 4, cx, cy + 7);
    painter->drawLine(cx - 3, cy + 7, cx + 3, cy + 7);

    // If muted, draw red diagonal strike-through
    if (isMuted) {
        painter->setPen(QPen(Theme::color(Theme::ColorRole::Danger), 1.8, Qt::SolidLine, Qt::RoundCap));
        painter->drawLine(rect.left() + 3, rect.bottom() - 3, rect.right() - 3, rect.top() + 3);
    }

    painter->restore();
}

void ParticipantItemDelegate::drawCameraIcon(QPainter *painter, const QRect &rect, bool isVideoEnabled) const {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    QColor color = isVideoEnabled ? Theme::color(Theme::ColorRole::TextSecondary) : Theme::color(Theme::ColorRole::Danger);
    painter->setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter->setBrush(isVideoEnabled ? QBrush(color) : Qt::NoBrush);

    int cx = rect.center().x();
    int cy = rect.center().y();

    // Camera body
    QRect bodyRect(cx - 6, cy - 4, 8, 8);
    painter->drawRoundedRect(bodyRect, 1.5, 1.5);

    // Lens triangle
    QPainterPath lensPath;
    lensPath.moveTo(cx + 3, cy - 3);
    lensPath.lineTo(cx + 6, cy - 5);
    lensPath.lineTo(cx + 6, cy + 5);
    lensPath.lineTo(cx + 3, cy + 3);
    lensPath.closeSubpath();
    painter->drawPath(lensPath);

    // If camera is off, draw red diagonal strike-through
    if (!isVideoEnabled) {
        painter->setPen(QPen(Theme::color(Theme::ColorRole::Danger), 1.8, Qt::SolidLine, Qt::RoundCap));
        painter->drawLine(rect.left() + 3, rect.bottom() - 3, rect.right() - 3, rect.top() + 3);
    }

    painter->restore();
}

void ParticipantItemDelegate::drawMoreIcon(QPainter *painter, const QRect &rect) const {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    painter->setPen(Qt::NoPen);
    painter->setBrush(Theme::color(Theme::ColorRole::TextMuted));

    int cx = rect.center().x();
    int cy = rect.center().y();

    painter->drawEllipse(QPointF(cx - 5, cy), 1.5, 1.5);
    painter->drawEllipse(QPointF(cx, cy), 1.5, 1.5);
    painter->drawEllipse(QPointF(cx + 5, cy), 1.5, 1.5);

    painter->restore();
}

bool ParticipantItemDelegate::editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option, const QModelIndex &index) {
    if (!index.isValid()) return false;

    if (event->type() == QEvent::MouseButtonPress) {
        const auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->button() == Qt::LeftButton &&
            (getMicRect(option.rect).contains(mouseEvent->pos()) ||
             getCameraRect(option.rect).contains(mouseEvent->pos()) ||
             getMoreRect(option.rect).contains(mouseEvent->pos()))) {
            // Inline buttons must not select a row or start QListView's delayed
            // EnsureVisible scroll. Execute the action only on release below.
            return true;
        }
    }

    if (event->type() == QEvent::MouseButtonRelease) {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->button() == Qt::LeftButton) {
            QPoint pos = mouseEvent->pos();
            QString identity = index.data(IdentityRole).toString();

            if (getMicRect(option.rect).contains(pos)) {
                emit micClicked(identity);
                return true;
            } else if (getCameraRect(option.rect).contains(pos)) {
                emit cameraClicked(identity);
                return true;
            } else if (getMoreRect(option.rect).contains(pos)) {
                emit moreClicked(identity, mouseEvent->globalPos());
                return true;
            }
        }
    }

    return QStyledItemDelegate::editorEvent(event, model, option, index);
}

} // namespace OpenMeeting
